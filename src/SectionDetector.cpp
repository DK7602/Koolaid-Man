#include "SectionDetector.h"
#include <juce_dsp/juce_dsp.h>
#include <numeric>

namespace km
{

juce::StringArray sectionLabelNames()
{
    return { "INTRO", "VERSE", "BUILD", "DROP", "BREAK", "OUTRO", "PART",
             "CHORUS", "PRE-CHORUS", "HOOK", "BRIDGE", "INTERLUDE", "SOLO" };
}

const std::vector<SectionLabel>& sectionLabelMenuOrder()
{
    static const std::vector<SectionLabel> order {
        SectionLabel::Intro, SectionLabel::Verse, SectionLabel::PreChorus, SectionLabel::Chorus, SectionLabel::Hook,
        SectionLabel::Build, SectionLabel::Drop, SectionLabel::Bridge, SectionLabel::Break, SectionLabel::Interlude,
        SectionLabel::Solo, SectionLabel::Outro, SectionLabel::Part };
    return order;
}

bool isPeakSection (SectionLabel l) noexcept
{
    return l == SectionLabel::Drop || l == SectionLabel::Chorus || l == SectionLabel::Hook;
}

juce::String sectionDisplayName (const Section& s)
{
    if (s.name.isNotEmpty()) return s.name;
    const auto names = sectionLabelNames();
    return names[juce::jlimit (0, numSectionLabels - 1, (int) s.label)];
}

TransitionKind suggestTransitionKind (const Section& from, const Section& to)
{
    const float rise = to.energyDb - from.energyDb;
    if (isPeakSection (to.label) && ! isPeakSection (from.label)) return TransitionKind::Up;
    if (isPeakSection (from.label) && ! isPeakSection (to.label)) return TransitionKind::Down;
    if (rise > 2.0f) return TransitionKind::Up;
    if (rise < -2.0f) return TransitionKind::Down;
    return TransitionKind::Switch;
}

namespace
{
    constexpr int numBands = 16;

