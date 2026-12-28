#include "SongSavantLink.h"
#include "Presets.h"

namespace km::songsavant
{
    namespace
    {
        juce::File& documentsOverride()
        {
            static juce::File f;
            return f;
        }

        constexpr int dropsFormat = 1;
        constexpr const char* dropsKind = "km.drops";

        juce::String cloudId (const juce::String& songId)
        {
            // the cloud takes letters, numbers, - _ . (up to 64)
            juce::String out;
            for (auto c : songId)
                out << (juce::CharacterFunctions::isLetterOrDigit (c) || c == '-' || c == '_' || c == '.' ? juce::String::charToString (c) : juce::String ("_"));
            return out.substring (0, 64);
        }

        juce::var sectionsToVar (const std::vector<MapSection>& sections)
        {
            juce::Array<juce::var> list;
            for (auto& s : sections)
            {
                juce::DynamicObject::Ptr o = new juce::DynamicObject();
                o->setProperty ("name", s.name);
                o->setProperty ("startBar", s.startBar);
                o->setProperty ("bars", s.bars);
                o->setProperty ("energy", s.energy);
                o->setProperty ("drums", s.drums);
                list.add (juce::var (o.get()));
            }
            return list;
        }

        std::vector<MapSection> sectionsFromVar (const juce::var& v, int barsInSong)
        {
            std::vector<MapSection> out;
            if (auto* list = v.getArray())
                for (auto& x : *list)
                {
                    MapSection s;
                    s.name = x.getProperty ("name", {}).toString().trim();
                    s.startBar = (int) x.getProperty ("startBar", 0);
                    s.bars = (int) x.getProperty ("bars", 0);
                    s.energy = juce::jlimit (1, 5, (int) x.getProperty ("energy", 3));
                    s.drums = x.getProperty ("drums", "off").toString();
                    if (s.startBar < 1 || s.bars < 1 || (barsInSong > 0 && s.startBar > barsInSong)) continue;
                    out.push_back (s);
                }
            std::sort (out.begin(), out.end(), [] (const MapSection& a, const MapSection& b) { return a.startBar < b.startBar; });
            // one after the other, no overlaps
            std::vector<MapSection> clean;
            for (auto& s : out)
                if (clean.empty() || s.startBar > clean.back().startBar)
                    clean.push_back (s);
            return clean;
        }

        bool parseTimeSignature (const juce::String& ts, int& num, int& den)
        {
            const int n = ts.upToFirstOccurrenceOf ("/", false, false).getIntValue();
            const int d = ts.fromFirstOccurrenceOf ("/", false, false).getIntValue();
            if (n < 1 || n > 32 || (d != 2 && d != 4 && d != 8 && d != 16)) return false;
            num = n;
            den = d;
            return true;
        }

        // ---- section lines (where one section meets the next), for anchors
        struct Line { juce::String from, to; SectionLabel fromLabel = SectionLabel::Part, toLabel = SectionLabel::Part; double at = 0.0; };

        std::vector<Line> linesOf (const std::vector<Section>& sections)
        {
            std::vector<Line> lines;
            for (size_t i = 0; i < sections.size(); ++i)
            {
                Line l;
                if (i > 0)
                {
                    l.from = sectionDisplayName (sections[i - 1]);
                    l.fromLabel = sections[i - 1].label;
                }
                l.to = sectionDisplayName (sections[i]);
                l.toLabel = sections[i].label;
                l.at = i == 0 ? 0.0 : sections[i].start;
                lines.push_back (l);
            }
            return lines;
        }
    }

    //==========================================================================
    juce::File folder()
    {
        const auto docs = documentsOverride() != juce::File() ? documentsOverride()
                                                               : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        return docs.getChildFile ("Song Savant").getChildFile ("For Koolaid Man");
    }

    void setDocumentsForTests (const juce::File& f)    { documentsOverride() = f; }

    bool isInstalled()                                  { return ga::isInstalled (ga::apps::songSavant); }

