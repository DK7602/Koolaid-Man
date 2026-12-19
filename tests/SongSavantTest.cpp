// Koolaid Man's tests for its part of the Grabber Audio Cloud (Song Savant's songs, drop plans, the drive rule).
// Everything happens on a made-up computer in a temporary folder: never the real Documents or shared folder.

#include <iostream>
#include <juce_audio_formats/juce_audio_formats.h>
#include "SongSavantLink.h"
#include "DrumDetector.h"

using namespace km;

namespace
{
    int failures = 0, checks = 0;

    void check (bool ok, const juce::String& what)
    {
        ++checks;
        if (! ok)
        {
            std::cout << "FAIL: Song Savant: " << what << "\n";
            ++failures;
        }
    }

    juce::var section (const char* name, int startBar, int bars, int energy, const char* drums)
    {
        juce::DynamicObject::Ptr o = new juce::DynamicObject();
        o->setProperty ("name", name);
        o->setProperty ("startBar", startBar);
        o->setProperty ("bars", bars);
        o->setProperty ("energy", energy);
        o->setProperty ("drums", drums);
        return juce::var (o.get());
    }

    // A song the way Song Savant writes map.json: sections (name, bars, energy) one after the other
    juce::var makeMap (const juce::String& songId, const juce::String& name, double bpm,
                       const std::vector<std::tuple<const char*, int, int>>& parts)
    {
        juce::DynamicObject::Ptr o = new juce::DynamicObject();
        o->setProperty ("format", 1);
        o->setProperty ("app", "Song Savant");
        o->setProperty ("songId", songId);
        o->setProperty ("name", name);
        o->setProperty ("bpm", bpm);
        o->setProperty ("key", "A Minor");
        o->setProperty ("timeSignature", "4/4");
        juce::Array<juce::var> sections, hits;
        int bar = 1;
        for (auto& [n, bars, energy] : parts)
        {
            sections.add (section (n, bar, bars, energy, energy >= 4 ? "full" : "groove"));
            for (int b = bar; b < bar + bars; ++b)
                for (auto [beat, drum] : { std::pair<double, const char*> { 1.0, "kick" }, { 3.0, "kick" }, { 2.0, "snare" }, { 4.0, "snare" },
                                          { 1.0, "hat" }, { 1.5, "hat" }, { 2.0, "hat" }, { 2.5, "hat" }, { 3.0, "hat" }, { 3.5, "hat" },
                                          { 4.0, "hat" }, { 4.5, "hat" } })
                {
                    juce::DynamicObject::Ptr h = new juce::DynamicObject();
                    h->setProperty ("bar", b);
                    h->setProperty ("beat", beat);
                    h->setProperty ("drum", drum);
                    h->setProperty ("velocity", 100);
                    hits.add (juce::var (h.get()));
                }
            bar += bars;
        }
        juce::DynamicObject::Ptr h808 = new juce::DynamicObject();   // an 808 on a kick (counted once) and one on its own
        h808->setProperty ("bar", 5); h808->setProperty ("beat", 1.0); h808->setProperty ("drum", "808"); h808->setProperty ("velocity", 110);
        hits.add (juce::var (h808.get()));
        juce::DynamicObject::Ptr h808b = new juce::DynamicObject();
        h808b->setProperty ("bar", 5); h808b->setProperty ("beat", 2.75); h808b->setProperty ("drum", "808"); h808b->setProperty ("velocity", 110);
        hits.add (juce::var (h808b.get()));
        o->setProperty ("bars", bar - 1);
        o->setProperty ("sections", sections);
        o->setProperty ("hits", hits);
        return juce::var (o.get());
    }

    void writeWav (const juce::File& f, double seconds, double sr = 44100.0)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * sr));
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float v = 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 110.0 * i / sr) * ((i % 22050) < 2000 ? 1.0f : 0.2f);
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }
        f.deleteFile();
        juce::WavAudioFormat wav;
        auto os = f.createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), sr, 2, 24, {}, 0));
        if (w != nullptr) { os.release(); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
    }
}

