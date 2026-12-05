#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "dsp/DspUtil.h"

namespace ttmix
{
namespace
{
constexpr double wetFadeMs = 12.0;
constexpr float linkFloorDb = -100.0f;
} // namespace

TTMixProcessor::TTMixProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, &undoManager, "TTMixState", createParameterLayout()),
      presets (*this)
{
    pBypass = apvts.getRawParameterValue (ids::bypass);
    pInGain = apvts.getRawParameterValue (ids::inGain);
    pOutGain = apvts.getRawParameterValue (ids::outGain);
    pPhase = apvts.getRawParameterValue (ids::phaseInvert);
    pMono = apvts.getRawParameterValue (ids::mono);
    pRole = apvts.getRawParameterValue (ids::role);
    pInstrument = apvts.getRawParameterValue (ids::instrument);
    pGenre = apvts.getRawParameterValue (ids::genre);

    const auto& infos = modules();
    slots.resize (infos.size());
    for (size_t m = 0; m < infos.size(); ++m)
    {
        auto& slot = slots[m];
        slot.dsp = infos[m].create();
        slot.on = apvts.getRawParameterValue (infos[m].onId);
        for (const auto& spec : infos[m].params)
            slot.refs.push_back (apvts.getRawParameterValue (spec.id));
        slot.values.resize (slot.refs.size(), 0.0f);
        jassert (slot.on != nullptr);
    }

    hubSlot = InstanceHub::get().acquire();
    spectrumBuffer.assign ((size_t) spectrumFifo.getTotalSize(), 0.0f);
    spectrumSideBuffer.assign ((size_t) spectrumFifo.getTotalSize(), 0.0f);

    apvts.state.setProperty (orderProperty, chainToString (defaultChain()), nullptr);
    syncChainFromState();
    apvts.state.addListener (this);
}

void TTMixProcessor::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    if (tree == apvts.state && property.toString() == orderProperty)
        syncChainFromState();
}

TTMixProcessor::~TTMixProcessor()
{
    apvts.state.removeListener (this);
    InstanceHub::get().release (hubSlot);
}

bool TTMixProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    if (layouts.getMainInputChannelSet() != out)
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void TTMixProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    preparedBlock = juce::jmax (1, samplesPerBlock);
    const int channels = juce::jlimit (1, 2, getMainBusNumOutputChannels());

    int maxLatency = 0;
    for (auto& slot : slots)
    {
        slot.dsp->prepare (sampleRate, preparedBlock, channels);
        slot.latency = juce::jmax (0, slot.dsp->getLatencySamples());
        maxLatency += slot.latency;
        slot.dryDelay.assign (2, std::vector<float> ((size_t) juce::jmax (1, slot.latency), 0.0f));
        slot.dryPos = 0;
        slot.wet = slot.on->load() > 0.5f ? 1.0f : 0.0f;
        slot.running = false;
    }

    loudness.prepare (sampleRate, preparedBlock, channels);
    dryBuffer.setSize (2, preparedBlock, false, true, true);

    bypassDelay.prepare ({ sampleRate, (juce::uint32) preparedBlock, 2 });
    bypassDelay.setMaximumDelayInSamples (juce::jmax (1, maxLatency));
    bypassDelay.reset();

    wetStep = (float) (1.0 / (wetFadeMs * 0.001 * sampleRate));

    inGainSmooth.reset (sampleRate, 0.02);
    outGainSmooth.reset (sampleRate, 0.02);
    phaseSmooth.reset (sampleRate, 0.01);
    inGainSmooth.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pInGain->load()));
    outGainSmooth.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pOutGain->load()));
    phaseSmooth.setCurrentAndTargetValue (pPhase->load() > 0.5f ? -1.0f : 1.0f);
    levelMatchSmooth.reset (sampleRate, 0.4);
    levelMatchSmooth.setCurrentAndTargetValue (1.0f);
    inPower = outPower = 0.0;

    for (size_t b = 0; b < linkBands.size(); ++b)
    {
        // Band-pass (constant 0 dB peak gain), RBJ.
        const double w = 2.0 * dsp::BiquadCoeffs::pi * InstanceHub::bandCentres[b] / sampleRate;
        const double alpha = std::sin (w) / (2.0 * 1.2);
        linkBands[b].set (dsp::BiquadCoeffs::normalise (alpha, 0.0, -alpha, 1.0 + alpha, -2.0 * std::cos (w), 1.0 - alpha));
        linkBands[b].reset();
        linkEnv[b] = 0.0f;
    }
    linkCoef = dsp::onePoleCoef (sampleRate, 120.0);

    activeVersion = -1; // re-adopt the chain so latency and bypass delay match
    adoptPendingChain();
    setLatencySamples (latencyOf (getChain()));

    // Pre-allocate 60 s mono buffers for ZAI DIEU live capture & audition (zero audio-thread alloc).
    const size_t maxZai = (size_t) juce::jmax (1, (int) std::lround (sampleRate * zaiMaxSeconds));
    {
        const juce::SpinLock::ScopedLockType lock (zaiLock);
        zaiCapturing.store (false);
        zaiPlaying.store (false);
        zaiCaptureReady.store (false);
        zaiCaptureLen.store (0);
        zaiPlayPos.store (0);
        zaiPlayLen.store (0);
        zaiCaptureBuf.assign (maxZai, 0.0f);
        zaiPlayBuf.assign (maxZai, 0.0f);
    }
}

