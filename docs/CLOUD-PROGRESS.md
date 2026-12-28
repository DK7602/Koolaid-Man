# Grabber Audio Cloud: step 4 (Koolaid Man) progress

The plan is `docs/CLOUD-PLAN.md` in Song Savant (https://github.com/DK7602/song-savant, Part 2, "Koolaid Man"). Step 1
(the cloud and the shared module) lives in https://github.com/DK7602/grabber-audio-cloud; step 2 (Song Savant 1.24.0)
writes the files Koolaid Man reads (`Documents/Song Savant/For Koolaid Man/<song id>/`). Each piece here is committed
and pushed as soon as it works, and ticked, so a session that stops (a usage limit, a container reset) carries on from
the first unticked item. Release: a new Koolaid Man version (1.0.<CI run>), Manual "Working away from home", CI green,
the Windows installer link to the owner.

What the plan asks of Koolaid Man (Part 2):
- **Sync to Song Savant** (only when Song Savant is installed: `ga::isInstalled ("ss")`): pick a song from
  `For Koolaid Man`. It loads `song.wav` as AUDIO 1 and `drums.wav` as AUDIO 2, sets the tempo, and offers a transition
  at every section change from `map.json` (into a chorus, hook or drop: UP; out of one: DOWN; same energy: SWITCH).
  The drum moves use `map.json`'s hits directly, not detection.
- **Saving** puts `km.drops` for that song id: the transitions, each anchored to its seam (`{ from section name, to
  section name, occurrence }`) with the bar as a fallback, plus their moves, order, timeline lanes and settings (the
  preset format), and the song's tempo and length to check against.
- **At home: Load my Song Savant drops** (TRANSITIONS tab, only when the cloud or `For Koolaid Man` has any): lists the
  songs, places each transition by its anchor (Song Savant's current map of that song), asks for CAPTURE with FOLLOW MY
  MIX on: "play the song once to hear your real sounds, then once more". The sketch audio is a placeholder until then.
- Warn plainly when Cubase's tempo isn't the song's, or the song doesn't start at bar 1.
- Your own Impact / Sub Boom samples follow the drive rule (`ga::toPortable` / `fromPortable`); missing ones fall back
  to the built-in sounds.
- Nothing about the cloud happens until the owner turns it on (in any Grabber Audio app: the settings are shared on
  the computer). The sync code is like a password: never log it or put it in a file name.

- [x] 0. This checklist, and `CLAUDE.md` pointing at it
- [x] 1. The module in the build: a copy of `grabber_cloud` in `ThirdParty/grabber_cloud` (from grabber-audio-cloud
        `client/grabber_cloud`), linked into the plug-in and the test programs; curl on Linux (CMake + build.yml); the
        tests use a made-up shared folder (`GRABBER_AUDIO_TEST_FOLDER`) so they never touch the real one
- [x] 2. "Only what you have": `ga::markInstalled ("km", ...)` when the plug-in or the app starts
- [x] 3. `src/SongSavantLink.*` (no UI): reading `For Koolaid Man` (the list of songs, `map.json`), the sections and the
        transitions it offers, the drum hits, anchors (making them, placing them on a newer map), the `km.drops` text
        (write and read, own samples by the drive rule), the cloud copy (`ga::Sync ("km", ...)`, only when it's on)
- [x] 4. The engine: the drum moves use the map's hits (no detection) for a song from Song Savant
- [x] 5. The plug-in: Sync to Song Savant (loads the song, the drums, the tempo, the map, a transition at every section
        change), saving puts `km.drops`, Load my Song Savant drops (placed by anchor, CAPTURE + FOLLOW MY MIX), the
        warnings (Cubase's tempo, bar 1), saved with the project
- [x] 6. The screen: the SONG SAVANT menu in the TRANSITIONS tab (only when Song Savant is installed or drops are there),
        the messages, screenshots looked at
- [x] 7. Tests: a made-up `For Koolaid Man` and shared folder; not offered without Song Savant; the map read; a
        transition at every section change, the right way; the hits used; anchors survive an added verse; `km.drops`
        round trip; own samples by drive; nothing sent while the cloud is off
- [x] 8. Release: Manual "Working away from home", CI green, the Windows installer link to the owner
- [x] 9. The CLOUD button and panel (asked for by the owner through the Song Savant session: they couldn't see what
        Koolaid Man's sync was doing). Copied from Song Savant 1.24.1's `Source/ui/CloudPanel.*` (46d9095): `src/CloudPanel.*`,
        the button at the top right of the header; SYNC NOW says how it went (synced / the problem in plain words / no
        answer after 90 s); the drops count, your other computers, SHOW MY CODE, home / laptop, TURN OFF HERE, TURN IT ON
        and I HAVE A CODE (`ga::startCloud` / `ga::joinCloud`), keeping one of two clashing plans. Test: `testCloud` in
        `tests/HostTest.cpp` (a closed port as the server: never the real cloud). Manual: "The cloud (the CLOUD button)"
- [x] 10. Release of the CLOUD panel: 1.0.108 (CI run 52233865121, green on Windows, macOS and Linux), the Windows
        installer link to the owner, a note to the Song Savant session

## Notes for whoever carries on
- Step 4 is done: Koolaid Man 1.0.105 (CI run 50540092537, green on Windows, macOS and Linux). Not tried yet on the
  owner's two computers (they weren't at the laptop): that comes next, with the owner.
- Build and test: see `CLAUDE.md`.
- Where things are: `src/SongSavantLink.*` (no UI), `KoolaidProcessor::syncToSongSavant / loadSongSavantDrops /
  currentDrops / saveSongSavantDrops / songSavantWarnings` (src/PluginProcessor.cpp, end of file), the SONG SAVANT button
  (`TransitionView::songSavantBtn`, the end of the control bar) and its menu (`KoolaidEditor::showSongSavantMenu`).
- Tests: `tests/SongSavantTest.cpp` (in KoolaidTests; `KM_SONGSAVANT_ONLY=1` runs just them) and `testSongSavant` in
  `tests/HostTest.cpp` (`KoolaidHostTest -` runs just that; `KM_SHOTS=<folder>` keeps a picture of the TRANSITIONS tab).
  Both run on a made-up computer (`setUpMadeUpComputer`): never the real Documents or shared folder.
- Saving the project (getStateInformation) puts the plan (`DropsStore::put`, skipped when unchanged). The plan is kept in
  `ga::Sync`'s copy on this computer even with the cloud off (no network); the cloud gets it only once it's turned on.
- At home, Song Savant's current map comes from `For Koolaid Man` (Song Savant writes it for songs the cloud brings).
  When it isn't there but a song is loaded, the plan's own map and bars are used on the loaded song.
