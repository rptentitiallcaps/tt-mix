#pragma once

#include "InstanceHub.h"
#include "Parameters.h"
#include "PresetManager.h"
#include "dsp/DspUtil.h"
#include "dsp/LoudnessMeter.h"
#include "dsp/SpatialStage.h"

#include <array>
#include <atomic>

namespace ttmix {
class TTMixProcessor : public juce::AudioProcessor,
                       private juce::ValueTree::Listener {
public:
  // Module indices (registry order) in processing order. A module can appear
  // once.
  using Chain = std::vector<int>;

  TTMixProcessor();
  ~TTMixProcessor() override;

  // AudioProcessor
  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout &layouts) const override;
  void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;
  using AudioProcessor::processBlock;

  juce::AudioProcessorEditor *createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return JucePlugin_Name; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return tailSeconds.load(); }

  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const juce::String getProgramName(int) override { return {}; }
  void changeProgramName(int, const juce::String &) override {}

  void getStateInformation(juce::MemoryBlock &destData) override;
  void setStateInformation(const void *data, int sizeInBytes) override;
  void updateTrackProperties(const TrackProperties &) override;

  juce::AudioProcessorParameter *getBypassParameter() const override;

  // State helpers (message thread)
  std::unique_ptr<juce::XmlElement> createStateXml();
  bool loadStateFromXml(const juce::XmlElement &xml, bool keepRole);

  juce::AudioProcessorValueTreeState &getApvts() noexcept { return apvts; }
  juce::UndoManager &getUndoManager() noexcept { return undoManager; }
  PresetManager &getPresetManager() noexcept { return presets; }

  int getRole() const noexcept;
  int getInstrument()
      const noexcept; // dsp::rules::Instrument, used with the Instrument role
  int getGenre()
      const noexcept; // dsp::rules::Genre, master target of the frequency map

  // Module chain (message thread). Adding or removing a module with look-ahead
  // changes the reported latency; switching a module off or bypassing never
  // does.
  Chain getChain() const;
  void setChain(const Chain &chain);
  static Chain parseChain(const juce::String &text);
  static juce::String chainToString(const Chain &chain);
  static Chain defaultChain();
  int getChainVersion() const noexcept { return chainEdits.load(); }

  // A/B comparison
  void selectAB(int slot);
  int getActiveAB() const noexcept { return abActive; }

  // Metering (safe to read from the UI thread)
  struct Meters {
    std::atomic<float> inPeak{0.0f}, outPeak{0.0f};
    std::atomic<float> inPeakGuide{
        0.0f}; // input level light (read and cleared by the UI)
  };
  Meters &getMeters() noexcept { return meters; }
  dsp::LoudnessMeter &getLoudness() noexcept { return loudness; }
  float popModuleMeter(int moduleIndex) noexcept;
  dsp::ModuleDsp *getModuleDsp(int moduleIndex) noexcept;

  // Guidance: listen at matched loudness. Not saved, so a session never reopens
  // with it on.
  void setLevelMatch(bool on) noexcept { levelMatch.store(on); }
  bool getLevelMatch() const noexcept { return levelMatch.load(); }
  float getLevelMatchDb() const noexcept { return levelMatchDb.load(); }

  // Guidance: output samples (mono) for the frequency map, only while the UI
  // asks for them.
  void setSpectrumWanted(bool wanted) noexcept { spectrumWanted.store(wanted); }
  // Mid (L+R)/2 and, when side != nullptr, side (L-R)/2 for the frequency map.
  int readSpectrumSamples(float *dest, int maxSamples,
                          float *side = nullptr) noexcept;
  double getSampleRateForUi() const noexcept { return currentSampleRate; }

  InstanceHub::Slot *getHubSlot() noexcept { return hubSlot; }
  juce::String getTrackName() const { return trackName; }
  uint32_t getTrackColourArgb() const noexcept { return hubSlot != nullptr ? hubSlot->colourArgb.load (std::memory_order_relaxed) : 0xfff59e28u; }
  int getBusGroup() const noexcept { return hubSlot != nullptr ? hubSlot->busGroup.load (std::memory_order_relaxed) : 0; }
  void setBusGroup(int g) noexcept;

  // Extra (non-parameter) module data kept in the saved state, e.g. a reference
  // curve.
  void setExtraState(const juce::String &key, const juce::String &value);
  juce::String getExtraState(const juce::String &key) const;

  // Reference Match: the analysed reference song (message thread).
  void setReference(const std::array<float, 10> &bands,
                    const juce::String &name);
  void clearReference();
  bool getReference(std::array<float, 10> &bands, juce::String &name) const;

  float readParam(const char *id) const noexcept;

  // Context-aware per-module & whole-chain AUTO engine (analyzes audio + Role + Instrument + Genre).
  void autoTuneModule(int moduleIndex);
  void autoMixChain();
  bool isModuleLocked(int moduleIndex) const noexcept {
    return moduleIndex >= 0 && moduleIndex < maxChain
               ? moduleLocked[(size_t)moduleIndex].load(std::memory_order_relaxed)
               : false;
  }
  void setModuleLocked(int moduleIndex, bool locked) noexcept {
    if (moduleIndex >= 0 && moduleIndex < maxChain)
      moduleLocked[(size_t)moduleIndex].store(locked, std::memory_order_relaxed);
  }

  // Free Tempo (DAW / TAY) + Live Audio BPM Detector ("DO")
  void setManualTempoMode(bool manual) noexcept {
    manualTempoMode.store(manual, std::memory_order_relaxed);
  }
  bool isManualTempoMode() const noexcept {
    return manualTempoMode.load(std::memory_order_relaxed);
  }
  void setManualBpm(double bpm) noexcept {
    manualBpm.store(std::clamp(bpm, 40.0, 240.0), std::memory_order_relaxed);
  }
  double getManualBpm() const noexcept {
    return manualBpm.load(std::memory_order_relaxed);
  }
  double getEffectiveBpm() const noexcept {
    return manualTempoMode.load(std::memory_order_relaxed)
               ? manualBpm.load(std::memory_order_relaxed)
               : lastHostBpm.load(std::memory_order_relaxed);
  }
  // Runs autocorrelation on the live onset-flux ring (or loaded standalone buffer); returns 0 if silent.
  double detectAudioBpm() const;

  // Quick 3-Macro Easy Mode ("RO / AM / DAY") + 1-click Smart Fix ("SUA")
  void applyEasyMacros(float clarity01, float warmth01, float fullness01);
  juce::String getSmartAlertSummary() const;
  void applySmartAlertFix();

  // Standalone Studio Player & Offline Mix Bounce (only used in Standalone
  // mode).
  bool loadStandaloneAudio(const juce::File &file, juce::String &outName);
  bool loadStandaloneFromMono(const std::vector<float> &mono, double sr,
                              const juce::String &name);
  void clearStandaloneAudio();
  bool hasStandaloneAudio() const noexcept { return standaloneLen.load() > 0; }
  void setStandalonePlaying(bool on) noexcept;
  bool isStandalonePlaying() const noexcept { return standalonePlaying.load(); }
  void setStandaloneLoop(bool on) noexcept { standaloneLoop.store(on); }
  bool isStandaloneLoop() const noexcept { return standaloneLoop.load(); }
  void seekStandaloneNorm(double norm01) noexcept;
  double getStandaloneProgress() const noexcept;
  double getStandaloneDurationSec() const noexcept;
  juce::String getStandaloneName() const;
  bool exportStandaloneMixWav(const juce::File &destFile);
  // ZAI DIEU (Melodyne) lock-free live capture, audition & DAW host-sync
  // playback.
  void startZaiCapture();
  void stopZaiCapture();
  bool isZaiCapturing() const noexcept { return zaiCapturing.load(); }
  bool consumeZaiCapture(std::vector<float> &outMono, double &outSampleRate);
  void commitZaiBuffer(const std::vector<float> &mono);
  void startZaiPreview(const std::vector<float> &mono, int startSample = 0);
  void stopZaiPreview();
  void clearZaiBuffers();
  bool isZaiPlaying() const noexcept { return zaiPlaying.load(); }
  int getZaiPlayPos() const noexcept { return zaiPlayPos.load(); }
  void setZaiHostSync(bool on) noexcept { zaiHostSync.store(on); }
  bool isZaiHostSync() const noexcept { return zaiHostSync.load(); }
  void setZaiRouteThruChain(bool on) noexcept { zaiRouteThruChain.store(on); }
  bool isZaiRouteThruChain() const noexcept { return zaiRouteThruChain.load(); }

  // Safety-invariant guards (tested exhaustively + DbC):
  //   S1: Mute monitor output in Standalone while live-capturing ZAI DIEU to prevent acoustic feedback.
  //   S2: Bypass PitchCorrection ("tune") while ZAI DIEU plays through the mix chain to prevent double-tune.
  bool shouldMuteMonitorForCapture() const noexcept {
    return wrapperType == wrapperType_Standalone &&
           zaiCapturing.load(std::memory_order_acquire);
  }
  bool shouldBypassTuneForZai(bool hostPlaying) const noexcept {
    return (zaiHostSync.load(std::memory_order_acquire) && hostPlaying) ||
           (zaiPlaying.load(std::memory_order_acquire) &&
            zaiRouteThruChain.load(std::memory_order_acquire));
  }

  // Computer Keyboard MIDI ("PHIM DAN") — lock-free UI->Audio note injection for PitchCorrection MIDI, Harmony, Vocoder.
  void setUiKeyNote(int midiNote, bool isDown) noexcept {
    if (midiNote >= 0 && midiNote < 128)
      uiHeldNotes[(size_t)midiNote].store(isDown, std::memory_order_relaxed);
  }
  void clearUiKeyNotes() noexcept {
    for (auto &n : uiHeldNotes)
      n.store(false, std::memory_order_relaxed);
  }
  bool isUiKeyNoteDown(int midiNote) const noexcept {
    return (midiNote >= 0 && midiNote < 128)
               ? uiHeldNotes[(size_t)midiNote].load(std::memory_order_relaxed)
               : false;
  }
  int getActiveUiKeyNoteCount() const noexcept {
    int c = 0;
    for (const auto &n : uiHeldNotes)
      if (n.load(std::memory_order_relaxed))
        ++c;
    return c;
  }

  // Stage 3: Mix-Check Monitor Matrix (0=Stereo, 1=Side, 2=Phone 300-3.2kHz, 3=Sub <120Hz).
  // Automatically bypassed during offline/non-realtime DAW renders.
  void setMonitorMode(int mode) noexcept {
    monitorMode.store(juce::jlimit(0, 3, mode), std::memory_order_relaxed);
  }
  int getMonitorMode() const noexcept {
    return monitorMode.load(std::memory_order_relaxed);
  }
  void setChainMix(float pct) noexcept {
    chainMix.store(juce::jlimit(0.0f, 100.0f, pct), std::memory_order_relaxed);
  }
  float getChainMix() const noexcept {
    return chainMix.load(std::memory_order_relaxed);
  }
  void setAllModulesEnabled(bool on);

