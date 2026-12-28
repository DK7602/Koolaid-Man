// Offline engine test: builds a synthetic 8-bar beat, runs drum detection and
// renders every move/mode, every factory preset and a batch of Rolls.
// Usage: KoolaidTests [outputDir|-] [sampleRate]   (writes WAVs when an output dir is given)

#include <set>
#include <limits>
#if defined (__linux__)
 #include <sys/resource.h>
#endif
#include <map>
#include <juce_audio_formats/juce_audio_formats.h>
#include <complex>
#include "Model.h"
#include "MixCompare.h"
#include "DropRenderer.h"
#include "DrumDetector.h"
#include "Presets.h"
#include "Mastering.h"
#include "MoveProcessors.h"
#include "KeyDetector.h"
#include "LiveEngine.h"
#include "SectionDetector.h"
#include "SoundDesign.h"

using namespace km;

static juce::AudioBuffer<float> makeBeat (double sr, double bpm, int bars, bool withPad = true)
{
    const double spb = sr * 60.0 / bpm;
    const int n = (int) (spb * 4 * bars);
    juce::AudioBuffer<float> b (2, n);
    b.clear();
    juce::Random rng (42);
    const auto snare = synthSnare (sr);
    const auto hat = synthHat (sr, false);
    auto add = [&] (const juce::AudioBuffer<float>& s, int pos, float g)
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < s.getNumSamples() && pos + i < n; ++i)
                b.addSample (ch, pos + i, s.getSample (ch, i) * g);
    };
    for (int beat = 0; beat < 4 * bars; ++beat)
    {
        const int pos = (int) (beat * spb);
        if (beat % 2 == 0)   // 808 kick on 1 and 3
            for (int i = 0; i < (int) (spb * 0.9) && pos + i < n; ++i)
            {
                const double t = i / sr;
                const double f = 45.0 + 120.0 * std::exp (-t * 40.0);
                const float v = (float) (std::sin (juce::MathConstants<double>::twoPi * f * t) * std::exp (-t * 3.0) * 0.6);
                b.addSample (0, pos + i, v);
                b.addSample (1, pos + i, v);
            }
        else
            add (snare, pos, 0.5f);
        add (hat, pos, 0.25f);
        add (hat, pos + (int) (spb / 2), 0.18f);
    }
    // a pad so there is something musical to process
    for (int i = 0; i < (withPad ? n : 0); ++i)
    {
        const double t = i / sr;
        const float v = (float) (0.05 * (std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)
                                         + std::sin (juce::MathConstants<double>::twoPi * 277.18 * t)
                                         + std::sin (juce::MathConstants<double>::twoPi * 329.63 * t)));
        b.addSample (0, i, v);
        b.addSample (1, i, v * 0.9f);
    }
    return b;
}

static juce::AudioBuffer<float> full (const RenderResult& r) { return r.copyOf (RenderResult::Layer::mix, 0, r.length); }

static double rmsDiff (const juce::AudioBuffer<float>& y, const juce::AudioBuffer<float>& x, juce::int64 a, juce::int64 b)
{
    double acc = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (auto i = a; i < b; ++i)
        {
            const double d = y.getSample (ch, (int) i) - x.getSample (juce::jmin (ch, x.getNumChannels() - 1), (int) i);
            acc += d * d;
        }
    return std::sqrt (acc / juce::jmax<double> (1.0, 2.0 * (double) (b - a)));
}

static double rmsDb (const juce::AudioBuffer<float>& b, int start, int len)
{
    double s = 0;
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        for (int i = start; i < start + len; ++i) s += (double) b.getSample (ch, i) * b.getSample (ch, i);
    return 10.0 * std::log10 (s / juce::jmax (1, len * b.getNumChannels()) + 1.0e-12);
}

/** Largest per-beat level jump (dB) of the rendered zone over the original audio. */
static double maxBeatJump (const RenderResult& r, const juce::AudioBuffer<float>& orig)
{
    const int beat = (int) r.samplesPerBeat;
    const auto mix = full (r);
    double worst = -100.0;
    for (auto s = r.zoneStart; s + beat <= r.zoneEnd; s += beat)
    {
        const double ref = juce::jmax (rmsDb (orig, (int) s, beat), rmsDb (orig, (int) r.zoneStart, (int) (r.zoneEnd - r.zoneStart)));
        worst = juce::jmax (worst, rmsDb (mix, (int) s, beat) - ref);
    }
    return worst;
}

/** A chord progression (triads with a few harmonics + root bass) over the drum beat. */
static juce::AudioBuffer<float> makeSong (double sr, double bpm, const std::vector<std::vector<int>>& chords)
{
    const double spb = sr * 60.0 / bpm;
    const int bars = (int) chords.size();
    auto b = makeBeat (sr, bpm, bars, false);
    const int n = b.getNumSamples();
    const auto hz = [] (int midi) { return 440.0 * std::pow (2.0, (midi - 69) / 12.0); };
    for (int bar = 0; bar < bars; ++bar)
    {
        const int s0 = (int) (bar * 4 * spb), s1 = juce::jmin (n, (int) ((bar + 1) * 4 * spb));
        for (int note : chords[(size_t) bar])
            for (int h = 1; h <= 4; ++h)
            {
                const double f = hz (note) * h;
                for (int i = s0; i < s1; ++i)
                {
                    const double t = (i - s0) / sr;
                    const float v = (float) (0.05 / h * std::sin (juce::MathConstants<double>::twoPi * f * t) * (1.0 - std::exp (-t * 30.0)));
                    b.addSample (0, i, v);
                    b.addSample (1, i, v);
                }
            }
        // bass: the chord root two octaves down
        const double fb = hz (chords[(size_t) bar][0] - 24);
        for (int i = s0; i < s1; ++i)
        {
            const float v = (float) (0.12 * std::sin (juce::MathConstants<double>::twoPi * fb * (i - s0) / sr));
            b.addSample (0, i, v);
            b.addSample (1, i, v);
        }
    }
    return b;
}

/** Click finder: samples where the 3rd difference (a discontinuity detector) of 'y' jumps far
    above its local level and the original 'x' has no such spike there. Returns the count and
    the worst one (in multiples of the local level). */
struct ClickReport { int count = 0; double worst = 0.0; juce::int64 where = -1; };
static ClickReport findClicks (const juce::AudioBuffer<float>& y, const juce::AudioBuffer<float>& x, int from, int to)
{
    ClickReport rep;
    const int n = y.getNumSamples();
    from = juce::jmax (3, from);
    to = juce::jmin (n, to);
    if (to - from < 1200) return rep;
    for (int ch = 0; ch < y.getNumChannels(); ++ch)
    {
        std::vector<float> d ((size_t) n, 0.0f), dx ((size_t) n, 0.0f);
        const float* a = y.getReadPointer (ch);
        const float* o = x.getReadPointer (juce::jmin (ch, x.getNumChannels() - 1));
        const int xn = x.getNumSamples();
        auto xs = [&] (int i) { return i < xn ? o[i] : 0.0f; };
        for (int i = 3; i < n; ++i)
        {
            d[(size_t) i] = std::abs (a[i] - 3.0f * a[i - 1] + 3.0f * a[i - 2] - a[i - 3]);
            dx[(size_t) i] = std::abs (xs (i) - 3.0f * xs (i - 1) + 3.0f * xs (i - 2) - xs (i - 3));
        }
        // running mean of the 3rd difference over +-10 ms
        const int w = 480;
        std::vector<double> pre ((size_t) n + 1, 0.0);
        for (int i = 0; i < n; ++i) pre[(size_t) i + 1] = pre[(size_t) i] + d[(size_t) i];
        for (int i = from; i < to; ++i)
        {
            const int lo = juce::jmax (0, i - w), hi = juce::jmin (n, i + w);
            const double local = (pre[(size_t) hi] - pre[(size_t) lo] - d[(size_t) i]) / (hi - lo - 1) + 1.0e-6;
            const double ratio = d[(size_t) i] / local;
            if (ratio > 25.0 && d[(size_t) i] > 0.02f && dx[(size_t) i] < 0.5f * d[(size_t) i])
            {
                ++rep.count;
                if (ratio > rep.worst) { rep.worst = ratio; rep.where = i; }
                i += 64;   // count each click once
            }
        }
    }
    return rep;
}

static bool checkBuffer (const juce::AudioBuffer<float>& b, const juce::String& what)
{
    float peak = 0;
    int where = 0;
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float v = b.getSample (ch, i);
            if (! std::isfinite (v)) { std::cout << "FAIL non-finite sample in " << what << "\n"; return false; }
            if (std::abs (v) > peak) { peak = std::abs (v); where = i; }
        }
    if (peak > 1.0001f) { std::cout << "FAIL peak " << peak << " at sample " << where << " of " << b.getNumSamples() << " in " << what << "\n"; return false; }
    return true;
}

static void writeWav (const juce::File& dir, const juce::String& name, const juce::AudioBuffer<float>& b, double sr)
{
    if (dir == juce::File()) return;
    dir.createDirectory();
    auto f = dir.getChildFile (juce::File::createLegalFileName (name) + ".wav");
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (24));
    if (w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

/** Of a sound's tonal energy (spectral peaks standing well clear of the noise around them,
    50 Hz..5 kHz), the share that sits on the given pitch classes. -1 = no tonal peaks at all. */
static double tonalShare (const juce::AudioBuffer<float>& b, double sr, const std::set<int>& pcs)
{
    const int order = juce::jlimit (12, 16, (int) std::lround (std::log2 (sr / 2.0)));
    const int size = 1 << order;
    std::vector<float> frame ((size_t) size * 2);
    std::vector<std::complex<double>> z ((size_t) size);
    auto magnitudes = [&]   // in-place radix-2 FFT of frame[0..size) -> |X| in frame[0..size/2]
    {
        for (int i = 0; i < size; ++i) z[(size_t) i] = frame[(size_t) i];
        for (int i = 1, j = 0; i < size; ++i)
        {
            int bit = size >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (z[(size_t) i], z[(size_t) j]);
        }
        for (int len = 2; len <= size; len <<= 1)
        {
            const std::complex<double> wl = std::polar (1.0, -juce::MathConstants<double>::twoPi / len);
            for (int i = 0; i < size; i += len)
            {
                std::complex<double> w (1.0);
                for (int k = 0; k < len / 2; ++k, w *= wl)
                {
                    const auto u = z[(size_t) (i + k)], v = z[(size_t) (i + k + len / 2)] * w;
                    z[(size_t) (i + k)] = u + v; z[(size_t) (i + k + len / 2)] = u - v;
                }
            }
        }
        for (int i = 0; i <= size / 2; ++i) frame[(size_t) i] = (float) std::abs (z[(size_t) i]);
    };
    double on = 0.0, all = 0.0;
    const int lo = (int) (50.0 * size / sr), hi = (int) (5000.0 * size / sr);
    for (int start = 0; start + size <= b.getNumSamples(); start += size / 2)
    {
        std::fill (frame.begin(), frame.end(), 0.0f);
        for (int i = 0; i < size; ++i)
        {
            const float w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (size - 1));
            for (int ch = 0; ch < b.getNumChannels(); ++ch) frame[(size_t) i] += b.getSample (ch, start + i) * w;
        }
        magnitudes();
        for (int k = juce::jmax (31, lo); k < juce::jmin (hi, size / 2 - 31); ++k)
        {
            const float m = frame[(size_t) k];
            if (m <= frame[(size_t) k - 1] || m < frame[(size_t) k + 1]) continue;
            double local = 0.0;
            for (int j = k - 30; j <= k + 30; ++j) local += frame[(size_t) j];
            if (m < 4.0 * local / 61.0) continue;
            const int pc = ((int) std::lround (69.0 + 12.0 * std::log2 (k * sr / size / 440.0)) % 12 + 12) % 12;
            all += (double) m * m;
            if (pcs.count (pc) > 0) on += (double) m * m;
        }
    }
    return all > 0.0 ? on / all : -1.0;
}

int songSavantTests();   // (SongSavantTest.cpp)

/** A song with a sung lead vocal in the middle (formant-shaped, with vibrato and syllables),
    over centred drums and bass, a wide pad and a guitar panned left. Returns the mix; the vocal
    alone and the band alone go into 'vocal' and 'band'. */
static juce::AudioBuffer<float> makeVocalSong (double sr, double bpm, int bars, juce::AudioBuffer<float>& vocal, juce::AudioBuffer<float>& band)
{
    const double spb = sr * 60.0 / bpm;
    const int n = (int) (spb * 4 * bars);
    band = makeBeat (sr, bpm, bars, false);
    vocal.setSize (2, n);
    vocal.clear();
    const double tp = juce::MathConstants<double>::twoPi;
    juce::Random rng (7);
    // the band: bass (centre), a wide detuned pad (different on each side), a guitar on the left
    double ph[8] {};
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr;
        const int bar = (int) (i / (spb * 4));
        const double root = (bar % 2 == 0) ? 55.0 : 49.0;
        ph[0] += root / sr;
        const float bass = (float) (0.22 * std::sin (tp * ph[0]));
        ph[1] += 220.0 * 1.004 / sr; ph[2] += 261.63 * 0.997 / sr; ph[3] += 329.63 * 1.003 / sr;
        ph[4] += 220.0 * 0.995 / sr; ph[5] += 261.63 * 1.005 / sr; ph[6] += 329.63 * 0.996 / sr;
        auto saw = [] (double p) { return 2.0 * (p - std::floor (p)) - 1.0; };
        const float padL = (float) (0.025 * (saw (ph[1]) + saw (ph[2]) + saw (ph[3]))), padR = (float) (0.025 * (saw (ph[4]) + saw (ph[5]) + saw (ph[6])));
        const double gt = std::fmod (t, 60.0 / bpm * 0.5);
        const float gtr = (float) (0.09 * std::sin (tp * 392.0 * t) * std::exp (-gt * 9.0) + 0.04 * std::sin (tp * 784.0 * t) * std::exp (-gt * 14.0));
        band.addSample (0, i, bass + padL + gtr * 0.85f);
        band.addSample (1, i, bass + padR + gtr * 0.15f);
    }
    // the vocal: a note per beat (A minor), sung on the first 3 beats of every bar
    const double notes[8] = { 440.0, 392.0, 349.23, 329.63, 293.66, 329.63, 392.0, 440.0 };
    juce::IIRFilter f1, f2, f3;
    f1.setCoefficients (juce::IIRCoefficients::makeBandPass (sr, 750.0, 5.0));
    f2.setCoefficients (juce::IIRCoefficients::makeBandPass (sr, 1150.0, 6.0));
    f3.setCoefficients (juce::IIRCoefficients::makeBandPass (sr, 2800.0, 8.0));
    double vph = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double beatPos = i / spb;
        const int beat = (int) beatPos;
        const double inBeat = beatPos - beat;
        const bool sing = beat % 4 != 3;
        const double f0 = notes[(size_t) (beat % 8)] * (1.0 + 0.006 * std::sin (tp * 5.5 * i / sr));
        vph += f0 / sr;
        double src = 2.0 * (vph - std::floor (vph)) - 1.0;   // a glottal-ish buzz
        src += 0.15 * (rng.nextFloat() * 2.0f - 1.0f);        // breath
        const float env = sing ? (float) (juce::jmin (1.0, inBeat / 0.06) * juce::jmin (1.0, (0.92 - inBeat) / 0.1)) : 0.0f;
        const float x = (float) src * juce::jmax (0.0f, env);
        const float y = f1.processSingleSampleRaw (x) * 1.0f + f2.processSingleSampleRaw (x) * 0.7f + f3.processSingleSampleRaw (x) * 0.35f;
        vocal.setSample (0, i, y * 0.5f);
        vocal.setSample (1, i, y * 0.5f);
    }
    juce::AudioBuffer<float> mix (band);
    for (int ch = 0; ch < 2; ++ch) mix.addFrom (ch, 0, vocal, ch, 0, n);
    return mix;
}

/** How well the vocal finder works on a mix where the vocal is known: the vocal's level over the
    error's (SDR), and how much of the band alone comes out as "vocal" (leak, in dB vs the vocal). */
static int vocalIsolationTest (double sr, const juce::File& outDir)
{
    juce::AudioBuffer<float> vocal, band;
    const auto mix = makeVocalSong (sr, 120.0, 4, vocal, band);
    const auto iso = vocalIsolated (mix, sr);
    const auto leak = vocalIsolated (band, sr);
    const int n = mix.getNumSamples();
    // (compared above 150 Hz, where the finder works: the voice's own lows are not kept)
    double ev = 0.0, ee = 0.0, el = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double v = vocal.getSample (0, i), e = iso.getSample (0, i) - v;
        ev += v * v; ee += e * e; el += (double) leak.getSample (0, i) * leak.getSample (0, i);
    }
    const double sdr = 10.0 * std::log10 (ev / juce::jmax (1.0e-12, ee));
    const double leakDb = 10.0 * std::log10 (juce::jmax (1.0e-12, el) / ev);
    std::cout << "vocal finder: SDR " << juce::String (sdr, 1) << " dB, band leak " << juce::String (leakDb, 1) << " dB\n";
    writeWav (outDir, "vocal finder - mix", mix, sr);
    writeWav (outDir, "vocal finder - found", iso, sr);
    writeWav (outDir, "vocal finder - band leak", leak, sr);
    int fails = 0;
    if (sdr < 4.0) { std::cout << "FAIL: the vocal finder's SDR is only " << sdr << " dB\n"; ++fails; }
    if (leakDb > -12.0) { std::cout << "FAIL: the vocal finder lets the band through (" << leakDb << " dB)\n"; ++fails; }
    return fails;
}

