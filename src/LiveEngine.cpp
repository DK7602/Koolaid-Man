#include "LiveEngine.h"
#include <juce_dsp/juce_dsp.h>

namespace km
{

namespace
{
    float coefFor (double seconds, double sr) { return (float) (1.0 - std::exp (-1.0 / juce::jmax (1.0, seconds * sr))); }
}

//==============================================================================
const char* LiveEngine::padName (int p)
{
    static const char* names[numPads] = { "STUTTER", "ROLL", "FILTER", "RISER", "TAPE STOP", "ECHO OUT", "WASH", "CUT",
                                          "REVERSE", "BACKSPIN", "BITCRUSH", "PITCH DOWN", "GATE", "FLANGER", "FREEZE", "RADIO" };
    return names[juce::jlimit (0, numPads - 1, p)];
}

const char* LiveEngine::padHint (int p)
{
    static const char* hints[numPads] = {
        "Repeats the current 1/8 note (or the length on the STUTTER knob), locked to the beat",
        "A stutter that rolls twice as fast every beat you hold it (it starts at the ROLL knob's length)",
        "Low-pass sweep down while held (over 2 bars); opens back up when you let go (the FILTER knob sets how far)",
        "High-pass sweep up plus a rising noise riser while held",
        "The tape slows to a stop over one beat; let go to bring the track back",
        "Throws the moment into dotted-1/8 echoes and drops the track out under them (the ECHO knob sets how long they ring)",
        "A huge reverb swells up while held and rings out when you let go (the WASH knob sets its size)",
        "Silence while held - the breath before the drop (echo and reverb tails keep ringing)",
        "Plays the track backwards from the moment you press; let go and it's back in time",
        "A DJ backspin: the record is flicked backwards and spins down to a stop",
        "Crushes the sound to fewer bits and a lower sample rate (the CRUSH knob sets how far)",
        "Dives the pitch down (an octave, or what the PITCH knob says), same tempo",
        "Chops the sound on and off in time: 1/8, 1/16 or 1/32 (the GATE knob)",
        "A jet flanger sweeping once a bar",
        "Holds the moment you press and stretches it out, with no rhythm, while held",
        "Squeezes the track into a small, crunchy radio speaker" };
    return hints[juce::jlimit (0, numPads - 1, p)];
}

juce::String LiveEngine::midiNoteName (int note)
{
    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    note = juce::jlimit (0, 127, note);
    return juce::String (names[note % 12]) + juce::String (note / 12 - 2);   // C3 = 60
}

juce::String LiveEngine::noteName (int p) { return midiNoteName (firstNote + p); }

const char* LiveEngine::knobName (int k)
{
    static const char* names[numKnobs] = { "STUTTER", "ROLL", "FILTER", "ECHO", "WASH", "CRUSH", "PITCH", "GATE" };
    return names[juce::jlimit (0, numKnobs - 1, k)];
}

const char* LiveEngine::knobHint (int k)
{
    static const char* hints[numKnobs] = {
        "STUTTER: how long the repeated slice is: 1/4, 1/8 or 1/16 note",
        "ROLL: the length the roll starts at (1/4, 1/8 or 1/16 note), before it speeds up",
        "FILTER: how far the FILTER pad sweeps down (and the RISER's high-pass up)",
        "ECHO: how long the ECHO OUT echoes ring on",
        "WASH: how big and long the WASH reverb is",
        "CRUSH: how crushed BITCRUSH sounds",
        "PITCH: how far PITCH DOWN dives: from 2 semitones to a full octave",
        "GATE: how fast GATE chops: 1/8, 1/16 or 1/32 note" };
    return hints[juce::jlimit (0, numKnobs - 1, k)];
}

float LiveEngine::knobDefault (int k)
{
    static const float d[numKnobs] = { 0.5f, 1.0f, 1.0f, 0.6f, 0.35f, 0.6f, 1.0f, 0.5f };
    return d[juce::jlimit (0, numKnobs - 1, k)];
}

int LiveEngine::defaultController (int k)
{
    static const int cc[numKnobs] = { 74, 71, 76, 77, 93, 18, 19, 16 };   // an Arturia MiniLab 3 / KeyLab mk3's knobs 1-8
    return cc[juce::jlimit (0, numKnobs - 1, k)];
}

namespace
{
    juce::String noteLength (double beats) { return beats >= 1.0 ? "1/4" : (beats >= 0.5 ? "1/8" : (beats >= 0.25 ? "1/16" : "1/32")); }
    int pitchSemitones (float v) { return -(int) std::lround (2.0 + 10.0 * juce::jlimit (0.0f, 1.0f, v)); }
}

juce::String LiveEngine::knobValueText (int k, float v)
{
    switch (k)
    {
        case stutterRate: case rollRate: return noteLength (repeatBeats (v));
        case gateRate:    return noteLength (gateBeats (v));
        case pitchAmount: return juce::String (pitchSemitones (v)) + " st";
        default:          return juce::String (juce::roundToInt (juce::jlimit (0.0f, 1.0f, v) * 100.0f)) + "%";
    }
}

//==============================================================================
void LiveEngine::Svf::set (double sampleRate, double hz, double res)
{
    hz = juce::jlimit (16.0, sampleRate * 0.45, hz);
    const float g = (float) std::tan (juce::MathConstants<double>::pi * hz / sampleRate);
    k = (float) res;
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
}

void LiveEngine::Svf::process (float x, float& lpOut, float& bpOut, float& hpOut)
{
    const float v3 = x - ic2;
    const float v1 = a1 * ic1 + a2 * v3;
    const float v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2.0f * v1 - ic1;
    ic2 = 2.0f * v2 - ic2;
    lpOut = v2; bpOut = v1; hpOut = x - k * v1 - v2;
}

//==============================================================================
LiveEngine::LiveEngine() = default;
LiveEngine::~LiveEngine() = default;

void LiveEngine::prepare (double sampleRate, int)
{
    sr = sampleRate > 0 ? sampleRate : 48000.0;
    histSize = (int) (sr * 8.0) + 8;
    for (auto& h : hist) h.assign ((size_t) histSize, 0.0f);
    dSize = (int) (sr * 2.6) + 8;
    dl.assign ((size_t) dSize, 0.0f);
    dr.assign ((size_t) dSize, 0.0f);
    static const double baseMs[8] = { 29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.7, 73.1 };
    for (int k = 0; k < 8; ++k)
    {
        fdnLen[k] = juce::jmax (16, (int) (baseMs[k] * 1.5 * sr / 1000.0));
        fdn[k].assign ((size_t) fdnLen[k], 0.0f);
    }
    washRt = 0.0;
    pdSize = (int) (sr * 0.25) + 8;
    flSize = (int) (sr * 0.03) + 8;
    int order = 9;
    while ((double) (1 << order) < 0.17 * sr && order < 15) ++order;   // a long window: smooth, no flutter
    fzFft = std::make_unique<juce::dsp::FFT> (order);
    fzN = 1 << order;
    fzHop = fzN / 4;
    fzBins = fzN / 2 + 1;
    fzWin.resize ((size_t) fzN);
    for (int k = 0; k < fzN; ++k) fzWin[(size_t) k] = (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * k / fzN));
    fzUnit = juce::jmax (16, fzN / 128);   // (one FFT per this many samples: the press's work, spread out)
    fzReadyAt = 2 * fzUnit * (3 + fzPreroll);
    for (auto* v : { &fzRefPow, &fzRefPh1, &fzRefPh2, &fzRel }) v->assign ((size_t) fzBins, 0.0f);
    for (auto* v : { &fzAdv, &fzRun }) v->assign ((size_t) fzBins, 0.0);
    fzPrefix.assign ((size_t) fzBins + 1, 0.0);
    fzLock.assign ((size_t) fzBins, -1);
    for (int ch = 0; ch < 2; ++ch)
    {
        pdBuf[ch].assign ((size_t) pdSize, 0.0f);
        flBuf[ch].assign ((size_t) flSize, 0.0f);
        fzCap[ch].assign ((size_t) (fzN + 2 * fzHop), 0.0f);
        fzWork[ch].assign ((size_t) (2 * fzN), 0.0f);
        for (auto* v : { &fzMag[ch], &fzOffC[ch], &fzOffS[ch] }) v->assign ((size_t) fzBins, 0.0f);
        fzOla[ch].assign ((size_t) fzN, 0.0f);
    }
    for (int k = 0; k < numKnobs; ++k) knob[k] = knobDefault (k);
    prepared = true;
    reset();
}

