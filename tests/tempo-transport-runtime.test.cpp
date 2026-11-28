#include "Engines/ALPHA-Studio/Source/AlphaProjectCore.h"
#include "Engines/ALPHA-Studio/Source/TempoTransport.h"

#include <cassert>
#include <cmath>
#include <iostream>

int main()
{
    constexpr double rate = 48000.0;
    alpha::ProjectState project;
    project.tempoEvents = { { 1.0, 120.0 }, { 5.0, 60.0 }, { 5.5, 90.0 } };
    project.signatures = { { 1.0, 4, 4 }, { 4.0, 7, 8 } };

    std::vector<double> boundaries { 1.0 };
    for (const auto& event : project.tempoEvents) boundaries.push_back (event.bars);
    for (const auto& event : project.signatures) boundaries.push_back (event.bars);
    std::sort (boundaries.begin(), boundaries.end());
    boundaries.erase (std::unique (boundaries.begin(), boundaries.end(),
        [] (double a, double b) { return std::fabs (a - b) < 1.0e-9; }), boundaries.end());

    std::vector<Transport::TempoSegment> segments;
    for (const double bar : boundaries)
    {
        const auto sig = project.signatureAt (bar);
        const double seconds = project.secondsAtBars (bar);
        segments.push_back ({ (std::int64_t) std::ceil (seconds * rate - 1.0e-9), bar,
                              project.bpmAt (bar), sig.numerator, sig.denominator });
    }

    Transport transport;
    transport.sampleRate.store (rate);
    transport.publishTempoMap (segments);
    assert (transport.refreshAudioTempoMap());

    const std::int64_t beforeChange = transport.sampleAtBars (5.25);
    transport.updateMusicalPosition (beforeChange, rate);
    assert (std::abs (transport.currentBar.load() - 5.25) < 1.0e-5);
    assert (std::abs (transport.bpm.load() - 60.0) < 1.0e-9);
    assert (transport.beatsPerBar.load() == 7);
    assert (std::abs (transport.beatSamples.load() - rate * 0.5) < 1.0);
    assert (transport.nextTempoBoundaryAfter (beforeChange) == transport.sampleAtBars (5.5));

    const std::int64_t tempoChange = transport.sampleAtBars (5.5);
    assert (transport.beatKeyAtSample (tempoChange - 1, rate)
            == transport.beatKeyAtSample (tempoChange + 1, rate));

    const std::int64_t nextBeat = transport.sampleAtBars (5.0 + 4.0 / 7.0);
    assert (transport.beatKeyAtSample (nextBeat - 1, rate)
            != transport.beatKeyAtSample (nextBeat, rate));

    const std::int64_t afterChange = transport.sampleAtBars (5.75);
    transport.updateMusicalPosition (afterChange, rate);
    assert (std::abs (transport.currentBar.load() - 5.75) < 1.0e-5);
    assert (std::abs (transport.bpm.load() - 90.0) < 1.0e-9);
    assert (std::abs (transport.beatSamples.load() - rate / 3.0) < 1.0);

    std::cout << "OK — transport tempo/métrique temps réel, automation, frontières de temps.\n";
    return 0;
}