    struct BarFeatures
    {
        std::array<double, numBands> bands {};   // mean power per band
        std::array<double, 12> chroma {};
        double power = 0.0, lowPower = 0.0;
        int frames = 0;
        double hits = 0.0;
    };
}

std::vector<Section> detectSections (const juce::AudioBuffer<float>& audio, double sr, double spb, double bpb, const DrumAnalysis* drums,
                                     const std::vector<TempoChange>* tempoChanges)
{
    std::vector<Section> out;
    const int n = audio.getNumSamples();
    if (n <= 0 || sr <= 0.0 || spb <= 0.0 || bpb <= 0.0)
        return out;
    // bars follow the tempo changes (a DAW tempo track) when there are any
    const bool varying = tempoChanges != nullptr && ! tempoChanges->empty();
    const double startBpm = 60.0 * sr / spb;
    const auto beatOf = [&] (double sample)
    {
        return varying ? tempoBeatAtSeconds (startBpm, *tempoChanges, sample / sr) : sample / spb;
    };
    const auto barStart = [&] (int bar)   // in samples
    {
        return varying ? tempoSecondsAt (startBpm, *tempoChanges, bar * bpb) * sr : bar * bpb * spb;
    };
    const auto barOf = [&] (double sample) { return (int) std::floor (beatOf (sample) / bpb + 1.0e-9); };
    const double clipBeats = beatOf ((double) n);
    int numBars = (int) std::floor (clipBeats / bpb + 1.0e-6);
    if (clipBeats - numBars * bpb > 0.5 * bpb) ++numBars;   // a last part bar counts if it's at least half a bar

    auto whole = [&]
    {
        Section s;
        s.start = 0.0;
        s.end = clipBeats;
        s.label = SectionLabel::Part;
        double acc = 0.0;
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            for (int i = 0; i < n; ++i) acc += (double) audio.getSample (ch, i) * audio.getSample (ch, i);
        s.energyDb = (float) (10.0 * std::log10 (acc / juce::jmax (1, n * audio.getNumChannels()) + 1.0e-12));
        return std::vector<Section> { s };
    };
    if (numBars < 4)
        return whole();

    // ---- per-bar features from a short-time spectrum (~43 ms frames)
    const int order = juce::jlimit (10, 13, (int) std::round (std::log2 (sr * 0.043)));
    const int size = 1 << order;
    const int hop = juce::jmax (size / 2, n / 12000);   // bounded work for long songs
    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) size), frame ((size_t) size * 2);
    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (size - 1));

    // band edges: 16 log-spaced bands from 40 Hz to 16 kHz
    std::array<int, numBands + 1> edge {};
    for (int b = 0; b <= numBands; ++b)
    {
        const double hz = 40.0 * std::pow (16000.0 / 40.0, (double) b / numBands);
        edge[(size_t) b] = juce::jlimit (1, size / 2, (int) std::round (hz * size / sr));
    }
    for (int b = 1; b <= numBands; ++b) edge[(size_t) b] = juce::jmax (edge[(size_t) b], edge[(size_t) b - 1] + 1);
    const int lowEdge = juce::jmax (1, (int) std::round (150.0 * size / sr));
    const int chromaLo = (int) std::ceil (80.0 * size / sr), chromaHi = juce::jmin (size / 2 - 2, (int) (2500.0 * size / sr));
    std::vector<int> binPitch ((size_t) size / 2, -1);
    for (int k = chromaLo; k <= chromaHi; ++k)
    {
        const double f = k * sr / size;
        binPitch[(size_t) k] = (((int) std::lround (69.0 + 12.0 * std::log2 (f / 440.0))) % 12 + 12) % 12;
    }

    std::vector<BarFeatures> bars ((size_t) numBars);
    const int nc = audio.getNumChannels();
    for (int start = 0; start + size <= n; start += hop)
    {
        if (juce::Thread::currentThreadShouldExit())
            return whole();
        const int bar = juce::jmin (numBars - 1, barOf (start + size / 2));
        // only frames that sit inside one bar (so a hit on the next downbeat doesn't leak back)
        if (start < barStart (bar) - 1.0 || (start + size > barStart (bar + 1) + 1.0 && bar < numBars - 1))
            continue;
        std::fill (frame.begin(), frame.end(), 0.0f);
        for (int i = 0; i < size; ++i)
        {
            float v = 0.0f;
            for (int ch = 0; ch < nc; ++ch) v += audio.getSample (ch, start + i);
            frame[(size_t) i] = v * window[(size_t) i] / (float) juce::jmax (1, nc);
        }
        fft.performFrequencyOnlyForwardTransform (frame.data(), true);
        auto& f = bars[(size_t) bar];
        double total = 0.0, low = 0.0;
        for (int b = 0; b < numBands; ++b)
        {
            double e = 0.0;
            for (int k = edge[(size_t) b]; k < edge[(size_t) b + 1]; ++k) e += (double) frame[(size_t) k] * frame[(size_t) k];
            f.bands[(size_t) b] += e;
            total += e;
        }
        for (int k = 1; k < lowEdge; ++k) low += (double) frame[(size_t) k] * frame[(size_t) k];
        double ch12[12] {}, chSum = 0.0;
        for (int k = chromaLo; k <= chromaHi; ++k)
        {
            const double m = frame[(size_t) k];
            ch12[binPitch[(size_t) k]] += m;
            chSum += m;
        }
        if (chSum > 0.0)
            for (int p = 0; p < 12; ++p) f.chroma[(size_t) p] += ch12[p] / chSum;
        f.power += total;
        f.lowPower += low;
        ++f.frames;
    }
    if (drums != nullptr)
        for (auto* hits : { &drums->snare, &drums->bass, &drums->hats })
            for (auto pos : hits->onsets)
            {
                const int bar = barOf ((double) pos);
                if (bar >= 0 && bar < numBars) bars[(size_t) bar].hits += 1.0;
            }

    // ---- feature vectors, standardised across the song
    const int dims = numBands + 12 + 3;
    std::vector<std::vector<double>> v ((size_t) numBars, std::vector<double> ((size_t) dims, 0.0));
    std::vector<double> loudDb ((size_t) numBars), lowDb ((size_t) numBars);
    for (int b = 0; b < numBars; ++b)
    {
        auto& f = bars[(size_t) b];
        const double fr = juce::jmax (1, f.frames);
        for (int k = 0; k < numBands; ++k) v[(size_t) b][(size_t) k] = 10.0 * std::log10 (f.bands[(size_t) k] / fr + 1.0e-10);
        for (int k = 0; k < 12; ++k) v[(size_t) b][(size_t) (numBands + k)] = f.chroma[(size_t) k] / fr;
        loudDb[(size_t) b] = 10.0 * std::log10 (f.power / fr + 1.0e-10);
        lowDb[(size_t) b] = 10.0 * std::log10 (f.lowPower / fr + 1.0e-10);
        v[(size_t) b][(size_t) (numBands + 12)] = loudDb[(size_t) b];
        v[(size_t) b][(size_t) (numBands + 13)] = lowDb[(size_t) b];
        v[(size_t) b][(size_t) (numBands + 14)] = f.hits;
    }
    // weights: timbre (bands), harmony (chroma), loudness, low end, drums
    std::vector<double> weight ((size_t) dims, 1.0);
    for (int k = 0; k < 12; ++k) weight[(size_t) (numBands + k)] = 0.6;
    weight[(size_t) (numBands + 12)] = 2.5;
    weight[(size_t) (numBands + 13)] = 1.5;
    weight[(size_t) (numBands + 14)] = drums != nullptr ? 1.5 : 0.0;
    for (int k = 0; k < dims; ++k)
    {
        double mean = 0.0, var = 0.0;
        for (int b = 0; b < numBars; ++b) mean += v[(size_t) b][(size_t) k];
        mean /= numBars;
        for (int b = 0; b < numBars; ++b) var += juce::square (v[(size_t) b][(size_t) k] - mean);
        // a floor on the spread, so a feature that barely changes doesn't get blown up into noise
        const double floorSd = k < numBands || k == numBands + 12 || k == numBands + 13 ? 1.5 : (k < numBands + 12 ? 0.02 : 1.0);
        const double sd = juce::jmax (floorSd, std::sqrt (var / numBars));
        for (int b = 0; b < numBars; ++b) v[(size_t) b][(size_t) k] = (v[(size_t) b][(size_t) k] - mean) / sd * weight[(size_t) k];
    }
    std::vector<double> dist ((size_t) numBars * numBars, 0.0);
    for (int a = 0; a < numBars; ++a)
        for (int b = a + 1; b < numBars; ++b)
        {
            double d = 0.0;
            for (int k = 0; k < dims; ++k) d += juce::square (v[(size_t) a][(size_t) k] - v[(size_t) b][(size_t) k]);
            d = std::sqrt (d / dims);
            dist[(size_t) (a * numBars + b)] = dist[(size_t) (b * numBars + a)] = d;
        }
    auto D = [&] (int a, int b) { return dist[(size_t) (a * numBars + b)]; };

    // ---- novelty: how different the bars after b are from the bars before it (Foote's
    // checkerboard kernel), plus a jump in loudness
    const int K = juce::jlimit (2, 4, numBars / 8);   // a phrase either side
    std::vector<double> nov ((size_t) numBars, 0.0);
    for (int b = 1; b < numBars; ++b)
    {
        const int l0 = juce::jmax (0, b - K), r1 = juce::jmin (numBars, b + K);
        double cross = 0.0, wl = 0.0, wr = 0.0;
        int nCross = 0, nl = 0, nr = 0;
        for (int i = l0; i < b; ++i)
            for (int j = b; j < r1; ++j) { cross += D (i, j); ++nCross; }
        for (int i = l0; i < b; ++i)
            for (int j = i + 1; j < b; ++j) { wl += D (i, j); ++nl; }
        for (int i = b; i < r1; ++i)
            for (int j = i + 1; j < r1; ++j) { wr += D (i, j); ++nr; }
        const double within = 0.5 * ((nl > 0 ? wl / nl : 0.0) + (nr > 0 ? wr / nr : 0.0));
        // the step right at the line matters most (a drop changes on the bar line)
        const double step = D (b - 1, b);
        double loudBefore = 0.0, loudAfter = 0.0;
        const int w2 = juce::jmin (2, juce::jmin (b, numBars - b));
        for (int i = 0; i < w2; ++i) { loudBefore += loudDb[(size_t) (b - 1 - i)]; loudAfter += loudDb[(size_t) (b + i)]; }
        const double jump = w2 > 0 ? std::abs (loudAfter - loudBefore) / w2 : 0.0;
        nov[(size_t) b] = (nCross > 0 ? cross / nCross : 0.0) - within + step + jump / 4.0;
    }

    // phrases: sections usually start every 4 bars. Find which bars (mod 4) the song's
    // phrases start on, and favour those a little.
    int phase = 0;
    {
        double best = -1.0;
        for (int p = 0; p < 4; ++p)
        {
            double sum = 0.0;
            for (int b = p; b < numBars; b += 4) sum += nov[(size_t) b];
            if (sum > best) { best = sum; phase = p; }
        }
    }

    // ---- pick the boundaries: strong local peaks, at least 'minLen' bars apart
    double mean = 0.0, sd = 0.0;
    for (int b = 1; b < numBars; ++b) mean += nov[(size_t) b];
    mean /= (numBars - 1);
    for (int b = 1; b < numBars; ++b) sd += juce::square (nov[(size_t) b] - mean);
    sd = std::sqrt (sd / (numBars - 1));
    const double maxNov = *std::max_element (nov.begin() + 1, nov.end());
    // (a median-based floor: a few huge changes, like a drop, mustn't hide the subtler ones)
    std::vector<double> sorted (nov.begin() + 1, nov.end());
    std::nth_element (sorted.begin(), sorted.begin() + (long) sorted.size() / 2, sorted.end());
    const double median = sorted[sorted.size() / 2];
    const double thr = juce::jmax (0.15 * maxNov, 3.0 * median, 0.25);
    juce::ignoreUnused (sd);
    const int minLen = numBars >= 32 ? 4 : 2;
    std::vector<std::pair<double, int>> cands;
    for (int b = 1; b < numBars; ++b)
    {
        const double s = nov[(size_t) b] * (((b - phase) % 4 + 4) % 4 == 0 ? 1.15 : 1.0);
        bool peak = true;
        for (int d = -2; d <= 2 && peak; ++d)
            if (d != 0 && b + d >= 1 && b + d < numBars && nov[(size_t) (b + d)] > nov[(size_t) b]) peak = false;
        if (peak && nov[(size_t) b] > thr)
            cands.push_back ({ s, b });
    }
    std::sort (cands.begin(), cands.end(), [] (auto& a, auto& b) { return a.first > b.first; });
    std::vector<int> cuts;
    const int maxCuts = juce::jmax (1, numBars / minLen - 1);
    for (auto& [s, b] : cands)
    {
        if ((int) cuts.size() >= maxCuts) break;
        if (b < minLen || numBars - b < minLen) continue;
        bool clear = true;
        for (int c : cuts) clear &= std::abs (c - b) >= minLen;
        if (clear) cuts.push_back (b);
    }
    std::sort (cuts.begin(), cuts.end());

    // ---- sections and their energy
    std::vector<int> edges { 0 };
    edges.insert (edges.end(), cuts.begin(), cuts.end());
    edges.push_back (numBars);
    std::vector<double> secLoud, secHits, secRise;
    for (size_t i = 0; i + 1 < edges.size(); ++i)
    {
        const int a = edges[i], b = edges[i + 1];
        double p = 0.0, hits = 0.0;
        for (int k = a; k < b; ++k) { p += bars[(size_t) k].power / juce::jmax (1, bars[(size_t) k].frames); hits += bars[(size_t) k].hits; }
        const double db = 10.0 * std::log10 (p / juce::jmax (1, b - a) + 1.0e-10);
        // does it rise through its length? (a build)
        const int half = juce::jmax (1, (b - a) / 2);
        double first = 0.0, second = 0.0;
        for (int k = a; k < a + half; ++k) first += loudDb[(size_t) k];
        for (int k = b - half; k < b; ++k) second += loudDb[(size_t) k];
        secLoud.push_back (db);
        secHits.push_back (hits / juce::jmax (1, b - a));
        secRise.push_back ((second - first) / half);
        Section s;
        s.start = juce::jmin (clipBeats, a * bpb);
        s.end = i + 2 == edges.size() ? clipBeats : juce::jmin (clipBeats, b * bpb);
        s.energyDb = (float) db;
        s.density = (float) (hits / juce::jmax (1, b - a));
        out.push_back (s);
    }

    // ---- labels: the loudest, busiest parts are drops; the quietest are breaks (or the
    // intro / outro at the ends); parts that rise into a drop are builds; the rest are verses
    const double maxDb = *std::max_element (secLoud.begin(), secLoud.end());
    const double minDb = *std::min_element (secLoud.begin(), secLoud.end());
    const double range = juce::jmax (1.0, maxDb - minDb);
    const double maxHits = juce::jmax (1.0e-9, *std::max_element (secHits.begin(), secHits.end()));
    const size_t S = out.size();
    std::vector<double> level (S);
    for (size_t i = 0; i < S; ++i)
        // mostly loudness (drops are the loudest parts); drum hits only a little (a snare roll in a
        // build is busy, but it isn't a drop)
        level[i] = (secLoud[i] - minDb) / range * 0.9 + (drums != nullptr ? 0.1 * secHits[i] / maxHits : 0.1 * (secLoud[i] - minDb) / range);
    for (size_t i = 0; i < S; ++i)
    {
        auto& s = out[i];
        if (S == 1) { s.label = SectionLabel::Part; continue; }
        const bool top = level[i] >= 0.72 && range >= 3.0;
        const bool low = level[i] <= 0.3 && range >= 3.0;
        if (top)                         s.label = SectionLabel::Drop;
        else if (low && i == 0)          s.label = SectionLabel::Intro;
        else if (low && i + 1 == S)      s.label = SectionLabel::Outro;
        else if (low)                    s.label = SectionLabel::Break;
        else if (i == 0)                 s.label = SectionLabel::Intro;
        else if (i + 1 == S && secLoud[i] < secLoud[i - 1] - 2.0) s.label = SectionLabel::Outro;
        else                             s.label = SectionLabel::Verse;
    }
    for (size_t i = 0; i + 1 < S; ++i)
        if (out[i].label != SectionLabel::Drop && out[i + 1].label == SectionLabel::Drop && secRise[i] > 1.5)
            out[i].label = SectionLabel::Build;
    return out;
}

} // namespace km

