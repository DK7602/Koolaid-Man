#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <algorithm>

namespace km
{
/** The sounds Koolaid Man makes itself: crashes, impacts, risers, downlifters, sub booms and
    the drums it plays when the track has none of its own to borrow.

    Each one is built in layers the way a sound designer would stack them (a transient, a
    tuned body, a sub, an air / noise layer), and every pitched part sits on the song's key:
    the impact's body and sub land on the root, a crash's bell rings the key's chord, a riser's
    noise sings the chord as its sweep passes through it, the snare is tuned to the key. When
    the key isn't known the pitched parts fall back to neutral, fixed tunings. */
namespace sfx
{
    using Buffer = juce::AudioBuffer<float>;

    /** The song's key. tonic < 0 = unknown. */
    struct Key
    {
        int tonic = -1;      // pitch class 0..11 (C = 0)
        bool minor = false;

        bool known() const { return tonic >= 0; }
        /** The root in [lowHz, 2 lowHz), or fallbackHz when the key is unknown. */
        double rootHz (double lowHz, double fallbackHz) const;
        /** The chord's third in semitones: 3 in a minor key, 4 in a major one. */
        int third() const { return minor ? 3 : 4; }
    };

    /** freq x 2^(semitones/12) */
    double interval (double hz, double semitones);

    struct CrashSettings
    {
        double decaySeconds = 2.0;
        double brightness = 0.6;   // 0 dark .. 1 bright
        double size = 1.0;         // 0.6 splash .. 1.4 big crash (lower bell, longer bloom)
    };

    /** A crash cymbal: stick transient, a dense bank of ringing metal modes, a bell tuned to the
        key's chord, and a noise wash that blooms and darkens as it decays. Stereo, peak 0.9. */
    Buffer crash (double sampleRate, int length, const CrashSettings&, const Key&, juce::uint32 seed);

    /** The drop hit. 'dry' is the hit; 'send' is the part that should go to the reverb (no sub). */
    struct Hit { Buffer dry, send; };
    /** mode 0 = hit + crash, 1 = hit only, 2 = crash + downlifter. */
    Hit impact (double sampleRate, int length, int mode, const Key&, juce::uint32 seed);

    /** Sub boom on the drop (0 deep, 1 punchy, 2 long dive), gliding down onto the root. Mono in 2 channels. */
    Buffer subBoom (double sampleRate, int length, int mode, const Key&);

    /** A riser before the drop, without its level curve (the caller shapes it).
        mode 0 = noise sweep, 1 = uplifter, 2 = snare wash.
        sixteenth: a 1/16 note in samples; gridOffset: where the buffer starts, in samples,
        measured from any 1/16 line of the song (snare wash hits land on the grid). */
    Buffer riser (double sampleRate, int length, int mode, const Key&, juce::uint32 seed,
                  double sixteenth, double gridOffset);

    /** A downlifter after the drop, without its level curve. mode 0 = noise fall, 1 = sub drop, 2 = both. */
    Buffer downlifter (double sampleRate, int length, int mode, const Key&, juce::uint32 seed);

    /** One-shot drums, used when the track has no drums of its own to borrow. */
    Buffer snare (double sampleRate, const Key&);
    Buffer hat (double sampleRate, bool open);
    Buffer kick (double sampleRate, const Key&);
    /** A tom at a given pitch. */
    Buffer tom (double sampleRate, double hz);
    /** Four tom pitches for a fill going round the kit, high to low (on the key's chord when it's known). */
    std::array<double, 4> tomPitches (const Key&);
}
}
