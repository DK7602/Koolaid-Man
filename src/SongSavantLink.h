#pragma once

// Koolaid Man and Song Savant (the Grabber Audio Cloud, step 4). No UI.
//
// Song Savant (when Koolaid Man is on the same computer) writes every saved song for Koolaid Man into
//   Documents/Song Savant/For Koolaid Man/<song id>/  song.wav, drums.wav (from bar 1, beat 1) and map.json
// SYNC TO SONG SAVANT loads one: the song, its drums, its tempo, its sections, a transition at every section change
// (into a chorus, hook or drop: UP; out of one: DOWN; otherwise by the energy), and the drum moves use the map's
// hits (no detection). The transitions you make for it are kept as a drop plan (kind "km.drops", one per song id):
// each one tied to its section change (from, to, which time), so an added verse at home doesn't throw it off. The
// plan is kept on this computer and, when the cloud is turned on (in any Grabber Audio app), sent to the cloud, so
// LOAD MY SONG SAVANT DROPS finds it on the other computer. No audio goes up.

#include "Model.h"
#include <grabber_cloud/grabber_cloud.h>
#include <optional>

namespace km::songsavant
{
    //========================================================================== Song Savant's songs
    /** Documents/Song Savant/For Koolaid Man */
    juce::File folder();
    /** (tests) the Documents folder to use instead of the real one (an empty file: the real one again) */
    void setDocumentsForTests (const juce::File&);
    /** Song Savant is installed on this computer ("only what you have") */
    bool isInstalled();

    struct MapSection
    {
        juce::String name;                    // "Chorus" (Song Savant's name for it)
        int startBar = 1, bars = 0;           // bars from 1
        int energy = 3;                       // 1 (nearly nothing) .. 5 (everything, full drums)
        juce::String drums;                   // "off", "light", "groove", "build", "full"
    };

    struct Song
    {
        juce::String songId, name, key;
        double bpm = 120.0;
        int tsNum = 4, tsDen = 4, bars = 0;
        std::vector<MapSection> sections;
        KnownHits hits;                       // beats from bar 1, beat 1
        juce::File dir;                       // its folder in For Koolaid Man
        juce::Time saved;                     // when Song Savant last wrote it

        double beatsPerBar() const noexcept   { return tsNum * 4.0 / juce::jmax (1, tsDen); }
        double lengthBeats() const noexcept   { return bars * beatsPerBar(); }
        juce::File songFile() const           { return dir.getChildFile ("song.wav"); }
        juce::File drumsFile() const          { return dir.getChildFile ("drums.wav"); }
    };

    /** map.json, read (error: what's wrong, in plain words) */
    std::optional<Song> readMap (const juce::var& json, juce::String& error);
    std::optional<Song> readSong (const juce::File& dir, juce::String& error);
    /** The songs in For Koolaid Man (those with a map and the song's audio), the newest first */
    std::vector<Song> listSongs();
    std::optional<Song> findSong (const juce::String& songId);

    //========================================================================== what Koolaid Man makes of one
    SectionLabel labelFor (const juce::String& sectionName);
    /** The section map (beats from the clip's start; Song Savant's names; the energy as a loudness) */
    std::vector<Section> sectionsOf (const Song&);
    /** Into a chorus, hook or drop: UP; out of one: DOWN; otherwise UP / DOWN by the energy, SWITCH when it's the same */
    TransitionKind kindFor (const MapSection& from, const MapSection& to);
    KnownHitsPtr hitsOf (const Song&);
    /** A transition at every section change, already the right way, fitted so they don't overlap
        (ids from 1, in song order). */
    std::vector<Transition> transitionsFor (const Song&);

    //========================================================================== anchors
    /** Where a transition sits: on the change from section 'from' to section 'to' (the 'occurrence'th time those two
        meet), 'offsetBeats' after it (0: on the line). 'bar' is where its seam was (from 1, with the fraction of a
        bar), for when that change isn't in the song any more. */
    struct Anchor
    {
        juce::String from, to;
        int occurrence = 1;
        double offsetBeats = 0.0;
        double bar = 1.0;
    };
    Anchor anchorFor (double seamBeats, const std::vector<Section>&, double beatsPerBar);
    /** Where a seam goes on this map (beats from the clip's start). byBar: it was placed by its bar (the change it
        was on isn't there). Nothing when it lands outside the song. */
    std::optional<double> place (const Anchor&, const std::vector<Section>&, double beatsPerBar, double songBeats,
                                 bool* byBar = nullptr);

    //========================================================================== the drop plan ("km.drops")
    struct Drops
    {
        juce::String songId, name;
        double bpm = 0.0;                     // the song's tempo and length when it was saved (to check against)
        int tsNum = 4, tsDen = 4, bars = 0;
        double lengthBeats = 0.0;
        std::vector<MapSection> sections;     // the map it was made on (used when Song Savant's isn't here)
        struct Placed { Anchor anchor; Transition transition; };
        std::vector<Placed> transitions;      // in song order
        int edited = 0;                       // the one being edited (an index)
        juce::String computer;                // where it was saved
        juce::int64 savedMs = 0;
    };
    /** JSON. Your own Impact / Sub Boom / Riser samples are kept by their drive (ga::toPortable), not the letter. */
    juce::String toText (const Drops&);
    std::optional<Drops> fromText (const juce::String&);
    /** Your own samples in it, found on this computer: each move's samplePath is set to where it is here, or the
        sample is dropped (the built-in sound plays) when it isn't. Returns how many were dropped. */
    int findSamples (Drops&, juce::StringArray* notConnected = nullptr);

    //========================================================================== kept here, and in the cloud when it's on
    class DropsStore
    {
    public:
        DropsStore();
        ~DropsStore();

        static bool cloudIsOn()             { return ga::loadSettings().isOn(); }

        /** Kept on this computer at once (only when it changed); sent to the cloud when it's on. */
        void put (const Drops&);
        struct Entry { juce::String songId, name, computer; juce::int64 modified = 0; int transitions = 0; };
        std::vector<Entry> list() const;    // newest first
        std::optional<Drops> get (const juce::String& songId) const;
        /** The cloud: what the other computer saved comes down (in the background; only when it's on) */
        void refresh();
        bool any() const                    { return ! list().empty(); }

        ga::Sync& sync()                    { return cloud; }

        // ---- the CLOUD panel
        /** SYNC NOW: sends and fetches in the background (lastSynced / lastError say how it went). */
        void syncNow()                      { startIfOn(); }
        /** The drops in the cloud (and the ones going up): how many songs, how many transitions in all. */
        struct Count { int songs = 0, transitions = 0; };
        Count count() const;
        std::vector<ga::Item> computers() const { return cloud.items ("device"); }
        /** Turning it on here (a new code) or joining with the home computer's code. Blocking: call them off the
            message thread, then refresh() on it. They return what went wrong, in plain words ("" when it worked). */
        static juce::String turnOn (ga::Role, juce::String& codeOut);
        static juce::String join (const juce::String& typedCode, ga::Role);
        /** Off on this computer (the cloud keeps everything; the other apps here are off too). */
        void turnOff();
        /** Home computer or laptop (the other computers see it). */
        void setRole (ga::Role);
        /** Drops saved on both computers before they caught up: the owner keeps one. */
        std::vector<ga::Sync::Clash> clashes() const { return cloud.clashes(); }
        void keep (const ga::Item& mine, bool keepMine);

    private:
        ga::Sync cloud { ga::apps::koolaidMan, { ga::apps::koolaidMan } };
        bool started = false;
        void startIfOn();
    };
}
