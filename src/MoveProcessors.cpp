#include "MoveProcessors.h"
#include "DrumDetector.h"
#include "SoundDesign.h"
#include <juce_dsp/juce_dsp.h>
#include <signalsmith-stretch/signalsmith-stretch.h>
#include <complex>
#include <map>

namespace km
{

using Buffer = juce::AudioBuffer<float>;
static constexpr double twoPi = juce::MathConstants<double>::twoPi;

double stutterSpanBeats (float knob, double bpb) { return bpb * std::pow (2.0, -2.0 + 4.0 * (double) knob); }
double filterCutoff (float knob)                 { return 20.0 * std::pow (1000.0, (double) knob); }

namespace
{
    //==========================================================================
    // helpers
    inline float readInterp (const float* d, int n, double pos)
    {
        if (pos <= 0.0) return d[0] * (float) juce::jmax (0.0, 1.0 + pos);
        const int i = (int) pos;
        if (i >= n - 1) return i == n - 1 ? d[n - 1] : 0.0f;
        const float f = (float) (pos - i);
        // 4-point Hermite
        const float xm1 = d[juce::jmax (0, i - 1)], x0 = d[i], x1 = d[i + 1], x2 = d[juce::jmin (n - 1, i + 2)];
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }

    int toSamples (double beats, const MoveContext& c) { return (int) std::llround (beats * c.samplesPerBeat); }

    /** A move's own length (from its settings), unless the timeline gave it a slice to fill. */
    double regionLen (double natural, const MoveContext& c) { return c.lengthOverride >= 0.0 ? c.lengthOverride : natural; }

    /** Linear crossfade from 'before' to 'after' in [start, start+len). */
    void crossfadeInto (Buffer& target, const Buffer& before, int start, int len)
    {
        len = juce::jmin (len, target.getNumSamples() - start);
        for (int c = 0; c < target.getNumChannels(); ++c)
        {
            auto* t = target.getWritePointer (c);
            auto* b = before.getReadPointer (c);
            for (int i = 0; i < len; ++i)
            {
                const float a = (float) i / (float) len;
                t[start + i] = b[start + i] * (1.0f - a) + t[start + i] * a;
            }
        }
    }

    /** Adds a one-shot into dest at 'pos', with a playback rate and gain, cut to maxLen with a short fade. */
    void addHit (Buffer& dest, const Buffer& hit, int pos, float gain, double rate, int maxLen, float pan = 0.0f)
    {
        if (pos >= dest.getNumSamples() || hit.getNumSamples() == 0) return;
        const int hitLen = (int) (hit.getNumSamples() / rate);
        int len = juce::jmin (hitLen, maxLen, dest.getNumSamples() - pos);
        if (len <= 0) return;
        const int fade = juce::jmin (len / 3, 96);
        const float gl = gain * juce::jmin (1.0f, 1.0f - pan), gr = gain * juce::jmin (1.0f, 1.0f + pan);
        for (int c = 0; c < dest.getNumChannels(); ++c)
        {
            auto* d = dest.getWritePointer (c);
            auto* s = hit.getReadPointer (juce::jmin (c, hit.getNumChannels() - 1));
            const float g = c == 0 ? gl : gr;
            for (int i = 0; i < len; ++i)
            {
                if (pos + i < 0) continue;
                float v = readInterp (s, hit.getNumSamples(), i * rate) * g;
                if (i >= len - fade) v *= (float) (len - i) / (float) fade;
                d[pos + i] += v;
            }
        }
    }

    double curve (double t, double p) { return std::pow (juce::jlimit (0.0, 1.0, t), p); }

    //==========================================================================
    /** Classic two-tap delay-line pitch shifter (time preserving). */
    struct PitchShifter
    {
        void prepare (double sr, double windowSeconds = 0.05)
        {
            window = juce::jmax (256, (int) (sr * windowSeconds));
            size = window * 2 + 8;
            buf.assign ((size_t) size, 0.0f);
            write = 0;
            phase = 0.5;
        }
        int latency() const { return window / 2; }

        float process (float x, double ratio)
        {
            buf[(size_t) write] = x;
            phase += (1.0 - ratio) / window;
            phase -= std::floor (phase);
            const double p2 = std::fmod (phase + 0.5, 1.0);
            const float w1 = (float) std::pow (std::sin (juce::MathConstants<double>::pi * phase), 2.0);
            const float w2 = 1.0f - w1;
            const float y = tap (phase * window) * w1 + tap (p2 * window) * w2;
            write = (write + 1) % size;
            return y;
        }

    private:
        float tap (double delay) const
        {
            double rp = write - delay;
            while (rp < 0) rp += size;
            const int i0 = (int) rp;
            const float f = (float) (rp - i0);
            const float a = buf[(size_t) (i0 % size)], b = buf[(size_t) ((i0 + 1) % size)];
            return a + (b - a) * f;
        }
        std::vector<float> buf;
        int window = 2048, size = 4104, write = 0;
        double phase = 0.5;
    };

    //==========================================================================
    /** Studio-quality pitch shift (Signalsmith Stretch, spectral), following a per-sample
        semitone curve. Latency is compensated, so the output stays sample-aligned. */
    template <typename SemiFn>
    void pitchShiftHQ (Buffer& b, double sr, SemiFn semisAt)
    {
        const int n = b.getNumSamples(), numCh = b.getNumChannels();
        if (n < 64) return;
        signalsmith::stretch::SignalsmithStretch<float> st;
        st.presetDefault (numCh, (float) sr);
        const int inLat = st.inputLatency(), outLat = st.outputLatency();

        // the input runs on past the end as a mirror image of its last moments, so the analysis
        // window never sees silence (no dip before the drop) and we never need flush() (whose
        // hand-over from the normal output left a small step one interval before the end)
        const int pad = inLat + outLat;
        Buffer in (numCh, n + pad), out (numCh, n + outLat);
        out.clear();
        for (int ch = 0; ch < numCh; ++ch)
        {
            in.copyFrom (ch, 0, b, ch, 0, n);
            auto* d = in.getWritePointer (ch);
            for (int k = 0; k < pad; ++k)
                d[n + k] = d[juce::jmax (0, n - 1 - (k % n))];
        }

        std::vector<float*> ip ((size_t) numCh), op ((size_t) numCh);
        auto point = [numCh] (Buffer& buf, int offset, std::vector<float*>& v)
        {
            for (int ch = 0; ch < numCh; ++ch) v[(size_t) ch] = buf.getWritePointer (ch) + offset;
        };

        // prime so that the processing time starts at the first input sample
        st.setTransposeSemitones ((float) semisAt (0));
        point (in, 0, ip);
        st.seek (ip.data(), inLat, 1.0);

        const int block = 256;
        int inPos = inLat, outPos = 0;
        while (outPos < n + outLat)
        {
            if (juce::Thread::currentThreadShouldExit()) return;   // closing: this render is thrown away
            const int len = juce::jmin (block, n + outLat - outPos);
            st.setTransposeSemitones ((float) semisAt (juce::jlimit (0, n - 1, outPos)));
            point (in, inPos, ip);
            point (out, outPos, op);
            st.process (ip.data(), len, op.data(), len);
            inPos += len;
            outPos += len;
        }

        // output has outputLatency() samples of pre-roll
        for (int ch = 0; ch < numCh; ++ch)
            b.copyFrom (ch, 0, out, ch, outLat, n);
    }

    //==========================================================================
    /** 8-line feedback delay network reverb used by Atmos (and its shimmer). */
    class FdnReverb
    {
    public:
        struct Settings
        {
            double rt60 = 4.0, scale = 1.0, damping = 0.3, predelayMs = 20.0, modDepth = 0.3, shimmer = 0.0, diffusion = 0.65;
        };

        void prepare (double sampleRate, const Settings& st)
        {
            sr = sampleRate; s = st;
            static const double baseMs[8] = { 29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.7, 73.1 };
            for (int i = 0; i < 8; ++i)
            {
                len[i] = juce::jmax (16, (int) (baseMs[i] * s.scale * sr / 1000.0));
                lines[i].assign ((size_t) (len[i] + 64), 0.0f);
                pos[i] = 0;
                gain[i] = (float) std::pow (10.0, -3.0 * len[i] / (s.rt60 * sr));
                lp[i] = 0.0f;
                lfoPhase[i] = i * 0.71;
            }
            static const double apMs[4] = { 4.7, 3.6, 12.7, 9.3 };
            for (int ch = 0; ch < 2; ++ch)
                for (int k = 0; k < 4; ++k)
                {
                    apLen[ch][k] = juce::jmax (8, (int) (apMs[k] * (1.0 + 0.07 * ch) * sr / 1000.0));
                    ap[ch][k].assign ((size_t) apLen[ch][k], 0.0f);
                    apPos[ch][k] = 0;
                }
            preLen = juce::jmax (1, (int) (s.predelayMs * sr / 1000.0));
            pre[0].assign ((size_t) preLen, 0.0f); pre[1].assign ((size_t) preLen, 0.0f); prePos = 0;
            shifter.prepare (sr, 0.08);
            shimmerState = 0.0f;
            hp[0] = hp[1] = 0.0f;
        }

        void process (float inL, float inR, float& outL, float& outR)
        {
            // pre-delay
            const float pl = pre[0][(size_t) prePos], pr = pre[1][(size_t) prePos];
            pre[0][(size_t) prePos] = inL; pre[1][(size_t) prePos] = inR;
            prePos = (prePos + 1) % preLen;

            float x[2] = { pl, pr };
            for (int ch = 0; ch < 2; ++ch)
                for (int k = 0; k < 4; ++k)
                {
                    auto& b = ap[ch][k];
                    const float d = b[(size_t) apPos[ch][k]];
                    const float g = (float) s.diffusion;
                    const float v = x[ch] + g * d;
                    b[(size_t) apPos[ch][k]] = v;
                    x[ch] = d - g * v;
                    apPos[ch][k] = (apPos[ch][k] + 1) % apLen[ch][k];
                }

            float o[8];
            for (int i = 0; i < 8; ++i)
            {
                lfoPhase[i] += (0.13 + 0.05 * i) / sr;
                if (lfoPhase[i] > 1.0) lfoPhase[i] -= 1.0;
                const double mod = s.modDepth * 12.0 * (1.0 + std::sin (twoPi * lfoPhase[i]));
                double rp = pos[i] - len[i] - mod;
                const int sz = (int) lines[i].size();
                while (rp < 0) rp += sz;
                const int i0 = (int) rp;
                const float f = (float) (rp - i0);
                const float a = lines[i][(size_t) (i0 % sz)], b = lines[i][(size_t) ((i0 + 1) % sz)];
                float v = a + (b - a) * f;
                lp[i] = v * (1.0f - (float) s.damping) + lp[i] * (float) s.damping;
                o[i] = lp[i] * gain[i];
            }

            // fast Hadamard
            for (int h = 1; h < 8; h <<= 1)
                for (int i = 0; i < 8; i += h * 2)
                    for (int j = i; j < i + h; ++j)
                    {
                        const float a = o[j], b = o[j + h];
                        o[j] = a + b; o[j + h] = a - b;
                    }
            const float norm = 0.35355339f;

            float shimmerIn = 0.0f;
            if (s.shimmer > 0.0)
            {
                shimmerState = shifter.process ((o[0] + o[3]) * norm, 2.0);
                shimmerIn = shimmerState * (float) s.shimmer;
            }

            for (int i = 0; i < 8; ++i)
            {
                const float in = (i & 1) ? x[1] : x[0];
                const int sz = (int) lines[i].size();
                lines[i][(size_t) pos[i]] = o[i] * norm + in * 0.5f + shimmerIn * ((i & 2) ? 0.6f : -0.6f);
                pos[i] = (pos[i] + 1) % sz;
            }

            float l = 0, r = 0;
            for (int i = 0; i < 8; ++i)
            {
                l += o[i] * ((i % 2) ? -1.0f : 1.0f);
                r += o[i] * ((i / 2) % 2 ? -1.0f : 1.0f);
            }
            // gentle high-pass to keep the wash out of the sub range
            const float hpCoef = 0.995f;
            const float yl = l - hp[0]; hp[0] = l * (1.0f - hpCoef) + hp[0] * hpCoef;
            const float yr = r - hp[1]; hp[1] = r * (1.0f - hpCoef) + hp[1] * hpCoef;
            outL = yl * 0.25f; outR = yr * 0.25f;
        }

    private:
        double sr = 48000.0;
        Settings s;
        std::vector<float> lines[8];
        int len[8] {}, pos[8] {};
        float gain[8] {}, lp[8] {};
        double lfoPhase[8] {};
        std::vector<float> ap[2][4];
        int apLen[2][4] {}, apPos[2][4] {};
        std::vector<float> pre[2];
        int preLen = 1, prePos = 0;
        PitchShifter shifter;
        float shimmerState = 0.0f;
        float hp[2] {};
    };

    FdnReverb::Settings atmosSettings (int type, float size)
    {
        FdnReverb::Settings s;
        const double z = size;
        switch (type)
        {
            case 0: s.rt60 = 2.0 + 4.0 * z;  s.scale = 1.0;  s.damping = 0.35; s.predelayMs = 22; s.modDepth = 0.3; break;            // Hall
            case 1: s.rt60 = 4.0 + 8.0 * z;  s.scale = 1.6;  s.damping = 0.25; s.predelayMs = 45; s.modDepth = 0.2; break;            // Cathedral
            case 2: s.rt60 = 4.0 + 6.0 * z;  s.scale = 1.3;  s.damping = 0.30; s.predelayMs = 30; s.modDepth = 0.4; s.shimmer = 0.3; break;  // Shimmer
            case 3: s.rt60 = 3.0 + 6.0 * z;  s.scale = 1.2;  s.damping = 0.50; s.predelayMs = 8;  s.modDepth = 1.0; s.diffusion = 0.75; break; // Cloud
            case 4: s.rt60 = 1.2 + 3.0 * z;  s.scale = 0.6;  s.damping = 0.12; s.predelayMs = 5;  s.modDepth = 0.15; s.diffusion = 0.72; break; // Plate
            case 5: s.rt60 = 8.0 + 12.0 * z; s.scale = 2.0;  s.damping = 0.45; s.predelayMs = 80; s.modDepth = 0.6; break;            // Deep Space
            case 6: s.rt60 = 2.5 + 4.5 * z;  s.scale = 1.1;  s.damping = 0.30; s.predelayMs = 0;  s.modDepth = 0.3; break;            // Reverse Swell
            default: break;
        }
        return s;
    }

    //==========================================================================
    /** Simple TPT state-variable filter. */
    struct Svf
    {
        float ic1 = 0, ic2 = 0, g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0;
        void set (double sr, double hz, double kk)
        {
            hz = juce::jlimit (16.0, sr * 0.45, hz);
            g = (float) std::tan (juce::MathConstants<double>::pi * hz / sr);
            k = (float) kk;
            a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
        }
        void process (float x, float& lpOut, float& bpOut, float& hpOut)
        {
            const float v3 = x - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2;
            lpOut = v2; bpOut = v1; hpOut = x - k * v1 - v2;
        }
    };

    //==========================================================================
    void doReverse (const Move& m, const MoveContext& c, Buffer& b, bool isFx)
    {
        const int n = b.getNumSamples();
        int L = juce::jmin (n, toSamples (regionLen (moveLengthBeats (m, c.beatsPerBar, c.bpm()), c), c));
        if (m.mode == 2) L = n;
        if (L < 64) return;
        const int start = n - L;
        const float mix = m.knob;

        Buffer rev (b.getNumChannels(), L);
        bool usedDownbeat = false;
        if (m.mode == 1 && c.clip != nullptr && ! isFx)
        {
            const juce::int64 dropPos = c.zoneStartInClip + n;
            if (dropPos + L <= c.clip->getNumSamples())
            {
                for (int ch = 0; ch < rev.getNumChannels(); ++ch)
                    rev.copyFrom (ch, 0, *c.clip, juce::jmin (ch, c.clip->getNumChannels() - 1), (int) dropPos, L);
                usedDownbeat = true;
            }
        }
        if (m.mode == 1 && isFx)
        {
            rev.clear();   // the pre-verse replaces the build: duck the fx layer under it
            usedDownbeat = true;
        }
        if (! usedDownbeat)
            for (int ch = 0; ch < rev.getNumChannels(); ++ch)
                rev.copyFrom (ch, 0, b, ch, start, L);

        for (int ch = 0; ch < rev.getNumChannels(); ++ch)
            std::reverse (rev.getWritePointer (ch), rev.getWritePointer (ch) + L);

        const int fade = juce::jmin (L / 4, (int) (0.008 * c.sampleRate));
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            auto* d = b.getWritePointer (ch);
            auto* r = rev.getReadPointer (ch);
            for (int i = 0; i < L; ++i)
            {
                float w = mix;
                if (i < fade) w *= (float) i / (float) fade;
                d[start + i] = d[start + i] * (1.0f - w) + r[i] * w;
            }
        }
    }

    /** Which pattern step a zone sample falls on: steps of 'step' samples counted on the song's
        grid (the clip starts on a bar line), so a 16-step pattern of 1/16s lines up with each bar. */
    inline int patternStep (const MoveContext& c, int i, int step, int& posInStep)
    {
        const juce::int64 abs = c.zoneStartOnGrid + i;
        posInStep = (int) (abs % step);
        return (int) ((abs / step) % patternSteps);
    }
    inline bool stepOn (const Move& m, int s) { return ((m.pattern >> ((s % patternSteps + patternSteps) % patternSteps)) & 1u) != 0; }

    void doChops (const Move& m, const MoveContext& c, Buffer& b)
    {
        const int n = b.getNumSamples();
        const int step = juce::jmax (32, toSamples (divisionToBeats (m.division, c.beatsPerBar), c));
        const float depth = m.knob;
        const int ramp = juce::jmin (step / 4, (int) (0.002 * c.sampleRate) + 1);

        if (m.mode == 1) // shuffle
        {
            Buffer src (b);
            juce::Random rng ((juce::int64) m.seed * 7919 + 17);
            const int slicesPerBar = juce::jmax (1, (int) std::round (c.beatsPerBar * c.samplesPerBeat / step));
            const int numSlices = (n + step - 1) / step;
            // pick each slice's source first, then splice them with short crossfades wherever
            // the source jumps (an untouched slice after a swapped one must not start mid-wave)
            std::vector<int> fromOf ((size_t) numSlices);
            for (int s = 0; s < numSlices; ++s)
            {
                int from = s;
                int pos = 0;
                const bool shuffleThis = m.patternOn ? stepOn (m, patternStep (c, s * step, step, pos)) : rng.nextFloat() < depth * 0.8f;
                if (m.patternOn) rng.nextFloat();   // keep the random sequence the same either way
                if (shuffleThis)
                {
                    const int barStart = (s / slicesPerBar) * slicesPerBar;
                    from = juce::jmin (numSlices - 1, barStart + rng.nextInt (slicesPerBar));
                    from = juce::jmin (from, s);   // never borrow from the future (keeps the drop clean)
                }
                fromOf[(size_t) s] = from;
            }
            for (int ch = 0; ch < b.getNumChannels(); ++ch)
            {
                auto* d = b.getWritePointer (ch);
                auto* sp = src.getReadPointer (ch);
                for (int s = 0; s < numSlices; ++s)
                {
                    const int from = fromOf[(size_t) s];
                    const int len = juce::jmin (step, n - s * step, n - from * step);
                    // where the previous slice's source would have carried on
                    const bool jump = s > 0 && fromOf[(size_t) s - 1] + 1 != from;
                    const int prevNext = s > 0 ? (fromOf[(size_t) s - 1] + 1) * step : 0;
                    for (int i = 0; i < len; ++i)
                    {
                        float v = sp[from * step + i];
                        if (jump && i < ramp && prevNext + i < n)
                        {
                            const float a = (float) i / (float) ramp;
                            v = sp[prevNext + i] * (1.0f - a) + v * a;
                        }
                        d[s * step + i] = v;
                    }
                }
            }
            return;
        }

        if (m.patternOn)
        {
            // step pattern: on steps sound for the whole step (consecutive steps stay open),
            // off steps are cut by Depth. Tremolo swells each on step instead.
            for (int i = 0; i < n; ++i)
            {
                int ph = 0;
                const int st = patternStep (c, i, step, ph);
                const bool on = stepOn (m, st), prevOn = stepOn (m, st - 1), nextOn = stepOn (m, st + 1);
                float open;
                if (m.mode == 2)
                    open = on ? (float) (0.5 - 0.5 * std::cos (twoPi * ph / step)) : 0.0f;
                else if (! on)
                    open = 0.0f;
                else if (! prevOn && ph < ramp)
                    open = (float) ph / ramp;
                else if (! nextOn && ph > step - ramp)
                    open = (float) (step - ph) / ramp;
                else
                    open = 1.0f;
                const float g = 1.0f - depth * (1.0f - open);
                for (int ch = 0; ch < b.getNumChannels(); ++ch)
                    b.getWritePointer (ch)[i] *= g;
            }
            return;
        }

        for (int i = 0; i < n; ++i)
        {
            const int ph = i % step;
            float g;
            if (m.mode == 2) // tremolo
            {
                g = 1.0f - depth * (float) (0.5 - 0.5 * std::cos (twoPi * ph / step));
            }
            else
            {
                const int half = step / 2;
                float open;
                if (ph < ramp) open = (float) ph / ramp;
                else if (ph < half) open = 1.0f;
                else if (ph < half + ramp) open = 1.0f - (float) (ph - half) / ramp;
                else open = 0.0f;
                g = 1.0f - depth * (1.0f - open);
            }
            for (int ch = 0; ch < b.getNumChannels(); ++ch)
                b.getWritePointer (ch)[i] *= g;
        }
    }

