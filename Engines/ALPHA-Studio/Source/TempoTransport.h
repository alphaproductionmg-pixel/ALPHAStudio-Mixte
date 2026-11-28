#pragma once
// Carte de tempo temps réel indépendante de JUCE.
// Les données sont préparées sur le thread de contrôle puis copiées dans
// l'instantané privé du thread audio via une publication séquencée.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <limits>
#include <vector>
#include "AlphaProjectCore.h"

struct Transport
{
    static constexpr int maxTempoSegments = 2048;
    struct TempoSegment
    {
        std::int64_t startSamples = 0;
        double startBars = 1.0, bpm = 120.0;
        int numerator = 4, denominator = 4;
    };
    struct PublishedTempoSegment
    {
        std::atomic<std::int64_t> startSamples { 0 };
        std::atomic<double> startBars { 1.0 }, bpm { 120.0 };
        std::atomic<int> numerator { 4 }, denominator { 4 };
    };
    struct TempoMapSnapshot
    {
        int count = 0;
        std::array<TempoSegment, maxTempoSegments> segments {};
    };

    std::atomic<bool> playing { false }, looping { false }, metronome { false };
    std::atomic<std::int64_t> pos { 0 }, loopStart { 0 }, loopEnd { 0 };
    std::atomic<double> sampleRate { 44100.0 }, bpm { 120.0 };
    // Métrique publiée sans verrou au thread audio.
    std::atomic<std::int64_t> barStartSamples { 0 };
    std::atomic<double> beatSamples { 22050.0 };
    std::atomic<int> beatsPerBar { 4 };
    // Position musicale exacte, fractionnaire, à la position audio publiée.
    std::atomic<double> currentBar { 1.0 };

    // Carte pré-calculée côté message thread puis publiée par séquence.
    // Les champs atomiques évitent toute data race pendant une mise à jour.
    std::array<PublishedTempoSegment, maxTempoSegments> publishedTempoMap {};
    std::atomic<int> publishedTempoCount { 1 };
    std::atomic<std::uint64_t> tempoMapRevision { 0 };
    // Copie privée du thread audio, rafraîchie au début de chaque callback.
    TempoMapSnapshot audioTempoMap;
    std::uint64_t audioTempoMapRevision = std::numeric_limits<std::uint64_t>::max(); // thread audio uniquement

    void publishTempoMap (const std::vector<TempoSegment>& segments)
    {
        tempoMapRevision.fetch_add (1, std::memory_order_acq_rel); // impair = écriture
        const int count = std::clamp ((int) segments.size(), 1, maxTempoSegments);
        for (int i = 0; i < count; ++i)
        {
            const auto& src = segments[(std::size_t) i];
            auto& dst = publishedTempoMap[(std::size_t) i];
            dst.startSamples.store (src.startSamples, std::memory_order_relaxed);
            dst.startBars.store (src.startBars, std::memory_order_relaxed);
            dst.bpm.store (src.bpm, std::memory_order_relaxed);
            dst.numerator.store (src.numerator, std::memory_order_relaxed);
            dst.denominator.store (src.denominator, std::memory_order_relaxed);
        }
        publishedTempoCount.store (count, std::memory_order_relaxed);
        tempoMapRevision.fetch_add (1, std::memory_order_release); // pair = stable
    }

    bool refreshAudioTempoMap()
    {
        for (int attempt = 0; attempt < 4; ++attempt)
        {
            const auto before = tempoMapRevision.load (std::memory_order_acquire);
            if (before & 1u) continue;
            if (before == audioTempoMapRevision) return true;
            const int count = std::clamp (publishedTempoCount.load (std::memory_order_relaxed), 1, maxTempoSegments);
            TempoMapSnapshot next;
            next.count = count;
            for (int i = 0; i < count; ++i)
            {
                const auto& src = publishedTempoMap[(std::size_t) i];
                auto& dst = next.segments[(std::size_t) i];
                dst.startSamples = src.startSamples.load (std::memory_order_relaxed);
                dst.startBars = src.startBars.load (std::memory_order_relaxed);
                dst.bpm = src.bpm.load (std::memory_order_relaxed);
                dst.numerator = src.numerator.load (std::memory_order_relaxed);
                dst.denominator = src.denominator.load (std::memory_order_relaxed);
            }
            const auto after = tempoMapRevision.load (std::memory_order_acquire);
            if (before == after && ! (after & 1u))
            {
                audioTempoMap = next;
                audioTempoMapRevision = after;
                return true;
            }
        }
        return false; // conserver le dernier instantané cohérent
    }

    int tempoSegmentAtSample (std::int64_t sample, int hint = 0) const noexcept
    {
        const int count = audioTempoMap.count;
        if (count <= 1) return 0;
        int i = std::clamp (hint, 0, count - 1);
        while (i > 0 && audioTempoMap.segments[(std::size_t) i].startSamples > sample) --i;
        while (i + 1 < count && audioTempoMap.segments[(std::size_t) (i + 1)].startSamples <= sample) ++i;
        return i;
    }

    int tempoSegmentAtBars (double bars) const noexcept
    {
        const int count = audioTempoMap.count;
        int i = 0;
        while (i + 1 < count && audioTempoMap.segments[(std::size_t) (i + 1)].startBars <= bars + 1.0e-10) ++i;
        return i;
    }

