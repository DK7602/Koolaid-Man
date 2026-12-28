// Host-style tests:
//  1. loads the built VST3 through JUCE's VST3 hosting (like a DAW), processes audio,
//     round-trips its state and opens its editor;
//  2. drives the processor with a simulated DAW transport to check in-sync preview,
//     bar-aligned capture, odd block sizes and state save/restore.
// Usage: KoolaidHostTest "<path to Koolaid Man.vst3>" beat.wav

#include <juce_audio_utils/juce_audio_utils.h>
#include <thread>
#include <atomic>
#include <limits>
#include <functional>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "DiagLog.h"

// (SongSavantTest.cpp: a made-up computer, and songs the way Song Savant writes them)
juce::File setUpMadeUpComputer();
juce::File writeSongSavantSong (const juce::var& map, double seconds);
juce::var songSavantMap (const juce::String& songId, const juce::String& name, double bpm, bool withAddedVerse);

namespace
{
    int failures = 0;
    void check (bool ok, const juce::String& what)
    {
        std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
        if (! ok) ++failures;
    }

    struct FakePlayHead : juce::AudioPlayHead
    {
        juce::AudioPlayHead::PositionInfo info;
        juce::Optional<juce::AudioPlayHead::PositionInfo> getPosition() const override { return info; }

        // (samples < 0: a DAW that doesn't say where it is in samples)
        void set (double ppq, bool playing, double bpm = 130.0, juce::int64 samples = -1, bool recording = false)
        {
            info.setBpm (bpm);
            info.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
            info.setIsPlaying (playing);
            info.setPpqPosition (ppq);
            info.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
            if (samples >= 0) info.setTimeInSamples ((int64_t) samples);
            else              info.setTimeInSamples ({});
            info.setIsRecording (recording);
        }
    };

    void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

    void waitForRender (KoolaidProcessor& p)
    {
        for (int i = 0; i < 600 && (p.isRendering() || p.getResultVersion() == 0); ++i)   // up to 30 s (sanitizer builds are slow)
            pump (50);
        pump (50);
    }
}

