#include "MixCompare.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <vector>

namespace km
{
namespace
{
struct BandEnergies
{
    std::vector<double> heard, song;   // [channel * bands + band], over the whole stretch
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
    double sum = 0.0;
    int counted = 0;
    for (int b = 0; b < e.bands; ++b)
    {
        const double hb = h[(size_t) b], sb = s[(size_t) b];
        if (juce::jmax (hb, sb) < floor) continue;
        const double d = std::abs (10.0 * std::log10 (juce::jmax (hb, floor * 1.0e-3) / juce::jmax (sb, floor * 1.0e-3)));
        if (d > r.maxDb) { r.maxDb = d; r.band = b; }
        sum += d;   // (not weighted by loudness: a vocal matters as much as the bass)
        ++counted;
    }
    r.meanDb = counted > 0 ? sum / counted : 0.0;
    return r;
}
}
