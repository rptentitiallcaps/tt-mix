#pragma once

#include "Parameters.h"
#include "PresetManager.h"
#include "dsp/Compressor.h"
#include "dsp/EqModule.h"
#include "dsp/Limiter.h"
#include "dsp/LoudnessMeter.h"

#include <array>
#include <atomic>

namespace ttmix
{
class TTMixProcessor : public juce::AudioProcessor
{
public:
    using Order = std::array<int, numModules>;

    TTMixProcessor();
    ~TTMixProcessor() override = default;

    // AudioProcessor
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override;

    // State helpers (message thread)
    std::unique_ptr<juce::XmlElement> createStateXml();
    bool loadStateFromXml (const juce::XmlElement& xml, bool keepRole);

    juce::AudioProcessorValueTreeState& getApvts() noexcept { return apvts; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    PresetManager& getPresetManager() noexcept { return presets; }

    int getRole() const noexcept;

    // Module order (drag and drop in the UI)
    Order getModuleOrder() const noexcept;
    void setModuleOrder (const Order& order);
    static Order parseOrder (const juce::String& text);
    static juce::String orderToString (const Order& order);

    // A/B comparison
    void selectAB (int slot);
    int getActiveAB() const noexcept { return abActive; }

    // Metering (safe to read from the UI thread)
    struct Meters
    {
        std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };
    };
    Meters& getMeters() noexcept { return meters; }
    dsp::LoudnessMeter& getLoudness() noexcept { return loudness; }
    float popCompGainReduction() noexcept { return compressor.popGainReductionDb(); }
    float popLimiterGainReduction() noexcept { return limiter.popGainReductionDb(); }

    dsp::EqModule::Settings readEqSettings() const noexcept;

private:
    static constexpr const char* orderProperty = "moduleOrder";
    static constexpr const char* presetProperty = "presetName";

    struct ParamRefs
    {
        std::atomic<float>* bypass = nullptr;
        std::atomic<float>* inGain = nullptr;
        std::atomic<float>* outGain = nullptr;
        std::atomic<float>* phaseInvert = nullptr;
        std::atomic<float>* mono = nullptr;
        std::atomic<float>* eqOn = nullptr;
        std::array<std::array<std::atomic<float>*, 4>, dsp::EqModule::numBands> eqBands {};
        std::atomic<float>* compOn = nullptr;
        std::atomic<float>* compThreshold = nullptr;
        std::atomic<float>* compRatio = nullptr;
        std::atomic<float>* compAttack = nullptr;
        std::atomic<float>* compRelease = nullptr;
        std::atomic<float>* compKnee = nullptr;
        std::atomic<float>* compMakeup = nullptr;
        std::atomic<float>* compMix = nullptr;
        std::atomic<float>* limOn = nullptr;
        std::atomic<float>* limInput = nullptr;
        std::atomic<float>* limCeiling = nullptr;
        std::atomic<float>* limRelease = nullptr;
    };

    static float peakOf (const juce::AudioBuffer<float>& buffer, int numChannels, int numSamples) noexcept;
    static void storeMax (std::atomic<float>& target, float value) noexcept;
    void syncOrderFromState();

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;
    ParamRefs p;
    PresetManager presets;

    dsp::EqModule eq;
    dsp::Compressor compressor;
    dsp::Limiter limiter;
    dsp::LoudnessMeter loudness;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> bypassDelay { 1 << 16 };

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> inGainSmooth, outGainSmooth;
    juce::SmoothedValue<float> phaseSmooth;

    std::atomic<int> packedOrder { 0 };
    std::array<juce::ValueTree, 2> abStates;
    int abActive = 0;

    Meters meters;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TTMixProcessor)
};
} // namespace ttmix
