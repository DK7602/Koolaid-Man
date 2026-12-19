#include "DropRenderer.h"
#include "DrumDetector.h"
#include "MoveProcessors.h"
#include "Mastering.h"
#include "KeyDetector.h"
#include "SectionDetector.h"
#include "DiagLog.h"
#include <deque>

namespace km
{


namespace
{
    /** One transition as the renderer sees it. */
    struct ZoneSpec
    {
        int id = 0;
        TransitionKind kind = TransitionKind::Up;
        double zoneStart = 0.0, zoneEnd = 0.0, inBeats = 0.0;
        std::vector<Move> moves;
        Move tension;
        bool active = false;

        bool sameSound (const ZoneSpec& o) const
        {
            return zoneStart == o.zoneStart && zoneEnd == o.zoneEnd && inBeats == o.inBeats && moves == o.moves && tension == o.tension;
        }
    };

    std::vector<ZoneSpec> zonesOf (const DropModel& model)
    {
        std::vector<ZoneSpec> z;
        z.push_back ({ model.transitionId, model.kind, model.zoneStart, model.zoneEnd, model.inBeats, model.moves, model.tension, true });
        for (auto& t : model.others)
            z.push_back ({ t.id, t.kind, t.zoneStart, t.zoneEnd, t.inBeats, t.moves, t.tension, false });
        return z;
    }

    /** A transition's processed audio: [start, start + mix.getNumSamples()) of the output. */
    struct Segment
    {
        bool valid = false;
        juce::int64 start = 0, zoneEnd = 0, total = 0;
        int tail = 0, inLength = 0;
        juce::AudioBuffer<float> mix, music, fx;
        float limiterDb = 0.0f;
    };

