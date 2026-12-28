#include "PluginProcessor.h"
#include "MixCompare.h"
#include <set>
#include "PluginEditor.h"
#include "DrumDetector.h"
#include "Mastering.h"
#include "KeyDetector.h"
#include "SectionDetector.h"
#include "DiagLog.h"

using namespace km;

namespace
{
    int nextUid = 1;
    void assignUids (std::vector<Move>& moves)
    {
        for (auto& m : moves)
            if (m.uid == 0)
                m.uid = nextUid++;
    }

    juce::MemoryBlock encodeFlac (const SourceAudio& src)
    {
        juce::MemoryBlock block;
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (block, false);
        auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (src.sampleRate)
                                                     .withNumChannels (src.audio.getNumChannels())
                                                     .withBitsPerSample (24);
        if (auto writer = flac.createWriterFor (stream, opts))
        {
            writer->writeFromAudioSampleBuffer (src.audio, 0, src.audio.getNumSamples());
            writer.reset();
        }
        return block;
    }

    std::shared_ptr<SourceAudio> decodeFlac (const juce::MemoryBlock& block, const juce::String& name)
    {
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (new juce::MemoryInputStream (block, false), true));
        if (reader == nullptr || reader->lengthInSamples <= 0)
            return nullptr;
        auto s = std::make_shared<SourceAudio>();
        s->sampleRate = reader->sampleRate;
        s->name = name;
        s->audio.setSize (2, (int) reader->lengthInSamples);
        reader->read (&s->audio, 0, (int) reader->lengthInSamples, 0, true, true);
        if (reader->numChannels == 1)
            s->audio.copyFrom (1, 0, s->audio, 0, 0, s->audio.getNumSamples());
        return s;
    }
}

//==============================================================================
namespace
{
    // "Only what you have": the other Grabber Audio apps (Song Savant) see Koolaid Man is on this computer
    void markKoolaidManInstalled (juce::AudioProcessor::WrapperType type)
    {
        if (type == juce::AudioProcessor::wrapperType_Undefined) return;   // (the tests: not an app or a plug-in)
        auto format = ga::Format::standalone;
        auto file = juce::File::getSpecialLocation (juce::File::currentApplicationFile);
        if (type != juce::AudioProcessor::wrapperType_Standalone)
        {
            format = type == juce::AudioProcessor::wrapperType_AudioUnit ? ga::Format::au
                   : type == juce::AudioProcessor::wrapperType_LV2 ? ga::Format::lv2 : ga::Format::vst3;
            // the plug-in's own file, or the bundle (Koolaid Man.vst3) it's inside
            file = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
            for (auto f = file; f.getParentDirectory() != f; f = f.getParentDirectory())
                if (f.hasFileExtension ("vst3;component;lv2")) { file = f; break; }
        }
        ga::markInstalled (ga::apps::koolaidMan, JucePlugin_VersionString, format, file);
    }
}

KoolaidProcessor::KoolaidProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      instanceId ([] { static std::atomic<int> n { 0 }; return ++n; }())
{
    km::diag::write ("#" + juce::String (instanceId) + " plug-in created (" + juce::String (getWrapperTypeDescription (wrapperType)) + ", version " JucePlugin_VersionString ")");
    addParameter (outputParam = new juce::AudioParameterFloat (juce::ParameterID { "previewLevel", 1 }, "Preview Level",
                                                               juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                                               juce::AudioParameterFloatAttributes().withLabel ("dB")));
    addParameter (syncParam = new juce::AudioParameterBool (juce::ParameterID { "syncPreview", 1 }, "Sync To Session", true));
    addParameter (buildParam = new juce::AudioParameterFloat (juce::ParameterID { "buildAmount", 1 }, "Build Amount",
                                                              juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
                                                              juce::AudioParameterFloatAttributes().withLabel ("%")));
    addParameter (tensionParam = new juce::AudioParameterFloat (juce::ParameterID { "tension", 1 }, "Tension",
                                                                juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
                                                                juce::AudioParameterFloatAttributes().withLabel ("%")));

    addParameter (launchParam = new juce::AudioParameterBool (juce::ParameterID { "launchtransition", 1 }, "Launch Transition", false));

    // LIVE PADS: one automatable switch per pad ("Live Stutter", ...), then the knobs
    // (always added at the end, so older projects' automation keeps pointing at the same ones)
    static const char* liveNames[LiveEngine::numPads] = { "Stutter", "Roll", "Filter", "Riser", "Tape Stop", "Echo Out", "Wash", "Cut",
                                                          "Reverse", "Backspin", "Bitcrush", "Pitch Down", "Gate", "Flanger", "Freeze", "Radio" };
    for (int pad = 0; pad < LiveEngine::numPads; ++pad)
    {
        const juce::String name (liveNames[pad]);
        addParameter (liveParams[(size_t) pad] = new juce::AudioParameterBool (
                          juce::ParameterID { "live" + name.removeCharacters (" ").toLowerCase(), 1 }, "Live " + name, false));
    }
    static const char* knobNames[LiveEngine::numKnobs] = { "Stutter Length", "Roll Length", "Filter Amount", "Echo Amount",
                                                           "Wash Amount", "Crush Amount", "Pitch Amount", "Gate Speed" };
    for (int k = 0; k < LiveEngine::numKnobs; ++k)
    {
        const juce::String name (knobNames[k]);
        const float def = LiveEngine::knobDefault (k);
        addParameter (liveKnobParams[(size_t) k] = new juce::AudioParameterFloat (
                          juce::ParameterID { "liveknob" + name.removeCharacters (" ").toLowerCase(), 1 }, "Live " + name,
                          juce::NormalisableRange<float> (0.0f, 1.0f), def,
                          juce::AudioParameterFloatAttributes().withStringFromValueFunction ([k] (float v, int) { return LiveEngine::knobValueText (k, v); })));
        liveKnobNow[(size_t) k].store (def);
        liveKnobParamSeen[k] = def;
        liveKnobCC[(size_t) k].store (LiveEngine::defaultController (k));
        liveKnobFromMidi[(size_t) k].store (false);
        liveKnobEcho[(size_t) k].store (-1.0f);
    }

    formatManager.registerBasicFormats();
    markKoolaidManInstalled (wrapperType);
    dropStore->refresh();   // (the cloud: only when it's turned on)

    for (int t = 0; t < numMoveTypes; ++t)
        model.templates[(size_t) t] = defaultMove ((MoveType) t);
    model.moves = factoryPresets().front().moves;
    assignUids (model.moves);
    committed = captureEdit();

    renderThread->setOnResult ([this] (ResultPtr r)
    {
        {
            const juce::ScopedLock sl (resultLock);
            latestDelivered = r;                 // for offline bounces (see processMain)
            pendingResult = std::move (r);
        }
        resultReady.signal();
        triggerAsyncUpdate();
    });

    startTimerHz (15);
}

KoolaidProcessor::~KoolaidProcessor()
{
    km::diag::write ("#" + juce::String (instanceId) + " removing the plug-in (" + audioThreadState() + ")");
    km::diag::Scope logged ("#" + juce::String (instanceId) + " removing the plug-in");
    stopTimer();
    if (dropsSaveWanted.exchange (false) && juce::MessageManager::existsAndIsCurrentThread())
        saveSongSavantDrops();
    // stop the render thread first: it may be about to hand over a result (found by
    // ThreadSanitizer: clearing the callback while the thread reads it could crash on unload).
    // It's cut off from us at once and given up to 3 s; if it's still busy it finishes on its
    // own, so removing the plug-in never holds up the host.
    {
        km::diag::Scope logRelease ("#" + juce::String (instanceId) + " stopping the render thread");
        if (! km::RenderThread::release (renderThread, 3000))
            logRelease.extra = ": still busy, left to finish on its own";
    }
    renderThread = nullptr;
    cancelPendingUpdate();
}

bool KoolaidProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
        return false;
    const auto in = layouts.getMainInputChannelSet();
    return in.isDisabled() || in == out;
}

juce::AudioProcessorEditor* KoolaidProcessor::createEditor()
{
    return new KoolaidEditor (*this);
}

//==============================================================================
juce::String KoolaidProcessor::audioThreadState() const
{
    const auto last = lastBlockMs.load();
    return juce::String ("audio ") + (inProcessBlock.load() > 0 ? "IN A BLOCK" : "idle")
         + (last == 0 ? juce::String (", never ran") : ", last block " + juce::String ((int) (juce::Time::getMillisecondCounter() - last)) + " ms ago");
}

void KoolaidProcessor::releaseResources()
{
    km::diag::write ("#" + juce::String (instanceId) + " releaseResources: " + audioThreadState());
}

void KoolaidProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    km::diag::write ("#" + juce::String (instanceId) + " prepareToPlay " + juce::String (sampleRate) + " Hz, " + juce::String (samplesPerBlock)
                     + " samples" + (isNonRealtime() ? " (offline)" : ""));
    live.prepare (sampleRate > 0 ? sampleRate : 48000.0, samplesPerBlock);
    for (auto& h : midiHeld) h = 0.0f;
    if (sampleRate > 0 && std::abs (sampleRate - engineRate) > 0.5)
    {
        engineRate = sampleRate;
        // rebuild on the message thread (prepareToPlay can be called from elsewhere)
        if (juce::MessageManager::getInstance()->isThisTheMessageThread())
        {
            rebuildClips();
            modelChanged (false);
        }
        else
        {
            needsRebuild.store (true);
        }
    }
}

void KoolaidProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    // (for the diagnostic log: only two atomics, nothing is written from here)
    struct InBlock { KoolaidProcessor& p; InBlock (KoolaidProcessor& q) : p (q) { p.inProcessBlock.fetch_add (1); }
                     ~InBlock() { p.lastBlockMs.store (juce::jmax ((juce::uint32) 1, juce::Time::getMillisecondCounter())); p.inProcessBlock.fetch_sub (1); } } inBlock (*this);
    // LAUNCH: MIDI E2 or the parameter switching on
    for (const auto meta : midi)
        if (meta.getMessage().isNoteOn() && meta.getMessage().getNoteNumber() == launchNote)
            launchRequest.store (true);
    if (const bool lp = launchParam->get(); lp != lastLaunchParam)
    {
        if (lp) launchRequest.store (true);
        lastLaunchParam = lp;
    }
    processMain (buffer);
    processLive (buffer, midi);
    midi.clear();   // the notes only drive the pads
}

void KoolaidProcessor::processLive (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const int numSamples = buffer.getNumSamples();
    const double sr = getSampleRate() > 0 ? getSampleRate() : engineRate;
    const double bpm = blockBpm > 0 ? blockBpm : model.bpm;
    // without a host playhead the grid runs free at the session tempo
    const double ppq0 = blockHasPpq ? blockPpq : freePpq;
    freePpq = ppq0 + numSamples * bpm / (60.0 * sr);
    const double ppqPerSample = bpm / (60.0 * sr);

    float held[LiveEngine::numPads];
    auto updateHeld = [&]
    {
        for (int p = 0; p < LiveEngine::numPads; ++p)
            held[p] = juce::jmax (liveParams[(size_t) p]->get() ? 1.0f : 0.0f, midiHeld[p]);
    };
    updateHeld();
    // the knobs: the parameter when it moves (screen, automation), or a MIDI controller
    float knobs[LiveEngine::numKnobs];
    for (int k = 0; k < LiveEngine::numKnobs; ++k)
    {
        const float pv = liveKnobParams[(size_t) k]->get();
        if (pv != liveKnobParamSeen[k])
        {
            liveKnobParamSeen[k] = pv;
            if (pv != liveKnobEcho[(size_t) k].load())   // (not just the MIDI knob's own value coming back, a step behind)
                liveKnobNow[(size_t) k].store (pv);
        }
        knobs[k] = liveKnobNow[(size_t) k].load();
    }
    int pos = 0;
    for (const auto meta : midi)
    {
        const auto msg = meta.getMessage();
        const int at = juce::jlimit (0, numSamples, meta.samplePosition);
        if (msg.isController() && ! msg.isAllNotesOff() && ! msg.isAllSoundOff())
        {
            const int cc = msg.getControllerNumber();
            if (const int learning = liveLearn.load(); learning >= 0 && learning < LiveEngine::numKnobs && cc != 1 && cc != 64)
            {
                // (the mod wheel and the sustain pedal are never learned by accident)
                for (int k = 0; k < LiveEngine::numKnobs; ++k)
                    if (k != learning && liveKnobCC[(size_t) k].load() == cc) liveKnobCC[(size_t) k].store (-1);   // one knob per controller
                liveKnobCC[(size_t) learning].store (cc);
                liveLearn.store (-1);
            }
            for (int k = 0; k < LiveEngine::numKnobs; ++k)
                if (liveKnobCC[(size_t) k].load() == cc)
                {
                    if (at > pos) { live.process (buffer, pos, at - pos, held, bpm, ppq0 + pos * ppqPerSample, knobs); pos = at; }
                    knobs[k] = (float) msg.getControllerValue() / 127.0f;
                    liveKnobNow[(size_t) k].store (knobs[k]);
                    liveKnobFromMidi[(size_t) k].store (true);
                }
            continue;
        }
        int pad = -1;
        float value = 0.0f;
        if (msg.isNoteOn())       { pad = msg.getNoteNumber() - LiveEngine::firstNote; value = juce::jmax (0.05f, msg.getFloatVelocity()); }
        else if (msg.isNoteOff()) { pad = msg.getNoteNumber() - LiveEngine::firstNote; value = 0.0f; }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            if (at > pos) { live.process (buffer, pos, at - pos, held, bpm, ppq0 + pos * ppqPerSample, knobs); pos = at; }
            for (auto& h : midiHeld) h = 0.0f;
            updateHeld();
            continue;
        }
        if (pad < 0 || pad >= LiveEngine::numPads) continue;
        if (at > pos)
        {
            live.process (buffer, pos, at - pos, held, bpm, ppq0 + pos * ppqPerSample, knobs);   // sample-accurate
            pos = at;
        }
        midiHeld[pad] = value;
        updateHeld();
    }
    if (pos < numSamples)
        live.process (buffer, pos, numSamples - pos, held, bpm, ppq0 + pos * ppqPerSample, knobs);
}

void KoolaidProcessor::setLiveKnob (int k, float v, bool gestureStart, bool gestureEnd)
{
    if (k < 0 || k >= LiveEngine::numKnobs) return;
    v = juce::jlimit (0.0f, 1.0f, v);
    liveKnobNow[(size_t) k].store (v);   // (shown and heard at once, also when nothing is playing)
    liveKnobEcho[(size_t) k].store (-1.0f);
    auto* prm = liveKnobParams[(size_t) k];
    if (gestureStart) prm->beginChangeGesture();
    prm->setValueNotifyingHost (v);
    if (gestureEnd) prm->endChangeGesture();
}

void KoolaidProcessor::setLiveKnobController (int k, int cc)
{
    if (k < 0 || k >= LiveEngine::numKnobs) return;
    liveKnobCC[(size_t) k].store (cc >= 0 && cc < 128 ? cc : -1);
}

void KoolaidProcessor::setLivePad (int pad, bool down)
{
    if (pad < 0 || pad >= LiveEngine::numPads) return;
    auto* prm = liveParams[(size_t) pad];
    if (down) prm->beginChangeGesture();
    prm->setValueNotifyingHost (down ? 1.0f : 0.0f);
    if (! down) prm->endChangeGesture();
}

bool KoolaidProcessor::isLivePadHeld (int pad) const
{
    return pad >= 0 && pad < LiveEngine::numPads && liveParams[(size_t) pad]->get();
}