    std::optional<Song> readMap (const juce::var& json, juce::String& error)
    {
        if (! json.isObject())
        {
            error = "Song Savant's map of this song can't be read.";
            return std::nullopt;
        }
        if ((int) json.getProperty ("format", 0) > 1)
        {
            error = "This song was written by a newer Song Savant: update Koolaid Man.";
            return std::nullopt;
        }
        Song s;
        s.songId = json.getProperty ("songId", {}).toString().trim();
        s.name = json.getProperty ("name", {}).toString().trim();
        s.key = json.getProperty ("key", {}).toString();
        s.bpm = (double) json.getProperty ("bpm", 0.0);
        s.bars = (int) json.getProperty ("bars", 0);
        if (! parseTimeSignature (json.getProperty ("timeSignature", "4/4").toString(), s.tsNum, s.tsDen))
        {
            error = "Song Savant's map has a time signature Koolaid Man doesn't know.";
            return std::nullopt;
        }
        if (s.songId.isEmpty() || ! std::isfinite (s.bpm) || s.bpm < 20.0 || s.bpm > 400.0 || s.bars < 1 || s.bars > 10000)
        {
            error = "Song Savant's map of this song is missing its tempo or length.";
            return std::nullopt;
        }
        if (s.name.isEmpty()) s.name = s.songId;
        s.sections = sectionsFromVar (json.getProperty ("sections", {}), s.bars);
        if (s.sections.empty())
        {
            MapSection whole;
            whole.name = "Song";
            whole.bars = s.bars;
            s.sections.push_back (whole);
        }
        const double bpb = s.beatsPerBar();
        if (auto* hits = json.getProperty ("hits", {}).getArray())
            for (auto& h : *hits)
            {
                const int bar = (int) h.getProperty ("bar", 0);
                const double beat = (double) h.getProperty ("beat", 0.0);
                if (bar < 1 || bar > s.bars + 1 || ! std::isfinite (beat) || beat < 1.0 || beat >= bpb + 1.0) continue;
                const double at = (bar - 1) * bpb + (beat - 1.0);
                const auto drum = h.getProperty ("drum", {}).toString();
                if (drum == "kick") s.hits.kick.push_back (at);
                else if (drum == "snare") s.hits.snare.push_back (at);
                else if (drum == "hat") s.hits.hat.push_back (at);
                else if (drum == "808") s.hits.bass808.push_back (at);
            }
        for (auto* l : { &s.hits.kick, &s.hits.snare, &s.hits.hat, &s.hits.bass808 })
        {
            std::sort (l->begin(), l->end());
            l->erase (std::unique (l->begin(), l->end()), l->end());
        }
        return s;
    }

    std::optional<Song> readSong (const juce::File& dir, juce::String& error)
    {
        const auto map = dir.getChildFile ("map.json");
        if (! map.existsAsFile())
        {
            error = "Song Savant hasn't written this song for Koolaid Man (save it in Song Savant).";
            return std::nullopt;
        }
        auto s = readMap (juce::JSON::parse (map), error);
        if (! s.has_value()) return std::nullopt;
        s->dir = dir;
        s->saved = map.getLastModificationTime();
        if (! s->songFile().existsAsFile())
        {
            error = "Song Savant's recording of \"" + s->name + "\" (song.wav) isn't there: save the song in Song Savant again.";
            return std::nullopt;
        }
        return s;
    }

    std::vector<Song> listSongs()
    {
        std::vector<Song> out;
        for (auto& d : folder().findChildFiles (juce::File::findDirectories, false))
        {
            juce::String err;
            if (auto s = readSong (d, err)) out.push_back (std::move (*s));
        }
        std::sort (out.begin(), out.end(), [] (const Song& a, const Song& b) { return a.saved > b.saved; });
        return out;
    }

    std::optional<Song> findSong (const juce::String& songId)
    {
        if (songId.isEmpty()) return std::nullopt;
        juce::String err;
        // its folder is named after the id; the map says for sure
        if (auto s = readSong (folder().getChildFile (juce::File::createLegalFileName (songId)), err); s.has_value() && s->songId == songId)
            return s;
        for (auto& s : listSongs())
            if (s.songId == songId) return s;
        return std::nullopt;
    }

