#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_data_structures/juce_data_structures.h>
#include <array>
#include <map>
#include <memory>
#include <vector>

namespace km
{

//==============================================================================
/** The move types. One effect card exists per type; the stack can hold
    any number of instances in any order. */
enum class MoveType : int
{
    Reverse = 0,
    Chops,
    Stutter,
    Pitch,
    TapeStop,
    Filter,
    DrumMoves,
    Bass808,
    Hats,
    Atmos,
    // page 2: classic build & drop tools
    Riser,      // noise riser / uplifter into the drop
    RevCrash,   // reversed crash swelling into the drop
    Pump,       // sidechain pump
    Gap,        // the "breath" right before the drop
    Impact,     // hit + crash on the drop (plays after the drop)
    Boom,       // sub boom on the drop (plays after the drop)
    // page 3: fx moves
    DelayThrow, // tempo-synced echo throw / ping-pong build
    Bitcrush,   // bit depth / sample rate crush ramp
    Phaser,     // barber-pole rise, phaser sweep, flanger
    Width,      // stereo collapse to mono / widen
    Scratch,    // vinyl scratch, rewind, brake
    PreVerb,    // the drop's own downbeat, reverb-swelled in reverse into the drop
    // page 4: transition moves
    Downlifter,    // falling noise / sub drop after the seam
    FilterHandoff, // low-pass closes on the old section, high-pass opens on the new one
    BassSwap,      // clean low-end handoff on the seam (zero-phase crossover)
    EchoOut,       // the music stops and its last hit echoes on across the seam
    ReverseIn,     // the new section's first hit, reversed, sucking into the seam
    DrumFill,      // a real fill played with your own detected drums
    HalfTime,      // half-time / double-time / tape slow-down before the seam
    StopTime,      // everything cuts but one part right before the seam
    // page 5: pro fx
    VocalThrow,    // an echo / reverb throw on just the vocal's last word
    VocalChop,     // the last vocal word chopped and stuttered into the seam (vocal only)
    Radio,         // the music squeezed into a radio / telephone / megaphone, full again on the drop
    Freeze,        // one moment of sound held and stretched (spectral freeze) up to the seam
    Drive,         // warm saturation growing through the build, cut clean on the drop
    Resonator,     // a ringing tuned to the song's key, swelling into the drop
    NumTypes
};

constexpr int numMoveTypes = (int) MoveType::NumTypes;

/** TRANSITIONS: what a transition does to the song's energy. */
enum class TransitionKind : int { Up = 0, Down, Switch };
constexpr int numTransitionKinds = 3;

/** Moves that play after the drop (on the downbeat) rather than inside the build zone. */
inline bool playsAfterDrop (MoveType t) { return t == MoveType::Impact || t == MoveType::Boom || t == MoveType::Downlifter; }

/** OUT moves whose sound carries on past the seam (rendered after the drop as well). */
inline bool ringsPastSeam (MoveType t) { return t == MoveType::EchoOut || t == MoveType::VocalThrow || t == MoveType::Resonator; }

/** Moves that work on both sides of the seam: the end of the old section (OUT) and the
    start of the new one (IN). */
inline bool spansSeam (MoveType t) { return t == MoveType::FilterHandoff || t == MoveType::BassSwap; }

/** Moves that can play your own sample. */
inline bool moveTakesSample (MoveType t)
{
    return t == MoveType::Riser || t == MoveType::RevCrash || t == MoveType::Impact || t == MoveType::Boom || t == MoveType::Downlifter;
}

/** Moves that can also play on a transition's IN side (after the seam), mirrored. */
inline bool moveCanPlayIn (MoveType t)
{
    return t == MoveType::Filter || t == MoveType::Pump || t == MoveType::Bitcrush || t == MoveType::Phaser
        || t == MoveType::Width || t == MoveType::Atmos;
}
inline bool movePlaysIn (const struct Move&);

/** Moves that can follow a 16-step pattern. */
inline bool moveHasPattern (MoveType t) { return t == MoveType::Chops || t == MoveType::Stutter; }
constexpr int patternSteps = 16;

/** Which page of effect cards a move lives on: 0 main moves, 1 build & drop, 2 fx moves, 3 transition moves,
    5 pro fx (4 is the LIVE PADS page). */
inline int cardPage (MoveType t)
{
    if ((int) t >= (int) MoveType::VocalThrow) return 5;
    return (int) t >= (int) MoveType::Downlifter ? 3 : ((int) t >= (int) MoveType::DelayThrow ? 2 : ((int) t >= (int) MoveType::Riser ? 1 : 0));
}

//==============================================================================
/** Note divisions used by the card dropdowns. Values are in quarter-note beats
    for the fractions; the "bar" entries are resolved against the time signature. */
struct Division
{
    const char* label;      // shown on the card dropdown ("1/8")
    const char* longLabel;  // shown in the stack ("1/8")
    double wholeNotes;      // fraction of a whole note, or -n for n bars
};

const std::vector<Division>& divisions();
double divisionToBeats (int index, double beatsPerBar);

/** Moves whose second box is a length (rather than a rate), so it can also be set in seconds. */
bool moveHasLength (MoveType);
/** A move's length in beats: its note value, or its seconds at this tempo. */
double moveLengthBeats (const struct Move&, double beatsPerBar, double bpm);
/** "1/2 BAR", "2 BARS" or "1.5 SEC" style text for a move's length box. */
juce::String moveLengthText (const struct Move&, bool longForm);
/** The choices offered in seconds. */
const std::vector<float>& secondsChoices();

//==============================================================================
struct Move
{
    MoveType type = MoveType::Reverse;
    bool enabled = true;
    int division = 5;       // index into divisions()
    int semitones = -12;    // Pitch only
    float knob = 0.75f;     // main card knob (meaning depends on type)
    float knob2 = 0.5f;     // second knob (Filter resonance, Atmos mix)
    int mode = 0;           // variant (see modeNames)
    juce::uint32 seed = 1;
    int uid = 0;