float TTMixProcessor::peakOf (const float* const* ch, int numChannels, int numSamples) noexcept
{
    float peak = 0.0f;
    for (int c = 0; c < numChannels; ++c)
        for (int i = 0; i < numSamples; ++i)
            peak = juce::jmax (peak, std::abs (ch[c][i]));
    return peak;
}

double TTMixProcessor::meanSquare (const float* const* ch, int numChannels, int numSamples) noexcept
{
    double sum = 0.0;
    for (int c = 0; c < numChannels; ++c)
        for (int i = 0; i < numSamples; ++i)
            sum += (double) ch[c][i] * ch[c][i];
    return sum / (double) juce::jmax (1, numChannels * numSamples);
}

void TTMixProcessor::pushSpectrum (const float* const* ch, int numChannels, int numSamples) noexcept
{
    // Drops samples when the UI has not read for a while (lock-free, single producer).
    const auto scope = spectrumFifo.write (juce::jmin (numSamples, spectrumFifo.getFreeSpace()));
    const float scale = numChannels > 1 ? 0.5f : 1.0f;
    int i = 0;
    for (auto [start, size] : { std::pair { scope.startIndex1, scope.blockSize1 }, std::pair { scope.startIndex2, scope.blockSize2 } })
        for (int k = 0; k < size; ++k, ++i)
        {
            spectrumBuffer[(size_t) (start + k)] = (ch[0][i] + (numChannels > 1 ? ch[1][i] : 0.0f)) * scale;
            spectrumSideBuffer[(size_t) (start + k)] = numChannels > 1 ? (ch[0][i] - ch[1][i]) * 0.5f : 0.0f;
        }
}

int TTMixProcessor::readSpectrumSamples (float* dest, int maxSamples, float* side) noexcept
{
    const auto scope = spectrumFifo.read (juce::jmin (maxSamples, spectrumFifo.getNumReady()));
    int i = 0;
    for (auto [start, size] : { std::pair { scope.startIndex1, scope.blockSize1 }, std::pair { scope.startIndex2, scope.blockSize2 } })
        for (int k = 0; k < size; ++k, ++i)
        {
            dest[i] = spectrumBuffer[(size_t) (start + k)];
            if (side != nullptr)
                side[i] = spectrumSideBuffer[(size_t) (start + k)];
        }
    return i;
}

void TTMixProcessor::storeMax (std::atomic<float>& target, float value) noexcept
{
    float prev = target.load();
    while (value > prev && ! target.compare_exchange_weak (prev, value)) {}
}

void TTMixProcessor::adoptPendingChain() noexcept
{
    const int version = pendingVersion.load();
    if (version == activeVersion)
        return;

    const juce::SpinLock::ScopedTryLockType tryLock (chainLock);
    if (! tryLock.isLocked())
        return; // keep the current chain for this block

    std::array<bool, maxChain> wasIn {};
    for (size_t m = 0; m < slots.size() && m < (size_t) maxChain; ++m)
        wasIn[m] = slots[m].inChain;

    active = pending;
    activeVersion = version;

    int latency = 0;
    for (auto& s : slots)
        s.inChain = false;
    for (int i = 0; i < active.count; ++i)
    {
        auto& s = slots[(size_t) active.ids[(size_t) i]];
        s.inChain = true;
        latency += s.latency;
    }

    for (size_t m = 0; m < slots.size(); ++m)
    {
        auto& s = slots[m];
        if (s.inChain && ! wasIn[m])
        {
            // Newly added: start clean and fade in.
            s.dsp->reset();
            for (auto& d : s.dryDelay)
                std::fill (d.begin(), d.end(), 0.0f);
            s.wet = 0.0f;
            s.running = s.latency > 0;
        }
    }

    bypassDelay.setDelay ((float) latency);
}

