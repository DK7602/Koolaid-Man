#include "SoundDesign.h"
#include "Model.h"

namespace km::sfx
{
namespace
{
    constexpr double pi = juce::MathConstants<double>::pi;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    /** Fast white noise in -1..1 (xorshift). */
    struct Noise
    {
        juce::uint32 s;
        explicit Noise (juce::uint32 seed) : s (seed * 2654435761u + 0x9e3779b9u)
        {
            if (s == 0) s = 1;
            for (int i = 0; i < 4; ++i) next();
        }
        float next()
        {
            s ^= s << 13; s ^= s >> 17; s ^= s << 5;
            return (float) (juce::int32) s * (1.0f / 2147483648.0f);
        }
    };

    /** TPT state-variable filter in double precision (stays clean at the very high Q of a ringing mode). */
    struct Svf
    {
        double ic1 = 0, ic2 = 0, g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0;
        double v1 = 0, v2 = 0, in = 0;
        void set (double sr, double hz, double q)
        {
            hz = juce::jlimit (10.0, sr * 0.49, hz);
            g = std::tan (pi * hz / sr);
            k = 1.0 / juce::jmax (0.05, q);
            a1 = 1.0 / (1.0 + g * (g + k)); a2 = g * a1; a3 = g * a2;
        }
        void tick (double x)
        {
            const double v3 = x - ic2;
            v1 = a1 * ic1 + a2 * v3;
            v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0 * v1 - ic1; ic2 = 2.0 * v2 - ic2;
            in = x;
        }
        double lp() const { return v2; }
        double bp() const { return v1 * k; }   // unity gain at the centre
        double hp() const { return in - k * v1 - v2; }
    };

    /** exp (-t / tau) as a running product. */
    struct Decay
    {
        double v = 1.0, k = 0.0;
        Decay (double tauSeconds, double sr) : k (std::exp (-1.0 / juce::jmax (1.0e-5, tauSeconds * sr))) {}
        double next() { const double r = v; v *= k; return r; }
    };

    /** A ringing mode's Q from how long it rings (T60 = 6.91 / (pi x bandwidth)). */
    double qFor (double hz, double t60) { return juce::jmax (0.5, pi * hz * t60 / 6.91); }

    double rms (const Buffer& b)
    {
        double s = 0.0;
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i) s += (double) b.getSample (ch, i) * b.getSample (ch, i);
        return std::sqrt (s / juce::jmax (1, b.getNumSamples() * b.getNumChannels()));
    }

    void toPeak (Buffer& b, float peak)
    {
        const float m = b.getMagnitude (0, b.getNumSamples());
        if (m > 1.0e-9f) b.applyGain (peak / m);
    }

    void toRms (Buffer& b, double target)
    {
        const double r = rms (b);
        if (r > 1.0e-12) b.applyGain ((float) (target / r));
    }

    void addInto (Buffer& dest, const Buffer& src, float gain)
    {
        const int n = juce::jmin (dest.getNumSamples(), src.getNumSamples());
        for (int ch = 0; ch < dest.getNumChannels(); ++ch)
            dest.addFrom (ch, 0, src, juce::jmin (ch, src.getNumChannels() - 1), 0, n, gain);
    }

