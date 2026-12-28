# Welcome

**Koolaid Man** is a beat-drop creator. You give it the bars that lead into your drop, it builds the drop for you from a stack of **moves** (reverses, chops, stutters, pitch dives, tape stops, filter sweeps, snare fills, 808 slides, hat rolls and big reverbs), you hear it in time with your song, and then you drag the finished audio back into your DAW. The exported file is cut exactly on bar lines, so it lands right on the grid.

The four banners at the top of the window are the whole workflow, and you can click them:

1. **DRAG IN AUDIO**: load the bars before your drop (click for all load options).
2. **BUILD THE DROP**: click for an instant idea (same as ROLL).
3. **PREVIEW IN SYNC**: turns in-sync preview on and off.
4. **DRAG BACK TO DAW**: drag it into your project (click to just save the file).

Tip: hover over almost anything to see a tooltip that says what it does.

**Light or dark?** Click **Koolaid Man himself** (the mascot at the top left) to switch between the dark look and the light look, or use **Gear menu > Theme**. Your choice is remembered for next time.

# Quick Start (Cubase)

1. Put **Koolaid Man** on an **Insert** slot of the audio track that holds your song (your two-track). It's under **Tools**.
2. Get the bars before your drop into the plug-in. The easiest way: click the **CAPTURE** button (the little waveform button at the top right of the waveform display), then press play in Cubase a bar or two before the section you want. Recording starts on the next bar line. Press stop when you're done.
3. Drag the pink **PRE-DROP (BUILD ZONE)** so its right edge sits where the drop hits.
4. Hit **ROLL** until you like something, or switch moves on with the power buttons on the cards.
5. Make sure **SYNC TO SESSION** is lit and press play in Cubase. Inside the captured bars you now hear the new drop instead of the original audio.
6. Drag **EXPORT / DRAG TO DAW** onto an empty audio track at the bar it tells you, then bypass or remove the plug-in. Done!

# Getting Audio In

## Drag and drop

Drag a **WAV, AIFF, FLAC, MP3 or OGG** file onto the plug-in window. Files can come from Explorer/Finder or from Cubase's **MediaBay** or **Pool**. Drop it on the **AUDIO 2** tab to load it as a drum stem instead.

## Load button

Click the empty waveform display, or click the **1 DRAG IN AUDIO** banner and choose **Load Audio File**.

## Capture from your track

Click **CAPTURE** (the waveform icon at the top right of the display) and choose **Capture Once**: the icon glows pink. Press play in your DAW. Koolaid Man records the audio coming through the track, **starting exactly on the next bar line**, and stops when you stop. It trims the capture to whole bars, remembers which bar it started on, and picks up your project tempo automatically. Choose **Disarm Capture** to cancel.

**With a song already loaded**, Capture Once doesn't throw it away: the bars you capture are put into the song in their place (an updated mix of those bars), and the rest of the song, its parts, tempo map, start bar and every transition stay as they are. Only a capture that starts on the song's first bar (or before it), or after its end, replaces the whole song. To start over with just the bars you capture, choose **1 DRAG IN AUDIO > Clear AUDIO 1** first. To get a whole song back after a capture replaced it, load the song file again (**1 DRAG IN AUDIO > Load Audio File**), or in Cubase choose **File > Revert** if you haven't saved since.

## Follow My Mix (no re-exporting)

Plan your transitions while you're still writing, then keep mixing, recording vocals and mastering without ever exporting again. Click **CAPTURE** and switch on **FOLLOW MY MIX** (the icon glows green). Every time Cubase plays the song, Koolaid Man listens to what comes into it and compares it bar by bar with its copy. Bars whose sound changed are updated, and only the transitions on those bars are rendered again, in the background. It's saved with your project.

