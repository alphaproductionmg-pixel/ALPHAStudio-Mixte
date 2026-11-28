#include "Engines/ALPHA-Studio/Source/AlphaProjectCore.h"
#include "Engines/ALPHA-Studio/Source/TempoTransport.h"

#include <cassert>
#include <cmath>
#include <iostream>

int main()
{
    constexpr double rate = 48000.0;
    alpha::ProjectState project;
    project.tempoMode = "track";
    project.tempoEvents = { { 1.0, 120.0 }, { 5.0, 60.0 }, { 5.5, 90.0 } };
    project.signatures = { { 1.0, 4, 4 }, { 4.0, 7, 8 } };

    const auto segments = alpha::buildTempoSegments (project, rate);
    assert (segments.size() == 4);
    project.tempoMode = "fixed";
    project.fixedTempo = 100.0;
    const auto fixedSegments = alpha::buildTempoSegments (project, rate);
    assert (fixedSegments.size() == 2); // les événements Track sont conservés mais inactifs
    assert (std::abs (fixedSegments[0].bpm - 100.0) < 1.0e-9);
    project.tempoMode = "track";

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