    /** Sets the stereo width: 0 = mono, 1 = as is. w is read per sample. */
    template <typename WidthFn>
    void width (Buffer& b, WidthFn&& w)
    {
        auto* l = b.getWritePointer (0);
        auto* r = b.getWritePointer (1);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float m = 0.5f * (l[i] + r[i]), s = 0.5f * (l[i] - r[i]) * (float) w (i);
            l[i] = m + s; r[i] = m - s;
        }
    }

    /** Gentle saturation (glues the layers, rounds the peaks). Input around peak 1. */
    void saturate (Buffer& b, float drive)
    {
        const float norm = 1.0f / std::tanh (drive);
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            auto* d = b.getWritePointer (ch);
            for (int i = 0; i < b.getNumSamples(); ++i) d[i] = std::tanh (drive * d[i]) * norm;
        }
    }

    void highPass (Buffer& b, double sr, double hz, int poles = 2)
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            Svf f[2];
            for (auto& x : f) x.set (sr, hz, 0.707);
            auto* d = b.getWritePointer (ch);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                double v = d[i];
                for (int p = 0; p < poles / 2; ++p) { f[p].tick (v); v = f[p].hp(); }
                d[i] = (float) v;
            }
        }
    }

    void fadeEnds (Buffer& b, double sr, double inMs, double outMs)
    {
        const int n = b.getNumSamples();
        const int fi = juce::jmin (n / 4, (int) (inMs * 0.001 * sr)), fo = juce::jmin (n / 4, (int) (outMs * 0.001 * sr) + 1);
        if (fi > 0) b.applyGainRamp (0, fi, 0.0f, 1.0f);
        if (fo > 0) b.applyGainRamp (n - fo, fo, 1.0f, 0.0f);
    }

    /** PolyBLEP sawtooth (alias-suppressed). */
    struct Saw
    {
        double phase = 0.0;
        static double blep (double t, double dt)
        {
            if (t < dt) { t /= dt; return t + t - t * t - 1.0; }
            if (t > 1.0 - dt) { t = (t - 1.0) / dt; return t * t + t + t + 1.0; }
            return 0.0;
        }
        double next (double freq, double sr)
        {
            const double dt = juce::jlimit (1.0e-6, 0.45, freq / sr);
            const double v = 2.0 * phase - 1.0 - blep (phase, dt);
            phase += dt;
            if (phase >= 1.0) phase -= 1.0;
            return v;
        }
    };

    /** Moves a frequency to the nearest note of the key's scale (natural minor or major), then
        'cents' off it. Unchanged when the key is unknown. */
    double snapToScale (double hz, const Key& key, double cents)
    {
        if (! key.known()) return hz;
        static const int minorScale[7] = { 0, 2, 3, 5, 7, 8, 10 }, majorScale[7] = { 0, 2, 4, 5, 7, 9, 11 };
        const int* scale = key.minor ? minorScale : majorScale;
        const double midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
        double best = midi, bestDist = 1.0e9;
        for (int m = (int) std::floor (midi) - 2; m <= (int) std::ceil (midi) + 2; ++m)
        {
            const int deg = ((m - key.tonic) % 12 + 12) % 12;
            if (std::find (scale, scale + 7, deg) == scale + 7) continue;
            if (std::abs (m - midi) < bestDist) { bestDist = std::abs (m - midi); best = m; }
        }
        return 440.0 * std::pow (2.0, (best - 69.0 + cents / 100.0) / 12.0);
    }

    /** The key's chord (root, third, fifth) over the octaves from lo to hi: the notes noise is
        tuned to. Empty when the key is unknown (the noise stays neutral). */
    std::vector<double> chordTones (const Key& key, double lo, double hi)
    {
        std::vector<double> f;
        if (! key.known()) return f;
        const double root = key.rootHz (lo, lo);
        for (double r = root / 2.0; r < hi; r *= 2.0)
            for (int semis : { 0, key.third(), 7 })
            {
                const double x = interval (r, semis);
                if (x >= lo && x < hi) f.push_back (x);
            }
        return f;
    }

    /** Runs noise through ringing filters on the key's chord, so the noise "sings" the chord.
        Returns the resonance alone (the caller mixes it under the noise). */
    Buffer tunedResonance (const Buffer& in, double sr, const std::vector<double>& tones, double t60)
    {
        Buffer out (in.getNumChannels(), in.getNumSamples());
        out.clear();
        if (tones.empty()) return out;
        for (int ch = 0; ch < in.getNumChannels(); ++ch)
        {
            std::vector<Svf> res (tones.size());
            for (size_t k = 0; k < tones.size(); ++k)
                res[k].set (sr, tones[k] * (ch == 0 ? 0.9985 : 1.0015), qFor (tones[k], t60));   // a hair apart = width
            const auto* s = in.getReadPointer (ch);
            auto* d = out.getWritePointer (ch);
            for (int i = 0; i < in.getNumSamples(); ++i)
            {
                double v = 0.0;
                for (auto& r : res) { r.tick (s[i]); v += r.bp(); }
                d[i] = (float) v;
            }
        }
        return out;
    }

    /** Swept band-pass noise (the core of noise risers and downlifters). fc(t) for t in 0..1. */
    template <typename FreqFn, typename QFn>
    Buffer sweptNoise (double sr, int len, juce::uint32 seed, FreqFn&& fc, QFn&& q)
    {
        Buffer b (2, len);
        for (int ch = 0; ch < 2; ++ch)
        {
            Noise nz (seed * 13 + (juce::uint32) ch * 101 + 1);
            Svf bp;
            auto* d = b.getWritePointer (ch);
            for (int i = 0; i < len; ++i)
            {
                if ((i & 15) == 0)
                {
                    const double t = (double) i / len;
                    bp.set (sr, fc (t), q (t));
                }
                bp.tick (nz.next());
                d[i] = (float) bp.bp();
            }
        }
        return b;
    }

    /** One snare hit added into 'dest' at 'pos': a tuned drum head plus the wires. */
    void snareVoice (Buffer& dest, int pos, double sr, double tune, double tau, float gain, juce::uint32 seed, int maxLen)
    {
        const int len = juce::jmin (maxLen, dest.getNumSamples() - pos, (int) (sr * juce::jmin (2.5, 0.05 + 6.0 * tau)));
        if (len <= 0 || pos < 0) return;
        Noise nzA (seed), nzB (seed + 7777);
        Svf wireBp[2], wireHp[2], clickHp[2];
        for (int ch = 0; ch < 2; ++ch)
        {
            wireBp[ch].set (sr, 5200.0, 0.55);
            wireHp[ch].set (sr, 1700.0, 0.707);
            clickHp[ch].set (sr, 3500.0, 0.707);
        }
        double p1 = 0.0, p2 = 0.0;
        Decay pitch (0.012, sr), body1 (tau * 0.55, sr), body2 (tau * 0.3, sr), wire (tau, sr), wireFast (0.03, sr), click (0.0008, sr);
        const int atk = (int) (0.0005 * sr) + 1;
        for (int i = 0; i < len; ++i)
        {
            const double pe = pitch.next();
            p1 += tune * (1.0 + 0.06 * pe) / sr;   // a small bend: the head is heard on its note
            p2 += tune * 1.5 * (1.0 + 0.04 * pe) / sr;   // the head's overtone on the fifth: stays in key
            const double head = std::sin (twoPi * p1) * body1.next() + 0.45 * std::sin (twoPi * p2) * body2.next();
            const double we = 0.55 * wireFast.next() + 0.45 * wire.next(), ce = click.next();
            const float shared = nzA.next();
            const float a = (float) juce::jmin (1.0, (double) i / atk);
            for (int ch = 0; ch < 2; ++ch)
            {
                const double nz = 0.8 * shared + 0.2 * (ch == 0 ? nzB.next() : -nzB.next());
                wireBp[ch].tick (nz);
                wireHp[ch].tick (wireBp[ch].bp());
                clickHp[ch].tick (nz);
                const double v = 0.8 * head + 1.6 * wireHp[ch].hp() * we + 0.6 * clickHp[ch].hp() * ce;
                dest.addSample (ch, pos + i, (float) std::tanh (1.3 * v) * gain * a);
            }
        }
    }
}