    // Timeline: when customRegion is set, the move only works inside [regionStart, regionEnd),
    // in beats relative to the drop (so negative = before the drop). Otherwise it uses its
    // natural spot (see moveRegion()).
    bool customRegion = false;
    double regionStart = -4.0, regionEnd = 0.0;

    // Linked to the Tension macro: fades in along the tension curve and follows the Tension knob
    bool tensionLink = false;
    bool locked = false;          // ROLL keeps locked moves

    // Chops / Stutter step pattern: 16 steps of the move's division, on the song's grid,
    // repeating (bit k = step k + 1). Off = the move's built-in rhythm.
    bool patternOn = false;
    juce::uint32 pattern = 0xffffu;

    // Riser / Reverse Crash / Impact / Sub Boom: your own sample instead of the built-in sound.
    // The audio lives in DropModel::samples (and in the project); presets keep the file path.
    juce::String sampleId, sampleName, samplePath;
    bool hasSample() const { return sampleId.isNotEmpty(); }

    // Length in seconds instead of note values (tempo-free), for moves with a length
    bool inSeconds = false;
    float seconds = 2.0f;

    // Transitions: play on the IN side (after the seam, on the new section) instead of the OUT
    // side. The move's ramp is mirrored: full strength at the seam, fading out across IN.
    bool onIn = false;

    // Impact / Sub Boom / Downlifter: the song keeps its full volume under the hit (a hit that
    // would go over is turned down instead of the song with it, so a vocal on the downbeat stays on top).
    bool keepSong = false;

    // How the move ramps over its time (see curveNames()); 0 = the move's own shape.
    int curve = 0;
    std::array<float, 16> curvePoints { 0.0f, 0.0667f, 0.1333f, 0.2f, 0.2667f, 0.3333f, 0.4f, 0.4667f,
                                        0.5333f, 0.6f, 0.6667f, 0.7333f, 0.8f, 0.8667f, 0.9333f, 1.0f };   // Custom

    juce::String stackLabel() const;
    juce::ValueTree toTree() const;
    static Move fromTree (const juce::ValueTree&);

