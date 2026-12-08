#pragma once
#include <array>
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

/** How much a mix moves between plays on its own (chorus and LFOs that never play the same
    twice, random modulation, reverb that depends on what came before), learned from bars
    compared against bars that were themselves taken in from a play: a change has to be clearly
    more than this mix's own wobble, not just more than a typical mix's. */
class WobbleLearner
{
public:
    struct Limits { double meanDb = 0.0, maxDb = 0.0, lowDb = 0.0; };
    static constexpr int window = 48;    // the last comparisons it goes by
    static constexpr int enough = 8;     // before this many, BandChange's own limits
    /** A bar heard against one taken in from a play, in line, not just after a start. Returns
        false when it was left out (far more than the wobble so far: a real change). */
    bool add (const BandChange&);
    /** Against the loaded file or a bar taken from a play; right after the DAW started or jumped
        (tails still building up) twice as much. Never below BandChange's own limits. */
    Limits limits (bool againstAPlay, bool warming) const;
    bool changed (const BandChange& c, bool againstAPlay, bool warming) const
    {
        const auto l = limits (againstAPlay, warming);
        return c.meanDb > l.meanDb || c.maxDb > l.maxDb || c.lowMaxDb > l.lowDb;
    }
    int count() const noexcept { return (int) seen.size(); }
    void clear() { seen.clear(); next = 0; }
    /** Saved with the project, so a reopened project knows its mix. */
    juce::String toText() const;
    void fromText (const juce::String&);

private:
    std::vector<std::array<float, 3>> seen;   // mean, max, bass (a ring)
    size_t next = 0;
};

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
