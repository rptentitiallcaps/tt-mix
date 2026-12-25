#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "dsp/TrackClassifier.h"
#include "SharedSync.h"
#include "mcp/McpBridge.h"
#include "dsp/DspUtil.h"
#include "dsp/MixRules.h"
#include "dsp/Oversampler.h"
#include "dsp/Pitch.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace ttmix {
namespace {
constexpr double wetFadeMs = 12.0;
constexpr float linkFloorDb = -100.0f;
} // namespace

TTMixProcessor::TTMixProcessor()
    : AudioProcessor(
          BusesProperties()
              .withInput("Input", juce::AudioChannelSet::stereo(), true)
              .withOutput("Output", juce::AudioChannelSet::stereo(), true)
              .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undoManager, "TTMixState", createParameterLayout()),
      presets(*this) {
  pBypass = apvts.getRawParameterValue(ids::bypass);
  pInGain = apvts.getRawParameterValue(ids::inGain);
  pOutGain = apvts.getRawParameterValue(ids::outGain);
  pPhase = apvts.getRawParameterValue(ids::phaseInvert);
  pMono = apvts.getRawParameterValue(ids::mono);
  pRole = apvts.getRawParameterValue(ids::role);
  pInstrument = apvts.getRawParameterValue(ids::instrument);
  pGenre = apvts.getRawParameterValue(ids::genre);
    pSpaceOn = apvts.getRawParameterValue (ids::spaceOn);
    pSpaceX = apvts.getRawParameterValue (ids::spaceX);
    pSpaceY = apvts.getRawParameterValue (ids::spaceY);
    pSpaceZ = apvts.getRawParameterValue (ids::spaceZ);
    pSpaceRoom = apvts.getRawParameterValue (ids::spaceRoom);
    pSpaceRoomAmt = apvts.getRawParameterValue (ids::spaceRoomAmt);
    pSpaceMode = apvts.getRawParameterValue (ids::spaceMode);
    pSpaceMix = apvts.getRawParameterValue (ids::spaceMix);
    pSpaceOrbit = apvts.getRawParameterValue (ids::spaceOrbit);

  const auto &infos = modules();
  slots.resize(infos.size());
  for (size_t m = 0; m < infos.size(); ++m) {
    auto &slot = slots[m];
    slot.dsp = infos[m].create();
    slot.on = apvts.getRawParameterValue(infos[m].onId);
    for (const auto &spec : infos[m].params)
      slot.refs.push_back(apvts.getRawParameterValue(spec.id));
    slot.values.resize(slot.refs.size(), 0.0f);
    jassert(slot.on != nullptr);
    if (std::strcmp(infos[m].key, "tune") == 0)
      tuneSlotIndex = (int)m;
    else if (std::strcmp(infos[m].key, "clipper") == 0)
      clipperSlotIndex = (int)m;
    else if (std::strcmp(infos[m].key, "lim") == 0)
      limSlotIndex = (int)m;
    else if (std::strcmp(infos[m].key, "dither") == 0)
      ditherSlotIndex = (int)m;
  }
  clearUiKeyNotes();

  hubSlot = InstanceHub::get().acquire();
  mcpSlot = mcp::McpBridge::get().registerInstance(
      mcp::InstanceKind::BepAnhTrung1, "Bep Anh Trung");
  mcpLastSeq = mcp::McpBridge::get().latestCommandSeq();
  spectrumBuffer.assign((size_t)spectrumFifo.getTotalSize(), 0.0f);
  spectrumSideBuffer.assign((size_t)spectrumFifo.getTotalSize(), 0.0f);

  apvts.state.setProperty(orderProperty, chainToString(defaultChain()),
                          nullptr);
  syncChainFromState();
  apvts.state.addListener(this);
}

void TTMixProcessor::valueTreePropertyChanged(
    juce::ValueTree &tree, const juce::Identifier &property) {
  if (tree == apvts.state && property.toString() == orderProperty)
    syncChainFromState();
}

TTMixProcessor::~TTMixProcessor() {
  aliveToken->store(false, std::memory_order_release);
  mcp::McpBridge::get().unregisterInstance(mcpSlot);
  apvts.state.removeListener(this);
  InstanceHub::get().release(hubSlot);
}

bool TTMixProcessor::isBusesLayoutSupported(const BusesLayout &layouts) const {
  const auto out = layouts.getMainOutputChannelSet();
  if (out != juce::AudioChannelSet::mono() &&
      out != juce::AudioChannelSet::stereo())
    return false;
  if (layouts.getMainInputChannelSet() != out)
    return false;

  if (layouts.inputBuses.size() > 1) {
    const auto sc = layouts.getChannelSet(true, 1);
    if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() &&
        sc != juce::AudioChannelSet::stereo())
      return false;
  }
  return true;
}

void TTMixProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
  currentSampleRate = sampleRate;
  preparedBlock = juce::jmax(1, samplesPerBlock);
  const int channels = juce::jlimit(1, 2, getMainBusNumOutputChannels());

  int maxLatency = 0;
  for (auto &slot : slots) {
    slot.dsp->prepare(sampleRate, preparedBlock, channels);
    slot.latency = juce::jmax(0, slot.dsp->getLatencySamples());
    maxLatency += slot.latency;
    slot.dryDelay.assign(
        2, std::vector<float>((size_t)juce::jmax(1, slot.latency), 0.0f));
    slot.dryPos = 0;
    slot.wet = slot.on->load() > 0.5f ? 1.0f : 0.0f;
    slot.running = false;
  }

  loudness.prepare(sampleRate, preparedBlock, channels);
  dryBuffer.setSize(2, preparedBlock, false, true, true);

  bypassDelay.prepare({sampleRate, (juce::uint32)preparedBlock, 2});
  bypassDelay.setMaximumDelayInSamples(juce::jmax(1, maxLatency));
  bypassDelay.reset();

  wetStep = (float)(1.0 / (wetFadeMs * 0.001 * sampleRate));

  inGainSmooth.reset(sampleRate, 0.02);
  outGainSmooth.reset(sampleRate, 0.02);
  phaseSmooth.reset(sampleRate, 0.01);
  busGainSmooth.reset(sampleRate, 0.02);
  inGainSmooth.setCurrentAndTargetValue(
      juce::Decibels::decibelsToGain(pInGain->load()));
  outGainSmooth.setCurrentAndTargetValue(
      juce::Decibels::decibelsToGain(pOutGain->load()));
  phaseSmooth.setCurrentAndTargetValue(pPhase->load() > 0.5f ? -1.0f : 1.0f);
  busGainSmooth.setCurrentAndTargetValue(1.0f);
  levelMatchSmooth.reset(sampleRate, 0.4);
  levelMatchSmooth.setCurrentAndTargetValue(1.0f);
  inPower = outPower = 0.0;
    spatialStage.prepare (sampleRate);

  for (size_t b = 0; b < linkBands.size(); ++b) {
    // Band-pass (constant 0 dB peak gain), RBJ.
    const double w =
        2.0 * dsp::BiquadCoeffs::pi * InstanceHub::bandCentres[b] / sampleRate;
    const double alpha = std::sin(w) / (2.0 * 1.2);
    linkBands[b].set(dsp::BiquadCoeffs::normalise(
        alpha, 0.0, -alpha, 1.0 + alpha, -2.0 * std::cos(w), 1.0 - alpha));
    linkBands[b].reset();
    linkEnv[b] = 0.0f;
  }
  for (size_t z = 0; z < zoneFilters.size(); ++z) {
    const double fc = std::min((double)InstanceHub::zoneCentres[z], sampleRate * 0.45);
    const double w = 2.0 * dsp::BiquadCoeffs::pi * fc / sampleRate;
    const double alpha = std::sin(w) / (2.0 * 1.1);
    zoneFilters[z].set(dsp::BiquadCoeffs::normalise(
        alpha, 0.0, -alpha, 1.0 + alpha, -2.0 * std::cos(w), 1.0 - alpha));
    zoneFilters[z].reset();
    zoneEnv[z] = 0.0f;
  }
  for (int c = 0; c < 2; ++c) {
    monHp[(size_t)c].set(dsp::BiquadCoeffs::highPass(sampleRate, 300.0, 0.707));
    monLp[(size_t)c].set(dsp::BiquadCoeffs::lowPass(sampleRate, 3200.0, 0.707));
    monSub[(size_t)c].set(dsp::BiquadCoeffs::lowPass(sampleRate, 120.0, 0.707));
    monHp[(size_t)c].reset();
    monLp[(size_t)c].reset();
    monSub[(size_t)c].reset();
  }
  linkCoef = dsp::onePoleCoef(sampleRate, 120.0);

  activeVersion = -1; // re-adopt the chain so latency and bypass delay match
  adoptPendingChain();
  setLatencySamples(latencyOf(getChain()));

  // Pre-allocate 60 s mono buffers for ZAI DIEU live capture & audition (zero
  // audio-thread alloc).
  const size_t maxZai =
      (size_t)juce::jmax(1, (int)std::lround(sampleRate * zaiMaxSeconds));
  {
    const juce::SpinLock::ScopedLockType lock(zaiLock);
    zaiCapturing.store(false);
    zaiPlaying.store(false);
    zaiCaptureReady.store(false);
    zaiCaptureLen.store(0);
    zaiPlayPos.store(0);
    zaiPlayLen.store(0);
    zaiCaptureBuf.assign(maxZai, 0.0f);
    zaiPlayBuf.assign(maxZai, 0.0f);
  }
}

float TTMixProcessor::peakOf(const float *const *ch, int numChannels,
                             int numSamples) noexcept {
  float peak = 0.0f;
  for (int c = 0; c < numChannels; ++c)
    for (int i = 0; i < numSamples; ++i)
      peak = juce::jmax(peak, std::abs(ch[c][i]));
  return peak;
}

double TTMixProcessor::meanSquare(const float *const *ch, int numChannels,
                                  int numSamples) noexcept {
  double sum = 0.0;
  for (int c = 0; c < numChannels; ++c)
    for (int i = 0; i < numSamples; ++i)
      sum += (double)ch[c][i] * ch[c][i];
  return sum / (double)juce::jmax(1, numChannels * numSamples);
}

void TTMixProcessor::pushSpectrum(const float *const *ch, int numChannels,
                                  int numSamples) noexcept {
  // Drops samples when the UI has not read for a while (lock-free, single
  // producer).
  const auto scope =
      spectrumFifo.write(juce::jmin(numSamples, spectrumFifo.getFreeSpace()));
  const float scale = numChannels > 1 ? 0.5f : 1.0f;
  int i = 0;
  for (auto [start, size] : {std::pair{scope.startIndex1, scope.blockSize1},
                             std::pair{scope.startIndex2, scope.blockSize2}})
    for (int k = 0; k < size; ++k, ++i) {
      spectrumBuffer[(size_t)(start + k)] =
          (ch[0][i] + (numChannels > 1 ? ch[1][i] : 0.0f)) * scale;
      spectrumSideBuffer[(size_t)(start + k)] =
          numChannels > 1 ? (ch[0][i] - ch[1][i]) * 0.5f : 0.0f;
    }
}