//==============================================================================
double Key::rootHz (double lowHz, double fallbackHz) const { return known() ? pitchClassHz (tonic, lowHz) : fallbackHz; }
double interval (double hz, double semitones) { return hz * std::pow (2.0, semitones / 12.0); }

//==============================================================================
Buffer crash (double sr, int len, const CrashSettings& s, const Key& key, juce::uint32 seed)
{
    len = juce::jmax (1, len);
    Buffer out (2, len);
    out.clear();
    const double top = juce::jmin (15500.0, sr * 0.45);
    const double decay = juce::jmax (0.05, s.decaySeconds);
    const double bright = juce::jlimit (0.0, 1.0, s.brightness);
    const double size = juce::jlimit (0.4, 2.0, s.size);

    // the metal: a dense bank of inharmonic modes (one cymbal: the same modes in both
    // channels, a hair apart), plus a bell of four low modes that give it its pitch
    struct Mode { double f, t60, amp; };
    std::vector<Mode> modes;
    {
        juce::Random r ((juce::int64) seed * 7919 + 17);
        const double lo = 560.0 / size;
        constexpr int count = 34;
        for (int k = 0; k < count; ++k)
        {
            const double u = (k + r.nextDouble()) / count;
            const double f = lo * std::pow (top / lo, std::pow (u, 0.85));
            const double t60 = decay * (0.35 + 0.65 * r.nextDouble()) * (f < 3000.0 ? 1.25 : 1.0);
            // brighter modes louder: a cymbal's energy climbs towards 4..8 kHz
            const double amp = (0.5 + 0.5 * r.nextDouble()) * std::pow (f / 3000.0, 0.35 + 0.5 * (bright - 0.5));
            // in key: every mode low enough to be heard as a pitch rings on a note of the
            // key's scale (a few cents off, as real metal is); above ~5 kHz pitch fades and
            // the modes stay where the metal puts them
            const double fk = f < 5000.0 ? snapToScale (f, key, (r.nextDouble() - 0.5) * 8.0) : f;
            modes.push_back ({ fk, t60, amp });
        }
        double bell[4];
        if (key.known())
        {
            // root, fifth, octave and the octave's third: the key's chord, rung like a bell
            const double root = key.rootHz (340.0 / size, 340.0);
            bell[0] = root; bell[1] = interval (root, 7); bell[2] = root * 2.0; bell[3] = interval (root * 2.0, key.third());
        }
        else
        {
            // ride-bell-like inharmonic ratios (no pitch to clash with)
            const double b0 = 360.0 / size;
            bell[0] = b0; bell[1] = b0 * 1.483; bell[2] = b0 * 1.932; bell[3] = b0 * 2.546;
        }
        // under the wash, not over it: enough to give the cymbal a pitch, not a gong
        const double bellAmp[4] = { 0.6, 0.42, 0.34, 0.24 };
        for (int k = 0; k < 4; ++k)
            if (bell[k] < top) modes.push_back ({ bell[k], decay, bellAmp[k] * (key.known() ? 1.0 : 0.7) });
    }

    Buffer metal (2, len), wash (2, len), stick (2, len);
    for (int ch = 0; ch < 2; ++ch)
    {
        // the stick excites the modes with a short burst, then the cymbal keeps "sizzling"
        // (a low, slowly decaying excitation: the energy the metal keeps passing between modes)
        Noise nz (seed * 31 + (juce::uint32) ch * 977 + 5);
        std::vector<Svf> res (modes.size());
        std::vector<double> amp (modes.size());
        for (size_t k = 0; k < modes.size(); ++k)
        {
            const double det = ch == 0 ? 0.997 : 1.003;
            res[k].set (sr, modes[k].f * (k < modes.size() - 4 ? det : 1.0), qFor (modes[k].f, modes[k].t60));
            amp[k] = modes[k].amp;
        }
        Decay hit (0.004, sr), sizzle (decay * 0.35, sr);
        auto* m = metal.getWritePointer (ch);
        for (int i = 0; i < len; ++i)
        {
            const double x = nz.next() * (hit.next() + 0.05 * sizzle.next());
            double v = 0.0;
            for (size_t k = 0; k < res.size(); ++k) { res[k].tick (x); v += res[k].bp() * amp[k]; }
            m[i] = (float) v;
        }

        // the wash: bright noise that blooms for a moment after the hit, then decays
        Noise nw (seed * 57 + (juce::uint32) ch * 331 + 9);
        Svf hp1, hp2, bloomBp;
        hp1.set (sr, 2300.0 / size, 0.707);
        hp2.set (sr, 2300.0 / size, 0.707);
        bloomBp.set (sr, 4200.0 / std::sqrt (size), 0.9);
        Decay fast (0.10 * size, sr), slow (decay, sr), atk (0.0007, sr);
        const double bloomTau = 0.05 * size;
        auto* w = wash.getWritePointer (ch);
        for (int i = 0; i < len; ++i)
        {
            const double t = i / sr;
            const double nzv = nw.next();
            hp1.tick (nzv); hp2.tick (hp1.hp());
            bloomBp.tick (nzv);
            const double env = (1.0 - atk.next()) * (0.55 * fast.next() + 0.45 * slow.next());
            const double bloom = (t / bloomTau) * std::exp (1.0 - t / bloomTau);
            w[i] = (float) (hp2.hp() * env + 0.6 * bloomBp.bp() * bloom * slow.v);
        }

        // the stick: a very short bright tick
        Svf sh;
        sh.set (sr, 4500.0, 0.707);
        Decay st (0.0007, sr);
        auto* k = stick.getWritePointer (ch);
        for (int i = 0; i < len; ++i)
        {
            sh.tick (nz.next());
            k[i] = (float) (sh.hp() * st.next());
        }
    }
    toRms (metal, 1.0);
    toRms (wash, 1.0);
    addInto (out, wash, 1.0f);
    addInto (out, metal, 0.5f);
    {
        const float p = out.getMagnitude (0, juce::jmin (len, (int) (0.05 * sr)));
        toPeak (stick, p * 0.5f);
        addInto (out, stick, 1.0f);
    }

    // it darkens as it rings, and keeps nothing below the cymbal
    for (int ch = 0; ch < 2; ++ch)
    {
        Svf lp, hp;
        hp.set (sr, 280.0 / size, 0.707);
        const double endHz = juce::jmin (top, 5500.0 + 8000.0 * bright);
        Decay dark (decay * 0.45, sr);
        auto* d = out.getWritePointer (ch);
        for (int i = 0; i < len; ++i)
        {
            const double e = dark.next();
            if ((i & 15) == 0) lp.set (sr, endHz + (top * 1.05 - endHz) * e, 0.6);
            lp.tick (d[i]);
            hp.tick (lp.lp());
            d[i] = (float) hp.hp();
        }
    }
    toPeak (out, 1.0f);
    saturate (out, 1.3f);
    toPeak (out, 0.9f);
    fadeEnds (out, sr, 0.0, 3.0);
    return out;
}