    bool operator== (const Move& o) const;
};

inline bool movePlaysIn (const Move& m) { return m.onIn && moveCanPlayIn (m.type) && ! (m.type == MoveType::Atmos && m.mode == 6); }   // (a reverse swell only builds into something)
/** IN moves are released back to the untouched audio across the IN part (full at the seam).
    Filter sweeps already end fully open, so they don't need it; nor do the seam moves,
    which shape their own IN half. */
inline bool inMoveNeedsRelease (const Move& m) { return ! (m.type == MoveType::Filter && m.mode <= 1) && ! spansSeam (m.type); }
/** Does this move work on the IN part (after the seam)? */
inline bool usesInPart (const Move& m)
{
    return movePlaysIn (m) || (m.type == MoveType::FilterHandoff && m.mode != 2) || (m.type == MoveType::BassSwap && m.mode != 0);
}
/** Does this move work on the OUT part (before the seam)? */
inline bool usesOutPart (const Move& m)
{
    return ! playsAfterDrop (m.type) && ! movePlaysIn (m) && ! (m.type == MoveType::BassSwap && m.mode == 1);
}

const char* typeName (MoveType);              // "Reverse"
const char* cardTitle (MoveType);             // "REVERSE"
juce::StringArray modeNames (MoveType);       // variant names for the stack menu
juce::String knobName (MoveType, int which);  // "Mix", "Depth"...
juce::String knobValueText (const Move&, int which);
double bassSwapCrossover (float knob);        // Bass Swap's crossover (Hz)
Move defaultMove (MoveType);
int canonicalOrder (MoveType);                // used when Roll / power adds moves

const juce::StringArray& atmosTypeNames();    // the seven reverbs

enum CurveShape { curveAuto = 0, curveLinear, curveEaseIn, curveEaseOut, curveS, curveLate, curveSteps, curveCustom,
                  curveFall, curveDip,   // (added later, so they come after Custom in saved projects)
                  numCurveShapes };
/** The shapes in menu order (Custom last). */
const std::vector<int>& curveMenuOrder();
const juce::StringArray& curveNames();
/** Does this move ramp over time (so its curve matters)? */
bool moveHasRamp (const Move&);
/** The ramp value (0..1) at position t (0..1); 'autoPow' is the move's own shape (t^autoPow). */
double shapeCurve (const Move&, double t, double autoPow);

//==============================================================================
/** Sample ranges [start, end), sorted and not overlapping. */
using Spans = std::vector<std::pair<juce::int64, juce::int64>>;
void addSpan (Spans&, juce::int64 start, juce::int64 end);
/** How many samples of [start, end) the spans cover. */
juce::int64 spanOverlap (const Spans&, juce::int64 start, juce::int64 end) noexcept;
/** The spans moved by 'by' samples (and scaled by 'scale' first), kept within [0, length). */
Spans movedSpans (const Spans&, juce::int64 by, juce::int64 length, double scale = 1.0);
/** "a:b;c:d" and back (saved with the project). */
juce::String spansToText (const Spans&);
Spans spansFromText (const juce::String&);

struct ClipData
{
    juce::AudioBuffer<float> audio;   // at engineRate
    double sampleRate = 48000.0;
    juce::String name;