int TTMixProcessor::readSpectrumSamples(float *dest, int maxSamples,
                                        float *side) noexcept {
  const auto scope =
      spectrumFifo.read(juce::jmin(maxSamples, spectrumFifo.getNumReady()));
  int i = 0;
  for (auto [start, size] : {std::pair{scope.startIndex1, scope.blockSize1},
                             std::pair{scope.startIndex2, scope.blockSize2}})
    for (int k = 0; k < size; ++k, ++i) {
      dest[i] = spectrumBuffer[(size_t)(start + k)];
      if (side != nullptr)
        side[i] = spectrumSideBuffer[(size_t)(start + k)];
    }
  return i;
}

void TTMixProcessor::storeMax(std::atomic<float> &target,
                              float value) noexcept {
  float prev = target.load();
  while (value > prev && !target.compare_exchange_weak(prev, value)) {
  }
}

void TTMixProcessor::adoptPendingChain() noexcept {
  const int version = pendingVersion.load();
  if (version == activeVersion)
    return;

  const juce::SpinLock::ScopedTryLockType tryLock(chainLock);
  if (!tryLock.isLocked())
    return; // keep the current chain for this block

  std::array<bool, maxChain> wasIn{};
  for (size_t m = 0; m < slots.size() && m < (size_t)maxChain; ++m)
    wasIn[m] = slots[m].inChain;

  active = pending;
  activeVersion = version;

  int latency = 0;
  for (auto &s : slots)
    s.inChain = false;
  for (int i = 0; i < active.count; ++i) {
    auto &s = slots[(size_t)active.ids[(size_t)i]];
    s.inChain = true;
    latency += s.latency;
  }

  for (size_t m = 0; m < slots.size(); ++m) {
    auto &s = slots[m];
    if (s.inChain && !wasIn[m]) {
      // Newly added: start clean and fade in.
      s.dsp->reset();
      for (auto &d : s.dryDelay)
        std::fill(d.begin(), d.end(), 0.0f);
      s.wet = 0.0f;
      s.running = s.latency > 0;
    }
  }

  bypassDelay.setDelay((float)latency);
}

void TTMixProcessor::runModule(Slot &slot, const dsp::ProcessContext &ctx,
                               float *const *ch, int nch, int n,
                               bool forceBypass) noexcept {
  const bool on = !forceBypass && (slot.on->load() > 0.5f);
  const float target = on ? 1.0f : 0.0f;
  const bool hasLatency = slot.latency > 0;

  if (!hasLatency && !on && slot.wet <= 0.0f) {
    slot.running = false;
    return; // off and faded out: skip entirely
  }

  if (!hasLatency && !slot.running) {
    slot.dsp->reset();
    slot.running = true;
  }

  for (size_t i = 0; i < slot.refs.size(); ++i)
    slot.values[i] = slot.refs[i]->load();

  const bool steady = juce::exactlyEqual(slot.wet, target);
  const bool needDry = hasLatency || !steady || !on;

  if (needDry) {
    for (int c = 0; c < nch; ++c) {
      auto *d = dryBuffer.getWritePointer(c);
      if (hasLatency) {
        // Delay the dry copy by the module's latency so a cross-fade stays
        // aligned.
        auto &line = slot.dryDelay[(size_t)c];
        int pos = slot.dryPos;
        const int len = (int)line.size();
        for (int i = 0; i < n; ++i) {
          d[i] = line[(size_t)pos];
          line[(size_t)pos] = ch[c][i];
          if (++pos == len)
            pos = 0;
        }
      } else {
        std::copy(ch[c], ch[c] + n, d);
      }
    }
    if (hasLatency)
      slot.dryPos = (slot.dryPos + n) % (int)slot.dryDelay[0].size();
  }

  slot.dsp->process(slot.values.data(), ctx, ch, nch, n);

  if (!needDry)
    return;

  if (steady && !on) {
    for (int c = 0; c < nch; ++c)
      std::copy(dryBuffer.getReadPointer(c), dryBuffer.getReadPointer(c) + n,
                ch[c]);
    return;
  }

  if (steady)
    return;

  float w = slot.wet;
  for (int i = 0; i < n; ++i) {
    w = target > w ? juce::jmin(target, w + wetStep)
                   : juce::jmax(target, w - wetStep);
    for (int c = 0; c < nch; ++c) {
      const float dry = dryBuffer.getSample(c, i);
      ch[c][i] = dry + (ch[c][i] - dry) * w;
    }
  }
  slot.wet = w;
}

void TTMixProcessor::updateLinkAnalysis(const float *const *ch, int nch,
                                        int n) noexcept {
  if (hubSlot == nullptr)
    return;

  const int role = juce::roundToInt(pRole->load());
  hubSlot->role.store(role);
  hubSlot->instrument.store(juce::roundToInt(pInstrument->load()));
  hubSlot->heartbeat.fetch_add(1);

  for (int i = 0; i < n; ++i) {
    const float x = nch > 1 ? 0.5f * (ch[0][i] + ch[1][i]) : ch[0][i];
    if (role == (int)Role::Vocal) {
      for (size_t b = 0; b < linkBands.size(); ++b) {
        const float y = linkBands[b].process(x);
        linkEnv[b] += linkCoef * (y * y - linkEnv[b]);
      }
    }
    for (size_t z = 0; z < zoneFilters.size(); ++z) {
      const float yz = zoneFilters[z].process(x);
      zoneEnv[z] += linkCoef * (yz * yz - zoneEnv[z]);
    }
  }
  if (role == (int)Role::Vocal) {
    for (size_t b = 0; b < linkBands.size(); ++b)
      hubSlot->bands[b].store(10.0f * std::log10(linkEnv[b] + 1.0e-12f) + 3.0f,
                              std::memory_order_relaxed);
  }
  for (size_t z = 0; z < zoneFilters.size(); ++z)
    hubSlot->zoneBands[z].store(10.0f * std::log10(zoneEnv[z] + 1.0e-12f) + 3.0f,
                                std::memory_order_relaxed);
}

