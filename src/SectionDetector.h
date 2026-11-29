#pragma once

#include "Model.h"

namespace km
{

/** SECTION MAP: splits a song into its parts (intro, verse, build, drop, break, outro) on
    bar lines, from how its sound, harmony, loudness and drums change from bar to bar.
    'drums' (optional) adds the detected hits per bar. */
std::vector<Section> detectSections (const juce::AudioBuffer<float>& audio, double sampleRate, double samplesPerBeat,
                                     double beatsPerBar, const DrumAnalysis* drums);

} // namespace km