// Writes a song into the made-up For Koolaid Man folder (map.json, song.wav, drums.wav); its folder
juce::File writeSongSavantSong (const juce::var& map, double seconds)
{
    const auto dir = songsavant::folder().getChildFile (juce::File::createLegalFileName (map.getProperty ("songId", {}).toString()));
    dir.createDirectory();
    dir.getChildFile ("map.json").replaceWithText (juce::JSON::toString (map));
    writeWav (dir.getChildFile ("song.wav"), seconds);
    writeWav (dir.getChildFile ("drums.wav"), seconds);
    return dir;
}

juce::var songSavantMap (const juce::String& songId, const juce::String& name, double bpm, bool withAddedVerse)
{
    if (withAddedVerse)
        return makeMap (songId, name, bpm, { { "Intro", 4, 2 }, { "Verse", 8, 3 }, { "Chorus", 8, 5 }, { "Verse", 8, 3 }, { "Verse", 8, 3 },
                                             { "Chorus", 8, 5 }, { "Outro", 4, 2 } });
    return makeMap (songId, name, bpm, { { "Intro", 4, 2 }, { "Verse", 8, 3 }, { "Chorus", 8, 5 }, { "Verse", 8, 3 }, { "Chorus", 8, 5 },
                                         { "Outro", 4, 2 } });
}