void TTMixProcessor::processBlock(juce::AudioBuffer<float> &buffer,
                                  juce::MidiBuffer &midi) {
  juce::ScopedNoDenormals noDenormals;

  auto mainIn = getBusBuffer(buffer, true, 0);
  auto main = getBusBuffer(buffer, false, 0);
  const int numSamples = buffer.getNumSamples();
  const int numChannels = juce::jmin(main.getNumChannels(), 2);
  if (numChannels == 0 || numSamples == 0)
    return;

  for (int ch = mainIn.getNumChannels(); ch < main.getNumChannels(); ++ch)
    main.clear(ch, 0, numSamples);

  for (const auto meta : midi) {
    const auto msg = meta.getMessage();
    if (msg.isNoteOn())
      heldNotes[(size_t)msg.getNoteNumber()] = true;
    else if (msg.isNoteOff())
      heldNotes[(size_t)msg.getNoteNumber()] = false;
    else if (msg.isAllNotesOff() || msg.isAllSoundOff())
      heldNotes.fill(false);
  }

  adoptPendingChain();

  float *const *channels = main.getArrayOfWritePointers();

  // Standalone Studio full-track player feeds BEFORE bypass check so FX BYPASS
  // lets the user compare the 100% dry original file vs the mixed output
  // seamlessly (lock-free, zero alloc).
  if (standalonePlaying.load(std::memory_order_acquire) &&
      !zaiCapturing.load(std::memory_order_acquire) &&
      !zaiPlaying.load(std::memory_order_acquire)) {
    const juce::SpinLock::ScopedTryLockType lock(standaloneLock);
    if (lock.isLocked()) {
      const int len = standaloneLen.load(std::memory_order_relaxed);
      const int srcCh = standaloneBuf.getNumChannels();
      int pos = standalonePos.load(std::memory_order_relaxed);
      const bool loop = standaloneLoop.load(std::memory_order_relaxed);
      if (len > 0 && srcCh > 0) {
        const float *sL = standaloneBuf.getReadPointer(0);
        const float *sR = srcCh > 1 ? standaloneBuf.getReadPointer(1) : sL;
        for (int i = 0; i < numSamples; ++i) {
          if (pos >= len) {
            if (loop)
              pos = 0;
            else {
              for (int ch = 0; ch < numChannels; ++ch)
                channels[ch][i] = 0.0f;
              standalonePlaying.store(false, std::memory_order_release);
              continue;
            }
          }
          channels[0][i] = sL[pos];
          if (numChannels > 1)
            channels[1][i] = sR[pos];
          ++pos;
        }
        standalonePos.store(pos, std::memory_order_release);
      }
    }
  }

  if (pBypass->load() > 0.5f) {
    // Keep the latency identical while bypassed so the DAW's compensation stays
    // valid.
    juce::dsp::AudioBlock<float> block(main);
    auto sub = block.getSubsetChannelBlock(0, (size_t)numChannels);
    bypassDelay.process(juce::dsp::ProcessContextReplacing<float>(sub));
    const float peak = peakOf(channels, numChannels, numSamples);
    storeMax(meters.inPeak, peak);
    storeMax(meters.outPeak, peak);
    storeMax(meters.inPeakGuide, peak);
    loudness.process(main.getArrayOfReadPointers(), numChannels, numSamples);
    updateLinkAnalysis(channels, numChannels, numSamples);
    return;
  }

  // Host context for tempo-synced and sidechain modules.
  dsp::ProcessContext ctx;
  int64_t hostSamplePos = -1;
  if (auto *head = getPlayHead()) {
    if (auto pos = head->getPosition()) {
      if (auto bpm = pos->getBpm()) {
        ctx.bpm = *bpm;
        lastHostBpm.store(*bpm, std::memory_order_relaxed);
      }
      if (auto ppq = pos->getPpqPosition()) {
        ctx.ppqAtStart = *ppq;
        ctx.hasPosition = true;
      }
      if (auto tis = pos->getTimeInSamples())
        hostSamplePos = *tis;
      ctx.playing = pos->getIsPlaying();
    }
  }
  if (manualTempoMode.load(std::memory_order_relaxed))
    ctx.bpm = manualBpm.load(std::memory_order_relaxed);
  pushOnsetEnergy(channels, numChannels, numSamples);

  const float *scPtrs[2] = {nullptr, nullptr};
  if (getBusCount(true) > 1 && getBus(true, 1)->isEnabled()) {
    const auto sc = getBusBuffer(buffer, true, 1);
    const int scCh = juce::jmin(2, sc.getNumChannels());
    if (scCh > 0 && sc.getNumSamples() >= numSamples) {
      int validCh = 0;
      for (int c = 0; c < scCh; ++c) {
        if (const float *p = sc.getReadPointer(c))
          scPtrs[validCh++] = p;
      }
      if (validCh > 0) {
        ctx.sidechain = scPtrs;
        ctx.sidechainChannels = validCh;
      }
    }
  }
  for (size_t n = 0; n < 128; ++n)
    effectiveHeldNotes[n] =
        heldNotes[n] || uiHeldNotes[n].load(std::memory_order_relaxed);
  ctx.heldNotes = &effectiveHeldNotes;

  // Linked vocal tracks (loudest band level across every Vocal instance except
  // this one).
  linkedVocal.fill(linkFloorDb);
  {
    auto &hub = InstanceHub::get();
    for (int i = 0; i < InstanceHub::maxSlots; ++i) {
      auto &s = hub.at(i);
      if (&s == hubSlot || !s.used.load() || s.role.load() != (int)Role::Vocal)
        continue;
      for (size_t b = 0; b < linkedVocal.size(); ++b)
        linkedVocal[b] = juce::jmax(linkedVocal[b], s.bands[b].load());
    }
  }
  ctx.linkedVocalBands = &linkedVocal;

  // Input stage: gain, polarity, mono.
  inGainSmooth.setTargetValue(juce::Decibels::decibelsToGain(pInGain->load()));
  phaseSmooth.setTargetValue(pPhase->load() > 0.5f ? -1.0f : 1.0f);
  const bool mono = pMono->load() > 0.5f && numChannels == 2;

  for (int i = 0; i < numSamples; ++i) {
    const float g = inGainSmooth.getNextValue() * phaseSmooth.getNextValue();
    if (mono) {
      const float m = 0.5f * (channels[0][i] + channels[1][i]) * g;
      channels[0][i] = m;
      channels[1][i] = m;
    } else {
      for (int ch = 0; ch < numChannels; ++ch)
        channels[ch][i] *= g;
    }
  }

  {
    const float inPk = peakOf(channels, numChannels, numSamples);
    storeMax(meters.inPeak, inPk);
    storeMax(meters.inPeakGuide, inPk);
  }

  // ZAI DIEU live vocal capture (pre-chain dry vocal, lock-free try-lock, zero
  // allocation).
  if (zaiCapturing.load(std::memory_order_acquire)) {
    const juce::SpinLock::ScopedTryLockType lock(zaiLock);
    if (lock.isLocked()) {
      int pos = zaiCaptureLen.load(std::memory_order_relaxed);
      if (pos == 0 && hostSamplePos >= 0)
        zaiCaptureOriginSample.store(hostSamplePos, std::memory_order_relaxed);
      const int cap = (int)zaiCaptureBuf.size();
      for (int i = 0; i < numSamples && pos < cap; ++i)
        zaiCaptureBuf[(size_t)pos++] =
            numChannels > 1 ? 0.5f * (channels[0][i] + channels[1][i])
                            : channels[0][i];
      zaiCaptureLen.store(pos, std::memory_order_release);
      if (pos >= cap) {
        zaiCapturing.store(false, std::memory_order_release);
        zaiCaptureReady.store(true, std::memory_order_release);
      }
    }
  } else if (zaiHostSync.load(std::memory_order_acquire) && ctx.playing &&
             hostSamplePos >= 0) {
    // DAW Host-Sync playback: inject tuned ZAI DIEU buffer BEFORE the mix chain
    // so it flows through EQ / Comp / DeEss / Delay / Reverb locked to the DAW
    // timeline.
    const juce::SpinLock::ScopedTryLockType lock(zaiLock);
    if (lock.isLocked()) {
      const int len = juce::jmin(zaiPlayLen.load(std::memory_order_relaxed),
                                 (int)zaiPlayBuf.size());
      const int64_t rel = hostSamplePos - zaiCaptureOriginSample.load(
                                              std::memory_order_relaxed);
      if (len > 0 && rel < (int64_t)len && rel + numSamples > 0) {
        for (int i = 0; i < numSamples; ++i) {
          const int64_t idx = rel + i;
          if (idx >= 0 && idx < len) {
            const float s = zaiPlayBuf[(size_t)idx];
            for (int ch = 0; ch < numChannels; ++ch)
              channels[ch][i] = s;
          }
        }
        zaiPlayPos.store((int)std::clamp<int64_t>(rel + numSamples, 0, len),
                         std::memory_order_release);
      }
    }
  } else if (zaiPlaying.load(std::memory_order_acquire) &&
             zaiRouteThruChain.load(std::memory_order_acquire)) {
    // Manual audition routed through the mix chain.
    const juce::SpinLock::ScopedTryLockType lock(zaiLock);
    if (lock.isLocked()) {
      int pos = zaiPlayPos.load(std::memory_order_relaxed);
      const int len = juce::jmin(zaiPlayLen.load(std::memory_order_relaxed),
                                 (int)zaiPlayBuf.size());
      for (int i = 0; i < numSamples; ++i) {
        const float s = pos < len ? zaiPlayBuf[(size_t)pos++] : 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
          channels[ch][i] = s;
      }
      zaiPlayPos.store(pos, std::memory_order_release);
      if (pos >= len)
        zaiPlaying.store(false, std::memory_order_release);
    }
  }
  const double blockCoef =
      std::exp(-(double)numSamples / (2.0 * currentSampleRate)); // ~2 s average
  inPower = blockCoef * inPower +
            (1.0 - blockCoef) * meanSquare(channels, numChannels, numSamples);

  // Safety Invariant S2: bypass PitchCorrection ("tune") while ZAI DIEU plays through the chain (zero double-tune).
  const bool bypassTuneForZai = shouldBypassTuneForZai(ctx.playing);

  // Stage S3: SpatialStage (3D) runs strictly BEFORE the Safety stage (clipper/lim/dither)
  // so pinna boost and early reflections never break True-Peak ceiling or corrupt Dither.
  int safetyStart = active.count;
  for (int i = 0; i < active.count; ++i) {
    const int id = active.ids[(size_t)i];
    if (id == clipperSlotIndex || id == limSlotIndex || id == ditherSlotIndex) {
      safetyStart = i;
      break;
    }
  }

  const bool spOn = pSpaceOn != nullptr && pSpaceOn->load() > 0.5f;
  const float sx = pSpaceX != nullptr ? pSpaceX->load() : 0.0f;
  const float sy = pSpaceY != nullptr ? pSpaceY->load() : 0.22f;
  const float sz = pSpaceZ != nullptr ? pSpaceZ->load() : 0.0f;
  if (hubSlot != nullptr) {
    hubSlot->spaceOn.store(spOn, std::memory_order_relaxed);
    hubSlot->spaceX.store(sx, std::memory_order_relaxed);
    hubSlot->spaceY.store(sy, std::memory_order_relaxed);
    hubSlot->spaceZ.store(sz, std::memory_order_relaxed);
  }
  dsp::SpatialStage::Settings spSettings;
  if (spOn && numChannels >= 2) {
    spSettings.on = true;
    spSettings.x = sx;
    spSettings.y = sy;
    spSettings.z = sz;
    spSettings.room = pSpaceRoom != nullptr ? (int)std::lround(pSpaceRoom->load()) : 1;
    spSettings.roomAmt = pSpaceRoomAmt != nullptr ? pSpaceRoomAmt->load() : 45.0f;
    spSettings.mode = pSpaceMode != nullptr ? (int)std::lround(pSpaceMode->load()) : 0;
    spSettings.mix = pSpaceMix != nullptr ? pSpaceMix->load() : 100.0f;
    spSettings.orbit = pSpaceOrbit != nullptr ? pSpaceOrbit->load() : 0.0f;
  }

  // Module chain in the user's order. Blocks larger than prepared are split.
  for (int start = 0; start < numSamples; start += preparedBlock) {
    const int n = juce::jmin(preparedBlock, numSamples - start);
    float *sub[2] = {channels[0] + start,
                     numChannels > 1 ? channels[1] + start : nullptr};
    auto subCtx = ctx;
    if (start > 0) {
      subCtx.ppqAtStart += (double)start / currentSampleRate * ctx.bpm / 60.0;
      if (ctx.sidechain != nullptr) {
        subCtx.sidechain = nullptr;
        subCtx.sidechainChannels = 0;
      }
    }
    for (int i = 0; i < safetyStart; ++i) {
      const int modId = active.ids[(size_t)i];
      runModule(slots[(size_t)modId], subCtx, sub, numChannels, n,
                bypassTuneForZai && modId == tuneSlotIndex);
    }
    if (spOn && numChannels >= 2)
      spatialStage.process(spSettings, sub, numChannels, n);
    for (int i = safetyStart; i < active.count; ++i) {
      const int modId = active.ids[(size_t)i];
      runModule(slots[(size_t)modId], subCtx, sub, numChannels, n,
                bypassTuneForZai && modId == tuneSlotIndex);
    }
  }

  // Level match (guidance): bring the output back to the input loudness for
  // fair listening.
  outPower = blockCoef * outPower +
             (1.0 - blockCoef) * meanSquare(channels, numChannels, numSamples);
  if (levelMatch.load()) {
    if (inPower > 1.0e-6 &&
        outPower > 1.0e-9) // judge only while there is signal
      levelMatchSmooth.setTargetValue(
          (float)juce::jlimit(0.125, 8.0, std::sqrt(inPower / outPower)));
  } else {
    levelMatchSmooth.setTargetValue(1.0f);
  }
  levelMatchDb.store(
      juce::Decibels::gainToDecibels(levelMatchSmooth.getTargetValue()));

  // Output stage.
  outGainSmooth.setTargetValue(
      juce::Decibels::decibelsToGain(pOutGain->load()));
  const float vcaTarget = (hubSlot != nullptr)
                              ? InstanceHub::get().effectiveBusGainLinear(
                                    hubSlot->busGroup.load(std::memory_order_relaxed))
                              : 1.0f;
  busGainSmooth.setTargetValue(vcaTarget);

  for (int i = 0; i < numSamples; ++i) {
    const float g = outGainSmooth.getNextValue() *
                    levelMatchSmooth.getNextValue() *
                    busGainSmooth.getNextValue();
    for (int ch = 0; ch < numChannels; ++ch)
      channels[ch][i] *= g;
  }

  // Guard the host against a module going unstable.
  for (int ch = 0; ch < numChannels; ++ch)
    for (int i = 0; i < numSamples; ++i)
      if (!std::isfinite(channels[ch][i]))
        channels[ch][i] = 0.0f;

  // Stage 3: Chain Parallel Dry/Wet blend (0..100%) when < 100%.
  const float mixPct = chainMix.load(std::memory_order_relaxed);
  if (mixPct < 99.9f && numSamples <= dryBuffer.getNumSamples()) {
    const float w = mixPct * 0.01f;
    const float d = 1.0f - w;
    for (int ch = 0; ch < numChannels; ++ch) {
      const float *dry = dryBuffer.getReadPointer(ch);
      for (int i = 0; i < numSamples; ++i)
        channels[ch][i] = channels[ch][i] * w + dry[i] * d;
    }
  }

  // Stage 3: Mix-Check Monitor Matrix (0=Stereo, 1=Side, 2=Phone 300-3.2kHz, 3=Sub <120Hz).
  // Safety invariant: strictly bypassed during offline DAW export (isNonRealtime() == true).
  const int monMode = isNonRealtime() ? 0 : monitorMode.load(std::memory_order_relaxed);
  if (monMode == 1 && numChannels >= 2) {
    for (int i = 0; i < numSamples; ++i) {
      const float s = 0.5f * (channels[0][i] - channels[1][i]);
      channels[0][i] = s;
      channels[1][i] = -s;
    }
  } else if (monMode == 2) {
    for (int i = 0; i < numSamples; ++i) {
      const float m = numChannels >= 2 ? 0.5f * (channels[0][i] + channels[1][i]) : channels[0][i];
      const float y = monLp[0].process(monHp[0].process(m));
      for (int ch = 0; ch < numChannels; ++ch)
        channels[ch][i] = y;
    }
  } else if (monMode == 3) {
    for (int i = 0; i < numSamples; ++i) {
      const float m = numChannels >= 2 ? 0.5f * (channels[0][i] + channels[1][i]) : channels[0][i];
      const float y = monSub[0].process(m);
      for (int ch = 0; ch < numChannels; ++ch)
        channels[ch][i] = y;
    }
  }

  // Safety Invariant S1: Mute speaker monitor during Standalone live ZAI DIEU capture (zero acoustic feedback loop).
  if (shouldMuteMonitorForCapture()) {
    for (int ch = 0; ch < numChannels; ++ch)
      juce::FloatVectorOperations::clear(channels[ch], numSamples);
  }

  // ZAI DIEU dry audition playback (only when not routing through mix chain).
  if (zaiPlaying.load(std::memory_order_acquire) &&
      !zaiRouteThruChain.load(std::memory_order_acquire)) {
    const juce::SpinLock::ScopedTryLockType lock(zaiLock);
    if (lock.isLocked()) {
      int pos = zaiPlayPos.load(std::memory_order_relaxed);
      const int len = juce::jmin(zaiPlayLen.load(std::memory_order_relaxed),
                                 (int)zaiPlayBuf.size());
      for (int i = 0; i < numSamples; ++i) {
        const float s = pos < len ? zaiPlayBuf[(size_t)pos++] : 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
          channels[ch][i] = s;
      }
      zaiPlayPos.store(pos, std::memory_order_release);
      if (pos >= len)
        zaiPlaying.store(false, std::memory_order_release);
    }
  }

  if (spectrumWanted.load())
    pushSpectrum(channels, numChannels, numSamples);

  const float outPeak = peakOf(channels, numChannels, numSamples);
  storeMax(meters.outPeak, outPeak);
  loudness.process(main.getArrayOfReadPointers(), numChannels, numSamples);
  updateLinkAnalysis(channels, numChannels, numSamples);

  if (hubSlot != nullptr) {
    hubSlot->shortTerm.store(loudness.getShortTermLufs());
    hubSlot->integrated.store(loudness.getIntegratedLufs());
    const float db = juce::Decibels::gainToDecibels(outPeak, -100.0f);
    if (db > hubSlot->peakDb.load())
      hubSlot->peakDb.store(db);
  }

  // Publish live telemetry & trigger message-thread poll if MCP sent a new command (lock-free).
  if (mcpSlot >= 0) {
    const float peakDbNow = juce::Decibels::gainToDecibels(outPeak, -100.0f);
    mcp::McpBridge::get().updateTelemetry(
        mcpSlot, getRole(), getBusGroup(), loudness.getShortTermLufs(),
        peakDbNow, pSpaceOn != nullptr && pSpaceOn->load() > 0.5f,
        pSpaceX != nullptr ? pSpaceX->load() : 0.0f,
        pSpaceY != nullptr ? pSpaceY->load() : 0.22f,
        pSpaceZ != nullptr ? pSpaceZ->load() : 0.0f, (float)ctx.bpm,
        ctx.playing);
    if (mcp::McpBridge::get().latestCommandSeq() != mcpLastSeq &&
        !mcpPollScheduled.exchange(true, std::memory_order_acq_rel)) {
      juce::MessageManager::callAsync([this, alive = aliveToken] {
        if (!alive->load(std::memory_order_acquire))
          return;
        mcpPollScheduled.store(false, std::memory_order_release);
        pollMcpCommands();
      });
    }
  }
}

