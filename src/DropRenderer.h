#pragma once

#include "Model.h"
#include <atomic>
#include <functional>

namespace km
{

/** One finished render. Immutable once published.

    Only the part that can change is stored: mix / fx / music hold the samples from
    regionStart (the start of the build zone) to the end of the output. Before
    regionStart the output is simply the untouched clip, read from 'source'. This keeps
    renders fast and small even when a whole song is loaded. */
struct RenderResult
{
    enum class Layer { mix, fx, music };

    ClipPtr source;                     // the untouched clip (for A/B and display)
    ClipPtr played;                     // SONG B: the clip with song B spliced in after its seam (else null)
    const juce::AudioBuffer<float>& untouched() const { return (played != nullptr ? played : source)->audio; }
    juce::AudioBuffer<float> mix;       // [regionStart, length): processed music + fx layer
    juce::AudioBuffer<float> fx;        // [regionStart, length): fx layer only
    juce::AudioBuffer<float> music;     // [regionStart, length): processed music only (stems)
    juce::int64 regionStart = 0;
    juce::int64 length = 0;             // full output length (the clip plus any after-drop tail)

    float sampleAt (Layer layer, int ch, juce::int64 p) const noexcept
    {
        if (p < 0 || p >= length) return 0.0f;
        if (p < regionStart)
        {
            const auto* src = played != nullptr ? played.get() : source.get();
            if (layer == Layer::fx || src == nullptr || p >= src->audio.getNumSamples()) return 0.0f;
            return src->audio.getSample (juce::jmin (ch, src->audio.getNumChannels() - 1), (int) p);
        }
        const auto& b = layer == Layer::mix ? mix : (layer == Layer::fx ? fx : music);
        const auto i = p - regionStart;
        return i < b.getNumSamples() ? b.getSample (juce::jmin (ch, b.getNumChannels() - 1), (int) i) : 0.0f;
    }
    float mixAt (int ch, juce::int64 p) const noexcept { return sampleAt (Layer::mix, ch, p); }

    /** The same render without the moves linked to Tension (null when nothing is linked).
        The Tension knob blends live between it (0) and this render (1). */
    std::shared_ptr<const RenderResult> base;
    float tensionAt (Layer layer, int ch, juce::int64 p, float tension) const noexcept
    {
        const float v = sampleAt (layer, ch, p);
        if (base == nullptr || tension >= 0.9999f) return v;
        const float b = base->sampleAt (layer, ch, p);
        return b + (v - b) * tension;
    }

    /** A stereo copy of [a, b) of one layer (allocates; not for the audio thread). */
    juce::AudioBuffer<float> copyOf (Layer layer, juce::int64 a, juce::int64 b, float tension = 1.0f) const
    {
        a = juce::jlimit<juce::int64> (0, length, a);
        b = juce::jlimit<juce::int64> (a, length, b);
        juce::AudioBuffer<float> out (2, (int) (b - a));
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* d = out.getWritePointer (ch);
            for (juce::int64 p = a; p < b; ++p) d[p - a] = tensionAt (layer, ch, p, tension);
        }
        return out;
    }
    AnalysisPtr analysis;
    double sampleRate = 48000.0;
    double samplesPerBeat = 22153.8;    // at the clip's start (use beatOf / sampleOf for positions)
    double bpm = 120.0;                 // the song's tempo at its start, and where it changes
    std::vector<TempoChange> tempoChanges;
    /** Sample position <-> beats from the clip's start, following the song's tempo changes. */
    double beatOf (double sample) const noexcept
    {
        return tempoChanges.empty() ? sample / samplesPerBeat : tempoBeatAtSeconds (bpm, tempoChanges, sample / sampleRate);
    }
    double sampleOf (double beat) const noexcept
    {
        return tempoChanges.empty() ? beat * samplesPerBeat : tempoSecondsAt (bpm, tempoChanges, beat) * sampleRate;
    }
    juce::int64 zoneStart = 0, zoneEnd = 0;
    float limiterReductionDb = 0.0f;    // how hard the true-peak limiter worked (<= 0)
    float ceilingDb = -1.0f;
    int postLength = 0;                 // samples rendered after the drop (Impact / Sub Boom)
    int version = 0;
    int requestId = 0;                  // which request this render answers