/** LIVE PADS (the real-time engine). */
static int livePadTests (double sr)
{

        const double lbpm = 120.0, spbL = 60.0 * sr / lbpm;
        const int total = (int) (spbL * 24);   // 6 bars
        juce::AudioBuffer<float> in (2, total);
        juce::Random lr (3);
        for (int i = 0; i < total; ++i)
        {
            const double t = i / sr;
            const float v = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * (200.0 + 40.0 * t) * t);
            in.setSample (0, i, v);
            in.setSample (1, i, v * 0.8f + 0.05f * (lr.nextFloat() - 0.5f));
        }
        juce::AudioBuffer<float> noiseIn (2, total);
        for (int i = 0; i < total; ++i) { noiseIn.setSample (0, i, 0.2f * (lr.nextFloat() * 2 - 1)); noiseIn.setSample (1, i, 0.2f * (lr.nextFloat() * 2 - 1)); }

        struct Ev { double beat; int pad; float value; };
        auto run = [&] (const juce::AudioBuffer<float>& src, std::vector<Ev> evs, int channels = 2, std::vector<float> knobs = {})
        {
            const float* kn = knobs.size() == (size_t) LiveEngine::numKnobs ? knobs.data() : nullptr;
            LiveEngine le;
            le.prepare (sr, 512);
            juce::AudioBuffer<float> out (channels, src.getNumSamples());
            for (int ch = 0; ch < channels; ++ch) out.copyFrom (ch, 0, src, ch, 0, src.getNumSamples());
            float held[LiveEngine::numPads] {};
            std::sort (evs.begin(), evs.end(), [] (const Ev& a, const Ev& b) { return a.beat < b.beat; });
            size_t e = 0;
            for (int b0 = 0; b0 < out.getNumSamples(); b0 += 512)
            {
                const int b1 = juce::jmin (out.getNumSamples(), b0 + 512);
                int pos = b0;
                while (e < evs.size() && (int) std::llround (evs[e].beat * spbL) < b1)
                {
                    const int at = juce::jmax (pos, (int) std::llround (evs[e].beat * spbL));
                    if (at > pos) le.process (out, pos, at - pos, held, lbpm, pos / spbL, kn);
                    pos = at;
                    held[evs[e].pad] = evs[e].value;
                    ++e;
                }
                if (b1 > pos) le.process (out, pos, b1 - pos, held, lbpm, pos / spbL, kn);
            }
            return out;
        };
        auto maxDiff = [&] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int ch, int s0, int s1, int lag = 0)
        {
            float d = 0.0f;
            for (int i = s0; i < s1; ++i) d = juce::jmax (d, std::abs (a.getSample (ch, i) - b.getSample (ch, i - lag)));
            return d;
        };
        auto rmsOfB = [&] (const juce::AudioBuffer<float>& a, int ch, int s0, int s1)
        {
            double acc = 0.0;
            for (int i = s0; i < s1; ++i) acc += (double) a.getSample (ch, i) * a.getSample (ch, i);
            return std::sqrt (acc / juce::jmax (1, s1 - s0));
        };
        auto at = [&] (double beat) { return (int) std::llround (beat * spbL); };
        int liveFails = 0;
        auto expect = [&] (bool ok, const juce::String& what) { std::cout << "  live: " << (ok ? "ok    " : "FAIL  ") << what << "\n"; if (! ok) ++liveFails; };

        {   // idle: untouched, bit for bit
            auto out = run (in, {});
            expect (maxDiff (out, in, 0, 0, total) == 0.0f && maxDiff (out, in, 1, 0, total) == 0.0f, "no pad held = exact pass-through");
        }
        {   // stutter pressed mid-1/8: plays on, then repeats that 1/8 from its grid line
            auto out = run (in, { { 1.3, LiveEngine::stutter, 1.0f }, { 4.3, LiveEngine::stutter, 0.0f } });
            const int L = at (0.5), slice = at (1.0), fade = (int) (0.003 * sr);
            float worst = 0.0f;
            for (int i = at (1.6); i < at (4.2); ++i)
            {
                const int ph = (i - slice) % L;
                if (ph < fade || ph > L - fade) continue;   // the tiny fades at the loop points
                worst = juce::jmax (worst, std::abs (out.getSample (0, i) - in.getSample (0, slice + ph)));
            }
            expect (worst < 2.0e-3f, "stutter repeats the 1/8 it was pressed in, on the grid (max error " + juce::String (worst, 5) + ")");
            expect (maxDiff (out, in, 0, at (1.3) - 4, at (1.5) - fade) < 1.0e-3f, "the stutter plays on seamlessly until the grid line");
            expect (maxDiff (out, in, 0, at (4.3) + (int) (0.05 * sr), at (6.0)) < 1.0e-3f, "back to the track after letting go");
            expect (maxDiff (out, in, 0, at (8.0), total) == 0.0f, "then exact pass-through again");
        }
        {   // roll: gets faster every beat
            auto out = run (in, { { 2.0, LiveEngine::roll, 1.0f }, { 6.0, LiveEngine::roll, 0.0f } });
            bool finite = true;
            for (int i = 0; i < total; ++i) finite &= std::isfinite (out.getSample (0, i));
            // in the 4th beat held the slice is 1/128 note... the 1/64 cap: period = spb / 16
            const int L = juce::jmax (32, at (0.25) >> 3), s0 = at (5.2);
            float worst = 0.0f;
            const int fade = juce::jmin (L / 4, (int) (0.0015 * sr) + 1);
            for (int i = s0; i < s0 + 4 * L; ++i)
            {
                const int ph = (i - at (2.0)) % L;
                if (ph < fade + 2 || ph > L - fade - 2) continue;
                worst = juce::jmax (worst, std::abs (out.getSample (0, i) - out.getSample (0, i - L)));
            }
            expect (finite && worst < 2.0e-3f, "roll speeds up to 1/64 repeats (period error " + juce::String (worst, 5) + ")");
        }
        {   // tape stop
            auto out = run (in, { { 2.0, LiveEngine::tapeStop, 1.0f }, { 4.0, LiveEngine::tapeStop, 0.0f } });
            expect (rmsOfB (out, 0, at (3.1), at (3.9)) < 1.0e-3, "tape stop slows to silence within a beat");
            expect (rmsOfB (out, 0, at (2.2), at (2.5)) > 0.05, "...playing (slower) on the way down");
            expect (maxDiff (out, in, 0, at (4.0) + (int) (0.06 * sr), at (6.0)) < 1.0e-3f, "the track comes back when you let go");
        }
        {   // cut
            auto out = run (in, { { 2.0, LiveEngine::cut, 1.0f }, { 3.0, LiveEngine::cut, 0.0f } });
            expect (rmsOfB (out, 0, at (2.0) + (int) (0.03 * sr), at (3.0)) < 1.0e-4, "cut is silent while held");
            expect (maxDiff (out, in, 0, at (3.0) + (int) (0.04 * sr), at (5.0)) < 1.0e-3f, "and comes straight back");
        }
        {   // echo out: the thrown 1/8 comes back a dotted 1/8 later, left first, then right
            auto out = run (in, { { 2.0, LiveEngine::echo, 1.0f }, { 4.0, LiveEngine::echo, 0.0f } });
            const int D = at (0.75);
            double num = 0, da = 0, db = 0;
            for (int i = at (2.8); i < at (3.2); ++i)
            {
                const double a = out.getSample (0, i), b = 0.5 * (in.getSample (0, i - D) + in.getSample (1, i - D));
                num += a * b; da += a * a; db += b * b;
            }
            const double corr = num / std::sqrt (da * db + 1.0e-20);
            expect (corr > 0.98, "first echo on the left, a dotted 1/8 later (correlation " + juce::String (corr, 3) + ")");
            expect (rmsOfB (out, 1, at (2.8), at (3.2)) < 0.02 * rmsOfB (out, 0, at (2.8), at (3.2)), "...and not on the right yet (ping-pong)");
            expect (rmsOfB (out, 1, at (3.55), at (3.95)) > 0.01, "second echo on the right");
            expect (rmsOfB (out, 0, at (3.3), at (3.45)) < 0.2 * rmsOfB (in, 0, at (3.3), at (3.45)), "the track drops out under the echoes");
        }
        {   // wash: rings on after letting go, then the plug-in goes back to a clean pass-through
            auto out = run (in, { { 2.0, LiveEngine::wash, 1.0f }, { 6.0, LiveEngine::wash, 0.0f } });
            juce::AudioBuffer<float> diff (2, total);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < total; ++i) diff.setSample (ch, i, out.getSample (ch, i) - in.getSample (ch, i));
            const double tail = rmsOfB (diff, 0, at (6.4), at (7.0));
            expect (tail > 0.005, "the reverb rings out after you let go (" + juce::String (tail, 4) + ")");
            const double grown = rmsOfB (diff, 0, at (5.5), at (6.0)), early = rmsOfB (diff, 0, at (2.05), at (2.3));
            expect (grown > early * 2.0, "the wash swells while held");
        }
        {   // filter sweep on noise: the top end goes
            auto out = run (noiseIn, { { 1.0, LiveEngine::filter, 1.0f }, { 9.0, LiveEngine::filter, 0.0f } });
            auto hfRms = [&] (const juce::AudioBuffer<float>& a, int s0, int s1)
            {
                double acc = 0;
                for (int i = s0 + 1; i < s1; ++i) { const double d = a.getSample (0, i) - a.getSample (0, i - 1); acc += d * d; }
                return std::sqrt (acc / (s1 - s0));
            };
            const double before = hfRms (out, at (0.2), at (0.9)), after = hfRms (out, at (8.5), at (9.0));
            expect (after < before * 0.1, "filter sweeps the top end away over 2 bars (" + juce::String (after / before, 3) + "x)");
            expect (maxDiff (out, noiseIn, 0, at (9.0) + (int) (0.4 * sr), at (12.0)) < 1.0e-3f, "and opens back up when you let go");
        }
        {   // riser on the tone: noise rises and the lows thin out
            auto out = run (in, { { 1.0, LiveEngine::riser, 1.0f }, { 9.0, LiveEngine::riser, 0.0f } });
            juce::AudioBuffer<float> diff (1, total);
            for (int i = 0; i < total; ++i) diff.setSample (0, i, out.getSample (0, i) - in.getSample (0, i));
            const double e1 = rmsOfB (diff, 0, at (1.5), at (2.5)), e2 = rmsOfB (diff, 0, at (8.0), at (9.0));
            expect (e2 > e1 * 2.0 && e2 > 0.05, "riser builds over the hold (" + juce::String (e1, 3) + " -> " + juce::String (e2, 3) + ")");
        }
        auto knobsWith = [] (int k, float v)
        {
            std::vector<float> kn;
            for (int i = 0; i < LiveEngine::numKnobs; ++i) kn.push_back (LiveEngine::knobDefault (i));
            kn[(size_t) k] = v;
            return kn;
        };
        auto backAfter = [&] (const juce::AudioBuffer<float>& out, const juce::AudioBuffer<float>& src, double releaseBeat, const juce::String& what)
        {
            expect (maxDiff (out, src, 0, at (releaseBeat) + (int) (0.15 * sr), at (releaseBeat + 1.5)) < 1.0e-3f, what + ": the track comes back when you let go");
        };
        {   // STUTTER knob at 1/4: the repeat is a whole beat
            auto out = run (in, { { 2.0, LiveEngine::stutter, 1.0f }, { 5.0, LiveEngine::stutter, 0.0f } }, 2, knobsWith (LiveEngine::stutterRate, 0.0f));
            const int L = at (1.0), fade = (int) (0.003 * sr);
            float worst = 0.0f;
            for (int i = at (3.1); i < at (4.9); ++i)
            {
                const int ph = (i - at (2.0)) % L;
                if (ph < fade || ph > L - fade) continue;
                worst = juce::jmax (worst, std::abs (out.getSample (0, i) - in.getSample (0, at (2.0) + ph)));
            }
            expect (worst < 2.0e-3f, "the STUTTER knob at 1/4 repeats a whole beat (max error " + juce::String (worst, 5) + ")");
        }
        {   // reverse: backwards from the moment you pressed
            auto out = run (in, { { 2.0, LiveEngine::reverse, 1.0f }, { 3.5, LiveEngine::reverse, 0.0f } });
            float worst = 0.0f;
            for (int i = at (2.2); i < at (3.4); ++i)
                worst = juce::jmax (worst, std::abs (out.getSample (0, i) - in.getSample (0, 2 * at (2.0) - i - 1)));
            expect (worst < 1.0e-3f, "reverse plays the track backwards from where you pressed (max error " + juce::String (worst, 5) + ")");
            backAfter (out, in, 3.5, "reverse");
        }
        {   // backspin: spins back, stops, then silence until you let go
            auto out = run (in, { { 2.0, LiveEngine::backspin, 1.0f }, { 5.0, LiveEngine::backspin, 0.0f } });
            expect (rmsOfB (out, 0, at (2.05), at (2.4)) > 0.03, "backspin: the spin is heard");
            expect (rmsOfB (out, 0, at (4.0), at (4.9)) < 1.0e-3, "backspin: then it's stopped (silent) until you let go");
            backAfter (out, in, 5.0, "backspin");
        }
        {   // bitcrush: changes the sound, keeps the level
            auto out = run (in, { { 2.0, LiveEngine::crush, 1.0f }, { 4.0, LiveEngine::crush, 0.0f } });
            juce::AudioBuffer<float> d (1, total);
            for (int i = 0; i < total; ++i) d.setSample (0, i, out.getSample (0, i) - in.getSample (0, i));
            const double lv = 20.0 * std::log10 (rmsOfB (out, 0, at (2.2), at (3.9)) / rmsOfB (in, 0, at (2.2), at (3.9)));
            expect (rmsOfB (d, 0, at (2.2), at (3.9)) > 0.01 && std::abs (lv) < 3.0, "bitcrush changes the sound at the same level (" + juce::String (lv, 1) + " dB)");
            backAfter (out, in, 4.0, "bitcrush");
        }
        {   // pitch down: a steady tone an octave down after the dive
            juce::AudioBuffer<float> tone (2, total);
            for (int i = 0; i < total; ++i)
            {
                const float v = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / sr);
                tone.setSample (0, i, v);
                tone.setSample (1, i, v);
            }
            auto out = run (tone, { { 2.0, LiveEngine::pitchDown, 1.0f }, { 5.0, LiveEngine::pitchDown, 0.0f } });
            // the strongest frequency over a beat, by correlating with sines
            auto strongest = [&] (const juce::AudioBuffer<float>& b, int s0, int s1)
            {
                double best = 0.0, bestHz = 0.0;
                for (double hz = 150.0; hz < 600.0; hz += 2.0)
                {
                    double re = 0.0, im = 0.0;
                    for (int i = s0; i < s1; ++i)
                    {
                        const double ph = juce::MathConstants<double>::twoPi * hz * i / sr;
                        re += b.getSample (0, i) * std::cos (ph);
                        im += b.getSample (0, i) * std::sin (ph);
                    }
                    if (re * re + im * im > best) { best = re * re + im * im; bestHz = hz; }
                }
                return bestHz;
            };
            const double hz = strongest (out, at (3.0), at (4.0));
            expect (std::abs (hz - 220.0) < 6.0, "pitch down dives an octave (" + juce::String (hz, 0) + " Hz from 440)");
            const double lv = 20.0 * std::log10 (rmsOfB (out, 0, at (3.0), at (4.0)) / rmsOfB (tone, 0, at (3.0), at (4.0)));
            expect (std::abs (lv) < 2.0, "...at the same level (" + juce::String (lv, 1) + " dB)");
            backAfter (out, tone, 5.0, "pitch down");
        }
        {   // gate: on and off in 1/16 notes
            auto out = run (in, { { 2.0, LiveEngine::gate, 1.0f }, { 4.0, LiveEngine::gate, 0.0f } });
            double onAcc = 0.0, offAcc = 0.0;
            for (int i = at (2.5); i < at (3.5); ++i)
            {
                double ph = (i / spbL) / 0.25;
                ph -= std::floor (ph);
                const double v = (double) out.getSample (0, i) * out.getSample (0, i);
                if (ph > 0.1 && ph < 0.5) onAcc += v;
                if (ph > 0.7 && ph < 0.95) offAcc += v;
            }
            expect (offAcc < 0.01 * onAcc, "gate cuts in time, 1/16 notes (off/on " + juce::String (offAcc / (onAcc + 1.0e-12), 4) + ")");
            backAfter (out, in, 4.0, "gate");
        }
        {   // flanger: on noise, the sound changes, the level stays
            auto out = run (noiseIn, { { 2.0, LiveEngine::flanger, 1.0f }, { 6.0, LiveEngine::flanger, 0.0f } });
            const double lv = 20.0 * std::log10 (rmsOfB (out, 0, at (2.5), at (5.9)) / rmsOfB (noiseIn, 0, at (2.5), at (5.9)));
            expect (std::abs (lv) < 4.0 && maxDiff (out, noiseIn, 0, at (2.5), at (5.9)) > 0.05, "flanger (level " + juce::String (lv, 1) + " dB)");
            expect (maxDiff (out, noiseIn, 0, at (6.0) + (int) (0.2 * sr), at (7.5)) < 1.0e-3f, "flanger: the track comes back when you let go");
        }
        {   // freeze: the held moment, steady, at about the same level
            juce::AudioBuffer<float> tone (2, total);
            for (int i = 0; i < total; ++i)
            {
                const double beat = i / spbL;
                const float v = (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * (beat < 2.0 ? 330.0 : 523.0) * i / sr));
                tone.setSample (0, i, v);
                tone.setSample (1, i, v);
            }
            auto out = run (tone, { { 2.0, LiveEngine::freeze, 1.0f }, { 5.0, LiveEngine::freeze, 0.0f } });
            const double a = rmsOfB (out, 0, at (2.5), at (3.5)), b = rmsOfB (out, 0, at (3.8), at (4.8));
            const double lv = 20.0 * std::log10 (a / 0.212);
            const double wob = std::abs (20.0 * std::log10 (b / a));
            expect (std::abs (lv) < 1.5 && wob < 0.5, "freeze holds the moment steadily (" + juce::String (lv, 1) + " dB, wobble " + juce::String (wob, 2) + " dB)");
            {   // a held note runs straight on into the freeze: no dip as it takes over
                juce::AudioBuffer<float> held (2, total);
                for (int i = 0; i < total; ++i)
                {
                    const float v = (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * 330.0 * i / sr));
                    held.setSample (0, i, v);
                    held.setSample (1, i, v);
                }
                auto o = run (held, { { 2.0, LiveEngine::freeze, 1.0f }, { 5.0, LiveEngine::freeze, 0.0f } });
                double worst = 0.0;
                const int w = (int) (0.01 * sr);
                for (int s0 = at (2.0) - w; s0 < at (2.0) + (int) (0.2 * sr); s0 += w / 2)
                    worst = juce::jmax (worst, std::abs (20.0 * std::log10 (rmsOfB (o, 0, s0, s0 + w) / 0.2121)));
                expect (worst < 1.0, "freeze takes over a held note with no dip (worst " + juce::String (worst, 2) + " dB)");
            }
            // it's the old note (330 Hz) that's held, not the new one (523 Hz)
            double r330 = 0, i330 = 0, r523 = 0, i523 = 0;
            for (int i = at (3.0); i < at (4.0); ++i)
            {
                const double t = i / sr, v = out.getSample (0, i);
                r330 += v * std::cos (juce::MathConstants<double>::twoPi * 330.0 * t); i330 += v * std::sin (juce::MathConstants<double>::twoPi * 330.0 * t);
                r523 += v * std::cos (juce::MathConstants<double>::twoPi * 523.0 * t); i523 += v * std::sin (juce::MathConstants<double>::twoPi * 523.0 * t);
            }
            expect (r330 * r330 + i330 * i330 > 100.0 * (r523 * r523 + i523 * i523), "freeze holds what was playing when you pressed");
            backAfter (out, tone, 5.0, "freeze");
        }
        {   // radio: no lows, same loudness
            auto out = run (noiseIn, { { 2.0, LiveEngine::radio, 1.0f }, { 5.0, LiveEngine::radio, 0.0f } });
            auto lowRms = [&] (const juce::AudioBuffer<float>& b, int s0, int s1)
            {
                juce::AudioBuffer<float> c (1, s1 - s0);
                c.copyFrom (0, 0, b, 0, s0, s1 - s0);
                juce::IIRFilter f1, f2;
                f1.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 120.0));
                f2.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 120.0));
                f1.processSamples (c.getWritePointer (0), s1 - s0);
                f2.processSamples (c.getWritePointer (0), s1 - s0);
                return rmsOfB (c, 0, (s1 - s0) / 4, s1 - s0);
            };
            const double cut = 20.0 * std::log10 (lowRms (out, at (3.0), at (4.5)) / lowRms (noiseIn, at (3.0), at (4.5)));
            const double lv = 20.0 * std::log10 (rmsOfB (out, 0, at (3.0), at (4.5)) / rmsOfB (noiseIn, 0, at (3.0), at (4.5)));
            expect (cut < -20.0 && std::abs (lv) < 3.0, "radio takes the lows away (" + juce::String (cut, 1) + " dB) at about the same level (" + juce::String (lv, 1) + " dB)");
            backAfter (out, noiseIn, 5.0, "radio");
        }
        {   // mono buffers work too
            auto out = run (in, { { 2.0, LiveEngine::stutter, 1.0f }, { 3.0, LiveEngine::stutter, 0.0f } }, 1);
            bool finite = true;
            for (int i = 0; i < total; ++i) finite &= std::isfinite (out.getSample (0, i));
            expect (finite, "mono");
        }
        {   // fuzz: random presses of every pad at two tempos - always finite, never wild
            for (double fb : { 70.0, 175.0 })
            {
                juce::Random fr (fb == 70.0 ? 1 : 2);
                LiveEngine le;
                le.prepare (sr, 1024);
                const int N = (int) (sr * 30.0);
                juce::AudioBuffer<float> io (2, 1024);
                float held[LiveEngine::numPads] {};
                double ppqF = 0.0;
                float peak = 0.0f;
                bool finite = true;
                for (int done = 0; done < N; )
                {
                    const int len = 1 + fr.nextInt (1024);
                    for (int i = 0; i < len; ++i)
                    {
                        const float v = 0.3f * (float) std::sin (0.031 * (done + i)) + 0.05f * (fr.nextFloat() - 0.5f);
                        io.setSample (0, i, v);
                        io.setSample (1, i, -v);
                    }
                    if (fr.nextFloat() < 0.15f) { const int p = fr.nextInt (LiveEngine::numPads); held[p] = held[p] > 0 ? 0.0f : 0.2f + 0.8f * fr.nextFloat(); }
                    le.process (io, 0, len, held, fb, ppqF);
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < len; ++i) { const float v = io.getSample (ch, i); finite &= std::isfinite (v); peak = juce::jmax (peak, std::abs (v)); }
                    ppqF += len * fb / (60.0 * sr);
                    done += len;
                }
                expect (finite && peak < 3.0f, "30 s of random pad hammering at " + juce::String (fb, 0) + " bpm stays sane (peak " + juce::String (peak, 2) + ")");
            }
            // every pad at once for 4 bars, then all released: back to exact pass-through
            std::vector<Ev> evs;
            for (int p = 0; p < LiveEngine::numPads; ++p) { evs.push_back ({ 2.0 + 0.1 * p, p, 1.0f }); evs.push_back ({ 6.0, p, 0.0f }); }
            juce::AudioBuffer<float> longIn (2, (int) (spbL * 40));
            for (int i = 0; i < longIn.getNumSamples(); ++i) { longIn.setSample (0, i, in.getSample (0, i % total)); longIn.setSample (1, i, in.getSample (1, i % total)); }
            auto out = run (longIn, evs);
            bool finite = true;
            for (int i = 0; i < out.getNumSamples(); ++i) finite &= std::isfinite (out.getSample (0, i)) && std::abs (out.getSample (0, i)) < 3.0f;
            expect (finite, "all sixteen pads held at once");
            expect (maxDiff (out, longIn, 0, (int) (spbL * 30), out.getNumSamples()) == 0.0f, "after letting go of everything, exact pass-through again");
        }
        if (liveFails > 0) std::cout << "FAIL: live pads (" << liveFails << ")\n";
        return liveFails;
}