//==============================================================================
Hit impact (double sr, int len, int mode, const Key& key, juce::uint32 seed)
{
    len = juce::jmax (1, len);
    Hit h;
    h.dry.setSize (2, len);
    h.send.setSize (2, len);
    h.dry.clear();
    h.send.clear();
    const double root = key.rootHz (40.0, 45.0);   // the sub and the punch sit on the root

    if (mode != 2)
    {
        const int bodyLen = juce::jmin (len, (int) (2.2 * sr));

        // 1. punch + sub: a kick-like sine diving onto the root, saturated for harmonics
        Buffer punch (2, len);
        punch.clear();
        {
            double ph = 0.0;
            Decay pitch (0.03, sr), amp (0.5, sr), knock (0.06, sr);
            auto* d = punch.getWritePointer (0);
            for (int i = 0; i < bodyLen; ++i)
            {
                ph += root * (1.0 + 2.6 * pitch.next()) / sr;
                const double a = 0.75 * amp.next() + 0.25 * knock.next();
                d[i] = (float) (std::tanh (2.2 * std::sin (twoPi * ph)) / std::tanh (2.2) * a);
            }
            punch.copyFrom (1, 0, punch, 0, 0, len);
        }

        // 2. the body: a low thud ringing on the key's chord (root, fifth, octave, third)
        Buffer body (2, len);
        body.clear();
        {
            const double r2 = root * 2.0;
            const double tones[5] = { r2, interval (r2, 7), r2 * 2.0, interval (r2 * 2.0, key.third()), interval (r2 * 2.0, 7) };
            const double t60[5] = { 1.0, 0.8, 0.7, 0.55, 0.45 }, amps[5] = { 1.0, 0.7, 0.6, key.known() ? 0.45 : 0.0, 0.3 };
            for (int ch = 0; ch < 2; ++ch)
            {
                Noise nz (seed * 7 + (juce::uint32) ch * 3 + 11);
                Svf lp, res[5];
                lp.set (sr, 900.0, 0.707);
                for (int k = 0; k < 5; ++k) res[k].set (sr, tones[k] * (ch == 0 ? 0.999 : 1.001), qFor (tones[k], t60[k]));
                Decay exc (0.012, sr);
                auto* d = body.getWritePointer (ch);
                for (int i = 0; i < bodyLen; ++i)
                {
                    lp.tick (nz.next() * exc.next());
                    double v = 0.0;
                    for (int k = 0; k < 5; ++k) { res[k].tick (lp.lp()); v += res[k].bp() * amps[k]; }
                    d[i] = (float) v;
                }
            }
        }

        // 3. the crack: a bright click and a mid-range smack
        Buffer crack (2, len);
        crack.clear();
        for (int ch = 0; ch < 2; ++ch)
        {
            Noise nz (seed * 11 + (juce::uint32) ch * 17 + 3);
            Svf bpHi, bpMid;
            bpHi.set (sr, 3200.0, 0.7);
            bpMid.set (sr, 1100.0, 0.9);
            Decay hi (0.003, sr), mid (0.035, sr);
            auto* d = crack.getWritePointer (ch);
            for (int i = 0; i < juce::jmin (len, (int) (0.4 * sr)); ++i)
            {
                const double x = nz.next();
                bpHi.tick (x); bpMid.tick (x);
                d[i] = (float) (bpHi.bp() * hi.next() + 0.6 * bpMid.bp() * mid.next());
            }
        }

        // 4. air pressure: a wide, low rumble that swells and fades
        Buffer rumble (2, len);
        rumble.clear();
        for (int ch = 0; ch < 2; ++ch)
        {
            Noise nz (seed * 19 + (juce::uint32) ch * 23 + 7);
            Svf lp1, lp2;
            lp1.set (sr, 140.0, 0.707);
            lp2.set (sr, 140.0, 0.707);
            Decay atk (0.006, sr), dec (0.3, sr);
            auto* d = rumble.getWritePointer (ch);
            for (int i = 0; i < bodyLen; ++i)
            {
                lp1.tick (nz.next()); lp2.tick (lp1.lp());
                d[i] = (float) (lp2.lp() * (1.0 - atk.next()) * dec.next());
            }
        }

        toPeak (punch, 1.0f);
        toPeak (body, 0.42f);
        toPeak (crack, 0.5f);
        toPeak (rumble, 0.2f);
        addInto (h.dry, punch, 1.0f);
        addInto (h.dry, body, 1.0f);
        addInto (h.dry, crack, 1.0f);
        addInto (h.dry, rumble, 1.0f);
        addInto (h.send, body, 1.0f);
        addInto (h.send, crack, 1.0f);
    }

    if (mode != 1)
    {
        CrashSettings cs;
        cs.decaySeconds = juce::jmin (2.8, len / sr * 0.45);
        cs.brightness = 0.7;
        cs.size = 1.15;
        auto c = crash (sr, len, cs, key, seed + 99);
        const float g = mode == 2 ? 0.9f : 0.85f;
        addInto (h.dry, c, g);
        addInto (h.send, c, g * 0.6f);
    }
    if (mode == 2)
    {
        auto fall = downlifter (sr, len, 0, key, seed + 5);
        for (int i = 0; i < len; ++i)
        {
            const float e = (float) std::pow (1.0 - (double) i / len, 1.5);
            fall.setSample (0, i, fall.getSample (0, i) * e);
            fall.setSample (1, i, fall.getSample (1, i) * e);
        }
        toPeak (fall, 0.6f);
        addInto (h.dry, fall, 1.0f);
        addInto (h.send, fall, 0.5f);
    }
    highPass (h.send, sr, 160.0);
    fadeEnds (h.dry, sr, 0.0, 3.0);
    return h;
}