    // FOLLOW MIX keeps the song up to date by patching the bars that changed into a new copy.
    // Copies patched from one another share a lineage, and each knows which samples every
    // patch changed, so renders and analysis of the parts that didn't change can be reused.
    juce::uint64 lineage = 0;         // 0 = none
    int version = 0;
    struct Patch { int version = 0; juce::int64 start = 0, end = 0; };
    std::vector<Patch> patches;       // the lineage's patches so far (oldest first, the last 256)
    Spans fromPlays;                  // every part taken in from a play (kept with the project, unlike patches)
    /** True when samples [start, end) are the same here as in 'older' (an earlier copy). */
    bool sameRangeAs (const ClipData& older, juce::int64 start, juce::int64 end) const;
};
/** A fresh lineage id for a clip made from a file / capture. */
juce::uint64 newClipLineage();
using ClipPtr = std::shared_ptr<const ClipData>;

//==============================================================================
struct DrumHits
{
    bool found = false;
    float confidence = 0.0f;               // 0..1, drives the meters
    std::vector<juce::int64> onsets;       // sample positions in the analysed clip
    juce::AudioBuffer<float> oneShot;      // extracted hit
    float pitchHz = 0.0f;                  // 808 fundamental (808 only)
};

/** The song's key (from detectKey). tonic: 0 = C ... 11 = B. */
struct KeyInfo
{
    bool found = false;
    int tonic = 0;
    bool minor = false;
    float confidence = 0.0f;
};

juce::String keyName (int tonic, bool minor);          // "F# minor"
juce::String keyShortName (int tonic, bool minor);     // "F#m"
/** Frequency of pitch class 'tonic' in the octave [lowHz, 2 * lowHz). */
double pitchClassHz (int tonic, double lowHz);

/** SECTION MAP: the song's parts, found from the audio (bar-aligned). */
// (new labels go on the end: projects store the number)
enum class SectionLabel : int { Intro = 0, Verse, Build, Drop, Break, Outro, Part, Chorus, PreChorus, Hook, Bridge, Interlude, Solo };
constexpr int numSectionLabels = 13;
juce::StringArray sectionLabelNames();     // "INTRO", "VERSE", ...
/** The labels in the order they're offered (roughly the order they come in a song). */
const std::vector<SectionLabel>& sectionLabelMenuOrder();
/** Where a song peaks (DROP, CHORUS, HOOK): a transition into one goes UP, out of one DOWN. */
bool isPeakSection (SectionLabel) noexcept;

struct Section
{
    double start = 0.0, end = 0.0;   // beats from clip start
    SectionLabel label = SectionLabel::Part;
    juce::String name;               // your own name for it ("VERSE 2"); empty: the label's
    float energyDb = -100.0f;        // loudness (RMS, dB)
    float density = 0.0f;            // drum hits per bar
};
/** What a part is called on screen: your name for it, or its label. */
juce::String sectionDisplayName (const Section&);

/** What a transition from one section to the next most likely is (by the energy change). */
TransitionKind suggestTransitionKind (const Section& from, const Section& to);

/** Drum hits known in advance (a song from Song Savant: its map says where every hit is), in
    quarter-note beats from the clip's start. The drum moves use them instead of the detector's. */
struct KnownHits
{
    std::vector<double> kick, snare, hat, bass808;
    bool empty() const noexcept { return kick.empty() && snare.empty() && hat.empty() && bass808.empty(); }
    bool operator== (const KnownHits& o) const { return kick == o.kick && snare == o.snare && hat == o.hat && bass808 == o.bass808; }
    juce::String toText() const;                    // saved with the project
    static std::shared_ptr<const KnownHits> fromText (const juce::String&);
};
using KnownHitsPtr = std::shared_ptr<const KnownHits>;

struct DrumAnalysis
{
    DrumHits snare, bass, hats;
    bool fromDrumStem = false;
    KeyInfo key;                 // always from the music (AUDIO 1)
    std::vector<Section> sections;   // always from the music (AUDIO 1)
};
using AnalysisPtr = std::shared_ptr<const DrumAnalysis>;

//==============================================================================
enum class PlaybackMode : int { PreDrop = 0, FullClip, IntoDrop, Original };
enum class ExportRange : int { FullClip = 0, BuildZone, ZoneToEnd, FxLayer, Stems,
                               Transition,        // just the edited transition: OUT, the seam and IN (and any hits ringing on)
                               TransitionStems }; // the same as music + fx stems
constexpr int numExportRanges = 7;
enum class ExportFormat : int { Wav16 = 0, Wav24, Wav32f, Aiff24 };

juce::StringArray playbackModeNames();
juce::StringArray exportFormatNames();

//==============================================================================
juce::StringArray transitionKindNames();     // "UP (BUILD INTO)", ...
juce::String transitionKindShort (TransitionKind);   // "UP"

/** One transition in the song: the OUT part [zoneStart, zoneEnd) at the end of the old
    section, the SEAM at zoneEnd (the bar line where the new section starts), and the IN part
    [zoneEnd, zoneEnd + inBeats) at the start of the new one. A drop is an Up transition. */
struct Transition
{
    int id = 1;
    TransitionKind kind = TransitionKind::Up;
    double zoneStart = 16.0, zoneEnd = 32.0;   // quarter-note beats from clip start
    double inBeats = 0.0;
    std::vector<Move> moves;
    Move tension = [] { Move t; t.curve = curveS; return t; }();
    juce::String presetName = "Big Drop Energy";
    bool presetDirty = true;

