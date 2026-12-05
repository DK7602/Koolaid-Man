#pragma once

#include "Model.h"

namespace km
{

/** Estimates the key of a piece of music.
    - A pitch-class profile ("chroma") is built from spectral peaks between 55 Hz and 2 kHz,
      leaving out peaks that are just overtones (3rd / 5th harmonics) of a lower note.
    - It's correlated with the Albrecht-Shanahan major and minor key profiles (from a corpus
      of real music) in all 12 transpositions.
    - Keys that share their notes (A minor / C major / E minor with an F#) are told apart by
      the note the bass keeps landing on, found by summing each bass note's harmonics. */
KeyInfo detectKey (const juce::AudioBuffer<float>& audio, double sampleRate);

} // namespace km