    // Loudness guard: a build should rise, not jump. Each beat may be at most ~3.5 dB above
    // the original audio (or the zone's average, whichever is louder); smooth gain between beats.
    void loudnessGuard (juce::AudioBuffer<float>& main, juce::AudioBuffer<float>& fx, const juce::AudioBuffer<float>& original,
                        double spb, float refRms)
    {
        const int n = main.getNumSamples();
        const int beat = juce::jmax (256, (int) spb);
        const int numBeats = (n + beat - 1) / beat;
        auto rmsOf = [&] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>* b, int s0, int len)
        {
            double acc = 0.0;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = s0; i < s0 + len; ++i)
                {
                    const float v = a.getSample (ch, i) + (b != nullptr ? b->getSample (ch, i) : 0.0f);
                    acc += (double) v * v;
                }
            return std::sqrt (acc / juce::jmax (1, 2 * len));
        };
        const double allowance = std::pow (10.0, 3.5 / 20.0);
        std::vector<float> gains ((size_t) numBeats, 1.0f);
        for (int b = 0; b < numBeats; ++b)
        {
            const int s0 = b * beat, len = juce::jmin (beat, n - s0);
            const double allowed = juce::jmax (rmsOf (original, nullptr, s0, len), (double) refRms) * allowance;
            const double out = rmsOf (main, &fx, s0, len);
            gains[(size_t) b] = out > allowed ? (float) (allowed / out) : 1.0f;
        }
        bool any = false;
        for (auto gval : gains) any |= gval < 0.999f;
        if (! any)
            return;
        for (int i = 0; i < n; ++i)
        {
            // interpolate between beat centres
            const float pos = ((float) i - beat * 0.5f) / (float) beat;
            const int b0 = juce::jlimit (0, numBeats - 1, (int) std::floor (pos));
            const int b1 = juce::jmin (numBeats - 1, b0 + 1);
            const float f = juce::jlimit (0.0f, 1.0f, pos - (float) b0);
            const float gval = gains[(size_t) b0] * (1.0f - f) + gains[(size_t) b1] * f;
            for (int ch = 0; ch < 2; ++ch)
            {
                main.setSample (ch, i, main.getSample (ch, i) * gval);
                fx.setSample (ch, i, fx.getSample (ch, i) * gval);
            }
        }
    }

    // reference levels of the untouched audio, so added sounds sit at the track's level
    void measureLevels (const juce::AudioBuffer<float>& main, double sr, MoveContext& ctx)
    {
        const int n = main.getNumSamples();
        double ss = 0.0, ls = 0.0;
        float pk = 0.0f;
        juce::IIRFilter lp1, lp2;
        lp1.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 120.0));
        lp2.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 120.0));
        for (int i = 0; i < n; ++i)
        {
            const float l = main.getSample (0, i), r = main.getSample (1, i);
            ss += 0.5 * ((double) l * l + (double) r * r);
            pk = juce::jmax (pk, std::abs (l), std::abs (r));
            const float lo = lp2.processSingleSampleRaw (lp1.processSingleSampleRaw (0.5f * (l + r)));
            ls += (double) lo * lo;
        }
        ctx.refRms = (float) juce::jmax (1.0e-4, std::sqrt (ss / n));
        ctx.refPeak = juce::jlimit (0.05f, 1.0f, pk);
        ctx.lowRms = (float) juce::jmax (1.0e-4, std::sqrt (ls / n));
    }

    const ClipData* sampleFor (const DropModel& model, const Move& m)
    {
        if (m.hasSample())
            if (auto it = model.samples.find (m.sampleId); it != model.samples.end() && it->second != nullptr)
                return it->second.get();
        return nullptr;
    }

    /** Renders one transition. Returns false if the render was abandoned (the plug-in is closing). */
    bool renderZone (const DropModel& model, const ZoneSpec& z, const AnalysisPtr& analysis, Segment& seg)
    {
        const auto& clip = model.music->audio;
        const double sr = model.music->sampleRate;
        // the OUT part works at its own (average) tempo, everything from the seam on at the tempo
        // there: the same tempo when the song's tempo never changes
        const double spb = model.samplesPerBeatOver (z.zoneStart, z.zoneEnd, sr);
        const double spbIn = model.hasTempoChanges() ? model.samplesPerBeatAt (z.zoneEnd + 1.0e-6, sr) : spb;
        const int clipLen = clip.getNumSamples();

        const auto zs = juce::jlimit<juce::int64> (0, clipLen, (juce::int64) std::llround (model.beatToSample (z.zoneStart, sr)));
        const auto ze = juce::jlimit<juce::int64> (zs, clipLen, (juce::int64) std::llround (model.beatToSample (z.zoneEnd, sr)));
        seg.start = zs;
        seg.zoneEnd = ze;

        // Impact / Sub Boom ring past the drop. If the audio ends there, add a tail
        // (rounded up to whole bars so exports still land on the grid).
        int tail = 0;
        for (auto& m : z.moves)
            if (m.enabled && (playsAfterDrop (m.type) || (ringsPastSeam (m.type) && ! m.customRegion)))
            {
                const double endBeats = m.customRegion ? juce::jmax (0.25, m.regionEnd) : afterDropTailBeats (m, model.beatsPerBar(), model.bpmAt (z.zoneEnd));
                tail = juce::jmax (tail, (int) std::llround (endBeats * spbIn));
            }
        juce::int64 total = clipLen;
        if (ze + tail > clipLen + 8)   // (a few samples of rounding mustn't add a whole extra bar)
        {
            const double bpb = model.beatsPerBar();
            if (model.hasTempoChanges())
                total = (juce::int64) std::llround (model.beatToSample (std::ceil (model.sampleToBeat ((double) (ze + tail), sr) / bpb - 1.0e-6) * bpb, sr));
            else
            {
                const double barSamples = bpb * spb;
                total = (juce::int64) std::llround (std::ceil ((ze + tail) / barSamples - 1.0e-6) * barSamples);
            }
        }
        seg.tail = tail;
        seg.total = total;

        const int n = (int) (ze - zs);
        if (n < 64)
            return true;   // nothing to process (seg.valid stays false)

        // IN: the moves that work on the new section, after the seam (inside the clip)
        bool anyIn = false;
        for (auto& m : z.moves) anyIn |= m.enabled && usesInPart (m);
        const auto inSamples = model.hasTempoChanges() ? (juce::int64) std::llround (model.beatToSample (z.zoneEnd + z.inBeats, sr)) - ze
                                                       : (juce::int64) std::llround (z.inBeats * spb);
        const int inLen = anyIn ? (int) juce::jlimit<juce::int64> (0, clipLen - ze, inSamples) : 0;
        seg.inLength = inLen >= 64 ? inLen : 0;

        const int postLen = tail > 0 ? (int) juce::jmin<juce::int64> (tail, total - ze) : 0;
        const int fadeTail = ze + 24 < total ? 24 : 0;
        const int L = n + juce::jmax (postLen, seg.inLength, fadeTail);
        seg.mix.setSize (2, L);
        seg.fx.setSize (2, L);
        seg.mix.clear();
        seg.fx.clear();
        const int fromClip = (int) juce::jmin<juce::int64> (L, clipLen - zs);
        for (int ch = 0; ch < 2; ++ch)
            seg.mix.copyFrom (ch, 0, clip, juce::jmin (ch, clip.getNumChannels() - 1), (int) zs, fromClip);

        juce::AudioBuffer<float> main (2, n), fx (2, n);
        fx.clear();
        for (int ch = 0; ch < 2; ++ch)
            main.copyFrom (ch, 0, seg.mix, ch, 0, n);

        MoveContext ctx;
        ctx.sampleRate = sr;
        ctx.samplesPerBeat = spb;
        ctx.beatsPerBar = model.beatsPerBar();
        ctx.zoneStartInClip = zs;
        ctx.zoneStartOnGrid = model.hasTempoChanges() ? (juce::int64) std::llround (z.zoneStart * spb) : zs;
        ctx.dropInClip = ze;
        ctx.clip = &clip;
        ctx.drums = analysis.get();
        {
            const auto key = model.effectiveKey (analysis != nullptr ? analysis->key : KeyInfo {});
            ctx.tonic = key.found ? key.tonic : -1;
            ctx.minor = key.minor;
        }
        measureLevels (main, sr, ctx);
        const juce::AudioBuffer<float> original (main);

        // a move's Tension link: it fades in along the tension curve ('mirror' for IN moves)
        auto applyLinked = [&] (const Move& m, const MoveContext& c, juce::AudioBuffer<float>& mn, juce::AudioBuffer<float>& fxb,
                                bool mirror, auto&& apply)
        {
            std::unique_ptr<juce::AudioBuffer<float>> preMain, preFx;
            if (m.tensionLink)
            {
                preMain = std::make_unique<juce::AudioBuffer<float>> (mn);
                preFx = std::make_unique<juce::AudioBuffer<float>> (fxb);
            }
            MoveContext cc = c;
            cc.userSample = sampleFor (model, m);
            apply (m, cc, mn, fxb);
            if (m.tensionLink)
            {
                const int len = mn.getNumSamples();
                for (int i = 0; i < len; ++i)
                {
                    const double t = (double) i / len;
                    const float w = (float) shapeCurve (z.tension, mirror ? 1.0 - t : t, 1.0);
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float pm = preMain->getSample (ch, i), pf = preFx->getSample (ch, i);
                        mn.setSample (ch, i, pm + (mn.getSample (ch, i) - pm) * w);
                        fxb.setSample (ch, i, pf + (fxb.getSample (ch, i) - pf) * w);
                    }
                }
            }
        };

        for (auto& m : z.moves)
        {
            if (juce::Thread::currentThreadShouldExit())   // closing: stop now, this result is thrown away
                return false;
            if (! m.enabled || ! usesOutPart (m))
                continue;

            applyLinked (m, ctx, main, fx, false, [&] (const Move& mv, const MoveContext& c, juce::AudioBuffer<float>& mn, juce::AudioBuffer<float>& fb)
            {
                if (! mv.customRegion)
                {
                    applyMove (mv, c, mn, fb);
                    return;
                }
                // Timeline: run the move on its own slice of the build, then crossfade it in and out
                const double zoneBeats = n / spb;
                const int s0 = (int) std::llround (juce::jlimit (0.0, zoneBeats, zoneBeats + mv.regionStart) * spb);
                const int s1 = (int) std::llround (juce::jlimit (0.0, zoneBeats, zoneBeats + mv.regionEnd) * spb);
                const int len = s1 - s0;
                if (len < 64)
                    return;
                juce::AudioBuffer<float> sm (2, len), sf (2, len);
                for (int ch = 0; ch < 2; ++ch)
                {
                    sm.copyFrom (ch, 0, mn, ch, s0, len);
                    sf.copyFrom (ch, 0, fb, ch, s0, len);
                }
                const juce::AudioBuffer<float> beforeMain (sm), beforeFx (sf);
                MoveContext sc = c;
                sc.zoneStartInClip = c.zoneStartInClip + s0;
                sc.zoneStartOnGrid = c.zoneStartOnGrid + s0;
                sc.lengthOverride = len / spb;
                applyMove (mv, sc, sm, sf);
                const int xf = juce::jmin (len / 4, (int) (0.005 * sr) + 1);
                for (int ch = 0; ch < 2; ++ch)
                {
                    for (int i = 0; i < xf; ++i)
                    {
                        const float a = (float) i / xf;
                        if (s0 > 0)
                        {
                            sm.setSample (ch, i, beforeMain.getSample (ch, i) * (1.0f - a) + sm.getSample (ch, i) * a);
                            sf.setSample (ch, i, beforeFx.getSample (ch, i) * (1.0f - a) + sf.getSample (ch, i) * a);
                        }
                        if (s1 < n)
                        {
                            const int k = len - 1 - i;
                            sm.setSample (ch, k, beforeMain.getSample (ch, k) * (1.0f - a) + sm.getSample (ch, k) * a);
                            sf.setSample (ch, k, beforeFx.getSample (ch, k) * (1.0f - a) + sf.getSample (ch, k) * a);
                        }
                    }
                    mn.copyFrom (ch, s0, sm, ch, 0, len);
                    fb.copyFrom (ch, s0, sf, ch, 0, len);
                }
            });
        }

        // The build starts without a click: fade from the untouched audio into the processed
        // build over 5 ms (a gate, pitch shift or filter can't switch in mid-waveform)
        {
            const int entry = juce::jmin (n / 4, (int) (0.005 * sr) + 1);
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* mm = main.getWritePointer (ch);
                auto* ff = fx.getWritePointer (ch);
                auto* oo = original.getReadPointer (ch);
                for (int i = 0; i < entry; ++i)
                {
                    const float a = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) entry);
                    mm[i] = oo[i] + (mm[i] - oo[i]) * a;
                    ff[i] *= a;
                }
            }
        }

        if (juce::Thread::currentThreadShouldExit()) return false;
        loudnessGuard (main, fx, original, spb, ctx.refRms);
        if (juce::Thread::currentThreadShouldExit()) return false;

        // write the zone back: processed music + fx layer (and the music alone, for stems)
        seg.music.makeCopyOf (seg.mix);
        for (int ch = 0; ch < 2; ++ch)
        {
            seg.music.copyFrom (ch, 0, main, ch, 0, n);
            auto* out = seg.mix.getWritePointer (ch, 0);
            auto* m = main.getReadPointer (ch);
            auto* f = fx.getReadPointer (ch);
            for (int i = 0; i < n; ++i)
                out[i] = m[i] + f[i];
            seg.fx.copyFrom (ch, 0, fx, ch, 0, n);
        }

        // True-peak limiting: -1 dBTP, or the track's own true peak if it is already mastered
        // hotter (never above -0.1 dBTP), so the build matches the audio around it.
        const float ceiling = juce::Decibels::decibelsToGain (-1.0f);
        {
            // one gain curve, computed on the mix, applied to the stems too, so music + fx == mix
            const auto gain = truePeakGain (seg.mix, 0, n, sr, ceiling, &original, 0);
            seg.limiterDb = applyGain (seg.mix, 0, gain);
            applyGain (seg.fx, 0, gain);
            applyGain (seg.music, 0, gain);
        }

        if (juce::Thread::currentThreadShouldExit()) return false;
        // micro fades either side of the drop so the hit lands without a click
        const int dropFade = juce::jmin (n, 64);
        for (auto* buf : { &seg.mix, &seg.music, &seg.fx })   // all three, so the stems still add up
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* out = buf->getWritePointer (ch, 0);
                for (int i = 0; i < dropFade; ++i)
                    out[n - dropFade + i] *= (float) (dropFade - i) / dropFade;
                if (fadeTail > 0)
                {
                    auto* post = buf->getWritePointer (ch, n);
                    for (int i = 0; i < 24; ++i)
                        post[i] *= (float) i / 24.0f;
                }
            }

        // IN: the new section's moves, full at the seam and easing out across the IN part
        juce::AudioBuffer<float> inBefore;
        if (seg.inLength > 0)
        {
            const int il = seg.inLength;
            juce::AudioBuffer<float> inMain (2, il), inFx (2, il);
            inFx.clear();
            for (int ch = 0; ch < 2; ++ch)
                inMain.copyFrom (ch, 0, seg.music, ch, n, il);
            inBefore.makeCopyOf (inMain);
            MoveContext ic = ctx;
            ic.inSide = true;
            ic.zoneStartInClip = ze;
            ic.samplesPerBeat = spbIn;
            ic.zoneStartOnGrid = model.hasTempoChanges() ? (juce::int64) std::llround (z.zoneEnd * spbIn) : ze;
            ic.lengthOverride = il / spbIn;
            measureLevels (inMain, sr, ic);
            for (auto& m : z.moves)
            {
                if (juce::Thread::currentThreadShouldExit())
                    return false;
                if (m.enabled && usesInPart (m))
                    applyLinked (m, ic, inMain, inFx, true, [il] (const Move& mv, const MoveContext& c, juce::AudioBuffer<float>& mn, juce::AudioBuffer<float>& fb)
                    {
                        if (! inMoveNeedsRelease (mv))
                        {
                            applyMove (mv, c, mn, fb);
                            return;
                        }
                        // full at the seam, released to the audio as it was across the IN part
                        const juce::AudioBuffer<float> dryMain (mn), dryFx (fb);
                        applyMove (mv, c, mn, fb);
                        for (int i = 0; i < il; ++i)
                        {
                            const float w = (float) shapeCurve (mv, (double) i / il, 1.0);   // (mirrored: 1 at the seam)
                            for (int ch = 0; ch < 2; ++ch)
                            {
                                mn.setSample (ch, i, dryMain.getSample (ch, i) + (mn.getSample (ch, i) - dryMain.getSample (ch, i)) * w);
                                fb.setSample (ch, i, dryFx.getSample (ch, i) + (fb.getSample (ch, i) - dryFx.getSample (ch, i)) * w);
                            }
                        }
                    });
            }
            // leave the IN part without a click: 5 ms back into the untouched audio
            const int exitLen = juce::jmin (il / 4, (int) (0.005 * sr) + 1);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < exitLen; ++i)
                {
                    const int k = il - exitLen + i;
                    const float a = 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (float) (i + 1) / (float) exitLen);
                    inMain.setSample (ch, k, inBefore.getSample (ch, k) + (inMain.getSample (ch, k) - inBefore.getSample (ch, k)) * a);
                    inFx.setSample (ch, k, inFx.getSample (ch, k) * a);
                }
            loudnessGuard (inMain, inFx, inBefore, spbIn, ic.refRms);
            for (int ch = 0; ch < 2; ++ch)
            {
                seg.music.copyFrom (ch, n, inMain, ch, 0, il);
                seg.fx.copyFrom (ch, n, inFx, ch, 0, il);
                auto* out = seg.mix.getWritePointer (ch, n);
                for (int i = 0; i < il; ++i)
                    out[i] = inMain.getSample (ch, i) + inFx.getSample (ch, i);
            }
        }

        // after-drop moves (Impact, Sub Boom) land on the downbeat
        if (postLen > 0 || seg.inLength > 0)
        {
            juce::AudioBuffer<float> post (2, juce::jmax (1, postLen)), under (2, juce::jmax (1, postLen));
            post.clear();
            under.clear();   // (hits that sit under the song: see Move::keepSong)
            bool anyUnder = false;
            for (auto& m : z.moves)
            {
                if (juce::Thread::currentThreadShouldExit())
                    return false;
                if (postLen <= 0 || ! m.enabled) continue;
                if (! playsAfterDrop (m.type) && ! (ringsPastSeam (m.type) && ! m.customRegion)) continue;
                MoveContext pc = ctx;
                pc.samplesPerBeat = spbIn;   // after the seam: the tempo there
                pc.userSample = sampleFor (model, m);
                auto& into = m.keepSong && playsAfterDrop (m.type) ? under : post;
                anyUnder |= &into == &under;
                if (! m.customRegion)
                {
                    renderAfterDrop (m, pc, into);
                    continue;
                }
                // timed hit: starts regionStart beats after the drop and rings for the region's length
                const int off = (int) std::llround (juce::jmax (0.0, m.regionStart) * spbIn);
                const int len = juce::jmin (postLen - off, (int) std::llround ((m.regionEnd - juce::jmax (0.0, m.regionStart)) * spbIn));
                if (off >= postLen || len < 256) continue;
                juce::AudioBuffer<float> part (2, len);
                part.clear();
                MoveContext sc = pc;
                sc.lengthOverride = len / spbIn;
                renderAfterDrop (m, sc, part);
                for (int ch = 0; ch < 2; ++ch)
                    into.addFrom (ch, off, part, ch, 0, len);
            }
            // -1 dBTP, but the audio that was already after the drop keeps its own level
            const int tpLen = juce::jmax (postLen, seg.inLength);
            juce::AudioBuffer<float> before (2, tpLen);
            for (int ch = 0; ch < 2; ++ch)
            {
                before.copyFrom (ch, 0, seg.mix, ch, n, tpLen);
                if (seg.inLength > 0)
                    before.copyFrom (ch, 0, inBefore, ch, 0, seg.inLength);   // the untouched new section
            }
            if (postLen > 0)
                for (int ch = 0; ch < 2; ++ch)
                {
                    seg.mix.addFrom (ch, n, post, ch, 0, postLen);
                    seg.fx.addFrom (ch, n, post, ch, 0, postLen);
                }
            if (postLen > 0 && anyUnder)
            {
                // Hits set to sit under the vocal (Move::keepSong): the music makes room for them, the
                // vocal keeps its volume. A mix is one signal, so the vocal's zone is where a lead vocal
                // sits: the middle of the stereo picture, 150 Hz to 7 kHz. The rest (the 808 and kick,
                // the wide parts, the top end) ducks under the hits like on any drop; the vocal's zone
                // dips by 1 dB at most; and the hits take the room that's left, at a steady level.
                // (Leaving the whole song alone and fitting the hits in what room was left lost them
                // on a loud mix.)
                const int L = tpLen;
                juce::AudioBuffer<float> voc (2, L), rest (2, L), fixedPart (2, L), trial (2, L);
                {
                    juce::AudioBuffer<float> mid (1, L);
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        rest.copyFrom (ch, 0, seg.music, ch, n, L);
                        fixedPart.copyFrom (ch, 0, seg.mix, ch, n, L);   // the song + the hits that don't sit under it
                        fixedPart.addFrom (ch, 0, rest, ch, 0, L, -1.0f);  // ...less the song: those hits alone
                    }
                    mid.clear();
                    mid.addFrom (0, 0, rest, 0, 0, L, 0.5f);
                    mid.addFrom (0, 0, rest, 1, 0, L, 0.5f);
                    const auto below = zeroPhaseLowpassed (zeroPhaseLowpassed (mid, sr, 120.0), sr, 120.0);   // (steep: a voice's low notes stay)
                    const auto upTo = zeroPhaseLowpassed (mid, sr, 7000.0);
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        voc.copyFrom (ch, 0, upTo, 0, 0, L);
                        voc.addFrom (ch, 0, below, 0, 0, L, -1.0f);
                        rest.addFrom (ch, 0, voc, ch, 0, L, -1.0f);
                    }
                }
                std::vector<float> vocGain ((size_t) L, 1.0f), restGain ((size_t) L, 1.0f), hit ((size_t) postLen, 1.0f);
                auto build = [&]
                {
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        auto* t = trial.getWritePointer (ch);
                        for (int i = 0; i < L; ++i)
                            t[i] = vocGain[(size_t) i] * voc.getSample (ch, i) + restGain[(size_t) i] * rest.getSample (ch, i) + fixedPart.getSample (ch, i)
                                 + (i < postLen ? hit[(size_t) i] * under.getSample (ch, i) : 0.0f);
                    }
                };
                // a gain that may only go as high as v asks, held through the lookahead, eased back up
                // over 'release' seconds and smoothed over the lookahead (so it's still under every
                // need once past the first lookahead); 'startAt' is the gain just before the drop, eased from
                auto ease = [sr] (std::vector<float>& v, int count, double lookSeconds, double release, float startAt)
                {
                    if (count <= 0) return;
                    const int look = juce::jmax (1, (int) std::lround (lookSeconds * sr));
                    std::vector<float> held ((size_t) count);
                    std::deque<int> dq;
                    for (int i = count - 1; i >= 0; --i)   // (the least within the lookahead)
                    {
                        while (! dq.empty() && v[(size_t) dq.back()] >= v[(size_t) i]) dq.pop_back();
                        dq.push_back (i);
                        while (dq.front() > i + look - 1) dq.pop_front();
                        held[(size_t) i] = v[(size_t) dq.front()];
                    }
                    const float rel = 1.0f - std::exp (-1.0f / (float) (release * sr));
                    float prev = held[0];
                    for (int i = 0; i < count; ++i)
                    {
                        prev = juce::jmin (held[(size_t) i], prev + (1.0f - prev) * rel);
                        held[(size_t) i] = prev;
                    }
                    double acc = (double) startAt * look;
                    std::vector<float> win ((size_t) look, startAt);
                    for (int i = 0; i < count; ++i)
                    {
                        acc += held[(size_t) i] - win[(size_t) (i % look)];
                        win[(size_t) (i % look)] = held[(size_t) i];
                        v[(size_t) i] = (float) juce::jlimit (0.0, 1.0, acc / look);
                    }
                };
                // how loud the mix may get: -1 dBTP, or what the song already had there, or what it has
                // now without the hits (over then: not their doing)
                std::vector<float> allowed ((size_t) L);
                {
                    std::fill (hit.begin(), hit.end(), 0.0f);
                    build();
                    const auto own = truePeakEnvelope (trial, 0, L);
                    const auto ref = truePeakEnvelope (before, 0, L);
                    for (int i = 0; i < L; ++i)
                        allowed[(size_t) i] = juce::jmax (ceiling * 0.99f, ref[(size_t) i], own[(size_t) i]);
                }
                // 1) the music ducks under the hits, as far as they need (down to -12 dB): for each
                // moment, the most of it that fits with the hits in full (found by halving), eased like a
                // limiter (5 ms ahead, back over 100 ms)
                {
                    const float floorGain = 0.25f;
                    std::fill (hit.begin(), hit.end(), 1.0f);
                    std::vector<float> lo ((size_t) L, floorGain), hi ((size_t) L, 1.0f);
                    for (int i = postLen; i < L; ++i) lo[(size_t) i] = 1.0f;   // (no hits there)
                    for (int it = 0; it < 10; ++it)
                    {
                        for (int i = 0; i < L; ++i) restGain[(size_t) i] = 0.5f * (lo[(size_t) i] + hi[(size_t) i]);
                        build();
                        const auto env = truePeakEnvelope (trial, 0, L);
                        for (int i = 0; i < postLen; ++i)
                            (env[(size_t) i] > allowed[(size_t) i] ? hi : lo)[(size_t) i] = restGain[(size_t) i];
                    }
                    restGain = lo;
                    const int look = juce::jmax (1, (int) std::lround (0.005 * sr));
                    const float first = *std::min_element (lo.begin(), lo.begin() + juce::jmin (L, look + 1));
                    ease (restGain, L, 0.005, 0.10, first);   // (ducked from the drop itself: the seam hides the step)
                }
                // 2) the vocal's zone dips by 1 dB while that's not room enough (in over 5 ms, back over 150 ms)
                {
                    build();
                    const auto env = truePeakEnvelope (trial, 0, L);
                    const float dip = juce::Decibels::decibelsToGain (-1.0f);
                    for (int i = 0; i < L; ++i)
                        vocGain[(size_t) i] = i < postLen && env[(size_t) i] > allowed[(size_t) i] ? dip : 1.0f;
                    ease (vocGain, L, 0.005, 0.15, 1.0f);
                }
                // 3) the hits take the room that's left, at a steady level. (Following the room moment by
                // moment made their volume flicker with every peak of the song, which on a busy mix
                // sounded like static.) The room each moment leaves (found by halving; scaling the hits
                // by how far the mix went over overshot and left nothing of them), its least per
                // millisecond averaged over 60 ms, and then as much of that as keeps what the final limit
                // takes off the song under the hits (where it catches a peak) to 1 dB on average in
                // every tenth of a second (so the start of a vocal line isn't the part that dips).
                {
                    std::vector<float> lo ((size_t) postLen, 0.0f), hi ((size_t) postLen, 1.0f);
                    for (int it = 0; it < 10; ++it)
                    {
                        for (int i = 0; i < postLen; ++i) hit[(size_t) i] = 0.5f * (lo[(size_t) i] + hi[(size_t) i]);
                        build();
                        const auto env = truePeakEnvelope (trial, 0, L);
                        for (int i = 0; i < postLen; ++i)
                            (env[(size_t) i] > allowed[(size_t) i] ? hi : lo)[(size_t) i] = hit[(size_t) i];
                    }
                    const int B = juce::jmax (1, (int) std::lround (0.001 * sr)), nb = (postLen + B - 1) / B, K = 30;
                    std::vector<double> least ((size_t) nb, 1.0), sum ((size_t) nb + 1, 0.0);
                    for (int i = 0; i < postLen; ++i)
                        least[(size_t) (i / B)] = juce::jmin (least[(size_t) (i / B)], (double) lo[(size_t) i]);
                    for (int k = 0; k < nb; ++k) sum[(size_t) k + 1] = sum[(size_t) k] + least[(size_t) k];
                    auto avgAt = [&] (int k)
                    {
                        const int a = juce::jmax (0, k - K), b = juce::jmin (nb, k + K + 1);
                        return (sum[(size_t) b] - sum[(size_t) a]) / (b - a);
                    };
                    std::vector<float> steady ((size_t) postLen);
                    for (int i = 0; i < postLen; ++i)
                    {
                        const double pos = (i + 0.5) / B - 0.5;
                        const int k0 = juce::jlimit (0, nb - 1, (int) std::floor (pos)), k1 = juce::jmin (nb - 1, k0 + 1);
                        const double f = juce::jlimit (0.0, 1.0, pos - k0);
                        steady[(size_t) i] = (float) (avgAt (k0) * (1.0 - f) + avgAt (k1) * f);
                    }
                    // (where the hits really sound: their level, eased over 10 ms, above a tenth of its most)
                    std::vector<char> sounding ((size_t) postLen, 0);
                    {
                        std::vector<float> e ((size_t) postLen);
                        const int w = juce::jmax (1, (int) (0.010 * sr));
                        double acc = 0.0;
                        float most = 0.0f;
                        for (int i = 0; i < postLen; ++i)
                        {
                            acc += juce::jmax (std::abs (under.getSample (0, i)), std::abs (under.getSample (1, i)));
                            if (i >= w) acc -= juce::jmax (std::abs (under.getSample (0, i - w)), std::abs (under.getSample (1, i - w)));
                            e[(size_t) i] = (float) (acc / w);
                            most = juce::jmax (most, e[(size_t) i]);
                        }
                        for (int i = 0; i < postLen; ++i) sounding[(size_t) i] = e[(size_t) i] > 0.1f * most;
                    }
                    auto songTakenDb = [&] (float c)   // (the most, in any tenth of a second the hits sound in)
                    {
                        for (int i = 0; i < postLen; ++i) hit[(size_t) i] = c * steady[(size_t) i];
                        build();
                        const auto g = truePeakGain (trial, 0, L, sr, ceiling, &before, 0);
                        if (g.empty()) return 0.0;
                        const int win = juce::jmax (1, (int) (0.1 * sr)), step = juce::jmax (1, win / 10);
                        double worst = 0.0;
                        for (int w0 = 0; w0 < postLen; w0 += step)
                        {
                            double acc = 0.0;
                            int count = 0;
                            const int w1 = juce::jmin (postLen, w0 + win);
                            for (int i = w0; i < w1; ++i)
                                if (sounding[(size_t) i])
                                {
                                    acc += juce::Decibels::gainToDecibels (juce::jmax (1.0e-4f, g[(size_t) i]));
                                    ++count;
                                }
                            if (count * 2 >= w1 - w0 && count > 0) worst = juce::jmin (worst, acc / count);
                        }
                        return worst;
                    };
                    const double budgetDb = -1.0;
                    float c = 1.0f;
                    if (songTakenDb (1.0f) < budgetDb)
                    {
                        float cLo = 0.0f, cHi = 1.0f;
                        for (int it = 0; it < 8; ++it)
                        {
                            const float mid = 0.5f * (cLo + cHi);
                            (songTakenDb (mid) < budgetDb ? cHi : cLo) = mid;
                        }
                        c = cLo;
                    }
                    for (int i = 0; i < postLen; ++i) hit[(size_t) i] = c * steady[(size_t) i];
                }
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < L; ++i)
                    {
                        const float song = vocGain[(size_t) i] * voc.getSample (ch, i) + restGain[(size_t) i] * rest.getSample (ch, i);
                        const float h = i < postLen ? hit[(size_t) i] * under.getSample (ch, i) : 0.0f;
                        seg.music.setSample (ch, n + i, song);
                        seg.fx.addSample (ch, n + i, h);
                        seg.mix.setSample (ch, n + i, song + fixedPart.getSample (ch, i) + h);
                    }
            }
            const auto gain = truePeakGain (seg.mix, n, tpLen, sr, ceiling, &before, 0);
            applyGain (seg.mix, n, gain);
            applyGain (seg.fx, n, gain);
            applyGain (seg.music, n, gain);
        }
        seg.valid = true;
        return true;
    }

}

