#include "Presets.h"

namespace km
{

namespace
{
    Move mk (MoveType t, std::function<void (Move&)> tweak = {})
    {
        Move m = defaultMove (t);
        if (tweak) tweak (m);
        return m;
    }
}

std::vector<Move> defaultTransitionMoves (TransitionKind k)
{
    using T = MoveType;
    switch (k)
    {
        case TransitionKind::Up:
            return factoryPresets().front().moves;
        case TransitionKind::Down:   // out of a drop: darken and echo away, then let the new section open up
            return {
                mk (T::Filter,     [] (Move& m) { m.mode = 0; m.knob = 0.5f; m.knob2 = 0.35f; }),
                mk (T::DelayThrow, [] (Move& m) { m.mode = 0; m.knob = 0.6f; }),
                mk (T::Filter,     [] (Move& m) { m.mode = 1; m.knob = 0.45f; m.knob2 = 0.3f; m.onIn = true; }) };
        case TransitionKind::Switch: // same energy: a quick flip on the bar line
            return {
                mk (T::Reverse, [] (Move& m) { m.division = 4; m.knob = 0.8f; }),
                mk (T::Gap,     [] (Move& m) { m.division = 2; }),
                mk (T::Impact,  [] (Move& m) { m.mode = 1; m.knob = 0.5f; }) };
    }
    return {};
}

const juce::StringArray& transitionGenres()
{
    static const juce::StringArray g { "Trap", "Drill", "Hip-Hop", "R&B", "Pop", "EDM", "House", "Techno", "Bass", "Drum & Bass",
                                       "Afrobeats", "Latin", "Lo-Fi", "Rock" };
    return g;
}

const std::vector<TransitionTemplate>& transitionTemplates()
{
    using T = MoveType;
    using K = TransitionKind;
    using M = Move&;
    static const std::vector<TransitionTemplate> list = []
    {
        std::vector<TransitionTemplate> v;
        auto add = [&] (const char* name, const char* genre, K kind, double outBars, double inBars, const char* desc, std::vector<Move> mv)
        {
            TransitionTemplate t;
            t.name = name; t.genre = genre; t.kind = kind; t.outBars = outBars; t.inBars = inBars; t.description = desc;
            t.moves = std::move (mv);
            v.push_back (std::move (t));
        };
        auto in = [] (Move m) { m.onIn = true; return m; };

        // TRAP
        add ("Trap Rise", "Trap", K::Up, 4, 0, "Hat rolls, a trap fill and a noise sweep, a breath, then the hit", {
            mk (T::Hats, [] (M m) { m.mode = 1; m.knob = 0.65f; }),
            mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.45f; m.knob2 = 0.4f; }),
            mk (T::Riser, [] (M m) { m.mode = 0; m.division = 7; m.knob = 0.55f; }),
            mk (T::DrumFill, [] (M m) { m.mode = 2; m.division = 5; m.knob = 0.8f; }),
            mk (T::Gap, [] (M m) { m.division = 3; m.knob = 1.0f; }),
            mk (T::Impact, [] (M m) { m.mode = 1; m.knob = 0.6f; }),
            mk (T::Boom, [] (M m) { m.mode = 0; m.knob = 0.7f; }) });
        add ("808 Slide In", "Trap", K::Up, 2, 0, "Only the low end is left as the 808 slides, then the beat slams back", {
            mk (T::StopTime, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.9f; }),
            mk (T::Bass808, [] (M m) { m.mode = 0; m.knob = 0.9f; }),
            mk (T::ReverseIn, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.6f; }),
            mk (T::Boom, [] (M m) { m.mode = 1; m.knob = 0.75f; }) });
        add ("Half-Time Hit", "Trap", K::Up, 2, 0, "The last bar drops to half-time and an octave down, then the drop", {
            mk (T::HalfTime, [] (M m) { m.mode = 0; m.division = 6; m.knob = 1.0f; }),
            mk (T::Filter, [] (M m) { m.mode = 0; m.knob = 0.55f; m.knob2 = 0.45f; }),
            mk (T::Gap, [] (M m) { m.division = 3; m.knob = 1.0f; }),
            mk (T::Impact, [] (M m) { m.mode = 0; m.knob = 0.65f; }) });
        add ("Trap Break Down", "Trap", K::Down, 1, 2, "The beat echoes out, the new part opens up from thin, a sub drops away", {
            mk (T::EchoOut, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.6f; }),
            mk (T::FilterHandoff, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.55f; }),
            mk (T::Downlifter, [] (M m) { m.mode = 1; m.division = 7; m.knob = 0.55f; }) });
        add ("Beat Switch Stop", "Trap", K::Switch, 1, 1, "Everything but the vocal cuts out, then the new beat lands with its bass a beat late", {
            mk (T::StopTime, [] (M m) { m.mode = 2; m.division = 5; m.knob = 1.0f; }),
            mk (T::TapeStop, [] (M m) { m.division = 4; m.knob = 0.5f; }),
            mk (T::Impact, [] (M m) { m.mode = 1; m.knob = 0.55f; }),
            mk (T::BassSwap, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.5f; }) });

        // DRILL
        add ("Drill Slide Up", "Drill", K::Up, 2, 0, "Triplet hats and a kick run into a long 808 dive", {
            mk (T::Hats, [] (M m) { m.mode = 1; m.knob = 0.6f; }),
            mk (T::DrumFill, [] (M m) { m.mode = 1; m.division = 5; m.knob = 0.75f; }),
            mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.4f; m.knob2 = 0.35f; }),
            mk (T::Gap, [] (M m) { m.division = 3; m.knob = 1.0f; }),
            mk (T::Boom, [] (M m) { m.mode = 2; m.knob = 0.8f; }) });
        add ("Drill Stop", "Drill", K::Down, 1, 1, "Only the drum hits are left, the last beat echoes, noise falls away", {
            mk (T::StopTime, [] (M m) { m.mode = 3; m.division = 5; m.knob = 1.0f; }),
            mk (T::EchoOut, [] (M m) { m.mode = 0; m.division = 4; m.knob = 0.55f; }),
            mk (T::Downlifter, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.5f; }) });
        add ("Drill Rewind Switch", "Drill", K::Switch, 1, 1, "A DJ rewind, the next beat reversed into the seam, a full bass swap", {
            mk (T::Scratch, [] (M m) { m.mode = 1; m.division = 5; m.knob = 0.6f; }),
            mk (T::ReverseIn, [] (M m) { m.mode = 0; m.division = 4; m.knob = 0.7f; }),
            mk (T::BassSwap, [] (M m) { m.mode = 2; m.division = 4; m.knob = 0.5f; }) });
        add ("Drill Tape Break", "Drill", K::Down, 1, 2, "A tape stop, then the new part rises out of a high-pass under a dark verb", {
            mk (T::TapeStop, [] (M m) { m.division = 5; m.knob = 0.55f; }),
            mk (T::FilterHandoff, [] (M m) { m.mode = 1; m.division = 6; m.knob = 0.5f; }),
            in (mk (T::Atmos, [] (M m) { m.mode = 5; m.knob = 0.55f; m.knob2 = 0.35f; })) });

        // EDM
        add ("Big Room Build", "EDM", K::Up, 8, 0, "Uplifter, snare fill, high-pass, mono squeeze, silence, then the full-width drop", {
            mk (T::DrumMoves, [] (M m) { m.mode = 0; m.knob = 0.85f; }),
            mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.5f; m.knob2 = 0.45f; }),
            mk (T::Width, [] (M m) { m.mode = 0; m.division = 8; m.knob = 0.9f; }),
            mk (T::Riser, [] (M m) { m.mode = 1; m.division = 8; m.knob = 0.6f; }),
            mk (T::Gap, [] (M m) { m.division = 4; m.knob = 1.0f; }),
            mk (T::Impact, [] (M m) { m.mode = 0; m.knob = 0.75f; }),
            mk (T::Boom, [] (M m) { m.mode = 1; m.knob = 0.7f; }) });
        add ("Festival Snare Roll", "EDM", K::Up, 4, 0, "A snare roll and an endless barber-pole rise into the crash", {
            mk (T::DrumMoves, [] (M m) { m.mode = 2; m.knob = 0.85f; }),
            mk (T::Phaser, [] (M m) { m.mode = 0; m.division = 8; m.knob = 0.65f; }),
            mk (T::Riser, [] (M m) { m.mode = 0; m.division = 7; m.knob = 0.55f; }),
            mk (T::Gap, [] (M m) { m.division = 3; m.knob = 1.0f; }),
            mk (T::Impact, [] (M m) { m.mode = 0; m.knob = 0.7f; }) });
        add ("Drop-Out Wash", "EDM", K::Down, 2, 4, "The drop darkens, the breakdown blooms out of a cathedral wash", {
            mk (T::FilterHandoff, [] (M m) { m.mode = 0; m.division = 7; m.knob = 0.6f; }),
            mk (T::DelayThrow, [] (M m) { m.mode = 0; m.division = 4; m.knob = 0.6f; }),
            in (mk (T::Atmos, [] (M m) { m.mode = 1; m.knob = 0.7f; m.knob2 = 0.5f; })),
            mk (T::Downlifter, [] (M m) { m.mode = 2; m.division = 7; m.knob = 0.55f; }) });
        add ("Filter Switch", "EDM", K::Switch, 2, 2, "High-pass out, low-pass in, the bass handed over on the bar", {
            mk (T::FilterHandoff, [] (M m) { m.mode = 1; m.division = 6; m.knob = 0.55f; }),
            mk (T::BassSwap, [] (M m) { m.mode = 2; m.division = 5; m.knob = 0.5f; }),
            mk (T::RevCrash, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.55f; }) });
        add ("Tape Crush Down", "EDM", K::Down, 1, 2, "Tape stop into a crushed breakdown that cleans up as it goes", {
            mk (T::TapeStop, [] (M m) { m.division = 5; m.knob = 0.6f; }),
            in (mk (T::Bitcrush, [] (M m) { m.mode = 1; m.division = 7; m.knob = 0.6f; })),
            mk (T::Downlifter, [] (M m) { m.mode = 1; m.division = 6; m.knob = 0.5f; }) });

        // HOUSE
        add ("Filter Rise", "House", K::Up, 8, 0, "The classic: a long high-pass rise, the pump getting harder, a noise sweep", {
            mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.45f; m.knob2 = 0.5f; }),
            mk (T::Pump, [] (M m) { m.mode = 2; m.division = 4; m.knob = 0.6f; }),
            mk (T::Riser, [] (M m) { m.mode = 0; m.division = 8; m.knob = 0.5f; }),
            mk (T::Gap, [] (M m) { m.mode = 1; m.division = 3; m.knob = 0.9f; }) });
        add ("Bass Swap Mix", "House", K::Switch, 4, 4, "A DJ handover: low-pass out, high-pass in, the bass swapped on the one", {
            mk (T::FilterHandoff, [] (M m) { m.mode = 0; m.division = 7; m.knob = 0.45f; }),
            mk (T::BassSwap, [] (M m) { m.mode = 2; m.division = 6; m.knob = 0.55f; }),
            mk (T::DelayThrow, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.5f; }) });
        add ("House Breakdown", "House", K::Down, 2, 4, "Ping-pong echoes out, the breakdown opens in a big hall", {
            mk (T::EchoOut, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.65f; }),
            in (mk (T::Atmos, [] (M m) { m.mode = 0; m.knob = 0.6f; m.knob2 = 0.45f; })),
            in (mk (T::Filter, [] (M m) { m.mode = 0; m.knob = 0.45f; m.knob2 = 0.35f; })) });
        add ("Pump Build", "House", K::Up, 4, 0, "The sidechain digs in, a snare run, a crash that falls away", {
            mk (T::Pump, [] (M m) { m.mode = 2; m.division = 4; m.knob = 0.7f; }),
            mk (T::DrumFill, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.7f; }),
            mk (T::Riser, [] (M m) { m.mode = 1; m.division = 7; m.knob = 0.5f; }),
            mk (T::Impact, [] (M m) { m.mode = 2; m.knob = 0.6f; }) });

        // POP
        add ("Pre-Chorus Lift", "Pop", K::Up, 4, 0, "Uplifter, a reverse crash and a snare run into the chorus", {
            mk (T::Riser, [] (M m) { m.mode = 1; m.division = 7; m.knob = 0.5f; }),
            mk (T::RevCrash, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.55f; }),
            mk (T::DrumFill, [] (M m) { m.mode = 0; m.division = 5; m.knob = 0.65f; }),
            mk (T::Gap, [] (M m) { m.division = 2; m.knob = 0.9f; }),
            mk (T::Impact, [] (M m) { m.mode = 0; m.knob = 0.55f; }) });
        add ("Chorus Drop-Out", "Pop", K::Down, 1, 2, "Just the vocal for two beats, then the verse floats in on a plate", {
            mk (T::StopTime, [] (M m) { m.mode = 2; m.division = 5; m.knob = 1.0f; }),
            in (mk (T::Atmos, [] (M m) { m.mode = 4; m.knob = 0.5f; m.knob2 = 0.4f; })),
            mk (T::Downlifter, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.4f; }) });
        add ("Swell Switch", "Pop", K::Switch, 1, 1, "The next section's downbeat swells in backwards, with a reverb pre-verb", {
            mk (T::ReverseIn, [] (M m) { m.mode = 1; m.division = 5; m.knob = 0.65f; }),
            mk (T::PreVerb, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.5f; }),
            mk (T::Impact, [] (M m) { m.mode = 1; m.knob = 0.45f; }) });
        add ("Bridge Fall", "Pop", K::Down, 2, 2, "Echo out of the chorus, the bridge opens up from a high-pass", {
            mk (T::EchoOut, [] (M m) { m.mode = 0; m.division = 4; m.knob = 0.55f; }),
            mk (T::FilterHandoff, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.5f; }),
            in (mk (T::Width, [] (M m) { m.mode = 1; m.division = 7; m.knob = 0.6f; })) });

        // R&B
        add ("Smooth Rise", "R&B", K::Up, 2, 0, "A dark reverse wash, a plate swell, a soft breath before the hook", {
            mk (T::RevCrash, [] (M m) { m.mode = 2; m.division = 6; m.knob = 0.5f; }),
            mk (T::Atmos, [] (M m) { m.mode = 4; m.knob = 0.5f; m.knob2 = 0.4f; }),
            mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.35f; m.knob2 = 0.3f; }),
            mk (T::Gap, [] (M m) { m.mode = 1; m.division = 2; m.knob = 0.8f; }) });
        add ("Tape Slow-Down", "R&B", K::Down, 1, 2, "The bar slows like a record, a sub drops, the next part opens up", {
            mk (T::HalfTime, [] (M m) { m.mode = 2; m.division = 6; m.knob = 1.0f; }),
            mk (T::Downlifter, [] (M m) { m.mode = 1; m.division = 6; m.knob = 0.5f; }),
            in (mk (T::Filter, [] (M m) { m.mode = 0; m.knob = 0.4f; m.knob2 = 0.3f; })) });
        add ("Vinyl Switch", "R&B", K::Switch, 1, 1, "A rewind, the next beat backwards, the new bass a beat late", {
            mk (T::Scratch, [] (M m) { m.mode = 1; m.division = 5; m.knob = 0.5f; }),
            mk (T::ReverseIn, [] (M m) { m.mode = 0; m.division = 4; m.knob = 0.6f; }),
            mk (T::BassSwap, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.5f; }) });
        add ("Velvet Break", "R&B", K::Down, 2, 4, "Low-pass and tape echo out, the break opens in a soft cloud", {
            mk (T::FilterHandoff, [] (M m) { m.mode = 2; m.division = 7; m.knob = 0.55f; }),
            mk (T::DelayThrow, [] (M m) { m.mode = 2; m.division = 4; m.knob = 0.55f; }),
            in (mk (T::Atmos, [] (M m) { m.mode = 3; m.knob = 0.6f; m.knob2 = 0.45f; })) });
        // HIP-HOP (boom bap)
        add ("Boom Bap Lift", "Hip-Hop", K::Up, 2, 0, "Baby scratches, a snare run, a breath, and the beat drops back in", {
            mk (T::Scratch, [] (M m) { m.mode = 0; m.division = 5; m.knob = 0.5f; }),
            mk (T::DrumFill, [] (M m) { m.mode = 0; m.division = 5; m.knob = 0.7f; }),
            mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.35f; m.knob2 = 0.3f; }),
            mk (T::Gap, [] (M m) { m.division = 3; m.knob = 1.0f; }),
            mk (T::Impact, [] (M m) { m.mode = 1; m.knob = 0.5f; }) });
        add ("Record Stop", "Hip-Hop", K::Down, 1, 2, "The record brakes to a stop, the next part comes in dark and opens up", {
            mk (T::Scratch, [] (M m) { m.mode = 2; m.division = 5; m.knob = 0.55f; }),
            in (mk (T::Filter, [] (M m) { m.mode = 0; m.knob = 0.4f; m.knob2 = 0.3f; })) });
        add ("Cypher Switch", "Hip-Hop", K::Switch, 1, 1, "Just the vocal, a rewind, and the new beat's bass a beat late", {
            mk (T::StopTime, [] (M m) { m.mode = 2; m.division = 5; m.knob = 1.0f; }),
            mk (T::Scratch, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.55f; }),
            mk (T::BassSwap, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.5f; }) });

        // TECHNO
        add ("Warehouse Rise", "Techno", K::Up, 8, 0, "A long high-pass, an endless barber-pole, the pump digging in", {
            mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.5f; m.knob2 = 0.55f; }),
            mk (T::Phaser, [] (M m) { m.mode = 0; m.division = 8; m.knob = 0.6f; }),
            mk (T::Pump, [] (M m) { m.mode = 2; m.division = 4; m.knob = 0.6f; }),
            mk (T::Riser, [] (M m) { m.mode = 0; m.division = 8; m.knob = 0.45f; }),
            mk (T::Gap, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.9f; }) });
        add ("Peak-Time Drop-Out", "Techno", K::Down, 2, 4, "Half a bar echoing out into deep space", {
            mk (T::EchoOut, [] (M m) { m.mode = 0; m.division = 5; m.knob = 0.65f; }),
            mk (T::FilterHandoff, [] (M m) { m.mode = 0; m.division = 7; m.knob = 0.5f; }),
            in (mk (T::Atmos, [] (M m) { m.mode = 5; m.knob = 0.6f; m.knob2 = 0.45f; })) });
        add ("Loop Switch", "Techno", K::Switch, 2, 2, "A DJ blend: high-pass out, low-pass in, the bass swapped on the bar", {
            mk (T::FilterHandoff, [] (M m) { m.mode = 1; m.division = 7; m.knob = 0.5f; }),
            mk (T::BassSwap, [] (M m) { m.mode = 2; m.division = 6; m.knob = 0.55f; }) });

        // BASS (dubstep / riddim)
        add ("Riddim Build", "Bass", K::Up, 4, 0, "Uplifter, snare roll, mono squeeze, silence, then the full-width drop with a diving sub", {
            mk (T::DrumMoves, [] (M m) { m.mode = 2; m.knob = 0.85f; }),
            mk (T::Riser, [] (M m) { m.mode = 1; m.division = 7; m.knob = 0.55f; }),
            mk (T::Width, [] (M m) { m.mode = 0; m.division = 8; m.knob = 0.9f; }),
            mk (T::Gap, [] (M m) { m.division = 4; m.knob = 1.0f; }),
            mk (T::Impact, [] (M m) { m.mode = 0; m.knob = 0.7f; }),
            mk (T::Boom, [] (M m) { m.mode = 2; m.knob = 0.8f; }) });
        add ("Halftime Smash", "Bass", K::Up, 2, 0, "The last bar half-time and crushed, then the drop slams", {
            mk (T::HalfTime, [] (M m) { m.mode = 0; m.division = 6; m.knob = 1.0f; }),
            mk (T::Bitcrush, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.6f; }),
            mk (T::Gap, [] (M m) { m.division = 3; m.knob = 1.0f; }),
            mk (T::Boom, [] (M m) { m.mode = 1; m.knob = 0.75f; }) });
        add ("Wobble Down", "Bass", K::Down, 1, 2, "Tape echoes out, the breakdown rises from thin, noise and sub fall away", {
            mk (T::EchoOut, [] (M m) { m.mode = 2; m.division = 4; m.knob = 0.6f; }),
            mk (T::FilterHandoff, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.55f; }),
            mk (T::Downlifter, [] (M m) { m.mode = 2; m.division = 7; m.knob = 0.55f; }) });

        add ("Sub Switch", "Bass", K::Switch, 1, 1, "Only the sub is left, the next drop gated in backwards, the bass handed over", {
            mk (T::StopTime, [] (M m) { m.mode = 0; m.division = 5; m.knob = 0.9f; }),
            mk (T::ReverseIn, [] (M m) { m.mode = 2; m.division = 4; m.knob = 0.6f; }),
            mk (T::BassSwap, [] (M m) { m.mode = 2; m.division = 4; m.knob = 0.5f; }) });

        // DRUM & BASS
        add ("Jungle Roll", "Drum & Bass", K::Up, 4, 0, "Snare and hat rolls, a high-pass rise and a noise sweep into the hit", {
            mk (T::DrumMoves, [] (M m) { m.mode = 2; m.knob = 0.8f; }),
            mk (T::Hats, [] (M m) { m.mode = 0; m.knob = 0.6f; }),
            mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.45f; m.knob2 = 0.4f; }),
            mk (T::Riser, [] (M m) { m.mode = 0; m.division = 7; m.knob = 0.5f; }),
            mk (T::Gap, [] (M m) { m.division = 3; m.knob = 1.0f; }),
            mk (T::Impact, [] (M m) { m.mode = 0; m.knob = 0.65f; }) });
        add ("Liquid Fall", "Drum & Bass", K::Down, 2, 4, "Ping-pong echoes, the breakdown blooms open in a hall", {
            mk (T::DelayThrow, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.55f; }),
            mk (T::FilterHandoff, [] (M m) { m.mode = 0; m.division = 7; m.knob = 0.5f; }),
            in (mk (T::Atmos, [] (M m) { m.mode = 0; m.knob = 0.6f; m.knob2 = 0.45f; })) });
        add ("Amen Switch", "Drum & Bass", K::Switch, 1, 1, "A snare run, the next beat gated and reversed in, a full bass swap", {
            mk (T::DrumFill, [] (M m) { m.mode = 0; m.division = 5; m.knob = 0.7f; }),
            mk (T::ReverseIn, [] (M m) { m.mode = 2; m.division = 4; m.knob = 0.6f; }),
            mk (T::BassSwap, [] (M m) { m.mode = 2; m.division = 4; m.knob = 0.5f; }) });

        // AFROBEATS
        add ("Afro Lift", "Afrobeats", K::Up, 2, 0, "A tom fill round the kit, triplet hats, a breath before the groove", {
            mk (T::DrumFill, [] (M m) { m.mode = 3; m.division = 5; m.knob = 0.7f; }),
            mk (T::Hats, [] (M m) { m.mode = 1; m.knob = 0.55f; }),
            mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.35f; m.knob2 = 0.3f; }),
            mk (T::Gap, [] (M m) { m.division = 3; m.knob = 0.9f; }),
            mk (T::Impact, [] (M m) { m.mode = 1; m.knob = 0.5f; }) });
        add ("Afro Break", "Afrobeats", K::Down, 1, 2, "Only the drum hits, an echo, the next part on a plate", {
            mk (T::StopTime, [] (M m) { m.mode = 3; m.division = 5; m.knob = 1.0f; }),
            mk (T::EchoOut, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.55f; }),
            in (mk (T::Atmos, [] (M m) { m.mode = 4; m.knob = 0.5f; m.knob2 = 0.4f; })) });
        add ("Log Drum Switch", "Afrobeats", K::Switch, 1, 1, "The next beat swells in backwards, its bass lands a beat late", {
            mk (T::ReverseIn, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.6f; }),
            mk (T::BassSwap, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.5f; }),
            mk (T::Impact, [] (M m) { m.mode = 1; m.knob = 0.45f; }) });

        // LATIN (reggaeton)
        add ("Dembow Rise", "Latin", K::Up, 2, 0, "A snare run and a noise sweep, a breath, then the dembow", {
            mk (T::DrumFill, [] (M m) { m.mode = 0; m.division = 5; m.knob = 0.7f; }),
            mk (T::Riser, [] (M m) { m.mode = 0; m.division = 7; m.knob = 0.5f; }),
            mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.4f; m.knob2 = 0.35f; }),
            mk (T::Gap, [] (M m) { m.division = 3; m.knob = 1.0f; }),
            mk (T::Impact, [] (M m) { m.mode = 0; m.knob = 0.6f; }) });
        add ("Perreo Stop", "Latin", K::Down, 1, 1, "Just the vocal, a tape stop, a sub dropping away", {
            mk (T::StopTime, [] (M m) { m.mode = 2; m.division = 5; m.knob = 1.0f; }),
            mk (T::TapeStop, [] (M m) { m.division = 4; m.knob = 0.5f; }),
            mk (T::Downlifter, [] (M m) { m.mode = 1; m.division = 6; m.knob = 0.5f; }) });
        add ("Latin Switch", "Latin", K::Switch, 1, 1, "A reversed splash and the next beat sucked in, with a full bass swap", {
            mk (T::RevCrash, [] (M m) { m.mode = 1; m.division = 5; m.knob = 0.5f; }),
            mk (T::ReverseIn, [] (M m) { m.mode = 0; m.division = 4; m.knob = 0.6f; }),
            mk (T::BassSwap, [] (M m) { m.mode = 2; m.division = 4; m.knob = 0.5f; }) });

        // LO-FI
        add ("Dusty Lift", "Lo-Fi", K::Up, 2, 0, "A downsampled bar in a soft cloud, a muffled breath before the beat", {
            mk (T::Bitcrush, [] (M m) { m.mode = 1; m.division = 6; m.knob = 0.4f; }),
            mk (T::Atmos, [] (M m) { m.mode = 3; m.knob = 0.5f; m.knob2 = 0.35f; }),
            mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.3f; m.knob2 = 0.3f; }),
            mk (T::Gap, [] (M m) { m.mode = 1; m.division = 3; m.knob = 0.8f; }) });
        add ("Tape Fade", "Lo-Fi", K::Down, 1, 2, "The tape slows down, the next part comes in muffled and clears", {
            mk (T::HalfTime, [] (M m) { m.mode = 2; m.division = 6; m.knob = 1.0f; }),
            in (mk (T::Atmos, [] (M m) { m.mode = 3; m.knob = 0.5f; m.knob2 = 0.4f; })),
            in (mk (T::Filter, [] (M m) { m.mode = 0; m.knob = 0.35f; m.knob2 = 0.3f; })) });
        add ("Vinyl Flip", "Lo-Fi", K::Switch, 1, 1, "A rewind, the next beat swelling in backwards, its bass a beat late", {
            mk (T::Scratch, [] (M m) { m.mode = 1; m.division = 5; m.knob = 0.45f; }),
            mk (T::ReverseIn, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.55f; }),
            mk (T::BassSwap, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.5f; }) });

        // ROCK
        add ("Band Build", "Rock", K::Up, 2, 0, "A tom fill round the kit and a reversed crash into the chorus", {
            mk (T::DrumFill, [] (M m) { m.mode = 3; m.division = 6; m.knob = 0.75f; }),
            mk (T::RevCrash, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.55f; }),
            mk (T::Impact, [] (M m) { m.mode = 0; m.knob = 0.55f; }) });
        add ("Rock Breakdown", "Rock", K::Down, 1, 2, "Only the drum hits on the last beats, then the breakdown comes in dark", {
            mk (T::StopTime, [] (M m) { m.mode = 3; m.division = 5; m.knob = 1.0f; }),
            in (mk (T::Filter, [] (M m) { m.mode = 0; m.knob = 0.4f; m.knob2 = 0.3f; })) });
        add ("Stop-Start Switch", "Rock", K::Switch, 1, 1, "A stop on the hits, a hit, the new bass a beat late", {
            mk (T::StopTime, [] (M m) { m.mode = 3; m.division = 4; m.knob = 1.0f; }),
            mk (T::Impact, [] (M m) { m.mode = 1; m.knob = 0.5f; }),
            mk (T::BassSwap, [] (M m) { m.mode = 1; m.division = 4; m.knob = 0.5f; }) });
        return v;
    }();
    return list;
}