    //==========================================================================
    SectionLabel labelFor (const juce::String& sectionName)
    {
        const auto n = sectionName.toLowerCase().removeCharacters ("0123456789").trim();
        auto has = [&n] (const char* w) { return n.contains (w); };
        if (has ("pre") && has ("chorus")) return SectionLabel::PreChorus;
        if (has ("chorus") || has ("refrain")) return SectionLabel::Chorus;
        if (has ("hook")) return SectionLabel::Hook;
        if (has ("drop")) return SectionLabel::Drop;
        if (has ("verse")) return SectionLabel::Verse;
        if (has ("intro")) return SectionLabel::Intro;
        if (has ("outro") || has ("ending") || n == "end") return SectionLabel::Outro;
        if (has ("bridge")) return SectionLabel::Bridge;
        if (has ("build") || has ("riser")) return SectionLabel::Build;
        if (has ("break")) return SectionLabel::Break;
        if (has ("interlude")) return SectionLabel::Interlude;
        if (has ("solo")) return SectionLabel::Solo;
        return SectionLabel::Part;
    }

    std::vector<Section> sectionsOf (const Song& song)
    {
        const double bpb = song.beatsPerBar();
        std::vector<Section> out;
        for (auto& m : song.sections)
        {
            Section s;
            s.start = (m.startBar - 1) * bpb;
            s.end = s.start + m.bars * bpb;
            s.label = labelFor (m.name);
            s.name = m.name.toUpperCase();
            s.energyDb = -30.0f + 4.0f * (float) m.energy;   // (one step of energy: a clear change)
            const int d = juce::StringArray { "off", "light", "groove", "build", "full" }.indexOf (m.drums);
            s.density = 4.0f * (float) juce::jmax (0, d);
            out.push_back (s);
        }
        for (size_t i = 0; i + 1 < out.size(); ++i) out[i].end = out[i + 1].start;
        if (! out.empty())
        {
            out.front().start = 0.0;
            out.back().end = juce::jmax (out.back().end, song.lengthBeats());
        }
        return out;
    }

    TransitionKind kindFor (const MapSection& from, const MapSection& to)
    {
        const bool peakFrom = isPeakSection (labelFor (from.name)), peakTo = isPeakSection (labelFor (to.name));
        if (peakTo && ! peakFrom) return TransitionKind::Up;
        if (peakFrom && ! peakTo) return TransitionKind::Down;
        if (to.energy > from.energy) return TransitionKind::Up;
        if (to.energy < from.energy) return TransitionKind::Down;
        return TransitionKind::Switch;
    }

    KnownHitsPtr hitsOf (const Song& song)
    {
        if (song.hits.empty()) return nullptr;
        return std::make_shared<const KnownHits> (song.hits);
    }

    std::vector<Transition> transitionsFor (const Song& song)
    {
        const double bpb = song.beatsPerBar();
        const auto secs = sectionsOf (song);
        const double songBeats = song.lengthBeats();
        std::vector<Transition> out;
        double lo = 0.0;
        for (size_t i = 1; i < secs.size(); ++i)
        {
            const double seam = secs[i].start;
            const double next = i + 1 < secs.size() ? secs[i + 1].start : songBeats;
            if (seam - lo < 1.0 || seam >= songBeats) continue;
            const auto kind = kindFor (song.sections[i - 1], song.sections[i]);
            Transition t;
            t.id = (int) out.size() + 1;
            t.kind = kind;
            t.zoneEnd = seam;
            t.zoneStart = juce::jmax (lo, seam - defaultOutBeats (kind, bpb));
            // the IN part leaves at least half the next section for the next transition's OUT part
            const double room = i + 1 < secs.size() ? (next - seam) * 0.5 : next - seam;
            t.inBeats = juce::jmax (0.0, juce::jmin (defaultInBeats (kind, bpb), std::floor (room / bpb) * bpb));
            t.moves = defaultTransitionMoves (kind);
            t.presetName = kind == TransitionKind::Up ? "Big Drop Energy" : (kind == TransitionKind::Down ? "Break Out" : "Quick Switch");
            t.presetDirty = true;
            out.push_back (t);
            lo = seam + t.inBeats;
        }
        return out;
    }