int main (int argc, char** argv)
{
    const juce::File outDir = argc > 1 && juce::String (argv[1]) != "-" ? juce::File (argv[1]) : juce::File();
    const double sr = argc > 2 ? juce::String (argv[2]).getDoubleValue() : 48000.0, bpm = 130.0;
    std::cout << "sample rate " << sr << "\n";
    int failures = 0;
    if (std::getenv ("KM_SONGSAVANT_ONLY") != nullptr)   // (just these: quick)
        return songSavantTests() == 0 ? 0 : 1;

    failures += vocalIsolationTest (sr, outDir);
    if (std::getenv ("KM_LIVE_ONLY") != nullptr)   // (just the live pads: quick)
        return livePadTests (sr) == 0 ? 0 : 1;
    if (std::getenv ("KM_PROFX_ONLY") != nullptr)   // (the vocal finder and the pro fx moves on a song with a vocal: quick)
    {
        juce::AudioBuffer<float> vocal, band;
        auto song = std::make_shared<ClipData>();
        song->audio = makeVocalSong (sr, bpm, 8, vocal, band);
        song->sampleRate = sr;
        DropModel vm;
        vm.music = song;
        vm.bpm = bpm;
        vm.zoneStart = 16.0;
        vm.zoneEnd = 28.0;
        vm.keyMode = 9 + 12;   // A minor
        for (int t = (int) MoveType::VocalThrow; t < numMoveTypes; ++t)
            for (int mode = 0; mode < modeNames ((MoveType) t).size(); ++mode)
            {
                DropModel m = vm;
                Move mv = defaultMove ((MoveType) t);
                mv.mode = mode;
                m.moves = { mv };
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                auto r = renderDrop (m, nullptr, 1);
                const auto y = full (*r);
                const int z0 = (int) r->zoneStart, z1 = (int) r->zoneEnd;
                const float tp = juce::Decibels::gainToDecibels (y.getMagnitude (z0, y.getNumSamples() - z0));
                std::cout << "  " << mv.stackLabel().paddedRight (' ', 36) << juce::String (juce::Time::getMillisecondCounterHiRes() - t0, 0).paddedLeft (' ', 6) << " ms"
                          << "  build " << juce::String (rmsDb (y, z0, z1 - z0), 1) << " dB (was " << juce::String (rmsDb (song->audio, z0, z1 - z0), 1) << ")"
                          << "  peak " << juce::String (tp, 1) << " dB  length " << juce::String ((double) r->length / sr, 2) << " s\n";
                writeWav (outDir, "profx - " + mv.stackLabel(), y, sr);
                if (std::getenv ("KM_PROFX_FX") != nullptr)
                {
                    // the added layer's level per beat, from 4 beats before the drop
                    const double spbS = sr * 60.0 / bpm;
                    std::cout << "     fx per beat (from -4):";
                    for (int b = -4; b < 12; ++b)
                    {
                        double acc = 0.0; int cnt = 0;
                        for (juce::int64 p = z1 + (juce::int64) (b * spbS); p < z1 + (juce::int64) ((b + 1) * spbS) && p < r->length; ++p, ++cnt)
                            acc += std::pow (r->sampleAt (RenderResult::Layer::fx, 0, p), 2.0);
                        std::cout << " " << juce::String (10.0 * std::log10 (acc / juce::jmax (1, cnt) + 1.0e-12), 0);
                    }
                    std::cout << "\n     vocal per beat (from -4):";
                    for (int b = -4; b < 0; ++b)
                    {
                        double acc = 0.0; int cnt = 0;
                        for (int p = z1 + (int) (b * spbS); p < z1 + (int) ((b + 1) * spbS); ++p, ++cnt) acc += std::pow (vocal.getSample (0, p), 2.0f);
                        std::cout << " " << juce::String (10.0 * std::log10 (acc / juce::jmax (1, cnt) + 1.0e-12), 0);
                    }
                    std::cout << "\n";
                }
            }
        // the new live pads on the same song: held for 2 beats from beat 8
        for (int pad = LiveEngine::reverse; pad < LiveEngine::numPads; ++pad)
        {
            LiveEngine le;
            le.prepare (sr, 512);
            auto io = song->audio;
            const double spbS = sr * 60.0 / bpm;
            float held[LiveEngine::numPads] {};
            for (int b0 = 0; b0 < io.getNumSamples(); b0 += 256)
            {
                const int len = juce::jmin (256, io.getNumSamples() - b0);
                held[pad] = (b0 >= (int) (8 * spbS) && b0 < (int) (10 * spbS)) ? 1.0f : 0.0f;
                le.process (io, b0, len, held, bpm, b0 / spbS);
            }
            writeWav (outDir, juce::String ("pad - ") + LiveEngine::padName (pad), io, sr);
        }
        return failures == 0 ? 0 : 1;
    }

    auto clip = std::make_shared<ClipData>();
    clip->audio = makeBeat (sr, bpm, 8);
    clip->sampleRate = sr;
    clip->name = "test beat";

    DropModel model;
    model.music = clip;
    model.bpm = bpm;
    model.zoneStart = 16.0;
    model.zoneEnd = 28.0;   // drop at bar 8 so there is audio after it (pre-verse)

    // KM_SECTIONS=<file> KM_BPM=<bpm>: print the section map of a real song
    if (auto* f = std::getenv ("KM_SECTIONS"))
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (juce::File (f)));
        if (rd == nullptr) { std::cout << "can't read " << f << "\n"; return 1; }
        juce::AudioBuffer<float> a (2, (int) rd->lengthInSamples);
        rd->read (&a, 0, a.getNumSamples(), 0, true, true);
        const double tempo = std::getenv ("KM_BPM") != nullptr ? std::atof (std::getenv ("KM_BPM")) : 120.0;
        const double spbS = rd->sampleRate * 60.0 / tempo;
        auto an = analyseDrums (a, rd->sampleRate, spbS, 4.0, 0.55f, 0.55f, 0.55f);
        for (auto& sct : detectSections (a, rd->sampleRate, spbS, 4.0, &an))
            std::cout << "bar " << juce::String (sct.start / 4.0 + 1.0, 2) << " - " << juce::String (sct.end / 4.0 + 1.0, 2) << "  "
                      << sectionLabelNames()[(int) sct.label] << "  " << juce::String (sct.energyDb, 1) << " dB, " << juce::String (sct.density, 1) << " hits/bar\n";
        return 0;
    }

    // KM_HASH=1: print a fingerprint of many renders (to prove a refactor changes nothing)
    if (std::getenv ("KM_HASH") != nullptr)
    {
        auto an = std::make_shared<DrumAnalysis> (analyseDrums (clip->audio, sr, model.samplesPerBeat (sr), 4.0, 0.55f, 0.55f, 0.55f));
        auto fp = [] (const RenderResult& r)
        {
            juce::uint64 h = 1469598103934665603ull;
            auto mixIn = [&h] (const void* p, size_t n) { auto* c = (const unsigned char*) p; for (size_t i = 0; i < n; ++i) { h ^= c[i]; h *= 1099511628211ull; } };
            mixIn (&r.length, sizeof (r.length));
            for (auto L : { RenderResult::Layer::mix, RenderResult::Layer::fx, RenderResult::Layer::music })
                for (int ch = 0; ch < 2; ++ch)
                    for (juce::int64 p = 0; p < r.length; ++p) { const float v = r.sampleAt (L, ch, p); mixIn (&v, sizeof (v)); }
            if (r.base != nullptr)
                for (juce::int64 p = 0; p < r.length; ++p) { const float v = r.base->mixAt (0, p); mixIn (&v, sizeof (v)); }
            return h;
        };
        int k = 0;
        for (auto& pr : factoryPresets())
        {
            DropModel m = model; m.moves = pr.moves;
            std::cout << "H preset " << pr.name << " " << juce::String::toHexString ((juce::int64) fp (*renderDrop (m, an, 1))) << "\n";
        }
        for (int t = 0; t < numMoveTypes; ++t)
            for (int mode = 0; mode < modeNames ((MoveType) t).size(); ++mode)
                for (int variant = 0; variant < 3; ++variant)
                {
                    DropModel m = model;
                    Move mv = defaultMove ((MoveType) t);
                    mv.mode = mode;
                    if (variant == 1) { mv.tensionLink = true; m.moves = factoryPresets()[1].moves; }
                    if (variant == 2) { mv.customRegion = true; mv.regionStart = playsAfterDrop (mv.type) ? 1.0 : -6.0; mv.regionEnd = playsAfterDrop (mv.type) ? 5.0 : -2.0; m.zoneEnd = 32.0; }
                    m.moves.push_back (mv);
                    std::cout << "H " << (k++) << " " << juce::String::toHexString ((juce::int64) fp (*renderDrop (m, an, 1))) << "\n";
                }
        DropModel m = model; m.zoneStart = 0.0; m.zoneEnd = clip->audio.getNumSamples() / m.samplesPerBeat (sr); m.moves = factoryPresets()[2].moves;
        std::cout << "H whole " << juce::String::toHexString ((juce::int64) fp (*renderDrop (m, an, 1))) << "\n";
        return 0;
    }

    // ---- detection
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    auto analysis = std::make_shared<DrumAnalysis> (analyseDrums (clip->audio, sr, model.samplesPerBeat (sr), 4.0, 0.55f, 0.55f, 0.55f));
    std::cout << "analysis: " << juce::String (juce::Time::getMillisecondCounterHiRes() - t0, 1) << " ms\n"
              << "  snare found=" << analysis->snare.found << " hits=" << analysis->snare.onsets.size() << " conf=" << analysis->snare.confidence << "\n"
              << "  808   found=" << analysis->bass.found << " hits=" << analysis->bass.onsets.size() << " conf=" << analysis->bass.confidence
              << " pitch=" << analysis->bass.pitchHz << "Hz\n"
              << "  hats  found=" << analysis->hats.found << " hits=" << analysis->hats.onsets.size() << " conf=" << analysis->hats.confidence << "\n";
    if (! analysis->snare.found || ! analysis->bass.found || ! analysis->hats.found)
    {
        std::cout << "FAIL: drum detection missed something on the synthetic beat\n";
        ++failures;
    }
    // snare hits should sit on beats 2 and 4
    {
        const double spb = model.samplesPerBeat (sr);
        int good = 0;
        for (auto s : analysis->snare.onsets)
        {
            const double beat = s / spb;
            const int nearest = (int) std::round (beat);
            if (std::abs (beat - nearest) < 0.1 && nearest % 2 == 1) ++good;
        }
        std::cout << "  snare onsets on backbeats: " << good << "/" << analysis->snare.onsets.size() << "\n";
        if (good < (int) analysis->snare.onsets.size() * 3 / 4) { std::cout << "FAIL: snare onsets not on backbeats\n"; ++failures; }
    }

    // ---- every move, every mode
    for (int t = 0; t < numMoveTypes; ++t)
    {
        const auto modes = modeNames ((MoveType) t);
        for (int mode = 0; mode < modes.size(); ++mode)
        {
            DropModel m = model;
            Move mv = defaultMove ((MoveType) t);
            mv.mode = mode;
            m.moves = { mv };
            const auto s = juce::Time::getMillisecondCounterHiRes();
            auto r = renderDrop (m, analysis, 1);
            const auto ms = juce::Time::getMillisecondCounterHiRes() - s;
            const juce::String name = mv.stackLabel() + " [" + modes[mode] + "]";
            if (! checkBuffer (full (*r), name)) ++failures;
            const bool after = playsAfterDrop (mv.type) || ringsPastSeam (mv.type);
            const double barSamples = 4.0 * m.samplesPerBeat (sr);
            const double bars = (int) r->length / barSamples;
            const bool lengthOk = after ? ((int) r->length >= clip->audio.getNumSamples() && std::abs (bars - std::round (bars)) < 1.0e-3)
                                        : (int) r->length == clip->audio.getNumSamples();
            if (! lengthOk) { std::cout << "FAIL length " << name << " (" << bars << " bars)\n"; ++failures; }
            // the zone (or, for Impact / Sub Boom, the audio after the drop) must actually change
            double diff = 0;
            const int d0 = after ? (int) r->zoneEnd + 64 : (int) r->zoneStart;
            const int d1 = after ? (int) r->length : (int) r->zoneEnd;
            for (int i = d0; i < d1; ++i)
                diff += std::abs (r->mixAt (0, i) - (i < clip->audio.getNumSamples() ? clip->audio.getSample (0, i) : 0.0f));
            // and audio outside the zone must be untouched (apart from the drop micro-fade)
            double outside = 0;
            for (int i = 0; i < (int) r->zoneStart; ++i)
                outside += std::abs (r->mixAt (0, i) - clip->audio.getSample (0, i));
            const double jump = maxBeatJump (*r, clip->audio);
            std::cout << "  " << name.paddedRight (' ', 44) << juce::String (ms, 1).paddedLeft (' ', 7) << " ms   zone diff "
                      << juce::String (diff / juce::jmax (1, d1 - d0), 4) << "   max beat jump " << juce::String (jump, 1) << " dB\n";
            if (jump > 6.0) { std::cout << "FAIL: " << name << " is " << juce::String (jump, 1) << " dB louder than the track\n"; ++failures; }
            const float tp = juce::Decibels::gainToDecibels (measureTruePeak (full (*r), (int) r->zoneStart, (int) (r->zoneEnd - r->zoneStart), sr));
            // the ceiling is -1 dBTP, or the original's own peak where it was already hotter
            const float origTp = juce::Decibels::gainToDecibels (measureTruePeak (clip->audio, (int) r->zoneStart, (int) (r->zoneEnd - r->zoneStart), sr));
            if (tp > juce::jmax (r->ceilingDb, origTp) + 0.3f) { std::cout << "FAIL: " << name << " true peak " << tp << " dBTP over ceiling " << r->ceilingDb << "\n"; ++failures; }
            if (diff < 1.0e-3) { std::cout << "FAIL: " << name << " did nothing\n"; ++failures; }
            if (outside > 1.0e-6) { std::cout << "FAIL: " << name << " touched audio before the zone\n"; ++failures; }
            writeWav (outDir, "move - " + name, full (*r), sr);
        }
    }

    // ---- audit sweep: clicks, DC and mono compatibility for every move and variation
    {
        std::cout << "audit sweep (clicks / DC / mono):\n";
        int sweepFails = 0;
        for (int t = 0; t < numMoveTypes; ++t)
        {
            const auto modes = modeNames ((MoveType) t);
            for (int mode = 0; mode < modes.size(); ++mode)
            {
                DropModel m = model;
                Move mv = defaultMove ((MoveType) t);
                mv.mode = mode;
                m.moves = { mv };
                auto r = renderDrop (m, analysis, 1);
                const auto y = full (*r);
                const int z0 = (int) r->zoneStart, z1 = (int) r->zoneEnd, len = y.getNumSamples();
                const auto clicks = findClicks (y, clip->audio, z0 - 2000, len);
                // DC: the output's offset over the build (and tail) beyond what the original already had
                double my = 0.0, mx = 0.0;
                for (int i = z0; i < len; ++i)
                {
                    my += 0.5 * ((double) y.getSample (0, i) + y.getSample (1, i));
                    if (i < clip->audio.getNumSamples()) mx += 0.5 * ((double) clip->audio.getSample (0, i) + clip->audio.getSample (1, i));
                }
                my /= juce::jmax (1, len - z0);
                mx /= juce::jmax (1, len - z0);
                const double dc = std::abs (my) > std::abs (mx) ? std::abs (my) - std::abs (mx) : 0.0;
                // mono compatibility of the added fx layer: mono-sum level vs stereo level
                double st = 0.0, mo = 0.0;
                for (juce::int64 p = z0; p < r->length; ++p)
                {
                    const double l = r->sampleAt (RenderResult::Layer::fx, 0, p), rr = r->sampleAt (RenderResult::Layer::fx, 1, p);
                    st += 0.5 * (l * l + rr * rr);
                    mo += 0.25 * (l + rr) * (l + rr);
                }
                const double monoDb = st > 1.0e-9 ? 10.0 * std::log10 ((mo + 1.0e-12) / st) : 0.0;
                // and of the whole build (vs the original's own mono fold-down)
                auto foldDb = [&] (const juce::AudioBuffer<float>& b, int a0, int a1)
                {
                    double s2 = 0.0, m2 = 0.0;
                    for (int i = a0; i < a1; ++i)
                    {
                        const double l = b.getSample (0, i), rr = b.getSample (1, i);
                        s2 += 0.5 * (l * l + rr * rr); m2 += 0.25 * (l + rr) * (l + rr);
                    }
                    return s2 > 1.0e-9 ? 10.0 * std::log10 ((m2 + 1.0e-12) / s2) : 0.0;
                };
                const double buildFold = foldDb (y, z0, z1) - foldDb (clip->audio, z0, z1);
                const juce::String name = mv.stackLabel() + " [" + modes[mode] + "]";
                // (clicks on the drum beat are only reported: echoes and repeats copy its own sharp
                // attacks, so the real click check is the smooth-pad one below)
                const bool bad = std::abs (dc) > 1.0e-3 || monoDb < -6.0 || buildFold < -3.0;
                if (bad || juce::String (std::getenv ("KOOLAID_SWEEP_VERBOSE") != nullptr ? "1" : "").isNotEmpty())
                    std::cout << "  " << name.paddedRight (' ', 46) << " clicks " << clicks.count
                              << (clicks.count > 0 ? " (worst " + juce::String (clicks.worst, 0) + "x at " + juce::String ((double) (clicks.where - z1) / sr, 3) + " s from drop)" : juce::String())
                              << "  DC " << juce::String (dc, 5) << "  fx mono " << juce::String (monoDb, 1) << " dB  build fold " << juce::String (buildFold, 1) << " dB"
                              << (bad ? "   <-- CHECK" : "") << "\n";
                if (bad) ++sweepFails;
            }
        }
        std::cout << "audit sweep: " << sweepFails << " move variations flagged\n";

        // clicks, measured properly: on a smooth pad (no transients of its own), any hard edge in
        // the output comes from the processing. Moves that generate percussive / noisy sound by
        // design (drums, hats, noise risers, crashes, impacts, bitcrush) are left out.
        auto pad = std::make_shared<ClipData>();
        pad->sampleRate = sr;
        pad->audio.setSize (2, clip->audio.getNumSamples());
        for (int i = 0; i < pad->audio.getNumSamples(); ++i)
        {
            const double t = i / sr, two = juce::MathConstants<double>::twoPi;
            const double env = 0.75 + 0.25 * std::sin (two * 0.3 * t);
            double l = 0.0, r = 0.0;
            const double fr[5] = { 110.0, 165.0, 220.0, 330.0, 440.0 };
            for (int k = 0; k < 5; ++k)
            {
                l += 0.09 * std::sin (two * fr[k] * t + k);
                r += 0.09 * std::sin (two * fr[k] * t + k + 0.7);
            }
            pad->audio.setSample (0, i, (float) (l * env));
            pad->audio.setSample (1, i, (float) (r * env));
        }
        int clickFails = 0;
        for (int t = 0; t < numMoveTypes; ++t)
        {
            const auto type = (MoveType) t;
            if (type == MoveType::DrumMoves || type == MoveType::Hats || type == MoveType::Riser || type == MoveType::RevCrash
                || type == MoveType::Impact || type == MoveType::Bitcrush || type == MoveType::DrumFill
                || (type == MoveType::Downlifter && true))
                continue;   // (noise and drums are full of sharp edges by design; the Downlifter's sub is checked below)
            const auto modes = modeNames (type);
            for (int mode = 0; mode < modes.size(); ++mode)
            {
                if (type == MoveType::Scratch && mode == 1) continue;   // a rewind spins at 12x: genuinely bright, not a click
                if (type == MoveType::PreVerb && mode == 2) continue;   // a reversed snare reverb is noise by design
                DropModel m = model;
                m.music = pad;
                Move mv = defaultMove (type);
                mv.mode = mode;
                m.moves = { mv };
                auto r = renderDrop (m, nullptr, 1);
                // the vinyl brake's needle crackle clicks on purpose: check the record itself (music layer)
                const auto y = type == MoveType::Scratch && mode == 2 ? r->copyOf (RenderResult::Layer::music, 0, r->length) : full (*r);
                int count = 0;
                double worst = 0.0;
                juce::int64 where = -1;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float* a = y.getReadPointer (ch);
                    const int clipEnd = pad->audio.getNumSamples();
                    for (int i = juce::jmax (3, (int) r->zoneStart - 2000); i < y.getNumSamples(); ++i)
                    {
                        if (std::abs (i - clipEnd) < 8) continue;   // the test pad itself just stops there
                        const double d = std::abs (a[i] - 3.0 * a[i - 1] + 3.0 * a[i - 2] - a[i - 3]);
                        if (d > 0.02) { ++count; if (d > worst) { worst = d; where = i; } i += 32; }
                    }
                }
                const juce::String name = mv.stackLabel() + " [" + modes[mode] + "]";
                if (count > 0)
                {
                    std::cout << "  click: " << name.paddedRight (' ', 46) << count << " hard edges, worst step " << juce::String (worst, 4)
                              << " at " << juce::String ((double) (where - r->zoneEnd) / sr, 4) << " s from the drop\n";
                    ++clickFails;
                    writeWav (outDir, "click - " + name, y, sr);
                }
            }
        }
        std::cout << "click check on a smooth pad: " << clickFails << " move variations with hard edges\n";
        if (clickFails > 0) { std::cout << "FAIL: clicks\n"; failures += clickFails; }
        if (sweepFails > 0) { std::cout << "FAIL: DC / mono compatibility\n"; failures += sweepFails; }
    }

    // ---- presets
    for (auto& p : factoryPresets())
    {
        DropModel m = model;
        m.moves = p.moves;
        const auto s = juce::Time::getMillisecondCounterHiRes();
        auto r = renderDrop (m, analysis, 1);
        std::cout << "preset " << p.name.paddedRight (' ', 20) << juce::String (juce::Time::getMillisecondCounterHiRes() - s, 1) << " ms\n";
        if (! checkBuffer (full (*r), p.name)) ++failures;
        if (maxBeatJump (*r, clip->audio) > 6.0)
        {
            std::cout << "FAIL: preset " << p.name << " jumps " << juce::String (maxBeatJump (*r, clip->audio), 1) << " dB\n";
            ++failures;
        }
        if (! presetGenres().contains (p.genre)) { std::cout << "FAIL: preset " << p.name << " has unknown genre " << p.genre << "\n"; ++failures; }
        writeWav (outDir, "preset - " + p.name, full (*r), sr);
    }
    {
        int perGenre[16] = {};
        juce::StringArray names;
        for (auto& p : factoryPresets())
        {
            ++perGenre[juce::jmax (0, presetGenres().indexOf (p.genre))];
            if (names.contains (p.name)) { std::cout << "FAIL: duplicate preset name " << p.name << "\n"; ++failures; }
            names.add (p.name);
        }
        juce::String counts;
        for (int g = 0; g < presetGenres().size(); ++g)
        {
            counts << presetGenres()[g] << " " << perGenre[g] << "  ";
            if (perGenre[g] < 5) { std::cout << "FAIL: genre " << presetGenres()[g] << " has only " << perGenre[g] << " presets\n"; ++failures; }
        }
        std::cout << "presets by genre: " << counts << "\n";
    }

    // ---- ROLL styles: every style makes valid, distinct-feeling stacks
    {
        juce::Random srng (21);
        for (int style = 1; style < rollStyleNames().size(); ++style)
        {
            std::map<int, int> typeCount;
            int rolls = 0;
            for (int k = 0; k < 10; ++k)
            {
                DropModel m = model;
                m.moves = rollMoves (srng, true, style);
                ++rolls;
                std::set<int> seen;
                for (auto& mv : m.moves)
                {
                    if (! seen.insert ((int) mv.type).second)
                    { std::cout << "FAIL: " << rollStyleNames()[style] << " roll has two " << typeName (mv.type) << " moves\n"; ++failures; }
                    ++typeCount[(int) mv.type];
                }
                if (m.moves.size() < 2) { std::cout << "FAIL: " << rollStyleNames()[style] << " roll is nearly empty\n"; ++failures; }
                auto r = renderDrop (m, analysis, 1);
                if (! checkBuffer (full (*r), rollStyleNames()[style] + " roll")) ++failures;
                const double jump = maxBeatJump (*r, clip->audio);
                if (jump > 6.0) { std::cout << "FAIL: " << rollStyleNames()[style] << " roll jumps " << juce::String (jump, 1) << " dB\n"; ++failures; }
            }
            for (int k = 0; k < 300; ++k)   // more rolls (not rendered) for the stats
            {
                for (auto& mv : rollMoves (srng, true, style)) ++typeCount[(int) mv.type];
                ++rolls;
            }
            juce::String top;
            std::vector<std::pair<int, int>> sorted (typeCount.begin(), typeCount.end());
            std::sort (sorted.begin(), sorted.end(), [] (auto& x, auto& y) { return x.second > y.second; });
            for (size_t i = 0; i < juce::jmin<size_t> (5, sorted.size()); ++i)
                top << typeName ((MoveType) sorted[i].first) << " " << juce::roundToInt (100.0 * sorted[i].second / rolls) << "%  ";
            std::cout << "roll style " << rollStyleNames()[style].paddedRight (' ', 8) << top << "\n";
            // each style's signature move shows up often
            const std::pair<int, MoveType> signature[] = { { 1, MoveType::Bass808 }, { 2, MoveType::Hats }, { 3, MoveType::Filter }, { 4, MoveType::Riser },
                                                           { 5, MoveType::Pump }, { 6, MoveType::Boom }, { 7, MoveType::Atmos }, { 8, MoveType::Atmos } };
            for (auto& [st, t] : signature)
                if (st == style && typeCount[(int) t] < rolls * 3 / 10)
                {
                    std::cout << "FAIL: " << rollStyleNames()[style] << " rolls rarely use " << typeName (t) << "\n";
                    ++failures;
                }
        }
    }

    // ---- stems (music + fx) add up exactly to the mix, limiter included
    {
        int bad = 0;
        juce::Random srng (11);
        for (int k = 0; k < 12; ++k)
        {
            DropModel m = model;
            m.moves = rollMoves (srng, true);
            m.moves.push_back (defaultMove (MoveType::Impact));
            auto r = renderDrop (m, analysis, 1);
            float worst = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (juce::int64 p = 0; p < r->length; p += 7)
                    worst = juce::jmax (worst, std::abs (r->sampleAt (RenderResult::Layer::music, ch, p)
                                                         + r->sampleAt (RenderResult::Layer::fx, ch, p) - r->mixAt (ch, p)));
            if (worst > 1.0e-5f) { ++bad; std::cout << "  stems off by " << worst << " in render " << k << "\n"; }
        }
        std::cout << "stems null against the mix: " << (12 - bad) << "/12 renders\n";
        if (bad > 0) { std::cout << "FAIL: stems don't add up to the mix\n"; ++failures; }
    }

    // ---- rolls
    juce::Random rng (7);
    for (int i = 0; i < 30; ++i)
    {
        DropModel m = model;
        m.moves = rollMoves (rng, true);
        juce::String desc;
        for (auto& mv : m.moves) desc << mv.stackLabel() << " | ";
        auto r = renderDrop (m, analysis, 1);
        if (! checkBuffer (full (*r), "roll " + desc)) ++failures;
        if (maxBeatJump (*r, clip->audio) > 6.0)
        {
            std::cout << "FAIL: roll " << desc << " jumps " << juce::String (maxBeatJump (*r, clip->audio), 1) << " dB\n";
            ++failures;
        }
        if (i < 5)
        {
            std::cout << "roll " << i << ": " << desc << "\n";
            writeWav (outDir, "roll " + juce::String (i), full (*r), sr);
        }
    }

    // ---- timeline: a timed move only touches its own slice of the build
    {
        const double spb = model.samplesPerBeat (sr);
        DropModel m = model;                 // zone = beats 16..28 (drop at 28)
        Move t = defaultMove (MoveType::TapeStop);
        t.customRegion = true;
        t.regionStart = -8.0;                // beats 20..24
        t.regionEnd = -4.0;
        m.moves = { t };
        auto r = renderDrop (m, analysis, 1);
        auto diffIn = [&] (double b0, double b1)
        {
            double d = 0.0;
            for (int i = (int) (b0 * spb); i < (int) (b1 * spb); ++i)
                d += std::abs (r->mixAt (0, i) - clip->audio.getSample (0, i));
            return d / juce::jmax (1.0, (b1 - b0) * spb);
        };
        const double before = diffIn (16.0, 19.95), inside = diffIn (20.5, 23.5), after = diffIn (24.05, 27.5);
        std::cout << "timeline: tape stop timed to beats 20-24 -> change before " << before << ", inside " << inside << ", after " << after << "\n";
        if (before > 1.0e-6 || after > 1.0e-6 || inside < 1.0e-3) { std::cout << "FAIL: timed move leaked outside its slice\n"; ++failures; }

        // natural regions: a Tape Stop's default spot is the last 1/2 bar
        const auto nat = moveRegion (defaultMove (MoveType::TapeStop), 12.0, 4.0, bpm);
        if (std::abs (nat.first + 2.0) > 1.0e-9 || std::abs (nat.second) > 1.0e-9) { std::cout << "FAIL: natural region\n"; ++failures; }

        // a timed Impact lands where it was put (2 beats after the drop)
        Move im = defaultMove (MoveType::Impact);
        im.customRegion = true;
        im.regionStart = 2.0;
        im.regionEnd = 6.0;
        m.moves = { im };
        r = renderDrop (m, analysis, 1);
        const double early = diffIn (28.1, 29.9), late = diffIn (30.05, 31.5);
        std::cout << "timeline: impact timed to +2 beats -> change before it " << early << ", after it " << late << "\n";
        if (early > 1.0e-6 || late < 1.0e-3) { std::cout << "FAIL: timed impact\n"; ++failures; }

        // round trip of the timing through presets / project state
        auto back = Move::fromTree (t.toTree());
        if (! (back == t)) { std::cout << "FAIL: timeline region round trip\n"; ++failures; }
    }

    // ---- Sidechain Pump "Follow Kick" ducks on the detected kicks (beats 1 and 3 here), not on every beat
    {
        const double spb = model.samplesPerBeat (sr);
        auto duckAt = [&] (const RenderResult& r, double beat)
        {
            const int a = (int) ((beat + 0.03) * spb), len = (int) (0.12 * spb);
            double o = 0, in = 0;
            for (int i = a; i < a + len; ++i) { o += std::abs (r.mixAt (0, i)); in += std::abs (clip->audio.getSample (0, i)); }
            return o / juce::jmax (1.0e-9, in);
        };
        auto pumpOn = [&] (int mode)
        {
            DropModel m = model;
            Move p = defaultMove (MoveType::Pump);
            p.mode = mode; p.knob = 0.8f;
            m.moves = { p };
            return renderDrop (m, analysis, 1);
        };
        auto kick = pumpOn (3), grid = pumpOn (0);
        const double kOnKick = duckAt (*kick, 20.0), kOffKick = duckAt (*kick, 21.0);
        const double gOnKick = duckAt (*grid, 20.0), gOffKick = duckAt (*grid, 21.0);
        std::cout << "pump follow-kick: level after kick " << juce::String (kOnKick, 2) << ", after snare " << juce::String (kOffKick, 2)
                  << "  (grid pump: " << juce::String (gOnKick, 2) << " / " << juce::String (gOffKick, 2) << ")\n";
        if (! (kOnKick < 0.6 && kOffKick > 0.85 && gOffKick < 0.6)) { std::cout << "FAIL: follow-kick pump\n"; ++failures; }
    }

    // ---- Tension macro: a linked move fades in along the tension curve; Tension 0 = without it
    {
        const double spb = model.samplesPerBeat (sr);
        auto change = [&] (const RenderResult& r, double b0, double b1, float tension)
        {
            double d = 0;
            for (auto p = (juce::int64) (b0 * spb); p < (juce::int64) (b1 * spb); ++p)
                d += std::abs (r.tensionAt (RenderResult::Layer::mix, 0, p, tension) - clip->audio.getSample (0, (int) p));
            return d / ((b1 - b0) * spb);
        };
        DropModel m = model;   // zone: beats 16..28
        Move ch = defaultMove (MoveType::Chops);
        ch.knob = 1.0f;
        m.moves = { ch };
        auto plain = renderDrop (m, analysis, 1);
        m.moves[0].tensionLink = true;
        m.tension.curve = curveLinear;
        auto linked = renderDrop (m, analysis, 1);
        const double pStart = change (*plain, 16.0, 17.0, 1.0f), pEnd = change (*plain, 27.0, 28.0, 1.0f);
        const double lStart = change (*linked, 16.0, 17.0, 1.0f), lEnd = change (*linked, 27.0, 28.0, 1.0f);
        double lZero = 0;   // at Tension 0 the output is exactly the render without the linked move
        for (auto p = (juce::int64) (16.0 * spb); p < (juce::int64) (28.0 * spb); ++p)
            lZero += std::abs (linked->tensionAt (RenderResult::Layer::mix, 0, p, 0.0f) - linked->base->mixAt (0, p));
        std::cout << "tension: chops change start/end unlinked " << juce::String (pStart, 4) << "/" << juce::String (pEnd, 4)
                  << ", linked " << juce::String (lStart, 4) << "/" << juce::String (lEnd, 4) << ", linked at Tension 0: " << lZero << "\n";
        if (linked->base == nullptr || plain->base != nullptr) { std::cout << "FAIL: tension base render\n"; ++failures; }
        if (! (lStart < pStart * 0.2 && lEnd > pEnd * 0.8 && lZero < 1.0e-6)) { std::cout << "FAIL: tension macro\n"; ++failures; }
        Move t = ch; t.tensionLink = true;
        if (! (Move::fromTree (t.toTree()) == t)) { std::cout << "FAIL: tension link round trip\n"; ++failures; }
    }

    // ---- curve shapes: a riser with "Late Rush" keeps its energy for the very end
    {
        auto riserWith = [&] (int curve)
        {
            DropModel m = model;
            Move rz = defaultMove (MoveType::Riser);
            rz.curve = curve;
            m.moves = { rz };
            auto r = renderDrop (m, analysis, 1);
            const auto len = (r->zoneEnd - r->zoneStart);
            const auto start = r->zoneEnd - (juce::int64) (len / 1.5);   // the riser's 2 bars ~ last part of the zone
            double first = 0, second = 0;
            const auto mid = (start + r->zoneEnd) / 2;
            for (auto p = start; p < r->zoneEnd; ++p)
            {
                const double v = r->sampleAt (RenderResult::Layer::fx, 0, p);
                (p < mid ? first : second) += v * v;
            }
            return first / juce::jmax (1.0e-12, second);
        };
        const double linear = riserWith (curveLinear), late = riserWith (curveLate), easeOut = riserWith (curveEaseOut);
        std::cout << "curves: riser energy first-half/second-half: linear " << juce::String (linear, 3)
                  << ", late rush " << juce::String (late, 3) << ", ease out " << juce::String (easeOut, 3) << "\n";
        if (! (late < linear * 0.3 && easeOut > linear)) { std::cout << "FAIL: curve shapes don't change the ramp\n"; ++failures; }

        Move cm = defaultMove (MoveType::Filter);
        cm.curve = curveCustom;
        for (int i = 0; i < 16; ++i) cm.curvePoints[(size_t) i] = (float) (i % 2);
        const auto back = Move::fromTree (cm.toTree());
        if (! (back == cm) || std::abs (shapeCurve (back, 1.0 / 15.0, 1.0) - 1.0) > 1.0e-4)
        { std::cout << "FAIL: custom curve round trip\n"; ++failures; }
        if (std::abs (shapeCurve (cm, 0.5 / 15.0, 1.0) - 0.5) > 1.0e-3) { std::cout << "FAIL: custom curve interpolation\n"; ++failures; }
    }

    // ---- key detection on chord progressions in known keys
    {
        struct Case { const char* name; int tonic; bool minor; std::vector<std::vector<int>> chords; };
        const std::vector<Case> cases {
            { "A minor (Am F C G)",    9, true,  { { 69, 72, 76 }, { 65, 69, 72 }, { 60, 64, 67 }, { 67, 71, 74 }, { 69, 72, 76 }, { 65, 69, 72 }, { 64, 68, 71 }, { 69, 72, 76 } } },
            { "D major (D G A D)",     2, false, { { 62, 66, 69 }, { 67, 71, 74 }, { 69, 73, 76 }, { 62, 66, 69 }, { 71, 74, 78 }, { 67, 71, 74 }, { 69, 73, 76 }, { 62, 66, 69 } } },
            { "F# minor (F#m D A E)",  6, true,  { { 66, 69, 73 }, { 62, 66, 69 }, { 69, 73, 76 }, { 64, 68, 71 }, { 66, 69, 73 }, { 62, 66, 69 }, { 61, 65, 68 }, { 66, 69, 73 } } },
            { "Eb major (Eb Ab Bb Eb)", 3, false, { { 63, 67, 70 }, { 68, 72, 75 }, { 70, 74, 77 }, { 63, 67, 70 }, { 60, 63, 67 }, { 68, 72, 75 }, { 70, 74, 77 }, { 63, 67, 70 } } },
            // reported: an A minor song read as E minor (the classic fifth mix-up; the bass decides)
            { "A minor (Am Em Am Em)",  9, true,  { { 69, 72, 76 }, { 64, 67, 71 }, { 69, 72, 76 }, { 64, 67, 71 }, { 69, 72, 76 }, { 64, 67, 71 }, { 69, 72, 76 }, { 64, 67, 71 } } },
            { "A minor dorian (Am D)",  9, true,  { { 69, 72, 76 }, { 62, 66, 69 }, { 69, 72, 76 }, { 62, 66, 69 }, { 69, 72, 76 }, { 69, 72, 76 }, { 62, 66, 69 }, { 69, 72, 76 } } },
            { "E minor (Em C D Em)",    4, true,  { { 64, 67, 71 }, { 60, 64, 67 }, { 62, 66, 69 }, { 64, 67, 71 }, { 64, 67, 71 }, { 60, 64, 67 }, { 62, 66, 69 }, { 64, 67, 71 } } },
        };
        int right = 0;
        for (auto& c : cases)
        {
            const auto song = makeSong (sr, bpm, c.chords);
            const auto k = detectKey (song, sr);
            const bool ok = k.found && k.tonic == c.tonic && k.minor == c.minor;
            right += ok ? 1 : 0;
            std::cout << "key: " << juce::String (c.name).paddedRight (' ', 24) << " -> "
                      << (k.found ? keyName (k.tonic, k.minor) : juce::String ("not found")) << "  conf " << juce::String (k.confidence, 2)
                      << (ok ? "" : "   <-- WRONG") << "\n";
        }
        if (right < (int) cases.size()) { std::cout << "FAIL: key detection " << right << "/" << cases.size() << "\n"; ++failures; }

        // the Sub Boom lands on the root: A minor -> A1 (55 Hz)
        DropModel m = model;
        m.keyMode = 12 + 9;   // A minor, set by hand
        Move boom = defaultMove (MoveType::Boom);
        boom.division = 7;     // 2 bars, so the glide has settled
        m.moves = { boom };
        auto r = renderDrop (m, analysis, 1);
        const juce::int64 a0 = r->zoneEnd + (juce::int64) (1.5 * sr), a1 = r->zoneEnd + (juce::int64) (2.3 * sr);
        int crossings = 0;
        float prev = r->sampleAt (RenderResult::Layer::fx, 0, a0);
        for (juce::int64 p = a0 + 1; p < a1; ++p)
        {
            const float v = r->sampleAt (RenderResult::Layer::fx, 0, p);
            if ((prev < 0.0f) != (v < 0.0f)) ++crossings;
            prev = v;
        }
        const double f = crossings / 2.0 / ((a1 - a0) / sr);
        std::cout << "sub boom in A minor ends at " << juce::String (f, 1) << " Hz (A1 = 55 Hz)\n";
        if (std::abs (f - 55.0) > 2.0) { std::cout << "FAIL: sub boom not tuned to the key\n"; ++failures; }
    }


    // ---- the generated sounds are tuned to the song's key (A minor and C major)
    {
        struct K { const char* name; int tonic; bool minor; std::set<int> chord, scale; };
        const K keys[] = { { "A minor", 9, true, { 9, 0, 4 }, { 9, 11, 0, 2, 4, 5, 7 } },
                           { "C major", 0, false, { 0, 4, 7 }, { 0, 2, 4, 5, 7, 9, 11 } } };
        const int L = (int) (sr * 4.0);
        for (const auto& k : keys)
        {
            const sfx::Key key { k.tonic, k.minor };
            struct S { const char* what; juce::AudioBuffer<float> b; const std::set<int>* pcs; double min; };
            sfx::CrashSettings cs;
            cs.decaySeconds = 2.0;
            std::vector<S> sounds;
            sounds.push_back ({ "noise riser (chord)", sfx::riser (sr, L, 0, key, 3, sr * 0.125, 0.0), &k.chord, 0.8 });
            sounds.push_back ({ "snare wash (chord)", sfx::riser (sr, L, 2, key, 3, sr * 0.125, 0.0), &k.chord, 0.75 });
            sounds.push_back ({ "impact hit (chord)", sfx::impact (sr, L, 1, key, 3).dry, &k.chord, 0.85 });
            sounds.push_back ({ "noise downlifter (chord)", sfx::downlifter (sr, L, 0, key, 3), &k.chord, 0.8 });
            sounds.push_back ({ "crash (scale)", sfx::crash (sr, L, cs, key, 3), &k.scale, 0.75 });
            {
                juce::AudioBuffer<float> sn (2, L);   // one hit, with room after it for the analysis frames
                sn.clear();
                const auto one = sfx::snare (sr, key);
                for (int ch = 0; ch < 2; ++ch) sn.copyFrom (ch, 0, one, ch, 0, one.getNumSamples());
                sounds.push_back ({ "fallback snare (chord)", sn, &k.chord, 0.8 });
            }
            for (auto& x : sounds)
            {
                const float pk = x.b.getMagnitude (0, x.b.getNumSamples());
                if (pk > 0.0f) x.b.applyGain (0.9f / pk);   // (the raw riser layers are level-matched later)
                if (pk <= 0.0f || ! checkBuffer (x.b, juce::String ("sound design: ") + x.what)) ++failures;
                const double share = tonalShare (x.b, sr, *x.pcs);
                std::cout << k.name << ": " << x.what << " " << juce::String (share * 100.0, 1) << "% of its tones in key\n";
                if (share < x.min) { std::cout << "FAIL: " << x.what << " not tuned to " << k.name << "\n"; ++failures; }
            }
        }
    }

    // ---- FX moves on white noise (for listening / analysis of the sweeps)
    {
        auto noise = std::make_shared<ClipData>();
        noise->sampleRate = sr;
        noise->audio.setSize (2, (int) (sr * 60.0 / bpm * 16));
        juce::Random nr (5);
        for (int i = 0; i < noise->audio.getNumSamples(); ++i)
        {
            const float v = 0.2f * (nr.nextFloat() * 2.0f - 1.0f);
            noise->audio.setSample (0, i, v);
            noise->audio.setSample (1, i, v);
        }
        writeWav (outDir, "noise-dry", noise->audio, sr);
        for (int mode = 0; mode < 3; ++mode)
        {
            DropModel m = model;
            m.music = noise;
            m.zoneStart = 0.0;
            m.zoneEnd = 16.0;
            Move ph = defaultMove (MoveType::Phaser);
            ph.mode = mode;
            ph.knob = 1.0f;
            m.moves = { ph };
            auto r = renderDrop (m, nullptr, 1);
            if (! checkBuffer (full (*r), "phaser on noise")) ++failures;
            writeWav (outDir, "noise-phaser-" + juce::String (mode), full (*r), sr);
        }
    }

    // ---- your own samples: a riser ends on the drop, a crash is reversed into it, an impact hits on it
    {
        const double spbS = model.samplesPerBeat (sr);
        auto smp = std::make_shared<ClipData>();
        smp->sampleRate = sr;
        const int sl = (int) (0.8 * sr), lead = (int) (0.05 * sr);
        smp->audio.setSize (2, lead + sl + (int) (0.1 * sr));   // 50 ms of silence, the sound, 100 ms of silence
        smp->audio.clear();
        for (int i = 0; i < sl; ++i)
        {
            // a decaying 1 kHz ping: loud attack, quiet tail
            const float v = 0.5f * (float) (std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / sr) * std::exp (-3.0 * i / sl));
            smp->audio.setSample (0, lead + i, v);
            smp->audio.setSample (1, lead + i, v);
        }
        auto envAt = [&] (const RenderResult& r, juce::int64 p0, int len)
        {
            double acc = 0.0;
            for (int i = 0; i < len; ++i) { const float v = r.sampleAt (RenderResult::Layer::fx, 0, p0 + i); acc += (double) v * v; }
            return std::sqrt (acc / len);
        };
        const int w = (int) (0.02 * sr);
        for (auto t : { MoveType::Riser, MoveType::RevCrash, MoveType::Impact, MoveType::Boom })
        {
            DropModel m = model;
            m.samples["test"] = smp;
            Move mv = defaultMove (t);
            mv.sampleId = "test";
            mv.sampleName = "ping";
            m.moves = { mv };
            auto r = renderDrop (m, analysis, 1);
            if (! checkBuffer (full (*r), juce::String ("sample ") + typeName (t))) ++failures;
            const auto drop = r->zoneEnd;
            // the loud end of the ping must sit right before the drop (crash) / right after it (impact)
            const double before = envAt (*r, drop - w, w), after = envAt (*r, drop, w);
            const double early = envAt (*r, drop - sl + w, w), late = envAt (*r, drop + sl - 2 * w, w);
            juce::String what;
            bool ok = true;
            if (t == MoveType::Riser)        { ok = before > 0.0 && early > before * 3.0; what = "riser sample (as is) ends on the drop"; }   // the decaying tail ends at the drop
            else if (t == MoveType::RevCrash) { ok = before > early * 3.0 && after < before * 0.05; what = "crash sample reversed into the drop"; }
            else                              { ok = after > late * 3.0 && before < after * 0.05; what = juce::String (typeName (t)) + " sample hits on the drop"; }
            // and the attack must be on time: the first loud sample after the drop within 1 ms (impact / boom)
            if (t == MoveType::Impact || t == MoveType::Boom)
            {
                juce::int64 first = -1;
                const float pk = (float) after * 1.2f;
                for (juce::int64 p = drop; p < drop + (juce::int64) (0.05 * sr) && first < 0; ++p)
                    if (std::abs (r->sampleAt (RenderResult::Layer::fx, 0, p)) > pk * 0.3f) first = p;
                ok &= first >= 0 && first - drop < (juce::int64) (0.001 * sr) + 2;
            }
            std::cout << what << ": " << (ok ? "ok" : "WRONG") << "  (before " << juce::String (before, 4) << ", after " << juce::String (after, 4)
                      << ", early " << juce::String (early, 4) << ", late " << juce::String (late, 4) << ")\n";
            if (! ok) { std::cout << "FAIL: " << what << "\n"; ++failures; }
            if (maxBeatJump (*r, clip->audio) > 6.0) { std::cout << "FAIL: sample " << typeName (t) << " level jump\n"; ++failures; }
            juce::ignoreUnused (spbS);
        }
    }

    // ---- step patterns: on steps chop / stutter, off steps follow the pattern exactly
    {
        auto tone = std::make_shared<ClipData>();
        tone->sampleRate = sr;
        tone->audio.setSize (2, (int) (sr * 60.0 / bpm * 16));
        for (int i = 0; i < tone->audio.getNumSamples(); ++i)
        {
            // a tone that glides slowly, so a repeated slice never matches the original
            const float v = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * (300.0 + 40.0 * i / sr) * i / sr);
            tone->audio.setSample (0, i, v);
            tone->audio.setSample (1, i, v);
        }
        const double spbT = 60.0 / bpm * sr;
        const int step = (int) std::llround (spbT * 0.25);   // 1/16
        auto stepRms = [&] (const RenderResult& r, const juce::AudioBuffer<float>* ref, int k)
        {
            // RMS of step k (from the clip start), or of its difference to 'ref'; skips the ramps
            const int a0 = k * step + step / 8, a1 = (k + 1) * step - step / 8;
            double acc = 0.0;
            for (int i = a0; i < a1; ++i)
            {
                const float v = r.mixAt (0, i) - (ref != nullptr ? ref->getSample (0, i) : 0.0f);
                acc += (double) v * v;
            }
            return std::sqrt (acc / (a1 - a0));
        };
        const juce::uint32 pattern = 0x4949u;   // tresillo: steps 1, 4, 7, 9, 12, 15
        auto on = [pattern] (int k) { return ((pattern >> (k % 16)) & 1u) != 0; };

        {   // Chops gate, full depth: off steps silent, on steps at full level
            DropModel m = model;
            m.music = tone; m.zoneStart = 0.0; m.zoneEnd = 16.0;
            Move ch = defaultMove (MoveType::Chops);
            ch.mode = 0; ch.division = 2; ch.knob = 1.0f; ch.patternOn = true; ch.pattern = pattern;
            m.moves = { ch };
            auto r = renderDrop (m, nullptr, 1);
            double worstOff = 0.0, weakestOn = 1.0;
            for (int k = 4; k < 60; ++k)
            {
                const double v = stepRms (*r, nullptr, k);
                if (on (k)) weakestOn = juce::jmin (weakestOn, v); else worstOff = juce::jmax (worstOff, v);
            }
            std::cout << "chops step pattern: on steps >= " << juce::String (weakestOn, 3) << ", off steps <= " << juce::String (worstOff, 4) << "\n";
            if (worstOff > 0.005 || weakestOn < 0.15) { std::cout << "FAIL: chops step pattern\n"; ++failures; }
            writeWav (outDir, "pattern-chops", full (*r), sr);
        }
        {   // Stutter: off steps are the original audio, on steps are repeats
            DropModel m = model;
            m.music = tone; m.zoneStart = 0.0; m.zoneEnd = 16.0;
            Move st = defaultMove (MoveType::Stutter);
            st.mode = 0; st.division = 2; st.knob = 0.75f; st.patternOn = true; st.pattern = pattern;   // 2 bars of stutter
            m.moves = { st };
            auto r = renderDrop (m, nullptr, 1);
            double worstOff = 0.0, leastOn = 1.0;
            const int firstStep = (int) ((16.0 - stutterSpanBeats (st.knob, 4.0)) * 4.0);
            for (int k = firstStep + 1; k < 63; ++k)
            {
                const double v = stepRms (*r, &tone->audio, k);
                if (on (k)) leastOn = juce::jmin (leastOn, v); else worstOff = juce::jmax (worstOff, v);
            }
            std::cout << "stutter step pattern: on steps differ by >= " << juce::String (leastOn, 3) << ", off steps by <= " << juce::String (worstOff, 4) << "\n";
            if (worstOff > 0.005 || leastOn < 0.02) { std::cout << "FAIL: stutter step pattern\n"; ++failures; }
            writeWav (outDir, "pattern-stutter", full (*r), sr);
        }
        {   // Shuffle: off steps untouched
            DropModel m = model;
            m.music = tone; m.zoneStart = 0.0; m.zoneEnd = 16.0;
            Move ch = defaultMove (MoveType::Chops);
            ch.mode = 1; ch.division = 2; ch.patternOn = true; ch.pattern = pattern;
            m.moves = { ch };
            auto r = renderDrop (m, nullptr, 1);
            double worstOff = 0.0;
            for (int k = 4; k < 63; ++k)
                if (! on (k)) worstOff = juce::jmax (worstOff, stepRms (*r, &tone->audio, k));
            if (worstOff > 0.005) { std::cout << "FAIL: shuffle pattern touched an off step (" << worstOff << ")\n"; ++failures; }
        }
    }

    // ---- studio-grade pitch: a pure 440 Hz tone shifted +12 st must come out as a clean 880 Hz
    {
        auto tone = std::make_shared<ClipData>();
        tone->sampleRate = sr;
        tone->audio.setSize (2, (int) (sr * 60.0 / bpm * 16));
        for (int i = 0; i < tone->audio.getNumSamples(); ++i)
        {
            const float v = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / sr);
            tone->audio.setSample (0, i, v);
            tone->audio.setSample (1, i, v);
        }
        DropModel m = model;
        m.music = tone;
        m.zoneStart = 0.0;
        m.zoneEnd = 16.0;
        Move p = defaultMove (MoveType::Pitch);
        p.mode = 1; p.semitones = 12;
        m.moves = { p };
        auto r = renderDrop (m, nullptr, 1);
        writeWav (outDir, "pitch-tone-plus12", full (*r), sr);
        const int a0 = (int) r->length / 3, len = (int) sr;   // a second from the middle
        auto goertzel = [&] (double f)
        {
            const double w = juce::MathConstants<double>::twoPi * f / sr, cw = 2.0 * std::cos (w);
            double s1 = 0, s2 = 0;
            for (int i = 0; i < len; ++i) { const double s0 = r->mixAt (0, a0 + i) + cw * s1 - s2; s2 = s1; s1 = s0; }
            return s1 * s1 + s2 * s2 - cw * s1 * s2;
        };
        double total = 0;
        for (int i = 0; i < len; ++i) total += (double) r->mixAt (0, a0 + i) * r->mixAt (0, a0 + i);
        // energy in the 870-890 Hz band (1 Hz bins over a 1 s window)
        double at880 = 0.0;
        for (int f = 870; f <= 890; ++f) at880 += goertzel ((double) f) * 2.0 / len;
        const double at440 = goertzel (440.0) * 2.0 / len;
        const double purity = at880 / juce::jmax (1.0e-12, total);
        std::cout << "pitch +12 on a 440 Hz tone: energy at 880 Hz (+-10 Hz) " << juce::String (purity * 100.0, 1) << "%, left at 440 Hz "
                  << juce::String (at440 / juce::jmax (1.0e-12, total) * 100.0, 2) << "%\n";
        if (purity < 0.9) { std::cout << "FAIL: pitch shift is not clean\n"; ++failures; }
    }

    // ---- 16-bit export dither: values land exactly on 16-bit steps and quiet audio survives
    {
        juce::AudioBuffer<float> q (2, 48000);
        for (int i = 0; i < 48000; ++i)
            for (int ch = 0; ch < 2; ++ch)
                q.setSample (ch, i, 0.00005f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / 48000.0));
        ditherTo16Bit (q);
        bool onGrid = true, nonSilent = false;
        for (int i = 0; i < 48000; ++i)
        {
            const float v = q.getSample (0, i) * 32767.0f;
            onGrid &= std::abs (v - std::round (v)) < 1.0e-3f;
            nonSilent |= v != 0.0f;
        }
        std::cout << "dither: on 16-bit grid " << (int) onGrid << ", -86 dB tone preserved " << (int) nonSilent << "\n";
        if (! onGrid || ! nonSilent) { std::cout << "FAIL: dither\n"; ++failures; }
    }

    // ---- stress: every move type stacked at once, and tempo extremes
    {
        DropModel m = model;
        for (int t = 0; t < numMoveTypes; ++t) m.moves.push_back (defaultMove ((MoveType) t));
        const auto s0 = juce::Time::getMillisecondCounterHiRes();
        auto r = renderDrop (m, analysis, 1);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - s0;
        std::cout << "all " << numMoveTypes << " move types at once: " << juce::String (ms, 0) << " ms, max beat jump "
                  << juce::String (maxBeatJump (*r, clip->audio), 1) << " dB\n";
        if (! checkBuffer (full (*r), "all moves at once")) ++failures;
        if (maxBeatJump (*r, clip->audio) > 6.0) { std::cout << "FAIL: all moves at once jumps\n"; ++failures; }
        juce::Random trng (17);
        for (double tempo : { 60.0, 200.0 })
            for (int k = 0; k < 4; ++k)
            {
                DropModel mt = model;
                mt.bpm = tempo;
                mt.zoneStart = 4.0;
                mt.zoneEnd = juce::jmin (mt.clipLengthBeats(), 16.0);
                mt.moves = rollMoves (trng, true, k * 2);
                auto rt = renderDrop (mt, nullptr, 1);
                if (! checkBuffer (full (*rt), "roll at " + juce::String (tempo) + " bpm")) ++failures;
            }
    }

    // ---- detection on a dense, mastered-sounding mix with drums that aren't our own sounds
    {
        const double dbpm = 140.0, dspb = sr * 60.0 / dbpm;
        const int bars = 8, N = (int) (dspb * 4 * bars);
        juce::AudioBuffer<float> mix (2, N);
        mix.clear();
        juce::Random dr (11);
        const double two = juce::MathConstants<double>::twoPi;
        std::vector<juce::int64> kicks, snares, hats;
        // filter coefficients from frequencies, so the drums sound the same at every sample rate
        const double snLp = 1.0 - std::exp (-two * 7000.0 / sr), hatLp = 1.0 - std::exp (-two * 1240.0 / sr);
        const double bassA = 1.0 - std::exp (-two * 153.0 / sr);
        for (int bar = 0; bar < bars; ++bar)
            for (int st = 0; st < 16; ++st)
            {
                const auto pos = (juce::int64) std::llround ((bar * 16 + st) * dspb / 4.0);
                // kick: 1, the "and" of 2, 3 (a clicky kick, not our 808)
                if (st == 0 || st == 6 || st == 8)
                {
                    kicks.push_back (pos);
                    for (int i = 0; i < (int) (0.3 * sr) && pos + i < N; ++i)
                    {
                        const double t = i / sr;
                        const double v = std::sin (two * (50.0 * t + 100.0 * (1.0 - std::exp (-t * 30.0)) / 30.0)) * std::exp (-t * 9.0) * 0.8
                                       + (dr.nextFloat() - 0.5f) * std::exp (-t * 400.0) * 0.6;   // beater click
                        mix.addSample (0, (int) pos + i, (float) v); mix.addSample (1, (int) pos + i, (float) v);
                    }
                }
                // snare on 2 and 4 (plus a quiet ghost note), a body at 190 Hz plus a noise crack
                if (st == 4 || st == 12 || st == 15)
                {
                    const float vel = st == 15 ? 0.2f : 1.0f;
                    if (st != 15) snares.push_back (pos);
                    double lp = 0.0;
                    for (int i = 0; i < (int) (0.25 * sr) && pos + i < N; ++i)
                    {
                        const double t = i / sr;
                        const double nz = dr.nextFloat() * 2.0 - 1.0;
                        lp += (nz - lp) * snLp;
                        const double v = (std::sin (two * 190.0 * t) * std::exp (-t * 25.0) * 0.5 + (nz - lp) * std::exp (-t * 14.0) * 0.55) * vel;
                        mix.addSample (0, (int) pos + i, (float) v); mix.addSample (1, (int) pos + i, (float) v * 0.95f);
                    }
                }
                // closed hats on every 16th, velocity varies
                {
                    hats.push_back (pos);
                    const float vel = (st % 4 == 0) ? 0.35f : (st % 2 == 0 ? 0.25f : 0.15f);
                    double h1 = 0.0, h2 = 0.0;
                    for (int i = 0; i < (int) (0.04 * sr) && pos + i < N; ++i)
                    {
                        const double t = i / sr;
                        const double nz = dr.nextFloat() * 2.0 - 1.0;
                        h1 += (nz - h1) * hatLp; h2 += ((nz - h1) - h2) * hatLp;
                        const double v = ((nz - h1) - h2) * std::exp (-t * 90.0) * vel;
                        mix.addSample (0, (int) pos + i, (float) v * 0.9f); mix.addSample (1, (int) pos + i, (float) v);
                    }
                }
            }
        // bassline (saw, low-passed) in the kick's range, chords, and a vibrato lead
        const double bassNotes[4] = { 55.0, 55.0, 65.41, 73.42 };
        const double chords[4][3] = { { 220.0, 261.63, 329.63 }, { 220.0, 261.63, 329.63 }, { 261.63, 329.63, 392.0 }, { 293.66, 349.23, 440.0 } };
        double bassLp = 0.0, phB = 0.0, phC[3] {}, phL = 0.0;
        for (int i = 0; i < N; ++i)
        {
            const double t = i / sr;
            const int half = (int) (i / (dspb * 2.0)) % 4;
            phB += bassNotes[half] / sr; phB -= std::floor (phB);
            bassLp += ((2.0 * phB - 1.0) - bassLp) * bassA;
            double ch = 0.0;
            for (int k = 0; k < 3; ++k) { phC[k] += chords[half][k] / sr; phC[k] -= std::floor (phC[k]); ch += (2.0 * phC[k] - 1.0); }
            phL += 440.0 * (1.0 + 0.01 * std::sin (two * 5.5 * t)) / sr; phL -= std::floor (phL);
            const double lead = (phL < 0.3 ? 1.0 : -0.43) * 0.06 * (0.5 + 0.5 * std::sin (two * 0.25 * t));
            const double v = bassLp * 0.35 + ch * 0.035 + lead;
            mix.addSample (0, i, (float) v); mix.addSample (1, i, (float) (v * 0.97));
        }
        // "mastered": soft clip toward a loud, dense level
        for (int c = 0; c < 2; ++c)
        {
            auto* d = mix.getWritePointer (c);
            for (int i = 0; i < N; ++i) d[i] = (float) std::tanh (d[i] * 1.6) * 0.89f;
        }
        const auto an = analyseDrums (mix, sr, dspb, 4.0, 0.55f, 0.55f, 0.55f);
        auto score = [&] (const DrumHits& h, const std::vector<juce::int64>& truth, const char* what)
        {
            const auto tol = (juce::int64) (0.025 * sr);
            int hit = 0, falsePos = 0;
            for (auto tpos : truth)
                for (auto o : h.onsets) if (std::abs (o - tpos) <= tol) { ++hit; break; }
            for (auto o : h.onsets)
            {
                bool match = false;
                for (auto tpos : truth) if (std::abs (o - tpos) <= tol) { match = true; break; }
                if (! match) ++falsePos;
            }
            const double recall = truth.empty() ? 1.0 : (double) hit / truth.size();
            const double precision = h.onsets.empty() ? 0.0 : (double) (h.onsets.size() - falsePos) / h.onsets.size();
            std::cout << "  dense mix " << juce::String (what).paddedRight (' ', 6) << (h.found ? "found" : "NOT found")
                      << "  recall " << juce::String (recall * 100.0, 0) << "%  precision " << juce::String (precision * 100.0, 0) << "%  ("
                      << h.onsets.size() << " hits, " << truth.size() << " real)\n";
            return std::make_pair (recall, precision);
        };
        std::cout << "detection on a dense mix (140 bpm, foreign drum sounds, bassline, chords, lead, soft-clipped):\n";
        const auto sn = score (an.snare, snares, "snare");
        const auto kb = score (an.bass, kicks, "kick");
        const auto hh = score (an.hats, hats, "hats");
        if (! an.snare.found || sn.first < 0.8 || sn.second < 0.8) { std::cout << "FAIL: snare detection on a dense mix\n"; ++failures; }
        if (! an.bass.found || kb.first < 0.9 || kb.second < 0.85) { std::cout << "FAIL: kick detection on a dense mix\n"; ++failures; }
        if (! an.hats.found || hh.first < 0.75 || hh.second < 0.85) { std::cout << "FAIL: hat detection on a dense mix\n"; ++failures; }
    }

    // ---- a whole 10-minute song: analysis and a render stay quick
    {
        auto song = std::make_shared<ClipData>();
        song->sampleRate = sr;
        const int N = (int) (sr * 600.0);
        song->audio.setSize (2, N);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < N; i += clip->audio.getNumSamples())
                song->audio.copyFrom (ch, i, clip->audio, ch, 0, juce::jmin (clip->audio.getNumSamples(), N - i));
        auto t0 = juce::Time::getMillisecondCounterHiRes();
        auto an = std::make_shared<DrumAnalysis> (analyseDrums (song->audio, sr, model.samplesPerBeat (sr), 4.0, 0.55f, 0.55f, 0.55f));
        an->key = detectKey (song->audio, sr);
        const double tAnalysis = juce::Time::getMillisecondCounterHiRes() - t0;
        DropModel m = model;
        m.music = song;
        m.zoneEnd = std::floor (m.clipLengthBeats() / 4.0) * 4.0;
        m.zoneStart = m.zoneEnd - 16.0;
        m.moves = factoryPresets().front().moves;
        t0 = juce::Time::getMillisecondCounterHiRes();
        auto r = renderDrop (m, an, 1);
        const double tRender = juce::Time::getMillisecondCounterHiRes() - t0;
        long peakMb = -1;
       #if defined (__linux__)
        struct rusage ru {};
        getrusage (RUSAGE_SELF, &ru);
        peakMb = ru.ru_maxrss / 1024;
       #endif
        std::cout << "10-minute song: analysis " << juce::String (tAnalysis, 0) << " ms, render (Big Drop Energy, 4-bar build) "
                  << juce::String (tRender, 0) << " ms, test process peak memory " << peakMb << " MB\n";
        if (! checkBuffer (full (*r), "10-minute song")) ++failures;
        if (tRender > 5000.0) { std::cout << "FAIL: rendering a long song is too slow\n"; ++failures; }
    }

    // ---- closing the plug-in mid-render: the render thread must stop quickly (a host
    //      waits for this when it closes a project; it must never need killing)
    {
        auto song = std::make_shared<ClipData>();
        song->sampleRate = sr;
        const int N = (int) (sr * 240.0);   // the longest capture
        song->audio.setSize (2, N);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < N; i += clip->audio.getNumSamples())
                song->audio.copyFrom (ch, i, clip->audio, ch, 0, juce::jmin (clip->audio.getNumSamples(), N - i));
        DropModel m = model;
        m.music = song;
        m.zoneEnd = std::floor (m.clipLengthBeats() / 4.0) * 4.0 - 8.0;
        m.zoneStart = m.zoneEnd - 128.0;   // a 32-bar build with every move on: the heaviest render there is
        m.moves.clear();
        for (int t = 0; t < numMoveTypes; ++t)
            m.moves.push_back (defaultMove ((MoveType) t));

        auto an = std::make_shared<DrumAnalysis> (analyseDrums (song->audio, sr, m.samplesPerBeat (sr), 4.0, 0.55f, 0.55f, 0.55f));
        if (std::getenv ("KM_PROFILE") != nullptr)
        {
            auto q0 = juce::Time::getMillisecondCounterHiRes();
            auto a2 = analyseDrums (song->audio, sr, m.samplesPerBeat (sr), 4.0, 0.55f, 0.55f, 0.55f);
            auto q1 = juce::Time::getMillisecondCounterHiRes();
            detectKey (song->audio, sr);
            auto q2 = juce::Time::getMillisecondCounterHiRes();
            detectSections (song->audio, sr, m.samplesPerBeat (sr), 4.0, &a2);
            auto q3 = juce::Time::getMillisecondCounterHiRes();
            std::cout << "  profile analysis: drums " << (int) (q1 - q0) << " ms, key " << (int) (q2 - q1) << " ms, sections " << (int) (q3 - q2) << " ms\n";
        }
        if (std::getenv ("KM_PROFILE") != nullptr)   // the time each move takes on a 32-bar build
            for (int t = 0; t < numMoveTypes; ++t)
            {
                DropModel one = m;
                one.moves = { defaultMove ((MoveType) t) };
                const auto p0 = juce::Time::getMillisecondCounterHiRes();
                renderDrop (one, an, 1);
                std::cout << "  profile " << typeName ((MoveType) t) << ": " << juce::String (juce::Time::getMillisecondCounterHiRes() - p0, 0) << " ms\n";
            }
        auto t0 = juce::Time::getMillisecondCounterHiRes();
        auto heavy = renderDrop (m, an, 1);
        const double tHeavy = juce::Time::getMillisecondCounterHiRes() - t0;
        if (! checkBuffer (full (*heavy), "heaviest render")) ++failures;

        double worstStop = 0.0;
        int delivered = 0;
        for (int delay : { 30, 150, 400, 900 })
        {
            auto rt = std::make_unique<RenderThread>();
            std::atomic<int> got { 0 };
            rt->setOnResult ([&got] (ResultPtr) { ++got; });
            rt->request (m, 1);
            juce::Thread::sleep (delay);
            const auto s0 = juce::Time::getMillisecondCounterHiRes();
            rt->shutdown();
            worstStop = juce::jmax (worstStop, juce::Time::getMillisecondCounterHiRes() - s0);
            delivered += got.load();
            rt.reset();
        }
        std::cout << "heaviest render (4-minute capture, 32-bar build, every move): " << juce::String (tHeavy, 0)
                  << " ms; closing mid-render took at most " << juce::String (worstStop, 0) << " ms\n";
        if (worstStop > 1500.0) { std::cout << "FAIL: closing during a render is too slow\n"; ++failures; }
    }

    // ---- TRANSITIONS: several per song, IN-side moves, seams without clicks
    {
        auto pad = std::make_shared<ClipData>();
        pad->sampleRate = sr;
        pad->audio.setSize (2, clip->audio.getNumSamples());
        for (int i = 0; i < pad->audio.getNumSamples(); ++i)
        {
            const double t = i / sr, two = juce::MathConstants<double>::twoPi;
            const double env = 0.75 + 0.25 * std::sin (two * 0.3 * t);
            double l = 0.0, r = 0.0;
            const double fr[5] = { 55.0, 110.0, 220.0, 440.0, 1760.0 };
            for (int k = 0; k < 5; ++k)
            {
                l += 0.08 * std::sin (two * fr[k] * t + k);
                r += 0.08 * std::sin (two * fr[k] * t + k + 0.7);
            }
            pad->audio.setSample (0, i, (float) (l * env));
            pad->audio.setSample (1, i, (float) (r * env));
        }
        auto hardEdges = [] (const juce::AudioBuffer<float>& y, int from, int to)
        {
            int count = 0;
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* a = y.getReadPointer (ch);
                for (int i = juce::jmax (3, from); i < juce::jmin (to, y.getNumSamples()); ++i)
                    if (std::abs (a[i] - 3.0 * a[i - 1] + 3.0 * a[i - 2] - a[i - 3]) > 0.02) { ++count; i += 32; }
            }
            return count;
        };
        auto rmsDiff = [] (const juce::AudioBuffer<float>& y, const juce::AudioBuffer<float>& x, juce::int64 a, juce::int64 b)
        {
            double acc = 0.0;
            for (int ch = 0; ch < 2; ++ch)
                for (auto i = a; i < b; ++i) { const double d = y.getSample (ch, (int) i) - x.getSample (ch, (int) i); acc += d * d; }
            return std::sqrt (acc / juce::jmax<double> (1.0, 2.0 * (double) (b - a)));
        };

        int inFails = 0;
        const double spb = model.samplesPerBeat (sr);
        for (int t = 0; t < numMoveTypes; ++t)
        {
            const auto type = (MoveType) t;
            if (! moveCanPlayIn (type)) continue;
            const auto modes = modeNames (type);
            for (int mode = 0; mode < modes.size(); ++mode)
            {
                DropModel m = model;
                m.music = pad;
                m.zoneStart = 8.0; m.zoneEnd = 16.0; m.inBeats = 8.0;
                Move mv = defaultMove (type);
                mv.mode = mode;
                mv.onIn = true;
                if (type == MoveType::Filter) mv.knob = mode == 1 || mode == 4 ? 0.55f : 0.35f;
                m.moves = { mv };
                auto r = renderDrop (m, nullptr, 1);
                const auto y = full (*r);
                const juce::String name = juce::String ("IN ") + mv.stackLabel() + " [" + modes[mode] + "]";
                const auto seam = (juce::int64) (16.0 * spb), inEnd = (juce::int64) (24.0 * spb);
                const double early = rmsDiff (y, pad->audio, seam + (juce::int64) (0.1 * spb), seam + (juce::int64) spb);
                const double late = rmsDiff (y, pad->audio, inEnd - (juce::int64) spb, inEnd - (juce::int64) (0.2 * spb));
                const double after = rmsDiff (y, pad->audio, inEnd + 10, juce::jmin<juce::int64> (inEnd + (juce::int64) (2 * spb), pad->audio.getNumSamples()));
                const double outPart = rmsDiff (y, pad->audio, (juce::int64) (8.0 * spb), seam - 200);
                // (bitcrushing makes hard edges by design: the OUT click check leaves it out too)
                const int edges = type == MoveType::Bitcrush ? 0 : hardEdges (y, (int) seam - 2000, (int) inEnd + 4000);
                if (! movePlaysIn (mv)) continue;   // a mode that only works before a seam
                const bool atmos = type == MoveType::Atmos;   // a reverb tail can carry on a little
                const bool ok = early > 0.002 && early > 1.5 * late && (after < (atmos ? 0.02 : 1.0e-6)) && outPart < 1.0e-6 && edges == 0;
                if (! ok)
                {
                    std::cout << "  " << name.paddedRight (' ', 44) << "seam " << juce::String (early, 4) << " end " << juce::String (late, 4)
                              << " after " << juce::String (after, 6) << " OUT " << juce::String (outPart, 6) << " edges " << edges << "\n";
                    ++inFails;
                }
            }
        }
        std::cout << "IN-side moves (strong at the seam, fading out, no clicks, untouched after): " << inFails << " problems\n";
        if (inFails > 0) { std::cout << "FAIL: IN-side moves\n"; failures += inFails; }

        // two transitions in one song on the smooth pad: no clicks anywhere, nothing between them changes
        {
            DropModel m = model;
            m.music = pad;
            m.zoneStart = 20.0; m.zoneEnd = 28.0;   // the drop
            m.moves = factoryPresets().front().moves;
            Transition down;
            down.id = 2;
            down.kind = TransitionKind::Down;
            down.zoneStart = 4.0; down.zoneEnd = 8.0; down.inBeats = 4.0;
            down.moves = defaultTransitionMoves (TransitionKind::Down);
            m.others = { down };
            auto r = renderDrop (m, nullptr, 1);
            const auto y = full (*r);
            const int edges = hardEdges (y, 0, y.getNumSamples());
            const double between = rmsDiff (y, pad->audio, (juce::int64) (12.0 * spb) + 10, (juce::int64) (20.0 * spb) - 10);
            const double before = rmsDiff (y, pad->audio, 0, (juce::int64) (4.0 * spb) - 10);
            std::cout << "two transitions (Down at 3.1, drop at 8.1): " << r->zones.size() << " zones, hard edges " << edges
                      << ", change between them " << between << "\n";
            if (r->zones.size() != 2 || edges > 0 || between > 1.0e-9 || before > 1.0e-9)
            { std::cout << "FAIL: two transitions in one song\n"; ++failures; }
            if (! checkBuffer (y, "two transitions")) ++failures;

            // SYNC TO SESSION only plays where the render changes the song: it must know every
            // changed sample (outside its stretches the render is exactly the song)
            {
                bool covered = r->changed.size() == 2
                               && r->changed[0].first == (juce::int64) std::llround (4.0 * spb)
                               && r->changed[1].first == (juce::int64) std::llround (20.0 * spb);
                juce::int64 outsideDiffs = 0;
                for (juce::int64 i = 0; i < r->length; ++i)
                {
                    bool in = false;
                    for (auto& [a, b] : r->changed) in |= i >= a && i < b;
                    if (in) continue;
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float song = i < pad->audio.getNumSamples() ? pad->audio.getSample (ch, (int) i) : 0.0f;
                        if (r->mixAt (ch, i) != song) ++outsideDiffs;
                    }
                }
                std::cout << "  changed stretches: " << r->changed.size() << ", samples changed outside them: " << outsideDiffs << "\n";
                if (! covered || outsideDiffs > 0) { std::cout << "FAIL: the render's changed stretches\n"; ++failures; }
            }

            // the order the transitions are stored in doesn't matter
            DropModel swapped = m;
            swapped.zoneStart = down.zoneStart; swapped.zoneEnd = down.zoneEnd; swapped.inBeats = down.inBeats;
            swapped.moves = down.moves; swapped.kind = down.kind; swapped.transitionId = 2;
            Transition drop; drop.id = 1; drop.zoneStart = 20.0; drop.zoneEnd = 28.0; drop.moves = m.moves; drop.tension = m.tension;
            swapped.others = { drop };
            auto r2 = renderDrop (swapped, nullptr, 1);
            bool same = r2->length == r->length;
            for (juce::int64 i = 0; same && i < r->length; ++i) same = r->mixAt (0, i) == r2->mixAt (0, i) && r->mixAt (1, i) == r2->mixAt (1, i);
            std::cout << "  same song whichever transition is being edited: " << (same ? "yes" : "NO") << "\n";
            if (! same) { std::cout << "FAIL: editing a different transition changed the song\n"; ++failures; }

            // the zone cache: re-rendering with one transition changed reuses the other, and gives
            // exactly what a fresh render does
            ZoneCache cache;
            renderDrop (m, nullptr, 1, &cache);
            DropModel edited = m;
            edited.moves[0].knob = 0.33f;
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            auto rc = renderDrop (edited, nullptr, 1, &cache);
            const auto tCached = juce::Time::getMillisecondCounterHiRes() - t0;
            auto rf = renderDrop (edited, nullptr, 1);
            bool cacheSame = rc->length == rf->length;
            for (juce::int64 i = 0; cacheSame && i < rf->length; ++i) cacheSame = rc->mixAt (0, i) == rf->mixAt (0, i) && rc->fx.getNumSamples() == rf->fx.getNumSamples();
            std::cout << "  zone cache: re-render after editing one transition " << juce::String (tCached, 1) << " ms, identical to a fresh render: "
                      << (cacheSame ? "yes" : "NO") << "\n";
            if (! cacheSame) { std::cout << "FAIL: zone cache\n"; ++failures; }
        }

        // fitting a transition between its neighbours
        {
            Transition a; a.zoneStart = 8.0; a.zoneEnd = 16.0; a.inBeats = 4.0;      // ends at 20
            Transition b; b.zoneStart = 40.0; b.zoneEnd = 48.0;
            std::vector<Transition> others { a, b };
            double zs = 10.0, ze = 32.0, in = 16.0;
            fitTransition (zs, ze, in, others, 64.0);
            const bool ok1 = zs == 20.0 && ze == 32.0 && in == 8.0;
            double zs2 = 30.0, ze2 = 44.0, in2 = 0.0;   // seam dragged into b
            fitTransition (zs2, ze2, in2, others, 64.0);
            const bool ok2 = ze2 <= 40.0 && zs2 >= 20.0 && zs2 < ze2;
            double zs3 = -5.0, ze3 = 1.0e9, in3 = std::numeric_limits<double>::quiet_NaN();
            std::vector<Transition> none;
            fitTransition (zs3, ze3, in3, none, 64.0);
            const bool ok3 = zs3 == 0.0 && std::abs (ze3 - 64.0) < 0.01 && in3 == 0.0;
            std::cout << "fitTransition: " << (ok1 && ok2 && ok3 ? "ok" : "WRONG") << " (" << zs << "," << ze << "," << in << " / "
                      << zs2 << "," << ze2 << "," << in2 << ")\n";
            if (! (ok1 && ok2 && ok3)) { std::cout << "FAIL: fitTransition\n"; ++failures; }
        }
    }

    // ---- TRANSITION MOVES: each does what it says
    {
        const double spbT = sr * 60.0 / bpm;
        // a test signal: a 55 Hz bass + a 440 Hz tone + a 3.5 kHz tone, steady (so any change is the move)
        auto tones = std::make_shared<ClipData>();
        tones->sampleRate = sr;
        tones->audio.setSize (2, (int) (32 * spbT));
        for (int i = 0; i < tones->audio.getNumSamples(); ++i)
        {
            const double t = i / sr, two = juce::MathConstants<double>::twoPi;
            const float v = (float) (0.25 * std::sin (two * 55.0 * t) + 0.15 * std::sin (two * 440.0 * t) + 0.08 * std::sin (two * 3520.0 * t));
            tones->audio.setSample (0, i, v);
            tones->audio.setSample (1, i, v);
        }
        // energy in a band (2nd-order filters, run on a copy)
        auto band = [&] (const juce::AudioBuffer<float>& y, juce::int64 a, juce::int64 b, double lo, double hi)
        {
            juce::IIRFilter f1, f2, f3, f4;
            f1.setCoefficients (lo > 0 ? juce::IIRCoefficients::makeHighPass (sr, lo) : juce::IIRCoefficients::makeAllPass (sr, 1000.0));
            f2.setCoefficients (lo > 0 ? juce::IIRCoefficients::makeHighPass (sr, lo) : juce::IIRCoefficients::makeAllPass (sr, 1000.0));
            f3.setCoefficients (hi > 0 ? juce::IIRCoefficients::makeLowPass (sr, hi) : juce::IIRCoefficients::makeAllPass (sr, 1000.0));
            f4.setCoefficients (hi > 0 ? juce::IIRCoefficients::makeLowPass (sr, hi) : juce::IIRCoefficients::makeAllPass (sr, 1000.0));
            double acc = 0.0;
            const auto pre = std::max<juce::int64> (0, a - 4800);
            for (auto i = pre; i < b; ++i)
            {
                const float v = f4.processSingleSampleRaw (f3.processSingleSampleRaw (f2.processSingleSampleRaw (f1.processSingleSampleRaw (y.getSample (0, (int) i)))));
                if (i >= a) acc += (double) v * v;
            }
            return 10.0 * std::log10 (acc / juce::jmax<double> (1.0, (double) (b - a)) + 1.0e-12);
        };
        // the dominant frequency (by zero crossings of a band-limited copy)
        auto pitchOf = [&] (const juce::AudioBuffer<float>& y, int ch, juce::int64 a, juce::int64 b, double lo, double hi)
        {
            juce::IIRFilter f1, f2;
            f1.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, lo));
            f2.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, hi));
            int crossings = 0;
            float prev = 0.0f;
            for (auto i = a - 2400; i < b; ++i)
            {
                const float v = f2.processSingleSampleRaw (f1.processSingleSampleRaw (y.getSample (ch, (int) i)));
                if (i >= a && prev <= 0.0f && v > 0.0f) ++crossings;
                prev = v;
            }
            return crossings * sr / (double) (b - a);
        };
        int moveFails = 0;
        auto expect = [&] (bool ok, const juce::String& what) { std::cout << (ok ? "  ok    " : "  FAIL  ") << what << "\n"; if (! ok) ++moveFails; };
        auto with = [&] (std::function<void (DropModel&)> setup)
        {
            DropModel m = model;
            m.music = tones;
            m.zoneStart = 8.0; m.zoneEnd = 16.0; m.inBeats = 8.0;
            setup (m);
            return renderDrop (m, nullptr, 1);
        };
        const auto seam = (juce::int64) (16.0 * spbT), beat = (juce::int64) spbT;
        std::cout << "transition moves:\n";

        {   // Bass Swap: the old low end goes before the seam, the rest is untouched
            auto r = with ([] (DropModel& m) { Move mv = defaultMove (MoveType::BassSwap); mv.mode = 0; m.moves = { mv }; });
            const auto y = full (*r);
            const double lowBefore = band (tones->audio, seam - beat / 4, seam - 200, 0, 90), lowAfter = band (y, seam - beat / 4, seam - 200, 0, 90);
            const double midBefore = band (tones->audio, seam - beat / 4, seam - 200, 300, 0), midAfter = band (y, seam - beat / 4, seam - 200, 300, 0);
            expect (lowBefore - lowAfter > 15.0 && std::abs (midBefore - midAfter) < 0.5,
                    "Bass Swap removes the old low end before the seam (" + juce::String (lowBefore - lowAfter, 1) + " dB) and leaves the rest ("
                    + juce::String (midAfter - midBefore, 2) + " dB)");
            auto r2 = with ([] (DropModel& m) { Move mv = defaultMove (MoveType::BassSwap); mv.mode = 1; m.moves = { mv }; });
            const auto y2 = full (*r2);
            const double heldBack = band (tones->audio, seam + beat / 4, seam + beat - 400, 0, 90) - band (y2, seam + beat / 4, seam + beat - 400, 0, 90);
            const double back = std::abs (band (tones->audio, seam + 2 * beat, seam + 3 * beat, 0, 90) - band (y2, seam + 2 * beat, seam + 3 * beat, 0, 90));
            expect (heldBack > 15.0 && back < 0.5, "Late New Bass holds the new low end back for a beat (" + juce::String (heldBack, 1) + " dB), then it's back ("
                    + juce::String (back, 2) + " dB off)");
        }
        {   // Filter Handoff: dark before the seam, thin after it, back to normal by the end of IN
            auto r = with ([] (DropModel& m) { m.moves = { defaultMove (MoveType::FilterHandoff) }; });
            const auto y = full (*r);
            const double topCut = band (tones->audio, seam - beat / 2, seam - 200, 2000, 0) - band (y, seam - beat / 2, seam - 200, 2000, 0);
            const double lowCut = band (tones->audio, seam + 200, seam + beat / 2, 0, 90) - band (y, seam + 200, seam + beat / 2, 0, 90);
            const double atEnd = std::abs (band (tones->audio, seam + 7 * beat, seam + 8 * beat - 2000, 0, 0) - band (y, seam + 7 * beat, seam + 8 * beat - 2000, 0, 0));
            expect (topCut > 10.0 && lowCut > 10.0 && atEnd < 1.0, "Filter Handoff: low-pass before the seam (top " + juce::String (topCut, 1) + " dB down), high-pass after it (low end "
                    + juce::String (lowCut, 1) + " dB down), open again by the end of IN");
        }
        {   // Stop-Time keep lows: the rest goes, the low end stays
            auto r = with ([] (DropModel& m) { m.moves = { defaultMove (MoveType::StopTime) }; });
            const auto y = full (*r);
            const double hiCut = band (tones->audio, seam - beat, seam - 400, 300, 0) - band (y, seam - beat, seam - 400, 300, 0);
            const double lowKept = std::abs (band (tones->audio, seam - beat, seam - 400, 0, 90) - band (y, seam - beat, seam - 400, 0, 90));
            expect (hiCut > 20.0 && lowKept < 1.0, "Stop-Time (Keep Lows) cuts everything else by " + juce::String (hiCut, 1) + " dB, low end within 1 dB");
        }
        {   // Echo Out: the music stops a beat before the seam, the echoes carry on after it
            auto r = with ([] (DropModel& m) { m.moves = { defaultMove (MoveType::EchoOut) }; });
            const auto music = r->copyOf (RenderResult::Layer::music, 0, r->length);
            const auto fxl = r->copyOf (RenderResult::Layer::fx, 0, r->length);
            const double dry = band (music, seam - beat + 800, seam - 200, 0, 0), echoBefore = band (fxl, seam - beat + 800, seam - 200, 0, 0);
            const double echoAfter = band (fxl, seam + beat / 2, seam + 2 * beat, 0, 0);
            expect (dry < -60.0 && echoBefore > -30.0 && echoAfter > -40.0,
                    "Echo Out stops the music (" + juce::String (dry, 0) + " dB) and its echoes ring past the seam (" + juce::String (echoAfter, 1) + " dB)");
        }
        {   // Downlifter (sub): a falling pitch after the seam
            auto r = with ([] (DropModel& m) { Move mv = defaultMove (MoveType::Downlifter); mv.mode = 1; m.moves = { mv }; });
            const auto fxl = r->copyOf (RenderResult::Layer::fx, 0, r->length);
            const double f1 = pitchOf (fxl, 0, seam + 2400, seam + beat, 20, 400), f2 = pitchOf (fxl, 0, seam + 4 * beat, seam + 5 * beat, 20, 400);
            expect (f1 > 1.5 * f2 && f2 > 15.0, "Downlifter (Sub Drop) falls in pitch after the seam (" + juce::String (f1, 0) + " Hz -> " + juce::String (f2, 0) + " Hz)");
        }
        {   // Reverse In: the new section's first beat, backwards, right before the seam
            auto r = with ([] (DropModel& m) { Move mv = defaultMove (MoveType::ReverseIn); mv.mode = 0; m.moves = { mv }; });
            const auto fxl = r->copyOf (RenderResult::Layer::fx, 0, r->length);
            double num = 0.0, da = 0.0, db = 0.0;
            for (juce::int64 i = beat / 2; i < beat - 100; ++i)
            {
                const double a = fxl.getSample (0, (int) (seam - beat + i)), b = tones->audio.getSample (0, (int) (seam + beat - 1 - i));
                num += a * b; da += a * a; db += b * b;
            }
            const double corr = num / std::sqrt (da * db + 1.0e-12);
            expect (corr > 0.9, "Reverse In plays the next beat backwards into the seam (correlation " + juce::String (corr, 3) + ")");
        }
        {   // Half-Time keeps the pitch, Tape Slow-Down drops it an octave
            auto r = with ([] (DropModel& m) { m.moves = { defaultMove (MoveType::HalfTime) }; });
            auto r2 = with ([] (DropModel& m) { Move mv = defaultMove (MoveType::HalfTime); mv.mode = 2; m.moves = { mv }; });
            const auto y = full (*r), y2 = full (*r2);
            const double fHalf = pitchOf (y, 0, seam - 3 * beat, seam - beat, 300, 700), fTape = pitchOf (y2, 0, seam - 2 * beat, seam - beat / 2, 150, 700);
            expect (std::abs (fHalf - 440.0) < 15.0 && std::abs (fTape - 220.0) < 15.0,
                    "Half-Time keeps the pitch (" + juce::String (fHalf, 0) + " Hz), Tape Slow-Down drops an octave (" + juce::String (fTape, 0) + " Hz)");
        }
        {   // Drum Fill: hits on the 1/16 grid in the last two beats
            auto r = with ([] (DropModel& m) { m.moves = { defaultMove (MoveType::DrumFill) }; });
            const auto fxl = r->copyOf (RenderResult::Layer::fx, 0, r->length);
            int onGrid = 0;
            for (int k = 0; k < 8; ++k)
            {
                const auto p = seam - 2 * beat + k * beat / 4;
                onGrid += std::abs (fxl.getSample (0, (int) (p + 30))) + std::abs (fxl.getSample (0, (int) (p + 60))) > 1.0e-3f ? 1 : 0;
            }
            expect (onGrid >= 7, "Drum Fill plays on the 1/16 grid through the last two beats (" + juce::String (onGrid) + "/8 steps)");
        }
        if (moveFails > 0) { std::cout << "FAIL: transition moves\n"; failures += moveFails; }
    }

    // ---- TRANSITION TEMPLATES: every one renders cleanly; VARIATION keeps the moves
    {
        int tFails = 0;
        const double spbT = sr * 60.0 / bpm;
        for (auto& t : transitionTemplates())
        {
            DropModel m = model;
            m.zoneEnd = 20.0;   // seam at bar 6, with audio either side
            m.zoneStart = juce::jmax (0.0, m.zoneEnd - t.outBars * 4.0);
            m.inBeats = t.inBars * 4.0;
            m.kind = t.kind;
            m.moves = t.moves;
            bool needsIn = false;
            for (auto& mv : t.moves) needsIn |= usesInPart (mv);
            auto r = renderDrop (m, analysis, 1);
            const auto y = full (*r);
            const bool clean = checkBuffer (y, "template " + t.name);
            const double outDiff = rmsDiff (y, clip->audio, (juce::int64) (m.zoneStart * spbT), (juce::int64) (m.zoneEnd * spbT) - 100);
            const bool ok = clean && outDiff > 0.003 && (! needsIn || t.inBars > 0) && t.description.isNotEmpty();
            if (! ok) { std::cout << "  template " << t.name << ": clean " << (int) clean << " change " << outDiff << " needsIn " << (int) needsIn << "\n"; ++tFails; }
        }
        // every genre has an Up, a Down and a Switch
        for (auto& genre : transitionGenres())
        {
            bool kinds[3] {};
            for (auto& t : transitionTemplates()) if (t.genre == genre) kinds[(int) t.kind] = true;
            if (! (kinds[0] && kinds[1] && kinds[2])) { std::cout << "  genre " << genre << " is missing a kind\n"; ++tFails; }
        }
        for (auto& t : transitionTemplates())
            if (! transitionGenres().contains (t.genre)) { std::cout << "  template " << t.name << " has an unlisted genre\n"; ++tFails; }
        // variation: same types, locked moves untouched, something changed
        juce::Random rng (5);
        auto base = transitionTemplates().front().moves;
        base[0].locked = true;
        const auto varied = varyMoves (base, rng);
        bool sameTypes = varied.size() == base.size(), changed = false;
        for (size_t i = 0; sameTypes && i < base.size(); ++i)
        {
            sameTypes = varied[i].type == base[i].type;
            changed |= ! (varied[i] == base[i]);
        }
        const bool lockedKept = varied[0] == base[0];
        std::cout << transitionTemplates().size() << " transition templates rendered: " << tFails << " problems; variation keeps types "
                  << (sameTypes ? "yes" : "NO") << ", keeps locked " << (lockedKept ? "yes" : "NO") << "\n";
        if (tFails > 0 || ! sameTypes || ! changed || ! lockedKept) { std::cout << "FAIL: transition templates\n"; failures += juce::jmax (1, tFails); }
    }

    // ---- SONG B: tempo detection, then switching into a second song in time and in tune
    {
        int bFails = 0;
        auto expectB = [&] (bool ok, const juce::String& what) { std::cout << (ok ? "  ok    " : "  FAIL  ") << what << "\n"; if (! ok) ++bFails; };
        std::cout << "song B:\n";
        for (double tb : { 97.0, 130.0, 150.0 })
        {
            const auto beat = makeBeat (sr, tb, 8);
            const double est = estimateTempo (beat, sr);
            expectB (std::abs (est - tb) < 0.5, "tempo of a " + juce::String (tb, 0) + " BPM beat: " + juce::String (est, 2));
        }
        // A: the test beat at 130; B: a 150 BPM beat with a steady 440 Hz tone, 9 dB quieter
        auto songB = std::make_shared<ClipData>();
        songB->sampleRate = sr;
        songB->audio = makeBeat (sr, 150.0, 8, false);
        for (int i = 0; i < songB->audio.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                songB->audio.addSample (ch, i, 0.15f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / sr));
        songB->audio.applyGain (juce::Decibels::decibelsToGain (-9.0f));
        DropModel m = model;   // zone 16..28: the seam at beat 28 (bar 8)
        m.moves = { defaultMove (MoveType::Gap) };
        m.songB.clip = songB;
        m.songB.bpm = 150.0;
        m.songB.atTransition = m.transitionId;
        ZoneCache cache;
        auto r = renderDrop (m, analysis, 1, &cache);
        const double spbA = m.samplesPerBeat (sr);
        const auto seam = (juce::int64) std::llround (28.0 * spbA);
        const auto expectLen = seam + (juce::int64) std::llround (songB->audio.getNumSamples() * 150.0 / 130.0);
        expectB (r->played != nullptr && std::abs ((double) (r->length - expectLen)) < 0.02 * spbA,
                 "the song switches into B at the seam, stretched to the song's tempo (" + juce::String ((double) r->length / spbA, 2) + " beats long)");
        expectB (r->changed.size() == 1 && r->changed[0].first == (juce::int64) std::llround (16.0 * spbA) && r->changed[0].second == r->length,
                 "SYNC TO SESSION plays the render from the transition to the end of song B (and the DAW's audio before it)");
        // B in time: its beat (now at 130) shows in the output's tempo after the seam
        {
            juce::AudioBuffer<float> after (2, (int) juce::jmin<juce::int64> (r->length - seam - 2000, (juce::int64) (24 * spbA)));
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < after.getNumSamples(); ++i) after.setSample (ch, i, r->mixAt (ch, seam + 2000 + i));
            const double est = estimateTempo (after, sr);
            expectB (std::abs (est - 130.0) < 1.0, "B plays at the song's tempo after the seam (" + juce::String (est, 2) + " BPM)");
            // the 440 Hz tone keeps its pitch through the stretch
            juce::IIRFilter f1, f2;
            f1.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 300.0));
            f2.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 700.0));
            int cross = 0; float prev = 0.0f;
            const int a0 = 4800, a1 = juce::jmin (after.getNumSamples(), a0 + (int) sr);
            for (int i = 0; i < a1; ++i)
            {
                const float v = f2.processSingleSampleRaw (f1.processSingleSampleRaw (after.getSample (0, i)));
                if (i >= a0 && prev <= 0.0f && v > 0.0f) ++cross;
                prev = v;
            }
            const double hz = cross * sr / (a1 - a0);
            expectB (std::abs (hz - 440.0) < 8.0, "B keeps its pitch when stretched (" + juce::String (hz, 1) + " Hz)");
        }
        // loudness matched to the song's
        {
            auto rmsAt = [&] (juce::int64 from, juce::int64 to)
            {
                double acc = 0.0;
                for (auto i = from; i < to; ++i) acc += 0.5 * (juce::square ((double) r->mixAt (0, i)) + juce::square ((double) r->mixAt (1, i)));
                return 10.0 * std::log10 (acc / juce::jmax<double> (1.0, (double) (to - from)) + 1.0e-12);
            };
            const double before = rmsAt (seam - (juce::int64) (12 * spbA), seam - (juce::int64) (4 * spbA));   // before the build zone's end
            const double afterDb = rmsAt (seam + (juce::int64) (4 * spbA), seam + (juce::int64) (12 * spbA));
            expectB (std::abs (before - afterDb) < 0.5, "B comes in at the song's loudness (" + juce::String (afterDb - before, 1) + " dB)");
        }
        // key shift +2 semitones
        {
            DropModel k = m;
            k.songB.semitones = 2;
            auto rk = renderDrop (k, analysis, 1, &cache);
            juce::IIRFilter f1, f2;
            f1.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 300.0));
            f2.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 700.0));
            int cross = 0; float prev = 0.0f;
            const auto a0 = seam + 9600, a1 = a0 + (juce::int64) sr;
            for (auto i = seam + 2000; i < a1; ++i)
            {
                const float v = f2.processSingleSampleRaw (f1.processSingleSampleRaw (rk->mixAt (0, i)));
                if (i >= a0 && prev <= 0.0f && v > 0.0f) ++cross;
                prev = v;
            }
            const double hz = cross * sr / (double) (a1 - a0);
            expectB (std::abs (hz - 493.9) < 8.0, "key shift +2 st puts B's tone at " + juce::String (hz, 1) + " Hz (want 494)");
            // the cache gives what a fresh render does
            auto fresh = renderDrop (k, analysis, 1);
            bool same = fresh->length == rk->length;
            for (juce::int64 i = 0; same && i < rk->length; i += 7) same = fresh->mixAt (0, i) == rk->mixAt (0, i);
            expectB (same, "song B from the cache = a fresh render");
        }
        // no click where the songs meet (smooth pads either side)
        {
            auto padA = std::make_shared<ClipData>(), padB = std::make_shared<ClipData>();
            padA->sampleRate = padB->sampleRate = sr;
            padA->audio.setSize (2, clip->audio.getNumSamples());
            padB->audio.setSize (2, clip->audio.getNumSamples());
            for (int i = 0; i < padA->audio.getNumSamples(); ++i)
                for (int ch = 0; ch < 2; ++ch)
                {
                    padA->audio.setSample (ch, i, 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / sr));
                    padB->audio.setSample (ch, i, 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 330.0 * i / sr + 1.0));
                }
            DropModel c = model;
            c.music = padA;
            c.moves = { defaultMove (MoveType::Filter) };
            c.songB.clip = padB;
            c.songB.atTransition = c.transitionId;
            for (int blend : { 0, 1 })
            {
                c.songB.blend = blend;
                c.songB.startBeat = blend == 1 ? 8.0 : 0.0;
                auto rc = renderDrop (c, nullptr, 1);
                int edges = 0;
                for (int ch = 0; ch < 2; ++ch)
                    for (auto i = seam - 20000; i < seam + 20000; ++i)
                    {
                        const double d = std::abs (rc->mixAt (ch, i) - 3.0 * rc->mixAt (ch, i - 1) + 3.0 * rc->mixAt (ch, i - 2) - rc->mixAt (ch, i - 3));
                        if (d > 0.02) { ++edges; i += 32; }
                    }
                expectB (edges == 0, juce::String (blend == 0 ? "cut" : "blend") + " into B: no clicks at the seam (" + juce::String (edges) + " hard edges)");
            }
        }
        if (bFails > 0) { std::cout << "FAIL: song B\n"; failures += bFails; }
    }

    // ---- SECTION MAP: a synthetic song with known parts
    {
        const double spbS = sr * 60.0 / bpm, bar = 4.0 * spbS;
        struct Part { int bars; int kind; };   // 0 intro pad, 1 verse, 2 build, 3 drop, 4 break, 5 outro
        const std::vector<Part> parts { { 8, 0 }, { 8, 1 }, { 4, 2 }, { 8, 3 }, { 4, 4 }, { 8, 3 }, { 4, 5 } };
        int totalBars = 0;
        for (auto& p : parts) totalBars += p.bars;
        juce::AudioBuffer<float> song (2, (int) (totalBars * bar));
        song.clear();
        const auto drumsLoop = makeBeat (sr, bpm, 1, false);   // one bar of drums
        const auto snare = synthSnare (sr);
        const auto hat = synthHat (sr, false);
        juce::Random rng (7);
        int barIndex = 0;
        for (auto& p : parts)
        {
            for (int k = 0; k < p.bars; ++k, ++barIndex)
            {
                const int b0 = (int) (barIndex * bar), len = (int) bar;
                const double prog = (k + 0.5) / p.bars;
                for (int i = 0; i < len && b0 + i < song.getNumSamples(); ++i)
                {
                    const double t = (b0 + i) / sr, two = juce::MathConstants<double>::twoPi;
                    // chords: intro/verse/drop on Am, the break on F
                    const double root = p.kind == 4 ? 174.61 : 220.0;
                    double pad = std::sin (two * root * t) + std::sin (two * root * 1.2 * t) + std::sin (two * root * 1.5 * t);
                    double l = 0.0;
                    switch (p.kind)
                    {
                        case 0: l = 0.03 * pad; break;
                        case 1: l = 0.05 * pad + 0.55 * drumsLoop.getSample (0, i % drumsLoop.getNumSamples()); break;
                        case 2:   // a build: the kick drops out, hats and a noise riser climb
                        {
                            const int hatPos = i % (int) (spbS / 2);
                            l = 0.05 * pad + (hatPos < hat.getNumSamples() ? 0.35 * hat.getSample (0, hatPos) : 0.0)
                              + (0.03 + 0.2 * prog) * (rng.nextFloat() * 2.0f - 1.0f);
                            break;
                        }
                        case 3:
                        {
                            const double saw = 2.0 * std::fmod (440.0 * t, 1.0) - 1.0;
                            l = 0.06 * pad + 0.9 * drumsLoop.getSample (0, i % drumsLoop.getNumSamples())
                              + 0.25 * std::sin (two * 55.0 * t) + 0.06 * saw;
                            break;
                        }
                        case 4: l = 0.035 * pad; break;
                        case 5: l = 0.03 * pad * (1.0 - 0.7 * (double) i / len); break;
                        default: break;
                    }
                    song.setSample (0, b0 + i, (float) l);
                    song.setSample (1, b0 + i, (float) l);
                }
                if (p.kind == 2)   // snare roll speeding up through the build
                {
                    const int hits = 4 << juce::jmin (2, k);
                    for (int h = 0; h < hits; ++h)
                    {
                        const int pos = b0 + (int) (h * bar / hits);
                        for (int ch = 0; ch < 2; ++ch)
                            for (int i = 0; i < snare.getNumSamples() && pos + i < song.getNumSamples(); ++i)
                                song.addSample (ch, pos + i, snare.getSample (ch, i) * 0.3f);
                    }
                }
            }
        }
        auto an = analyseDrums (song, sr, spbS, 4.0, 0.55f, 0.55f, 0.55f);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto secs = detectSections (song, sr, spbS, 4.0, &an);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        juce::String got, labels;
        for (auto& sct : secs)
        {
            got << (int) std::round (sct.start / 4.0) << " ";
            labels << sectionLabelNames()[(int) sct.label] << "(" << juce::String (sct.energyDb, 1) << "dB," << juce::String (sct.density, 0) << ") ";
        }
        std::cout << "section map (" << juce::String (ms, 0) << " ms): bars " << got << "| " << labels << "\n";
        const std::vector<int> want { 0, 8, 16, 20, 28, 32, 40 };
        const std::vector<SectionLabel> wantLabels { SectionLabel::Intro, SectionLabel::Verse, SectionLabel::Build, SectionLabel::Drop,
                                                     SectionLabel::Break, SectionLabel::Drop, SectionLabel::Outro };
        bool ok = secs.size() == want.size();
        for (size_t i = 0; ok && i < secs.size(); ++i)
            ok = (int) std::round (secs[i].start / 4.0) == want[i] && secs[i].label == wantLabels[i];
        if (! ok) { std::cout << "FAIL: section map (want bars 0 8 16 20 28 32 40 | INTRO VERSE BUILD DROP BREAK DROP OUTRO)\n"; ++failures; }
        // suggested transitions follow the energy
        if (ok && (suggestTransitionKind (secs[2], secs[3]) != TransitionKind::Up || suggestTransitionKind (secs[3], secs[4]) != TransitionKind::Down))
        { std::cout << "FAIL: suggested transition kinds\n"; ++failures; }
        // the same song without the drum analysis still finds the parts
        const auto secs2 = detectSections (song, sr, spbS, 4.0, nullptr);
        juce::String got2;
        for (auto& sct : secs2) got2 << (int) std::round (sct.start / 4.0) << " ";
        std::cout << "  without drum hits: bars " << got2 << "\n";
        if (secs2.size() < 6) { std::cout << "FAIL: section map without drums\n"; ++failures; }
        // tiny clips: one part
        juce::AudioBuffer<float> tiny (2, (int) (2 * bar));
        tiny.clear();
        if (detectSections (tiny, sr, spbS, 4.0, nullptr).size() != 1) { std::cout << "FAIL: section map of a 2-bar clip\n"; ++failures; }
    }

    // ---- lengths in seconds: the same length whatever the tempo
    {
        for (double tempo : { 130.0, 90.0 })
        {
            DropModel m = model;
            m.bpm = tempo;
            Move t = defaultMove (MoveType::TapeStop);
            t.inSeconds = true;
            t.seconds = 1.0f;
            m.moves = { t };
            auto r = renderDrop (m, analysis, 1);
            juce::int64 first = -1;
            for (juce::int64 p = r->zoneStart; p < r->zoneEnd && first < 0; ++p)
                if (std::abs (r->mixAt (0, p) - clip->audio.getSample (0, (int) p)) > 1.0e-4f) first = p;
            const double secs = (double) (r->zoneEnd - first) / sr;
            std::cout << "tape stop set to 1.0 s at " << tempo << " bpm lasts " << juce::String (secs, 3) << " s\n";
            if (std::abs (secs - 1.0) > 0.01) { std::cout << "FAIL: seconds length at " << tempo << " bpm\n"; ++failures; }
            const auto reg = moveRegion (t, m.zoneEnd - m.zoneStart, m.beatsPerBar(), tempo);
            if (std::abs (-reg.first * 60.0 / tempo - 1.0) > 1.0e-6) { std::cout << "FAIL: timeline region in seconds\n"; ++failures; }
        }
        Move imp = defaultMove (MoveType::Impact);
        imp.inSeconds = true;
        imp.seconds = 3.0f;
        if (std::abs (afterDropTailBeats (imp, 4.0, 120.0) - 6.0) > 1.0e-6) { std::cout << "FAIL: impact tail in seconds\n"; ++failures; }
        Move chop = defaultMove (MoveType::Chops);
        chop.inSeconds = true;   // rates ignore seconds
        if (std::abs (moveLengthBeats (chop, 4.0, 120.0) - divisionToBeats (chop.division, 4.0)) > 1.0e-9) { std::cout << "FAIL: rate moves must stay musical\n"; ++failures; }
        std::cout << "labels: " << moveLengthText (imp, true) << " / " << imp.stackLabel() << "\n";
    }

    failures += livePadTests (sr);

    // ---- state round trip of moves
    {
        auto moves = factoryPresets()[3].moves;
        Move pat = defaultMove (MoveType::Chops);
        pat.patternOn = true;
        pat.pattern = 0x4949u;
        moves.push_back (pat);
        Move secs = defaultMove (MoveType::Riser);
        secs.inSeconds = true;
        secs.seconds = 1.5f;
        moves.push_back (secs);
        auto back = movesFromTree (movesToTree (moves));
        if (back.size() != moves.size()) { std::cout << "FAIL moves round trip\n"; ++failures; }
        for (size_t i = 0; i < juce::jmin (back.size(), moves.size()); ++i)
            if (! (back[i] == moves[i])) { std::cout << "FAIL move " << i << " round trip\n"; ++failures; }
    }

    // ---- a DAW tempo track: the song's tempo changes part-way (148 -> 136 BPM)
    {
        auto near = [] (double a, double b, double tol) { return std::abs (a - b) <= tol; };
        int fails = 0;
        auto fail = [&] (const juce::String& what) { std::cout << "FAIL: tempo map: " << what << "\n"; ++fails; };

        // the maths
        const std::vector<TempoChange> ch { { 400.0, 136.0 } };
        if (! near (tempoSecondsAt (148.0, ch, 400.0), 400.0 * 60.0 / 148.0, 1.0e-9)) fail ("seconds before the change");
        if (! near (tempoSecondsAt (148.0, ch, 420.0), 400.0 * 60.0 / 148.0 + 20.0 * 60.0 / 136.0, 1.0e-9)) fail ("seconds after the change");
        for (double b : { 0.0, 13.7, 399.9, 400.0, 400.1, 777.25 })
            if (! near (tempoBeatAtSeconds (148.0, ch, tempoSecondsAt (148.0, ch, b)), b, 1.0e-9)) fail ("beat <-> seconds round trip at " + juce::String (b));

        // where the change lies between two audio blocks (Cubase tells the tempo at each block's start)
        for (double x : { 401.0, 401.37 })
        {
            const double blockSec = 512.0 / 48000.0;
            double p = 399.0, found = -1.0;
            for (int k = 0; k < 400 && found < 0.0; ++k)
            {
                const double bpm0 = p < x ? 148.0 : 136.0;
                // integrate the block
                double next;
                const double atOld = p + blockSec * bpm0 / 60.0;
                if (p < x && atOld > x) next = x + (blockSec - (x - p) * 60.0 / 148.0) * 136.0 / 60.0;
                else next = atOld;
                const double bpm1 = next < x ? 148.0 : 136.0;
                if (bpm1 != bpm0) found = tempoChangePoint (p, next, bpm0, bpm1, blockSec);
                p = next;
            }
            const double tol = x == 401.0 ? 1.0e-9 : 2.0e-3;
            if (! near (found, x, tol)) fail ("change point " + juce::String (x) + " found at " + juce::String (found, 5));
        }

        // learning from playback
        double bpm = 136.0;   // what an older build saved after playing past the change
        std::vector<TempoChange> map;
        TempoLearner l;
        l.start (0.0, 148.0);
        l.progress (200.0, 148.0);
        l.change (400.0, 136.0);
        l.progress (500.0, 136.0);
        l.end (500.5);
        if (! mergeTempoPass (bpm, map, l.current(), 600.0) || bpm != 148.0 || map != ch)
            fail ("playing through the change: " + juce::String (bpm) + " + " + juce::String ((int) map.size()) + " change(s)");
        if (mergeTempoPass (bpm, map, l.current(), 600.0)) fail ("hearing it again changed the map");
        TempoPass p; p.from = 300.0; p.to = 350.0; p.startBpm = 148.0;
        if (mergeTempoPass (bpm, map, p, 600.0)) fail ("a stretch before the change changed the map");
        p.from = 420.0; p.to = 450.0; p.startBpm = 134.0;   // the second tempo was edited, played from bar 106
        mergeTempoPass (bpm, map, p, 600.0);
        if (! (map.size() == 2 && map[1].beat == 420.0 && map[1].bpm == 134.0)) fail ("a stretch after the change");
        p.from = 380.0; p.to = 450.0; p.startBpm = 148.0; p.changes = { { 400.0, 134.0 } };
        mergeTempoPass (bpm, map, p, 600.0);
        if (! (bpm == 148.0 && map.size() == 1 && map[0].beat == 400.0 && map[0].bpm == 134.0)) fail ("playing through the edited change");
        if (! mergeTempoPoint (bpm, map, 410.0, 140.0) || map[0].bpm != 140.0) fail ("stopped inside the second part");
        if (mergeTempoPoint (bpm, map, 400.05, 148.0)) fail ("stopped right on the change");
        {
            // Cubase reports a change a little after it happens: a pass read just past the change
            // still says the old tempo. The change stays (it flipped out and back with each play).
            double b2 = 148.0; std::vector<TempoChange> m2 { { 468.0, 124.0 } };
            TempoPass q; q.from = 400.0; q.to = 468.2; q.startBpm = 148.0;
            if (mergeTempoPass (b2, m2, q, 700.0) || ! (m2.size() == 1 && m2[0].beat == 468.0 && m2[0].bpm == 124.0))
                fail ("a pass read just past a change dropped it");
            q.to = 470.0;   // well past it at the old tempo: the change is gone (moved or deleted)
            if (! mergeTempoPass (b2, m2, q, 700.0) || ! m2.empty()) fail ("a pass well past a deleted change kept it");
            m2 = { { 468.0, 124.0 } };
            q.to = 468.5; q.changes = { { 468.2, 130.0 } };   // the second tempo edited: the pass's change wins
            mergeTempoPass (b2, m2, q, 700.0);
            if (! (m2.size() == 1 && m2[0].beat == 468.2 && m2[0].bpm == 130.0)) fail ("a pass hearing an edited change near the end");
        }
        // A song whose map has no change (yet) heard at another tempo mid-song: that tempo from
        // there on, not the whole song's (it may have a change before it that wasn't heard yet;
        // the whole song's tempo flipping with each play was the result). Where the DAW's
        // position in samples says its tempo is that one from its start, it's the whole song's.
        double flat = 130.0; std::vector<TempoChange> none;
        p.from = 100.0; p.to = 200.0; p.startBpm = 150.0; p.changes.clear();
        if (! mergeTempoPass (flat, none, p, 600.0) || flat != 130.0 || none.size() != 1 || none[0].beat != 100.0 || none[0].bpm != 150.0)
            fail ("a song with no known change, heard at another tempo mid-song: " + juce::String (flat) + " + " + juce::String ((int) none.size()));
        flat = 130.0; none.clear();
        p.sameFromStart = true;
        if (! mergeTempoPass (flat, none, p, 600.0) || flat != 150.0 || ! none.empty()) fail ("a song with one tempo, changed in the DAW");
        p.sameFromStart = false;
        // the tempo change taken out in the DAW: what it says from its start replaces the map up to there
        {
            double b2 = 148.0; std::vector<TempoChange> two { { 400.0, 124.0 } };
            TempoPass q; q.from = 450.0; q.to = 470.0; q.startBpm = 148.0; q.sameFromStart = true;
            if (! mergeTempoPass (b2, two, q, 600.0) || b2 != 148.0 || ! two.empty()) fail ("a tempo change taken out in the DAW (played past it)");
            two = { { 400.0, 124.0 } };
            if (! mergeTempoPoint (b2, two, 460.0, 148.0, true) || b2 != 148.0 || ! two.empty()) fail ("a tempo change taken out in the DAW (stopped past it)");
            // stopped mid-song with no change known, at another tempo: from there on
            double b3 = 124.0; std::vector<TempoChange> none3;
            if (! mergeTempoPoint (b3, none3, 120.0, 148.0) || b3 != 124.0 || none3.size() != 1 || none3[0].beat != 120.0)
                fail ("stopped mid-song at another tempo: " + juce::String (b3) + " + " + juce::String ((int) none3.size()));
            if (! mergeTempoPoint (b3, none3, 0.0, 148.0) || b3 != 148.0) fail ("stopped at the start at another tempo");
        }

        // a song recorded with that tempo track: 8 bars at 148 then 8 bars at 136
        const auto a = makeBeat (sr, 148.0, 8), b = makeBeat (sr, 136.0, 8);
        auto song = std::make_shared<ClipData>();
        song->sampleRate = sr;
        song->audio.setSize (2, a.getNumSamples() + b.getNumSamples());
        for (int c = 0; c < 2; ++c)
        {
            song->audio.copyFrom (c, 0, a, c, 0, a.getNumSamples());
            song->audio.copyFrom (c, a.getNumSamples(), b, c, 0, b.getNumSamples());
        }
        DropModel m;
        m.music = song;
        m.bpm = 148.0;
        m.tempoChanges = { { 32.0, 136.0 } };
        if (! near (m.clipLengthBeats(), 64.0, 0.01)) fail ("clip length " + juce::String (m.clipLengthBeats(), 3) + " beats");
        if (! near (m.beatToSample (32.0, sr), (double) (int) (sr * 60.0 / 148.0 * 32.0), 2.0)) fail ("bar 9 isn't where the 136 part starts");

        // the analysis keeps to the changing grid: the snares stay on beats 2 and 4 in both parts
        auto an = std::make_shared<DrumAnalysis> (analyseDrums (song->audio, sr, m.samplesPerBeat (sr), 4.0, 0.55f, 0.55f, 0.55f, &m.tempoChanges));
        an->key = detectKey (song->audio, sr);
        int onBack = 0, late = 0;
        for (auto pos : an->snare.onsets)
        {
            const double beat = m.sampleToBeat ((double) pos, sr);
            if (beat > 32.0) ++late;
            const double frac = beat - 2.0 * std::floor (beat / 2.0);
            if (std::abs (frac - 1.0) < 0.12) ++onBack;
        }
        if (late < 8 || onBack < (int) an->snare.onsets.size() * 3 / 4)
            fail ("snares off the grid after the change (" + juce::String (onBack) + "/" + juce::String ((int) an->snare.onsets.size()) + ")");
        const auto secs = detectSections (song->audio, sr, m.samplesPerBeat (sr), 4.0, an.get(), &m.tempoChanges);
        if (secs.empty() || ! near (secs.back().end, m.clipLengthBeats(), 1.0e-6)) fail ("section map doesn't reach the end");

        // transitions after and across the change land on the bars they're set to
        for (auto zone : { std::make_pair (40.0, 56.0), std::make_pair (24.0, 40.0) })
        {
            DropModel z = m;
            z.zoneStart = zone.first;
            z.zoneEnd = zone.second;
            z.inBeats = 4.0;
            z.moves = factoryPresets().front().moves;
            auto r = renderDrop (z, an, 1);
            const juce::String what = "zone " + juce::String (zone.first) + "-" + juce::String (zone.second);
            if (! checkBuffer (full (*r), "tempo change " + what)) ++fails;
            if (std::abs ((double) r->zoneStart - z.beatToSample (zone.first, sr)) > 1.0 || std::abs ((double) r->zoneEnd - z.beatToSample (zone.second, sr)) > 1.0)
                fail (what + " rendered at the wrong place (" + juce::String (r->zoneStart) + " / " + juce::String (z.beatToSample (zone.first, sr), 0) + ")");
            if (! near (r->beatOf ((double) r->zoneEnd), zone.second, 1.0e-3)) fail (what + ": the result's grid");
            const auto out = full (*r);
            double before = 0.0;
            for (int c = 0; c < 2; ++c)
                for (juce::int64 i = 0; i < r->zoneStart - 64; ++i)
                    before = juce::jmax (before, (double) std::abs (out.getSample (c, (int) i) - song->audio.getSample (c, (int) i)));
            if (before > 1.0e-6) fail (what + " touched the audio before it");
            if (maxBeatJump (*r, song->audio) > 6.0) fail (what + " jumps in level");
        }
        std::cout << "tempo track (148 > 136): " << (fails == 0 ? "ok" : "FAILED") << " (snares on the grid "
                  << onBack << "/" << an->snare.onsets.size() << ", " << secs.size() << " sections)\n";
        failures += fails;
    }

    // ---- FOLLOW MIX: a patched copy of the song re-renders only the transitions it touched
    {
        int fails = 0;
        auto fail = [&] (const juce::String& what) { std::cout << "FAIL: follow mix: " << what << "\n"; ++fails; };
        auto base = std::make_shared<ClipData>();
        base->sampleRate = sr;
        base->audio = makeBeat (sr, bpm, 32);
        base->lineage = newClipLineage();
        DropModel m = model;
        m.music = base;
        m.zoneStart = 96.0;   // bars 25-28
        m.zoneEnd = 112.0;
        auto an = std::make_shared<DrumAnalysis> (analyseDrums (base->audio, sr, m.samplesPerBeat (sr), 4.0, 0.55f, 0.55f, 0.55f));
        ZoneCache cache;
        auto r1 = renderDrop (m, an, 1, &cache);
        const size_t entries = cache.entries.size();

        auto patched = [&] (const ClipPtr& from, double beat0, double beat1)
        {
            auto c = std::make_shared<ClipData> (*from);
            c->version = from->version + 1;
            const auto a = (juce::int64) m.beatToSample (beat0, sr), b = (juce::int64) m.beatToSample (beat1, sr);
            for (int ch = 0; ch < 2; ++ch)
                for (auto i = a; i < b; ++i) c->audio.setSample (ch, (int) i, c->audio.getSample (ch, (int) i) * 0.5f);
            c->patches.push_back ({ c->version, a, b });
            return c;
        };
        // the mix changed in bars 1-2: far from the transition
        auto c1 = patched (base, 0.0, 8.0);
        if (! c1->sameRangeAs (*base, (juce::int64) m.beatToSample (90.0, sr), (juce::int64) m.beatToSample (120.0, sr))
            || c1->sameRangeAs (*base, 0, 1000))
            fail ("which parts changed");
        m.music = c1;
        auto r2 = renderDrop (m, an, 2, &cache);
        if (cache.entries.size() != entries) fail ("a transition the change didn't touch was rendered again");
        bool sameZone = true, newOutside = true;
        for (auto i = r1->zoneStart; i < r1->zoneEnd && sameZone; i += 7)
            sameZone = r1->mixAt (0, i) == r2->mixAt (0, i);
        for (int i = 1000; i < 20000 && newOutside; i += 7)
            newOutside = std::abs (r2->mixAt (0, i) - c1->audio.getSample (0, i)) < 1.0e-7f;
        if (! sameZone || ! newOutside) fail ("the updated song doesn't play the new bars around the reused transition");
        // ...and in the transition's bars: it's rendered again
        auto c2 = patched (c1, 100.0, 104.0);
        m.music = c2;
        auto r3 = renderDrop (m, an, 3, &cache);
        if (cache.entries.size() != entries + 1) fail ("a transition whose bars changed wasn't rendered again");
        if (! c2->sameRangeAs (*base, (juce::int64) m.beatToSample (40.0, sr), (juce::int64) m.beatToSample (60.0, sr))
            || c2->sameRangeAs (*base, 0, 1000) || c2->sameRangeAs (*c1, (juce::int64) m.beatToSample (101.0, sr), (juce::int64) m.beatToSample (102.0, sr)))
            fail ("which parts changed, two updates on");
        if (! checkBuffer (full (*r3), "follow mix render")) ++fails;
        std::cout << "follow mix (patched song, render reuse): " << (fails == 0 ? "ok" : "FAILED") << "\n";
        failures += fails;
    }

    // ---- formatting
    std::cout << "bar pos 32 beats -> " << formatBarPosition (32.0, model) << ", 16 beats long -> " << formatLength (16.0, 4.0) << "\n";
    if (formatBarPosition (32.0, model) != "9.1.1") { std::cout << "FAIL bar format\n"; ++failures; }
    if (formatLength (48.00002, 4.0) != "12 BARS" || formatLength (47.99998, 4.0) != "12 BARS" || formatLength (6.0, 4.0) != "1 BAR 2 BEATS")
    { std::cout << "FAIL length format: " << formatLength (48.00002, 4.0) << " / " << formatLength (6.0, 4.0) << "\n"; ++failures; }

    // ---- typing a position (IN AT / DROP AT): what you type reads back as what's shown
    {
        int fails = 0;
        DropModel pm;
        struct Case { int num, den, first, clipStart; };
        for (const auto& c : { Case { 4, 4, 1, 1 }, Case { 4, 4, 0, 0 }, Case { 4, 4, 1, 9 }, Case { 6, 8, 1, 1 }, Case { 7, 8, 0, 3 }, Case { 3, 4, 1, 1 } })
        {
            pm.tsNum = c.num; pm.tsDen = c.den; pm.firstBar = c.first; pm.clipStartBar = c.clipStart;
            for (double b = 0.0; b < 200.0; b += 0.25)
            {
                double back = -1.0;
                const auto shown = formatBarPosition (b, pm);
                if (! parseBarPosition (shown, pm, back) || std::abs (back - b) > 1.0e-9)
                {
                    if (fails++ < 5) std::cout << "  " << c.num << "/" << c.den << " from bar " << c.first << ": " << b << " -> " << shown << " -> " << back << "\n";
                }
            }
        }
        pm.tsNum = 4; pm.tsDen = 4; pm.firstBar = 0; pm.clipStartBar = 0;
        double v = -1.0;
        if (! parseBarPosition ("139.3", pm, v) || std::abs (v - (139 * 4 + 2)) > 1.0e-9) { std::cout << "  139.3 -> " << v << "\n"; ++fails; }
        if (! parseBarPosition (" 140 ", pm, v) || std::abs (v - 560.0) > 1.0e-9) { std::cout << "  140 -> " << v << "\n"; ++fails; }
        if (! parseBarPosition ("139:3:2", pm, v) || std::abs (v - (139 * 4 + 2.25)) > 1.0e-9) { std::cout << "  139:3:2 -> " << v << "\n"; ++fails; }
        for (const char* bad : { "", "abc", "139.5", "139.0", "139.3.5", "1.2.3.4", "13-9", "139.-3" })
            if (parseBarPosition (bad, pm, v)) { std::cout << "  accepted \"" << bad << "\"\n"; ++fails; }
        std::cout << "typed bar positions: " << (fails == 0 ? "ok" : "FAILED") << "\n";
        failures += fails;
    }

    // ---- FOLLOW MIX lining up: the offset found in what comes in, and how it's said
    {
        int fails = 0;
        const double lsr = 48000.0;
        const int len = (int) (8.0 * lsr), n = (int) (1.6 * lsr);
        juce::AudioBuffer<float> songBuf (2, len);
        juce::Random rr (5);
        for (int i = 0; i < len; ++i)
        {
            const double ph = std::fmod (i / (lsr * 0.4), 1.0);   // a hit every 0.4 s, each its own level, plus noise
            const float hit = ph < 0.15 ? (float) std::sin (ph * 300.0) * (float) (1.0 - ph / 0.15) : 0.0f;
            const float lvl = 0.3f + 0.6f * (float) std::abs (std::sin (std::floor (i / (lsr * 0.4)) * 1.7));
            songBuf.setSample (0, i, lvl * hit + 0.05f * (rr.nextFloat() - 0.5f));
            songBuf.setSample (1, i, 0.8f * lvl * hit + 0.05f * (rr.nextFloat() - 0.5f));
        }
        const float* songCh[2] = { songBuf.getReadPointer (0), songBuf.getReadPointer (1) };
        for (const int lag : { 0, 19456, -7000, 100, -3 })
        {
            const juce::int64 at = 3 * (juce::int64) lsr;   // heard: what the song has 'lag' samples later
            const float* heardCh[2] = { songBuf.getReadPointer (0, (int) (at + lag)), songBuf.getReadPointer (1, (int) (at + lag)) };
            const auto curve = lagCurve (heardCh, 2, n, songCh, 2, len, at, 48000);
            int bi = 0;
            for (int i = 1; i < curve.size(); ++i) if (curve.c[(size_t) i] > curve.c[(size_t) bi]) bi = i;
            const auto fine = refineLag (heardCh, 2, n, songCh, 2, len, at, curve.lagOf (bi), curve.step + 4);
            if (fine.first != lag || fine.second < 0.999)
            {
                std::cout << "  lag " << lag << ": found " << fine.first << " (" << fine.second << "), coarse " << curve.lagOf (bi) << "\n";
                ++fails;
            }
        }
        if (describeOffset (1.0, 0.405) != "1 beat (405 ms)" || describeOffset (-0.5, -0.2027) != "half a beat (203 ms)"
            || describeOffset (0.02, 0.0021) != "2 ms" || describeOffset (2.3, 0.93) != "2.3 beats (930 ms)")
        {
            std::cout << "  " << describeOffset (1.0, 0.405) << " / " << describeOffset (-0.5, -0.2027) << " / "
                      << describeOffset (0.02, 0.0021) << " / " << describeOffset (2.3, 0.93) << "\n";
            ++fails;
        }
        std::cout << "follow mix lag finding: " << (fails == 0 ? "ok" : "FAILED") << "\n";
        failures += fails;
    }

    // ---- a tempo change, as different DAWs tell it block by block
    {
        int fails = 0;
        auto fail = [&] (const juce::String& what) { std::cout << "FAIL: tempo change heard: " << what << "\n"; ++fails; };
        const double rate = 48000.0, x = 466.0;   // 148 > 136 on bar 117's first beat
        // 'lag' blocks: the DAW tells the new tempo that many blocks after its position started
        // moving at it. Returns the changes heard (as hearTempo tells them) and the first guess.
        auto hear = [&] (int block, int lag, bool stopEarly, double& firstGuess)
        {
            std::vector<TempoChange> told;
            TempoChangeRefiner ref;
            const double secs = block / rate;
            double p = x - 3.0, lastP = p, lastBpm = 148.0;
            std::vector<double> starts;
            ref.start (p, 148.0);
            firstGuess = -1.0;
            while (p < x + 3.0)
            {
                // the transport runs at the real tempo (148 before x, 136 after)
                const double atOld = p + secs * 148.0 / 60.0;
                if (p >= x) p += secs * 136.0 / 60.0;
                else if (atOld > x) p = x + (secs - (x - p) * 60.0 / 148.0) * 136.0 / 60.0;
                else p = atOld;
                starts.push_back (p);
                const double toldAt = starts.size() > (size_t) lag ? starts[starts.size() - 1 - (size_t) lag] : x - 3.0;
                const double bpm = toldAt >= x ? 136.0 : 148.0;
                const double found = bpm != lastBpm ? tempoChangePoint (lastP, p, lastBpm, bpm, secs) : -1.0;
                if (found >= 0.0 && firstGuess < 0.0) firstGuess = found;
                if (const auto c = ref.next (p, bpm, secs, found); c.valid()) told.push_back ({ c.beat, c.bpm });
                lastP = p;
                lastBpm = bpm;
                if (stopEarly && found >= 0.0) break;
            }
            if (const auto c = ref.flush(); c.valid()) told.push_back ({ c.beat, c.bpm });
            return told;
        };
        for (int block : { 64, 512, 1024 })
            for (int lag : { 0, 1, 4 })
            {
                double guess = 0.0;
                const auto told = hear (block, lag, false, guess);
                const juce::String what = juce::String (block) + "-sample blocks, the tempo told " + juce::String (lag) + " block(s) late";
                if (told.size() != 1 || std::abs (told[0].beat - x) > 1.0e-4 || told[0].bpm != 136.0)
                    fail (what + ": " + juce::String ((int) told.size()) + " change(s), at " + (told.empty() ? juce::String ("-") : juce::String (told[0].beat, 5))
                          + " (first guess " + juce::String (guess, 4) + ")");
                if (block == 1024 && lag == 4 && std::abs (guess - x) < 0.1)
                    fail ("the case this is about: two blocks alone should put it a 1/16 late (" + juce::String (guess, 4) + ")");
            }
        // Cubase: past the change its position runs on at the old tempo, it tells the new tempo a
        // 1/16 late, and a 1/16 after that it puts its position right (a jump back of 0.02 beats).
        // Measured from well before the change, it's where it really is.
        for (int block : { 64, 256, 512, 1024 })
        {
            TempoChangeRefiner ref;
            const double secs = block / rate, k = x + 0.25;
            std::vector<TempoChange> told;
            double t = 0.0, lastP = x - 4.0, lastBpm = 148.0, guess = -1.0;
            const double t0 = 0.0, tx = (x - (x - 4.0)) * 60.0 / 148.0;     // seconds: start, the real change
            const double tk = tx + 0.25 * 60.0 / 148.0;                      // where it's told
            auto truePos = [&] (double s) { return s < tx ? x - 4.0 + s * 148.0 / 60.0 : x + (s - tx) * 136.0 / 60.0; };
            ref.start (lastP, 148.0);
            juce::ignoreUnused (t0);
            bool snapped = false;
            while (t < tx + 3.0)
            {
                t += secs;
                double p, bpm;
                if (t < tx) { p = truePos (t); bpm = 148.0; }
                else if (t < tk) { p = x + (t - tx) * 148.0 / 60.0; bpm = 148.0; }   // runs on at the old tempo
                else
                {
                    p = k + (t - tk) * 136.0 / 60.0;
                    if (snapped || p >= k + 0.25) { p = truePos (t); snapped = true; }   // put right
                    bpm = 136.0;
                }
                const double found = bpm != lastBpm ? tempoChangePoint (lastP, p, lastBpm, bpm, secs) : -1.0;
                if (found >= 0.0 && guess < 0.0) guess = found;
                if (const auto c = ref.next (p, bpm, secs, found); c.valid()) told.push_back ({ c.beat, c.bpm });
                lastP = p;
                lastBpm = bpm;
            }
            if (const auto c = ref.flush(); c.valid()) told.push_back ({ c.beat, c.bpm });
            if (told.size() != 1 || std::abs (told[0].beat - x) > 1.0e-3 || told[0].bpm != 136.0)
                fail ("Cubase-like, " + juce::String (block) + "-sample blocks: " + juce::String ((int) told.size()) + " change(s), at "
                      + (told.empty() ? juce::String ("-") : juce::String (told[0].beat, 5)) + " (first guess " + juce::String (guess, 4) + ")");
        }
        // stopped right at the change: what was heard so far is told, where it was first put
        {
            double guess = 0.0;
            const auto told = hear (1024, 0, true, guess);
            if (told.size() != 1 || std::abs (told[0].beat - x) > 1.0e-3) fail ("stopped at the change");
        }
        // a ramp (a new tempo every block): every step is told, in order, none lost
        {
            TempoChangeRefiner ref;
            const double secs = 512.0 / rate;
            double p = 100.0, bpm = 140.0;
            ref.start (p, bpm);
            std::vector<TempoChange> told;
            for (int k = 0; k < 60; ++k)
            {
                const double nb = k < 20 ? 140.0 - k : 120.0;
                const double np = p + secs * bpm / 60.0;   // (the block ran at the tempo it was told)
                const double found = nb != bpm ? tempoChangePoint (p, np, bpm, nb, secs) : -1.0;
                if (const auto c = ref.next (np, nb, secs, found); c.valid()) told.push_back ({ c.beat, c.bpm });
                p = np;
                bpm = nb;
            }
            if (const auto c = ref.flush(); c.valid()) told.push_back ({ c.beat, c.bpm });
            if (told.size() != 20 || told.back().bpm != 120.0 || told.front().bpm != 139.0)
                fail ("a ramp: " + juce::String ((int) told.size()) + " steps told");
        }
        std::cout << "tempo change heard (DAWs that tell it late): " << (fails == 0 ? "ok" : "FAILED") << "\n";
        failures += fails;
    }

    // ---- FOLLOW MIX: what this mix moves between plays on its own; the parts taken from a play
    {
        int fails = 0;
        auto fail = [&] (const juce::String& what) { std::cout << "FAIL: mix wobble: " << what << "\n"; ++fails; };
        WobbleLearner w;
        BandChange c;
        c.meanDb = 0.5; c.maxDb = 2.0; c.lowMaxDb = 1.5;
        if (! w.changed (c, false, false) || w.changed (c, true, false)) fail ("before learning: BandChange's own limits");
        // a mix that wobbles about 0.35 / 1.5 / 1.0 dB between plays
        juce::Random rnd (5);
        for (int i = 0; i < 40; ++i)
        {
            BandChange s;
            s.meanDb = 0.2 + 0.3 * rnd.nextDouble();
            s.maxDb = 0.8 + 1.4 * rnd.nextDouble();
            s.lowMaxDb = 0.3 + 1.4 * rnd.nextDouble();
            w.add (s);
        }
        const auto l = w.limits (false, false);
        if (l.meanDb < 0.9 || l.meanDb > 1.2 || l.maxDb < 4.0 || l.maxDb > 5.0 || l.lowDb < 3.0 || l.lowDb > 3.6)
            fail ("learned limits " + juce::String (l.meanDb, 2) + " / " + juce::String (l.maxDb, 2) + " / " + juce::String (l.lowDb, 2));
        if (w.changed (c, false, false)) fail ("its own wobble judged a change");
        BandChange real;   // a 1.5 dB change on a whole bar
        real.meanDb = 1.5; real.maxDb = 2.0; real.lowMaxDb = 1.5;
        if (! w.changed (real, true, false)) fail ("a real change of 1.5 dB missed");
        BandChange muted;  // a part muted: one band drops a lot
        muted.meanDb = 0.6; muted.maxDb = 9.0; muted.lowMaxDb = 1.0;
        if (! w.changed (muted, true, false)) fail ("a muted part missed");
        const auto warm = w.limits (true, true);
        if (std::abs (warm.meanDb - 2.0 * w.limits (true, false).meanDb) > 1.0e-9) fail ("just after a start: twice the limits");
        // the whole mix changed (a master EQ): real changes everywhere don't teach it to ignore the next one
        {
            const auto lBefore = w.limits (true, false);
            const int n0 = w.count();
            int taken = 0;
            for (int i = 0; i < 60; ++i) { BandChange s; s.meanDb = 2.5; s.maxDb = 6.0; s.lowMaxDb = 4.0; taken += w.add (s) ? 1 : 0; }
            if (taken != 0 || w.count() != n0 || std::abs (w.limits (true, false).meanDb - lBefore.meanDb) > 1.0e-9)
                fail ("a change to the whole mix was learned as wobble (" + juce::String (taken) + " taken)");
        }
        // a mix that really wobbles a lot raises its limits a step at a time, up to a cap, so a
        // part muted is still heard
        WobbleLearner wild;
        for (int i = 0; i < 200; ++i)
        {
            BandChange s;
            s.meanDb = 1.1 + 0.4 * (i % 5) / 4.0;
            s.maxDb = 4.0 + 1.5 * (i % 3);
            s.lowMaxDb = 5.0 + (i % 4);
            wild.add (s);
        }
        const auto lw = wild.limits (true, false);
        if (lw.meanDb < 1.9 || lw.meanDb > 2.0 || lw.maxDb > 8.0 || lw.lowDb > 12.0)
            fail ("a wildly wobbling mix: limits " + juce::String (lw.meanDb, 2) + " / " + juce::String (lw.maxDb, 2) + " / " + juce::String (lw.lowDb, 2));
        WobbleLearner back;
        back.fromText (w.toText());
        const auto lb = back.limits (false, false);
        if (back.count() != w.count() || std::abs (lb.meanDb - l.meanDb) > 0.02 || std::abs (lb.maxDb - l.maxDb) > 0.02)
            fail ("saved and read back: " + juce::String (back.count()) + " comparisons");
        for (int i = 0; i < 100; ++i) { BandChange s; s.meanDb = 0.1; s.maxDb = 0.5; s.lowMaxDb = 0.5; w.add (s); }
        if (w.count() != WobbleLearner::window || w.limits (true, false).meanDb != 0.8) fail ("only the last comparisons count");

        Spans sp;
        addSpan (sp, 100, 200);
        addSpan (sp, 300, 400);
        addSpan (sp, 150, 320);   // joins them
        addSpan (sp, 500, 600);
        if (sp != Spans { { 100, 400 }, { 500, 600 } }) fail ("spans don't join");
        if (spanOverlap (sp, 350, 550) != 100) fail ("span overlap");
        if (movedSpans (sp, -150, 420) != Spans { { 0, 250 }, { 350, 420 } }) fail ("moved spans");
        if (movedSpans (sp, 0, 10000, 2.0) != Spans { { 200, 800 }, { 1000, 1200 } }) fail ("scaled spans");
        if (spansFromText (spansToText (sp)) != sp || spansFromText ("junk;5:x;7:9") != Spans { { 7, 9 } }) fail ("spans as text");
        std::cout << "mix wobble and parts from a play: " << (fails == 0 ? "ok" : "FAILED") << "\n";
        failures += fails;
    }

    // ---- an Impact and a Sub Boom on a loud song with a vocal, set to sit under the vocal: the music
    //      ducks for them, the vocal's zone dips about 1 dB at most (not the several dB that ducked the
    //      first line of a verse), the hits are there (fitting them in the room the song left lost them),
    //      and their volume holds steady (following every peak of the song sounded like static)
    {
        auto loud = std::make_shared<ClipData>();
        loud->audio.makeCopyOf (clip->audio);
        loud->sampleRate = sr;
        loud->name = "loud beat";
        {   // (a vocal on it: a buzzy voice around 200 Hz, in syllables)
            const float pk0 = loud->audio.getMagnitude (0, loud->audio.getNumSamples());
            double ph = 0.0;
            for (int i = 0; i < loud->audio.getNumSamples(); ++i)
            {
                const double t = i / sr, tau = juce::MathConstants<double>::twoPi;
                ph += tau * (200.0 + 40.0 * std::sin (tau * 0.7 * t) + 6.0 * std::sin (tau * 5.5 * t)) / sr;
                double v = 0.0;
                for (int k = 1; k <= 20; ++k) v += std::sin (k * ph) / k;
                const float x = (float) (0.35 * pk0 * v * std::sqrt (juce::jmax (0.0, std::sin (tau * 2.3 * t))));
                for (int ch = 0; ch < 2; ++ch) loud->audio.addSample (ch, i, x);
            }
        }
        const float pk = loud->audio.getMagnitude (0, loud->audio.getNumSamples());
        // (a loud master: pushed 8 dB into a brick wall at -0.3 dBTP)
        loud->audio.applyGain (juce::Decibels::decibelsToGain (8.0f) / juce::jmax (1.0e-6f, pk));
        truePeakLimit (loud->audio, 0, loud->audio.getNumSamples(), sr, juce::Decibels::decibelsToGain (-0.3f));
        struct Out { double songDb, zoneDb, restDb, hits, wobble; float tpMix, tpSong; };
        auto renderWith = [&] (bool keep)
        {
            DropModel m = model;
            m.music = loud;
            Move imp = defaultMove (MoveType::Impact);
            imp.knob = 1.0f;
            imp.keepSong = keep;
            Move boom = defaultMove (MoveType::Boom);
            boom.knob = 1.0f;
            boom.keepSong = keep;
            m.moves = { imp, boom };
            auto r = renderDrop (m, analysis, 1);
            const juce::int64 a = r->zoneEnd + 64, b = juce::jmin<juce::int64> (r->zoneEnd + (juce::int64) (1.0 * m.samplesPerBeat (sr)), loud->audio.getNumSamples());
            // the vocal's zone (the middle of the stereo picture, 150 Hz to 7 kHz) and the rest of the song
            auto zoneOf = [&] (const juce::AudioBuffer<float>& x)
            {
                juce::AudioBuffer<float> mid (1, x.getNumSamples()), z (2, x.getNumSamples());
                mid.clear();
                mid.addFrom (0, 0, x, 0, 0, x.getNumSamples(), 0.5f);
                mid.addFrom (0, 0, x, 1, 0, x.getNumSamples(), 0.5f);
                const auto below = zeroPhaseLowpassed (zeroPhaseLowpassed (mid, sr, 120.0), sr, 120.0), upTo = zeroPhaseLowpassed (mid, sr, 7000.0);
                for (int ch = 0; ch < 2; ++ch)
                {
                    z.copyFrom (ch, 0, upTo, 0, 0, x.getNumSamples());
                    z.addFrom (ch, 0, below, 0, 0, x.getNumSamples(), -1.0f);
                }
                return z;
            };
            auto energy = [] (const juce::AudioBuffer<float>& x, const juce::AudioBuffer<float>* less)
            {
                double e = 0.0;
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < x.getNumSamples(); ++i)
                    {
                        const double v = x.getSample (ch, i) - (less != nullptr ? less->getSample (ch, i) : 0.0f);
                        e += v * v;
                    }
                return juce::jmax (1.0e-12, e);
            };
            juce::AudioBuffer<float> inSong (2, (int) (b - a));
            for (int ch = 0; ch < 2; ++ch) inSong.copyFrom (ch, 0, loud->audio, ch, (int) a, (int) (b - a));
            const auto outSong = r->copyOf (RenderResult::Layer::music, a, b);
            const auto inZone = zoneOf (inSong), outZone = zoneOf (outSong);
            double hits = 0.0;
            for (int i = 0; i < outSong.getNumSamples(); ++i)
                for (int ch = 0; ch < 2; ++ch)
                    hits += std::abs (r->sampleAt (RenderResult::Layer::fx, ch, a + i));
            const double songDb = 10.0 * std::log10 (energy (outSong, nullptr) / energy (inSong, nullptr)),
                         zoneDb = 10.0 * std::log10 (energy (outZone, nullptr) / energy (inZone, nullptr)),
                         restDb = 10.0 * std::log10 (energy (outSong, &outZone) / energy (inSong, &inZone));
            const auto mixAfter = r->copyOf (RenderResult::Layer::mix, a, b);
            // how much the hits' level jumps from one 5 ms to the next (dB, on average)
            double wobble = 0.0;
            {
                const auto fxAfter = r->copyOf (RenderResult::Layer::fx, a, b);
                const int fr = (int) (0.005 * sr);
                double prev = 0.0, sumJump = 0.0;
                int count = 0;
                for (int f0 = 0; f0 + fr <= fxAfter.getNumSamples(); f0 += fr)
                {
                    double e = 0.0;
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = f0; i < f0 + fr; ++i) e += (double) fxAfter.getSample (ch, i) * fxAfter.getSample (ch, i);
                    const double db = 10.0 * std::log10 (e / (2 * fr) + 1.0e-12);
                    if (f0 > 0 && db > -60.0) { sumJump += std::abs (db - prev); ++count; }
                    prev = db;
                }
                wobble = count > 0 ? sumJump / count : 0.0;
            }
            juce::AudioBuffer<float> songAfter (2, (int) (b - a));
            for (int ch = 0; ch < 2; ++ch) songAfter.copyFrom (ch, 0, loud->audio, ch, (int) a, (int) (b - a));
            return Out { songDb, zoneDb, restDb, hits / (double) (b - a), wobble,
                         measureTruePeak (mixAfter, 0, mixAfter.getNumSamples(), sr), measureTruePeak (songAfter, 0, songAfter.getNumSamples(), sr) };
        };
        const auto usual = renderWith (false), keep = renderWith (true);
        const float allowed = juce::jmax (juce::Decibels::decibelsToGain (-1.0f), keep.tpSong) * 1.01f;
        std::cout << "impact + sub boom on a loud song: the vocal's zone under them " << juce::String (usual.zoneDb, 2) << " dB as usual, "
                  << juce::String (keep.zoneDb, 2) << " dB with Keep the Song at Full Volume (the rest of the song " << juce::String (keep.restDb, 2) << " dB, "
                  << juce::String (usual.restDb, 2) << " as usual); hits " << juce::String (keep.hits, 4)
                  << " average (" << juce::String (usual.hits, 4) << " as usual), their level jumps " << juce::String (keep.wobble, 2) << " dB per 5 ms ("
                  << juce::String (usual.wobble, 2) << " as usual), true peak " << juce::String (juce::Decibels::gainToDecibels (keep.tpMix), 2)
                  << " dB, the song's own " << juce::String (juce::Decibels::gainToDecibels (keep.tpSong), 2) << " dB\n";
        if (usual.zoneDb > -3.0 || keep.zoneDb < -1.6 || keep.restDb > -4.0 || keep.hits < 0.4 * usual.hits
            || keep.wobble > usual.wobble + 0.5 || keep.tpMix > allowed)
        {
            std::cout << "FAIL: Keep the Song at Full Volume under the hits after the drop\n";
            ++failures;
        }
        Move k = defaultMove (MoveType::Impact);
        k.keepSong = true;
        const auto back = Move::fromTree (k.toTree());
        if (! (back == k) || ! back.keepSong || back.stackLabel().indexOf ("Song on Top") < 0 || back == defaultMove (MoveType::Impact))
        {
            std::cout << "FAIL: Keep the Song at Full Volume isn't saved (or shown)\n";
            ++failures;
        }
    }

    // ---- Song Savant (the Grabber Audio Cloud): on a made-up computer
    failures += songSavantTests();

    std::cout << (failures == 0 ? "ALL TESTS PASSED" : "FAILURES: " + juce::String (failures)) << "\n";
    return failures == 0 ? 0 : 1;
}