void KoolaidProcessor::processMain (juce::AudioBuffer<float>& buffer)
{
    const int numSamples = buffer.getNumSamples();
    const int numIn = getTotalNumInputChannels(), numOut = getTotalNumOutputChannels();
    for (int ch = numIn; ch < numOut; ++ch)
        buffer.clear (ch, 0, numSamples);

    const double sr = getSampleRate() > 0 ? getSampleRate() : engineRate;

    // ---- host transport
    bool hostIsPlaying = false, hasPpq = false, hasBpm = false, hasSamples = false, recordingNow = false;
    double ppq = 0.0, bpm = hostBpm.load(), lastBarPpq = -1.0;
    juce::int64 hostSample = 0;
    int num = hostNum.load(), den = hostDen.load();
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) { bpm = *b; hasBpm = bpm > 0.0; hostBpm.store (bpm); hostHasTempo.store (true); }
            if (auto ts = pos->getTimeSignature()) { num = ts->numerator; den = ts->denominator; hostNum.store (num); hostDen.store (den); }
            hostIsPlaying = pos->getIsPlaying();
            if (auto p = pos->getPpqPosition()) { ppq = *p; hasPpq = true; }
            if (auto lb = pos->getPpqPositionOfLastBarStart()) lastBarPpq = *lb;
            if (auto ts = pos->getTimeInSamples()) { hostSample = *ts; hasSamples = true; }
            recordingNow = pos->getIsRecording();
        }
    }
    hostPlaying.store (hostIsPlaying);
    hostRecording.store (hostIsPlaying && recordingNow);
    blockBpm = bpm;
    blockPpq = ppq;
    blockHasPpq = hasPpq && hostIsPlaying;
    blockPlaying = hostIsPlaying;
    if (hasPpq && hasBpm)
        hearTempo (hostIsPlaying, ppq, bpm, numSamples, sr, hasSamples ? hostSample : -1);
    else if (tlPlaying)
        hearTempo (false, tlPpq, tlBpm, 0, sr);   // lost the transport: end what we were hearing

    // ---- capture (records the incoming audio, starting on the next bar line)
    if (captureArmed.load() && ! captureDone.load())
    {
        const juce::SpinLock::ScopedTryLockType tl (captureLock);
        if (tl.isLocked() && captureBuffer.getNumSamples() > 0)
        {
            if (hostIsPlaying && hasPpq && bpm > 0)
            {
                int writeFrom = 0;
                if (! capturing.load())
                {
                    const double bpb = num * 4.0 / juce::jmax (1, den);
                    double nextBar;
                    if (lastBarPpq >= 0.0)
                        nextBar = (ppq - lastBarPpq) < 1.0e-6 ? lastBarPpq : lastBarPpq + bpb;
                    else
                        nextBar = std::ceil (ppq / bpb - 1.0e-9) * bpb;
                    const double samplesToBar = (nextBar - ppq) * 60.0 / bpm * sr;
                    if (samplesToBar < numSamples)
                    {
                        writeFrom = juce::jmax (0, (int) std::floor (samplesToBar));
                        capturing.store (true);
                        captureWritten.store (0);
                        captureStartBar.store ((int) std::round (nextBar / bpb) + firstBarNumber.load());
                        captureBpm.store (bpm);
                    }
                    else
                    {
                        writeFrom = numSamples;
                    }
                }
                // the transport jumped (cycle loop, locate): end the capture at the jump
                const double beatsPerBlock = numSamples * bpm / (60.0 * sr);
                if (capturing.load() && writeFrom == 0 && std::abs (ppq - captureNextPpq) > 0.05 + 0.02 * beatsPerBlock)
                {
                    capturing.store (false);
                    captureDone.store (true);
                }
                captureNextPpq = ppq + beatsPerBlock;
                if (capturing.load())
                {
                    int written = captureWritten.load();
                    const int toWrite = juce::jmin (numSamples - writeFrom, captureBuffer.getNumSamples() - written);
                    if (toWrite > 0 && numIn > 0)
                        for (int ch = 0; ch < 2; ++ch)
                            captureBuffer.copyFrom (ch, written, buffer, juce::jmin (ch, numIn - 1), writeFrom, toWrite);
                    written += juce::jmax (0, toWrite);
                    captureWritten.store (written);
                    if (written >= captureBuffer.getNumSamples())
                    {
                        capturing.store (false);
                        captureDone.store (true);
                    }
                }
            }
            else if (capturing.load())
            {
                capturing.store (false);
                captureDone.store (true);
            }
        }
    }
    else if (capturing.load())
    {
        capturing.store (false);
        captureDone.store (true);
    }

    // ---- preview
    // Hazard pointer: publish which render we're reading, then re-check it's still current.
    // The message thread never frees a render while it's marked as in use.
    const RenderResult* r = audioResult.load();
    for (;;)
    {
        audioInUse.store (r);
        const auto* again = audioResult.load();
        if (again == r) break;
        r = again;
    }
    struct ReleaseOnExit { std::atomic<const RenderResult*>& p; ~ReleaseOnExit() { p.store (nullptr); } } release { audioInUse };

    // Offline bounce: there's no deadline, so never print a build older than your last edit.
    // Wait for the render of the latest request (handed over by the render thread itself).
    // Only while the transport runs: a host may also process offline while loading or closing.
    std::optional<juce::SpinLock::ScopedLockType> offlineScope;
    if (isNonRealtime())
    {
        offlineScope.emplace (offlineLock);
        const int want = requestedId.load();
        auto newest = [this] { const juce::ScopedLock sl (resultLock); return latestDelivered; };
        auto got = newest();
        if (want > 0 && hostIsPlaying && (got == nullptr || got->requestId < want) && offlineGaveUpOn != want)   // (nothing requested yet: nothing to wait for)
        {
            const auto t0 = juce::Time::getMillisecondCounter();
            while ((got == nullptr || got->requestId < want) && juce::Time::getMillisecondCounter() - t0 < 20000)
            {
                resultReady.wait (20);
                got = newest();
            }
            if (got == nullptr || got->requestId < want)
                offlineGaveUpOn = want;   // something's wrong: carry on with what we have, and don't stall again
        }
        if (got != nullptr && (r == nullptr || got->requestId >= r->requestId))
            offlineHold = got;
        if (offlineHold != nullptr && (r == nullptr || offlineHold->requestId >= r->requestId))
            r = offlineHold.get();   // owned by offlineHold for the whole block
    }

    // ---- where the song is: locked to the DAW's position in samples (see lockAnchor)
    const double lockStartPpq = (clipStartBar.load() - firstBarNumber.load()) * beatsPerBarAtomic.load();
    if (hasSamples && hasPpq && hasBpm && bpm > 0.0 && sr > 0.0)
    {
        // where the song starts, in the DAW's samples, from the DAW itself: the project's start is
        // its sample 0; a tempo that's been the same from there on is that many beats at it; and
        // where its position passes the start bar, that's where it is
        juce::int64 m = 0;
        bool heard = false;
        if (lockStartPpq <= 1.0e-9)
            heard = true;
        else if (ppq >= lockStartPpq - 1.0e-9 && ppq > 0.25 && std::abs ((double) hostSample - ppq * 60.0 / bpm * sr) <= 0.0005 * sr)
        {
            m = (juce::int64) std::llround (lockStartPpq * 60.0 / bpm * sr);
            heard = true;
        }
        else if (hostIsPlaying && ppq <= lockStartPpq && lockStartPpq < ppq + numSamples * bpm / (60.0 * sr))
        {
            m = hostSample + (juce::int64) std::llround ((lockStartPpq - ppq) * 60.0 / bpm * sr);
            heard = true;
        }
        if (heard && (! dawAnchorOn || dawAnchorFor != lockStartPpq || std::abs (dawAnchorRate - sr) > 0.5 || std::abs (m - dawAnchor) > 2))
        {
            dawAnchor = m;
            dawAnchorFor = lockStartPpq;
            dawAnchorRate = sr;
            dawAnchorOn = true;
            if (lockStartPpq > 1.0e-9)
            {
                dawAnchorHeard.store (m);
                dawAnchorHeardFor.store (lockStartPpq);
                dawAnchorHeardSerial.fetch_add (1);   // (to be saved with the project)
            }
        }
    }
    bool exactKnown = false;
    juce::int64 exactAt = 0;
    if (dawAnchorOn && dawAnchorFor == lockStartPpq && std::abs (dawAnchorRate - sr) <= 0.5)
    {
        exactKnown = true;
        exactAt = dawAnchor;
    }
    else if (anchorStoredValid.load() && anchorStoredFor.load() == lockStartPpq)
    {
        exactKnown = true;   // (heard in an earlier session, saved with the project)
        exactAt = anchorStored.load();
    }
    bool locked = false;
    juce::int64 lockedFirst = 0, lockedFrom = -1;   // (lockedFrom: where the last block would have gone on, after a move)
    lockJumped = false;
    if (hostIsPlaying && hasSamples && hasPpq && r != nullptr && r->source != nullptr && r->length > 0 && std::abs (r->sampleRate - sr) < 0.5)
    {
        // (a sample or two either way is rounding in the host, not a jump)
        const bool continuous = lockOn && std::abs (hostSample - lockNextHost) <= 2;
        if (! continuous || (exactKnown && (! lockExact || exactAt != lockAnchor)))
        {
            const juce::int64 before = lockAnchor;
            lockAnchor = exactKnown ? exactAt
                                    : hostSample - (juce::int64) std::llround (r->sampleOf (ppq - lockStartPpq));
            lockExact = exactKnown;
            if (continuous && lockAnchor != before)
            {
                lockJumped = true;   // (put right while playing: crossfaded from where it was going)
                lockedFrom = hostSample - before;
            }
        }
        lockOn = true;
        lockNextHost = hostSample + numSamples;
        locked = true;
        lockedFirst = hostSample - lockAnchor;
    }
    else if (! hostIsPlaying || ! hasSamples)
        lockOn = false;
    // While the DAW records, the transitions step aside (you hear yourself, and your take, all
    // through), and nothing is taken in: what comes in is the live input, not the take as it plays back.
    const bool stepAside = hostIsPlaying && recordingNow && ! playWhileRecording.load();

    // FOLLOW MIX: note what's coming in (before anything below changes the buffer)
    // (with the DAW's samples but not yet where the song starts in them, nothing: a bar put in the
    // wrong place would be taken for a change and copied in there)
    const bool followNow = followMixOn.load (std::memory_order_acquire) && hostIsPlaying && hasPpq && r != nullptr
                           && r->source != nullptr && numIn > 0 && ! (hostIsPlaying && recordingNow);
    followWaiting.store (followNow && locked && ! lockExact);
    if (followNow && (! locked || lockExact))
        recordTape (buffer, *r, ppq, locked, lockedFirst);

    // Preview Level: ramped across the block so automation doesn't zipper
    const float gainTarget = juce::Decibels::decibelsToGain (outputParam->get());
    const float gain0 = lastGain;
    lastGain = gainTarget;
    auto gainAt = [&] (int i) { return gain0 + (gainTarget - gain0) * (float) i / (float) juce::jmax (1, numSamples); };
    const bool haveAudio = r != nullptr && r->source != nullptr && r->length > 0;
    const bool syncNow = haveAudio && syncParam->get() && hostIsPlaying && hasPpq;
    syncActive.store (syncNow);
    if (! syncNow) { syncEnd = -1; syncSlipping = false; syncLevel = 1.0f; }

    if (! haveAudio)
    {
        launchRequest.store (false);   // nothing to launch
        launchState = 0;
        launchShown.store (0);
        return;
    }

    const bool original = playOriginal.load();
    const auto& orig = r->untouched();   // (with song B spliced in, if it's switched to)
    const juce::int64 len = r->length, origLen = orig.getNumSamples();
    // Build Amount: blend from the untouched audio (0) to the full drop (1), smoothed per block
    const float amountTarget = original ? 0.0f : buildParam->get() / 100.0f;
    const float amount0 = lastBuild;
    lastBuild = amountTarget;
    // Tension: blend between the render without the linked moves (0) and the full render (1)
    const float tensionTarget = tensionParam->get() / 100.0f;
    const float tension0 = lastTension;
    lastTension = tensionTarget;
    auto sampleAt = [&] (int ch, juce::int64 p, int i) -> float
    {
        const float f = (float) i / (float) juce::jmax (1, numSamples);
        const float a = amount0 + (amountTarget - amount0) * f;
        const float tn = tension0 + (tensionTarget - tension0) * f;
        const float o = p < origLen ? orig.getSample (juce::jmin (ch, orig.getNumChannels() - 1), (int) p) : 0.0f;
        return o + (r->tensionAt (km::RenderResult::Layer::mix, ch, p, tn) - o) * a;
    };

    // ---- LAUNCH: the edited transition, from the next bar line (live), instead of the previews
    if (launchRequest.exchange (false) && launchState == 0)
    {
        for (auto& z : r->zones)
            if (z.active)
            {
                launchPos = z.start;
                launchEnd = juce::jmin (len, juce::jmax (z.inEnd, z.seam + (juce::int64) r->postLength));
            }
        if (launchEnd > launchPos + 64) launchState = 1;
    }
    if (launchState != 0)
    {
        int startAt = 0;
        if (launchState == 1)
        {
            startAt = numSamples;
            if (hostIsPlaying && hasPpq && bpm > 0)
            {
                const double bpbL = num * 4.0 / juce::jmax (1, den);
                const double nextBar = std::ceil (ppq / bpbL - 1.0e-9) * bpbL;
                const double toBar = (nextBar - ppq) * 60.0 / bpm * sr;
                if (toBar < numSamples) startAt = juce::jmax (0, (int) std::floor (toBar));
            }
            else
                startAt = 0;   // the DAW is stopped: right away
            if (startAt < numSamples) { launchState = 2; launchStartPos = launchPos; }
        }
        if (launchState == 2)
        {
            const double xf = juce::jmax (16.0, 0.005 * sr);   // 5 ms in and out
            for (int i = startAt; i < numSamples; ++i)
            {
                const juce::int64 p = launchPos++;
                const float w = (float) juce::jlimit (0.0, 1.0, juce::jmin ((double) (p - launchStartPos + 1), (double) (launchEnd - p)) / xf);
                for (int ch = 0; ch < numOut; ++ch)
                {
                    float* out = buffer.getWritePointer (ch);
                    out[i] = out[i] * (1.0f - w) + sampleAt (ch, p, i) * gainAt (i) * w;
                }
                if (launchPos >= launchEnd) { launchState = 0; break; }
            }
            launchShown.store (launchState == 0 ? 0 : 2);
            return;
        }
        launchShown.store (launchState);
    }

    if (syncNow)
    {
        const bool replace = replaceInput.load();
        const float level0 = syncEnd < 0 && stepAside ? 0.0f : syncLevel;   // (recording from the first block: none of it)
        juce::int64 first = 0, from = -1;   // (from: where the last block was going on, crossfaded out of)
        if (locked)
        {
            first = lockedFirst;
            from = lockedFrom;
            syncSlipping = false;
        }
        else
        {
            // (a DAW that doesn't say where it is in samples: from its position in beats)
            const double bpb = beatsPerBarAtomic.load();
            const double clipStartPpq = (clipStartBar.load() - firstBarNumber.load()) * bpb;   // the host's position 0 is the project's first bar
            const double startPos = r->sampleOf (ppq - clipStartPpq);   // follows the song's tempo changes
            const auto hostFirst = (juce::int64) std::floor (startPos);
            first = hostFirst;
            // Played on from where the last block ended, not from where the DAW says it is, as long
            // as the two stay close: a DAW that tells a tempo change late runs its position on at the
            // old tempo for a moment and then puts it right, and jumping with it every block would
            // crackle. Slipping further and further (Koolaid Man's tempo isn't the DAW's there), the
            // transitions fade out and the DAW's own audio plays until the two agree again.
            const juce::int64 maxSlip = (juce::int64) (0.05 * sr);
            if (syncEnd >= 0 && syncRequest == r->requestId)
            {
                const juce::int64 slip = hostFirst - syncEnd;
                // (one block that jumps further than a slip ever adds up to in one go: a loop or a locate)
                if (std::abs (slip - syncSlip) > maxSlip || std::abs (slip) >= (juce::int64) (0.5 * sr))
                    syncSlipping = false;   // play on from there
                else if (syncSlipping)
                {
                    // (left out, the DAW's position is followed as it comes: is it moving the way
                    // the tempo map says again, block after block?)
                    syncCalmBlocks = std::abs (slip) <= 2 ? syncCalmBlocks + 1 : 0;
                    if ((double) syncCalmBlocks * numSamples >= 0.5 * sr) syncSlipping = false;
                }
                else if (std::abs (slip) > maxSlip)
                {
                    // (slipped further, block by block, than any DAW putting its position right does)
                    syncSlipping = true;
                    syncCalmBlocks = 0;
                    first = syncEnd;   // (fading out from where it was)
                    slipDawBpm.store (bpm);
                    slipAtPpq.store (ppq - clipStartPpq);
                    slipCount.fetch_add (1);
                }
                else if (std::abs (slip) > 2)
                    first = syncEnd;
            }
            else
                syncSlipping = false;   // (starting, or a new render: from where the DAW is)
            syncSlip = hostFirst - first;   // (how far the DAW is from where this block plays)
        }
        const float level1 = (syncSlipping || stepAside) ? 0.0f : 1.0f;
        syncLevel = level1;
        syncEnd = first + numSamples;
        syncRequest = r->requestId;
        // Only the transitions (and song B) are played: everywhere else the DAW's own audio goes
        // through untouched, so its mutes, solos and mix changes are heard. 10 ms crossfades
        // just outside each one (where the render is still the untouched song) and where the clip
        // starts and ends, so switching between the track and the drop never clicks.
        const double xfade = juce::jmax (16.0, 0.005 * sr), rfade = juce::jmax (32.0, 0.010 * sr);
        auto near = [&] (juce::int64 at)
        {
            for (const auto& [a, b] : r->changed)
                if ((double) a - rfade < (double) (at + numSamples) && (double) b + rfade > (double) at) return true;
            return false;
        };
        const bool any = (level0 > 0.0f || level1 > 0.0f) && (near (first) || (from >= 0 && near (from)));
        auto weightAt = [&] (juce::int64 p) -> float
        {
            if (p < 0 || p >= len) return 0.0f;
            return juce::jmin (r->renderWeight (p, rfade), (float) juce::jmin (1.0, (double) juce::jmin (p + 1, len - p) / xfade));
        };
        if (any)
            for (int ch = 0; ch < numOut; ++ch)
            {
                auto* out = buffer.getWritePointer (ch);
                for (int i = 0; i < numSamples; ++i)
                {
                    const float f = (float) i / (float) numSamples;
                    const float lv = level0 + (level1 - level0) * f;
                    const float into = from >= 0 ? f : 1.0f;   // (moved: from the old place into the new one)
                    const juce::int64 p = first + i;
                    const float w = weightAt (p) * lv * into;
                    const float wq = from >= 0 ? weightAt (from + i) * lv * (1.0f - into) : 0.0f;
                    if (w > 0.0f || wq > 0.0f)
                    {
                        float add = 0.0f;
                        if (w > 0.0f)  add += sampleAt (ch, p, i) * w;
                        if (wq > 0.0f) add += sampleAt (ch, from + i, i) * wq;
                        out[i] = out[i] * (replace ? 1.0f - (w + wq) : 1.0f) + add * gainAt (i);
                    }
                }
            }
        playhead.store (first + numSamples);
        return;
    }

    if (playing.load())
    {
        juce::int64 pos = playhead.load();
        const juce::int64 a = rangeStart.load(), b = juce::jmin (rangeEnd.load(), len);
        const bool loop = loopRange.load();
        bool stillPlaying = true;
        for (int i = 0; i < numSamples; ++i)
        {
            if (pos >= b || pos < a)
            {
                if (loop && b > a) pos = a;
                else { stillPlaying = false; break; }
            }
            for (int ch = 0; ch < numOut; ++ch)
                buffer.getWritePointer (ch)[i] += sampleAt (ch, pos, i) * gainAt (i);
            ++pos;
        }
        playhead.store (pos);
        if (! stillPlaying)
            playing.store (false);
    }
}

//==============================================================================
void KoolaidProcessor::handleAsyncUpdate()
{
    ResultPtr r;
    {
        const juce::ScopedLock sl (resultLock);
        r = std::move (pendingResult);
    }
    if (r == nullptr)
        return;
    if (currentResult != nullptr)
        retired.push_back ({ currentResult, juce::Time::getMillisecondCounter() });
    currentResult = r;
    audioResult.store (currentResult.get());
    renderPending.store (currentResult->requestId != lastRequestId);   // an older render may land first
    updatePlayRange();
}

void KoolaidProcessor::timerCallback()
{
    if (! isNonRealtime())
    {
        // back in real time: let go of the render an offline bounce was holding
        const juce::SpinLock::ScopedTryLockType tl (offlineLock);
        if (tl.isLocked() && offlineHold != nullptr)
            offlineHold.reset();
    }

    if (dropsSaveWanted.exchange (false))
        saveSongSavantDrops();   // (the project was saved: its Song Savant plan is kept too)

    // a knob turned on the MIDI keyboard: its parameter follows (so the project keeps it)
    for (int k = 0; k < LiveEngine::numKnobs; ++k)
        if (liveKnobFromMidi[(size_t) k].exchange (false))
        {
            const float v = liveKnobNow[(size_t) k].load();
            liveKnobEcho[(size_t) k].store (v);
            liveKnobParams[(size_t) k]->setValueNotifyingHost (v);
        }

    const auto now = juce::Time::getMillisecondCounter();
    const auto* inUse = audioInUse.load();
    retired.erase (std::remove_if (retired.begin(), retired.end(),
                                   [now, inUse] (const auto& p) { return now - p.second > 500 && p.first.get() != inUse; }),
                   retired.end());

    if (needsRebuild.exchange (false))
    {
        rebuildClips();
        modelChanged (false);
    }

    // the preview found Koolaid Man's tempo isn't the DAW's (maybe just before it stopped)
    if (const int sc = slipCount.load(); sc != slipCountSeen)
    {
        slipCountSeen = sc;
        noteTempoSlip (slipDawBpm.load(), slipAtPpq.load());
    }
    // (each play starts with Koolaid Man's tempo trusted again)
    const bool hp = hostPlaying.load();
    if (hp && ! slipPlaying)
    {
        tempoSlipThisPlay = false;
        slipLast = -1;
        slipSum = 0;
    }
    slipPlaying = hp;
    learnTempo();
    hearDawAnchor();
    takeInMix();

    if (captureDone.load())
        finishCapture();
}

//==============================================================================
// The DAW's tempo track. Plug-ins only get told the tempo at the start of each audio block, so
// Koolaid Man listens: where playing runs on without a jump and the tempo differs from one block
// to the next, the change lies between them, and how far the transport moved says exactly where.
void KoolaidProcessor::pushTempo (int type, double ppq, double bpm, bool sameFromStart) noexcept
{
    const auto scope = tempoFifo.write (1);
    if (scope.blockSize1 + scope.blockSize2 < 1) { tempoLost.store (true); return; }
    tempoEvents[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)]
        = { type, ppq, bpm, sameFromStart, tlClockPpq, tlClockBpm, tlClockSample };
}

void KoolaidProcessor::hearTempo (bool isPlaying, double ppq, double bpm, int numSamples, double sr, juce::int64 hostSample) noexcept
{
    // Where the DAW is in samples is where it would be at this tempo from its very start: its tempo
    // has been this one all the way (no change before here). Half a millisecond either way is rounding.
    const bool sameFromStart = hostSample >= 0 && sr > 0.0 && bpm > 0.0 && ppq > 0.25
                               && std::abs ((double) hostSample - ppq * 60.0 / bpm * sr) <= 0.0005 * sr;
    tlClockPpq = ppq;
    tlClockBpm = bpm;
    tlClockSample = hostSample;
    if (isPlaying)
    {
        if (! tlPlaying)
        {
            pushTempo (tempoStart, ppq, bpm, sameFromStart);
            tlRefiner.start (ppq, bpm);
            tlPlaying = true;
            tlSinceReport = 0.0;
        }
        else
        {
            // where the transport should be now, at the old tempo / at the new one
            const double t = tlSeconds;
            const double atOld = tlPpq + t * tlBpm / 60.0, atNew = tlPpq + t * bpm / 60.0;
            const double lo = juce::jmin (atOld, atNew), hi = juce::jmax (atOld, atNew);
            const double tol = 0.02 + 0.05 * (hi - tlPpq);
            if (ppq < lo - tol || ppq > hi + tol)
            {
                if (const auto c = tlRefiner.flush(); c.valid()) pushTempo (tempoChange, c.beat, c.bpm);
                pushTempo (tempoEnd, atOld, tlBpm);   // a jump (loop, locate): a new stretch
                pushTempo (tempoStart, ppq, bpm, sameFromStart);
                tlRefiner.start (ppq, bpm);
                tlSinceReport = 0.0;
            }
            else
            {
                // a change is told once it's clear where it lies (see TempoChangeRefiner); until
                // then no progress either (it would say the new tempo without the change)
                const double found = bpm != tlBpm ? km::tempoChangePoint (tlPpq, ppq, tlBpm, bpm, t) : -1.0;
                if (const auto c = tlRefiner.next (ppq, bpm, t, found); c.valid())
                {
                    pushTempo (tempoChange, c.beat, c.bpm);
                    tlSinceReport = 0.0;
                }
                else if (! tlRefiner.holding() && (tlSinceReport += t) > 0.1)
                {
                    pushTempo (tempoProgress, ppq, bpm);
                    tlSinceReport = 0.0;
                }
            }
        }
        tlPpq = ppq;
        tlBpm = bpm;
        tlSeconds = sr > 0.0 ? numSamples / sr : 0.0;
        return;
    }
    if (tlPlaying)
    {
        if (const auto c = tlRefiner.flush(); c.valid()) pushTempo (tempoChange, c.beat, c.bpm);
        pushTempo (tempoEnd, tlPpq + tlSeconds * tlBpm / 60.0, tlBpm);
        tlPlaying = false;
    }
    if (ppq != tlStopPpq || bpm != tlStopBpm)
    {
        pushTempo (tempoStopped, ppq, bpm, sameFromStart);
        tlStopPpq = ppq;
        tlStopBpm = bpm;
    }
}

bool KoolaidProcessor::applyHeardTempo (const km::TempoPass& hostPass)
{
    // the host counts from the project's first bar; the clip starts at clipStartBar
    km::TempoPass p = hostPass;
    const double startPpq = (model.clipStartBar - model.firstBar) * model.beatsPerBar();
    p.from -= startPpq;
    p.to -= startPpq;
    for (auto& c : p.changes) c.beat -= startPpq;
    // a change the DAW reports somewhere the song's audio says it isn't goes where it is (see
    // healTempoChange). Heard from before where it really is, the stretch is the old tempo up to it.
    for (auto& c : p.changes)
        for (const auto& f : tempoFixes)
            if (std::abs (c.beat - f.reported) <= (f.exact ? 1.0 : 0.05) && std::abs (c.bpm - f.bpm) < 1.0e-6)   // (moved in the DAW: that's new)
            {
                c.beat = f.fixed;
                if (p.from > f.fixed - 1.0e-3) p.from = f.fixed - 1.0e-3;
                break;
            }
    std::stable_sort (p.changes.begin(), p.changes.end(), [] (const km::TempoChange& a, const km::TempoChange& b) { return a.beat < b.beat; });
    return km::mergeTempoPass (model.bpm, model.tempoChanges, p, model.clipLengthBeats());
}