void LiveEngine::reset()
{
    for (auto& h : hist) std::fill (h.begin(), h.end(), 0.0f);
    std::fill (dl.begin(), dl.end(), 0.0f);
    std::fill (dr.begin(), dr.end(), 0.0f);
    for (int k = 0; k < 8; ++k) { std::fill (fdn[k].begin(), fdn[k].end(), 0.0f); fdnPos[k] = 0; fdnLp[k] = 0.0f; }
    written = 0;
    dW = 0;
    for (int p = 0; p < numPads; ++p) { on[p] = false; level[p] = 0.0f; activity[(size_t) p].store (0.0f); }
    stutEnv = tapeEnv = filterProg = riserProg = echoHold = washSend = washDuck = cutEnv = 0.0f;
    echoSendLeft = 0;
    for (auto& t : echoTone) t = 0.0f;
    for (int ch = 0; ch < 2; ++ch) { lp[ch].clear(); hp[ch].clear(); noiseBp[ch].clear(); tapeLp[ch] = 0.0f; }
    inPow = 0.0f;
    revEnv = spinEnv = crushEnv = pitchEnv = gateEnv = flEnv = fzEnv = radEnv = 0.0f;
    fzStage = -1; fzReady = false;
    spinRate = 0.0;
    gateGain = 1.0f; radPow = 0.0f; radGain = 1.0f;
    crushPhase = 1.0;
    for (int ch = 0; ch < 2; ++ch)
    {
        std::fill (pdBuf[ch].begin(), pdBuf[ch].end(), 0.0f);
        std::fill (flBuf[ch].begin(), flBuf[ch].end(), 0.0f);
        spinTone[ch] = crushHold[ch] = flHp[ch] = flLast[ch] = 0.0f;
        crushLp[ch].clear(); radBp[ch].clear(); radLp2[ch].clear(); radHp2[ch].clear();
        for (int k = 0; k < 2; ++k) { radHp[ch][k].clear(); radLp[ch][k].clear(); }
    }
    pdW = flW = 0;
    tailsLive = false;
    quietSamples = 0;
    idle = true;
}

float LiveEngine::histAt (int ch, double pos) const
{
    if (pos < 0.0) return 0.0f;
    const auto i0 = (juce::int64) pos;
    const float f = (float) (pos - (double) i0);
    const auto& h = hist[ch];
    const float a = h[(size_t) (i0 % histSize)];
    const float b = i0 + 1 < written ? h[(size_t) ((i0 + 1) % histSize)] : a;
    return a + (b - a) * f;
}

void LiveEngine::press (int p, float intensity, double bpm, double ppq)
{
    on[p] = true;
    level[p] = intensity;
    pressedAt[p] = written;
    const double spb = 60.0 * sr / bpm;
    switch (p)
    {
        case stutter:
        case roll:
        {
            // the slice is the 1/8 (or 1/16) the playhead is in right now: it keeps playing,
            // then repeats from the grid line, so the stutter is locked to the beat
            const double sliceBeats = repeatBeats (knob[p == stutter ? stutterRate : rollRate]);
            slice0 = sliceLen = juce::jmax (32, (int) std::lround (sliceBeats * spb));
            double off = std::fmod (ppq, sliceBeats);
            if (off < 0.0) off += sliceBeats;
            int since = (int) std::lround (off * spb);
            if (since >= sliceLen) since = 0;
            sliceStart = written - since;
            stutPos = since;
            break;
        }
        case tapeStop:
            tapeRead = (double) written;
            tapeDur = juce::jmax (64.0, spb);
            break;
        case echo:
            echoSendLen = echoSendLeft = juce::jmax (64, (int) std::lround (0.5 * spb));   // the 1/8 note you threw
            echoLevel = 0.6f + 0.4f * intensity;
            echoFb = juce::jlimit (0.2f, 0.88f, 0.22f + 0.6f * knob[echoAmount] + 0.12f * intensity);   // (0.7 at the defaults, as before)
            tailsLive = true;
            quietSamples = 0;
            break;
        case wash:
            tailsLive = true;
            quietSamples = 0;
            break;
        case reverse:
            revFrom = written;
            break;
        case backspin:
            spinPos = (double) written - 1.0;
            spinRate = 1.0;
            for (auto& t : spinTone) t = 0.0f;
            break;
        case pitchDown:
        {
            // the shifter's buffer starts out with what just played (so there's no silence)
            for (int ch = 0; ch < 2; ++ch)
                for (int k = 0; k < pdSize; ++k)
                {
                    const auto from = written - pdSize + k;
                    pdBuf[ch][(size_t) k] = from >= 0 ? hist[ch][(size_t) (from % histSize)] : 0.0f;
                }
            pdW = 0;
            pdPhase = 0.0;
            break;
        }
        case freeze:
            if (fzReady && fzEnv > 1.0e-3f)
                break;   // pressed again while it's still ringing out: it carries on
            // the moment you pressed: kept now, analysed over the next ~20 ms (see freezeStage)
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& cap = fzCap[ch];
                const int len = (int) cap.size();
                for (int k = 0; k < len; ++k)
                {
                    const auto from = written - len + k;
                    cap[(size_t) k] = from >= 0 ? hist[ch][(size_t) (from % histSize)] : 0.0f;
                }
            }
            fzStage = 0;
            fzSince = 0;
            fzReady = false;
            fzEnv = 0.0f;
            break;
        case radio:
            radGain = 2.4f;                                  // (about what a full mix needs through a small speaker)
            radPow = inPow * (0.85f / radGain) * (0.85f / radGain);
            for (int ch = 0; ch < 2; ++ch)
            {
                radBp[ch].clear(); radLp2[ch].clear(); radHp2[ch].clear();
                for (int k = 0; k < 2; ++k) { radHp[ch][k].clear(); radLp[ch][k].clear(); }
            }
            break;
        case crush:
            crushPhase = 1.0;
            for (auto& f : crushLp) f.clear();
            break;
        case flanger:
            for (int ch = 0; ch < 2; ++ch) { std::fill (flBuf[ch].begin(), flBuf[ch].end(), 0.0f); flHp[ch] = flLast[ch] = 0.0f; }
            flW = 0;
            break;
        default: break;
    }
}