    std::int64_t nextTempoBoundaryAfter (std::int64_t sample) const noexcept
    {
        const int i = tempoSegmentAtSample (sample);
        return i + 1 < audioTempoMap.count
            ? audioTempoMap.segments[(std::size_t) (i + 1)].startSamples
            : std::numeric_limits<std::int64_t>::max();
    }

    double barsAtSample (std::int64_t sample, double rate, int* segmentHint = nullptr) const noexcept
    {
        const int i = tempoSegmentAtSample (sample, segmentHint != nullptr ? *segmentHint : 0);
        if (segmentHint != nullptr) *segmentHint = i;
        const auto& seg = audioTempoMap.segments[(std::size_t) i];
        const double quarterNotes = (double) std::max (1, seg.numerator) * 4.0 / (double) std::max (1, seg.denominator);
        const double secondsPerBar = quarterNotes * 60.0 / std::clamp (seg.bpm, 20.0, 300.0);
        return seg.startBars + (double) (sample - seg.startSamples) / (std::max (8000.0, rate) * secondsPerBar);
    }

    std::int64_t sampleAtBars (double bars) const noexcept
    {
        const auto& seg = audioTempoMap.segments[(std::size_t) tempoSegmentAtBars (bars)];
        const double quarterNotes = (double) std::max (1, seg.numerator) * 4.0 / (double) std::max (1, seg.denominator);
        const double secondsPerBar = quarterNotes * 60.0 / std::clamp (seg.bpm, 20.0, 300.0);
        return seg.startSamples + (std::int64_t) std::ceil ((bars - seg.startBars) * secondsPerBar
                                                        * std::max (8000.0, sampleRate.load()) - 1.0e-9);
    }

    std::int64_t beatKeyAtSample (std::int64_t sample, double rate, int* segmentHint = nullptr) const noexcept
    {
        const double bars = barsAtSample (sample, rate, segmentHint);
        const int bar = (int) std::floor (bars + 1.0e-10);
        const int i = segmentHint != nullptr ? *segmentHint : tempoSegmentAtSample (sample);
        const int numerator = std::max (1, audioTempoMap.segments[(std::size_t) i].numerator);
        const int beat = std::clamp ((int) std::floor ((bars - bar) * numerator + 1.0e-8), 0, numerator - 1);
        return (std::int64_t) bar * 64 + beat;
    }

    void updateMusicalPosition (std::int64_t sample, double rate) noexcept
    {
        if (audioTempoMap.count <= 0) return;
        int hint = 0;
        const double bars = barsAtSample (sample, rate, &hint);
        const auto& seg = audioTempoMap.segments[(std::size_t) hint];
        const double bar = std::floor (bars + 1.0e-10);
        bpm.store (std::clamp (seg.bpm, 20.0, 300.0), std::memory_order_relaxed);
        beatsPerBar.store (std::max (1, seg.numerator), std::memory_order_relaxed);
        const double beatSeconds = 60.0 / std::clamp (seg.bpm, 20.0, 300.0)
                                   * 4.0 / (double) std::max (1, seg.denominator);
        beatSamples.store (std::max (1.0, beatSeconds * rate), std::memory_order_relaxed);
        currentBar.store (bars, std::memory_order_relaxed);
        barStartSamples.store (sampleAtBars (bar), std::memory_order_relaxed);
    }
};};

namespace alpha
{
inline std::vector<Transport::TempoSegment> buildTempoSegments (const ProjectState& state, double sampleRate)
{
    const bool trackMode = state.tempoMode == "track";
    const double fixedBpm = std::clamp (state.fixedTempo, 20.0, 300.0);
    std::vector<double> boundaries { 1.0 };
    if (trackMode)
        for (const auto& event : state.tempoEvents)
            if (std::isfinite (event.bars) && event.bars >= 1.0) boundaries.push_back (event.bars);
    for (const auto& event : state.signatures)
        if (std::isfinite (event.bars) && event.bars >= 1.0) boundaries.push_back (event.bars);

    std::sort (boundaries.begin(), boundaries.end());
    boundaries.erase (std::unique (boundaries.begin(), boundaries.end(),
        [] (double a, double b) { return std::fabs (a - b) < 1.0e-9; }), boundaries.end());
    if (boundaries.size() > (std::size_t) Transport::maxTempoSegments) return {};

    std::vector<Transport::TempoSegment> segments;
    segments.reserve (boundaries.size());
    for (const double startBar : boundaries)
    {
        const auto signature = state.signatureAt (startBar);
        const double segmentBpm = trackMode ? state.bpmAt (startBar) : fixedBpm;
        const double startSeconds = trackMode ? state.secondsAtBars (startBar)
                                              : state.secondsAtBarsFixedTempo (startBar, fixedBpm);
        if (! std::isfinite (startSeconds) || startSeconds < 0.0) return {};
        segments.push_back ({ (std::int64_t) std::ceil (startSeconds * std::max (8000.0, sampleRate) - 1.0e-9),
                              startBar, std::clamp (segmentBpm, 20.0, 300.0),
                              std::clamp (signature.numerator, 1, 64),
                              std::max (1, signature.denominator) });
    }
    if (segments.empty()) segments.push_back ({ 0, 1.0, fixedBpm, 4, 4 });
    return segments;
}
} // namespace alpha