std::vector<Move> varyMoves (const std::vector<Move>& moves, juce::Random& rng)
{
    auto out = moves;
    for (auto& m : out)
    {
        if (m.locked) continue;
        m.seed = (juce::uint32) rng.nextInt (1 << 30);
        m.knob = juce::jlimit (0.15f, 1.0f, m.knob + (rng.nextFloat() - 0.5f) * 0.3f);
        if (m.type == MoveType::Filter || m.type == MoveType::Atmos)
            m.knob2 = juce::jlimit (0.1f, 0.9f, m.knob2 + (rng.nextFloat() - 0.5f) * 0.3f);
        const int numModes = modeNames (m.type).size();
        // sometimes a different variation (but a sweep stays a sweep, a static filter static)
        if (numModes > 1 && rng.nextFloat() < 0.3f && m.type != MoveType::Filter)
            m.mode = rng.nextInt (numModes);
        if (m.type == MoveType::Atmos && m.onIn && m.mode == 6) m.mode = 1;   // (no reverse swell on the IN side)
        if (moveHasLength (m.type) && ! m.inSeconds && rng.nextFloat() < 0.4f)
            m.division = juce::jlimit (2, 8, m.division + (rng.nextBool() ? 1 : -1));
    }
    return out;
}

double defaultOutBeats (TransitionKind k, double bpb) { return k == TransitionKind::Up ? 4.0 * bpb : (k == TransitionKind::Down ? 2.0 * bpb : bpb); }
double defaultInBeats (TransitionKind k, double bpb)  { return k == TransitionKind::Up ? 0.0 : (k == TransitionKind::Down ? 2.0 * bpb : bpb); }