    void tileSlice (Buffer& b, const Buffer& src, int sliceStart, int sliceLen, int from, int to, int fade)
    {
        sliceLen = juce::jmax (16, sliceLen);
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            auto* d = b.getWritePointer (ch);
            auto* s = src.getReadPointer (ch);
            // a looped slice repeats its own average: take it out so the stutter sits on centre
            double mean = 0.0;
            for (int k = 0; k < sliceLen; ++k) mean += s[juce::jlimit (0, src.getNumSamples() - 1, sliceStart + k)];
            const float dc = (float) (mean / sliceLen);
            for (int i = from; i < to; ++i)
            {
                const int k = (i - from) % sliceLen;
                float g = 1.0f;
                if (k < fade) g = (float) k / fade;
                else if (k > sliceLen - fade) g = (float) (sliceLen - k) / fade;
                const int si = juce::jlimit (0, src.getNumSamples() - 1, sliceStart + k);
                d[i] = (s[si] - dc) * g;
            }
        }
    }

    void doStutter (const Move& m, const MoveContext& c, Buffer& b)
    {
        const int n = b.getNumSamples();
        const int slice = juce::jmax (32, toSamples (divisionToBeats (m.division, c.beatsPerBar), c));
        const int span = juce::jmin (n, toSamples (regionLen (stutterSpanBeats (m.knob, c.beatsPerBar), c), c));
        if (span < slice) return;
        const int start = n - span;
        const Buffer src (b);
        const int fade = juce::jmin (slice / 4, (int) (0.0015 * c.sampleRate) + 1);

        if (m.mode == 0)
        {
            tileSlice (b, src, start, slice, start, n, fade);
        }
        else if (m.mode == 1) // accelerate: 2x, 1x, 1/2, 1/4 slice sizes across four parts
        {
            for (int part = 0; part < 4; ++part)
            {
                const int p0 = start + span * part / 4, p1 = start + span * (part + 1) / 4;
                const int sl = juce::jmax (32, (int) (slice * std::pow (2.0, 1 - part)));
                tileSlice (b, src, start, sl, p0, p1, juce::jmin (fade, sl / 4));
            }
        }
        else // beat repeat
        {
            const int beat = juce::jmax (slice, toSamples (1.0, c));
            for (int p0 = start; p0 < n; p0 += beat)
                tileSlice (b, src, p0, slice, p0, juce::jmin (n, p0 + beat), fade);
        }
        // step pattern: only the on steps stutter, the off steps play the track as it was
        if (m.patternOn)
        {
            for (int ch = 0; ch < b.getNumChannels(); ++ch)
            {
                auto* d = b.getWritePointer (ch);
                auto* o = src.getReadPointer (ch);
                for (int i = start; i < n; ++i)
                {
                    int ph = 0;
                    const int st = patternStep (c, i, slice, ph);
                    const float on = stepOn (m, st) ? 1.0f : 0.0f, was = stepOn (m, st - 1) ? 1.0f : 0.0f;
                    const float w = ph < fade && i - start >= fade ? was + (on - was) * (float) ph / fade : on;
                    d[i] = o[i] + (d[i] - o[i]) * w;
                }
            }
        }
        // de-click the entry
        Buffer before (src);
        crossfadeInto (b, before, start, juce::jmin (fade * 2, span));
    }

    void doPitch (const Move& m, const MoveContext& c, Buffer& b)
    {
        if (m.semitones == 0) return;
        const int n = b.getNumSamples();
        const double p = juce::jmap ((double) m.knob, 0.35, 3.2);
        const double target = m.semitones;
        const bool ramp = m.mode == 0;
        pitchShiftHQ (b, c.sampleRate, [&] (int i) { return ramp ? target * (m.curve == 0 ? curve ((double) i / n, p) : shapeCurve (m, (double) i / n, 1.0)) : target; });
    }

    void doTapeStop (const Move& m, const MoveContext& c, Buffer& b)
    {
        const int n = b.getNumSamples();
        const int L = juce::jmin (n, toSamples (regionLen (moveLengthBeats (m, c.beatsPerBar, c.bpm()), c), c));
        if (L < 128) return;
        const int start = n - L;
        const double p = juce::jmap ((double) m.knob, 0.55, 2.6);
        const Buffer src (b);

        // pre-compute the read positions
        std::vector<double> rate ((size_t) L);
        double total = 0;
        for (int i = 0; i < L; ++i)
        {
            const double t = (double) i / L;
            rate[(size_t) i] = m.mode == 0 ? std::pow (1.0 - t, p) : std::pow (t, p);
            total += rate[(size_t) i];
        }
        const double startPos = m.mode == 0 ? (double) start : (double) n - total;

        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            auto* d = b.getWritePointer (ch);
            auto* s = src.getReadPointer (ch);
            double pos = startPos;
            float lpState = 0.0f;
            for (int i = 0; i < L; ++i)
            {
                const double r = rate[(size_t) i];
                float v = readInterp (s, n, pos);
                // darken as the tape slows
                const float coef = (float) juce::jlimit (0.02, 1.0, r * 1.2);
                lpState += (v - lpState) * coef;
                v = lpState * (float) std::pow (juce::jmax (0.0, r), 0.25);
                const int tail = juce::jmin (L / 10, (int) (0.02 * c.sampleRate));
                if (m.mode == 0 && i > L - tail) v *= (float) (L - i) / tail;
                if (m.mode == 1 && i < tail) v *= (float) i / tail;
                d[start + i] = v;
                pos += r;
            }
        }
        crossfadeInto (b, src, start, juce::jmin (L / 8, (int) (0.004 * c.sampleRate) + 1));
    }

    void doFilter (const Move& m, const MoveContext& c, Buffer& b)
    {
        const int n = b.getNumSamples();
        const double fc = filterCutoff (m.knob);
        const double k = 2.0 - 1.9 * m.knob2;
        const Buffer dry (b);
        const int numCh = b.getNumChannels();

        // run the filter at 2x the sample rate (linear-phase half-band FIR), so resonant
        // sweeps stay smooth and correctly tuned right up to the top of the spectrum
        juce::dsp::Oversampling<float> os ((size_t) numCh, 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        const int block = 512;
        os.initProcessing ((size_t) block);
        const int lat = (int) std::lround (os.getLatencyInSamples());
        Buffer in (numCh, n + lat), out (numCh, n + lat);
        in.clear();
        out.clear();
        for (int ch = 0; ch < numCh; ++ch)
            in.copyFrom (ch, 0, b, ch, 0, n);

        std::vector<Svf> filters ((size_t) numCh);
        const double osRate = c.sampleRate * 2.0;
        for (int s0 = 0; s0 < n + lat; s0 += block)
        {
            if (juce::Thread::currentThreadShouldExit()) return;
            const int len = juce::jmin (block, n + lat - s0);
            juce::dsp::AudioBlock<float> inBlock (in.getArrayOfWritePointers(), (size_t) numCh, (size_t) s0, (size_t) len);
            auto up = os.processSamplesUp (inBlock);
            const int upLen = (int) up.getNumSamples();
            for (int i = 0; i < upLen; ++i)
            {
                if ((i & 31) == 0)
                {
                    const double t = shapeCurve (m, (s0 + i * 0.5 - lat) / (double) n, 1.35);
                    double hz = fc;
                    switch (m.mode)
                    {
                        case 0: hz = std::exp (std::log (20000.0) + (std::log (fc) - std::log (20000.0)) * t); break;
                        case 1: hz = std::exp (std::log (20.0) + (std::log (fc) - std::log (20.0)) * t); break;
                        case 2: hz = std::exp (std::log (fc) + std::log (8.0) * t); break;
                        default: break;
                    }
                    for (auto& f : filters) f.set (osRate, hz, k);
                }
                for (int ch = 0; ch < numCh; ++ch)
                {
                    float* d = up.getChannelPointer ((size_t) ch);
                    float lp, bp, hp;
                    filters[(size_t) ch].process (d[i], lp, bp, hp);
                    d[i] = (m.mode == 0 || m.mode == 3) ? lp : (m.mode == 2 ? bp * (float) k : hp);
                }
            }
            juce::dsp::AudioBlock<float> outBlock (out.getArrayOfWritePointers(), (size_t) numCh, (size_t) s0, (size_t) len);
            os.processSamplesDown (outBlock);
        }
        for (int ch = 0; ch < numCh; ++ch)
            b.copyFrom (ch, 0, out, ch, lat, n);
        if (m.mode >= 2)
            crossfadeInto (b, dry, 0, juce::jmin (n, (int) (0.015 * c.sampleRate)));
    }

    sfx::Key keyOf (const MoveContext& c) { return { c.tonic, c.minor }; }

    /** A fill's pitch climb in steps up the chord (root, third, fifth) rather than a smooth
        slide, so it stays in key. t: 0..1 through the fill; steps: chord notes to climb (1 or 2).
        With no key known it climbs a fourth and a fifth (no major / minor colour). */
    double chordClimb (const MoveContext& c, double t, int steps)
    {
        const int notes[3] = { 0, c.tonic < 0 ? 5 : (c.minor ? 3 : 4), 7 };
        return std::pow (2.0, notes[juce::jlimit (0, steps, (int) (t * (steps + 1)))] / 12.0);
    }

    const Buffer& snareHit (const MoveContext& c, Buffer& fallback)
    {
        if (c.drums != nullptr && c.drums->snare.found && c.drums->snare.oneShot.getNumSamples() > 0)
            return c.drums->snare.oneShot;
        fallback = sfx::snare (c.sampleRate, keyOf (c));
        return fallback;
    }

    const Buffer& hatHit (const MoveContext& c, Buffer& fallback, bool open)
    {
        if (! open && c.drums != nullptr && c.drums->hats.found && c.drums->hats.oneShot.getNumSamples() > 0)
            return c.drums->hats.oneShot;
        fallback = sfx::hat (c.sampleRate, open);
        return fallback;
    }

    void doDrumMoves (const Move& m, const MoveContext& c, Buffer& main, Buffer& fx)
    {
        const int n = main.getNumSamples();
        const float level = (0.45f + 0.55f * m.knob) * c.refPeak * 0.95f;
        Buffer fb;
        const Buffer& hit = snareHit (c, fb);

        if (m.mode == 1) // gate on the detected hits
        {
            std::vector<juce::int64> hits;
            if (c.drums != nullptr)
                for (auto* set : { &c.drums->snare.onsets, &c.drums->bass.onsets, &c.drums->hats.onsets })
                    for (auto s : *set)
                        if (s >= c.zoneStartInClip && s < c.zoneStartInClip + n)
                            hits.push_back (s - c.zoneStartInClip);
            if (hits.empty())
                for (double bt = 0; bt * c.samplesPerBeat < n; bt += 0.5)
                    hits.push_back ((juce::int64) (bt * c.samplesPerBeat));
            std::sort (hits.begin(), hits.end());

            const double tau = 0.125 * c.samplesPerBeat;
            const int atk = (int) (0.001 * c.sampleRate) + 1;
            std::vector<float> env ((size_t) n, 0.04f);
            for (auto h : hits)
                for (int i = juce::jmax<int> (0, (int) h - atk); i < n; ++i)
                {
                    const double dt = i - (double) h;
                    const float v = dt < 0 ? (float) (1.0 + dt / atk) : (float) std::exp (-dt / tau);
                    if (v < 0.01f) break;
                    env[(size_t) i] = juce::jmax (env[(size_t) i], v);
                }
            const float depth = 0.5f + 0.5f * m.knob;
            for (auto* buf : { &main, &fx })
                for (int ch = 0; ch < buf->getNumChannels(); ++ch)
                {
                    auto* d = buf->getWritePointer (ch);
                    for (int i = 0; i < n; ++i)
                        d[i] *= 1.0f - depth * (1.0f - env[(size_t) i]);
                }
            return;
        }

        const double bpb = c.beatsPerBar;
        if (m.mode == 0) // fill: 1/4 -> 1/8 -> 1/16 -> 1/32 across the last (up to) 4 bars
        {
            const double regionBeats = juce::jmin (n / c.samplesPerBeat, regionLen (4.0 * bpb, c));
            const double startBeat = n / c.samplesPerBeat - regionBeats;
            const double seg = regionBeats / 4.0;
            const double base = regionBeats >= 2.0 * bpb ? 1.0 : (regionBeats >= bpb ? 0.5 : 0.25);
            for (int part = 0; part < 4; ++part)
            {
                const double stepBeats = base / std::pow (2.0, part);
                for (double bt = startBeat + part * seg; bt < startBeat + (part + 1) * seg - 1.0e-6; bt += stepBeats)
                {
                    const double t = (bt - startBeat) / regionBeats;
                    const int pos = (int) std::llround (bt * c.samplesPerBeat);
                    const float vel = (float) (0.5 + 0.5 * shapeCurve (m, t, 1.0));
                    const double rate = chordClimb (c, t, 1);
                    addHit (fx, hit, pos, level * vel, rate, (int) (stepBeats * c.samplesPerBeat));
                }
            }
        }
        else // roll: steady 1/16s over the last 2 bars, crescendo, last beat 1/32
        {
            const double regionBeats = juce::jmin (n / c.samplesPerBeat, regionLen (2.0 * bpb, c));
            const double endBeat = n / c.samplesPerBeat;
            const double startBeat = endBeat - regionBeats;
            for (double bt = startBeat; bt < endBeat - 1.0e-6;)
            {
                const double t = (bt - startBeat) / regionBeats;
                const double step = (endBeat - bt) <= 1.0 + 1.0e-6 ? 0.125 : 0.25;
                const int pos = (int) std::llround (bt * c.samplesPerBeat);
                addHit (fx, hit, pos, level * (float) (0.25 + 0.75 * shapeCurve (m, t, 2.0)), chordClimb (c, t, 2),
                        (int) (step * c.samplesPerBeat));
                bt += step;
            }
        }
    }

    void do808 (const Move& m, const MoveContext& c, Buffer& fx)
    {
        const int n = fx.getNumSamples();
        double f0 = c.rootHz (32.0, 49.0);   // the song's root if no 808 was found
        const Buffer* transient = nullptr;
        if (c.drums != nullptr && c.drums->bass.found)
        {
            if (c.drums->bass.pitchHz > 20.0f) f0 = c.drums->bass.pitchHz;
            transient = &c.drums->bass.oneShot;
        }
        while (f0 > 80.0) f0 *= 0.5;
        while (f0 < 32.0) f0 *= 2.0;

        const double bpb = c.beatsPerBar;
        const double lenBeats = regionLen (m.mode == 0 ? bpb * 0.5 : bpb, c);
        const int L = juce::jmin (n, (int) (lenBeats * c.samplesPerBeat));
        const int start = n - L;
        const float level = 0.5f + 0.5f * m.knob;
        std::vector<float> sub ((size_t) L, 0.0f);
        double phase = 0.0;
        const int atk = (int) (0.003 * c.sampleRate) + 1, rel = (int) (0.03 * c.sampleRate) + 1;
        for (int i = 0; i < L; ++i)
        {
            const double t = (double) i / L;
            double freq = f0;
            float amp = 1.0f;
            if (m.mode == 0)      freq = f0 * std::pow (2.0, -12.0 * shapeCurve (m, t, 1.6) / 12.0);
            else if (m.mode == 1) freq = f0 * std::pow (2.0, (-12.0 + 12.0 * shapeCurve (m, t, 0.8)) / 12.0);
            else                  amp = (float) shapeCurve (m, t, 2.2);
            if (i < atk) amp *= (float) i / atk;
            if (i > L - rel) amp *= (float) (L - i) / rel;
            phase += freq / c.sampleRate;
            sub[(size_t) i] = (float) std::tanh (1.8 * std::sin (twoPi * phase)) * amp;
        }
        // level-match: about as strong as the track's own low end (a touch above it), never
        // louder than the whole track, scaled by the move's level
        double ss = 0.0;
        for (auto v : sub) ss += (double) v * v;
        const double subRms = std::sqrt (ss / juce::jmax (1, L)) + 1.0e-9;
        const double target = juce::jlimit ((double) c.refRms * 0.35, (double) c.refRms * 0.9, (double) c.lowRms * 1.6) * level;
        const float g = (float) (target / subRms);
        for (int i = 0; i < L; ++i)
        {
            fx.addSample (0, start + i, sub[(size_t) i] * g);
            fx.addSample (1, start + i, sub[(size_t) i] * g);
        }
        if (transient != nullptr && m.mode != 2)
        {
            const int tl = juce::jmin (transient->getNumSamples(), (int) (0.03 * c.sampleRate));
            Buffer t (2, tl);
            for (int ch = 0; ch < 2; ++ch) t.copyFrom (ch, 0, *transient, juce::jmin (ch, transient->getNumChannels() - 1), 0, tl);
            addHit (fx, t, start, level * c.refPeak * 0.6f, 1.0, tl);
        }
    }

    void doHats (const Move& m, const MoveContext& c, Buffer& fx)
    {
        const int n = fx.getNumSamples();
        const float level = (0.3f + 0.5f * m.knob) * c.refPeak;
        Buffer fb;
        const Buffer& hit = hatHit (c, fb, m.mode == 2);
        const double totalBeats = n / c.samplesPerBeat;
        const double regionBeats = juce::jmin (totalBeats, regionLen (4.0 * c.beatsPerBar, c));
        const double startBeat = totalBeats - regionBeats;

        int idx = 0;
        if (m.mode == 2)
        {
            for (double bt = std::ceil (startBeat) + 0.5; bt < totalBeats; bt += 1.0)
            {
                const double t = (bt - startBeat) / regionBeats;
                addHit (fx, hit, (int) std::llround (bt * c.samplesPerBeat), level * (float) (0.5 + 0.5 * shapeCurve (m, t, 1.0)), 1.0,
                        (int) (0.5 * c.samplesPerBeat));
                if (totalBeats - bt <= c.beatsPerBar)
                    addHit (fx, hit, (int) std::llround ((bt + 0.25) * c.samplesPerBeat), level * 0.6f, 1.0,
                            (int) (0.25 * c.samplesPerBeat));
            }
            return;
        }

        for (double bt = startBeat; bt < totalBeats - 1.0e-6; ++idx)
        {
            const double t = (bt - startBeat) / regionBeats;
            double step;
            if (m.mode == 1) step = (totalBeats - bt) <= 1.0 + 1.0e-6 ? 1.0 / 12.0 : 1.0 / 6.0;
            else             step = t < 0.5 ? 0.25 : (t < 0.75 ? 1.0 / 6.0 : 0.125);
            const double inBeat = std::fmod (bt, 1.0);
            const float accent = inBeat < 0.01 ? 1.0f : 0.68f;
            const float pan = (idx % 2 == 0) ? -0.2f : 0.2f;
            addHit (fx, hit, (int) std::llround (bt * c.samplesPerBeat), level * accent * (float) (0.55 + 0.45 * shapeCurve (m, t, 1.0)),
                    1.0, (int) (step * c.samplesPerBeat), pan);
            bt += step;
        }
    }

    void doAtmos (const Move& m, const MoveContext& c, Buffer& main, Buffer& fx)
    {
        const int n = main.getNumSamples();
        const int type = juce::jlimit (0, 6, m.mode);
        Buffer in (2, n);
        for (int ch = 0; ch < 2; ++ch)
        {
            in.copyFrom (ch, 0, main, juce::jmin (ch, main.getNumChannels() - 1), 0, n);
            in.addFrom (ch, 0, fx, juce::jmin (ch, fx.getNumChannels() - 1), 0, n);
        }
        const bool reversed = type == 6;
        if (reversed)
            for (int ch = 0; ch < 2; ++ch)
                std::reverse (in.getWritePointer (ch), in.getWritePointer (ch) + n);

        FdnReverb rv;
        rv.prepare (c.sampleRate, atmosSettings (type, m.knob));
        Buffer wet (2, n);
        for (int i = 0; i < n; ++i)
        {
            if ((i & 8191) == 0 && juce::Thread::currentThreadShouldExit()) return;
            float l, r;
            rv.process (in.getSample (0, i), in.getSample (1, i), l, r);
            wet.setSample (0, i, l);
            wet.setSample (1, i, r);
        }
        if (reversed)
            for (int ch = 0; ch < 2; ++ch)
                std::reverse (wet.getWritePointer (ch), wet.getWritePointer (ch) + n);

        // match the wash to the track: at full ramp its RMS is (mix x 1.1) of the dry zone
        double ws = 0.0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = n / 2; i < n; ++i) ws += (double) wet.getSample (ch, i) * wet.getSample (ch, i);
        const double wetRms = std::sqrt (ws / juce::jmax (1, n)) + 1.0e-9;
        const float mix = (float) (m.knob2 * 1.1 * c.refRms / wetRms);
        for (int i = 0; i < n; ++i)
        {
            const float ramp = (float) shapeCurve (m, (double) i / n, 1.4);
            fx.addSample (0, i, wet.getSample (0, i) * mix * ramp);
            fx.addSample (1, i, wet.getSample (1, i) * mix * ramp);
        }
        // let the dry thin out a little as the wash takes over
        const float duck = 0.35f * m.knob2;
        for (int ch = 0; ch < main.getNumChannels(); ++ch)
        {
            auto* d = main.getWritePointer (ch);
            for (int i = 0; i < n; ++i)
                d[i] *= 1.0f - duck * (float) shapeCurve (m, (double) i / n, 1.4);
        }
    }


    //==========================================================================
    // Classic build & drop tools
    //==========================================================================
    float rmsOf (const Buffer& b, int s0, int len)
    {
        s0 = juce::jlimit (0, b.getNumSamples(), s0);
        len = juce::jlimit (0, b.getNumSamples() - s0, len);
        if (len <= 0) return 0.0f;
        double acc = 0.0;
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = s0; i < s0 + len; ++i) acc += (double) b.getSample (ch, i) * b.getSample (ch, i);
        return (float) std::sqrt (acc / (len * b.getNumChannels()));
    }

    /** Scales 'layer' so the RMS of [s0, s0+len) hits 'target', then adds it into 'dest' at 'offset'. */
    void addMatched (Buffer& dest, Buffer& layer, int offset, int s0, int len, float target)
    {
        const float r = rmsOf (layer, s0, len);
        if (r < 1.0e-9f) return;
        layer.applyGain (target / r);
        for (int ch = 0; ch < dest.getNumChannels(); ++ch)
        {
            const int n = juce::jmin (layer.getNumSamples(), dest.getNumSamples() - offset);
            if (n > 0) dest.addFrom (ch, offset, layer, juce::jmin (ch, layer.getNumChannels() - 1), 0, n);
        }
    }

    /** The user's sample as stereo, without the near-silence at its start (and end, if asked). */
    Buffer trimmedSample (const ClipData& s, bool trimEnd)
    {
        const auto& a = s.audio;
        const int n = a.getNumSamples();
        Buffer out;
        if (n == 0) return out;
        const float peak = a.getMagnitude (0, n);
        if (peak <= 0.0f) return out;
        const float thr = peak * 0.001f;   // -60 dB
        auto loud = [&] (int i)
        {
            for (int ch = 0; ch < a.getNumChannels(); ++ch) if (std::abs (a.getSample (ch, i)) > thr) return true;
            return false;
        };
        int first = 0, last = n - 1;
        while (first < n - 1 && ! loud (first)) ++first;
        if (trimEnd) while (last > first && ! loud (last)) --last;
        first = juce::jmax (0, first - 16);   // keep the attack's very start
        const int len = last - first + 1;
        out.setSize (2, len);
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom (ch, 0, a, juce::jmin (ch, a.getNumChannels() - 1), first, len);
        return out;
    }

    /** Riser / Reverse Crash with your own sample: it ends right on the drop (a crash is
        reversed, so its hit lands on the drop). Length limits how much of it plays. */
    void doSampleIntoDrop (const Move& m, const MoveContext& c, Buffer& fx, bool reverse)
    {
        const int n = fx.getNumSamples();
        const int L = juce::jmin (n, toSamples (regionLen (moveLengthBeats (m, c.beatsPerBar, c.bpm()), c), c));
        Buffer smp = trimmedSample (*c.userSample, true);
        if (L < 256 || smp.getNumSamples() < 64) return;
        if (reverse)
            for (int ch = 0; ch < 2; ++ch)
                std::reverse (smp.getWritePointer (ch), smp.getWritePointer (ch) + smp.getNumSamples());
        const int len = smp.getNumSamples();
        const int take = juce::jmin (len, L), skip = len - take;
        Buffer layer (2, take);
        for (int ch = 0; ch < 2; ++ch)
            layer.copyFrom (ch, 0, smp, ch, skip, take);
        if (skip > 0) layer.applyGainRamp (0, juce::jmin (take / 4, (int) (0.05 * c.sampleRate)), 0.0f, 1.0f);   // cut in gently
        for (int i = 0; i < take; ++i)
        {
            const float e = (float) shapeCurve (m, (double) i / take, 0.0);   // Auto = the sample as it is
            layer.setSample (0, i, layer.getSample (0, i) * e);
            layer.setSample (1, i, layer.getSample (1, i) * e);
        }
        const int tail = juce::jmin (take / 8, (int) (0.002 * c.sampleRate) + 1);
        layer.applyGainRamp (take - tail, tail, 1.0f, 0.0f);
        const float target = c.refRms * (reverse ? 0.4f + 0.8f * m.knob : 0.35f + 0.75f * m.knob);
        addMatched (fx, layer, n - take, take - juce::jmax (1, take / 4), juce::jmax (1, take / 4), target);
    }

    void doRiser (const Move& m, const MoveContext& c, Buffer& fx)
    {
        if (c.userSample != nullptr) { doSampleIntoDrop (m, c, fx, false); return; }
        const int n = fx.getNumSamples();
        const int L = juce::jmin (n, toSamples (regionLen (moveLengthBeats (m, c.beatsPerBar, c.bpm()), c), c));
        if (L < 256) return;
        Buffer layer = sfx::riser (c.sampleRate, L, m.mode, keyOf (c), m.seed, 0.25 * c.samplesPerBeat,
                                   (double) (c.zoneStartOnGrid + (n - L)));
        const int tail = juce::jmin (L / 8, (int) (0.003 * c.sampleRate) + 1);
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* d = layer.getWritePointer (ch);
            for (int i = 0; i < L; ++i)
                d[i] *= (float) shapeCurve (m, (double) i / L, 1.6) * (i > L - tail ? (float) (L - i) / tail : 1.0f);
        }
        addMatched (fx, layer, n - L, L - L / 4, L / 4, c.refRms * (0.35f + 0.75f * m.knob));
    }

    void doRevCrash (const Move& m, const MoveContext& c, Buffer& fx)
    {
        if (c.userSample != nullptr) { doSampleIntoDrop (m, c, fx, true); return; }
        const int n = fx.getNumSamples();
        int L = juce::jmin (n, toSamples (regionLen (moveLengthBeats (m, c.beatsPerBar, c.bpm()), c), c));
        if (m.mode == 1) L = juce::jmin (L, toSamples (2.0, c));
        if (L < 256) return;
        sfx::CrashSettings cs;
        cs.decaySeconds = (L / c.sampleRate) * (m.mode == 2 ? 0.55 : 0.35);
        cs.brightness = m.mode == 1 ? 1.0 : (m.mode == 2 ? 0.1 : 0.6);   // crash, splash, dark wash
        cs.size = m.mode == 1 ? 0.65 : (m.mode == 2 ? 1.4 : 1.1);
        Buffer crash = sfx::crash (c.sampleRate, L, cs, keyOf (c), m.seed);
        for (int ch = 0; ch < 2; ++ch)
            std::reverse (crash.getWritePointer (ch), crash.getWritePointer (ch) + L);   // swells into the drop
        const int tail = (int) (0.002 * c.sampleRate);
        crash.applyGainRamp (L - tail, tail, 1.0f, 0.0f);
        addMatched (fx, crash, n - L, L - L / 6, L / 6, c.refRms * (0.4f + 0.8f * m.knob));
    }

    void doPump (const Move& m, const MoveContext& c, Buffer& main)
    {
        const int n = main.getNumSamples();
        const double stepBeats = juce::jmax (0.125, divisionToBeats (m.division, c.beatsPerBar));
        const float depth = 0.92f * m.knob;
        const float smooth = 1.0f - std::exp (-1.0f / (float) (0.0015 * c.sampleRate));

        // Follow Kick: duck from the kicks / 808s found in the audio (falls back to the grid)
        std::vector<juce::int64> kicks;
        if (m.mode == 3 && c.drums != nullptr)
            for (auto s : c.drums->bass.onsets)
                if (s >= c.zoneStartInClip - (juce::int64) (stepBeats * c.samplesPerBeat) && s < c.zoneStartInClip + n)
                    kicks.push_back (s - c.zoneStartInClip);
        const bool followKick = ! kicks.empty();
        size_t nextKick = 0;
        double sinceKick = 1.0e9;

        float g = 1.0f;
        for (int i = 0; i < n; ++i)
        {
            // phase on the song's beat grid, so the pump locks to the kick
            const double beatPos = (c.zoneStartOnGrid + i) / c.samplesPerBeat;
            double ph = std::fmod (beatPos / stepBeats, 1.0);
            if (followKick)
            {
                while (nextKick < kicks.size() && kicks[nextKick] <= i)
                    sinceKick = (double) (i - kicks[nextKick++]);
                sinceKick += 1.0;
                ph = juce::jmin (1.0, sinceKick / (stepBeats * c.samplesPerBeat));   // Rate = recovery time
            }
            double duck;
            if (m.mode == 1) duck = ph < 0.3 ? 1.0 : std::exp (-(ph - 0.3) * 16.0);
            else             duck = std::exp (-ph * 5.0);
            float d = depth;
            if (m.mode == 2) d *= (float) shapeCurve (m, (double) i / n, 1.2);
            const float target = 1.0f - d * (float) duck;
            g += (target - g) * smooth;
            for (int ch = 0; ch < main.getNumChannels(); ++ch)
                main.getWritePointer (ch)[i] *= g;
        }
    }

    void doGap (const Move& m, const MoveContext& c, Buffer& main)
    {
        const int n = main.getNumSamples();
        const int L = juce::jmin (n, toSamples (regionLen (moveLengthBeats (m, c.beatsPerBar, c.bpm()), c), c));
        if (L < 64) return;
        const int start = n - L;
        const int fade = juce::jmin (L / 3, (int) (0.006 * c.sampleRate) + 1);
        Buffer wet (main.getNumChannels(), L);
        for (int ch = 0; ch < main.getNumChannels(); ++ch)
        {
            if (m.mode == 0) { wet.clear (ch, 0, L); continue; }
            Svf f;
            f.set (c.sampleRate, m.mode == 1 ? 260.0 : 2200.0, 1.2);
            auto* src = main.getReadPointer (ch, start);
            auto* d = wet.getWritePointer (ch);
            for (int i = 0; i < L; ++i)
            {
                float l, b, h;
                f.process (src[i], l, b, h);
                d[i] = m.mode == 1 ? l : h;
            }
        }
        for (int ch = 0; ch < main.getNumChannels(); ++ch)
        {
            auto* d = main.getWritePointer (ch, start);
            auto* w = wet.getReadPointer (ch);
            for (int i = 0; i < L; ++i)
            {
                const float amt = m.knob * (i < fade ? (float) i / fade : 1.0f);
                d[i] = d[i] * (1.0f - amt) + w[i] * amt;
            }
        }
    }

    //==========================================================================
    // FX moves (page 3)
    //==========================================================================
    /** Circular delay line with fractional reads (read before push: delay 1 = the last sample pushed). */
    struct DelayLine
    {
        std::vector<float> d;
        int w = 0;
        void prepare (int maxDelay) { d.assign ((size_t) juce::jmax (8, maxDelay + 4), 0.0f); w = 0; }
        void push (float x) { d[(size_t) w] = x; w = (w + 1) % (int) d.size(); }
        float read (double delay) const
        {
            const int sz = (int) d.size();
            double rp = (double) w - juce::jlimit (1.0, (double) sz - 2.0, delay);
            if (rp < 0) rp += sz;
            const int i0 = (int) rp;
            const float f = (float) (rp - i0);
            const float a = d[(size_t) (i0 % sz)], b = d[(size_t) ((i0 + 1) % sz)];
            return a + (b - a) * f;
        }
    };

    /** First-order allpass (phaser stage). */
    struct Allpass1
    {
        float x1 = 0.0f, y1 = 0.0f;
        float process (float x, float a) { const float y = a * x + x1 - a * y1; x1 = x; y1 = y; return y; }
    };

    /** Schroeder allpass (decorrelator). */
    struct CombAllpass
    {
        std::vector<float> buf;
        int pos = 0;
        float g = 0.6f;
        void prepare (int delay) { buf.assign ((size_t) juce::jmax (1, delay), 0.0f); pos = 0; }
        float process (float x)
        {
            const float wd = buf[(size_t) pos];
            const float w = x + g * wd;
            buf[(size_t) pos] = w;
            pos = (pos + 1) % (int) buf.size();
            return wd - g * w;
        }
    };

    /** Two allpass chains whose outputs stay 90 degrees apart from ~20 Hz to ~20 kHz
        (a polyphase IIR Hilbert pair, after Olli Niemitalo). 'i' and 'q' have the same
        magnitude as the input; q lags i by a quarter cycle at every frequency. */
    struct HilbertPair
    {
        struct Stage
        {
            float c = 0.0f, x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f;
            float process (float x) { const float y = c * (x + y2) - x2; x2 = x1; x1 = x; y2 = y1; y1 = y; return y; }
        };
        Stage a[4], b[4];
        float qDelay = 0.0f;
        HilbertPair()
        {
            const float ca[4] = { 0.6923878f, 0.9360654322959f, 0.9882295226860f, 0.9987488452737f };
            const float cb[4] = { 0.4021921162426f, 0.8561710882420f, 0.9722909545651f, 0.9952884791278f };
            for (int k = 0; k < 4; ++k) { a[k].c = ca[k] * ca[k]; b[k].c = cb[k] * cb[k]; }
        }
        void process (float x, float& i, float& q)
        {
            float va = x, vb = x;
            for (auto& st : a) va = st.process (va);
            for (auto& st : b) vb = st.process (vb);
            i = vb;
            q = qDelay;
            qDelay = va;
        }
    };

    int moveLength (const Move& m, const MoveContext& c, int n)
    {
        return juce::jmin (n, toSamples (regionLen (moveLengthBeats (m, c.beatsPerBar, c.bpm()), c), c));
    }

    void fadeOutEnd (Buffer& b, int start, int len, int fade)
    {
        fade = juce::jmin (fade, len);
        if (fade > 0) b.applyGainRamp (start + len - fade, fade, 1.0f, 0.0f);
    }

    //--------------------------------------------------------------------------
    /** Delay Throw: Throw sends one beat into tempo-synced ping-pong echoes and drops the
        track out under them; Ping-Pong Build and Tape Echo feed more and more of the build
        into the delay. The echoes go to the fx layer. Division = echo time, knob = feedback. */
    void doDelay (const Move& m, const MoveContext& c, Buffer& main, Buffer& fx)
    {
        const int n = main.getNumSamples();
        const double sr = c.sampleRate;
        const bool throwMode = m.mode == 0, tape = m.mode == 2;
        const int L = throwMode ? juce::jmin (n, toSamples (regionLen (c.beatsPerBar, c), c)) : n;
        if (L < 256) return;
        const int start = n - L;
        double D = juce::jlimit (0.25, c.beatsPerBar, divisionToBeats (m.division, c.beatsPerBar)) * c.samplesPerBeat;
        if (throwMode) D = juce::jmin (D, L * 0.5);
        D = juce::jmax (32.0, D);
        const float fb = 0.3f + 0.6f * m.knob;
        const int throwLen = throwMode ? juce::jlimit (64, juce::jmax (64, L / 2), (int) juce::jmax (D, c.samplesPerBeat)) : 0;
        const int throwFade = juce::jmin (throwLen / 4, (int) (0.008 * sr) + 1);

        // what goes into the delay
        Buffer send (2, L);
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* sd = send.getWritePointer (ch);
            auto* a = main.getReadPointer (juce::jmin (ch, main.getNumChannels() - 1), start);
            auto* f = fx.getReadPointer (juce::jmin (ch, fx.getNumChannels() - 1), start);
            for (int i = 0; i < L; ++i)
            {
                float g;
                if (throwMode)
                {
                    g = i < throwLen - throwFade ? 1.0f : (i < throwLen ? (float) (throwLen - i) / throwFade : 0.0f);
                    g *= juce::jmin (1.0f, (float) i / (float) juce::jmax (1, throwFade / 2));   // no hard edge for the echoes to repeat
                }
                else           g = (float) shapeCurve (m, (double) i / L, 1.5);
                sd[i] = (a[i] + f[i]) * g;
            }
        }

        DelayLine dl, dr;
        dl.prepare ((int) (D * 1.01) + 8);
        dr.prepare ((int) (D * 1.01) + 8);
        const float lpCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * (tape ? 2400.0f : 6500.0f) / (float) sr);
        const float hpCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 170.0f / (float) sr);
        float lp[2] {}, hp[2] {};
        auto tone = [&] (float x, int k) { lp[k] += (x - lp[k]) * lpCoef; hp[k] += (lp[k] - hp[k]) * hpCoef; return lp[k] - hp[k]; };
        Buffer echo (2, L);
        for (int i = 0; i < L; ++i)
        {
            double d = D;
            if (tape) d *= 1.0 + 0.003 * std::sin (twoPi * 0.7 * i / sr);   // a little wow
            const float oL = dl.read (d), oR = dr.read (d);
            const float fL = tone (oL, 0), fR = tone (oR, 1);
            const float sL = send.getSample (0, i), sR = send.getSample (1, i);
            if (tape)
            {
                // tape: each side repeats itself, darker and a little saturated every time
                dl.push (sL + std::tanh (fL * fb * 1.5f) / 1.5f);
                dr.push (sR + std::tanh (fR * fb * 1.5f) / 1.5f);
            }
            else
            {
                // ping-pong: the send enters on the left, then the echoes bounce across
                dl.push (0.5f * (sL + sR) + fR * fb);
                dr.push (fL * fb);
            }
            echo.setSample (0, i, oL);
            echo.setSample (1, i, oR);
        }

        if (throwMode)
        {
            // the track drops out after the throw; the echoes carry it to the drop
            for (Buffer* b : { &main, &fx })
                for (int ch = 0; ch < b->getNumChannels(); ++ch)
                {
                    auto* d = b->getWritePointer (ch, start);
                    for (int i = throwLen - throwFade; i < L; ++i)
                        d[i] *= i < throwLen ? (float) (throwLen - i) / throwFade : 0.0f;
                }
            echo.applyGain (0.85f);
        }
        else
        {
            // keep the echoes under the track: matched over the end of the build
            const float r = rmsOf (echo, L - L / 4, L / 4);
            if (r > 1.0e-9f) echo.applyGain (juce::jmin (2.0f, c.refRms * 0.6f / r));
            // the dry thins out a touch as the echoes take over
            for (int ch = 0; ch < main.getNumChannels(); ++ch)
            {
                auto* d = main.getWritePointer (ch);
                for (int i = 0; i < n; ++i) d[i] *= 1.0f - 0.2f * (float) shapeCurve (m, (double) i / n, 1.5);
            }
        }
        fadeOutEnd (echo, 0, L, juce::jmin (L / 8, (int) (0.003 * sr) + 1));
        for (int ch = 0; ch < fx.getNumChannels(); ++ch)
            fx.addFrom (ch, start, echo, juce::jmin (ch, 1), 0, L);
    }

    //--------------------------------------------------------------------------
    /** Bitcrush: bit depth (16 -> 3 bits) and/or sample rate (down to ~1.4 kHz) crushed
        more and more into the drop. Knob = how far it goes. */
    void doBitcrush (const Move& m, const MoveContext& c, Buffer& b)
    {
        const int n = b.getNumSamples();
        const int L = moveLength (m, c, n);
        if (L < 256) return;
        const int start = n - L;
        const float norm = juce::jmax (0.05f, c.refPeak);       // crush relative to the track's own level
        const bool crushBits = m.mode != 1, crushRate = m.mode != 0, drive = m.mode == 2;
        const double minRate = juce::jmin (1.0, 1400.0 / c.sampleRate);
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            auto* d = b.getWritePointer (ch, start);
            double hold = 1.0;
            float held = 0.0f;
            for (int i = 0; i < L; ++i)
            {
                const float amt = m.knob * (float) shapeCurve (m, (double) i / L, 1.3);
                float x = d[i] / norm;
                if (drive)
                {
                    const float k = 1.0f + 2.0f * amt;
                    x = std::tanh (x * k) / std::tanh (k);
                }
                if (crushRate)
                {
                    hold += std::pow (minRate, (double) amt);
                    if (hold >= 1.0) { hold -= std::floor (hold); held = x; }
                    x = held;
                }
                if (crushBits)
                {
                    const float q = std::pow (2.0f, 15.0f - 14.0f * std::pow (amt, 0.7f));   // 16 bits down to 2
                    x = std::round (x * q) / q;
                }
                d[i] = x * norm;
            }
        }
    }

    //--------------------------------------------------------------------------
    /** Phaser: Barber-Pole Rise (notches that glide up forever - a Shepard
        tone for the whole mix), Phaser Sweep, or Flanger. The sweep speeds up into the drop. */
    void doPhaser (const Move& m, const MoveContext& c, Buffer& b)
    {
        const int n = b.getNumSamples();
        const int L = moveLength (m, c, n);
        if (L < 256) return;
        const int start = n - L;
        const double sr = c.sampleRate, spb = c.samplesPerBeat;
        const float depth = 0.35f + 0.65f * m.knob;
        const double pi = juce::MathConstants<double>::pi;
        auto coef = [sr, pi] (double hz)
        {
            const double t = std::tan (pi * juce::jlimit (20.0, sr * 0.45, hz) / sr);
            return (float) ((t - 1.0) / (t + 1.0));
        };

        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            auto* d = b.getWritePointer (ch, start);
            if (m.mode == 2)
            {
                // flanger: a short swept delay with feedback
                DelayLine dl;
                dl.prepare ((int) (0.012 * sr) + 8);
                double phase = ch == 0 ? 0.0 : 0.25;
                for (int i = 0; i < L; ++i)
                {
                    const float ramp = (float) shapeCurve (m, (double) i / L, 1.2);
                    phase += 0.125 * std::pow (16.0, (double) ramp) / spb;
                    const double lfo = 0.5 - 0.5 * std::cos (twoPi * phase);
                    const float y = dl.read ((0.0006 + 0.0065 * lfo) * sr);
                    const float x = d[i];
                    dl.push (x + y * 0.62f * m.knob);
                    d[i] = x + (0.5f * (x + y) - x) * depth * ramp;
                }
                continue;
            }

            if (m.mode == 0)
            {
                // Barber-pole: a static 8-stage phaser whose wet path is phase-rotated (via a
                // Hilbert pair) by an ever-increasing angle. Every notch glides up, and as one
                // leaves the top a new one enters at the bottom - an endless rise with no reset.
                // (Esqueda, Valimaki & Parker, "Barberpole phasing and flanging illusions", DAFx-15.)
                Allpass1 ap[8];
                float apc[8];
                for (int k = 0; k < 8; ++k) apc[k] = coef (80.0 * std::pow (100.0, k / 7.0));
                HilbertPair dryPair, wetPair;
                double psi = ch == 0 ? 0.0 : 0.5 * pi;
                const int xfade = juce::jmin (L / 4, (int) (0.01 * sr) + 1);
                for (int i = 0; i < L; ++i)
                {
                    const float ramp = (float) shapeCurve (m, (double) i / L, 1.2);
                    psi += twoPi * 0.25 * std::pow (6.0, (double) ramp) / spb;     // 1/4 -> 1.5 notch steps per beat
                    const float x = d[i];
                    float v = x;
                    for (int k = 0; k < 8; ++k) v = ap[k].process (v, apc[k]);
                    float di, dq, wi, wq;
                    dryPair.process (x, di, dq);
                    wetPair.process (v, wi, wq);
                    const float rotated = wi * (float) std::cos (psi) - wq * (float) std::sin (psi);
                    const float wet = 0.5f * (di + rotated);
                    float y = di + (wet - di) * depth * ramp;   // mixed in the pair's own phase, so no extra combing
                    if (i < xfade) y = x + (y - x) * (float) i / xfade;
                    d[i] = y;
                }
                continue;
            }

            // Phaser Sweep: six stages swept by an LFO that speeds up into the drop
            Allpass1 ap[6];
            float last = 0.0f, a = 0.0f;
            double phase = ch == 0 ? 0.0 : 0.25;
            const float feedback = 0.25f + 0.35f * m.knob;
            for (int i = 0; i < L; ++i)
            {
                const float ramp = (float) shapeCurve (m, (double) i / L, 1.2);
                phase += 0.25 * std::pow (8.0, (double) ramp) / spb;            // 1/4 -> 2 sweeps per beat
                if ((i & 15) == 0)
                    a = coef (180.0 * std::pow (5500.0 / 180.0, 0.5 - 0.5 * std::cos (twoPi * phase)));
                const float x = d[i];
                float y = x + last * feedback;
                for (auto& st : ap) y = st.process (y, a);
                last = y;
                d[i] = x + (0.5f * (x + y) - x) * depth * ramp;
            }
        }
    }

    //--------------------------------------------------------------------------
    /** Stereo width: Collapse To Mono (the drop then hits full width), Widen Out, or Mono Snap. */
    void doWidth (const Move& m, const MoveContext& c, Buffer& b)
    {
        if (b.getNumChannels() < 2) return;
        const int n = b.getNumSamples();
        const int L = moveLength (m, c, n);
        if (L < 256) return;
        const int start = n - L;
        const double sr = c.sampleRate;
        auto* l = b.getWritePointer (0, start);
        auto* r = b.getWritePointer (1, start);
        const int snapFade = (int) (0.01 * sr) + 1;
        CombAllpass dec[3];
        const double decMs[3] = { 4.7, 7.1, 11.3 };
        for (int k = 0; k < 3; ++k) dec[k].prepare ((int) (decMs[k] * 0.001 * sr));
        const float hpCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 250.0f / (float) sr);
        const float eCoef = 1.0f - std::exp (-1.0f / (float) (0.03 * sr));
        float hpState = 0.0f, ein = 1.0e-9f, eout = 1.0e-9f;
        for (int i = 0; i < L; ++i)
        {
            const float amt = m.mode == 2 ? m.knob * juce::jmin (1.0f, (float) i / snapFade)
                                          : m.knob * (float) shapeCurve (m, (double) i / L, 1.0);
            const float mid = 0.5f * (l[i] + r[i]);
            float side = 0.5f * (l[i] - r[i]);
            if (m.mode == 1)
            {
                // widen: more side, plus a decorrelated copy of the mid above the bass
                hpState += (mid - hpState) * hpCoef;
                float dcr = mid - hpState;
                for (auto& a : dec) dcr = a.process (dcr);
                side = side * (1.0f + 1.2f * amt) + dcr * 0.55f * amt;
            }
            else
            {
                side *= 1.0f - amt;
            }
            float nl = mid + side, nr = mid - side;
            if (m.mode == 1)
            {
                // widening adds energy: keep the level where it was
                ein += (l[i] * l[i] + r[i] * r[i] - ein) * eCoef;
                eout += (nl * nl + nr * nr - eout) * eCoef;
                const float g = juce::jlimit (0.6f, 1.0f, std::sqrt (ein / juce::jmax (1.0e-12f, eout)));
                nl *= g;
                nr *= g;
            }
            l[i] = nl;
            r[i] = nr;
        }
    }

    //--------------------------------------------------------------------------
    /** Vinyl: Baby Scratch (forward-back strokes on the beat grid), Rewind (the record is
        yanked backwards) or Brake (the turntable's power is cut). Knob = speed. */
    void doVinyl (const Move& m, const MoveContext& c, Buffer& b, Buffer* crackle, bool canReadClip)
    {
        const int n = b.getNumSamples();
        const int L = moveLength (m, c, n);
        if (L < 256) return;
        const int start = n - L;
        const double sr = c.sampleRate, spb = c.samplesPerBeat, pi = juce::MathConstants<double>::pi;

        // the platter's motion: where the needle is (in zone samples) and how fast it moves
        std::vector<double> pos ((size_t) L);
        std::vector<float> speed ((size_t) L);
        juce::Random rng ((juce::int64) m.seed * 7 + 3);
        double maxSpeed = 1.0;
        if (m.mode == 0)
        {
            const double stroke = spb * 0.5 * std::pow (0.25, (double) m.knob);   // 1/8 note down to 1/32
            double amp = 0.55 * stroke;
            int lastStroke = 0;
            for (int i = 0; i < L; ++i)
            {
                const double sp = i / stroke;
                const int k = (int) sp;
                if (k != lastStroke) { lastStroke = k; amp = 0.55 * stroke * (0.8 + 0.4 * rng.nextDouble()); }
                const double ph = sp - k, s = std::sin (pi * ph);
                pos[(size_t) i] = start + amp * s * s;
                speed[(size_t) i] = (float) (amp * pi * std::sin (twoPi * ph) / stroke);
            }
            maxSpeed = 0.66 * pi;
        }
        else if (m.mode == 1)
        {
            const double top = 3.0 + 9.0 * m.knob, grab = 0.12;
            double p = start;
            for (int i = 0; i < L; ++i)
            {
                const double t = (double) i / L;
                double v;
                if (t < grab) { const double u = t / grab; v = 1.0 - (1.0 + top) * u * u * (3.0 - 2.0 * u); }
                else          v = -top * (1.0 - 0.35 * (t - grab) / (1.0 - grab));
                pos[(size_t) i] = p;
                speed[(size_t) i] = (float) v;
                p += v;
            }
            maxSpeed = top;
        }
        else
        {
            const double stopAt = 1.0 - 0.6 * m.knob;    // faster brake = stops earlier
            const double wow = rng.nextDouble();
            double p = start;
            for (int i = 0; i < L; ++i)
            {
                double v = juce::jmax (0.0, 1.0 - ((double) i / L) / stopAt);
                v *= 1.0 + 0.004 * std::sin (twoPi * (wow + 0.55 * i / sr));
                pos[(size_t) i] = p;
                speed[(size_t) i] = (float) v;
                p += v;
            }
        }

        // the audio to play from: the zone, plus the untouched clip before it if we rewind past it
        double minPos = 0.0;
        for (auto p : pos) minPos = juce::jmin (minPos, p);
        const int P = canReadClip && c.clip != nullptr
                        ? (int) std::min (c.zoneStartInClip, std::max ((juce::int64) 0, (juce::int64) std::ceil (-minPos) + 8)) : 0;
        Buffer ext (b.getNumChannels(), P + n);
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            if (P > 0) ext.copyFrom (ch, 0, *c.clip, juce::jmin (ch, c.clip->getNumChannels() - 1), (int) (c.zoneStartInClip - P), P);
            ext.copyFrom (ch, P, b, ch, 0, n);
        }
        // fast playback would alias: a band-limited copy to blend to as the platter speeds up
        Buffer extLo;
        if (maxSpeed > 1.3)
        {
            extLo.makeCopyOf (ext);
            const double cut = 0.45 * sr / maxSpeed;
            for (int ch = 0; ch < extLo.getNumChannels(); ++ch)
            {
                Svf f[3];
                for (auto& x : f) x.set (sr, cut, 1.0);
                auto* d = extLo.getWritePointer (ch);
                for (int i = 0; i < extLo.getNumSamples(); ++i)
                {
                    float v = d[i], lo, bp, hi;
                    for (auto& x : f) { x.process (v, lo, bp, hi); v = lo; }
                    d[i] = v;
                }
            }
        }

        const Buffer src (b);
        const int extN = ext.getNumSamples();
        const int tail = juce::jmin (L / 8, (int) (0.003 * sr) + 1);
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            auto* d = b.getWritePointer (ch, start);
            const float* s = ext.getReadPointer (ch);
            const float* sl = extLo.getNumSamples() > 0 ? extLo.getReadPointer (ch) : nullptr;
            Svf tone;
            for (int i = 0; i < L; ++i)
            {
                const double p = pos[(size_t) i] + P;
                const float av = std::abs (speed[(size_t) i]);
                float v = readInterp (s, extN, p);
                if (sl != nullptr && av > 1.0f)
                {
                    const float w = juce::jlimit (0.0f, 1.0f, (av - 1.0f) / (float) (maxSpeed - 1.0));
                    v += (readInterp (sl, extN, p) - v) * w;
                }
                // a slow-moving record sounds dull and quiet
                if ((i & 15) == 0)
                    tone.set (sr, 150.0 + 18000.0 * std::pow (juce::jmin (1.0, (double) av), 1.5), 1.4);
                float lo, bp, hi;
                tone.process (v, lo, bp, hi);
                float g = std::pow (juce::jmin (1.0f, av * (m.mode == 0 ? 1.3f : 1.0f)), m.mode == 0 ? 0.5f : 0.25f);
                if (m.mode == 2) g *= juce::jmin (1.0f, av / 0.04f);   // the brake fades to nothing instead of dropping off
                g *= m.mode == 0 ? 0.8f : (m.mode == 1 ? 0.85f : 1.0f);
                if (i >= L - tail) g *= (float) (L - i) / tail;
                d[i] = lo * g;
            }
        }
        if (m.mode == 0)
        {
            // scratching back and forth over one spot leaves an offset: a gentle DC blocker (15 Hz)
            const float R = 1.0f - (float) (juce::MathConstants<double>::twoPi * 15.0 / sr);
            for (int ch = 0; ch < b.getNumChannels(); ++ch)
            {
                auto* d = b.getWritePointer (ch, start);
                float xPrev = d[0], yPrev = 0.0f;
                for (int i = 0; i < L; ++i)
                {
                    const float y = d[i] - xPrev + R * yPrev;
                    xPrev = d[i];
                    yPrev = y;
                    d[i] = y;
                }
            }
        }
        crossfadeInto (b, src, start, juce::jmin (L / 8, (int) (0.004 * sr) + 1));

        // the brake's needle crackle (into the fx layer)
        if (crackle != nullptr && m.mode == 2)
        {
            Buffer cr (2, L);
            for (int ch = 0; ch < 2; ++ch)
            {
                juce::Random cr1 ((juce::int64) m.seed * 17 + ch * 29 + 11);
                auto* d = cr.getWritePointer (ch);
                float hissLp = 0.0f;
                int clickLeft = 0;
                float clickAmp = 0.0f;
                for (int i = 0; i < L; ++i)
                {
                    const float v = speed[(size_t) i];
                    hissLp += ((cr1.nextFloat() * 2.0f - 1.0f) - hissLp) * 0.25f;
                    float x = hissLp * 0.05f;
                    if (clickLeft == 0 && cr1.nextFloat() < (float) (10.0 / sr))
                    {
                        clickLeft = 6 + cr1.nextInt (24);
                        clickAmp = (0.4f + 0.6f * cr1.nextFloat()) * (cr1.nextBool() ? 1.0f : -1.0f);
                    }
                    if (clickLeft > 0) { x += clickAmp * (float) clickLeft / 30.0f; --clickLeft; }
                    const float fadeIn = juce::jmin (1.0f, (float) i / (float) (0.02 * sr));
                    d[i] = x * std::sqrt (juce::jmax (0.0f, v)) * fadeIn;
                }
            }
            cr.applyGain (c.refRms * 0.5f);
            fadeOutEnd (cr, 0, L, tail);
            for (int ch = 0; ch < crackle->getNumChannels(); ++ch)
                crackle->addFrom (ch, start, cr, juce::jmin (ch, 1), 0, L);
        }
    }

    //--------------------------------------------------------------------------
    /** Pre-Verb: the drop's own downbeat (or first bar, or the snare) through a big reverb,
        played backwards so the tail swells up into the drop. Goes to the fx layer. */
    void doPreVerb (const Move& m, const MoveContext& c, Buffer& fx)
    {
        const int n = fx.getNumSamples();
        const int L = moveLength (m, c, n);
        if (L < 512) return;
        const double sr = c.sampleRate;

        Buffer hit;
        if (m.mode == 2)
        {
            Buffer fallback;
            hit.makeCopyOf (snareHit (c, fallback));
        }
        else
        {
            const int H = toSamples (m.mode == 1 ? c.beatsPerBar : 1.0, c);
            hit.setSize (2, juce::jmax (64, H));
            hit.clear();
            if (c.clip != nullptr && c.clip->getNumSamples() > 0)
            {
                const auto clipN = (juce::int64) c.clip->getNumSamples();
                juce::int64 from = c.dropInClip;
                if (from < 0 || from + 256 > clipN)   // no audio after the drop: use the build's last downbeat
                    from = std::max ((juce::int64) 0, c.zoneStartInClip + n - (juce::int64) toSamples (c.beatsPerBar, c));
                const int len = (int) std::min ((juce::int64) hit.getNumSamples(), clipN - from);
                for (int ch = 0; ch < 2; ++ch)
                    if (len > 0) hit.copyFrom (ch, 0, *c.clip, juce::jmin (ch, c.clip->getNumChannels() - 1), (int) from, len);
            }
            fadeOutEnd (hit, 0, hit.getNumSamples(), juce::jmin (hit.getNumSamples() / 4, (int) (0.01 * sr) + 1));
        }
        if (hit.getNumSamples() == 0) return;

        FdnReverb rv;
        auto st = atmosSettings (m.mode == 1 ? 1 : 0, 0.5f);
        st.rt60 = juce::jlimit (1.5, 9.0, 1.1 * L / sr);
        st.predelayMs = 0.0;
        rv.prepare (sr, st);
        Buffer wet (2, L);
        const int hn = hit.getNumSamples(), hch = hit.getNumChannels();
        // a single hit: its reverb from the first moment (reversed, it "sucks" into the hit);
        // a whole bar: only the tail after the bar, so it swells instead of smearing the bar
        const int skip = m.mode == 1 ? hn : 0;
        for (int i = 0; i < L + skip; ++i)
        {
            const float inL = i < hn ? hit.getSample (0, i) : 0.0f;
            const float inR = i < hn ? hit.getSample (juce::jmin (1, hch - 1), i) : 0.0f;
            float l, r;
            rv.process (inL, inR, l, r);
            if (i >= skip)
            {
                wet.setSample (0, i - skip, l);
                wet.setSample (1, i - skip, r);
            }
        }
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* d = wet.getWritePointer (ch);
            std::reverse (d, d + L);                                   // the tail now swells up to the drop
            for (int i = 0; i < L; ++i) d[i] *= (float) shapeCurve (m, (double) i / L, 0.0);
        }
        // a little narrower than the raw reverb, so the swell still comes through in mono
        for (int i = 0; i < L; ++i)
        {
            const float l = wet.getSample (0, i), r = wet.getSample (1, i);
            const float mid = 0.5f * (l + r), side = 0.5f * (l - r) * 0.7f;
            wet.setSample (0, i, mid + side);
            wet.setSample (1, i, mid - side);
        }
        wet.applyGainRamp (0, juce::jmin (L / 10, (int) (0.05 * sr)), 0.0f, 1.0f);
        fadeOutEnd (wet, 0, L, (int) (0.002 * sr) + 1);
        addMatched (fx, wet, n - L, L - L / 6, L / 6, c.refRms * (0.4f + 0.9f * m.knob));
    }
    //==========================================================================
    // TRANSITION MOVES
    //==========================================================================

    /** Zero-phase low-pass (2nd-order Butterworth run forwards and backwards, so -6 dB at fc
        and no phase shift): x - lowpass(x) is then an exact complementary high-pass, which
        makes clean crossovers for Bass Swap and Stop-Time. */
    Buffer zeroPhaseLowpass (const Buffer& in, double sr, double fc)
    {
        const int n = in.getNumSamples(), nc = in.getNumChannels();
        const int pad = juce::jmin (n, (int) (sr / juce::jmax (20.0, fc) * 4.0) + 64);
        Buffer out (nc, n);
        const auto co = juce::IIRCoefficients::makeLowPass (sr, juce::jlimit (10.0, sr * 0.45, fc), 1.0 / std::sqrt (2.0));
        std::vector<float> tmp ((size_t) (n + 2 * pad));
        for (int ch = 0; ch < nc; ++ch)
        {
            const float* x = in.getReadPointer (ch);
            // mirror-pad both ends so the filter settles before the real audio
            for (int i = 0; i < pad; ++i) tmp[(size_t) i] = 2.0f * x[0] - x[juce::jmin (n - 1, pad - i)];
            std::copy (x, x + n, tmp.begin() + pad);
            for (int i = 0; i < pad; ++i) tmp[(size_t) (pad + n + i)] = 2.0f * x[n - 1] - x[juce::jmax (0, n - 2 - i)];
            juce::IIRFilter f;
            f.setCoefficients (co);
            f.processSamples (tmp.data(), (int) tmp.size());
            std::reverse (tmp.begin(), tmp.end());
            f.reset();
            f.processSamples (tmp.data(), (int) tmp.size());
            std::reverse (tmp.begin(), tmp.end());
            std::copy (tmp.begin() + pad, tmp.begin() + pad + n, out.getWritePointer (ch));
        }
        return out;
    }

    /** Studio-quality time stretch without changing pitch (Signalsmith Stretch, spectral).
        ratio > 1 makes it longer. Latency is compensated (output sample-aligned with the input). */
    Buffer timeStretch (const Buffer& in, double sr, double ratio)
    {
        const int n = in.getNumSamples(), numCh = in.getNumChannels();
        const int outN = juce::jmax (1, (int) std::llround (n * ratio));
        Buffer result (numCh, outN);
        result.clear();
        if (n < 256 || ratio <= 0.0) return result;
        signalsmith::stretch::SignalsmithStretch<float> st;
        st.presetDefault (numCh, (float) sr);
        const int inLat = st.inputLatency(), outLat = st.outputLatency();

        // mirror the input past its end (as in pitchShiftHQ) so the last window never sees silence
        const int pad = inLat + (int) std::ceil (outLat / ratio) + 512;
        Buffer src (numCh, n + pad), out (numCh, outN + outLat);
        out.clear();
        for (int ch = 0; ch < numCh; ++ch)
        {
            src.copyFrom (ch, 0, in, ch, 0, n);
            auto* d = src.getWritePointer (ch);
            for (int k = 0; k < pad; ++k) d[n + k] = d[juce::jmax (0, n - 1 - (k % n))];
        }
        std::vector<float*> ip ((size_t) numCh), op ((size_t) numCh);
        auto point = [numCh] (Buffer& buf, int offset, std::vector<float*>& v)
        {
            for (int ch = 0; ch < numCh; ++ch) v[(size_t) ch] = buf.getWritePointer (ch) + offset;
        };
        point (src, 0, ip);
        st.seek (ip.data(), inLat, 1.0 / ratio);

        const int block = 256;
        int inPos = inLat, outPos = 0;
        while (outPos < outN + outLat)
        {
            if (juce::Thread::currentThreadShouldExit()) return result;
            const int len = juce::jmin (block, outN + outLat - outPos);
            // the input needed to reach this point of the output (rounded, never drifting)
            const int inEnd = juce::jmin (n + pad, inLat + (int) std::llround ((outPos + len) / ratio));
            const int inLen = juce::jmax (0, inEnd - inPos);
            point (src, inPos, ip);
            point (out, outPos, op);
            st.process (ip.data(), inLen, op.data(), len);
            inPos += inLen;
            outPos += len;
        }
        for (int ch = 0; ch < numCh; ++ch)
            result.copyFrom (ch, 0, out, ch, outLat, outN);
        return result;
    }

    /** Smooth gain step (raised cosine) between 'from' and 'to' over [start, start + len). */
    void rampGain (Buffer& b, int start, int len, float from, float to)
    {
        const int n = b.getNumSamples();
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            float* d = b.getWritePointer (ch);
            for (int i = juce::jmax (0, start); i < n; ++i)
            {
                const int k = i - start;
                const float a = k >= len ? 1.0f : 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) k / (float) juce::jmax (1, len));
                d[i] *= from + (to - from) * a;
            }
        }
    }

    //--------------------------------------------------------------------------
    /** Filter Handoff: the old section's low-pass closes (or high-pass rises) over the last
        part before the seam; on the IN part the new section opens up from the other side. */
    void doFilterHandoff (const Move& m, const MoveContext& c, Buffer& b)
    {
        const int n = b.getNumSamples();
        Move f = defaultMove (MoveType::Filter);
        f.knob2 = 0.3f;
        f.curve = m.curve;
        f.curvePoints = m.curvePoints;
        const float depth = juce::jlimit (0.0f, 1.0f, m.knob);
        const float lpKnob = 0.75f - 0.45f * depth;   // 3.5 kHz .. 160 Hz
        const float hpKnob = 0.25f + 0.45f * depth;   // 110 Hz .. 2.5 kHz
        if (c.inSide)
        {
            if (m.mode == 2) return;
            // IN: open up from the far side of the seam (mirrored: full at the seam)
            f.onIn = true;
            f.mode = m.mode == 0 ? 1 : 0;
            f.knob = m.mode == 0 ? hpKnob : lpKnob;
            doFilter (f, c, b);
            return;
        }
        const int L = moveLength (m, c, n);
        if (L < 256) return;
        f.mode = m.mode == 1 ? 1 : 0;
        f.knob = m.mode == 1 ? hpKnob : lpKnob;
        Buffer part (b.getNumChannels(), L);
        for (int ch = 0; ch < b.getNumChannels(); ++ch) part.copyFrom (ch, 0, b, ch, n - L, L);
        const Buffer dry (part);
        doFilter (f, c, part);
        crossfadeInto (part, dry, 0, juce::jmin (L / 4, (int) (0.01 * c.sampleRate)));
        for (int ch = 0; ch < b.getNumChannels(); ++ch) b.copyFrom (ch, n - L, part, ch, 0, L);
    }

    //--------------------------------------------------------------------------
    /** Bass Swap: the old section's low end fades out before the seam (Kill Old Bass), the new
        section's low end is held back and lands on the next beat (Late New Bass), or both. */
    void doBassSwap (const Move& m, const MoveContext& c, Buffer& b)
    {
        const int n = b.getNumSamples();
        const double fc = bassSwapCrossover (m.knob);
        // (on the IN part the length is the hold, not the IN part's length)
        const double beats = c.inSide ? moveLengthBeats (m, c.beatsPerBar, c.bpm()) : regionLen (moveLengthBeats (m, c.beatsPerBar, c.bpm()), c);
        const int L = juce::jmin (n, toSamples (beats, c));
        if (L < 64) return;
        const Buffer low = zeroPhaseLowpass (b, c.sampleRate, fc);
        const int nc = b.getNumChannels();
        if (c.inSide)
        {
            if (m.mode == 0) return;
            // the new low end comes in L after the seam, on the beat (a 6 ms fade in)
            const int fade = (int) (0.006 * c.sampleRate) + 1;
            for (int ch = 0; ch < nc; ++ch)
            {
                float* d = b.getWritePointer (ch);
                const float* lo = low.getReadPointer (ch);
                for (int i = 0; i < juce::jmin (n, L + fade); ++i)
                {
                    const float g = i < L ? 1.0f : 1.0f - (float) (i - L) / fade;
                    d[i] -= lo[i] * g;
                }
            }
            return;
        }
        if (m.mode == 1) return;
        // OUT: the old low end eases out across the last L (gone right before the seam)
        for (int ch = 0; ch < nc; ++ch)
        {
            float* d = b.getWritePointer (ch);
            const float* lo = low.getReadPointer (ch);
            for (int i = n - L; i < n; ++i)
            {
                const float g = (float) shapeCurve (m, (double) (i - (n - L)) / L, 0.5);
                d[i] -= lo[i] * g;
            }
        }
    }

    //--------------------------------------------------------------------------
    /** Echo Out: one division of the music (the throw) is echoed in time while the dry music
        stops; the echoes ring on across the seam into the new section. Returns the echoes from
        the moment the music stops (= seam - L) to the end of the tail. */
    Buffer echoOutSignal (const Move& m, const MoveContext& c, int L, int total)
    {
        Buffer e (2, juce::jmax (1, total));
        e.clear();
        if (c.clip == nullptr || c.dropInClip < 0 || L < 64) return e;
        const auto throwStart = c.dropInClip - 2 * (juce::int64) L;
        if (throwStart < 0) return e;
        // the throw, with 4 ms edges
        Buffer t (2, L);
        for (int ch = 0; ch < 2; ++ch)
            t.copyFrom (ch, 0, *c.clip, juce::jmin (ch, c.clip->getNumChannels() - 1), (int) throwStart, L);
        const int edge = juce::jmin (L / 4, (int) (0.004 * c.sampleRate) + 1);
        t.applyGainRamp (0, edge, 0.0f, 1.0f);
        t.applyGainRamp (L - edge, edge, 1.0f, 0.0f);

        const double fb = 0.35 + 0.5 * m.knob;   // per repeat
        juce::IIRFilter hp[2], lp[2];
        double cutoff = m.mode == 2 ? 5000.0 : 11000.0;
        for (int k = 0; k * L < total; ++k)
        {
            const float g = (float) (0.85 * std::pow (fb, k));
            if (g < 0.003f) break;
            // each repeat darker (and on tape, a little slower), the low end thinned out
            cutoff *= m.mode == 2 ? 0.8 : 0.88;
            const double rate = m.mode == 2 ? std::pow (0.993, k) : 1.0;
            Buffer rep (2, L);
            for (int ch = 0; ch < 2; ++ch)
            {
                hp[ch].setCoefficients (juce::IIRCoefficients::makeHighPass (c.sampleRate, 140.0 + 15.0 * k));
                lp[ch].setCoefficients (juce::IIRCoefficients::makeLowPass (c.sampleRate, juce::jmax (900.0, cutoff)));
                hp[ch].reset(); lp[ch].reset();
                const float* s = t.getReadPointer (ch);
                float* d = rep.getWritePointer (ch);
                for (int i = 0; i < L; ++i)
                    d[i] = lp[ch].processSingleSampleRaw (hp[ch].processSingleSampleRaw (readInterp (s, L, i * rate)));
            }
            // (each repeat keeps its own soft edges, also when tape slows it)
            rep.applyGainRamp (0, edge, 0.0f, 1.0f);
            rep.applyGainRamp (L - edge, edge, 1.0f, 0.0f);
            // ping-pong: alternate sides
            float gl = g, gr = g;
            if (m.mode == 1) { gl *= (k % 2 == 0) ? 1.0f : 0.35f; gr *= (k % 2 == 0) ? 0.35f : 1.0f; }
            const int pos = k * L;
            const int len = juce::jmin (L, total - pos);
            e.addFrom (0, pos, rep, 0, 0, len, gl);
            e.addFrom (1, pos, rep, 1, 0, len, gr);
        }
        fadeOutEnd (e, 0, total, juce::jmin (total / 4, (int) (0.05 * c.sampleRate)));
        return e;
    }

    int echoOutLength (const Move& m, const MoveContext& c)
    {
        return toSamples (regionLen (moveLengthBeats (m, c.beatsPerBar, c.bpm()), c), c);
    }

    void doEchoOut (const Move& m, const MoveContext& c, Buffer& main, Buffer& fx)
    {
        const int n = main.getNumSamples();
        const int L = echoOutLength (m, c);
        if (L < 64 || 2 * L > n) return;
        // the music stops one division before the seam (8 ms fade), the echoes take over
        const int stop = n - L;
        const int fade = juce::jmin (L / 4, (int) (0.008 * c.sampleRate) + 1);
        rampGain (main, stop - fade, fade, 1.0f, 0.0f);
        const auto e = echoOutSignal (m, c, L, L);
        for (int ch = 0; ch < 2; ++ch)
            fx.addFrom (ch, stop, e, ch, 0, L);
    }

    //--------------------------------------------------------------------------
    /** Reverse In: the first beat (division) of the new section, reversed, rises into the seam
        over the old section, which ducks under it. */
    void doReverseIn (const Move& m, const MoveContext& c, Buffer& main, Buffer& fx)
    {
        const int n = main.getNumSamples();
        const int L = moveLength (m, c, n);
        if (L < 256 || c.clip == nullptr) return;
        const auto clipN = (juce::int64) c.clip->getNumSamples();
        juce::int64 from = c.dropInClip;
        if (from < 0 || from + 256 > clipN)   // no audio after the seam: the build's own last beat
            from = std::max ((juce::int64) 0, c.zoneStartInClip + n - (juce::int64) L);
        Buffer r (2, L);
        r.clear();
        const int len = (int) std::min ((juce::int64) L, clipN - from);
        for (int ch = 0; ch < 2; ++ch)
        {
            if (len > 0) r.copyFrom (ch, 0, *c.clip, juce::jmin (ch, c.clip->getNumChannels() - 1), (int) from, len);
            std::reverse (r.getWritePointer (ch), r.getWritePointer (ch) + L);
        }
        const double sixteenth = 0.25 * c.samplesPerBeat;
        for (int i = 0; i < L; ++i)
        {
            const double t = (double) i / L;
            float env = 1.0f;
            if (m.mode == 0)      env = (float) shapeCurve (m, juce::jmin (1.0, t * 3.0), 1.0);   // a quick fade in
            else if (m.mode == 1) env = (float) shapeCurve (m, t, 2.2);                           // a slow swell
            else
            {
                // 1/16 gate with 3 ms raised-cosine edges
                const double ph = std::fmod ((n - L + i) / sixteenth, 1.0) * sixteenth / c.sampleRate;   // seconds into the step
                const double open = 0.55 * sixteenth / c.sampleRate, edgeS = 0.003;
                double g = 0.0;
                if (ph < edgeS)                    g = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * ph / edgeS);
                else if (ph < open)                g = 1.0;
                else if (ph < open + edgeS)        g = 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * (ph - open) / edgeS);
                env = (float) g * (float) shapeCurve (m, t, 1.0);
            }
            r.setSample (0, i, r.getSample (0, i) * env);
            r.setSample (1, i, r.getSample (1, i) * env);
        }
        fadeOutEnd (r, 0, L, (int) (0.002 * c.sampleRate) + 1);
        // the old section ducks under it (10 ms ramps)
        const float duck = 1.0f - 0.75f * m.knob;
        rampGain (main, n - L, juce::jmin (L / 4, (int) (0.01 * c.sampleRate)), 1.0f, duck);
        const float level = 0.55f + 0.6f * m.knob;
        for (int ch = 0; ch < 2; ++ch) fx.addFrom (ch, n - L, r, ch, 0, L, level);
    }

    //--------------------------------------------------------------------------
    /** Drum Fill: a fill across the last division before the seam, played with the drums
        found in your audio (snare, kick / 808, hats), the music ducking under it. */
    void doDrumFill (const Move& m, const MoveContext& c, Buffer& main, Buffer& fx)
    {
        const int n = main.getNumSamples();
        const int L = moveLength (m, c, n);
        if (L < 512) return;
        Buffer fbS, fbH, fbK;
        const Buffer& snare = snareHit (c, fbS);
        const Buffer& hat = hatHit (c, fbH, false);
        const Buffer* kick = nullptr;
        if (c.drums != nullptr && c.drums->bass.found && c.drums->bass.oneShot.getNumSamples() > 0)
            kick = &c.drums->bass.oneShot;
        else
        {
            // the track has no kick to borrow: a synthesised one on the song's root
            fbK = sfx::kick (c.sampleRate, keyOf (c));
            kick = &fbK;
        }
        const float level = (0.45f + 0.55f * m.knob) * c.refPeak * 0.95f;
        const double spb = c.samplesPerBeat;
        const double regionBeats = L / spb;
        const double start = (double) (n - L);
        auto at = [&] (double beatInFill) { return (int) std::llround (start + beatInFill * spb); };
        auto vel = [&] (double beatInFill) { return (float) (0.45 + 0.55 * shapeCurve (m, beatInFill / regionBeats, 1.0)); };
        const int step16 = (int) (0.25 * spb);

        switch (m.mode)
        {
            case 0: // snare run: 1/16s, the last beat in 1/32s, rising
            {
                for (double bt = 0.0; bt < regionBeats - 1.0e-6;)
                {
                    const double step = regionBeats - bt <= 1.0 + 1.0e-6 ? 0.125 : 0.25;
                    addHit (fx, snare, at (bt), level * vel (bt), chordClimb (c, bt / regionBeats, 1), (int) (step * spb));
                    bt += step;
                }
                break;
            }
            case 1: // kick run: 1/16 kicks climbing in pitch
            {
                for (double bt = 0.0; bt < regionBeats - 1.0e-6; bt += 0.25)
                    addHit (fx, *kick, at (bt), level * vel (bt), chordClimb (c, bt / regionBeats, 2), step16);
                break;
            }
            case 2: // trap fill: 1/16-triplet hat roll, snare flams on the last three 1/16s
            {
                for (double bt = 0.0; bt < regionBeats - 1.0e-6; bt += 1.0 / 6.0)
                    addHit (fx, hat, at (bt), level * 0.55f * vel (bt), 1.0, (int) (spb / 6.0), (std::fmod (bt * 6.0, 2.0) < 1.0 ? -0.3f : 0.3f));
                for (int k = 3; k >= 1; --k)
                {
                    const double bt = regionBeats - 0.25 * k;
                    if (bt < 0.0) continue;
                    addHit (fx, snare, at (bt), level * 0.6f, 1.0, step16);
                    addHit (fx, snare, at (bt) + (int) (0.012 * c.sampleRate), level * vel (bt), 1.0, step16);
                }
                break;
            }
            default: // tom fill: four toms going round the kit
            {
                if (&snare == &fbS)
                {
                    // no drums of the track's own: real toms, tuned to the key's chord
                    const auto pitches = sfx::tomPitches (keyOf (c));
                    Buffer toms[4];
                    for (int k = 0; k < 4; ++k) toms[k] = sfx::tom (c.sampleRate, pitches[(size_t) k]);
                    for (double bt = 0.0; bt < regionBeats - 1.0e-6; bt += 0.25)
                    {
                        const int group = juce::jlimit (0, 3, (int) (bt / regionBeats * 4.0));
                        addHit (fx, toms[group], at (bt), level * vel (bt), 1.0, (int) (0.5 * spb), group * 0.2f - 0.3f);
                    }
                    break;
                }
                // the track's own snare, tuned down the chord in four steps (octave, fifth, third, root)
                const double semis[4] = { 0.0, -5.0, c.minor ? -9.0 : -8.0, -12.0 };
                for (double bt = 0.0; bt < regionBeats - 1.0e-6; bt += 0.25)
                {
                    const int group = juce::jlimit (0, 3, (int) (bt / regionBeats * 4.0));
                    addHit (fx, snare, at (bt), level * vel (bt), std::pow (2.0, semis[group] / 12.0), (int) (0.5 * spb));
                }
                break;
            }
        }
        // the music steps back while the fill plays
        const float duck = 1.0f - 0.45f * m.knob;
        rampGain (main, n - L, juce::jmin (L / 4, (int) (0.01 * c.sampleRate)), 1.0f, duck);
    }

    //--------------------------------------------------------------------------
    /** Half-Time: the first half of the last division, stretched to fill it (same pitch);
        Double-Time: the division squeezed into half and played twice; Tape Slow-Down: the
        first half at half speed (an octave down, like a record slowing). */
    void doHalfTime (const Move& m, const MoveContext& c, Buffer& b)
    {
        const int n = b.getNumSamples();
        const int L = moveLength (m, c, n);
        if (L < 2048) return;
        const int nc = b.getNumChannels();
        Buffer region (nc, L);
        for (int ch = 0; ch < nc; ++ch) region.copyFrom (ch, 0, b, ch, n - L, L);
        Buffer wet (nc, L);
        wet.clear();
        if (m.mode == 0)
        {
            Buffer half (nc, L / 2);
            for (int ch = 0; ch < nc; ++ch) half.copyFrom (ch, 0, region, ch, 0, L / 2);
            auto s = timeStretch (half, c.sampleRate, (double) L / (L / 2));
            for (int ch = 0; ch < nc; ++ch) wet.copyFrom (ch, 0, s, ch, 0, juce::jmin (L, s.getNumSamples()));
        }
        else if (m.mode == 1)
        {
            auto s = timeStretch (region, c.sampleRate, 0.5);
            const int h = juce::jmin (L / 2, s.getNumSamples());
            // two passes; the second starts a few ms early and crossfades over the end of the first
            const int xf = juce::jmin (h / 8, (int) (0.006 * c.sampleRate) + 1);
            for (int ch = 0; ch < nc; ++ch)
            {
                wet.copyFrom (ch, 0, s, ch, 0, h);
                const float* src = s.getReadPointer (ch);
                float* d = wet.getWritePointer (ch);
                const int start2 = h - xf;
                for (int i = 0; start2 + i < L && i < h; ++i)
                {
                    if (i < xf)
                    {
                        const float a = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) xf);
                        d[start2 + i] = d[start2 + i] * (1.0f - a) + src[i] * a;
                    }
                    else
                        d[start2 + i] = src[i];
                }
                // (the very end: the last few ms of the pass again, so the region stays full)
                for (int i = 2 * h - xf; i < L; ++i) d[i] = src[juce::jmin (h - 1, i - (h - xf))];
            }
        }
        else
        {
            for (int ch = 0; ch < nc; ++ch)
            {
                const float* x = region.getReadPointer (ch);
                float* y = wet.getWritePointer (ch);
                for (int i = 0; i < L; ++i) y[i] = readInterp (x, L, i * 0.5);
            }
        }
        const float mix = juce::jlimit (0.0f, 1.0f, m.knob);
        for (int ch = 0; ch < nc; ++ch)
        {
            float* d = b.getWritePointer (ch, n - L);
            const float* w = wet.getReadPointer (ch);
            for (int i = 0; i < L; ++i) d[i] += (w[i] - d[i]) * mix;
        }
        // ease in from the untouched audio
        const int xin = juce::jmin (L / 8, (int) (0.006 * c.sampleRate) + 1);
        for (int ch = 0; ch < nc; ++ch)
        {
            float* d = b.getWritePointer (ch, n - L);
            const float* o = region.getReadPointer (ch);
            for (int i = 0; i < xin; ++i)
            {
                const float a = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) xin);
                d[i] = o[i] + (d[i] - o[i]) * a;
            }
        }
    }

    //--------------------------------------------------------------------------
    /** Stop-Time: right before the seam everything drops away except one part: the low end,
        the top, the vocal (the centre's middle band), or just the drum hits. */
    void doStopTime (const Move& m, const MoveContext& c, Buffer& b)
    {
        const int n = b.getNumSamples();
        const int L = moveLength (m, c, n);
        if (L < 256) return;
        const int nc = b.getNumChannels();
        Buffer region (nc, L);
        for (int ch = 0; ch < nc; ++ch) region.copyFrom (ch, 0, b, ch, n - L, L);
        Buffer kept (nc, L);
        const double sr = c.sampleRate;
        if (m.mode == 0)
            kept = zeroPhaseLowpass (region, sr, 160.0);
        else if (m.mode == 1)
        {
            kept.makeCopyOf (region);
            const auto lo = zeroPhaseLowpass (region, sr, 2500.0);
            for (int ch = 0; ch < nc; ++ch) kept.addFrom (ch, 0, lo, ch, 0, L, -1.0f);
        }
        else if (m.mode == 2)
        {
            // the vocal: the centre (mid) between 250 Hz and 4 kHz
            Buffer mid (1, L);
            for (int i = 0; i < L; ++i) mid.setSample (0, i, 0.5f * (region.getSample (0, i) + region.getSample (juce::jmin (1, nc - 1), i)));
            const auto hi = zeroPhaseLowpass (mid, sr, 4000.0), lo = zeroPhaseLowpass (mid, sr, 250.0);
            for (int ch = 0; ch < nc; ++ch)
                for (int i = 0; i < L; ++i) kept.setSample (ch, i, hi.getSample (0, i) - lo.getSample (0, i));
        }
        else
        {
            // only the drum hits (the detected onsets, each ringing for a 1/16)
            std::vector<float> env ((size_t) L, 0.0f);
            const auto from = c.zoneStartInClip + (n - L);
            const double tau = 0.06 * sr;
            const int atk = (int) (0.001 * sr) + 1;
            if (c.drums != nullptr)
                for (auto* set : { &c.drums->snare.onsets, &c.drums->bass.onsets, &c.drums->hats.onsets })
                    for (auto s : *set)
                    {
                        const auto h = s - from;
                        if (h < -atk || h >= L) continue;
                        for (int i = juce::jmax (0, (int) h - atk); i < L; ++i)
                        {
                            const double dt = i - (double) h;
                            const float v = dt < 0 ? (float) (1.0 + dt / atk) : (float) std::exp (-dt / tau);
                            if (v < 0.005f) break;
                            env[(size_t) i] = juce::jmax (env[(size_t) i], v);
                        }
                    }
            for (int ch = 0; ch < nc; ++ch)
                for (int i = 0; i < L; ++i) kept.setSample (ch, i, region.getSample (ch, i) * env[(size_t) i]);
        }
        const float depth = juce::jlimit (0.0f, 1.0f, m.knob);
        const int fade = juce::jmin (L / 4, (int) (0.008 * sr) + 1);
        for (int ch = 0; ch < nc; ++ch)
        {
            float* d = b.getWritePointer (ch, n - L);
            for (int i = 0; i < L; ++i)
            {
                const float a = i < fade ? 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) fade) : 1.0f;
                const float target = region.getSample (ch, i) + (kept.getSample (ch, i) - region.getSample (ch, i)) * depth;
                d[i] = region.getSample (ch, i) + (target - region.getSample (ch, i)) * a;
            }
        }
    }


    //==========================================================================
    // Pro FX (page 5)
    //==========================================================================
    /** Short-time Fourier transform frames: periodic Hann window, 75% overlap (a Hann analysis and
        synthesis window then add up to 1.5 everywhere). */
    struct Stft
    {
        int order = 11, N = 2048, hop = 512, bins = 1025;
        std::unique_ptr<juce::dsp::FFT> fft;
        std::vector<float> win;
        std::vector<juce::dsp::Complex<float>> tin, tout;

        Stft (double sr, double windowMs, int hopDivisor = 4)
        {
            order = 8;
            while ((double) (1 << order) < sr * windowMs / 1000.0 && order < 15) ++order;
            N = 1 << order;
            hop = N / hopDivisor;
            bins = N / 2 + 1;
            fft = std::make_unique<juce::dsp::FFT> (order);
            win.resize ((size_t) N);
            for (int i = 0; i < N; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (twoPi * i / N));
            tin.resize ((size_t) N);
            tout.resize ((size_t) N);
        }
        /** Frames covering a signal of 'len' samples (frame f starts at f * hop - N). */
        int framesFor (int len) const { return (len + N) / hop + 1; }

        /** One windowed frame of x (zero outside [0, n)) into spec[0..bins). */
        void analyse (const float* x, int n, int start, std::complex<float>* spec)
        {
            for (int i = 0; i < N; ++i)
            {
                const int p = start + i;
                tin[(size_t) i] = { (p >= 0 && p < n) ? x[p] * win[(size_t) i] : 0.0f, 0.0f };
            }
            fft->perform (tin.data(), tout.data(), false);
            for (int k = 0; k < bins; ++k) spec[k] = { tout[(size_t) k].real(), tout[(size_t) k].imag() };
        }

        /** Inverse of one frame, windowed again and added into y at 'start' (gain applied). */
        void synthesise (const std::complex<float>* spec, float* y, int n, int start, float gain)
        {
            for (int k = 0; k < bins; ++k) tin[(size_t) k] = { spec[k].real(), spec[k].imag() };
            for (int k = bins; k < N; ++k) tin[(size_t) k] = { spec[N - k].real(), -spec[N - k].imag() };
            fft->perform (tin.data(), tout.data(), true);   // (JUCE's inverse already divides by N)
            for (int i = 0; i < N; ++i)
            {
                const int p = start + i;
                if (p >= 0 && p < n) y[p] += tout[(size_t) i].real() * win[(size_t) i] * gain;
            }
        }
    };

    /** The vocal, as well as it can be found in a finished stereo mix without a neural network:
        what's in the centre (both sides alike), sustained rather than percussive (a soft
        harmonic / percussive split by median filtering) and in the voice's range. The masks are
        soft and smoothed, so there's no watery "musical noise". Returns the vocal on both sides. */
    Buffer isolateVocal (const Buffer& in, double sr)
    {
        const int n = in.getNumSamples(), nc = in.getNumChannels();
        Buffer out (2, juce::jmax (1, n));
        out.clear();
        if (n < 256) return out;
        Stft st (sr, 46.0);
        const int N = st.N, H = st.hop, B = st.bins, F = st.framesFor (n);
        std::vector<std::complex<float>> sl ((size_t) (F * B)), sr2 ((size_t) (F * B));
        const float* l = in.getReadPointer (0);
        const float* r = in.getReadPointer (juce::jmin (1, nc - 1));
        for (int f = 0; f < F; ++f)
        {
            st.analyse (l, n, f * H - N, &sl[(size_t) (f * B)]);
            st.analyse (r, n, f * H - N, &sr2[(size_t) (f * B)]);
        }
        // the centre: how alike the two sides are, bin by bin (1 = the same, 0 = unrelated / one side)
        std::vector<float> mag ((size_t) (F * B)), mask ((size_t) (F * B));
        for (size_t i = 0; i < mag.size(); ++i)
        {
            const auto a = sl[i], b = sr2[i];
            const float pa = std::norm (a), pb = std::norm (b);
            const float sim = 2.0f * (a.real() * b.real() + a.imag() * b.imag()) / (pa + pb + 1.0e-12f);
            mask[i] = juce::jlimit (0.0f, 1.0f, (sim - 0.45f) / 0.45f);
            mag[i] = std::abs (0.5f * (a + b));
        }
        // sustained vs percussive: medians across time (17 frames) and across frequency (17 bins)
        constexpr int half = 8;
        std::vector<float> win (2 * half + 1);
        auto median = [&win] (int count) { std::nth_element (win.begin(), win.begin() + count / 2, win.begin() + count); return win[(size_t) (count / 2)]; };
        const double binHz = sr / N;
        for (int f = 0; f < F; ++f)
            for (int k = 0; k < B; ++k)
            {
                int cnt = 0;
                for (int d = -half; d <= half; ++d)
                    if (f + d >= 0 && f + d < F) win[(size_t) cnt++] = mag[(size_t) ((f + d) * B + k)];
                const float harm = median (cnt);
                cnt = 0;
                for (int d = -half; d <= half; ++d)
                    if (k + d >= 0 && k + d < B) win[(size_t) cnt++] = mag[(size_t) (f * B + k + d)];
                const float perc = median (cnt);
                const float hm = harm * harm / (harm * harm + perc * perc + 1.0e-12f);
                // the voice's range: in from ~140 Hz, full from 230 Hz to 7 kHz, sibilance kept at half
                const double hz = k * binHz;
                float band = (float) juce::jlimit (0.0, 1.0, (hz - 140.0) / 90.0);
                if (hz > 7000.0) band *= (float) juce::jmax (0.5, 1.0 - (hz - 7000.0) / 6000.0);
                mask[(size_t) (f * B + k)] *= hm * band;
            }
        // smoothed over 3 frames and 3 bins (no flicker)
        std::vector<float> sm (mask.size());
        for (int f = 0; f < F; ++f)
            for (int k = 0; k < B; ++k)
            {
                float acc = 0.0f, wsum = 0.0f;
                for (int df = -1; df <= 1; ++df)
                    for (int dk = -1; dk <= 1; ++dk)
                    {
                        const int ff = f + df, kk = k + dk;
                        if (ff < 0 || ff >= F || kk < 0 || kk >= B) continue;
                        const float w = (df == 0 ? 2.0f : 1.0f) * (dk == 0 ? 2.0f : 1.0f);
                        acc += mask[(size_t) (ff * B + kk)] * w;
                        wsum += w;
                    }
                sm[(size_t) (f * B + k)] = acc / wsum;
            }
        std::vector<std::complex<float>> spec ((size_t) B);
        float* y = out.getWritePointer (0);
        for (int f = 0; f < F; ++f)
        {
            for (int k = 0; k < B; ++k)
            {
                const size_t i = (size_t) (f * B + k);
                spec[(size_t) k] = 0.5f * (sl[i] + sr2[i]) * sm[i];
            }
            st.synthesise (spec.data(), y, n, f * H - N, 1.0f / 1.5f);
        }
        out.copyFrom (1, 0, out, 0, 0, n);
        return out;
    }

    /** Butterworth-style 4th-order high- / low-pass (two biquads), run over a buffer in place. */
    void butter4 (Buffer& b, int start, int len, double sr, double hz, bool high)
    {
        const double qs[2] = { 0.5412, 1.3066 };
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (double q : qs)
            {
                juce::IIRFilter f;
                f.setCoefficients (high ? juce::IIRCoefficients::makeHighPass (sr, hz, q) : juce::IIRCoefficients::makeLowPass (sr, hz, q));
                f.processSamples (b.getWritePointer (ch, start), len);
            }
    }

    void peakEq (Buffer& b, int start, int len, double sr, double hz, double q, double db)
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            juce::IIRFilter f;
            f.setCoefficients (juce::IIRCoefficients::makePeakFilter (sr, hz, q, (float) juce::Decibels::decibelsToGain (db)));
            f.processSamples (b.getWritePointer (ch, start), len);
        }
    }

    void shelfEq (Buffer& b, int start, int len, double sr, double hz, double db, bool high)
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            juce::IIRFilter f;
            const float g = (float) juce::Decibels::decibelsToGain (db);
            f.setCoefficients (high ? juce::IIRCoefficients::makeHighShelf (sr, hz, 0.707, g) : juce::IIRCoefficients::makeLowShelf (sr, hz, 0.707, g));
            f.processSamples (b.getWritePointer (ch, start), len);
        }
    }

    /** Runs a waveshaper at 4x the sample rate (linear-phase half-band filters, latency removed),
        so the harmonics it makes don't fold back down as harsh aliasing.
        shape (channel, position in the region 0..1, x) returns the shaped sample. */
    template <typename Shape>
    void shapeOversampled (Buffer& b, int start, int len, Shape&& shape)
    {
        const int nc = b.getNumChannels();
        if (len < 64 || nc == 0) return;
        juce::dsp::Oversampling<float> os ((size_t) nc, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        constexpr int block = 512;
        os.initProcessing ((size_t) block);
        os.reset();
        const int lat = (int) std::llround (os.getLatencyInSamples());
        const int total = len + lat;
        Buffer in (nc, total + block), res (nc, total + block);
        in.clear();
        res.clear();
        for (int ch = 0; ch < nc; ++ch) in.copyFrom (ch, 0, b, ch, start, len);
        for (int p = 0; p < total; p += block)
        {
            const int bl = juce::jmin (block, total - p);
            juce::dsp::AudioBlock<const float> ib (in.getArrayOfReadPointers(), (size_t) nc, (size_t) p, (size_t) bl);
            auto up = os.processSamplesUp (ib);
            const int un = (int) up.getNumSamples();
            for (int ch = 0; ch < nc; ++ch)
            {
                float* d = up.getChannelPointer ((size_t) ch);
                for (int i = 0; i < un; ++i)
                {
                    const double pos = juce::jlimit (0.0, 1.0, ((double) p + i * 0.25 - lat) / juce::jmax (1, len));
                    d[i] = shape (ch, pos, d[i]);
                }
            }
            juce::dsp::AudioBlock<float> ob (res.getArrayOfWritePointers(), (size_t) nc, (size_t) p, (size_t) bl);
            os.processSamplesDown (ob);
        }
        for (int ch = 0; ch < nc; ++ch) b.copyFrom (ch, start, res, ch, lat, len);
    }

    /** RMS over a short window, followed smoothly: used to keep a processed region at the level of
        the original (auto gain), so an effect sounds different, not just louder. */
    void matchLevelSmooth (Buffer& wet, const Buffer& dry, int start, int len, double sr, float extra = 1.0f)
    {
        const int w = juce::jmax (64, (int) (0.05 * sr));
        const int nc = wet.getNumChannels();
        std::vector<float> gain ((size_t) len, 1.0f);
        double ew = 0.0, ed = 0.0;
        const double a = 1.0 / w;
        for (int i = 0; i < len; ++i)
        {
            double sw = 0.0, sd = 0.0;
            for (int ch = 0; ch < nc; ++ch)
            {
                const float x = wet.getSample (ch, start + i), y = dry.getSample (juce::jmin (ch, dry.getNumChannels() - 1), start + i);
                sw += x * x; sd += y * y;
            }
            ew += (sw / nc - ew) * a;
            ed += (sd / nc - ed) * a;
            gain[(size_t) i] = ew > 1.0e-10 ? (float) std::sqrt (ed / ew) : 1.0f;
        }
        // smoothed both ways (no pumping on the attacks), and never more than +12 dB
        float g = gain.empty() ? 1.0f : gain[0];
        const float k = 1.0f / (float) w;
        for (int i = 0; i < len; ++i) { g += (gain[(size_t) i] - g) * k; gain[(size_t) i] = g; }
        for (int i = len - 1; i >= 0; --i) { g += (gain[(size_t) i] - g) * k; gain[(size_t) i] = juce::jmin (4.0f, g) * extra; }
        for (int ch = 0; ch < nc; ++ch)
        {
            float* d = wet.getWritePointer (ch, start);
            for (int i = 0; i < len; ++i) d[i] *= gain[(size_t) i];
        }
    }

    juce::int64 endOfBuildInClip (const MoveContext& c, int n) { return c.zoneStartInClip + n; }

    /** The level of a part while it sounds: the RMS of its louder half (10 ms blocks), so a word
        that fills only part of a division still reads at its own level. */
    float activeRms (const Buffer& b, int s0, int len, double sr)
    {
        const int blk = juce::jmax (16, (int) (0.01 * sr));
        std::vector<double> e;
        for (int p = s0; p + blk <= s0 + len; p += blk)
        {
            const float r = rmsOf (b, p, blk);
            e.push_back ((double) r * r);
        }
        if (e.empty()) return rmsOf (b, s0, len);
        std::sort (e.begin(), e.end(), std::greater<double>());
        const size_t half = juce::jmax ((size_t) 1, e.size() / 2);
        double acc = 0.0;
        for (size_t i = 0; i < half; ++i) acc += e[i];
        return (float) std::sqrt (acc / (double) half);
    }

    /** The whole length of a move that rings past the seam: its part before the seam plus its tail
        (both halves are made from the same render, so they join seamlessly). A move on the
        TIMELINE (its own region) ends inside the build instead. */
    int withTail (const Move& m, const MoveContext& c, int L)
    {
        if (m.customRegion) return L;
        return L + (int) std::llround (afterDropTailBeats (m, c.beatsPerBar, c.bpm()) * c.samplesPerBeat);
    }

    //--------------------------------------------------------------------------
    /** Vocal Throw: the vocal's last word (the last division before the seam) sent into tempo-synced
        echoes, a big plate, or both, ringing on over the new section. Only the vocal goes in: the
        beat and the rest of the mix are untouched. */
    int vocalThrowLength (const Move& m, const MoveContext& c)
    {
        return toSamples (regionLen (moveLengthBeats (m, c.beatsPerBar, c.bpm()), c), c);
    }

    Buffer vocalThrowSignal (const Move& m, const MoveContext& c, int L, int total, juce::int64 endInClip)
    {
        Buffer out (2, juce::jmax (1, total));
        out.clear();
        if (c.clip == nullptr || L < 256 || endInClip - L < 0 || endInClip > c.clip->getNumSamples()) return out;
        const double sr = c.sampleRate;
        // the word, found with a little context before it (the masks need a few frames)
        const int pre = (int) juce::jmin ((juce::int64) (0.35 * sr), endInClip - L);
        Buffer src (2, L + pre);
        for (int ch = 0; ch < 2; ++ch)
            src.copyFrom (ch, 0, *c.clip, juce::jmin (ch, c.clip->getNumChannels() - 1), (int) (endInClip - L - pre), L + pre);
        const auto voc = isolateVocal (src, sr);
        Buffer send (2, total);
        send.clear();
        for (int ch = 0; ch < 2; ++ch) send.copyFrom (ch, 0, voc, ch, pre, L);
        const int edge = juce::jmin (L / 4, (int) (0.006 * sr) + 1);
        send.applyGainRamp (0, edge, 0.0f, 1.0f);
        send.applyGainRamp (L - edge, edge, 1.0f, 0.0f);
        const float vocalRms = activeRms (send, 0, L, sr);
        if (vocalRms < 1.0e-5f) return out;   // (no vocal there: nothing to throw)
        // the send EQ every engineer puts on a throw: no lows, no harsh top
        butter4 (send, 0, L, sr, 320.0, true);
        butter4 (send, 0, L, sr, 9000.0, false);

        const float amount = juce::jlimit (0.0f, 1.0f, m.knob);
        Buffer echo (2, total), verb (2, total);
        echo.clear();
        verb.clear();
        if (m.mode == 0 || m.mode == 2)
        {
            // dotted-1/8 ping-pong: each repeat darker, a touch saturated and moving (no metallic sameness)
            const double D = juce::jmax (64.0, 0.75 * c.samplesPerBeat);
            DelayLine dl, dr;
            dl.prepare ((int) (D * 1.02) + 16);
            dr.prepare ((int) (D * 1.02) + 16);
            const float fb = 0.6f + 0.25f * amount;   // (about -3 dB a repeat at the default: it rings for a bar or two)
            const float lpC = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 6500.0f / (float) sr);
            const float hpC = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 220.0f / (float) sr);
            float lp[2] {}, hp[2] {};
            auto tone = [&] (float x, int k) { lp[k] += (x - lp[k]) * lpC; hp[k] += (lp[k] - hp[k]) * hpC; return lp[k] - hp[k]; };
            for (int i = 0; i < total; ++i)
            {
                const double wob = 1.0 + 0.0015 * std::sin (twoPi * 0.45 * i / sr);
                const float oL = dl.read (D * wob), oR = dr.read (D * (2.0 - wob));
                const float fL = tone (oL, 0), fR = tone (oR, 1);
                const float s = 0.5f * (send.getSample (0, i) + send.getSample (1, i));
                dl.push (s + std::tanh (fR * fb * 1.2f) / 1.2f);
                dr.push (std::tanh (fL * fb * 1.2f) / 1.2f);
                echo.setSample (0, i, oL);
                echo.setSample (1, i, oR);
            }
        }
        if (m.mode == 1 || m.mode == 2)
        {
            // a bright vocal plate with a 1/16-note pre-delay, so the word stays clear before the wash
            FdnReverb rv;
            auto s = atmosSettings (4, 0.6f + 0.4f * amount);
            s.rt60 = 3.0 + 4.0 * amount;
            s.predelayMs = juce::jlimit (10.0, 120.0, 0.25 * c.samplesPerBeat / sr * 1000.0);
            s.damping = 0.22;
            rv.prepare (sr, s);
            for (int i = 0; i < total; ++i)
            {
                const float in = 0.5f * (send.getSample (0, i) + send.getSample (1, i)) + (m.mode == 2 ? 0.5f * (echo.getSample (0, i) + echo.getSample (1, i)) * 0.5f : 0.0f);
                float l, r;
                rv.process (in, in, l, r);
                verb.setSample (0, i, l);
                verb.setSample (1, i, r);
            }
            butter4 (verb, 0, total, sr, 250.0, true);
        }
        if (m.mode == 0) out.makeCopyOf (echo);
        else if (m.mode == 1) out.makeCopyOf (verb);
        else
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                out.copyFrom (ch, 0, echo, ch, 0, total);
                out.applyGain (ch, 0, total, 0.8f);
                out.addFrom (ch, 0, verb, ch, 0, total, 0.75f);
            }
        }
        // level: the throw sits just under the vocal it came from (louder with the knob)
        const int meas0 = juce::jmin (total - 1, L / 2), measLen = juce::jmax (1, juce::jmin (total - meas0, (int) c.samplesPerBeat * 2));
        const float wetRms = rmsOf (out, meas0, measLen);
        if (wetRms > 1.0e-9f)
            out.applyGain (juce::jmin (8.0f, vocalRms * (0.3f + 0.5f * amount) / wetRms));
        fadeOutEnd (out, 0, total, juce::jmin (total / 3, (int) (0.25 * sr)));
        return out;
    }

    void doVocalThrow (const Move& m, const MoveContext& c, Buffer& main, Buffer& fx)
    {
        const int n = main.getNumSamples();
        const int L = juce::jmin (n, vocalThrowLength (m, c));
        if (L < 256) return;
        const auto e = vocalThrowSignal (m, c, L, withTail (m, c, L), endOfBuildInClip (c, n));
        for (int ch = 0; ch < 2; ++ch) fx.addFrom (ch, n - L, e, ch, 0, L);
    }

    //--------------------------------------------------------------------------
    /** Vocal Chop: the vocal is taken out of the last division before the seam and replaced by a
        chopped syllable of it: retriggered faster and faster (Stutter), climbing the song's scale
        (Scale Climb), or cut up forwards and backwards (Glitch). The beat carries on underneath. */
    void doVocalChop (const Move& m, const MoveContext& c, Buffer& main, Buffer& fx)
    {
        const int n = main.getNumSamples();
        const int L = moveLength (m, c, n);
        const double sr = c.sampleRate, spb = c.samplesPerBeat;
        if (L < (int) (0.5 * spb) || L < 1024) return;
        const int pre = juce::jmin (n - L, (int) (0.35 * sr));
        Buffer src (2, L + pre);
        for (int ch = 0; ch < 2; ++ch) src.copyFrom (ch, 0, main, juce::jmin (ch, main.getNumChannels() - 1), n - L - pre, L + pre);
        const auto voc = isolateVocal (src, sr);

        // the syllable: the loudest 1/8 of the vocal in the first half (on the 1/16 grid)
        const int S = juce::jmax (256, (int) (0.5 * spb));
        const int step16 = juce::jmax (64, (int) (0.25 * spb));
        int best = pre;
        float bestRms = -1.0f;
        for (int s = pre; s + S <= pre + juce::jmax (S, L / 2); s += step16)
        {
            const float r = rmsOf (voc, s, S);
            if (r > bestRms) { bestRms = r; best = s; }
        }
        if (bestRms < 1.0e-6f) return;   // no vocal here: leave it alone
        Buffer slice (2, S);
        for (int ch = 0; ch < 2; ++ch) slice.copyFrom (ch, 0, voc, ch, best, S);
        butter4 (slice, 0, S, sr, 160.0, true);

        // the vocal comes out (25 ms in), so the chops replace it
        const int xf = juce::jmin (L / 4, (int) (0.025 * sr));
        for (int ch = 0; ch < main.getNumChannels(); ++ch)
        {
            float* d = main.getWritePointer (ch, n - L);
            const float* v = voc.getReadPointer (juce::jmin (ch, 1), pre);
            for (int i = 0; i < L; ++i)
                d[i] -= v[i] * (i < xf ? 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) xf) : 1.0f);
        }

        // the pattern: (start, length, semitones, reversed) per hit
        struct Hit { int at, len; double semis; bool rev; };
        std::vector<Hit> hits;
        const double eighth = 0.5 * spb;
        if (m.mode == 0)
        {
            // 1/8s, then 1/16s, then 1/32s into the seam
            double p = 0.0;
            while (p < L - 32)
            {
                const double t = p / L;
                const double stepLen = t < 0.5 ? eighth : (t < 0.8 ? eighth * 0.5 : eighth * 0.25);
                hits.push_back ({ (int) p, (int) stepLen, 0.0, false });
                p += stepLen;
            }
        }
        else if (m.mode == 1)
        {
            // up the song's scale, one step per 1/8, reaching the octave at the seam
            const int majorSteps[8] = { 0, 2, 4, 5, 7, 9, 11, 12 }, minorSteps[8] = { 0, 2, 3, 5, 7, 8, 10, 12 };
            const int count = juce::jmax (1, (int) std::round (L / eighth));
            for (int j = 0; j < count; ++j)
            {
                const int deg = juce::jlimit (0, 7, (int) std::floor ((double) j * 8.0 / count));
                hits.push_back ({ (int) (j * eighth), (int) eighth, (double) (c.minor ? minorSteps[deg] : majorSteps[deg]), false });
            }
        }
        else
        {
            // glitch: 1/16 cuts, some backwards, some doubled, from the seed (the same every render)
            juce::Random rng ((juce::int64) m.seed + 7);
            const double sixteenth = 0.25 * spb;
            const int count = juce::jmax (1, (int) std::round (L / sixteenth));
            for (int j = 0; j < count; ++j)
            {
                const int at = (int) (j * sixteenth);
                const float pick = rng.nextFloat();
                if (pick < 0.18f && j > 0) continue;                                       // a rest
                if (pick < 0.40f) { hits.push_back ({ at, (int) (sixteenth * 0.5), 0.0, false }); hits.push_back ({ at + (int) (sixteenth * 0.5), (int) (sixteenth * 0.5), 0.0, false }); }
                else if (pick < 0.62f) hits.push_back ({ at, (int) sixteenth, 0.0, true });  // backwards
                else if (pick < 0.75f) hits.push_back ({ at, (int) sixteenth, -12.0, false });   // an octave down
                else hits.push_back ({ at, (int) sixteenth, 0.0, false });
            }
        }

        // pitched copies of the syllable, one per pitch used (studio-quality shifter)
        std::map<int, Buffer> pitched;
        for (auto& h : hits)
        {
            const int key = (int) std::round (h.semis * 100.0);
            if (pitched.count (key) != 0) continue;
            Buffer p (slice);
            if (std::abs (h.semis) > 0.01) pitchShiftHQ (p, sr, [s = h.semis] (int) { return s; });
            pitched.emplace (key, std::move (p));
        }

        Buffer chops (2, L);
        chops.clear();
        const int atk = (int) (0.003 * sr) + 1, rel = (int) (0.006 * sr) + 1;
        for (size_t j = 0; j < hits.size(); ++j)
        {
            const auto& h = hits[j];
            const int len = juce::jmin (h.len, S, L - h.at);
            if (len < 2 * (atk + rel)) continue;
            const auto& src2 = pitched.at ((int) std::round (h.semis * 100.0));
            // a little rise across the run, the last hits loudest
            const float g = 0.8f + 0.2f * (float) h.at / (float) L;
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* s = src2.getReadPointer (ch);
                float* d = chops.getWritePointer (ch, h.at);
                for (int i = 0; i < len; ++i)
                {
                    const float env = i < atk ? (float) i / atk : (i >= len - rel ? (float) (len - i) / rel : 1.0f);
                    const float v = h.rev ? s[len - 1 - i] : s[i];
                    d[i] += v * env * g;
                }
            }
        }
        // a short plate on the chops (they sit in the mix, not on top of it)
        {
            FdnReverb rv;
            auto s = atmosSettings (4, 0.25f);
            s.rt60 = 0.9;
            rv.prepare (sr, s);
            for (int i = 0; i < L; ++i)
            {
                float l, r;
                rv.process (chops.getSample (0, i), chops.getSample (1, i), l, r);
                chops.addSample (0, i, l * 0.35f);
                chops.addSample (1, i, r * 0.35f);
            }
        }
        const float vocRms = activeRms (voc, pre, L, sr);
        const float chopRms = activeRms (chops, 0, L, sr);
        if (chopRms > 1.0e-9f) chops.applyGain (juce::jmin (6.0f, vocRms * (0.55f + 0.6f * m.knob) / chopRms));
        fadeOutEnd (chops, 0, L, (int) (0.003 * sr) + 1);
        for (int ch = 0; ch < 2; ++ch) fx.addFrom (ch, n - L, chops, ch, 0, L);
    }

    //--------------------------------------------------------------------------
    /** Radio: the music squeezed into a small speaker (radio, telephone or megaphone), then full
        again on the drop. Knob = how small. Always 100% processed (no phasey half-mix); the level
        is kept, so it's the fullness on the drop that hits, not a volume jump. */
    void doRadio (const Move& m, const MoveContext& c, Buffer& b)
    {
        const int n = b.getNumSamples(), nc = b.getNumChannels();
        const int L = moveLength (m, c, n);
        if (L < 512) return;
        const double sr = c.sampleRate;
        const int s0 = n - L;
        const Buffer dry (b);
        Buffer w (nc, L);
        for (int ch = 0; ch < nc; ++ch) w.copyFrom (ch, 0, b, ch, s0, L);
        const double a = juce::jlimit (0.0, 1.0, (double) m.knob);
        // mode corners (at full amount), opened up towards full range as the knob goes down
        double hp = 280.0, lp = 4200.0, pkHz = 1600.0, pkQ = 0.9, pkDb = 5.0, drive = 2.0, width = 0.25;
        if (m.mode == 1) { hp = 450.0; lp = 3000.0; pkHz = 1400.0; pkQ = 1.2; pkDb = 7.0; drive = 3.5; width = 0.0; }
        if (m.mode == 2) { hp = 650.0; lp = 4500.0; pkHz = 2200.0; pkQ = 1.5; pkDb = 8.0; drive = 7.0; width = 0.0; }
        hp = 60.0 * std::pow (hp / 60.0, a);
        lp = 16000.0 * std::pow (lp / 16000.0, a);
        // narrow the image
        const float wd = (float) (1.0 - a * (1.0 - width));
        if (nc > 1)
            for (int i = 0; i < L; ++i)
            {
                const float l = w.getSample (0, i), r = w.getSample (1, i), mid = 0.5f * (l + r), side = 0.5f * (l - r) * wd;
                w.setSample (0, i, mid + side);
                w.setSample (1, i, mid - side);
            }
        butter4 (w, 0, L, sr, hp, true);
        butter4 (w, 0, L, sr, lp, false);
        peakEq (w, 0, L, sr, pkHz, pkQ, pkDb * a);
        if (m.mode == 2)
        {
            // the horn: a short comb gives it its honk
            const int d = juce::jmax (2, (int) (0.0009 * sr));
            for (int ch = 0; ch < nc; ++ch)
            {
                float* x = w.getWritePointer (ch);
                for (int i = L - 1; i >= d; --i) x[i] += 0.3f * x[i - d];
            }
        }
        // the small speaker breaking up, at 4x so it stays smooth
        const float g = (float) (1.0 + (drive - 1.0) * a);
        const float pk = juce::jmax (1.0e-4f, w.getMagnitude (0, L));
        const float pre = g / juce::jmax (0.25f, pk);
        shapeOversampled (w, 0, L, [pre] (int, double, float x) { return std::tanh (x * pre) / pre; });
        // the breakup's fizz and rumble, filtered again by the little speaker
        butter4 (w, 0, L, sr, hp, true);
        butter4 (w, 0, L, sr, lp * 1.1, false);
        // the same loudness (a touch under: a small speaker sounds quieter, which sells the slam)
        Buffer ref (nc, L);
        for (int ch = 0; ch < nc; ++ch) ref.copyFrom (ch, 0, dry, ch, s0, L);
        matchLevelSmooth (w, ref, 0, L, sr, (float) juce::Decibels::decibelsToGain (-1.5 * a));
        // in with a 15 ms crossfade, out hard on the seam
        const int xf = juce::jmin (L / 4, (int) (0.015 * sr));
        for (int ch = 0; ch < nc; ++ch)
        {
            float* d = b.getWritePointer (ch, s0);
            for (int i = 0; i < L; ++i)
            {
                const float k = i < xf ? 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) xf) : 1.0f;
                d[i] = d[i] + (w.getSample (ch, i) - d[i]) * k;
            }
        }
    }

    //--------------------------------------------------------------------------
    /** Freeze: the moment just before the last division is held (a spectral freeze: its sound,
        stretched with no rhythm in it), held steady, swelling or dying away into the seam, over the
        music. Knob = how much of the music it replaces. */
    void doFreeze (const Move& m, const MoveContext& c, Buffer& main)
    {
        const int n = main.getNumSamples(), nc = main.getNumChannels();
        const int L = moveLength (m, c, n);
        const double sr = c.sampleRate;
        if (L < 2048) return;
        const int s0 = n - L;
        Stft st (sr, 170.0, 8);   // a long window: smooth and full, no flutter
        const int N = st.N, H = st.hop, B = st.bins;
        // the captured moment: the end of the audio just before the freeze (3 frames, averaged)
        const int capEnd = juce::jmax (N, s0);
        std::vector<float> mag[2], refPow ((size_t) B, 0.0f);
        std::vector<std::complex<float>> spec ((size_t) B), last[2], prev[2], off[2];
        for (int ch = 0; ch < 2; ++ch)
        {
            mag[ch].assign ((size_t) B, 0.0f);
            last[ch].assign ((size_t) B, {});
            prev[ch].assign ((size_t) B, {});
        }
        for (int k3 = 0; k3 < 3; ++k3)
        {
            std::complex<float> both[2];
            std::vector<std::complex<float>> frame[2] = { std::vector<std::complex<float>> ((size_t) B), std::vector<std::complex<float>> ((size_t) B) };
            for (int ch = 0; ch < 2; ++ch)
            {
                st.analyse (main.getReadPointer (juce::jmin (ch, nc - 1)), n, capEnd - N - k3 * H, frame[ch].data());
                for (int k = 0; k < B; ++k) mag[ch][(size_t) k] += std::norm (frame[ch][(size_t) k]) / 3.0f;
                if (k3 == 0) last[ch] = frame[ch];
                if (k3 == 1) prev[ch] = frame[ch];
            }
            for (int k = 0; k < B; ++k)
            {
                both[0] = frame[0][(size_t) k] + frame[1][(size_t) k];
                refPow[(size_t) k] += std::norm (both[0]) / 3.0f;
            }
        }
        // no sub drone (the drop's kick hits harder after it), no DC: out below 60 Hz, full from 120 Hz
        double pFull = 0.0, pKept = 0.0;
        {
            const double binHz = sr / N;
            for (int ch = 0; ch < 2; ++ch)
                for (int k = 0; k < B; ++k)
                {
                    pFull += mag[ch][(size_t) k];
                    mag[ch][(size_t) k] = std::sqrt (mag[ch][(size_t) k]) * (float) juce::jlimit (0.0, 1.0, (k * binHz - 60.0) / 60.0);
                    pKept += (double) mag[ch][(size_t) k] * mag[ch][(size_t) k];
                }
        }
        if (pKept < 1.0e-10) return;
        // the bass it leaves out is made up for a little (up to 3 dB), so it isn't a hole in the track
        const float makeup = (float) juce::jlimit (1.0, std::sqrt (2.0), std::sqrt (pFull / pKept));

        // the notes in it: peaks standing 10 dB clear of what's around them. They ring on steadily,
        // their phases carried on from the moment itself (a phase-locked phase vocoder), the bins of
        // each note's main lobe locked to it. Everything else (noise, air, reverb) gets fresh random
        // phases every frame: the classic smooth freeze. Each side keeps its phase against the
        // two together, so the stereo picture stays as it was.
        std::vector<double> ph2 ((size_t) B), adv ((size_t) B, 0.0), prefix ((size_t) B + 1, 0.0);
        std::vector<float> rel ((size_t) B, 0.0f);
        std::vector<int> lock ((size_t) B, -1);
        for (int ch = 0; ch < 2; ++ch) off[ch].assign ((size_t) B, { 1.0f, 0.0f });
        for (int k = 0; k < B; ++k)
        {
            const auto r2 = last[0][(size_t) k] + last[1][(size_t) k];
            ph2[(size_t) k] = std::arg (r2);
            for (int ch = 0; ch < 2; ++ch)
                off[ch][(size_t) k] = std::polar (1.0f, std::arg (last[ch][(size_t) k]) - (float) ph2[(size_t) k]);
            prefix[(size_t) k + 1] = prefix[(size_t) k] + refPow[(size_t) k];
        }
        {
            auto sum = [&] (int a, int b) { a = juce::jlimit (0, B, a); b = juce::jlimit (0, B, b); return b > a ? prefix[(size_t) b] - prefix[(size_t) a] : 0.0; };
            const double binHz = sr / N;
            for (int p = juce::jmax (3, (int) std::ceil (80.0 / binHz)); p < B - 4; ++p)
            {
                const float v = refPow[(size_t) p];
                if (! (v > refPow[(size_t) p - 1] && v >= refPow[(size_t) p + 1]) || v < 1.0e-12f) continue;
                if (v < 10.0 * (sum (p - 12, p - 2) + sum (p + 3, p + 13)) / 20.0) continue;
                const double expected = twoPi * p * H / N;
                const double ph1 = std::arg (prev[0][(size_t) p] + prev[1][(size_t) p]);
                adv[(size_t) p] = expected + std::remainder (ph2[(size_t) p] - ph1 - expected, twoPi);
                lock[(size_t) p] = p;
                for (int dir = -1; dir <= 1; dir += 2)
                    for (int d = 1; d <= 3; ++d)
                    {
                        const int b = p + dir * d;
                        if (b < 1 || b >= B - 1 || lock[(size_t) b] >= 0 || refPow[(size_t) b] >= refPow[(size_t) (b - dir)]) break;
                        lock[(size_t) b] = p;
                        rel[(size_t) b] = (float) (ph2[(size_t) b] - ph2[(size_t) p]);
                    }
            }
        }
        // overlap-add of Hann frames at N/8 adds up to 3 for a note whose phase carries on, and to
        // sqrt (3 x 0.375) in level for random phases: both come out at the original level
        const float sumW2 = 0.375f * (float) N / (float) H;
        const float noteGain = 1.0f / sumW2, washGain = 1.0f / std::sqrt (sumW2 * 0.375f);
        Buffer fr (2, L);
        fr.clear();
        juce::Random rng ((juce::int64) m.seed + 101);
        const int F = (L + N) / H + 1;
        std::vector<std::complex<float>> out[2] = { std::vector<std::complex<float>> ((size_t) B), std::vector<std::complex<float>> ((size_t) B) };
        for (int f = 0; f < F; ++f)
        {
            // this frame starts at s0 + f*H - N; the last captured one started at capEnd - N
            const double dt = (double) (s0 - capEnd) + (double) f * H;
            for (int k = 0; k < B; ++k)
            {
                const int p = lock[(size_t) k];
                const double ph = p >= 0 ? ph2[(size_t) p] + adv[(size_t) p] / H * dt + rel[(size_t) k]
                                         : (double) rng.nextFloat() * twoPi;
                const auto e = std::polar (p >= 0 ? noteGain : washGain, (float) std::remainder (ph, twoPi));
                for (int ch = 0; ch < 2; ++ch)
                    out[ch][(size_t) k] = e * off[ch][(size_t) k] * mag[ch][(size_t) k];
            }
            for (int ch = 0; ch < 2; ++ch)
            {
                out[ch][0] = { 0.0f, 0.0f };
                out[ch][(size_t) (B - 1)] = { 0.0f, 0.0f };
                st.synthesise (out[ch].data(), fr.getWritePointer (ch), L, f * H - N, makeup);
            }
        }
        // shape: hold, swell into the seam, or fade away; in over 30 ms
        const float mix = juce::jlimit (0.0f, 1.0f, m.knob);
        const int xf = juce::jmin (L / 4, (int) (0.03 * sr));
        for (int ch = 0; ch < nc; ++ch)
        {
            float* d = main.getWritePointer (ch, s0);
            const float* z = fr.getReadPointer (juce::jmin (ch, 1));
            for (int i = 0; i < L; ++i)
            {
                const double t = (double) i / L;
                float env = 1.0f;
                if (m.mode == 1) env = (float) (0.55 + 0.6 * shapeCurve (m, t, 1.6));
                else if (m.mode == 2) env = (float) (1.0 - shapeCurve (m, t, 0.8));
                const float in = i < xf ? 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) xf) : 1.0f;
                const float w = mix * in;
                d[i] = d[i] * (1.0f - w) + z[i] * env * w;
            }
        }
    }

    //--------------------------------------------------------------------------
    /** Drive: saturation growing through the build (tape, tube or overdrive), at 4x the sample rate
        and kept at the same loudness, then gone on the drop. Knob = how hard it gets. */
    void doDrive (const Move& m, const MoveContext& c, Buffer& b)
    {
        const int n = b.getNumSamples(), nc = b.getNumChannels();
        const int L = moveLength (m, c, n);
        if (L < 512) return;
        const double sr = c.sampleRate;
        const int s0 = n - L;
        Buffer ref (nc, L);
        for (int ch = 0; ch < nc; ++ch) ref.copyFrom (ch, 0, b, ch, s0, L);
        // two bands, split without phase shift: the sub stays clean and tight (no mud from the
        // kick and bass rubbing against everything else), the rest is driven
        Buffer low = zeroPhaseLowpass (ref, sr, 120.0), w (nc, L);
        for (int ch = 0; ch < nc; ++ch)
        {
            w.copyFrom (ch, 0, ref, ch, 0, L);
            w.addFrom (ch, 0, low, ch, 0, L, -1.0f);
        }
        const float pk = juce::jmax (1.0e-4f, w.getMagnitude (0, L));
        const double maxDb = (m.mode == 2 ? 10.0 : 6.0) + (m.mode == 2 ? 24.0 : 18.0) * m.knob;
        // the curve of the drive along the build
        std::vector<float> amt ((size_t) L);
        for (int i = 0; i < L; ++i) amt[(size_t) i] = (float) shapeCurve (m, (double) i / L, 1.4);
        auto amountAt = [&amt, L] (double pos) { return amt[(size_t) juce::jlimit (0, L - 1, (int) (pos * L))]; };
        if (m.mode == 0)
        {
            // tape: pre-emphasis into the tape, de-emphasis after (the top saturates first, softly)
            shelfEq (w, 0, L, sr, 3500.0, 4.0, true);
            shapeOversampled (w, 0, L, [&] (int, double pos, float x)
            {
                const float g = (float) juce::Decibels::decibelsToGain (maxDb * amountAt (pos)) / pk * 0.5f;
                return std::tanh (x * g) / juce::jmax (1.0e-3f, g);
            });
            shelfEq (w, 0, L, sr, 3500.0, -4.0, true);
        }
        else if (m.mode == 1)
        {
            // tube: asymmetric (even harmonics: warm, thick), then a gentle top roll-off
            shapeOversampled (w, 0, L, [&] (int, double pos, float x)
            {
                const float a = amountAt (pos);
                const float g = (float) juce::Decibels::decibelsToGain (maxDb * a) / pk * 0.5f;
                const float bias = 0.18f * a;
                return (std::tanh ((x * g) + bias) - std::tanh (bias)) / juce::jmax (1.0e-3f, g);
            });
            butter4 (w, 0, L, sr, 13000.0, false);
        }
        else
        {
            // overdrive: a mid push into a harder clip, then a speaker-like top
            peakEq (w, 0, L, sr, 900.0, 0.8, 4.0);
            shapeOversampled (w, 0, L, [&] (int, double pos, float x)
            {
                const float a = amountAt (pos);
                const float g = (float) juce::Decibels::decibelsToGain (maxDb * a) / pk * 0.5f;
                const float y = x * g;
                const float clipped = y / std::pow (1.0f + std::pow (std::abs (y), 2.5f), 1.0f / 2.5f);   // a firm knee
                return clipped / juce::jmax (1.0e-3f, g);
            });
            peakEq (w, 0, L, sr, 900.0, 0.8, -2.0);
            butter4 (w, 0, L, sr, 7500.0, false);
        }
        // the sub: a little warmth on tape and tube, tucked under on overdrive (tighter)
        const float lowPk = juce::jmax (1.0e-4f, low.getMagnitude (0, L));
        for (int ch = 0; ch < nc; ++ch)
        {
            float* lo = low.getWritePointer (ch);
            for (int i = 0; i < L; ++i)
            {
                const float a = amt[(size_t) i];
                if (m.mode == 2) { lo[i] *= 1.0f - 0.35f * a; continue; }
                const float g = (1.0f + 1.5f * a) / lowPk;
                lo[i] = std::tanh (lo[i] * g) / g;
            }
            w.addFrom (ch, 0, low, ch, 0, L);
        }
        if (m.mode == 0) shelfEq (w, 0, L, sr, 110.0, 1.5, false);   // tape's low bump
        // the same loudness as the music, a little more as it builds
        matchLevelSmooth (w, ref, 0, L, sr);
        for (int ch = 0; ch < nc; ++ch)
        {
            float* d = b.getWritePointer (ch, s0);
            for (int i = 0; i < L; ++i)
            {
                const float a = amt[(size_t) i];
                const float k = juce::jmin (1.0f, a * 4.0f);   // clean at the start, all driven soon after
                d[i] = d[i] + (w.getSample (ch, i) * (1.0f + 0.12f * a) - d[i]) * k;
            }
        }
    }

    //--------------------------------------------------------------------------
    /** Key Resonator: the music rings a set of tuned resonators (the key's root, fifth, octave and
        third), feeding back more and more into the drop and ringing on a moment after it.
        Metallic (bright combs), Strings (warm, damped like a plucked string) or Glass (high and pure). */
    int resonatorTailSamples (const MoveContext& c) { return (int) (c.beatsPerBar * c.samplesPerBeat); }

    Buffer resonatorSignal (const Move& m, const MoveContext& c, int L, int total, juce::int64 endInClip)
    {
        Buffer out (2, juce::jmax (1, total));
        out.clear();
        if (c.clip == nullptr || L < 512 || endInClip - L < 0 || endInClip > c.clip->getNumSamples()) return out;
        const double sr = c.sampleRate;
        Buffer ex (2, total);
        ex.clear();
        for (int ch = 0; ch < 2; ++ch)
            ex.copyFrom (ch, 0, *c.clip, juce::jmin (ch, c.clip->getNumChannels() - 1), (int) (endInClip - L), L);
        butter4 (ex, 0, L, sr, m.mode == 2 ? 900.0 : 220.0, true);
        ex.applyGainRamp (L - juce::jmin (L / 8, (int) (0.01 * sr)), juce::jmin (L / 8, (int) (0.01 * sr)), 1.0f, 0.0f);

        const double root = c.rootHz (m.mode == 2 ? 440.0 : 110.0, m.mode == 2 ? 440.0 : 110.0);
        const int third = c.minor ? 3 : 4;
        std::vector<int> notes;
        if (m.mode == 0) notes = { 0, 7, 12, 12 + third, 19, 24 };
        else if (m.mode == 1) notes = { 0, 7, 12, 12 + third, 19 };
        else notes = { 0, 7, 12, 12 + third, 19 };
        const double damp = m.mode == 0 ? 0.12 : (m.mode == 1 ? 0.45 : 0.05);   // loop low-pass: 0 = bright
        const double gMax = m.mode == 1 ? 0.993 : 0.996;
        for (size_t v = 0; v < notes.size(); ++v)
        {
            const double f = root * std::pow (2.0, notes[v] / 12.0);
            if (f > sr * 0.2) continue;
            // the loop's low-pass adds about half a sample of delay per pole: tuned out
            const double D = juce::jmax (4.0, sr / f - (damp > 0.0 ? damp / (1.0 - damp) : 0.0));
            DelayLine dl;
            dl.prepare ((int) D + 8);
            float lpState = 0.0f, dc1 = 0.0f, dcy = 0.0f;
            const float pan = notes.size() > 1 ? -0.6f + 1.2f * (float) v / (float) (notes.size() - 1) : 0.0f;
            const float gl = std::sqrt (0.5f * (1.0f - pan)), gr = std::sqrt (0.5f * (1.0f + pan));
            for (int i = 0; i < total; ++i)
            {
                const double t = juce::jmin (1.0, (double) i / L);
                const double g = 0.9 + (gMax - 0.9) * shapeCurve (m, t, 0.7);
                const float x = 0.5f * (ex.getSample (0, i) + ex.getSample (1, i)) * 0.02f;   // (small: the loop stays clean)
                const float back = dl.read (D);
                lpState = (float) ((1.0 - damp) * back + damp * lpState);
                float y = x + (float) g * lpState;
                y = std::tanh (y * 0.8f) / 0.8f;        // never runs away
                dl.push (y);
                // DC blocker on the way out
                const float o = y - dc1 + 0.995f * dcy;
                dc1 = y; dcy = o;
                out.addSample (0, i, o * gl);
                out.addSample (1, i, o * gr);
            }
        }
        // the ring under the music: rising with the curve, at a level set by the knob
        const int measLen = juce::jmax (1, juce::jmin (L, (int) c.samplesPerBeat));
        const float r = rmsOf (out, L - measLen, measLen);
        if (r < 1.0e-9f) return out;
        out.applyGain (c.refRms * (0.2f + 0.5f * m.knob) / r);
        for (int i = 0; i < total; ++i)
        {
            const double t = (double) i / L;
            const float swell = t < 1.0 ? (float) shapeCurve (m, t, 1.3) : 1.0f;
            // after the seam it dies away over the tail
            const float tail = t < 1.0 ? 1.0f : (float) std::exp (-5.0 * (i - L) / (double) juce::jmax (1, total - L));
            out.setSample (0, i, out.getSample (0, i) * swell * tail);
            out.setSample (1, i, out.getSample (1, i) * swell * tail);
        }
        fadeOutEnd (out, 0, total, juce::jmin (total / 4, (int) (0.05 * sr)));
        return out;
    }

    void doResonator (const Move& m, const MoveContext& c, Buffer& main, Buffer& fx)
    {
        const int n = main.getNumSamples();
        const int L = moveLength (m, c, n);
        if (L < 512) return;
        const auto e = resonatorSignal (m, c, L, withTail (m, c, L), endOfBuildInClip (c, n));
        for (int ch = 0; ch < 2; ++ch) fx.addFrom (ch, n - L, e, ch, 0, L);
    }

    //--------------------------------------------------------------------------
    /** Downlifter (after the seam): falling filtered noise, a sub dropping in pitch, or both. */
    void renderDownlifter (const Move& m, const MoveContext& c, Buffer& post, int T)
    {
        const double sr = c.sampleRate;
        Buffer layer = sfx::downlifter (sr, T, m.mode, keyOf (c), m.seed);
        const int atk = (int) (0.004 * sr) + 1;
        for (int ch = 0; ch < 2; ++ch)
        {
            float* d = layer.getWritePointer (ch);
            for (int i = 0; i < T; ++i)
                d[i] *= (float) (1.0 - shapeCurve (m, (double) i / T, 0.55)) * (i < atk ? (float) i / atk : 1.0f);
        }
        fadeOutEnd (layer, 0, T, (int) (0.01 * sr) + 1);
        addMatched (post, layer, 0, 0, juce::jmax (1, T / 4), c.refRms * (0.35f + 0.75f * m.knob));
    }
}