    //==========================================================================
    Anchor anchorFor (double seam, const std::vector<Section>& sections, double bpb)
    {
        Anchor a;
        a.bar = seam / juce::jmax (1.0e-6, bpb) + 1.0;
        const auto lines = linesOf (sections);
        if (lines.empty())
        {
            a.offsetBeats = seam;
            return a;
        }
        size_t best = 0;
        for (size_t i = 1; i < lines.size(); ++i)
            if (std::abs (lines[i].at - seam) < std::abs (lines[best].at - seam)) best = i;
        a.from = lines[best].from;
        a.to = lines[best].to;
        a.offsetBeats = seam - lines[best].at;
        if (std::abs (a.offsetBeats) < 1.0e-6) a.offsetBeats = 0.0;
        a.occurrence = 0;
        for (size_t i = 0; i <= best; ++i)
            if (lines[i].from.equalsIgnoreCase (a.from) && lines[i].to.equalsIgnoreCase (a.to)) ++a.occurrence;
        return a;
    }

    std::optional<double> place (const Anchor& a, const std::vector<Section>& sections, double bpb, double songBeats, bool* byBar)
    {
        if (byBar != nullptr) *byBar = false;
        auto inSong = [songBeats] (double b) { return std::isfinite (b) && b > 0.0 && b < songBeats; };
        const auto lines = linesOf (sections);
        // the same two sections (by name), the same time they meet
        auto find = [&] (auto&& same) -> std::optional<double>
        {
            int seen = 0;
            for (auto& l : lines)
                if (same (l) && ++seen == a.occurrence)
                    if (const double at = l.at + a.offsetBeats; inSong (at)) return at;
            return std::nullopt;
        };
        if (a.to.isNotEmpty())
        {
            if (auto at = find ([&] (const Line& l) { return l.from.equalsIgnoreCase (a.from) && l.to.equalsIgnoreCase (a.to); }))
                return at;
            // renamed ("VERSE 2" for "VERSE"): the same kinds of section
            const auto fromLabel = labelFor (a.from), toLabel = labelFor (a.to);
            if (fromLabel != SectionLabel::Part || toLabel != SectionLabel::Part)
                if (auto at = find ([&] (const Line& l) { return labelFor (l.from) == fromLabel && labelFor (l.to) == toLabel && (a.from.isEmpty() == l.from.isEmpty()); }))
                    return at;
        }
        const double at = (a.bar - 1.0) * bpb;
        if (! inSong (at)) return std::nullopt;
        if (byBar != nullptr) *byBar = true;
        return at;
    }

    //==========================================================================
    juce::String toText (const Drops& d)
    {
        juce::DynamicObject::Ptr o = new juce::DynamicObject();
        o->setProperty ("format", dropsFormat);
        o->setProperty ("app", "Koolaid Man");
        o->setProperty ("songId", d.songId);
        o->setProperty ("name", d.name);
        o->setProperty ("bpm", d.bpm);
        o->setProperty ("timeSignature", juce::String (d.tsNum) + "/" + juce::String (d.tsDen));
        o->setProperty ("bars", d.bars);
        o->setProperty ("lengthBeats", d.lengthBeats);
        o->setProperty ("sections", sectionsToVar (d.sections));
        o->setProperty ("edited", d.edited);
        o->setProperty ("computer", d.computer);
        o->setProperty ("saved", d.savedMs);
        juce::Array<juce::var> list;
        for (auto& p : d.transitions)
        {
            auto t = p.transition;
            // your own samples: by their drive, not its letter
            for (auto& m : t.moves)
                if (m.hasSample() && m.samplePath.isNotEmpty() && ! ga::isPortable (m.samplePath))
                    m.samplePath = ga::toPortable (juce::File (m.samplePath));
            juce::DynamicObject::Ptr e = new juce::DynamicObject();
            e->setProperty ("from", p.anchor.from);
            e->setProperty ("to", p.anchor.to);
            e->setProperty ("occurrence", p.anchor.occurrence);
            e->setProperty ("offsetBeats", p.anchor.offsetBeats);
            e->setProperty ("bar", p.anchor.bar);
            e->setProperty ("transition", t.toTree().toXmlString (juce::XmlElement::TextFormat().singleLine()));
            list.add (juce::var (e.get()));
        }
        o->setProperty ("transitions", list);
        return juce::JSON::toString (juce::var (o.get()), true);
    }

