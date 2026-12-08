#include "MixCompare.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace km
{
namespace
{
struct BandEnergies
{
    std::vector<double> heard, song;   // [channel * bands + band], over the whole stretch
    std::vector<double> topHz;         // each band's upper edge
    int bands = 0;
};

BandEnergies bandEnergies (const float* const* heard, const float* const* song, int numChannels, int n, double sr)
{
    BandEnergies out;
    if (n <= 0 || numChannels <= 0 || sr <= 0.0) return out;
    constexpr int order = 11, size = 1 << order, hop = size / 2;
    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) size), buf ((size_t) size * 2);
    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);

    // half-octave bands from 31.5 Hz up to 20 kHz (or Nyquist)
    std::vector<int> edges;
    for (double f = 31.5; f < juce::jmin (20000.0, 0.5 * sr); f *= std::sqrt (2.0))
        edges.push_back (juce::jlimit (1, size / 2, (int) std::lround (f * size / sr)));
    edges.push_back (juce::jlimit (1, size / 2, (int) std::lround (juce::jmin (20000.0, 0.5 * sr) * size / sr)));
    edges.erase (std::unique (edges.begin(), edges.end()), edges.end());
    const int bands = (int) edges.size() - 1;
    if (bands <= 0) return out;

    const int frames = n <= size ? 1 : (n - size + hop - 1) / hop + 1;
    out.bands = bands;
    for (int b = 0; b < bands; ++b)
        out.topHz.push_back (edges[(size_t) b + 1] * sr / size);
    out.heard.assign ((size_t) (numChannels * bands), 0.0);
    out.song = out.heard;

    auto spectrum = [&] (const float* x, int start, double* dest)
    {
        for (int i = 0; i < size; ++i)
        {
            const int k = start + i;
            buf[(size_t) i] = k < n ? x[k] * window[(size_t) i] : 0.0f;
        }
        std::fill (buf.begin() + size, buf.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        for (int b = 0; b < bands; ++b)
        {
            double e = 0.0;
            for (int k = edges[(size_t) b]; k < edges[(size_t) b + 1]; ++k)
                e += (double) buf[(size_t) k] * buf[(size_t) k];
            dest[b] += e;
        }
    };
    for (int ch = 0; ch < numChannels; ++ch)
        for (int f = 0; f < frames; ++f)
        {
            const size_t at = (size_t) (ch * bands);
            spectrum (heard[ch], f * hop, out.heard.data() + at);
            spectrum (song[ch], f * hop, out.song.data() + at);
        }
    return out;
}
}

BandChange bandChange (const float* const* heard, const float* const* song, int numChannels, int n, double sr, double floorDb)
{
    BandChange r;
    const auto e = bandEnergies (heard, song, numChannels, n, sr);
    if (e.bands <= 0) return r;
    std::vector<double> h ((size_t) e.bands), s ((size_t) e.bands);
    for (int ch = 0; ch < numChannels; ++ch)
        for (int b = 0; b < e.bands; ++b)
        {
            h[(size_t) b] += e.heard[(size_t) (ch * e.bands + b)];
            s[(size_t) b] += e.song[(size_t) (ch * e.bands + b)];
        }
    double loudest = 0.0;
    for (int b = 0; b < e.bands; ++b) loudest = juce::jmax (loudest, juce::jmax (h[(size_t) b], s[(size_t) b]));
    if (loudest <= 1.0e-12) return r;
    const double floor = loudest * std::pow (10.0, floorDb / 10.0);
    double sum = 0.0, most = -1.0;
    int counted = 0;
    for (int b = 0; b < e.bands; ++b)
    {
        const double hb = h[(size_t) b], sb = s[(size_t) b];
        if (juce::jmax (hb, sb) < floor) continue;
        const double d = std::abs (10.0 * std::log10 (juce::jmax (hb, floor * 1.0e-3) / juce::jmax (sb, floor * 1.0e-3)));
        if (d > most) { most = d; r.band = b; }
        if (e.topHz[(size_t) b] < 130.0)   // the bass bands: on their own (see BandChange)
        {
            r.lowMaxDb = juce::jmax (r.lowMaxDb, d);
            continue;
        }
        r.maxDb = juce::jmax (r.maxDb, d);
        sum += d;   // (not weighted by loudness: a vocal matters as much as the bass)
        ++counted;
    }
    r.meanDb = counted > 0 ? sum / counted : 0.0;
    return r;
}

