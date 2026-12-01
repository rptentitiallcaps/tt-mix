#pragma once

// Bep Anh Trung 2: sampling instrument (VSTi) sharing the core of Bep Anh Trung.
// Phase 0: plug-in frame only. MIDI in, a test tone out, 16 stereo outputs
// (main + 15 pad outputs) declared now so the bus layout never changes later.

#include "dsp/ToneVoices.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

namespace ttmix::sampler
{
// Parameter IDs are permanent once released (old projects depend on them).
namespace ids
{
    inline constexpr const char* outGain = "out_gain";
}

class SamplerProcessor : public juce::AudioProcessor
{
public:
    static constexpr int numPadOutputs = 15; // stereo outputs 2..16, main is output 1

    SamplerProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.2; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState state;
    juce::MidiKeyboardState keyboard; // pads clicked in the UI and notes from the host

private:
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void renderRange (juce::AudioBuffer<float>&, int start, int num);

    ToneVoices voices;
    std::atomic<float>* outGainDb = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerProcessor)
};
} // namespace ttmix::sampler