    std::optional<Drops> fromText (const juce::String& text)
    {
        const auto v = juce::JSON::parse (text);
        if (! v.isObject() || (int) v.getProperty ("format", 0) < 1 || (int) v.getProperty ("format", 0) > dropsFormat)
            return std::nullopt;
        Drops d;
        d.songId = v.getProperty ("songId", {}).toString();
        d.name = v.getProperty ("name", {}).toString();
        d.bpm = (double) v.getProperty ("bpm", 0.0);
        parseTimeSignature (v.getProperty ("timeSignature", "4/4").toString(), d.tsNum, d.tsDen);
        d.bars = (int) v.getProperty ("bars", 0);
        d.lengthBeats = (double) v.getProperty ("lengthBeats", 0.0);
        d.sections = sectionsFromVar (v.getProperty ("sections", {}), d.bars);
        d.edited = (int) v.getProperty ("edited", 0);
        d.computer = v.getProperty ("computer", {}).toString();
        d.savedMs = (juce::int64) v.getProperty ("saved", 0);
        if (d.songId.isEmpty() || ! std::isfinite (d.bpm)) return std::nullopt;
        if (auto* list = v.getProperty ("transitions", {}).getArray())
            for (auto& e : *list)
            {
                auto xml = juce::parseXML (e.getProperty ("transition", {}).toString());
                if (xml == nullptr) continue;
                const auto tree = juce::ValueTree::fromXml (*xml);
                if (! tree.hasType ("TRANSITION")) continue;
                Drops::Placed p;
                p.transition = Transition::fromTree (tree);
                p.anchor.from = e.getProperty ("from", {}).toString();
                p.anchor.to = e.getProperty ("to", {}).toString();
                p.anchor.occurrence = juce::jmax (1, (int) e.getProperty ("occurrence", 1));
                p.anchor.offsetBeats = (double) e.getProperty ("offsetBeats", 0.0);
                p.anchor.bar = (double) e.getProperty ("bar", p.transition.zoneEnd / 4.0 + 1.0);
                if (! std::isfinite (p.anchor.offsetBeats)) p.anchor.offsetBeats = 0.0;
                if (! std::isfinite (p.anchor.bar)) p.anchor.bar = 1.0;
                d.transitions.push_back (std::move (p));
            }
        d.edited = juce::jlimit (0, juce::jmax (0, (int) d.transitions.size() - 1), d.edited);
        return d;
    }

    int findSamples (Drops& d, juce::StringArray* notConnected)
    {
        int dropped = 0;
        for (auto& p : d.transitions)
            for (auto& m : p.transition.moves)
            {
                if (! m.hasSample()) continue;
                const auto found = m.samplePath.isNotEmpty() ? ga::fromPortable (m.samplePath) : ga::Found {};
                if (found.file.existsAsFile())
                {
                    m.samplePath = found.file.getFullPathName();
                    continue;
                }
                if (notConnected != nullptr)
                    notConnected->addIfNotAlreadyThere (found.volumeLabel.isNotEmpty() ? found.volumeLabel : m.sampleName);
                m.sampleId = {};
                m.sampleName = {};
                m.samplePath = {};
                ++dropped;
            }
        return dropped;
    }

