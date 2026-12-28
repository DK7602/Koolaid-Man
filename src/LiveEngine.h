#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <memory>

namespace juce::dsp { class FFT; }
#include <array>
#include <atomic>
#include <vector>

namespace km
{

/** LIVE PADS: real-time drop gestures played on top of the plug-in's output while the DAW
    plays. A pad is "held" from the on-screen pads, a MIDI note (C1 = note 36 upwards: two banks
    of eight, C1-G1 and G#1-D#2, like a keyboard's two pad banks) or host automation. Eight
    knobs (MIDI controllers or the screen) set how the pads sound. Everything is tempo-synced
    to the host.

    Real-time safe: all memory is allocated in prepare(). With no pad held and no echo /
    reverb tail ringing, the audio passes through bit-for-bit untouched. */
class LiveEngine
{
public:
    enum Pad { stutter = 0, roll, filter, riser, tapeStop, echo, wash, cut,               // bank A
               reverse, backspin, crush, pitchDown, gate, flanger, freeze, radio,       // bank B
               numPads };
    static constexpr int bankSize = 8;
    static constexpr int firstNote = 36;   // C1 (in the C3 = 60 convention Cubase uses)

    /** The knobs: how the pads sound (0..1 each). */
    enum Knob { stutterRate = 0, rollRate, filterAmount, echoAmount, washAmount, crushAmount, pitchAmount, gateRate, numKnobs };

    static const char* padName (int pad);
    static const char* padHint (int pad);
    static juce::String noteName (int pad);   // "C1", "C#1", ...
    static juce::String midiNoteName (int note);

    static const char* knobName (int knob);
    static const char* knobHint (int knob);
    static float knobDefault (int knob);
    static juce::String knobValueText (int knob, float value);   // "1/8", "75%", "-12"
    static int defaultController (int knob);                    // the MIDI CC an Arturia keyboard's knob sends
    /** STUTTER / ROLL repeat length in beats: 1/4, 1/8 or 1/16 note. */
    static double repeatBeats (float value) { return value < 1.0f / 3.0f ? 1.0 : (value < 2.0f / 3.0f ? 0.5 : 0.25); }
    /** GATE step in beats: 1/8, 1/16 or 1/32 note. */
    static double gateBeats (float value)   { return value < 1.0f / 3.0f ? 0.5 : (value < 2.0f / 3.0f ? 0.25 : 0.125); }

    LiveEngine();
    ~LiveEngine();
    void prepare (double sampleRate, int maxBlock);
    void reset();

    /** Processes [start, start + num) of 'io' in place. held[p] is the pad's intensity
        (0 = not held, up to 1 = full). bpm and ppq describe the segment's first sample.
        knobs[k] are the knobs (numKnobs values, 0..1), or nullptr for their defaults. */
    void process (juce::AudioBuffer<float>& io, int start, int num, const float* held, double bpm, double ppq,
                  const float* knobs = nullptr);

    /** 0..1 per pad, for the lights on the pads. */
    float getActivity (int pad) const { return activity[(size_t) pad].load (std::memory_order_relaxed); }
    bool isIdle() const { return idle; }

private:
    void press (int pad, float intensity, double bpm, double ppq);
    float histAt (int ch, double pos) const;
    float knob[numKnobs] {};

    double sr = 48000.0;
    bool prepared = false, idle = true;

    // everything that came in, so stutters and the tape stop can play from the past
    std::vector<float> hist[2];
    int histSize = 0;
    juce::int64 written = 0;

    bool on[numPads] {};
    float level[numPads] {};
    juce::int64 pressedAt[numPads] {};
    std::array<std::atomic<float>, numPads> activity {};

    // stutter / roll
    juce::int64 sliceStart = 0;
    int sliceLen = 1, slice0 = 1, stutPos = 0;
    float stutEnv = 0.0f;

    // tape stop
    double tapeRead = 0.0, tapeDur = 1.0;
    float tapeEnv = 0.0f, tapeLp[2] {};