//==============================================================================
Buffer timeStretched (const Buffer& in, double sr, double ratio) { return timeStretch (in, sr, ratio); }
void pitchShifted (Buffer& b, double sr, double semis) { pitchShiftHQ (b, sr, [semis] (int) { return semis; }); }
Buffer zeroPhaseLowpassed (const Buffer& in, double sr, double fc) { return zeroPhaseLowpass (in, sr, fc); }
Buffer vocalIsolated (const Buffer& in, double sr) { return isolateVocal (in, sr); }

//==============================================================================
double afterDropTailBeats (const Move& m, double bpb, double bpm)
{
    if (m.type == MoveType::EchoOut)   // the echoes ring on for 1 to 4 bars, with the feedback
        return bpb * (1.0 + 3.0 * juce::jlimit (0.0f, 1.0f, m.knob));
    if (m.type == MoveType::VocalThrow)   // the throw rings on for 2 to 3 bars
        return bpb * (2.0 + juce::jlimit (0.0f, 1.0f, m.knob));
    if (m.type == MoveType::Resonator)    // the ring dies away over a bar
        return bpb;
    const double beats = moveLengthBeats (m, bpb, bpm);
    return m.type == MoveType::Impact ? juce::jmax (bpb, beats) : juce::jmax (bpb * 0.5, beats);
}