    double endBeats() const { return zoneEnd + inBeats; }
    juce::ValueTree toTree() const;
    static Transition fromTree (const juce::ValueTree&);
    bool operator== (const Transition&) const;   // the sound only (not the preset name)
};

/** Keeps a transition inside the clip (clipBeats long) and clear of the song's other
    transitions: its OUT part starts after the previous one's IN part ends, and its IN part
    ends before the next one's OUT part starts. */
void fitTransition (double& zoneStart, double& zoneEnd, double& inBeats, const std::vector<Transition>& others, double clipBeats);

/** SONG B: a second song (or beat) the song switches into at one transition's seam:
    tempo- and (optionally) key-matched, loudness-matched, cut in on the seam or mixed in
    under the transition's OUT part. */
struct SongB
{
    ClipPtr clip;                 // at the engine's sample rate, as loaded
    double bpm = 0.0;             // its own tempo (0 = the same as the song's)
    int semitones = 0;            // key shift
    bool autoGain = true;         // match its loudness to the song's
    float gainDb = 0.0f;          // on top of that
    double startBeat = 0.0;       // which beat of B lands on the seam (in B's own beats)
    int blend = 0;                // 0 = cut on the seam, 1 = mix in under the OUT part
    int atTransition = 0;         // the transition (id) that switches into B (0 = none)

    bool active() const { return clip != nullptr && atTransition != 0; }
    bool sameSound (const SongB& o) const
    {
        return clip == o.clip && bpm == o.bpm && semitones == o.semitones && autoGain == o.autoGain && gainDb == o.gainDb
            && startBeat == o.startBeat && blend == o.blend && atTransition == o.atTransition;
    }
};

/** Everything the renderer needs. Copied by value onto the render thread
    (audio is shared through shared_ptr). */
/** A point where the song's tempo changes: from 'beat' (quarter notes from the clip's start) on,
    it runs at 'bpm'. */
struct TempoChange
{
    double beat = 0.0, bpm = 120.0;
    bool operator== (const TempoChange& o) const noexcept { return beat == o.beat && bpm == o.bpm; }
    bool operator!= (const TempoChange& o) const noexcept { return ! operator== (o); }
};
/** Seconds from the clip's start to 'beat', for a song starting at 'bpm' with these changes. */
double tempoSecondsAt (double bpm, const std::vector<TempoChange>&, double beat) noexcept;
/** The beat at 'seconds' from the clip's start. */
double tempoBeatAtSeconds (double bpm, const std::vector<TempoChange>&, double seconds) noexcept;

/** Where, between two audio blocks, the tempo changed: the first block started at beat p0 at bpm0,
    the next one, 'seconds' later, at beat p1 at bpm1. Snapped to the nearest 1/16 when one is
    that close (tempo-track points sit on the grid). */
double tempoChangePoint (double p0, double p1, double bpm0, double bpm1, double seconds) noexcept;

/** Where a tempo change lies, measured over more than the two audio blocks around it. Some DAWs
    tell the new tempo a block or more after their position started moving at it, or move the
    position at the change in a way two blocks can't explain: a change put a 1/16 off makes
    everything after it a few milliseconds out. What the transport did from the last block that
    ran evenly before the change to blocks well after it says where the change really is, so a
    change is held back until then (about 0.2 s). Fed block by block on the audio thread. */
class TempoChangeRefiner
{
public:
    struct Change { double beat = -1.0, bpm = 0.0; bool valid() const noexcept { return beat >= 0.0; } };
    /** Playing starts (or jumps) here. */
    void start (double ppq, double bpm) noexcept;
    /** The next block starts at 'ppq' with 'bpm'; the block before it lasted 'seconds'. 'found' is
        where a change between the two was put (< 0: the tempo didn't change). Returns a change
        that's now settled, with where it really is. */
    Change next (double ppq, double bpm, double seconds, double found) noexcept;
    /** The change still being measured (playing stopped or jumped), where it was first put. */
    Change flush() noexcept;
    bool holding() const noexcept { return pendingAt >= 0.0; }

private:
    double lastPpq = 0.0, lastBpm = 0.0;
    double anchorPpq = 0.0, anchorBpm = 0.0, sinceAnchor = 0.0;   // where the transport last ran evenly
    double pendingAt = -1.0, pendingFrom = 0.0, pendingTo = 0.0, pendingAfter = 0.0;
    int evenSince = 0;
    // Earlier places it ran evenly (one every 50 ms or so, since the last change, at most about
    // 1.5 s back). A change is measured from the oldest: a DAW can report a change late and run
    // on at the old tempo for a moment before putting its position right (Cubase does), and
    // only the time from well before the change to well after it tells where it really is.
    struct Anchor { double ppq = 0.0, bpm = 0.0, at = 0.0; };
    static constexpr int ringSize = 32;
    std::array<Anchor, ringSize> ring {};
    int ringStart = 0, ringCount = 0;
    double clock = 0.0;   // seconds played since start()
    void remember (double ppq, double bpm) noexcept;
    void forgetEarlier() noexcept { ringStart = ringCount = 0; }
};

/** What one stretch of playback heard of the DAW's tempo track: from beat 'from' to 'to', starting at
    'startBpm', with these changes along the way (beats on the DAW's timeline, in quarter notes). */
struct TempoPass
{
    double from = 0.0, to = 0.0, startBpm = 0.0;
    std::vector<TempoChange> changes;
    bool open = false;   // still playing
    // The DAW's position in samples says its tempo has been 'startBpm' all the way from its start
    // (where it was in samples is where it would be at that tempo): heard from there, as it were.
    bool sameFromStart = false;
};

/** Builds TempoPasses from what the audio thread reports, block by block (message thread). */
class TempoLearner
{
public:
    void start (double ppq, double bpm, bool sameFromStart = false);
    void progress (double ppq, double bpm);
    void change (double ppq, double bpm);
    void end (double ppq);
    /** Forget the stretch being heard (the transport jumped, or messages were lost). */
    void reset() { if (pass.open) end (pass.to); }