    //==========================================================================
    DropsStore::DropsStore() = default;

    DropsStore::~DropsStore()
    {
        cloud.stopBackground();
    }

    void DropsStore::startIfOn()
    {
        if (! cloudIsOn()) return;
        if (! started)
        {
            started = true;
            cloud.describeThisComputer();
            cloud.startBackground();
        }
        cloud.syncSoon();
    }

    void DropsStore::put (const Drops& drops)
    {
        if (drops.songId.isEmpty()) return;
        auto d = drops;
        const auto id = cloudId (d.songId);
        if (auto had = cloud.item (dropsKind, id); had.has_value() && ! had->deleted)
            if (auto old = fromText (had->data))
            {
                // the same plan as last time: nothing to keep or send
                d.computer = old->computer;
                d.savedMs = old->savedMs;
                if (toText (d) == toText (*old)) { startIfOn(); return; }
            }
        d.computer = ga::loadSettings().deviceName;
        d.savedMs = juce::Time::currentTimeMillis();
        cloud.save (dropsKind, id, d.name, toText (d));
        startIfOn();
    }

    std::vector<DropsStore::Entry> DropsStore::list() const
    {
        std::vector<Entry> out;
        for (auto& item : cloud.items (dropsKind))
        {
            if (item.deleted) continue;
            auto d = fromText (item.data);
            if (! d.has_value() || d->transitions.empty()) continue;
            Entry e;
            e.songId = d->songId;
            e.name = d->name.isNotEmpty() ? d->name : item.name;
            e.computer = d->computer;
            e.modified = juce::jmax (item.modified, d->savedMs);
            e.transitions = (int) d->transitions.size();
            out.push_back (e);
        }
        std::sort (out.begin(), out.end(), [] (const Entry& a, const Entry& b) { return a.modified > b.modified; });
        return out;
    }

    std::optional<Drops> DropsStore::get (const juce::String& songId) const
    {
        if (auto item = cloud.item (dropsKind, cloudId (songId)); item.has_value() && ! item->deleted)
            return fromText (item->data);
        return std::nullopt;
    }

    void DropsStore::refresh()
    {
        startIfOn();
    }

    DropsStore::Count DropsStore::count() const
    {
        Count c;
        for (auto& item : cloud.items (dropsKind))
        {
            if (item.deleted) continue;
            if (auto d = fromText (item.data); d.has_value() && ! d->transitions.empty())
            {
                ++c.songs;
                c.transitions += (int) d->transitions.size();
            }
        }
        return c;
    }

    namespace
    {
        juce::String plainError (const ga::Connection::Reply& r)
        {
            if (r.ok) return {};
            if (r.offline()) return "Couldn't reach the cloud. Check the internet connection and try again.";
            if (r.error == "unknown-code" || r.error == "bad-code")
                return "That code isn't right. Check it on your home computer (CLOUD > SHOW MY CODE in any of your apps).";
            return "The cloud said: " + r.error;
        }
    }

    juce::String DropsStore::turnOn (ga::Role role, juce::String& codeOut)
    {
        return plainError (ga::startCloud (role, codeOut));
    }

    juce::String DropsStore::join (const juce::String& typedCode, ga::Role role)
    {
        return plainError (ga::joinCloud (typedCode, role));
    }

    void DropsStore::turnOff()
    {
        ga::leaveCloud();               // (first: a sync on its way stops at its next step)
        cloud.stopBackground();
        started = false;
    }

    void DropsStore::setRole (ga::Role role)
    {
        auto s = ga::loadSettings();
        if (s.role == role) return;
        s.role = role;
        ga::saveSettings (s);
        cloud.describeThisComputer();
        startIfOn();
    }

    void DropsStore::keep (const ga::Item& mine, bool keepMine)
    {
        cloud.resolve (mine.kind, mine.id, keepMine ? ga::Sync::Keep::mine : ga::Sync::Keep::theirs);
        startIfOn();
    }
}