void KoolaidProcessor::learnTempo()
{
    // read everything the audio thread heard (even with SYNC off, so the queue never fills)
    bool changed = false;
    std::optional<std::pair<double, double>> stoppedAt;
    bool stoppedSameFromStart = false;
    struct Clock { double ppq, bpm; juce::int64 sample; };
    std::vector<Clock> clocks;   // (where the DAW was, in beats and in samples, block by block)
    if (tempoLost.exchange (false))
        tempoLearner.reset();
    const auto scope = tempoFifo.read (tempoFifo.getNumReady());
    auto handle = [&] (int start, int size)
    {
        for (int i = start; i < start + size; ++i)
        {
            const auto& e = tempoEvents[(size_t) i];
            if (e.clockSample >= 0 && (e.type == tempoStart || e.type == tempoProgress || e.type == tempoChange) && clocks.size() < 64)
                clocks.push_back ({ e.clockPpq, e.clockBpm, e.clockSample });
            switch (e.type)
            {
                case tempoStart:    tempoLearner.start (e.ppq, e.bpm, e.sameFromStart); stoppedAt.reset(); break;
                case tempoProgress: tempoLearner.progress (e.ppq, e.bpm); break;
                case tempoChange:   tempoLearner.change (e.ppq, e.bpm); break;
                case tempoEnd:      tempoLearner.end (e.ppq); break;
                case tempoStopped:  stoppedAt = std::make_pair (e.ppq, e.bpm); stoppedSameFromStart = e.sameFromStart; break;
                default: break;
            }
        }
    };
    handle (scope.startIndex1, scope.blockSize1);
    handle (scope.startIndex2, scope.blockSize2);

    if (! model.tempoSync || ! hostHasTempo.load())
    {
        tempoLearner.takeChanged();
        return;
    }
    const double bpmBefore = model.bpm;
    const auto mapBefore = model.tempoChanges;
    bool tsChanged = false;
    const int hn = hostNum.load(), hd = hostDen.load();
    if (hn > 0 && hd > 0 && (hn != model.tsNum || hd != model.tsDen))
    {
        model.tsNum = hn;
        model.tsDen = hd;
        changed = tsChanged = true;
    }
    juce::String how;
    if (tempoLearner.takeChanged() && tempoLearner.hasPass() && applyHeardTempo (tempoLearner.current()))
    {
        changed = true;
        const double startPpq = (model.clipStartBar - model.firstBar) * model.beatsPerBar();
        const auto& p = tempoLearner.current();
        how = "heard playing from " + km::formatBarPosition (juce::jmax (0.0, p.from - startPpq), model, false)
            + " to " + km::formatBarPosition (juce::jmax (0.0, p.to - startPpq), model, false);
    }
    if (stoppedAt.has_value() && ! hostPlaying.load())
    {
        const double startPpq = (model.clipStartBar - model.firstBar) * model.beatsPerBar();
        const double at = stoppedAt->first - startPpq;
        if (! nearTempoFix (at, 0.1)   // (between where the DAW says a change is and where it is)
            && km::mergeTempoPoint (model.bpm, model.tempoChanges, at, stoppedAt->second, stoppedSameFromStart))
        {
            changed = true;
            how = "the DAW stopped at " + km::formatBarPosition (juce::jmax (0.0, at), model, false) + " says "
                + juce::String (stoppedAt->second, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " BPM";
        }
    }
    for (const auto& c : clocks)
    {
        juce::String why;
        if (checkTempoBySamples (c.ppq, c.bpm, c.sample, why))
        {
            changed = true;
            how = why;
        }
    }
    // (a change heard where the DAW reports it and put right by its samples at once: as it was)
    if (changed && ! tsChanged && model.bpm == bpmBefore && model.tempoChanges == mapBefore)
        changed = false;
    if (changed)
    {
        km::diag::write ("#" + juce::String (instanceId) + " tempo map from the DAW: " + tempoMapText()
                         + " (" + juce::String ((int) model.tempoChanges.size()) + " change(s)"
                         + (how.isNotEmpty() ? "; " + how : juce::String()) + ")");
        modelChanged (false);
    }
}

//==============================================================================
// FOLLOW MIX
void KoolaidProcessor::setFollowMix (bool on)
{
    settings.followMix = on;
    if (on && tapeAudio.getNumSamples() < tapeFrames)
    {
        tapeAudio.setSize (2, tapeFrames);   // (the audio thread only writes once followMixOn is set)
        tapeAudio.clear();
    }
    if (! on)
    {
        takes.clear();
        readyPatches.clear();
        unconfirmed.clear();
        followStatus.replay.clear();
        cleanHeard.clear();
        replayVersion.clear();
    }
    followMixOn.store (on, std::memory_order_release);
}

void KoolaidProcessor::markFollowUpToDate()
{
    followStatus.replay.clear();
    followStatus.missed = false;
    cleanHeard.clear();
    replayVersion.clear();
    km::diag::write ("#" + juce::String (instanceId) + " FOLLOW MIX: marked up to date by hand");
}

void KoolaidProcessor::recordTape (const juce::AudioBuffer<float>& buffer, const RenderResult& r, double ppq,
                                   bool locked, juce::int64 lockedFirst) noexcept
{
    const int n = buffer.getNumSamples();
    const double sr = getSampleRate() > 0 ? getSampleRate() : engineRate;
    if (n <= 0 || std::abs (r.sampleRate - sr) > 0.5) return;
    const double clipStartPpq = (clipStartBar.load() - firstBarNumber.load()) * beatsPerBarAtomic.load();
    const auto first = locked ? lockedFirst
                              : (juce::int64) std::llround (r.sampleOf (ppq - clipStartPpq));   // (the nearest sample, so passes line up exactly)
    if (first + n <= 0 || first >= (juce::int64) r.source->audio.getNumSamples()) return;
    // offline (an export) there's no deadline: wait for the timer to make room rather than lose audio
    if (tapeAudioFifo.getFreeSpace() < n || tapeHeadFifo.getFreeSpace() < 1)
    {
        if (isNonRealtime())
            for (int i = 0; i < 5000 && (tapeAudioFifo.getFreeSpace() < n || tapeHeadFifo.getFreeSpace() < 1); ++i)
                juce::Thread::sleep (1);
        if (tapeAudioFifo.getFreeSpace() < n || tapeHeadFifo.getFreeSpace() < 1)
        {
            tapeLost.store (true);
            return;
        }
    }
    const int numIn = juce::jmin (getTotalNumInputChannels(), buffer.getNumChannels());
    {
        const auto w = tapeAudioFifo.write (n);
        for (int ch = 0; ch < 2; ++ch)
        {
            const int src = juce::jmin (ch, numIn - 1);
            if (w.blockSize1 > 0) tapeAudio.copyFrom (ch, w.startIndex1, buffer, src, 0, w.blockSize1);
            if (w.blockSize2 > 0) tapeAudio.copyFrom (ch, w.startIndex2, buffer, src, w.blockSize1, w.blockSize2);
        }
    }
    const auto h = tapeHeadFifo.write (1);
    tapeHeads[(size_t) (h.blockSize1 > 0 ? h.startIndex1 : h.startIndex2)] = { first, n, r.requestId, lockAnchor, locked, locked && lockExact };
}

void KoolaidProcessor::takeInMix()
{
    // a transition that was deleted (or undone away) can't be played again: forget it
    if (! followStatus.replay.empty())
    {
        const auto all = getTransitions();
        auto& list = followStatus.replay;
        for (auto it = list.begin(); it != list.end();)
        {
            const int id = *it;
            if (std::none_of (all.begin(), all.end(), [id] (const Transition& t) { return t.id == id; }))
            {
                cleanHeard.erase (id);
                replayVersion.erase (id);
                it = list.erase (it);
            }
            else
                ++it;
        }
    }

    // read everything queued (also when FOLLOW MIX is off or there's no song, so the queue empties)
    const auto music = model.music;
    // the song moved (its start bar or the bar numbering changed) or is another song: whether it's
    // in line has to be found again
    if (const int offset = model.clipStartBar - model.firstBar;
        offset != alignOffsetSeen || (music != nullptr && music->lineage != alignLineageSeen))
    {
        // A new copy of the song (loaded again, or LINE IT UP moved its audio): its versions count
        // from 0 again, and what was measured against the old copy is in the wrong place. The
        // transitions waiting to be played again still are, against this copy as it is now.
        // (A first update of a copy gives it a lineage too, but carries on from its version.)
        if (music != nullptr && music->lineage != alignLineageSeen && music->version == 0)
        {
            for (auto& [id, v] : replayVersion) v = music->version;
            cleanHeard.clear();
            readyPatches.clear();
            takes.clear();
        }
        alignOffsetSeen = offset;
        alignLineageSeen = music != nullptr ? music->lineage : 0;
        heldTakes.clear();
        unconfirmed.clear();
        runCurve.clear();
        runHere = 0.0;
        followStatus.outOfLineBars = 0;
        followStatus.outOfLineSamples = 0;
        followStatus.outOfLineSeconds = followStatus.outOfLineBeats = 0.0;
    }
    const bool use = settings.followMix && music != nullptr && music->audio.getNumSamples() > 0;
    if (tapeLost.exchange (false))
    {
        if (use) followStatus.missed = true;
        for (auto& [b, t] : takes) evaluateTake (t);
        takes.clear();
        tapeNext = -1;
    }
    const double sr = music != nullptr ? music->sampleRate : engineRate;
    const double bpb = model.beatsPerBar();
    const juce::int64 clipLen = music != nullptr ? music->audio.getNumSamples() : 0;
    while (tapeHeadFifo.getNumReady() > 0)
    {
        TapeHead head;
        {
            const auto rd = tapeHeadFifo.read (1);
            head = tapeHeads[(size_t) (rd.blockSize1 > 0 ? rd.startIndex1 : rd.startIndex2)];
        }
        if (tapeScratch.getNumSamples() < head.len) tapeScratch.setSize (2, head.len, false, false, true);
        {
            const auto rd = tapeAudioFifo.read (head.len);
            for (int ch = 0; ch < 2; ++ch)
            {
                if (rd.blockSize1 > 0) tapeScratch.copyFrom (ch, 0, tapeAudio, ch, rd.startIndex1, rd.blockSize1);
                if (rd.blockSize2 > 0) tapeScratch.copyFrom (ch, rd.blockSize1, tapeAudio, ch, rd.startIndex2, rd.blockSize2);
            }
        }
        if (takesStale) { takes.clear(); takesStale = false; }
        if (! use) continue;
        // (placed by the DAW's position in samples, there's no tempo map in where it is: the rest
        // is for DAWs that only say where they are in beats)
        if (! head.locked && tempoSlipThisPlay) { tapeNext = head.pos + head.len; continue; }   // (placed by a tempo that isn't the DAW's)
        if (! head.locked && head.requestId < tapeMinRequest) { tapeNext = -1; continue; }   // (placed by a tempo map that was put right since)
        if (tapeNext >= 0 && std::abs (head.pos - tapeNext) <= 2)
            head.pos = tapeNext;   // (a sample of rounding in the host's position: it's still one stretch)
        const bool fresh = tapeNext < 0 || head.pos != tapeNext;
        tapeClock += head.len;
        if (tapeNext >= 0 && head.pos != tapeNext)
        {
            // (a jump a few samples long, block after block, means Koolaid Man's tempo isn't the DAW's.
            // A DAW that tells a tempo change late jumps a few times and then back: that adds up to
            // nothing. Jumps that keep adding up to more than 50 ms do say so)
            const juce::int64 d = head.pos - tapeNext;
            if (! head.locked && hostPlaying.load() && std::abs (d) <= (juce::int64) (0.05 * sr))   // (further in one go: a locate)
            {
                if (slipLast < 0 || tapeClock - slipLast > (juce::int64) (0.3 * sr)) slipSum = 0;
                slipLast = tapeClock;
                slipSum += d;
                if (std::abs (slipSum) > (juce::int64) (0.05 * sr) && ! tempoSlipThisPlay)
                    noteTempoSlip (hostBpm.load(), model.sampleToBeat ((double) tapeNext, sr));
            }
            if (hostPlaying.load() && ++pass.jumps <= 6)
                pass.jumpNotes.add ("at " + km::formatBarPosition (model.sampleToBeat ((double) tapeNext, sr), model)
                                    + " by " + juce::String (head.pos - tapeNext) + " samples");
            // the transport jumped (or started again): what we had is complete
            for (auto& [b, t] : takes) evaluateTake (t);
            takes.clear();
        }
        if (fresh)
        {
            // started (or jumped) mid-song: for a bar, the reverb and delay tails of what came
            // before aren't there yet, as they were when the song played through
            warmUntil = head.pos > (juce::int64) (0.25 * sr)
                          ? (juce::int64) std::llround (model.beatToSample (model.sampleToBeat ((double) head.pos, sr) + bpb, sr))
                          : -1;
        }
        tapeNext = head.pos + head.len;

        // split the block over the bars it covers
        juce::int64 pos = juce::jmax<juce::int64> (0, head.pos);
        const juce::int64 end = juce::jmin (clipLen, head.pos + head.len);
        while (pos < end)
        {
            const int bar = (int) std::floor (model.sampleToBeat ((double) pos, sr) / bpb + 1.0e-9);
            auto it = takes.find (bar);
            if (it == takes.end())
            {
                BarTake t;
                t.start = juce::jlimit<juce::int64> (0, clipLen, (juce::int64) std::llround (model.beatToSample (bar * bpb, sr)));
                t.end = juce::jlimit<juce::int64> (t.start, clipLen, (juce::int64) std::llround (model.beatToSample ((bar + 1) * bpb, sr)));
                if (t.end <= pos) t.end = juce::jmin (clipLen, pos + 1);   // (rounding at a bar line)
                t.start = juce::jmin (t.start, pos);
                t.audio.setSize (2, (int) (t.end - t.start));
                it = takes.emplace (bar, std::move (t)).first;
            }
            auto& t = it->second;
            t.anchor = head.anchor;
            t.locked = head.locked;
            t.stored = head.stored;
            pass.anchor = head.anchor;
            pass.locked = head.locked;
            pass.exact = head.stored;
            if (t.to >= 0 && pos != t.to)
            {
                evaluateTake (t);   // a gap in the middle of the bar: start over from here
                t.from = t.to = -1;
                t.diff = t.ref = t.heard = 0.0;
            }
            const juce::int64 chunkEnd = juce::jmin (end, t.end);
            const int len = (int) (chunkEnd - pos);
            if (len <= 0) break;
            const int srcOff = (int) (pos - head.pos), dstOff = (int) (pos - t.start);
            for (int ch = 0; ch < 2; ++ch)
            {
                t.audio.copyFrom (ch, dstOff, tapeScratch, ch, srcOff, len);
                const float* x = tapeScratch.getReadPointer (ch, srcOff);
                const float* y = music->audio.getReadPointer (juce::jmin (ch, music->audio.getNumChannels() - 1), (int) pos);
                double d = 0.0, r = 0.0, h = 0.0;
                for (int i = 0; i < len; ++i)
                {
                    d += (double) (x[i] - y[i]) * (x[i] - y[i]);
                    r += (double) y[i] * y[i];
                    h += (double) x[i] * x[i];
                }
                t.diff += d; t.ref += r; t.heard += h;
            }
            if (t.from < 0) t.from = pos;
            t.to = chunkEnd;
            pos = chunkEnd;
            if (t.to >= t.end)
            {
                evaluateTake (t);
                takes.erase (it);
            }
        }
    }
    if (! use)
    {
        takes.clear();
        readyPatches.clear();
        heldTakes.clear();
        unconfirmed.clear();
        runCurve.clear();
        tapeNext = -1;
        return;
    }
    if (! hostPlaying.load() && ! takes.empty())
    {
        for (auto& [b, t] : takes) evaluateTake (t);   // stopped part-way through a bar
        takes.clear();
        tapeNext = -1;
    }
    if (! hostPlaying.load() && ! heldTakes.empty())
        decideRun (true);   // stopped: what the bars that looked out of line add up to
    const auto now = juce::Time::getMillisecondCounter();
    if (! readyPatches.empty() && (! hostPlaying.load() || now - lastPatchMs > 1500 || readyPatches.size() > 16))
        applyMixPatches();
    if (hostPlaying.load())
    {
        if (! passPlaying) lineUpThisPlay = lineUpHeldBack = false;
        passPlaying = true;
    }
    else if (passPlaying)
    {
        passPlaying = false;
        if (use) logPassReport();
        pass = {};
    }
}

namespace
{
    int hereStepsFor (double sr, int step) { return juce::jmax (1, (int) std::ceil (0.001 * sr / juce::jmax (1, step))); }   // (a millisecond)
    /** Clearly a better place: a good match, with at most half as much left over as here. */
    bool clearlyBetter (double there, double here) { return there >= 0.5 && there >= here + 0.02 && 1.0 - there <= 0.5 * (1.0 - here); }
}

void KoolaidProcessor::evaluateTake (BarTake& t)
{
    if (takesStale) return;   // (placed by a tempo map that was just put right)
    const juce::int64 n = t.to - t.from;
    const auto music = model.music;
    if (n <= 0 || music == nullptr) return;
    const double sr = music->sampleRate;
    if (n < (juce::int64) (0.05 * sr)) { ++pass.tooShort; return; }   // too little to judge
    const double samples = 2.0 * (double) n;
    // nothing coming in where the song plays (a muted bus, a soloed track): leave it alone
    const bool silentIn = t.heard < samples * 1.0e-7, songThere = t.ref > samples * 1.0e-5;
    if (silentIn && songThere)
    {
        followStatus.ignoredSilence = true;
        ++pass.silent;
        return;
    }
    // changed: first sample by sample (more than -35 dB of the song, and not just a whisper of
    // noise), then as the ear hears it, so effects that never play back the same twice don't count
    const bool waveChanged = t.diff > t.ref * 3.16e-4 && t.diff > samples * 1.0e-8;
    if (! waveChanged)
    {
        if (songThere)   // the very same music, right where it should be: in line (silence proves nothing)
        {
            clearOutOfLine();
            releaseHeld();
            noteInLine (t.from, t.to);
        }
        judgeTake (t, false);
        return;
    }
    if (n < (juce::int64) (0.5 * sr)) { ++pass.tooShort; return; }   // too little to tell where it belongs
    if (t.locked)
    {
        // Where the song is in the project is known to the sample (taken in only then): what comes in is what plays
        // there now, whatever it sounds like elsewhere in the song (a chorus copied from another
        // one, a loop). It's never out of line and nothing waits. Where Koolaid Man's copy here
        // is clearly the song from somewhere else (moved there by LINE IT UP, or taken in by an
        // older version where a tempo map was wrong), it's replaced too, however alike they sound.
        releaseHeld();
        const auto look = lookForTake (t);
        const bool displaced = look.measured() && clearlyBetter (look.best, look.here);
        if (look.measured() && pass.lagNotes.size() < 8)
            pass.lagNotes.add (km::formatBarPosition (model.sampleToBeat ((double) t.from, sr), model, false) + " "
                               + juce::String (look.here, 2) + " here, " + juce::String (look.best, 2) + " at "
                               + juce::String (look.bestLag) + (displaced ? " (copy displaced: replaced)" : ""));
        if (look.measured() && look.here >= 0.5 && ! displaced)
            noteInLine (t.from, t.to);
        judgeTake (t, true, displaced);
        return;
    }

    // Out of line with the project? The song's audio, but somewhere else in Koolaid Man's copy
    // (its start bar is off, or the song file doesn't start on the bar line): copying it in would
    // scramble the song, so it's left alone, and a few such bars in a row ask to line it up.
    // One bar on its own can just be a part that changed into one that's also nearby (a repeat):
    // it's held until the next bars tell.
    const auto look = lookForTake (t);
    if (look.measured())
    {
        if (pass.lagNotes.size() < 8)
            pass.lagNotes.add (km::formatBarPosition (model.sampleToBeat ((double) t.from, sr), model, false) + " "
                               + juce::String (look.here, 2) + " here, " + juce::String (look.best, 2) + " at "
                               + juce::String (look.bestLag));
        if (followStatus.isOutOfLine() && ! t.locked)
        {
            if (supportsFlagged (t, look)) { ++pass.shifted; return; }
            if (clearlyBetter (look.here, matchNear (t, (int) lagOfFlagged (t), 3).second))
                clearOutOfLine();   // in line after all (it was put right in the DAW)
            else
            {
                ++pass.unsure;   // (neither: don't copy anything in while it's out of line)
                return;
            }
        }
        if (clearlyBetter (look.best, look.here))
        {
            holdTake (t, look);
            return;
        }
        if (look.here < 0.5 && ! heldTakes.empty())
        {
            ++pass.unsure;   // (nothing like it anywhere, between bars that look out of line)
            return;
        }
        if (look.here >= 0.5)
            noteInLine (t.from, t.to);   // (the song's audio, right here and not clearly anywhere else)
    }
    releaseHeld();
    judgeTake (t, true);
}

void KoolaidProcessor::judgeTake (const BarTake& t, bool waveChanged, bool displaced)
{
    const juce::int64 n = t.to - t.from;
    const auto music = model.music;
    if (n <= 0 || music == nullptr) return;
    const double sr = music->sampleRate;
    bool changed = waveChanged, held = false;
    juce::String agreeNote;
    // on a transition's bars (more than a sample of rounding at a bar line)
    auto rangeOf = [&] (const Transition& tr)
    {
        return std::pair<juce::int64, juce::int64> { (juce::int64) std::llround (model.beatToSample (tr.zoneStart, sr)),
                                                     (juce::int64) std::llround (model.beatToSample (juce::jmax (tr.endBeats(), tr.zoneEnd + 1.0), sr)) };
    };
    bool onTransition = false;
    for (const auto& tr : getTransitions())
    {
        const auto [a, b] = rangeOf (tr);
        onTransition = onTransition || juce::jmin (t.to, b) - juce::jmax (t.from, a) >= (juce::int64) (0.05 * sr);
    }
    const bool firstSinceLoad = fresh.on && km::spanOverlap (fresh.heard, t.from, t.to) < n / 2;
    if (waveChanged)
    {
        const int off = (int) (t.from - t.start), from = (int) t.from;
        const int last = music->audio.getNumChannels() - 1;
        const float* heardCh[2] = { t.audio.getReadPointer (0, off), t.audio.getReadPointer (1, off) };
        const float* songCh[2] = { music->audio.getReadPointer (0, from), music->audio.getReadPointer (juce::jmin (1, last), from) };
        const auto bc = km::bandChange (heardCh, songCh, 2, (int) n, sr);
        // Against bars that were themselves taken in from a play, or right after the DAW started
        // or jumped mid-song (reverb and delay tails still building up), what a mix's effects
        // move from one play to the next isn't a change
        const bool fromAPlay = km::spanOverlap (music->fromPlays, t.from, t.to) > n / 2;
        const bool warming = t.from < warmUntil;
        // how much this mix moves between plays on its own, learned from bars against a play
        if (t.locked && t.stored && ! wobbleLocked)
        {
            // what it learned of how much this mix moves between plays was learned from bars placed
            // by a tempo map (in an older version): start again, from bars placed by the DAW's samples
            if (wobble.count() > 0)
                km::diag::write ("#" + juce::String (instanceId) + " FOLLOW MIX: how much the mix varies between plays is learned again ("
                                 + juce::String (wobble.count()) + " comparisons made before it was placed by the DAW's samples dropped)");
            wobble.clear();
            wobbleLocked = true;
        }
        const auto lim = wobble.limits (fromAPlay, warming);
        changed = displaced || wobble.changed (bc, fromAPlay, warming);
        // (learned only from bars that are surely where they should be: a bar placed by a wrong
        // tempo map is nothing like the song there, and 'effects that vary' grew to swallow real changes)
        if (fromAPlay && ! warming && ! displaced && (t.stored || ! t.locked)) wobble.add (bc);
        if (! changed) { ++followStatus.wobbleBars; ++pass.wobble; }

        // Changed by a little: taken in once the next play hears the same change (see 'unconfirmed').
        // Two plays of a bar you changed differ from each other only as much as the mix moves on
        // its own; two plays of a bar with something in it that never plays the same twice differ
        // from each other as much as from the copy. Changed by a lot: taken in at once.
        if (changed && ! displaced)
        {
            auto excess = [] (const km::BandChange& c, const km::WobbleLearner::Limits& l)
            {
                return juce::jmax (c.meanDb / juce::jmax (0.01, l.meanDb), c.maxDb / juce::jmax (0.01, l.maxDb),
                                   c.lowMaxDb / juce::jmax (0.01, l.lowDb));
            };
            const auto loose = wobble.limits (true, warming);   // (as much as two plays differ)
            const double big = excess (bc, loose);
            if (big >= 6.0)
                agreeNote = "; " + juce::String (big, 1) + " times what plays differ by: taken in at once";
            else if (firstSinceLoad && onTransition)
                agreeNote = "; a transition's bar, heard for the first time since the song file was loaded: taken in at once";
            else
            {
                bool agrees = false;
                const auto it = unconfirmed.find (t.start);
                if (it != unconfirmed.end() && it->second.lineage == music->lineage)
                {
                    const auto& h = it->second;
                    const juce::int64 lo = juce::jmax (t.from, h.from), hi = juce::jmin (t.to, h.to);
                    if (hi - lo >= juce::jmax ((juce::int64) (0.5 * sr), n / 2))
                    {
                        const int m = (int) (hi - lo), at = (int) (lo - t.start), hat = (int) (lo - h.from);
                        const float* tc[2] = { t.audio.getReadPointer (0, at), t.audio.getReadPointer (1, at) };
                        const float* hc[2] = { h.audio.getReadPointer (0, hat), h.audio.getReadPointer (1, hat) };
                        const float* cc[2] = { music->audio.getReadPointer (0, (int) lo), music->audio.getReadPointer (juce::jmin (1, last), (int) lo) };
                        const double th = excess (km::bandChange (tc, hc, 2, m, sr), loose);
                        const double tcx = excess (km::bandChange (tc, cc, 2, m, sr), lim);
                        const double hcx = excess (km::bandChange (hc, cc, 2, m, sr), lim);
                        agrees = th <= 1.0 && th < 0.5 * juce::jmin (tcx, hcx);
                        agreeNote = "; against the play before: " + juce::String (th, 2) + " of what plays differ by (both against the copy: "
                                    + juce::String (tcx, 2) + ", " + juce::String (hcx, 2) + " of the limits) -> "
                                    + (agrees ? "the same change" : "not the same");
                    }
                }
                if (agrees)
                    unconfirmed.erase (it);
                else
                {
                    held = true;
                    changed = false;
                    auto& u = unconfirmed[t.start];
                    u.from = t.from;
                    u.to = t.to;
                    u.lineage = music->lineage;
                    u.audio.setSize (2, (int) n, false, false, true);
                    for (int ch = 0; ch < 2; ++ch)
                        u.audio.copyFrom (ch, 0, t.audio, ch, (int) (t.from - t.start), (int) n);
                    while (unconfirmed.size() > 32)   // (the furthest from this one)
                    {
                        const auto first = unconfirmed.begin(), lastOne = std::prev (unconfirmed.end());
                        unconfirmed.erase (t.start - first->first > lastOne->first - t.start ? first : lastOne);
                    }
                }
            }
        }
        if (mixLogLines < 400)
        {
            ++mixLogLines;
            const double waveDb = 10.0 * std::log10 (juce::jmax (1.0e-20, t.diff) / juce::jmax (1.0e-20, t.ref));
            const int bar = model.clipStartBar + (int) std::floor (model.sampleToBeat ((double) t.from, sr) / model.beatsPerBar() + 1.0e-6);
            km::diag::write ("#" + juce::String (instanceId) + " FOLLOW MIX bar " + juce::String (bar)
                             + ": samples differ by " + juce::String (waveDb, 1) + " dB; bands moved " + juce::String (bc.meanDb, 2)
                             + " dB on average, " + juce::String (bc.maxDb, 2) + " dB at most, bass " + juce::String (bc.lowMaxDb, 2)
                             + " dB (band " + juce::String (bc.band) + ")" + (fromAPlay ? ", against a play" : "")
                             + (warming ? ", just after the start" : "") + "; limits " + juce::String (lim.meanDb, 2) + " / "
                             + juce::String (lim.maxDb, 1) + " / " + juce::String (lim.lowDb, 1) + " dB -> "
                             + (displaced ? "Koolaid Man's copy here is the song from somewhere else: replaced"
                                          : changed ? "changed" : held ? "changed? held until the next play hears the same change"
                                                                       : "same sound (effects that vary each pass), kept")
                             + agreeNote);
        }
    }

    if (changed)
    {
        ++pass.changed;
        if (pass.changedBars.size() < 40)
            pass.changedBars.addIfNotAlreadyThere (km::formatBarPosition (model.sampleToBeat ((double) t.from, sr), model, false));
    }
    else if (held)
    {
        ++pass.held;
        if (pass.heldBars.size() < 40)
            pass.heldBars.addIfNotAlreadyThere (km::formatBarPosition (model.sampleToBeat ((double) t.from, sr), model, false));
    }
    else if (! waveChanged)
        ++pass.same;
    if (! held) unconfirmed.erase (t.start);   // (heard the same, or taken in)
    if (firstSinceLoad) noteFreshTake (t, onTransition, changed || held);

    // the transitions on these bars
    const auto shown = currentResult != nullptr ? currentResult->source : nullptr;
    for (const auto& tr : getTransitions())
    {
        const auto [a, b] = rangeOf (tr);
        if (juce::jmin (t.to, b) - juce::jmax (t.from, a) < (juce::int64) (0.05 * sr)) continue;   // (not just a sample of rounding at a bar line)
        auto& list = followStatus.replay;
        const bool listed = std::find (list.begin(), list.end(), tr.id) != list.end();
        if (changed)
        {
            if (! listed) list.push_back (tr.id);
            cleanHeard[tr.id] = 0;
            replayVersion[tr.id] = -1;   // (the version with the new bars, once they're in)
        }
        else if (listed)
        {
            // heard unchanged, and with a render that has the new bars in it
            const auto rv = replayVersion.find (tr.id);
            const int need = rv != replayVersion.end() ? rv->second : 0;
            const bool rendered = need >= 0 && shown != nullptr
                                  && (shown == music || (music->lineage != 0 && shown->lineage == music->lineage && shown->version >= need));
            if (! rendered) continue;
            auto& c = cleanHeard[tr.id];
            c += juce::jmin (t.to, b) - juce::jmax (t.from, a);
            if (c >= (juce::int64) (0.9 * (double) (b - a)))
            {
                list.erase (std::remove (list.begin(), list.end(), tr.id), list.end());
                cleanHeard.erase (tr.id);
                replayVersion.erase (tr.id);
            }
        }
    }
    if (! changed) return;
    MixPatch p;
    p.start = t.from;
    p.end = t.to;
    p.audio.setSize (2, (int) n);
    for (int ch = 0; ch < 2; ++ch)
        p.audio.copyFrom (ch, 0, t.audio, ch, (int) (t.from - t.start), (int) n);
    readyPatches.push_back (std::move (p));
}

void KoolaidProcessor::logPassReport()
{
    if (! pass.any()) return;
    checkFreshDone();
    const auto music = model.music;
    juce::String s = "#" + juce::String (instanceId) + " FOLLOW MIX, this play: "
                   + juce::String (pass.same + pass.wobble + pass.changed + pass.held + pass.shifted) + " bar takes checked: "
                   + juce::String (pass.same) + " the same, " + juce::String (pass.wobble) + " the same sound (effects vary), "
                   + juce::String (pass.changed) + " changed" + (pass.changedBars.isEmpty() ? juce::String() : " (" + pass.changedBars.joinIntoString (", ") + ")")
                   + ", " + juce::String (pass.held) + " changed a little, held until the next play hears the same"
                   + (pass.heldBars.isEmpty() ? juce::String() : " (" + pass.heldBars.joinIntoString (", ") + ")")
                   + ", " + juce::String (pass.shifted) + " out of line, " + juce::String (pass.unsure) + " left until it's clear whether they're in line, "
                   + juce::String (pass.silent) + " silent, " + juce::String (pass.tooShort) + " too short to judge; "
                   + juce::String (pass.jumps) + " jumps in the position"
                   + (pass.jumpNotes.isEmpty() ? juce::String() : " (" + pass.jumpNotes.joinIntoString ("; ") + ")")
                   + (pass.lagNotes.isEmpty() ? juce::String() : "; where they match (bar: here, best elsewhere at samples later): " + pass.lagNotes.joinIntoString ("; "))
                   + "; start bar " + juce::String (model.clipStartBar) + ", bars from " + juce::String (model.firstBar)
                   + (pass.locked ? ", song from the DAW's sample " + juce::String (pass.anchor) + (pass.exact ? " (from the DAW)" : " (from the tempo map)")
                                  : juce::String (", placed by the tempo map"))
                   + ", tempo " + model.tempoText() + (hostHasTempo.load() ? "" : " (the DAW sent no tempo)");
    km::diag::write (s);
    // every transition still waiting, and why
    const auto shown = currentResult != nullptr ? currentResult->source : nullptr;
    const double sr = music != nullptr ? music->sampleRate : engineRate;
    for (const auto& tr : getTransitions())
    {
        const auto& list = followStatus.replay;
        if (std::find (list.begin(), list.end(), tr.id) == list.end()) continue;
        const auto a = (juce::int64) std::llround (model.beatToSample (tr.zoneStart, sr));
        const auto b = (juce::int64) std::llround (model.beatToSample (juce::jmax (tr.endBeats(), tr.zoneEnd + 1.0), sr));
        const auto ch = cleanHeard.find (tr.id);
        const auto rv = replayVersion.find (tr.id);
        const double heardPct = ch != cleanHeard.end() && b > a ? 100.0 * (double) ch->second / (double) (b - a) : 0.0;
        km::diag::write ("#" + juce::String (instanceId) + "   PLAY AGAIN " + km::formatBarPosition (tr.zoneStart, model, false) + " > "
                         + km::formatBarPosition (tr.zoneEnd, model, false) + ": heard unchanged " + juce::String (heardPct, 0)
                         + "% of it (90% clears it); needs song version " + (rv != replayVersion.end() ? juce::String (rv->second) : juce::String ("any"))
                         + ", the preview plays version " + (shown != nullptr ? juce::String (shown->version) : juce::String ("none"))
                         + (shown != nullptr && music != nullptr && shown != music && shown->lineage != music->lineage ? " (of another copy of the song)" : "")
                         + ", the song is version " + (music != nullptr ? juce::String (music->version) : juce::String ("none")));
    }
}

int KoolaidProcessor::maxLagSamples() const
{
    // two bars and a bit either way (at the song's slowest tempo), at most 6 seconds
    const auto music = model.music;
    const double sr = music != nullptr ? music->sampleRate : engineRate;
    double slowest = model.bpm;
    for (const auto& c : model.tempoChanges) slowest = juce::jmin (slowest, c.bpm);
    const double bar = model.beatsPerBar() * 60.0 / juce::jmax (20.0, slowest) * sr;
    const int lag = (int) std::ceil (juce::jmin (2.25 * bar, 6.0 * sr));
    return (lag + 7) / 8 * 8;
}

double KoolaidProcessor::matchHere (const BarTake& t) const
{
    // from what was added up as it came in: sum (heard * song) = (heard + song - difference) / 2
    if (t.ref <= 1.0e-12 || t.heard <= 1.0e-12) return 0.0;
    return juce::jlimit (-1.0, 1.0, (t.ref + t.heard - t.diff) / (2.0 * std::sqrt (t.ref * t.heard)));
}

std::pair<int, double> KoolaidProcessor::matchNear (const BarTake& t, int around, int radius) const
{
    const auto music = model.music;
    if (music == nullptr) return { around, -1.0 };
    const double sr = music->sampleRate;
    const int n = (int) juce::jmin<juce::int64> (t.to - t.from, (juce::int64) (6.0 * sr));
    const int off = (int) (t.from - t.start), last = music->audio.getNumChannels() - 1;
    const float* heard[2] = { t.audio.getReadPointer (0, off), t.audio.getReadPointer (1, off) };
    const float* song[2] = { music->audio.getReadPointer (0), music->audio.getReadPointer (juce::jmin (1, last)) };
    return km::refineLag (heard, 2, n, song, juce::jmin (2, last + 1), music->audio.getNumSamples(), t.from, around, radius);
}

std::pair<int, double> KoolaidProcessor::bestOfPeaks (const BarTake& t, const float* c, int size, int half, int step) const
{
    const auto music = model.music;
    std::pair<int, double> best { 0, -1.0 };
    if (music == nullptr || size < 3) return best;
    const int hereSteps = hereStepsFor (music->sampleRate, step);
    // the quick search's highest peaks away from here
    std::vector<int> peaks;
    for (int i = 1; i + 1 < size; ++i)
        if (std::abs (i - half) > hereSteps && c[i] >= c[i - 1] && c[i] >= c[i + 1] && c[i] > 0.2f)
            peaks.push_back (i);
    std::sort (peaks.begin(), peaks.end(), [c] (int a, int b) { return c[a] > c[b]; });
    if (peaks.size() > 3) peaks.resize (3);
    for (const int i : peaks)
    {
        const auto m = matchNear (t, (i - half) * step, step + 4);
        if (m.second > best.second + 0.005 || (m.second > best.second - 0.005 && std::abs (m.first) < std::abs (best.first)))
            best = m;   // (as good: the nearer one, for a loop that repeats)
    }
    return best;
}

KoolaidProcessor::LagLook KoolaidProcessor::lookForTake (const BarTake& t) const
{
    LagLook look;
    const auto music = model.music;
    if (music == nullptr || music->audio.getNumSamples() == 0) return look;
    const double sr = music->sampleRate;
    const int n = (int) juce::jmin<juce::int64> (t.to - t.from, (juce::int64) (6.0 * sr));
    const int off = (int) (t.from - t.start), last = music->audio.getNumChannels() - 1;
    const float* heard[2] = { t.audio.getReadPointer (0, off), t.audio.getReadPointer (1, off) };
    const float* song[2] = { music->audio.getReadPointer (0), music->audio.getReadPointer (juce::jmin (1, last)) };
    look.curve = km::lagCurve (heard, 2, n, song, juce::jmin (2, last + 1), music->audio.getNumSamples(), t.from, maxLagSamples());
    look.here = matchHere (t);
    if (look.curve.size() > 0)
    {
        const auto b = bestOfPeaks (t, look.curve.c.data(), look.curve.size(), look.curve.half, look.curve.step);
        look.best = juce::jmax (0.0, b.second);
        look.bestLag = b.first;
    }
    return look;
}

juce::int64 KoolaidProcessor::lagOfFlagged (const BarTake& t) const
{
    const auto music = model.music;
    if (music == nullptr) return 0;
    const double sr = music->sampleRate;
    const double beat = model.sampleToBeat ((double) t.from, sr) + followStatus.outOfLineBars * model.beatsPerBar();
    return (juce::int64) std::llround (model.beatToSample (beat, sr)) + followStatus.outOfLineSamples - t.from;
}

bool KoolaidProcessor::supportsFlagged (const BarTake& t, const LagLook& look) const
{
    const auto there = matchNear (t, (int) lagOfFlagged (t), 3);
    return clearlyBetter (there.second, look.here);
}

void KoolaidProcessor::holdTake (const BarTake& t, const LagLook& look)
{
    if (! runCurve.empty() && (runHalf != look.curve.half || runStep != look.curve.step || (int) runCurve.size() != look.curve.size()))
        releaseHeld();   // (the song's tempo changed in between: start again)
    if (runCurve.empty())
    {
        runCurve.assign ((size_t) look.curve.size(), 0.0);
        runHalf = look.curve.half;
        runStep = look.curve.step;
        runHere = 0.0;
    }
    for (int i = 0; i < look.curve.size(); ++i)
        runCurve[(size_t) i] += look.curve.c[(size_t) i];
    runHere += look.here;
    heldTakes.push_back (t);
    if (heldTakes.size() >= 3)
        decideRun (false);
}

void KoolaidProcessor::decideRun (bool passEnded)
{
    const int count = (int) heldTakes.size();
    if (count == 0) return;
    auto forget = [this]
    {
        heldTakes.clear();
        runCurve.clear();
        runHere = 0.0;
    };
    if (count < (passEnded ? 2 : 3))
    {
        if (passEnded) { pass.unsure += count; forget(); }   // (one bar on its own: next time)
        return;
    }
    if (model.music == nullptr) { forget(); return; }
    // the place the bars agree on (their quick searches added up), checked on each of them
    std::vector<float> mean (runCurve.size());
    for (size_t i = 0; i < runCurve.size(); ++i) mean[i] = (float) (runCurve[i] / count);
    const auto& lastTake = heldTakes.back();
    const auto place = bestOfPeaks (lastTake, mean.data(), (int) mean.size(), runHalf, runStep);
    bool all = place.second > -1.0;
    for (const auto& t : heldTakes)
    {
        if (! all) break;
        // (each bar where this place puts it: the same lag in samples, apart from whole bars at another tempo)
        all = clearlyBetter (matchNear (t, place.first, 3).second, matchHere (t));
    }
    if (all && tempoSlipThisPlay)
    {
        // (with Koolaid Man's tempo not the DAW's, where the bars were heard says nothing about
        // where the song sits)
        pass.unsure += count;
        forget();
        return;
    }
    if (all)
    {
        if (! healTempoChange (heldTakes.front(), lastTake, place.first))
            flagOutOfLine (heldTakes.front(), lastTake, place.first);
        pass.shifted += count;
        forget();
        return;
    }
    if (passEnded)
    {
        pass.unsure += count;
        forget();
        return;
    }
    // no one place they all fit: they were just different
    releaseHeld();
}

void KoolaidProcessor::releaseHeld()
{
    auto held = std::move (heldTakes);
    heldTakes.clear();
    runCurve.clear();
    runHere = 0.0;
    for (const auto& t : held)
        judgeTake (t, true);
}

std::pair<int, juce::int64> KoolaidProcessor::offsetOf (const BarTake& t, int lag) const
{
    const auto music = model.music;
    if (music == nullptr) return { 0, 0 };
    const double sr = music->sampleRate, bpb = model.beatsPerBar();
    const double b0 = model.sampleToBeat ((double) t.from, sr);
    const juce::int64 to = t.from + lag;
    const double d = model.sampleToBeat ((double) to, sr) - b0;
    // whole bars (the start bar is off), and what's left: less than half a bar (the song file
    // doesn't start on the bar line)
    const int k = (int) std::lround (d / bpb);
    juce::int64 rest = to - (juce::int64) std::llround (model.beatToSample (b0 + k * bpb, sr));
    if (std::abs (rest) <= 2) rest = 0;   // (a sample of rounding)
    return { k, rest };
}

void KoolaidProcessor::flagOutOfLine (const BarTake& first, const BarTake& t, int lag)
{
    const auto music = model.music;
    if (music == nullptr) return;
    const double sr = music->sampleRate, bpb = model.beatsPerBar();
    const double b0 = model.sampleToBeat ((double) t.from, sr);
    const juce::int64 to = t.from + lag;
    const auto [k, rest] = offsetOf (t, lag);
    if (followStatus.isOutOfLine() && followStatus.outOfLineBars == k && std::abs (followStatus.outOfLineSamples - rest) <= 2)
        return;   // (already said)
    // LINE IT UP moves the whole song. Once it has in this play, or when this would only move it
    // back again, part of the song is in line and part isn't: moving all of it can't help, and
    // asking again and again doesn't either
    // (the bars LINE IT UP was found from are in line since: these are other bars)
    const bool elsewhere = lastLineUpTo <= lastLineUpFrom || first.from >= lastLineUpTo || t.to <= lastLineUpFrom;
    const bool undoesLast = k == 0 && lastLineUpShift != 0 && std::abs (rest + lastLineUpShift) <= 3 && elsewhere;
    if (lineUpThisPlay || undoesLast)
    {
        if (! lineUpHeldBack)
            km::diag::write ("#" + juce::String (instanceId) + " FOLLOW MIX: what comes in at " + km::formatBarPosition (b0, model, false)
                             + " is " + juce::String (k) + " bar(s) and " + juce::String (rest) + " samples later in Koolaid Man's copy; "
                             + (undoesLast ? "that would undo the last LINE IT UP" : "LINE IT UP was used in this play already")
                             + ", so it isn't offered (part of the song is in line and part isn't; tempo map " + tempoMapText() + ")");
        lineUpHeldBack = true;
        return;
    }
    flaggedFrom = first.from;
    flaggedTo = t.to;
    followStatus.outOfLineBars = k;
    followStatus.outOfLineSamples = rest;
    followStatus.outOfLineSeconds = (double) rest / sr;
    followStatus.outOfLineBeats = rest == 0 ? 0.0 : model.sampleToBeat ((double) to, sr) - (b0 + k * bpb);
    ++followStatus.outOfLineSerial;
    km::diag::write ("#" + juce::String (instanceId) + " FOLLOW MIX: the song is out of line with the project: what comes in at "
                     + km::formatBarPosition (b0, model, false) + " is " + juce::String (k) + " bar(s) and "
                     + juce::String (rest) + " samples (" + juce::String (followStatus.outOfLineBeats, 3) + " beats, "
                     + juce::String (1000.0 * followStatus.outOfLineSeconds, 1) + " ms) later in Koolaid Man's copy"
                     + " (start bar " + juce::String (model.clipStartBar) + ", bars counted from " + juce::String (model.firstBar)
                     + ", tempo map " + tempoMapText() + ")");
}

//------------------------------------------------------------------------------ in line / tempo fixes
void KoolaidProcessor::keepInLineCurrent()
{
    const auto music = model.music;
    const juce::uint64 lineage = music != nullptr ? music->lineage : 0;
    const int offset = model.clipStartBar - model.firstBar;
    if (lineage == inLineLineage && offset == inLineOffset && model.bpm == inLineBpm && model.tempoChanges == inLineMap)
        return;
    inLineBars.clear();
    inLineLineage = lineage;
    inLineOffset = offset;
    inLineBpm = model.bpm;
    inLineMap = model.tempoChanges;
}

void KoolaidProcessor::noteInLine (juce::int64 from, juce::int64 to)
{
    keepInLineCurrent();
    if (to > from) km::addSpan (inLineBars, from, to);
}

void KoolaidProcessor::setInLine (km::Spans spans)
{
    inLineLineage = ~(juce::uint64) 0;   // (forget the old ones: these are against the copy and map as they are now)
    keepInLineCurrent();
    for (const auto& [a, b] : spans)
        if (b > a) km::addSpan (inLineBars, a, b);
}

//------------------------------------------------------------------------------ where the song starts, in the DAW's samples
void KoolaidProcessor::publishAnchor()
{
    const double forPpq = anchor.offset * model.beatsPerBar();
    anchorStored.store (anchor.at);
    anchorStoredFor.store (anchor.valid ? forPpq : -1.0);
    anchorStoredValid.store (anchor.valid);
}

void KoolaidProcessor::storeAnchor (juce::int64 at, const juce::String& why)
{
    const double rate = getSampleRate() > 0 ? getSampleRate() : engineRate;
    const bool same = anchor.valid && anchor.at == at && anchor.offset == model.clipStartBar - model.firstBar;
    anchor = { true, at, rate, model.clipStartBar - model.firstBar };
    publishAnchor();
    if (! same)
        km::diag::write ("#" + juce::String (instanceId) + " where the song starts in the project: sample "
                         + juce::String (at) + " (" + juce::String ((double) at / rate, 4) + " s), " + why);
}

void KoolaidProcessor::forgetAnchor (const juce::String& why)
{
    if (! anchor.valid) return;
    anchor.valid = false;
    publishAnchor();
    km::diag::write ("#" + juce::String (instanceId) + " where the song starts in the project is heard again from the DAW (" + why + ")");
}

void KoolaidProcessor::keepAnchorCurrent()
{
    if (anchor.valid)
    {
        const double rate = getSampleRate();
        if (anchor.offset != model.clipStartBar - model.firstBar)
            forgetAnchor ("its start bar changed");
        else if (rate > 0 && std::abs (rate - anchor.rate) > 0.5)
            forgetAnchor ("the sample rate changed");
    }
    publishAnchor();
}

void KoolaidProcessor::hearDawAnchor()
{
    keepAnchorCurrent();
    const int serial = dawAnchorHeardSerial.load();
    if (serial != dawAnchorHeardSeen)
    {
        dawAnchorHeardSeen = serial;
        const double forPpq = (model.clipStartBar - model.firstBar) * model.beatsPerBar();
        if (std::abs (dawAnchorHeardFor.load() - forPpq) < 1.0e-9)
            storeAnchor (dawAnchorHeard.load(), "heard from the DAW's position");
    }
    if (followWaiting.load())
    {
        if (! followWaitLogged)
            km::diag::write ("#" + juce::String (instanceId) + " FOLLOW MIX waits: where the song starts in the project (bar "
                             + juce::String (model.clipStartBar) + ") isn't known from the DAW yet. Play from before it once"
                             + (model.tempoChanges.empty() ? juce::String() : ", or from before the DAW's first tempo change") + ". Nothing is taken in until then");
        followWaitLogged = true;
    }
    else if (! hostPlaying.load())
        followWaitLogged = false;
}

bool KoolaidProcessor::checkTempoBySamples (double ppq, double bpm, juce::int64 hostSample, juce::String& how)
{
    const double sr = getSampleRate();
    if (hostSample < 0 || sr <= 0.0 || ! (bpm > 0.0)) return false;
    // where the song starts in the DAW's seconds (known from the DAW, see lockAnchor)
    const int offset = model.clipStartBar - model.firstBar;
    double startSec = 0.0;
    if (offset != 0)
    {
        if (! anchor.valid || anchor.offset != offset || std::abs (anchor.rate - sr) > 0.5) return false;
        startSec = (double) anchor.at / sr;
    }
    const double beat = ppq - offset * model.beatsPerBar();
    if (beat <= 0.25 || beat > model.clipLengthBeats()) return false;
    if (std::abs (model.bpmAt (beat) - bpm) > 1.0e-6) return false;   // (the tempo there is learned first)
    const double heard = (double) hostSample / sr - startSec;   // seconds from the song's start, as the DAW played them
    if (std::abs (heard - model.secondsAt (beat)) <= 0.0005)
    {
        sampleFixBeat = -1.0;
        return false;
    }
    auto& tc = model.tempoChanges;
    int k = -1;
    for (int i = 0; i < (int) tc.size(); ++i)
        if (tc[(size_t) i].beat <= beat + 1.0e-9) k = i; else break;
    if (k < 0) return false;   // (one tempo from the song's start up to here, as the DAW says: nothing to move)
    const double prev = k > 0 ? tc[(size_t) k - 1].beat : 0.0;
    const double a = 60.0 / (k > 0 ? tc[(size_t) k - 1].bpm : model.bpm), b = 60.0 / tc[(size_t) k].bpm;
    if (std::abs (a - b) < 1.0e-9) return false;
    // seconds at 'beat' = seconds at the change before + (c - prev) at its tempo + (beat - c) at this one
    double c = (heard - model.secondsAt (prev) + prev * a - beat * b) / (a - b);
    if (! (c > prev + 1.0e-6 && c <= beat + 1.0e-6)) return false;
    const double q = std::round (c * 4.0) / 4.0;
    c = std::abs (q - c) < 0.002 ? q : std::round (c * 4096.0) / 4096.0;
    const double old = tc[(size_t) k].beat, newBpm = tc[(size_t) k].bpm;
    if (std::abs (c - old) < 1.0e-6) return false;
    // Twice the same, from blocks apart (a DAW putting its position right just after a change
    // isn't where its tempo track is), or where it was put right before
    bool known = false;
    for (const auto& f : tempoFixes)
        if (std::abs (f.fixed - c) < 0.002 && std::abs (f.bpm - newBpm) < 1.0e-6) known = true;
    if (! known && ! (sampleFixBeat >= 0.0 && std::abs (sampleFixBeat - c) < 0.002 && std::abs (sampleFixOld - old) < 1.0e-9))
    {
        sampleFixBeat = c;
        sampleFixOld = old;
        return false;
    }
    sampleFixBeat = -1.0;
    const double offMs = 1000.0 * (heard - model.secondsAt (beat));
    tc[(size_t) k].beat = c;
    // the DAW will go on reporting it where it did: it goes here instead (see applyHeardTempo)
    double reported = old;
    for (auto it = tempoFixes.begin(); it != tempoFixes.end();)
    {
        if (std::abs (it->fixed - old) < 1.0e-6 && std::abs (it->bpm - newBpm) < 1.0e-6)
        {
            reported = it->reported;
            it = tempoFixes.erase (it);
        }
        else
            ++it;
    }
    if (std::abs (reported - c) > 1.0e-6)
        tempoFixes.push_back ({ reported, c, newBpm, true });
    auto txt = [] (double v) { return juce::String (v, 4).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); };
    how = "where the DAW is in samples at " + km::formatBarPosition (beat, model, false) + " puts the change to "
        + txt (newBpm) + " BPM at beat " + txt (c) + ", not " + txt (old) + " ("
        + juce::String (offMs, 1) + " ms off before; where the DAW reports it: beat " + txt (reported) + ")";
    return true;
}