bool WobbleLearner::add (const BandChange& c)
{
    const std::array<float, 3> v { (float) c.meanDb, (float) c.maxDb, (float) c.lowMaxDb };
    if (! std::isfinite (v[0]) || ! std::isfinite (v[1]) || ! std::isfinite (v[2])) return false;
    // well over what it allows now is a real change, not wobble: left out, so changing the whole
    // mix doesn't teach it to let the next change through (a mix that really wobbles more still
    // raises the limits, a step at a time)
    const auto l = limits (true, false);
    if (c.meanDb > 1.5 * l.meanDb || c.maxDb > 1.5 * l.maxDb || c.lowMaxDb > 1.5 * l.lowDb) return false;
    if ((int) seen.size() < window) seen.push_back (v);
    else seen[next] = v;
    next = (next + 1) % (size_t) window;
    return true;
}

WobbleLearner::Limits WobbleLearner::limits (bool againstAPlay, bool warming) const
{
    // BandChange's own: changed() against the file, changedLoosely() against a play
    const bool loose = againstAPlay || warming;
    Limits l { loose ? 0.8 : 0.3, loose ? 3.0 : 1.2, loose ? 6.0 : 3.0 };
    if ((int) seen.size() >= enough)
    {
        // three times the typical (median) wobble: one bar in thirty or so of this mix's own
        // wobble still goes over, a real change of a dB or more on a whole bar doesn't get under.
        // At most 2 / 8 / 12 dB, so a mix that wobbles wildly still hears a part muted
        auto median = [this] (int k)
        {
            std::vector<float> v;
            v.reserve (seen.size());
            for (const auto& s : seen) v.push_back (s[(size_t) k]);
            std::nth_element (v.begin(), v.begin() + (std::ptrdiff_t) (v.size() / 2), v.end());
            return (double) v[v.size() / 2];
        };
        l.meanDb = juce::jmax (l.meanDb, juce::jmin (2.0, 3.0 * median (0)));
        l.maxDb = juce::jmax (l.maxDb, juce::jmin (8.0, 3.0 * median (1)));
        l.lowDb = juce::jmax (l.lowDb, juce::jmin (12.0, 3.0 * median (2)));
    }
    if (warming) { l.meanDb *= 2.0; l.maxDb *= 2.0; l.lowDb *= 2.0; }
    return l;
}

juce::String WobbleLearner::toText() const
{
    juce::StringArray parts;
    for (size_t i = 0; i < seen.size(); ++i)
    {
        // oldest first, so it comes back in the same order
        const auto& v = seen[(seen.size() < (size_t) window ? i : (next + i) % seen.size())];
        parts.add (juce::String (v[0], 2) + ":" + juce::String (v[1], 2) + ":" + juce::String (v[2], 2));
    }
    return parts.joinIntoString (";");
}

void WobbleLearner::fromText (const juce::String& text)
{
    clear();
    for (const auto& part : juce::StringArray::fromTokens (text, ";", ""))
    {
        const auto f = juce::StringArray::fromTokens (part, ":", "");
        if (f.size() != 3) continue;
        BandChange c;
        c.meanDb = f[0].getDoubleValue();
        c.maxDb = f[1].getDoubleValue();
        c.lowMaxDb = f[2].getDoubleValue();
        if (c.meanDb >= 0.0 && c.maxDb >= 0.0 && c.lowMaxDb >= 0.0 && std::isfinite (c.meanDb + c.maxDb + c.lowMaxDb))
        {
            // (as it was saved: what was left out then stays out)
            const std::array<float, 3> v { (float) c.meanDb, (float) c.maxDb, (float) c.lowMaxDb };
            if ((int) seen.size() < window) seen.push_back (v);
            else seen[next] = v;
            next = (next + 1) % (size_t) window;
        }
    }
}