void renderAfterDrop (const Move& m, const MoveContext& c, Buffer& post)
{
    if (! m.enabled || ! (playsAfterDrop (m.type) || ringsPastSeam (m.type))) return;
    const double sr = c.sampleRate;
    const double tailBeats = c.lengthOverride >= 0.0 ? c.lengthOverride : afterDropTailBeats (m, c.beatsPerBar, c.bpm());
    const int T = juce::jmin (post.getNumSamples(), (int) std::llround (tailBeats * c.samplesPerBeat));
    if (T < 256) return;
    if (m.type == MoveType::EchoOut)
    {
        // the echoes after the seam (the ones before it were added by applyMove)
        const int L = echoOutLength (m, c);
        if (L < 64) return;
        const auto e = echoOutSignal (m, c, L, L + T);
        for (int ch = 0; ch < 2; ++ch) post.addFrom (ch, 0, e, ch, L, T, 0.85f);   // a touch under the new section
        return;
    }
    if (m.type == MoveType::VocalThrow || m.type == MoveType::Resonator)
    {
        // the part after the seam (the part before it was added by applyMove)
        const bool vt = m.type == MoveType::VocalThrow;
        int L = vocalThrowLength (m, c);
        if (c.dropInClip > c.zoneStartInClip) L = (int) juce::jmin ((juce::int64) L, c.dropInClip - c.zoneStartInClip);
        if (L < 512 || c.dropInClip < 0) return;
        const int total = juce::jmax (L + T, withTail (m, c, L));
        const auto e = vt ? vocalThrowSignal (m, c, L, total, c.dropInClip) : resonatorSignal (m, c, L, total, c.dropInClip);
        // (the build's own end is faded out over a few samples at the drop: this half fades in to meet it)
        const int fadeIn = juce::jmin (T / 4, (int) (0.004 * sr) + 1);
        for (int ch = 0; ch < 2; ++ch)
        {
            const float* src = e.getReadPointer (ch, L);
            float* d = post.getWritePointer (ch);
            for (int i = 0; i < T; ++i)
                d[i] += src[i] * (i < fadeIn ? (float) i / (float) fadeIn : 1.0f);
        }
        return;
    }
    if (m.type == MoveType::Downlifter && c.userSample == nullptr)
    {
        renderDownlifter (m, c, post, T);
        return;
    }
    const float level = 0.45f + 0.65f * m.knob;
    const int firstHalfSec = juce::jmin (T, (int) (0.5 * sr));

    // your own sample on the downbeat: its attack lands right on the drop
    if (c.userSample != nullptr)
    {
        Buffer smp = trimmedSample (*c.userSample, false);
        if (smp.getNumSamples() < 64) return;
        const int len = juce::jmin (T, smp.getNumSamples());
        Buffer hit (2, len);
        for (int ch = 0; ch < 2; ++ch) hit.copyFrom (ch, 0, smp, ch, 0, len);
        const int rel = len < smp.getNumSamples() ? juce::jmin (len / 4, (int) (0.08 * sr)) : juce::jmin (len / 8, (int) (0.002 * sr) + 1);
        hit.applyGainRamp (len - rel, rel, 1.0f, 0.0f);
        const int win = juce::jmin (len, firstHalfSec);
        const float target = m.type == MoveType::Boom ? juce::jlimit (c.refRms * 0.5f, c.refRms * 1.2f, c.lowRms * 2.0f) * level
                                                      : c.refRms * 1.4f * level;
        addMatched (post, hit, 0, 0, win, target);
        return;
    }

    if (m.type == MoveType::Boom)
    {
        Buffer boom = sfx::subBoom (sr, T, m.mode, keyOf (c));
        addMatched (post, boom, 0, 0, firstHalfSec, juce::jlimit (c.refRms * 0.5f, c.refRms * 1.2f, c.lowRms * 2.0f) * level);
        return;
    }

    // Impact: punch + sub on the root, a body ringing on the key's chord, the crack, a crash
    auto h = sfx::impact (sr, T, m.mode, keyOf (c), m.seed);
    Buffer& hit = h.dry;
    // a room on everything but the sub
    {
        FdnReverb rv;
        auto st = atmosSettings (0, 0.45f);
        rv.prepare (sr, st);
        for (int i = 0; i < T; ++i)
        {
            float l, r;
            rv.process (h.send.getSample (0, i), h.send.getSample (1, i), l, r);
            hit.addSample (0, i, l * 0.55f);
            hit.addSample (1, i, r * 0.55f);
        }
    }
    const int rel = juce::jmin (T / 4, (int) (0.08 * sr));
    hit.applyGainRamp (T - rel, rel, 1.0f, 0.0f);
    addMatched (post, hit, 0, 0, firstHalfSec, c.refRms * 1.4f * level);
}