struct ZoneCache::Entry
{
    ClipPtr music;
    AnalysisPtr analysis;
    double bpm = 0.0;
    std::vector<TempoChange> tempoChanges;
    int tsNum = 0, tsDen = 0, keyMode = 0;
    std::map<juce::String, ClipPtr> samples;
    double zoneStart = 0.0, zoneEnd = 0.0, inBeats = 0.0;
    std::vector<Move> moves;
    Move tension;
    std::shared_ptr<const Segment> segment;
    juce::uint32 lastUse = 0;
};

// the cached zone's song is this one, or an earlier copy of it (FOLLOW MIX) that only differs
// away from the zone
static bool sameMusic (const ZoneCache::Entry& e, const DropModel& model)
{
    if (e.music == model.music) return true;
    if (e.music == nullptr || model.music == nullptr || model.songB.clip != nullptr || e.segment == nullptr) return false;
    const double sr = model.music->sampleRate;
    const auto margin = (juce::int64) juce::jmax (8.0 * sr, model.beatToSample (model.zoneStart + 4.0 * model.beatsPerBar(), sr)
                                                            - model.beatToSample (model.zoneStart, sr));
    return model.music->sameRangeAs (*e.music, e.segment->start - margin, e.segment->start + e.segment->total + margin);
}

static bool sameContext (const ZoneCache::Entry& e, const DropModel& model, const AnalysisPtr& analysis)
{
    if (! sameMusic (e, model) || e.analysis != analysis || e.bpm != model.bpm || e.tempoChanges != model.tempoChanges || e.tsNum != model.tsNum || e.tsDen != model.tsDen
        || e.keyMode != model.keyMode || e.samples.size() != model.samples.size())
        return false;
    for (auto& [id, clip] : model.samples)
    {
        auto it = e.samples.find (id);
        if (it == e.samples.end() || it->second != clip) return false;
    }
    return true;
}