//==============================================================================
Buffer subBoom (double sr, int len, int mode, const Key& key)
{
    len = juce::jmax (1, len);
    Buffer b (2, len);
    b.clear();
    double ph = 0.0;
    Noise nz (4242);
    Svf clickBp;
    clickBp.set (sr, 2200.0, 0.8);
    Decay click (0.0015, sr), harm (0.12, sr);
    auto* d = b.getWritePointer (0);
    for (int i = 0; i < len; ++i)
    {
        const double t = i / sr;
        double f, env;
        // each starts an octave above its end note and glides down onto it: the song's root
        // when the key is known
        if (mode == 1)      { const double e = key.rootHz (36.0, 40.0); f = e + e * std::exp (-t / 0.05); env = std::exp (-t / 0.35); }   // punchy
        else if (mode == 2) { const double e = key.rootHz (26.0, 26.0); f = e + e * std::pow (1.0 - (double) i / len, 1.6); env = std::exp (-t / (len / sr * 0.6)); } // long dive
        else                { const double e = key.rootHz (28.0, 30.0); f = e + e * std::exp (-t / 0.14); env = std::exp (-t / 0.9); }   // deep
        ph += f / sr;
        const double s1 = std::sin (twoPi * ph), s2 = std::sin (2.0 * twoPi * ph);
        // the 2nd harmonic early on: the boom still reads on small speakers
        const double v = std::tanh (1.6 * (s1 + 0.22 * s2 * harm.next())) * env;
        clickBp.tick (nz.next());
        const double a = juce::jmin (1.0, t / 0.0015);
        d[i] = (float) (v * a + 0.18 * clickBp.bp() * click.next());
    }
    b.copyFrom (1, 0, b, 0, 0, len);
    fadeEnds (b, sr, 0.0, 50.0);
    return b;
}