void TTMixProcessor::runModule (Slot& slot, const dsp::ProcessContext& ctx, float* const* ch, int nch, int n) noexcept
{
    const bool on = slot.on->load() > 0.5f;
    const float target = on ? 1.0f : 0.0f;
    const bool hasLatency = slot.latency > 0;

    if (! hasLatency && ! on && slot.wet <= 0.0f)
    {
        slot.running = false;
        return; // off and faded out: skip entirely
    }

    if (! hasLatency && ! slot.running)
    {
        slot.dsp->reset();
        slot.running = true;
    }

    for (size_t i = 0; i < slot.refs.size(); ++i)
        slot.values[i] = slot.refs[i]->load();

    const bool steady = juce::exactlyEqual (slot.wet, target);
    const bool needDry = hasLatency || ! steady || ! on;

    if (needDry)
    {
        for (int c = 0; c < nch; ++c)
        {
            auto* d = dryBuffer.getWritePointer (c);
            if (hasLatency)
            {
                // Delay the dry copy by the module's latency so a cross-fade stays aligned.
                auto& line = slot.dryDelay[(size_t) c];
                int pos = slot.dryPos;
                const int len = (int) line.size();
                for (int i = 0; i < n; ++i)
                {
                    d[i] = line[(size_t) pos];
                    line[(size_t) pos] = ch[c][i];
                    if (++pos == len)
                        pos = 0;
                }
            }
            else
            {
                std::copy (ch[c], ch[c] + n, d);
            }
        }
        if (hasLatency)
            slot.dryPos = (slot.dryPos + n) % (int) slot.dryDelay[0].size();
    }

    slot.dsp->process (slot.values.data(), ctx, ch, nch, n);

    if (! needDry)
        return;

    if (steady && ! on)
    {
        for (int c = 0; c < nch; ++c)
            std::copy (dryBuffer.getReadPointer (c), dryBuffer.getReadPointer (c) + n, ch[c]);
        return;
    }

    if (steady)
        return;

    float w = slot.wet;
    for (int i = 0; i < n; ++i)
    {
        w = target > w ? juce::jmin (target, w + wetStep) : juce::jmax (target, w - wetStep);
        for (int c = 0; c < nch; ++c)
        {
            const float dry = dryBuffer.getSample (c, i);
            ch[c][i] = dry + (ch[c][i] - dry) * w;
        }
    }
    slot.wet = w;
}

void TTMixProcessor::updateLinkAnalysis (const float* const* ch, int nch, int n) noexcept
{
    if (hubSlot == nullptr)
        return;

    const int role = juce::roundToInt (pRole->load());
    hubSlot->role.store (role);
    hubSlot->instrument.store (juce::roundToInt (pInstrument->load()));
    hubSlot->heartbeat.fetch_add (1);

    if (role == (int) Role::Vocal)
    {
        for (int i = 0; i < n; ++i)
        {
            const float x = nch > 1 ? 0.5f * (ch[0][i] + ch[1][i]) : ch[0][i];
            for (size_t b = 0; b < linkBands.size(); ++b)
            {
                const float y = linkBands[b].process (x);
                linkEnv[b] += linkCoef * (y * y - linkEnv[b]);
            }
        }
        for (size_t b = 0; b < linkBands.size(); ++b)
            hubSlot->bands[b].store (10.0f * std::log10 (linkEnv[b] + 1.0e-12f) + 3.0f);
    }
}

void TTMixProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    auto mainIn = getBusBuffer (buffer, true, 0);
    auto main = getBusBuffer (buffer, false, 0);
    const int numSamples = buffer.getNumSamples();
    const int numChannels = juce::jmin (main.getNumChannels(), 2);
    if (numChannels == 0 || numSamples == 0)
        return;

    for (int ch = mainIn.getNumChannels(); ch < main.getNumChannels(); ++ch)
        main.clear (ch, 0, numSamples);

    for (const auto meta : midi)
    {
        const auto msg = meta.getMessage();
        if (msg.isNoteOn())
            heldNotes[(size_t) msg.getNoteNumber()] = true;
        else if (msg.isNoteOff())
            heldNotes[(size_t) msg.getNoteNumber()] = false;
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            heldNotes.fill (false);
    }

    adoptPendingChain();

    float* const* channels = main.getArrayOfWritePointers();

    if (pBypass->load() > 0.5f)
    {
        // Keep the latency identical while bypassed so the DAW's compensation stays valid.
        juce::dsp::AudioBlock<float> block (main);
        auto sub = block.getSubsetChannelBlock (0, (size_t) numChannels);
        bypassDelay.process (juce::dsp::ProcessContextReplacing<float> (sub));
        const float peak = peakOf (channels, numChannels, numSamples);
        storeMax (meters.inPeak, peak);
        storeMax (meters.outPeak, peak);
        storeMax (meters.inPeakGuide, peak);
        loudness.process (main.getArrayOfReadPointers(), numChannels, numSamples);
        updateLinkAnalysis (channels, numChannels, numSamples);
        return;
    }

    // Host context for tempo-synced and sidechain modules.
    dsp::ProcessContext ctx;
    int64_t hostSamplePos = -1;
    if (auto* head = getPlayHead())
    {
        if (auto pos = head->getPosition())
        {
            if (auto bpm = pos->getBpm())
                ctx.bpm = *bpm;
            if (auto ppq = pos->getPpqPosition())
            {
                ctx.ppqAtStart = *ppq;
                ctx.hasPosition = true;
            }
            if (auto tis = pos->getTimeInSamples())
                hostSamplePos = *tis;
            ctx.playing = pos->getIsPlaying();
        }
    }

    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled())
    {
        auto sc = getBusBuffer (buffer, true, 1);
        if (sc.getNumChannels() > 0)
        {
            ctx.sidechain = sc.getArrayOfReadPointers();
            ctx.sidechainChannels = juce::jmin (2, sc.getNumChannels());
        }
    }
    ctx.heldNotes = &heldNotes;

    // Linked vocal tracks (loudest band level across every Vocal instance except this one).
    linkedVocal.fill (linkFloorDb);
    {
        auto& hub = InstanceHub::get();
        for (int i = 0; i < InstanceHub::maxSlots; ++i)
        {
            auto& s = hub.at (i);
            if (&s == hubSlot || ! s.used.load() || s.role.load() != (int) Role::Vocal)
                continue;
            for (size_t b = 0; b < linkedVocal.size(); ++b)
                linkedVocal[b] = juce::jmax (linkedVocal[b], s.bands[b].load());
        }
    }
    ctx.linkedVocalBands = &linkedVocal;

    // Input stage: gain, polarity, mono.
    inGainSmooth.setTargetValue (juce::Decibels::decibelsToGain (pInGain->load()));
    phaseSmooth.setTargetValue (pPhase->load() > 0.5f ? -1.0f : 1.0f);
    const bool mono = pMono->load() > 0.5f && numChannels == 2;

    for (int i = 0; i < numSamples; ++i)
    {
        const float g = inGainSmooth.getNextValue() * phaseSmooth.getNextValue();
        if (mono)
        {
            const float m = 0.5f * (channels[0][i] + channels[1][i]) * g;
            channels[0][i] = m;
            channels[1][i] = m;
        }
        else
        {
            for (int ch = 0; ch < numChannels; ++ch)
                channels[ch][i] *= g;
        }
    }

    {
        const float inPk = peakOf (channels, numChannels, numSamples);
        storeMax (meters.inPeak, inPk);
        storeMax (meters.inPeakGuide, inPk);
    }

    // ZAI DIEU live vocal capture (pre-chain dry vocal, lock-free try-lock, zero allocation).
    if (zaiCapturing.load (std::memory_order_acquire))
    {
        const juce::SpinLock::ScopedTryLockType lock (zaiLock);
        if (lock.isLocked())
        {
            int pos = zaiCaptureLen.load (std::memory_order_relaxed);
            if (pos == 0 && hostSamplePos >= 0)
                zaiCaptureOriginSample.store (hostSamplePos, std::memory_order_relaxed);
            const int cap = (int) zaiCaptureBuf.size();
            for (int i = 0; i < numSamples && pos < cap; ++i)
                zaiCaptureBuf[(size_t) pos++] = numChannels > 1 ? 0.5f * (channels[0][i] + channels[1][i]) : channels[0][i];
            zaiCaptureLen.store (pos, std::memory_order_release);
            if (pos >= cap)
            {
                zaiCapturing.store (false, std::memory_order_release);
                zaiCaptureReady.store (true, std::memory_order_release);
            }
        }
    }
    else if (zaiHostSync.load (std::memory_order_acquire) && ctx.playing && hostSamplePos >= 0)
    {
        // DAW Host-Sync playback: inject tuned ZAI DIEU buffer BEFORE the mix chain so it flows
        // through EQ / Comp / DeEss / Delay / Reverb locked to the DAW timeline.
        const juce::SpinLock::ScopedTryLockType lock (zaiLock);
        if (lock.isLocked())
        {
            const int len = juce::jmin (zaiPlayLen.load (std::memory_order_relaxed), (int) zaiPlayBuf.size());
            const int64_t rel = hostSamplePos - zaiCaptureOriginSample.load (std::memory_order_relaxed);
            if (len > 0 && rel < (int64_t) len && rel + numSamples > 0)
            {
                for (int i = 0; i < numSamples; ++i)
                {
                    const int64_t idx = rel + i;
                    if (idx >= 0 && idx < len)
                    {
                        const float s = zaiPlayBuf[(size_t) idx];
                        for (int ch = 0; ch < numChannels; ++ch)
                            channels[ch][i] = s;
                    }
                }
                zaiPlayPos.store ((int) std::clamp<int64_t> (rel + numSamples, 0, len), std::memory_order_release);
            }
        }
    }
    else if (zaiPlaying.load (std::memory_order_acquire) && zaiRouteThruChain.load (std::memory_order_acquire))
    {
        // Manual audition routed through the mix chain.
        const juce::SpinLock::ScopedTryLockType lock (zaiLock);
        if (lock.isLocked())
        {
            int pos = zaiPlayPos.load (std::memory_order_relaxed);
            const int len = juce::jmin (zaiPlayLen.load (std::memory_order_relaxed), (int) zaiPlayBuf.size());
            for (int i = 0; i < numSamples; ++i)
            {
                const float s = pos < len ? zaiPlayBuf[(size_t) pos++] : 0.0f;
                for (int ch = 0; ch < numChannels; ++ch)
                    channels[ch][i] = s;
            }
            zaiPlayPos.store (pos, std::memory_order_release);
            if (pos >= len)
                zaiPlaying.store (false, std::memory_order_release);
        }
    }
    const double blockCoef = std::exp (-(double) numSamples / (2.0 * currentSampleRate)); // ~2 s average
    inPower = blockCoef * inPower + (1.0 - blockCoef) * meanSquare (channels, numChannels, numSamples);

    // Module chain in the user's order. Blocks larger than prepared are split.
    for (int start = 0; start < numSamples; start += preparedBlock)
    {
        const int n = juce::jmin (preparedBlock, numSamples - start);
        float* sub[2] = { channels[0] + start, numChannels > 1 ? channels[1] + start : nullptr };
        auto subCtx = ctx;
        if (start > 0)
        {
            subCtx.ppqAtStart += (double) start / currentSampleRate * ctx.bpm / 60.0;
            if (ctx.sidechain != nullptr)
                subCtx.sidechain = nullptr; // sidechain pointers are block-relative; rare case
        }
        for (int i = 0; i < active.count; ++i)
            runModule (slots[(size_t) active.ids[(size_t) i]], subCtx, sub, numChannels, n);
    }

    // Level match (guidance): bring the output back to the input loudness for fair listening.
    outPower = blockCoef * outPower + (1.0 - blockCoef) * meanSquare (channels, numChannels, numSamples);
    if (levelMatch.load())
    {
        if (inPower > 1.0e-6 && outPower > 1.0e-9) // judge only while there is signal
            levelMatchSmooth.setTargetValue ((float) juce::jlimit (0.125, 8.0, std::sqrt (inPower / outPower)));
    }
    else
    {
        levelMatchSmooth.setTargetValue (1.0f);
    }
    levelMatchDb.store (juce::Decibels::gainToDecibels (levelMatchSmooth.getTargetValue()));

    // Output stage.
    outGainSmooth.setTargetValue (juce::Decibels::decibelsToGain (pOutGain->load()));
    for (int i = 0; i < numSamples; ++i)
    {
        const float g = outGainSmooth.getNextValue() * levelMatchSmooth.getNextValue();
        for (int ch = 0; ch < numChannels; ++ch)
            channels[ch][i] *= g;
    }

    // Guard the host against a module going unstable.
    for (int ch = 0; ch < numChannels; ++ch)
        for (int i = 0; i < numSamples; ++i)
            if (! std::isfinite (channels[ch][i]))
                channels[ch][i] = 0.0f;

    // ZAI DIEU dry audition playback (only when not routing through mix chain).
    if (zaiPlaying.load (std::memory_order_acquire) && ! zaiRouteThruChain.load (std::memory_order_acquire))
    {
        const juce::SpinLock::ScopedTryLockType lock (zaiLock);
        if (lock.isLocked())
        {
            int pos = zaiPlayPos.load (std::memory_order_relaxed);
            const int len = juce::jmin (zaiPlayLen.load (std::memory_order_relaxed), (int) zaiPlayBuf.size());
            for (int i = 0; i < numSamples; ++i)
            {
                const float s = pos < len ? zaiPlayBuf[(size_t) pos++] : 0.0f;
                for (int ch = 0; ch < numChannels; ++ch)
                    channels[ch][i] = s;
            }
            zaiPlayPos.store (pos, std::memory_order_release);
            if (pos >= len)
                zaiPlaying.store (false, std::memory_order_release);
        }
    }

    if (spectrumWanted.load())
        pushSpectrum (channels, numChannels, numSamples);

    const float outPeak = peakOf (channels, numChannels, numSamples);
    storeMax (meters.outPeak, outPeak);
    loudness.process (main.getArrayOfReadPointers(), numChannels, numSamples);
    updateLinkAnalysis (channels, numChannels, numSamples);

    if (hubSlot != nullptr)
    {
        hubSlot->shortTerm.store (loudness.getShortTermLufs());
        hubSlot->integrated.store (loudness.getIntegratedLufs());
        const float db = juce::Decibels::gainToDecibels (outPeak, -100.0f);
        if (db > hubSlot->peakDb.load())
            hubSlot->peakDb.store (db);
    }
}