    /** Every transition in the song (the one being edited is 'active'), in samples. */
    struct Zone
    {
        int id = 0;
        TransitionKind kind = TransitionKind::Up;
        juce::int64 start = 0, seam = 0, inEnd = 0;   // OUT = [start, seam), IN = [seam, inEnd)
        bool active = false;
    };
    std::vector<Zone> zones;
};
using ResultPtr = std::shared_ptr<const RenderResult>;

/** Each transition's last render, so editing one transition doesn't re-render the others.
    Used by one thread at a time. */
struct ZoneCache
{
    ZoneCache();
    ~ZoneCache();
    struct Entry;
    std::vector<std::unique_ptr<Entry>> entries;
    juce::uint32 clock = 0;
    struct SongBCache;                  // the tempo / key matched song B, and the song with it spliced in
    std::unique_ptr<SongBCache> songB;
};

/** Renders a DropModel (every transition in it) into a RenderResult. Thread-safe as long as
    'cache' (optional) isn't shared between threads. */
ResultPtr renderDrop (const DropModel& model, AnalysisPtr analysis, int version, ZoneCache* cache = nullptr);

/** Runs analysis + rendering on a background thread. The newest request wins. */
class RenderThread : private juce::Thread
{
public:
    RenderThread();
    ~RenderThread() override;

    void request (const DropModel& model, int requestId = 0);

    /** Stops the thread (waiting for a render in progress to finish). Call before tearing down
        anything onResult uses: after this, onResult is never called again. */
    void shutdown();

    /** Called on the render thread when a result is ready. */
    void setOnResult (std::function<void (ResultPtr)>);

    /** Stops and deletes a render thread without ever holding up the host: it's told to stop
        and cut off from its callback at once, then given up to 'waitMs' to finish. If it's still
        busy after that (something slow that can't be interrupted), it is left to finish on its
        own and frees itself, rather than being killed (which on Windows can hang the host).
        Returns false if it was left running. */
    static bool release (RenderThread*, int waitMs = 3000);

    /** Tests only: make each render take at least this long, ignoring requests to stop. */
    static std::atomic<int> testStallMs;

    AnalysisPtr getLatestAnalysis() const;

private:
    void run() override;
    void threadFinished();

    juce::CriticalSection lock;
    juce::CriticalSection callbackLock;   // onResult is only called / changed under this
    std::function<void (ResultPtr)> onResult;
    std::atomic<bool> released { false }; // left to finish on its own: delete ourselves at the end
    std::unique_ptr<DropModel> pending;
    int pendingId = 0;
    juce::WaitableEvent wake;
    int version = 0;

    // analysis cache
    struct AnalysisKey
    {
        const void* clip = nullptr; const void* drums = nullptr;
        float s1 = -1, s2 = -1, s3 = -1; double bpm = 0; double bpb = 0; int req = -1;
        std::vector<TempoChange> tempoChanges;
        juce::uint64 lineage = 0;
        bool operator== (const AnalysisKey& o) const
        {
            return clip == o.clip && lineage == o.lineage && drums == o.drums && s1 == o.s1 && s2 == o.s2 && s3 == o.s3 && bpm == o.bpm && bpb == o.bpb && req == o.req
                && tempoChanges == o.tempoChanges;
        }
    } cachedKey;
    AnalysisPtr cachedAnalysis;
    ClipPtr keepClip, keepDrums;   // keep the keyed clips alive so pointers stay unique
    ZoneCache zoneCache;           // render thread only
};

} // namespace km