struct ZoneCache::SongBCache
{
    // B tempo / key matched
    ClipPtr bIn; double ratio = 0.0; int semis = 0; double sr = 0.0;
    std::shared_ptr<juce::AudioBuffer<float>> matched;
    // the song with B spliced in
    ClipPtr aIn; const void* matchedFor = nullptr; juce::int64 seam = -1, zs = -1, start = -1; int blend = -1;
    juce::int64 spliceFrom = -1;   // where the spliced song starts to differ from the song
    bool autoGain = true; float gainDb = 0.0f;
    ClipPtr spliced;
};

ZoneCache::ZoneCache() = default;
ZoneCache::~ZoneCache() = default;

/** SONG B: the song up to the switching transition's seam, then song B (tempo matched to the
    song, key shifted, loudness matched), from the beat of B that lands on the seam. With the
    blend on, the bars of B before that beat come in under the OUT part (high-passed, so the
    low end stays the old song's until the seam). Null if B isn't switched to. */
static ClipPtr songWithB (const DropModel& model, ZoneCache* cache, juce::int64& spliceFrom)
{
    const auto& b = model.songB;
    if (! b.active() || model.music == nullptr || b.clip == nullptr || b.clip->audio.getNumSamples() < 1024) return nullptr;
    double zoneStart = -1.0, zoneEnd = -1.0;
    if (b.atTransition == model.transitionId) { zoneStart = model.zoneStart; zoneEnd = model.zoneEnd; }
    for (auto& t : model.others) if (t.id == b.atTransition) { zoneStart = t.zoneStart; zoneEnd = t.zoneEnd; }
    if (zoneEnd < 0.0) return nullptr;

    const auto& A = model.music->audio;
    const double sr = model.music->sampleRate;
    const double seamBpm = model.bpmAt (zoneEnd), spb = sr * 60.0 / seamBpm;   // B matches the tempo at its seam
    const auto seam = juce::jlimit<juce::int64> (0, A.getNumSamples(), (juce::int64) std::llround (model.beatToSample (zoneEnd, sr)));
    const auto zs = juce::jlimit<juce::int64> (0, seam, (juce::int64) std::llround (model.beatToSample (zoneStart, sr)));
    // (a tempo match stretches by at most 2x either way; past that it isn't a tempo match)
    const double ratio = b.bpm > 1.0 && seamBpm > 1.0 ? juce::jlimit (0.5, 2.0, b.bpm / seamBpm) : 1.0;

    ZoneCache local;
    ZoneCache* c = cache != nullptr ? cache : &local;
    if (c->songB == nullptr) c->songB = std::make_unique<ZoneCache::SongBCache>();
    auto& bc = *c->songB;

    if (bc.matched == nullptr || bc.bIn != b.clip || bc.ratio != ratio || bc.semis != b.semitones || bc.sr != sr)
    {
        auto m = std::make_shared<juce::AudioBuffer<float>>();
        m->makeCopyOf (b.clip->audio);
        if (std::abs (ratio - 1.0) > 1.0e-4)
            *m = timeStretched (*m, sr, ratio);
        if (juce::Thread::currentThreadShouldExit()) return nullptr;
        if (b.semitones != 0)
            pitchShifted (*m, sr, (double) b.semitones);
        if (juce::Thread::currentThreadShouldExit()) return nullptr;
        bc.matched = m;
        bc.bIn = b.clip; bc.ratio = ratio; bc.semis = b.semitones; bc.sr = sr;
        bc.spliced = nullptr;
    }
    const auto& Bm = *bc.matched;
    const auto start = juce::jlimit<juce::int64> (0, juce::jmax (0, Bm.getNumSamples() - 1), (juce::int64) std::llround (b.startBeat * spb));
    if (bc.spliced != nullptr && bc.aIn == model.music && bc.matchedFor == bc.matched.get() && bc.seam == seam && bc.zs == zs
        && bc.start == start && bc.blend == b.blend && bc.autoGain == b.autoGain && bc.gainDb == b.gainDb)
    {
        spliceFrom = bc.spliceFrom;
        return bc.spliced;
    }

    // loudness: B's first 8 bars after the landing vs the song's 8 bars before the seam
    float g = juce::Decibels::decibelsToGain (b.gainDb);
    if (b.autoGain)
    {
        const int win = (int) (8.0 * model.beatsPerBar() * spb);
        auto rms = [] (const juce::AudioBuffer<float>& x, juce::int64 from, int len)
        {
            from = juce::jlimit<juce::int64> (0, x.getNumSamples(), from);
            len = (int) juce::jmin<juce::int64> (len, x.getNumSamples() - from);
            double acc = 0.0;
            for (int ch = 0; ch < x.getNumChannels(); ++ch)
                for (int i = 0; i < len; ++i) acc += (double) x.getSample (ch, (int) from + i) * x.getSample (ch, (int) from + i);
            return len > 0 ? std::sqrt (acc / (len * x.getNumChannels())) : 0.0;
        };
        const double ra = rms (A, seam - win, win), rb = rms (Bm, start, win);
        if (ra > 1.0e-5 && rb > 1.0e-5) g *= (float) juce::jlimit (0.25, 4.0, ra / rb);
    }

    const auto bLen = (juce::int64) Bm.getNumSamples() - start;
    auto out = std::make_shared<ClipData>();
    out->sampleRate = sr;
    out->name = model.music->name + " > " + b.clip->name;
    out->audio.setSize (2, (int) (seam + bLen));
    out->audio.clear();
    for (int ch = 0; ch < 2; ++ch)
    {
        out->audio.copyFrom (ch, 0, A, juce::jmin (ch, A.getNumChannels() - 1), 0, (int) seam);
        out->audio.addFrom (ch, (int) seam, Bm, juce::jmin (ch, Bm.getNumChannels() - 1), (int) start, (int) bLen, g);
    }
    spliceFrom = seam;
    if (b.blend == 1)
    {
        // B's bars before the landing come in under the OUT part, high-passed (250 Hz)
        const int pre = (int) juce::jmin (seam - zs, start);
        if (pre > 64)
        {
            spliceFrom = seam - pre;
            juce::AudioBuffer<float> p (2, pre);
            for (int ch = 0; ch < 2; ++ch) p.copyFrom (ch, 0, Bm, juce::jmin (ch, Bm.getNumChannels() - 1), (int) (start - pre), pre);
            const auto lo = zeroPhaseLowpassed (p, sr, 250.0);
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* d = out->audio.getWritePointer (ch, (int) (seam - pre));
                for (int i = 0; i < pre; ++i)
                {
                    const float t = (float) i / (float) pre;
                    const float w = t * t * (3.0f - 2.0f * t);
                    d[i] += (p.getSample (ch, i) - lo.getSample (ch, i)) * g * w;
                }
            }
        }
    }
    bc.aIn = model.music; bc.matchedFor = bc.matched.get(); bc.seam = seam; bc.zs = zs; bc.start = start;
    bc.blend = b.blend; bc.autoGain = b.autoGain; bc.gainDb = b.gainDb;
    bc.spliceFrom = spliceFrom;
    bc.spliced = out;
    return out;
}

