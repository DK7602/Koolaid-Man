#pragma once

#include "Model.h"

namespace km
{

/** Finds the snare, 808/kick and hi-hats in a piece of audio (a full two-track
    mix or a drum stem). Works on band-split onset detection, then scores the
    candidates (snares prefer backbeats, 808s need low-end sustain, hats need
    short bright decays) and extracts the best hit of each as a one-shot.
    samplesPerBeat is the tempo at the start; tempoChanges (optional) are the song's later tempo
    changes, so the beat grid follows a DAW tempo track. */
DrumAnalysis analyseDrums (const juce::AudioBuffer<float>& audio, double sampleRate,
                           double samplesPerBeat, double beatsPerBar,
                           float sensSnare, float sens808, float sensHats,
                           const std::vector<TempoChange>* tempoChanges = nullptr);

/** A song whose hits are known (Song Savant's map): the hits found are replaced by these (the
    one-shots found are kept). 'song' gives the tempo map; sampleRate is the analysed clip's. */
void useKnownHits (DrumAnalysis&, const KnownHits&, const DropModel& song, double sampleRate);

/** Fallback one-shots used when a drum was not found. */
juce::AudioBuffer<float> synthSnare (double sampleRate);
juce::AudioBuffer<float> synthHat (double sampleRate, bool open);

} // namespace km