std::vector<Preset> factoryPresets()
{
    using T = MoveType;
    std::vector<Preset> p;

    p.push_back ({ "Big Drop Energy", {
        mk (T::Reverse),
        mk (T::Chops),
        mk (T::Stutter),
        mk (T::Pitch),
        mk (T::Filter),
        mk (T::TapeStop) } });

    p.push_back ({ "Tape Stop Slam", {
        mk (T::Filter, [] (Move& m) { m.knob = 0.45f; m.knob2 = 0.3f; }),
        mk (T::Atmos,  [] (Move& m) { m.mode = 0; m.knob = 0.4f; m.knob2 = 0.3f; }),
        mk (T::TapeStop, [] (Move& m) { m.division = 6; m.knob = 0.65f; }) } });

    p.push_back ({ "Reverse Rush", {
        mk (T::Atmos,   [] (Move& m) { m.mode = 6; m.knob = 0.7f; m.knob2 = 0.6f; }),
        mk (T::Reverse, [] (Move& m) { m.mode = 1; m.division = 6; m.knob = 0.9f; }) } });

    p.push_back ({ "Snare Roll Build", {
        mk (T::DrumMoves, [] (Move& m) { m.mode = 0; m.knob = 0.85f; }),
        mk (T::Hats,      [] (Move& m) { m.mode = 0; m.knob = 0.6f; }),
        mk (T::Filter,    [] (Move& m) { m.mode = 1; m.knob = 0.62f; m.knob2 = 0.45f; }),
        mk (T::Pitch,     [] (Move& m) { m.semitones = 5; m.knob = 0.75f; }) } });

    p.push_back ({ "Stutter Riser", {
        mk (T::Stutter, [] (Move& m) { m.mode = 1; m.division = 3; m.knob = 0.75f; }),
        mk (T::Pitch,   [] (Move& m) { m.semitones = 12; m.knob = 0.7f; }),
        mk (T::Filter,  [] (Move& m) { m.mode = 1; m.knob = 0.55f; m.knob2 = 0.5f; }) } });

    p.push_back ({ "808 Dive", {
        mk (T::Chops,    [] (Move& m) { m.division = 2; m.knob = 0.7f; }),
        mk (T::Bass808,  [] (Move& m) { m.mode = 0; m.knob = 0.85f; }),
        mk (T::TapeStop, [] (Move& m) { m.division = 4; m.knob = 0.4f; }) } });

    p.push_back ({ "Atmos Wash", {
        mk (T::Filter,  [] (Move& m) { m.knob = 0.42f; m.knob2 = 0.35f; }),
        mk (T::Atmos,   [] (Move& m) { m.mode = 1; m.knob = 0.8f; m.knob2 = 0.75f; }),
        mk (T::Reverse, [] (Move& m) { m.division = 4; m.knob = 0.8f; }) } });

    p.push_back ({ "Chop Shop", {
        mk (T::DrumMoves, [] (Move& m) { m.mode = 1; m.knob = 0.7f; }),
        mk (T::Chops,     [] (Move& m) { m.mode = 1; m.division = 2; m.knob = 0.8f; m.seed = 7; }),
        mk (T::Stutter,   [] (Move& m) { m.mode = 2; m.division = 1; m.knob = 0.5f; }) } });

    p.push_back ({ "Pitch Dive", {
        mk (T::Pitch,  [] (Move& m) { m.semitones = -24; m.knob = 0.85f; }),
        mk (T::Filter, [] (Move& m) { m.knob = 0.3f; m.knob2 = 0.6f; }),
        mk (T::Atmos,  [] (Move& m) { m.mode = 5; m.knob = 0.6f; m.knob2 = 0.5f; }) } });

    p.push_back ({ "Shimmer Lift", {
        mk (T::Hats,      [] (Move& m) { m.mode = 1; m.knob = 0.55f; }),
        mk (T::DrumMoves, [] (Move& m) { m.mode = 2; m.knob = 0.75f; }),
        mk (T::Filter,    [] (Move& m) { m.mode = 1; m.knob = 0.58f; m.knob2 = 0.55f; }),
        mk (T::Atmos,     [] (Move& m) { m.mode = 2; m.knob = 0.7f; m.knob2 = 0.6f; }) } });

    p.push_back ({ "Init (Clean)", {} });

    //------------------------------------------------------------------ genre library
    auto G = [&] (const char* name, const char* genre, std::vector<Move> mv)
    {
        Preset x;
        x.name = name;
        x.genre = genre;
        x.moves = std::move (mv);
        p.push_back (x);
    };
    using M = Move&;

    // TRAP: hat rolls, 808 slides, snare rolls, silence before the drop
    G ("Trap Lord", "Trap", { mk (T::Hats, [] (M m) { m.mode = 0; m.knob = 0.7f; }), mk (T::DrumMoves, [] (M m) { m.mode = 2; m.knob = 0.75f; }),
                              mk (T::Bass808, [] (M m) { m.mode = 0; m.knob = 0.85f; }), mk (T::Gap, [] (M m) { m.mode = 0; m.division = 4; }) });
    G ("808 Mafia Slide", "Trap", { mk (T::Filter, [] (M m) { m.mode = 0; m.knob = 0.42f; m.knob2 = 0.4f; }), mk (T::Bass808, [] (M m) { m.mode = 0; m.knob = 0.9f; }),
                                    mk (T::Gap, [] (M m) { m.mode = 0; m.division = 3; }), mk (T::Boom, [] (M m) { m.mode = 1; m.knob = 0.7f; }) });
    G ("Triplet Flex", "Trap", { mk (T::Hats, [] (M m) { m.mode = 1; m.knob = 0.65f; }), mk (T::Pitch, [] (M m) { m.semitones = -12; m.knob = 0.8f; }),
                                 mk (T::TapeStop, [] (M m) { m.division = 4; m.knob = 0.6f; }) });
    G ("Dark Trap Dip", "Trap", { mk (T::Filter, [] (M m) { m.mode = 3; m.knob = 0.35f; m.knob2 = 0.3f; }), mk (T::Atmos, [] (M m) { m.mode = 5; m.knob = 0.6f; m.knob2 = 0.4f; }),
                                  mk (T::Gap, [] (M m) { m.mode = 0; m.division = 4; }), mk (T::Boom, [] (M m) { m.mode = 0; m.knob = 0.8f; }) });
    G ("Roll Call", "Trap", { mk (T::DrumMoves, [] (M m) { m.mode = 0; m.knob = 0.85f; }), mk (T::Hats, [] (M m) { m.mode = 0; m.knob = 0.6f; }),
                              mk (T::Stutter, [] (M m) { m.mode = 1; m.division = 2; m.knob = 0.3f; }) });
    G ("Tape Trap", "Trap", { mk (T::Chops, [] (M m) { m.mode = 0; m.division = 3; m.knob = 0.6f; }), mk (T::Pitch, [] (M m) { m.semitones = -7; m.knob = 0.7f; }),
                              mk (T::TapeStop, [] (M m) { m.division = 5; m.knob = 0.55f; }) });

    // DRILL: triplet hats, sliding 808s, gaps, half-time chops
    G ("UK Drill Slide", "Drill", { mk (T::Hats, [] (M m) { m.mode = 1; m.knob = 0.7f; }), mk (T::Bass808, [] (M m) { m.mode = 0; m.knob = 0.9f; }),
                                    mk (T::Gap, [] (M m) { m.mode = 0; m.division = 4; }) });
    G ("NY Drill Stop", "Drill", { mk (T::Chops, [] (M m) { m.mode = 1; m.division = 3; m.knob = 0.6f; m.seed = 11; }), mk (T::Bass808, [] (M m) { m.mode = 1; m.knob = 0.85f; }),
                                   mk (T::TapeStop, [] (M m) { m.division = 4; m.knob = 0.7f; }) });
    G ("Glide Gang", "Drill", { mk (T::Hats, [] (M m) { m.mode = 1; m.knob = 0.6f; }), mk (T::Pitch, [] (M m) { m.semitones = -12; m.knob = 0.7f; }),
                                mk (T::Bass808, [] (M m) { m.mode = 0; m.knob = 0.85f; }), mk (T::Boom, [] (M m) { m.mode = 1; m.knob = 0.7f; }) });
    G ("Dark Opps", "Drill", { mk (T::Filter, [] (M m) { m.mode = 0; m.knob = 0.38f; m.knob2 = 0.5f; }), mk (T::Hats, [] (M m) { m.mode = 1; m.knob = 0.55f; }),
                               mk (T::Gap, [] (M m) { m.mode = 0; m.division = 5; }) });
    G ("Choppa", "Drill", { mk (T::Chops, [] (M m) { m.mode = 0; m.division = 2; m.knob = 0.8f; }), mk (T::Stutter, [] (M m) { m.mode = 2; m.division = 2; m.knob = 0.4f; }),
                            mk (T::Gap, [] (M m) { m.mode = 1; m.division = 4; }) });
    G ("Drill Reverse", "Drill", { mk (T::Hats, [] (M m) { m.mode = 1; m.knob = 0.6f; }), mk (T::Reverse, [] (M m) { m.mode = 1; m.division = 5; m.knob = 0.9f; }) });

    // HIP-HOP: filter dips, tape stops, reverses, gentle chops
    G ("Boom Bap Brake", "Hip-Hop", { mk (T::Filter, [] (M m) { m.mode = 0; m.knob = 0.4f; m.knob2 = 0.35f; }), mk (T::TapeStop, [] (M m) { m.division = 5; m.knob = 0.5f; }) });
    G ("Sample Flip", "Hip-Hop", { mk (T::Chops, [] (M m) { m.mode = 1; m.division = 3; m.knob = 0.7f; m.seed = 5; }), mk (T::Reverse, [] (M m) { m.division = 5; m.knob = 0.85f; }) });
    G ("Low End Theory", "Hip-Hop", { mk (T::Filter, [] (M m) { m.mode = 3; m.knob = 0.32f; m.knob2 = 0.45f; }), mk (T::Gap, [] (M m) { m.mode = 0; m.division = 4; }) });
    G ("Vinyl Rewind", "Hip-Hop", { mk (T::Pitch, [] (M m) { m.semitones = -5; m.knob = 0.6f; }), mk (T::Reverse, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.9f; }) });
    G ("Hall Of Fame", "Hip-Hop", { mk (T::Atmos, [] (M m) { m.mode = 0; m.knob = 0.55f; m.knob2 = 0.45f; }), mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.5f; m.knob2 = 0.3f; }),
                                    mk (T::TapeStop, [] (M m) { m.division = 4; m.knob = 0.45f; }) });
    G ("Head Nod Stutter", "Hip-Hop", { mk (T::Stutter, [] (M m) { m.mode = 2; m.division = 3; m.knob = 0.5f; }), mk (T::Chops, [] (M m) { m.mode = 2; m.division = 4; m.knob = 0.5f; }) });

    // EDM: snare builds, risers, pitch up, impacts
    G ("Main Stage", "EDM", { mk (T::DrumMoves, [] (M m) { m.mode = 0; m.knob = 0.85f; }), mk (T::Riser, [] (M m) { m.mode = 1; m.division = 8; m.knob = 0.65f; }),
                              mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.55f; m.knob2 = 0.5f; }), mk (T::Gap, [] (M m) { m.mode = 0; m.division = 4; }),
                              mk (T::Impact, [] (M m) { m.mode = 0; m.knob = 0.75f; }) });
    G ("Festival Snare", "EDM", { mk (T::DrumMoves, [] (M m) { m.mode = 2; m.knob = 0.9f; }), mk (T::Pitch, [] (M m) { m.semitones = 12; m.knob = 0.7f; }),
                                  mk (T::RevCrash, [] (M m) { m.division = 6; m.knob = 0.6f; }), mk (T::Impact, [] (M m) { m.mode = 0; m.knob = 0.7f; }) });
    G ("Big Room Lift", "EDM", { mk (T::Riser, [] (M m) { m.mode = 1; m.division = 8; m.knob = 0.7f; }), mk (T::Pump, [] (M m) { m.mode = 2; m.knob = 0.7f; }),
                                 mk (T::Stutter, [] (M m) { m.mode = 1; m.division = 2; m.knob = 0.3f; }), mk (T::Impact, [] (M m) { m.mode = 2; m.knob = 0.7f; }) });
    G ("Euphoria", "EDM", { mk (T::Atmos, [] (M m) { m.mode = 2; m.knob = 0.7f; m.knob2 = 0.55f; }), mk (T::Riser, [] (M m) { m.mode = 0; m.division = 7; m.knob = 0.6f; }),
                            mk (T::Pitch, [] (M m) { m.semitones = 7; m.knob = 0.6f; }), mk (T::RevCrash, [] (M m) { m.division = 6; m.knob = 0.6f; }) });
    G ("Laser Build", "EDM", { mk (T::DrumMoves, [] (M m) { m.mode = 0; m.knob = 0.8f; }), mk (T::Filter, [] (M m) { m.mode = 2; m.knob = 0.45f; m.knob2 = 0.7f; }),
                               mk (T::Riser, [] (M m) { m.mode = 2; m.division = 7; m.knob = 0.6f; }) });
    G ("Drop The Bass", "EDM", { mk (T::Riser, [] (M m) { m.mode = 1; m.division = 7; m.knob = 0.65f; }), mk (T::Gap, [] (M m) { m.mode = 0; m.division = 4; }),
                                 mk (T::Impact, [] (M m) { m.mode = 1; m.knob = 0.8f; }), mk (T::Boom, [] (M m) { m.mode = 0; m.knob = 0.75f; }) });

    // HOUSE: filter sweeps, pumping, crash swells
    G ("Filter House", "House", { mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.6f; m.knob2 = 0.55f; }), mk (T::Pump, [] (M m) { m.mode = 3; m.knob = 0.65f; }),
                                  mk (T::RevCrash, [] (M m) { m.division = 6; m.knob = 0.55f; }) });
    G ("Disco Pump", "House", { mk (T::Pump, [] (M m) { m.mode = 2; m.knob = 0.75f; }), mk (T::Hats, [] (M m) { m.mode = 2; m.knob = 0.55f; }),
                                mk (T::Filter, [] (M m) { m.mode = 0; m.knob = 0.45f; m.knob2 = 0.45f; }) });
    G ("Deep Swell", "House", { mk (T::Filter, [] (M m) { m.mode = 3; m.knob = 0.4f; m.knob2 = 0.4f; }), mk (T::Atmos, [] (M m) { m.mode = 4; m.knob = 0.5f; m.knob2 = 0.5f; }),
                                mk (T::Riser, [] (M m) { m.mode = 0; m.division = 7; m.knob = 0.5f; }) });
    G ("Tech Roll", "House", { mk (T::DrumMoves, [] (M m) { m.mode = 2; m.knob = 0.7f; }), mk (T::Pump, [] (M m) { m.mode = 3; m.knob = 0.6f; }),
                               mk (T::Stutter, [] (M m) { m.mode = 2; m.division = 2; m.knob = 0.35f; }) });
    G ("Piano Lift", "House", { mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.55f; m.knob2 = 0.4f; }), mk (T::Riser, [] (M m) { m.mode = 1; m.division = 7; m.knob = 0.5f; }),
                                mk (T::Impact, [] (M m) { m.mode = 2; m.knob = 0.55f; }) });
    G ("Late Night Pump", "House", { mk (T::Pump, [] (M m) { m.mode = 3; m.division = 4; m.knob = 0.7f; }), mk (T::Atmos, [] (M m) { m.mode = 3; m.knob = 0.5f; m.knob2 = 0.4f; }),
                                     mk (T::Gap, [] (M m) { m.mode = 2; m.division = 4; }) });

    // BASS: accelerating stutters, pitch dives, gaps, sub booms
    G ("Wobble Warning", "Bass", { mk (T::Stutter, [] (M m) { m.mode = 1; m.division = 2; m.knob = 0.55f; }), mk (T::Pitch, [] (M m) { m.semitones = -12; m.knob = 0.7f; }),
                                   mk (T::Gap, [] (M m) { m.mode = 0; m.division = 4; }), mk (T::Boom, [] (M m) { m.mode = 0; m.knob = 0.85f; }) });
    G ("Riddim Gate", "Bass", { mk (T::Chops, [] (M m) { m.mode = 0; m.division = 2; m.knob = 0.85f; }), mk (T::Riser, [] (M m) { m.mode = 1; m.division = 7; m.knob = 0.6f; }),
                                mk (T::Boom, [] (M m) { m.mode = 1; m.knob = 0.8f; }) });
    G ("Sub Drop", "Bass", { mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.62f; m.knob2 = 0.5f; }), mk (T::Gap, [] (M m) { m.mode = 0; m.division = 5; }),
                             mk (T::Boom, [] (M m) { m.mode = 2; m.division = 7; m.knob = 0.85f; }) });
    G ("Machine Gun", "Bass", { mk (T::DrumMoves, [] (M m) { m.mode = 2; m.knob = 0.85f; }), mk (T::Stutter, [] (M m) { m.mode = 1; m.division = 1; m.knob = 0.45f; }),
                                mk (T::Impact, [] (M m) { m.mode = 1; m.knob = 0.8f; }) });
    G ("Dive Bomb", "Bass", { mk (T::Pitch, [] (M m) { m.semitones = -24; m.knob = 0.85f; }), mk (T::TapeStop, [] (M m) { m.division = 5; m.knob = 0.6f; }),
                              mk (T::Boom, [] (M m) { m.mode = 0; m.knob = 0.8f; }) });
    G ("Space Bass", "Bass", { mk (T::Atmos, [] (M m) { m.mode = 5; m.knob = 0.7f; m.knob2 = 0.55f; }), mk (T::Riser, [] (M m) { m.mode = 1; m.division = 8; m.knob = 0.6f; }),
                               mk (T::Gap, [] (M m) { m.mode = 1; m.division = 4; }), mk (T::Impact, [] (M m) { m.mode = 0; m.knob = 0.75f; }) });

    // POP / FUTURE BASS: shimmer, chopped lifts, crash swells
    G ("Shimmer Pop", "Pop", { mk (T::Atmos, [] (M m) { m.mode = 2; m.knob = 0.65f; m.knob2 = 0.5f; }), mk (T::Chops, [] (M m) { m.mode = 2; m.division = 3; m.knob = 0.5f; }),
                               mk (T::RevCrash, [] (M m) { m.mode = 1; m.division = 6; m.knob = 0.55f; }) });
    G ("Future Lift", "Pop", { mk (T::Chops, [] (M m) { m.mode = 0; m.division = 3; m.knob = 0.65f; }), mk (T::Pitch, [] (M m) { m.semitones = 12; m.knob = 0.65f; }),
                               mk (T::Riser, [] (M m) { m.mode = 1; m.division = 7; m.knob = 0.55f; }) });
    G ("Radio Edit", "Pop", { mk (T::Filter, [] (M m) { m.mode = 1; m.knob = 0.5f; m.knob2 = 0.4f; }), mk (T::Reverse, [] (M m) { m.mode = 1; m.division = 5; m.knob = 0.8f; }),
                              mk (T::Impact, [] (M m) { m.mode = 2; m.knob = 0.55f; }) });
    G ("Sparkle Swell", "Pop", { mk (T::Atmos, [] (M m) { m.mode = 6; m.knob = 0.6f; m.knob2 = 0.55f; }), mk (T::RevCrash, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.6f; }) });
    G ("Heartbeat Pump", "Pop", { mk (T::Pump, [] (M m) { m.mode = 0; m.knob = 0.6f; }), mk (T::Atmos, [] (M m) { m.mode = 3; m.knob = 0.5f; m.knob2 = 0.4f; }),
                                  mk (T::Gap, [] (M m) { m.mode = 1; m.division = 4; }) });
    G ("Hook Rush", "Pop", { mk (T::DrumMoves, [] (M m) { m.mode = 0; m.knob = 0.7f; }), mk (T::Riser, [] (M m) { m.mode = 0; m.division = 7; m.knob = 0.5f; }),
                             mk (T::Stutter, [] (M m) { m.mode = 1; m.division = 3; m.knob = 0.3f; }) });

    // CHILL / LO-FI: muffled filters, washes, slow tape
    G ("Lo-Fi Fade", "Chill", { mk (T::Filter, [] (M m) { m.mode = 0; m.knob = 0.32f; m.knob2 = 0.3f; }), mk (T::TapeStop, [] (M m) { m.division = 6; m.knob = 0.4f; }) });
    G ("Rainy Window", "Chill", { mk (T::Atmos, [] (M m) { m.mode = 3; m.knob = 0.7f; m.knob2 = 0.55f; }), mk (T::Filter, [] (M m) { m.mode = 3; m.knob = 0.36f; m.knob2 = 0.3f; }) });
    G ("Sunset Wash", "Chill", { mk (T::Atmos, [] (M m) { m.mode = 1; m.knob = 0.75f; m.knob2 = 0.6f; }), mk (T::Reverse, [] (M m) { m.mode = 2; m.knob = 0.4f; }) });
    G ("Tape Warble", "Chill", { mk (T::Pitch, [] (M m) { m.semitones = -2; m.mode = 1; m.knob = 0.5f; }), mk (T::Filter, [] (M m) { m.mode = 3; m.knob = 0.4f; m.knob2 = 0.4f; }),
                                 mk (T::TapeStop, [] (M m) { m.division = 5; m.knob = 0.35f; }) });
    G ("Cloud Nine", "Chill", { mk (T::Atmos, [] (M m) { m.mode = 3; m.knob = 0.6f; m.knob2 = 0.5f; }), mk (T::Chops, [] (M m) { m.mode = 2; m.division = 4; m.knob = 0.35f; }) });
    // FX moves showcase
    G ("Echo Throw", "Trap", { mk (T::Hats, [] (M m) { m.mode = 0; m.knob = 0.6f; }), mk (T::DelayThrow, [] (M m) { m.mode = 0; m.division = 4; m.knob = 0.7f; }),
                               mk (T::Boom, [] (M m) { m.mode = 0; m.knob = 0.8f; }) });
    G ("Scratch Drill", "Drill", { mk (T::Hats, [] (M m) { m.mode = 1; m.knob = 0.6f; }), mk (T::Bass808, [] (M m) { m.mode = 0; m.knob = 0.85f; }),
                                   mk (T::Scratch, [] (M m) { m.mode = 0; m.division = 4; m.knob = 0.5f; }) });
    G ("Rewind Selecta", "Hip-Hop", { mk (T::Filter, [] (M m) { m.mode = 0; m.knob = 0.45f; m.knob2 = 0.35f; }), mk (T::Scratch, [] (M m) { m.mode = 1; m.division = 5; m.knob = 0.6f; }) });
    G ("Endless Rise", "EDM", { mk (T::DrumMoves, [] (M m) { m.mode = 0; m.knob = 0.8f; }), mk (T::Phaser, [] (M m) { m.mode = 0; m.division = 8; m.knob = 0.85f; }),
                                mk (T::Riser, [] (M m) { m.mode = 1; m.division = 8; m.knob = 0.55f; }), mk (T::Width, [] (M m) { m.mode = 0; m.division = 8; m.knob = 0.9f; }),
                                mk (T::Impact, [] (M m) { m.mode = 0; m.knob = 0.75f; }) });
    G ("Phase Shift House", "House", { mk (T::Pump, [] (M m) { m.mode = 3; m.knob = 0.6f; }), mk (T::Phaser, [] (M m) { m.mode = 1; m.division = 8; m.knob = 0.7f; }),
                                       mk (T::PreVerb, [] (M m) { m.mode = 0; m.division = 6; m.knob = 0.6f; }) });
    G ("Crushed", "Bass", { mk (T::Bitcrush, [] (M m) { m.mode = 2; m.division = 7; m.knob = 0.85f; }), mk (T::Stutter, [] (M m) { m.mode = 1; m.division = 2; m.knob = 0.45f; }),
                            mk (T::Gap, [] (M m) { m.mode = 0; m.division = 4; }), mk (T::Boom, [] (M m) { m.mode = 1; m.knob = 0.8f; }) });
    G ("Pre-Verb Pop", "Pop", { mk (T::Chops, [] (M m) { m.mode = 2; m.division = 3; m.knob = 0.45f; }), mk (T::Width, [] (M m) { m.mode = 0; m.division = 7; m.knob = 0.9f; }),
                                mk (T::PreVerb, [] (M m) { m.mode = 1; m.division = 6; m.knob = 0.65f; }) });
    G ("Dusty Brake", "Chill", { mk (T::Filter, [] (M m) { m.mode = 3; m.knob = 0.4f; m.knob2 = 0.3f; }), mk (T::DelayThrow, [] (M m) { m.mode = 2; m.division = 4; m.knob = 0.5f; }),
                                 mk (T::Scratch, [] (M m) { m.mode = 2; m.division = 5; m.knob = 0.4f; }) });
    G ("Slow Motion", "Chill", { mk (T::Pitch, [] (M m) { m.semitones = -12; m.knob = 0.5f; }), mk (T::Atmos, [] (M m) { m.mode = 0; m.knob = 0.5f; m.knob2 = 0.4f; }),
                                 mk (T::Gap, [] (M m) { m.mode = 1; m.division = 5; m.knob = 0.8f; }) });

    // in browser order, so the preset arrows walk through one genre at a time
    std::stable_sort (p.begin(), p.end(), [] (const Preset& a, const Preset& b)
                      { return presetGenres().indexOf (a.genre) < presetGenres().indexOf (b.genre); });
    return p;
}