juce::AudioProcessorParameter* TTMixProcessor::getBypassParameter() const
{
    return apvts.getParameter (ids::bypass);
}

int TTMixProcessor::getRole() const noexcept
{
    return juce::roundToInt (pRole->load());
}

int TTMixProcessor::getGenre() const noexcept
{
    return juce::roundToInt (pGenre->load());
}

int TTMixProcessor::getInstrument() const noexcept
{
    return juce::roundToInt (pInstrument->load());
}

float TTMixProcessor::readParam (const char* id) const noexcept
{
    if (auto* v = apvts.getRawParameterValue (id))
        return v->load();
    return 0.0f;
}

float TTMixProcessor::popModuleMeter (int index) noexcept
{
    return juce::isPositiveAndBelow (index, (int) slots.size()) ? slots[(size_t) index].dsp->popMeter() : 0.0f;
}

dsp::ModuleDsp* TTMixProcessor::getModuleDsp (int index) noexcept
{
    return juce::isPositiveAndBelow (index, (int) slots.size()) ? slots[(size_t) index].dsp.get() : nullptr;
}

void TTMixProcessor::updateTrackProperties (const TrackProperties& properties)
{
    if (properties.name.has_value())
    {
        trackName = *properties.name;
        juce::MessageManager::callAsync ([slot = hubSlot, name = trackName]
        {
            InstanceHub::get().setName (slot, name);
        });
    }
}