// The made-up computer: its Documents, shared folder, home folder and drives
juce::File setUpMadeUpComputer()
{
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("koolaid-songsavant-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
    root.createDirectory();
    const auto shared = root.getChildFile ("Shared");
   #if JUCE_WINDOWS
    _putenv_s ("GRABBER_AUDIO_TEST_FOLDER", shared.getFullPathName().toRawUTF8());
   #else
    setenv ("GRABBER_AUDIO_TEST_FOLDER", shared.getFullPathName().toRawUTF8(), 1);
   #endif
    ga::setSharedFolderForTests (shared);
    songsavant::setDocumentsForTests (root.getChildFile ("Documents"));
    ga::setHomeForTests (root.getChildFile ("Home"));
    ga::setVolumesForTests ([] { return std::vector<ga::Volume>(); });
    return root;
}

int songSavantTests()
{
    failures = 0;
    const auto root = setUpMadeUpComputer();

    // ---- "only what you have": no Song Savant on this computer, then there is
    check (! songsavant::isInstalled(), "Song Savant counted as installed on a computer that doesn't have it");
    const auto ssApp = root.getChildFile ("Programs").getChildFile ("Song Savant.exe");
    ssApp.create();
    ga::markInstalled (ga::apps::songSavant, "1.24.0", ga::Format::standalone, ssApp);
    check (songsavant::isInstalled(), "Song Savant installed but not seen");
    check (songsavant::listSongs().empty(), "songs listed before Song Savant wrote any");

    // ---- map.json
    const auto dir = writeSongSavantSong (songSavantMap ("song-0001", "Back Roads", 92.0, false), 2.0);
    const auto songs = songsavant::listSongs();
    check (songs.size() == 1, "the song Song Savant wrote isn't listed");
    if (songs.size() != 1) return failures;
    const auto& song = songs.front();
    check (song.name == "Back Roads" && song.songId == "song-0001" && song.bpm == 92.0 && song.bars == 40 && song.tsNum == 4
           && song.key == "A Minor", "the map's name, id, tempo, bars or key");
    check (song.sections.size() == 6 && song.sections[2].name == "Chorus" && song.sections[2].startBar == 13 && song.sections[2].energy == 5,
           "the map's sections");
    check (song.hits.kick.size() == 80 && song.hits.snare.size() == 80 && song.hits.hat.size() == 320 && song.hits.bass808.size() == 2
           && song.hits.snare.front() == 1.0 && song.hits.bass808.back() == 17.75, "the map's hits (bar and beat into beats)");
    check (song.songFile().existsAsFile() && song.drumsFile().existsAsFile(), "the song's audio files");
    {
        juce::String err;
        auto bad = songSavantMap ("x", "No Tempo", 92.0, false);
        bad.getDynamicObject()->removeProperty ("bpm");
        check (! songsavant::readMap (bad, err).has_value() && err.isNotEmpty(), "a map without a tempo is taken");
        auto newer = songSavantMap ("x", "Newer", 92.0, false);
        newer.getDynamicObject()->setProperty ("format", 2);
        check (! songsavant::readMap (newer, err).has_value() && err.contains ("newer"), "a map from a newer Song Savant is taken");
        check (songsavant::findSong ("song-0001").has_value() && ! songsavant::findSong ("nope").has_value(), "finding a song by its id");
    }

    // ---- the sections and a transition at every section change, the right way
    const auto secs = songsavant::sectionsOf (song);
    check (secs.size() == 6 && secs[0].label == SectionLabel::Intro && secs[1].label == SectionLabel::Verse && secs[2].label == SectionLabel::Chorus
           && secs[5].label == SectionLabel::Outro && secs[2].start == 48.0 && secs[5].end >= 160.0 && secs[2].name == "CHORUS",
           "the section map from Song Savant's sections");
    check (songsavant::labelFor ("Pre-Chorus 2") == SectionLabel::PreChorus && songsavant::labelFor ("Hook") == SectionLabel::Hook
           && songsavant::labelFor ("Drop B") == SectionLabel::Drop && songsavant::labelFor ("Whatever") == SectionLabel::Part,
           "section names to kinds of section");
    const auto ts = songsavant::transitionsFor (song);
    const std::vector<TransitionKind> want { TransitionKind::Up, TransitionKind::Up, TransitionKind::Down, TransitionKind::Up, TransitionKind::Down };
    bool kindsRight = ts.size() == want.size(), fitted = true;
    for (size_t i = 0; i < ts.size() && kindsRight; ++i)
    {
        kindsRight = ts[i].kind == want[i] && ts[i].zoneEnd == secs[i + 1].start && ts[i].id == (int) i + 1 && ! ts[i].moves.empty();
        fitted = fitted && ts[i].zoneStart < ts[i].zoneEnd && (i == 0 || ts[i].zoneStart >= ts[i - 1].endBeats() - 1.0e-9)
                 && ts[i].endBeats() <= song.lengthBeats() + 1.0e-9;
    }
    check (kindsRight, "a transition at every section change (into the chorus: UP, out of it: DOWN)");
    check (fitted, "the offered transitions overlap or leave the song");
    {
        songsavant::MapSection v { "Verse", 1, 8, 3, "groove" }, v2 { "Verse", 9, 8, 3, "groove" }, c { "Chorus", 1, 8, 5, "full" },
                               h { "Hook", 9, 8, 5, "full" }, b { "Bridge", 1, 8, 2, "light" };
        check (songsavant::kindFor (v, v2) == TransitionKind::Switch && songsavant::kindFor (c, h) == TransitionKind::Switch
               && songsavant::kindFor (v, h) == TransitionKind::Up && songsavant::kindFor (h, b) == TransitionKind::Down
               && songsavant::kindFor (b, v) == TransitionKind::Up, "the kinds (same energy: SWITCH)");
    }

    // ---- the drum moves use the map's hits, not detection
    {
        DropModel m;
        m.bpm = 92.0;
        const double sr = 48000.0;
        auto hits = songsavant::hitsOf (song);
        DrumAnalysis a;
        a.snare.onsets = { 1, 2, 3 };
        a.snare.oneShot.setSize (1, 10);
        useKnownHits (a, *hits, m, sr);
        const auto spb = sr * 60.0 / 92.0;
        check (a.snare.found && a.snare.onsets.size() == 80 && a.snare.onsets.front() == (juce::int64) std::llround (spb)
               && a.snare.oneShot.getNumSamples() == 10 && a.snare.confidence == 1.0f, "the snare moves on the map's snares");
        check (a.bass.onsets.size() == 81 && a.hats.onsets.size() == 320, "the kicks and 808s together (one on a kick counted once)");
        const auto back = KnownHits::fromText (hits->toText());
        check (back != nullptr && *back == *hits, "the hits saved with the project");
    }

    // ---- anchors: an added verse at home doesn't throw the transitions off
    {
        const double bpb = 4.0;
        const auto second = songsavant::anchorFor (112.0, secs, bpb);   // verse > chorus, the second time
        check (second.from == "VERSE" && second.to == "CHORUS" && second.occurrence == 2 && second.offsetBeats == 0.0 && second.bar == 29.0,
               "the anchor of the second verse > chorus");
        const auto outro = songsavant::anchorFor (144.0, secs, bpb);
        const auto off = songsavant::anchorFor (50.0, secs, bpb);       // two beats after the first chorus starts
        juce::String err;
        const auto home = songsavant::readMap (songSavantMap ("song-0001", "Back Roads", 92.0, true), err);
        check (home.has_value(), "the map with an added verse");
        if (home.has_value())
        {
            const auto homeSecs = songsavant::sectionsOf (*home);
            bool byBar = true;
            const auto at = songsavant::place (second, homeSecs, bpb, home->lengthBeats(), &byBar);
            check (at.has_value() && *at == 144.0 && ! byBar, "the second chorus's transition moves with the added verse");
            const auto atOutro = songsavant::place (outro, homeSecs, bpb, home->lengthBeats(), &byBar);
            check (atOutro.has_value() && *atOutro == 176.0, "the outro's transition moves with the added verse");
            const auto atOff = songsavant::place (off, homeSecs, bpb, home->lengthBeats(), &byBar);
            check (atOff.has_value() && *atOff == 50.0, "a transition off the line keeps its place from it");
            // a section change that isn't in the song any more: its bar
            songsavant::Anchor gone { "BRIDGE", "CHORUS", 1, 0.0, 21.0 };
            const auto atGone = songsavant::place (gone, homeSecs, bpb, home->lengthBeats(), &byBar);
            check (atGone.has_value() && *atGone == 80.0 && byBar, "a change that's gone falls back to its bar");
            songsavant::Anchor past { "BRIDGE", "CHORUS", 1, 0.0, 500.0 };
            check (! songsavant::place (past, homeSecs, bpb, home->lengthBeats()).has_value(), "a bar past the end is placed");
            // renamed at home ("Verse 2"): the same kinds of section
            auto renamed = songSavantMap ("song-0001", "Back Roads", 92.0, false);
            renamed.getProperty ("sections", {}).getArray()->getReference (3).getDynamicObject()->setProperty ("name", "Verse 2");
            renamed.getProperty ("sections", {}).getArray()->getReference (4).getDynamicObject()->setProperty ("name", "Chorus 2");
            const auto ren = songsavant::readMap (renamed, err);
            const auto atRen = songsavant::place (second, songsavant::sectionsOf (*ren), bpb, ren->lengthBeats(), &byBar);
            check (atRen.has_value() && *atRen == 112.0 && ! byBar, "a section renamed at home still finds its transition");
        }
    }

    // ---- the drop plan (km.drops): saved and read back; your own samples by their drive, not its letter
    {
        const auto home = root.getChildFile ("Home"), volE = root.getChildFile ("E"), volD = root.getChildFile ("D");
        const auto inDocs = home.getChildFile ("Documents").getChildFile ("Samples").getChildFile ("My Boom.wav");
        inDocs.getParentDirectory().createDirectory();
        writeWav (inDocs, 0.5);
        const auto onDrive = volE.getChildFile ("Samples").getChildFile ("My Impact.wav");
        onDrive.getParentDirectory().createDirectory();
        writeWav (onDrive, 0.5);
        juce::File driveRoot = volE;
        ga::setVolumesForTests ([&driveRoot]
        {
            ga::Volume v;
            v.id = "1A2B-3C4D";
            v.label = "SanDisk Extreme";
            v.root = driveRoot;
            v.removable = true;
            return driveRoot == juce::File() ? std::vector<ga::Volume>() : std::vector<ga::Volume> { v };
        });

        songsavant::Drops d;
        d.songId = song.songId;
        d.name = song.name;
        d.bpm = song.bpm;
        d.bars = song.bars;
        d.lengthBeats = song.lengthBeats();
        d.sections = song.sections;
        for (auto& t : ts) d.transitions.push_back ({ songsavant::anchorFor (t.zoneEnd, secs, 4.0), t });
        d.edited = 2;
        auto& moves = d.transitions[1].transition.moves;
        Move impact = defaultMove (MoveType::Impact);
        impact.sampleId = "id-impact"; impact.sampleName = "My Impact"; impact.samplePath = onDrive.getFullPathName();
        impact.keepSong = true;
        impact.customRegion = true; impact.regionStart = 0.0; impact.regionEnd = 2.0;
        Move boom = defaultMove (MoveType::Boom);
        boom.sampleId = "id-boom"; boom.sampleName = "My Boom"; boom.samplePath = inDocs.getFullPathName();
        moves.push_back (impact);
        moves.push_back (boom);

        const auto text = songsavant::toText (d);
        check (text.contains ("vol|1A2B-3C4D|SanDisk Extreme|Samples/My Impact.wav") && text.contains ("home|Documents/Samples/My Boom.wav")
               && ! text.contains (volE.getFullPathName()), "own samples kept by their drive (not the letter)");
        auto back = songsavant::fromText (text);
        bool same = back.has_value() && back->transitions.size() == d.transitions.size() && back->edited == 2 && back->songId == d.songId
                    && back->bpm == 92.0 && back->sections.size() == 6;
        for (size_t i = 0; same && i < d.transitions.size(); ++i)
        {
            const auto& x = back->transitions[i];
            const auto& y = d.transitions[i];
            same = x.anchor.from == y.anchor.from && x.anchor.to == y.anchor.to && x.anchor.occurrence == y.anchor.occurrence
                && x.anchor.bar == y.anchor.bar && x.transition.kind == y.transition.kind && x.transition.zoneStart == y.transition.zoneStart
                && x.transition.inBeats == y.transition.inBeats && x.transition.moves.size() == y.transition.moves.size()
                && x.transition.presetName == y.transition.presetName;
        }
        check (same, "the drop plan read back (anchors, kinds, lengths, moves)");
        if (back.has_value())
        {
            const auto& m = back->transitions[1].transition.moves;
            check (m.size() >= 2 && m[m.size() - 2].keepSong && m[m.size() - 2].customRegion && m[m.size() - 2].regionEnd == 2.0,
                   "a move's settings and timeline lane read back");
            // the drive has another letter on the other computer
            driveRoot = volD;
            onDrive.getParentDirectory().copyDirectoryTo (volD.getChildFile ("Samples"));
            auto onLaptop = *back;
            juce::StringArray missing;
            check (songsavant::findSamples (onLaptop, &missing) == 0
                   && onLaptop.transitions[1].transition.moves[m.size() - 2].samplePath == volD.getChildFile ("Samples").getChildFile ("My Impact.wav").getFullPathName()
                   && onLaptop.transitions[1].transition.moves.back().samplePath == inDocs.getFullPathName(),
                   "own samples found on a drive with another letter");
            // the drive isn't plugged in: the built-in sound
            driveRoot = juce::File();
            auto unplugged = *back;
            missing.clear();
            check (songsavant::findSamples (unplugged, &missing) == 1 && missing.contains ("SanDisk Extreme")
                   && ! unplugged.transitions[1].transition.moves[m.size() - 2].hasSample()
                   && unplugged.transitions[1].transition.moves.back().hasSample(), "a sample whose drive isn't plugged in plays the built-in sound");
        }
        check (! songsavant::fromText ("{\"format\": 9}").has_value() && ! songsavant::fromText ("nonsense").has_value(), "a plan that can't be read is taken");

        // ---- kept on this computer; nothing sent while the cloud is off
        {
            songsavant::DropsStore store;
            check (! songsavant::DropsStore::cloudIsOn() && ! store.any(), "the cloud is on, or plans are there, on a new computer");
            store.put (d);
            const auto list = store.list();
            check (list.size() == 1 && list.front().songId == d.songId && list.front().name == "Back Roads" && list.front().transitions == 5,
                   "the plan isn't kept on this computer");
            const auto firstSaved = list.empty() ? 0 : list.front().modified;
            juce::Thread::sleep (5);
            store.put (d);   // the same plan again: nothing new to keep
            check (! store.list().empty() && store.list().front().modified == firstSaved, "an unchanged plan is saved again");
            auto got = store.get (d.songId);
            check (got.has_value() && got->transitions.size() == 5 && got->savedMs > 0, "the plan read back from this computer");
            check (! store.sync().syncNow() && store.sync().waiting() == 1, "something was sent with the cloud off");
            check (store.sync().folder().isAChildOf (root), "the plan was kept outside the made-up computer");
        }
        ga::setVolumesForTests ([] { return std::vector<ga::Volume>(); });
    }

    root.deleteRecursively();
    std::cout << "Song Savant: " << checks << " checks, " << (failures == 0 ? "all passed" : juce::String (failures) + " failed") << "\n";
    return failures;
}