void TTMixProcessor::pollMcpCommands() {
  mcp::McpCommand cmd;
  auto &bridge = mcp::McpBridge::get();
  while (bridge.pollCommand(mcpLastSeq, mcpSlot,
                            mcp::InstanceKind::BepAnhTrung1, cmd)) {
    const auto kind = (mcp::CmdKind)cmd.cmd;
    if (kind == mcp::CmdKind::SetParam) {
      if (auto *p = apvts.getParameter(juce::String(cmd.textA)))
        p->setValueNotifyingHost(p->convertTo0to1(cmd.f0));
    } else if (kind == mcp::CmdKind::LoadPreset) {
      const juce::String name(cmd.textA);
      const auto all = presets.getPresets(getRole(), getInstrument());
      for (const auto &e : all) {
        if (e.name.equalsIgnoreCase(name) || e.name.containsIgnoreCase(name)) {
          presets.load(e);
          break;
        }
      }
    } else if (kind == mcp::CmdKind::SetSpatial3D) {
      auto setP = [this](const juce::String &id, float val) {
        if (auto *p = apvts.getParameter(id))
          p->setValueNotifyingHost(p->convertTo0to1(val));
      };
      setP(ids::spaceOn, cmd.f0 > 0.5f ? 1.0f : 0.0f);
      setP(ids::spaceX, juce::jlimit(-1.0f, 1.0f, cmd.f1));
      setP(ids::spaceY, juce::jlimit(-1.0f, 1.0f, cmd.f2));
      setP(ids::spaceZ, juce::jlimit(-1.0f, 1.0f, cmd.f3));
      setP(ids::spaceOrbit, juce::jlimit(0.0f, 100.0f, cmd.f4));
    } else if (kind == mcp::CmdKind::SetBusVca) {
      setBusGroup(cmd.i0);
      if (cmd.i0 > 0 && cmd.i0 <= InstanceHub::numBuses)
        InstanceHub::get()
            .bus(cmd.i0 - 1)
            .trimDb.store(juce::jlimit(-12.0f, 6.0f, cmd.f0),
                          std::memory_order_relaxed);
    } else if (kind == mcp::CmdKind::PlayNotes) {
      clearUiKeyNotes();
      const int cnt = juce::jlimit(0, 8, cmd.i0);
      if (cnt > 0) {
        if (auto *pMidi = apvts.getParameter("tune_midi"))
          pMidi->setValueNotifyingHost(1.0f);
        for (int i = 0; i < cnt; ++i)
          setUiKeyNote((int)cmd.notes[i], true);
        if (cmd.i1 > 0) {
          juce::Timer::callAfterDelay(
              juce::jlimit(50, 10000, cmd.i1),
              [this, alive = aliveToken] {
                if (alive->load(std::memory_order_acquire))
                  clearUiKeyNotes();
              });
        }
      }
    }
  }
}

juce::AudioProcessorParameter *TTMixProcessor::getBypassParameter() const {
  return apvts.getParameter(ids::bypass);
}

int TTMixProcessor::getRole() const noexcept {
  return juce::roundToInt(pRole->load());
}

int TTMixProcessor::getGenre() const noexcept {
  return juce::roundToInt(pGenre->load());
}

int TTMixProcessor::getInstrument() const noexcept {
  return juce::roundToInt(pInstrument->load());
}

float TTMixProcessor::readParam(const char *id) const noexcept {
  if (auto *v = apvts.getRawParameterValue(id))
    return v->load();
  return 0.0f;
}

float TTMixProcessor::popModuleMeter(int index) noexcept {
  return juce::isPositiveAndBelow(index, (int)slots.size())
             ? slots[(size_t)index].dsp->popMeter()
             : 0.0f;
}

dsp::ModuleDsp *TTMixProcessor::getModuleDsp(int index) noexcept {
  return juce::isPositiveAndBelow(index, (int)slots.size())
             ? slots[(size_t)index].dsp.get()
             : nullptr;
}

void TTMixProcessor::setBusGroup(int g) noexcept {
  if (hubSlot == nullptr)
    return;
  const int clamped = juce::jlimit(0, InstanceHub::numBuses, g);
  hubSlot->busGroup.store(clamped, std::memory_order_relaxed);
  hubSlot->colourArgb.store(
      dsp::colourForRoleAndBus(getRole(), getInstrument(),
                               (dsp::BusGroup)clamped),
      std::memory_order_relaxed);
}

void TTMixProcessor::updateTrackProperties(const TrackProperties &properties) {
  if (properties.colour.has_value() && hubSlot != nullptr) {
    hubSlot->dawColourArgb.store(properties.colour->getARGB(),
                                 std::memory_order_relaxed);
    hubSlot->hasDawColour.store(true, std::memory_order_relaxed);
  }
  if (properties.name.has_value()) {
    trackName = *properties.name;
    if (mcpSlot >= 0)
      mcp::McpBridge::get().setName(mcpSlot, trackName.toRawUTF8());
    const auto cls = dsp::classifyTrackName(trackName.toStdString());
    if (hubSlot != nullptr) {
      if (cls.matched) {
        hubSlot->busGroup.store((int)cls.bus, std::memory_order_relaxed);
        hubSlot->colourArgb.store(cls.colourArgb, std::memory_order_relaxed);
      } else {
        const auto defBus =
            dsp::defaultBusForRole(getRole(), getInstrument());
        hubSlot->busGroup.store((int)defBus, std::memory_order_relaxed);
        hubSlot->colourArgb.store(
            hubSlot->hasDawColour.load(std::memory_order_relaxed)
                ? hubSlot->dawColourArgb.load(std::memory_order_relaxed)
                : dsp::colourForRoleAndBus(getRole(), getInstrument(), defBus),
            std::memory_order_relaxed);
      }
    }
    const bool shouldAutoRole =
        cls.matched && !stateLoaded.load(std::memory_order_relaxed) &&
        !autoClassifiedOnce.exchange(true);
    juce::MessageManager::callAsync(
        [this, alive = aliveToken, slot = hubSlot, name = trackName, cls,
         shouldAutoRole] {
          if (!alive->load(std::memory_order_acquire))
            return;
          InstanceHub::get().setName(slot, name);
          if (shouldAutoRole) {
            if (auto *pR = apvts.getParameter(ids::role))
              pR->setValueNotifyingHost(pR->convertTo0to1((float)cls.role));
            if (cls.role == (int)Role::Instrument)
              if (auto *pI = apvts.getParameter(ids::instrument))
                pI->setValueNotifyingHost(
                    pI->convertTo0to1((float)cls.instrument));
          }
        });
  }
}

// ---- Module chain
// -------------------------------------------------------------------

TTMixProcessor::Chain TTMixProcessor::defaultChain() {
  return {moduleIndex("denoise"), moduleIndex("deplosive"), moduleIndex("tune"),
          moduleIndex("rider"),   moduleIndex("eq"),        moduleIndex("comp"),
          moduleIndex("deess"),   moduleIndex("sat"),       moduleIndex("reverb"),
          moduleIndex("doubler"), moduleIndex("lim")};
}