// ---- Module chain -------------------------------------------------------------------

TTMixProcessor::Chain TTMixProcessor::defaultChain()
{
    return { moduleIndex ("eq"), moduleIndex ("comp"), moduleIndex ("lim") };
}

TTMixProcessor::Chain TTMixProcessor::parseChain (const juce::String& text)
{
    if (text.isEmpty())
        return {};

    auto tokens = juce::StringArray::fromTokens (text, ",", {});
    tokens.trim();

    Chain chain;
    for (const auto& t : tokens)
    {
        const int id = moduleIndex (t.toRawUTF8());
        if (id >= 0 && std::find (chain.begin(), chain.end(), id) == chain.end() && (int) chain.size() < maxChain)
            chain.push_back (id);
    }
    return chain;
}

juce::String TTMixProcessor::chainToString (const Chain& chain)
{
    juce::StringArray names;
    for (int id : chain)
        if (juce::isPositiveAndBelow (id, numModules()))
            names.add (modules()[(size_t) id].key);
    return names.joinIntoString (",");
}

TTMixProcessor::Chain TTMixProcessor::getChain() const
{
    if (! apvts.state.hasProperty (orderProperty))
        return defaultChain();
    return parseChain (apvts.state.getProperty (orderProperty).toString());
}

void TTMixProcessor::setChain (const Chain& chain)
{
    // Undoable; the tree listener pushes the new chain to the audio thread.
    apvts.state.setProperty (orderProperty, chainToString (chain), &undoManager);
}