ResultPtr renderDrop (const DropModel& model, AnalysisPtr analysis, int version, ZoneCache* cache)
{
    // SONG B: render the song with B spliced in after its seam (the transitions work on it as usual)
    if (model.songB.active() && model.music != nullptr)
    {
        juce::int64 spliceFrom = 0;
        if (auto withB = songWithB (model, cache, spliceFrom))
        {
            DropModel m2 = model;
            m2.music = withB;
            m2.songB = {};
            auto r = std::const_pointer_cast<RenderResult> (renderDrop (m2, analysis, version, cache));
            r->played = withB;
            r->source = model.music;   // (the result still answers to the song you loaded)
            r->addChanged (spliceFrom, r->length);   // (from there on it's song B)
            if (r->base != nullptr)
            {
                auto base = std::const_pointer_cast<RenderResult> (r->base);
                base->played = withB;
                base->source = model.music;
            }
            return r;
        }
        if (juce::Thread::currentThreadShouldExit()) return std::make_shared<RenderResult>();
    }

    auto res = std::make_shared<RenderResult>();
    res->version = version;
    res->analysis = analysis;
    if (model.music == nullptr || model.music->audio.getNumSamples() == 0)
        return res;

    const auto& clip = model.music->audio;
    const double sr = model.music->sampleRate;
    const double spb = model.samplesPerBeat (sr);
    const int clipLen = clip.getNumSamples();

    res->source = model.music;
    res->sampleRate = sr;
    res->samplesPerBeat = spb;
    res->bpm = model.bpm;
    res->tempoChanges = model.tempoChanges;

    // every transition in the song, each rendered on its own (cached while you edit another)
    const auto zones = zonesOf (model);
    std::vector<std::shared_ptr<const Segment>> segs;
    for (auto& z : zones)
    {
        std::shared_ptr<const Segment> seg;
        if (cache != nullptr)
            for (auto& e : cache->entries)
                if (e->zoneStart == z.zoneStart && e->zoneEnd == z.zoneEnd && e->inBeats == z.inBeats && e->moves == z.moves
                    && e->tension == z.tension && sameContext (*e, model, analysis))
                {
                    seg = e->segment;
                    e->lastUse = ++cache->clock;
                    e->music = model.music;   // (an updated copy of the same song: let the old one go)
                    break;
                }
        if (seg == nullptr)
        {
            auto s = std::make_shared<Segment>();
            if (! renderZone (model, z, analysis, *s))
                return res;   // abandoned (closing)
            seg = s;
            if (cache != nullptr)
            {
                auto e = std::make_unique<ZoneCache::Entry>();
                e->music = model.music; e->analysis = analysis; e->bpm = model.bpm; e->tempoChanges = model.tempoChanges;
                e->tsNum = model.tsNum; e->tsDen = model.tsDen; e->keyMode = model.keyMode; e->samples = model.samples;
                e->zoneStart = z.zoneStart; e->zoneEnd = z.zoneEnd; e->inBeats = z.inBeats; e->moves = z.moves; e->tension = z.tension;
                e->segment = seg;
                e->lastUse = ++cache->clock;
                cache->entries.push_back (std::move (e));
                if (cache->entries.size() > 24)
                {
                    auto oldest = std::min_element (cache->entries.begin(), cache->entries.end(),
                                                    [] (const auto& a, const auto& b) { return a->lastUse < b->lastUse; });
                    cache->entries.erase (oldest);
                }
            }
        }
        segs.push_back (seg);
    }

    const auto& act = *segs.front();
    res->zoneStart = act.start;
    res->zoneEnd = act.zoneEnd;
    res->postLength = act.tail;
    res->limiterReductionDb = act.limiterDb;
    juce::int64 total = clipLen;
    for (auto& s : segs) total = juce::jmax (total, s->total);
    res->length = total;
    for (size_t i = 0; i < zones.size(); ++i)
        res->zones.push_back ({ zones[i].id, zones[i].kind, segs[i]->start, segs[i]->zoneEnd, segs[i]->zoneEnd + segs[i]->inLength, zones[i].active });

    // only [regionStart, total) is stored; before that the output is the untouched clip
    juce::int64 R = act.start;
    for (auto& s : segs) if (s->valid) R = juce::jmin (R, s->start);
    res->regionStart = R;
    const int regionLen = (int) (total - R);
    res->mix.setSize (2, regionLen);
    res->fx.setSize (2, regionLen);
    res->mix.clear();
    res->fx.clear();
    for (int ch = 0; ch < 2; ++ch)
        res->mix.copyFrom (ch, 0, clip, juce::jmin (ch, clip.getNumChannels() - 1), (int) R, clipLen - (int) R);
    res->music.makeCopyOf (res->mix);

    // lay each transition over the song, earliest first; where one rings into the next, the
    // fx layers add up
    std::vector<const Segment*> order;
    for (auto& s : segs) if (s->valid) order.push_back (s.get());
    std::stable_sort (order.begin(), order.end(), [] (const Segment* a, const Segment* b) { return a->start < b->start; });
    juce::int64 prevEnd = 0;
    for (auto* s : order)
    {
        const int off = (int) (s->start - R);
        const int len = juce::jmin (s->mix.getNumSamples(), regionLen - off);
        const int overlap = (int) juce::jlimit<juce::int64> (0, len, prevEnd - s->start);
        for (int ch = 0; ch < 2; ++ch)
        {
            if (overlap > 0)
            {
                res->fx.addFrom (ch, off, s->fx, ch, 0, overlap);
                res->music.copyFrom (ch, off, s->music, ch, 0, overlap);
                for (int i = 0; i < overlap; ++i)
                    res->mix.setSample (ch, off + i, res->music.getSample (ch, off + i) + res->fx.getSample (ch, off + i));
            }
            res->mix.copyFrom (ch, off + overlap, s->mix, ch, overlap, len - overlap);
            res->music.copyFrom (ch, off + overlap, s->music, ch, overlap, len - overlap);
            res->fx.copyFrom (ch, off + overlap, s->fx, ch, overlap, len - overlap);
        }
        prevEnd = juce::jmax (prevEnd, s->start + len);
        res->addChanged (s->start, s->start + len);
    }

    // the same song without the Tension-linked moves, for the live Tension knob
    bool linked = model.anyTensionLinks();
    for (auto& t : model.others)
        for (auto& m : t.moves) linked |= m.enabled && m.tensionLink;
    if (linked && ! juce::Thread::currentThreadShouldExit())
    {
        DropModel b = model;
        auto strip = [] (std::vector<Move>& mv) { mv.erase (std::remove_if (mv.begin(), mv.end(), [] (const Move& m) { return m.tensionLink; }), mv.end()); };
        strip (b.moves);
        for (auto& t : b.others) strip (t.moves);
        res->base = renderDrop (b, analysis, version, cache);
    }
    return res;
}