namespace km
{

double estimateTempo (const juce::AudioBuffer<float>& audio, double sr)
{
    const int n = audio.getNumSamples();
    if (sr <= 0.0 || n < (int) (sr * 4.0)) return 0.0;
    // onset strength: the rise in log energy per 5 ms hop (up to the first 90 s)
    const int hop = juce::jmax (32, (int) std::round (sr / 200.0));
    const int frames = juce::jmin (n, (int) (sr * 90.0)) / hop;
    std::vector<double> e ((size_t) frames, 0.0), o ((size_t) frames, 0.0);
    juce::IIRFilter hp;
    hp.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 60.0));
    for (int f = 0; f < frames; ++f)
    {
        double s = 0.0;
        for (int i = 0; i < hop; ++i)
        {
            float v = 0.0f;
            for (int ch = 0; ch < audio.getNumChannels(); ++ch) v += audio.getSample (ch, f * hop + i);
            v = hp.processSingleSampleRaw (v);
            s += (double) v * v;
        }
        e[(size_t) f] = std::log10 (s / hop + 1.0e-10);
    }
    for (int f = 1; f < frames; ++f) o[(size_t) f] = juce::jmax (0.0, e[(size_t) f] - e[(size_t) f - 1]);
    // smooth the onsets a little (+-15 ms), so a hit a few ms off the grid still counts
    {
        const double k[7] = { 1, 2, 3, 4, 3, 2, 1 };
        std::vector<double> sm ((size_t) frames, 0.0);
        for (int f = 0; f < frames; ++f)
            for (int j = -3; j <= 3; ++j)
                if (f + j >= 0 && f + j < frames) sm[(size_t) f] += o[(size_t) (f + j)] * k[j + 3] / 16.0;
        o.swap (sm);
    }
    double mean = 0.0;
    for (auto v : o) mean += v;
    mean /= juce::jmax (1, frames);
    if (mean <= 1.0e-9) return 0.0;
    auto at = [&] (double pos) { const int i = (int) pos; const double f = pos - i; return o[(size_t) i] * (1.0 - f) + o[(size_t) i + 1] * f; };
    // how well a beat grid of 'lag' frames (best phase) lines up with the onsets, its off-beats counting half
    auto comb = [&] (double lag, bool beatsOnly = false)
    {
        double best = 0.0;
        for (int ph = 0; ph < (int) std::ceil (lag); ++ph)
        {
            double on = 0.0, off = 0.0;
            int nOn = 0, nOff = 0;
            for (double p = ph; p < frames - 1; p += lag)
            {
                on += at (p); ++nOn;
                if (p + 0.5 * lag < frames - 1) { off += at (p + 0.5 * lag); ++nOff; }
            }
            if (nOn > 0) best = juce::jmax (best, on / nOn + (beatsOnly ? 0.0 : 0.5 * (nOff > 0 ? off / nOff : 0.0)));
        }
        return best / mean;
    };
    auto score = [&] (double bpm) { return comb (60.0 * sr / hop / bpm) * ((bpm < 85.0 || bpm > 165.0) ? 0.9 : 1.0); };
    double best = 0.0, bestScore = -1.0;
    for (double bpm = 70.0; bpm <= 180.0 + 1.0e-9; bpm += 0.1)
    {
        if (juce::Thread::currentThreadShouldExit()) return 0.0;
        const double sc = score (bpm);
        if (sc > bestScore) { bestScore = sc; best = bpm; }
    }
    // half-time ambiguity (75 or 150?): below 90 BPM, take the double tempo if it fits nearly as well
    if (best < 90.0 && best * 2.0 <= 180.0)
    {
        // (on the beats alone: at the real tempo every beat has a hit, kicks and snares alike)
        const double on2 = comb (60.0 * sr / hop / (best * 2.0), true);
        if (on2 >= 0.75 * comb (60.0 * sr / hop / best, true)) { best *= 2.0; bestScore = score (best); }
    }
    const double coarse = best;
    for (double bpm = coarse - 0.1; bpm <= coarse + 0.1 + 1.0e-9; bpm += 0.01)
    {
        const double sc = score (bpm);
        if (sc > bestScore) { bestScore = sc; best = bpm; }
    }
    return bestScore > 0.0 ? std::round (best * 100.0) / 100.0 : 0.0;
}

} // namespace km