TTMixProcessor::Chain TTMixProcessor::parseChain(const juce::String &text) {
  if (text.isEmpty())
    return {};

  auto tokens = juce::StringArray::fromTokens(text, ",", {});
  tokens.trim();

  Chain chain;
  for (const auto &t : tokens) {
    const int id = moduleIndex(t.toRawUTF8());
    if (id >= 0 && std::find(chain.begin(), chain.end(), id) == chain.end() &&
        (int)chain.size() < maxChain)
      chain.push_back(id);
  }
  return chain;
}

juce::String TTMixProcessor::chainToString(const Chain &chain) {
  juce::StringArray names;
  for (int id : chain)
    if (juce::isPositiveAndBelow(id, numModules()))
      names.add(modules()[(size_t)id].key);
  return names.joinIntoString(",");
}

TTMixProcessor::Chain TTMixProcessor::getChain() const {
  if (!apvts.state.hasProperty(orderProperty))
    return defaultChain();
  return parseChain(apvts.state.getProperty(orderProperty).toString());
}

void TTMixProcessor::setChain(const Chain &chain) {
  // Undoable; the tree listener pushes the new chain to the audio thread.
  apvts.state.setProperty(orderProperty, chainToString(chain), &undoManager);
}

int TTMixProcessor::latencyOf(const Chain &chain) const {
  int latency = 0;
  for (int id : chain)
    latency += juce::jmax(0, slots[(size_t)id].dsp->getLatencySamples());
  return latency;
}

void TTMixProcessor::syncChainFromState() {
  const auto chain = getChain();
  {
    const juce::SpinLock::ScopedLockType sl(chainLock);
    pending.count = (int)juce::jmin((size_t)maxChain, chain.size());
    for (int i = 0; i < pending.count; ++i)
      pending.ids[(size_t)i] = chain[(size_t)i];
    pendingVersion.fetch_add(1);
  }
  chainEdits.fetch_add(1);

  double tail = 0.0;
  for (int id : chain) {
    const juce::String key(modules()[(size_t)id].key);
    if (key == "reverb")
      tail = juce::jmax(tail, 12.0);
    else if (key == "delay" || key == "throw")
      tail = juce::jmax(tail, 8.0);
  }
  tailSeconds.store(tail);

  const int latency = latencyOf(chain);
  if (latency != getLatencySamples())
    setLatencySamples(latency);
}

// ---- Extra state
// --------------------------------------------------------------------

void TTMixProcessor::setExtraState(const juce::String &key,
                                   const juce::String &value) {
  apvts.state.getOrCreateChildWithName("Extra", nullptr)
      .setProperty(key, value, nullptr);
}

juce::String TTMixProcessor::getExtraState(const juce::String &key) const {
  return apvts.state.getChildWithName("Extra").getProperty(key).toString();
}

void TTMixProcessor::setReference(const std::array<float, 10> &bands,
                                  const juce::String &name) {
  juce::StringArray values;
  for (float b : bands)
    values.add(juce::String(b, 2));
  setExtraState("refBands", values.joinIntoString(","));
  setExtraState("refName", name);
  applyExtraState();
}

void TTMixProcessor::clearReference() {
  setExtraState("refBands", {});
  setExtraState("refName", {});
  applyExtraState();
}

bool TTMixProcessor::getReference(std::array<float, 10> &bands,
                                  juce::String &name) const {
  auto values =
      juce::StringArray::fromTokens(getExtraState("refBands"), ",", {});
  name = getExtraState("refName");
  if (values.size() != (int)bands.size()) {
    bands.fill(-100.0f);
    return false;
  }
  for (size_t i = 0; i < bands.size(); ++i)
    bands[i] = values[(int)i].getFloatValue();
  return true;
}

void TTMixProcessor::applyExtraState() {
  std::array<float, 10> bands{};
  juce::String name;
  getReference(bands, name);
  if (auto *dsp = getModuleDsp(moduleIndex("refmatch")))
    dsp->setExtraData(bands.data(), (int)bands.size());
}

// ---- State
// --------------------------------------------------------------------------

std::unique_ptr<juce::XmlElement> TTMixProcessor::createStateXml() {
  auto state = apvts.copyState();
  state.setProperty(orderProperty, chainToString(getChain()), nullptr);
  state.setProperty(presetProperty, presets.getCurrentName(), nullptr);
  state.setProperty("pluginVersion", JucePlugin_VersionString, nullptr);
  if (hubSlot != nullptr) {
    state.setProperty("virtualBusGroup",
                      hubSlot->busGroup.load(std::memory_order_relaxed),
                      nullptr);
    juce::StringArray trims;
    auto &hub = InstanceHub::get();
    for (int b = 0; b < InstanceHub::numBuses; ++b)
      trims.add(juce::String(hub.bus(b).trimDb.load(std::memory_order_relaxed),
                             2));
    state.setProperty("virtualBusTrims", trims.joinIntoString(","), nullptr);
  }
  return state.createXml();
}

bool TTMixProcessor::loadStateFromXml(const juce::XmlElement &xml,
                                      bool keepRole) {
  if (!xml.hasTagName(apvts.state.getType()))
    return false;

  auto tree = juce::ValueTree::fromXml(xml);
  if (!tree.isValid())
    return false;

  const int role = getRole(), instrument = getInstrument(), genre = getGenre();
  apvts.replaceState(tree);
  syncChainFromState();

  if (tree.hasProperty(presetProperty))
    presets.setCurrentName(tree.getProperty(presetProperty).toString());

  if (hubSlot != nullptr && tree.hasProperty("virtualBusGroup")) {
    setBusGroup((int)tree.getProperty("virtualBusGroup"));
  }
  if (tree.hasProperty("virtualBusTrims")) {
    const auto trims = juce::StringArray::fromTokens(
        tree.getProperty("virtualBusTrims").toString(), ",", {});
    auto &hub = InstanceHub::get();
    for (int b = 0; b < InstanceHub::numBuses && b < trims.size(); ++b)
      hub.bus(b).trimDb.store(
          juce::jlimit(-12.0f, 6.0f, trims[b].getFloatValue()),
          std::memory_order_relaxed);
  }

  if (keepRole) {
    if (auto *param = apvts.getParameter(ids::role))
      param->setValueNotifyingHost(param->convertTo0to1((float)role));
    if (auto *param = apvts.getParameter(ids::instrument))
      param->setValueNotifyingHost(param->convertTo0to1((float)instrument));
    if (auto *param = apvts.getParameter(ids::genre))
      param->setValueNotifyingHost(param->convertTo0to1((float)genre));
  }

  applyExtraState();
  return true;
}

void TTMixProcessor::getStateInformation(juce::MemoryBlock &destData) {
  if (auto xml = createStateXml())
    copyXmlToBinary(*xml, destData);
}

void TTMixProcessor::setStateInformation(const void *data, int sizeInBytes) {
  stateLoaded.store(true, std::memory_order_relaxed);
  if (auto xml = getXmlFromBinary(data, sizeInBytes))
    loadStateFromXml(*xml, false);
}

// ---- A/B
// ----------------------------------------------------------------------------

void TTMixProcessor::selectAB(int slot) {
  slot = juce::jlimit(0, 1, slot);
  if (slot == abActive)
    return;

  abStates[(size_t)abActive] = apvts.copyState();
  abStates[(size_t)abActive].setProperty(orderProperty,
                                         chainToString(getChain()), nullptr);

  if (abStates[(size_t)slot].isValid()) {
    undoManager.beginNewTransaction();
    apvts.replaceState(abStates[(size_t)slot].createCopy());
    syncChainFromState();
    applyExtraState();
  }

  abActive = slot;
}

void TTMixProcessor::startZaiCapture() {
  const juce::SpinLock::ScopedLockType lock(zaiLock);
  zaiPlaying.store(false);
  zaiCaptureReady.store(false);
  zaiCaptureLen.store(0);
  if (!zaiCaptureBuf.empty())
    zaiCapturing.store(true);
}

void TTMixProcessor::stopZaiCapture() {
  const juce::SpinLock::ScopedLockType lock(zaiLock);
  zaiCapturing.store(false);
  if (zaiCaptureLen.load() > 0)
    zaiCaptureReady.store(true);
}

bool TTMixProcessor::consumeZaiCapture(std::vector<float> &outMono,
                                       double &outSampleRate) {
  if (zaiCapturing.load() || !zaiCaptureReady.exchange(false))
    return false;
  const juce::SpinLock::ScopedLockType lock(zaiLock);
  const int len = juce::jmin(zaiCaptureLen.load(), (int)zaiCaptureBuf.size());
  if (len <= 0)
    return false;
  outMono.assign(zaiCaptureBuf.begin(), zaiCaptureBuf.begin() + len);
  outSampleRate = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
  return true;
}

void TTMixProcessor::commitZaiBuffer(const std::vector<float> &mono) {
  if (mono.empty())
    return;
  const juce::SpinLock::ScopedLockType lock(zaiLock);
  const int len = (int)std::min(mono.size(), zaiPlayBuf.size());
  if (len <= 0)
    return;
  std::copy(mono.begin(), mono.begin() + len, zaiPlayBuf.begin());
  zaiPlayLen.store(len);
}

void TTMixProcessor::startZaiPreview(const std::vector<float> &mono,
                                     int startSample) {
  if (mono.empty())
    return;
  const juce::SpinLock::ScopedLockType lock(zaiLock);
  zaiCapturing.store(false);
  const int len = (int)std::min(mono.size(), zaiPlayBuf.size());
  if (len <= 0)
    return;
  std::copy(mono.begin(), mono.begin() + len, zaiPlayBuf.begin());
  zaiPlayLen.store(len);
  zaiPlayPos.store(juce::jlimit(0, len - 1, startSample));
  zaiPlaying.store(true);
}

void TTMixProcessor::stopZaiPreview() { zaiPlaying.store(false); }

void TTMixProcessor::clearZaiBuffers() {
  zaiPlaying.store(false);
  zaiCapturing.store(false);
  zaiHostSync.store(false);
  const juce::SpinLock::ScopedLockType lock(zaiLock);
  zaiCaptureReady.store(false);
  zaiCaptureLen.store(0);
  zaiPlayLen.store(0);
  zaiPlayPos.store(0);
  zaiCaptureOriginSample.store(0);
}

// ---- Standalone Studio Player & Offline Mix Bounce
// --------------------------------------