private:
  static constexpr const char *orderProperty = "moduleOrder";
  static constexpr const char *presetProperty = "presetName";
  static constexpr int maxChain = 64;

  struct Slot {
    std::unique_ptr<dsp::ModuleDsp> dsp;
    std::atomic<float> *on = nullptr;
    std::vector<std::atomic<float> *> refs;
    std::vector<float> values;
    int latency = 0;
    float wet = 0.0f;
    bool running = false;
    bool inChain = false;
    std::vector<std::vector<float>> dryDelay;
    int dryPos = 0;
  };

  struct ChainState {
    std::array<int, maxChain> ids{};
    int count = 0;
  };

  void valueTreePropertyChanged(juce::ValueTree &,
                                const juce::Identifier &) override;
  void valueTreeRedirected(juce::ValueTree &) override { syncChainFromState(); }

  static float peakOf(const float *const *ch, int numChannels,
                      int numSamples) noexcept;
  static void storeMax(std::atomic<float> &target, float value) noexcept;
  void syncChainFromState();
  void adoptPendingChain() noexcept;
  void runModule(Slot &slot, const dsp::ProcessContext &ctx, float *const *ch,
                 int nch, int n, bool forceBypass = false) noexcept;
  int latencyOf(const Chain &chain) const;
  void updateLinkAnalysis(const float *const *ch, int nch, int n) noexcept;
  void applyExtraState();
  void pollMcpCommands();

  juce::UndoManager undoManager;
  juce::AudioProcessorValueTreeState apvts;
  PresetManager presets;

  std::atomic<float> *pBypass = nullptr;
  std::atomic<float> *pInGain = nullptr;
  std::atomic<float> *pOutGain = nullptr;
  std::atomic<float> *pPhase = nullptr;
  std::atomic<float> *pMono = nullptr;
  std::atomic<float> *pRole = nullptr;
  std::atomic<float> *pInstrument = nullptr;
  std::atomic<float> *pGenre = nullptr;
  std::atomic<float> *pSpaceOn = nullptr;
  std::atomic<float> *pSpaceX = nullptr;
  std::atomic<float> *pSpaceY = nullptr;
  std::atomic<float> *pSpaceZ = nullptr;
  std::atomic<float> *pSpaceRoom = nullptr;
  std::atomic<float> *pSpaceRoomAmt = nullptr;
  std::atomic<float> *pSpaceMode = nullptr;
  std::atomic<float> *pSpaceMix = nullptr;
  std::atomic<float> *pSpaceOrbit = nullptr;
  dsp::SpatialStage spatialStage;

  std::vector<Slot> slots;

  // Chain hand-off: the message thread writes `pending` under the lock, the
  // audio thread copies it with a try-lock when the version changes (never
  // waits).
  juce::SpinLock chainLock;
  ChainState pending;
  std::atomic<int> pendingVersion{0};
  ChainState active;
  int activeVersion = -1;
  std::atomic<int> chainEdits{0};

  dsp::LoudnessMeter loudness;
  juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None>
      bypassDelay{1 << 18};
  juce::AudioBuffer<float> dryBuffer;

  juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>
      inGainSmooth, outGainSmooth;
  juce::SmoothedValue<float> phaseSmooth, busGainSmooth;
  std::atomic<bool> stateLoaded{false}, autoClassifiedOnce{false};
  std::shared_ptr<std::atomic<bool>> aliveToken =
      std::make_shared<std::atomic<bool>>(true);

  double currentSampleRate = 44100.0;
  float wetStep = 0.001f;
  int preparedBlock = 0;
  int tuneSlotIndex = -1;
  int clipperSlotIndex = -1;
  int limSlotIndex = -1;
  int ditherSlotIndex = -1;
  std::array<bool, 128> heldNotes{};
  std::array<std::atomic<bool>, 128> uiHeldNotes{};
  std::array<bool, 128> effectiveHeldNotes{};
  std::atomic<double> tailSeconds{0.0};

  // Instance link: band analysis of this track for Unmask on other tracks.
  InstanceHub::Slot *hubSlot = nullptr;
  int mcpSlot = -1;
  uint32_t mcpLastSeq = 0;
  // Polls MCP commands on the message thread (the audio thread never posts
  // messages or allocates for MCP) and keeps this slot's heartbeat alive while
  // the host is not processing audio.
  class McpTimer : public juce::Timer {
  public:
    explicit McpTimer(TTMixProcessor &p) : owner(p) {}
    void timerCallback() override { owner.pollMcpCommands(); }

  private:
    TTMixProcessor &owner;
  };
  McpTimer mcpTimer{*this};
  std::array<dsp::Biquad, 6> linkBands;
  std::array<float, 6> linkEnv{};
  std::array<float, 6> linkedVocal{};
  std::array<dsp::Biquad, InstanceHub::numZoneBands> zoneFilters;
  std::array<float, InstanceHub::numZoneBands> zoneEnv{};
  std::atomic<int> monitorMode{0};
  std::atomic<float> chainMix{100.0f};
  std::array<dsp::Biquad, 2> monHp, monLp, monSub;

  // ZAI DIEU live capture & audition playback buffers (pre-allocated in
  // prepareToPlay).
  static constexpr double zaiMaxSeconds = 60.0;
  std::vector<float> zaiCaptureBuf, zaiPlayBuf;
  juce::SpinLock zaiLock;
  // Standalone Studio full-track audio player (pre-loaded on message thread,
  // lock-free tryLock on audio thread).
  juce::AudioBuffer<float> standaloneBuf;
  double standaloneFileSr = 48000.0;
  juce::String standaloneFileName;
  juce::SpinLock standaloneLock;
  std::atomic<bool> standalonePlaying{false}, standaloneLoop{true};
  std::atomic<int> standalonePos{0}, standaloneLen{0};

  // Cached offline audio analysis for per-module AUTO even before live
  // playback.
  std::atomic<float> offlineLufs{-100.0f}, offlinePeakDb{-100.0f};
  std::array<std::atomic<float>, 6> offlineBands{};
  void analyzeBufferForAuto(const juce::AudioBuffer<float> &buf, double sr);

  std::atomic<bool> zaiCapturing{false}, zaiCaptureReady{false},
      zaiPlaying{false};
  std::atomic<bool> zaiHostSync{false}, zaiRouteThruChain{true};
  std::atomic<int> zaiCaptureLen{0}, zaiPlayPos{0}, zaiPlayLen{0};
  std::atomic<int64_t> zaiCaptureOriginSample{0};
  float linkCoef = 0.0f;
  juce::String trackName;

  std::array<juce::ValueTree, 2> abStates;
  int abActive = 0;

  Meters meters;

  std::atomic<bool> levelMatch{false};
  std::atomic<float> levelMatchDb{0.0f};
  double inPower = 0.0, outPower = 0.0;
  juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>
      levelMatchSmooth;

  std::atomic<bool> spectrumWanted{false};
  juce::AbstractFifo spectrumFifo{1 << 15};
  std::vector<float> spectrumBuffer, spectrumSideBuffer;
  void pushSpectrum(const float *const *ch, int nch, int n) noexcept;
  static double meanSquare(const float *const *ch, int nch, int n) noexcept;

  std::array<std::atomic<bool>, maxChain> moduleLocked{};
  std::atomic<bool> manualTempoMode{false};
  std::atomic<double> manualBpm{120.0}, lastHostBpm{120.0};
  static constexpr int bpmRingSize = 800; // ~8 seconds at 10 ms hop
  std::array<std::atomic<float>, bpmRingSize> onsetRing{};
  std::atomic<int> onsetWritePos{0};
  float onsetAccSq = 0.0f;
  int onsetAccCount = 0;
  float onsetPrevRms = 0.0f;
  void pushOnsetEnergy(const float *const *ch, int nch, int n) noexcept;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TTMixProcessor)
};
} // namespace ttmix
