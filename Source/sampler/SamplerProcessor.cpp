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
    for (int i = 1; i < numOutputs; ++i)
        buses = buses.withOutput ("Out " + juce::String (i + 1), juce::AudioChannelSet::stereo(), false);
    return buses;
}

juce::AudioProcessorValueTreeState::ParameterLayout SamplerProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ids::outGain, 1 }, "Output",
        juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));
    for (int i = 0; i < numMacros; ++i)
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { ids::macro[i], 1 }, "Macro " + juce::String (i + 1),
            juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f));
    return layout;
}

SamplerProcessor::SamplerProcessor()
    : AudioProcessor (makeBuses()),
      state (*this, nullptr, "BepAnhTrung2", createLayout())
{
    outGainDb = state.getRawParameterValue (ids::outGain);
    for (int i = 0; i < numMacros; ++i)
        macroValue[(size_t) i] = state.getRawParameterValue (ids::macro[i]);
    ccTimer.startTimerHz (30);
    kit.findMissing = [this] (const juce::String& name, juce::int64 size) { return library.findByName (name, size); };
    kit.hostTempo = [this] { return hostBpm.load(); };
    // A preview starts once the sample (and its render at the song's tempo / key) is ready.
    kit.onLoaded = [this] (int slot) {
        if (slot == previewSlot && kit.getSample (previewSlot) != nullptr
            && kit.getPath (previewSlot) == previewPath && ! kit.needsRender (previewSlot))
            previewRequest.store (1);
    };
    kit.onRendered = [this] (int slot) {
        if (slot == previewSlot && kit.getPath (previewSlot) == previewPath)
            previewRequest.store (1);
    };
}

SamplerProcessor::~SamplerProcessor()
{
    ccTimer.stopTimer();
    disk.stopThread (2000);
    kit.onLoaded = nullptr;
    kit.onRendered = nullptr;
    kit.hostTempo = nullptr;
}

void SamplerProcessor::prepareToPlay (double sampleRate, int)
{
    disk.stopThread (2000);
    engine.prepare (sampleRate);
    kit.setPlayback (sampleRate);
    aftertouchPoly = aftertouchChannel = 0.0f;
    keyboard.reset();
    gainCoef = (float) (1.0 - std::exp (-1.0 / (0.02 * sampleRate)));
    outGainSmoothed = juce::Decibels::decibelsToGain (outGainDb->load());
    disk.startThread (juce::Thread::Priority::high);
}

void SamplerProcessor::releaseResources()
{
    disk.stopThread (2000);
    engine.reset();
}

bool SamplerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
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

void SamplerProcessor::preview (const juce::File& file, bool loop, bool pitched)
{
    previewPath = file.getFullPathName();
    previewRequest.store (2);
    PadSettings p;
    p.mono = true;
    // Heard as it would play in the song: loops at the song's tempo, tonal sounds in its key.
    if (loop)
    {
        p.sync = true;
        p.stretch = (int) StretchMode::Tonal;
    }
    p.followKey = loop || pitched;
    kit.setPad (previewSlot, p);
    kit.assign (previewSlot, file, Tag::Other, false); // starts on load (onLoaded)
}

void SamplerProcessor::previewSlice (const juce::File& file, float start, float end)
{
    previewPath = file.getFullPathName();
    previewRequest.store (2);
    PadSettings p;
    p.mono = true;
    p.start = start;
    p.end = end;
    p.releaseMs = 40.0f;
    kit.setPad (previewSlot, p);
    kit.assign (previewSlot, file, Tag::Other, false, true);
}

void SamplerProcessor::triggerPad (int pad, bool down)
{
    const auto scope = padFifo.write (1);
    if (scope.blockSize1 > 0)
        padEvents[(size_t) scope.startIndex1] = pad * 2 + (down ? 1 : 0);
}

void SamplerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const int numSamples = buffer.getNumSamples();
    const auto* snap = kit.acquire();
    engine.setSnapshot (snap);

    // Adds pad clicks from the UI to the host's MIDI, and lights the pads for host notes.
    keyboard.processNextMidiBuffer (midi, 0, numSamples, true);

    // Tempo from the DAW each block (tape-synced pads follow it; renders follow it on the
    // message thread). None (standalone): the kit's song tempo.
    double bpmNow = 0.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm())
                bpmNow = *bpm;
    hostBpm.store (bpmNow);
    engine.setHostTempo (bpmNow);

    // Macros: a learned CC wins until the parameter has caught up with it.
    for (int i = 0; i < numMacros; ++i)
    {
        const float cc = ccPending[(size_t) i].load();
        engine.setMacro (i, cc >= 0.0f ? cc : macroValue[(size_t) i]->load());
    }

    {
        const auto scope = padFifo.read (padFifo.getNumReady());
        auto apply = [this] (int start, int n) {
            for (int i = 0; i < n; ++i)
            {
                const int e = padEvents[(size_t) (start + i)];
                if ((e & 1) != 0)
                    engine.noteOn (e / 2, 0.85f);
                else
                    engine.noteOff (e / 2);
            }
        };
        apply (scope.startIndex1, scope.blockSize1);
        apply (scope.startIndex2, scope.blockSize2);
    }

    switch (previewRequest.exchange (0))
    {
        case 1: engine.noteOn (previewSlot, 0.85f); break;
        case 2: engine.noteOff (previewSlot); break;
        default: break;
    }

    // Output pointers: pair o = bus o (left, right). Disabled buses stay null.
    std::array<float*, numOutputs * 2> outs {};
    const int numPairs = juce::jmin (numOutputs, getBusCount (false));
    for (int b = 0; b < numPairs; ++b)
    {
        auto bus = getBusBuffer (buffer, false, b);
        if (bus.getNumChannels() > 0)
        {
            outs[(size_t) (2 * b)] = bus.getWritePointer (0);
            outs[(size_t) (2 * b + 1)] = bus.getNumChannels() > 1 ? bus.getWritePointer (1) : nullptr;
        }
    }

    auto renderRange = [&] (int start, int num) {
        if (num <= 0)
            return;
        std::array<float*, numOutputs * 2> o {};
        for (size_t i = 0; i < o.size(); ++i)
            o[i] = outs[i] != nullptr ? outs[i] + start : nullptr;
        engine.render (o.data(), numPairs, num);
    };

    // Sample-accurate: render up to each event, then apply it.
    int pos = 0;
    for (const auto meta : midi)
    {
        const int at = juce::jlimit (0, numSamples, meta.samplePosition);
        renderRange (pos, at - pos);
        pos = juce::jmax (pos, at);

        const auto msg = meta.getMessage();
        if (snap == nullptr)
            continue;
        const bool keys = snap->keys.enabled;
        if (msg.isNoteOn())
        {
            const int pad = snap->noteToPad[(size_t) msg.getNoteNumber()];
            if (keys)
                engine.keyOn (msg.getNoteNumber(), msg.getFloatVelocity());
            else if (pad >= 0)
                engine.noteOn (pad, msg.getFloatVelocity());
        }
        else if (msg.isNoteOff())
        {
            const int pad = snap->noteToPad[(size_t) msg.getNoteNumber()];
            // Note-offs go to both: a note may have started before keys mode was switched.
            engine.keyOff (msg.getNoteNumber());
            if (pad >= 0)
                engine.noteOff (pad);
        }
        else if (msg.isController())
        {
            const int cc = msg.getControllerNumber();
            const float value = (float) msg.getControllerValue() / 127.0f;
            const int learn = learning.load();
            if (learn >= 0 && learn < numMacros && cc != 1 && cc < 120)
            {
                for (auto& m : macroCC)
                    if (m.load() == cc)
                        m.store (-1);
                macroCC[(size_t) learn].store (cc);
                learning.store (-1);
            }
            if (cc == 1)
                engine.setModWheel (value);
            for (int i = 0; i < numMacros; ++i)
                if (macroCC[(size_t) i].load() == cc)
                {
                    ccPending[(size_t) i].store (value);
                    engine.setMacro (i, value);
                }
            if (cc == 120 || cc == 123)
                engine.allNotesOff();
        }
        else if (msg.isChannelPressure())
        {
            aftertouchChannel = (float) msg.getChannelPressureValue() / 127.0f;
            engine.setAftertouch (juce::jmax (aftertouchChannel, aftertouchPoly));
        }
        else if (msg.isAftertouch())
        {
            aftertouchPoly = (float) msg.getAfterTouchValue() / 127.0f;
            engine.setAftertouch (juce::jmax (aftertouchChannel, aftertouchPoly));
        }
        else if (msg.isPitchWheel())
            engine.setPitchBend ((float) (msg.getPitchWheelValue() - 8192) / 8192.0f);
    }
    renderRange (pos, numSamples - pos);

    // Master output level (smoothed) on every output.
    const float target = juce::Decibels::decibelsToGain (outGainDb->load());
    const float startGain = outGainSmoothed;
    outGainSmoothed += (target - outGainSmoothed) * (1.0f - std::pow (1.0f - gainCoef, (float) numSamples));
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        buffer.applyGainRamp (ch, 0, numSamples, startGain, outGainSmoothed);
}

void SamplerProcessor::applyCcValues()
{
    for (int i = 0; i < numMacros; ++i)
    {
        float v = ccPending[(size_t) i].load();
        if (v < 0.0f)
            continue;
        if (auto* param = state.getParameter (ids::macro[i]))
            param->setValueNotifyingHost (v);
        // Cleared only if no newer CC came in meanwhile.
        ccPending[(size_t) i].compare_exchange_strong (v, -1.0f);
    }
}

juce::AudioProcessorEditor* SamplerProcessor::createEditor()
{
    return new SamplerEditor (*this);
}

void SamplerProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree root (stateTag);
    root.setProperty ("version", 1, nullptr);
    for (int i = 0; i < numMacros; ++i)
        root.setProperty ("macroCC" + juce::String (i), macroCC[(size_t) i].load(), nullptr);
    root.appendChild (state.copyState(), nullptr);
    root.appendChild (kit.toTree(), nullptr);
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
    for (int i = 0; i < numMacros; ++i)
        macroCC[(size_t) i].store (juce::jlimit (-1, 127, (int) root.getProperty ("macroCC" + juce::String (i), -1)));

    // The kit is message-thread data; hosts may call this from another thread.
    auto kitTree = root.getChildWithName (KitModel::kitType()).createCopy();
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        kit.fromTree (kitTree);
        return;
    }
    juce::MessageManager::callAsync ([safe = juce::WeakReference<SamplerProcessor> (this), kitTree] {
        if (auto* p = safe.get())
            p->kit.fromTree (kitTree);
    });
}
} // namespace ttmix::sampler

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ttmix::sampler::SamplerProcessor();
}
