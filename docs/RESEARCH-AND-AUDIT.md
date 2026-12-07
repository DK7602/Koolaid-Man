# Koolaid Man: Competitor Research & Pro Audit

*November 2026*

**Short version:** Koolaid Man now passes the two industry validators used to judge plugins (**pluginval** at strictness 8 and **Apple's auval** in strict mode). The audit found and fixed **11 real problems**, two of them sound-quality bugs and one a 96 kHz detection failure. Against the competition, Koolaid Man's workflow is already unusual: it captures from your track, uses *your* snare/hats/808, and drops the result back on the grid. Its biggest gaps are **musical intelligence** (key-aware tuning, curves, a macro knob) and **content** (11 presets vs. hundreds).

> **Update (later the same day): all 10 features below are now built.** See [Part 3](#part-3-what-shipped-since-the-audit) for what shipped and how each one was checked.
>
> **Update 2: whole-system audit.** Sanitizer builds, a click / DC / mono sweep of every move, dense-mix drum detection, damaged-project fuzzing, CPU and long-song tests found 10 more problems, all fixed. See [Part 4](#part-4-whole-system-audit-after-all-ten-features).

---

## Part 1: What the best build/drop tools do

| Product | What it is | What it does best |
|---|---|---|
| **iZotope Stutter Edit 2** | Tempo-synced stutter/glitch "gestures" | Gestures fired from MIDI keys or one *Auto* button; a **curve editor** so every knob moves in sync with the song; tempo-locked filters |
| **Cableguys ShaperBox 3** | Modular shaper (volume, filter, time, drive, noise, width…) | **Audio-triggered** modulation: effects follow transients in your audio; ~600 presets; a dedicated *Builds & Risers* pack |
| **Baby Audio Transit 2** | 28-module transition multi-FX | **One Macro knob** sweeps every linked effect, each with its own ramp curve; six motion modes (LFO, follower, sidechain, gate, sequencer) |
| **Dada Life Endless Smile** | One-knob build-up | A single **Intensity** knob you automate over the build; turning it fully back gives the drop. Loved for speed, criticised for little control |
| **UJAM Finisher BOOST** | Multi-effect build tool | 50 modes, 2/4/8-bar sync, presets that end the build in **silence** before the drop |
| **BOOM liftFX** | Riser/drop **synth** | Rises and falls **tuned to a pitch**, beats-or-seconds length, **time lock** while browsing presets, 275 presets |
| **AIR The Riser** | Riser synth | Sweep + noise + **chord** generators (chords can follow your MIDI), a tempo-synced "Pumper", 300 presets |
| **NI Rise & Hit** | Kontakt rise + hit layers | Up to 4 layers of rise→hit, host-synced 1–32 beats |
| **Sugar Bytes Effectrix 2** | 32-step multi-FX sequencer | Paint effects per step (loop, stutter, scratch, granular); **smart randomise** |
| **Image-Line Gross Beat** | Time/volume envelope mangler | Drawn **time envelopes** for stops, scratches and reverses; scratch control |
| **Kreuzberg Uplifter** | Riser/drop generator | One note + duration → transition; **use your own WAV**; true-peak limiter |

**Where Koolaid Man is already ahead:** none of these work on a two-track the way Koolaid Man does. Capturing the bars before the drop, building from *your own* detected snare/hats/808, previewing in sync, and dragging a bar-aligned file back is a workflow most of them don't offer. The only near-overlap is ShaperBox's audio triggering. Stems, A/B, undo and a per-move timeline also put it ahead of the one-knob tools.

### Features worth adding (ranked by impact for Koolaid Man)

| # | Feature | Seen in | Why it matters | Effort |
|---|---|---|---|---|
| 1 | **Key-aware tuning**: detect the song's key and tune the 808 slide, Sub Boom, Uplifter and Impact to it | liftFX, The Riser | Out-of-key risers/subs are the #1 thing that makes a build sound amateur. We already detect the 808's pitch | Medium |
| 2 | **"Follow my kick" Sidechain Pump**: duck from the kicks found in your audio, not just the grid | ShaperBox 3 | Pumps that breathe with the real groove. Reuses our detection | Small |
| 3 | **Curve shape per move** (linear / ease-in / ease-out / S / step), later **drawable curves** in the timeline | Stutter Edit 2, Transit, Gross Beat | Right now every ramp uses a fixed shape; producers shape tension | Small → Medium |
| 4 | **Tension macro**: one automatable knob that drives *linked* parameters (filter, pump depth, riser level, stutter rate…) | Transit, Endless Smile, Finisher | Build Amount only crossfades today; a real macro makes one automation lane do the whole build | Medium |
| 5 | **Preset library by genre** (trap, drill, EDM, house, hip-hop, pop) + **ROLL with locks** (keep some moves, re-roll others) + roll "style" | everyone (250–600 presets); Effectrix, liftFX | 11 presets is thin; locks make ROLL a real idea generator | Medium (mostly content) |
| 6 | **New moves**: delay throw / echo-out, bitcrush ramp, phaser / barber-pole riser, stereo-width collapse → widen, vinyl scratch & brake, **pre-verb** (reversed reverb of the drop's downbeat) | Transit, Endless Smile, Gross Beat, vocal-riser tools | Classic transitions we don't have yet | Small each |
| 7 | **Step-pattern editor** for Chops/Stutter (16/32 steps) | Effectrix 2, Gross Beat | Custom rhythmic chops instead of fixed patterns | Medium |
| 8 | **Use your own riser/impact sample** (e.g., a reversed vocal) | Uplifter, Rise & Hit | Personal sound, not just synthesis | Small |
| 9 | **Live mode**: apply a build in real time to any track (no capture), plus **MIDI-triggered gestures** | Stutter Edit 2, Endless Smile, Transit | Performance use; a big architectural addition (today everything is rendered) | Large |
| 10 | **Seconds or beats** for lengths | liftFX, Rise & Hit | Useful for tempo-free intros | Small |

My suggested next batch: **#2, #3, #6** (quick wins), then **#1 and #4** (the big "pro sound" upgrades), then **#5** (content). *(Done: all ten were built in order, #1 to #10.)*

---

## Part 2: Pro-tier audit

### Scorecard

| Area | Status | Notes |
|---|---|---|
| Industry validators | ✅ | **pluginval strictness 8**: all suites passed, including Steinberg's VST3 validator, parameter thread safety, fuzzing, state restore, background-thread state, editor while processing. **auval -strict**: passed at 11 kHz–192 kHz, 64-sample slicing |
| Real-time (audio-thread) safety | ✅ | No allocation, locks or file access on the audio thread; render hand-off is now a proper hazard pointer (fixed today) |
| Thread safety | ✅ / ⚠️ | Rendering and analysis are on a background thread with newest-request-wins. State saving assumes the host saves on its main thread (Cubase does) |
| Sample rates | ✅ | Engine tests now run at **44.1, 48 and 96 kHz** in CI (96 kHz had a real bug, fixed) |
| Sound quality | ✅ | Spectral pitch shifting, oversampled filters, true-peak limiting that never touches your untouched audio, dithered 16-bit, stems that sum exactly |
| Performance & memory | ✅ | 4-min song: re-render ~0.4 s, analysis 181 MB peak (was 313 MB); renders store only what changes |
| Projects / state | ✅ | Audio saved inside the project; repeat saves of a 3-min song 85 ms (was 570 ms); A/B and undo state restored |
| Host behaviour | ✅ | Sample-accurate sync preview, bar-aligned capture, cycle-mode capture, click-free switching, ramped automation |
| UI | ⚠️ | Works at 50–150%, light/dark. Art is 1448×1086, so it softens on 4K screens at large sizes. No keyboard shortcuts or screen-reader support |
| Distribution | ⚠️ | Windows installer and macOS build in CI. Not code-signed (SmartScreen/Gatekeeper warnings), fine for personal use. VST3 + AU + Standalone (no AAX/CLAP; Cubase doesn't need them) |
| Real-world testing | ❌ (needs you) | Every check so far is automated. Nobody has *listened* in Cubase yet, and detection has only been tested on a synthetic beat |

### Fixed today (each covered by a new or extended automated test)

| Problem | Impact | Fix | Result |
|---|---|---|---|
| **Stems didn't add up to the mix** | Exported music + FX stems ≠ the full export (off by up to −15 dB right at the drop) | One limiter gain shared by all layers; the de-click fade covers the FX stem | Stems null exactly (12/12 random renders) |
| **Limiter shaved hot masters** | Where your track was already louder than −1 dBTP, original peaks got trimmed even where nothing changed | Limiter never pulls audio below its original level | Untouched audio stays bit-identical |
| **Snare not found at 96 kHz** | Drum Moves fell back to a synth snare in 96 kHz projects | Detection bands capped at 16 kHz | Same results at 44.1/48/96 kHz |
| **Whole-song memory and speed** | Each tweak copied a whole song 3×; 4-min song re-render 0.7 s, 370 MB | Renders store only the build zone onward | Flat memory; ~0.4 s re-render |
| **Triple true-peak analysis** | ~120 ms wasted per render | Analyse once | Faster on every tweak |
| **Export rendered twice** | Export waited for a second render | Reuses the render on screen | Instant when up to date |
| **Timing-based memory safety** | Old renders were freed after a 2 s guess, unsafe if the audio thread stalls | Hazard pointer | Freed only when provably unused |
| **Clicks at clip edges** | In-sync preview switched track ↔ drop instantly | 5 ms crossfades | Largest step 0.003 in test |
| **Preview Level zipper noise** | Automation stepped per block | Ramped gain | Smooth |
| **Capture in cycle mode** | Looping glued repeats into the capture | Capture ends at the jump | Keeps whole bars up to the loop |
| **Slow project saves** | Every save re-encoded the audio (0.57 s for 3 min) | Encode once, reuse | 85 ms |
| **Analysis memory** | Four filtered copies of the song | Measured on the fly | 313 → 181 MB peak |
| **Version always 1.0.0** | Cubase couldn't tell builds apart | Version = CI build number | Cubase, About box and installer match |

### Remaining gaps (not fixed, and why)

1. **Needs your ears and your Cubase.** Sound judgement, drag-and-drop into Cubase, and typing in the plugin's dialogs inside Cubase can only be confirmed by you.
2. **Detection on real, dense mixes.** The tests use a synthetic beat. **Best next step:** send me 3–5 of your two-tracks (or the exports you're happy/unhappy with) and I'll build a real-music test set and tune detection against it.
3. ~~**Bouncing right after a tweak.**~~ **Done:** offline bounces (Export Audio Mixdown, Render in Place) now wait for the render of your latest edit. The render thread hands it straight to the audio thread, so there's no dependence on the host's message thread (no deadlock risk). Normal playback never waits.
4. **Capture reserves memory while armed** (~92 MB at 48 kHz for up to 4 minutes; 184 MB at 96 kHz), released afterwards.
5. ~~**HiDPI sharpness.**~~ **Done:** the artwork now ships at 2× (AI-upscaled with Real-ESRGAN from the original mockup, both themes), used automatically on HiDPI screens and big windows.
6. **Code signing**, **AAX/CLAP**, **accessibility**, **preset tags/search**: only matter for selling or for other DAWs.

---

## Part 3: What shipped since the audit

| # | Feature | What you get | How it was checked |
|---|---|---|---|
| 1 | **Key-aware tuning** | Song key detected (KEY box; Auto / pick / Off). Every generated sound is layered and key-tuned (SoundDesign.cpp): the Impact's punch, sub and chord-tuned body; crashes with a chord bell and scale-tuned metal modes; noise risers and downlifters ringing on the chord; an uplifter chord landing on the root; snare wash, fills and rolls climbing the chord; fallback snare/kick/toms on the key. In an A minor test, the in-chord share of tonal energy was 0% before and 92-100% after for the noise riser, snare wash, noise downlifter and trap fill | 7/7 test progressions detected at 44.1/48/96 kHz (incl. A minor loops with a strong E chord or F#, once misread as E minor); on a 105-loop bench 82 right vs 75 before, none lost on clips cut mid-loop. Bass-note evidence + Albrecht-Shanahan profiles + 3rd-harmonic suppression; Sub Boom in A minor ends at 55 Hz |
| 2 | **Pump: Follow Kick** | Ducks on the kicks/808s found in your audio | Ducks after the detected kicks, not after the snares in between |
| 3 | **Curves** | Auto, Linear, Ease In/Out, S-Curve, Late Rush, Steps, or draw your own; drawn in the TIMELINE | A riser's energy moves later (Late Rush) or earlier (Ease Out) than Linear, as it should |
| 4 | **Tension macro** | Link moves to one automatable "Tension" knob; they come in along a curve you choose | Tension 0% equals the build without linked moves (engine and live preview) |
| 5 | **Genre presets + smarter ROLL** | 67 presets in 9 genres; ROLL styles; lock moves so ROLL keeps them | Every preset renders cleanly; each style favours its signature moves (300+ rolls each); locks survive rolls and saves |
| 6 | **Six FX moves** (new FX MOVES tab) | Delay Throw, Bitcrush, Phaser (incl. an endlessly rising barber-pole), Stereo Width, Vinyl Scratch/Rewind/Brake, Pre-Verb | Every variation renders cleanly with no level jumps; barber-pole notches measured rising on noise; width, throws and swells measured |
| 7 | **Step patterns** | 16-step grids for Chops and Stutter | Off steps exactly silent (Chops) / untouched (Stutter, Shuffle) |
| 8 | **Your own samples** | Drop a WAV on the Riser, Reverse Crash, Impact or Sub Boom card; auto-aligned to the drop; saved inside the project | Placement checked for all four; project reopens with the file deleted; presets reload from disk |
| 9 | **LIVE PADS** | Eight real-time, tempo-synced gestures from the screen, MIDI notes C1-G1 or automation | 25 checks incl. sample-exact stutter repeats, echo timing, 30 s random-pad fuzzing at two tempos, exact pass-through when idle; MIDI-driven host test |
| 10 | **Seconds or beats** | Any length can be set in seconds (tempo-free) | A 1 s tape stop lasts 1 s at 130 and 90 bpm |

### Hardening pass on the new features

- **All 22 move types stacked at once** render cleanly with no level jump (0.8 s at 48 kHz, 1.7 s at 96 kHz; normal 3-6 move stacks are a fraction of that).
- **Tempo extremes**: random rolls at 60 and 200 bpm render cleanly.
- **Live pads**: random pad hammering never produces a bad sample, and every pad held at once is stable. A pad can no longer stick on if the plug-in window is closed while you hold it.
- **Presets**: the arrows now step through one genre at a time.
- **Validators**: pluginval (strictness 8) and auval (strict) still pass with the new MIDI input. The VST3 exposes 13 parameters (MIDI-CC emulation is off, so Cubase's automation list stays clean).

### Still open

The gaps listed in Part 2 still apply. Above all, **nobody has listened yet**. The checks above prove timing, placement and levels, not taste. The new things most worth an ear are the barber-pole phaser, the vinyl moves, Pre-Verb and the live pads.

---

## Part 4: Whole-system audit (after all ten features)

**Goal:** prove the whole plug-in delivers clean, professional results, not just that each feature works. Every check below is now an automated test, so it keeps being enforced in CI.

### How it was checked

| Check | Tool / method | Result |
|---|---|---|
| Memory safety | Full engine suite and the full plug-in host suite rebuilt with **AddressSanitizer + UndefinedBehaviorSanitizer** | **0 issues in Koolaid Man's code.** One harmless report inside JUCE's own FLAC encoder (a left shift of a negative number, defined behaviour in C++20) |
| Thread safety | Host suite rebuilt with **ThreadSanitizer**, plus a new stress test: a real audio thread keeps processing (sync preview, live pads, MIDI) while the UI edits, rolls, loads presets, flips A/B and re-renders | **1 real race found and fixed** (see below). Re-run after the fix: **0 data races** across the whole host suite (only JUCE's known lock false positives). 85,000 audio blocks processed cleanly during constant editing |
| Clicks | New test: every move and variation rendered on a smooth pad (no transients of its own), so any hard edge in the output can only come from the processing | **7 variations clicked → fixed → 0**, at 32, 44.1, 48, 88.2, 96 and 192 kHz |
| DC offset / mono | New sweep over every move: added DC, and how the build and the fx layer fold down to mono | Stutter / Scratch DC and Pre-Verb mono fixed → all within limits |
| Drum detection on real-world-style mixes | New test: a dense, soft-clipped mix with foreign drum sounds, ghost notes, a bassline in the kick's range, chords and a lead | Snare 100% / 100%. **Kick 46% found, 31% real → 100% / 100%** (rebuilt). Hats 87% found, 100% real |
| Damaged projects | 140 garbage, truncated and bit-flipped project states (also under AddressSanitizer) | No crash; the plug-in keeps working; a good project still loads afterwards |
| Audio-thread CPU | Worst case: 96 kHz, 64-sample blocks, sync preview playing the drop, all 8 live pads held | **1.6% of one core** |
| Long songs | A 10-minute song | Analysis ~1.5–2 s, a render ~0.3 s (both on a background thread) |
| Sample rates | The whole engine suite | Passes at **32, 44.1, 48, 88.2, 96 and 192 kHz** |
| UI | Snapshots at 50%, 72%, 85%, 125%, 150%, 200%, both themes | No clipping or overlap; sharp at every size with the new 2× art |

### Problems found and fixed

| Problem | What you'd have heard / seen | Fix |
|---|---|---|
| **The build switched in mid-waveform** where the zone starts (gate, pitch shift, filters) | A click at the start of the build | 5 ms fade from the untouched audio into the build |
| **Chops Shuffle seams** | Clicks where an untouched slice followed a swapped one | Slices spliced with crossfades wherever the source jumps |
| **Delay Throw** | A tick repeated by every echo | The thrown beat fades into the delay |
| **Vinyl Brake / live Tape Stop** | A small click as the record stops | The level fades to nothing instead of dropping off |
| **Pitch (studio shifter)** | A small step ~30 ms before the drop (44.1 kHz) | The shifter no longer flushes: its input runs on as a mirror of its ending (no seam, no dip) |
| **Kick detection on dense mixes** | Follow Kick pumping on bass notes and snares; late or missing kicks | Rebuilt detector (broad low-end rises, real low-end jump, snare cross-check, exact timing) |
| **Render thread vs. unloading the plug-in** (ThreadSanitizer) | A possible crash when removing the plug-in or closing a project mid-render | The render thread is stopped before anything it uses is torn down |
| **192 kHz rounding** | An export with an extra, silent bar after an abrupt cut | A few samples of rounding no longer add a bar |
| Stutter / Scratch **DC offset** | A small offset (up to -49 dB) eating headroom | Looped slices centred; a gentle DC blocker on scratches |
| **Pre-Verb "Drop Bar" mono** | -6.3 dB when summed to mono | Slightly narrower swell |

### Still open

1. **Your ears.** Every check above is measurement. Taste, and how it all sits in your songs, still needs a listen in Cubase.
2. **Hats on dense mixes** are found 87% of the time (the quietest 16ths are missed). They're only used to pick the hat sound for Hat Detect, so this is fine.
3. Unchanged from Part 2: code signing, AAX/CLAP. (Bouncing in the same instant as a tweak is now fixed.)

---

## Part 5: The transition builder

**Goal:** go from one build zone to a whole song of transitions (into drops, out of them, switches, beat switches and song-to-song), at the same standard as the rest of the plug-in.

### What shipped

| Piece | What it does |
|---|---|
| **Transitions** | Any number per song, each with an OUT part, a seam and an IN part, and a kind (Up / Down / Switch). Each transition's render is cached, so editing one doesn't re-render the others. Undo / redo, A/B per transition, saved with the project. |
| **Section map** | AUTO MAP or MANUAL (draw the parts yourself). Auto finds the song's parts on bar lines (checkerboard novelty on a bar-by-bar similarity matrix of timbre, harmony, loudness, low end and drum hits, with a phrase prior), labels them, and suggests the kind of each transition from the energy change. Corrections are saved. |
| **8 transition moves** | Downlifter, Filter Handoff, Bass Swap (zero-phase crossover), Echo Out (rings past the seam), Reverse In, Drum Fill (your own drums), Half-Time / Double-Time (Signalsmith Stretch), Stop-Time. Six existing moves can also play on the IN side. |
| **TRANSITIONS tab** | The section strip, every transition on the song, drag handles, and a control bar (add, step, kind, IN length, templates, variation, sections, delete). |
| **Templates / Variation** | 51 transitions across 14 genres (Trap, Drill, Hip-Hop, R&B, Pop, EDM, House, Techno, Bass, Drum & Bass, Afrobeats, Latin, Lo-Fi, Rock), an Up, a Down and a Switch for each; Variation re-rolls the settings (locked moves stay). |
| **Export / LAUNCH** | Export just the edited transition (or its stems); LAUNCH plays it from the next bar line (pad, MIDI G#1 or an automatable parameter). |
| **Song B** | Switch into a second song or beat on a seam: tempo detected and stretched (same pitch), key shift, loudness matched, cut or mixed in under the OUT part. |
| **Sync plays only the transitions** | The render records where it changes the song (each transition from its build to the end of its tails, song B from where it's spliced in). SYNC TO SESSION plays it only there, with 10 ms crossfades just outside each stretch (where the render is still the untouched song), and lets the DAW's own audio through everywhere else, so mutes, solos and mix changes are heard even with a whole song loaded. Tests: no sample changes outside the recorded stretches (two transitions, all three rates); song B's stretch runs to its end; in the host, the bars before a transition pass the DAW's audio through untouched. |
| **Tempo tracks** | A song whose tempo changes part-way (a DAW tempo track): the change points are learned as the DAW plays (from how far the transport moves between two audio blocks, snapped to the 1/16 grid), and every bar, section, drum hit, transition and the in-sync preview follows them. Saved with the project. |
| **FOLLOW MY MIX** | While the DAW plays, the audio coming in is compared bar by bar with Koolaid Man's copy of the song: a bar that differs sample by sample (over -35 dB) is then compared by the level of its half-octave bands over the bar, and only counts as changed if they moved 0.3 dB on average or 1.2 dB in one band (so modulated effects that never play the same twice don't count); changed bars are patched into a new copy that keeps its history, so only transitions whose bars changed are rendered again and the analysis is kept. Transitions whose bars changed while they played are flagged PLAY AGAIN until heard once more with a render that has the new bars (whatever else is re-rendering), or until CAPTURE > Mark Up To Date; silent input (a muted bus) is ignored; offline exports wait rather than drop audio. |
| **COPY TO** | The edited transition onto every other one on the same kind of section line (e.g. VERSE > DROP), adding transitions on such lines that have none, onto every transition, or onto one you pick; each copy stays on its own seam and is fitted into its room; one undo step. |

### How it was checked (all automated, run in CI)

| Check | Result |
|---|---|
| **Old projects unchanged** | A fingerprint of 282 renders (every factory preset, every move and mode, Tension-linked, timed) is **bit-for-bit identical** on the old and new engines, re-checked after each part |
| Transitions | Each transition changes only its own bars; the song before the first is untouched; the song sounds the same whichever transition is being edited; the cached render equals a fresh one; save / reload renders exactly the saved song |
| Clicks at seams | Two transitions on a smooth pad: **0 hard edges**; every IN-side move: strong at the seam, eased out, untouched after IN, no clicks |
| New moves | All 30 variations through the existing click / DC / mono / length sweeps, plus a behaviour test each (e.g. Bass Swap removes the old low end by 19 dB and changes the rest by 0.05 dB; Half-Time keeps the pitch at 439.9 Hz while Tape Slow-Down drops it to 219.6 Hz) |
| Section map | A synthetic song with known parts: every line and label right at 44.1, 48 and 96 kHz, with or without the drum analysis |
| Templates | All 51 render cleanly and change their bars; every genre has all three kinds; Variation keeps the move types and locked moves |
| Export / LAUNCH | The transition export is exactly its bars of the render; LAUNCH waits for the bar line, plays sample-aligned, then hands back |
| Tempo tracks | Map maths round-trip; a change point is found exactly on the grid (and within 0.002 beats off it) from block-by-block tempos; learning / re-hearing / editing a tempo track; a 148 > 136 song: snares on the grid in both parts (32/32), transitions after and across the change render on their bars and leave the audio before them untouched; host test: a 130 > 110 tempo track learned while playing, unchanged when played again, the in-sync preview sample-exact after the change, saved with the project. Songs with one tempo render bit-for-bit as before |
| FOLLOW MY MIX | Engine: a copy patched away from a transition reuses its render (sample-identical) and plays the new bars around it; a patch inside it re-renders it. Host: the same mix changes nothing; a bar turned down 6 dB is updated and nothing else; a change inside a transition updates it, re-renders it, asks for one more play and clears after it; a silent bar is ignored; saved with the project; a chorus whose LFO differs every pass isn't a change and PLAY AGAIN clears; a bar turned down 1 dB under that chorus is still caught, and the transition next to it still clears; Mark Up To Date clears PLAY AGAIN |
| COPY TO | Adds copies on the other VERSE > DROP lines with the same kind, moves and lengths; copies onto a picked transition and fits it after its neighbour; one undo step; rendered |
| Song B | Tempo of 97 / 130 / 150 BPM beats found within 0.05 BPM at three sample rates; B lands at the song's tempo, keeps its pitch, takes a key shift (494 Hz for +2 st), comes in within 0.5 dB of the song's loudness, no clicks at the seam (cut or blend); saved / reloaded |
| Damaged projects | 60 more, built from a project with transitions, a section map and Song B: every property set to NaN / infinity / huge / negative / text, children dropped or doubled. **2 bugs found and fixed** (below); now no crash, sane tempo and transitions, finite audio |
| Closing mid-render | At 96 kHz on a 4-minute capture, the render thread now stops in **under a second** (it now also stops inside the drum analysis, pitch shift, stretch, filter and reverb) |
| Memory / thread safety | The full engine suite and the full host suite under **AddressSanitizer + UBSan**: engine 0 reports; host **1 real issue found and fixed** (a transition id overflow from a damaged project, below), plus the known harmless report inside JUCE's FLAC encoder. The host suite under **ThreadSanitizer**: **0 data races** (its only failure is the save-speed timing check, which TSan's 10-20x slowdown always trips) |

### Problems found and fixed along the way

| Problem | Fix |
|---|---|
| A transition's export could come out a bar long at some tempos (a few samples of rounding) | Rounding tolerance in samples |
| **A DAW tempo track re-gridded the whole song**: SYNC copied the tempo at the playhead onto the entire clip, so playing past a 148 > 136 change moved every bar line, section and transition | A learned tempo map that the whole engine follows |
| Two quick transition edits were merged into one undo step | Adding, removing or changing a transition is always its own undo step |
| The section map called a busy snare-roll build a drop (44.1 kHz) | A part is a drop mostly by loudness |
| Tempo detection on short loops (and 150 read as 75 BPM) | Comb-filter beat tracking with a beats-only octave check; Song B takes the octave nearest your song's tempo |
| A damaged project with no audio could load a zone backwards | The zone is kept finite and the right way round even without audio |
| A damaged project with a transition id of 2,147,483,647 overflowed the next id when a transition was added (UBSan) | Ids are kept between 1 and a million |
| **A damaged project with a zero / negative / huge tempo** (or NaN knob values), found by running the new fuzz under the sanitizers: a render that never ended and a gigantic Song B stretch (**13 GB**, then the render thread had to be killed) | Every number in a project is kept finite and in range on load, and Song B stretches by at most 2× either way: the run's peak memory is now **642 MB** |

### Still open

1. **Your ears, on your songs.** The section map is checked on synthetic songs and a real trap mix; real arrangements will sometimes need a line dragged or a part renamed.
2. Transitions have to sit inside your own song's audio (not inside Song B's part).
3. A plug-in can't read Cubase's markers, so the section map works from the audio.

---

## Sources

- [iZotope: Learn Stutter Edit 2 in 10 minutes](https://www.izotope.com/en/learn/learn-stutter-edit-in-10-minutes) · [Stutter Edit 2 features](https://www.izotope.com/en/products/stutter-edit/features) · [MusicTech](https://www.musictech.net/news/gear/izotope-stutter-edit-2/)
- [Sound On Sound: ShaperBox 3 review](https://www.soundonsound.com/reviews/cableguys-shaperbox-3) · [MusicRadar](https://www.musicradar.com/news/cableguys-shaperbox3-plugin)
- [Rekkerd: Transit 2 review](https://rekkerd.org/review-transit-2-motion-effects-playground-by-baby-audio/) · [Avid: Transit 2](https://www.avid.com/plugins/baby-audio-transit-2) · [Plugin Boutique: Transit 2](https://www.pluginboutique.com/products/13431-Transit-2)
- [MusicRadar: Endless Smile](https://www.musicradar.com/news/dada-lifes-endless-smile-lets-you-create-build-ups-risers-and-transitions-with-one-knob) · [Bonedo test](https://www.bonedo.de/artikel/dada-life-endless-smile-test)
- [UJAM: Finisher BOOST](https://www.ujam.com/finisher/boost/) · [UJAM: huge EDM transitions](https://www.ujam.com/tutorials/how-to-create-huge-edm-transitions/)
- [Gearnews: liftFX](https://www.gearnews.com/boom-library-liftfx-creates-playable-build-ups-and-risers-on-the-fly) · [KVR: liftFX](https://kvraudio.com/news/boom-library-releases-liftfx-for-mac-and-win-aax-vst-and-au-45975)
- [AIR: The Riser](https://www.airmusictech.com/virtual-instruments/the-riser/) · [MusicRadar review](https://www.musicradar.com/reviews/tech/air-music-technology-the-riser-613697)
- [Native Instruments: Rise & Hit](https://www.native-instruments.com/en/products/komplete/cinematic/rise-hit/) · [MusicRadar review](https://www.musicradar.com/reviews/tech/native-instruments-rise-hit-603137)
- [MusicRadar: Effectrix 2](https://musicradar.com/reviews/sugar-bytes-effectrix2-review) · [Plugin Boutique: Effectrix 2](https://www.pluginboutique.com/products/11389-Effectrix-2)
- [Image-Line: Gross Beat time settings](https://www.image-line.com/support/FLHelp/html/plugins/GrossBeat_TimeSettings.htm) · [envelope panel](https://image-line.com/support/FLHelp/html/plugins/GrossBeat_EnvelopePanel.htm)
- [KVR: Kreuzberg Audio Uplifter](https://www.kvraudio.com/product/uplifter-by-kreuzberg-audio)
- Roundups: [Integraudio: best riser/drop plugins](https://integraudio.com/8-best-sweep-riser-plugins/) · [Audiofu: best risers](https://audiofu.com/best/risers)