    bool hasPass() const noexcept { return started; }
    const TempoPass& current() const noexcept { return pass; }   // the latest stretch (maybe still playing)
    /** True once after the pass changed. */
    bool takeChanged() noexcept { const bool c = changed; changed = false; return c; }

private:
    TempoPass pass;
    bool started = false, changed = false;
};

/** Merges a pass, moved to clip beats, into a song's tempo (bpm at the clip's start + changes).
    Inside [pass.from, pass.to] what was heard replaces the map (from the song's start when the
    pass is 'sameFromStart'); before it the map stays; after it the tempo heard last carries on up
    to the map's next change. A pass that starts mid-song at another tempo is that tempo from
    there on, not the whole song's: the song may have a change before it that wasn't heard yet.
    Returns true when the map changed. */
bool mergeTempoPass (double& bpm, std::vector<TempoChange>& changes, const TempoPass& clipPass, double clipBeats);

/** The DAW's tempo at one point (stopped). It updates the stretch between the changes it falls in;
    with no changes known, at the song's start (or 'sameFromStart') it's the whole song's tempo,
    further in it's the tempo from there on. Returns true when the map changed. */
bool mergeTempoPoint (double& bpm, std::vector<TempoChange>& changes, double beat, double hostBpm, bool sameFromStart = false);

struct DropModel
{
    ClipPtr music;       // AUDIO 1
    ClipPtr drums;       // AUDIO 2 (optional drum/808 stem)
    std::map<juce::String, ClipPtr> samples;   // your own riser / impact samples, by Move::sampleId

    double bpm = 130.0;              // the tempo at the clip's start
    bool tempoSync = true;

    // A tempo that changes along the song (your DAW's tempo track, learned as it plays): from
    // each change's beat on, the song runs at that change's tempo. Empty = 'bpm' all the way.
    // Beats are quarter notes from the clip's start, like every other position here.
    using TempoChange = km::TempoChange;
    std::vector<TempoChange> tempoChanges;   // sorted by beat, every beat > 0
    int tsNum = 4, tsDen = 4;
    int clipStartBar = 1;            // session bar where the clip starts (as your DAW numbers it)
    int firstBar = 1;                // the number your DAW gives the project's very first bar:
                                     // 1 in Cubase by default, 0 in a project counted from 0

