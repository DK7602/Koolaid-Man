#include "Model.h"
#include <atomic>

namespace km
{

const std::vector<Division>& divisions()
{
    static const std::vector<Division> d {
        { "1/64",  "1/64",   1.0 / 64.0 },
        { "1/32",  "1/32",   1.0 / 32.0 },
        { "1/16",  "1/16",   1.0 / 16.0 },
        { "1/8",   "1/8",    1.0 / 8.0 },
        { "1/4",   "1/4",    1.0 / 4.0 },
        { "1/2",   "1/2",    1.0 / 2.0 },
        { "1 BAR", "1 Bar",  -1.0 },
        { "2 BAR", "2 Bars", -2.0 },
        { "4 BAR", "4 Bars", -4.0 },
    };
    return d;
}

double divisionToBeats (int index, double beatsPerBar)
{
    const auto& d = divisions();
    index = juce::jlimit (0, (int) d.size() - 1, index);
    const double w = d[(size_t) index].wholeNotes;
    return w < 0 ? -w * beatsPerBar : w * 4.0;
}

bool moveHasLength (MoveType t)
{
    switch (t)
    {
        case MoveType::Reverse: case MoveType::TapeStop: case MoveType::Riser: case MoveType::RevCrash:
        case MoveType::Gap: case MoveType::Impact: case MoveType::Boom: case MoveType::Bitcrush:
        case MoveType::Phaser: case MoveType::Width: case MoveType::Scratch: case MoveType::PreVerb:
        case MoveType::Downlifter: case MoveType::FilterHandoff: case MoveType::BassSwap: case MoveType::EchoOut:
        case MoveType::ReverseIn: case MoveType::DrumFill: case MoveType::HalfTime: case MoveType::StopTime:
        case MoveType::VocalThrow: case MoveType::VocalChop: case MoveType::Radio: case MoveType::Freeze:
        case MoveType::Drive: case MoveType::Resonator:
            return true;
        default: break;
    }
    return false;
}

double moveLengthBeats (const Move& m, double beatsPerBar, double bpm)
{
    if (m.inSeconds && moveHasLength (m.type))
        return juce::jmax (0.01, (double) m.seconds) * juce::jmax (1.0, bpm) / 60.0;
    return divisionToBeats (m.division, beatsPerBar);
}

const std::vector<float>& secondsChoices()
{
    static const std::vector<float> c { 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 12.0f, 16.0f };
    return c;
}

juce::String moveLengthText (const Move& m, bool longForm)
{
    if (m.inSeconds && moveHasLength (m.type))
    {
        const float v = m.seconds;
        const juce::String num = std::abs (v - std::round (v)) < 1.0e-3f ? juce::String ((int) std::round (v)) : juce::String (v, v < 1.0f ? 2 : 1);
        return num + (longForm ? " s" : " SEC");
    }
    const auto& d = divisions();
    const auto& e = d[(size_t) juce::jlimit (0, (int) d.size() - 1, m.division)];
    return longForm ? juce::String (e.longLabel) : juce::String (e.label);
}

const juce::StringArray& atmosTypeNames()
{
    static const juce::StringArray names { "Hall", "Cathedral", "Shimmer", "Cloud", "Plate", "Deep Space", "Reverse Swell" };
    return names;
}

const char* typeName (MoveType t)
{
    switch (t)
    {
        case MoveType::Reverse:   return "Reverse";
        case MoveType::Chops:     return "Chop";
        case MoveType::Stutter:   return "Stutter";
        case MoveType::Pitch:     return "Pitch";
        case MoveType::TapeStop:  return "Tape Stop";
        case MoveType::Filter:    return "Filter";
        case MoveType::DrumMoves: return "Drums";
        case MoveType::Bass808:   return "808";
        case MoveType::Hats:      return "Hats";
        case MoveType::Atmos:     return "Atmos";
        case MoveType::Riser:     return "Riser";
        case MoveType::RevCrash:  return "Reverse Crash";
        case MoveType::Pump:      return "Pump";
        case MoveType::Gap:       return "Drop Gap";
        case MoveType::Impact:    return "Impact";
        case MoveType::Boom:      return "Sub Boom";
        case MoveType::DelayThrow: return "Delay Throw";
        case MoveType::Bitcrush:  return "Bitcrush";
        case MoveType::Phaser:    return "Phaser";
        case MoveType::Width:     return "Width";
        case MoveType::Scratch:   return "Vinyl";
        case MoveType::PreVerb:   return "Pre-Verb";
        case MoveType::Downlifter:    return "Downlifter";
        case MoveType::FilterHandoff: return "Filter Handoff";
        case MoveType::BassSwap:      return "Bass Swap";
        case MoveType::EchoOut:       return "Echo Out";
        case MoveType::ReverseIn:     return "Reverse In";
        case MoveType::DrumFill:      return "Drum Fill";
        case MoveType::HalfTime:      return "Half-Time";
        case MoveType::StopTime:      return "Stop-Time";
        case MoveType::VocalThrow:    return "Vocal Throw";
        case MoveType::VocalChop:     return "Vocal Chop";
        case MoveType::Radio:         return "Radio";
        case MoveType::Freeze:        return "Freeze";
        case MoveType::Drive:         return "Drive";
        case MoveType::Resonator:     return "Key Resonator";
        default: break;
    }
    return "";
}

const char* cardTitle (MoveType t)
{
    switch (t)
    {
        case MoveType::Reverse:   return "REVERSE";
        case MoveType::Chops:     return "CHOPS";
        case MoveType::Stutter:   return "STUTTER";
        case MoveType::Pitch:     return "PITCH";
        case MoveType::TapeStop:  return "TAPE STOP";
        case MoveType::Filter:    return "FILTERS";
        case MoveType::DrumMoves: return "DRUM MOVES";
        case MoveType::Bass808:   return "808 DETECT";
        case MoveType::Hats:      return "HAT DETECT";
        case MoveType::Atmos:     return "ATMOS REVERB";
        case MoveType::Riser:     return "NOISE RISER";
        case MoveType::RevCrash:  return "REVERSE CRASH";
        case MoveType::Pump:      return "SIDECHAIN PUMP";
        case MoveType::Gap:       return "DROP GAP";
        case MoveType::Impact:    return "IMPACT";
        case MoveType::Boom:      return "SUB BOOM";
        case MoveType::DelayThrow: return "DELAY THROW";
        case MoveType::Bitcrush:  return "BITCRUSH";
        case MoveType::Phaser:    return "PHASER";
        case MoveType::Width:     return "STEREO WIDTH";
        case MoveType::Scratch:   return "VINYL SCRATCH";
        case MoveType::PreVerb:   return "PRE-VERB";
        case MoveType::Downlifter:    return "DOWNLIFTER";
        case MoveType::FilterHandoff: return "FILTER HANDOFF";
        case MoveType::BassSwap:      return "BASS SWAP";
        case MoveType::EchoOut:       return "ECHO OUT";
        case MoveType::ReverseIn:     return "REVERSE IN";
        case MoveType::DrumFill:      return "DRUM FILL";
        case MoveType::HalfTime:      return "HALF-TIME";
        case MoveType::StopTime:      return "STOP-TIME";
        case MoveType::VocalThrow:    return "VOCAL THROW";
        case MoveType::VocalChop:     return "VOCAL CHOP";
        case MoveType::Radio:         return "RADIO";
        case MoveType::Freeze:        return "FREEZE";
        case MoveType::Drive:         return "DRIVE";
        case MoveType::Resonator:     return "KEY RESONATOR";
        default: break;
    }
    return "";
}

juce::StringArray modeNames (MoveType t)
{
    switch (t)
    {
        case MoveType::Reverse:   return { "Into The Drop", "Pre-verse (Downbeat)", "Whole Zone" };
        case MoveType::Chops:     return { "Gate", "Shuffle", "Tremolo" };
        case MoveType::Stutter:   return { "Repeat", "Accelerate", "Beat Repeat" };
        case MoveType::Pitch:     return { "Ramp", "Static" };
        case MoveType::TapeStop:  return { "Stop", "Spin-Up" };
        case MoveType::Filter:    return { "LP Sweep", "HP Sweep", "BP Sweep", "LP Static", "HP Static" };
        case MoveType::DrumMoves: return { "Fill", "Gate", "Roll" };
        case MoveType::Bass808:   return { "Slide Down", "Slide Up", "Sub Swell" };
        case MoveType::Hats:      return { "Roll", "Triplet Roll", "Open Hats" };
        case MoveType::Atmos:     return atmosTypeNames();
        case MoveType::Riser:     return { "Noise Sweep", "Uplifter", "Snare Wash" };
        case MoveType::RevCrash:  return { "Crash", "Splash", "Dark Wash" };
        case MoveType::Pump:      return { "Smooth", "Hard", "Rising", "Follow Kick" };
        case MoveType::Gap:       return { "Silence", "Low-pass", "High-pass" };
        case MoveType::Impact:    return { "Hit + Crash", "Hit Only", "Crash + Downlifter" };
        case MoveType::Boom:      return { "Deep", "Punchy", "Long Dive" };
        case MoveType::DelayThrow: return { "Throw", "Ping-Pong Build", "Tape Echo" };
        case MoveType::Bitcrush:  return { "Bit Ramp", "Downsample", "Full Crush" };
        case MoveType::Phaser:    return { "Barber-Pole Rise", "Phaser Sweep", "Flanger" };
        case MoveType::Width:     return { "Collapse To Mono", "Widen Out", "Mono Snap" };
        case MoveType::Scratch:   return { "Baby Scratch", "Rewind", "Brake" };
        case MoveType::PreVerb:   return { "Downbeat", "Drop Bar", "Snare" };
        case MoveType::Downlifter:    return { "Noise Fall", "Sub Drop", "Noise + Sub" };
        case MoveType::FilterHandoff: return { "LP Out > HP In", "HP Out > LP In", "LP Out Only" };
        case MoveType::BassSwap:      return { "Kill Old Bass", "Late New Bass", "Full Swap" };
        case MoveType::EchoOut:       return { "Straight", "Ping-Pong", "Tape" };
        case MoveType::ReverseIn:     return { "Dry", "Swell", "Gated" };
        case MoveType::DrumFill:      return { "Snare Run", "Kick Run", "Trap Fill", "Tom Fill" };
        case MoveType::HalfTime:      return { "Half-Time", "Double-Time", "Tape Slow-Down" };
        case MoveType::StopTime:      return { "Keep Lows", "Keep Highs", "Keep Vocal", "Hits Only" };
        case MoveType::VocalThrow:    return { "Echo Throw", "Reverb Throw", "Echo + Verb" };
        case MoveType::VocalChop:     return { "Stutter", "Scale Climb", "Glitch" };
        case MoveType::Radio:         return { "Radio", "Telephone", "Megaphone" };
        case MoveType::Freeze:        return { "Hold", "Swell", "Fade Out" };
        case MoveType::Drive:         return { "Tape", "Tube", "Overdrive" };
        case MoveType::Resonator:     return { "Metallic", "Strings", "Glass" };
        default: break;
    }
    return {};
}

juce::String knobName (MoveType t, int which)
{
    switch (t)
    {
        case MoveType::Reverse:   return "Mix";
        case MoveType::Chops:     return "Depth";
        case MoveType::Stutter:   return "Span";
        case MoveType::Pitch:     return "Curve";
        case MoveType::TapeStop:  return "Brake";
        case MoveType::Filter:    return which == 0 ? "Cutoff" : "Res";
        case MoveType::DrumMoves: return "Level";
        case MoveType::Bass808:   return "Sens";
        case MoveType::Hats:      return "Sens";
        case MoveType::Atmos:     return which == 0 ? "Size" : "Mix";
        case MoveType::Riser:
        case MoveType::RevCrash:
        case MoveType::Impact:
        case MoveType::Boom:      return "Level";
        case MoveType::Pump:
        case MoveType::Gap:       return "Depth";
        case MoveType::DelayThrow: return "Feedback";
        case MoveType::Bitcrush:  return "Crush";
        case MoveType::Phaser:    return "Depth";
        case MoveType::Width:     return "Amount";
        case MoveType::Scratch:   return "Speed";
        case MoveType::PreVerb:   return "Level";
        case MoveType::Downlifter:    return "Level";
        case MoveType::FilterHandoff: return "Depth";
        case MoveType::BassSwap:      return "X-Over";
        case MoveType::EchoOut:       return "Feedback";
        case MoveType::ReverseIn:     return "Level";
        case MoveType::DrumFill:      return "Level";
        case MoveType::HalfTime:      return "Mix";
        case MoveType::StopTime:      return "Depth";
        case MoveType::VocalThrow:    return "Amount";
        case MoveType::VocalChop:     return "Level";
        case MoveType::Radio:         return "Amount";
        case MoveType::Freeze:        return "Mix";
        case MoveType::Drive:         return "Drive";
        case MoveType::Resonator:     return "Level";
        default: break;
    }
    return {};
}

static double stutterSpanBars (float knob) { return std::pow (2.0, -2.0 + 4.0 * (double) knob); }
static double filterCutoffHz (float knob)  { return 20.0 * std::pow (1000.0, (double) knob); }
double bassSwapCrossover (float knob)      { return 60.0 * std::pow (5.0, (double) juce::jlimit (0.0f, 1.0f, knob)); }

juce::String knobValueText (const Move& m, int which)
{
    const float v = which == 0 ? m.knob : m.knob2;
    switch (m.type)
    {
        case MoveType::Stutter:
        {
            const double bars = stutterSpanBars (v);
            return bars < 1.0 ? juce::String (bars * 4.0, 1) + " beats" : juce::String (bars, 1) + " bars";
        }
        case MoveType::Filter:
            if (which == 0)
            {
                const double hz = filterCutoffHz (v);
                return hz >= 1000.0 ? juce::String (hz / 1000.0, 1) + " kHz" : juce::String ((int) hz) + " Hz";
            }
            break;
        case MoveType::BassSwap:
            if (which == 0) return juce::String ((int) std::round (bassSwapCrossover (v))) + " Hz";
            break;
        default: break;
    }
    return juce::String (juce::roundToInt (v * 100.0f)) + "%";
}

const juce::StringArray& curveNames()
{
    static const juce::StringArray names { "Auto", "Linear", "Ease In", "Ease Out", "S-Curve", "Late Rush", "Steps", "Custom",
                                           "Fall (Strong First)", "Dip & Rise" };
    return names;
}

const std::vector<int>& curveMenuOrder()
{
    static const std::vector<int> order { curveAuto, curveLinear, curveEaseIn, curveEaseOut, curveS, curveLate, curveSteps,
                                          curveFall, curveDip, curveCustom };
    return order;
}

bool moveHasRamp (const Move& m)
{
    switch (m.type)
    {
        case MoveType::Pitch:     return m.mode == 0;
        case MoveType::Filter:    return m.mode <= 2;
        case MoveType::Atmos:
        case MoveType::Riser:
        case MoveType::Bass808:
        case MoveType::Hats:      return true;
        case MoveType::DrumMoves: return m.mode != 1;
        case MoveType::Pump:      return m.mode == 2;
        case MoveType::DelayThrow: return m.mode != 0;
        case MoveType::Bitcrush:
        case MoveType::Phaser:
        case MoveType::PreVerb:   return true;
        case MoveType::Width:     return m.mode != 2;
        case MoveType::Downlifter:
        case MoveType::FilterHandoff:
        case MoveType::ReverseIn:
        case MoveType::DrumFill:  return true;
        case MoveType::BassSwap:  return m.mode != 1;
        default: break;
    }
    return false;
}

double shapeCurve (const Move& m, double t, double autoPow)
{
    t = juce::jlimit (0.0, 1.0, t);
    if (movePlaysIn (m))
        t = 1.0 - t;   // IN side: full at the seam, fading out across the new section
    switch (m.curve)
    {
        case curveLinear:  return t;
        case curveEaseIn:  return std::pow (t, 2.2);
        case curveEaseOut: return 1.0 - std::pow (1.0 - t, 2.2);
        case curveS:       return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);   // smootherstep
        case curveLate:    return std::pow (t, 5.0);
        case curveSteps:   return juce::jmin (1.0, std::floor (t * 4.0 + 1.0e-9) / 3.0);   // 4 steps, full on the last
        case curveFall:    return 1.0 - t * t * (3.0 - 2.0 * t);                                  // full first, easing away
        case curveDip:     return 1.0 - 0.8 * std::sin (juce::MathConstants<double>::pi * t);     // full, a dip, full again
        case curveCustom:
        {
            const double x = t * 15.0;
            const int i = juce::jmin (14, (int) x);
            const double f = x - i;
            return juce::jlimit (0.0, 1.0, (double) m.curvePoints[(size_t) i] * (1.0 - f) + (double) m.curvePoints[(size_t) i + 1] * f);
        }
        default: break;
    }
    return std::pow (t, autoPow);
}