- **Is it up to date?** Look at the CAPTURE icon: **green** = up to date, **orange** = a transition needs one more play (hover over the icon to see which bar). When it's orange the waveform also says which transition.
- **Set it up once:** load or capture the song once, put Koolaid Man **before** your mastering plugins (so it hears the mix, and the master processes the transitions too), and switch FOLLOW MY MIX on.
- **"MIX CHANGED IN THE TRANSITION AT BAR 92 - PLAY IT ONCE MORE":** a transition plays the whole of its bars at once (a Double-Time bar, a reversed beat), but Koolaid Man only hears new audio as Cubase plays it. So the first time through after a change, that transition still used some of the old mix. It's re-rendered straight away, so play it once more and the message goes. On the TRANSITIONS tab its label turns orange (**PLAY AGAIN**) until then.
- **Effects that never play the same twice** (modulated reverb or chorus, tape and analog emulations, random LFOs, round-robin drums, a bass synth whose oscillator starts somewhere else each time) don't count as a change. Koolaid Man compares how each bar *sounds* (the level of each frequency band), not the exact samples. Bars it already took in from a play, and the first bar after you start or jump mid-song (reverb and delay tails are still building up), are allowed a bit more. It also **learns how much your mix moves between plays on its own** (from the bars it took in from a play, kept with your project), so a mix with lots of moving effects isn't flagged over and over. A real change still counts: a dB or so on a whole bar, or a muted part or a big EQ move.
- **Small changes need two plays; big ones count at once.** A bar that sounds a little different is only taken in when the next play of it sounds different in the same way. So something in your mix that's different every time (a live mic left open, a noisy input, an effect with randomness) is never mistaken for an edit, and the transitions around it stay green. A big change (a part much louder, a new section, the song's end changed) is taken in the first time you play it. After a small edit: play that part twice, then once more for the transition to turn green.
- **Loaded a song file that already has the drops in it?** (exported from Cubase with Koolaid Man switched on.) No need to export it again. Right after you load a song file, the first play takes in any changed bars on your transitions at once, and if it's mostly those bars that changed, Koolaid Man says *THIS SONG FILE ALREADY HAD THE DROPS IN IT*. Play the song through once, then once more to turn the transitions green.
- **Loaded the song again, or used LINE IT UP?** Transitions that said PLAY AGAIN still do, but one play of each against the new copy turns them green.
- **Your ears have the final say:** if a transition still says PLAY AGAIN and it sounds right to you, click **CAPTURE > Mark Up To Date**.
- **Before the final Audio Mixdown**, play the parts you changed twice (a small edit only counts once it's been heard twice), then check there's no PLAY AGAIN message. If one appears during the export itself (you changed something and exported straight away), export once more: the second export has the new mix everywhere.
- **Muted or soloed?** Bars that come in silent where your song plays are left as they were, so muting the bus or soloing a track to check something never wipes your song. Other changes (a soloed instrument with sound) are taken in: switch FOLLOW MY MIX off while you solo things, or play those bars again afterwards.
- **Locked to your DAW's position.** Cubase (like most DAWs) tells plug-ins exactly which sample of the project it's playing. Koolaid Man plays and listens by that, not by its tempo map, so a tempo change can never knock it out of step, crackle or smear your vocals. Where the song starts in your project comes from Cubase too, never from guessing at the audio: a song at bar 1 starts at Cubase's very first sample. A song further in is found the first time Cubase plays across its start bar, or stops or plays anywhere before its first tempo change (saved with the project; the log says *where the song starts in the project*). Until then Follow My Mix takes nothing in. Nothing in its copy moves, and you're never asked to LINE IT UP.
- **Copied a chorus from another one?** What plays at a bar is what Koolaid Man takes in for that bar, even when it sounds just like another part of the song.
- **While Cubase records**, Koolaid Man steps aside: no transitions, so you hear yourself all the way through, and nothing is taken in (it's the live input, not your take). Play the take back once and the transitions have it. To hear the transitions while you record, tick **Gear menu > In-Sync Preview > Play Transitions While Recording**.
- **What it uses:** the recording is a simple copy on the audio thread; comparing and re-rendering run in the background, and only the transitions whose bars changed are rendered again.

## Where the audio sits in your project

For in-sync preview (and so it can tell you where to drop the export), the plug-in needs to know which bar of your project the audio starts on. Captures set this automatically. When you load a file it asks you. To change it later, click the **BARS:** read-out above the waveform, or use **Gear menu > Clip Starts At Bar**.

Type the bar as your project shows it. Cubase normally counts from bar **1**. A song that starts at the very start of your project is at bar **1**: never type a bar below your project's first one (Koolaid Man puts the song at the very start if you do). A project an older version left counting from below 0 (bar -8, say) counts from 1 again when you open it, with the song where it was. If your project counts its first bar as **0** (Cubase shows a bar 0 at the very start), type **0**, or use **Gear menu > Project's First Bar Is > 0**. Either way only the numbers change: the drop still plays at the same place.

The two settings do different things:
- **Project's First Bar Is** only changes the numbers. Nothing moves.
- **The start bar** (the **BARS:** read-out, or **Gear menu > Clip Starts At Bar**) **moves the song**, and every transition with it. Typing 1 when the song really starts at bar 0 puts everything one bar late.

**Do the numbers match?** Press play in your DAW and open the **TRANSITIONS** tab. Compare the **PLAYING** read-out at the top right with your DAW's position display:
- Koolaid Man **one bar lower** (139.3 while Cubase shows 140.3): set **Gear menu > Project's First Bar Is > 1**.
- Koolaid Man **one bar higher** (10.1 while Cubase shows 9.1): set it to **0**.

**Out of line with your project.** In a DAW that tells plug-ins where it is in samples (Cubase, Logic, Ableton Live, Studio One, Reaper, FL Studio and most others), this is handled for you: see *Locked to your DAW's position* under **Follow My Mix**. What follows is for a DAW that only says where it is in beats.

With **FOLLOW MY MIX** on, Koolaid Man checks the song against what your DAW plays, to the sample. If what it hears is the song somewhere else in its copy, it says how far (for example *1 beat (405 ms) later*) and asks to **LINE IT UP**. Until then, it doesn't copy those bars in (they'd land in the wrong place).
- **Whole bars off** (the start bar or the bar numbering is wrong): LINE IT UP puts the song where your DAW plays it, and your transitions stay on the same music.
- **Part of a bar off** (the bar numbers match, but the transitions play a beat or so late or early): your song file doesn't start exactly on a bar line, usually because the export started a little before or after the song. LINE IT UP moves the audio in Koolaid Man's copy so it matches your DAW, and your transitions stay on the same bars. Your song file and your DAW don't change.
- **In line before a tempo change and a little off after it (or the other way round):** the tempo change sits a fraction of a beat away from where your song's audio has it. Moving the whole song can't fix that, so Koolaid Man doesn't ask: it moves the tempo change in its map to where the audio says it is, and remembers that for your project. The log says so ("the change is really 0.25 beats earlier").
- LINE IT UP is offered **once per play** at most, and never to move the song straight back to where it was. It isn't offered at all while Koolaid Man's tempo and your DAW's disagree: moving the song can't fix that (see *Songs whose tempo changes*).
- **Whole bars off and the song starts on your project's first bar?** It can't start any earlier, so LINE IT UP moves the song's audio instead. The bar numbers stay as they are. If one part of the song is in line and another isn't for some other reason, the log explains it instead of asking again and again.
- It needs about three bars of the song playing to be sure. If you played the song while it was out of line with an older version, load the same song file into **AUDIO 1** again first (click the **1 DRAG IN AUDIO** banner > **Load Audio File (AUDIO 1)**, or drag the file onto the waveform; your transitions stay), so no bars copied in from the wrong place are left in its copy.

## Changed your song? Load it again

Koolaid Man keeps its own copy of the audio (saved with your project). It doesn't see later changes in Cubase: in its bars you'd still hear the old version. After changing the song, export it again **with the same file name** and load it into **AUDIO 1** again (or capture again from the same bar). It's taken as the same song: **every transition and your section map stay exactly where they are**, and only parts beyond the end of a shorter song drop off. Your moves and settings always stay. A file with a different name counts as a new song and starts fresh. If you moved bars around in Cubase, check where your transitions sit.

## AUDIO 2 (Drums/808)

Optional. If you have a separate drum or 808 stem that lines up with your two-track, load it here. Detection then listens to the stem instead of the full mix, which gives cleaner results. The stem is only used for detection and for the drum sounds; it isn't played back.

## FX LAYER

This tab shows only the sounds the moves **add** (snare fills, 808s, hats and reverb), so you can see what's going on. You can also export just this layer.

# Tempo and Time Signature

When **SYNC** (next to TEMPO) is lit, Koolaid Man follows your DAW's tempo and time signature. That's what you want almost all the time.

Turn SYNC off to set them by hand: drag the tempo number up and down (hold **Shift** for fine steps), double-click it to type a value, and click the **BAR** box to choose a time signature. The audio you load should be at the tempo shown, so the bar lines match the music.

## Songs whose tempo changes (a tempo track)

If your project has a **tempo track** (say 148 BPM, then 136 from bar 101), Koolaid Man learns it from Cubase as the song plays. Plug-ins are only told the tempo at the playhead, so **play the song once from the start through each tempo change** with SYNC lit. Koolaid Man works out exactly where each change happens and snaps it to the grid. (Cubase sometimes tells plug-ins the new tempo a 1/16 late, keeps counting at the old tempo meanwhile, and then corrects its position. Koolaid Man measures the time from well before the change to well after it, so the change still lands where it really is. If a song with a tempo change kept being "out of line" by a few milliseconds after the change, play through the change once with FOLLOW MY MIX on and it's put right from the audio.) The tempo box then shows both tempos (**148>136**); hover over it to see every change and the bar it's on.

From then on every bar line, section, transition, drum hit, effect and the in-sync preview follows the tempo track, before and after the change. The tempo map is saved with your project. Transitions that sit before the change aren't affected.

- **Edited the tempo track?** Play through the part you changed. What Koolaid Man hears replaces what it knew for that stretch. If you change a tempo while Cubase is stopped, it's picked up as soon as the cursor sits in that part of the song.
- **Heard a different tempo in the middle of the song?** That tempo counts from there on, not for the whole song, so the part before it keeps its tempo (a song with a change Koolaid Man hadn't heard yet used to flip between its two tempos). Cubase's position in samples also tells it when your project has had one tempo all the way from its start: then that's the whole song's tempo, and a tempo change you took out of the tempo track is taken out of Koolaid Man's too.
- **Koolaid Man's tempo doesn't match your DAW's?** In a DAW that tells plug-ins where it is in samples (Cubase does), it doesn't matter for where things play: the song and its transitions play in step either way (see *Locked to your DAW's position*). It only decides where the bar lines are for your transitions. With SYNC lit, Cubase's position in samples also says exactly where each tempo change is: play anywhere after a change and Koolaid Man puts it there (Cubase reports some changes a little early; the log says *where the DAW is in samples ... puts the change*). In a DAW that only says where it is in beats, it notices as the song plays: the waveform says, for example, *TEMPO AT 137.4: KOOLAID MAN HAS 124, YOUR DAW 148*. For that play the transitions there are muted and your DAW's own audio plays, so nothing crackles, in playback or in an Audio Mixdown. Nothing is taken in or lined up until the tempos agree. With SYNC lit, play from a few bars before the tempo change to after it: Koolaid Man learns the tempo, and the transitions are back the next time you play.
- **Re-exported the song after changing its tempo?** Load it again with the same file name (your transitions and section map stay), then play through the change once.
- **Want one tempo again?** Click the **BAR** box (time signature) and choose **Forget The Tempo Changes**.

# The Build Zone

The pink **PRE-DROP (BUILD ZONE)** is the part of your audio that gets turned into the build. Its **right edge is the drop**: the moment the beat comes back in.

- **Drag the left or right handle** to resize it. **Drag the middle** to move it.
- It snaps to beats. Hold **Shift** while dragging for no snapping. Change the snap (bar, beat or 1/16) in **Gear menu > Zone Snap**.
- **IN AT** is where the transition starts. **DROP AT** is where the drop hits. Both use your project's bar numbers.
  - Click either box for a list, or choose **Type The Bar...** and type a position the way your DAW's ruler shows it, like **139.3** (bar 139, beat 3) or just **139**.
  - Changing **IN AT** changes how long the build is. The list shows each length (1/2 bar up to 16 bars before the drop).
  - Changing **DROP AT** moves the whole transition and keeps its length.
- **Click anywhere on the song** (inside the zone, outside it, or on the bar numbers) to put the playhead there, then press play. **Dragging** the middle of the zone still moves the zone. If you click outside what **PLAYBACK** plays (for example outside the zone with **PRE-DROP**), PLAYBACK switches to **FULL CLIP** so it can play from there.
- **+ / –** zoom in and out, the square button zooms to fit. You can also hold **Ctrl** (Cmd on Mac) and use the mouse wheel to zoom, and use the plain wheel (or a trackpad swipe) to scroll left and right when zoomed in. On the **TIMELINE** tab the wheel over the move lanes scrolls the lanes; scroll over the waveform or the bar numbers to move along the song.

Everything outside the zone stays exactly as it was. Some moves (like **Reverse > Pre-verse**) borrow audio from just after the drop, so include a bar or two after the drop in your audio if you want those.

# The Moves Stack

**BUILD THE DROP – MOVES STACK** is the list of moves applied to the build zone, **top to bottom**. Order matters. For example, a Tape Stop at the bottom also stops the snare fill above it.

- **Pink checkbox**: turns a move on or off without deleting it.
- **Drag a row** (grab it by the dots on the left) to change the order.
- **Drop-down arrow** on the right of a row (or right-click): pick the move's variation, move it up or down, duplicate it, randomize it, bypass it, lock it so ROLL keeps it, or delete it.
- **Click a row** to select it. The effect cards then edit that move.
- **+ ADD MOVE** adds any move to the bottom of the stack. **DUPLICATE** and **DELETE** act on the selected row.

**Curves.** Moves that build over time (pitch rise, filter sweep, reverb wash, riser, rising pump, snare fill/roll, hat roll, 808 slide/swell) have a **Curve** in their drop-down menu: **Auto** (the move's own shape), **Linear**, **Ease In** (slow start, fast finish), **Ease Out**, **S-Curve**, **Late Rush** (almost everything in the last moments) or **Steps**. Pick **Custom - Draw It...** to draw your own curve with the mouse (presets in the editor give you a starting point; **Done** or Esc closes it). The TIMELINE draws each move's curve inside its lane.

**Lengths in beats or seconds.** Any move with a **Length** (or Time / Tail) box can be set in **seconds** instead of note values: click the box and pick from the **SECONDS** list at the bottom (0.25 to 16 seconds). A length in seconds stays the same whatever the tempo, which is handy for tempo-free intros, ambient builds or a riser that must last exactly 4 seconds. Pick a note value again to go back to beats. Rates (Chops, Stutter, Pump and the echo time) always stay locked to the beat.

You can use the same move more than once. For example, two filters, or a short reverse plus a long one.

# The Timeline

Click the **TIMELINE** tab above the waveform to see **one colored lane per move**, in the move's card color. The view zooms to the build zone. Each lane shows when that move happens.

- A **dashed, see-through lane** is on **auto**: the move uses its natural spot (a Tape Stop over the last 1/2 bar, a filter sweep over the whole build, and so on).
- **Drag a lane** to move it, or **drag its left or right edge** to change where it starts and ends. It turns solid, and the move now works exactly inside that range. For example, stutter only the second bar, put the riser on the last bar, or land the Impact a beat after the drop. Lanes snap to the grid; hold **Shift** for free movement.
- **Double-click a lane** (or choose **Reset Timing (Auto)** from the move's drop-down in the stack) to put it back on auto. Picking a new length on the move's card also puts it back on auto.
- Timed moves show a **TIMED** tag in the stack. Clicking a lane selects that move, so its card is ready to tweak.
- **Click an empty spot** in the lanes (or on the waveform or bar numbers) to put the playhead there.
- The move names are big enough to read. With more moves than fit, **scroll** the lanes with the mouse wheel (the bottom right says, for example, **1-5 of 6**).
- Timing is stored relative to the drop, so moving the drop takes your timed moves with it. It's saved in presets and in your project.

## The Tension macro

**Tension** brings several moves in together, like one big "build it up" knob.

- **Link moves to it:** open a move's drop-down in the stack and choose **Link to Tension** (linked moves show a yellow **TENSION** badge), or click the yellow **TENSION** lane at the top of the TIMELINE and choose **Link All Moves**.
- **The tension curve** (drawn in the TENSION lane) sets how linked moves come in across the build: pick a shape from the lane's menu, or **Custom - Draw It...**.
- **The Tension knob** sets how much of the linked moves you hear, live: drag the TENSION lane up or down, or **automate the "Tension" parameter in Cubase** to ride the whole build with one lane. At 0% the linked moves are gone; at 100% they're fully in. (**Build Amount** still blends the whole thing against your original audio.)

# Drop Moves & Effects (the Cards)

Each card controls one kind of move. The **green power button** turns that move on or off; if the move isn't in the stack yet, it gets added. Dimmed cards are off. **Click a card's title** for its variations and to add or remove it. Knobs: drag up and down (hold **Shift** for fine control), double-click to reset, or use the mouse wheel. Click a value box (like **1/2** or **–12**) for a list, or scroll over it.

## Reverse

Plays audio backwards into the drop. **Knob = Mix**, **Length** = how much of the end of the zone is reversed. Variations: **Into The Drop** (the end of the build backwards), **Pre-verse** (the drop's own downbeat played backwards just before it hits, the classic swell; needs audio after the drop), **Whole Zone**.

## Chops

Cuts the build up rhythmically. **Knob = Depth**, **Rate** = chop size. Variations: **Gate** (on/off chopping), **Shuffle** (rearranges slices within each bar), **Tremolo** (smooth pulsing). You can also draw your own step pattern (see below).

## Stutter

Repeats a tiny slice of audio, like a DJ stutter. **Knob = Span** (how much of the end of the zone stutters, from 1 beat up to 4 bars), **Rate** = slice size. Variations: **Repeat**, **Accelerate** (the repeats get faster and faster into the drop), **Beat Repeat** (each beat stutters its own first slice).

## Step patterns (Chops and Stutter)

Chops and Stutter normally follow their own rhythm. To program your own, open the move's drop-down in the stack (or click the card's title) and pick **Step Pattern - Draw It...**. A 16-step grid opens over the cards:

- **Click** a step to turn it on or off. **Drag** across steps to paint them.
- Each step is one **Rate** long (1/16 by default, so 16 steps = one bar). The title shows how long the whole pattern is. It lines up with your song's bars and repeats.
- **Chops**: on steps play and off steps are cut (Depth sets how much). Steps next to each other stay open, so you can program long and short gates. In **Tremolo**, each on step swells. In **Shuffle**, only the on steps get swapped for other slices.
- **Stutter**: on steps stutter and off steps play your track as it was, so you can program rhythmic repeats like "stutter, play, stutter, stutter".
- The chips along the bottom give you starting points: **All On**, **Every Other**, **Offbeats**, **Tresillo** (3+3+2), **Gallop**, **Build** (sparse to dense), **Random** and **Clear**. **Done** or Esc closes the grid.

A green **STEPS** badge marks a move that uses a pattern, and the TIMELINE shows its steps in the lane. Pick **Built-In Rhythm (No Pattern)** to go back. Patterns are saved in presets and with your project.

## Pitch

Bends the pitch of the build without changing its timing, using a studio-grade spectral pitch shifter. **Semitones** = where the pitch ends up (for example –12 is an octave dive, +12 an octave riser). **Knob = Curve** (low = steady glide, high = most of the bend happens right at the end). Variations: **Ramp**, **Static**.

## Tape Stop

The classic slow-down. **Time** = how long the stop takes, **Knob = Brake** (how hard it slams). Variations: **Stop**, **Spin-Up** (starts from nothing and speeds up into the drop).

## Filters

Sweeps a filter across the build. **Cutoff** = where the sweep ends, **Res** = resonance. Variations: **LP Sweep** (muffles down, the classic), **HP Sweep** (thins out the low end, great before a big bass drop), **BP Sweep**, **LP Static**, **HP Static**.

## Drum Moves

Uses the **snare found in your audio**. **FILL** plays it in 1/4s, then 1/8s, 1/16s and 1/32s into the drop. **GATE** chops the build in time with the drum hits found in your audio. **ROLL** plays a steady 1/16 snare roll that gets louder and higher.

## 808 Detect

Finds the 808/kick in your audio (the meter shows how sure it is) and adds an **808 slide** tuned to it at the end of the build. **SENS** = detection sensitivity. Variations (card title or stack drop-down): **Slide Down**, **Slide Up**, **Sub Swell**.

## Hat Detect

Finds the hi-hats in your audio and **rolls** them into the drop. **SENS** = detection sensitivity. Variations: **Roll** (1/16 then triplets then 1/32), **Triplet Roll**, **Open Hats** (off-beat open hats).

## Atmos Reverb

Seven big atmospheric reverbs that swell up across the build: **Hall, Cathedral, Shimmer, Cloud, Plate, Deep Space** and **Reverse Swell**. **Size** = how big and long, **Mix** = how loud the wash gets. Click the card title to choose the reverb.

# Build & Drop Moves (Page 2)

Click **BUILD & DROP** in the title bar of the cards panel to flip to the second page of cards (**MAIN MOVES** flips back). Selecting a move in the stack also flips to its page. These are the classic tools producers reach for in almost every build. Each card has a **TYPE** box for its variation and a length or rate box; click either for a list, or scroll over them.

## Noise Riser

White noise that sweeps up into the drop. **Level** sets how loud it gets, **Length** sets how long it rises. Types: **Noise Sweep**, **Uplifter** (noise plus a rising synth tone) and **Snare Wash** (1/16 noise bursts that blur into a wall of noise).

## Reverse Crash

A crash cymbal played backwards, so it swells right into the downbeat. Types: **Crash**, **Splash** (short and bright) and **Dark Wash**.

## Sidechain Pump

Ducks the build in time with the beat, like a kick-triggered sidechain compressor. **Depth** sets how hard it ducks, **Rate** sets how often. Types: **Smooth**, **Hard**, **Rising** (starts gentle and gets deeper toward the drop) and **Follow Kick**, which ducks every time your own kick or 808 hits (found by Detection), so the pump breathes with the real groove instead of a fixed grid. With Follow Kick, **Rate** sets how long it takes to recover.

## Drop Gap

The breath right before the drop hits. **Length** sets how long (one beat is the classic), **Depth** sets how much. Types: **Silence**, **Low-pass** and **High-pass**. Risers and other added sounds keep playing through the gap.

## Impact

A hit plus a crash on the **downbeat of the drop**. **Tail** sets how long it rings. Types: **Hit + Crash**, **Hit Only** and **Crash + Downlifter** (a noise sweep falling away from the drop).

## Sub Boom

A deep sub drop on the downbeat. Types: **Deep**, **Punchy** and **Long Dive**.

**Impact** and **Sub Boom** play after the drop. If your audio ends right at the drop, Koolaid Man adds a tail (rounded up to whole bars) so you still hear them, and the export includes it.

**Vocal on the downbeat?** On a loud mix, a hit on top of the song can go over the limit, so Koolaid Man turns the whole mix down for a moment under it. That's punchy on a drop into a beat, but it pulls a vocal that starts on the downbeat down too. Right-click the Impact (or Sub Boom) in the moves stack and choose **Keep the Song at Full Volume (Hits Sit Under It)**: the music ducks under the hits instead (its 808 and kick, its wide parts and its top end, down to -12 dB) while the vocal keeps its level: the middle of the stereo picture from 150 Hz to 7 kHz, where a lead vocal sits, dips by only about 1 dB, which you won't hear as the vocal getting quieter. The hits sit under the vocal at a steady level; on a very loud mix they're softer than usual, but with the beat out of their way you hear them. It's set for every hit after that transition's drop at once, and the stack says **Song on Top**.

## Your own samples

Got a riser, crash or impact you love? **Noise Riser**, **Reverse Crash**, **Impact** and **Sub Boom** can play **your own sample** instead of the built-in sound:

- **Drag an audio file** (WAV, AIFF, FLAC, MP3 or OGG, up to 30 seconds) **onto the card**, or
- click the card's title (or the move's drop-down in the stack) and pick **Use Your Own Sample...**.

Koolaid Man lines it up for you:

- **Riser**: trimmed of silence and placed so it **ends right on the drop**. If it's longer than **Length**, only its end plays (with a smooth fade-in).
- **Reverse Crash**: played **backwards**, so the crash's hit lands on the drop. Give it a normal crash; Koolaid Man reverses it.
- **Impact / Sub Boom**: the attack lands **exactly on the downbeat** of the drop. **Tail / Length** cuts it off (with a fade) if it's longer.

**Level** works as usual, and the sample is matched to your track's loudness so it sits in the mix. The card's TYPE box shows **★ and the sample's name**. Pick **Built-In Sound** (or any built-in type) to go back.

Your samples are **saved inside your project**, so the session still opens on another computer or after you move the file. Presets remember the file's location and load it again when you use the preset.

# FX Moves (Page 3)

Click **FX MOVES** in the title bar of the cards panel for the third page of cards. These are the mix moves engineers use to make a drop feel bigger: echo throws, crunch, motion, width and turntable tricks. Each card works like the other pages: the **power button** switches it on (adding it to the stack), **TYPE** picks the variation and the second box sets the length (or the echo time).

## Delay Throw

Tempo-synced echoes that bounce left and right. **Time** sets the echo time (1/8, 1/4 and so on), **Feedback** sets how long the echoes last. Types:

- **Throw**: the classic. The first beat of the last bar goes into the delay, then the track drops out and only the echoes carry you into the drop.
- **Ping-Pong Build**: more and more of the build is fed into ping-pong echoes as the drop gets closer.
- **Tape Echo**: the same idea, but each repeat gets darker and a little saturated, with a bit of tape wobble.

## Bitcrush

Crushes the audio harder and harder into the drop. **Crush** sets how far it goes. Types: **Bit Ramp** (fewer and fewer bits, down to a gritty 2-bit fizz), **Downsample** (the sample rate drops until it sounds like an old sampler) and **Full Crush** (both, plus some drive).

## Phaser

- **Barber-Pole Rise**: a phaser whose notches glide **up forever**. As one leaves the top, a new one enters at the bottom, so the build sounds like it keeps rising without ever resetting. It speeds up as the drop gets closer.
- **Phaser Sweep**: a classic six-stage phaser, sweeping faster and faster.
- **Flanger**: a jet-plane flanger, sweeping faster and faster.

**Depth** sets how strong it is.

## Stereo Width

- **Collapse To Mono**: squeezes the build down to mono, so when the drop hits at full width it feels huge. This is one of the most effective drop tricks there is.
- **Widen Out**: makes the build wider and wider. Your bass stays in the middle, and the level is kept steady.
- **Mono Snap**: switches to mono for the last stretch (set by Length).

**Amount** sets how far it goes.

## Vinyl Scratch

Turntable moves on the end of the build. **Speed** changes each one:

- **Baby Scratch**: quick forward-and-back scratches on the downbeat of that stretch, locked to the beat. Higher speed = faster scratches (1/8 up to 1/32).
- **Rewind**: the DJ grabs the record and spins it backwards into the drop. Higher speed = a faster spin.
- **Brake**: the turntable's power is cut and the record slows to a stop, with a little needle crackle. Higher speed = it stops sooner, leaving a silent beat before the drop.

## Pre-Verb

The **drop's own first hit**, played through a big reverb and then backwards, so it swells up and sucks right into the drop. Because it's made from your drop, it always fits the song. Types: **Downbeat** (the first beat of the drop), **Drop Bar** (the drop's whole first bar, a softer, bigger swell) and **Snare** (the snare found by Detection). **Level** sets how loud it gets, **Length** sets how long it swells. If your audio ends right at the drop, it uses the last downbeat of the build instead.

# Transitions

A song isn't one drop. Koolaid Man can put a **transition** on any change between two parts of your song, as many as you like, and render them all into one take.

Every transition has three parts:

- **OUT** (pink): the end of the old part. Most moves work here.
- **The seam** (white line): the bar line where the new part starts. A drop is a seam.
- **IN** (cyan): the start of the new part. Moves that play "after the seam" work here, full strength at the seam and easing out by the end of IN.

And a **kind**:

- **UP (build into)**: into a drop or chorus. This is the build zone you already know.
- **DOWN (break out)**: out of a drop into a breakdown or verse.
- **SWITCH (same energy)**: verse to hook, a beat switch, anything at the same level.

## The TRANSITIONS tab

Click **TRANSITIONS** next to TIMELINE. You see the whole song:

- **The section map** (the coloured strip): Koolaid Man listens to how the sound, harmony, loudness, low end and drums change from bar to bar and splits your song into its parts: INTRO, VERSE, BUILD, DROP, BREAK, OUTRO. It works from the audio (a plug-in can't read Cubase's markers), so check it:
  - **Click a line** between two parts to put a transition there. The kind the energy change suggests comes first (into a drop = UP, out of one = DOWN, otherwise SWITCH).
  - **Drag a line** to move it. **Click a part** to say what it is: INTRO, VERSE, PRE-CHORUS, CHORUS, HOOK, BUILD, DROP, BRIDGE, BREAK, INTERLUDE, SOLO, OUTRO or PART. Or choose **Name It Yourself...** and type any name (VERSE 2, BEAT SWITCH, 136 SAMPLE). Your name shows on the strip and in the menus, and it's saved with the project. **Use The Label Again** goes back to the label. You can also split a part from the same menu.
  - CHORUS and HOOK count as high points, like DROP: a transition into one is suggested as UP and out of one as DOWN. A PRE-CHORUS works like a BUILD.
  - **AUTO MAP or MANUAL** (the SECTIONS button): AUTO MAP finds the parts for you. MANUAL is for drawing them yourself: it starts as one part (or as a copy of the auto map), and you **click the strip > Split** to add a line, then name each part. Your choice is saved with the project.
  - *Put a transition on every line* does them all at once. *Undo my changes* takes the map back to the audio's (or, in MANUAL, back to one part).
- **The song**, with every transition on it. Each one's tag says where it **starts** and where it **lands** (the drop), e.g. **UP 88.1 > 92.1**. The box in the control bar says the same for the one you're editing. **Click** one to edit it: its moves fill the moves stack and the cards, exactly like a drop. On the one you're editing, **drag** the handles under it: the pink one moves where OUT starts, the white one moves the whole transition, the cyan one sets how far IN reaches. Click an empty spot to put a transition there.
- **Zoom in** to work on transitions close together:
  - **Ctrl + mouse wheel** zooms around the mouse (pinch on a trackpad), or use the **+ / - / fit** buttons at the top right.
  - **Double-click a transition** to zoom straight to it. Double-click the bar numbers to see the whole song again.
  - Zoomed in, the **mouse wheel** or **dragging the bar numbers** scrolls. A thin bar under the song shows where you are in it. Beats get numbered (117.2, 117.3...), and the 16ths show when you zoom in further.
  - While the song plays, the view **follows the playhead**. Scroll away and it stays put until you come back.
- **Play from anywhere:** click the **bar numbers** above the song (or the transition you're editing) to put the playhead there, then press play. Outside what **PLAYBACK** plays, PLAYBACK switches to **FULL CLIP**.
- **Where am I?** The readout at the top right says where the playhead is (**PLAYING 117.2.3**, bar.beat.16th, or **PLAY FROM** when stopped) and where the mouse is (**MOUSE 117.1.1**). When you're zoomed in, it also says how many bars are on screen.
- **The control bar**:
  - **+ ADD TRANSITION**: on a section line, on every line, or click the song.
  - **< / >**: step through the transitions.
  - **KIND**: UP, DOWN or SWITCH. *Start over with its moves* also loads that kind's starting moves.
  - **IN**: how far into the new part the IN moves reach (none, a beat, half a bar, 1, 2 or 4 bars).
  - **TEMPLATES**: 51 ready-made transitions for trap, drill, hip-hop, R&B, pop, EDM, house, techno, bass, drum & bass, afrobeats, latin, lo-fi and rock (an UP, a DOWN and a SWITCH for each). Templates for the kind you're on come first. A template keeps where your seam is and brings its own OUT and IN lengths.
  - **COPY TO**: puts the transition you're editing on other transitions in one go: its kind, every move and its settings, and its OUT and IN lengths. Each copy stays on its own line and fits into the room it has. Choose:
    - **Every other VERSE > DROP transition**: every transition on the same kind of section line as this one (the names come from your section map).
    - **Every VERSE > DROP line, adding transitions where there are none**: the same, and lines of that kind without a transition get one.
    - **Every other transition in the song**, or **every section line in the song**.
    - **Just One...**: pick a single transition.

    Undo takes the whole copy back in one step. Copies are separate after that: change one and the others stay as they are. Use COPY TO again to update them.
  - **VARIATION**: the same moves with fresh settings. Keep pressing until it's right; locked moves stay as they are.
  - **DELETE**: removes the transition you're editing (a song keeps at least one).
  - **SONG SAVANT** (only when Song Savant is on this computer, or you have drops saved from it): bring in a song you made in Song Savant, or load the drops you made for one. See **Working away from home** below.

The **IN AT** and **DROP AT** boxes, the moves stack, the cards, A/B, undo and the Tension knob all work on the transition you're editing. The music view shows the other transitions dimmed and this one's IN part in cyan. Transitions can't overlap: one's OUT starts after the previous one's IN ends.

## Transition moves (page 4)

Click **TRANSITION** in the cards panel's title bar:

- **Downlifter**: falling filtered noise, a sub dropping two octaves (in your key), or both, right after the seam. The opposite of a riser. It takes your own sample too.
- **Filter Handoff**: the old part's low-pass closes before the seam while the new part opens up from a high-pass after it (or high-pass out / low-pass in). Give it an IN part.
- **Bass Swap**: a clean low-end handoff. *Kill Old Bass* eases the old part's bass out before the seam. *Late New Bass* holds the new part's bass back and lands it on the next beat. *Full Swap* does both. The knob sets the crossover (60 to 300 Hz). It's a zero-phase crossover, so everything above it is untouched.
- **Echo Out**: the music stops one division before the seam, and that last division echoes on (straight, ping-pong or tape) across the seam into the new part.
- **Reverse In**: the new part's first beat, played backwards, sucking into the seam (dry, a slow swell, or gated in 1/16s), with the old part ducking under it.
- **Drum Fill**: a fill across the last division, played with **your own drums** found by the detection: snare run, kick run, trap fill (triplet hats and snare flams) or tom fill (your snare tuned down the key's chord round the kit). With no drums found, it plays its own drums: a snare and kick tuned to your key, and real toms on the key's chord.
- **Half-Time**: the last division in half-time (the same pitch, studio-quality stretch), double-time, or a tape slow-down (an octave down, like a record slowing).
- **Stop-Time**: right before the seam everything drops out except one part: the low end, the top, the vocal (the centre's middle band) or just the drum hits.

**Filter, Pump, Bitcrush, Phaser, Width and Atmos** can also play on the IN side. Right-click the move in the stack and choose **Play on the IN Side**. A move on the IN side gets an IN part automatically.

## Song B: beat switch / next song

A transition can switch into a **second song or beat**. Open the **KIND** menu on the TRANSITIONS tab and choose **Load Song B**. Koolaid Man:

- **detects its tempo** and stretches it to your song's tempo with the same pitch. If it reads half or double, change it under *Its tempo*.
- **matches its loudness** to your song's (*Its level* adds an offset).
- shifts its **key** if you want: *Match the song's key*, or by hand in semitones.
- lands **the bar of B you choose** on the seam. Pick **Cut over on the seam**, or **Mix it in under the OUT part**: B's bars before the landing come in high-passed under the old song, so the low end changes right on the seam.

From the seam on, the song **is** song B: the transition's moves work across the switch (Reverse In plays B's first beat, Bass Swap hands over to B's bass) and SYNC TO SESSION plays it in your project. Song B is saved with the project. One limit: transitions themselves have to sit inside your own song's audio.

## Export and launch

- **EXPORT > THIS TRANSITION** writes just the transition you're editing: its OUT part, the seam, its IN part and anything ringing on after it, in whole bars. Drop it at the bar the button tells you. **THIS TRANSITION: STEMS** does the same as music + fx.
- **LAUNCH** (on the Live Pads page, MIDI note **E2**, or the **Launch Transition** parameter) plays the transition you're editing **from the next bar line** while your DAW runs, then hands back to your track. It's for performing, or for trying a transition on any part of your song.

# Pro FX Moves (Page 5)

Click **PRO FX** in the cards panel's title bar. These six moves work like all the others: they go in the moves stack, their card sets the mode, the knob and the length (the end of the build), and you can lock, stack and combine them.

**The vocal moves find your vocal by themselves.** Koolaid Man listens for the voice in the middle of your mix, lifts it out from the beat and works on just the vocal. No vocal stem needed. (It works best on a lead vocal in the centre, as most are.)

- **Vocal Throw**: your vocal at the end of the build is thrown into **echoes**, a big **plate reverb**, or **both**, and they ring on **over the drop** for two or three bars. Only the vocal goes in, so the beat stays clean and the drop still punches. The **AMOUNT** knob sets how long and how loud the throw rings.
- **Vocal Chop**: the strongest word of your vocal at the start of the move is cut up in time, **in place of** the vocal:
  - *Stutter*: 1/8s, then 1/16s, then 1/32s, speeding up into the drop.
  - *Scale Climb*: the word climbs up your key's scale to the octave.
  - *Glitch*: a pattern of rests, repeats, backwards and octave-down hits.
  - The **LEVEL** knob sets how loud the chops are.
- **Radio**: the build squeezed into a small speaker: *Radio*, *Telephone* (thinner and more distorted) or *Megaphone* (with a hollow horn). The full sound slams back in at the drop, which makes it hit even harder. **AMOUNT** sets how small the speaker gets.
- **Freeze**: the moment just before the move is held and stretched out into one smooth sound with no beat in it (the notes keep ringing, steady and in tune): *Hold* (steady), *Swell* (grows into the drop) or *Fade Out* (dies away to nothing before the drop). The bass is left out of it, so your drop's kick lands clean. **MIX** sets how much of the music the freeze replaces.
- **Drive**: warm saturation that grows through the build and cuts clean at the drop: *Tape* (soft and warm), *Tube* (rich, with a smooth top) or *Overdrive* (gritty, pushed mids). The sub stays clean. **DRIVE** sets how hard.
- **Key Resonator**: the music rings through tuned strings set to **your key's chord**, so the build starts to sing, then rings out over the drop: *Metallic*, *Strings* or *Glass* (high and shimmering). **LEVEL** sets how loud.

# Working away from home (Song Savant)

Make a song in **Song Savant** on your laptop, build its drops and transitions in Koolaid Man on the trip, then finish it at home with your real sounds. Song Savant and Koolaid Man work together like this (the **SONG SAVANT** button is at the end of the TRANSITIONS tab's control bar, and in the **DRAG IN AUDIO** menu):

## Sync to Song Savant (on the laptop)

1. In Song Savant, **SAVE SONG**. Song Savant writes the song for Koolaid Man (only when Koolaid Man is on that computer).
2. In Koolaid Man, click **SONG SAVANT > Sync to Song Savant** and pick the song. Koolaid Man brings in:
   - **the song** as Song Savant plays it (AUDIO 1) and **its drums on their own** (AUDIO 2),
   - **its tempo**, starting at bar 1,
   - **its sections** (the section map is Song Savant's: INTRO, VERSE, CHORUS...),
   - **a transition at every section change**, already the right way: into a chorus, hook or drop is **UP**, out of one is **DOWN**, otherwise it follows the energy (the same energy is a **SWITCH**).
   - The drum moves land on **Song Savant's own drum hits**, so nothing needs detecting.
3. Put your Song Savant parts in Cubase **at bar 1**, at the song's tempo. If Cubase's tempo isn't the song's, or the song doesn't start at bar 1, Koolaid Man says so plainly in yellow (top left of the TRANSITIONS tab, and in the SONG SAVANT menu).
4. Build your drops and transitions as usual. Delete the ones you don't want, change their kind, add more.

**Saving your project keeps the plan** for that song: which transitions, where, their moves, their timeline and settings. Never the audio. Each transition is tied to **its section change** (for example "the second VERSE > CHORUS"), not just a bar number. **SONG SAVANT > Save my drops now** does it straight away.

## The cloud (the CLOUD button)

With the **Grabber Audio Cloud** on, your plans go to the cloud and come down on your other computer. With it off, they stay on this computer. Nothing about the cloud happens until you turn it on. It's **one code for all your Grabber Audio apps** on a computer: turned on (or the code typed) in Song Savant, it's on in Koolaid Man too.

The **CLOUD** button is at the top right of Koolaid Man, under the window buttons. Its cloud is **yellow** when the cloud is off and **blue** when it's on. A **red dot** means something needs you (read the panel). Click it to open the CLOUD panel:

- **When it's off:**
  - **THIS IS MY HOME COMPUTER: TURN IT ON** turns it on and shows your code.
  - **THIS IS MY LAPTOP: I HAVE A CODE** lets you type the code your home computer shows, then **JOIN**.
- **When it's on**, the panel shows:
  - **This computer**: its name, and whether it's your home computer or your laptop.
  - **How the syncing is going**: "Up to date (synced 2 minutes ago)", changes waiting to go up, no internet, or a real problem in plain words.
  - **Drops**: how many transitions are in the cloud, and for how many songs.
  - **What goes up**: the transitions you make for Song Savant songs, each time you save your project.
  - **Your other computers**: their names, home or laptop, and when they were last seen.
- **SYNC NOW** sends and fetches straight away. A few seconds later it says **Synced just now**, or why it couldn't. For example: no internet, or "the cloud doesn't know this computer's code". If that one shows, compare **SHOW MY CODE** on both computers; if they differ, **TURN OFF HERE** and join again with the home computer's code.
- **SHOW MY CODE** shows your code. Keep it to yourself: it works like a password.
- **MAKE THIS MY LAPTOP / MAKE THIS MY HOME COMPUTER** switches what this computer is.
- **TURN OFF HERE** (click twice) stops syncing on this computer, in all your apps here. The cloud and this computer both keep everything.
- If the drops for a song were changed on **both computers** before they caught up, the panel asks which ones to keep.

The **SONG SAVANT** menu shows whether the cloud is on too: click that line to open the CLOUD panel.

## Load my Song Savant drops (at home)

1. Drag your Song Savant parts into Cubase **at bar 1** (same tempo).
2. Put Koolaid Man on the master, **before your mastering plug-ins**.
3. Click **SONG SAVANT > Load my Song Savant drops** and pick the song.
4. Koolaid Man places every transition on **its section change in Song Savant's current map of the song**. Added a verse at home? The transitions after it move with their section changes. A transition whose section change isn't in the song any more goes on the same bar as before (Koolaid Man tells you).
5. **FOLLOW MY MIX** goes on. **Play the song once** to hear your real sounds (until then Koolaid Man has Song Savant's sketch of the song as a stand-in), **then once more**: every transition is rebuilt on your real mix.

Expect a quick listen-and-tweak pass: moves sound different on real sounds, but the structure is done.

**Your own Impact, Sub Boom, Riser and Reverse Crash samples** are remembered by **their drive**, not its letter: on your SanDisk drive they're found whether Windows calls it E: or D:. If a sample isn't there (the drive isn't plugged in), the built-in sound plays instead and Koolaid Man tells you.

# Live Pads (Page 6)

Click **LIVE PADS** in the cards panel's title bar. These sixteen pads are **real-time** drop moves. You perform them on top of your track while your DAW plays, instead of rendering them into the build. Everything locks to your session's tempo.

What each pad does while you hold it. The top row (MIDI C1 to G1):

- **STUTTER** (C1): Repeats the note you're in, locked to the beat (a 1/8 note, or the length on the STUTTER knob).
- **ROLL** (C#1): A stutter that rolls twice as fast every beat you hold it (it starts at the ROLL knob's length).
- **FILTER** (D1): Low-pass sweep down over 2 bars; opens back up when you let go.
- **RISER** (D#1): High-pass sweep up plus a rising noise riser.
- **TAPE STOP** (E1): The tape slows to a stop over one beat; let go to bring the track back.
- **ECHO OUT** (F1): Throws that moment into dotted-1/8 ping-pong echoes and drops the track out under them.
- **WASH** (F#1): A huge reverb swells up, then rings out when you let go.
- **CUT** (G1): Silence (the breath before the drop). Echo and reverb tails keep ringing through it.

The bottom row (MIDI G#1 to D#2):

- **REVERSE** (G#1): Plays the track backwards from the moment you press. Let go and it's straight back in time.
- **BACKSPIN** (A1): A DJ backspin: the record is flicked backwards and spins down to a stop. Let go to drop the track back in.
- **BITCRUSH** (A#1): Crushes the sound to fewer bits and a lower sample rate, for a gritty, lo-fi sound.
- **PITCH DOWN** (B1): Dives the pitch down (an octave, or what the PITCH knob says) while the tempo stays the same.
- **GATE** (C2): Chops the sound on and off in time: 1/8, 1/16 or 1/32 notes (the GATE knob).
- **FLANGER** (C#2): A jet-plane flanger sweeping once a bar.
- **FREEZE** (D2): Holds the moment you press and stretches it out into one smooth sound, with no beat in it. The notes keep ringing, steady and in tune; the bass is left out, so the drop hits harder when you let go.
- **RADIO** (D#2): Squeezes the track into a small, crunchy radio speaker, at the same loudness.

Pads can be combined. For example, hold **WASH** for a bar, then hit **CUT** right before the drop: the reverb tail rings into the silence.

## The knobs

Under the pads are eight knobs that set how the pads sound. **Drag** a knob up or down (or use the mouse wheel), and **double-click** it to put it back to its normal setting.

- **STUTTER** and **ROLL**: the length of the repeated slice, **1/4, 1/8 or 1/16** note.
- **FILTER**: how far FILTER sweeps down (and how far RISER's filter goes up).
- **ECHO**: how long ECHO OUT's echoes ring on.
- **WASH**: how big and long WASH's reverb is.
- **CRUSH**: how crushed BITCRUSH sounds.
- **PITCH**: how far PITCH DOWN dives: from 2 semitones to a full octave.
- **GATE**: how fast GATE chops: 1/8, 1/16 or 1/32 note.

**The knobs on your MIDI keyboard turn them too.** They're already set up for an **Arturia MiniLab 3**: its eight knobs, left to right, turn these eight. The little pill under each knob shows which keyboard knob turns it (CC 74 and so on). On another keyboard, or if a knob doesn't move anything, teach it (it takes two seconds):

To use a different keyboard knob: **click the pill** (it blinks **TURN ONE**), then turn the knob you want on your keyboard. Done. Click it again to cancel. **Right-click** the pill to put it back to its Arturia knob or to unhook it. Each keyboard knob turns one of them, and your choices are saved with the project. The knobs are parameters too (**Live Stutter Length** and so on), so you can automate them.

## Three ways to play them

- **Click and hold** a pad on screen.
- **MIDI notes C1 to D#2** (notes 36 to 51). On an Arturia keyboard, **pad bank A** plays the top row and **pad bank B** plays the bottom row. (E2 is **LAUNCH**: see Transitions.) Velocity sets how hard the pad hits. In Cubase: add a MIDI track and set its **output** to **Koolaid Man** (it shows up in the MIDI output list once Koolaid Man is on an audio track). Draw notes on the grid for perfectly timed gestures, or play them from your keyboard with the track record-enabled.
- **Automation**: each pad is also a parameter (**Live Stutter**, **Live Reverse**, and so on). Draw them in an automation lane. If you click the on-screen pads with the track's automation in **Write** mode, Cubase records your performance as automation.

## Keeping the result

Live pads change the audio coming out of the plug-in as it plays, so use your DAW to print it: in Cubase, **Render in Place** the track (or **Export > Audio Mixdown**). When no pad is held, Koolaid Man passes your audio through untouched.

# Detection

Koolaid Man listens to your audio (or to AUDIO 2, if you loaded a stem) and finds the **snare**, the **808/kick** and the **hi-hats**. Their exact hits are used by Drum Moves, 808 Detect and Hat Detect.

- A **green check** means it was found. **(Synth)** means it wasn't, so that move uses a built-in sound instead.
- **ANALYZE DRUMS** runs the detection again. It also runs automatically whenever the audio changes.
- If something isn't found, turn up **SENS** on the 808 or Hat card, or load a drum stem into AUDIO 2.
- **KEY** (top right of the Detection panel) shows your song's key. Every sound Koolaid Man makes itself is tuned to it:
  - **Impact**: the punch and sub land on your root; the body rings on the key's chord.
  - **Crashes** (Impact and Reverse Crash): the cymbal's bell rings the chord, and its metal rings on notes of the scale.
  - **Risers**: the noise sweep sings the chord as it climbs. The Uplifter is a chord that rises two octaves onto the root. Snare Wash steps up the chord bar by bar.
  - **Sub Boom, Downlifter and backup 808**: they start and land on the root.
  - **Drum fills and rolls**: they climb the chord instead of sliding off-key. When your track has no drums to borrow, the stand-in snare, kick and toms are tuned to the key too.
- When no key is found (or tuning is **Off**), those sounds use neutral tunings that don't push a key of their own.
- Click **KEY** to pick the key by hand, go back to **Auto**, or turn tuning **Off**. Your own detected 808 always keeps its real pitch.
  - Auto listens to the chords and to the note the bass / 808 keeps landing on, which is usually the home key. So an A minor beat with a strong E chord or an F# in it still reads as A minor, not E minor.
  - A minor and C major (any minor key and its "relative" major) use exactly the same notes. A song that moves between Am, C and G can honestly read either way, and Auto goes with whichever the bass and the notes lean to. If it shows the other one, click **KEY**: the one with the same notes is right under **Auto**, one click. Your choice is saved with the project.
- Click the **AUDIO 2** tab to see where each hit was found (pink = snare, yellow = 808, cyan = hats).

# ROLL and Presets

**ROLL** (or **INSTANT IDEA**, or the **2 BUILD THE DROP** banner) builds a brand new stack of moves: a couple of moves that shape the build, sometimes an 808, and a move into the drop. Keep rolling until something hits, then tweak it.

## Roll styles

**Right-click ROLL** (or INSTANT IDEA) to pick a style: **Any**, **Trap**, **Drill**, **Hip-Hop**, **EDM**, **House**, **Bass**, **Pop** or **Chill**. Picking a style rolls straight away, and every ROLL after that uses it until you change it. You can also set it under **ROLL Style** in the gear menu. Each style leans on the moves that genre is known for:

- **Trap**: 808 slides, hat rolls, snare rolls and a silent gap before the drop.
- **Drill**: triplet hats, sliding 808s, chops and gaps.
- **Hip-Hop**: filter dips, tape stops, reverses and gentle chops.
- **EDM**: snare builds, risers, pitch going up and big impacts.
- **House**: filter sweeps, sidechain pumping and crash swells.
- **Bass**: speeding-up stutters, pitch dives, gaps and sub booms.
- **Pop**: shimmer and cloud reverbs, chopped lifts and crash swells.
- **Chill**: muffled filters, reverb washes and slow tape stops.

Rolls are named after their style (for example "Trap Roll #4821"). The style is saved with your project.

## Locking moves

Found a move you love but want to keep rolling the rest? Open the row's drop-down and pick **Lock (Keep on ROLL)**. A pink **padlock** appears on the row. ROLL keeps locked moves exactly as they are (settings, curve, timing and all) and only rolls new moves around them. It never adds a second move of a type you've locked. Pick the menu item again to unlock it.

## Presets

- **Click the preset name** or **BROWSE** to open the list. Factory presets are grouped by genre: **Classic** (the originals) plus six each for **Trap**, **Drill**, **Hip-Hop**, **EDM**, **House**, **Bass**, **Pop** and **Chill**. Your own presets are listed underneath under **YOUR PRESETS**.
- The **arrow buttons** either side of the preset name step through every preset in order.
- **SAVE** overwrites your current preset (or works like Save As for factory presets and rolls). **SAVE AS** saves a new one.
- A **\*** after the name means you've changed something since loading it.
- Presets store the moves stack only, not the audio. Your own presets live in **Documents/Koolaid Man/Presets**.

Your whole session (audio, zone, moves and settings) is saved with your DAW project automatically.

# Undo, A/B and Build Amount

## Undo and Redo

The two arrow buttons at the right of the **MOVES STACK** title bar undo and redo your changes to the moves, their timing and the build zone. A knob drag counts as one step, so you don't have to click undo fifty times.

## A/B compare

The **A** and **B** buttons next to the TIMELINE tab hold two completely separate versions of your drop. Click **B** to start a second version (it starts as a copy of A), change whatever you like, then flip between **A** and **B** while it plays to hear which hits harder. **COPY TO B** (or **COPY TO A**) copies the version you're on into the other slot. Both versions are saved with your project.

## Build Amount (automate it!)

**Build Amount** is a parameter you can automate in your DAW (in Cubase, show the track's automation and pick Build Amount). At **100%** you hear the full drop; at **0%** you hear your original audio. In between, it blends smoothly, live while it plays. Ride it to bring the build in gradually or to pull it back in places. Exports use the current Build Amount.

# Previewing

## Local preview (no DAW needed)

The buttons under the waveform, left to right: **Play/Pause**, **Stop** (and back to the start), **Loop**, **Back to start**, and **Jump** (to one bar before the drop).

**PLAYBACK** chooses what plays: **PRE-DROP** (just the build zone), **FULL CLIP** (the whole song), **INTO THE DROP** (a bar before the zone through two bars after the drop) or **ORIGINAL (A/B)** (the untouched audio, for comparing). **Loop** in the same list repeats it. Click on the song to play from that spot (outside what PLAYBACK plays, it switches to FULL CLIP).

## In sync with your session

When **SYNC TO SESSION** / **PREVIEW (IN SYNC)** is lit and your DAW is playing, Koolaid Man plays the finished drop **at the exact bars** where the audio sits in your project, sample-accurate, and replaces the track's own audio there. Only the transitions themselves are replaced (each from the start of its build to the end of its tails, and song B from where it comes in): everywhere else, even with a whole song loaded, your DAW's own audio plays straight through, so muting, soloing and mix changes work as usual. The playhead turns yellow while it's following the DAW.

- Want to hear it on top of the original instead? **Gear menu > In-Sync Preview > Layer On Top**.
- If the drop plays in the wrong place, check the clip's start bar (click the **BARS:** read-out).
- The **Preview Level** parameter (in your DAW's automation/parameter list) sets the preview volume.
- **Bouncing in your DAW** (Cubase's **Export > Audio Mixdown** or **Render in Place**) always prints your latest version: if you export straight after a change, Koolaid Man waits the fraction of a second it needs to finish the new render, instead of printing the old one.

## In a full project (lots of tracks)

Put Koolaid Man on a **group or bus that all the music runs through** (not on one instrument). Anything that doesn't pass through it keeps playing during the drop, so if some tracks go straight to the Stereo Out, put Koolaid Man in one of the **Stereo Out's** first insert slots instead (before any limiter), then capture again, capture the bars, build the drop, and then pick **one** of these. Don't do both, or you'll hear the music twice.

- **Easiest: let it play live.** Keep **SYNC TO SESSION** lit and don't drag anything back. While Cubase plays, Koolaid Man swaps the bus's audio for the finished drop in exactly those bars, and **Export > Audio Mixdown** prints it. Make sure every track you want replaced is routed into that bus.
- **Print it to a track.** Set EXPORT to **BUILD ZONE** and drag it into your project. Then turn **SYNC TO SESSION** off (or bypass Koolaid Man) and silence the original tracks for those bars: choose the **Range Selection** tool, drag across the build bars on all the other tracks, then **Edit > Range > Split** and **Edit > Mute**. Send the printed track straight to the Stereo Out, not through the bus with Koolaid Man on it. If the music sits on **group tracks** (common with song-mapping tools), you can't drop audio onto them or cut them with the Range tool. Put the printed file on a new audio track instead, and on the group feeding Koolaid Man automate **Mute** on for the zone's bars only (click the group's **W** button, play through the zone while switching Mute on and off, or draw it in the automation lane).

Tip: capture the whole build plus one bar after the drop (for example bars 1 to 6 for a drop at bar 5). That gives the zone room to be a few bars long, and moves like Impact, Pre-Verb and Pre-verse can use the drop itself.

# Exporting (Drag Back To DAW)

**Drag EXPORT / DRAG TO DAW** (or the **4** banner) and drop it onto an audio track in your project. The plug-in tells you which bar to drop it on (also shown in the button's tooltip). The file starts exactly on that bar line, so with snap on it lands right on the grid.

**Click** the button instead to just save the file. Every export is saved in **Documents/Koolaid Man/Exports** (open it from **Gear menu > Open Export Folder**).

## What to export

- **FULL CLIP**: the whole audio with the new drop. Drop it at the clip's start bar.
- **BUILD ZONE**: just the build, starting at the zone's start.
- **ZONE + DROP**: from the start of the build to the end of the audio.
- **FX LAYER**: only the added sounds, to layer on top of your original.
- **STEMS: MUSIC + FX**: two files at once, the processed music and the added sounds, so you can mix them separately. Drag the button and both come along.
- **THIS TRANSITION** and **THIS TRANSITION: STEMS**: just the transition you're editing (OUT, seam, IN, and anything ringing on), in whole bars. See **Transitions**.

**Formats:** WAV 16-bit, WAV 24-bit, WAV 32-bit float or AIFF 24-bit, at your project's sample rate. 16-bit exports get proper **TPDF dither with noise shaping**, so quiet tails don't turn grainy.

**Levels are handled for you.** Everything a move adds (808s, drum hits, reverb) is matched to your track's own level, no beat of the build can jump more than about 3.5 dB above your original audio, and a **true-peak limiter** keeps the build under -1 dBTP (or under your track's own peak if it's already mastered hotter). The rest of your audio is never touched. After placing the export, bypass or remove Koolaid Man on the track (or turn SYNC TO SESSION off) so you don't hear the preview on top.

# Settings (Gear Menu)

- **Manual (How To Use)**: opens this manual. You can also click the small **KOOLAID MAN** label next to PRESET.
- **Clip Starts At Bar**: where the audio sits in your project.
- **Zone Snap**: bar, beat or 1/16.
- **In-Sync Preview**: replace the track's audio, or layer on top of it.
- **Window Size**: 50% to 125%. You can also drag the window's corner.
- **Theme**: Dark or Light. Clicking the Koolaid Man mascot does the same. Remembered for all your projects.
- **ROLL Style**: which genre ROLL builds for (same as right-clicking ROLL).
- **Open Export Folder / Open Presets Folder**.
- **Clear AUDIO 1 / AUDIO 2**.

# Troubleshooting

## The plug-in doesn't show up in Cubase

Make sure the whole **Koolaid Man.vst3** folder is in **C:\\Program Files\\Common Files\\VST3** (Mac: ~/Library/Audio/Plug-Ins/VST3), then rescan with **Studio > VST Plug-in Manager**. Look under **Tools**.

## I hear nothing when I press play in Cubase

Check that **SYNC TO SESSION** is lit, that the playhead is inside the bars shown in **BARS:**, and that the clip start bar is right. Outside the clip, the track just plays normally.

## The bars don't line up with the music

The tempo or time signature doesn't match the audio. Keep **SYNC** on (so it follows Cubase), or turn it off and set the tempo of the file by hand.

## Dragging the export into Cubase doesn't work

Click **EXPORT** to save the file, then open **Gear menu > Open Export Folder** and drag the newest file from there into Cubase.

## Detection says (Synth)

The drum wasn't found clearly in a busy mix. Turn up **SENS**, press **ANALYZE DRUMS**, or load a drum stem into **AUDIO 2**. The moves still work with built-in sounds.

## The window is too big or too small

Use **Gear menu > Window Size**, or drag the bottom-right corner of the plug-in window.

## Cubase freezes or hangs

End Cubase in **Task Manager** (Mac: **Force Quit**). Then open **Documents\\Koolaid Man\\Logs** and send the file **Koolaid Man log.txt**. Koolaid Man writes down each step (loading, saving the project, opening and closing its window, being removed) before it starts, so the last line shows where it stopped. The log holds no audio, and nothing is written while the music plays.
