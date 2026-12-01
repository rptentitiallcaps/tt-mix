#include "SamplerProcessor.h"
#include "SamplerEditor.h"

namespace ttmix::sampler
{
namespace
{
    constexpr const char* stateTag = "BepAnhTrung2State";
}

SamplerProcessor::BusesProperties SamplerProcessor::makeBuses()
{
    auto buses = BusesProperties().withOutput ("Main", juce::AudioChannelSet::stereo(), true);
    for (int i = 0; i < numPadOutputs; ++i)
        buses = buses.withOutput ("Out " + juce::String (i + 2), juce::AudioChannelSet::stereo(), false);
    return buses;
}

juce::AudioProcessorValueTreeState::ParameterLayout SamplerProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ids::outGain, 1 }, "Output",
        juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));
    return layout;
}

SamplerProcessor::SamplerProcessor()
    : AudioProcessor (makeBuses()),
      state (*this, nullptr, "BepAnhTrung2", createLayout())
{
    outGainDb = state.getRawParameterValue (ids::outGain);
}

void SamplerProcessor::prepareToPlay (double sampleRate, int)
{
    voices.prepare (sampleRate);
    keyboard.reset();
}

bool SamplerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (! layouts.inputBuses.isEmpty())
        for (auto& in : layouts.inputBuses)
            if (! in.isDisabled())
                return false;

    if (layouts.outputBuses.isEmpty())
        return false;

    const auto main = layouts.outputBuses.getReference (0);
    if (main != juce::AudioChannelSet::stereo() && main != juce::AudioChannelSet::mono())
        return false;

    for (int i = 1; i < layouts.outputBuses.size(); ++i)
    {
        const auto bus = layouts.outputBuses.getReference (i);
        if (! bus.isDisabled() && bus != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void SamplerProcessor::renderRange (juce::AudioBuffer<float>& buffer, int start, int num)
{
    if (num <= 0)
        return;
    auto main = getBusBuffer (buffer, false, 0);
    if (main.getNumChannels() == 0)
        return;
    float* left = main.getWritePointer (0, start);
    float* right = main.getNumChannels() > 1 ? main.getWritePointer (1, start) : nullptr;
    const float gain = juce::Decibels::decibelsToGain (outGainDb->load());
    voices.render (left, right, num, gain);
}

void SamplerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const int numSamples = buffer.getNumSamples();
    // Adds pad clicks from the UI to the host's MIDI, and lights the pads for host notes.
    keyboard.processNextMidiBuffer (midi, 0, numSamples, true);

    // Sample-accurate: render up to each event, then apply it.
    int pos = 0;
    for (const auto meta : midi)
    {
        const int at = juce::jlimit (0, numSamples, meta.samplePosition);
        renderRange (buffer, pos, at - pos);
        pos = juce::jmax (pos, at);

        const auto msg = meta.getMessage();
        if (msg.isNoteOn())
            voices.noteOn (msg.getNoteNumber(), msg.getFloatVelocity());
        else if (msg.isNoteOff())
            voices.noteOff (msg.getNoteNumber());
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            voices.allNotesOff();
    }
    renderRange (buffer, pos, numSamples - pos);
}

juce::AudioProcessorEditor* SamplerProcessor::createEditor()
{
    return new SamplerEditor (*this);
}

void SamplerProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree root (stateTag);
    root.setProperty ("version", 1, nullptr);
    root.appendChild (state.copyState(), nullptr);
    if (auto xml = root.createXml())
        copyXmlToBinary (*xml, dest);
}

void SamplerProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr)
        return;
    auto root = juce::ValueTree::fromXml (*xml);
    if (! root.hasType (stateTag))
        return;
    auto params = root.getChildWithName (state.state.getType());
    if (params.isValid())
        state.replaceState (params);
}
} // namespace ttmix::sampler

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ttmix::sampler::SamplerProcessor();
}