    double zoneStart = 16.0;         // quarter-note beats from clip start
    double zoneEnd = 32.0;           // the drop

    std::vector<Move> moves;
    std::array<Move, numMoveTypes> templates;   // card values when no instance exists

    // TRANSITIONS: the fields above (zoneStart / zoneEnd / moves / tension) and these describe
    // the transition being edited; the song's other transitions wait in 'others'.
    TransitionKind kind = TransitionKind::Up;
    double inBeats = 0.0;            // IN part: beats after the seam (the drop)
    int transitionId = 1;
    std::vector<Transition> others;
    SongB songB;

    float sens808 = 0.55f, sensHats = 0.55f, sensSnare = 0.55f;
    KnownHitsPtr knownHits;      // a song from Song Savant: where its drums hit (no detection)
    int keyMode = -1;            // -1 auto (detected), -2 off (don't tune), 0..23 = tonic + 12 * minor

    // Tension macro: how linked moves come in across the build (curve over the zone)
    Move tension = [] { Move t; t.curve = curveS; return t; }();   // only curve / curvePoints are used
    bool anyTensionLinks() const { for (auto& m : moves) if (m.enabled && m.tensionLink) return true; return false; }

    /** The key used for tuning, or found == false when tuning is off / unknown. */
    KeyInfo effectiveKey (const KeyInfo& detected) const
    {
        if (keyMode == -2) return {};
        if (keyMode >= 0) { KeyInfo k; k.found = true; k.tonic = keyMode % 12; k.minor = keyMode >= 12; k.confidence = 1.0f; return k; }
        return detected;
    }
    int analysisRequest = 0;         // bump to force re-analysis

    double beatsPerBar() const noexcept { return tsNum * 4.0 / tsDen; }
    /** Samples per beat at the clip's start (the whole song when the tempo never changes). */
    double samplesPerBeat (double sr) const noexcept { return sr * 60.0 / bpm; }
    double clipLengthBeats() const;  // music clip length in beats

    // ---- positions on a song whose tempo may change
    bool hasTempoChanges() const noexcept { return ! tempoChanges.empty(); }
    double bpmAt (double beat) const noexcept;                   // the tempo at a beat
    double secondsAt (double beat) const noexcept;               // seconds from the clip's start
    double beatAtSeconds (double seconds) const noexcept;
    double beatToSample (double beat, double sr) const noexcept
    {
        return tempoChanges.empty() ? beat * samplesPerBeat (sr) : secondsAt (beat) * sr;
    }
    double sampleToBeat (double sample, double sr) const noexcept
    {
        return tempoChanges.empty() ? sample / samplesPerBeat (sr) : beatAtSeconds (sample / sr);
    }
    double samplesPerBeatAt (double beat, double sr) const noexcept { return sr * 60.0 / bpmAt (beat); }
    /** Average samples per beat over [a, b): exact for lengths (a span of beats lasts this x its length). */
    double samplesPerBeatOver (double a, double b, double sr) const noexcept;
    /** The OUT part's tempo (its average when the tempo changes inside it). */
    double zoneBpm() const noexcept { return 60.0 * 48000.0 / samplesPerBeatOver (zoneStart, zoneEnd, 48000.0); }
    /** The tempo for display: "148" or "148>136" when it changes. */
    juce::String tempoText() const;
};

juce::String formatBarPosition (double beatsFromClipStart, const DropModel&, bool withSixteenths = true);
juce::String formatLength (double beats, double beatsPerBar);
/** A small offset in words: "1 beat (405 ms)", "half a beat (203 ms)", "0.3 beats (120 ms)",
    "12 ms" (the size only: say yourself whether it's earlier or later). */
juce::String describeOffset (double beats, double seconds);
/** Reads a position typed the way formatBarPosition shows it - "139", "139.3" or "139.3.2"
    (spaces or colons work too) - as beats from the clip's start. False if it isn't one. */
bool parseBarPosition (const juce::String& text, const DropModel&, double& beatsFromClipStart);

} // namespace km
