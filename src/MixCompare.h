#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <utility>
#include <vector>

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
    double maxDb = 0.0, meanDb = 0.0;   // the bands from 126 Hz up
    double lowMaxDb = 0.0;              // the bass bands (below 126 Hz), on their own
    int band = -1;                      // the band that moved most (any band)
    /** A real change: on average the bands moved 0.3 dB (a 1 dB change moves them all 1 dB), or
        one band moved 1.2 dB (an EQ move, a part muted). Measured wobble: 0.16 / 0.86 dB at most.
        The bass bands are a bin or two wide, and a kick and a bass on the same notes add up
        differently whenever their phases differ (a synth's free-running oscillator), so they're
        left out of the average and allowed 3 dB. */
    bool changed() const noexcept { return meanDb > 0.3 || maxDb > 1.2 || lowMaxDb > 3.0; }
    /** Against a copy that was itself taken in from a play (or right after the DAW started or
        jumped, before reverb and delay tails have built up): what a mix whose effects never play
        the same twice moves between plays isn't a change. A 1 dB change on a whole bar still is. */
    bool changedLoosely() const noexcept { return meanDb > 0.8 || maxDb > 3.0 || lowMaxDb > 6.0; }
};
BandChange bandChange (const float* const* heard, const float* const* song, int numChannels, int numSamples, double sampleRate, double floorDb = -40.0);

/** FOLLOW MIX: where in Koolaid Man's copy of the song is what came in?
    The normalised cross-correlation (1 = the same audio, 0 = nothing alike) of 'heard'
    (numSamples long) with the song around 'at' (where it should be), for every lag from -maxLag
    to +maxLag samples, measured every 'step' samples on the channels summed and averaged over
    'step' samples (fast, and the music's low end is what lines up). c[i] is at lag lagOf (i):
    > 0 = the song has it later than where it was heard. */
struct LagCurve
{
    int step = 8, half = 0;
    std::vector<float> c;
    int lagOf (int i) const noexcept { return (i - half) * step; }
    int size() const noexcept { return (int) c.size(); }
};
LagCurve lagCurve (const float* const* heard, int numHeardChannels, int numSamples,
                   const float* const* song, int numSongChannels, juce::int64 songLength,
                   juce::int64 at, int maxLag, int step = 8);

/** The lag within 'radius' samples of 'around' where 'heard' matches the song best, sample by
    sample: { lag, normalised correlation }. */
std::pair<int, double> refineLag (const float* const* heard, int numHeardChannels, int numSamples,
                                  const float* const* song, int numSongChannels, juce::int64 songLength,
                                  juce::int64 at, int around, int radius);
}
