#include "KeyDetector.h"
#include <juce_dsp/juce_dsp.h>

namespace km
{

KeyInfo detectKey (const juce::AudioBuffer<float>& audio, double sr)
{
    KeyInfo key;
    const int n = audio.getNumSamples();
    if (n < (int) (sr * 1.0) || sr <= 0)
        return key;

    // ~5 Hz resolution regardless of the sample rate
    const int order = juce::jlimit (12, 15, (int) std::ceil (std::log2 (sr / 5.5)));
    const int size = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) size), frame ((size_t) size * 2);
    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (size - 1));

    // up to ~240 frames spread over the clip
    const int hop = juce::jmax (size / 2, (n - size) / 240);
    const int nc = audio.getNumChannels();
    double chroma[12] {};
    const int lo = (int) std::ceil (55.0 * size / sr), hi = juce::jmin (size / 2 - 2, (int) (2000.0 * size / sr));

    for (int start = 0; start + size <= n; start += hop)
    {
        if (juce::Thread::currentThreadShouldExit())   // closing: the answer is thrown away
            return key;
        std::fill (frame.begin(), frame.end(), 0.0f);
        for (int i = 0; i < size; ++i)
        {
            float v = 0.0f;
            for (int ch = 0; ch < nc; ++ch) v += audio.getSample (ch, start + i);
            frame[(size_t) i] = v * window[(size_t) i] / (float) juce::jmax (1, nc);
        }
        fft.performFrequencyOnlyForwardTransform (frame.data(), true);

        // spectral peaks only: tones count, the broadband wash of drums mostly doesn't
        struct Peak { double freq, w; };
        std::vector<Peak> peaks;
        for (int b = lo; b <= hi; ++b)
        {
            const float m = frame[(size_t) b];
            if (m <= frame[(size_t) b - 1] || m < frame[(size_t) b + 1]) continue;
            // parabolic interpolation for the true peak frequency
            const float a = frame[(size_t) b - 1], c = frame[(size_t) b + 1];
            const float denom = a - 2.0f * m + c;
            const double delta = std::abs (denom) > 1.0e-12f ? 0.5 * (a - c) / denom : 0.0;
            peaks.push_back ({ (b + delta) * sr / size, std::sqrt ((double) m) });
        }
        // overtones aren't notes: a peak at 3x a stronger-ish lower peak is mostly that note's
        // 3rd harmonic (A's is an E), which drags the key a fifth up (A minor heard as E minor).
        // Octave harmonics are the same note (harmless). The 5th harmonic is left alone: it
        // falls on the chord's third, a real note far more often than an overtone.
        double frameChroma[12] {};
        double total = 0.0;
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            double w = peaks[i].w;
            for (size_t j = 0; j < i; ++j)
                if (std::abs (peaks[j].freq * 3.0 / peaks[i].freq - 1.0) < 0.012 && peaks[j].w >= 0.6 * peaks[i].w)
                    w *= 0.3;
            const double midi = 69.0 + 12.0 * std::log2 (peaks[i].freq / 440.0);
            const int pc = ((int) std::lround (midi) % 12 + 12) % 12;
            frameChroma[pc] += w;
            total += w;
        }
        if (total <= 0.0) continue;
        for (int k = 0; k < 12; ++k)
            chroma[k] += frameChroma[k] / total;   // every frame counts equally
    }

    // ---- the bass: which note the bass / 808 sits on. Keys that share their notes (A minor,
    // C major, E minor with an F#...) are told apart by where the bass keeps landing, which in
    // beat-driven music is nearly always the home note. Each frame's bass note is found by
    // summing its harmonics (so a distorted 808's strong 3rd harmonic, a fifth up, isn't taken
    // for the note), with a long window for the fine pitch resolution low notes need.
    double bass[12] {};
    {
        // ~0.7 Hz bins at any sample rate (a semitone at 40 Hz is only 2.4 Hz)
        const int bOrder = juce::jlimit (13, 17, (int) std::lround (std::log2 (sr / 0.7)));
        const int bSize = 1 << bOrder;
        if (n >= bSize / 2)
        {
            juce::dsp::FFT bfft (bOrder);
            std::vector<float> bwin ((size_t) bSize), bframe ((size_t) bSize * 2);
            for (int i = 0; i < bSize; ++i)
                bwin[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (bSize - 1));
            const int bHop = juce::jmax (bSize / 4, (n - bSize) / 160);
            auto magAt = [&] (double f)
            {
                const double x = f * bSize / sr;
                const int i = (int) x;
                if (i < 1 || i + 1 >= bSize / 2) return 0.0;
                return (double) juce::jmax (bframe[(size_t) i] * (1.0 - (x - i)) + bframe[(size_t) i + 1] * (x - i),
                                            (double) juce::jmax (bframe[(size_t) i], bframe[(size_t) i + 1]) * 0.7);
            };
            for (int start = juce::jmin (0, n - bSize); start + bSize <= juce::jmax (n, bSize); start += bHop)
            {
                if (juce::Thread::currentThreadShouldExit())
                    return key;
                std::fill (bframe.begin(), bframe.end(), 0.0f);
                for (int i = 0; i < bSize; ++i)
                {
                    const int at = start + i;
                    if (at < 0 || at >= n) continue;
                    float v = 0.0f;
                    for (int ch = 0; ch < nc; ++ch) v += audio.getSample (ch, at);
                    bframe[(size_t) i] = v * bwin[(size_t) i];
                }
                bfft.performFrequencyOnlyForwardTransform (bframe.data(), true);
                int bestNote = -1;
                double bestSal = 0.0;
                for (int midi = 28; midi <= 55; ++midi)   // E1 .. G3
                {
                    const double f0 = 440.0 * std::pow (2.0, (midi - 69) / 12.0);
                    // in tune only: each harmonic counts by how much it stands above the
                    // quarter-tones either side, so a tone between two notes (a kick's
                    // 45 Hz tail, half-way from F to F#) counts for neither
                    double sal = 0.0;
                    for (int h = 1; h <= 4; ++h)
                    {
                        const double f = f0 * h, q = std::pow (2.0, 1.0 / 24.0);
                        sal += juce::jmax (0.0, magAt (f) - 0.5 * (magAt (f / q) + magAt (f * q))) / std::sqrt ((double) h);
                    }
                    if (sal > bestSal) { bestSal = sal; bestNote = midi; }
                }
                if (bestNote >= 0)
                    bass[bestNote % 12] += std::sqrt (bestSal);
                if (n < bSize) break;
            }
            double bt = 0.0;
            for (auto v : bass) bt += v;
            for (auto& v : bass) v = bt > 0.0 ? v / bt : 0.0;
        }
    }
    // (tested on 105 synthetic loops: 0.6 settles the ties without overruling the harmony;
    // a "first chord of the clip" cue was tried and dropped: it breaks clips cut mid-loop)
    const double bassWeight = 0.6;

    // Albrecht-Shanahan key profiles (2013, from a corpus of real music; they confuse a key
    // with its relative major / its fifth less often than the classic Krumhansl-Kessler ones)
    static const double major[12] = { 0.238, 0.006, 0.111, 0.006, 0.137, 0.094, 0.016, 0.214, 0.009, 0.080, 0.008, 0.081 };
    static const double minor[12] = { 0.220, 0.006, 0.104, 0.123, 0.019, 0.103, 0.012, 0.214, 0.062, 0.022, 0.061, 0.052 };
    auto correlate = [&] (const double* profile, int tonic)
    {
        double mx = 0, my = 0;
        for (int i = 0; i < 12; ++i) { mx += chroma[(i + tonic) % 12]; my += profile[i]; }
        mx /= 12; my /= 12;
        double sxy = 0, sxx = 0, syy = 0;
        for (int i = 0; i < 12; ++i)
        {
            const double x = chroma[(i + tonic) % 12] - mx, y = profile[i] - my;
            sxy += x * y; sxx += x * x; syy += y * y;
        }
        return sxx > 0 ? sxy / std::sqrt (sxx * syy) : 0.0;
    };

    double best = -2.0, second = -2.0, bestHarmony = 0.0;
    int bestTonic = 0;
    bool bestMinor = false;
    for (int t = 0; t < 12; ++t)
        for (int m = 0; m < 2; ++m)
        {
            const double harmony = correlate (m == 1 ? minor : major, t);
            const double r = harmony + bassWeight * bass[t];
            if (r > best) { second = best; best = r; bestTonic = t; bestMinor = m == 1; bestHarmony = harmony; }
            else if (r > second) second = r;
        }

    key.found = bestHarmony > 0.45;   // the notes must fit the key (a bass line alone isn't a key)
    key.tonic = bestTonic;
    key.minor = bestMinor;
    // how clearly the best key beats the runner-up (0.3 apart is very clear)
    key.confidence = (float) juce::jlimit (0.0, 1.0, (best - second) / 0.3);
    return key;
}

} // namespace km