juce::String Move::stackLabel() const
{
    if (movePlaysIn (*this))   // after the seam
    {
        Move c = *this;
        c.onIn = false;
        return "IN: " + c.stackLabel();
    }
    if (keepSong && playsAfterDrop (type))   // (the song stays at full volume under it)
    {
        Move c = *this;
        c.keepSong = false;
        const auto l = c.stackLabel();
        return l.endsWithChar (')') ? l.dropLastCharacters (1) + ", Song on Top)" : l + " (Song on Top)";
    }
    const auto& d = divisions();
    const juce::String div = moveLengthText (*this, true);
    const auto modes = modeNames (type);
    const juce::String modeName = modes[juce::jlimit (0, juce::jmax (0, modes.size() - 1), mode)];
    const juce::String sampleLabel = "\"" + (sampleName.length() > 14 ? sampleName.substring (0, 13) + "..." : sampleName) + "\"";

    switch (type)
    {
        case MoveType::Reverse:
        {
            juce::String len = div.containsChar ('/') ? div + " Bar" : div;
            return mode == 0 ? "Reverse (" + len + ")" : "Reverse (" + len + ", " + (mode == 1 ? "Pre-verse" : "Zone") + ")";
        }
        case MoveType::Chops:     return "Chop (" + div + ", " + modeName + ")";
        case MoveType::Stutter:   return mode == 0 ? "Stutter (" + div + ")" : "Stutter (" + div + ", " + modeName + ")";
        case MoveType::Pitch:
        {
            juce::String st = (semitones > 0 ? "+" : (semitones < 0 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x93")) : juce::String()))
                              + juce::String (std::abs (semitones)) + " st";
            return mode == 0 ? "Pitch (" + st + ")" : "Pitch (" + st + ", Static)";
        }
        case MoveType::TapeStop:  return (mode == 0 ? "Tape Stop (" : "Tape Spin-Up (") + div + ")";
        case MoveType::Filter:    return "Filter (" + modeName + ")";
        case MoveType::DrumMoves: return "Drum " + modeName + " (Snare)";
        case MoveType::Bass808:   return "808 (" + modeName + ")";
        case MoveType::Hats:      return "Hats (" + modeName + ")";
        case MoveType::Atmos:     return "Atmos (" + modeName + ")";
        case MoveType::Riser:     return "Riser (" + div + ", " + (hasSample() ? sampleLabel : modeName) + ")";
        case MoveType::RevCrash:  return "Reverse Crash (" + div + (hasSample() ? ", " + sampleLabel : juce::String()) + ")";
        case MoveType::Pump:      return "Pump (" + div + ", " + modeName + ")";
        case MoveType::Gap:       return "Drop Gap (" + div + ", " + modeName + ")";
        case MoveType::Impact:    return "Impact (" + (hasSample() ? sampleLabel : modeName) + ")";
        case MoveType::Boom:      return "Sub Boom (" + (hasSample() ? sampleLabel : modeName) + ")";
        case MoveType::DelayThrow:
            return juce::String (mode == 0 ? "Delay Throw (" : (mode == 1 ? "Ping-Pong (" : "Tape Echo (")) + div + ")";
        case MoveType::Bitcrush:
            return juce::String (mode == 0 ? "Bitcrush (" : (mode == 1 ? "Downsample (" : "Full Crush (")) + div + ")";
        case MoveType::Phaser:
            return juce::String (mode == 0 ? "Barber-Pole (" : (mode == 1 ? "Phaser (" : "Flanger (")) + div + ")";
        case MoveType::Width:
            return juce::String (mode == 0 ? "Mono Collapse (" : (mode == 1 ? "Widen (" : "Mono Snap (")) + div + ")";
        case MoveType::Scratch:
            return juce::String (mode == 0 ? "Scratch (" : (mode == 1 ? "Rewind (" : "Vinyl Brake (")) + div + ")";
        case MoveType::PreVerb:   return "Pre-Verb (" + div + ", " + modeName + ")";
        case MoveType::Downlifter:
            return "Downlifter (" + div + ", " + (hasSample() ? sampleLabel : modeName) + ")";
        case MoveType::FilterHandoff: case MoveType::BassSwap: case MoveType::EchoOut: case MoveType::ReverseIn:
        case MoveType::DrumFill: case MoveType::HalfTime: case MoveType::StopTime:
        case MoveType::VocalThrow: case MoveType::VocalChop: case MoveType::Radio: case MoveType::Freeze:
        case MoveType::Drive: case MoveType::Resonator:
            return juce::String (typeName (type)) + " (" + div + ", " + modeName + ")";
        default: break;
    }
    return {};
}

Move defaultMove (MoveType t)
{
    Move m;
    m.type = t;
    switch (t)
    {
        case MoveType::Reverse:   m.division = 5; m.knob = 0.85f; break;
        case MoveType::Chops:     m.division = 3; m.knob = 0.80f; break;
        case MoveType::Stutter:   m.division = 2; m.knob = 0.50f; break;
        case MoveType::Pitch:     m.semitones = -12; m.knob = 0.62f; break;
        case MoveType::TapeStop:  m.division = 5; m.knob = 0.50f; break;
        case MoveType::Filter:    m.knob = 0.38f; m.knob2 = 0.55f; break;
        case MoveType::DrumMoves: m.knob = 0.8f; break;
        case MoveType::Bass808:   m.knob = 0.8f; break;
        case MoveType::Hats:      m.knob = 0.7f; break;
        case MoveType::Atmos:     m.knob = 0.6f; m.knob2 = 0.45f; m.mode = 1; break;
        case MoveType::Riser:     m.division = 7; m.knob = 0.6f; break;     // 2 bars
        case MoveType::RevCrash:  m.division = 6; m.knob = 0.6f; break;     // 1 bar
        case MoveType::Pump:      m.division = 4; m.knob = 0.6f; break;     // 1/4
        case MoveType::Gap:       m.division = 4; m.knob = 1.0f; break;     // 1/4 (one beat)
        case MoveType::Impact:    m.division = 7; m.knob = 0.7f; break;     // 2-bar tail
        case MoveType::Boom:      m.division = 6; m.knob = 0.7f; break;     // 1 bar
        case MoveType::DelayThrow: m.division = 4; m.knob = 0.65f; break;   // 1/4 echoes
        case MoveType::Bitcrush:  m.division = 7; m.knob = 0.7f; break;     // 2 bars
        case MoveType::Phaser:    m.division = 8; m.knob = 0.7f; break;     // 4 bars
        case MoveType::Width:     m.division = 8; m.knob = 0.9f; break;     // 4 bars
        case MoveType::Scratch:   m.division = 5; m.knob = 0.55f; break;    // 1/2
        case MoveType::PreVerb:   m.division = 6; m.knob = 0.6f; break;     // 1 bar
        case MoveType::Downlifter:    m.division = 7; m.knob = 0.6f; break;  // 2 bars after the seam
        case MoveType::FilterHandoff: m.division = 6; m.knob = 0.6f; break;  // 1 bar
        case MoveType::BassSwap:      m.division = 4; m.knob = 0.5f; break;  // 1 beat, ~134 Hz
        case MoveType::EchoOut:       m.division = 4; m.knob = 0.6f; break;  // 1/4 echoes
        case MoveType::ReverseIn:     m.division = 4; m.knob = 0.7f; break;  // 1 beat
        case MoveType::DrumFill:      m.division = 5; m.knob = 0.75f; break; // 2 beats
        case MoveType::HalfTime:      m.division = 6; m.knob = 1.0f; break;  // 1 bar
        case MoveType::StopTime:      m.division = 5; m.knob = 1.0f; break;  // 2 beats
        case MoveType::VocalThrow:    m.division = 5; m.knob = 0.6f; break;  // the last 2 beats of the vocal
        case MoveType::VocalChop:     m.division = 6; m.knob = 0.75f; break; // 1 bar
        case MoveType::Radio:         m.division = 6; m.knob = 0.8f; break;  // 1 bar
        case MoveType::Freeze:        m.division = 5; m.knob = 1.0f; break;  // 2 beats
        case MoveType::Drive:         m.division = 7; m.knob = 0.6f; break;  // 2 bars
        case MoveType::Resonator:     m.division = 7; m.knob = 0.6f; break;  // 2 bars
        default: break;
    }
    return m;
}

int canonicalOrder (MoveType t)
{
    switch (t)
    {
        case MoveType::DrumMoves: return 0;
        case MoveType::Hats:      return 1;
        case MoveType::Pump:      return 2;
        case MoveType::Chops:     return 3;
        case MoveType::Stutter:   return 4;
        case MoveType::Pitch:     return 5;
        case MoveType::Filter:    return 6;
        case MoveType::Bitcrush:  return 7;
        case MoveType::Phaser:    return 8;
        case MoveType::Riser:     return 9;
        case MoveType::RevCrash:  return 10;
        case MoveType::Atmos:     return 11;
        case MoveType::DelayThrow: return 12;
        case MoveType::Bass808:   return 13;
        case MoveType::Reverse:   return 14;
        case MoveType::Scratch:   return 15;
        case MoveType::TapeStop:  return 16;
        case MoveType::Width:     return 17;
        case MoveType::PreVerb:   return 18;
        case MoveType::Gap:       return 19;
        case MoveType::Impact:    return 20;
        case MoveType::Boom:      return 21;
        case MoveType::HalfTime:      return -1;   // re-times the audio: first
        case MoveType::DrumFill:      return 0;
        case MoveType::FilterHandoff: return 6;
        case MoveType::BassSwap:      return 7;
        case MoveType::EchoOut:       return 12;
        case MoveType::ReverseIn:     return 18;
        case MoveType::StopTime:      return 19;
        case MoveType::Downlifter:    return 21;
        case MoveType::VocalChop:     return 4;
        case MoveType::Radio:         return 6;
        case MoveType::Drive:         return 7;
        case MoveType::Resonator:     return 11;
        case MoveType::VocalThrow:    return 12;
        case MoveType::Freeze:        return 18;
        default: break;
    }
    return 22;
}

juce::ValueTree Move::toTree() const
{
    juce::ValueTree t ("MOVE");
    t.setProperty ("type", (int) type, nullptr);
    t.setProperty ("enabled", enabled, nullptr);
    t.setProperty ("division", division, nullptr);
    t.setProperty ("semitones", semitones, nullptr);
    t.setProperty ("knob", knob, nullptr);
    t.setProperty ("knob2", knob2, nullptr);
    t.setProperty ("mode", mode, nullptr);
    t.setProperty ("seed", (int) seed, nullptr);
    if (customRegion)
    {
        t.setProperty ("regionStart", regionStart, nullptr);
        t.setProperty ("regionEnd", regionEnd, nullptr);
    }
    if (tensionLink)
        t.setProperty ("tensionLink", true, nullptr);
    if (onIn)
        t.setProperty ("onIn", true, nullptr);
    if (keepSong)
        t.setProperty ("keepSong", true, nullptr);
    if (locked)
        t.setProperty ("locked", true, nullptr);
    if (inSeconds)
    {
        t.setProperty ("inSeconds", true, nullptr);
        t.setProperty ("seconds", seconds, nullptr);
    }
    if (sampleId.isNotEmpty())
    {
        t.setProperty ("sampleId", sampleId, nullptr);
        t.setProperty ("sampleName", sampleName, nullptr);
        t.setProperty ("samplePath", samplePath, nullptr);
    }
    if (patternOn)
        t.setProperty ("patternOn", true, nullptr);
    if (pattern != 0xffffu)
        t.setProperty ("pattern", (int) (pattern & 0xffffu), nullptr);
    if (curve != 0)
    {
        t.setProperty ("curve", curve, nullptr);
        if (curve == curveCustom)
        {
            juce::StringArray pts;
            for (auto v : curvePoints) pts.add (juce::String (v, 4));
            t.setProperty ("curvePoints", pts.joinIntoString (" "), nullptr);
        }
    }
    return t;
}

Move Move::fromTree (const juce::ValueTree& t)
{
    Move m = defaultMove ((MoveType) juce::jlimit (0, numMoveTypes - 1, (int) t.getProperty ("type", 0)));
    // (NaN slips through a plain jlimit: damaged projects get the default instead)
    auto fl = [&t] (const char* name, float fallback, float lo, float hi)
    {
        const float v = (float) (double) t.getProperty (name, fallback);
        return std::isfinite (v) ? juce::jlimit (lo, hi, v) : fallback;
    };
    m.enabled   = t.getProperty ("enabled", true);
    m.division  = juce::jlimit (0, (int) divisions().size() - 1, (int) t.getProperty ("division", m.division));
    m.semitones = juce::jlimit (-24, 24, (int) t.getProperty ("semitones", m.semitones));
    m.knob      = fl ("knob", m.knob, 0.0f, 1.0f);
    m.knob2     = fl ("knob2", m.knob2, 0.0f, 1.0f);
    m.mode      = juce::jlimit (0, juce::jmax (0, modeNames (m.type).size() - 1), (int) t.getProperty ("mode", m.mode));
    m.seed      = (juce::uint32) (int) t.getProperty ("seed", 1);
    m.tensionLink = t.getProperty ("tensionLink", false);
    m.locked = t.getProperty ("locked", false);
    m.onIn = (bool) t.getProperty ("onIn", false) && moveCanPlayIn (m.type);
    m.keepSong = (bool) t.getProperty ("keepSong", false) && playsAfterDrop (m.type);
    m.inSeconds = t.getProperty ("inSeconds", false);
    m.seconds = fl ("seconds", 2.0f, 0.05f, 60.0f);
    m.sampleId = t.getProperty ("sampleId").toString();
    m.sampleName = t.getProperty ("sampleName").toString();
    m.samplePath = t.getProperty ("samplePath").toString();
    m.patternOn = t.getProperty ("patternOn", false);
    m.pattern = (juce::uint32) (int) t.getProperty ("pattern", 0xffff) & 0xffffu;
    m.curve = juce::jlimit (0, numCurveShapes - 1, (int) t.getProperty ("curve", 0));
    {
        auto pts = juce::StringArray::fromTokens (t.getProperty ("curvePoints").toString(), " ", "");
        pts.removeEmptyStrings();
        if (pts.size() == 16)
            for (int i = 0; i < 16; ++i)
            {
                const float v = pts[i].getFloatValue();
                m.curvePoints[(size_t) i] = std::isfinite (v) ? juce::jlimit (0.0f, 1.0f, v) : 0.0f;
            }
    }
    m.customRegion = t.hasProperty ("regionStart") && t.hasProperty ("regionEnd");
    if (m.customRegion)
    {
        m.regionStart = t.getProperty ("regionStart");
        m.regionEnd = t.getProperty ("regionEnd");
        if (! std::isfinite (m.regionStart) || ! std::isfinite (m.regionEnd)) m.customRegion = false;
        m.regionStart = std::isfinite (m.regionStart) ? juce::jlimit (-4096.0, 4096.0, m.regionStart) : -4.0;
        m.regionEnd = std::isfinite (m.regionEnd) ? juce::jlimit (-4096.0, 4096.0, m.regionEnd) : 0.0;
        if (m.regionEnd - m.regionStart < 0.0625) m.customRegion = false;
    }
    return m;
}

bool Move::operator== (const Move& o) const
{
    return type == o.type && enabled == o.enabled && division == o.division && semitones == o.semitones
        && knob == o.knob && knob2 == o.knob2 && mode == o.mode && seed == o.seed
        && customRegion == o.customRegion && (! customRegion || (regionStart == o.regionStart && regionEnd == o.regionEnd))
        && curve == o.curve && (curve != curveCustom || curvePoints == o.curvePoints) && tensionLink == o.tensionLink && locked == o.locked
        && patternOn == o.patternOn && pattern == o.pattern && sampleId == o.sampleId
        && inSeconds == o.inSeconds && (! inSeconds || seconds == o.seconds) && onIn == o.onIn
        && keepSong == o.keepSong;
}

juce::String keyName (int tonic, bool minor)
{
    static const char* names[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return juce::String (names[((tonic % 12) + 12) % 12]) + (minor ? " minor" : " major");
}

juce::String keyShortName (int tonic, bool minor)
{
    static const char* names[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return juce::String (names[((tonic % 12) + 12) % 12]) + (minor ? "m" : "");
}

double pitchClassHz (int tonic, double lowHz)
{
    double f = 440.0 * std::pow (2.0, ((((tonic % 12) + 12) % 12) - 9) / 12.0);   // in the A4 octave
    while (f >= 2.0 * lowHz) f *= 0.5;
    while (f < lowHz) f *= 2.0;
    return f;
}

juce::StringArray playbackModeNames()   { return { "PRE-DROP", "FULL CLIP", "INTO THE DROP", "ORIGINAL (A/B)" }; }
juce::StringArray exportFormatNames()   { return { "WAV (16-BIT)", "WAV (24-BIT)", "WAV (32 FLOAT)", "AIFF (24-BIT)" }; }

double DropModel::clipLengthBeats() const
{
    if (music == nullptr || music->sampleRate <= 0)
        return 0.0;
    if (tempoChanges.empty()) return music->audio.getNumSamples() / samplesPerBeat (music->sampleRate);
    return sampleToBeat ((double) music->audio.getNumSamples(), music->sampleRate);
}

double DropModel::bpmAt (double beat) const noexcept
{
    double t = bpm;
    for (const auto& c : tempoChanges)
    {
        if (c.beat > beat) break;
        t = c.bpm;
    }
    return juce::jmax (1.0, t);
}

double tempoSecondsAt (double bpm, const std::vector<TempoChange>& changes, double beat) noexcept
{
    double at = 0.0, sec = 0.0, t = juce::jmax (1.0, bpm);
    if (changes.empty()) return beat * 60.0 / t;
    // (before the start, negative beats, the first tempo carries on backwards)
    for (const auto& c : changes)
    {
        if (c.beat >= beat) break;
        sec += (c.beat - at) * 60.0 / t;
        at = c.beat;
        t = juce::jmax (1.0, c.bpm);
    }
    return sec + (beat - at) * 60.0 / t;
}

double tempoBeatAtSeconds (double bpm, const std::vector<TempoChange>& changes, double seconds) noexcept
{
    double at = 0.0, sec = 0.0, t = juce::jmax (1.0, bpm);
    if (changes.empty()) return seconds * t / 60.0;
    for (const auto& c : changes)
    {
        const double next = sec + (c.beat - at) * 60.0 / t;
        if (next >= seconds) break;
        sec = next;
        at = c.beat;
        t = juce::jmax (1.0, c.bpm);
    }
    return at + (seconds - sec) * t / 60.0;
}

void addSpan (Spans& spans, juce::int64 start, juce::int64 end)
{
    if (end <= start) return;
    Spans out;
    out.reserve (spans.size() + 1);
    bool placed = false;
    for (const auto& [a, b] : spans)
    {
        if (b < start) { out.push_back ({ a, b }); continue; }
        if (a > end)
        {
            if (! placed) { out.push_back ({ start, end }); placed = true; }
            out.push_back ({ a, b });
            continue;
        }
        start = juce::jmin (start, a);   // touching or overlapping: one span
        end = juce::jmax (end, b);
    }
    if (! placed) out.push_back ({ start, end });
    spans = std::move (out);
}

juce::int64 spanOverlap (const Spans& spans, juce::int64 start, juce::int64 end) noexcept
{
    juce::int64 n = 0;
    for (const auto& [a, b] : spans)
        if (b > start && a < end) n += juce::jmin (b, end) - juce::jmax (a, start);
    return n;
}

Spans movedSpans (const Spans& spans, juce::int64 by, juce::int64 length, double scale)
{
    Spans out;
    for (const auto& [a, b] : spans)
    {
        const auto s = juce::jmax<juce::int64> (0, (juce::int64) std::llround ((double) a * scale) + by);
        const auto e = juce::jmin (length, (juce::int64) std::llround ((double) b * scale) + by);
        addSpan (out, s, e);
    }
    return out;
}

juce::String spansToText (const Spans& spans)
{
    juce::StringArray parts;
    for (const auto& [a, b] : spans) parts.add (juce::String (a) + ":" + juce::String (b));
    return parts.joinIntoString (";");
}

Spans spansFromText (const juce::String& text)
{
    Spans out;
    for (const auto& part : juce::StringArray::fromTokens (text, ";", ""))
    {
        const auto a = part.upToFirstOccurrenceOf (":", false, false).trim(), b = part.fromFirstOccurrenceOf (":", false, false).trim();
        if (a.isEmpty() || b.isEmpty() || ! a.containsOnly ("0123456789") || ! b.containsOnly ("0123456789")) continue;
        addSpan (out, a.getLargeIntValue(), b.getLargeIntValue());
    }
    return out;
}

juce::uint64 newClipLineage()
{
    static std::atomic<juce::uint64> next { 1 };
    return next.fetch_add (1);
}

bool ClipData::sameRangeAs (const ClipData& older, juce::int64 start, juce::int64 end) const
{
    if (&older == this) return true;
    if (lineage == 0 || older.lineage != lineage || older.version > version
        || older.audio.getNumSamples() != audio.getNumSamples() || older.sampleRate != sampleRate)
        return false;
    if (version > older.version && (patches.empty() || patches.front().version > older.version + 1))
        return false;   // the history doesn't reach back that far
    for (const auto& p : patches)
        if (p.version > older.version && p.start < end && p.end > start)
            return false;
    return true;
}

double tempoChangePoint (double p0, double p1, double bpm0, double bpm1, double seconds) noexcept
{
    if (! (bpm0 > 0.0 && bpm1 > 0.0) || p1 <= p0) return p1;
    const double a = 60.0 / bpm0, b = 60.0 / bpm1;   // seconds per beat before / after
    if (std::abs (a - b) < 1.0e-12) return p1;
    // seconds = (x - p0) a + (p1 - x) b
    double x = juce::jlimit (p0, p1, (seconds + p0 * a - p1 * b) / (a - b));
    const double tol = juce::jmax (0.03, 0.25 * (p1 - p0));
    const double q = std::round (x * 4.0) / 4.0;
    if (q >= p0 - tol && q <= p1 + tol) return q;
    return std::round (x * 1024.0) / 1024.0;
}

void TempoChangeRefiner::start (double ppq, double bpm) noexcept
{
    lastPpq = anchorPpq = ppq;
    lastBpm = anchorBpm = bpm;
    sinceAnchor = 0.0;
    pendingAt = -1.0;
    evenSince = 0;
    clock = 0.0;
    forgetEarlier();
    remember (ppq, bpm);
}

void TempoChangeRefiner::remember (double ppq, double bpm) noexcept
{
    if (ringCount > 0)
    {
        const auto& newest = ring[(size_t) ((ringStart + ringCount - 1) % ringSize)];
        if (clock - newest.at < 0.05) return;
    }
    // (only the oldest within about 1.5 s is ever used)
    while (ringCount > 0 && clock - ring[(size_t) ringStart].at > 1.5 && ringCount > 1
           && clock - ring[(size_t) ((ringStart + 1) % ringSize)].at >= 0.5)
    {
        ringStart = (ringStart + 1) % ringSize;
        --ringCount;
    }
    if (ringCount == ringSize)
    {
        ringStart = (ringStart + 1) % ringSize;
        --ringCount;
    }
    ring[(size_t) ((ringStart + ringCount) % ringSize)] = { ppq, bpm, clock };
    ++ringCount;
}

TempoChangeRefiner::Change TempoChangeRefiner::flush() noexcept
{
    Change c;
    if (pendingAt >= 0.0) c = { pendingAt, pendingTo };
    pendingAt = -1.0;
    return c;
}

TempoChangeRefiner::Change TempoChangeRefiner::next (double ppq, double bpm, double seconds, double found) noexcept
{
    Change out;
    // (a DAW's position is a double worked out from its sample count: ran evenly means to a
    // fraction of a sample, so a change that starts right at the end of a block isn't missed)
    // (to about a sample: 2e-5 beats, or more at a fast tempo)
    const bool even = std::abs (ppq - (lastPpq + seconds * lastBpm / 60.0)) < std::max (2.0e-5, 2.5e-5 * lastBpm / 60.0);
    sinceAnchor += seconds;
    clock += seconds;
    if (found >= 0.0)
    {
        // a second change before the first was measured (a ramp): that one stays where it was
        // put, and this one is measured from the block before it
        if (pendingAt >= 0.0) out = flush();
        if (! out.valid() && ringCount > 0 && std::abs (ring[(size_t) ringStart].bpm - lastBpm) < 1.0e-9)
        {
            // from well before it (see Anchor)
            const auto& a = ring[(size_t) ringStart];
            anchorPpq = a.ppq;
            anchorBpm = a.bpm;
            sinceAnchor = clock - a.at;
        }
        else if (out.valid() || std::abs (anchorBpm - lastBpm) > 1.0e-9)
        {
            anchorPpq = lastPpq;
            anchorBpm = lastBpm;
            sinceAnchor = seconds;
        }
        forgetEarlier();
        pendingAt = found;
        pendingFrom = lastBpm;
        pendingTo = bpm;
        pendingAfter = 0.0;
        evenSince = 0;
    }
    else if (pendingAt >= 0.0)
    {
        pendingAfter += seconds;
        evenSince = even ? evenSince + 1 : 0;
        // (0.3 s at least: past where a DAW that told it late puts its position right)
        if ((evenSince >= 3 && pendingAfter >= 0.3) || pendingAfter > 2.0)
        {
            // seconds since the anchor = (x - anchor) at the old tempo + (now - x) at the new one
            double x = pendingAt;
            const double a = 60.0 / pendingFrom, b = 60.0 / pendingTo;
            if (evenSince >= 3 && std::abs (a - b) > 1.0e-9)
            {
                const double m = (sinceAnchor + anchorPpq * a - ppq * b) / (a - b);
                if (m >= anchorPpq - 1.0e-6 && m <= ppq)
                {
                    const double q = std::round (m * 4.0) / 4.0;
                    x = std::abs (q - m) < 0.002 ? q : std::round (m * 4096.0) / 4096.0;
                }
            }
            out = { x, pendingTo };
            pendingAt = -1.0;
            anchorPpq = ppq;
            anchorBpm = bpm;
            sinceAnchor = 0.0;
            forgetEarlier();
            remember (ppq, bpm);
        }
    }
    else if (even || sinceAnchor > 2.0)
    {
        if (! even) forgetEarlier();   // (a DAW whose position never runs quite evenly: start again now and then)
        anchorPpq = ppq;
        anchorBpm = bpm;
        sinceAnchor = 0.0;
        remember (ppq, bpm);
    }
    lastPpq = ppq;
    lastBpm = bpm;
    return out;
}

void TempoLearner::start (double ppq, double bpm, bool sameFromStart)
{
    pass = {};
    pass.from = pass.to = ppq;
    pass.startBpm = bpm;
    pass.sameFromStart = sameFromStart;
    pass.open = true;
    started = changed = true;
}

void TempoLearner::progress (double ppq, double bpm)
{
    if (! started || ! pass.open) { start (ppq, bpm); return; }
    const double now = pass.changes.empty() ? pass.startBpm : pass.changes.back().bpm;
    if (std::abs (now - bpm) > 1.0e-6)
        change (ppq, bpm);   // a change we didn't hear (a message was lost): put it here
    if (ppq > pass.to) { pass.to = ppq; changed = true; }
}

void TempoLearner::change (double ppq, double bpm)
{
    if (! started || ! pass.open) { start (ppq, bpm); return; }
    if (ppq <= pass.from + 1.0e-9) { pass.startBpm = bpm; pass.changes.clear(); }
    else
    {
        while (! pass.changes.empty() && pass.changes.back().beat >= ppq - 1.0e-9)
            pass.changes.pop_back();   // the same 1/16 (a tempo ramp): the latest tempo wins
        const double now = pass.changes.empty() ? pass.startBpm : pass.changes.back().bpm;
        if (std::abs (now - bpm) > 1.0e-6 && pass.changes.size() < 4000)
            pass.changes.push_back ({ ppq, bpm });
    }
    pass.to = juce::jmax (pass.to, ppq);
    changed = true;
}

void TempoLearner::end (double ppq)
{
    if (! started || ! pass.open) return;
    pass.to = juce::jmax (pass.to, ppq);
    pass.open = false;
    changed = true;
}

namespace
{
    void tidyTempo (double& bpm, std::vector<TempoChange>& changes)
    {
        std::stable_sort (changes.begin(), changes.end(), [] (const auto& a, const auto& b) { return a.beat < b.beat; });
        std::vector<TempoChange> out;
        double prev = bpm;
        for (const auto& c : changes)
        {
            if (! std::isfinite (c.beat) || ! std::isfinite (c.bpm) || c.bpm < 20.0 || c.bpm > 400.0) continue;
            if (c.beat <= 1.0e-9) { bpm = c.bpm; prev = bpm; out.clear(); continue; }   // folds into the start
            if (! out.empty() && c.beat - out.back().beat < 1.0e-6)
            {
                out.pop_back();   // two at one point: the later one wins
                prev = out.empty() ? bpm : out.back().bpm;
            }
            if (std::abs (c.bpm - prev) < 1.0e-4) continue;
            out.push_back (c);
            prev = c.bpm;
        }
        changes = std::move (out);
    }

    double bpmIn (double bpm, const std::vector<TempoChange>& changes, double beat)
    {
        for (const auto& c : changes)
            if (c.beat <= beat) bpm = c.bpm; else break;
        return bpm;
    }
}

bool mergeTempoPass (double& bpm, std::vector<TempoChange>& changes, const TempoPass& p, double clipBeats)
{
    if (! (p.startBpm > 0.0) || ! std::isfinite (p.from) || ! std::isfinite (p.to) || p.to < p.from) return false;
    if (p.to <= 0.0 || (clipBeats > 0.0 && p.from >= clipBeats)) return false;   // didn't touch the clip
    const double from = p.sameFromStart ? 0.0 : juce::jmax (0.0, p.from), to = p.to;
    const double oldBpm = bpm;
    const auto oldChanges = changes;

    const double heardAtFrom = bpmIn (p.startBpm, p.changes, from);
    std::vector<TempoChange> inside;
    for (const auto& c : p.changes)
        if (c.beat > from && c.beat < to + 1.0e-9) inside.push_back (c);

    // Heard from the song's start: the tempo from there. Heard from further in at another tempo
    // than the map has there, it's that tempo from where it was heard on, not all through the song:
    // a song with a tempo change Koolaid Man hasn't heard yet (or lost) would otherwise flip from
    // one tempo to the other with each play. Playing across the change puts it where it is.
    {
        std::vector<TempoChange> out;
        for (const auto& c : changes)
            if (c.beat < from - 1.0e-9) out.push_back (c);
        if (from <= 1.0e-9) bpm = heardAtFrom;
        else out.push_back ({ from, heardAtFrom });
        // The map's changes in the pass's last beat stay, unless the pass heard one near them: a
        // DAW can report a change a little after it happens (Cubase reports the change at bar 118
        // at beat 468.2 when it's at 468), so a pass that stops (or gets read) just past it hasn't
        // heard it yet. Dropping it there flipped the song's tempo back and forth with each play
        // across the change.
        for (const auto& c : changes)
        {
            if (c.beat <= juce::jmax (from, to - 1.0) + 1.0e-9 || c.beat > to + 1.0e-9) continue;
            bool heard = false;
            for (const auto& h : inside) heard = heard || std::abs (h.beat - c.beat) <= 1.0;
            if (! heard) out.push_back (c);
        }
        out.insert (out.end(), inside.begin(), inside.end());
        for (const auto& c : changes)
            if (c.beat > to + 1.0e-9) out.push_back (c);
        changes = std::move (out);
    }
    tidyTempo (bpm, changes);
    return bpm != oldBpm || changes != oldChanges;
}

bool mergeTempoPoint (double& bpm, std::vector<TempoChange>& changes, double beat, double hostBpm, bool sameFromStart)
{
    if (! (hostBpm >= 20.0 && hostBpm <= 400.0) || ! std::isfinite (beat)) return false;
    if (sameFromStart)
    {
        // (one tempo from the DAW's start up to here: as if it had played from there)
        TempoPass p;
        p.from = 0.0;
        p.to = juce::jmax (1.0e-6, beat);
        p.startBpm = hostBpm;
        p.sameFromStart = true;
        return mergeTempoPass (bpm, changes, p, 0.0);
    }
    if (beat < 0.0) return false;
    if (changes.empty())
    {
        if (std::abs (bpm - hostBpm) < 1.0e-9) return false;
        // (the DAW stopped at its start: the song's tempo. Further in: from there on, as above)
        if (beat < 0.5) { bpm = hostBpm; return true; }
        changes.push_back ({ beat, hostBpm });
        return true;
    }
    // right on a change the DAW may report either side of it: leave it
    for (const auto& c : changes)
        if (std::abs (c.beat - beat) < 0.1) return false;
    const double oldBpm = bpm;
    const auto oldChanges = changes;
    TempoChange* seg = nullptr;
    for (auto& c : changes)
        if (c.beat <= beat) seg = &c; else break;
    if (seg == nullptr) bpm = hostBpm; else seg->bpm = hostBpm;
    tidyTempo (bpm, changes);
    return bpm != oldBpm || changes != oldChanges;
}

double DropModel::secondsAt (double beat) const noexcept { return tempoSecondsAt (bpm, tempoChanges, beat); }
double DropModel::beatAtSeconds (double seconds) const noexcept { return tempoBeatAtSeconds (bpm, tempoChanges, seconds); }

double DropModel::samplesPerBeatOver (double a, double b, double sr) const noexcept
{
    if (tempoChanges.empty()) return samplesPerBeat (sr);
    if (b - a < 1.0e-9) return samplesPerBeatAt (a, sr);
    return (beatToSample (b, sr) - beatToSample (a, sr)) / (b - a);
}

juce::String DropModel::tempoText() const
{
    auto txt = [] (double v) { return juce::String (v, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); };
    if (tempoChanges.empty()) return txt (bpm);
    return txt (bpm) + ">" + txt (tempoChanges.back().bpm);
}

juce::String formatBarPosition (double beats, const DropModel& m, bool withSixteenths)
{
    const double bpb = m.beatsPerBar();
    const double beatUnit = 4.0 / m.tsDen;
    // beats from the project's first bar (numbered m.firstBar: 1, or 0 in a project counted from 0)
    const double abs = (m.clipStartBar - m.firstBar) * bpb + beats + 1.0e-3;   // tolerate sample rounding
    const int bar = (int) std::floor (abs / bpb) + m.firstBar;
    const double rem = abs - (bar - m.firstBar) * bpb;
    const int beat = (int) std::floor (rem / beatUnit) + 1;
    const int six = (int) std::floor ((rem - (beat - 1) * beatUnit) / 0.25) + 1;
    juce::String s = juce::String (bar) + "." + juce::String (beat);
    if (withSixteenths)
        s << "." << six;
    return s;
}

bool parseBarPosition (const juce::String& text, const DropModel& m, double& beats)
{
    auto parts = juce::StringArray::fromTokens (text.trim().replaceCharacters (" :,", "..."), ".", "");
    parts.removeEmptyStrings();
    if (parts.isEmpty() || parts.size() > 3) return false;
    for (int i = 0; i < parts.size(); ++i)
        if (! parts[i].containsOnly (i == 0 ? "-0123456789" : "0123456789") || parts[i].lastIndexOfChar ('-') > 0)
            return false;
    const int bar = parts[0].getIntValue();
    const int beat = parts.size() > 1 ? parts[1].getIntValue() : 1;
    const int six = parts.size() > 2 ? parts[2].getIntValue() : 1;
    const double beatUnit = 4.0 / m.tsDen;
    const int sixPerBeat = juce::jmax (1, (int) std::round (beatUnit / 0.25));
    if (beat < 1 || beat > m.tsNum || six < 1 || six > sixPerBeat) return false;
    // the inverse of formatBarPosition: bars count from the clip's start bar
    beats = (bar - m.clipStartBar) * m.beatsPerBar() + (beat - 1) * beatUnit + (six - 1) * 0.25;
    return true;
}

juce::String describeOffset (double beats, double seconds)
{
    const double b = std::abs (beats);
    const juce::String ms = juce::String (juce::roundToInt (std::abs (seconds) * 1000.0)) + " ms";
    if (b < 0.15) return ms;
    juce::String words;
    if (std::abs (b - std::round (b)) < 0.06)
        words = juce::String ((int) std::round (b)) + (std::round (b) == 1.0 ? " beat" : " beats");
    else if (std::abs (b - 0.5) < 0.06)
        words = "half a beat";
    else
        words = juce::String (b, 1) + " beats";
    return words + " (" + ms + ")";
}

juce::String formatLength (double beats, double bpb)
{
    // round to what's shown (1/100 beat) first: a WAV a fraction of a sample longer than
    // 12 bars must read "12 BARS", not "12 BARS 0.00 BEATS"
    beats = std::round (beats * 100.0) / 100.0;
    const double bars = beats / bpb;
    const auto isInt = [] (double v) { return std::abs (v - std::round (v)) < 1.0e-6; };
    if (isInt (bars))
    {
        const int n = (int) std::round (bars);
        return juce::String (n) + (n == 1 ? " BAR" : " BARS");
    }
    if (std::abs (bars - 0.5) < 1.0e-6) return "1/2 BAR";
    if (std::abs (bars - 0.25) < 1.0e-6) return "1/4 BAR";
    const int wholeBars = (int) std::floor (bars + 1.0e-6);
    const double restBeats = beats - wholeBars * bpb;
    juce::String s;
    if (wholeBars > 0)
        s << wholeBars << (wholeBars == 1 ? " BAR " : " BARS ");
    s << (isInt (restBeats) ? juce::String ((int) std::round (restBeats)) : juce::String (restBeats, 2))
      << (std::abs (restBeats - 1.0) < 1.0e-6 ? " BEAT" : " BEATS");
    return s;
}

} // namespace km

namespace km
{

juce::StringArray transitionKindNames()
{
    return { "UP (BUILD INTO)", "DOWN (BREAK OUT)", "SWITCH (SAME ENERGY)" };
}

juce::String transitionKindShort (TransitionKind k)
{
    switch (k)
    {
        case TransitionKind::Up:     return "UP";
        case TransitionKind::Down:   return "DOWN";
        case TransitionKind::Switch: return "SWITCH";
    }
    return "UP";
}

juce::ValueTree Transition::toTree() const
{
    juce::ValueTree t ("TRANSITION");
    t.setProperty ("id", id, nullptr);
    t.setProperty ("kind", (int) kind, nullptr);
    t.setProperty ("zoneStart", zoneStart, nullptr);
    t.setProperty ("zoneEnd", zoneEnd, nullptr);
    t.setProperty ("inBeats", inBeats, nullptr);
    t.setProperty ("presetName", presetName, nullptr);
    t.setProperty ("presetDirty", presetDirty, nullptr);
    juce::ValueTree mv ("MOVES");
    for (auto& m : moves) mv.appendChild (m.toTree(), nullptr);
    t.appendChild (mv, nullptr);
    juce::ValueTree tn ("TENSION");
    tn.appendChild (tension.toTree(), nullptr);
    t.appendChild (tn, nullptr);
    return t;
}

Transition Transition::fromTree (const juce::ValueTree& t)
{
    Transition x;
    x.id = juce::jlimit (1, 1000000, (int) t.getProperty ("id", 1));   // (room to add more without overflowing)
    x.kind = (TransitionKind) juce::jlimit (0, numTransitionKinds - 1, (int) t.getProperty ("kind", 0));
    auto finite = [] (double v, double fallback) { return std::isfinite (v) ? v : fallback; };
    x.zoneStart = juce::jmax (0.0, finite (t.getProperty ("zoneStart", 0.0), 0.0));
    x.zoneEnd = juce::jmax (x.zoneStart + 0.25, finite (t.getProperty ("zoneEnd", x.zoneStart + 16.0), x.zoneStart + 16.0));
    x.inBeats = juce::jlimit (0.0, 256.0, finite (t.getProperty ("inBeats", 0.0), 0.0));
    x.presetName = t.getProperty ("presetName", x.presetName).toString();
    x.presetDirty = t.getProperty ("presetDirty", true);
    if (auto mv = t.getChildWithName ("MOVES"); mv.isValid())
        for (auto c : mv)
            if (c.hasType ("MOVE")) x.moves.push_back (Move::fromTree (c));
    if (auto tn = t.getChildWithName ("TENSION"); tn.isValid() && tn.getNumChildren() > 0)
        x.tension = Move::fromTree (tn.getChild (0));
    return x;
}

void fitTransition (double& zs, double& ze, double& in, const std::vector<Transition>& others, double clipBeats)
{
    if (! std::isfinite (zs)) zs = 0.0;
    if (! std::isfinite (ze)) ze = clipBeats;
    if (! std::isfinite (in)) in = 0.0;
    ze = juce::jlimit (0.25, juce::jmax (0.25, clipBeats + 1.0e-3), ze);
    double prevEnd = 0.0, nextStart = clipBeats + 1.0e-3;
    for (auto& o : others)
    {
        if (o.zoneEnd < ze) prevEnd = juce::jmax (prevEnd, o.endBeats());
        else                nextStart = juce::jmin (nextStart, o.zoneStart);
    }
    if (ze > nextStart) ze = juce::jmax (prevEnd + 0.25, nextStart);   // keep the seam before the next one
    zs = juce::jlimit (juce::jmin (prevEnd, ze - 0.25), ze - 0.25, zs);
    zs = juce::jmax (0.0, zs);
    in = juce::jlimit (0.0, juce::jmax (0.0, juce::jmin (nextStart, clipBeats) - ze), in);
}

bool Transition::operator== (const Transition& o) const
{
    return id == o.id && kind == o.kind && zoneStart == o.zoneStart && zoneEnd == o.zoneEnd && inBeats == o.inBeats
        && moves == o.moves && tension == o.tension;
}

juce::String KnownHits::toText() const
{
    // "k:1,1.5,2|s:...|h:...|b:..." (beats, to a thousandth)
    juce::StringArray parts;
    for (auto [tag, list] : { std::pair<const char*, const std::vector<double>*> { "k", &kick }, { "s", &snare }, { "h", &hat }, { "b", &bass808 } })
    {
        juce::StringArray beats;
        for (double b : *list) beats.add (juce::String (b, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."));
        parts.add (juce::String (tag) + ":" + beats.joinIntoString (","));
    }
    return parts.joinIntoString ("|");
}

std::shared_ptr<const KnownHits> KnownHits::fromText (const juce::String& text)
{
    if (text.isEmpty()) return nullptr;
    auto h = std::make_shared<KnownHits>();
    for (auto& part : juce::StringArray::fromTokens (text, "|", {}))
    {
        const auto tag = part.upToFirstOccurrenceOf (":", false, false);
        std::vector<double>* list = tag == "k" ? &h->kick : tag == "s" ? &h->snare : tag == "h" ? &h->hat : tag == "b" ? &h->bass808 : nullptr;
        if (list == nullptr) continue;
        for (auto& b : juce::StringArray::fromTokens (part.fromFirstOccurrenceOf (":", false, false), ",", {}))
            if (b.isNotEmpty())
                if (const double v = b.getDoubleValue(); std::isfinite (v) && v >= 0.0 && v < 1.0e6) list->push_back (v);
    }
    if (h->empty()) return nullptr;
    return h;
}

} // namespace km