LagCurve lagCurve (const float* const* heard, int numHeard, int n, const float* const* song, int numSong,
                   juce::int64 songLength, juce::int64 at, int maxLag, int step)
{
    LagCurve out;
    out.step = juce::jmax (1, step);
    const int nx = n / out.step;
    out.half = juce::jmax (1, maxLag / out.step);
    if (nx < 16 || numHeard <= 0 || numSong <= 0 || songLength <= 0) return out;
    const int ny = nx + 2 * out.half;
    int order = 1;
    while ((1 << order) < ny) ++order;
    const int size = 1 << order;

    // the heard audio in the real part, the song around it in the imaginary part: one FFT for both
    using C = juce::dsp::Complex<float>;
    std::vector<C> z ((size_t) size, C (0.0f, 0.0f)), Z ((size_t) size);
    std::vector<double> xs ((size_t) nx), ys ((size_t) ny);
    const float scale = 1.0f / (float) out.step;
    for (int j = 0; j < nx; ++j)
    {
        float v = 0.0f;
        for (int ch = 0; ch < numHeard; ++ch)
            for (int k = 0; k < out.step; ++k)
                v += heard[ch][j * out.step + k];
        xs[(size_t) j] = v * scale;
    }
    const juce::int64 y0 = at - (juce::int64) out.half * out.step;
    for (int j = 0; j < ny; ++j)
    {
        float v = 0.0f;
        for (int k = 0; k < out.step; ++k)
        {
            const juce::int64 p = y0 + (juce::int64) j * out.step + k;
            if (p < 0 || p >= songLength) continue;
            for (int ch = 0; ch < juce::jmin (2, numSong); ++ch)
                v += song[ch][p];
            if (numSong == 1 && numHeard > 1) v += song[0][p];   // (a mono song against a stereo mix)
        }
        ys[(size_t) j] = v * scale;
    }
    for (int j = 0; j < nx; ++j) z[(size_t) j].real ((float) xs[(size_t) j]);
    for (int j = 0; j < ny; ++j) z[(size_t) j].imag ((float) ys[(size_t) j]);
    juce::dsp::FFT fft (order);
    fft.perform (z.data(), Z.data(), false);
    // X = (Z[k] + conj Z[-k]) / 2, Y = (Z[k] - conj Z[-k]) / 2i; correlation = IFFT (conj X * Y)
    for (int k = 0; k < size; ++k)
    {
        const C a = Z[(size_t) k], b = std::conj (Z[(size_t) ((size - k) & (size - 1))]);
        const C X = (a + b) * 0.5f, Y = (a - b) * C (0.0f, -0.5f);
        z[(size_t) k] = std::conj (X) * Y;
    }
    fft.perform (z.data(), Z.data(), true);   // (scaled by 1 / size)

    // normalised: by the heard energy and the song's energy under it at each lag
    double ex = 0.0;
    for (const double v : xs) ex += v * v;
    std::vector<double> run ((size_t) ny + 1, 0.0);
    for (int j = 0; j < ny; ++j) run[(size_t) j + 1] = run[(size_t) j] + ys[(size_t) j] * ys[(size_t) j];
    out.c.assign ((size_t) (2 * out.half + 1), 0.0f);
    if (ex <= 1.0e-12) return out;
    for (int i = 0; i <= 2 * out.half; ++i)
    {
        const double ey = run[(size_t) (i + nx)] - run[(size_t) i];
        if (ey <= ex * 1.0e-6) continue;   // (silence there)
        out.c[(size_t) i] = (float) juce::jlimit (-1.0, 1.0, (double) Z[(size_t) i].real() / std::sqrt (ex * ey));
    }
    return out;
}

std::pair<int, double> refineLag (const float* const* heard, int numHeard, int n, const float* const* song, int numSong,
                                  juce::int64 songLength, juce::int64 at, int around, int radius)
{
    std::pair<int, double> best { around, -2.0 };
    if (n <= 0 || numHeard <= 0 || numSong <= 0) return best;
    std::vector<float> x ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        float v = 0.0f;
        for (int ch = 0; ch < numHeard; ++ch) v += heard[ch][i];
        x[(size_t) i] = v;
    }
    double ex = 0.0;
    for (const float v : x) ex += (double) v * v;
    if (ex <= 1.0e-12) return best;
    for (int lag = around - radius; lag <= around + radius; ++lag)
    {
        double xy = 0.0, ey = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const juce::int64 p = at + lag + i;
            if (p < 0 || p >= songLength) continue;
            float v = 0.0f;
            for (int ch = 0; ch < juce::jmin (2, numSong); ++ch) v += song[ch][p];
            if (numSong == 1 && numHeard > 1) v += song[0][p];
            xy += (double) x[(size_t) i] * v;
            ey += (double) v * v;
        }
        const double c = ey > 1.0e-12 ? xy / std::sqrt (ex * ey) : 0.0;
        if (c > best.second) best = { lag, c };
    }
    return best;
}
}