//==============================================================================
void LiveEngine::freezeStage (int stage)
{
    if (stage < 3)
    {
        // analysis: three overlapping windows of the captured moment (the last one ends at the press)
        const int f = stage;
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& w = fzWork[ch];
            std::fill (w.begin(), w.end(), 0.0f);
            for (int k = 0; k < fzN; ++k)
                w[(size_t) k] = fzCap[ch][(size_t) (f * fzHop + k)] * fzWin[(size_t) k];
            fzFft->performRealOnlyForwardTransform (w.data(), true);
        }
        if (f == 0)
        {
            for (int ch = 0; ch < 2; ++ch) std::fill (fzMag[ch].begin(), fzMag[ch].end(), 0.0f);
            std::fill (fzRefPow.begin(), fzRefPow.end(), 0.0f);
        }
        const auto& L = fzWork[0];
        const auto& R = fzWork[1];
        for (int b = 0; b < fzBins; ++b)
        {
            const float lr = L[(size_t) (2 * b)], li = L[(size_t) (2 * b + 1)], rr = R[(size_t) (2 * b)], ri = R[(size_t) (2 * b + 1)];
            fzMag[0][(size_t) b] += (lr * lr + li * li) / 3.0f;   // (power, averaged)
            fzMag[1][(size_t) b] += (rr * rr + ri * ri) / 3.0f;
            const float sr_ = lr + rr, si = li + ri;                // the two channels together: where the notes are
            fzRefPow[(size_t) b] += (sr_ * sr_ + si * si) / 3.0f;
            const float ph = std::atan2 (si, sr_);
            if (f == 1) fzRefPh1[(size_t) b] = ph;
            if (f == 2)
            {
                fzRefPh2[(size_t) b] = ph;
                // each channel's phase against the two together: keeps the stereo picture as it was
                const float pl = std::atan2 (li, lr) - ph, pr = std::atan2 (ri, rr) - ph;
                fzOffC[0][(size_t) b] = std::cos (pl); fzOffS[0][(size_t) b] = std::sin (pl);
                fzOffC[1][(size_t) b] = std::cos (pr); fzOffS[1][(size_t) b] = std::sin (pr);
            }
        }
        if (f == 2)
            freezeAnalyse();
        return;
    }
    // the first frames, so the overlap-add is already full when it starts playing
    if (stage > 3)
        for (int k = 0; k < fzHop; ++k) { fzOla[0][(size_t) fzPos] = fzOla[1][(size_t) fzPos] = 0.0f; fzPos = (fzPos + 1) % fzN; }
    freezeFrame();
}

void LiveEngine::freezeAnalyse()
{
    const double twoPi = juce::MathConstants<double>::twoPi, binHz = sr / fzN;
    // no sub drone (the drop's kick hits harder after it), no DC: out below 60 Hz, full from 120 Hz
    double pFull = 0.0, pKept = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int b = 0; b < fzBins; ++b)
        {
            pFull += fzMag[ch][(size_t) b];
            fzMag[ch][(size_t) b] = std::sqrt (fzMag[ch][(size_t) b]) * (float) juce::jlimit (0.0, 1.0, (b * binHz - 60.0) / 60.0);
            pKept += (double) fzMag[ch][(size_t) b] * fzMag[ch][(size_t) b];
        }
    fzMag[0][(size_t) (fzBins - 1)] = fzMag[1][(size_t) (fzBins - 1)] = 0.0f;
    // the bass it leaves out is made up for a little (up to 3 dB), so it isn't a hole in the track
    fzMakeup = pKept > 1.0e-12 ? (float) juce::jlimit (1.0, std::sqrt (2.0), std::sqrt (pFull / pKept)) : 1.0f;

    // the notes: peaks standing well clear (10 dB) of what's around them
    fzPrefix[0] = 0.0;
    for (int b = 0; b < fzBins; ++b) fzPrefix[(size_t) b + 1] = fzPrefix[(size_t) b] + fzRefPow[(size_t) b];
    auto sum = [this] (int a, int b) { a = juce::jlimit (0, fzBins, a); b = juce::jlimit (0, fzBins, b); return b > a ? fzPrefix[(size_t) b] - fzPrefix[(size_t) a] : 0.0; };
    std::fill (fzLock.begin(), fzLock.end(), -1);
    const double hop = fzHop;
    // where the frames start that play first, against the last analysed one (which started N before the press)
    const double firstAt = (double) fzReadyAt - (fzPreroll - 1) * hop + fzN;
    const int lowest = juce::jmax (3, (int) std::ceil (80.0 / binHz));
    for (int p = lowest; p < fzBins - 4; ++p)
    {
        const float v = fzRefPow[(size_t) p];
        if (! (v > fzRefPow[(size_t) p - 1] && v >= fzRefPow[(size_t) p + 1]) || v < 1.0e-12f)
            continue;
        const double around = (sum (p - 12, p - 2) + sum (p + 3, p + 13)) / 20.0;
        if (v < 10.0 * around)
            continue;
        // its true frequency, from how far its phase moved in one hop
        const double expected = twoPi * p * hop / fzN;
        const double adv = expected + std::remainder ((double) fzRefPh2[(size_t) p] - fzRefPh1[(size_t) p] - expected, twoPi);
        fzAdv[(size_t) p] = adv;
        fzRun[(size_t) p] = std::remainder ((double) fzRefPh2[(size_t) p] + adv / hop * firstAt, twoPi);
        // the bins of its main lobe ring with it (their phases locked to it, as they were)
        fzLock[(size_t) p] = p;
        fzRel[(size_t) p] = 0.0f;
        for (int dir = -1; dir <= 1; dir += 2)
            for (int d = 1; d <= 3; ++d)
            {
                const int b = p + dir * d;
                if (b < 1 || b >= fzBins - 1 || fzLock[(size_t) b] >= 0 || fzRefPow[(size_t) b] >= fzRefPow[(size_t) (b - dir)]) break;
                fzLock[(size_t) b] = p;
                fzRel[(size_t) b] = fzRefPh2[(size_t) b] - fzRefPh2[(size_t) p];
            }
    }
    for (auto& o : fzOla) std::fill (o.begin(), o.end(), 0.0f);
    fzPos = 0;
}