std::pair<double, double> moveRegion (const Move& m, double Z, double bpb, double bpm)
{
    if (m.customRegion)
        return { m.regionStart, m.regionEnd };
    const double L = moveLengthBeats (m, bpb, bpm);
    const auto last = [Z] (double len) { return std::make_pair (-juce::jmin (Z, len), 0.0); };
    switch (m.type)
    {
        case MoveType::Reverse:   return m.mode == 2 ? last (Z) : last (L);
        case MoveType::Stutter:   return last (stutterSpanBeats (m.knob, bpb));
        case MoveType::TapeStop:
        case MoveType::Riser:
        case MoveType::Gap:
        case MoveType::Bitcrush:
        case MoveType::Phaser:
        case MoveType::Width:
        case MoveType::Scratch:
        case MoveType::PreVerb:   return last (L);
        case MoveType::DelayThrow: return m.mode == 0 ? last (bpb) : last (Z);
        case MoveType::RevCrash:  return last (m.mode == 1 ? juce::jmin (L, 2.0) : L);
        case MoveType::DrumMoves: return m.mode == 0 ? last (4.0 * bpb) : (m.mode == 2 ? last (2.0 * bpb) : last (Z));
        case MoveType::Bass808:   return last (m.mode == 0 ? bpb * 0.5 : bpb);
        case MoveType::Hats:      return last (4.0 * bpb);
        case MoveType::Impact:
        case MoveType::Boom:
        case MoveType::Downlifter: return { 0.0, afterDropTailBeats (m, bpb, bpm) };
        case MoveType::FilterHandoff:
        case MoveType::BassSwap:
        case MoveType::ReverseIn:
        case MoveType::DrumFill:
        case MoveType::HalfTime:
        case MoveType::StopTime:  return last (L);
        case MoveType::EchoOut:   return last (2.0 * L);
        case MoveType::VocalThrow: case MoveType::VocalChop: case MoveType::Radio:
        case MoveType::Freeze: case MoveType::Drive: case MoveType::Resonator: return last (L);
        default:                  return last (Z);   // chops, pitch, filter, atmos, pump: the whole build
    }
}