//==============================================================================
RenderThread::RenderThread() : juce::Thread ("Koolaid render")
{
    startThread (juce::Thread::Priority::normal);
}

std::atomic<int> RenderThread::testStallMs { 0 };

RenderThread::~RenderThread()
{
    shutdown();
}

void RenderThread::setOnResult (std::function<void (ResultPtr)> fn)
{
    const juce::ScopedLock sl (callbackLock);
    onResult = std::move (fn);
}

void RenderThread::shutdown()
{
    signalThreadShouldExit();
    wake.signal();
    setOnResult (nullptr);   // from here on, nothing is handed back
    // renderDrop checks for this between moves, so the thread stops within a fraction of a
    // second. (Never let it be killed: on Windows that can leave the heap locked and hang the host.)
    while (isThreadRunning())
        waitForThreadToExit (100);
}

bool RenderThread::release (RenderThread* t, int waitMs)
{
    if (t == nullptr) return true;
    t->signalThreadShouldExit();
    t->wake.signal();
    t->setOnResult (nullptr);
    if (t->waitForThreadToExit (waitMs))
    {
        delete t;
        return true;
    }
    // still busy: it finishes on its own (touching nothing outside itself) and deletes itself
    t->released.store (true);
    if (! t->isThreadRunning() && t->released.exchange (false))   // (it ended just now)
    {
        delete t;
        return true;
    }
    return false;
}