void TTMixProcessor::analyzeBufferForAuto(const juce::AudioBuffer<float> &buf,
                                          double sr) {
  const int n = buf.getNumSamples();
  const int nch = buf.getNumChannels();
  if (n <= 0 || nch <= 0 || sr <= 0.0)
    return;

  std::array<dsp::Biquad, 6> filters;
  std::array<double, 6> bandSq{};
  for (int k = 0; k < 6; ++k)
    filters[(size_t)k].set(
        dsp::BiquadCoeffs::bandPass(sr, InstanceHub::bandCentres[k], 1.41));

  double totalSq = 0.0;
  float peak = 0.0f;
  const int step = n > (int)(sr * 30.0) ? 2 : 1; // fast scan on long songs
  int count = 0;
  const float *L = buf.getReadPointer(0);
  const float *R = nch > 1 ? buf.getReadPointer(1) : L;

  for (int i = 0; i < n; i += step) {
    const float m = 0.5f * (L[i] + R[i]);
    peak = std::max(peak, std::max(std::abs(L[i]), std::abs(R[i])));
    totalSq += (double)m * (double)m;
    for (int k = 0; k < 6; ++k) {
      const float y = filters[(size_t)k].process(m);
      bandSq[(size_t)k] += (double)y * (double)y;
    }
    ++count;
  }

  const float rmsDb =
      count > 0 ? juce::Decibels::gainToDecibels(
                      (float)std::sqrt(totalSq / (double)count), -100.0f)
                : -100.0f;
  offlineLufs.store(rmsDb);
  offlinePeakDb.store(juce::Decibels::gainToDecibels(peak, -100.0f));
  for (int k = 0; k < 6; ++k) {
    const float bDb =
        count > 0
            ? juce::Decibels::gainToDecibels(
                  (float)std::sqrt(bandSq[(size_t)k] / (double)count), -100.0f)
            : -100.0f;
    offlineBands[(size_t)k].store(bDb);
  }
}

bool TTMixProcessor::loadStandaloneAudio(const juce::File &file,
                                         juce::String &outName) {
  juce::AudioFormatManager fm;
  fm.registerBasicFormats();
  std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(file));
  if (r == nullptr || r->lengthInSamples <= 0)
    return false;

  const int n = (int)std::min<juce::int64>(
      r->lengthInSamples, (juce::int64)(r->sampleRate * 600.0)); // up to 10 min
  const int ch = std::min(2, std::max(1, (int)r->numChannels));
  juce::AudioBuffer<float> tmp(2, n);
  r->read(&tmp, 0, n, 0, true, ch > 1);
  if (ch == 1)
    tmp.copyFrom(1, 0, tmp, 0, 0, n);

  // Resample to currentSampleRate if needed so playback pitch & speed are
  // exact.
  const double targetSr =
      currentSampleRate > 0.0 ? currentSampleRate : r->sampleRate;
  juce::AudioBuffer<float> resampled;
  if (std::abs(r->sampleRate - targetSr) > 1.0) {
    const double ratio = targetSr / r->sampleRate;
    const int outN = std::max(1, (int)std::lround((double)n * ratio));
    resampled.setSize(2, outN);
    for (int c = 0; c < 2; ++c) {
      dsp::kaiser_resampler::resampleKaiserSinc(
          tmp.getReadPointer(c), n, r->sampleRate,
          resampled.getWritePointer(c), outN, targetSr);
    }
  } else {
    resampled = std::move(tmp);
  }

  analyzeBufferForAuto(resampled, targetSr);
  {
    const juce::SpinLock::ScopedLockType lock(standaloneLock);
    standalonePlaying.store(false);
    standaloneBuf = std::move(resampled);
    standaloneFileSr = targetSr;
    standaloneFileName = file.getFileName();
    standaloneLen.store(standaloneBuf.getNumSamples());
    standalonePos.store(0);
  }
  outName = file.getFileName();
  return true;
}

bool TTMixProcessor::loadStandaloneFromMono(const std::vector<float> &mono,
                                            double sr,
                                            const juce::String &name) {
  if (mono.empty())
    return false;
  const int n = (int)mono.size();
  juce::AudioBuffer<float> tmp(2, n);
  tmp.copyFrom(0, 0, mono.data(), n);
  tmp.copyFrom(1, 0, mono.data(), n);
  analyzeBufferForAuto(tmp, sr > 0.0 ? sr : 48000.0);
  {
    const juce::SpinLock::ScopedLockType lock(standaloneLock);
    standalonePlaying.store(false);
    standaloneBuf = std::move(tmp);
    standaloneFileSr = sr > 0.0 ? sr : 48000.0;
    standaloneFileName = name;
    standaloneLen.store(n);
    standalonePos.store(0);
  }
  return true;
}

void TTMixProcessor::clearStandaloneAudio() {
  standalonePlaying.store(false);
  {
    const juce::SpinLock::ScopedLockType lock(standaloneLock);
    standaloneLen.store(0);
    standalonePos.store(0);
    standaloneFileName.clear();
    standaloneBuf.setSize(0, 0);
  }
  offlineLufs.store(-100.0f);
  offlinePeakDb.store(-100.0f);
  for (auto &b : offlineBands)
    b.store(-100.0f);
}

void TTMixProcessor::setStandalonePlaying(bool on) noexcept {
  if (on && standaloneLen.load() > 0) {
    zaiPlaying.store(false);
    if (standalonePos.load() >= standaloneLen.load())
      standalonePos.store(0);
    standalonePlaying.store(true);
  } else {
    standalonePlaying.store(false);
  }
}

void TTMixProcessor::seekStandaloneNorm(double norm01) noexcept {
  const int len = standaloneLen.load();
  if (len > 0)
    standalonePos.store(
        (int)std::clamp(norm01 * (double)len, 0.0, (double)(len - 1)));
}

double TTMixProcessor::getStandaloneProgress() const noexcept {
  const int len = standaloneLen.load();
  return len > 0
             ? std::clamp((double)standalonePos.load() / (double)len, 0.0, 1.0)
             : 0.0;
}

double TTMixProcessor::getStandaloneDurationSec() const noexcept {
  const int len = standaloneLen.load();
  return (len > 0 && standaloneFileSr > 0.0) ? (double)len / standaloneFileSr
                                             : 0.0;
}

juce::String TTMixProcessor::getStandaloneName() const {
  const juce::SpinLock::ScopedLockType lock(standaloneLock);
  return standaloneFileName;
}

bool TTMixProcessor::exportStandaloneMixWav(const juce::File &destFile) {
  juce::AudioBuffer<float> srcCopy;
  double sr = 48000.0;
  {
    const juce::SpinLock::ScopedLockType lock(standaloneLock);
    if (standaloneBuf.getNumSamples() <= 0)
      return false;
    srcCopy.makeCopyOf(standaloneBuf);
    sr = standaloneFileSr > 0.0 ? standaloneFileSr : 48000.0;
  }

  auto stateXml = createStateXml();
  if (stateXml == nullptr)
    return false;

  // Render offline through an isolated processor clone so live audio never
  // glitches.
  auto clone = std::make_unique<TTMixProcessor>();
  clone->loadStateFromXml(*stateXml, false);
  constexpr int block = 512;
  clone->prepareToPlay(sr, block);

  const int nTotal = srcCopy.getNumSamples();
  const int latency = clone->getLatencySamples();
  const int tail = (int)std::lround(
      sr * std::clamp(clone->getTailLengthSeconds(), 0.0, 2.0));
  const int renderTotal = nTotal + latency + tail;

  juce::AudioBuffer<float> outBuf(2, nTotal);
  outBuf.clear();
  juce::AudioBuffer<float> chunk(2, block);
  juce::MidiBuffer midi;

  for (int pos = 0; pos < renderTotal; pos += block) {
    const int n = std::min(block, renderTotal - pos);
    chunk.setSize(2, n, false, false, true);
    for (int c = 0; c < 2; ++c) {
      float *dst = chunk.getWritePointer(c);
      const float *src = srcCopy.getReadPointer(c);
      for (int i = 0; i < n; ++i)
        dst[i] = (pos + i < nTotal) ? src[pos + i] : 0.0f;
    }
    midi.clear();
    clone->processBlock(chunk, midi);

    for (int i = 0; i < n; ++i) {
      const int outIdx = pos + i - latency;
      if (outIdx >= 0 && outIdx < nTotal) {
        outBuf.setSample(0, outIdx, chunk.getSample(0, i));
        outBuf.setSample(1, outIdx, chunk.getSample(1, i));
      }
    }
  }

  juce::File f = destFile.hasFileExtension(".wav")
                     ? destFile
                     : destFile.withFileExtension(".wav");
  f.deleteFile();
  juce::WavAudioFormat wav;
  if (auto s = f.createOutputStream()) {
    std::unique_ptr<juce::AudioFormatWriter> w(
        wav.createWriterFor(s.get(), sr, 2, 24, {}, 0));
    if (w != nullptr) {
      s.release();
      w->writeFromAudioSampleBuffer(outBuf, 0, outBuf.getNumSamples());
      return true;
    }
  }
  return false;
}

// ---- Context-Aware Per-Module AUTO Engine
// -----------------------------------------------

void TTMixProcessor::autoMixChain() {
  const auto chain = getChain();
  for (int modIdx : chain)
    if (!isModuleLocked(modIdx))
      autoTuneModule(modIdx);
  setLevelMatch(true);
}

void TTMixProcessor::pushOnsetEnergy(const float *const *ch, int nch,
                                     int n) noexcept {
  const int hopSamples = std::max(64, (int)std::lround(currentSampleRate * 0.01));
  for (int i = 0; i < n; ++i) {
    float s = ch[0][i];
    if (nch > 1)
      s = 0.5f * (s + ch[1][i]);
    onsetAccSq += s * s;
    if (++onsetAccCount >= hopSamples) {
      const float rms = std::sqrt(onsetAccSq / (float)onsetAccCount);
      const float flux = std::max(0.0f, rms - onsetPrevRms);
      onsetPrevRms = 0.65f * onsetPrevRms + 0.35f * rms;
      const int wp = onsetWritePos.load(std::memory_order_relaxed);
      onsetRing[(size_t)(wp % bpmRingSize)].store(flux, std::memory_order_relaxed);
      onsetWritePos.store(wp + 1, std::memory_order_relaxed);
      onsetAccSq = 0.0f;
      onsetAccCount = 0;
    }
  }
}

double TTMixProcessor::detectAudioBpm() const {
  const int total = std::min(bpmRingSize, onsetWritePos.load(std::memory_order_relaxed));
  if (total < 160)
    return 0.0;
  std::array<float, bpmRingSize> seq{};
  const int start = onsetWritePos.load(std::memory_order_relaxed) - total;
  double energy = 0.0;
  for (int i = 0; i < total; ++i) {
    const float v = onsetRing[(size_t)(((start + i) % bpmRingSize + bpmRingSize) % bpmRingSize)]
                        .load(std::memory_order_relaxed);
    seq[(size_t)i] = v;
    energy += (double)v * (double)v;
  }
  if (energy < 1.0e-6)
    return 0.0;

  double bestScore = -1.0;
  double bestBpm = 120.0;
  for (int bpm = 65; bpm <= 185; ++bpm) {
    const int lag = (int)std::lround(6000.0 / (double)bpm);
    if (lag < 10 || lag >= total / 2)
      continue;
    double corr = 0.0;
    int cnt = 0;
    for (int i = 0; i + lag < total; ++i) {
      corr += (double)seq[(size_t)i] * (double)seq[(size_t)(i + lag)];
      ++cnt;
    }
    if (cnt > 0)
      corr /= (double)cnt;
    const int lag2 = lag * 2;
    if (lag2 < total) {
      double corr2 = 0.0;
      int cnt2 = 0;
      for (int i = 0; i + lag2 < total; ++i) {
        corr2 += (double)seq[(size_t)i] * (double)seq[(size_t)(i + lag2)];
        ++cnt2;
      }
      if (cnt2 > 0)
        corr += 0.5 * (corr2 / (double)cnt2);
    }
    const double prior = 1.0 - 0.12 * std::abs((double)bpm - 118.0) / 70.0;
    const double score = corr * prior;
    if (score > bestScore) {
      bestScore = score;
      bestBpm = (double)bpm;
    }
  }
  return bestScore > 1.0e-7 ? bestBpm : 0.0;
}