bool KoolaidProcessor::nearTempoFix (double beat, double margin) const
{
    for (const auto& f : tempoFixes)
        if (beat >= juce::jmin (f.reported, f.fixed) - margin && beat <= juce::jmax (f.reported, f.fixed) + margin)
            return true;
    return false;
}

juce::String KoolaidProcessor::tempoMapText() const
{
    auto txt = [] (double v) { return juce::String (v, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); };
    juce::String s = txt (model.bpm);
    for (const auto& c : model.tempoChanges)
        s << ", " << txt (c.bpm) << " from " << km::formatBarPosition (c.beat, model, true)
          << " (beat " << juce::String (c.beat, 4).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") << ")";
    return s;
}

void KoolaidProcessor::noteTempoSlip (double dawBpm, double atBeat)
{
    if (tempoSlipThisPlay) return;   // (once a play)
    tempoSlipThisPlay = true;
    auto& fs = followStatus;
    fs.slipOurBpm = model.bpmAt (juce::jmax (0.0, atBeat));
    fs.slipDawBpm = dawBpm;
    fs.slipBar = km::formatBarPosition (juce::jmax (0.0, atBeat), model, false);
    ++fs.tempoSlipSerial;
    // what was being taken in was placed by that tempo: none of it
    pass.tooShort += (int) takes.size();
    takes.clear();
    heldTakes.clear();
    runCurve.clear();
    runHere = 0.0;
    auto txt = [] (double v) { return juce::String (v, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); };
    km::diag::write ("#" + juce::String (instanceId) + " TEMPO: the DAW's position doesn't move the way Koolaid Man's tempo map says at "
                     + fs.slipBar + ": Koolaid Man has " + txt (fs.slipOurBpm) + " BPM there, the DAW " + txt (dawBpm) + " BPM"
                     + (model.tempoSync ? " (SYNC is on: what's heard now is learned)" : " (SYNC is off: the tempo was set by hand)")
                     + ". Transitions there are left out (the DAW's own audio plays), and nothing is taken in or lined up this play. Tempo map "
                     + tempoMapText());
}

void KoolaidProcessor::noteTempoEdit (const juce::String& what)
{
    km::diag::write ("#" + juce::String (instanceId) + " TEMPO: " + what + " (SYNC " + (model.tempoSync ? "on" : "off")
                     + "; tempo map " + tempoMapText() + ")");
}