void LiveEngine::freezeFrame()
{
    // overlap-add of Hann-windowed frames (analysis and synthesis) at N/4 adds up to 1.5 for a note
    // whose phase carries on, and to 0.75 in level for random phases: both come out at the original level
    constexpr float noteGain = 1.0f / 1.5f, washGain = 4.0f / 3.0f;
    auto& L = fzWork[0];
    auto& R = fzWork[1];
    for (int b = 0; b < fzBins; ++b)
    {
        const int p = fzLock[(size_t) b];
        const double ph = p >= 0 ? fzRun[(size_t) p] + fzRel[(size_t) b] : (double) noise.nextFloat() * juce::MathConstants<double>::twoPi;
        const float g = p >= 0 ? noteGain : washGain;
        const float c = (float) std::cos (ph), s = (float) std::sin (ph);
        const float ml = fzMag[0][(size_t) b] * g, mr = fzMag[1][(size_t) b] * g;
        const float lc = fzOffC[0][(size_t) b], ls = fzOffS[0][(size_t) b], rc = fzOffC[1][(size_t) b], rs = fzOffS[1][(size_t) b];
        L[(size_t) (2 * b)] = ml * (c * lc - s * ls);
        L[(size_t) (2 * b + 1)] = ml * (s * lc + c * ls);
        R[(size_t) (2 * b)] = mr * (c * rc - s * rs);
        R[(size_t) (2 * b + 1)] = mr * (s * rc + c * rs);
    }
    for (int ch = 0; ch < 2; ++ch)
    {
        auto& w = fzWork[ch];
        w[0] = w[1] = 0.0f;
        fzFft->performRealOnlyInverseTransform (w.data());
        auto& ola = fzOla[ch];
        for (int k = 0; k < fzN; ++k)
            ola[(size_t) ((fzPos + k) % fzN)] += w[(size_t) k] * fzWin[(size_t) k];
    }
    // the notes carry on to the next frame
    for (int b = 0; b < fzBins; ++b)
        if (fzLock[(size_t) b] == b)
            fzRun[(size_t) b] = std::remainder (fzRun[(size_t) b] + fzAdv[(size_t) b], juce::MathConstants<double>::twoPi);
}