//==============================================================================
Buffer riser (double sr, int len, int mode, const Key& key, juce::uint32 seed, double sixteenth, double gridOffset)
{
    len = juce::jmax (1, len);
    Buffer out (2, len);
    out.clear();

    // the noise sweep (every riser has some): band-pass noise climbing from 250 Hz to ~11 kHz,
    // ringing on the key's chord as it passes, with air on top and the width opening up
    auto noiseRise = [&] (juce::uint32 sd)
    {
        auto nz = sweptNoise (sr, len, sd, [&] (double t) { return 250.0 * std::pow (44.0, std::pow (t, 1.3)); },
                                            [] (double t) { return 0.8 + 1.0 * t; });
        toRms (nz, 1.0);
        auto ring = tunedResonance (nz, sr, chordTones (key, 180.0, juce::jmin (7000.0, sr * 0.4)), 0.9);
        toRms (ring, 1.0);
        Buffer b (2, len);
        b.clear();
        addInto (b, nz, 1.0f);
        if (key.known()) addInto (b, ring, 0.55f);
        // air: bright hiss that only arrives near the top
        for (int ch = 0; ch < 2; ++ch)
        {
            Noise air (sd * 3 + (juce::uint32) ch * 41 + 2);
            Svf hp;
            hp.set (sr, 6500.0, 0.707);
            auto* d = b.getWritePointer (ch);
            for (int i = 0; i < len; ++i)
            {
                hp.tick (air.next());
                const double t = (double) i / len;
                d[i] += (float) (hp.hp() * 0.9 * std::pow (t, 2.5));
            }
        }
        width (b, [&] (int i) { return 0.35 + 0.65 * (double) i / len; });
        return b;
    };

    if (mode == 0)
    {
        out = noiseRise (seed);
    }
    else if (mode == 1)
    {
        // uplifter: a detuned supersaw chord (root, fifth, octave, and the third) rising two
        // octaves to land on the key's chord, the filter opening, a tremolo speeding up
        const double f0 = key.known() ? key.rootHz (110.0, 110.0) : 180.0;
        std::vector<std::pair<double, double>> notes { { 0.0, 1.0 }, { 7.0, 0.8 }, { 12.0, 0.7 } };
        if (key.known()) notes.push_back ({ 12.0 + key.third(), 0.4 });
        const double det[5] = { -14.0, -6.0, 0.0, 6.0, 14.0 };   // cents
        Buffer tone (2, len);
        for (int ch = 0; ch < 2; ++ch)
        {
            juce::Random r ((juce::int64) seed * 101 + ch);
            std::vector<Saw> saws (notes.size() * 5);
            for (auto& s : saws) s.phase = r.nextDouble();
            Svf lp, hp;
            hp.set (sr, 120.0, 0.707);
            double tremPh = 0.0;
            auto* d = tone.getWritePointer (ch);
            for (int i = 0; i < len; ++i)
            {
                const double t = (double) i / len;
                const double glide = std::pow (4.0, std::pow (t, 1.5));
                double v = 0.0;
                for (size_t nI = 0; nI < notes.size(); ++nI)
                {
                    const double f = interval (f0, notes[nI].first) * glide;
                    for (int k = 0; k < 5; ++k)
                    {
                        const double c = det[k] * (ch == 0 ? 0.85 : 1.15) + (k == 2 ? 0.0 : (ch == 0 ? -2.0 : 2.0));
                        v += saws[nI * 5 + (size_t) k].next (f * std::pow (2.0, c / 1200.0), sr) * notes[nI].second;
                    }
                }
                if ((i & 15) == 0) lp.set (sr, juce::jmin (sr * 0.45, f0 * glide * (2.0 + 14.0 * std::pow (t, 1.2))), 0.9);
                lp.tick (v);
                hp.tick (lp.lp());
                tremPh += (3.0 + 15.0 * t * t) / sr;
                const double trem = 1.0 - 0.3 * t * t * (0.5 + 0.5 * std::sin (twoPi * tremPh));
                d[i] = (float) (hp.hp() * trem);
            }
        }
        toRms (tone, 1.0);
        auto nz = noiseRise (seed + 3);
        toRms (nz, 1.0);
        addInto (out, tone, 1.0f);
        addInto (out, nz, 0.5f);
    }
    else
    {
        // snare wash: 1/16 snares blurring into a wall of noise, the drum head stepping up the
        // key's chord (root, third, fifth, octave) bar by bar into the drop
        const double r = key.rootHz (150.0, 200.0);
        const double steps[4] = { r, key.known() ? interval (r, key.third()) : r, key.known() ? interval (r, 7) : r, key.known() ? r * 2.0 : r };
        const double six = juce::jmax (16.0, sixteenth);
        double first = std::ceil (gridOffset / six) * six - gridOffset;
        int k = 0;
        for (double p = first; p < len; p += six, ++k)
        {
            const int pos = (int) std::llround (p);
            const double t = p / len;
            const double tau = 0.06 + 0.85 * t * t;
            const float vel = (float) (0.55 + 0.45 * t);
            snareVoice (out, pos, sr, steps[juce::jlimit (0, 3, (int) (t * 4.0))], tau, vel, seed * 977 + (juce::uint32) k, len - pos);
        }
        toRms (out, 1.0);
        auto nz = sweptNoise (sr, len, seed + 8, [] (double t) { return 1200.0 * std::pow (6.0, t); }, [] (double) { return 0.7; });
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < len; ++i) nz.setSample (ch, i, nz.getSample (ch, i) * (float) std::pow ((double) i / len, 2.0));
        toRms (nz, 0.45);
        addInto (out, nz, 1.0f);
        highPass (out, sr, 140.0);
    }
    return out;
}