bool KoolaidProcessor::healTempoChange (const BarTake& first, const BarTake& last, int lag)
{
    const auto music = model.music;
    if (music == nullptr || model.tempoChanges.empty()) return false;
    const auto [k, rest] = offsetOf (last, lag);
    if (k != 0 || rest == 0) return false;
    keepInLineCurrent();
    if (inLineBars.empty()) return false;
    const double sr = music->sampleRate;
    const double r0 = model.sampleToBeat ((double) first.from, sr), r1 = model.sampleToBeat ((double) last.to, sr);
    const auto& tc = model.tempoChanges;
    for (size_t i = 0; i < tc.size(); ++i)
    {
        const double c = tc[i].beat;
        const double prev = i > 0 ? tc[i - 1].beat : 0.0;
        const double next = i + 1 < tc.size() ? tc[i + 1].beat : std::numeric_limits<double>::max();
        // the bars that are off: after this change (and before the next), or before the first
        // change (then the song's audio moves too, as LINE IT UP would, and the change with it)
        const bool offAfter = r0 >= c - 1.0e-6 && r1 <= next + 1.0e-6;
        const bool offBefore = i == 0 && r1 <= c + 1.0e-6;
        if (! offAfter && ! offBefore) continue;
        const double sa = 60.0 / (i > 0 ? tc[i - 1].bpm : model.bpm), sb = 60.0 / tc[i].bpm;   // seconds per beat
        if (std::abs (sa - sb) < 1.0e-6) return false;
        // moving a change by d beats moves everything after it by d * (sa - sb) seconds
        const juce::int64 shift = offBefore ? rest : 0;
        const double d = (offBefore ? (double) -rest : (double) rest) / ((sa - sb) * sr);
        if (! std::isfinite (d) || std::abs (d) > 1.0) return false;
        double nc = c + d;
        const double q = std::round (nc * 4.0) / 4.0;   // (on the sixteenth grid, where DAWs put them)
        if (std::abs (q - nc) < 0.003) nc = q;
        if (nc <= prev + 0.25 || nc >= next - 0.25 || nc <= 0.0) return false;
        const double lo = juce::jmin (c, nc), hi = juce::jmax (c, nc);
        // the bars on each side stay on their side of it, wherever it goes
        if (offAfter ? r0 < hi - 1.0e-6 : r1 > lo + 1.0e-6) return false;
        km::Spans proof;
        for (const auto& [a, b] : inLineBars)
        {
            const double x0 = model.sampleToBeat ((double) a, sr), x1 = model.sampleToBeat ((double) b, sr);
            if (offAfter ? (x0 >= prev - 1.0e-6 && x1 <= lo + 1.0e-6) : (x0 >= hi - 1.0e-6 && x1 <= next + 1.0e-6))
                proof.push_back ({ a, b });
        }
        // (enough of it: a bar and a half at least)
        juce::int64 proofLen = 0;
        for (const auto& [a, b] : proof) proofLen += b - a;
        if ((double) proofLen < 1.5 * model.beatsPerBar() * model.samplesPerBeatAt (offAfter ? lo : hi, sr)) return false;
        // never straight back to where the DAW reports it (that was where it was off)
        for (const auto& f : tempoFixes)
            if (std::abs (f.fixed - c) < 1.0e-6 && std::abs (nc - f.reported) < 0.01) return false;

        const double old = c;
        const double newBpm = tc[i].bpm;
        // in line once it's moved: the bars that were off, and the ones that proved it (before the
        // change they don't move; after it, with the song's audio moved, they're in line again)
        km::Spans now;
        if (offAfter)
        {
            for (const auto& [a, b] : inLineBars)
                if (model.sampleToBeat ((double) b, sr) <= lo + 1.0e-6) now.push_back ({ a, b });
        }
        else
            now = proof;
        now.push_back ({ first.from, last.to });
        if (shift != 0)
            shiftSong (shift);   // (the same as LINE IT UP)
        model.tempoChanges[i].beat = nc;
        // the DAW will go on reporting it where it did: it goes here instead (see applyHeardTempo)
        double reported = old;
        for (auto it = tempoFixes.begin(); it != tempoFixes.end();)
        {
            if (std::abs (it->fixed - old) < 1.0e-6 && std::abs (it->bpm - newBpm) < 1.0e-6)
            {
                reported = it->reported;
                it = tempoFixes.erase (it);
            }
            else
                ++it;
        }
        tempoFixes.push_back ({ reported, nc, newBpm });
        followStatus.outOfLineBars = 0;
        followStatus.outOfLineSamples = 0;
        followStatus.outOfLineSeconds = followStatus.outOfLineBeats = 0.0;
        km::diag::write ("#" + juce::String (instanceId) + " FOLLOW MIX: the song is in line on one side of the tempo change at "
                         + km::formatBarPosition (old, model, true) + " and " + juce::String (rest) + " samples off "
                         + (offAfter ? "after" : "before") + " it: the change is really "
                         + juce::String (std::abs (nc - old), 4) + " beats " + (nc < old ? "earlier" : "later")
                         + ", at " + km::formatBarPosition (nc, model, true)
                         + (shift != 0 ? ", and the song's audio moved " + juce::String (-shift) + " samples" : juce::String())
                         + ". Put right, no LINE IT UP needed (the DAW reports it at "
                         + km::formatBarPosition (reported, model, true) + "). Tempo map " + tempoMapText());
        modelChanged (false);
        setInLine (now);
        // what's still on its way in was placed by the old map (the bars being taken in are
        // dropped by takeInMix: this runs while it goes through them)
        tapeMinRequest = lastRequestId;
        takesStale = true;
        unconfirmed.clear();
        return true;
    }
    return false;
}

void KoolaidProcessor::clearOutOfLine()
{
    if (! followStatus.isOutOfLine()) return;
    followStatus.outOfLineBars = 0;
    followStatus.outOfLineSamples = 0;
    followStatus.outOfLineSeconds = followStatus.outOfLineBeats = 0.0;
    km::diag::write ("#" + juce::String (instanceId) + " FOLLOW MIX: the song is in line with the project again");
}

void KoolaidProcessor::shiftSong (juce::int64 r)
{
    const auto old = model.music;
    if (old == nullptr || r == 0) return;
    const juce::int64 len = old->audio.getNumSamples();
    if (std::abs (r) >= len) return;
    // later: the end isn't lost (the song gets longer); earlier: what was before the bar line goes
    const juce::int64 newLen = r > 0 ? len : len - r;
    auto clip = std::make_shared<ClipData>();
    clip->name = old->name;
    clip->sampleRate = old->sampleRate;
    clip->lineage = newClipLineage();   // (different audio everywhere: analysed and rendered again)
    clip->audio.setSize (old->audio.getNumChannels(), (int) newLen);
    clip->audio.clear();
    for (int ch = 0; ch < old->audio.getNumChannels(); ++ch)
    {
        if (r > 0) clip->audio.copyFrom (ch, 0, old->audio, ch, (int) r, (int) (len - r));
        else       clip->audio.copyFrom (ch, (int) -r, old->audio, ch, 0, (int) len);
    }
    // the bars already taken in from a play move with the audio (they're still what the DAW plays,
    // and judged as such: see judgeTake)
    clip->fromPlays = km::movedSpans (old->fromPlays, -r, newLen);
    // the copy saved with the project
    auto src = std::make_shared<SourceAudio>();
    src->name = musicSource != nullptr ? musicSource->name : clip->name;
    src->sampleRate = clip->sampleRate;
    src->audio.makeCopyOf (clip->audio);
    src->fromPlays = clip->fromPlays;
    musicSource = src;
    model.music = clip;
}

juce::String KoolaidProcessor::lineUpWithProject()
{
    if (! followStatus.isOutOfLine()) return {};
    int k = followStatus.outOfLineBars;
    juce::int64 r = followStatus.outOfLineSamples;
    double rBeats = followStatus.outOfLineBeats, rSeconds = followStatus.outOfLineSeconds;
    if (k != 0)
    {
        // the same place either way. If counting bars from 1 (Cubase's usual) makes the start bar
        // you gave right, the numbering was what was off; otherwise the start bar was
        if (model.firstBar + k == 1 && model.clipStartBar >= 1)
            model.firstBar = 1;
        else if (model.clipStartBar - k >= model.firstBar)
            model.clipStartBar -= k;
        else
        {
            // (the song can't start before the project's first bar: its audio moves those bars
            // earlier instead, with the bar numbers as they are)
            const double sr = model.music != nullptr ? model.music->sampleRate : engineRate;
            const double bars = k * model.beatsPerBar();
            r += (juce::int64) std::llround (model.beatToSample (bars, sr));
            rBeats += bars;
            rSeconds += model.secondsAt (bars);
            k = 0;
        }
    }
    if (r != 0)
        shiftSong (r);   // the transitions stay on the same bars, the song's audio moves under them
    lastLineUpShift = r;
    lastLineUpFrom = k == 0 ? flaggedFrom : -1;
    lastLineUpTo = k == 0 ? flaggedTo : -1;
    if (hostPlaying.load()) lineUpThisPlay = true;
    // the bars it was found from are in line now: if bars elsewhere turn out not to be, a tempo
    // change between them is in the wrong place (see healTempoChange)
    if (k == 0 && flaggedTo > flaggedFrom)
        setInLine ({ { flaggedFrom, flaggedTo } });
    flaggedFrom = flaggedTo = -1;
    followStatus.outOfLineBars = 0;
    followStatus.outOfLineSamples = 0;
    followStatus.outOfLineSeconds = followStatus.outOfLineBeats = 0.0;
    heldTakes.clear();
    runCurve.clear();
    runHere = 0.0;
    modelChanged (false);
    km::diag::write ("#" + juce::String (instanceId) + " lined up with the project: start bar " + juce::String (model.clipStartBar)
                     + ", bars counted from " + juce::String (model.firstBar) + ", the audio moved " + juce::String (-r) + " samples");
    juce::StringArray did;
    if (k != 0)
        did.add ("the song starts at bar " + juce::String (model.clipStartBar) + (model.firstBar == 0 ? " (bars counted from 0)" : ""));
    if (r != 0)
        did.add ("its audio moved " + km::describeOffset (rBeats, rSeconds) + (r > 0 ? " earlier" : " later"));
    return "Lined up: " + did.joinIntoString (", ");
}

void KoolaidProcessor::applyMixPatches()
{
    const auto old = model.music;
    if (old == nullptr || readyPatches.empty()) { readyPatches.clear(); return; }
    auto clip = std::make_shared<ClipData> (*old);   // (a copy: renders still playing keep the old one)
    if (clip->lineage == 0) clip->lineage = newClipLineage();
    clip->version = old->version + 1;
    const juce::int64 len = clip->audio.getNumSamples();
    juce::int64 lo = len, hi = 0;
    for (const auto& p : readyPatches)
    {
        const auto a = juce::jlimit<juce::int64> (0, len, p.start), b = juce::jlimit<juce::int64> (a, len, p.end);
        if (b <= a) continue;
        for (int ch = 0; ch < clip->audio.getNumChannels(); ++ch)
            clip->audio.copyFrom (ch, (int) a, p.audio, juce::jmin (ch, p.audio.getNumChannels() - 1), 0, (int) (b - a));
        clip->patches.push_back ({ clip->version, a, b });
        km::addSpan (clip->fromPlays, a, b);
        forgetUnconfirmed (a, b);   // (heard against the copy as it was)
        lo = juce::jmin (lo, a);
        hi = juce::jmax (hi, b);
        followStatus.barsUpdated += juce::jmax (1, (int) std::lround (model.sampleToBeat ((double) (b - a), clip->sampleRate) / model.beatsPerBar()));
    }
    readyPatches.clear();
    if (hi <= lo) return;
    for (auto& [id, v] : replayVersion)
        if (v < 0) v = clip->version;
    if (clip->patches.size() > 256)
        clip->patches.erase (clip->patches.begin(), clip->patches.end() - 256);

    // the copy saved with the project (now at the session's sample rate)
    auto src = std::make_shared<SourceAudio>();
    src->name = musicSource != nullptr ? musicSource->name : clip->name;
    src->sampleRate = clip->sampleRate;
    src->audio.makeCopyOf (clip->audio);
    src->fromPlays = clip->fromPlays;
    musicSource = src;
    model.music = clip;

    const double sr = clip->sampleRate;
    const double bpbN = model.beatsPerBar();
    const int firstBar = model.clipStartBar + (int) std::floor (model.sampleToBeat ((double) lo, sr) / bpbN + 1.0e-6);
    const int lastBar = model.clipStartBar + (int) std::floor ((model.sampleToBeat ((double) hi, sr) - 0.01) / bpbN);
    followStatus.lastUpdate = lastBar <= firstBar ? "bar " + juce::String (firstBar)
                                                  : "bars " + juce::String (firstBar) + "-" + juce::String (lastBar);
    followStatus.lastUpdateMs = juce::Time::getMillisecondCounter();
    followStatus.missed = false;
    lastPatchMs = followStatus.lastUpdateMs;
    km::diag::write ("#" + juce::String (instanceId) + " FOLLOW MIX: the mix changed, updated " + followStatus.lastUpdate);
    modelChanged (false);   // (the edit state is unchanged: no undo step)
}

void KoolaidProcessor::noteFreshTake (const BarTake& t, bool onTransition, bool changed)
{
    km::addSpan (fresh.heard, t.from, t.to);
    if (onTransition) { ++fresh.zoneHeard; if (changed) ++fresh.zoneChanged; }
    else              { ++fresh.otherHeard; if (changed) ++fresh.otherChanged; }
    if (fresh.told) return;
    // mostly the transitions' bars changed (at least two, half of those heard, and three times as
    // often as the rest, of which enough were heard to tell)
    const double zoneRate = fresh.zoneHeard > 0 ? (double) fresh.zoneChanged / fresh.zoneHeard : 0.0;
    const double otherRate = fresh.otherHeard > 0 ? (double) fresh.otherChanged / fresh.otherHeard : 0.0;
    if (fresh.zoneChanged >= 2 && zoneRate >= 0.5 && fresh.otherHeard >= 4 && zoneRate >= 3.0 * otherRate)
    {
        fresh.told = true;
        ++followStatus.bakedSerial;
        km::diag::write ("#" + juce::String (instanceId) + " FOLLOW MIX: the song file just loaded looks like it has Koolaid Man's transitions in it (exported with it on?): "
                         + juce::String (fresh.zoneChanged) + " of " + juce::String (fresh.zoneHeard) + " bar takes on transitions changed, "
                         + juce::String (fresh.otherChanged) + " of " + juce::String (fresh.otherHeard)
                         + " elsewhere. The transitions' bars are taken in from the mix as it plays");
    }
}

void KoolaidProcessor::checkFreshDone()
{
    if (! fresh.on) return;
    const auto music = model.music;
    if (music == nullptr) { fresh = {}; return; }
    const double sr = music->sampleRate;
    for (const auto& tr : getTransitions())
    {
        const auto a = (juce::int64) std::llround (model.beatToSample (tr.zoneStart, sr));
        const auto b = (juce::int64) std::llround (model.beatToSample (juce::jmax (tr.endBeats(), tr.zoneEnd + 1.0), sr));
        if (b > a && km::spanOverlap (fresh.heard, a, b) < (juce::int64) (0.9 * (double) (b - a))) return;
    }
    km::diag::write ("#" + juce::String (instanceId) + " FOLLOW MIX: every transition has been heard since the song file was loaded ("
                     + juce::String (fresh.zoneChanged) + " of " + juce::String (fresh.zoneHeard) + " bar takes on them changed, "
                     + juce::String (fresh.otherChanged) + " of " + juce::String (fresh.otherHeard) + " elsewhere)");
    fresh = {};
}

void KoolaidProcessor::forgetUnconfirmed (juce::int64 from, juce::int64 to)
{
    for (auto it = unconfirmed.begin(); it != unconfirmed.end();)
        if (it->second.from < to && it->second.to > from) it = unconfirmed.erase (it);
        else ++it;
}

void KoolaidProcessor::requestRender()
{
    renderPending.store (true);
    renderThread->request (model, ++lastRequestId);
    requestedId.store (lastRequestId);
}

void KoolaidProcessor::modelChanged (bool markPresetDirty)
{
    if (markPresetDirty)
        settings.presetDirty = true;
    if (! restoring)
        recordUndo();

    assignUids (model.moves);
    const double clipBeats = model.clipLengthBeats();
    // a move on the IN side needs an IN part to work on: give it a bar
    if (model.inBeats < 0.25 && std::any_of (model.moves.begin(), model.moves.end(), [] (const Move& m) { return m.enabled && usesInPart (m); }))
        model.inBeats = model.beatsPerBar();
    if (clipBeats > 0)
        fitTransition (model.zoneStart, model.zoneEnd, model.inBeats, model.others, clipBeats);
    else
    {
        // no audio yet (or a damaged project): at least keep the zone finite and the right way round
        if (! std::isfinite (model.zoneStart) || model.zoneStart < 0.0) model.zoneStart = 0.0;
        if (! std::isfinite (model.zoneEnd) || model.zoneEnd > 1.0e6) model.zoneEnd = model.zoneStart + 16.0;
        model.zoneStart = juce::jmin (model.zoneStart, 1.0e6);
        model.zoneEnd = juce::jmax (model.zoneEnd, model.zoneStart + 0.25);
        if (! std::isfinite (model.inBeats) || model.inBeats < 0.0) model.inBeats = 0.0;
    }
    updatePlayRange();
    requestRender();
}

void KoolaidProcessor::updatePlayRange()
{
    const double sr = model.music != nullptr ? model.music->sampleRate : engineRate;
    const double spb = model.samplesPerBeat (sr);
    juce::int64 len = model.music != nullptr ? model.music->audio.getNumSamples() : 0;
    if (currentResult != nullptr && currentResult->source == model.music)
        len = juce::jmax<juce::int64> (len, currentResult->length);   // includes an after-drop tail
    const auto zs = (juce::int64) model.beatToSample (model.zoneStart, sr), ze = (juce::int64) model.beatToSample (model.zoneEnd, sr);
    const auto bar = (juce::int64) (model.beatsPerBar() * model.samplesPerBeatAt (model.zoneStart, sr));

    juce::int64 a = 0, b = len;
    switch (settings.playbackMode)
    {
        case PlaybackMode::PreDrop:  a = zs; b = ze; break;
        case PlaybackMode::FullClip: a = 0; b = len; break;
        case PlaybackMode::IntoDrop: a = juce::jmax<juce::int64> (0, zs - bar); b = juce::jmin (len, ze + 2 * bar); break;
        case PlaybackMode::Original: a = zs; b = ze; break;
    }
    if (b <= a) { a = 0; b = len; }
    rangeStart.store (a);
    rangeEnd.store (b);
    loopRange.store (settings.loop);
    playOriginal.store (settings.playbackMode == PlaybackMode::Original);
    replaceInput.store (settings.previewReplaces);
    playWhileRecording.store (settings.transitionsWhileRecording);
    clipStartBar.store (model.clipStartBar);
    firstBarNumber.store (model.firstBar);
    beatsPerBarAtomic.store (model.beatsPerBar());
    clipSamplesPerBeat.store (spb);
}

//==============================================================================
void KoolaidProcessor::setPlaying (bool shouldPlay)
{
    if (shouldPlay)
    {
        const auto p = playhead.load();
        if (p < rangeStart.load() || p >= rangeEnd.load())
            playhead.store (rangeStart.load());
    }
    playing.store (shouldPlay);
}

void KoolaidProcessor::jumpToStart() { playhead.store (rangeStart.load()); }

void KoolaidProcessor::jumpToDrop()
{
    const double sr = model.music != nullptr ? model.music->sampleRate : engineRate;
    const auto target = (juce::int64) model.beatToSample (model.zoneEnd - model.beatsPerBar(), sr);
    playhead.store (juce::jlimit (rangeStart.load(), juce::jmax (rangeStart.load(), rangeEnd.load() - 1), target));
}

bool KoolaidProcessor::playFrom (juce::int64 samplePos)
{
    bool switched = false;
    if ((samplePos < rangeStart.load() || samplePos >= rangeEnd.load()) && settings.playbackMode != PlaybackMode::FullClip)
    {
        settings.playbackMode = PlaybackMode::FullClip;
        updatePlayRange();
        switched = true;
    }
    seekTo (samplePos);
    return switched;
}

void KoolaidProcessor::seekTo (juce::int64 samplePos)
{
    playhead.store (juce::jmax<juce::int64> (0, samplePos));
}

void KoolaidProcessor::setSyncPreview (bool b)
{
    syncParam->setValueNotifyingHost (b ? 1.0f : 0.0f);
}

//==============================================================================
void KoolaidProcessor::armCapture (bool shouldArm)
{
    if (shouldArm)
    {
        if (captureArmed.load())
            return;
        {
            const juce::SpinLock::ScopedLockType sl (captureLock);
            captureBuffer.setSize (2, (int) (engineRate * 240.0));
            captureBuffer.clear();
        }
        captureWritten.store (0);
        captureDone.store (false);
        capturing.store (false);
        captureArmed.store (true);
    }
    else
    {
        captureArmed.store (false);
        if (! capturing.load() && ! captureDone.load())
        {
            const juce::SpinLock::ScopedLockType sl (captureLock);
            captureBuffer.setSize (0, 0);
        }
    }
}

void KoolaidProcessor::finishCapture()
{
    km::diag::Scope logged ("#" + juce::String (instanceId) + " finishing a capture");
    captureArmed.store (false);
    std::shared_ptr<SourceAudio> s;
    // the tempo while recording, with any tempo-track changes heard along the way
    const double bpb = hostNum.load() * 4.0 / juce::jmax (1, hostDen.load());
    double capBpm = captureBpm.load();
    std::vector<km::TempoChange> capChanges;
    if (model.tempoSync && tempoLearner.hasPass())
    {
        auto p = tempoLearner.current();
        const double startPpq = (captureStartBar.load() - firstBarNumber.load()) * bpb;
        p.from -= startPpq;
        p.to -= startPpq;
        for (auto& c : p.changes) c.beat -= startPpq;
        if (p.from <= 0.01)   // the stretch the capture was recorded in
            km::mergeTempoPass (capBpm, capChanges, p, 0.0);
    }
    {
        const juce::SpinLock::ScopedLockType sl (captureLock);
        int n = captureWritten.load();
        // end on a bar line
        const double bars = std::floor (km::tempoBeatAtSeconds (capBpm, capChanges, n / engineRate) / bpb + 1.0e-6);
        const int barEnd = (int) std::round (km::tempoSecondsAt (capBpm, capChanges, bars * bpb) * engineRate);
        if (bars >= 1.0 && barEnd < n)
            n = barEnd;
        if (n > (int) (engineRate * 0.5))
        {
            s = std::make_shared<SourceAudio>();
            s->sampleRate = engineRate;
            s->name = "Captured from bar " + juce::String (captureStartBar.load());
            s->audio.setSize (2, n);
            for (int ch = 0; ch < 2; ++ch)
                s->audio.copyFrom (ch, 0, captureBuffer, ch, 0, n);
        }
        captureBuffer.setSize (0, 0);
        captureWritten.store (0);
        capturing.store (false);
    }
    captureDone.store (false);

    // A song is loaded and the capture starts inside it: the bars captured go into it, in their
    // place, and everything else stays (the rest of the song, its parts, tempo map, start bar and
    // transitions). Only a capture from the song's start bar or before replaces the song.
    if (s != nullptr && settings.activeTab != 1 && model.music != nullptr && musicSource != nullptr
        && captureStartBar.load() > model.clipStartBar && std::abs (s->sampleRate - model.music->sampleRate) < 0.5)
    {
        const auto old = model.music;
        const double sr = old->sampleRate;
        const juce::int64 len = old->audio.getNumSamples();
        const auto at = (juce::int64) std::llround (model.beatToSample ((captureStartBar.load() - model.clipStartBar) * model.beatsPerBar(), sr));
        if (at >= 0 && at < len)
        {
            const int n = s->audio.getNumSamples();
            const juce::int64 newLen = juce::jmax (len, at + n);
            auto clip = std::make_shared<ClipData> (*old);   // (a copy: renders still playing keep the old one)
            if (clip->lineage == 0) clip->lineage = newClipLineage();
            clip->version = old->version + 1;
            if (newLen > len)
                clip->audio.setSize (clip->audio.getNumChannels(), (int) newLen, true, true);
            for (int ch = 0; ch < clip->audio.getNumChannels(); ++ch)
                clip->audio.copyFrom (ch, (int) at, s->audio, juce::jmin (ch, s->audio.getNumChannels() - 1), 0, n);
            clip->patches.push_back ({ clip->version, at, at + n });
            km::addSpan (clip->fromPlays, at, at + n);
            auto src = std::make_shared<SourceAudio>();   // the copy saved with the project
            src->name = musicSource->name;
            src->sampleRate = clip->sampleRate;
            src->audio.makeCopyOf (clip->audio);
            src->fromPlays = clip->fromPlays;
            musicSource = src;
            model.music = clip;
            const double bpbN = model.beatsPerBar();
            const int firstBar = model.clipStartBar + (int) std::floor (model.sampleToBeat ((double) at, sr) / bpbN + 1.0e-6);
            const int lastBar = model.clipStartBar + (int) std::floor ((model.sampleToBeat ((double) (at + n), sr) - 0.01) / bpbN);
            followStatus.lastUpdate = lastBar <= firstBar ? "bar " + juce::String (firstBar)
                                                          : "bars " + juce::String (firstBar) + "-" + juce::String (lastBar);
            followStatus.lastUpdateMs = juce::Time::getMillisecondCounter();
            km::diag::write ("#" + juce::String (instanceId) + " capture: put " + followStatus.lastUpdate
                             + " into the song (the rest of it, its parts, tempo and transitions kept"
                             + (newLen > len ? juce::String (", and the song is longer now") : juce::String()) + ")");
            modelChanged (false);
            return;
        }
    }

    if (s != nullptr)
    {
        if (model.tempoSync)
        {
            model.bpm = capBpm;
            model.tempoChanges = capChanges;
            model.tsNum = hostNum.load();
            model.tsDen = hostDen.load();
        }
        model.clipStartBar = juce::jmax (model.firstBar, captureStartBar.load());
        bool sameSong = false;   // captured from the same bar again: an updated mix of the same song
        if (settings.activeTab == 1)
        {
            drumSource = s;
        }
        else
        {
            sameSong = musicSource != nullptr && musicSource->name == s->name;
            // a song from Song Savant captured from its start: your real mix of it (its transitions stay)
            if (ssSong.active() && captureStartBar.load() == model.clipStartBar) sameSong = true;
            musicSource = s;
        }
        rebuildClips();
        if (settings.activeTab != 1)
            musicReplaced (sameSong);
        modelChanged (false);
        if (onModelReplaced) onModelReplaced();
    }
}