//==============================================================================
static juce::File appFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Koolaid Man");
}

juce::File userPresetFolder()
{
    auto f = appFolder().getChildFile ("Presets");
    f.createDirectory();
    return f;
}

juce::File exportFolder()
{
    auto f = appFolder().getChildFile ("Exports");
    f.createDirectory();
    return f;
}

juce::ValueTree movesToTree (const std::vector<Move>& moves)
{
    juce::ValueTree t ("MOVES");
    for (auto& m : moves)
        t.appendChild (m.toTree(), nullptr);
    return t;
}

std::vector<Move> movesFromTree (const juce::ValueTree& t)
{
    std::vector<Move> moves;
    for (auto c : t)
        if (c.hasType ("MOVE"))
            moves.push_back (Move::fromTree (c));
    return moves;
}

std::vector<Preset> loadUserPresets()
{
    std::vector<Preset> out;
    for (auto& f : userPresetFolder().findChildFiles (juce::File::findFiles, false, "*.kmpreset"))
    {
        if (auto xml = juce::XmlDocument::parse (f))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            Preset p;
            p.name = tree.getProperty ("name", f.getFileNameWithoutExtension());
            p.moves = movesFromTree (tree.getChildWithName ("MOVES"));
            p.factory = false;
            p.file = f;
            out.push_back (std::move (p));
        }
    }
    std::sort (out.begin(), out.end(), [] (const Preset& a, const Preset& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    return out;
}

bool saveUserPreset (const juce::String& name, const std::vector<Move>& moves)
{
    juce::ValueTree t ("KOOLAID_PRESET");
    t.setProperty ("name", name, nullptr);
    t.appendChild (movesToTree (moves), nullptr);
    auto file = userPresetFolder().getChildFile (juce::File::createLegalFileName (name) + ".kmpreset");
    if (auto xml = t.createXml())
        return xml->writeTo (file);
    return false;
}

//==============================================================================
const juce::StringArray& presetGenres()
{
    static const juce::StringArray g { "Classic", "Trap", "Drill", "Hip-Hop", "EDM", "House", "Bass", "Pop", "Chill" };
    return g;
}

const juce::StringArray& rollStyleNames()
{
    static const juce::StringArray s { "Any", "Trap", "Drill", "Hip-Hop", "EDM", "House", "Bass", "Pop", "Chill" };
    return s;
}

std::vector<Move> rollMoves (juce::Random& rng, bool haveDrums, int style)
{
    using T = MoveType;
    style = juce::jlimit (0, rollStyleNames().size() - 1, style);
    enum { Any, Trap, Drill, HipHop, EDM, House, Bass, Pop, Chill };
    std::vector<Move> moves;
    auto add = [&] (T t, std::function<void (Move&)> tweak)
    {
        Move m = defaultMove (t);
        m.seed = (juce::uint32) rng.nextInt (1 << 30);
        tweak (m);
        moves.push_back (m);
    };
    const auto pick = [&] (std::initializer_list<int> options) { return *(options.begin() + rng.nextInt ((int) options.size())); };
    const auto weighted = [&] (const std::vector<float>& w)
    {
        float total = 0;
        for (auto x : w) total += x;
        float r = rng.nextFloat() * total;
        for (size_t k = 0; k < w.size(); ++k) { r -= w[k]; if (r <= 0) return (int) k; }
        return (int) w.size() - 1;
    };

    // how each style builds: weights for the body moves
    //                                   Chops Filt  Pitch Atmos Drums Hats  Stut  Riser Pump  Crash
    static const float bodyW[9][10] = { { 1,    1,    1,    1,    1,    1,    1,    1,    1,    1 },     // Any
                                        { 1,    1,    1.5f, .5f,  2.5f, 3,    1,    .5f,  .5f,  .5f },   // Trap
                                        { 1.5f, .5f,  1,    .3f,  1.5f, 3,    1,    .3f,  .3f,  .3f },   // Drill
                                        { 1.5f, 3,    .7f,  1,    1,    1,    .6f,  .3f,  .5f,  .5f },   // Hip-Hop
                                        { 1,    2,    2,    1,    3,    1.5f, 1.5f, 3,    2,    2 },     // EDM
                                        { 1,    3,    .5f,  1,    1,    1.5f, .7f,  2,    3,    2 },     // House
                                        { 1.5f, 1.5f, 2,    1,    1.5f, 1,    3,    2.5f, 1,    1.5f },  // Bass
                                        { 2,    1.5f, 1.5f, 3,    1,    1,    1,    2,    1,    2 },     // Pop
                                        { .5f,  3,    1,    3,    .3f,  .5f,  .5f,  .5f,  .5f,  .7f } }; // Chill
    static const T bodyTypes[10] = { T::Chops, T::Filter, T::Pitch, T::Atmos, T::DrumMoves, T::Hats, T::Stutter, T::Riser, T::Pump, T::RevCrash };
    //                                   Tape  Rev   Stut  Gap   none  Throw Vinyl
    static const float endW[9][7] = { { 2,    2,    1,    1,    1,    1,    1 },
                                      { 2,    1,    1,    3,    1,    1.5f, .7f },
                                      { 1,    1,    1,    3,    1,    1,    .7f },
                                      { 3,    2,    1,    1,    1,    1.5f, 2.5f },
                                      { .5f,  1,    2,    1,    2,    .7f,  .3f },
                                      { .5f,  2,    1,    1,    2,    1,    .5f },
                                      { 1,    1,    3,    3,    .5f,  .7f,  1 },
                                      { 1,    2,    1,    1,    1,    1.5f, .3f },
                                      { 3,    2,    .3f,  .5f,  1,    1,    1.5f } };
    // an extra fx move on top, sometimes:  Crush Phase Width PreVb Echo
    static const float fxW[9][5] = { { 1,    1,    1,    1,    1 },
                                     { .5f,  .5f,  1,    1,    1 },
                                     { .7f,  .3f,  1,    .7f,  .7f },
                                     { 1,    .5f,  .5f,  .7f,  1.5f },
                                     { .5f,  2,    2,    1.5f, .7f },
                                     { .3f,  2,    1,    1,    1 },
                                     { 2.5f, 1,    1,    .7f,  .5f },
                                     { .3f,  1,    2,    2,    1 },
                                     { 1.5f, 1,    .5f,  1,    2 } };
    static const float pFx[9] = { .35f, .25f, .25f, .3f, .4f, .3f, .4f, .4f, .3f };
    static const float p808[9]   = { .3f, .7f, .8f, .4f, .2f, .1f, .3f, .2f, .1f };
    static const float pAfter[9] = { .35f, .4f, .4f, .3f, .8f, .5f, .8f, .5f, .2f };

    std::vector<float> w (bodyW[style], bodyW[style] + 10);
    if (! haveDrums) { w[4] *= 0.4f; w[5] *= 0.4f; w[1] += 1.0f; }
    const int numBody = 2 + rng.nextInt (2);
    for (int k = 0; k < numBody; ++k)
    {
        const int idx = weighted (w);
        w[(size_t) idx] = 0.0f;   // no repeats
        const T t = bodyTypes[idx];
        switch (t)
        {
            case T::Chops:     add (t, [&] (Move& m) { m.mode = style == Drill ? pick ({ 0, 1 }) : pick ({ 0, 0, 1, 2 }); m.division = pick ({ 2, 3, 3, 4 }); m.knob = 0.5f + 0.45f * rng.nextFloat(); }); break;
            case T::Filter:    add (t, [&] (Move& m)
                               {
                                   m.mode = style == House || style == EDM ? pick ({ 1, 1, 0 }) : style == Chill || style == HipHop ? pick ({ 0, 0, 3 }) : pick ({ 0, 0, 1, 2 });
                                   m.knob = m.mode == 1 ? 0.5f + 0.2f * rng.nextFloat() : 0.28f + 0.2f * rng.nextFloat();
                                   m.knob2 = 0.25f + 0.5f * rng.nextFloat();
                               }); break;
            case T::Pitch:     add (t, [&] (Move& m)
                               {
                                   m.semitones = style == EDM || style == Pop ? pick ({ 5, 7, 12, 12 }) : style == Bass ? pick ({ -12, -24, -12 })
                                               : pick ({ -24, -12, -12, -7, 5, 7, 12 });
                                   m.knob = 0.4f + 0.5f * rng.nextFloat();
                               }); break;
            case T::Atmos:     add (t, [&] (Move& m) { m.mode = style == Chill ? pick ({ 0, 3, 4 }) : style == Pop ? pick ({ 2, 3 }) : rng.nextInt (7); m.knob = 0.35f + 0.6f * rng.nextFloat(); m.knob2 = 0.3f + 0.45f * rng.nextFloat(); }); break;
            case T::DrumMoves: add (t, [&] (Move& m) { m.mode = style == EDM ? pick ({ 0, 2 }) : pick ({ 0, 0, 2, 1 }); m.knob = 0.6f + 0.35f * rng.nextFloat(); }); break;
            case T::Hats:      add (t, [&] (Move& m) { m.mode = style == Drill ? pick ({ 1, 1, 0 }) : style == Trap ? pick ({ 0, 1 }) : pick ({ 0, 1, 2 }); m.knob = 0.45f + 0.4f * rng.nextFloat(); }); break;
            case T::Stutter:   add (t, [&] (Move& m) { m.mode = style == Bass ? 1 : pick ({ 0, 1, 1, 2 }); m.division = pick ({ 1, 2, 2, 3 }); m.knob = 0.3f + 0.45f * rng.nextFloat(); }); break;
            case T::Riser:     add (t, [&] (Move& m) { m.mode = style == EDM || style == Bass ? pick ({ 0, 1, 1 }) : pick ({ 0, 0, 1, 2 }); m.division = pick ({ 6, 7, 7, 8 }); m.knob = 0.45f + 0.4f * rng.nextFloat(); }); break;
            case T::Pump:      add (t, [&] (Move& m) { m.mode = haveDrums ? pick ({ 3, 3, 0, 1, 2 }) : pick ({ 0, 0, 1, 2 }); m.division = pick ({ 4, 4, 3 }); m.knob = 0.4f + 0.45f * rng.nextFloat(); }); break;
            case T::RevCrash:  add (t, [&] (Move& m) { m.mode = pick ({ 0, 1, 2 }); m.division = pick ({ 5, 6, 6, 7 }); m.knob = 0.45f + 0.4f * rng.nextFloat(); }); break;
            default: break;
        }
    }

    if (rng.nextFloat() < p808[style])
        add (T::Bass808, [&] (Move& m) { m.mode = style == Trap || style == Drill ? 0 : pick ({ 0, 0, 1, 2 }); m.knob = 0.7f + 0.25f * rng.nextFloat(); });

    // the ending into the drop
    switch (weighted ({ endW[style], endW[style] + 7 }))
    {
        case 0: add (T::TapeStop, [&] (Move& m) { m.mode = pick ({ 0, 0, 0, 1 }); m.division = pick ({ 4, 5, 5, 6 }); m.knob = 0.3f + 0.5f * rng.nextFloat(); }); break;
        case 1: add (T::Reverse,  [&] (Move& m) { m.mode = pick ({ 0, 0, 1 }); m.division = pick ({ 3, 4, 5, 5, 6 }); m.knob = 0.7f + 0.3f * rng.nextFloat(); }); break;
        case 2:
            if (std::none_of (moves.begin(), moves.end(), [] (const Move& m) { return m.type == T::Stutter; }))
                add (T::Stutter, [&] (Move& m) { m.mode = 1; m.division = pick ({ 2, 3 }); m.knob = 0.25f + 0.3f * rng.nextFloat(); });
            break;
        case 3: add (T::Gap, [&] (Move& m) { m.mode = style == Trap || style == Drill || style == Bass ? 0 : pick ({ 0, 1, 2 }); m.division = pick ({ 3, 4, 4 }); m.knob = 0.85f + 0.15f * rng.nextFloat(); }); break;
        case 5: add (T::DelayThrow, [&] (Move& m) { m.mode = 0; m.division = pick ({ 3, 4, 4 }); m.knob = 0.5f + 0.35f * rng.nextFloat(); }); break;
        case 6: add (T::Scratch, [&] (Move& m)
                {
                    m.mode = style == Chill ? pick ({ 2, 2, 1 }) : (style == HipHop ? pick ({ 1, 1, 0, 2 }) : rng.nextInt (3));
                    m.division = m.mode == 0 ? pick ({ 4, 5 }) : pick ({ 4, 5, 5 });
                    m.knob = 0.35f + 0.5f * rng.nextFloat();
                }); break;
        default: break; // straight into the drop
    }

    // an fx layer on top
    if (rng.nextFloat() < pFx[style])
    {
        switch (weighted ({ fxW[style], fxW[style] + 5 }))
        {
            case 0: add (T::Bitcrush, [&] (Move& m) { m.mode = style == Bass ? pick ({ 2, 2, 1 }) : rng.nextInt (3); m.division = pick ({ 6, 7, 7 }); m.knob = 0.5f + 0.4f * rng.nextFloat(); }); break;
            case 1: add (T::Phaser,   [&] (Move& m) { m.mode = style == EDM ? 0 : pick ({ 0, 0, 1, 2 }); m.division = pick ({ 7, 8, 8 }); m.knob = 0.5f + 0.45f * rng.nextFloat(); }); break;
            case 2: add (T::Width,    [&] (Move& m) { m.mode = pick ({ 0, 0, 0, 2, 1 }); m.division = m.mode == 2 ? pick ({ 4, 5 }) : pick ({ 7, 8 }); m.knob = 0.7f + 0.3f * rng.nextFloat(); }); break;
            case 3: add (T::PreVerb,  [&] (Move& m) { m.mode = pick ({ 0, 0, 1, 2 }); m.division = pick ({ 5, 6, 6 }); m.knob = 0.4f + 0.4f * rng.nextFloat(); }); break;
            default:
                if (std::none_of (moves.begin(), moves.end(), [] (const Move& m) { return m.type == T::DelayThrow; }))
                    add (T::DelayThrow, [&] (Move& m) { m.mode = style == Chill || style == HipHop ? 2 : 1; m.division = pick ({ 3, 4 }); m.knob = 0.35f + 0.4f * rng.nextFloat(); });
                break;
        }
    }

    // something on the downbeat
    if (rng.nextFloat() < pAfter[style])
    {
        const bool boom = style == Bass || style == Trap || style == Drill ? rng.nextFloat() < 0.7f : rng.nextFloat() < 0.35f;
        add (boom ? T::Boom : T::Impact, [&] (Move& m) { m.mode = rng.nextInt (3); m.knob = 0.5f + 0.4f * rng.nextFloat(); });
    }

    std::stable_sort (moves.begin(), moves.end(), [] (const Move& a, const Move& b) { return canonicalOrder (a.type) < canonicalOrder (b.type); });
    return moves;
}

} // namespace km