void TTMixProcessor::applyEasyMacros(float clarity01, float warmth01,
                                     float fullness01) {
  auto setP = [this](const char *id, float val) {
    if (auto *p = apvts.getParameter(id))
      p->setValueNotifyingHost(p->convertTo0to1(val));
  };
  const float c = std::clamp(clarity01, 0.0f, 1.0f);
  const float w = std::clamp(warmth01, 0.0f, 1.0f);
  const float f = std::clamp(fullness01, 0.0f, 1.0f);
  undoManager.beginNewTransaction();
  setP(ids::eqBand(2, "gain").toRawUTF8(), -0.5f - c * 4.0f);
  setP(ids::eqBand(4, "gain").toRawUTF8(), c * 3.8f);
  setP("air_gain", c * 4.5f);
  setP("sat_drive", w * 14.0f);
  setP(ids::eqBand(1, "gain").toRawUTF8(), (w - 0.35f) * 3.5f);
  setP("comp_threshold", -12.0f - f * 14.0f);
  setP("comp_makeup", f * 5.0f);
  setP("lim_input", f * 5.0f);
}

juce::String TTMixProcessor::getSmartAlertSummary() const {
  const float tp = loudness.getTruePeakDb();
  if (tp > -0.2f)
    return juce::String::fromUTF8("Peak cao (> -0.2 dBTP)");
  if (hubSlot != nullptr) {
    const float mud = hubSlot->bands[1].load() - hubSlot->bands[2].load();
    if (hubSlot->bands[1].load() > -50.0f && mud > 4.5f)
      return juce::String::fromUTF8("D\xc6\xb0 \xc4\x91\xe1\xbb\xa5" "c 250 Hz");
    const float harsh = hubSlot->bands[4].load() - hubSlot->bands[2].load();
    if (hubSlot->bands[4].load() > -50.0f && harsh > 4.0f)
      return juce::String::fromUTF8("Ch\xc3\xb3i 3.5 kHz");
  }
  return juce::String::fromUTF8("\xe1\xbb\x94n \xc4\x91\xe1\xbb\x8bnh");
}

void TTMixProcessor::applySmartAlertFix() {
  auto setP = [this](const char *id, float val) {
    if (auto *p = apvts.getParameter(id))
      p->setValueNotifyingHost(p->convertTo0to1(val));
  };
  undoManager.beginNewTransaction();
  const float tp = loudness.getTruePeakDb();
  if (tp > -0.2f) {
    setP("lim_on", 1.0f);
    setP("lim_ceiling", -1.0f);
    return;
  }
  if (hubSlot != nullptr) {
    const float mud = hubSlot->bands[1].load() - hubSlot->bands[2].load();
    if (hubSlot->bands[1].load() > -50.0f && mud > 4.5f) {
      setP("eq_on", 1.0f);
      setP(ids::eqBand(2, "freq").toRawUTF8(), 260.0f);
      setP(ids::eqBand(2, "gain").toRawUTF8(), -3.5f);
      return;
    }
    const float harsh = hubSlot->bands[4].load() - hubSlot->bands[2].load();
    if (hubSlot->bands[4].load() > -50.0f && harsh > 4.0f) {
      setP("eq_on", 1.0f);
      setP(ids::eqBand(4, "freq").toRawUTF8(), 3400.0f);
      setP(ids::eqBand(4, "gain").toRawUTF8(), -2.8f);
      return;
    }
  }
  autoMixChain();
}