//==============================================================================
ClipPtr KoolaidProcessor::makeClip (const SourcePtr& src) const
{
    if (src == nullptr)
        return nullptr;
    auto clip = std::make_shared<ClipData>();
    clip->name = src->name;
    clip->sampleRate = engineRate;
    clip->lineage = newClipLineage();
    if (std::abs (src->sampleRate - engineRate) < 0.5)
    {
        clip->audio.makeCopyOf (src->audio);
        clip->fromPlays = src->fromPlays;
        return clip;
    }
    const double ratio = src->sampleRate / engineRate;
    const int inN = src->audio.getNumSamples();
    const int outN = (int) std::floor (inN / ratio);
    clip->audio.setSize (2, outN);
    std::vector<float> padded ((size_t) inN + 512, 0.0f);
    for (int ch = 0; ch < 2; ++ch)
    {
        std::copy (src->audio.getReadPointer (juce::jmin (ch, src->audio.getNumChannels() - 1)),
                   src->audio.getReadPointer (juce::jmin (ch, src->audio.getNumChannels() - 1)) + inN, padded.begin());
        juce::WindowedSincInterpolator interp;
        interp.process (ratio, padded.data(), clip->audio.getWritePointer (ch), outN);
    }
    clip->fromPlays = km::movedSpans (src->fromPlays, 0, outN, 1.0 / ratio);
    return clip;
}

void KoolaidProcessor::rebuildClips()
{
    model.music = makeClip (musicSource);
    model.drums = makeClip (drumSource);
    model.songB.clip = makeClip (sourceB);
    model.samples.clear();
    for (auto& [id, src] : sampleSources)
        model.samples[id] = makeClip (src);
}

void KoolaidProcessor::musicReplaced (bool sameSong)
{
    lastLineUpShift = 0;
    if (! sameSong && ! loadingSongSavant)
    {
        ssSong = {};
        model.knownHits = nullptr;
    }
    if (! sameSong)
    {
        tempoFixes.clear();
        resetSections();   // a new song: find its parts again
        setDefaultZone();
        return;
    }
    km::diag::write ("#" + juce::String (instanceId) + " same song loaded again: transitions and section map kept");
    // the section map you made stays (cut to the new length if the song got shorter)
    if (sectionsEdited)
    {
        auto keep = userSections;
        setSections (keep);
    }
    // every transition that still fits stays exactly where it was, the one you're editing too
    const double clipBeats = model.clipLengthBeats();
    model.others.erase (std::remove_if (model.others.begin(), model.others.end(),
                                        [clipBeats] (const Transition& t) { return t.endBeats() > clipBeats + 1.0e-3; }),
                        model.others.end());
    if (model.zoneEnd + model.inBeats > clipBeats + 1.0e-3 || model.zoneStart >= model.zoneEnd)
        setDefaultZone();
}

void KoolaidProcessor::setDefaultZone()
{
    const double clipBeats = model.clipLengthBeats();
    // other transitions stay where they are if they still fit the new audio
    model.others.erase (std::remove_if (model.others.begin(), model.others.end(),
                                        [clipBeats] (const Transition& t) { return t.endBeats() > clipBeats + 1.0e-3; }),
                        model.others.end());
    if (! model.others.empty() && model.zoneEnd <= clipBeats + 1.0e-3)
        return;
    const double bpb = model.beatsPerBar();
    double end = std::floor (clipBeats / bpb + 1.0e-3) * bpb;
    if (end <= 0) end = clipBeats;
    model.zoneEnd = end;
    model.zoneStart = juce::jmax (0.0, end - juce::jmin (4.0 * bpb, end));
    if (end - model.zoneStart < 0.25) model.zoneStart = 0.0;
}

SourcePtr KoolaidProcessor::readAudioFile (const juce::File& file, double maxSeconds, double minSeconds, juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr)
    {
        error = "Couldn't read " + file.getFileName() + " (supported: WAV, AIFF, FLAC, MP3, OGG).";
        return nullptr;
    }
    const auto maxLen = (juce::int64) (reader->sampleRate * maxSeconds);
    const int len = (int) juce::jmin (reader->lengthInSamples, maxLen);
    if (len < (int) (reader->sampleRate * minSeconds) || len <= 0)
    {
        error = "That file is too short.";
        return nullptr;
    }
    auto s = std::make_shared<SourceAudio>();
    s->sampleRate = reader->sampleRate;
    s->name = file.getFileNameWithoutExtension();
    s->audio.setSize (2, len);
    s->audio.clear();
    reader->read (&s->audio, 0, len, 0, true, reader->numChannels > 1);
    if (reader->numChannels == 1)
        s->audio.copyFrom (1, 0, s->audio, 0, 0, len);
    return s;
}

bool KoolaidProcessor::loadMoveSample (int uid, const juce::File& file, juce::String& error)
{
    Move* mv = nullptr;
    for (auto& m : model.moves) if (m.uid == uid) mv = &m;
    if (mv == nullptr || ! moveTakesSample (mv->type))
    {
        error = "Pick a Riser, Reverse Crash, Impact or Sub Boom move first.";
        return false;
    }
    auto s = readAudioFile (file, 30.0, 0.02, error);   // one-shots and risers: up to 30 seconds
    if (s == nullptr)
        return false;
    const auto id = juce::Uuid().toString();
    sampleSources[id] = s;
    model.samples[id] = makeClip (s);
    mv->sampleId = id;
    mv->sampleName = s->name;
    mv->samplePath = file.getFullPathName();
    modelChanged (true);
    return true;
}

void KoolaidProcessor::clearMoveSample (int uid)
{
    for (auto& m : model.moves)
        if (m.uid == uid)
        {
            m.sampleId = {};
            m.sampleName = {};
            m.samplePath = {};
        }
    modelChanged (true);
}

void KoolaidProcessor::restoreMissingSamples()
{
    // moves from a preset (or a project whose sample is gone) point at a file on disk
    std::vector<std::vector<Move>*> lists { &model.moves, &abSlots[0].moves, &abSlots[1].moves };
    for (auto& t : model.others) lists.push_back (&t.moves);
    for (auto* list : lists)
        for (auto& m : *list)
        {
            if (! m.hasSample() || sampleSources.count (m.sampleId) > 0 || m.samplePath.isEmpty()) continue;
            const juce::File f (m.samplePath);
            juce::String err;
            if (f.existsAsFile())
                if (auto s = readAudioFile (f, 30.0, 0.02, err))
                {
                    sampleSources[m.sampleId] = s;
                    model.samples[m.sampleId] = makeClip (s);
                }
        }
}

bool KoolaidProcessor::loadAudioFile (const juce::File& file, int slot, juce::String& error)
{
    km::diag::Scope logged ("#" + juce::String (instanceId) + " loading a song file (slot " + juce::String (slot) + ")");
    auto s = readAudioFile (file, 600.0, 0.25, error);
    if (s == nullptr)
        return false;

    if (slot == 1)
    {
        drumSource = s;
        model.drums = makeClip (drumSource);
    }
    else
    {
        const bool sameSong = musicSource != nullptr && musicSource->name == s->name;
        musicSource = s;
        model.music = makeClip (musicSource);
        musicReplaced (sameSong);
        playhead.store (0);
        fresh = {};
        fresh.on = true;   // (see FreshFile)
    }
    modelChanged (false);
    return true;
}

void KoolaidProcessor::clearSlot (int slot)
{
    if (slot == 1) { drumSource = nullptr; model.drums = nullptr; }
    else           { musicSource = nullptr; model.music = nullptr; playing.store (false); fresh = {}; ssSong = {}; model.knownHits = nullptr; }
    modelChanged (false);
}

void KoolaidProcessor::applyPreset (const Preset& p)
{
    model.moves = p.moves;
    for (auto& m : model.moves) m.uid = 0;
    restoreMissingSamples();
    settings.presetName = p.name;
    settings.presetDirty = false;
    modelChanged (false);
}

void KoolaidProcessor::roll()
{
    const auto a = getAnalysis();
    const bool drums = a != nullptr && (a->snare.found || a->hats.found);
    // locked moves survive the roll; the roll fills in around them
    std::vector<Move> kept;
    for (const auto& m : model.moves)
        if (m.locked) kept.push_back (m);

    auto fresh = rollMoves (rng, drums, settings.rollStyle);
    for (auto& m : fresh)
    {
        const bool taken = std::any_of (kept.begin(), kept.end(), [&] (const Move& k) { return k.type == m.type; });
        if (! taken) kept.push_back (m);
    }
    std::stable_sort (kept.begin(), kept.end(), [] (const Move& x, const Move& y)
                      { return canonicalOrder (x.type) < canonicalOrder (y.type); });
    model.moves = std::move (kept);

    const auto style = rollStyleNames()[juce::jlimit (0, rollStyleNames().size() - 1, settings.rollStyle)];
    settings.presetName = (settings.rollStyle > 0 ? style + " Roll #" : juce::String ("Roll #"))
                        + juce::String (1000 + rng.nextInt (9000));
    modelChanged (true);
}

//==============================================================================
juce::String KoolaidProcessor::exportRangeLabel (ExportRange r) const
{
    const double bpb = model.beatsPerBar();
    // Impact / Sub Boom can add a tail after the clip
    double clip = model.clipLengthBeats();
    if (currentResult != nullptr && currentResult->source == model.music && currentResult->samplesPerBeat > 0)
        clip = juce::jmax (clip, currentResult->beatOf ((double) currentResult->length));
    switch (r)
    {
        case ExportRange::FullClip:  return "FULL CLIP (" + formatLength (clip, bpb) + ")";
        case ExportRange::BuildZone: return "BUILD ZONE (" + formatLength (model.zoneEnd - model.zoneStart, bpb) + ")";
        case ExportRange::ZoneToEnd: return "ZONE + DROP (" + formatLength (clip - model.zoneStart, bpb) + ")";
        case ExportRange::FxLayer:   return "FX LAYER (" + formatLength (clip, bpb) + ")";
        case ExportRange::Stems:     return "STEMS: MUSIC + FX (" + formatLength (clip, bpb) + ")";
        case ExportRange::Transition:
        case ExportRange::TransitionStems:
        {
            double end = model.zoneEnd + model.inBeats;
            if (currentResult != nullptr && currentResult->source == model.music && currentResult->samplesPerBeat > 0)
                end = juce::jmax (end, currentResult->beatOf ((double) (currentResult->zoneEnd + currentResult->postLength)));
            end = std::ceil (end / bpb - 1.0e-6) * bpb;   // whole bars, so it lands on the grid
            return juce::String (r == ExportRange::Transition ? "THIS TRANSITION (" : "THIS TRANSITION: STEMS (")
                 + formatLength (end - model.zoneStart, bpb) + ")";
        }
    }
    return {};
}

juce::String KoolaidProcessor::exportLandingBar() const
{
    const bool fromZone = settings.exportRange == ExportRange::BuildZone || settings.exportRange == ExportRange::ZoneToEnd
                       || settings.exportRange == ExportRange::Transition || settings.exportRange == ExportRange::TransitionStems;
    return formatBarPosition (fromZone ? model.zoneStart : 0.0, model);
}

juce::Array<juce::File> KoolaidProcessor::exportAudio (juce::String& error)
{
    if (model.music == nullptr)
    {
        error = "Drag in some audio first.";
        return {};
    }
    auto analysis = renderThread->getLatestAnalysis();
    if (analysis == nullptr)
    {
        const auto& srcClip = model.drums != nullptr ? model.drums : model.music;
        auto a = std::make_shared<DrumAnalysis> (analyseDrums (srcClip->audio, srcClip->sampleRate, model.samplesPerBeat (srcClip->sampleRate),
                                                               model.beatsPerBar(), model.sensSnare, model.sens808, model.sensHats,
                                                               &model.tempoChanges));
        if (model.knownHits != nullptr)
            useKnownHits (*a, *model.knownHits, model, srcClip->sampleRate);
        a->key = detectKey (model.music->audio, model.music->sampleRate);
        a->sections = detectSections (model.music->audio, model.music->sampleRate, model.samplesPerBeat (model.music->sampleRate),
                                      model.beatsPerBar(), a.get(), &model.tempoChanges);
        analysis = a;
    }
    // Reuse the render already on screen when it's up to date (no second render, no wait)
    km::ResultPtr r = (! renderPending.load() && currentResult != nullptr && currentResult->requestId == lastRequestId
                       && currentResult->source == model.music)
                        ? currentResult : renderDrop (model, analysis, 0);
    const juce::int64 total = r->length;

    int a = 0, b = (int) total;
    switch (settings.exportRange)
    {
        case ExportRange::BuildZone: a = (int) r->zoneStart; b = (int) r->zoneEnd; break;
        case ExportRange::ZoneToEnd: a = (int) r->zoneStart; break;
        case ExportRange::Transition:
        case ExportRange::TransitionStems:
        {
            // OUT, IN and anything ringing on after the seam, rounded up to whole bars
            a = (int) r->zoneStart;
            const double bpbR = model.beatsPerBar();
            const double startBeat = r->beatOf ((double) r->zoneStart);
            const double endBeat = juce::jmax (r->beatOf ((double) r->zoneEnd) + model.inBeats,
                                               r->beatOf ((double) (r->zoneEnd + r->postLength)));
            // (a few samples of rounding mustn't add a whole extra bar)
            const double bars = std::ceil ((endBeat - startBeat) / bpbR - 1.0e-3);
            b = (int) juce::jmin ((double) total, std::round (r->sampleOf (startBeat + bars * bpbR)));
            break;
        }
        default: break;
    }
    if (b - a < 16)
    {
        error = "Nothing to export.";
        return {};
    }

    // Build Amount: blend each output from the untouched audio towards the full drop
    const float amount = buildParam->get() / 100.0f;
    using Layer = km::RenderResult::Layer;
    auto section = [&] (Layer layer)
    {
        auto out = r->copyOf (layer, a, b, tensionParam->get() / 100.0f);
        if (amount < 0.999f)
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < out.getNumSamples(); ++i)
                {
                    const juce::int64 p = a + i;
                    const auto& un = r->untouched();
                    const float o = (layer != Layer::fx && p < un.getNumSamples())
                                      ? un.getSample (juce::jmin (ch, un.getNumChannels() - 1), (int) p) : 0.0f;
                    out.setSample (ch, i, o + (out.getSample (ch, i) - o) * amount);
                }
        return out;
    };

    std::vector<std::pair<juce::String, juce::AudioBuffer<float>>> outputs;
    switch (settings.exportRange)
    {
        case ExportRange::FxLayer: outputs.push_back ({ "FX", section (Layer::fx) }); break;
        case ExportRange::Stems:
            outputs.push_back ({ "Stem Music", section (Layer::music) });
            outputs.push_back ({ "Stem FX", section (Layer::fx) });
            break;
        case ExportRange::Transition: outputs.push_back ({ "Transition", section (Layer::mix) }); break;
        case ExportRange::TransitionStems:
            outputs.push_back ({ "Transition Music", section (Layer::music) });
            outputs.push_back ({ "Transition FX", section (Layer::fx) });
            break;
        case ExportRange::FullClip:  outputs.push_back ({ "Full", section (Layer::mix) }); break;
        case ExportRange::BuildZone: outputs.push_back ({ "Zone", section (Layer::mix) }); break;
        case ExportRange::ZoneToEnd: outputs.push_back ({ "Drop", section (Layer::mix) }); break;
    }

    const bool aiff = settings.exportFormat == ExportFormat::Aiff24;
    const int bits = settings.exportFormat == ExportFormat::Wav16 ? 16 : (settings.exportFormat == ExportFormat::Wav32f ? 32 : 24);
    juce::Array<juce::File> files;
    for (auto& [label, buffer] : outputs)
    {
        const juce::String base = "Koolaid Man - " + settings.presetName + " - " + label + " - "
                                + juce::String (model.bpmAt (model.zoneEnd), 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + "bpm - bar "
                                + exportLandingBar().upToFirstOccurrenceOf (".", false, false);
        auto file = exportFolder().getNonexistentChildFile (juce::File::createLegalFileName (base), aiff ? ".aif" : ".wav", false);

        std::unique_ptr<juce::AudioFormat> format;
        if (aiff) format = std::make_unique<juce::AiffAudioFormat>();
        else      format = std::make_unique<juce::WavAudioFormat>();

        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        if (stream == nullptr)
        {
            error = "Couldn't write to " + file.getFullPathName();
            return files;
        }
        auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (r->sampleRate).withNumChannels (2).withBitsPerSample (bits)
                        .withSampleFormat (bits == 32 ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                                                      : juce::AudioFormatWriterOptions::SampleFormat::integral);
        auto writer = format->createWriterFor (stream, opts);
        if (writer == nullptr)
        {
            error = "Couldn't create the audio file.";
            file.deleteFile();
            return files;
        }
        if (bits == 16)
            km::ditherTo16Bit (buffer);   // TPDF dither with noise shaping instead of plain truncation
        writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
        writer.reset();
        files.add (file);
    }
    return files;
}

//==============================================================================
void KoolaidProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    km::diag::Scope logged ("#" + juce::String (instanceId) + " saving the project state");
    juce::ValueTree t ("KOOLAID");
    t.setProperty ("version", 1, nullptr);
    t.setProperty ("bpm", model.bpm, nullptr);
    {
        juce::StringArray tm;   // "beat:bpm" per tempo change
        for (const auto& c : model.tempoChanges) tm.add (juce::String (c.beat, 6) + ":" + juce::String (c.bpm, 6));
        t.setProperty ("tempoMap", tm.joinIntoString (";"), nullptr);
    }
    t.setProperty ("tempoSync", model.tempoSync, nullptr);
    t.setProperty ("tsNum", model.tsNum, nullptr);
    t.setProperty ("tsDen", model.tsDen, nullptr);
    t.setProperty ("clipStartBar", model.clipStartBar, nullptr);
    t.setProperty ("firstBar", model.firstBar, nullptr);
    t.setProperty ("zoneStart", model.zoneStart, nullptr);
    t.setProperty ("zoneEnd", model.zoneEnd, nullptr);
    t.setProperty ("sensSnare", model.sensSnare, nullptr);
    t.setProperty ("sens808", model.sens808, nullptr);
    t.setProperty ("sensHats", model.sensHats, nullptr);
    t.setProperty ("keyMode", model.keyMode, nullptr);

    t.setProperty ("presetName", settings.presetName, nullptr);
    t.setProperty ("presetDirty", settings.presetDirty, nullptr);
    t.setProperty ("playbackMode", (int) settings.playbackMode, nullptr);
    t.setProperty ("loop", settings.loop, nullptr);
    t.setProperty ("previewReplaces", settings.previewReplaces, nullptr);
    t.setProperty ("exportRange", (int) settings.exportRange, nullptr);
    t.setProperty ("exportFormat", (int) settings.exportFormat, nullptr);
    t.setProperty ("uiScale", settings.uiScale, nullptr);
    t.setProperty ("activeTab", settings.activeTab, nullptr);
    t.setProperty ("snap", settings.snap, nullptr);
    t.setProperty ("rollStyle", settings.rollStyle, nullptr);
    t.setProperty ("followMix", settings.followMix, nullptr);
    t.setProperty ("transitionsWhileRecording", settings.transitionsWhileRecording, nullptr);
    if (anchor.valid)
    {
        // where the song starts in the project, in the DAW's samples, heard from the DAW (see
        // lockAnchor). ("songAnchor" was found from the audio by 1.0.90, which a copy put in the
        // wrong place could fool: never read)
        t.setProperty ("dawAnchor", juce::String (anchor.at), nullptr);
        t.setProperty ("dawAnchorRate", anchor.rate, nullptr);
        t.setProperty ("dawAnchorOffset", anchor.offset, nullptr);
    }
    t.setProperty ("mixWobble", wobble.toText(), nullptr);
    t.setProperty ("mixWobbleLocked", wobbleLocked, nullptr);
    if (fresh.on)   // (a song file loaded, not every transition heard yet: see FreshFile)
    {
        t.setProperty ("freshHeard", km::spansToText (fresh.heard), nullptr);
        t.setProperty ("freshCounts", juce::String (fresh.zoneHeard) + ":" + juce::String (fresh.zoneChanged) + ":" + juce::String (fresh.otherHeard)
                                      + ":" + juce::String (fresh.otherChanged) + ":" + juce::String ((int) fresh.told), nullptr);
    }
    {
        juce::StringArray fx;   // "reported:fixed:bpm" per tempo change put right from the audio
        for (const auto& f : tempoFixes)
            fx.add (juce::String (f.reported, 6) + ":" + juce::String (f.fixed, 6) + ":" + juce::String (f.bpm, 6) + (f.exact ? ":1" : ""));
        t.setProperty ("tempoFixes", fx.joinIntoString (";"), nullptr);
    }
    t.setProperty ("previewLevel", outputParam->get(), nullptr);
    t.setProperty ("syncPreview", syncParam->get(), nullptr);
    t.setProperty ("buildAmount", buildParam->get(), nullptr);
    t.setProperty ("tensionAmount", tensionParam->get(), nullptr);
    {
        juce::StringArray kv, cc;
        for (int k = 0; k < LiveEngine::numKnobs; ++k)
        {
            kv.add (juce::String (liveKnobNow[(size_t) k].load(), 4));
            cc.add (juce::String (liveKnobCC[(size_t) k].load()));
        }
        t.setProperty ("liveKnobs", kv.joinIntoString (","), nullptr);
        t.setProperty ("liveKnobControllers", cc.joinIntoString (","), nullptr);
    }
    {
        auto tt = model.tension.toTree();
        juce::ValueTree tn ("TENSION");
        tn.appendChild (tt, nullptr);
        t.appendChild (tn, nullptr);
    }
    // TRANSITIONS: the edited one is stored like a single drop (older versions load just that)
    t.setProperty ("transitionId", model.transitionId, nullptr);
    t.setProperty ("kind", (int) model.kind, nullptr);
    t.setProperty ("inBeats", model.inBeats, nullptr);
    if (sourceB != nullptr)
    {
        const auto& b = model.songB;
        juce::ValueTree sb ("SONGB");
        sb.setProperty ("name", sourceB->name, nullptr);
        sb.setProperty ("flac", encodedAudio (sourceB), nullptr);
        sb.setProperty ("bpm", b.bpm, nullptr);
        sb.setProperty ("detectedBpm", detectedBpmB, nullptr);
        sb.setProperty ("semitones", b.semitones, nullptr);
        sb.setProperty ("autoGain", b.autoGain, nullptr);
        sb.setProperty ("gainDb", b.gainDb, nullptr);
        sb.setProperty ("startBeat", b.startBeat, nullptr);
        sb.setProperty ("blend", b.blend, nullptr);
        sb.setProperty ("atTransition", b.atTransition, nullptr);
        t.appendChild (sb, nullptr);
    }
    if (ssSong.active())
    {
        juce::ValueTree ss ("SONGSAVANT");
        ss.setProperty ("songId", ssSong.songId, nullptr);
        ss.setProperty ("name", ssSong.name, nullptr);
        ss.setProperty ("bpm", ssSong.bpm, nullptr);
        ss.setProperty ("timeSignature", juce::String (ssSong.tsNum) + "/" + juce::String (ssSong.tsDen), nullptr);
        ss.setProperty ("bars", ssSong.bars, nullptr);
        km::songsavant::Drops forMap;
        forMap.sections = ssSong.sections;
        ss.setProperty ("sections", juce::JSON::toString (juce::JSON::parse (km::songsavant::toText (forMap)).getProperty ("sections", {}), true), nullptr);
        if (model.knownHits != nullptr) ss.setProperty ("hits", model.knownHits->toText(), nullptr);
        t.appendChild (ss, nullptr);
        // saving the project keeps its plan for Song Savant's song too (here, and in the cloud when it's on)
        if (juce::MessageManager::existsAndIsCurrentThread()) saveSongSavantDrops();
        else dropsSaveWanted.store (true);
    }
    t.setProperty ("sectionsManual", sectionsManual, nullptr);
    if (sectionsEdited)
    {
        juce::ValueTree sc ("SECTIONS");
        for (auto& x : userSections)
        {
            juce::ValueTree c ("SECTION");
            c.setProperty ("start", x.start, nullptr);
            c.setProperty ("end", x.end, nullptr);
            c.setProperty ("label", (int) x.label, nullptr);
            if (x.name.isNotEmpty()) c.setProperty ("name", x.name, nullptr);
            c.setProperty ("energy", x.energyDb, nullptr);
            sc.appendChild (c, nullptr);
        }
        t.appendChild (sc, nullptr);
    }
    if (! model.others.empty())
    {
        juce::ValueTree tr ("TRANSITIONS");
        for (auto& o : model.others) tr.appendChild (o.toTree(), nullptr);
        t.appendChild (tr, nullptr);
    }
    t.setProperty ("abActive", abActive, nullptr);
    const int other = 1 - abActive;
    if (abUsed[other])
    {
        const auto& e = abSlots[other];
        juce::ValueTree ab ("ABSLOT");
        ab.setProperty ("zoneStart", e.zoneStart, nullptr);
        ab.setProperty ("zoneEnd", e.zoneEnd, nullptr);
        ab.setProperty ("sens808", e.sens808, nullptr);
        ab.setProperty ("sensHats", e.sensHats, nullptr);
        ab.setProperty ("presetName", e.presetName, nullptr);
        ab.setProperty ("presetDirty", e.presetDirty, nullptr);
        ab.setProperty ("kind", (int) e.kind, nullptr);
        ab.setProperty ("inBeats", e.inBeats, nullptr);
        ab.appendChild (movesToTree (e.moves), nullptr);
        t.appendChild (ab, nullptr);
    }

    t.appendChild (movesToTree (model.moves), nullptr);
    juce::ValueTree tmpl ("TEMPLATES");
    for (auto& m : model.templates)
        tmpl.appendChild (m.toTree(), nullptr);
    t.appendChild (tmpl, nullptr);

    for (auto [key, src] : { std::pair<const char*, SourcePtr> { "music", musicSource }, { "drums", drumSource } })
    {
        if (src == nullptr) continue;
        juce::ValueTree a ("AUDIO");
        a.setProperty ("slot", key, nullptr);
        a.setProperty ("name", src->name, nullptr);
        a.setProperty ("flac", encodedAudio (src), nullptr);
        if (! src->fromPlays.empty())
            a.setProperty ("fromPlays", km::spansToText (src->fromPlays), nullptr);
        t.appendChild (a, nullptr);
    }

    // your own samples that the moves (either A/B version, or a card) use
    {
        std::set<juce::String> used;
        for (auto& m : model.moves) if (m.hasSample()) used.insert (m.sampleId);
        for (auto& o : model.others) for (auto& m : o.moves) if (m.hasSample()) used.insert (m.sampleId);
        for (auto& m : model.templates) if (m.hasSample()) used.insert (m.sampleId);
        if (abUsed[1 - abActive])
            for (auto& m : abSlots[1 - abActive].moves) if (m.hasSample()) used.insert (m.sampleId);
        for (auto& id : used)
        {
            auto it = sampleSources.find (id);
            if (it == sampleSources.end() || it->second == nullptr) continue;
            juce::ValueTree a ("SAMPLE");
            a.setProperty ("id", id, nullptr);
            a.setProperty ("name", it->second->name, nullptr);
            a.setProperty ("flac", encodedAudio (it->second), nullptr);
            t.appendChild (a, nullptr);
        }
    }

    juce::MemoryOutputStream mos (destData, false);
    t.writeToStream (mos);
    logged.extra = ", " + juce::String ((juce::int64) destData.getSize() / 1024) + " KB";
}

void KoolaidProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    km::diag::Scope logged ("#" + juce::String (instanceId) + " loading the project state (" + juce::String (sizeInBytes / 1024) + " KB)");
    const auto t = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
    if (! t.hasType ("KOOLAID"))
        return;

    playing.store (false);
    // (a damaged project can hold anything: keep every number finite and in its range, or a
    // zero / huge tempo turns into an endless render or a gigantic stretch)
    auto num = [&t] (const char* name, double fallback, double lo, double hi)
    {
        const double v = t.getProperty (name, fallback);
        return std::isfinite (v) ? juce::jlimit (lo, hi, v) : fallback;
    };
    model.bpm = num ("bpm", model.bpm, 20.0, 400.0);
    model.tempoChanges.clear();
    for (const auto& item : juce::StringArray::fromTokens (t.getProperty ("tempoMap").toString(), ";", ""))
    {
        const double beat = item.upToFirstOccurrenceOf (":", false, false).getDoubleValue();
        const double v = item.fromFirstOccurrenceOf (":", false, false).getDoubleValue();
        if (std::isfinite (beat) && std::isfinite (v) && beat > 0.0 && beat < 1.0e6 && v >= 20.0 && v <= 400.0
            && (model.tempoChanges.empty() || beat > model.tempoChanges.back().beat))
            model.tempoChanges.push_back ({ beat, v });
    }
    model.tempoSync = t.getProperty ("tempoSync", model.tempoSync);
    model.tsNum = (int) num ("tsNum", model.tsNum, 1.0, 32.0);
    {
        int den = (int) num ("tsDen", model.tsDen, 1.0, 32.0);
        if (den != 1 && den != 2 && den != 4 && den != 8 && den != 16 && den != 32) den = 4;
        model.tsDen = den;
    }
    model.firstBar = (int) num ("firstBar", 1.0, -999.0, 999.0);
    model.clipStartBar = (int) num ("clipStartBar", model.clipStartBar, (double) model.firstBar, 100000.0);
    if (model.firstBar < 0)
    {
        // No DAW counts its bars from below 0: an older version moved the numbers back a bar with
        // each LINE IT UP it got wrong. The same place in the project, counted from 1 again.
        const int was = model.clipStartBar, wasFirst = model.firstBar;
        model.clipStartBar += 1 - model.firstBar;
        model.firstBar = 1;
        km::diag::write ("#" + juce::String (instanceId) + " bars were counted from " + juce::String (wasFirst)
                         + ": counted from 1 again, like the DAW (the song's start bar " + juce::String (was) + " is "
                         + juce::String (model.clipStartBar) + " now, the same place in the project)");
    }
    model.zoneStart = num ("zoneStart", model.zoneStart, 0.0, 1.0e6);
    model.zoneEnd = num ("zoneEnd", model.zoneEnd, 0.0, 1.0e6);
    model.sensSnare = (float) num ("sensSnare", model.sensSnare, 0.0, 1.0);
    model.sens808 = (float) num ("sens808", model.sens808, 0.0, 1.0);
    model.sensHats = (float) num ("sensHats", model.sensHats, 0.0, 1.0);
    model.keyMode = juce::jlimit (-2, 23, (int) t.getProperty ("keyMode", -1));

    settings.presetName = t.getProperty ("presetName", settings.presetName);
    settings.presetDirty = t.getProperty ("presetDirty", settings.presetDirty);
    settings.playbackMode = (PlaybackMode) juce::jlimit (0, 3, (int) t.getProperty ("playbackMode", 0));
    settings.loop = t.getProperty ("loop", settings.loop);
    settings.previewReplaces = t.getProperty ("previewReplaces", settings.previewReplaces);
    settings.exportRange = (ExportRange) juce::jlimit (0, numExportRanges - 1, (int) t.getProperty ("exportRange", 0));
    settings.exportFormat = (ExportFormat) juce::jlimit (0, 3, (int) t.getProperty ("exportFormat", 1));
    settings.uiScale = juce::jlimit (0.4f, 1.5f, (float) t.getProperty ("uiScale", settings.uiScale));
    settings.activeTab = juce::jlimit (0, 4, (int) t.getProperty ("activeTab", 0));
    settings.snap = juce::jlimit (0, 2, (int) t.getProperty ("snap", 1));
    settings.rollStyle = juce::jlimit (0, rollStyleNames().size() - 1, (int) t.getProperty ("rollStyle", 0));
    setFollowMix ((bool) t.getProperty ("followMix", false));
    settings.transitionsWhileRecording = t.getProperty ("transitionsWhileRecording", false);
    anchor = {};
    if (t.hasProperty ("dawAnchor"))
    {
        const auto at = t.getProperty ("dawAnchor").toString().getLargeIntValue();
        const double rate = t.getProperty ("dawAnchorRate", 0.0);
        const int offset = t.getProperty ("dawAnchorOffset", 0);
        if (rate > 0.0 && at >= 0 && at < (juce::int64) 1 << 40 && offset == model.clipStartBar - model.firstBar)
            anchor = { true, at, rate, offset };   // (checked against the sample rate when it plays)
    }
    publishAnchor();
    wobble.fromText (t.getProperty ("mixWobble").toString());
    wobbleLocked = t.getProperty ("mixWobbleLocked", false);
    fresh = {};
    if (t.hasProperty ("freshCounts"))
    {
        fresh.on = true;
        fresh.heard = km::spansFromText (t.getProperty ("freshHeard").toString());
        const auto c = juce::StringArray::fromTokens (t.getProperty ("freshCounts").toString(), ":", "");
        if (c.size() >= 5)
        {
            fresh.zoneHeard = c[0].getIntValue(); fresh.zoneChanged = c[1].getIntValue();
            fresh.otherHeard = c[2].getIntValue(); fresh.otherChanged = c[3].getIntValue();
            fresh.told = c[4].getIntValue() != 0;
        }
    }
    tempoFixes.clear();
    for (const auto& item : juce::StringArray::fromTokens (t.getProperty ("tempoFixes").toString(), ";", ""))
    {
        const auto parts = juce::StringArray::fromTokens (item, ":", "");
        if (parts.size() != 3 && parts.size() != 4) continue;
        const TempoFix f { parts[0].getDoubleValue(), parts[1].getDoubleValue(), parts[2].getDoubleValue(), parts.size() == 4 && parts[3] == "1" };
        if (std::isfinite (f.reported) && std::isfinite (f.fixed) && f.reported > 0.0 && f.fixed > 0.0
            && std::abs (f.reported - f.fixed) <= 16.0 && f.bpm >= 20.0 && f.bpm <= 400.0)
            tempoFixes.push_back (f);
    }
    lastLineUpShift = 0;
    *outputParam = (float) num ("previewLevel", 0.0, -24.0, 12.0);
    *syncParam = (bool) t.getProperty ("syncPreview", true);
    *buildParam = (float) num ("buildAmount", 100.0, 0.0, 100.0);
    *tensionParam = (float) num ("tensionAmount", 100.0, 0.0, 100.0);
    {
        const auto kv = juce::StringArray::fromTokens (t.getProperty ("liveKnobs").toString(), ",", "");
        const auto cc = juce::StringArray::fromTokens (t.getProperty ("liveKnobControllers").toString(), ",", "");
        for (int k = 0; k < LiveEngine::numKnobs; ++k)
        {
            const double v = k < kv.size() ? kv[k].getDoubleValue() : (double) LiveEngine::knobDefault (k);
            const float f = std::isfinite (v) ? (float) juce::jlimit (0.0, 1.0, v) : LiveEngine::knobDefault (k);
            *liveKnobParams[(size_t) k] = f;
            liveKnobNow[(size_t) k].store (f);
            const int c = k < cc.size() ? cc[k].getIntValue() : LiveEngine::defaultController (k);
            liveKnobCC[(size_t) k].store (c >= 0 && c < 128 ? c : -1);
        }
    }
    if (auto tn = t.getChildWithName ("TENSION"); tn.isValid() && tn.getNumChildren() > 0)
        model.tension = Move::fromTree (tn.getChild (0));

    model.moves = movesFromTree (t.getChildWithName ("MOVES"));
    model.transitionId = juce::jlimit (1, 1000000, (int) t.getProperty ("transitionId", 1));
    model.kind = (TransitionKind) juce::jlimit (0, numTransitionKinds - 1, (int) t.getProperty ("kind", 0));
    {
        const double in = t.getProperty ("inBeats", 0.0);
        model.inBeats = std::isfinite (in) ? juce::jlimit (0.0, 256.0, in) : 0.0;
    }
    sourceB = nullptr;
    model.songB = {};
    detectedBpmB = 0.0;
    keyB = {};
    if (auto sb = t.getChildWithName ("SONGB"); sb.isValid())
        if (auto* mb = sb.getProperty ("flac").getBinaryData())
            if (auto smp = decodeFlac (*mb, sb.getProperty ("name").toString()))
            {
                sourceB = smp;
                {
                    const juce::ScopedLock sl (flacLock);
                    flacCache.push_back ({ smp, *mb });
                }
                auto& b = model.songB;
                auto fin = [] (double v, double lo, double hi, double fallback) { return std::isfinite (v) ? juce::jlimit (lo, hi, v) : fallback; };
                b.bpm = fin (sb.getProperty ("bpm", 0.0), 0.0, 400.0, 0.0);
                if (b.bpm > 0.0 && b.bpm < 20.0) b.bpm = 0.0;
                detectedBpmB = fin (sb.getProperty ("detectedBpm", 0.0), 0.0, 400.0, 0.0);
                b.semitones = juce::jlimit (-12, 12, (int) sb.getProperty ("semitones", 0));
                b.autoGain = sb.getProperty ("autoGain", true);
                b.gainDb = (float) fin (sb.getProperty ("gainDb", 0.0), -24.0, 24.0, 0.0);
                b.startBeat = fin (sb.getProperty ("startBeat", 0.0), 0.0, 4096.0, 0.0);
                b.blend = juce::jlimit (0, 1, (int) sb.getProperty ("blend", 0));
                b.atTransition = juce::jlimit (0, 1000000, (int) sb.getProperty ("atTransition", 0));
            }
    ssSong = {};
    model.knownHits = nullptr;
    if (auto ss = t.getChildWithName ("SONGSAVANT"); ss.isValid())
    {
        // (read through the drop plan's reader: the same checks)
        juce::DynamicObject::Ptr o = new juce::DynamicObject();
        o->setProperty ("format", 1);
        o->setProperty ("songId", ss.getProperty ("songId").toString());
        o->setProperty ("name", ss.getProperty ("name").toString());
        o->setProperty ("bpm", (double) ss.getProperty ("bpm", 0.0));
        o->setProperty ("timeSignature", ss.getProperty ("timeSignature", "4/4").toString());
        o->setProperty ("bars", (int) ss.getProperty ("bars", 0));
        o->setProperty ("sections", juce::JSON::parse (ss.getProperty ("sections").toString()));
        if (auto d = km::songsavant::fromText (juce::JSON::toString (juce::var (o.get()))))
        {
            ssSong.songId = d->songId;
            ssSong.name = d->name;
            ssSong.bpm = d->bpm;
            ssSong.tsNum = d->tsNum;
            ssSong.tsDen = d->tsDen;
            ssSong.bars = d->bars;
            ssSong.sections = d->sections;
            model.knownHits = km::KnownHits::fromText (ss.getProperty ("hits").toString());
        }
    }
    userSections.clear();
    sectionsEdited = false;
    sectionsManual = t.getProperty ("sectionsManual", false);
    if (auto sc = t.getChildWithName ("SECTIONS"); sc.isValid())
    {
        for (auto c : sc)
            if (c.hasType ("SECTION") && userSections.size() < 512)
            {
                Section x;
                x.start = c.getProperty ("start", 0.0);
                x.end = c.getProperty ("end", 0.0);
                x.label = (SectionLabel) juce::jlimit (0, numSectionLabels - 1, (int) c.getProperty ("label", (int) SectionLabel::Part));
                x.name = c.getProperty ("name", juce::String()).toString().trim().substring (0, 32);
                x.energyDb = (float) c.getProperty ("energy", -100.0f);
                if (std::isfinite (x.start) && std::isfinite (x.end)) userSections.push_back (x);
            }
        sectionsEdited = ! userSections.empty();
    }
    model.others.clear();
    if (auto tr = t.getChildWithName ("TRANSITIONS"); tr.isValid())
        for (auto c : tr)
            if (c.hasType ("TRANSITION") && model.others.size() < 64)
            {
                auto o = Transition::fromTree (c);
                const bool clash = o.id == model.transitionId
                                || std::any_of (model.others.begin(), model.others.end(), [&] (const Transition& x) { return x.id == o.id; });
                if (clash)
                {
                    int maxId = model.transitionId;
                    for (auto& x : model.others) maxId = juce::jmax (maxId, x.id);
                    o.id = maxId + 1;
                }
                model.others.push_back (std::move (o));
            }
    if (auto tmpl = t.getChildWithName ("TEMPLATES"); tmpl.isValid())
        for (auto c : tmpl)
        {
            auto m = Move::fromTree (c);
            model.templates[(size_t) m.type] = m;
        }

    musicSource = nullptr;
    drumSource = nullptr;
    sampleSources.clear();
    for (auto c : t)
    {
        if (c.hasType ("SAMPLE"))
        {
            if (auto* mb = c.getProperty ("flac").getBinaryData())
                if (auto smp = decodeFlac (*mb, c.getProperty ("name").toString()))
                {
                    sampleSources[c.getProperty ("id").toString()] = smp;
                    const juce::ScopedLock sl (flacLock);
                    flacCache.push_back ({ smp, *mb });
                }
            continue;
        }
        if (! c.hasType ("AUDIO")) continue;
        if (auto* mb = c.getProperty ("flac").getBinaryData())
        {
            auto s = decodeFlac (*mb, c.getProperty ("name").toString());
            if (s != nullptr)
            {
                s->fromPlays = km::spansFromText (c.getProperty ("fromPlays").toString());
                // remember the FLAC we just read, so the next save doesn't encode it again
                const juce::ScopedLock sl (flacLock);
                flacCache.push_back ({ s, *mb });
            }
            if (c.getProperty ("slot").toString() == "drums") drumSource = s;
            else musicSource = s;
        }
    }
    // A/B: the active version is the model; the other one is stored separately
    abActive = juce::jlimit (0, 1, (int) t.getProperty ("abActive", 0));
    abUsed[0] = abUsed[1] = false;
    if (auto ab = t.getChildWithName ("ABSLOT"); ab.isValid())
    {
        auto& e = abSlots[1 - abActive];
        e.moves = movesFromTree (ab.getChildWithName ("MOVES"));
        e.templates = model.templates;
        auto abNum = [&ab] (const char* name, double fallback, double lo, double hi)
        {
            const double v = ab.getProperty (name, fallback);
            return std::isfinite (v) ? juce::jlimit (lo, hi, v) : fallback;
        };
        e.zoneStart = abNum ("zoneStart", model.zoneStart, 0.0, 1.0e6);
        e.zoneEnd = abNum ("zoneEnd", model.zoneEnd, 0.0, 1.0e6);
        e.sens808 = (float) abNum ("sens808", model.sens808, 0.0, 1.0);
        e.sensHats = (float) abNum ("sensHats", model.sensHats, 0.0, 1.0);
        e.presetName = ab.getProperty ("presetName", settings.presetName);
        e.presetDirty = ab.getProperty ("presetDirty", true);
        e.kind = (TransitionKind) juce::jlimit (0, numTransitionKinds - 1, (int) ab.getProperty ("kind", (int) model.kind));
        e.inBeats = abNum ("inBeats", model.inBeats, 0.0, 256.0);
        e.tension = model.tension;
        e.transitionId = model.transitionId;
        abUsed[1 - abActive] = true;
    }

    rebuildClips();
    if (model.songB.clip != nullptr)
        keyB = detectKey (model.songB.clip->audio, model.songB.clip->sampleRate);
    restoreMissingSamples();
    restoring = true;
    modelChanged (false);
    restoring = false;
    undoStack.clear();
    redoStack.clear();
    committed = captureEdit();
    lastEditTime = 0;
    if (onModelReplaced) onModelReplaced();
}

//==============================================================================
void KoolaidProcessor::setTension (float v, bool gestureStart, bool gestureEnd)
{
    if (gestureStart) tensionParam->beginChangeGesture();
    tensionParam->setValueNotifyingHost (tensionParam->convertTo0to1 (juce::jlimit (0.0f, 1.0f, v) * 100.0f));
    if (gestureEnd) tensionParam->endChangeGesture();
}

juce::MemoryBlock KoolaidProcessor::encodedAudio (const SourcePtr& src)
{
    const juce::ScopedLock sl (flacLock);
    // forget sources that are no longer loaded
    flacCache.erase (std::remove_if (flacCache.begin(), flacCache.end(),
                                     [this, &src] (const auto& e)
                                     {
                                         if (e.first == src || e.first == musicSource || e.first == drumSource || e.first == sourceB) return false;
                                         for (auto& kv : sampleSources) if (kv.second == e.first) return false;
                                         return true;
                                     }),
                     flacCache.end());
    for (auto& e : flacCache)
        if (e.first == src)
            return e.second;
    flacCache.push_back ({ src, encodeFlac (*src) });
    return flacCache.back().second;
}

//==============================================================================
bool EditState::sameEdit (const EditState& o) const
{
    if (moves.size() != o.moves.size() || zoneStart != o.zoneStart || zoneEnd != o.zoneEnd
        || sens808 != o.sens808 || sensHats != o.sensHats || ! (tension == o.tension)
        || kind != o.kind || inBeats != o.inBeats || transitionId != o.transitionId || ! (others == o.others))
        return false;
    for (size_t i = 0; i < moves.size(); ++i)
        if (! (moves[i] == o.moves[i])) return false;
    for (size_t i = 0; i < templates.size(); ++i)
        if (! (templates[i] == o.templates[i])) return false;
    return true;
}

EditState KoolaidProcessor::captureEdit() const
{
    EditState e;
    e.moves = model.moves;
    e.templates = model.templates;
    e.zoneStart = model.zoneStart;
    e.zoneEnd = model.zoneEnd;
    e.sens808 = model.sens808;
    e.sensHats = model.sensHats;
    e.tension = model.tension;
    e.presetName = settings.presetName;
    e.presetDirty = settings.presetDirty;
    e.kind = model.kind;
    e.inBeats = model.inBeats;
    e.transitionId = model.transitionId;
    e.others = model.others;
    return e;
}

void KoolaidProcessor::restoreEdit (const EditState& e, bool wholeSong)
{
    restoring = true;
    model.kind = e.kind;
    model.inBeats = e.inBeats;
    if (wholeSong)
    {
        model.transitionId = e.transitionId;
        model.others = e.others;
    }
    model.moves = e.moves;
    model.templates = e.templates;
    model.zoneStart = e.zoneStart;
    model.zoneEnd = e.zoneEnd;
    model.sens808 = e.sens808;
    model.sensHats = e.sensHats;
    model.tension = e.tension;
    settings.presetName = e.presetName;
    settings.presetDirty = e.presetDirty;
    modelChanged (false);
    committed = captureEdit();
    lastEditTime = 0;
    restoring = false;
}

void KoolaidProcessor::recordUndo()
{
    // One undo step per gesture: changes within 600 ms of each other are merged.
    const auto now = captureEdit();
    if (now.sameEdit (committed))
    {
        committed = now;   // e.g. only the preset name changed
        return;
    }
    const auto t = juce::Time::getMillisecondCounter();
    if (lastEditTime == 0 || t - lastEditTime > 600)
    {
        undoStack.push_back (committed);
        if (undoStack.size() > 100) undoStack.erase (undoStack.begin());
        redoStack.clear();
    }
    committed = now;
    lastEditTime = t;
}

void KoolaidProcessor::undo()
{
    if (undoStack.empty()) return;
    redoStack.push_back (captureEdit());
    const auto e = undoStack.back();
    undoStack.pop_back();
    restoreEdit (e);
}

void KoolaidProcessor::redo()
{
    if (redoStack.empty()) return;
    undoStack.push_back (captureEdit());
    const auto e = redoStack.back();
    redoStack.pop_back();
    restoreEdit (e);
}

void KoolaidProcessor::switchAB (int slot)
{
    slot = juce::jlimit (0, 1, slot);
    if (slot == abActive) return;
    abSlots[abActive] = captureEdit();
    abUsed[abActive] = true;
    if (! abUsed[slot])
    {
        abSlots[slot] = abSlots[abActive];   // first visit: start from a copy
        abUsed[slot] = true;
    }
    abActive = slot;
    restoreEdit (abSlots[slot], false);
}

