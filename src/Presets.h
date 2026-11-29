#pragma once

#include "Model.h"
#include <functional>

namespace km
{

struct Preset
{
    juce::String name;
    std::vector<Move> moves;
    bool factory = true;
    juce::File file;   // user presets only
    juce::String genre = "Classic";
};

/** Genres, in browser order (factory presets and ROLL styles). */
const juce::StringArray& presetGenres();
/** ROLL styles: "Any" followed by the genres (minus "Classic"). */
const juce::StringArray& rollStyleNames();

std::vector<Preset> factoryPresets();

juce::File userPresetFolder();
juce::File exportFolder();
std::vector<Preset> loadUserPresets();
bool saveUserPreset (const juce::String& name, const std::vector<Move>& moves);

juce::ValueTree movesToTree (const std::vector<Move>&);
std::vector<Move> movesFromTree (const juce::ValueTree&);

/** TRANSITIONS: a sensible starting stack for a new transition of this kind. */
std::vector<Move> defaultTransitionMoves (TransitionKind);
/** The OUT and IN lengths (beats) a new transition of this kind starts with. */
double defaultOutBeats (TransitionKind, double beatsPerBar);
double defaultInBeats (TransitionKind, double beatsPerBar);

/** TRANSITIONS: a ready-made transition (a kind, how long its OUT and IN parts are, its moves). */
struct TransitionTemplate
{
    juce::String name, genre;
    TransitionKind kind = TransitionKind::Up;
    double outBars = 4.0, inBars = 0.0;
    std::vector<Move> moves;
    juce::String description;
};
const std::vector<TransitionTemplate>& transitionTemplates();
const juce::StringArray& transitionGenres();

/** VARIATION: the same moves with fresh settings (amounts, variations, lengths, randomness).
    Locked moves keep theirs. */
std::vector<Move> varyMoves (const std::vector<Move>&, juce::Random&);

/** ROLL: a fresh, musically sensible stack. */
std::vector<Move> rollMoves (juce::Random& rng, bool haveDrums, int style = 0);

} // namespace km