void applyMove (const Move& m, const MoveContext& c, Buffer& main, Buffer& fx)
{
    if (! m.enabled || main.getNumSamples() < 64)
        return;

    // the fx layer only needs processing once something has been added to it
    const bool fxLive = fx.getMagnitude (0, fx.getNumSamples()) > 0.0f;

    switch (m.type)
    {
        case MoveType::Reverse:   doReverse (m, c, main, false); if (fxLive) doReverse (m, c, fx, true); break;
        case MoveType::Chops:     doChops (m, c, main);    if (fxLive) doChops (m, c, fx);    break;
        case MoveType::Stutter:   doStutter (m, c, main);  if (fxLive) doStutter (m, c, fx);  break;
        case MoveType::Pitch:     doPitch (m, c, main);    if (fxLive) doPitch (m, c, fx);    break;
        case MoveType::TapeStop:  doTapeStop (m, c, main); if (fxLive) doTapeStop (m, c, fx); break;
        case MoveType::Filter:    doFilter (m, c, main);   if (fxLive) doFilter (m, c, fx);   break;
        case MoveType::DrumMoves: doDrumMoves (m, c, main, fx); break;
        case MoveType::Bass808:   do808 (m, c, fx); break;
        case MoveType::Hats:      doHats (m, c, fx); break;
        case MoveType::Atmos:     doAtmos (m, c, main, fx); break;
        case MoveType::Riser:     doRiser (m, c, fx); break;
        case MoveType::RevCrash:  doRevCrash (m, c, fx); break;
        case MoveType::Pump:      doPump (m, c, main); break;
        case MoveType::Gap:       doGap (m, c, main); break;
        case MoveType::DelayThrow: doDelay (m, c, main, fx); break;
        case MoveType::Bitcrush:  doBitcrush (m, c, main); if (fxLive) doBitcrush (m, c, fx); break;
        case MoveType::Phaser:    doPhaser (m, c, main);   if (fxLive) doPhaser (m, c, fx);   break;
        case MoveType::Width:     doWidth (m, c, main);    if (fxLive) doWidth (m, c, fx);    break;
        case MoveType::Scratch:
            if (fxLive) doVinyl (m, c, fx, nullptr, false);
            doVinyl (m, c, main, &fx, true);   // the brake's crackle goes to the fx layer
            break;
        case MoveType::PreVerb:   doPreVerb (m, c, fx); break;
        case MoveType::FilterHandoff: doFilterHandoff (m, c, main); if (fxLive) doFilterHandoff (m, c, fx); break;
        case MoveType::BassSwap:  doBassSwap (m, c, main); break;
        case MoveType::EchoOut:   doEchoOut (m, c, main, fx); break;
        case MoveType::ReverseIn: doReverseIn (m, c, main, fx); break;
        case MoveType::DrumFill:  doDrumFill (m, c, main, fx); break;
        case MoveType::HalfTime:  doHalfTime (m, c, main); if (fxLive) doHalfTime (m, c, fx); break;
        case MoveType::StopTime:  doStopTime (m, c, main); if (fxLive) doStopTime (m, c, fx); break;
        case MoveType::VocalThrow: doVocalThrow (m, c, main, fx); break;
        case MoveType::VocalChop: doVocalChop (m, c, main, fx); break;
        case MoveType::Radio:     doRadio (m, c, main);  if (fxLive) doRadio (m, c, fx);  break;
        case MoveType::Freeze:    doFreeze (m, c, main); if (fxLive) doFreeze (m, c, fx); break;
        case MoveType::Drive:     doDrive (m, c, main);  if (fxLive) doDrive (m, c, fx);  break;
        case MoveType::Resonator: doResonator (m, c, main, fx); break;
        case MoveType::Impact:
        case MoveType::Boom:
        case MoveType::Downlifter: break;   // rendered after the drop (renderAfterDrop)
        default: break;
    }
}

} // namespace km