//==============================================================================
Buffer downlifter (double sr, int len, int mode, const Key& key, juce::uint32 seed)
{
    len = juce::jmax (1, len);
    Buffer out (2, len);
    out.clear();
    if (mode != 1)
    {
        // noise falling from 9 kHz to 200 Hz, ringing on the key's chord, closing to the centre
        auto nz = sweptNoise (sr, len, seed * 31 + 3, [] (double t) { return 9000.0 * std::pow (200.0 / 9000.0, std::pow (t, 0.7)); },
                                                     [] (double) { return 1.1; });
        toRms (nz, 1.0);
        auto ring = tunedResonance (nz, sr, chordTones (key, 160.0, juce::jmin (6000.0, sr * 0.4)), 1.0);
        toRms (ring, 1.0);
        Buffer b (2, len);
        b.clear();
        addInto (b, nz, 1.0f);
        if (key.known()) addInto (b, ring, 0.5f);
        width (b, [&] (int i) { return 1.0 - 0.65 * (double) i / len; });
        highPass (b, sr, 90.0);
        toRms (b, 1.0);
        addInto (out, b, mode == 2 ? 0.7f : 1.0f);
    }
    if (mode != 0)
    {
        // the sub drop: from an octave above the root down two octaves, with a little growl
        const double f0 = key.rootHz (55.0, 55.0) * 2.0;
        Buffer sub (2, len);
        double ph = 0.0;
        auto* d = sub.getWritePointer (0);
        for (int i = 0; i < len; ++i)
        {
            const double t = (double) i / len;
            ph += f0 * std::pow (0.25, std::pow (t, 0.8)) / sr;
            d[i] = (float) (std::tanh (1.4 * std::sin (twoPi * ph)) / std::tanh (1.4));
        }
        sub.copyFrom (1, 0, sub, 0, 0, len);
        toRms (sub, 1.0);
        addInto (out, sub, mode == 2 ? 0.8f : 1.0f);
    }
    fadeEnds (out, sr, 4.0, 10.0);
    return out;
}