void KoolaidProcessor::copyABToOther()
{
    abSlots[1 - abActive] = captureEdit();
    abUsed[1 - abActive] = true;
}

//============================================================================== transitions
Transition KoolaidProcessor::activeTransition() const
{
    Transition t;
    t.id = model.transitionId;
    t.kind = model.kind;
    t.zoneStart = model.zoneStart;
    t.zoneEnd = model.zoneEnd;
    t.inBeats = model.inBeats;
    t.moves = model.moves;
    t.tension = model.tension;
    t.presetName = settings.presetName;
    t.presetDirty = settings.presetDirty;
    return t;
}

std::vector<Transition> KoolaidProcessor::getTransitions() const
{
    auto all = model.others;
    all.push_back (activeTransition());
    std::stable_sort (all.begin(), all.end(), [] (const Transition& a, const Transition& b) { return a.zoneEnd < b.zoneEnd; });
    return all;
}

void KoolaidProcessor::loadTransition (const Transition& t)
{
    model.transitionId = t.id;
    model.kind = t.kind;
    model.zoneStart = t.zoneStart;
    model.zoneEnd = t.zoneEnd;
    model.inBeats = t.inBeats;
    model.moves = t.moves;
    for (auto& m : model.moves) m.uid = 0;
    model.tension = t.tension;
    settings.presetName = t.presetName;
    settings.presetDirty = t.presetDirty;
}

void KoolaidProcessor::selectTransition (int id)
{
    if (id == model.transitionId) return;
    auto it = std::find_if (model.others.begin(), model.others.end(), [id] (const Transition& t) { return t.id == id; });
    if (it == model.others.end()) return;
    const Transition next = *it;
    *it = activeTransition();   // the edited one goes back into the song
    loadTransition (next);
    abUsed[0] = abUsed[1] = false;   // A/B compares versions of one transition
    restoring = true;                // choosing what to edit isn't an edit
    modelChanged (false);
    restoring = false;
    committed = captureEdit();
    if (onModelReplaced) onModelReplaced();
}

int KoolaidProcessor::addTransition (double seam, TransitionKind kind)
{
    const double clipBeats = model.clipLengthBeats();
    if (clipBeats <= 0.0) return 0;
    auto all = getTransitions();
    // the free gap around the seam
    double lo = 0.0, hi = clipBeats;
    for (auto& t : all)
    {
        if (seam > t.zoneStart - 1.0e-6 && seam < t.endBeats() + 1.0e-6)
            return 0;   // inside an existing transition
        if (t.endBeats() <= seam) lo = juce::jmax (lo, t.endBeats());
        else                      hi = juce::jmin (hi, t.zoneStart);
    }
    if (seam - lo < 0.25) return 0;
    const double bpb = model.beatsPerBar();
    Transition t;
    for (auto& x : all) t.id = juce::jmax (t.id, juce::jmin (x.id, 1000000) + 1);
    t.kind = kind;
    t.zoneEnd = seam;
    t.zoneStart = juce::jmax (lo, seam - defaultOutBeats (kind, bpb));
    t.inBeats = juce::jmin (hi - seam, defaultInBeats (kind, bpb));
    t.moves = defaultTransitionMoves (kind);
    t.tension = model.tension;
    t.presetName = kind == TransitionKind::Up ? "Big Drop Energy" : (kind == TransitionKind::Down ? "Break Out" : "Quick Switch");
    t.presetDirty = true;

    model.others.push_back (activeTransition());
    loadTransition (t);
    abUsed[0] = abUsed[1] = false;
    lastEditTime = 0;   // its own undo step (never merged with the edit before)
    modelChanged (false);   // an undoable edit
    if (onModelReplaced) onModelReplaced();
    return t.id;
}

void KoolaidProcessor::removeTransition (int id)
{
    if (model.others.empty()) return;
    if (id == model.transitionId)
    {
        // edit the nearest remaining one instead
        auto best = model.others.begin();
        for (auto it = model.others.begin(); it != model.others.end(); ++it)
            if (std::abs (it->zoneEnd - model.zoneEnd) < std::abs (best->zoneEnd - model.zoneEnd)) best = it;
        const Transition next = *best;
        model.others.erase (best);
        loadTransition (next);
        abUsed[0] = abUsed[1] = false;
    }
    else
    {
        model.others.erase (std::remove_if (model.others.begin(), model.others.end(), [id] (const Transition& t) { return t.id == id; }),
                            model.others.end());
    }
    lastEditTime = 0;   // its own undo step (never merged with the edit before)
    modelChanged (false);
    if (onModelReplaced) onModelReplaced();
}

void KoolaidProcessor::applyTransitionTemplate (const TransitionTemplate& t)
{
    const double bpb = model.beatsPerBar();
    model.kind = t.kind;
    model.moves = t.moves;
    for (auto& m : model.moves) m.uid = 0;
    model.zoneStart = model.zoneEnd - t.outBars * bpb;
    model.inBeats = t.inBars * bpb;
    restoreMissingSamples();
    settings.presetName = t.name;
    settings.presetDirty = false;
    lastEditTime = 0;   // its own undo step (never merged with the edit before)
    modelChanged (false);
}

std::pair<int, int> KoolaidProcessor::sectionsAround (double seam) const
{
    const auto secs = getSections();
    for (int i = 1; i < (int) secs.size(); ++i)
        if (std::abs (secs[(size_t) i].start - seam) < 1.0)
            return { i - 1, i };
    return { -1, -1 };
}

int KoolaidProcessor::copyTransitionTo (const std::vector<int>& ids, const std::vector<double>& newSeams)
{
    const double clipBeats = model.clipLengthBeats();
    if (clipBeats <= 0.0) return 0;
    const Transition src = activeTransition();
    const double outBeats = src.zoneEnd - src.zoneStart;
    auto copyOnto = [&] (Transition& t)
    {
        t.kind = src.kind;
        t.moves = src.moves;
        t.tension = src.tension;
        t.presetName = src.presetName;
        t.presetDirty = src.presetDirty;
        t.zoneStart = t.zoneEnd - outBeats;   // the same lengths, on its own seam
        t.inBeats = src.inBeats;
    };
    std::vector<int> targets;
    for (auto& t : model.others)
        if (t.id != src.id && std::find (ids.begin(), ids.end(), t.id) != ids.end())
        {
            copyOnto (t);
            targets.push_back (t.id);
        }
    // new transitions on the section lines that have none
    int nextId = model.transitionId;
    for (auto& o : model.others) nextId = juce::jmax (nextId, juce::jmin (o.id, 1000000));
    for (double seam : newSeams)
    {
        if (! (seam > 0.25 && seam < clipBeats)) continue;
        const auto all = getTransitions();
        const bool taken = std::any_of (all.begin(), all.end(), [seam] (const Transition& t)
                                        { return seam > t.zoneStart - 1.0e-6 && seam < t.endBeats() + 1.0e-6; });
        if (taken) continue;
        Transition t;
        t.id = ++nextId;
        t.zoneEnd = seam;
        copyOnto (t);
        model.others.push_back (t);
        targets.push_back (t.id);
    }
    const int changed = (int) targets.size();
    if (changed == 0) return 0;
    // fit each one into its room, in time order, against everything else in the song
    std::vector<size_t> order (model.others.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort (order.begin(), order.end(), [this] (size_t a, size_t b) { return model.others[a].zoneEnd < model.others[b].zoneEnd; });
    for (auto i : order)
    {
        auto& t = model.others[i];
        if (std::find (targets.begin(), targets.end(), t.id) == targets.end()) continue;
        std::vector<Transition> rest;
        rest.push_back (src);
        for (size_t j = 0; j < model.others.size(); ++j)
            if (j != i) rest.push_back (model.others[j]);
        fitTransition (t.zoneStart, t.zoneEnd, t.inBeats, rest, clipBeats);
    }
    restoreMissingSamples();
    lastEditTime = 0;   // one undo step
    modelChanged (false);
    if (onModelReplaced) onModelReplaced();
    return changed;
}

void KoolaidProcessor::varyTransition()
{
    model.moves = varyMoves (model.moves, rng);
    settings.presetDirty = true;
    if (! settings.presetName.endsWith (" (Variation)"))
        settings.presetName = settings.presetName.upToLastOccurrenceOf (" *", false, false) + " (Variation)";
    lastEditTime = 0;   // its own undo step (never merged with the edit before)
    modelChanged (true);
}

void KoolaidProcessor::setTransitionKind (TransitionKind k, bool withStack)
{
    if (k == model.kind && ! withStack) return;
    model.kind = k;
    if (withStack)
    {
        const double bpb = model.beatsPerBar();
        model.moves = defaultTransitionMoves (k);
        model.zoneStart = model.zoneEnd - defaultOutBeats (k, bpb);
        model.inBeats = defaultInBeats (k, bpb);
    }
    lastEditTime = 0;   // its own undo step (never merged with the edit before)
    modelChanged (true);
}

std::vector<Section> KoolaidProcessor::getSections() const
{
    if (sectionsEdited && ! userSections.empty())
    {
        // your map always covers the whole song: the song can get longer in beats after you
        // edited it (a new tempo from SYNC, a longer mix loaded again). The last part runs to
        // the end; parts that now start past the end are left out.
        const double clipBeats = model.clipLengthBeats();
        if (clipBeats <= 0.0) return userSections;
        std::vector<Section> s;
        for (const auto& x : userSections)
            if (s.empty() || x.start < clipBeats - 1.0)
                s.push_back (x);
        for (size_t i = 0; i < s.size(); ++i)
            s[i].end = i + 1 < s.size() ? s[i + 1].start : clipBeats;
        return s;
    }
    if (sectionsManual)
    {
        // a manual map starts as one part: you draw the lines
        const double clipBeats = model.clipLengthBeats();
        if (clipBeats <= 0.0) return {};
        Section whole;
        whole.start = 0.0;
        whole.end = clipBeats;
        whole.label = SectionLabel::Part;
        return { whole };
    }
    if (auto a = getAnalysis(); a != nullptr && currentResult != nullptr && currentResult->source == model.music)
        return a->sections;
    return {};
}

void KoolaidProcessor::setSectionsManual (bool manual, bool startFromAutoMap)
{
    if (manual)
    {
        std::vector<Section> start;
        if (startFromAutoMap)
            if (auto a = getAnalysis(); a != nullptr && currentResult != nullptr && currentResult->source == model.music)
                start = a->sections;
        sectionsManual = true;
        resetSections();
        if (! start.empty()) setSections (start);
    }
    else
    {
        sectionsManual = false;
        resetSections();   // back to what the audio says
    }
}

void KoolaidProcessor::setSections (std::vector<Section> s)
{
    const double clipBeats = model.clipLengthBeats();
    std::sort (s.begin(), s.end(), [] (const Section& a, const Section& b) { return a.start < b.start; });
    // contiguous, inside the clip, at least a beat long
    std::vector<Section> clean;
    for (auto& x : s)
    {
        if (! std::isfinite (x.start) || ! std::isfinite (x.end)) continue;
        x.start = juce::jlimit (0.0, clipBeats, x.start);
        if (! clean.empty() && (x.start - clean.back().start < 1.0 || clipBeats - x.start < 1.0)) continue;
        clean.push_back (x);
    }
    for (size_t i = 0; i < clean.size(); ++i)
        clean[i].end = i + 1 < clean.size() ? clean[i + 1].start : clipBeats;
    if (! clean.empty()) clean.front().start = 0.0;
    userSections = clean;
    sectionsEdited = ! clean.empty();
}

void KoolaidProcessor::resetSections()
{
    userSections.clear();
    sectionsEdited = false;
}

bool KoolaidProcessor::loadSongB (const juce::File& file, juce::String& error)
{
    km::diag::Scope logged ("#" + juce::String (instanceId) + " loading Song B");
    auto s = readAudioFile (file, 600.0, 2.0, error);
    if (s == nullptr) return false;
    sourceB = s;
    model.songB.clip = makeClip (sourceB);
    const auto& c = *model.songB.clip;
    detectedBpmB = estimateTempo (c.audio, c.sampleRate);
    keyB = detectKey (c.audio, c.sampleRate);
    // the octave (x1/2, x1, x2) nearest the song's tempo, as a DJ would match it
    double bpmB = detectedBpmB > 1.0 ? detectedBpmB : model.bpm;
    for (double c : { detectedBpmB * 0.5, detectedBpmB * 2.0 })
        if (c > 1.0 && std::abs (std::log (c / model.bpm)) < std::abs (std::log (bpmB / model.bpm))) bpmB = c;
    model.songB.bpm = bpmB;
    model.songB.semitones = 0;
    model.songB.startBeat = 0.0;
    model.songB.atTransition = model.transitionId;   // the edited transition switches into it
    lastEditTime = 0;
    modelChanged (false);
    return true;
}

void KoolaidProcessor::clearSongB()
{
    sourceB = nullptr;
    model.songB = {};
    detectedBpmB = 0.0;
    keyB = {};
    modelChanged (false);
}

int KoolaidProcessor::songBKeyMatch() const
{
    const auto a = getAnalysis();
    const auto keyA = model.effectiveKey (a != nullptr ? a->key : KeyInfo {});
    if (! keyA.found || ! keyB.found) return 0;
    // compare relative majors, so A minor and C major count as the same key
    const int ta = (keyA.tonic + (keyA.minor ? 3 : 0)) % 12, tb = (keyB.tonic + (keyB.minor ? 3 : 0)) % 12;
    int d = ((ta - tb) % 12 + 12) % 12;
    if (d > 5) d -= 12;
    return d;
}

int KoolaidProcessor::addTransitionAtSection (int i)
{
    const auto secs = getSections();
    if (i <= 0 || i >= (int) secs.size()) return 0;
    return addTransition (secs[(size_t) i].start, suggestTransitionKind (secs[(size_t) i - 1], secs[(size_t) i]));
}

//============================================================================== SONG SAVANT
bool KoolaidProcessor::songSavantOffered() const
{
    if (ssSong.active()) return true;
    // (the screen asks on every repaint: the files are looked at every few seconds at most)
    const auto now = juce::Time::getMillisecondCounter();
    if (offeredAt == 0 || now - offeredAt > 3000)
    {
        offered = km::songsavant::isInstalled() || dropStore->any();
        offeredAt = juce::jmax<juce::uint32> (1, now);
    }
    return offered;
}

void KoolaidProcessor::startFresh()
{
    undoStack.clear();
    redoStack.clear();
    abUsed[0] = abUsed[1] = false;
    lastEditTime = 0;
    restoring = true;   // (a new song isn't an edit of the old one)
    modelChanged (false);
    restoring = false;
    committed = captureEdit();
    if (onModelReplaced) onModelReplaced();
}

juce::String KoolaidProcessor::startSongSavantSong (const km::songsavant::Song& song, bool withDrums)
{
    juce::String err;
    const juce::ScopedValueSetter<bool> loading (loadingSongSavant, true);
    if (! loadAudioFile (song.songFile(), 0, err)) return err;
    if (withDrums && song.drumsFile().existsAsFile())
    {
        if (! loadAudioFile (song.drumsFile(), 1, err)) return err;
    }
    else if (drumSource != nullptr)
    {
        drumSource = nullptr;   // (at home your mix brings the real drums; the map says where they hit)
        model.drums = nullptr;
    }
    useSongSavantMap (song);
    return {};
}

void KoolaidProcessor::useSongSavantMap (const km::songsavant::Song& song)
{
    const juce::ScopedValueSetter<bool> loading (loadingSongSavant, true);
    // the song's tempo and bars, from bar 1
    model.bpm = song.bpm;
    model.tempoChanges.clear();
    tempoFixes.clear();
    model.tsNum = song.tsNum;
    model.tsDen = song.tsDen;
    if (model.clipStartBar != 1)
    {
        model.clipStartBar = juce::jmax (model.firstBar, 1);
        forgetAnchor ("a song from Song Savant starts at bar 1");
    }
    noteTempoEdit ("a song from Song Savant: " + juce::String (song.bpm, 2) + " BPM, " + juce::String (song.tsNum) + "/" + juce::String (song.tsDen));
    model.knownHits = km::songsavant::hitsOf (song);
    // its sections, as Song Savant has them
    sectionsManual = true;
    setSections (km::songsavant::sectionsOf (song));
    ssSong.songId = song.songId;
    ssSong.name = song.name;
    ssSong.bpm = song.bpm;
    ssSong.tsNum = song.tsNum;
    ssSong.tsDen = song.tsDen;
    ssSong.bars = song.bars;
    ssSong.sections = song.sections;
    offeredAt = 0;
}

juce::String KoolaidProcessor::syncToSongSavant (const km::songsavant::Song& song)
{
    km::diag::Scope logged ("#" + juce::String (instanceId) + " SYNC TO SONG SAVANT");
    if (auto err = startSongSavantSong (song, true); err.isNotEmpty()) return err;
    // a transition at every section change, already the right way
    const auto ts = km::songsavant::transitionsFor (song);
    model.others.clear();
    if (! ts.empty())
    {
        loadTransition (ts.front());
        model.others.assign (ts.begin() + 1, ts.end());
    }
    else
    {
        setDefaultZone();
    }
    if (model.songB.atTransition != 0) model.songB.atTransition = model.transitionId;
    startFresh();
    logged.extra = ": " + juce::String ((int) ts.size()) + " transition(s), " + juce::String ((int) song.sections.size()) + " section(s)";
    return {};
}

km::songsavant::Drops KoolaidProcessor::currentDrops() const
{
    km::songsavant::Drops d;
    d.songId = ssSong.songId;
    d.name = ssSong.name;
    d.bpm = ssSong.bpm;
    d.tsNum = ssSong.tsNum;
    d.tsDen = ssSong.tsDen;
    d.bars = ssSong.bars;
    d.lengthBeats = model.clipLengthBeats();
    d.sections = ssSong.sections;
    const auto secs = getSections();
    const double bpb = model.beatsPerBar();
    int i = 0;
    for (const auto& t : getTransitions())
    {
        if (t.id == model.transitionId) d.edited = i;
        d.transitions.push_back ({ km::songsavant::anchorFor (t.zoneEnd, secs, bpb), t });
        ++i;
    }
    return d;
}

void KoolaidProcessor::saveSongSavantDrops()
{
    if (! ssSong.active() || model.music == nullptr) return;
    dropStore->put (currentDrops());
    offeredAt = 0;
}

juce::String KoolaidProcessor::loadSongSavantDrops (const juce::String& songId, bool& ok)
{
    km::diag::Scope logged ("#" + juce::String (instanceId) + " LOAD MY SONG SAVANT DROPS");
    ok = false;
    auto plan = dropStore->get (songId);
    if (! plan.has_value() || plan->transitions.empty())
        return "There are no drops saved for that song.";
    auto& d = *plan;
    juce::StringArray notConnected;
    const int samplesMissing = km::songsavant::findSamples (d, &notConnected);

    // Song Savant's current map of the song (an added verse moves the transitions after it). A song already here
    // for it (your mix, taken in by FOLLOW MY MIX) stays; otherwise Song Savant's sketch of it is the stand-in.
    const bool keepAudio = model.music != nullptr && ssSong.songId == d.songId;
    km::songsavant::Song song;
    if (auto here = km::songsavant::findSong (d.songId))
    {
        song = *here;
        if (keepAudio) useSongSavantMap (song);
        else if (auto err = startSongSavantSong (song, false); err.isNotEmpty()) return err;
    }
    else if (model.music != nullptr)
    {
        // Song Savant hasn't written it on this computer: the map it was made on, on the song loaded now
        song.songId = d.songId;
        song.name = d.name;
        song.bpm = d.bpm;
        song.tsNum = d.tsNum;
        song.tsDen = d.tsDen;
        song.bars = d.bars;
        song.sections = d.sections;
        const auto hits = model.knownHits;
        useSongSavantMap (song);
        model.knownHits = hits;   // (the saved plan has no hits: the ones the song had, if any)
    }
    else
    {
        return "Song Savant hasn't put \"" + d.name + "\" on this computer yet. Open Song Savant (with the cloud on, the song "
               "comes down by itself) and save it once, then try again.";
    }

    // each transition on its section change
    const auto secs = getSections();
    const double bpb = model.beatsPerBar(), songBeats = model.clipLengthBeats();
    struct Item { km::Transition t; bool edited = false; };
    std::vector<Item> placed;
    int byBar = 0, lost = 0;
    for (size_t i = 0; i < d.transitions.size(); ++i)
    {
        bool viaBar = false;
        const auto seam = km::songsavant::place (d.transitions[i].anchor, secs, bpb, songBeats, &viaBar);
        if (! seam.has_value()) { ++lost; continue; }
        auto t = d.transitions[i].transition;
        const double shift = *seam - t.zoneEnd;
        t.zoneStart = juce::jmax (0.0, t.zoneStart + shift);
        t.zoneEnd = *seam;
        if (viaBar) ++byBar;
        placed.push_back ({ t, (int) i == d.edited });
    }
    std::sort (placed.begin(), placed.end(), [] (const Item& a, const Item& b) { return a.t.zoneEnd < b.t.zoneEnd; });
    std::vector<Item> kept;
    for (auto& p : placed)
    {
        if (! kept.empty())
        {
            const double prevEnd = kept.back().t.endBeats();
            if (p.t.zoneEnd - prevEnd < 0.25) { ++lost; continue; }   // (two on one spot: the first stays)
            p.t.zoneStart = juce::jmax (p.t.zoneStart, prevEnd);
            kept.back().t.inBeats = juce::jmin (kept.back().t.inBeats, juce::jmax (0.0, p.t.zoneStart - kept.back().t.zoneEnd));
        }
        p.t.inBeats = juce::jmin (p.t.inBeats, juce::jmax (0.0, songBeats - p.t.zoneEnd));
        kept.push_back (p);
    }
    if (kept.empty()) return "None of the drops saved for \"" + d.name + "\" fit the song as it is now.";
    int id = 0;
    size_t editedAt = 0;
    for (size_t i = 0; i < kept.size(); ++i)
    {
        kept[i].t.id = ++id;
        if (kept[i].edited) editedAt = i;
    }
    model.others.clear();
    for (size_t i = 0; i < kept.size(); ++i)
        if (i != editedAt) model.others.push_back (kept[i].t);
    loadTransition (kept[editedAt].t);
    model.songB.atTransition = 0;
    restoreMissingSamples();   // your own sounds, where they are on this computer
    startFresh();
    if (! settings.followMix) setFollowMix (true);

    juce::String msg;
    msg << "Loaded " << (int) kept.size() << (kept.size() == 1 ? " transition" : " transitions") << " for \"" << d.name << "\". "
        << "FOLLOW MY MIX is on: play the song once to hear your real sounds, then once more.";
    if (byBar > 0)
        msg << "\n" << byBar << (byBar == 1 ? " was" : " were") << " put on the same bar as before (the section change it was on isn't in the song now).";
    if (lost > 0)
        msg << "\n" << lost << " didn't" << " fit the song as it is now and " << (lost == 1 ? "was" : "were") << " left out.";
    if (std::abs (song.bpm - d.bpm) > 0.01)
        msg << "\nThe song's tempo changed in Song Savant since (" << juce::String (d.bpm, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".")
            << " to " << juce::String (song.bpm, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") << " BPM).";
    if (samplesMissing > 0)
        msg << "\nYour own " << (samplesMissing == 1 ? "sound isn't" : "sounds aren't") << " here"
            << (notConnected.isEmpty() ? juce::String() : " (" + notConnected.joinIntoString (", ") + " not connected)")
            << ": the built-in " << (samplesMissing == 1 ? "sound plays" : "sounds play") << " instead.";
    logged.extra = ": " + juce::String ((int) kept.size()) + " placed (" + juce::String (byBar) + " by bar, " + juce::String (lost) + " left out)";
    ok = true;
    return msg;
}

juce::StringArray KoolaidProcessor::songSavantWarnings (bool shortForm) const
{
    juce::StringArray w;
    if (! ssSong.active()) return w;
    auto bpmText = [] (double b) { return juce::String (b, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); };
    if (hostHasTempo.load() && std::abs (hostBpm.load() - ssSong.bpm) > 0.05)
        w.add (shortForm ? "SET CUBASE'S TEMPO TO " + bpmText (ssSong.bpm) + " BPM" :"Cubase's tempo is " + bpmText (hostBpm.load()) + " BPM, but \"" + ssSong.name + "\" is " + bpmText (ssSong.bpm)
               + " BPM in Song Savant. Set Cubase's tempo to " + bpmText (ssSong.bpm) + ", or the transitions land in the wrong places.");
    if (model.clipStartBar != 1)
        w.add (shortForm ? juce::String ("PUT THE SONG AT BAR 1 IN CUBASE") :"\"" + ssSong.name + "\" should start at bar 1 in Cubase, but here it starts at bar " + juce::String (model.clipStartBar)
               + ". Put your Song Savant parts at bar 1.");
    return w;
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new KoolaidProcessor();
}