    // filter sweep / riser
    struct Svf
    {
        float ic1 = 0, ic2 = 0, a1 = 0, a2 = 0, a3 = 0, k = 1;
        void set (double sampleRate, double hz, double res);
        void process (float x, float& lp, float& bp, float& hp);
        void clear() { ic1 = ic2 = 0.0f; }
    };
    Svf lp[2], hp[2], noiseBp[2];
    float filterProg = 0.0f, riserProg = 0.0f, inPow = 0.0f;
    juce::Random noise;

    // echo throw (dotted 1/8 ping-pong)
    std::vector<float> dl, dr;
    int dSize = 0, dW = 0;
    int echoSendLeft = 0, echoSendLen = 1;
    float echoHold = 0.0f, echoTone[4] {}, echoLevel = 0.9f, echoFb = 0.6f;

    // reverb wash (8-line FDN)
    std::vector<float> fdn[8];
    int fdnLen[8] {}, fdnPos[8] {};
    float fdnGain[8] {}, fdnLp[8] {};
    float washSend = 0.0f, washDuck = 0.0f;

    // cut
    float cutEnv = 0.0f;

    // reverse: the track played backwards from the moment you pressed
    juce::int64 revFrom = 0;
    float revEnv = 0.0f;

    // backspin: the record flicked backwards, spinning down to a stop
    double spinPos = 0.0, spinRate = 0.0;
    float spinEnv = 0.0f, spinTone[2] {};

    // bitcrush
    double crushPhase = 1.0;
    float crushHold[2] {}, crushEnv = 0.0f;
    Svf crushLp[2];

    // pitch down: two overlapping read heads (a granular pitch shifter)
    std::vector<float> pdBuf[2];
    int pdSize = 0, pdW = 0;
    double pdPhase = 0.0;
    float pitchEnv = 0.0f;

    // gate
    float gateEnv = 0.0f, gateGain = 1.0f;

    // flanger
    std::vector<float> flBuf[2];
    int flSize = 0, flW = 0;
    float flEnv = 0.0f, flHp[2] {}, flLast[2] {};

    // freeze: the moment you pressed, held. A phase-locked spectral freeze: the notes in it keep
    // ringing steadily (their phases carried on from frame to frame, as a phase vocoder does), and
    // the rest (noise, air, reverb) plays on with fresh random phases, smooth and with no rhythm
    // left in it. The analysis is spread over the first ~20 ms after the press, so pressing never
    // costs the audio thread a dropout.
    std::unique_ptr<juce::dsp::FFT> fzFft;
    int fzN = 0, fzHop = 0, fzBins = 0, fzPos = 0, fzToHop = 0, fzUnit = 0;
    std::vector<float> fzCap[2], fzMag[2], fzOla[2], fzWork[2], fzOffC[2], fzOffS[2];
    std::vector<float> fzWin, fzRefPow, fzRefPh1, fzRefPh2, fzRel;
    std::vector<double> fzAdv, fzRun, fzPrefix;
    std::vector<int> fzLock;               // per bin: the note (its peak bin) it rings with, or -1 (random)
    int fzStage = -1, fzSince = 0, fzReadyAt = 0;
    bool fzReady = false;
    float fzEnv = 0.0f, fzMakeup = 1.0f;
    static constexpr int fzPreroll = 4;    // frames overlapping at any moment (hop = N / 4)
    int freezeStageAt (int stage) const { return 2 * fzUnit * stage; }   // (each stage is two FFTs)
    void freezeStage (int stage);
    void freezeAnalyse();
    void freezeFrame();

    // radio
    Svf radHp[2][2], radLp[2][2], radBp[2], radLp2[2], radHp2[2];
    float radEnv = 0.0f, radPow = 0.0f, radGain = 1.0f;
    double washRt = 0.0;

    float tailLevel = 0.0f;   // how loud the echo / reverb tails still are
    int quietSamples = 0;
    bool tailsLive = false;
};

} // namespace km
