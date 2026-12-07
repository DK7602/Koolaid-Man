#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

namespace km
{
/** FOLLOW MIX: did the sound of a bar change, as the ear hears it?

    The level of each half-octave band over the whole stretch is compared. Phase, tiny timing
    differences and the wobble of effects that never play back the same twice (modulated reverb
    and chorus, tape and analog emulations, random LFOs, round-robin samples) hardly move these;
    a change of level, EQ, a part or the master does.
    'maxDb' is the band that moved most (bands more than 'floorDb' below the loudest are left out),
    'meanDb' the average over the bands. */
struct BandChange
{
    double maxDb = 0.0, meanDb = 0.0;
    int band = -1;
    /** A real change: on average the bands moved 0.3 dB (a 1 dB change moves them all 1 dB), or
        one band moved 1.2 dB (an EQ move, a part muted). Measured wobble: 0.16 / 0.86 dB at most. */
    bool changed() const noexcept { return meanDb > 0.3 || maxDb > 1.2; }
};
BandChange bandChange (const float* const* heard, const float* const* song, int numChannels, int numSamples, double sampleRate, double floorDb = -40.0);
}