int TTMixProcessor::latencyOf (const Chain& chain) const
{
    int latency = 0;
    for (int id : chain)
        latency += juce::jmax (0, slots[(size_t) id].dsp->getLatencySamples());
    return latency;
}

void TTMixProcessor::syncChainFromState()
{
    const auto chain = getChain();
    {
        const juce::SpinLock::ScopedLockType sl (chainLock);
        pending.count = (int) juce::jmin ((size_t) maxChain, chain.size());
        for (int i = 0; i < pending.count; ++i)
            pending.ids[(size_t) i] = chain[(size_t) i];
        pendingVersion.fetch_add (1);
    }
    chainEdits.fetch_add (1);

    double tail = 0.0;
    for (int id : chain)
    {
        const juce::String key (modules()[(size_t) id].key);
        if (key == "reverb")
            tail = juce::jmax (tail, 12.0);
        else if (key == "delay" || key == "throw")
            tail = juce::jmax (tail, 8.0);
    }
    tailSeconds.store (tail);

    const int latency = latencyOf (chain);
    if (latency != getLatencySamples())
        setLatencySamples (latency);
}

// ---- Extra state --------------------------------------------------------------------

void TTMixProcessor::setExtraState (const juce::String& key, const juce::String& value)
{
    apvts.state.getOrCreateChildWithName ("Extra", nullptr).setProperty (key, value, nullptr);
}

juce::String TTMixProcessor::getExtraState (const juce::String& key) const
{
    return apvts.state.getChildWithName ("Extra").getProperty (key).toString();
}

void TTMixProcessor::setReference (const std::array<float, 10>& bands, const juce::String& name)
{
    juce::StringArray values;
    for (float b : bands)
        values.add (juce::String (b, 2));
    setExtraState ("refBands", values.joinIntoString (","));
    setExtraState ("refName", name);
    applyExtraState();
}

void TTMixProcessor::clearReference()
{
    setExtraState ("refBands", {});
    setExtraState ("refName", {});
    applyExtraState();
}

bool TTMixProcessor::getReference (std::array<float, 10>& bands, juce::String& name) const
{
    auto values = juce::StringArray::fromTokens (getExtraState ("refBands"), ",", {});
    name = getExtraState ("refName");
    if (values.size() != (int) bands.size())
    {
        bands.fill (-100.0f);
        return false;
    }
    for (size_t i = 0; i < bands.size(); ++i)
        bands[i] = values[(int) i].getFloatValue();
    return true;
}

void TTMixProcessor::applyExtraState()
{
    std::array<float, 10> bands {};
    juce::String name;
    getReference (bands, name);
    if (auto* dsp = getModuleDsp (moduleIndex ("refmatch")))
        dsp->setExtraData (bands.data(), (int) bands.size());
}

// ---- State --------------------------------------------------------------------------

std::unique_ptr<juce::XmlElement> TTMixProcessor::createStateXml()
{
    auto state = apvts.copyState();
    state.setProperty (orderProperty, chainToString (getChain()), nullptr);
    state.setProperty (presetProperty, presets.getCurrentName(), nullptr);
    state.setProperty ("pluginVersion", JucePlugin_VersionString, nullptr);
    return state.createXml();
}

