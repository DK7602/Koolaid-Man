#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Model.h"
#include "DropRenderer.h"
#include "Presets.h"
#include "LiveEngine.h"
#include <optional>
#include <limits>
#include "MixCompare.h"
#include "SongSavantLink.h"

/** Raw audio as it was loaded (at its own sample rate). */
struct SourceAudio
{
    juce::AudioBuffer<float> audio;
    double sampleRate = 48000.0;
    juce::String name;
    km::Spans fromPlays;   // FOLLOW MIX: the parts taken in from a play (see ClipData)
};
using SourcePtr = std::shared_ptr<const SourceAudio>;

/** The part of the session that undo/redo and A/B compare work on. */
struct EditState
{
    std::vector<km::Move> moves;
    std::array<km::Move, km::numMoveTypes> templates;
    double zoneStart = 0.0, zoneEnd = 0.0;
    float sens808 = 0.55f, sensHats = 0.55f;
    km::Move tension;
    juce::String presetName;
    bool presetDirty = false;
    // TRANSITIONS (the edited one's kind / IN length, and the song's other transitions)
    km::TransitionKind kind = km::TransitionKind::Up;
    double inBeats = 0.0;
    int transitionId = 1;
    std::vector<km::Transition> others;

    bool sameEdit (const EditState& o) const;   // ignores the preset name / dirty flag
};

/** UI / session settings that are saved with the project. */
struct SessionSettings
{
    juce::String presetName = "Big Drop Energy";
    bool presetDirty = true;
    km::PlaybackMode playbackMode = km::PlaybackMode::PreDrop;
    bool loop = true;
    bool previewReplaces = true;   // in-sync preview replaces the track audio (vs. layering)
    km::ExportRange exportRange = km::ExportRange::FullClip;
    km::ExportFormat exportFormat = km::ExportFormat::Wav24;
    float uiScale = 0.72f;
    int activeTab = 0;             // 0 music, 1 drums, 2 fx layer, 3 timeline, 4 transitions
    int snap = 1;                  // 0 bar, 1 beat, 2 sixteenth
    int rollStyle = 0;             // ROLL style: index into km::rollStyleNames() (0 = any)
    bool followMix = false;        // FOLLOW MIX: keep the song up to date from what the DAW plays into it
    bool transitionsWhileRecording = false;   // while the DAW records: play the transitions (or step aside)
};