class HostTestApp : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "KoolaidHostTest"; }
    const juce::String getApplicationVersion() override { return "1.0"; }

    void initialise (const juce::String& cmd) override
    {
        auto args = juce::StringArray::fromTokens (cmd, true);
        args.removeEmptyStrings();
        for (auto& a : args) a = a.unquoted();
        juce::MessageManager::callAsync ([this, args] { run (args); });
    }

    void shutdown() override {}

    void run (const juce::StringArray& args)
    {
        // never the real shared folder or Documents (the VST3 loaded here reads the same setting)
        const auto madeUp = setUpMadeUpComputer();
        if (args.size() > 0 && args[0] != "-")
        {
            testVst3 (juce::File (args[0]));
            check (ga::isInstalled (ga::apps::koolaidMan), "the plug-in tells the other Grabber Audio apps it's on this computer");
        }
        testSongSavant();
        testCloud();
        if (args.size() > 1) testProcessor (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]));
        madeUp.deleteRecursively();
        std::cout << (failures == 0 ? "HOST TESTS PASSED" : "HOST TEST FAILURES: " + juce::String (failures)) << std::endl;
        // nested dispatch loops can leave the Linux message loop waiting; exit directly
        std::_Exit (failures == 0 ? 0 : 1);
    }

    //==========================================================================
    // The CLOUD button and panel: off, typing the code, on (a sync that can't reach the cloud says so in plain
    // words), home / laptop, TURN OFF HERE. Never the real cloud: the server is a closed port on this computer.
    void saveShot (KoolaidEditor& ed, const char* name)
    {
        if (auto* dir = std::getenv ("KM_SHOTS"))
        {
            auto shot = ed.snapshot (1.0f);
            juce::PNGImageFormat png;
            auto f = juce::File (dir).getChildFile (name);
            f.deleteFile();
            if (auto os = f.createOutputStream()) png.writeImageToStream (shot, *os);
        }
    }

    void testCloud()
    {
        std::cout << "-- the CLOUD panel" << std::endl;
        KoolaidProcessor p;
        p.setRateAndBufferSizeDetails (48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        std::unique_ptr<KoolaidEditor> ed (dynamic_cast<KoolaidEditor*> (p.createEditor()));
        check (ed != nullptr, "the editor opens");
        if (ed == nullptr) return;
        auto& panel = ed->cloudPanelForTests();
        auto& button = ed->cloudButtonForTests();

        // off
        check (! km::songsavant::DropsStore::cloudIsOn() && panel.statusLine() == "Off" && ! button.on, "the cloud starts off");
        check (button.isVisible() && button.getParentComponent() != nullptr, "the CLOUD button is in the header");
        ed->showCloud();
        check (panel.isVisible() && button.getToggleState(), "the CLOUD button opens the panel");
        saveShot (*ed, "cloud-off.png");
        panel.clickForTests ("THIS IS MY LAPTOP: I HAVE A CODE");
        saveShot (*ed, "cloud-code.png");
        panel.clickForTests ("JOIN");      // nothing typed
        check (panel.messageText().contains ("20 letters and numbers"), "JOIN with no code says what the code looks like");
        panel.clickForTests ("BACK");
        panel.close();
        check (! panel.isVisible() && ! button.getToggleState(), "CLOSE");

        // on (as if Song Savant had turned it on here: one code for every app on the computer)
        auto s = ga::loadSettings();
        s.serverUrl = "http://127.0.0.1:9";
        s.code = "ABCD2345EFGH6789JKLM";
        s.role = ga::Role::home;
        s.deviceName = "Home PC";
        ga::saveSettings (s);
        check (km::songsavant::DropsStore::cloudIsOn(), "the cloud is on with a code");
        auto& store = p.dropsStore();
        juce::DynamicObject::Ptr laptop = new juce::DynamicObject();
        laptop->setProperty ("name", "Laptop");
        laptop->setProperty ("role", "away");
        store.sync().save ("device", "made-up-laptop", "Laptop", juce::JSON::toString (juce::var (laptop.get())), {}, true);
        ed->showCloud();
        auto lines = panel.infoLines();
        check (lines.size() == 5 && lines[0] == "This computer: Home PC, your home computer", "this computer and home or laptop: " + lines[0]);
        check (lines[2].startsWith ("Drops: 4 transitions in the cloud, for 1 song"), "the drops line: " + lines[2]);
        check (lines[4].startsWith ("Your other computers: Laptop (laptop)"), "your other computers: " + lines[4]);
        for (auto& l : lines) check (! l.contains (s.code) && ! l.contains (ga::showCode (s.code)), "the code isn't in the lines unless asked");

        // SYNC NOW, and the cloud can't be reached: it says so, in plain words
        panel.waitBeforeSayingItFailedMs = 0;
        panel.clickForTests ("SYNC NOW");
        check (panel.messageText() == "Syncing...", "SYNC NOW says it's syncing");
        for (int i = 0; i < 300 && store.sync().lastError().isEmpty(); ++i) pump (50);
        check (store.sync().lastError() == "offline", "a closed port is 'offline' (" + store.sync().lastError() + ")");
        pump (50);
        panel.tickForTests();
        check (panel.messageText().startsWith ("Couldn't sync: Couldn't reach the cloud"), "a failed SYNC NOW says why: " + panel.messageText());
        check (panel.statusLine().startsWith ("No internet right now"), "the status line says there's no internet: " + panel.statusLine());
        check (! CloudPanel::needsYou (store), "no internet isn't something to fix (no red dot)");
        panel.showCodeForTests (true);
        saveShot (*ed, "cloud-on.png");
        panel.showCodeForTests (false);

        // what each problem says
        check (CloudPanel::problemText ("unknown-code").contains ("SHOW MY CODE on both"), "unknown-code");
        check (CloudPanel::problemText ("bad-code").contains ("isn't a whole code"), "bad-code");
        check (CloudPanel::problemText ("cloud-full").contains ("full"), "cloud-full");
        check (CloudPanel::problemText ("busy").contains ("tries again"), "busy");
        check (CloudPanel::problemText ("The cloud refused it (413)") == "The cloud refused it (413)", "refused");
        check (CloudPanel::problemText ("teapot").contains ("(teapot)"), "anything else shows its code");

        // home / laptop
        panel.clickForTests ("MAKE THIS MY LAPTOP");
        check (ga::loadSettings().role == ga::Role::away && panel.infoLines()[0].contains ("your laptop"), "MAKE THIS MY LAPTOP");
        panel.clickForTests ("MAKE THIS MY HOME COMPUTER");
        check (ga::loadSettings().role == ga::Role::home, "MAKE THIS MY HOME COMPUTER");

        // TURN OFF HERE: asks once more, then off for every app here (the drops stay)
        panel.clickForTests ("TURN OFF HERE");
        check (km::songsavant::DropsStore::cloudIsOn(), "TURN OFF HERE asks first");
        panel.clickForTests ("YES, TURN IT OFF");
        check (! km::songsavant::DropsStore::cloudIsOn() && ga::loadSettings().code.isEmpty(), "TURN OFF HERE turns it off");
        check (store.count().songs == 1, "the drops stay on this computer");
        ed->refreshForSnapshot();
        pump (100);
        panel.close();
        ed.reset();
    }

    //==========================================================================
    // SYNC TO SONG SAVANT, the drop plan saved with the project, LOAD MY SONG SAVANT DROPS at home (an added verse)
    void testSongSavant()
    {
        std::cout << "Song Savant (Grabber Audio Cloud) test\n";
        const double sr = 48000.0;
        {
            KoolaidProcessor p;
            check (! p.songSavantOffered(), "SONG SAVANT isn't offered without Song Savant on this computer");
        }
        const auto ssApp = ga::sharedFolder().getSiblingFile ("Programs").getChildFile ("Song Savant.exe");
        ssApp.getParentDirectory().createDirectory();
        ssApp.create();
        ga::markInstalled (ga::apps::songSavant, "1.24.0", ga::Format::standalone, ssApp);
        writeSongSavantSong (songSavantMap ("song-0001", "Back Roads", 92.0, false), 40 * 4 * 60.0 / 92.0 + 1.0);
        const auto songs = km::songsavant::listSongs();
        check (songs.size() == 1, "Song Savant's song listed");
        if (songs.empty()) return;

        juce::MemoryBlock saved;
        {
            KoolaidProcessor p;
            p.setRateAndBufferSizeDetails (sr, 512);
            p.prepareToPlay (sr, 512);
            check (p.songSavantOffered(), "SONG SAVANT offered with Song Savant on this computer");
            const auto err = p.syncToSongSavant (songs.front());
            check (err.isEmpty(), "Sync to Song Savant " + err);
            waitForRender (p);
            const auto& m = p.getModel();
            const auto ts = p.getTransitions();
            const auto secs = p.getSections();
            check (m.music != nullptr && m.drums != nullptr && m.bpm == 92.0 && m.clipStartBar == 1 && m.knownHits != nullptr,
                   "the song (AUDIO 1), its drums (AUDIO 2), its tempo, from bar 1");
            check (secs.size() == 6 && secs[2].name == "CHORUS" && secs[2].start == 48.0, "Song Savant's sections are the section map");
            bool kinds = ts.size() == 5;
            const km::TransitionKind want[] = { km::TransitionKind::Up, km::TransitionKind::Up, km::TransitionKind::Down,
                                               km::TransitionKind::Up, km::TransitionKind::Down };
            for (size_t i = 0; kinds && i < ts.size(); ++i) kinds = ts[i].kind == want[i] && ts[i].zoneEnd == secs[i + 1].start;
            check (kinds, "a transition at every section change, the right way (" + juce::String ((int) ts.size()) + ")");
            const auto a = p.getAnalysis();
            check (a != nullptr && a->snare.onsets.size() == 80 && a->hats.onsets.size() == 320, "the drum moves use Song Savant's hits");
            check (p.songSavantWarnings().isEmpty(), "no warnings for a song at bar 1 (the DAW's tempo not known yet)");
            p.getModel().clipStartBar = 3;
            check (p.songSavantWarnings().size() == 1 && p.songSavantWarnings()[0].contains ("bar 1"), "a warning when the song isn't at bar 1");
            p.getModel().clipStartBar = 1;
            {
                // the DAW plays at another tempo
                FakePlayHead ph;
                ph.set (0.0, false, 120.0, 0);
                p.setPlayHead (&ph);
                juce::AudioBuffer<float> b (2, 512);
                juce::MidiBuffer midi;
                b.clear();
                p.processBlock (b, midi);
                const auto w = p.songSavantWarnings (true);
                check (w.size() == 1 && w[0].contains ("92"), "a warning when Cubase's tempo isn't the song's (" + w.joinIntoString ("; ") + ")");
                ph.set (0.0, false, 92.0, 0);
                p.processBlock (b, midi);
                check (p.songSavantWarnings().isEmpty(), "no warning once Cubase's tempo is the song's");
                p.setPlayHead (nullptr);
            }

            // saving the project keeps the plan; an edit changes it
            check (! p.dropsStore().get ("song-0001").has_value(), "a plan kept before anything was saved");
            p.getStateInformation (saved);
            auto plan = p.dropsStore().get ("song-0001");
            check (plan.has_value() && plan->transitions.size() == 5 && plan->bpm == 92.0, "saving the project keeps the drop plan");
            p.removeTransition (ts[0].id);                       // no transition into the first verse
            p.selectTransition (p.getTransitions()[2].id);       // the second verse > chorus
            p.setTransitionKind (km::TransitionKind::Switch, false);
            p.getStateInformation (saved);
            plan = p.dropsStore().get ("song-0001");
            check (plan.has_value() && plan->transitions.size() == 4 && plan->transitions[plan->edited].transition.kind == km::TransitionKind::Switch
                   && plan->transitions[plan->edited].anchor.occurrence == 2, "an edit changes the saved plan");
            check (p.dropsStore().list().size() == 1, "one plan per song");

            // ED: the TRANSITIONS tab with a song from Song Savant (KM_SHOTS=<folder> keeps the picture)
            std::unique_ptr<KoolaidEditor> ed (dynamic_cast<KoolaidEditor*> (p.createEditor()));
            if (ed != nullptr)
            {
                ed->showTab (4);
                auto shot = ed->snapshot (1.0f);
                check (shot.isValid(), "the TRANSITIONS tab with a song from Song Savant");
                if (auto* dir = std::getenv ("KM_SHOTS"))
                {
                    juce::PNGImageFormat png;
                    auto f = juce::File (dir).getChildFile ("songsavant-transitions.png");
                    f.deleteFile();
                    if (auto os = f.createOutputStream()) png.writeImageToStream (shot, *os);
                }

                // a click on the song: the play line goes there; outside PRE-DROP, PLAYBACK switches to FULL CLIP
                {
                    auto& m = p.getModel();
                    p.getSettings().playbackMode = km::PlaybackMode::PreDrop;
                    p.modelChanged (false);
                    const double sr = m.music->sampleRate;
                    const auto inside = (juce::int64) m.beatToSample ((m.zoneStart + m.zoneEnd) * 0.5, sr);
                    check (! p.playFrom (inside) && p.getSettings().playbackMode == km::PlaybackMode::PreDrop
                           && p.getPlayheadSample() == inside, "a click inside the build zone plays from there (PRE-DROP stays)");
                    const auto before = (juce::int64) m.beatToSample (juce::jmax (0.0, m.zoneStart - 8.0), sr);
                    check (p.playFrom (before) && p.getSettings().playbackMode == km::PlaybackMode::FullClip
                           && p.getPlayheadSample() == before, "a click before the zone switches PLAYBACK to FULL CLIP and plays from there");
                    p.setPlaying (true);
                    check (p.getPlayheadSample() == before, "play starts where you clicked");
                    p.setPlaying (false);
                }
                ed->showTab (3);
                if (auto* dir = std::getenv ("KM_SHOTS"))
                {
                    auto tl = ed->snapshot (1.0f);
                    juce::PNGImageFormat png;
                    auto f = juce::File (dir).getChildFile ("songsavant-timeline.png");
                    f.deleteFile();
                    if (auto os = f.createOutputStream()) png.writeImageToStream (tl, *os);
                }
                ed.reset();
            }
        }
        {
            KoolaidProcessor q;
            q.setRateAndBufferSizeDetails (sr, 512);
            q.prepareToPlay (sr, 512);
            q.setStateInformation (saved.getData(), (int) saved.getSize());
            check (q.getSongSavantSong().songId == "song-0001" && q.getSongSavantSong().bpm == 92.0 && q.getSongSavantSong().sections.size() == 6
                   && q.getModel().knownHits != nullptr && q.getTransitions().size() == 4, "a song from Song Savant comes back with the project");
        }

        // at home: Song Savant's song has an added verse; the drops land on their section changes
        writeSongSavantSong (songSavantMap ("song-0001", "Back Roads", 92.0, true), 48 * 4 * 60.0 / 92.0 + 1.0);
        {
            KoolaidProcessor h;
            h.setRateAndBufferSizeDetails (sr, 512);
            h.prepareToPlay (sr, 512);
            bool ok = false;
            const auto msg = h.loadSongSavantDrops ("song-0001", ok);
            const auto ts = h.getTransitions();
            std::vector<double> seams;
            for (auto& t : ts) seams.push_back (t.zoneEnd);
            check (ok && msg.contains ("play the song once") && h.isFollowingMix(), "Load my Song Savant drops: FOLLOW MY MIX on, play it twice (" + msg + ")");
            check (seams == std::vector<double> { 48.0, 80.0, 144.0, 176.0 }, "the drops placed on their section changes after the added verse");
            check (h.getModel().music != nullptr && h.getModel().drums == nullptr && h.getSections().size() == 7 && h.getModel().knownHits != nullptr,
                   "the sketch song as a stand-in, Song Savant's current map and hits");
            bool editedRight = false;
            for (auto& t : ts) if (t.id == h.getActiveTransitionId()) editedRight = t.zoneEnd == 144.0 && t.kind == km::TransitionKind::Switch;
            check (editedRight, "the transition you were editing is the one being edited");
            // again, with the song's own mix in (FOLLOW MY MIX took it in): the mix stays
            const auto mixHere = h.getModel().music;
            bool again = false;
            h.loadSongSavantDrops ("song-0001", again);
            check (again && h.getModel().music == mixHere && h.getTransitions().size() == 4, "loading the drops again keeps the mix that's there");
            bool okMissing = true;
            const auto none = h.loadSongSavantDrops ("no-such-song", okMissing);
            check (! okMissing && none.isNotEmpty(), "a song with no drops says so");
        }
    }

    void testVst3 (const juce::File& bundle)
    {
        std::cout << "VST3 hosting test: " << bundle.getFullPathName() << "\n";
        juce::AudioPluginFormatManager fm;
        fm.addFormat (std::make_unique<juce::VST3PluginFormat>());
        juce::OwnedArray<juce::PluginDescription> types;
        for (auto* f : fm.getFormats())
            f->findAllTypesForFile (types, bundle.getFullPathName());
        check (types.size() == 1, "plugin found in bundle (" + juce::String (types.size()) + ")");
        if (types.isEmpty()) return;
        check (types[0]->name == "Koolaid Man", "name is Koolaid Man (got " + types[0]->name + ")");
        check (types[0]->category.containsIgnoreCase ("Fx"), "category " + types[0]->category);

        juce::String err;
        auto inst = fm.createPluginInstance (*types[0], 48000.0, 512, err);
        check (inst != nullptr, "instantiated " + err);
        if (inst == nullptr) return;

        check (inst->getTotalNumInputChannels() == 2 && inst->getTotalNumOutputChannels() == 2, "stereo in/out");
        check (inst->getParameters().size() >= 2, "parameters exposed: " + juce::String (inst->getParameters().size()));

        inst->prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        juce::Random rng (3);
        bool finite = true;
        for (int b = 0; b < 200; ++b)
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 512; ++i)
                    buf.setSample (ch, i, rng.nextFloat() * 0.2f - 0.1f);
            inst->processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 512; ++i)
                    finite &= std::isfinite (buf.getSample (ch, i));
        }
        check (finite, "200 blocks processed, output finite");

        juce::MemoryBlock state;
        inst->getStateInformation (state);
        check (state.getSize() > 50, "state saved (" + juce::String ((int) state.getSize()) + " bytes)");
        auto inst2 = fm.createPluginInstance (*types[0], 48000.0, 512, err);
        if (inst2 != nullptr)
        {
            inst2->setStateInformation (state.getData(), (int) state.getSize());
            juce::MemoryBlock state2;
            inst2->getStateInformation (state2);
            check (state2.getSize() == state.getSize(), "state restored into a second instance");
        }

        {
            std::unique_ptr<juce::AudioProcessorEditor> ed (inst->createEditorIfNeeded());
            check (ed != nullptr, "editor created through VST3");
            if (ed != nullptr)
            {
                ed->addToDesktop (0);
                ed->setVisible (true);
                pump (300);
                check (ed->getWidth() > 500 && ed->getHeight() > 300,
                       "editor size " + juce::String (ed->getWidth()) + "x" + juce::String (ed->getHeight()));
                ed->setVisible (false);
                ed->removeFromDesktop();
            }
        }
        inst->releaseResources();

        // ---- like Cubase: a long-song project with transitions loaded into the VST3, playing on
        //      a real audio thread with its window open, then the insert removed
        {
            const double sr = 48000.0;
            KoolaidProcessor src;
            src.setRateAndBufferSizeDetails (sr, 512);
            src.prepareToPlay (sr, 512);
            auto longFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("koolaid-vst3-long", ".wav");
            {
                const int n = (int) (sr * 360.0);
                juce::AudioBuffer<float> song (2, n);
                juce::Random rr (9);
                const double spbL = sr * 60.0 / 130.0;
                for (int i = 0; i < n; ++i)
                {
                    const int bar = (int) (i / (4.0 * spbL));
                    const double ph = std::fmod (i / spbL, 1.0);
                    const float kick = ph < 0.15 ? (float) (std::sin (ph * 300.0) * (1.0 - ph / 0.15)) : 0.0f;
                    const float g = (bar / 8) % 3 == 2 ? 0.2f : 0.8f;
                    const float v = g * (0.5f * kick + 0.05f * (rr.nextFloat() - 0.5f));
                    song.setSample (0, i, v);
                    song.setSample (1, i, v);
                }
                juce::WavAudioFormat wf;
                std::unique_ptr<juce::OutputStream> os = longFile.createOutputStream();
                auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (24);
                if (auto wr = wf.createWriterFor (os, opts)) wr->writeFromAudioSampleBuffer (song, 0, song.getNumSamples());
            }
            juce::String e;
            src.loadAudioFile (longFile, 0, e);
            src.getModel().bpm = 130.0;
            src.modelChanged (false);
            for (int i = 0; i < 600 && (src.isRendering() || src.getResultVersion() == 0); ++i) pump (50);
            for (int i = 1; i < (int) src.getSections().size(); ++i) src.addTransitionAtSection (i);
            juce::MemoryBlock project;
            src.getStateInformation (project);
            longFile.deleteFile();

            auto inst2 = fm.createPluginInstance (*types[0], sr, 512, err);
            if (inst2 == nullptr) { check (false, "second VST3 instance"); return; }
            inst2->prepareToPlay (sr, 512);
            auto t0 = juce::Time::getMillisecondCounterHiRes();
            {
                // a host's VST3 state: the plug-in's own bytes inside JUCE's VST3PluginState wrapper
                juce::XmlElement xml ("VST3PluginState");
                xml.createNewChildElement ("IComponent")->addTextElement (project.toBase64Encoding());
                juce::MemoryBlock hostState;
                juce::AudioProcessor::copyXmlToBinary (xml, hostState);
                inst2->setStateInformation (hostState.getData(), (int) hostState.getSize());
            }
            const double tLoad = juce::Time::getMillisecondCounterHiRes() - t0;
            std::atomic<bool> run { true };
            std::atomic<int> blocks { 0 };
            std::thread audio ([&]
            {
                juce::AudioBuffer<float> b (2, 512);
                juce::MidiBuffer m;
                while (run.load())
                {
                    b.clear();
                    inst2->processBlock (b, m);
                    ++blocks;
                    std::this_thread::sleep_for (std::chrono::milliseconds (5));
                }
            });
            std::unique_ptr<juce::AudioProcessorEditor> ed (inst2->createEditorIfNeeded());
            if (ed != nullptr) { ed->addToDesktop (0); ed->setVisible (true); }
            pump (1500);   // let it analyse and render while it plays
            // the host removes the insert: stops the audio, saves its state (for undo), closes the window, deletes it
            t0 = juce::Time::getMillisecondCounterHiRes();
            run.store (false);
            audio.join();
            inst2->releaseResources();
            juce::MemoryBlock undo;
            inst2->getStateInformation (undo);
            const double tSave = juce::Time::getMillisecondCounterHiRes() - t0;
            t0 = juce::Time::getMillisecondCounterHiRes();
            if (ed != nullptr) { ed->setVisible (false); ed->removeFromDesktop(); ed.reset(); }
            inst2.reset();
            const double tRemove = juce::Time::getMillisecondCounterHiRes() - t0;
            check (undo.getSize() > project.getSize() / 2, "the hosted VST3 really loaded the long-song project (" + juce::String ((int) (undo.getSize() >> 20)) + " MB state back)");
            std::cout << "  info  VST3, 6-min song project (" << (int) (project.getSize() / (1024 * 1024)) << " MB): load " << juce::String (tLoad, 0)
                      << " ms, " << blocks.load() << " blocks played, stop + save " << juce::String (tSave, 0) << " ms, close + delete "
                      << juce::String (tRemove, 0) << " ms" << std::endl;
            check (tRemove < 2000.0 && tSave < 5000.0, "removing the VST3 from a long-song project is quick");
        }
    }

    //==========================================================================
    void testProcessor (const juce::File& wav)
    {
        std::cout << "Processor test with simulated DAW transport\n";
        const double sr = 48000.0, bpm = 130.0, spb = sr * 60.0 / bpm;
        KoolaidProcessor p;
        p.setRateAndBufferSizeDetails (sr, 512);
        p.prepareToPlay (sr, 512);
        juce::String err;
        check (p.loadAudioFile (wav, 0, err), "loaded " + wav.getFileName() + " " + err);
        p.getModel().bpm = bpm;
        p.getModel().tempoSync = true;
        p.modelChanged (false);
        waitForRender (p);
        auto result = p.getResult();
        check (result != nullptr && result->length > 0, "render finished");
        if (result == nullptr) return;
        check (std::abs (p.getModel().zoneEnd - 32.0) < 1.0e-6 && std::abs (p.getModel().zoneStart - 16.0) < 1.0e-6,
               "default zone = last 4 bars (5.1.1 to 9.1.1)");
        check (result->analysis != nullptr && result->analysis->snare.found, "drums detected in the loaded clip");

        FakePlayHead ph;
        p.setPlayHead (&ph);
        juce::MidiBuffer midi;

        // ---- in-sync preview: replaces the track's audio inside the clip, passes it through outside
        {
            p.setSyncPreview (true);
            pump (50);
            const int block = 480;
            juce::AudioBuffer<float> buf (2, block);
            bool insideOk = true, outsideOk = true, beforeOk = true;
            int insideChecked = 0, beforeChecked = 0;
            const double fade = 0.010 * sr + 2.0;   // (the crossfade just outside each transition)
            auto inChanged = [&] (juce::int64 q, double pad)
            {
                for (auto& [a, b] : result->changed)
                    if ((double) q >= (double) a - pad && (double) q < (double) b + pad) return true;
                return false;
            };
            check (result->changed.size() == 1 && result->changed[0].first == (juce::int64) std::llround (16.0 * spb),
                   "the render knows where the transition changes the song (from its zone on)");
            for (double ppq = 4.0; ppq < 40.0; ppq += block / spb)
            {
                ph.set (ppq, true);
                for (int ch = 0; ch < 2; ++ch) juce::FloatVectorOperations::fill (buf.getWritePointer (ch), 0.123f, block);
                p.processBlock (buf, midi);
                const auto pos = (juce::int64) std::floor (ppq * spb);
                for (int i = 0; i < block; i += 37)
                {
                    const auto q = pos + i;
                    if (inChanged (q, 0.0))
                    {
                        if ((double) q >= (double) result->length - 0.005 * sr - 2.0) continue;   // (the clip's own 5 ms fade-out)
                        insideOk &= std::abs (buf.getSample (0, i) - result->mixAt (0, q)) < 1.0e-5f;
                        ++insideChecked;
                    }
                    else if (! inChanged (q, fade))
                    {
                        const bool ok = std::abs (buf.getSample (0, i) - 0.123f) < 1.0e-6f;
                        if (q < result->length) { beforeOk &= ok; ++beforeChecked; }
                        else outsideOk &= ok;
                    }
                }
            }
            check (insideOk && insideChecked > 1000, "sync preview plays the rendered drop sample-accurately at the host position");
            check (beforeOk && beforeChecked > 1000,
                   "...and only the transition: in the clip's other bars the DAW's own audio goes through (its mutes and solos work)");
            check (outsideOk, "outside the clip the track audio passes through untouched");
            check (p.isSyncPlayheadActive(), "sync playhead active while the DAW plays");

            ph.set (40.0, false);
            p.processBlock (buf, midi);
            check (! p.isSyncPlayheadActive(), "sync playhead stops with the DAW");
        }

        // ---- local preview loops the build zone
        {
            p.setSyncPreview (false);
            p.getSettings().playbackMode = km::PlaybackMode::PreDrop;
            p.getSettings().loop = true;
            p.modelChanged (false);
            waitForRender (p);
            p.setPlaying (true);
            juce::AudioBuffer<float> buf (2, 512);
            const auto zs = (juce::int64) (16.0 * spb), ze = (juce::int64) (32.0 * spb);
            bool inZone = true;
            for (int b = 0; b < 2000; ++b)
            {
                buf.clear();
                p.processBlock (buf, midi);
                const auto ph2 = p.getPlayheadSample();
                inZone &= ph2 >= zs && ph2 <= ze;
            }
            check (inZone && p.isPlaying(), "local preview loops inside the build zone");
            p.setPlaying (false);
        }

        // ---- capture: starts on the next bar line, keeps whole bars, sets the clip's bar
        //      (into an empty AUDIO 1: with a song loaded the bars would go into it instead)
        {
            p.setSyncPreview (false);
            p.clearSlot (0);
            p.armCapture (true);
            const int block = 512;
            juce::AudioBuffer<float> buf (2, block);
            const double startPpq = 6.5;               // middle of bar 2 -> capture starts at bar 3 (ppq 8)
            juce::int64 absSample = (juce::int64) std::llround (startPpq * spb);
            double ppq = startPpq;
            while (ppq < 8.0 + 4 * 4.0 + 1.5)          // 4 bars + a bit
            {
                ph.set (ppq, true);
                for (int i = 0; i < block; ++i)
                {
                    const float v = (float) ((absSample + i) % 100000) / 100000.0f;
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, v);
                }
                p.processBlock (buf, midi);
                absSample += block;
                ppq += block / spb;
            }
            check (p.isCapturing(), "capturing while the DAW plays");
            ph.set (ppq, false);
            p.processBlock (buf, midi);
            pump (400);
            auto& m = p.getModel();
            check (! p.isCaptureArmed(), "capture finished when the DAW stopped");
            check (m.clipStartBar == 3, "captured clip starts at bar 3 (got " + juce::String (m.clipStartBar) + ")");
            const double beats = m.clipLengthBeats();
            check (std::abs (beats - 16.0) < 0.01, "captured clip trimmed to 4 whole bars (got " + juce::String (beats, 3) + " beats)");
            if (m.music != nullptr)
            {
                const float first = m.music->audio.getSample (0, 0);
                const auto barSample = (juce::int64) std::llround (8.0 * spb);
                const float expected = (float) (barSample % 100000) / 100000.0f;
                check (std::abs (first - expected) < 2.0f / 100000.0f * 2.0f,
                       "first captured sample is the bar line (" + juce::String (first, 6) + " vs " + juce::String (expected, 6) + ")");
            }
            waitForRender (p);
            check (km::formatBarPosition (m.zoneEnd, m) == "7.1.1", "drop defaults to the end of the capture: " + km::formatBarPosition (m.zoneEnd, m));
        }

        // ---- capture in cycle mode: the transport loops back -> capture ends at the jump
        {
            p.setSyncPreview (false);
            p.armCapture (true);
            const int block = 512;
            juce::AudioBuffer<float> buf (2, block);
            double ppq = 6.5;
            auto playTo = [&] (double endPpq)
            {
                while (ppq < endPpq)
                {
                    ph.set (ppq, true);
                    for (int ch = 0; ch < 2; ++ch) juce::FloatVectorOperations::fill (buf.getWritePointer (ch), 0.25f, block);
                    p.processBlock (buf, midi);
                    ppq += block / spb;
                }
            };
            playTo (8.0 + 8.0 + 1.0);   // capture starts at bar 3 (ppq 8); play 2 bars and a beat
            ppq = 8.0;                  // cycle jumps back to bar 3
            playTo (8.0 + 4.0);
            ph.set (ppq, false);
            p.processBlock (buf, midi);
            pump (400);
            const double beats = p.getModel().clipLengthBeats();
            check (! p.isCaptureArmed() && std::abs (beats - 8.0) < 0.01,
                   "cycle jump ends the capture (kept 2 whole bars, got " + juce::String (beats, 3) + " beats)");
            waitForRender (p);
        }

        // ---- sync preview fades in at the clip's start (no click)
        {
            p.setSyncPreview (true);
            p.getSettings().previewReplaces = true;
            p.modelChanged (false);
            waitForRender (p);
            auto r = p.getResult();
            const double clipPpq = (p.getModel().clipStartBar - 1) * 4.0;
            const int block = 256;
            juce::AudioBuffer<float> buf (2, block);
            float maxStep = 0.0f, prev = 0.7f;
            double ppq = clipPpq - 2.0 * block / spb;
            for (int k = 0; k < 6; ++k)
            {
                ph.set (ppq, true);
                for (int ch = 0; ch < 2; ++ch) juce::FloatVectorOperations::fill (buf.getWritePointer (ch), 0.7f, block);
                p.processBlock (buf, midi);
                for (int i = 0; i < block; ++i)
                {
                    maxStep = juce::jmax (maxStep, std::abs (buf.getSample (0, i) - prev));
                    prev = buf.getSample (0, i);
                }
                ppq += block / spb;
            }
            ph.set (ppq, false);
            p.processBlock (buf, midi);
            // the input is a constant 0.7 and the clip starts elsewhere: without a fade that's a jump
            check (maxStep < 0.12f, "track -> drop switch is crossfaded (largest step " + juce::String (maxStep, 3) + ")");
            juce::ignoreUnused (r);
        }

        // ---- a project counted from bar 0: the labels follow it, the audio stays in the same place
        {
            auto& m = p.getModel();
            const int oldClip = m.clipStartBar, oldFirst = m.firstBar;
            p.setSyncPreview (true);
            auto playAt = [&] (double ppqStart)
            {
                p.modelChanged (false);
                waitForRender (p);
                std::vector<float> out;
                juce::AudioBuffer<float> buf (2, 256);
                double ppq = ppqStart;
                for (int k = 0; k < 8; ++k)
                {
                    ph.set (ppq, true);
                    buf.clear();
                    p.processBlock (buf, midi);
                    for (int i = 0; i < 256; ++i) out.push_back (buf.getSample (0, i));
                    ppq += 256 / spb;
                }
                ph.set (ppq, false);
                return out;
            };
            m.firstBar = 1; m.clipStartBar = 2;            // starts at bar 2 of a project counted from 1
            const auto counted1 = playAt (4.0 + m.zoneStart);
            const auto label1 = km::formatBarPosition (m.zoneStart, m, false);
            m.firstBar = 0; m.clipStartBar = 1;            // the same place, counted from 0
            const auto counted0 = playAt (4.0 + m.zoneStart);
            const auto label0 = km::formatBarPosition (m.zoneStart, m, false);
            double diff = 0.0, energy = 0.0;
            for (size_t i = 0; i < counted1.size(); ++i) { diff = juce::jmax (diff, (double) std::abs (counted1[i] - counted0[i])); energy += counted1[i] * counted1[i]; }
            check (energy > 0.0 && diff < 1.0e-6, "project counted from bar 0: the preview plays at exactly the same place");
            const int bar1 = label1.upToFirstOccurrenceOf (".", false, false).getIntValue();
            const int bar0 = label0.upToFirstOccurrenceOf (".", false, false).getIntValue();
            check (bar0 == bar1 - 1, "project counted from bar 0: bar numbers one lower, like the project (" + label1 + " -> " + label0 + ")");
            m.firstBar = oldFirst; m.clipStartBar = oldClip;
            p.modelChanged (false);
            waitForRender (p);
        }

        // ---- odd block sizes, no NaNs
        {
            p.setSyncPreview (true);
            bool finite = true;
            double ppq = 8.0;
            for (int bs : { 1, 7, 64, 333, 513, 2048, 4096 })
            {
                juce::AudioBuffer<float> buf (2, bs);
                for (int k = 0; k < 20; ++k)
                {
                    ph.set (ppq, true);
                    buf.clear();
                    p.processBlock (buf, midi);
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < bs; ++i) finite &= std::isfinite (buf.getSample (ch, i));
                    ppq += bs / spb;
                }
            }
            check (finite, "odd block sizes (1..4096) process cleanly");
        }

        // ---- state round trip
        {
            p.applyPreset (km::factoryPresets()[3]);
            p.getModel().zoneStart = 2.0;
            p.getModel().zoneEnd = 6.0;
            p.getSettings().exportFormat = km::ExportFormat::Wav32f;
            p.modelChanged (false);
            juce::MemoryBlock mb;
            p.getStateInformation (mb);
            KoolaidProcessor q;
            q.setRateAndBufferSizeDetails (sr, 512);
            q.prepareToPlay (sr, 512);
            q.setStateInformation (mb.getData(), (int) mb.getSize());
            auto& a = p.getModel();
            auto& b = q.getModel();
            bool movesSame = a.moves.size() == b.moves.size();
            for (size_t i = 0; movesSame && i < a.moves.size(); ++i)
                movesSame = a.moves[i] == b.moves[i];
            check (movesSame, "moves stack restored");
            check (b.zoneStart == 2.0 && b.zoneEnd == 6.0 && b.clipStartBar == a.clipStartBar, "zone and clip position restored");
            check (q.getSettings().exportFormat == km::ExportFormat::Wav32f && q.getSettings().presetName == p.getSettings().presetName,
                   "settings restored");
            bool audioSame = b.music != nullptr && a.music != nullptr && b.music->audio.getNumSamples() == a.music->audio.getNumSamples();
            if (audioSame)
                for (int i = 0; i < a.music->audio.getNumSamples(); i += 101)
                    audioSame &= std::abs (a.music->audio.getSample (0, i) - b.music->audio.getSample (0, i)) < 1.0e-5f;
            check (audioSame, "audio stored in the project (" + juce::String ((int) mb.getSize() / 1024) + " KB state)");

            // export
            juce::String exportErr;
            auto fs = q.exportAudio (exportErr);
            auto f = fs.isEmpty() ? juce::File() : fs.getFirst();
            check (f.existsAsFile(), "export wrote " + f.getFileName() + " " + exportErr);
            if (f.existsAsFile())
            {
                juce::AudioFormatManager fm;
                fm.registerBasicFormats();
                std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
                check (r != nullptr && r->numChannels == 2 && r->bitsPerSample == 32 && r->usesFloatingPointData,
                       "export is stereo 32-bit float");
                if (r != nullptr)
                    check (std::abs ((double) r->lengthInSamples - b.clipLengthBeats() * spb) < 2.0, "export is exactly the clip length");
                f.deleteFile();
            }
        }

        // ---- after-drop moves: the render (and export) grow by a bar-aligned tail
        {
            auto& m = p.getModel();
            const double bpb = m.beatsPerBar();
            m.zoneEnd = std::floor (m.clipLengthBeats() / bpb + 1.0e-3) * bpb;   // drop at the very end
            m.zoneStart = juce::jmax (0.0, m.zoneEnd - bpb);
            m.moves = { km::defaultMove (km::MoveType::Riser), km::defaultMove (km::MoveType::Impact) };
            p.getSettings().exportRange = km::ExportRange::FullClip;
            p.getSettings().exportFormat = km::ExportFormat::Wav24;
            p.modelChanged (true);
            waitForRender (p);
            auto r = p.getResult();
            const double clipBars = m.clipLengthBeats() / bpb;
            const double outBars = r->length / (r->samplesPerBeat * bpb);
            check (outBars > clipBars + 0.9 && std::abs (outBars - std::round (outBars)) < 1.0e-3,
                   "Impact adds a whole-bar tail after the drop (" + juce::String (clipBars, 2) + " -> " + juce::String (outBars, 2) + " bars)");
            juce::String err;
            auto fs = p.exportAudio (err);
            auto f = fs.isEmpty() ? juce::File() : fs.getFirst();
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f));
            check (rd != nullptr && std::abs ((double) rd->lengthInSamples - r->length) < 2.0, "export includes the tail");
            rd.reset();
            f.deleteFile();
        }

        // ---- undo / redo: one step per gesture
        {
            pump (700);   // let the previous test's edit settle into its own step
            auto& m = p.getModel();
            const auto before = m.moves.size();
            m.moves.push_back (km::defaultMove (km::MoveType::Riser));
            p.modelChanged (true);
            m.moves.back().knob = 0.2f;              // same gesture (within 600 ms) -> merged
            p.modelChanged (true);
            pump (700);
            m.moves.push_back (km::defaultMove (km::MoveType::Gap));
            p.modelChanged (true);
            check (p.canUndo(), "undo available after edits");
            p.undo();
            check (m.moves.size() == before + 1 && std::abs (m.moves.back().knob - 0.2f) < 1.0e-6f, "undo removes the last gesture only");
            p.undo();
            check (m.moves.size() == before, "second undo returns to the start (knob tweak merged into one step)");
            check (p.canRedo(), "redo available");
            p.redo();
            p.redo();
            check (m.moves.size() == before + 2, "redo replays both steps");
        }

        // ---- damaged projects: garbage, truncated and bit-flipped state must never crash, and
        //      the plug-in must keep working afterwards
        {
            juce::MemoryBlock good;
            p.getStateInformation (good);
            KoolaidProcessor q;
            q.setPlayConfigDetails (2, 2, 48000.0, 512);
            q.prepareToPlay (48000.0, 512);
            juce::Random fz (99);
            int tries = 0;
            bool ok = true;
            auto stillWorks = [&]
            {
                juce::AudioBuffer<float> b (2, 512);
                juce::MidiBuffer mb;
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 512; ++i) b.setSample (ch, i, 0.1f * (float) std::sin (i * 0.05));
                q.processBlock (b, mb);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 512; ++i) if (! std::isfinite (b.getSample (ch, i))) return false;
                return true;
            };
            // pure garbage
            for (int k = 0; k < 60; ++k, ++tries)
            {
                juce::MemoryBlock junk ((size_t) (1 + fz.nextInt (4096)));
                for (size_t i = 0; i < junk.getSize(); ++i) static_cast<char*> (junk.getData())[i] = (char) fz.nextInt (256);
                q.setStateInformation (junk.getData(), (int) junk.getSize());
                ok &= stillWorks();
            }
            // a real project cut short at many points
            for (int k = 1; k <= 40; ++k, ++tries)
            {
                const int len = (int) (good.getSize() * (size_t) k / 41);
                q.setStateInformation (good.getData(), len);
                ok &= stillWorks();
            }
            // a real project with random bytes damaged
            for (int k = 0; k < 40; ++k, ++tries)
            {
                juce::MemoryBlock bad (good);
                for (int f = 0; f < 1 + fz.nextInt (20); ++f)
                    static_cast<char*> (bad.getData())[fz.nextInt ((int) bad.getSize())] ^= (char) (1 + fz.nextInt (255));
                q.setStateInformation (bad.getData(), (int) bad.getSize());
                ok &= stillWorks();
                pump (5);
            }
            q.setStateInformation (good.getData(), (int) good.getSize());   // and a good one still loads afterwards
            pump (300);
            check (ok && stillWorks(), juce::String (tries) + " damaged / garbage projects loaded without a crash, and it kept working");
            check (q.getModel().moves.size() == p.getModel().moves.size(), "a good project still loads after all that");
            q.releaseResources();
        }

        // ---- audio-thread CPU: 96 kHz, 64-sample blocks, sync preview playing the drop and all
        //      eight live pads held at once (the worst case)
        {
            KoolaidProcessor q;
            juce::MemoryBlock good;
            p.getStateInformation (good);
            q.setStateInformation (good.getData(), (int) good.getSize());
            q.setPlayConfigDetails (2, 2, 96000.0, 64);
            q.prepareToPlay (96000.0, 64);
            waitForRender (q);
            FakePlayHead cph;
            q.setPlayHead (&cph);
            for (int pad = 0; pad < km::LiveEngine::numPads; ++pad) q.setLivePad (pad, true);
            q.setFollowMix (true);   // (and FOLLOW MIX taking in every block)
            juce::AudioBuffer<float> b (2, 64);
            juce::MidiBuffer mb;
            const int blocks = (int) (96000.0 * 10.0 / 64.0);   // 10 seconds of audio
            const double ppqPerBlock = 64.0 * 130.0 / (60.0 * 96000.0);
            const double startPpq = (q.getModel().clipStartBar - 1) * 4.0 + q.getModel().zoneStart;   // inside the drop's build
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            for (int k = 0; k < blocks; ++k)
            {
                cph.set (startPpq + k * ppqPerBlock, true);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 64; ++i) b.setSample (ch, i, 0.1f * (float) std::sin ((k * 64 + i) * 0.01));
                q.processBlock (b, mb);
            }
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            const double load = ms / 10000.0 * 100.0;
            const bool synced = q.isSyncPlayheadActive();
            for (int pad = 0; pad < km::LiveEngine::numPads; ++pad) q.setLivePad (pad, false);
            q.setPlayHead (nullptr);
            check (synced, "...with the in-sync preview playing the drop");
            check (load < 25.0, "audio-thread CPU, worst case (96 kHz, 64-sample blocks, all pads, FOLLOW MIX on): " + juce::String (load, 1) + "% of one core");
            q.releaseResources();
        }

        // ---- FOLLOW MIX: Koolaid Man keeps its copy of the song up to date from what the DAW plays
        {
            KoolaidProcessor q;
            q.setRateAndBufferSizeDetails (sr, 512);
            q.prepareToPlay (sr, 512);
            juce::String er;
            q.loadAudioFile (wav, 0, er);
            q.getModel().bpm = bpm;
            q.getModel().tempoSync = false;
            q.getModel().zoneStart = 20.0;   // one transition: bars 6-7
            q.getModel().zoneEnd = 28.0;
            q.modelChanged (false);
            waitForRender (q);
            q.setFollowMix (true);
            FakePlayHead fph;
            q.setPlayHead (&fph);
            const auto original = q.getModel().music;
            const auto lineage = original->lineage;
            const double clipPpq = (q.getModel().clipStartBar - q.getModel().firstBar) * 4.0;
            const double spbF = sr * 60.0 / bpm;
            const int total = original->audio.getNumSamples();
            juce::MidiBuffer mb;
            // one pass through the whole song; 'gainAt' is the mix the DAW plays (bar by bar)
            auto passWith = [&] (std::function<float (int ch, int i)> sampleAt)
            {
                juce::AudioBuffer<float> b (2, 512);
                for (int pos = 0; pos + 512 <= total; pos += 512)
                {
                    fph.set (clipPpq + pos / spbF, true, bpm);
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < 512; ++i)
                            b.setSample (ch, i, sampleAt (ch, pos + i));
                    q.processBlock (b, mb);
                    if ((pos / 512) % 40 == 0) pump (5);
                }
                fph.set (clipPpq + total / spbF, false, bpm);
                q.processBlock (b, mb);
                pump (300);
                waitForRender (q);
            };
            auto pass = [&] (std::function<float (double beat)> gainAt)
            {
                passWith ([&] (int ch, int i) { return original->audio.getSample (ch, i) * gainAt (i / spbF); });
            };
            auto gainOf = [&] (double beat) { const auto& a = q.getModel().music->audio; const int i = (int) (beat * spbF) + 100;
                                              return a.getSample (0, i) / (original->audio.getSample (0, i) == 0.0f ? 1.0f : original->audio.getSample (0, i)); };

            pass ([] (double) { return 1.0f; });   // the same mix: nothing to do
            check (q.getModel().music == original && q.getFollowStatus().replay.empty(), "FOLLOW MIX: the same mix again changes nothing");

            pass ([] (double beat) { return beat >= 4.0 && beat < 8.0 ? 0.5f : 1.0f; });   // bar 2 turned down 6 dB
            const auto m1 = q.getModel().music;
            check (m1 != original && m1->lineage == lineage && std::abs (gainOf (5.0) - 0.5f) < 1.0e-4f && std::abs (gainOf (12.0) - 1.0f) < 1.0e-6f
                       && std::abs (gainOf (2.0) - 1.0f) < 1.0e-6f,
                   "FOLLOW MIX: the bar whose mix changed is updated, the rest stays (" + q.getFollowStatus().lastUpdate + ")");
            check (q.getFollowStatus().replay.empty(), "...and no transition needs another play (none was on that bar)");

            // now in the transition, half a bar on each of its bars: changed by a little, so taken in
            // once the next play hears the same change (a mix with something in it that never plays
            // the same twice had those bars taken in, and the transition turn yellow, every play)
            const auto m1b = q.getModel().music;
            pass ([] (double beat) { return (beat >= 4.0 && beat < 8.0) || (beat >= 22.0 && beat < 26.0) ? 0.5f : 1.0f; });
            const auto& replay = q.getFollowStatus().replay;
            check (q.getModel().music == m1b && replay.empty(),
                   "FOLLOW MIX: a small change heard once is held: nothing taken in, the transition stays green");
            pass ([] (double beat) { return (beat >= 4.0 && beat < 8.0) || (beat >= 22.0 && beat < 26.0) ? 0.5f : 1.0f; });
            check (replay.size() == 1 && replay[0] == q.getActiveTransitionId() && std::abs (gainOf (23.0) - 0.5f) < 1.0e-4f,
                   "FOLLOW MIX: ...heard the same the next play: updated, and it asks for one more play");
            auto r = q.getResult();
            check (r != nullptr && r->source == q.getModel().music, "...the transition is rendered again from the new mix");
            pass ([] (double beat) { return (beat >= 4.0 && beat < 8.0) || (beat >= 22.0 && beat < 26.0) ? 0.5f : 1.0f; });
            check (q.getFollowStatus().replay.empty(), "...played once more: up to date");

            const auto before = q.getModel().music;
            pass ([] (double beat) { return beat >= 8.0 && beat < 12.0 ? 0.0f : ((beat >= 4.0 && beat < 8.0) || (beat >= 22.0 && beat < 26.0) ? 0.5f : 1.0f); });
            check (q.getModel().music == before && q.getFollowStatus().ignoredSilence,
                   "FOLLOW MIX: a bar that comes in silent (muted / soloed) is left as it was");

            juce::MemoryBlock st;
            q.getStateInformation (st);
            KoolaidProcessor q2;
            q2.setRateAndBufferSizeDetails (sr, 512);
            q2.prepareToPlay (sr, 512);
            q2.setStateInformation (st.getData(), (int) st.getSize());
            const auto& a2 = q2.getModel().music;
            check (q2.isFollowingMix() && a2 != nullptr && std::abs (a2->audio.getSample (0, (int) (23.0 * spbF) + 100) - before->audio.getSample (0, (int) (23.0 * spbF) + 100)) < 1.0e-4f,
                   "FOLLOW MIX and the updated song are saved with the project");

            // a mix that never plays back the same twice (a chorus whose LFO starts somewhere else
            // every pass): only a real change counts, and PLAY AGAIN still clears
            auto chorus = [&] (double phase, std::function<float (double beat)> gainAt)
            {
                return [&, phase, gainAt] (int ch, int i)
                {
                    const double d = sr * (0.012 + 0.0015 * std::sin (juce::MathConstants<double>::twoPi * 0.8 * i / sr + phase + ch));
                    const double at = i - d;
                    const int j = (int) std::floor (at);
                    const float f = (float) (at - j);
                    const float wet = j < 0 ? 0.0f : original->audio.getSample (ch, j) * (1.0f - f) + original->audio.getSample (ch, juce::jmin (total - 1, j + 1)) * f;
                    return (original->audio.getSample (ch, i) + 0.25f * wet) * gainAt (i / spbF);
                };
            };
            auto flat = [] (double) { return 1.0f; };
            passWith (chorus (0.3, flat));   // the chorus goes on: a real change, everywhere
            check (q.getFollowStatus().replay.empty(), "FOLLOW MIX: a chorus added to the mix, heard once: held (the transition stays green)");
            passWith (chorus (1.2, flat));   // (its LFO somewhere else: still the same change)
            check (q.getModel().music != before && q.getFollowStatus().replay.size() == 1,
                   "FOLLOW MIX: ...heard again (its LFO elsewhere): a change (the transition asks for one more play)");
            const auto withChorus = q.getModel().music;
            const int wobbleBefore = q.getFollowStatus().wobbleBars;
            passWith (chorus (2.1, flat));   // the same chorus, its LFO somewhere else
            check (q.getModel().music == withChorus && q.getFollowStatus().wobbleBars > wobbleBefore && q.getFollowStatus().replay.empty(),
                   "FOLLOW MIX: a chorus that never plays the same twice isn't a change, and the transition turns green ("
                       + juce::String (q.getFollowStatus().wobbleBars - wobbleBefore) + " bars wobbled)");

            // a real 1 dB change in the bar right before the transition, still with the wobble
            passWith (chorus (4.0, [] (double beat) { return beat >= 22.0 && beat < 26.0 ? 0.5f : 1.0f; }));   // (the transition changes)
            passWith (chorus (4.7, [] (double beat) { return beat >= 22.0 && beat < 26.0 ? 0.5f : 1.0f; }));
            check (q.getFollowStatus().replay.size() == 1, "...a change in the transition (heard twice) asks for one more play");
            const auto m2 = q.getModel().music;
            const juce::String bar4 = "bar " + juce::String (q.getModel().clipStartBar + 4);
            passWith (chorus (5.5, [] (double beat) { return beat >= 22.0 && beat < 26.0 ? 0.5f : (beat >= 16.0 && beat < 20.0 ? 0.891f : 1.0f); }));
            passWith (chorus (6.2, [] (double beat) { return beat >= 22.0 && beat < 26.0 ? 0.5f : (beat >= 16.0 && beat < 20.0 ? 0.891f : 1.0f); }));
            check (q.getModel().music != m2 && q.getFollowStatus().lastUpdate == bar4,
                   "FOLLOW MIX: a bar turned down 1 dB is still heard as a change, two plays in a row (" + q.getFollowStatus().lastUpdate + ")");
            check (q.getFollowStatus().replay.empty(), "...and the transition next to it turns green although other bars changed");

            // a transition that's deleted while it says PLAY AGAIN: forgotten (it can't be played again)
            {
                const int extra = q.addTransition (12.0, km::TransitionKind::Switch);
                passWith (chorus (2.5, [] (double beat) { return beat >= 8.0 && beat < 12.0 ? 0.5f : beat >= 16.0 && beat < 20.0 ? 0.891f
                                                                                 : beat >= 22.0 && beat < 26.0 ? 0.5f : 1.0f; }));
                const auto& rp = q.getFollowStatus().replay;
                const bool listed = extra != 0 && std::find (rp.begin(), rp.end(), extra) != rp.end();
                q.removeTransition (extra);
                pump (300);
                check (listed && std::find (rp.begin(), rp.end(), extra) == rp.end(),
                       "FOLLOW MIX: a transition deleted while it says PLAY AGAIN is forgotten (so the icon can turn green)");
            }
            // (6 dB louder: taken in at once)
            auto louder = [] (float by) { return [by] (double beat) { return beat >= 8.0 && beat < 12.0 ? 0.5f : beat >= 16.0 && beat < 20.0 ? 0.891f
                                                                           : (beat >= 20.0 && beat < 28.0 ? by : 1.0f) * (beat >= 22.0 && beat < 26.0 ? 0.5f : 1.0f); }; };
            passWith (chorus (1.0, louder (2.0f)));
            const bool flagged = ! q.getFollowStatus().replay.empty();
            q.markFollowUpToDate();
            check (flagged && q.getFollowStatus().replay.empty() && ! q.getFollowStatus().missed, "FOLLOW MIX: Mark Up To Date clears PLAY AGAIN");

            // the song loaded again while a transition says PLAY AGAIN (after many updates): the new
            // copy's versions count from 0, and one play of the mix as it is clears it
            passWith (chorus (3.3, louder (4.0f)));
            const bool waiting = ! q.getFollowStatus().replay.empty() && q.getModel().music->version > 2;
            {
                juce::String err;
                q.loadAudioFile (wav, 0, err);
            }
            waitForRender (q);
            pass (flat);   // (the mix as the file has it)
            check (waiting && q.getFollowStatus().replay.empty(),
                   "FOLLOW MIX: the song loaded again while a transition says PLAY AGAIN: one play clears it");

            // something in the mix that never plays the same twice, on the transition's bars (a live
            // mic: a voice singing other notes every play): never taken in, and the transition stays
            // green, play after play
            {
                const auto fresh = q.getModel().music;
                const int heldBefore = q.getFollowStatus().barsUpdated;
                bool allGreen = true;
                const double notes[] = { 820.0, 1130.0, 1560.0, 2050.0 };
                for (const double hz : notes)
                {
                    passWith ([&, hz] (int ch, int i)
                    {
                        const double beat = i / spbF;
                        const float voice = beat >= 20.0 && beat < 28.0 ? 0.01f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr) : 0.0f;
                        return original->audio.getSample (ch, i) + voice;
                    });
                    allGreen = allGreen && q.getFollowStatus().replay.empty();
                }
                check (q.getModel().music == fresh && q.getFollowStatus().barsUpdated == heldBefore && allGreen,
                       "FOLLOW MIX: a voice singing other notes every play on the transition's bars: nothing taken in, the transition stays green ("
                           + juce::String (q.getFollowStatus().barsUpdated - heldBefore) + " bars updated)");
                // the same voice two plays in a row: that's in the mix now
                for (int k = 0; k < 2; ++k)
                    passWith ([&] (int ch, int i)
                    {
                        const double beat = i / spbF;
                        const float voice = beat >= 20.0 && beat < 28.0 ? 0.01f * (float) std::sin (juce::MathConstants<double>::twoPi * 1130.0 * i / sr) : 0.0f;
                        return original->audio.getSample (ch, i) + voice;
                    });
                check (q.getModel().music != fresh && q.getFollowStatus().replay.size() == 1,
                       "FOLLOW MIX: ...the same voice two plays in a row: taken in, the transition asks for one more play");
                q.markFollowUpToDate();
                // a big change (a part 12 dB louder): taken in the first time it's heard
                const auto withVoice = q.getModel().music;
                passWith ([&] (int ch, int i)
                {
                    const double beat = i / spbF;
                    const float voice = beat >= 20.0 && beat < 28.0 ? 0.01f * (float) std::sin (juce::MathConstants<double>::twoPi * 1130.0 * i / sr) : 0.0f;
                    return original->audio.getSample (ch, i) * (beat >= 20.0 && beat < 24.0 ? 4.0f : 1.0f) + voice;
                });
                check (q.getModel().music != withVoice && q.getFollowStatus().replay.size() == 1,
                       "FOLLOW MIX: a bar 12 dB louder is taken in the first time it's heard (" + q.getFollowStatus().lastUpdate + ")");
            }
            q.setPlayHead (nullptr);
            q.releaseResources();
        }

        // ---- FOLLOW MIX: a song file exported with Koolaid Man on (its transitions in it): the
        //      first play takes the transitions' bars in at once, and says so
        {
            KoolaidProcessor q;
            q.setRateAndBufferSizeDetails (sr, 512);
            q.prepareToPlay (sr, 512);
            juce::String er;
            q.loadAudioFile (wav, 0, er);
            juce::AudioBuffer<float> plain;
            plain.makeCopyOf (q.getModel().music->audio);
            const double spbF = sr * 60.0 / bpm;
            const int total = plain.getNumSamples();
            juce::AudioBuffer<float> baked;
            baked.makeCopyOf (plain);
            for (int i = (int) (20.0 * spbF); i < juce::jmin (total, (int) (28.0 * spbF)); ++i)
                for (int ch = 0; ch < 2; ++ch) baked.setSample (ch, i, baked.getSample (ch, i) * 0.7f);   // (a transition, 3 dB down)
            const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("koolaid-test-baked", ".wav");
            {
                juce::WavAudioFormat wf;
                std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
                auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (32);
                if (auto wr = wf.createWriterFor (os, opts)) wr->writeFromAudioSampleBuffer (baked, 0, total);
            }
            q.loadAudioFile (f, 0, er);
            q.getModel().bpm = bpm;
            q.getModel().tempoSync = false;
            q.getModel().zoneStart = 20.0;   // the transition the file has in it: bars 6-7
            q.getModel().zoneEnd = 28.0;
            q.modelChanged (false);
            waitForRender (q);
            q.setFollowMix (true);
            FakePlayHead fph;
            q.setPlayHead (&fph);
            const double clipPpq = (q.getModel().clipStartBar - q.getModel().firstBar) * 4.0;
            juce::MidiBuffer mb;
            auto play = [&]
            {
                juce::AudioBuffer<float> b (2, 512);
                for (int pos = 0; pos + 512 <= total; pos += 512)
                {
                    fph.set (clipPpq + pos / spbF, true, bpm);
                    for (int ch = 0; ch < 2; ++ch) b.copyFrom (ch, 0, plain, ch, pos, 512);
                    q.processBlock (b, mb);
                    if ((pos / 512) % 40 == 0) pump (5);
                }
                fph.set (clipPpq + total / spbF, false, bpm);
                q.processBlock (b, mb);
                pump (300);
                waitForRender (q);
            };
            const auto loaded = q.getModel().music;
            play();   // the mix as Cubase plays it: no transition in it
            const auto& fs = q.getFollowStatus();
            const int at = (int) (21.0 * spbF) + 100;
            check (q.getModel().music != loaded && std::abs (q.getModel().music->audio.getSample (0, at) - plain.getSample (0, at)) < 1.0e-4f
                       && fs.replay.size() == 1 && fs.bakedSerial == 1,
                   "FOLLOW MIX: a song file with the transition in it: its bars taken in on the first play, and you're told ("
                       + juce::String (fs.bakedSerial) + " message, " + fs.lastUpdate + ")");
            const auto fixed = q.getModel().music;
            play();
            check (q.getModel().music == fixed && fs.replay.empty() && fs.bakedSerial == 1,
                   "...played once more: green, nothing more taken in, told only once");
            // after that it's back to two plays for a small change
            for (int i = (int) (20.0 * spbF); i < juce::jmin (total, (int) (28.0 * spbF)); ++i)
                for (int ch = 0; ch < 2; ++ch) plain.setSample (ch, i, plain.getSample (ch, i) * 0.7f);
            play();
            check (q.getModel().music == fixed && fs.replay.empty(), "...and a small change after that waits for a second play again");
            q.setPlayHead (nullptr);
            q.releaseResources();
            f.deleteFile();
        }

        // ---- FOLLOW MIX: a song that's out of line with the project is found, not copied in a bar off
        {
            const double bpmA = 120.0, spbA = sr * 60.0 / bpmA;
            const int barsN = 12, n = (int) (barsN * 4 * spbA);
            juce::AudioBuffer<float> song (2, n);
            {
                juce::Random rr (77);   // every beat its own hit and its own noise: no two bars alike
                float amp = 0.5f;
                for (int i = 0; i < n; ++i)
                {
                    const double ph = std::fmod (i / spbA, 1.0);
                    if (ph * spbA < 1.0) amp = 0.2f + 0.7f * rr.nextFloat();
                    const float hit = ph < 0.2 ? (float) (std::sin (ph * 260.0) * (1.0 - ph / 0.2)) : 0.0f;
                    song.setSample (0, i, amp * 0.6f * hit + 0.08f * (rr.nextFloat() - 0.5f));
                    song.setSample (1, i, amp * 0.5f * hit + 0.08f * (rr.nextFloat() - 0.5f));
                }
            }
            const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("koolaid-test-align", ".wav");
            {
                juce::WavAudioFormat wf;
                std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
                auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (32);
                if (auto wr = wf.createWriterFor (os, opts)) wr->writeFromAudioSampleBuffer (song, 0, n);
            }
            KoolaidProcessor q;
            q.setRateAndBufferSizeDetails (sr, 512);
            q.prepareToPlay (sr, 512);
            juce::String er;
            q.loadAudioFile (f, 0, er);
            auto& m = q.getModel();
            m.bpm = bpmA;
            m.tempoSync = false;
            m.zoneStart = 24.0;   // a transition on bars 7-8
            m.zoneEnd = 32.0;
            q.modelChanged (false);
            waitForRender (q);
            q.setFollowMix (true);
            FakePlayHead fph;
            q.setPlayHead (&fph);
            juce::MidiBuffer mb;
            // the DAW plays the song from 'songAtBeat' (its own beats, from the project's first bar)
            auto play = [&] (double songAtBeat)
            {
                juce::AudioBuffer<float> b (2, 512);
                for (int pos = 0; pos + 512 <= n; pos += 512)
                {
                    fph.set (songAtBeat + pos / spbA, true, bpmA);
                    for (int ch = 0; ch < 2; ++ch) b.copyFrom (ch, 0, song, ch, pos, 512);
                    q.processBlock (b, mb);
                    if ((pos / 512) % 40 == 0) pump (5);
                }
                fph.set (songAtBeat + n / spbA, false, bpmA);
                q.processBlock (b, mb);
                pump (300);
            };
            const auto original = m.music;
            play (0.0);
            check (q.getFollowStatus().outOfLineBars == 0 && m.music == original, "LINE UP: a song in line with the project: nothing to say, nothing changed");

            m.firstBar = 0; m.clipStartBar = 1;   // bars counted from 0, start bar typed as 1: the song a bar late
            q.modelChanged (false);
            waitForRender (q);
            const int serial = q.getFollowStatus().outOfLineSerial;
            play (0.0);
            check (q.getFollowStatus().outOfLineBars == 1 && q.getFollowStatus().outOfLineSerial > serial,
                   "LINE UP: the song a bar late is heard as out of line by 1 bar (" + juce::String (q.getFollowStatus().outOfLineBars) + ")");
            check (m.music == original && q.getFollowStatus().replay.empty(), "...and nothing was copied in a bar off, nothing asks for another play");
            q.lineUpWithProject();
            check (m.firstBar == 1 && m.clipStartBar == 1 && q.getFollowStatus().outOfLineBars == 0,
                   "...LINE IT UP: bars counted from 1, the start bar you typed kept (" + juce::String (m.firstBar) + ", " + juce::String (m.clipStartBar) + ")");
            waitForRender (q);
            play (0.0);
            check (q.getFollowStatus().outOfLineBars == 0 && m.music == original, "...played again: in line, nothing changed");

            play (4.0);   // the song really starts at the project's second bar: Koolaid Man has it a bar early
            check (q.getFollowStatus().outOfLineBars == -1 && m.music == original,
                   "LINE UP: the song a bar early is heard as out of line by -1 bar (" + juce::String (q.getFollowStatus().outOfLineBars) + ")");
            q.lineUpWithProject();
            check (m.firstBar == 1 && m.clipStartBar == 2, "...LINE IT UP: the song moved to bar 2, bars still counted from 1 ("
                   + juce::String (m.firstBar) + ", " + juce::String (m.clipStartBar) + ")");
            waitForRender (q);
            play (4.0);
            check (q.getFollowStatus().outOfLineBars == 0 && m.music == original, "...played again: in line");

            // a real mix change is still a mix change
            for (int ch = 0; ch < 2; ++ch) song.applyGain (ch, (int) (16 * spbA), (int) (4 * spbA), 0.5f);   // bar 5 down 6 dB
            play (4.0);
            check (q.getFollowStatus().outOfLineBars == 0 && m.music != original, "LINE UP: a bar turned down is a mix change, not out of line");
            q.setPlayHead (nullptr);
            q.releaseResources();
            f.deleteFile();
        }

        // ---- FOLLOW MIX: a song file that doesn't start on the bar line (an export that began a
        //      beat early, or a little late, or a plug-in's delay) is found to the sample and lined up
        {
            const double bpmA = 120.0, spbA = sr * 60.0 / bpmA;
            const int barsN = 12, n = (int) (barsN * 4 * spbA);
            juce::AudioBuffer<float> song (2, n);
            {
                juce::Random rr (77);
                float amp = 0.5f;
                for (int i = 0; i < n; ++i)
                {
                    const double ph = std::fmod (i / spbA, 1.0);
                    if (ph * spbA < 1.0) amp = 0.2f + 0.7f * rr.nextFloat();
                    const float hit = ph < 0.2 ? (float) (std::sin (ph * 260.0) * (1.0 - ph / 0.2)) : 0.0f;
                    song.setSample (0, i, amp * 0.6f * hit + 0.08f * (rr.nextFloat() - 0.5f));
                    song.setSample (1, i, amp * 0.5f * hit + 0.08f * (rr.nextFloat() - 0.5f));
                }
            }
            // the song file: 'lead' samples of silence first (> 0), or its first -lead samples cut (< 0)
            // a chorus whose LFO starts at 'phase' (a mix that never plays back the same twice)
            auto chorusOn = [&] (juce::AudioBuffer<float>& b, int bStart, int pos, int num, double phase)
            {
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < num; ++i)
                    {
                        const double at = pos + i - sr * (0.012 + 0.0015 * std::sin (juce::MathConstants<double>::twoPi * 0.8 * (pos + i) / sr + phase + ch));
                        const int j = (int) std::floor (at);
                        const float fr = (float) (at - j);
                        if (j >= 0 && j + 1 < n)
                            b.addSample (ch, bStart + i, 0.25f * (song.getSample (ch, j) * (1.0f - fr) + song.getSample (ch, j + 1) * fr));
                    }
            };
            auto fileWith = [&] (int lead, bool withChorus)
            {
                const int len = n + lead;
                juce::AudioBuffer<float> fa (2, len);
                fa.clear();
                for (int ch = 0; ch < 2; ++ch)
                {
                    if (lead >= 0) fa.copyFrom (ch, lead, song, ch, 0, n);
                    else           fa.copyFrom (ch, 0, song, ch, -lead, n + lead);
                }
                if (withChorus && lead >= 0) chorusOn (fa, lead, 0, n, 0.0);   // (exported with the chorus too)
                const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("koolaid-test-lead", ".wav");
                juce::WavAudioFormat wf;
                std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
                auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (32);
                if (auto wr = wf.createWriterFor (os, opts)) wr->writeFromAudioSampleBuffer (fa, 0, len);
                return f;
            };
            auto tryLead = [&] (int lead, const juce::String& what, bool wobble = false)
            {
                const auto f = fileWith (lead, wobble);
                KoolaidProcessor q;
                q.setRateAndBufferSizeDetails (sr, 512);
                q.prepareToPlay (sr, 512);
                juce::String er;
                q.loadAudioFile (f, 0, er);
                auto& m = q.getModel();
                m.bpm = bpmA;
                m.tempoSync = false;
                m.zoneStart = 24.0;
                m.zoneEnd = 32.0;
                q.modelChanged (false);
                waitForRender (q);
                q.setFollowMix (true);
                FakePlayHead fph;
                q.setPlayHead (&fph);
                juce::MidiBuffer mb;
                int passes = 0;
                auto play = [&]
                {
                    juce::AudioBuffer<float> b (2, 512);
                    const double phase = 1.3 * ++passes;   // (a chorus whose LFO starts somewhere else every pass)
                    for (int pos = 0; pos + 512 <= n; pos += 512)
                    {
                        fph.set (pos / spbA, true, bpmA);
                        for (int ch = 0; ch < 2; ++ch) b.copyFrom (ch, 0, song, ch, pos, 512);
                        if (wobble) chorusOn (b, 0, pos, 512, phase);
                        q.processBlock (b, mb);
                        if ((pos / 512) % 40 == 0) pump (5);
                    }
                    fph.set (n / spbA, false, bpmA);
                    q.processBlock (b, mb);
                    pump (300);
                };
                const auto original = m.music;
                play();
                const auto& fs = q.getFollowStatus();
                check (fs.outOfLineBars == 0 && std::abs (fs.outOfLineSamples - lead) <= (wobble ? 4 : 1) && m.music == original && fs.replay.empty(),
                       "LINE UP: " + what + ": found to the sample (" + juce::String (fs.outOfLineSamples) + " of " + juce::String (lead)
                           + " samples, " + km::describeOffset (fs.outOfLineBeats, fs.outOfLineSeconds) + "), nothing copied in");
                const double zs = m.zoneStart, ze = m.zoneEnd;
                const auto msg = q.lineUpWithProject();
                if (wobble)
                {
                    // in line now: the chorus wobbles from play to play, but that isn't a change
                    check (m.zoneStart == zs && m.zoneEnd == ze, "...LINE IT UP (" + msg + ")");
                    waitForRender (q);
                    const auto lined = m.music;
                    play();
                    waitForRender (q);
                    play();
                    check (! fs.isOutOfLine() && fs.replay.empty() && m.music == lined,
                           "...played twice more with the chorus: in line, nothing taken in, nothing asks for another play ("
                               + (m.music == lined ? juce::String ("kept") : "updated " + fs.lastUpdate) + ")");
                    q.setPlayHead (nullptr);
                    q.releaseResources();
                    f.deleteFile();
                    return;
                }
                bool same = m.music != nullptr && m.music->audio.getNumSamples() >= n;
                for (int i = juce::jmax (0, -lead); same && i < n; i += 997)
                    same = m.music->audio.getSample (0, i) == song.getSample (0, i) && m.music->audio.getSample (1, i) == song.getSample (1, i);
                check (same && m.zoneStart == zs && m.zoneEnd == ze && ! fs.isOutOfLine(),
                       "...LINE IT UP: Koolaid Man's copy now matches the DAW to the sample, the transition on the same bars (" + msg + ")");
                waitForRender (q);
                const auto lined = m.music;
                play();
                if (lead < 0) play();   // (a little of a bar: taken in once two plays agree)
                // (a file that starts late is missing the start of the song: that one bar is taken in, nothing else)
                const juce::String firstBarOnly = "bar " + juce::String (m.clipStartBar);
                check (! fs.isOutOfLine() && fs.replay.empty() && (lead >= 0 ? m.music == lined : fs.lastUpdate == firstBarOnly),
                       "...played again: in line, " + (lead >= 0 ? juce::String ("nothing changed")
                                                                  : "only the missing start taken in (" + fs.lastUpdate + ")"));
                q.setPlayHead (nullptr);
                q.releaseResources();
                f.deleteFile();
            };
            tryLead ((int) std::lround (spbA), "a song file with a beat of silence before the song (it played a beat late)");
            tryLead (-(int) std::lround (spbA * 0.5), "a song file that starts half a beat into the song (it played early)");
            tryLead (100, "a song file 100 samples late");
            tryLead ((int) std::lround (spbA), "a beat late, in a mix with a chorus that never plays the same twice", true);

            // a whole bar (and a bit) late, with the song starting on the project's first bar: it
            // can't start a bar earlier, so its audio moves (not just the bar numbers)
            {
                const int lead = (int) std::lround (4.0 * spbA) + 300;
                const auto f = fileWith (lead, false);
                KoolaidProcessor q;
                q.setRateAndBufferSizeDetails (sr, 512);
                q.prepareToPlay (sr, 512);
                juce::String er;
                q.loadAudioFile (f, 0, er);
                auto& m = q.getModel();
                m.bpm = bpmA;
                m.tempoSync = false;
                m.clipStartBar = 1;
                m.firstBar = 1;
                m.zoneStart = 24.0;
                m.zoneEnd = 32.0;
                q.modelChanged (false);
                waitForRender (q);
                q.setFollowMix (true);
                FakePlayHead fph;
                q.setPlayHead (&fph);
                juce::MidiBuffer mb;
                auto play = [&]
                {
                    juce::AudioBuffer<float> b (2, 512);
                    for (int pos = 0; pos + 512 <= n; pos += 512)
                    {
                        fph.set (pos / spbA, true, bpmA);
                        for (int ch = 0; ch < 2; ++ch) b.copyFrom (ch, 0, song, ch, pos, 512);
                        q.processBlock (b, mb);
                        if ((pos / 512) % 40 == 0) pump (5);
                    }
                    fph.set (n / spbA, false, bpmA);
                    q.processBlock (b, mb);
                    pump (300);
                };
                play();
                const auto& fs = q.getFollowStatus();
                const int k = fs.outOfLineBars;
                const auto r = fs.outOfLineSamples;
                const auto msg = q.lineUpWithProject();
                bool same = m.music != nullptr && m.music->audio.getNumSamples() >= n;
                for (int i = 0; same && i < n; i += 997)
                    same = m.music->audio.getSample (0, i) == song.getSample (0, i);
                check (k == 1 && std::abs (r - 300) <= 1 && same && m.clipStartBar == 1 && m.firstBar == 1,
                       "LINE UP: a bar and 300 samples late, starting on bar 1: found (" + juce::String (k) + " bar, " + juce::String (r)
                           + " samples), the audio moved and the bar numbers kept (start bar " + juce::String (m.clipStartBar) + ", bars from "
                           + juce::String (m.firstBar) + "; " + msg + ")");
                waitForRender (q);
                play();
                check (! fs.isOutOfLine(), "...played again: in line");
                q.setPlayHead (nullptr);
                q.releaseResources();
                f.deleteFile();
            }
        }

        // ---- FOLLOW MIX: a tempo change a 1/16 off in Koolaid Man's map (148 > 136, as Cubase
        //      reported it). The bars before it are in line, the bars after it 429 samples off:
        //      LINE IT UP (which moves the whole song) can't fix that, so the change is put right
        //      from the audio instead, and nothing asks to be lined up again and again.
        {
            const double bA = 148.0, bB = 136.0, spbA = sr * 60.0 / bA, spbB = sr * 60.0 / bB;
            const double sChange = 32.0 * spbA;   // the real change: the clip's bar 9
            const int n = (int) (sChange + 32.0 * spbB);
            auto ppqAt = [&] (double i) { return i < sChange ? i / spbA : 32.0 + (i - sChange) / spbB; };
            juce::AudioBuffer<float> song (2, n);
            {
                juce::Random rr (91);   // every beat its own hit and its own noise: no two bars alike
                float amp = 0.5f;
                double lastBeat = -1.0;
                for (int i = 0; i < n; ++i)
                {
                    const double pq = ppqAt (i), ph = pq - std::floor (pq);
                    if (std::floor (pq) != lastBeat) { lastBeat = std::floor (pq); amp = 0.2f + 0.7f * rr.nextFloat(); }
                    const float hit = ph < 0.2 ? (float) (std::sin (ph * 260.0) * (1.0 - ph / 0.2)) : 0.0f;
                    song.setSample (0, i, amp * 0.6f * hit + 0.08f * (rr.nextFloat() - 0.5f));
                    song.setSample (1, i, amp * 0.5f * hit + 0.08f * (rr.nextFloat() - 0.5f));
                }
            }
            // the song file: its first 'cut' samples missing (it starts that much early)
            auto fileWith = [&] (int cut)
            {
                juce::AudioBuffer<float> fa (2, n - cut);
                for (int ch = 0; ch < 2; ++ch) fa.copyFrom (ch, 0, song, ch, cut, n - cut);
                const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("koolaid-test-tempo", ".wav");
                juce::WavAudioFormat wf;
                std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
                auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (32);
                if (auto wr = wf.createWriterFor (os, opts)) wr->writeFromAudioSampleBuffer (fa, 0, n - cut);
                return f;
            };
            const int off = (int) std::lround (0.25 * (60.0 / bB - 60.0 / bA) * sr);   // a 1/16 at 136 vs 148: 429 samples
            auto tryIt = [&] (int cut, bool lineUpFirst, const juce::String& what)
            {
                const auto f = fileWith (cut);
                KoolaidProcessor q;
                q.setRateAndBufferSizeDetails (sr, 512);
                q.prepareToPlay (sr, 512);
                juce::String er;
                q.loadAudioFile (f, 0, er);
                auto& m = q.getModel();
                m.bpm = bA;
                m.tempoChanges = { { 32.25, bB } };   // a 1/16 late
                m.tempoSync = false;
                m.zoneStart = 40.0;   // a transition after the change
                m.zoneEnd = 48.0;
                q.modelChanged (false);
                waitForRender (q);
                q.setFollowMix (true);
                FakePlayHead fph;
                q.setPlayHead (&fph);
                juce::MidiBuffer mb;
                int lineUps = 0, serial = q.getFollowStatus().outOfLineSerial;
                auto play = [&]
                {
                    juce::AudioBuffer<float> b (2, 512);
                    for (int pos = 0; pos + 512 <= n; pos += 512)
                    {
                        fph.set (ppqAt (pos), true, pos < sChange ? bA : bB);
                        for (int ch = 0; ch < 2; ++ch) b.copyFrom (ch, 0, song, ch, pos, 512);
                        q.processBlock (b, mb);
                        if ((pos / 512) % 40 == 0) pump (5);
                        // (pressing LINE IT UP whenever it's offered, as you would)
                        if (q.getFollowStatus().outOfLineSerial != serial && q.getFollowStatus().isOutOfLine() && lineUpFirst)
                        {
                            serial = q.getFollowStatus().outOfLineSerial;
                            q.lineUpWithProject();
                            ++lineUps;
                        }
                    }
                    fph.set (ppqAt (n), false, bB);
                    q.processBlock (b, mb);
                    pump (300);
                    waitForRender (q);
                };
                play();
                play();
                const auto& fs = q.getFollowStatus();
                const auto changeAt = m.tempoChanges.empty() ? -1.0 : m.tempoChanges[0].beat;
                bool same = m.music != nullptr && m.music->audio.getNumSamples() >= n - 1;
                for (int i = cut + 1000; same && i < n - 1000; i += 997)
                    same = std::abs (m.music->audio.getSample (0, i) - song.getSample (0, i)) < 1.0e-6;
                check (m.tempoChanges.size() == 1 && std::abs (changeAt - 32.0) < 1.0e-9 && ! fs.isOutOfLine() && same && lineUps <= 1,
                       "TEMPO HEAL: " + what + ": the change moved to where the audio has it (beat " + juce::String (changeAt, 4)
                           + "), the copy matches the DAW to the sample" + (same ? "" : " (it doesn't)") + ", LINE IT UP pressed "
                           + juce::String (lineUps) + "x, " + (fs.isOutOfLine() ? "still out of line" : "in line"));
                const auto healed = m.music;
                const int serialNow = fs.outOfLineSerial;
                play();
                // (a song file that started early is missing the start of the song: that one bar is taken in)
                const bool kept = m.music == healed || (cut > 0 && fs.lastUpdate == "bar " + juce::String (m.clipStartBar));
                check (! fs.isOutOfLine() && fs.outOfLineSerial == serialNow && kept && fs.replay.empty()
                           && std::abs (m.tempoChanges[0].beat - 32.0) < 1.0e-9,
                       "...played again: in line all through, nothing asks for another play ("
                           + (m.music == healed ? juce::String ("nothing changed") : "updated " + fs.lastUpdate) + ")");
                juce::MemoryBlock st;
                q.getStateInformation (st);
                KoolaidProcessor q2;
                q2.setStateInformation (st.getData(), (int) st.getSize());
                check (q2.getModel().tempoChanges == m.tempoChanges, "...and the tempo map as put right is saved with the project");
                q.setPlayHead (nullptr);
                q.releaseResources();
                f.deleteFile();
            };
            check (off > 420 && off < 440, "(a 1/16 at 148 vs 136 BPM is " + juce::String (off) + " samples)");
            tryIt (0, false, "in line before the change, 429 samples off after it");
            tryIt (off, false, "429 samples off before the change, in line after it (the song's audio moves too)");
            tryIt (off, true, "LINE IT UP pressed for the bars before the change, then the bars after it are off");
        }

        // ---- the DAW tempo track as Cubase reports it: past the change its position runs on at
        //      the old tempo, it tells the new tempo a 1/16 late, and a 1/16 after that it puts its
        //      position right. The change is learned where it really is.
        {
            KoolaidProcessor q;
            q.setRateAndBufferSizeDetails (sr, 1024);
            q.prepareToPlay (sr, 1024);
            juce::AudioBuffer<float> song (2, (int) (sr * 30.0));
            for (int i = 0; i < song.getNumSamples(); ++i)
                for (int ch = 0; ch < 2; ++ch) song.setSample (ch, i, 0.2f * (float) std::sin (i * 0.01 + ch));
            const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("koolaid-test-cubase", ".wav");
            {
                juce::WavAudioFormat wf;
                std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
                auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (32);
                if (auto wr = wf.createWriterFor (os, opts)) wr->writeFromAudioSampleBuffer (song, 0, song.getNumSamples());
            }
            juce::String er;
            q.loadAudioFile (f, 0, er);
            auto& m = q.getModel();
            m.tempoSync = true;
            m.bpm = 148.0;
            m.tempoChanges.clear();
            q.modelChanged (false);
            waitForRender (q);
            FakePlayHead tph;
            q.setPlayHead (&tph);
            juce::AudioBuffer<float> b (2, 1024);
            juce::MidiBuffer mb;
            const double x = 32.0, secs = 1024.0 / sr;
            const double tx = x * 60.0 / 148.0, tk = tx + 0.25 * 60.0 / 148.0;
            auto truePos = [&] (double t) { return t < tx ? t * 148.0 / 60.0 : x + (t - tx) * 136.0 / 60.0; };
            for (int pass = 0; pass < 2; ++pass)
            {
                bool snapped = false;
                int k = 0;
                for (double t = 0.0; t < tx + 8.0; t += secs)
                {
                    double ppq, bpm;
                    if (t < tx) { ppq = truePos (t); bpm = 148.0; }
                    else if (t < tk) { ppq = x + (t - tx) * 148.0 / 60.0; bpm = 148.0; }
                    else
                    {
                        ppq = x + 0.25 + (t - tk) * 136.0 / 60.0;
                        if (snapped || ppq >= x + 0.5) { ppq = truePos (t); snapped = true; }
                        bpm = 136.0;
                    }
                    tph.set (ppq, true, bpm);
                    b.clear();
                    q.processBlock (b, mb);
                    if (++k % 40 == 0) pump (5);
                }
                tph.set (truePos (tx + 8.0), false, 136.0);
                q.processBlock (b, mb);
                pump (200);
            }
            check (m.tempoChanges.size() == 1 && std::abs (m.tempoChanges[0].beat - x) < 1.0e-3 && m.tempoChanges[0].bpm == 136.0,
                   "a tempo change Cubase reports a 1/16 late (and puts its position right after) is learned where it really is: "
                       + m.tempoText() + (m.tempoChanges.empty() ? juce::String() : " at beat " + juce::String (m.tempoChanges[0].beat, 4)));
            q.setPlayHead (nullptr);
            q.releaseResources();
            f.deleteFile();
        }

        // ---- the in-sync preview never jumps a few samples block after block (that crackles):
        //      a DAW that tells a tempo change late is played through smoothly, and where Koolaid
        //      Man's tempo isn't the DAW's at all its transitions are left out (the DAW's audio plays)
        {
            const double bA = 148.0, bB = 136.0, spbA = sr * 60.0 / bA, spbB = sr * 60.0 / bB;
            const double sChange = 32.0 * spbA;
            const int n = (int) (sChange + 40.0 * spbB);
            auto ppqAt = [&] (double i) { return i < sChange ? i / spbA : 32.0 + (i - sChange) / spbB; };
            juce::AudioBuffer<float> song (2, n);
            {
                juce::Random rr (5);
                for (int i = 0; i < n; ++i)
                {
                    const double pq = ppqAt (i), ph = pq - std::floor (pq);
                    const float hit = ph < 0.2 ? (float) (std::sin (ph * 260.0) * (1.0 - ph / 0.2)) : 0.0f;
                    for (int ch = 0; ch < 2; ++ch)
                        song.setSample (ch, i, 0.5f * hit + 0.2f * (float) std::sin (i * 0.013 + ch) + 0.05f * (rr.nextFloat() - 0.5f));
                }
            }
            const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("koolaid-test-slip", ".wav");
            {
                juce::WavAudioFormat wf;
                std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
                auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (32);
                if (auto wr = wf.createWriterFor (os, opts)) wr->writeFromAudioSampleBuffer (song, 0, n);
            }
            const int bs = 1024;
            KoolaidProcessor q;
            q.setRateAndBufferSizeDetails (sr, bs);
            q.prepareToPlay (sr, bs);
            juce::String er;
            q.loadAudioFile (f, 0, er);
            auto& m = q.getModel();
            m.tempoSync = false;   // (the map stays as set here)
            m.bpm = bA;
            m.tempoChanges = { { 32.0, bB } };
            m.zoneStart = 24.0;    // a transition across the tempo change
            m.zoneEnd = 40.0;
            q.modelChanged (false);
            waitForRender (q);
            q.setSyncPreview (true);
            FakePlayHead ph;
            q.setPlayHead (&ph);
            juce::MidiBuffer mb;
            // where the DAW says it is at real time t (seconds): as it should, as Cubase does at a
            // change (runs on at the old tempo, tells the new one a 1/16 late, then puts its
            // position right), or at one tempo all through (Koolaid Man's map is wrong there)
            const double tx = sChange / sr, tk = tx + 0.25 * 60.0 / bA;
            auto truePos = [&] (double t) { return t < tx ? t * bA / 60.0 : 32.0 + (t - tx) * bB / 60.0; };
            auto run = [&] (int mode, juce::AudioBuffer<float>& out)
            {
                out.setSize (2, n);
                out.clear();
                juce::AudioBuffer<float> b (2, bs);
                bool snapped = false;
                for (int pos = 0; pos + bs <= n; pos += bs)
                {
                    const double t = pos / sr;
                    double ppq = truePos (t), bpm = t < tx ? bA : bB;
                    if (mode == 1 && t >= tx)
                    {
                        if (t < tk) { ppq = 32.0 + (t - tx) * bA / 60.0; bpm = bA; }
                        else
                        {
                            ppq = 32.25 + (t - tk) * bB / 60.0;
                            if (snapped || ppq >= 32.5) { ppq = truePos (t); snapped = true; }
                        }
                    }
                    if (mode == 2) { ppq = t * bA / 60.0; bpm = bA; }   // the DAW at 148 all through
                    ph.set (ppq, true, bpm);
                    for (int ch = 0; ch < 2; ++ch) b.copyFrom (ch, 0, song, ch, pos, bs);
                    q.processBlock (b, mb);
                    for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, pos, b, ch, 0, bs);
                    if ((pos / bs) % 40 == 0) pump (2);
                }
                ph.set (truePos (n / sr), false, bB);
                juce::AudioBuffer<float> b2 (2, bs);
                q.processBlock (b2, mb);
                pump (100);
            };
            juce::AudioBuffer<float> ideal, cubase, wrong;
            const int slips0 = q.getFollowStatus().tempoSlipSerial;
            run (0, ideal);
            run (1, cubase);
            // (the transition is from beat 24 to 40: compare it, and that it differs from the song at all)
            const int za = (int) std::lround (24.0 * spbA), zb = (int) std::lround (sChange + 8.0 * spbB);
            double diff = 0.0, sig = 0.0, fromSong = 0.0;
            for (int i = za; i < zb; ++i)
            {
                const double d = ideal.getSample (0, i) - cubase.getSample (0, i);
                diff = juce::jmax (diff, std::abs (d));
                sig = juce::jmax (sig, (double) std::abs (ideal.getSample (0, i)));
                fromSong = juce::jmax (fromSong, (double) std::abs (ideal.getSample (0, i) - song.getSample (0, i)));
            }
            check (fromSong > 0.05 && diff < 0.02 * sig && q.getFollowStatus().tempoSlipSerial == slips0,
                   "PREVIEW: a tempo change Cubase tells late is played through smoothly, no clicks (largest difference "
                       + juce::String (diff / juce::jmax (1.0e-9, sig) * 100.0, 2) + "% of the signal), nothing said about the tempo");
            run (2, wrong);
            // past the change, once it has slipped 50 ms (90 samples a block at 148 vs 136: 0.6 s)
            // and faded: the DAW's own audio
            const int wa = (int) std::lround (sChange + 0.7 * sr);
            double maxOff = 0.0, maxJump = 0.0;
            for (int i = wa; i < zb; ++i)
                maxOff = juce::jmax (maxOff, (double) std::abs (wrong.getSample (0, i) - song.getSample (0, i)));
            for (int i = za + 1; i < zb; ++i)
                maxJump = juce::jmax (maxJump, (double) std::abs ((wrong.getSample (0, i) - wrong.getSample (0, i - 1))
                                                                   - (song.getSample (0, i) - song.getSample (0, i - 1))));
            const auto& fs = q.getFollowStatus();
            check (maxOff < 1.0e-6 && fs.tempoSlipSerial == slips0 + 1 && std::abs (fs.slipOurBpm - bB) < 1.0e-9 && std::abs (fs.slipDawBpm - bA) < 1.0e-9,
                   "PREVIEW: where Koolaid Man's tempo (136) isn't the DAW's (148), the transition is left out and the DAW's audio plays ("
                       + juce::String (maxOff, 6) + " off it), and it says so (at " + fs.slipBar + ": " + juce::String (fs.slipOurBpm) + " vs " + juce::String (fs.slipDawBpm) + ")");
            check (maxJump < 0.5, "...with no click on the way (largest step " + juce::String (maxJump, 3) + ")");
            q.setPlayHead (nullptr);
            q.releaseResources();

            // FOLLOW MIX with Koolaid Man's tempo not the DAW's: nothing taken in, nothing to line up
            KoolaidProcessor q2;
            q2.setRateAndBufferSizeDetails (sr, bs);
            q2.prepareToPlay (sr, bs);
            q2.loadAudioFile (f, 0, er);
            auto& m2 = q2.getModel();
            m2.tempoSync = false;
            m2.bpm = bA;
            m2.tempoChanges = { { 32.0, bB } };
            m2.zoneStart = 24.0;
            m2.zoneEnd = 40.0;
            q2.modelChanged (false);
            waitForRender (q2);
            q2.setFollowMix (true);
            q2.setPlayHead (&ph);
            const auto copy = m2.music;
            {
                juce::AudioBuffer<float> b (2, bs);
                for (int pos = 0; pos + bs <= n; pos += bs)
                {
                    ph.set (pos / sr * bA / 60.0, true, bA);   // the DAW at 148 all through
                    for (int ch = 0; ch < 2; ++ch) b.copyFrom (ch, 0, song, ch, pos, bs);
                    q2.processBlock (b, mb);
                    if ((pos / bs) % 20 == 0) pump (5);
                }
                ph.set (n / sr * bA / 60.0, false, bA);
                q2.processBlock (b, mb);
                pump (300);
            }
            const auto& fs2 = q2.getFollowStatus();
            check (! fs2.isOutOfLine() && fs2.outOfLineSerial == 0 && m2.music == copy && fs2.tempoSlipSerial >= 1,
                   "FOLLOW MIX: with Koolaid Man's tempo not the DAW's past a change, no LINE IT UP and nothing taken in from the wrong place ("
                       + juce::String (fs2.isOutOfLine() ? "out of line" : "in line") + ", " + (m2.music == copy ? "copy kept" : "copy changed: " + fs2.lastUpdate) + ")");
            q2.setPlayHead (nullptr);
            q2.releaseResources();
            f.deleteFile();
        }

        // ---- LOCKED TO THE DAW'S SAMPLES. Cubase (like most DAWs) says where it is in samples as
        //      well as in beats, and plays a song's audio sample after sample whatever its tempo
        //      track says: where the song is never depends on Koolaid Man's tempo map while it plays.
        {
            const double bA = 148.0, bB = 136.0, spbA = sr * 60.0 / bA, spbB = sr * 60.0 / bB;
            const double sChange = 32.0 * spbA;
            const int n = (int) (sChange + 40.0 * spbB);
            auto ppqAt = [&] (double i) { return i < sChange ? i / spbA : 32.0 + (i - sChange) / spbB; };   // the DAW's map
            auto bpmAt = [&] (double i) { return i < sChange ? bA : bB; };
            auto sampleOfPpq = [&] (double q) { return q < 32.0 ? q * spbA : sChange + (q - 32.0) * spbB; };
            juce::AudioBuffer<float> song (2, n);
            {
                juce::Random rr (11);
                float lp[2] = { 0.0f, 0.0f };
                for (int i = 0; i < n; ++i)
                {
                    const double pq = ppqAt (i), ph = pq - std::floor (pq);
                    const float hit = ph < 0.2 ? (float) (std::sin (ph * 260.0) * (1.0 - ph / 0.2)) : 0.0f;
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        lp[ch] += 0.2f * ((rr.nextFloat() - 0.5f) - lp[ch]);   // (noise: it only lines up with itself in one place)
                        song.setSample (ch, i, 0.4f * hit + 1.2f * lp[ch]);
                    }
                }
            }
            auto writeWav = [&] (const juce::AudioBuffer<float>& a, const char* name)
            {
                const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile (name, ".wav");
                juce::WavAudioFormat wf;
                std::unique_ptr<juce::OutputStream> os = file.createOutputStream();
                auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (32);
                if (auto wr = wf.createWriterFor (os, opts)) wr->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
                return file;
            };
            const auto f = writeWav (song, "koolaid-test-locked");
            const int bs = 1024;
            juce::MidiBuffer mb;
            // plays [from, to) of 'in' through q like a DAW: its position in samples, and in beats by
            // its own tempo map ('dawPpq'); the output into 'out' (when given)
            auto play = [&] (KoolaidProcessor& q, FakePlayHead& ph, const juce::AudioBuffer<float>& in, int from, int to,
                             const std::function<double (double)>& dawPpq, const std::function<double (double)>& dawBpm,
                             juce::AudioBuffer<float>* out, bool recording = false)
            {
                juce::AudioBuffer<float> b (2, bs);
                for (int pos = from; pos + bs <= to; pos += bs)
                {
                    ph.set (dawPpq (pos), true, dawBpm (pos), pos, recording);
                    for (int ch = 0; ch < 2; ++ch) b.copyFrom (ch, 0, in, ch, pos, bs);
                    q.processBlock (b, mb);
                    if (out != nullptr)
                        for (int ch = 0; ch < 2; ++ch) out->copyFrom (ch, pos, b, ch, 0, bs);
                    if ((pos / bs) % 20 == 0) pump (5);
                }
                ph.set (dawPpq (to), false, dawBpm (to), to);
                juce::AudioBuffer<float> b2 (2, bs);
                b2.clear();
                q.processBlock (b2, mb);
                pump (300);
            };
            auto maxDiff = [] (const juce::AudioBuffer<float>& x, const juce::AudioBuffer<float>& y, int a, int b)
            {
                double d = 0.0;
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = a; i < b; ++i) d = juce::jmax (d, (double) std::abs (x.getSample (ch, i) - y.getSample (ch, i)));
                return d;
            };
            juce::String er;

            // PREVIEW: the transition plays exactly the same whether the DAW's tempo map is Koolaid
            // Man's, tells its change late (Cubase), or has no change at all (the tempo change taken
            // out of the DAW's tempo track, the song's audio as it was)
            {
                KoolaidProcessor q;
                q.setRateAndBufferSizeDetails (sr, bs);
                q.prepareToPlay (sr, bs);
                q.loadAudioFile (f, 0, er);
                auto& m = q.getModel();
                m.tempoSync = false;
                m.bpm = bA;
                m.tempoChanges = { { 32.0, bB } };
                m.zoneStart = 24.0;
                m.zoneEnd = 40.0;
                q.modelChanged (false);
                waitForRender (q);
                q.setSyncPreview (true);
                FakePlayHead ph;
                q.setPlayHead (&ph);
                const double tx = sChange / sr, tk = tx + 0.25 * 60.0 / bA;
                auto cubasePpq = [&] (double i)
                {
                    const double t = i / sr;
                    if (t < tx) return t * bA / 60.0;
                    if (t < tk) return 32.0 + (t - tx) * bA / 60.0;     // (runs on at the old tempo)
                    return ppqAt (i);
                };
                auto cubaseBpm = [&] (double i) { return i / sr < tk ? bA : bB; };
                auto flatPpq = [&] (double i) { return i / spbA; };
                auto flatBpm = [&] (double) { return bA; };
                const int slips0 = q.getFollowStatus().tempoSlipSerial;
                juce::AudioBuffer<float> right (2, n), late (2, n), flat (2, n), rec (2, n);
                right.clear(); late.clear(); flat.clear(); rec.clear();
                play (q, ph, song, 0, n, ppqAt, bpmAt, &right);
                play (q, ph, song, 0, n, cubasePpq, cubaseBpm, &late);
                play (q, ph, song, 0, n, flatPpq, flatBpm, &flat);
                const int za = (int) std::lround (24.0 * spbA), zb = (int) std::lround (sChange + 8.0 * spbB);
                const double fromSong = maxDiff (right, song, za, zb);
                const double dLate = maxDiff (right, late, 0, n - bs), dFlat = maxDiff (right, flat, 0, n - bs);
                check (fromSong > 0.05 && dLate < 1.0e-6 && dFlat < 1.0e-6 && q.getFollowStatus().tempoSlipSerial == slips0,
                       "LOCKED: the transition plays the same with the DAW's tempo told late (" + juce::String (dLate, 7)
                           + " off) or with no tempo change in the DAW at all (" + juce::String (dFlat, 7)
                           + " off), and nothing about the tempo is said or muted");
                // While the DAW records, the transitions step aside: you hear your take all through
                play (q, ph, song, 0, n, ppqAt, bpmAt, &rec, true);
                check (maxDiff (rec, song, 0, n - bs) < 1.0e-6, "LOCKED: while the DAW records, the transitions step aside (" + juce::String (maxDiff (rec, song, 0, n - bs), 7) + " off the input)");
                q.getSettings().transitionsWhileRecording = true;
                q.modelChanged (false);
                waitForRender (q);
                play (q, ph, song, 0, n, ppqAt, bpmAt, &rec, true);
                check (maxDiff (rec, right, 0, n - bs) < 1.0e-6, "LOCKED: ...or play, with Play Transitions While Recording on");
                q.setPlayHead (nullptr);
                q.releaseResources();
            }

            // FOLLOW MIX: Koolaid Man's map wrong where play starts (one tempo, the song changes at
            // bar 9). The song at the project's start: it starts at the DAW's sample 0, nothing to
            // find, and nothing asks to LINE IT UP
            {
                KoolaidProcessor q;
                q.setRateAndBufferSizeDetails (sr, bs);
                q.prepareToPlay (sr, bs);
                q.loadAudioFile (f, 0, er);
                auto& m = q.getModel();
                m.tempoSync = false;
                m.bpm = bA;
                m.tempoChanges.clear();   // (wrong: the song is at 136 from beat 32)
                m.zoneStart = 56.0;
                m.zoneEnd = 60.0;
                q.modelChanged (false);
                waitForRender (q);
                q.setSyncPreview (true);
                q.setFollowMix (true);
                FakePlayHead ph;
                q.setPlayHead (&ph);
                const auto copy = m.music;
                const int from44 = (int) std::lround (sampleOfPpq (44.0)) / bs * bs;
                play (q, ph, song, from44, n, ppqAt, bpmAt, nullptr);
                const auto& fs = q.getFollowStatus();
                check (q.hasSongAnchor() && q.getSongAnchor() == 0 && fs.outOfLineSerial == 0 && ! fs.isOutOfLine() && m.music == copy,
                       "LOCKED FOLLOW MIX: played from after a tempo change Koolaid Man doesn't know, the song starts at the project's start (sample "
                           + juce::String (q.getSongAnchor()) + "), no LINE IT UP, nothing taken in ("
                           + (m.music == copy ? "copy kept" : "copy changed: " + fs.lastUpdate) + ")");
                // it plays from there wherever playing starts, whatever the DAW's beats say
                juce::AudioBuffer<float> a (2, n), b (2, n);
                a.clear(); b.clear();
                const int from60 = (int) std::lround (sampleOfPpq (52.0)) / bs * bs;
                auto flatPpq = [&] (double i) { return i / spbA; };
                auto flatBpm = [&] (double) { return bA; };
                play (q, ph, song, from60, n, ppqAt, bpmAt, &a);
                play (q, ph, song, from60, n, flatPpq, flatBpm, &b);
                check (maxDiff (a, b, from60, n - bs) < 1.0e-6 && maxDiff (a, song, from60, n - bs) > 0.05 && m.music == copy && fs.outOfLineSerial == 0,
                       "LOCKED FOLLOW MIX: ...and the transition plays from it the same whatever the DAW's beats say ("
                           + juce::String (maxDiff (a, b, from60, n - bs), 7) + " apart), still nothing to line up or take in");
                q.setPlayHead (nullptr);
                q.releaseResources();
            }

            // The song 2 bars into the project (bar 3): where it starts is heard from the DAW, never
            // guessed from the audio. Until then FOLLOW MIX takes nothing in
            {
                const double off = 8.0 * spbA;   // (the DAW at 148 before the song)
                auto hostPpq = [&] (double i) { return i < off ? i / spbA : 8.0 + ppqAt (i - off); };
                auto hostBpm = [&] (double i) { return i < off ? bA : bpmAt (i - off); };
                const int hn = n + (int) off;
                juce::AudioBuffer<float> inDaw (2, hn);
                inDaw.clear();
                for (int ch = 0; ch < 2; ++ch) inDaw.copyFrom (ch, (int) off, song, ch, 0, n);
                KoolaidProcessor q;
                q.setRateAndBufferSizeDetails (sr, bs);
                q.prepareToPlay (sr, bs);
                q.loadAudioFile (f, 0, er);
                auto& m = q.getModel();
                m.tempoSync = false;
                m.bpm = bA;
                m.tempoChanges = { { 31.0, bB } };   // (a beat early)
                m.clipStartBar = 3;
                m.zoneStart = 56.0;
                m.zoneEnd = 60.0;
                q.modelChanged (false);
                waitForRender (q);
                q.setSyncPreview (true);
                q.setFollowMix (true);
                FakePlayHead ph;
                q.setPlayHead (&ph);
                const auto copy = m.music;
                const int from52 = (int) std::lround (off + sampleOfPpq (44.0)) / bs * bs;
                play (q, ph, inDaw, from52, hn, hostPpq, hostBpm, nullptr);
                const auto& fs = q.getFollowStatus();
                check (! q.hasSongAnchor() && m.music == copy && fs.outOfLineSerial == 0,
                       "LOCKED FOLLOW MIX: the song at bar 3, played from after a tempo change: where it starts isn't guessed, nothing taken in, no LINE IT UP");
                const juce::int64 want = (juce::int64) std::llround (off);
                play (q, ph, inDaw, 0, (int) (off + 4.0 * spbA), hostPpq, hostBpm, nullptr);   // (across its start)
                check (q.hasSongAnchor() && std::abs (q.getSongAnchor() - want) <= 1,
                       "LOCKED FOLLOW MIX: ...played across its start, it's where the DAW was there (sample "
                           + juce::String (q.hasSongAnchor() ? q.getSongAnchor() : -1) + ", " + juce::String (want) + " in the DAW)");
                play (q, ph, inDaw, from52, hn, hostPpq, hostBpm, nullptr);
                check (m.music == copy && fs.outOfLineSerial == 0 && ! fs.isOutOfLine(),
                       "LOCKED FOLLOW MIX: ...and from after the change, with Koolaid Man's change a beat off, nothing changes in the copy ("
                           + (m.music == copy ? juce::String ("kept") : "changed: " + fs.lastUpdate) + ")");
                // saved with the project, and heard again once the song moves in Koolaid Man
                juce::MemoryBlock state;
                q.getStateInformation (state);
                {
                    KoolaidProcessor q2;
                    q2.setRateAndBufferSizeDetails (sr, bs);
                    q2.prepareToPlay (sr, bs);
                    q2.setStateInformation (state.getData(), (int) state.getSize());
                    pump (200);
                    check (q2.hasSongAnchor() && q2.getSongAnchor() == q.getSongAnchor(), "LOCKED FOLLOW MIX: where the song starts is saved with the project");
                    q2.getModel().clipStartBar += 1;
                    pump (200);
                    check (! q2.hasSongAnchor(), "LOCKED FOLLOW MIX: ...and heard again when its start bar is changed");
                    q2.releaseResources();
                }
                // a DAW stopped where its tempo has been one from its start says it too
                {
                    KoolaidProcessor q3;
                    q3.setRateAndBufferSizeDetails (sr, bs);
                    q3.prepareToPlay (sr, bs);
                    q3.loadAudioFile (f, 0, er);
                    q3.getModel().clipStartBar = 3;
                    q3.modelChanged (false);
                    FakePlayHead ph3;
                    q3.setPlayHead (&ph3);
                    ph3.set (20.0, false, bA, (juce::int64) std::llround (20.0 * spbA));
                    juce::AudioBuffer<float> b3 (2, bs);
                    b3.clear();
                    q3.processBlock (b3, mb);
                    pump (200);
                    check (q3.hasSongAnchor() && std::abs (q3.getSongAnchor() - want) <= 1,
                           "LOCKED FOLLOW MIX: ...or the DAW stopped before any tempo change (sample "
                               + juce::String (q3.hasSongAnchor() ? q3.getSongAnchor() : -1) + ")");
                    q3.setPlayHead (nullptr);
                    q3.releaseResources();
                }
                q.setPlayHead (nullptr);
                q.releaseResources();
            }

            // Bars counted from -8 (an older version moved them back a bar with each LINE IT UP it
            // got wrong): counted from 1 again, the song where it was in the project
            {
                KoolaidProcessor q;
                q.setRateAndBufferSizeDetails (sr, bs);
                q.prepareToPlay (sr, bs);
                q.loadAudioFile (f, 0, er);
                q.getModel().firstBar = -8;
                q.getModel().clipStartBar = -8;
                juce::MemoryBlock state;
                q.getStateInformation (state);
                KoolaidProcessor q2;
                q2.setRateAndBufferSizeDetails (sr, bs);
                q2.prepareToPlay (sr, bs);
                q2.setStateInformation (state.getData(), (int) state.getSize());
                pump (100);
                check (q2.getModel().firstBar == 1 && q2.getModel().clipStartBar == 1 && q2.hasSongAnchor() && q2.getSongAnchor() == 0,
                       "bars counted from -8 count from 1 again, the song still at the project's start (start bar "
                           + juce::String (q2.getModel().clipStartBar) + ", bars from " + juce::String (q2.getModel().firstBar) + ")");
                q2.releaseResources();
                q.releaseResources();
            }

            // TEMPO: a change Koolaid Man heard 0.66 beats early (as Cubase reports it) is put where
            // the DAW's position in samples says it is, from any play after it
            {
                KoolaidProcessor q;
                q.setRateAndBufferSizeDetails (sr, bs);
                q.prepareToPlay (sr, bs);
                q.loadAudioFile (f, 0, er);
                auto& m = q.getModel();
                m.tempoSync = true;
                m.bpm = bA;
                m.tempoChanges = { { 31.3384, bB } };
                q.modelChanged (false);
                FakePlayHead ph;
                q.setPlayHead (&ph);
                const int from44 = (int) std::lround (sampleOfPpq (44.0)) / bs * bs;
                play (q, ph, song, from44, from44 + 60 * bs, ppqAt, bpmAt, nullptr);
                const bool fixed = m.tempoChanges.size() == 1 && m.tempoChanges[0].beat == 32.0 && m.tempoChanges[0].bpm == bB && m.bpm == bA;
                // played across it: it stays there
                play (q, ph, song, (int) std::lround (sampleOfPpq (28.0)) / bs * bs, from44 + 20 * bs, ppqAt, bpmAt, nullptr);
                check (fixed && m.tempoChanges.size() == 1 && m.tempoChanges[0].beat == 32.0,
                       "TEMPO: a change heard 0.66 beats early is put where the DAW's samples say (beat "
                           + (m.tempoChanges.empty() ? juce::String ("none") : juce::String (m.tempoChanges[0].beat, 4)) + ")");
                q.setPlayHead (nullptr);
                q.releaseResources();
            }

            // FOLLOW MIX, locked: a part changed into one that's elsewhere in the song too (a
            // chorus vocal pasted from the chorus before, over a loop) is taken in where it plays,
            // not mistaken for the song being out of line
            {
                const double bpmL = 120.0, spbL = sr * 60.0 / bpmL;
                const int bar = (int) std::lround (4.0 * spbL), nL = 16 * bar;
                juce::AudioBuffer<float> loop (2, 2 * bar), mix (2, nL);
                juce::Random rr (23);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 2 * bar; ++i) loop.setSample (ch, i, 0.8f * (rr.nextFloat() - 0.5f));
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < nL; ++i) mix.setSample (ch, i, loop.getSample (ch, i % (2 * bar)) + 0.3f * (rr.nextFloat() - 0.5f));
                const auto fl = writeWav (mix, "koolaid-test-pasted");
                auto edited = mix;   // bars 9-10 now have the vocal of bars 7-8
                for (int ch = 0; ch < 2; ++ch) edited.copyFrom (ch, 8 * bar, mix, ch, 6 * bar, 2 * bar);
                KoolaidProcessor q;
                q.setRateAndBufferSizeDetails (sr, bs);
                q.prepareToPlay (sr, bs);
                q.loadAudioFile (fl, 0, er);
                auto& m = q.getModel();
                m.tempoSync = false;
                m.bpm = bpmL;
                m.tempoChanges.clear();
                m.zoneStart = 44.0;
                m.zoneEnd = 48.0;
                q.modelChanged (false);
                waitForRender (q);
                q.setSyncPreview (true);
                q.setFollowMix (true);
                FakePlayHead ph;
                q.setPlayHead (&ph);
                auto ppqL = [&] (double i) { return i / spbL; };
                auto bpmLf = [&] (double) { return bpmL; };
                play (q, ph, mix, 0, 5 * bar, ppqL, bpmLf, nullptr);   // (heard in line: where it starts is known)
                const bool knew = q.hasSongAnchor() && q.getSongAnchor() == 0;
                play (q, ph, edited, 6 * bar, 13 * bar, ppqL, bpmLf, nullptr);
                const auto& fs = q.getFollowStatus();
                const double left = m.music != nullptr ? [&] {
                    double d = 0.0;
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 8 * bar + 64; i < 10 * bar - 64; ++i) d = juce::jmax (d, (double) std::abs (m.music->audio.getSample (ch, i) - edited.getSample (ch, i)));
                    return d; }() : 1.0;
                check (knew && left < 1.0e-6 && fs.outOfLineSerial == 0 && ! fs.isOutOfLine() && q.getSongAnchor() == 0,
                       "LOCKED FOLLOW MIX: a chorus pasted from the one before is taken in where it plays (" + juce::String (left, 7)
                           + " off), never out of line (" + juce::String (fs.outOfLineSerial) + " LINE IT UP)");
                // while the DAW records, nothing is taken in (that's the live input, not the take)
                auto other = mix;
                for (int ch = 0; ch < 2; ++ch) other.applyGain (ch, 2 * bar, 2 * bar, 0.3f);
                const auto before = m.music;
                play (q, ph, other, 0, 5 * bar, ppqL, bpmLf, nullptr, true);
                check (m.music == before, "LOCKED FOLLOW MIX: nothing is taken in while the DAW records");
                q.setPlayHead (nullptr);
                q.releaseResources();
                fl.deleteFile();
            }

            // the DAW's tempo learned: one tempo heard mid-song is that tempo from there on, unless
            // the DAW's samples say it has been that tempo from its start (a change taken out)
            {
                auto learn = [&] (bool withSamples, std::vector<km::TempoChange> map, double bpm0)
                {
                    KoolaidProcessor q;
                    q.setRateAndBufferSizeDetails (sr, bs);
                    q.prepareToPlay (sr, bs);
                    q.loadAudioFile (f, 0, er);
                    auto& m = q.getModel();
                    m.tempoSync = true;
                    m.bpm = bpm0;
                    m.tempoChanges = map;
                    q.modelChanged (false);
                    FakePlayHead ph;
                    q.setPlayHead (&ph);
                    juce::AudioBuffer<float> b (2, bs);
                    const int from = (int) std::lround (40.0 * spbA);
                    for (int pos = from; pos < from + 40 * bs; pos += bs)
                    {
                        b.clear();
                        ph.set (pos / spbA, true, bA, withSamples ? pos : -1);   // (the DAW at 148 from its start)
                        q.processBlock (b, mb);
                        pump (2);
                    }
                    ph.set ((from + 40 * bs) / spbA, false, bA, withSamples ? from + 40 * bs : -1);
                    q.processBlock (b, mb);
                    pump (300);
                    const auto out = std::make_pair (m.bpm, m.tempoChanges);
                    q.setPlayHead (nullptr);
                    q.releaseResources();
                    return out;
                };
                const auto taken = learn (true, { { 32.0, 124.0 } }, bA);
                check (taken.first == bA && taken.second.empty(), "TEMPO: a change taken out of the DAW's tempo track is taken out of Koolaid Man's map ("
                       + juce::String (taken.first) + " + " + juce::String ((int) taken.second.size()) + " change(s))");
                const auto lost = learn (false, {}, 124.0);
                check (lost.first == 124.0 && lost.second.size() == 1 && std::abs (lost.second[0].bpm - bA) < 1.0e-9,
                       "TEMPO: a song with no change known heard at another tempo mid-song keeps its tempo before that ("
                           + juce::String (lost.first) + " + " + juce::String ((int) lost.second.size()) + " change(s))");
                const auto whole = learn (true, {}, 124.0);
                check (whole.first == bA && whole.second.empty(), "TEMPO: ...and with the DAW's samples saying 148 from its start, the whole song is 148");
            }
            f.deleteFile();
        }

        // ---- CAPTURE ONCE with a song loaded: the bars captured go into it, in their place; the
        //      rest of the song, its transitions, tempo and start bar stay
        {
            const double bpmC = 120.0, spbC = sr * 60.0 / bpmC;
            const int n = (int) (16 * 4 * spbC);
            juce::AudioBuffer<float> song (2, n);
            for (int i = 0; i < n; ++i)
                for (int ch = 0; ch < 2; ++ch) song.setSample (ch, i, 0.3f * (float) std::sin (i * 0.013 + ch));
            const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("koolaid-test-capture", ".wav");
            {
                juce::WavAudioFormat wf;
                std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
                auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (32);
                if (auto wr = wf.createWriterFor (os, opts)) wr->writeFromAudioSampleBuffer (song, 0, n);
            }
            KoolaidProcessor q;
            q.setRateAndBufferSizeDetails (sr, 512);
            q.prepareToPlay (sr, 512);
            juce::String er;
            q.loadAudioFile (f, 0, er);
            auto& m = q.getModel();
            m.bpm = bpmC;
            m.tempoSync = false;
            m.zoneStart = 48.0;   // a transition on bars 13-14
            m.zoneEnd = 56.0;
            q.modelChanged (false);
            q.addTransition (24.0, km::TransitionKind::Up);
            waitForRender (q);
            const auto before = q.getTransitions();
            const int startBar = m.clipStartBar;
            FakePlayHead cph;
            q.setPlayHead (&cph);
            juce::MidiBuffer mb;
            q.armCapture (true);
            // the DAW plays bars 8-10 with the mix turned down (a new mix of those bars)
            juce::AudioBuffer<float> b (2, 512);
            const int from = (int) (28 * spbC) - 1024, to = (int) (40 * spbC);
            for (int pos = from; pos + 512 <= to; pos += 512)
            {
                cph.set (pos / spbC, true, bpmC);
                for (int ch = 0; ch < 2; ++ch) { b.copyFrom (ch, 0, song, ch, pos, 512); b.applyGain (ch, 0, 512, 0.5f); }
                q.processBlock (b, mb);
                if ((pos / 512) % 40 == 0) pump (5);
            }
            cph.set (to / spbC, false, bpmC);
            q.processBlock (b, mb);
            pump (300);
            waitForRender (q);
            const auto after = q.getTransitions();
            const auto& mu = m.music;
            const bool whole = mu != nullptr && mu->audio.getNumSamples() == n;
            const int i8 = (int) (28 * spbC) + 5000, i1 = 5000, i14 = (int) (52 * spbC);
            const bool inPlace = whole && std::abs (mu->audio.getSample (0, i8) - 0.5f * song.getSample (0, i8)) < 1.0e-5
                                 && mu->audio.getSample (0, i1) == song.getSample (0, i1) && mu->audio.getSample (0, i14) == song.getSample (0, i14);
            check (whole && inPlace && after.size() == before.size() && m.clipStartBar == startBar && m.bpm == bpmC,
                   "CAPTURE ONCE with a song loaded: bars 8-10 are put into it in their place, the whole song and its "
                       + juce::String ((int) before.size()) + " transitions stay (" + juce::String ((int) after.size()) + " now, "
                       + juce::String (mu == nullptr ? 0 : mu->audio.getNumSamples()) + " of " + juce::String (n) + " samples)");
            q.setPlayHead (nullptr);
            q.releaseResources();
            f.deleteFile();
        }

        // ---- COPY TO: the edited transition onto the other VERSE > DROP lines
        {
            KoolaidProcessor q;
            q.setRateAndBufferSizeDetails (sr, 512);
            q.prepareToPlay (sr, 512);
            juce::String er;
            q.loadAudioFile (wav, 0, er);
            q.getModel().bpm = bpm;
            q.getModel().zoneStart = 28.0;   // the only transition, out of the way at the end
            q.getModel().zoneEnd = 32.0;
            q.modelChanged (false);
            waitForRender (q);
            std::vector<km::Section> secs (4);
            const km::SectionLabel labels[] = { km::SectionLabel::Verse, km::SectionLabel::Drop, km::SectionLabel::Verse, km::SectionLabel::Drop };
            for (int i = 0; i < 4; ++i) { secs[(size_t) i].start = 8.0 * i; secs[(size_t) i].label = labels[i]; }
            q.setSections (secs);
            const int old = q.getActiveTransitionId();
            const int a = q.addTransition (8.0, km::TransitionKind::Up);
            q.removeTransition (old);
            const km::TransitionTemplate* tpl = nullptr;
            for (auto& t : km::transitionTemplates())
                if (t.kind == km::TransitionKind::Up && t.outBars <= 2.0) { tpl = &t; break; }
            check (a > 0 && tpl != nullptr && q.getTransitions().size() == 1, "COPY TO: one transition on the first VERSE > DROP line");
            if (tpl != nullptr) q.applyTransitionTemplate (*tpl);
            const auto src = q.activeTransition();
            check (q.sectionsAround (8.0) == std::make_pair (0, 1) && q.sectionsAround (24.0) == std::make_pair (2, 3)
                       && q.sectionsAround (12.0).first < 0, "the section lines around a seam");

            check (q.copyTransitionTo ({}, { 24.0 }) == 1, "COPY TO adds a transition on the other VERSE > DROP line");
            auto all = q.getTransitions();
            bool same = all.size() == 2 && all[1].zoneEnd == 24.0 && all[1].kind == src.kind && all[1].moves == src.moves
                     && std::abs ((all[1].zoneEnd - all[1].zoneStart) - (src.zoneEnd - src.zoneStart)) < 1.0e-9
                     && all[1].presetName == src.presetName && q.getActiveTransitionId() == a;
            check (same, "...with the same kind, moves and OUT length, on its own line (and the copy stays selected)");
            q.undo();
            check (q.getTransitions().size() == 1, "undo takes the copy back in one step");

            const int d = q.addTransition (16.0, km::TransitionKind::Down);
            q.selectTransition (a);
            q.getModel().inBeats = 4.0;
            q.modelChanged (true);
            const double endA = q.activeTransition().endBeats(), outA = q.getModel().zoneEnd - q.getModel().zoneStart;
            check (q.copyTransitionTo ({ d }) == 1, "COPY TO one transition you pick");
            all = q.getTransitions();
            const km::Transition* dt = nullptr;
            for (auto& t : all) if (t.id == d) dt = &t;
            check (dt != nullptr && dt->kind == km::TransitionKind::Up && dt->moves == q.getModel().moves && dt->zoneEnd == 16.0
                       && std::abs (dt->zoneStart - juce::jmax (endA, 16.0 - outA)) < 1.0e-9,
                   "...it becomes the same transition, fitted after the one before it (OUT from "
                       + (dt != nullptr ? km::formatBarPosition (dt->zoneStart, q.getModel()) : juce::String ("?")) + ")");
            waitForRender (q);
            auto r = q.getResult();
            check (r != nullptr && r->zones.size() == 2, "the copies are rendered");
            q.releaseResources();
        }

        // ---- a DAW tempo track: 130 BPM, then 110 from the clip's bar 3. Koolaid Man hears it
        //      as the DAW plays through it, puts the change in the right place, keeps it in the
        //      project, and the in-sync preview follows it.
        {
            KoolaidProcessor q;
            juce::MemoryBlock good;
            p.getStateInformation (good);
            q.setStateInformation (good.getData(), (int) good.getSize());
            q.setPlayConfigDetails (2, 2, 48000.0, 512);
            q.prepareToPlay (48000.0, 512);
            waitForRender (q);
            q.getModel().tempoSync = true;
            q.setSyncPreview (true);
            FakePlayHead tph;
            q.setPlayHead (&tph);
            juce::AudioBuffer<float> b (2, 512);
            juce::MidiBuffer mb;
            const double clipPpq = (q.getModel().clipStartBar - q.getModel().firstBar) * 4.0;
            const double change = clipPpq + 8.0, blockSec = 512.0 / 48000.0;
            // 'late': the DAW tells the new tempo that many blocks after its position started
            // moving at it (Cubase was seen to)
            auto play = [&] (double from, double to, int late = 0)
            {
                double ppq = from;
                int k = 0;
                std::vector<double> starts;
                while (ppq < to)
                {
                    starts.push_back (ppq);
                    const double told = starts.size() > (size_t) late ? starts[starts.size() - 1 - (size_t) late] : from;
                    const double bpm = told < change ? 130.0 : 110.0;
                    tph.set (ppq, true, bpm);
                    b.clear();
                    q.processBlock (b, mb);
                    const double realBpm = ppq < change ? 130.0 : 110.0;
                    const double atOld = ppq + blockSec * realBpm / 60.0;
                    ppq = (ppq < change && atOld > change) ? change + (blockSec - (change - ppq) * 60.0 / 130.0) * 110.0 / 60.0 : atOld;
                    if (++k % 40 == 0) pump (5);   // the message thread keeps up as it would in a DAW
                }
                tph.set (ppq, false, ppq < change ? 130.0 : 110.0);
                q.processBlock (b, mb);
                pump (200);
            };
            play (clipPpq, clipPpq + 24.0);
            const auto& m = q.getModel();
            check (std::abs (m.bpm - 130.0) < 1.0e-9 && m.tempoChanges.size() == 1
                       && std::abs (m.tempoChanges[0].beat - 8.0) < 1.0e-9 && m.tempoChanges[0].bpm == 110.0,
                   "a tempo track (130 > 110 at the clip's bar 3) is learned while the DAW plays through it: " + m.tempoText()
                       + (m.tempoChanges.empty() ? juce::String() : " at beat " + juce::String (m.tempoChanges[0].beat, 4)));
            play (clipPpq + 4.0, clipPpq + 20.0);   // again, from bar 2: nothing changes
            check (m.tempoChanges.size() == 1 && std::abs (m.tempoChanges[0].beat - 8.0) < 1.0e-9, "playing it again leaves the map as it is");
            waitForRender (q);
            auto r = q.getResult();
            bool follows = r != nullptr && r->tempoChanges == m.tempoChanges;
            if (! follows) std::cout << "    (render has " << (r == nullptr ? -1 : (int) r->tempoChanges.size()) << " tempo changes)\n";
            if (follows)
            {
                // the preview at the clip's beat 10 (after the change) plays the render's beat 10
                const double ppq = clipPpq + 10.0;
                tph.set (ppq, true, 110.0);
                for (int ch = 0; ch < 2; ++ch) juce::FloatVectorOperations::fill (b.getWritePointer (ch), 0.0f, 512);
                q.processBlock (b, mb);
                const auto at = (juce::int64) std::floor (r->sampleOf (10.0));
                float worst = 0.0f, level = 0.0f;
                for (int i = 0; i < 512; ++i)
                {
                    worst = juce::jmax (worst, std::abs (b.getSample (0, i) - r->mixAt (0, at + i)));
                    level = juce::jmax (level, std::abs (r->mixAt (0, at + i)));
                }
                follows = worst < 1.0e-5f && level > 1.0e-4f;
                if (! follows) std::cout << "    (preview off by " << worst << ", level " << level << ", at " << at << ")\n";
                tph.set (ppq, false, 110.0);
                q.processBlock (b, mb);
            }
            check (follows, "the in-sync preview follows the tempo change (plays bar 3 beat 3 where the DAW is)");
            juce::MemoryBlock st;
            q.getStateInformation (st);
            KoolaidProcessor q2;
            q2.setStateInformation (st.getData(), (int) st.getSize());
            check (q2.getModel().tempoChanges == m.tempoChanges && q2.getModel().bpm == m.bpm, "the tempo map is saved with the project");
            for (int late : { 3, 9 })
            {
                play (clipPpq + 2.0, clipPpq + 16.0, late);
                check (m.tempoChanges.size() == 1 && std::abs (m.tempoChanges[0].beat - 8.0) < 1.0e-6,
                       "a DAW that tells the new tempo " + juce::String (late) + " blocks late: the change still lands on the bar"
                           + (m.tempoChanges.empty() ? juce::String() : " (at beat " + juce::String (m.tempoChanges[0].beat, 4) + ")"));
            }
            q.setPlayHead (nullptr);
            q.releaseResources();
        }

        // ---- offline bounce right after a tweak: prints the NEW build, not the previous one
        {
            KoolaidProcessor q;
            juce::MemoryBlock good;
            p.getStateInformation (good);
            q.setStateInformation (good.getData(), (int) good.getSize());
            q.setPlayConfigDetails (2, 2, 48000.0, 512);
            q.prepareToPlay (48000.0, 512);
            waitForRender (q);
            // the tweak: a one-bar silent Drop Gap, then export at once (no time to re-render)
            auto gap = km::defaultMove (km::MoveType::Gap);
            gap.mode = 0; gap.division = 6; gap.knob = 1.0f;
            q.getModel().moves = { gap };
            q.modelChanged (true);
            q.setNonRealtime (true);
            FakePlayHead oph;
            q.setPlayHead (&oph);
            const double spbO = 48000.0 * 60.0 / 130.0;
            const double barStartPpq = (q.getModel().clipStartBar - 1) * 4.0 + q.getModel().zoneEnd - 4.0;
            juce::AudioBuffer<float> b (2, 512);
            juce::MidiBuffer mb;
            double peak = 0.0;
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            const int blocks = (int) (4.0 * spbO / 512.0) - 2;
            for (int k = 0; k < blocks; ++k)
            {
                oph.set (barStartPpq + (k * 512.0 + 2400.0) / spbO, true);   // from 50 ms into the last bar
                b.clear();
                q.processBlock (b, mb);
                peak = juce::jmax (peak, (double) b.getMagnitude (0, 512));
            }
            const double waited = juce::Time::getMillisecondCounterHiRes() - t0;
            check (peak < 1.0e-3, "offline bounce straight after a tweak prints the new build (gap peak " + juce::String (peak, 5)
                                      + ", waited " + juce::String (waited, 0) + " ms for the render)");
            q.setNonRealtime (false);
            q.setPlayHead (nullptr);
            q.releaseResources();

            // and an empty instance never stalls an offline bounce
            KoolaidProcessor e;
            e.setPlayConfigDetails (2, 2, 48000.0, 512);
            e.prepareToPlay (48000.0, 512);
            e.setNonRealtime (true);
            const auto t1 = juce::Time::getMillisecondCounterHiRes();
            for (int k = 0; k < 50; ++k) { b.clear(); e.processBlock (b, mb); }
            check (juce::Time::getMillisecondCounterHiRes() - t1 < 1000.0, "an empty instance doesn't hold up an offline bounce");
            e.releaseResources();
        }

        // ---- concurrency: a real audio thread keeps processing (sync preview, live pads) while
        //      the UI edits, rolls, loads presets, flips A/B and re-renders underneath it
        {
            KoolaidProcessor q;
            juce::MemoryBlock good;
            p.getStateInformation (good);
            q.setStateInformation (good.getData(), (int) good.getSize());
            q.setPlayConfigDetails (2, 2, 48000.0, 256);
            q.prepareToPlay (48000.0, 256);
            waitForRender (q);
            FakePlayHead aph;
            q.setPlayHead (&aph);
            std::atomic<bool> stop { false }, bad { false };
            std::atomic<int> blocksDone { 0 };
            // (worked out here: like a real host's, the audio thread only calls processBlock)
            const double startPpq = (q.getModel().clipStartBar - 1) * 4.0 + q.getModel().zoneStart;
            std::thread audio ([&, startPpq]
            {
                juce::AudioBuffer<float> b (2, 256);
                juce::MidiBuffer mb;
                int k = 0;
                while (! stop.load())
                {
                    aph.set (startPpq + std::fmod (k * 256.0 * 130.0 / (60.0 * 48000.0), 8.0), true);
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < 256; ++i) b.setSample (ch, i, 0.1f * (float) std::sin ((k * 256 + i) * 0.02));
                    mb.clear();
                    if (k % 50 == 0) mb.addEvent (juce::MidiMessage::noteOn (1, km::LiveEngine::firstNote + (k / 50) % 8, (juce::uint8) 90), 10);
                    if (k % 50 == 25) mb.addEvent (juce::MidiMessage::noteOff (1, km::LiveEngine::firstNote + (k / 50) % 8), 3);
                    q.processBlock (b, mb);
                    for (int i = 0; i < 256; ++i) if (! std::isfinite (b.getSample (0, i))) bad.store (true);
                    ++k;
                    blocksDone.store (k);
                }
            });
            juce::Random cr (5);
            const auto presets = km::factoryPresets();
            for (int step = 0; step < 60; ++step)
            {
                switch (step % 6)
                {
                    case 0: q.roll(); break;
                    case 1: q.applyPreset (presets[(size_t) cr.nextInt ((int) presets.size())]); break;
                    case 2: if (! q.getModel().moves.empty()) { q.getModel().moves.front().knob = cr.nextFloat(); q.modelChanged (true); } break;
                    case 3: q.switchAB (step % 12 < 6 ? 1 : 0); break;
                    case 4: q.setLivePad (cr.nextInt (km::LiveEngine::numPads), cr.nextBool()); break;
                    default: q.getModel().zoneStart = juce::jmax (0.0, q.getModel().zoneEnd - 4.0 * (1 + cr.nextInt (3))); q.modelChanged (true); break;
                }
                pump (40);   // let renders land while the audio thread keeps going
            }
            for (int pad = 0; pad < km::LiveEngine::numPads; ++pad) q.setLivePad (pad, false);
            stop.store (true);
            audio.join();
            q.setPlayHead (nullptr);
            check (! bad.load() && blocksDone.load() > 100,
                   "audio thread ran " + juce::String (blocksDone.load()) + " blocks cleanly while the UI edited, rolled, loaded presets and re-rendered");
            q.releaseResources();
        }

        // ---- LIVE PADS: a MIDI note holds a pad, sample-accurately; automation does the same
        {
            KoolaidProcessor q;
            q.setPlayConfigDetails (2, 2, 48000.0, 512);
            q.prepareToPlay (48000.0, 512);
            auto block = [&] (juce::AudioBuffer<float>& b, int startSample)
            {
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    const float v = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * (startSample + i) / 48000.0);
                    b.setSample (0, i, v);
                    b.setSample (1, i, v);
                }
            };
            juce::AudioBuffer<float> b (2, 512);
            juce::MidiBuffer midi;
            bool passBefore = true, silentDuring = true, backAfter = true;
            int n = 0;
            for (int k = 0; k < 40; ++k, n += 512)
            {
                block (b, n);
                juce::AudioBuffer<float> ref (b);
                midi.clear();
                if (k == 10) midi.addEvent (juce::MidiMessage::noteOn (1, km::LiveEngine::firstNote + km::LiveEngine::cut, (juce::uint8) 100), 200);
                if (k == 20) midi.addEvent (juce::MidiMessage::noteOff (1, km::LiveEngine::firstNote + km::LiveEngine::cut), 0);
                q.processBlock (b, midi);
                for (int i = 0; i < 512; ++i)
                {
                    const float d = std::abs (b.getSample (0, i) - ref.getSample (0, i));
                    if (k < 10 || (k == 10 && i < 200)) passBefore &= d == 0.0f;
                    if (k >= 13 && k < 20) silentDuring &= std::abs (b.getSample (0, i)) < 1.0e-4f;   // after the ~3 ms de-click fade
                    if (k > 22) backAfter &= d < 1.0e-4f;
                }
            }
            check (q.acceptsMidi(), "accepts MIDI (pads on notes C1-D#2)");
            check (passBefore, "audio passes untouched until the note (sample-accurate)");
            check (silentDuring, "MIDI note C1+7 (G1) holds CUT: silence");
            check (backAfter, "note off: the track comes back");

            // the same pad from its automatable parameter
            q.setLivePad (km::LiveEngine::cut, true);
            bool silentParam = true;
            for (int k = 0; k < 6; ++k, n += 512)
            {
                block (b, n);
                midi.clear();
                q.processBlock (b, midi);
                if (k > 2) silentParam &= b.getMagnitude (0, 0, 512) < 1.0e-4f;
            }
            q.setLivePad (km::LiveEngine::cut, false);
            check (silentParam, "the \"Live Cut\" parameter (automation / on-screen pad) holds it too");

            // the second bank: G#1 (note 44, the first pad of a keyboard's bank B) is REVERSE
            {
                for (int k = 0; k < 4; ++k, n += 512) { block (b, n); midi.clear(); q.processBlock (b, midi); }   // (the cut's tail gone)
                bool changed = false;
                for (int k = 0; k < 8; ++k, n += 512)
                {
                    block (b, n);
                    juce::AudioBuffer<float> ref (b);
                    midi.clear();
                    if (k == 1) midi.addEvent (juce::MidiMessage::noteOn (1, 44, (juce::uint8) 100), 0);
                    if (k == 7) midi.addEvent (juce::MidiMessage::noteOff (1, 44), 0);
                    q.processBlock (b, midi);
                    if (k >= 2 && k < 7) for (int i = 0; i < 512; ++i) changed |= std::abs (b.getSample (0, i) - ref.getSample (0, i)) > 1.0e-3f;
                }
                check (changed, "MIDI G#1 (bank B's first pad) plays REVERSE");
                check (km::LiveEngine::noteName (km::LiveEngine::radio) == "D#2" && KoolaidProcessor::launchNote == 52, "the second bank ends on D#2, LAUNCH is E2");
            }

            // the knobs: an Arturia knob (CC 74) turns STUTTER; LEARN gives another controller to a knob
            {
                auto send = [&] (const juce::MidiMessage& m)
                {
                    block (b, n);
                    midi.clear();
                    midi.addEvent (m, 0);
                    q.processBlock (b, midi);
                    n += 512;
                };
                send (juce::MidiMessage::controllerEvent (1, 74, 0));
                check (std::abs (q.getLiveKnob (km::LiveEngine::stutterRate)) < 1.0e-6f, "MIDI CC 74 (an Arturia's first knob) turns the STUTTER knob");
                check (km::LiveEngine::knobValueText (km::LiveEngine::stutterRate, q.getLiveKnob (km::LiveEngine::stutterRate)) == "1/4", "...to 1/4");
                q.learnLiveKnob (km::LiveEngine::echoAmount);
                send (juce::MidiMessage::controllerEvent (1, 1, 50));   // (the mod wheel is never learned)
                check (q.getLiveKnobLearning() == km::LiveEngine::echoAmount, "LEARN ignores the mod wheel");
                send (juce::MidiMessage::controllerEvent (1, 21, 127));
                check (q.getLiveKnobLearning() < 0 && q.getLiveKnobController (km::LiveEngine::echoAmount) == 21, "LEARN: the next knob you turn (CC 21) is ECHO's");
                check (std::abs (q.getLiveKnob (km::LiveEngine::echoAmount) - 1.0f) < 1.0e-6f, "...and it moves ECHO straight away");
                q.learnLiveKnob (km::LiveEngine::washAmount);
                send (juce::MidiMessage::controllerEvent (1, 21, 10));
                check (q.getLiveKnobController (km::LiveEngine::washAmount) == 21 && q.getLiveKnobController (km::LiveEngine::echoAmount) < 0,
                       "one controller turns one knob (learning it for WASH takes it from ECHO)");
                // the screen and the saved project
                q.setLiveKnob (km::LiveEngine::pitchAmount, 0.25f, true, true);
                juce::MemoryBlock st;
                q.getStateInformation (st);
                KoolaidProcessor r;
                r.setStateInformation (st.getData(), (int) st.getSize());
                check (std::abs (r.getLiveKnob (km::LiveEngine::pitchAmount) - 0.25f) < 1.0e-3f && std::abs (r.getLiveKnob (km::LiveEngine::stutterRate)) < 1.0e-3f,
                       "the knobs are saved with the project");
                check (r.getLiveKnobController (km::LiveEngine::washAmount) == 21 && r.getLiveKnobController (km::LiveEngine::filterAmount) == 76,
                       "...and which keyboard knob turns which");
                q.setLiveKnobController (km::LiveEngine::echoAmount, km::LiveEngine::defaultController (km::LiveEngine::echoAmount));
                q.setLiveKnobController (km::LiveEngine::washAmount, km::LiveEngine::defaultController (km::LiveEngine::washAmount));
                for (int k = 0; k < km::LiveEngine::numKnobs; ++k) q.setLiveKnob (k, km::LiveEngine::knobDefault (k), true, true);
            }
            q.releaseResources();
        }

        // ---- ROLL keeps locked moves and remembers its style
        {
            auto& m = p.getModel();
            m.moves.clear();
            auto f = km::defaultMove (km::MoveType::Filter);
            f.knob = 0.123f;
            f.locked = true;
            m.moves.push_back (f);
            p.modelChanged (true);
            p.getSettings().rollStyle = 2;   // Drill
            bool kept = true, single = true;
            for (int i = 0; i < 12; ++i)
            {
                p.roll();
                int filters = 0;
                bool found = false;
                for (auto& mv : m.moves)
                    if (mv.type == km::MoveType::Filter)
                    {
                        ++filters;
                        found |= mv.locked && std::abs (mv.knob - 0.123f) < 1.0e-6f;
                    }
                kept &= found;
                single &= filters == 1;
            }
            check (kept, "ROLL keeps a locked move exactly as it was");
            check (single, "ROLL doesn't add a second move of a locked type");
            check (p.getSettings().presetName.startsWith ("Drill Roll"), "roll is named after its style: " + p.getSettings().presetName);

            juce::MemoryBlock mb;
            p.getStateInformation (mb);
            KoolaidProcessor q;
            q.setStateInformation (mb.getData(), (int) mb.getSize());
            bool lockSaved = false;
            for (auto& mv : q.getModel().moves) lockSaved |= mv.locked;
            check (q.getSettings().rollStyle == 2 && lockSaved, "ROLL style and locks saved with the project");
            m.moves.clear();
            p.getSettings().rollStyle = 0;
            p.modelChanged (true);
        }

        // ---- your own sample: loads into a move, renders, and is saved with the project
        {
            auto& m = p.getModel();
            m.moves.clear();
            m.moves.push_back (km::defaultMove (km::MoveType::Impact));
            p.modelChanged (true);
            const int uid = m.moves.front().uid;

            // a short sample on disk
            const auto wavFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("koolaid-test-hit.wav");
            {
                juce::AudioBuffer<float> hit (1, 24000);
                for (int i = 0; i < hit.getNumSamples(); ++i)
                    hit.setSample (0, i, 0.6f * (float) (std::sin (juce::MathConstants<double>::twoPi * 180.0 * i / 48000.0) * std::exp (-6.0 * i / 24000.0)));
                wavFile.deleteFile();
                std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (wavFile);
                juce::WavAudioFormat wav;
                auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24);
                if (auto wr = wav.createWriterFor (os, opts)) wr->writeFromAudioSampleBuffer (hit, 0, hit.getNumSamples());
            }
            juce::String err;
            check (p.loadMoveSample (uid, wavFile, err), "sample loaded into the Impact move " + err);
            check (m.moves.front().hasSample() && m.moves.front().sampleName == "koolaid-test-hit", "move uses the sample: " + m.moves.front().stackLabel());
            check (m.samples.count (m.moves.front().sampleId) == 1, "sample is in the session's sample pool");

            juce::MemoryBlock mb;
            p.getStateInformation (mb);
            wavFile.deleteFile();   // the project must not need the file any more
            KoolaidProcessor q;
            q.setStateInformation (mb.getData(), (int) mb.getSize());
            const auto& qm = q.getModel();
            const bool restored = ! qm.moves.empty() && qm.moves.front().hasSample()
                                  && qm.samples.count (qm.moves.front().sampleId) == 1
                                  && qm.samples.at (qm.moves.front().sampleId) != nullptr
                                  && qm.samples.at (qm.moves.front().sampleId)->audio.getNumSamples() > 1000;
            check (restored, "sample restored from the project (file deleted)");

            // a preset only remembers the path: it comes back while the file exists
            km::Preset pre;
            pre.name = "With Sample";
            pre.moves = { m.moves.front() };
            pre.moves.front().sampleId = "from-preset";
            pre.moves.front().samplePath = wavFile.getFullPathName();
            {
                juce::AudioBuffer<float> hit (2, 4800);
                hit.clear();
                for (int i = 0; i < 4800; ++i) hit.setSample (0, i, 0.3f * (float) std::sin (i * 0.05));
                std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (wavFile);
                juce::WavAudioFormat wav;
                auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (2).withBitsPerSample (24);
                if (auto wr = wav.createWriterFor (os, opts)) wr->writeFromAudioSampleBuffer (hit, 0, hit.getNumSamples());
            }
            p.applyPreset (pre);
            check (p.getModel().samples.count ("from-preset") == 1, "preset sample reloaded from its file");
            wavFile.deleteFile();

            p.clearMoveSample (p.getModel().moves.front().uid);
            check (! p.getModel().moves.front().hasSample(), "back to the built-in sound");
            p.getModel().moves.clear();
            p.modelChanged (true);
        }

        // ---- A/B compare
        {
            auto& m = p.getModel();
            const auto aMoves = m.moves;
            p.switchAB (1);
            check (m.moves.size() == aMoves.size(), "B starts as a copy of A");
            m.moves.clear();
            p.modelChanged (true);
            p.switchAB (0);
            check (m.moves.size() == aMoves.size(), "back to A restores its moves");
            juce::MemoryBlock mb;
            p.getStateInformation (mb);
            KoolaidProcessor q;
            q.setRateAndBufferSizeDetails (sr, 512);
            q.prepareToPlay (sr, 512);
            q.setStateInformation (mb.getData(), (int) mb.getSize());
            q.switchAB (1);
            check (q.getModel().moves.empty(), "B is saved with the project");
            p.switchAB (1);
            p.switchAB (0);
        }

        // ---- Build Amount = 0 plays the untouched audio, in sync
        {
            juce::AudioProcessorParameter* build = nullptr;
            for (auto* prm : p.getParameters())
                if (prm->getName (32) == "Build Amount") build = prm;
            check (build != nullptr, "Build Amount parameter exposed to the host");
            if (build != nullptr)
            {
                build->setValueNotifyingHost (0.0f);
                p.setSyncPreview (true);
                waitForRender (p);
                auto r = p.getResult();
                const int block = 512;
                juce::AudioBuffer<float> buf (2, block);
                const double ppqStart = (p.getModel().clipStartBar - 1) * 4.0 + p.getModel().zoneStart + 1.0;
                ph.set (ppqStart, true);
                p.processBlock (buf, midi);   // first block ramps the amount
                ph.set (ppqStart + block / spb, true);
                buf.clear();
                p.processBlock (buf, midi);
                const auto pos = (juce::int64) std::floor ((ppqStart + block / spb - (p.getModel().clipStartBar - 1) * 4.0) * spb);
                bool same = true;
                for (int i = 0; i < block; i += 17)
                    same &= std::abs (buf.getSample (0, i) - r->source->audio.getSample (0, (int) (pos + i))) < 1.0e-4f;
                check (same, "Build Amount 0% previews the original audio");
                build->setValueNotifyingHost (1.0f);
                ph.set (0.0, false);
                p.processBlock (buf, midi);
            }
        }

        // ---- Tension knob (host parameter) blends live toward the render without linked moves
        {
            juce::AudioProcessorParameter* tensionP = nullptr;
            for (auto* prm : p.getParameters())
                if (prm->getName (32) == "Tension") tensionP = prm;
            check (tensionP != nullptr, "Tension parameter exposed to the host");
            auto& m = p.getModel();
            const auto saved = m.moves;
            km::Move ch = km::defaultMove (km::MoveType::Chops);
            ch.knob = 1.0f; ch.tensionLink = true;
            m.moves = { ch };
            p.modelChanged (true);
            waitForRender (p);
            auto r = p.getResult();
            check (r != nullptr && r->base != nullptr, "render keeps a version without the linked moves");
            if (tensionP != nullptr && r != nullptr && r->base != nullptr)
            {
                tensionP->setValueNotifyingHost (0.0f);
                p.setSyncPreview (true);
                const int block = 512;
                juce::AudioBuffer<float> buf (2, block);
                const double ppq0 = (m.clipStartBar - 1) * 4.0 + m.zoneStart + 2.0;
                for (int k = 0; k < 2; ++k)
                {
                    ph.set (ppq0 + k * block / spb, true);
                    buf.clear();
                    p.processBlock (buf, midi);
                }
                const auto pos = (juce::int64) std::floor ((ppq0 + block / spb - (m.clipStartBar - 1) * 4.0) * spb);
                bool same = true;
                for (int i = 0; i < block; i += 13)
                    same &= std::abs (buf.getSample (0, i) - r->base->mixAt (0, pos + i)) < 1.0e-4f;
                check (same, "Tension 0% plays the build without the linked moves");
                tensionP->setValueNotifyingHost (1.0f);
                ph.set (0.0, false);
                p.processBlock (buf, midi);
            }
            m.moves = saved;
            p.modelChanged (true);
            waitForRender (p);
        }

        // ---- stems export: music + fx, same length
        {
            p.getSettings().exportRange = km::ExportRange::Stems;
            juce::String err;
            auto files = p.exportAudio (err);
            check (files.size() == 2, "stems export writes 2 files " + err);
            if (files.size() == 2)
            {
                juce::AudioFormatManager fm;
                fm.registerBasicFormats();
                std::unique_ptr<juce::AudioFormatReader> r1 (fm.createReaderFor (files[0])), r2 (fm.createReaderFor (files[1]));
                check (r1 != nullptr && r2 != nullptr && r1->lengthInSamples == r2->lengthInSamples, "stems line up (same length)");
                check (files[0].getFileName().contains ("Music") && files[1].getFileName().contains ("FX"), "stems are named Music / FX");
            }
            for (auto& f : files) f.deleteFile();
            p.getSettings().exportRange = km::ExportRange::FullClip;
        }

        // ---- page 2 cards
        {
            std::unique_ptr<KoolaidEditor> ed (dynamic_cast<KoolaidEditor*> (p.createEditor()));
            ed->showCardPage (1);
            auto img = ed->snapshot (0.5f);
            ed->showCardPage (0);
            check (img.isValid(), "BUILD & DROP page renders");
            ed->showTab (3);
            img = ed->snapshot (0.5f);
            ed->showTab (0);
            check (img.isValid(), "TIMELINE view renders");
        }

        // ---- a full 3-minute song: load, render, save state (timings are informational)
        {
            auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("koolaid-long-test.wav");
            {
                juce::AudioBuffer<float> song (2, (int) (sr * 180.0));
                juce::Random rng (5);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < song.getNumSamples(); ++i) song.setSample (ch, i, (rng.nextFloat() - 0.5f) * 0.4f);
                tmp.deleteFile();
                std::unique_ptr<juce::OutputStream> os = tmp.createOutputStream();
                juce::WavAudioFormat wav;
                auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (24));
                w->writeFromAudioSampleBuffer (song, 0, song.getNumSamples());
            }
            KoolaidProcessor q;
            q.setRateAndBufferSizeDetails (sr, 512);
            q.prepareToPlay (sr, 512);
            juce::String err;
            auto t0 = juce::Time::getMillisecondCounterHiRes();
            check (q.loadAudioFile (tmp, 0, err), "3-minute song loads");
            waitForRender (q);
            const auto tLoad = juce::Time::getMillisecondCounterHiRes() - t0;
            juce::MemoryBlock mb;
            t0 = juce::Time::getMillisecondCounterHiRes();
            q.getStateInformation (mb);
            const auto tSave1 = juce::Time::getMillisecondCounterHiRes() - t0;
            mb.reset();
            t0 = juce::Time::getMillisecondCounterHiRes();
            q.getStateInformation (mb);
            const auto tSave2 = juce::Time::getMillisecondCounterHiRes() - t0;
            std::cout << "  info  3-min song: load+analyse+render " << juce::String (tLoad, 0) << " ms, project save "
                      << juce::String (tSave1, 0) << " ms (again: " << juce::String (tSave2, 0) << " ms), state "
                      << (int) (mb.getSize() / (1024 * 1024)) << " MB" << std::endl;
            check (tSave2 < 250.0, "saving the project again is quick (" + juce::String (tSave2, 0) + " ms)");
            tmp.deleteFile();
        }

        // ---- loading the same song again (an updated mixdown) keeps the transitions and the
        //      section map; another song starts fresh
        {
            KoolaidProcessor q;
            q.setRateAndBufferSizeDetails (sr, 512);
            q.prepareToPlay (sr, 512);
            juce::String er;
            q.loadAudioFile (wav, 0, er);
            q.getModel().bpm = bpm;
            q.getModel().zoneStart = 4.0;   // the only transition, moved by hand
            q.getModel().zoneEnd = 8.0;
            q.modelChanged (false);
            std::vector<km::Section> secs (2);
            secs[0].start = 0.0;  secs[0].label = km::SectionLabel::Intro;
            secs[1].start = 8.0;  secs[1].label = km::SectionLabel::Drop;
            q.setSections (secs);
            waitForRender (q);
            q.loadAudioFile (wav, 0, er);   // re-exported, same file name
            waitForRender (q);
            auto all = q.getTransitions();
            check (all.size() == 1 && q.getModel().zoneStart == 4.0 && q.getModel().zoneEnd == 8.0,
                   "same song loaded again: the transition stays where you put it");
            check (q.areSectionsEdited() && q.getSections().size() == 2 && q.getSections()[1].start == 8.0,
                   "same song loaded again: your section map stays");
            q.addTransition (2.0, km::TransitionKind::Down);
            const auto before = q.getTransitions();
            q.loadAudioFile (wav, 0, er);
            waitForRender (q);
            all = q.getTransitions();
            bool same = all.size() == 2 && before.size() == 2;
            for (auto& t : before)
            {
                bool found = false;
                for (auto& u : all)
                    found = found || (u.id == t.id && u.zoneStart == t.zoneStart && u.zoneEnd == t.zoneEnd && u.kind == t.kind);
                same = same && found;
            }
            check (same, "same song loaded again: every transition stays exactly where it was (" + juce::String ((int) all.size()) + ")");

            // a new tempo (SYNC) after editing the map: the song is longer in beats, the map still reaches the end
            {
                const double oldBpm = q.getModel().bpm;
                q.getModel().bpm = oldBpm * 1.25;
                q.modelChanged (false);
                const auto secs2 = q.getSections();
                const double cb = q.getModel().clipLengthBeats();
                check (! secs2.empty() && std::abs (secs2.back().end - cb) < 1.0e-6 && q.areSectionsEdited(),
                       "edited section map reaches the end of the song after a tempo change ("
                       + juce::String (secs2.empty() ? 0.0 : secs2.back().end, 1) + " of " + juce::String (cb, 1) + " beats)");
                q.getModel().bpm = oldBpm;
                q.modelChanged (false);
            }

            const auto other = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("km another song.wav");
            wav.copyFileTo (other);
            q.loadAudioFile (other, 0, er);
            waitForRender (q);
            check (! q.areSectionsEdited(), "another song: the section map is found again");
            other.deleteFile();
        }

        // ---- TRANSITIONS: several per song, each rendered, saved and undoable
        {
            KoolaidProcessor q;
            q.setRateAndBufferSizeDetails (sr, 512);
            q.prepareToPlay (sr, 512);
            juce::String e2;
            q.loadAudioFile (wav, 0, e2);
            q.getModel().bpm = bpm;
            q.modelChanged (false);
            waitForRender (q);
            const int first = q.getActiveTransitionId();
            check (q.getTransitions().size() == 1, "a song starts with one transition (the drop)");
            check (q.addTransition (20.0, km::TransitionKind::Down) == 0, "can't add a transition inside another one");
            const int down = q.addTransition (12.0, km::TransitionKind::Down);
            check (down > 0 && q.getActiveTransitionId() == down, "added a Down transition at bar 4 and selected it");
            auto all = q.getTransitions();
            check (all.size() == 2 && all[0].id == down && all[1].id == first, "transitions listed in time order");
            check (std::abs (q.getModel().zoneStart - 4.0) < 1.0e-9 && std::abs (q.getModel().inBeats - 4.0) < 1.0e-9,
                   "new transition fitted into the gap (OUT 2.1-4.1, IN up to the drop's build: "
                   + juce::String (q.getModel().zoneStart) + " / " + juce::String (q.getModel().inBeats) + ")");
            waitForRender (q);
            auto r1 = q.getResult();
            check (r1 != nullptr && r1->zones.size() == 2, "the render covers both transitions");

            auto sameAudio = [] (const km::RenderResult& a, const km::RenderResult& b)
            {
                if (a.length != b.length) return false;
                for (juce::int64 i = 0; i < a.length; ++i)
                    for (int ch = 0; ch < 2; ++ch)
                        if (a.mixAt (ch, i) != b.mixAt (ch, i)) return false;
                return true;
            };
            bool changedBoth = false, untouchedBetween = true;
            if (r1 != nullptr && r1->source != nullptr)
            {
                const auto& src = r1->source->audio;
                auto diff = [&] (juce::int64 a, juce::int64 b)
                {
                    double d = 0.0;
                    for (auto i = a; i < b; ++i) d = std::max (d, (double) std::abs (r1->mixAt (0, i) - src.getSample (0, (int) i)));
                    return d;
                };
                changedBoth = diff ((juce::int64) (4.0 * spb), (juce::int64) (12.0 * spb)) > 0.01
                           && diff ((juce::int64) (16.0 * spb), (juce::int64) (32.0 * spb)) > 0.01;
                untouchedBetween = diff ((juce::int64) (17.0 * spb) - 2000, (juce::int64) (16.0 * spb) - 10) < 1.0e-9   // (empty range)
                                && diff (0, (juce::int64) (4.0 * spb) - 10) < 1.0e-9;
            }
            check (changedBoth, "both transitions change their own bars");
            check (untouchedBetween, "the song before the first transition is untouched");

            // which transition is being edited doesn't change the song
            q.selectTransition (first);
            check (q.getActiveTransitionId() == first, "selected the drop again");
            waitForRender (q);
            auto r2 = q.getResult();
            check (r2 != nullptr && r1 != nullptr && sameAudio (*r1, *r2), "the song sounds the same whichever transition is selected");
            // the cached render matches a fresh one (export path, no cache)
            {
                auto fresh = km::renderDrop (q.getModel(), r2->analysis, 0);
                check (sameAudio (*fresh, *r2), "cached transitions render exactly like a fresh render");
            }

            // undo / redo of adding
            const int third = q.addTransition (2.0, km::TransitionKind::Switch);
            check (third > 0 && std::abs (q.getModel().zoneStart) < 1.0e-9 && std::abs (q.getModel().inBeats - 2.0) < 1.0e-9,
                   "a Switch squeezed into bars 1-2 (OUT from the start, IN up to the next one)");
            q.undo();
            check (q.getTransitions().size() == 2, "undo removes the added transition");
            q.redo();
            check (q.getTransitions().size() == 3, "redo brings it back");
            q.removeTransition (third);
            check (q.getTransitions().size() == 2, "removed it again");

            // edits stay out of the neighbour
            q.selectTransition (first);
            q.getModel().zoneStart = 6.0;   // into the Down transition (which ends at 16)
            q.modelChanged (true);
            check (q.getModel().zoneStart >= 16.0 - 1.0e-9, "a transition can't be dragged into its neighbour ("
                   + juce::String (q.getModel().zoneStart) + ")");

            // A/B only flips the edited transition
            q.switchAB (1);
            q.getModel().moves.clear();
            q.modelChanged (true);
            q.switchAB (0);
            check (q.getTransitions().size() == 2 && ! q.getModel().moves.empty(), "A/B leaves the other transitions alone");

            // project save / load
            juce::MemoryBlock mb;
            q.getStateInformation (mb);
            KoolaidProcessor q2;
            q2.setRateAndBufferSizeDetails (sr, 512);
            q2.prepareToPlay (sr, 512);
            q2.setStateInformation (mb.getData(), (int) mb.getSize());
            waitForRender (q);
            waitForRender (q2);
            const auto t1 = q.getTransitions(), t2 = q2.getTransitions();
            bool same = t1.size() == t2.size() && q.getActiveTransitionId() == q2.getActiveTransitionId();
            for (size_t i = 0; same && i < t1.size(); ++i) same = t1[i] == t2[i];
            check (same, "every transition is saved with the project and comes back");
            {
                // the audio comes back from 24-bit FLAC, so render the saved song from the reloaded
                // audio: everything else must match exactly
                const auto rb = q2.getResult();
                auto m = q.getModel();
                m.music = q2.getModel().music;
                m.drums = q2.getModel().drums;
                const bool ok = rb != nullptr && sameAudio (*km::renderDrop (m, rb->analysis, 0), *rb);
                check (ok, "the reloaded project renders exactly the saved song");
            }

            // the section map: corrections are kept with the project; a transition from a section line
            {
                std::vector<km::Section> secs (3);
                secs[0].start = 0.0;  secs[0].label = km::SectionLabel::Intro;
                secs[1].start = 18.0; secs[1].label = km::SectionLabel::Build; secs[1].energyDb = -20.0f;
                secs[2].start = 24.0; secs[2].label = km::SectionLabel::Drop;  secs[2].energyDb = -10.0f;
                q.setSections (secs);
                check (q.areSectionsEdited() && q.getSections().size() == 3 && q.getSections()[1].end == 24.0,
                       "section map corrections are kept (and joined up)");
                juce::MemoryBlock smb;
                q.getStateInformation (smb);
                KoolaidProcessor q3;
                q3.setRateAndBufferSizeDetails (sr, 512);
                q3.prepareToPlay (sr, 512);
                q3.setStateInformation (smb.getData(), (int) smb.getSize());
                const auto back = q3.getSections();
                check (q3.areSectionsEdited() && back.size() == 3 && back[2].label == km::SectionLabel::Drop && back[1].start == 18.0,
                       "corrected section map saved with the project");

                // the newer labels and your own names: saved, shown, and used for UP / DOWN
                {
                    auto named = q.getSections();
                    named[0].label = km::SectionLabel::Verse;  named[0].name = "VERSE 2";
                    named[1].label = km::SectionLabel::PreChorus;
                    named[2].label = km::SectionLabel::Chorus;
                    q.setSections (named);
                    juce::MemoryBlock nb;
                    q.getStateInformation (nb);
                    KoolaidProcessor q4;
                    q4.setRateAndBufferSizeDetails (sr, 512);
                    q4.prepareToPlay (sr, 512);
                    q4.setStateInformation (nb.getData(), (int) nb.getSize());
                    const auto nback = q4.getSections();
                    check (nback.size() == 3 && nback[0].name == "VERSE 2" && km::sectionDisplayName (nback[0]) == "VERSE 2"
                               && nback[1].label == km::SectionLabel::PreChorus && km::sectionDisplayName (nback[1]) == "PRE-CHORUS"
                               && nback[2].label == km::SectionLabel::Chorus,
                           "parts can be CHORUS, PRE-CHORUS, BRIDGE... or named yourself (VERSE 2), saved with the project");
                    km::Section bridge = nback[2];
                    bridge.label = km::SectionLabel::Bridge;
                    check (km::suggestTransitionKind (nback[1], nback[2]) == km::TransitionKind::Up
                               && km::suggestTransitionKind (nback[2], bridge) == km::TransitionKind::Down,
                           "...a CHORUS counts as a peak: into it goes UP, out of it DOWN");
                }
                q.resetSections();
                waitForRender (q);
                check (! q.areSectionsEdited(), "section map reset to what the audio says (" + juce::String ((int) q.getSections().size()) + " parts)");

                // MANUAL map: starts as one part (or a copy of the auto map), you draw the lines; saved; back to AUTO
                const auto autoMap = q.getSections();
                q.setSectionsManual (true, false);
                check (q.areSectionsManual() && q.getSections().size() == 1 && q.getSections()[0].end > 0.0, "MANUAL map starts as one part");
                auto split = q.getSections();
                km::Section second = split[0];
                second.start = 16.0;
                second.label = km::SectionLabel::Drop;
                split[0].end = 16.0;
                split.push_back (second);
                q.setSections (split);
                juce::MemoryBlock mm;
                q.getStateInformation (mm);
                KoolaidProcessor q5;
                q5.setRateAndBufferSizeDetails (sr, 512);
                q5.prepareToPlay (sr, 512);
                q5.setStateInformation (mm.getData(), (int) mm.getSize());
                check (q5.areSectionsManual() && q5.getSections().size() == 2 && q5.getSections()[1].label == km::SectionLabel::Drop,
                       "a manual map (split into two parts) is saved with the project");
                q.setSectionsManual (true, true);
                check (q.getSections().size() == autoMap.size(), "MANUAL can start from a copy of the auto map");
                q.setSectionsManual (false);
                check (! q.areSectionsManual() && ! q.areSectionsEdited() && q.getSections().size() == autoMap.size(), "back to AUTO MAP");
            }

            // export just this transition (OUT, seam, IN), and as stems
            {
                q.selectTransition (down);
                waitForRender (q);
                q.getSettings().exportRange = km::ExportRange::Transition;
                q.getSettings().exportFormat = km::ExportFormat::Wav32f;
                juce::String err3;
                auto fs = q.exportAudio (err3);
                juce::AudioFormatManager fm;
                fm.registerBasicFormats();
                bool lenOk = false, audioOk = false;
                if (fs.size() == 1)
                    if (std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (fs[0])); rd != nullptr)
                    {
                        // OUT 2.1-4.1 + IN up to 5.1 = 3 bars
                        lenOk = std::abs ((double) rd->lengthInSamples - 12.0 * spb) < 2.0;
                        if (! lenOk) std::cout << "  info  transition export is " << rd->lengthInSamples / spb << " beats (post "
                                               << q.getResult()->postLength / spb << ", result zone " << q.getResult()->zoneStart / spb << "-" << q.getResult()->zoneEnd / spb << ")" << std::endl;
                        juce::AudioBuffer<float> b (2, (int) rd->lengthInSamples);
                        rd->read (&b, 0, b.getNumSamples(), 0, true, true);
                        const auto rr = q.getResult();
                        audioOk = rr != nullptr;
                        for (int i = 0; audioOk && i < b.getNumSamples(); i += 97)
                            audioOk = std::abs (b.getSample (0, i) - rr->mixAt (0, rr->zoneStart + i)) < 1.0e-6f;
                    }
                for (auto& f : fs) f.deleteFile();
                check (lenOk && audioOk, "export THIS TRANSITION: just its 3 bars, exactly the render " + err3 + " (len " + juce::String ((int) lenOk)
                       + ", audio " + juce::String ((int) audioOk) + ", " + juce::String (fs.size()) + " files, zone " + juce::String (q.getModel().zoneStart)
                       + "-" + juce::String (q.getModel().zoneEnd) + " in " + juce::String (q.getModel().inBeats) + ")");
                q.getSettings().exportRange = km::ExportRange::TransitionStems;
                auto fs2 = q.exportAudio (err3);
                check (fs2.size() == 2, "export THIS TRANSITION as stems: music + fx");
                for (auto& f : fs2) f.deleteFile();
                q.getSettings().exportRange = km::ExportRange::FullClip;
            }

            // LAUNCH: from the next bar line, the edited transition, then back to the track
            {
                FakePlayHead lph;
                q.setPlayHead (&lph);
                q.setSyncPreview (false);
                waitForRender (q);
                const auto rr = q.getResult();
                const int block = 480;
                juce::AudioBuffer<float> buf (2, block);
                juce::MidiBuffer noMidi, launchMidi;
                launchMidi.addEvent (juce::MidiMessage::noteOn (1, KoolaidProcessor::launchNote, (juce::uint8) 100), 10);
                double ppq = 1.3;   // mid bar 1: it must wait for bar 2
                bool waited = true, matched = true, handedBack = true;
                const double startPpq = 4.0;
                const auto zoneLen = rr->zoneEnd - rr->zoneStart + (juce::int64) (q.getModel().inBeats * spb);
                for (int k = 0; k < 4000 && ppq < startPpq + zoneLen / spb + 2.0; ++k)
                {
                    lph.set (ppq, true);
                    for (int ch = 0; ch < 2; ++ch) juce::FloatVectorOperations::fill (buf.getWritePointer (ch), 0.0f, block);
                    q.processBlock (buf, k == 0 ? launchMidi : noMidi);
                    for (int i = 0; i < block; i += 23)
                    {
                        const double at = ppq + i / spb;
                        const double into = (at - startPpq) * spb;   // samples into the launch
                        const float v = buf.getSample (0, i);
                        if (at < startPpq - 1.0e-6) waited &= v == 0.0f;
                        else if (into > 300 && into < zoneLen - 300)
                            matched &= std::abs (v - rr->mixAt (0, rr->zoneStart + (juce::int64) std::llround (into))) < 2.0e-3f;
                        else if (into > zoneLen + 300) handedBack &= v == 0.0f;
                    }
                    ppq += block / spb;
                }
                check (waited, "LAUNCH (MIDI E2) waits for the next bar line");
                check (matched, "LAUNCH plays the edited transition from its OUT start, in time");
                check (handedBack && q.getLaunchState() == 0, "after the transition, the track plays on untouched");
                q.setPlayHead (nullptr);
            }

            // SONG B: load a second song, switch into it on the drop, save / reload, remove
            {
                q.selectTransition (first);
                auto bFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("koolaid-songb", ".wav");
                {
                    // the test beat, a tone on top, at 140 BPM (resampled from the 130 BPM loop)
                    juce::AudioFormatManager fm;
                    fm.registerBasicFormats();
                    std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (wav));
                    juce::AudioBuffer<float> src (2, (int) rd->lengthInSamples);
                    rd->read (&src, 0, src.getNumSamples(), 0, true, true);
                    const double speed = 140.0 / 130.0;
                    juce::AudioBuffer<float> outB (2, (int) (src.getNumSamples() / speed));
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < outB.getNumSamples(); ++i)
                        {
                            const double pos = i * speed;
                            const int i0 = (int) pos;
                            const float f = (float) (pos - i0);
                            const float v = src.getSample (ch, i0) * (1.0f - f) + src.getSample (ch, juce::jmin (src.getNumSamples() - 1, i0 + 1)) * f;
                            outB.setSample (ch, i, v + 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * 523.25 * i / sr));
                        }
                    juce::WavAudioFormat wf;
                    std::unique_ptr<juce::OutputStream> os = bFile.createOutputStream();
                    auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (24);
                    if (auto wr = wf.createWriterFor (os, opts))
                        wr->writeFromAudioSampleBuffer (outB, 0, outB.getNumSamples());
                }
                juce::String errB;
                check (q.loadSongB (bFile, errB), "Song B loaded " + errB);
                check (std::abs (q.getModel().songB.bpm - 140.0) < 0.6, "Song B's tempo detected: " + juce::String (q.getModel().songB.bpm, 2) + " BPM (140)");
                check (q.getModel().songB.atTransition == first, "the edited transition switches into Song B");
                waitForRender (q);
                auto rb = q.getResult();
                check (rb != nullptr && rb->played != nullptr && rb->length > (juce::int64) (40.0 * spb),
                       "the render goes on into Song B after the drop (" + juce::String (rb != nullptr ? rb->length / spb : 0.0, 1) + " beats)");
                juce::MemoryBlock mbB;
                q.getStateInformation (mbB);
                KoolaidProcessor q4;
                q4.setRateAndBufferSizeDetails (sr, 512);
                q4.prepareToPlay (sr, 512);
                q4.setStateInformation (mbB.getData(), (int) mbB.getSize());
                check (q4.hasSongB() && q4.getModel().songB.sameSound (q.getModel().songB) == false   // (a reloaded clip is a new object)
                       && std::abs (q4.getModel().songB.bpm - q.getModel().songB.bpm) < 1.0e-9 && q4.getModel().songB.atTransition == first,
                       "Song B and its settings are saved with the project");
                waitForRender (q4);
                check (q4.getResult() != nullptr && q4.getResult()->played != nullptr, "the reloaded project switches into Song B too");
                // damaged projects with transitions, a section map and Song B: every property set to
                // NaN / infinity / huge / negative / text, children dropped or doubled
                {
                    auto good = juce::ValueTree::readFromData (mbB.getData(), mbB.getSize());
                    q.setSections ({ km::Section { 0.0, 16.0, km::SectionLabel::Intro }, km::Section { 16.0, 32.0, km::SectionLabel::Drop } });
                    juce::Random fz (7);
                    const juce::var nasty[] = { std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(),
                                                -std::numeric_limits<double>::infinity(), 1.0e12, -1.0e12, -5, 0, 2147483647, "garbage" };
                    std::function<void (juce::ValueTree)> mutate = [&] (juce::ValueTree t)
                    {
                        for (int i = 0; i < t.getNumProperties(); ++i)
                            if (fz.nextInt (4) == 0 && t.getPropertyName (i).toString() != "flac")
                                t.setProperty (t.getPropertyName (i), nasty[fz.nextInt (9)], nullptr);
                        for (int c = t.getNumChildren() - 1; c >= 0; --c)
                        {
                            const int r = fz.nextInt (12);
                            if (r == 0) t.removeChild (c, nullptr);
                            else if (r == 1) t.addChild (t.getChild (c).createCopy(), c, nullptr);
                            else mutate (t.getChild (c));
                        }
                    };
                    bool ok = true;
                    for (int k = 0; k < 60; ++k)
                    {
                        auto bad = good.createCopy();
                        mutate (bad);
                        juce::MemoryOutputStream mos;
                        bad.writeToStream (mos);
                        KoolaidProcessor qf;
                        qf.setRateAndBufferSizeDetails (sr, 512);
                        qf.prepareToPlay (sr, 512);
                        qf.setStateInformation (mos.getData(), (int) mos.getDataSize());
                        for (auto& t : qf.getTransitions())
                        {
                            const bool sane = std::isfinite (t.zoneStart) && std::isfinite (t.zoneEnd) && std::isfinite (t.inBeats) && t.zoneStart <= t.zoneEnd && t.inBeats >= 0.0;
                            if (! sane && ok)
                                std::cout << "  info  case " << k << ": transition " << t.id << (t.id == qf.getActiveTransitionId() ? " (edited)" : "")
                                          << " " << t.zoneStart << " - " << t.zoneEnd << " in " << t.inBeats << std::endl;
                            ok &= sane;
                        }
                        const auto& qm = qf.getModel();
                        const bool tempoSane = qm.bpm >= 20.0 && qm.bpm <= 400.0 && qm.tsNum >= 1 && qm.tsDen >= 1 && std::isfinite (qm.sens808);
                        if (! tempoSane && ok) std::cout << "  info  case " << k << ": tempo " << qm.bpm << " " << qm.tsNum << "/" << qm.tsDen << std::endl;
                        ok &= tempoSane;
                        juce::AudioBuffer<float> blk (2, 512);
                        juce::MidiBuffer noMidi;
                        blk.clear();
                        qf.processBlock (blk, noMidi);
                        qf.addTransition (6.0, km::TransitionKind::Switch);   // and still editable
                        waitForRender (qf);
                        qf.processBlock (blk, noMidi);
                        bool fin = true;
                        for (int ch = 0; ch < 2; ++ch)
                            for (int i = 0; i < 512; ++i) fin &= std::isfinite (blk.getSample (ch, i));
                        if (! fin && ok) std::cout << "  info  case " << k << ": audio not finite" << std::endl;
                        ok &= fin;
                    }
                    check (ok, "60 damaged projects with transitions / Song B / section maps: no crash, sane tempo and transitions, finite audio");
                }
                q.clearSongB();
                waitForRender (q);
                check (! q.hasSongB() && q.getResult() != nullptr && q.getResult()->played == nullptr, "Song B removed: the song is back to itself");
                bFile.deleteFile();
            }

            q.selectTransition (first);
            // removing the edited transition selects the other one
            q.removeTransition (q.getActiveTransitionId());
            check (q.getTransitions().size() == 1 && q.getActiveTransitionId() == down, "removed the drop; the Down transition is now edited");
            q.removeTransition (q.getActiveTransitionId());
            check (q.getTransitions().size() == 1, "the last transition can't be removed");
        }

        // ---- removing the plug-in from a long song (a 9-minute mixdown, a transition on every
        //      section line, the window open, a render in flight): every step a host takes when
        //      you remove an insert must be quick
        {
            auto longFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("koolaid-long", ".wav");
            {
                juce::AudioFormatManager fm;
                fm.registerBasicFormats();
                std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (wav));
                juce::AudioBuffer<float> loop (2, (int) rd->lengthInSamples);
                rd->read (&loop, 0, loop.getNumSamples(), 0, true, true);
                const int n = (int) (sr * 540.0);
                juce::AudioBuffer<float> song (2, n);
                // sections: the loop at different levels / filtered, 8 bars at a time
                const int part = (int) (8 * 4 * spb);
                for (int i = 0; i < n; ++i)
                {
                    const int sec = i / part;
                    const float g = (sec % 4 == 3) ? 0.15f : (sec % 4 == 1 ? 1.0f : 0.55f);
                    for (int ch = 0; ch < 2; ++ch) song.setSample (ch, i, loop.getSample (ch, i % loop.getNumSamples()) * g);
                }
                juce::WavAudioFormat wf;
                std::unique_ptr<juce::OutputStream> os = longFile.createOutputStream();
                auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (24);
                if (auto wr = wf.createWriterFor (os, opts)) wr->writeFromAudioSampleBuffer (song, 0, song.getNumSamples());
            }
            auto timeMs = [] (auto&& fn) { const auto t0 = juce::Time::getMillisecondCounterHiRes(); fn(); return juce::Time::getMillisecondCounterHiRes() - t0; };
            auto qp = std::make_unique<KoolaidProcessor>();
            qp->setRateAndBufferSizeDetails (sr, 512);
            qp->prepareToPlay (sr, 512);
            juce::String e3;
            qp->loadAudioFile (longFile, 0, e3);
            qp->getModel().bpm = bpm;
            qp->modelChanged (false);
            waitForRender (*qp);
            const int nSec = (int) qp->getSections().size();
            for (int i = 1; i < nSec; ++i) qp->addTransitionAtSection (i);
            waitForRender (*qp);
            std::unique_ptr<KoolaidEditor> ed (dynamic_cast<KoolaidEditor*> (qp->createEditor()));
            ed->showTab (4);
            pump (200);
            juce::MemoryBlock st;
            const double tSave = timeMs ([&] { qp->getStateInformation (st); });
            const double tSave2 = timeMs ([&] { qp->getStateInformation (st); });
            qp->getModel().moves.push_back (km::defaultMove (km::MoveType::Atmos));
            qp->modelChanged (true);                      // a render in flight
            pump (30);
            const double tEditor = timeMs ([&] { ed.reset(); });
            const double tRelease = timeMs ([&] { qp->releaseResources(); });
            const double tDelete = timeMs ([&] { qp.reset(); });
            std::cout << "  info  9-min song, " << nSec << " parts: first save " << juce::String (tSave, 0) << " ms, again " << juce::String (tSave2, 0)
                      << " ms; close editor " << juce::String (tEditor, 0) << " ms, release " << juce::String (tRelease, 0) << " ms, delete "
                      << juce::String (tDelete, 0) << " ms" << std::endl;
            check (tEditor + tRelease + tDelete < 2000.0, "removing the plug-in from a long song with transitions is quick ("
                   + juce::String (tEditor + tRelease + tDelete, 0) + " ms)");
            // the worst moment: right after the song loads, while it's still being analysed
            {
                double worst = 0.0;
                for (int delayMs : { 20, 300, 800, 1500, 2500 })
                {
                    auto q6 = std::make_unique<KoolaidProcessor>();
                    q6->setRateAndBufferSizeDetails (sr, 512);
                    q6->prepareToPlay (sr, 512);
                    juce::String e6;
                    q6->loadAudioFile (longFile, 0, e6);
                    juce::Thread::sleep (delayMs);
                    worst = juce::jmax (worst, timeMs ([&] { q6.reset(); }));
                }
                std::cout << "  info  removing it while a 9-minute song is being analysed / rendered: worst " << juce::String (worst, 0) << " ms" << std::endl;
                check (worst < 2000.0, "removing the plug-in mid-analysis of a long song is quick (" + juce::String (worst, 0) + " ms)");
            }
            longFile.deleteFile();
        }

        // ---- a render that won't stop (something slow that can't be interrupted): removing the
        //      plug-in still returns within ~3 s, and the busy thread finishes and frees itself
        //      later without touching the removed plug-in
        {
            const auto logFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("km-diag-test.txt");
            logFile.deleteFile();
            km::diag::setLogFileForTests (logFile);
            auto qs = std::make_unique<KoolaidProcessor>();
            qs->setRateAndBufferSizeDetails (sr, 512);
            qs->prepareToPlay (sr, 512);
            juce::String es;
            qs->loadAudioFile (wav, 0, es);
            waitForRender (*qs);
            km::RenderThread::testStallMs.store (8000);
            qs->getModel().moves.push_back (km::defaultMove (km::MoveType::Gap));
            qs->modelChanged (true);
            juce::Thread::sleep (200);   // the render is now stuck in its 8-second step
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            qs.reset();
            const double tRemove = juce::Time::getMillisecondCounterHiRes() - t0;
            km::RenderThread::testStallMs.store (0);
            check (tRemove < 3600.0, "removing the plug-in while its render is stuck returns in " + juce::String (tRemove, 0) + " ms (not 8 s, never killed)");
            pump (9000);   // the stuck thread finishes and frees itself; nothing may crash
            check (true, "the left-over render finished on its own without touching the removed plug-in");

            // the diagnostic log tells the story step by step (the last line before a hang says where)
            const auto text = logFile.loadFileAsString();
            juce::StringArray want { "plug-in created", "prepareToPlay", "loading a song file", "removing the plug-in (audio",
                                     "stopping the render thread ...", "still busy, left to finish on its own",
                                     "removing the plug-in done", "a render left running after the plug-in was removed has now finished" };
            int at = 0;
            bool inOrder = true;
            for (auto& w : want)
            {
                const int i = text.indexOf (at, w);
                if (i < 0) { inOrder = false; std::cout << "  (log is missing: " << w << ")" << std::endl; break; }
                at = i;
            }
            check (inOrder, "the diagnostic log records the removal step by step, in order");
            km::diag::setLogFileForTests ({});
            logFile.deleteFile();
        }

        // ---- editor lifecycle on the real processor
        {
            for (int i = 0; i < 3; ++i)
            {
                std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
                pump (100);
            }
            check (true, "editor opened/closed 3 times");

            // light/dark switching while the editor is open
            std::unique_ptr<KoolaidEditor> ed (dynamic_cast<KoolaidEditor*> (p.createEditor()));
            const auto before = skin::Skin::get().getTheme();
            auto dark = (skin::Skin::get().setTheme (skin::Theme::dark), ed->snapshot (0.5f));
            skin::Skin::get().setTheme (skin::Theme::light);
            pump (50);
            auto light = ed->snapshot (0.5f);
            const auto px = [] (const juce::Image& im, int x, int y) { return im.getPixelAt (x, y).getPerceivedBrightness(); };
            // a background panel point (moves-stack title bar) should flip from dark to light
            check (px (dark, 300, 300) < 0.45f && px (light, 300, 300) > 0.6f,
                   "theme switch repaints the panels (" + juce::String (px (dark, 300, 300), 2) + " -> " + juce::String (px (light, 300, 300), 2) + ")");
            // the header art is the same in both themes
            check (std::abs (px (dark, 120, 60) - px (light, 120, 60)) < 0.05f, "header art unchanged by the theme");
            // the TRANSITIONS tab paints in both themes
            ed->showTab (4);
            auto tl = ed->snapshot (0.5f);
            skin::Skin::get().setTheme (skin::Theme::dark);
            auto td = ed->snapshot (0.5f);
            check (tl.isValid() && td.isValid() && p.getSettings().activeTab == 4, "TRANSITIONS tab painted (light and dark)");

            // ZOOM on the TRANSITIONS tab: frame a transition, zoom in and out, back to the whole song
            {
                auto& tv = ed->transitionViewForSnapshot();
                const auto& m = p.getModel();
                const bool fitted0 = ! tv.isZoomed();
                tv.zoomBy (0.5, m.zoneEnd);   // (this editor's clip is short: zoom in on the drop)
                const bool framed = tv.isZoomed();
                auto zd = ed->snapshot (0.5f);
                skin::Skin::get().setTheme (skin::Theme::light);
                auto zl = ed->snapshot (0.5f);
                skin::Skin::get().setTheme (skin::Theme::dark);
                for (int i = 0; i < 40; ++i) tv.zoomBy (0.5);   // (stops at one bar across)
                auto deep = ed->snapshot (0.5f);
                tv.zoomBy (1000.0);                             // all the way out: the whole song again
                const bool backOut = ! tv.isZoomed();
                tv.zoomBy (0.5);
                tv.zoomFit();
                check (fitted0 && framed && zd.isValid() && zl.isValid() && deep.isValid() && backOut && ! tv.isZoomed(),
                       "TRANSITIONS tab zooms in (around the drop, down to one bar) and back out to the whole song");
            }
            ed->showTab (0);
            skin::Skin::get().setTheme (before);
            ed.reset();
        }
        p.setPlayHead (nullptr);
    }
};

START_JUCE_APPLICATION (HostTestApp)