bool TTMixProcessor::loadStateFromXml (const juce::XmlElement& xml, bool keepRole)
{
    if (! xml.hasTagName (apvts.state.getType()))
        return false;

    auto tree = juce::ValueTree::fromXml (xml);
    if (! tree.isValid())
        return false;

    const int role = getRole(), instrument = getInstrument(), genre = getGenre();
    apvts.replaceState (tree);
    syncChainFromState();

    if (tree.hasProperty (presetProperty))
        presets.setCurrentName (tree.getProperty (presetProperty).toString());

    if (keepRole)
    {
        if (auto* param = apvts.getParameter (ids::role))
            param->setValueNotifyingHost (param->convertTo0to1 ((float) role));
        if (auto* param = apvts.getParameter (ids::instrument))
            param->setValueNotifyingHost (param->convertTo0to1 ((float) instrument));
        if (auto* param = apvts.getParameter (ids::genre))
            param->setValueNotifyingHost (param->convertTo0to1 ((float) genre));
    }

    applyExtraState();
    return true;
}

void TTMixProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = createStateXml())
        copyXmlToBinary (*xml, destData);
}

void TTMixProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        loadStateFromXml (*xml, false);
}

// ---- A/B ----------------------------------------------------------------------------

void TTMixProcessor::selectAB (int slot)
{
    slot = juce::jlimit (0, 1, slot);
    if (slot == abActive)
        return;

    abStates[(size_t) abActive] = apvts.copyState();
    abStates[(size_t) abActive].setProperty (orderProperty, chainToString (getChain()), nullptr);

    if (abStates[(size_t) slot].isValid())
    {
        undoManager.beginNewTransaction();
        apvts.replaceState (abStates[(size_t) slot].createCopy());
        syncChainFromState();
        applyExtraState();
    }

    abActive = slot;
}

void TTMixProcessor::startZaiCapture()
{
    const juce::SpinLock::ScopedLockType lock (zaiLock);
    zaiPlaying.store (false);
    zaiCaptureReady.store (false);
    zaiCaptureLen.store (0);
    if (! zaiCaptureBuf.empty())
        zaiCapturing.store (true);
}

void TTMixProcessor::stopZaiCapture()
{
    const juce::SpinLock::ScopedLockType lock (zaiLock);
    zaiCapturing.store (false);
    if (zaiCaptureLen.load() > 0)
        zaiCaptureReady.store (true);
}

bool TTMixProcessor::consumeZaiCapture (std::vector<float>& outMono, double& outSampleRate)
{
    if (zaiCapturing.load() || ! zaiCaptureReady.exchange (false))
        return false;
    const juce::SpinLock::ScopedLockType lock (zaiLock);
    const int len = juce::jmin (zaiCaptureLen.load(), (int) zaiCaptureBuf.size());
    if (len <= 0)
        return false;
    outMono.assign (zaiCaptureBuf.begin(), zaiCaptureBuf.begin() + len);
    outSampleRate = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    return true;
}

void TTMixProcessor::commitZaiBuffer (const std::vector<float>& mono)
{
    if (mono.empty())
        return;
    const juce::SpinLock::ScopedLockType lock (zaiLock);
    const int len = (int) std::min (mono.size(), zaiPlayBuf.size());
    if (len <= 0)
        return;
    std::copy (mono.begin(), mono.begin() + len, zaiPlayBuf.begin());
    zaiPlayLen.store (len);
}

void TTMixProcessor::startZaiPreview (const std::vector<float>& mono, int startSample)
{
    if (mono.empty())
        return;
    const juce::SpinLock::ScopedLockType lock (zaiLock);
    zaiCapturing.store (false);
    const int len = (int) std::min (mono.size(), zaiPlayBuf.size());
    if (len <= 0)
        return;
    std::copy (mono.begin(), mono.begin() + len, zaiPlayBuf.begin());
    zaiPlayLen.store (len);
    zaiPlayPos.store (juce::jlimit (0, len - 1, startSample));
    zaiPlaying.store (true);
}

void TTMixProcessor::stopZaiPreview()
{
    zaiPlaying.store (false);
}

juce::AudioProcessorEditor* TTMixProcessor::createEditor()
{
    return new TTMixEditor (*this);
}
} // namespace ttmix

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ttmix::TTMixProcessor();
}
