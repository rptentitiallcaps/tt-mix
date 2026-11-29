#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace ttmix
{
TTMixProcessor::TTMixProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, &undoManager, "TTMixState", createParameterLayout()),
      presets (*this)
{
    p.bypass = apvts.getRawParameterValue (ids::bypass);
    p.inGain = apvts.getRawParameterValue (ids::inGain);
    p.outGain = apvts.getRawParameterValue (ids::outGain);
    p.phaseInvert = apvts.getRawParameterValue (ids::phaseInvert);
    p.mono = apvts.getRawParameterValue (ids::mono);
    p.eqOn = apvts.getRawParameterValue (ids::eqOn);

    for (int b = 0; b < dsp::EqModule::numBands; ++b)
    {
        auto& band = p.eqBands[(size_t) b];
        band[0] = apvts.getRawParameterValue (ids::eqBand (b, "on"));
        band[1] = apvts.getRawParameterValue (ids::eqBand (b, "freq"));
        band[2] = apvts.getRawParameterValue (ids::eqBand (b, "gain"));
        band[3] = apvts.getRawParameterValue (ids::eqBand (b, "q"));
    }

    p.compOn = apvts.getRawParameterValue (ids::compOn);
    p.compThreshold = apvts.getRawParameterValue (ids::compThreshold);
    p.compRatio = apvts.getRawParameterValue (ids::compRatio);
    p.compAttack = apvts.getRawParameterValue (ids::compAttack);
    p.compRelease = apvts.getRawParameterValue (ids::compRelease);
    p.compKnee = apvts.getRawParameterValue (ids::compKnee);
    p.compMakeup = apvts.getRawParameterValue (ids::compMakeup);
    p.compMix = apvts.getRawParameterValue (ids::compMix);
    p.limOn = apvts.getRawParameterValue (ids::limOn);
    p.limInput = apvts.getRawParameterValue (ids::limInput);
    p.limCeiling = apvts.getRawParameterValue (ids::limCeiling);
    p.limRelease = apvts.getRawParameterValue (ids::limRelease);

    apvts.state.setProperty (orderProperty, orderToString ({ moduleEq, moduleComp, moduleLimiter }), nullptr);
    syncOrderFromState();
}

bool TTMixProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void TTMixProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const int channels = juce::jmax (1, getTotalNumOutputChannels());

    eq.prepare (sampleRate);
    compressor.prepare (sampleRate);
    limiter.prepare (sampleRate, juce::jmin (channels, 2));
    loudness.prepare (sampleRate, samplesPerBlock, juce::jmin (channels, 2));

    const int latency = limiter.getLatencySamples();
    bypassDelay.prepare ({ sampleRate, (juce::uint32) juce::jmax (1, samplesPerBlock), (juce::uint32) channels });
    bypassDelay.setMaximumDelayInSamples (juce::jmax (1, latency));
    bypassDelay.setDelay ((float) latency);
    bypassDelay.reset();
    setLatencySamples (latency);

    inGainSmooth.reset (sampleRate, 0.02);
    outGainSmooth.reset (sampleRate, 0.02);
    phaseSmooth.reset (sampleRate, 0.01);
    inGainSmooth.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (p.inGain->load()));
    outGainSmooth.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (p.outGain->load()));
    phaseSmooth.setCurrentAndTargetValue (p.phaseInvert->load() > 0.5f ? -1.0f : 1.0f);
}

dsp::EqModule::Settings TTMixProcessor::readEqSettings() const noexcept
{
    dsp::EqModule::Settings s {};
    for (size_t b = 0; b < (size_t) dsp::EqModule::numBands; ++b)
    {
        const auto& band = p.eqBands[b];
        s[b] = { band[0]->load() > 0.5f, band[1]->load(), band[2]->load(), band[3]->load() };
    }
    return s;
}

float TTMixProcessor::peakOf (const juce::AudioBuffer<float>& buffer, int numChannels, int numSamples) noexcept
{
    float peak = 0.0f;
    for (int ch = 0; ch < numChannels; ++ch)
        peak = juce::jmax (peak, buffer.getMagnitude (ch, 0, numSamples));
    return peak;
}

void TTMixProcessor::storeMax (std::atomic<float>& target, float value) noexcept
{
    float prev = target.load();
    while (value > prev && ! target.compare_exchange_weak (prev, value)) {}
}

void TTMixProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    const int numChannels = juce::jmin (buffer.getNumChannels(), 2);
    if (numChannels == 0 || numSamples == 0)
        return;

    float* const* channels = buffer.getArrayOfWritePointers();

    if (p.bypass->load() > 0.5f)
    {
        // Keep the latency identical while bypassed so the DAW's compensation stays valid.
        juce::dsp::AudioBlock<float> block (buffer);
        bypassDelay.process (juce::dsp::ProcessContextReplacing<float> (block));
        storeMax (meters.inPeak, peakOf (buffer, numChannels, numSamples));
        storeMax (meters.outPeak, peakOf (buffer, numChannels, numSamples));
        loudness.process (buffer.getArrayOfReadPointers(), numChannels, numSamples);
        return;
    }

    // Input stage: gain, polarity, mono.
    inGainSmooth.setTargetValue (juce::Decibels::decibelsToGain (p.inGain->load()));
    phaseSmooth.setTargetValue (p.phaseInvert->load() > 0.5f ? -1.0f : 1.0f);
    const bool mono = p.mono->load() > 0.5f && numChannels == 2;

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

    storeMax (meters.inPeak, peakOf (buffer, numChannels, numSamples));

    // Module chain in the user's order.
    const int packed = packedOrder.load();
    for (int slot = 0; slot < numModules; ++slot)
    {
        const int module = (packed >> (slot * 4)) & 0xf;

        if (module == moduleEq)
        {
            if (p.eqOn->load() > 0.5f)
            {
                eq.setTarget (readEqSettings());
                eq.process (channels, numChannels, numSamples);
            }
        }
        else if (module == moduleComp)
        {
            if (p.compOn->load() > 0.5f)
            {
                compressor.setParams ({ p.compThreshold->load(), p.compRatio->load(), p.compAttack->load(),
                                        p.compRelease->load(), p.compKnee->load(), p.compMakeup->load(),
                                        p.compMix->load() / 100.0f });
                compressor.process (channels, numChannels, numSamples);
            }
        }
        else if (module == moduleLimiter)
        {
            // Always processed: when off it is a plain delay, so latency never changes.
            limiter.setParams ({ p.limOn->load() > 0.5f, p.limInput->load(), p.limCeiling->load(), p.limRelease->load() });
            limiter.process (channels, numChannels, numSamples);
        }
    }

    // Output stage.
    outGainSmooth.setTargetValue (juce::Decibels::decibelsToGain (p.outGain->load()));
    for (int i = 0; i < numSamples; ++i)
    {
        const float g = outGainSmooth.getNextValue();
        for (int ch = 0; ch < numChannels; ++ch)
            channels[ch][i] *= g;
    }

    storeMax (meters.outPeak, peakOf (buffer, numChannels, numSamples));
    loudness.process (buffer.getArrayOfReadPointers(), numChannels, numSamples);
}

juce::AudioProcessorParameter* TTMixProcessor::getBypassParameter() const
{
    return apvts.getParameter (ids::bypass);
}

int TTMixProcessor::getRole() const noexcept
{
    return juce::roundToInt (apvts.getRawParameterValue (ids::role)->load());
}

// ---- Module order -------------------------------------------------------------------

TTMixProcessor::Order TTMixProcessor::parseOrder (const juce::String& text)
{
    Order order { moduleEq, moduleComp, moduleLimiter };
    auto tokens = juce::StringArray::fromTokens (text, ",", {});
    tokens.trim();

    Order parsed {};
    int count = 0;
    std::array<bool, numModules> seen {};
    for (const auto& t : tokens)
    {
        const int id = t == "eq" ? (int) moduleEq : t == "comp" ? (int) moduleComp : t == "lim" ? (int) moduleLimiter : -1;
        if (id < 0 || seen[(size_t) id] || count >= numModules)
            return order;
        seen[(size_t) id] = true;
        parsed[(size_t) count++] = id;
    }

    return count == numModules ? parsed : order;
}

juce::String TTMixProcessor::orderToString (const Order& order)
{
    juce::StringArray names;
    for (int id : order)
        names.add (id == moduleEq ? "eq" : id == moduleComp ? "comp" : "lim");
    return names.joinIntoString (",");
}

TTMixProcessor::Order TTMixProcessor::getModuleOrder() const noexcept
{
    const int packed = packedOrder.load();
    Order order {};
    for (int slot = 0; slot < numModules; ++slot)
        order[(size_t) slot] = (packed >> (slot * 4)) & 0xf;
    return order;
}

void TTMixProcessor::setModuleOrder (const Order& order)
{
    apvts.state.setProperty (orderProperty, orderToString (order), nullptr);
    syncOrderFromState();
}

void TTMixProcessor::syncOrderFromState()
{
    const auto order = parseOrder (apvts.state.getProperty (orderProperty).toString());
    int packed = 0;
    for (int slot = 0; slot < numModules; ++slot)
        packed |= order[(size_t) slot] << (slot * 4);
    packedOrder.store (packed);
}

// ---- State --------------------------------------------------------------------------

std::unique_ptr<juce::XmlElement> TTMixProcessor::createStateXml()
{
    auto state = apvts.copyState();
    state.setProperty (orderProperty, orderToString (getModuleOrder()), nullptr);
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

    const int role = getRole();
    apvts.replaceState (tree);
    syncOrderFromState();

    if (tree.hasProperty (presetProperty))
        presets.setCurrentName (tree.getProperty (presetProperty).toString());

    if (keepRole)
        if (auto* param = apvts.getParameter (ids::role))
            param->setValueNotifyingHost (param->convertTo0to1 ((float) role));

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
    abStates[(size_t) abActive].setProperty (orderProperty, orderToString (getModuleOrder()), nullptr);

    if (abStates[(size_t) slot].isValid())
    {
        undoManager.beginNewTransaction();
        apvts.replaceState (abStates[(size_t) slot].createCopy());
        syncOrderFromState();
    }

    abActive = slot;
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