class KoolaidProcessor : public juce::AudioProcessor,
                         private juce::AsyncUpdater,
                         private juce::Timer
{
public:
    KoolaidProcessor();
    ~KoolaidProcessor() override;
    int getInstanceId() const { return instanceId; }   // for the diagnostic log

    //==========================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Koolaid Man"; }
    bool acceptsMidi() const override { return true; }   // LIVE PADS: notes C1-D#2 hold the pads, controllers turn the knobs
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //========================================================================== model (message thread)
    km::DropModel& getModel() { return model; }
    SessionSettings& getSettings() { return settings; }

    /** Call after editing the model. Re-renders and marks the preset modified. */
    void modelChanged (bool markPresetDirty = true);

    /** LIVE PADS: hold / release a pad from the UI (drives the pad's automatable parameter,
        so a DAW in write mode records the performance). */
    void setLivePad (int pad, bool down);
    bool isLivePadHeld (int pad) const;

    /** LAUNCH: plays the edited transition (OUT, seam, IN) from the next bar line, live, then
        hands back to the track. Also MIDI note E2, or the "Launch Transition" parameter. */
    void launchTransition() { launchRequest.store (true); }
    int getLaunchState() const { return launchShown.load(); }   // 0 idle, 1 waiting for the bar, 2 playing
    static constexpr int launchNote = 52;   // E2 (right after the two pad banks, C1-D#2)
    float getLiveActivity (int pad) const { return live.getActivity (pad); }

    /** LIVE PADS knobs (0..1): set from the screen, host automation or a MIDI controller. */
    float getLiveKnob (int k) const { return liveKnobNow[(size_t) juce::jlimit (0, km::LiveEngine::numKnobs - 1, k)].load(); }
    void setLiveKnob (int k, float v, bool gestureStart, bool gestureEnd);
    /** The MIDI controller (CC number) each knob listens to. */
    int getLiveKnobController (int k) const { return liveKnobCC[(size_t) juce::jlimit (0, km::LiveEngine::numKnobs - 1, k)].load(); }
    void setLiveKnobController (int k, int cc);
    /** LEARN: the next MIDI controller that moves is given to knob k (-1 stops learning). */
    void learnLiveKnob (int k) { liveLearn.store (k); }
    int getLiveKnobLearning() const { return liveLearn.load(); }

    bool loadAudioFile (const juce::File& file, int slot, juce::String& error);

    /** Your own sample for a Riser / Reverse Crash / Impact / Sub Boom move in the stack
        (by uid). Stored with the project; presets remember the file path. */
    bool loadMoveSample (int uid, const juce::File& file, juce::String& error);
    void clearMoveSample (int uid);
    void clearSlot (int slot);
    bool hasMusic() const { return model.music != nullptr; }

    void applyPreset (const km::Preset&);
    void roll();

    km::ResultPtr getResult() const { return currentResult; }
    km::AnalysisPtr getAnalysis() const { return currentResult != nullptr ? currentResult->analysis : nullptr; }
    int getResultVersion() const { return currentResult != nullptr ? currentResult->version : 0; }
    bool isRendering() const { return renderPending.load(); }

    /** Renders synchronously and writes a file. Returns the file (or an empty File + error). */
    /** Renders and writes the export. Stems give two files (music + fx). */
    juce::Array<juce::File> exportAudio (juce::String& error);
    juce::String exportRangeLabel (km::ExportRange) const;
    juce::String exportLandingBar() const;

    //========================================================================== transport
    void setPlaying (bool shouldPlay);
    bool isPlaying() const { return playing.load(); }
    void jumpToStart();
    void jumpToDrop();
    void seekTo (juce::int64 samplePos);
    /** A click on the song: the play line goes there. When that's outside what PLAYBACK plays (PRE-DROP...), PLAYBACK
        switches to FULL CLIP so it can play from there (returns true then). */
    bool playFrom (juce::int64 samplePos);
    juce::int64 getPlayheadSample() const { return playhead.load(); }
    bool isSyncPlayheadActive() const { return syncActive.load(); }

    bool getSyncPreview() const { return syncParam->get(); }
    void setSyncPreview (bool);

    //========================================================================== capture
    void armCapture (bool shouldArm);
    bool isCaptureArmed() const { return captureArmed.load(); }
    bool isCapturing() const { return capturing.load(); }

    //========================================================================== host info
    double getHostBpm() const { return hostBpm.load(); }
    bool isHostPlaying() const { return hostPlaying.load(); }

    std::function<void()> onModelReplaced;   // editor refresh hook (message thread)

    //========================================================================== undo / A-B
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    void undo();
    void redo();
    int getABSlot() const { return abActive; }
    void switchAB (int slot);      // 0 = A, 1 = B
    void copyABToOther();          // copy the current version into the other slot
    //========================================================================== transitions
    /** Every transition in the song, in time order (the edited one comes from the model). */
    std::vector<km::Transition> getTransitions() const;
    int getActiveTransitionId() const { return model.transitionId; }
    /** Edit another transition (the current one is kept in the song). */
    void selectTransition (int id);
    /** A new transition whose seam lands on 'seamBeats' (fitted into the free space around
        it), selected for editing. Returns its id, or 0 if there's no room. */
    int addTransition (double seamBeats, km::TransitionKind);
    /** Removes a transition (the last one can't be removed). */
    void removeTransition (int id);
    /** The edited transition's kind; 'withStack' also loads that kind's starting moves. */
    void setTransitionKind (km::TransitionKind, bool withStack);
    km::Transition activeTransition() const;
    /** Loads a ready-made transition into the edited one (keeps where its seam is). */
    void applyTransitionTemplate (const km::TransitionTemplate&);
    /** COPY TO: puts the edited transition's sound (kind, moves, tension macro, OUT and IN
        lengths, preset name) on other transitions, each staying on its own seam and fitted
        into the room it has. 'ids' are existing transitions; 'newSeams' (beats) are section
        lines without one, which get a new transition. One undo step. Returns how many changed. */
    int copyTransitionTo (const std::vector<int>& ids, const std::vector<double>& newSeams = {});
    /** The section line a transition's seam sits on: { section before, section after }, or
        { -1, -1 } when it isn't on one (within a beat). */
    std::pair<int, int> sectionsAround (double seamBeats) const;
    /** VARIATION: the same moves with fresh settings (locked moves stay as they are). */
    void varyTransition();

    //========================================================================== FOLLOW MIX
    /** FOLLOW MIX: while the DAW plays, Koolaid Man takes in the audio coming into it and keeps
        its copy of the song up to date. Bars whose sound changed (you changed the mix, the vocals,
        the master) are updated, and only the transitions on them are rendered again. */
    void setFollowMix (bool on);
    bool isFollowingMix() const { return settings.followMix; }
    struct FollowStatus
    {
        /** Transitions whose bars changed while they played (you heard the old version): play
            them once more (or export again, if it happened during an export). */
        std::vector<int> replay;
        int barsUpdated = 0;               // bars updated so far (this session)
        juce::uint32 lastUpdateMs = 0;     // when bars were last updated
        juce::String lastUpdate;           // e.g. "bars 40-44"
        bool missed = false;               // some audio couldn't be taken in: play that part again
        bool ignoredSilence = false;       // bars came in silent (muted / soloed?) and were left as they were
        int wobbleBars = 0;                // bars that differed sample by sample but sounded the same (kept)
        /** The song is out of line with the project: what the DAW plays is what Koolaid Man has
            this many bars later (> 0: its transitions play late) or earlier (< 0), and then this
            many samples (of the song) later or earlier: outOfLineSeconds / outOfLineBeats. */
        int outOfLineBars = 0;
        juce::int64 outOfLineSamples = 0;
        double outOfLineSeconds = 0.0, outOfLineBeats = 0.0;
        int outOfLineSerial = 0;           // counts each time it's found
        bool isOutOfLine() const noexcept { return outOfLineBars != 0 || outOfLineSamples != 0; }
        /** The DAW's position doesn't move the way Koolaid Man's tempo says it should (its tempo
            here isn't the DAW's): the transitions there are left out until it is. */
        int tempoSlipSerial = 0;           // counts each time it's found
        /** The song file just loaded looks like it has Koolaid Man's transitions in it (exported
            with Koolaid Man on): those bars are being taken in from the mix as it plays. */
        int bakedSerial = 0;               // counts each time it's found
        double slipOurBpm = 0.0, slipDawBpm = 0.0;
        juce::String slipBar;              // where (e.g. "137.4")
    };
    const FollowStatus& getFollowStatus() const { return followStatus; }
    /** Where the song starts in the project, in the DAW's samples, once it's known from the DAW
        (at once at the project's start: sample 0). */
    bool hasSongAnchor() const { return model.clipStartBar == model.firstBar || anchor.valid; }
    juce::int64 getSongAnchor() const { return model.clipStartBar == model.firstBar ? 0 : anchor.at; }
    /** Your ears have the final say: clear PLAY AGAIN everywhere (and "missed some audio"). */
    void markFollowUpToDate();
    /** Puts the song where the DAW plays it (after FOLLOW MIX found it out of line). Whole bars:
        counts bars from 1 if that makes the start bar you gave right, else moves the song. Part
        of a bar (a song file that doesn't start on the bar line): moves the audio in Koolaid
        Man's copy, so the transitions stay on the same bars. Says what it did. */
    juce::String lineUpWithProject();
    /** For the log: the tempo was set by hand / SYNC switched / the tempo changes forgotten. */
    void noteTempoEdit (const juce::String& what);

    /** SONG B (beat switch / next song): load it, and the edited transition switches into it.
        Its tempo is detected (you can change it); the key shift and loudness are up to you. */
    bool loadSongB (const juce::File&, juce::String& error);
    void clearSongB();
    bool hasSongB() const { return sourceB != nullptr; }
    juce::String songBName() const { return sourceB != nullptr ? sourceB->name : juce::String(); }
    double songBDetectedBpm() const { return detectedBpmB; }
    /** The key shift (semitones, -6..+5) that puts song B in the song's key (0 if unknown). */
    int songBKeyMatch() const;

    /** SECTION MAP: the song's parts (found from the audio, or as you corrected them). */
    std::vector<km::Section> getSections() const;
    bool areSectionsEdited() const { return sectionsEdited; }
    void setSections (std::vector<km::Section>);   // your corrections (saved with the project)
    void resetSections();                          // back to what was found in the audio (or one part, in Manual)
    /** AUTO MAP (found from the audio, the default) or MANUAL (you draw the lines; it starts as
        one part, or as a copy of the auto map). Saved with the project. */
    void setSectionsManual (bool manual, bool startFromAutoMap = false);
    bool areSectionsManual() const { return sectionsManual; }
    /** A transition on the line between section i - 1 and section i, of the kind the energy
        change suggests. Returns its id (0 if there's no room). */
    int addTransitionAtSection (int i);

    //========================================================================== SONG SAVANT
    /** A song made in Song Savant (SYNC TO SONG SAVANT, or LOAD MY SONG SAVANT DROPS): its id, name, tempo and map. */
    struct SongSavantSong
    {
        juce::String songId, name;
        double bpm = 0.0;
        int tsNum = 4, tsDen = 4, bars = 0;
        std::vector<km::songsavant::MapSection> sections;
        bool active() const { return songId.isNotEmpty(); }
    };
    const SongSavantSong& getSongSavantSong() const { return ssSong; }
    /** The SONG SAVANT menu is there: Song Savant is on this computer, or drop plans are (from the cloud), or this
        project's song came from it. */
    bool songSavantOffered() const;
    /** SYNC TO SONG SAVANT: loads the song (AUDIO 1), its drums (AUDIO 2), its tempo and section map, a transition at
        every section change (already the right way), and the drum moves use its hits. "" or what went wrong. */
    juce::String syncToSongSavant (const km::songsavant::Song&);
    /** LOAD MY SONG SAVANT DROPS: the plan saved for that song, each transition placed by its section change on
        Song Savant's current map; FOLLOW MY MIX goes on (the sketch audio is a stand-in until it hears your mix).
        What it did, in plain words (ok = false: it couldn't). */
    juce::String loadSongSavantDrops (const juce::String& songId, bool& ok);
    /** The plan of this song as it is now (its transitions tied to their section changes) */
    km::songsavant::Drops currentDrops() const;
    /** Keeps the plan (here, and in the cloud when it's on). Saving the project does it too. */
    void saveSongSavantDrops();
    /** Plain warnings for a song from Song Savant (Cubase's tempo, bar 1): empty when all's well.
        shortForm: a few words each (for the TRANSITIONS tab). */
    juce::StringArray songSavantWarnings (bool shortForm = false) const;
    km::songsavant::DropsStore& dropsStore() { return *dropStore; }

    float getBuildAmount() const { return buildParam->get() / 100.0f; }
    float getTension() const { return tensionParam->get() / 100.0f; }
    void setTension (float v01, bool gestureStart, bool gestureEnd);

private:
    void handleAsyncUpdate() override;
    void timerCallback() override;

    void rebuildClips();
    EditState captureEdit() const;
    void restoreEdit (const EditState&, bool wholeSong = true);   // wholeSong = false: only the edited transition (A/B)
    void loadTransition (const km::Transition&);
    void recordUndo();
    void requestRender();
    void updatePlayRange();
    void finishCapture();
    km::ClipPtr makeClip (const SourcePtr&) const;
    void setDefaultZone();
    /** New audio in AUDIO 1. The same song again (same file name, or a capture from the same
        bar: an updated mixdown) keeps its transitions and section map where they are, as far as
        they fit; another song starts fresh. */
    void musicReplaced (bool sameSong);

    km::DropModel model;
    SessionSettings settings;
    SourcePtr musicSource, drumSource, sourceB;
    double detectedBpmB = 0.0;
    km::KeyInfo keyB;
    std::map<juce::String, SourcePtr> sampleSources;   // your own samples, by Move::sampleId
    SourcePtr readAudioFile (const juce::File&, double maxSeconds, double minSeconds, juce::String& error);
    void restoreMissingSamples();                      // reload samples that presets point to on disk

    double engineRate = 48000.0;
    km::RenderThread* renderThread = new km::RenderThread();   // (released, never killed: see ~KoolaidProcessor)

    juce::CriticalSection resultLock;
    km::ResultPtr pendingResult;              // from the render thread
    km::ResultPtr currentResult;              // message thread view
    std::atomic<const km::RenderResult*> audioResult { nullptr };
    std::atomic<const km::RenderResult*> audioInUse { nullptr };   // hazard pointer: never freed while set
    std::vector<std::pair<km::ResultPtr, juce::uint32>> retired;
    std::atomic<bool> renderPending { false };
    int lastRequestId = 0;

    // Offline bounces (Export Audio Mixdown, Render in Place): no deadline, so the audio thread
    // waits for the render of your latest edit instead of printing the previous one. The newest
    // render is handed over straight from the render thread (not via the message thread, which
    // a host may keep busy while it exports).
    km::ResultPtr latestDelivered;            // guarded by resultLock
    juce::WaitableEvent resultReady;
    std::atomic<int> requestedId { 0 };
    km::ResultPtr offlineHold;                // used by the audio thread only while offline (offlineLock)
    juce::SpinLock offlineLock;
    int offlineGaveUpOn = -1;                 // a request we stopped waiting for: never stall twice

    // transport (shared with the audio thread)
    std::atomic<bool> playing { false }, syncActive { false };
    // for the diagnostic log (DiagLog.h): which instance, and what the audio thread is doing
    const int instanceId;
    std::atomic<int> inProcessBlock { 0 };
    std::atomic<juce::uint32> lastBlockMs { 0 };
    juce::String audioThreadState() const;
    std::atomic<juce::int64> playhead { 0 }, rangeStart { 0 }, rangeEnd { 0 };
    std::atomic<bool> loopRange { true }, playOriginal { false }, replaceInput { true };
    std::atomic<int> clipStartBar { 1 }, firstBarNumber { 1 };
    std::atomic<double> beatsPerBarAtomic { 4.0 }, clipSamplesPerBeat { 22153.8 };

    // host
    std::atomic<double> hostBpm { 120.0 };
    std::atomic<int> hostNum { 4 }, hostDen { 4 };
    std::atomic<bool> hostPlaying { false }, hostHasTempo { false };

    // capture
    std::atomic<bool> captureArmed { false }, capturing { false }, captureDone { false };
    juce::AudioBuffer<float> captureBuffer;
    std::atomic<int> captureWritten { 0 };
    std::atomic<int> captureStartBar { 1 };
    std::atomic<double> captureBpm { 120.0 };
    juce::SpinLock captureLock;

    // the audio stored in the project is FLAC-encoded once per source, not on every save
    juce::MemoryBlock encodedAudio (const SourcePtr&);
    juce::CriticalSection flacLock;
    std::vector<std::pair<SourcePtr, juce::MemoryBlock>> flacCache;
    std::atomic<bool> needsRebuild { false };

    juce::AudioParameterFloat* outputParam = nullptr;
    juce::AudioParameterBool* syncParam = nullptr;
    juce::AudioParameterFloat* buildParam = nullptr;
    juce::AudioParameterFloat* tensionParam = nullptr;
    juce::AudioParameterBool* launchParam = nullptr;
    std::atomic<bool> launchRequest { false };
    std::atomic<int> launchShown { 0 };
    int launchState = 0;                       // audio thread
    juce::int64 launchPos = 0, launchEnd = 0, launchStartPos = 0;
    bool lastLaunchParam = false;
    float lastBuild = 1.0f, lastGain = 1.0f, lastTension = 1.0f;
    // in-sync preview (audio thread): the render sample the last block ended on and which render
    // that was. A DAW whose position moves a little more or less than a block (a tempo change
    // told late) is played through smoothly; one that keeps slipping further (Koolaid Man's tempo
    // isn't the DAW's) gets the DAW's own audio, not transitions that would crackle.
    juce::int64 syncEnd = -1, syncSlip = 0;
    int syncRequest = -1;
    bool syncSlipping = false;
    int syncCalmBlocks = 0;
    float syncLevel = 1.0f;
    std::atomic<int> slipCount { 0 };           // (audio thread -> message thread)
    std::atomic<double> slipDawBpm { 0.0 }, slipAtPpq { 0.0 };
    int slipCountSeen = 0;
    // Locked to the DAW's position in samples (audio thread). Where the song is never comes from a
    // tempo map while it plays: the DAW plays its audio sample after sample whatever its tempo
    // track says, so 'the DAW's sample position minus where the song starts' is exact everywhere.
    // Where it starts ('anchor', in the DAW's samples) comes from the DAW, never from the audio
    // (a copy that was put in the wrong place once agrees with itself): at the project's start it's
    // sample 0; elsewhere it's where the DAW's position passes the song's start bar, or where the
    // DAW's samples say its tempo has been one all the way from its start (saved with the project).
    // Until it's known it's worked out once per play from the tempo map, and nothing is taken in.
    juce::int64 lockAnchor = 0, lockNextHost = -1;
    bool lockOn = false, lockExact = false, lockJumped = false;
    juce::int64 dawAnchor = 0; double dawAnchorFor = -1.0, dawAnchorRate = 0.0; bool dawAnchorOn = false;   // (heard this session)
    std::atomic<juce::int64> dawAnchorHeard { 0 };   // (audio thread -> message thread, to be saved)
    std::atomic<double> dawAnchorHeardFor { -1.0 };
    std::atomic<int> dawAnchorHeardSerial { 0 };
    int dawAnchorHeardSeen = 0;
    std::atomic<bool> followWaiting { false };      // (FOLLOW MIX can't take in yet: where the song starts isn't known)
    bool followWaitLogged = false;
    std::atomic<juce::int64> anchorStored { 0 };   // (message thread -> audio thread: the saved one)
    std::atomic<double> anchorStoredFor { -1.0 };  // (the start bar's position it's for, in the DAW's beats)
    std::atomic<bool> anchorStoredValid { false }, playWhileRecording { false }, hostRecording { false };
    // the saved anchor (message thread): what it was heard for, so it's forgotten when the song is
    // moved in Koolaid Man (start bar) or the sample rate changes
    struct SongAnchor { bool valid = false; juce::int64 at = 0; double rate = 0.0; int offset = 0; } anchor;
    void storeAnchor (juce::int64 at, const juce::String& why);
    void forgetAnchor (const juce::String& why);
    void keepAnchorCurrent();
    void publishAnchor();
    void hearDawAnchor();                           // timer: what the audio thread heard of where the song starts

    // LIVE PADS
    void processMain (juce::AudioBuffer<float>&);
    void processLive (juce::AudioBuffer<float>&, juce::MidiBuffer&);
    km::LiveEngine live;
    std::array<juce::AudioParameterBool*, km::LiveEngine::numPads> liveParams {};
    float midiHeld[km::LiveEngine::numPads] {};
    std::array<juce::AudioParameterFloat*, km::LiveEngine::numKnobs> liveKnobParams {};
    std::array<std::atomic<float>, km::LiveEngine::numKnobs> liveKnobNow {};   // what the knobs are at (any source)
    std::array<std::atomic<int>, km::LiveEngine::numKnobs> liveKnobCC {};
    std::array<std::atomic<bool>, km::LiveEngine::numKnobs> liveKnobFromMidi {};   // (the timer copies it to the parameter)
    std::array<std::atomic<float>, km::LiveEngine::numKnobs> liveKnobEcho {};      // (what the timer copied, so the audio thread doesn't take it back)
    float liveKnobParamSeen[km::LiveEngine::numKnobs] {};                         // (audio thread)
    std::atomic<int> liveLearn { -1 };
    double blockBpm = 120.0, blockPpq = 0.0, freePpq = 0.0;
    bool blockHasPpq = false, blockPlaying = false;
    double captureNextPpq = 0.0;

    // ---- the DAW's tempo track, learned as it plays: the audio thread reports what it hears
    // (where playing starts and stops, where the tempo changes), the timer builds the map
    // (clock*: the block it was heard in, where the DAW was in beats and in samples, and its tempo)
    struct TempoEvent { int type = 0; double ppq = 0.0, bpm = 0.0; bool sameFromStart = false;
                        double clockPpq = 0.0, clockBpm = 0.0; juce::int64 clockSample = -1; };   // type: TempoEventType
    enum TempoEventType { tempoStart, tempoProgress, tempoChange, tempoEnd, tempoStopped };
    static constexpr int tempoFifoSize = 4096;
    std::array<TempoEvent, tempoFifoSize> tempoEvents;
    juce::AbstractFifo tempoFifo { tempoFifoSize };
    std::atomic<bool> tempoLost { false };
    void pushTempo (int type, double ppq, double bpm, bool sameFromStart = false) noexcept;
    double tlClockPpq = 0.0, tlClockBpm = 0.0; juce::int64 tlClockSample = -1;   // (the block being heard: see TempoEvent)
    // The DAW's position in samples is its tempo track added up: where Koolaid Man's map puts the
    // DAW's beat must be where the DAW is in samples. Where it isn't, the last change before there
    // is somewhere else, and the samples say exactly where (message thread).
    bool checkTempoBySamples (double ppq, double bpm, juce::int64 hostSample, juce::String& how);
    double sampleFixBeat = -1.0, sampleFixOld = 0.0;   // (where the samples last put a change: once more to be sure)
    // (hostSample < 0: the DAW doesn't say where it is in samples)
    void hearTempo (bool playing, double ppq, double bpm, int numSamples, double sr, juce::int64 hostSample = -1) noexcept;   // audio thread
    bool tlPlaying = false;                      // audio thread
    double tlPpq = 0.0, tlBpm = 0.0, tlSeconds = 0.0, tlSinceReport = 0.0, tlStopPpq = -1.0e9, tlStopBpm = 0.0;
    km::TempoChangeRefiner tlRefiner;            // audio thread
    km::TempoLearner tempoLearner;               // message thread
    void learnTempo();                           // timer
    bool applyHeardTempo (const km::TempoPass& hostPass);

    // ---- FOLLOW MIX: the audio thread copies what comes in (with where it sits in the song) into
    // a queue; the timer compares it bar by bar with the song and patches the bars that changed
    struct TapeHead
    {
        juce::int64 pos = 0; int len = 0; int requestId = 0;   // (the render whose tempo map placed it)
        // placed by the DAW's samples: from which anchor; 'stored': an anchor from the DAW (exact)
        juce::int64 anchor = 0; bool locked = false, stored = false;
    };
    static constexpr int tapeHeadCount = 2048;
    static constexpr int tapeFrames = 1 << 21;   // ~43 s at 48 kHz
    std::array<TapeHead, tapeHeadCount> tapeHeads;
    juce::AbstractFifo tapeHeadFifo { tapeHeadCount };
    juce::AbstractFifo tapeAudioFifo { tapeFrames };
    juce::AudioBuffer<float> tapeAudio;          // allocated when FOLLOW MIX is first switched on
    std::atomic<bool> followMixOn { false }, tapeLost { false };
    void recordTape (const juce::AudioBuffer<float>&, const km::RenderResult&, double ppq,
                     bool locked, juce::int64 lockedFirst) noexcept;   // audio thread
    void takeInMix();                            // timer
    struct BarTake
    {
        juce::int64 start = 0, end = 0, from = -1, to = -1;   // the bar, and the part of it heard
        juce::AudioBuffer<float> audio;
        double diff = 0.0, ref = 0.0, heard = 0.0;             // energies: heard - song, song, heard
        juce::int64 anchor = 0; bool locked = false, stored = false;   // (see TapeHead)
    };
    std::map<int, BarTake> takes;
    struct MixPatch { juce::int64 start = 0, end = 0; juce::AudioBuffer<float> audio; };
    std::vector<MixPatch> readyPatches;
    // Bars that sounded changed by a little (more than the mix moves between plays on its own, not
    // by much): taken in only once the next play of the bar hears the same change. A mix with
    // something in it that never plays the same twice (a live mic, noise, an effect with
    // randomness) had those bars taken in with every play, and the transitions on them asked to
    // be played again and again. Keyed by where the bar starts in the song's samples.
    struct Unconfirmed { juce::int64 from = 0, to = 0; juce::AudioBuffer<float> audio; juce::uint64 lineage = 0; };
    std::map<juce::int64, Unconfirmed> unconfirmed;
    void forgetUnconfirmed (juce::int64 from, juce::int64 to);   // the ones overlapping this
    // A song file was just loaded: the first time each transition's bars are heard, a change there
    // is taken in at once (no second play). A file exported with Koolaid Man on has the
    // transitions in it, and the mix coming in doesn't: it's mostly those bars that changed, and
    // you're told. Saved with the project until every transition has been heard.
    struct FreshFile
    {
        bool on = false, told = false;
        km::Spans heard;                         // (song samples heard since it was loaded)
        int zoneHeard = 0, zoneChanged = 0, otherHeard = 0, otherChanged = 0;   // bar takes
    } fresh;
    void noteFreshTake (const BarTake&, bool onTransition, bool changed);
    void checkFreshDone();
    juce::AudioBuffer<float> tapeScratch;
    juce::int64 tapeNext = -1;                   // where the next block should start (to spot jumps)
    juce::uint32 lastPatchMs = 0;
    FollowStatus followStatus;
    std::map<int, juce::int64> cleanHeard;       // transition id -> samples heard unchanged since it changed
    std::map<int, int> replayVersion;            // transition id -> the song version with its new bars (-1: not in yet)
    // out of line with the project: what came in is in Koolaid Man's copy, but somewhere else
    // (the song's start bar is off, or the song file doesn't start on the bar line)
    // (matches are full-band correlations, sample by sample: 1 = the same audio. The quick search
    // over every lag only finds the places worth checking: on its own it hears mostly the bass,
    // and a kick on every beat lines up a beat off too.)
    struct LagLook
    {
        km::LagCurve curve;
        double here = 0.0;    // right where it should be
        double best = -1.0;   // the best place elsewhere
        int bestLag = 0;
        bool measured() const noexcept { return curve.size() > 0 && best > -1.0; }
    };
    LagLook lookForTake (const BarTake&) const;
    int maxLagSamples() const;
    double matchHere (const BarTake&) const;
    std::pair<int, double> matchNear (const BarTake&, int around, int radius) const;
    /** The best of the quick search's places (its few highest peaks away from 'here'), checked. */
    std::pair<int, double> bestOfPeaks (const BarTake&, const float* curve, int size, int half, int step) const;
    juce::int64 lagOfFlagged (const BarTake&) const;   // where the out-of-line finding puts this bar
    bool supportsFlagged (const BarTake&, const LagLook&) const;
    std::vector<BarTake> heldTakes;              // bars that look out of line, until the next ones tell
    std::vector<double> runCurve;                // their lag curves, added up
    double runHere = 0.0;
    int runHalf = 0, runStep = 8;
    void holdTake (const BarTake&, const LagLook&);
    void decideRun (bool passEnded);
    void releaseHeld();                          // they were just different: judge them as usual
    /** Where this bar is in Koolaid Man's copy, by its lag: whole bars, then samples. */
    std::pair<int, juce::int64> offsetOf (const BarTake&, int lag) const;
    void flagOutOfLine (const BarTake& first, const BarTake& last, int lag);
    void clearOutOfLine();
    void shiftSong (juce::int64 samples);
    // Bars heard right where they belong (in the copy as it is now, with the tempo map as it is
    // now): the proof that one part of the song is in line when another part isn't.
    km::Spans inLineBars;
    juce::uint64 inLineLineage = 0;
    int inLineOffset = std::numeric_limits<int>::min();
    double inLineBpm = 0.0;
    std::vector<km::TempoChange> inLineMap;
    void keepInLineCurrent();                    // (forgets them when the copy or the map changed)
    void noteInLine (juce::int64 from, juce::int64 to);
    void setInLine (km::Spans spans);            // these, against the copy and map as they are now
    juce::int64 flaggedFrom = -1, flaggedTo = -1;   // the bars behind the out-of-line finding
    /** Bars out of line by part of a beat on one side of a tempo change, in line on the other:
        the change is in the wrong place (as far as the audio goes). Moves it (and the song's
        audio, when it's the part before the first change that's off). */
    bool healTempoChange (const BarTake& first, const BarTake& last, int lag);
    // Tempo changes put right from the audio: the DAW reports this one at 'reported' (clip beats,
    // with the new tempo 'bpm'), the song's audio says it's at 'fixed'. Saved with the project.
    // ('exact': put right by the DAW's samples, so a report anywhere near it is that change)
    struct TempoFix { double reported = 0.0, fixed = 0.0, bpm = 0.0; bool exact = false; };
    std::vector<TempoFix> tempoFixes;
    bool nearTempoFix (double beat, double margin) const;
    int tapeMinRequest = 0;                      // tape placed by older renders' tempo maps is ignored
    bool takesStale = false;                     // ...and the bars being taken in are dropped
    juce::int64 lastLineUpShift = 0;             // LINE IT UP's last move of the audio (never offered back)
    juce::int64 lastLineUpFrom = -1, lastLineUpTo = -1;   // the bars it was found from
    bool lineUpThisPlay = false;                 // (once per play)
    bool lineUpHeldBack = false;                 // (said so in the log)
    // the DAW's position slipped against Koolaid Man's tempo map block after block (its tempo
    // isn't the DAW's): where the bars sit can't be told, so nothing is lined up this play
    juce::int64 tapeClock = 0, slipLast = -1, slipSum = 0;   // (in samples heard)
    bool tempoSlipThisPlay = false, slipPlaying = false;
    void noteTempoSlip (double dawBpm, double atBeat);
    juce::String tempoMapText() const;           // e.g. "148, 136 from 118.1.1" (for the log)
    int alignOffsetSeen = std::numeric_limits<int>::min();
    juce::uint64 alignLineageSeen = 0;
    juce::int64 warmUntil = -1;                  // the DAW started / jumped mid-song: tails are still building up
    km::WobbleLearner wobble;                    // how much this mix moves between plays on its own (saved)
    bool wobbleLocked = false;                   // ...learned only from bars heard locked to the DAW's samples (saved)
    int mixLogLines = 0;                         // (the log gets the first few hundred comparisons)
    // what FOLLOW MIX made of one play (start to stop), written to the log when it stops
    struct PassReport
    {
        int same = 0, wobble = 0, changed = 0, held = 0, shifted = 0, silent = 0, tooShort = 0, jumps = 0, unsure = 0;
        juce::StringArray changedBars, heldBars, jumpNotes, lagNotes;
        juce::int64 anchor = 0; bool locked = false, exact = false;   // (where the song started in the DAW's samples, for the last take)
        bool any() const { return same + wobble + changed + held + shifted + silent + tooShort + jumps + unsure > 0; }
    } pass;
    bool passPlaying = false;
    void logPassReport();
    void evaluateTake (BarTake&);
    void judgeTake (const BarTake&, bool waveChanged, bool displaced = false);
    void applyMixPatches();

    SongSavantSong ssSong;
    bool loadingSongSavant = false;
    std::atomic<bool> dropsSaveWanted { false };
    juce::SharedResourcePointer<km::songsavant::DropsStore> dropStore;
    juce::String startSongSavantSong (const km::songsavant::Song&, bool withDrums);   // (the loading both share)
    void useSongSavantMap (const km::songsavant::Song&);                              // its tempo, bars, sections, hits
    mutable bool offered = false;
    mutable juce::uint32 offeredAt = 0;
    void startFresh();                                                                // (a new song: no undo into the old one)

    std::vector<EditState> undoStack, redoStack;
    EditState committed;
    juce::uint32 lastEditTime = 0;
    bool restoring = false;
    std::vector<km::Section> userSections;
    bool sectionsEdited = false, sectionsManual = false;
    EditState abSlots[2];
    bool abUsed[2] { false, false };
    int abActive = 0;
    juce::AudioFormatManager formatManager;
    juce::Random rng;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KoolaidProcessor)
};