void LiveEngine::process (juce::AudioBuffer<float>& io, int start, int num, const float* held, double bpm, double ppq,
                          const float* knobs)
{
    if (! prepared || num <= 0 || io.getNumChannels() == 0)
        return;
    bpm = juce::jlimit (30.0, 300.0, bpm > 0.0 ? bpm : 120.0);
    const double spb = 60.0 * sr / bpm;
    for (int k = 0; k < numKnobs; ++k)
        knob[k] = knobs != nullptr ? juce::jlimit (0.0f, 1.0f, knobs[k]) : knobDefault (k);
    // the WASH knob: the reverb's length
    if (const double rt = 1.5 + 9.0 * knob[washAmount]; std::abs (rt - washRt) > 1.0e-3)
    {
        washRt = rt;
        for (int k = 0; k < 8; ++k)
            fdnGain[k] = (float) std::pow (10.0, -3.0 * fdnLen[k] / (rt * sr));
    }

    for (int p = 0; p < numPads; ++p)
    {
        const bool want = held[p] > 0.0f;
        if (want && ! on[p]) press (p, juce::jlimit (0.05f, 1.0f, held[p]), bpm, ppq);
        else if (! want && on[p]) on[p] = false;
    }
    bool anyOn = false;
    for (bool b : on) anyOn |= b;

    const int nCh = juce::jmin (2, io.getNumChannels());
    const float powCoef = coefFor (0.3, sr);
    const bool active = anyOn || stutEnv > 0.0f || tapeEnv > 0.0f || filterProg > 0.0f || riserProg > 0.0f
                        || echoHold > 0.0f || cutEnv > 0.0f || washDuck > 0.0f || washSend > 0.0f || tailsLive
                        || revEnv > 0.0f || spinEnv > 0.0f || crushEnv > 0.0f || pitchEnv > 0.0f || gateEnv > 0.0f
                        || flEnv > 0.0f || fzEnv > 0.0f || radEnv > 0.0f;
    if (! active)
    {
        // nothing to do: just remember the audio (for stutters / tape stops) and its level
        for (int i = 0; i < num; ++i)
        {
            const float x0 = io.getSample (0, start + i), x1 = nCh > 1 ? io.getSample (1, start + i) : x0;
            const auto w = (size_t) (written % histSize);
            hist[0][w] = x0;
            hist[1][w] = x1;
            inPow += (0.5f * (x0 * x0 + x1 * x1) - inPow) * powCoef;
            ++written;
        }
        for (auto& a : activity) a.store (0.0f, std::memory_order_relaxed);
        idle = true;
        return;
    }
    idle = false;

    const float cInst = coefFor (0.0005, sr), cFast = coefFor (0.003, sr), cMid = coefFor (0.008, sr), cSlow = coefFor (0.05, sr);
    const float filterStep = (float) (1.0 / (8.0 * spb)), filterBack = (float) (1.0 / (0.25 * sr));
    const float riserStep = (float) (1.0 / (8.0 * spb)), riserBack = (float) (1.0 / (0.12 * sr));
    const float washStep = (float) (1.0 / (4.0 * spb)), washBack = (float) (1.0 / (0.05 * sr));
    const float toneLp = coefFor (1.0 / (juce::MathConstants<double>::twoPi * 5000.0), sr);
    const float toneHp = coefFor (1.0 / (juce::MathConstants<double>::twoPi * 150.0), sr);
    const double echoD = juce::jlimit (16.0, (double) dSize - 4.0, 0.75 * spb);   // dotted 1/8
    bool filterLive = false, riserLive = false;
    double tapeRate = 0.0;
    float tailPeak = 0.0f;

    // ---- the new pads' settings for this block
    const float cXf = coefFor (0.006, sr), cXfOut = coefFor (0.012, sr), cFreezeOut = coefFor (0.02, sr);
    // backspin: flicked back at 2.5x-4.5x (with how hard you hit), spinning down over about a beat and a half
    const double spinPeak = 2.5 + 2.0 * level[backspin], flickLen = 0.05 * sr, spinStop = 1.25 * spb;
    // bitcrush: the sample rate and the number of bits
    const double crushAmt = knob[crushAmount] * (0.6 + 0.4 * level[crush]);
    const double crushHz = 20000.0 * std::pow (2200.0 / 20000.0, crushAmt);
    const float crushLevels = (float) std::pow (2.0, 15.0 - 11.0 * crushAmt);
    const double crushStep = juce::jmin (1.0, crushHz / sr);
    if (crushEnv > 0.0f || on[crush])
        for (auto& f : crushLp) f.set (sr, juce::jmin (15000.0, sr * 0.42), 1.2);
    // pitch down: a dive to the PITCH knob's semitones over a 1/4 of a beat
    const double pdWin = 0.045 * sr;
    const double pdTarget = (double) pitchSemitones (knob[pitchAmount]);
    // gate: the step and how deep it cuts
    const double gateStep = gateBeats (knob[gateRate]);
    const float gateDepth = 0.75f + 0.25f * level[gate];
    const float gateAtk = coefFor (0.0008, sr), gateRel = coefFor (0.010, sr);
    // flanger: one sweep a bar, the feedback with how hard you hit
    const float flFb = 0.55f + 0.3f * level[flanger];
    const float flHpC = coefFor (1.0 / (juce::MathConstants<double>::twoPi * 160.0), sr);
    // radio: a small speaker that breaks up
    if (radEnv > 0.0f || on[radio])
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int k = 0; k < 2; ++k) { radHp[ch][k].set (sr, 340.0, 1.414); radLp[ch][k].set (sr, 3400.0, 1.414); }
            radBp[ch].set (sr, 1500.0, 0.8);
            radLp2[ch].set (sr, 4200.0, 1.414);
            radHp2[ch].set (sr, 280.0, 1.414);
        }
    const float radDrive = 2.2f + 2.0f * level[radio];
    const float cRadLevel = coefFor (0.06, sr), cRadPow = coefFor (0.12, sr);   // (a radio's own AGC)

    for (int i = 0; i < num; ++i)
    {
        float x[2];
        x[0] = io.getSample (0, start + i);
        x[1] = nCh > 1 ? io.getSample (1, start + i) : x[0];
        const auto w = (size_t) (written % histSize);
        hist[0][w] = x[0];
        hist[1][w] = x[1];
        inPow += (0.5f * (x[0] * x[0] + x[1] * x[1]) - inPow) * powCoef;
        float y[2] = { x[0], x[1] };

        // ---- stutter / roll: replay the slice from the history
        const float stutTarget = (on[stutter] || on[roll]) ? 1.0f : 0.0f;
        stutEnv += (stutTarget - stutEnv) * cFast;
        if (stutTarget == 0.0f && stutEnv < 1.0e-4f) stutEnv = 0.0f;
        if (stutEnv > 0.0f)
        {
            if (on[roll])
            {
                const int k = juce::jmin (3, (int) ((double) (written - pressedAt[roll]) / spb));
                const int len = juce::jmax (32, slice0 >> k);   // faster every beat you hold it
                if (len != sliceLen) { sliceLen = len; stutPos %= sliceLen; }
            }
            const int fade = juce::jmin (sliceLen / 4, (int) (0.0015 * sr) + 1);
            float g = 1.0f;
            if (stutPos < fade) g = (float) stutPos / (float) fade;
            else if (stutPos > sliceLen - fade) g = (float) (sliceLen - stutPos) / (float) fade;
            const juce::int64 idx = sliceStart + stutPos;
            for (int ch = 0; ch < 2; ++ch)
            {
                const float s = idx >= 0 && idx <= written ? hist[ch][(size_t) (idx % histSize)] * g : 0.0f;
                y[ch] += (s - y[ch]) * stutEnv;
            }
            if (++stutPos >= sliceLen) stutPos = 0;
        }

        // ---- reverse: the history read backwards from the moment you pressed
        {
            const juce::int64 rp = 2 * revFrom - written - 1;
            const bool canRead = rp > written - histSize + 64 && rp >= 0;
            const float target = on[reverse] && canRead ? 1.0f : 0.0f;
            revEnv += (target - revEnv) * (target > revEnv ? cXf : cXfOut);
            if (target == 0.0f && revEnv < 1.0e-4f) revEnv = 0.0f;
            if (revEnv > 0.0f && canRead)
                for (int ch = 0; ch < 2; ++ch)
                    y[ch] += (hist[ch][(size_t) (rp % histSize)] - y[ch]) * revEnv;
        }

        // ---- backspin: flicked back, then spinning down to a stop (silent until you let go)
        {
            const float target = on[backspin] ? 1.0f : 0.0f;
            spinEnv += (target - spinEnv) * (target > spinEnv ? cXf : cXfOut);
            if (target == 0.0f && spinEnv < 1.0e-4f) spinEnv = 0.0f;
            if (spinEnv > 0.0f)
            {
                const double t = (double) (written - pressedAt[backspin]);
                if (on[backspin])
                {
                    const double u = (t - flickLen) / spinStop;
                    spinRate = t < flickLen ? 1.0 - (1.0 + spinPeak) * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * t / flickLen))
                                            : (u < 1.0 ? -spinPeak * std::pow (1.0 - u, 1.6) : 0.0);
                }
                const double speed = std::abs (spinRate);
                // fast: several reads across the span (no aliasing fizz); slow: darker and quieter, like a slowing record
                const int taps = juce::jlimit (1, 5, (int) std::ceil (speed));
                const float g = (float) std::pow (juce::jmin (1.0, speed / 0.4), 0.8);
                const float toneC = (float) juce::jlimit (0.05, 1.0, 0.15 + 0.85 * juce::jmin (1.0, speed));
                for (int ch = 0; ch < 2; ++ch)
                {
                    float acc = 0.0f;
                    for (int k = 0; k < taps; ++k) acc += histAt (ch, spinPos + spinRate * (double) k / taps);
                    spinTone[ch] += (acc / (float) taps - spinTone[ch]) * toneC;
                    y[ch] += (spinTone[ch] * g - y[ch]) * spinEnv;
                }
                spinPos = juce::jlimit ((double) (written - histSize + 16), (double) written, spinPos + spinRate);
            }
        }

        // ---- freeze: the moment you pressed, held (a spectral freeze)
        {
            if (fzStage >= 0)
            {
                if (! on[freeze]) fzStage = -1;   // let go before it was ready: nothing to hear
                else
                {
                    while (fzStage < 3 + fzPreroll && fzSince >= freezeStageAt (fzStage)) freezeStage (fzStage++);
                    if (fzSince >= fzReadyAt) { fzStage = -1; fzReady = true; fzToHop = fzHop; }
                    else ++fzSince;
                }
            }
            const float target = on[freeze] && fzReady ? 1.0f : 0.0f;
            fzEnv += (target - fzEnv) * (target > fzEnv ? cMid : cFreezeOut);
            if (target == 0.0f && fzEnv < 1.0e-4f) { fzEnv = 0.0f; if (! on[freeze]) fzReady = false; }
            if (fzEnv > 0.0f)
            {
                const float mix = fzEnv * (0.75f + 0.25f * level[freeze]);
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float z = fzOla[ch][(size_t) fzPos] * fzMakeup;
                    fzOla[ch][(size_t) fzPos] = 0.0f;
                    y[ch] += (z - y[ch]) * mix;
                }
                fzPos = (fzPos + 1) % fzN;
                if (--fzToHop <= 0)
                {
                    freezeFrame();
                    fzToHop = fzHop;
                }
            }
        }

        // ---- tape stop: a read head that slows to a halt
        const float tapeTarget = on[tapeStop] ? 1.0f : 0.0f;
        tapeEnv += (tapeTarget - tapeEnv) * (tapeTarget > tapeEnv ? cInst : cMid);
        if (tapeTarget == 0.0f && tapeEnv < 1.0e-4f) tapeEnv = 0.0f;
        if (tapeEnv > 0.0f)
        {
            if (on[tapeStop])
            {
                const double t = (double) (written - pressedAt[tapeStop]) / tapeDur;
                tapeRate = t < 1.0 ? std::pow (1.0 - t, 1.2) : 0.0;
            }
            const float coef = (float) juce::jlimit (0.02, 1.0, tapeRate * 1.2);
            const float g = (float) std::pow (tapeRate, 0.25) * (float) juce::jmin (1.0, tapeRate / 0.04);   // fades to nothing, no drop-off
            for (int ch = 0; ch < 2; ++ch)
            {
                tapeLp[ch] += (histAt (ch, tapeRead) - tapeLp[ch]) * coef;
                y[ch] += (tapeLp[ch] * g - y[ch]) * tapeEnv;
            }
            tapeRead = juce::jmin ((double) written, tapeRead + tapeRate);
        }

        // ---- pitch down: two read heads gliding through a short buffer, crossfaded (a granular shifter)
        {
            const float target = on[pitchDown] ? 1.0f : 0.0f;
            pitchEnv += (target - pitchEnv) * (target > pitchEnv ? cMid : cXfOut);
            if (target == 0.0f && pitchEnv < 1.0e-4f) pitchEnv = 0.0f;
            if (pitchEnv > 0.0f)
            {
                pdBuf[0][(size_t) pdW] = y[0];
                pdBuf[1][(size_t) pdW] = y[1];
                const double held = (double) (written - pressedAt[pitchDown]) / (0.25 * spb);
                const double semis = pdTarget * (held >= 1.0 ? 1.0 : 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * held));
                const double ratio = std::pow (2.0, semis / 12.0);
                pdPhase += (1.0 - ratio) / pdWin;
                pdPhase -= std::floor (pdPhase);
                float wet[2] = { 0.0f, 0.0f };
                for (int head = 0; head < 2; ++head)
                {
                    double ph = pdPhase + 0.5 * head;
                    ph -= std::floor (ph);
                    const float w = (float) std::sin (juce::MathConstants<double>::pi * ph);
                    double rp = (double) pdW - (2.0 + ph * pdWin);
                    if (rp < 0.0) rp += pdSize;
                    const int i0 = (int) rp;
                    const float fr = (float) (rp - i0);
                    const int i1 = (i0 + 1) % pdSize;
                    for (int ch = 0; ch < 2; ++ch)
                        wet[ch] += (pdBuf[ch][(size_t) i0] + (pdBuf[ch][(size_t) i1] - pdBuf[ch][(size_t) i0]) * fr) * w * w;
                }
                pdW = (pdW + 1) % pdSize;
                for (int ch = 0; ch < 2; ++ch)
                    y[ch] += (wet[ch] - y[ch]) * pitchEnv;
            }
        }

        // ---- filter sweep (low-pass down while held)
        filterProg = on[filter] ? juce::jmin (1.0f, filterProg + filterStep) : juce::jmax (0.0f, filterProg - filterBack);
        if (filterProg > 0.0f)
        {
            if (! filterLive || (i & 15) == 0)
            {
                const double depth = (0.15 + 0.85 * knob[filterAmount]) * (0.55 + 0.45 * level[filter]);   // (1.0 at the defaults)
                const double hz = 20000.0 * std::pow (250.0 / 20000.0, std::pow ((double) filterProg, 0.8) * depth);
                for (auto& f : lp) f.set (sr, hz, 1.0);
                filterLive = true;
            }
            const float mix = juce::jmin (1.0f, filterProg * 20.0f);
            for (int ch = 0; ch < 2; ++ch)
            {
                float l, b, h;
                lp[ch].process (y[ch], l, b, h);
                y[ch] += (l - y[ch]) * mix;
            }
        }
        else if (filterLive || lp[0].ic1 != 0.0f)
        {
            for (auto& f : lp) f.clear();
            filterLive = false;
        }

        // ---- riser: high-pass up plus rising noise
        riserProg = on[riser] ? juce::jmin (1.0f, riserProg + riserStep) : juce::jmax (0.0f, riserProg - riserBack);
        if (riserProg > 0.0f)
        {
            const double amt = 0.5 + 0.5 * level[riser];
            if (! riserLive || (i & 15) == 0)
            {
                const double hpHz = 20.0 * std::pow (1500.0 / 20.0, std::pow ((double) riserProg, 1.2) * amt * (0.4 + 0.6 * knob[filterAmount]));
                const double bpHz = 300.0 * std::pow (9000.0 / 300.0, (double) riserProg);
                for (auto& f : hp) f.set (sr, hpHz, 1.4);
                for (auto& f : noiseBp) f.set (sr, bpHz, 0.7);
                riserLive = true;
            }
            const float mix = juce::jmin (1.0f, riserProg * 20.0f);
            const float nl = std::sqrt (inPow) * 2.8f * std::pow (riserProg, 1.5f) * (float) amt;
            for (int ch = 0; ch < 2; ++ch)
            {
                float l, b, h;
                hp[ch].process (y[ch], l, b, h);
                y[ch] += (h - y[ch]) * mix;
                float nl2, nb, nh;
                noiseBp[ch].process (noise.nextFloat() * 2.0f - 1.0f, nl2, nb, nh);
                y[ch] += nb * nl;
            }
        }
        else if (riserLive || hp[0].ic1 != 0.0f)
        {
            for (int ch = 0; ch < 2; ++ch) { hp[ch].clear(); noiseBp[ch].clear(); }
            riserLive = false;
        }

        // ---- radio: narrow, band-limited, a mid push, a little speaker breaking up, filtered again
        {
            const float target = on[radio] ? 1.0f : 0.0f;
            radEnv += (target - radEnv) * (target > radEnv ? cMid : cXfOut);
            if (target == 0.0f && radEnv < 1.0e-4f) radEnv = 0.0f;
            if (radEnv > 0.0f)
            {
                const float mid = 0.5f * (y[0] + y[1]), side = 0.5f * (y[0] - y[1]) * 0.25f;
                float r[2] = { mid + side, mid - side };
                const float drive = radDrive / juce::jmax (0.02f, 3.0f * std::sqrt (inPow));
                float pw = 0.0f;
                for (int ch = 0; ch < 2; ++ch)
                {
                    float l, b, h;
                    for (int k = 0; k < 2; ++k) { radHp[ch][k].process (r[ch], l, b, h); r[ch] = h; }
                    for (int k = 0; k < 2; ++k) { radLp[ch][k].process (r[ch], l, b, h); r[ch] = l; }
                    radBp[ch].process (r[ch], l, b, h);
                    r[ch] += b * 0.9f;                              // the honky mids of a small speaker
                    r[ch] = std::tanh (r[ch] * drive) / drive;       // (band-limited first, so it breaks up without fizz)
                    radLp2[ch].process (r[ch], l, b, h);
                    r[ch] = l;
                    radHp2[ch].process (r[ch], l, b, h);            // (and the breakup's rumble: a small speaker has no lows)
                    r[ch] = h;
                    pw += 0.5f * r[ch] * r[ch];
                }
                // the same loudness as the track going in (a touch under: it sounds smaller)
                radPow += (pw - radPow) * cRadPow;
                const float want = juce::jlimit (0.5f, 6.0f, std::sqrt (inPow / juce::jmax (1.0e-9f, radPow)) * 0.85f);
                radGain += (want - radGain) * cRadLevel;
                for (int ch = 0; ch < 2; ++ch)
                    y[ch] += (r[ch] * radGain - y[ch]) * radEnv;
            }
        }

        // ---- bitcrush: sample-and-hold at a lower rate, fewer bits, the harshest top taken off
        {
            const float target = on[crush] ? 1.0f : 0.0f;
            crushEnv += (target - crushEnv) * cXf;
            if (target == 0.0f && crushEnv < 1.0e-4f) crushEnv = 0.0f;
            if (crushEnv > 0.0f)
            {
                crushPhase += crushStep;
                if (crushPhase >= 1.0)
                {
                    crushPhase -= std::floor (crushPhase);
                    for (int ch = 0; ch < 2; ++ch)
                        crushHold[ch] = std::round (y[ch] * crushLevels) / crushLevels;
                }
                for (int ch = 0; ch < 2; ++ch)
                {
                    float l, b, h;
                    crushLp[ch].process (crushHold[ch], l, b, h);
                    y[ch] += (l - y[ch]) * crushEnv;
                }
            }
        }

        // ---- flanger: a short swept delay fed back on itself (a jet), one sweep a bar
        {
            const float target = on[flanger] ? 1.0f : 0.0f;
            flEnv += (target - flEnv) * (target > flEnv ? cMid : cXfOut);
            if (target == 0.0f && flEnv < 1.0e-4f) flEnv = 0.0f;
            if (flEnv > 0.0f)
            {
                const double ph = (ppq + (double) i / spb) / 4.0;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const double lfo = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (ph + 0.25 * ch));
                    const double d = (0.0003 + 0.0045 * lfo) * sr;
                    double rp = (double) flW - d;
                    if (rp < 0.0) rp += flSize;
                    const int i0 = (int) rp;
                    const float fr = (float) (rp - i0);
                    const int i1 = (i0 + 1) % flSize;
                    const float wet = flBuf[ch][(size_t) i0] + (flBuf[ch][(size_t) i1] - flBuf[ch][(size_t) i0]) * fr;
                    // (no lows in the feedback: the low end stays solid)
                    flHp[ch] += (wet - flHp[ch]) * flHpC;
                    flBuf[ch][(size_t) flW] = y[ch] + std::tanh ((wet - flHp[ch]) * flFb);
                    flLast[ch] = 0.6f * (y[ch] + wet);
                }
                flW = (flW + 1) % flSize;
                for (int ch = 0; ch < 2; ++ch)
                    y[ch] += (flLast[ch] - y[ch]) * flEnv;
            }
        }

        // ---- gate: on and off in time with the beat, with soft edges
        {
            const float target = on[gate] ? 1.0f : 0.0f;
            gateEnv += (target - gateEnv) * cXf;
            if (target == 0.0f && gateEnv < 1.0e-4f) { gateEnv = 0.0f; gateGain = 1.0f; }
            if (gateEnv > 0.0f)
            {
                double ph = (ppq + (double) i / spb) / gateStep;
                ph -= std::floor (ph);
                const float want = ph < 0.55 ? 1.0f : 1.0f - gateDepth;
                gateGain += (want - gateGain) * (want > gateGain ? gateAtk : gateRel);
                const float g = 1.0f + (gateGain - 1.0f) * gateEnv;
                y[0] *= g;
                y[1] *= g;
            }
        }

        // ---- echo out: the thrown 1/8 bounces around while the track drops out
        echoHold += ((on[echo] ? 1.0f : 0.0f) - echoHold) * cFast;
        if (! on[echo] && echoHold < 1.0e-4f) echoHold = 0.0f;
        float eo[2] = { 0.0f, 0.0f }, wo[2] = { 0.0f, 0.0f };
        // ---- wash: a reverb that swells while held
        washSend = on[wash] ? juce::jmin (1.0f, washSend + washStep) : juce::jmax (0.0f, washSend - washBack);
        washDuck += ((on[wash] ? 0.6f * washSend : 0.0f) - washDuck) * cSlow;
        if (! on[wash] && washDuck < 1.0e-4f) washDuck = 0.0f;

        if (tailsLive)
        {
            float send[2] = { 0.0f, 0.0f };
            if (echoSendLeft > 0)
            {
                const int fadeN = juce::jmax (1, juce::jmin (echoSendLen / 4, (int) (0.005 * sr)));
                const int done = echoSendLen - echoSendLeft;
                const float g = juce::jmin (1.0f, (float) echoSendLeft / fadeN, (float) (done + 1) / fadeN);
                send[0] = y[0] * g;
                send[1] = y[1] * g;
                --echoSendLeft;
            }
            double rp = (double) dW - echoD;
            if (rp < 0.0) rp += dSize;
            const int i0 = (int) rp;
            const float f = (float) (rp - i0);
            const int i1 = (i0 + 1) % dSize;
            const float oL = dl[(size_t) i0] + (dl[(size_t) i1] - dl[(size_t) i0]) * f;
            const float oR = dr[(size_t) i0] + (dr[(size_t) i1] - dr[(size_t) i0]) * f;
            // darker and thinner on every repeat
            echoTone[0] += (oL - echoTone[0]) * toneLp;  echoTone[1] += (echoTone[0] - echoTone[1]) * toneHp;
            echoTone[2] += (oR - echoTone[2]) * toneLp;  echoTone[3] += (echoTone[2] - echoTone[3]) * toneHp;
            const float fL = echoTone[0] - echoTone[1], fR = echoTone[2] - echoTone[3];
            dl[(size_t) dW] = 0.5f * (send[0] + send[1]) + fR * echoFb;
            dr[(size_t) dW] = fL * echoFb;
            dW = (dW + 1) % dSize;
            eo[0] = oL * echoLevel;
            eo[1] = oR * echoLevel;

            // reverb: 8 damped delay lines through a Hadamard matrix
            const float wl = 0.5f + 0.5f * level[wash];
            const float in[2] = { y[0] * washSend * wl, y[1] * washSend * wl };
            float o[8];
            for (int k = 0; k < 8; ++k)
            {
                const float v = fdn[k][(size_t) fdnPos[k]];
                fdnLp[k] += (v - fdnLp[k]) * 0.7f;
                o[k] = fdnLp[k] * fdnGain[k];
            }
            for (int h = 1; h < 8; h <<= 1)
                for (int a = 0; a < 8; a += h * 2)
                    for (int b = a; b < a + h; ++b)
                    {
                        const float p = o[b], q = o[b + h];
                        o[b] = p + q;
                        o[b + h] = p - q;
                    }
            float outL = 0.0f, outR = 0.0f;
            for (int k = 0; k < 8; ++k)
            {
                const float v = o[k] * 0.35355339f;
                fdn[k][(size_t) fdnPos[k]] = v + in[k & 1] * 0.5f;
                fdnPos[k] = (fdnPos[k] + 1) % fdnLen[k];
                outL += v * ((k % 2) ? -1.0f : 1.0f);
                outR += v * (((k / 2) % 2) ? -1.0f : 1.0f);
            }
            wo[0] = outL * 0.45f;
            wo[1] = outR * 0.45f;
            tailPeak = juce::jmax (tailPeak, juce::jmax (std::abs (eo[0]), std::abs (eo[1])), juce::jmax (std::abs (wo[0]), std::abs (wo[1])));
        }

        // ---- cut
        cutEnv += ((on[cut] ? 1.0f : 0.0f) - cutEnv) * cFast;
        if (! on[cut] && cutEnv < 1.0e-4f) cutEnv = 0.0f;

        const float dry = (1.0f - echoHold) * (1.0f - cutEnv) * (1.0f - washDuck);
        const float out0 = y[0] * dry + eo[0] + wo[0];
        const float out1 = y[1] * dry + eo[1] + wo[1];
        if (nCh > 1)
        {
            io.setSample (0, start + i, out0);
            io.setSample (1, start + i, out1);
        }
        else
            io.setSample (0, start + i, 0.5f * (out0 + out1));
        ++written;
    }

    // tails that have died away: clear them so the plug-in goes back to a clean pass-through
    if (tailsLive)
    {
        if (tailPeak > 1.0e-6f || echoSendLeft > 0 || washSend > 0.0f || on[echo] || on[wash]) quietSamples = 0;
        else quietSamples += num;
        if (quietSamples > (int) sr)
        {
            std::fill (dl.begin(), dl.end(), 0.0f);
            std::fill (dr.begin(), dr.end(), 0.0f);
            for (int k = 0; k < 8; ++k) { std::fill (fdn[k].begin(), fdn[k].end(), 0.0f); fdnLp[k] = 0.0f; }
            for (auto& t : echoTone) t = 0.0f;
            tailsLive = false;
        }
    }

    const float tail = juce::jmin (1.0f, tailPeak * 8.0f);
    const float act[numPads] = { on[stutter] ? 1.0f : 0.0f, on[roll] ? 1.0f : 0.0f, filterProg, riserProg, tapeEnv,
                                 on[echo] ? 1.0f : juce::jmin (0.6f, tail), on[wash] ? juce::jmax (0.4f, washSend) : juce::jmin (0.6f, tail), cutEnv,
                                 revEnv, spinEnv, crushEnv, pitchEnv, gateEnv, flEnv, fzEnv, radEnv };
    for (int p = 0; p < numPads; ++p)
        activity[(size_t) p].store (on[p] ? juce::jmax (0.35f, act[p]) : act[p], std::memory_order_relaxed);
}

} // namespace km