void TTMixProcessor::autoTuneModule(int moduleIndex) {
  const auto &reg = dsp::moduleRegistry();
  if (!juce::isPositiveAndBelow(moduleIndex, (int)reg.size()))
    return;

  const auto &mod = reg[(size_t)moduleIndex];
  const juce::String key(mod.key);
  const int role = getRole();
  const int inst = getInstrument();
  const int genre = getGenre();

  // Gather live audio stats if playing, else fall back to offline analyzed
  // buffer, else clean defaults.
  float lufs = loudness.getShortTermLufs();
  if (lufs < -65.0f)
    lufs = loudness.getIntegratedLufs();
  if (lufs < -65.0f)
    lufs = offlineLufs.load();
  if (lufs < -65.0f)
    lufs = (role == (int)Role::Master) ? -14.0f : -20.0f;

  float peakDb = loudness.getTruePeakDb();
  if (peakDb < -65.0f)
    peakDb = offlinePeakDb.load();
  if (peakDb < -65.0f)
    peakDb = lufs + 9.0f;

  std::array<float, 6> bands{};
  bool haveLiveBands = false;
  if (hubSlot != nullptr) {
    for (int k = 0; k < 6; ++k) {
      bands[(size_t)k] = hubSlot->bands[(size_t)k].load();
      if (bands[(size_t)k] > -65.0f)
        haveLiveBands = true;
    }
  }
  if (!haveLiveBands)
    for (int k = 0; k < 6; ++k)
      bands[(size_t)k] = offlineBands[(size_t)k].load();

  const float crestDb = std::clamp(peakDb - lufs, 3.0f, 20.0f);
  const float refMid = bands[2] > -65.0f ? bands[2] : -24.0f;
  const float mudExcess = (bands[0] > -65.0f ? bands[0] : refMid) - refMid;
  const float harshExcess = (bands[4] > -65.0f ? bands[4] : refMid) - refMid;
  const float sibExcess = (bands[5] > -65.0f ? bands[5] : refMid) - refMid;
  const float airDeficit =
      refMid - (bands[5] > -65.0f ? bands[5] : refMid - 5.0f);

  const bool isTrapOrRap = (genre == (int)dsp::rules::HipHop);
  const bool isBalladOrAcoustic =
      (genre == (int)dsp::rules::Ballad || genre == (int)dsp::rules::Cinematic);
  const bool isVocal = (role == (int)Role::Vocal);
  const bool isMaster = (role == (int)Role::Master);
  const bool isFolkOrWind =
      (role == (int)Role::Instrument &&
       (inst == (int)dsp::rules::Folk || inst == (int)dsp::rules::Woodwind));

  undoManager.beginNewTransaction();

  auto setP = [this](const char *id, float val) {
    if (auto *p = apvts.getParameter(id))
      p->setValueNotifyingHost(p->convertTo0to1(val));
  };

  // Always turn the targeted module ON when user clicks AUTO.
  if (mod.onId != nullptr && mod.onId[0] != '\0')
    setP(mod.onId, 1.0f);

  if (key == "eq") {
    const bool keepSub =
        isMaster || (role == (int)Role::Instrument &&
                     (inst == (int)dsp::rules::Instrument::Kick ||
                      inst == (int)dsp::rules::Instrument::Bass808 ||
                      inst == (int)dsp::rules::Instrument::Bass));
    setP(ids::eqBand(0, "on").toRawUTF8(), 1.0f);
    setP(ids::eqBand(0, "freq").toRawUTF8(),
         keepSub ? 28.0f
                 : (isFolkOrWind
                        ? 130.0f
                        : (isVocal ? (isTrapOrRap ? 95.0f : 82.0f) : 110.0f)));
    setP("eq_hpf_slope", 1.0f);

    const float mudCut =
        std::clamp(-(1.2f + std::max(0.0f, mudExcess) * 0.45f), -4.5f, -1.0f);
    setP(ids::eqBand(2, "on").toRawUTF8(), 1.0f);
    setP(ids::eqBand(2, "freq").toRawUTF8(),
         isVocal ? 280.0f : (isFolkOrWind ? 320.0f : 240.0f));
    setP(ids::eqBand(2, "gain").toRawUTF8(), isMaster ? mudCut * 0.4f : mudCut);
    setP("eq_dyn1", isVocal ? -1.8f : -1.0f);

    const float presGain =
        (isFolkOrWind && harshExcess > 1.2f)
            ? std::clamp(-harshExcess * 0.55f, -3.5f, -1.2f)
            : (harshExcess > 2.5f
                   ? std::clamp(-harshExcess * 0.4f, -3.0f, -0.8f)
                   : (isVocal ? (isTrapOrRap ? 2.0f : 1.2f)
                              : (isFolkOrWind ? -0.8f : 0.5f)));
    setP(ids::eqBand(4, "on").toRawUTF8(), 1.0f);
    setP(ids::eqBand(4, "freq").toRawUTF8(), isFolkOrWind ? 2600.0f : 3200.0f);
    setP(ids::eqBand(4, "gain").toRawUTF8(),
         isMaster ? presGain * 0.4f : presGain);
    setP("eq_dyn2", (isFolkOrWind || harshExcess > 1.5f) ? -2.2f : -1.0f);

    const float airBoost =
        std::clamp(airDeficit * 0.35f, 0.5f, isMaster ? 1.8f : 3.2f);
    setP(ids::eqBand(6, "on").toRawUTF8(), 1.0f);
    setP(ids::eqBand(6, "freq").toRawUTF8(), 10000.0f);
    setP(ids::eqBand(6, "gain").toRawUTF8(), airBoost);
  } else if (key == "rider") {
    setP("rider_target", isTrapOrRap ? -16.0f : -18.0f);
    setP("rider_range", std::clamp(crestDb * 0.5f, 4.0f, 8.0f));
  } else if (key == "comp") {
    const float thr =
        std::clamp(lufs - (isTrapOrRap ? 4.0f : (isFolkOrWind ? 1.5f : 2.5f)),
                   -32.0f, -8.0f);
    setP("comp_threshold", thr);
    setP("comp_ratio",
         isFolkOrWind
             ? 2.2f
             : (isTrapOrRap ? 4.0f : (isBalladOrAcoustic ? 2.8f : 3.5f)));
    setP("comp_attack", isFolkOrWind ? 25.0f : (isVocal ? 10.0f : 22.0f));
    setP("comp_release", isFolkOrWind ? 140.0f : (isTrapOrRap ? 65.0f : 95.0f));
    setP("comp_makeup",
         std::clamp(crestDb * (isFolkOrWind ? 0.16f : 0.25f), 1.0f, 4.5f));
    setP("comp_mode", isVocal ? 1.0f : 0.0f);
  } else if (key == "opto") {
    setP("opto_peak", std::clamp(24.0f + crestDb * 1.4f, 25.0f, 48.0f));
    setP("opto_gain", std::clamp(1.5f + crestDb * 0.15f, 1.5f, 4.0f));
  } else if (key == "deess") {
    setP("deess_freq", isTrapOrRap ? 6800.0f : 6500.0f);
    setP("deess_threshold",
         std::clamp(-22.0f - std::max(0.0f, sibExcess) * 0.6f, -34.0f, -14.0f));
    setP("deess_sc", 1.0f);
    setP("deess_rel", 1.0f);
  } else if (key == "air") {
    setP("air_band", isMaster ? 4.0f : 3.0f);
    setP("air_gain", std::clamp(1.2f + std::max(0.0f, airDeficit) * 0.25f, 1.0f,
                                isMaster ? 2.2f : 3.5f));
  } else if (key == "sat") {
    setP("sat_type", (isVocal || isFolkOrWind) ? 4.0f : 1.0f);
    setP("sat_drive",
         isFolkOrWind
             ? 2.0f
             : (isTrapOrRap ? 4.5f : (isBalladOrAcoustic ? 2.2f : 3.2f)));
    setP("sat_mix",
         isMaster ? 15.0f
                  : (isFolkOrWind ? 16.0f : (isTrapOrRap ? 28.0f : 20.0f)));
  } else if (key == "lim") {
    const float targetLufs =
        isMaster
            ? (isTrapOrRap ? -8.5f : (isBalladOrAcoustic ? -13.0f : -10.0f))
            : -14.0f;
    const float needed = std::clamp(targetLufs - lufs, 0.0f, 10.0f);
    setP("lim_ceiling", isTrapOrRap && isMaster ? -0.5f : -1.0f);
    setP("lim_input", needed);
    setP("lim_auto", 1.0f);
  } else if (key == "clipper") {
    setP("clip_ceiling", isTrapOrRap ? -0.5f : -0.8f);
    setP("clip_drive", isTrapOrRap ? 4.0f : 2.0f);
    setP("clip_soft", 35.0f);
  } else if (key == "tune") {
    const auto sync = SharedSync::get().readSong();
    if (sync.valid) {
      setP("tune_key", (float)sync.keyTonic);
      setP("tune_scale", sync.isMinor ? 2.0f : 1.0f);
    } else if (standaloneLen.load() > 2048) {
      // Auto-detect vocal Key + Major/Minor scale directly from loaded
      // Standalone audio.
      std::vector<float> scanMono;
      double scanSr = 48000.0;
      {
        const juce::SpinLock::ScopedLockType lock(standaloneLock);
        const int n = standaloneBuf.getNumSamples();
        if (n > 2048 && standaloneBuf.getNumChannels() > 0) {
          scanSr = standaloneFileSr > 0.0 ? standaloneFileSr : 48000.0;
          const int maxScan = std::min(n, (int)std::lround(scanSr * 35.0));
          const int startOff = std::max(0, (n - maxScan) / 3);
          scanMono.resize((size_t)maxScan);
          const float *L = standaloneBuf.getReadPointer(0) + startOff;
          const float *R = standaloneBuf.getNumChannels() > 1
                               ? standaloneBuf.getReadPointer(1) + startOff
                               : L;
          for (int i = 0; i < maxScan; ++i)
            scanMono[(size_t)i] = 0.5f * (L[i] + R[i]);
        }
      }
      if (!scanMono.empty()) {
        dsp::PitchDetector det;
        det.prepare(scanSr);
        std::array<double, 12> pcW{};
        int voicedCount = 0;
        for (float s : scanMono) {
          if (det.push(s) && det.isVoiced() && det.getHz() > 65.0f &&
              det.getHz() < 1000.0f) {
            const int midi = (int)std::lround(
                69.0 + 12.0 * std::log2((double)det.getHz() / 440.0));
            pcW[(size_t)(((midi % 12) + 12) % 12)] += 1.0;
            ++voicedCount;
          }
        }
        if (voicedCount >= 12) {
          static constexpr int majM[7] = {0, 2, 4, 5, 7, 9, 11};
          static constexpr int minM[7] = {0, 2, 3, 5, 7, 8, 10};
          int bestTonic = 0;
          bool bestMinor = true;
          double bestScore = -1.0;
          for (int t = 0; t < 12; ++t) {
            double sMaj = 0.0, sMin = 0.0;
            for (int iv : majM)
              sMaj += pcW[(size_t)((t + iv) % 12)];
            for (int iv : minM)
              sMin += pcW[(size_t)((t + iv) % 12)];
            if (sMaj > bestScore) {
              bestScore = sMaj;
              bestTonic = t;
              bestMinor = false;
            }
            if (sMin > bestScore) {
              bestScore = sMin;
              bestTonic = t;
              bestMinor = true;
            }
          }
          setP("tune_key", (float)bestTonic);
          setP("tune_scale", bestMinor ? 2.0f : 1.0f);
        }
      }
    }
    setP("tune_mode", isTrapOrRap
                          ? 1.0f
                          : 0.0f); // Hard for Rap/Trap, Natural for Pop/Ballad
    setP("tune_speed",
         isTrapOrRap ? 8.0f : (isBalladOrAcoustic ? 28.0f : 16.0f));
    setP("tune_humanize", isTrapOrRap ? 12.0f : 25.0f);
    setP("tune_mix", 100.0f);
  } else if (key == "delay") {
    setP("delay_wet", isTrapOrRap ? 9.0f : 12.0f);
    setP("delay_feedback", isBalladOrAcoustic ? 24.0f : 16.0f);
    setP("delay_duck", 65.0f);
    setP("delay_mod", 15.0f);
    setP("delay_analog", 20.0f);
  } else if (key == "reverb") {
    setP("reverb_wet",
         isFolkOrWind
             ? 20.0f
             : (isTrapOrRap ? 9.0f : (isBalladOrAcoustic ? 18.0f : 13.0f)));
    setP("reverb_decay",
         isFolkOrWind
             ? 2.0f
             : (isTrapOrRap ? 1.0f : (isBalladOrAcoustic ? 1.9f : 1.35f)));
  } else if (key == "gate") {
    setP("gate_threshold", std::clamp(lufs - 24.0f, -60.0f, -34.0f));
    setP("gate_range", 20.0f);
  } else if (key == "unmask") {
    setP("unmask_amount", 55.0f);
    setP("unmask_sensitivity", 55.0f);
  } else if (key == "glue") {
    setP("glue_threshold", std::clamp(lufs + 4.0f, -24.0f, -6.0f));
    setP("glue_makeup", 1.5f);
  } else if (key == "imager") {
    setP("imager_width", isMaster ? 112.0f : (isVocal ? 105.0f : 122.0f));
  } else if (key == "breath") {
    setP("breath_reduction",
         isTrapOrRap ? 14.0f : (isBalladOrAcoustic ? 8.0f : 11.0f));
  } else if (key == "throw") {
    setP("throw_wet", isTrapOrRap ? 28.0f : 22.0f);
    setP("throw_feedback", isBalladOrAcoustic ? 38.0f : 28.0f);
    setP("throw_auto", 1.0f);
    setP("throw_threshold", std::clamp(lufs - 10.0f, -50.0f, -18.0f));
  } else if (key == "doubler") {
    setP("doubler_amount", isTrapOrRap ? 20.0f : (isVocal ? 30.0f : 25.0f));
    setP("doubler_width", 70.0f);
  } else if (key == "trans") {
    const bool isDrum = (role == (int)Role::Instrument &&
                         (inst == (int)dsp::rules::Instrument::Kick ||
                          inst == (int)dsp::rules::Instrument::Snare ||
                          inst == (int)dsp::rules::Instrument::HiHat));
    setP("trans_attack", isDrum ? 28.0f : (crestDb < 8.0f ? 18.0f : 6.0f));
    setP("trans_sustain", isDrum ? -10.0f : 0.0f);
  } else if (key == "parallel") {
    setP("parallel_crush", std::clamp(isTrapOrRap ? 65.0f : 52.0f, 0.0f, 100.0f));
    setP("parallel_amount", isTrapOrRap ? 28.0f : (isVocal ? 22.0f : 18.0f));
  } else if (key == "mband") {
    setP("mband_depth", isMaster ? 32.0f : 42.0f);
    setP("mband_low_down",
         std::clamp(lufs + (mudExcess > 2.0f ? -4.0f : 0.0f), -36.0f, -6.0f));
    setP("mband_mid_down",
         std::clamp(lufs + (harshExcess > 2.0f ? -3.0f : 1.0f), -36.0f, -6.0f));
    setP("mband_high_down",
         std::clamp(lufs + (sibExcess > 2.0f ? -3.0f : 2.0f), -36.0f, -6.0f));
  } else if (key == "mseq") {
    setP("mseq_side_lowcut", isMaster ? 120.0f : 160.0f);
    setP("mseq_side_high_gain", isMaster ? 1.5f : 2.0f);
    setP("mseq_mid_low_gain", mudExcess > 2.0f ? -1.2f : 0.0f);
  } else if (key == "denoise") {
    setP("denoise_reduction", lufs < -24.0f ? 16.0f : 10.0f);
  } else if (key == "dereverb") {
    setP("dereverb_amount", isBalladOrAcoustic ? 30.0f : (isVocal ? 45.0f : 35.0f));
    setP("dereverb_tail", isVocal ? 750.0f : 600.0f);
  } else if (key == "harmony") {
    const auto sync = SharedSync::get().readSong();
    if (sync.valid) {
      setP("harm_key", (float)sync.keyTonic);
      setP("harm_scale", sync.isMinor ? 2.0f : 1.0f);
    }
    setP("harm_wet", isBalladOrAcoustic ? 32.0f : 22.0f);
  } else if (key == "formant") {
    setP("formant_formant", 0.0f);
    setP("formant_mix", 100.0f);
  } else if (key == "trackeq") {
    setP("trackeq_gain", mudExcess > 2.0f ? -2.0f : 1.5f);
  } else if (key == "duck") {
    setP("duck_depth", isTrapOrRap ? 40.0f : 28.0f);
  } else if (key == "dither") {
    setP("dither_bits", 0.0f); // 0 = 24-bit mastering default (choices: 24|20|16|12|8)
    setP("dither_shaping", 1.0f);
  }
}

void TTMixProcessor::setAllModulesEnabled(bool on) {
  const auto chain = getChain();
  const auto &infos = modules();
  undoManager.beginNewTransaction();
  for (int idx : chain) {
    if (idx < 0 || idx >= (int)infos.size())
      continue;
    if (auto *p = apvts.getParameter(infos[(size_t)idx].onId))
      p->setValueNotifyingHost(on ? 1.0f : 0.0f);
  }
}

juce::AudioProcessorEditor *TTMixProcessor::createEditor() {
  return new TTMixEditor(*this);
}
} // namespace ttmix

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
  return new ttmix::TTMixProcessor();
}