//==============================================================================
Buffer snare (double sr, const Key& key)
{
    Buffer b (2, (int) (0.32 * sr));
    b.clear();
    // tuned to the key: the root (or, when it would sit too low, wherever it lands from 170 Hz up)
    snareVoice (b, 0, sr, key.rootHz (170.0, 195.0), 0.13, 1.0f, 1234, b.getNumSamples());
    toPeak (b, 0.9f);
    fadeEnds (b, sr, 0.0, 8.0);
    return b;
}

Buffer hat (double sr, bool open)
{
    const int n = (int) ((open ? 0.45 : 0.09) * sr);
    Buffer b (2, n);
    // six detuned square waves (a metallic cluster, the classic drum-machine recipe) plus
    // noise, through a bright band-pass
    const double sq[6] = { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
    for (int ch = 0; ch < 2; ++ch)
    {
        double ph[6] {};
        Noise nz (99 + (juce::uint32) ch);
        Svf bp, hp1, hp2;
        bp.set (sr, juce::jmin (sr * 0.45, 10000.0), 1.2);
        hp1.set (sr, juce::jmin (sr * 0.4, 7000.0), 0.707);
        hp2.set (sr, juce::jmin (sr * 0.4, 7000.0), 0.707);
        Decay env (open ? 0.17 : 0.022, sr), atk (0.0003, sr);
        auto* d = b.getWritePointer (ch);
        for (int i = 0; i < n; ++i)
        {
            double m = 0.0;
            for (int k = 0; k < 6; ++k)
            {
                ph[k] += sq[k] * (ch == 0 ? 1.0 : 1.004) / sr;
                ph[k] -= std::floor (ph[k]);
                m += ph[k] < 0.5 ? 1.0 : -1.0;
            }
            bp.tick (m / 6.0 + 0.45 * nz.next());
            hp1.tick (bp.bp()); hp2.tick (hp1.hp());
            d[i] = (float) (hp2.hp() * env.next() * (1.0 - atk.next()));
        }
    }
    toPeak (b, 0.8f);
    fadeEnds (b, sr, 0.0, 4.0);
    return b;
}

Buffer kick (double sr, const Key& key)
{
    const int n = (int) (0.4 * sr);
    Buffer b (2, n);
    const double root = key.rootHz (42.0, 50.0);
    double ph = 0.0;
    Noise nz (77);
    Svf clickBp;
    clickBp.set (sr, 3500.0, 0.8);
    Decay pitch (0.014, sr), amp (0.26, sr), click (0.001, sr);
    auto* d = b.getWritePointer (0);
    for (int i = 0; i < n; ++i)
    {
        ph += root * (1.0 + 4.0 * pitch.next()) / sr;
        clickBp.tick (nz.next());
        d[i] = (float) (std::tanh (1.8 * std::sin (twoPi * ph)) * amp.next() + 0.35 * clickBp.bp() * click.next());
    }
    b.copyFrom (1, 0, b, 0, 0, n);
    toPeak (b, 0.9f);
    fadeEnds (b, sr, 0.0, 10.0);
    return b;
}

Buffer tom (double sr, double hz)
{
    const int n = (int) (0.5 * sr);
    Buffer b (2, n);
    double p1 = 0.0, p2 = 0.0;
    Noise nz (55);
    Svf skin;
    skin.set (sr, juce::jmin (sr * 0.4, hz * 4.0), 1.0);
    Decay pitch (0.03, sr), body (0.2, sr), over (0.08, sr), stick (0.015, sr);
    auto* d = b.getWritePointer (0);
    for (int i = 0; i < n; ++i)
    {
        const double pe = pitch.next();
        p1 += hz * (1.0 + 0.15 * pe) / sr;
        p2 += hz * 1.5 * (1.0 + 0.1 * pe) / sr;
        skin.tick (nz.next());
        const double v = std::sin (twoPi * p1) * body.next() + 0.3 * std::sin (twoPi * p2) * over.next() + 0.35 * skin.bp() * stick.next();
        d[i] = (float) std::tanh (1.4 * v);
    }
    b.copyFrom (1, 0, b, 0, 0, n);
    toPeak (b, 0.9f);
    fadeEnds (b, sr, 0.0, 10.0);
    return b;
}

std::array<double, 4> tomPitches (const Key& key)
{
    if (! key.known()) return { 196.0, 147.0, 110.0, 82.0 };
    // the key's chord, high to low: octave, fifth, third, root
    const double r = key.rootHz (82.0, 82.0);
    return { r * 2.0, interval (r, 7), interval (r, key.third()), r };
}
}