void RenderThread::request (const DropModel& model, int requestId)
{
    {
        const juce::ScopedLock sl (lock);
        pending = std::make_unique<DropModel> (model);
        pendingId = requestId;
    }
    wake.signal();
}

AnalysisPtr RenderThread::getLatestAnalysis() const
{
    const juce::ScopedLock sl (lock);
    return cachedAnalysis;
}

void RenderThread::run()
{
    while (! threadShouldExit())
    {
        wake.wait (500);
        std::unique_ptr<DropModel> job;
        int jobId = 0;
        {
            const juce::ScopedLock sl (lock);
            job = std::move (pending);
            jobId = pendingId;
        }
        if (job == nullptr || threadShouldExit())
            continue;

        AnalysisPtr analysis;
        {
            AnalysisKey key;
            // (an updated copy of the same song, from FOLLOW MIX, keeps its analysis)
            key.clip = job->music != nullptr && job->music->lineage != 0 ? nullptr : job->music.get();
            key.lineage = job->music != nullptr ? job->music->lineage : 0;
            key.drums = job->drums.get();
            key.s1 = job->sensSnare; key.s2 = job->sens808; key.s3 = job->sensHats;
            key.bpm = job->bpm; key.bpb = job->beatsPerBar(); key.req = job->analysisRequest;
            key.tempoChanges = job->tempoChanges;
            key.hits = job->knownHits;

            bool needs;
            {
                const juce::ScopedLock sl (lock);
                needs = ! (key == cachedKey);
                analysis = cachedAnalysis;
            }
            if (needs)
            {
                std::shared_ptr<DrumAnalysis> a;
                const ClipPtr src = job->drums != nullptr ? job->drums : job->music;
                if (src != nullptr)
                {
                    a = std::make_shared<DrumAnalysis> (analyseDrums (src->audio, src->sampleRate, job->samplesPerBeat (src->sampleRate),
                                                                      job->beatsPerBar(), job->sensSnare, job->sens808, job->sensHats,
                                                                      &job->tempoChanges));
                    a->fromDrumStem = job->drums != nullptr;
                    if (job->knownHits != nullptr)
                        useKnownHits (*a, *job->knownHits, *job, src->sampleRate);
                    if (job->music != nullptr)
                    {
                        a->key = detectKey (job->music->audio, job->music->sampleRate);   // key always from the music
                        a->sections = detectSections (job->music->audio, job->music->sampleRate, job->samplesPerBeat (job->music->sampleRate),
                                                      job->beatsPerBar(), a.get(), &job->tempoChanges);
                    }
                }
                analysis = a;
                const juce::ScopedLock sl (lock);
                cachedKey = key;
                cachedAnalysis = analysis;
                keepClip = job->music;
                keepDrums = job->drums;
            }
        }

        // if a newer request arrived meanwhile, skip straight to it
        {
            const juce::ScopedLock sl (lock);
            if (pending != nullptr)
                continue;
        }

        if (const int stall = testStallMs.load(); stall > 0)
            juce::Thread::sleep (stall);   // (tests: a slow step that ignores the request to stop)
        auto rendered = renderDrop (*job, analysis, ++version, &zoneCache);
        std::const_pointer_cast<RenderResult> (rendered)->requestId = jobId;
        auto result = std::move (rendered);
        const juce::ScopedLock sl (callbackLock);
        if (onResult && ! threadShouldExit())
            onResult (result);
    }
    threadFinished();
}

void RenderThread::threadFinished()
{
    // a released thread frees itself (the plug-in is gone; nobody else will)
    if (released.exchange (false))
    {
        diag::write ("a render left running after the plug-in was removed has now finished");
        juce::MessageManager::callAsync ([this] { stopThread (-1); delete this; });
    }
}

} // namespace km
