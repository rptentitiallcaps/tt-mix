#include "SamplerProcessor.h"
#include "SamplerEditor.h"
#include "dsp/KeyLayout.h"
#include "dsp/KeyZones.h"
#include "SampleLoader.h"
#include "../mcp/McpBridge.h"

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
    mcpSlot = ttmix::mcp::McpBridge::get().registerInstance (
        ttmix::mcp::InstanceKind::BepAnhTrung2, "Bep Anh Trung 2");
    mcpLastSeq = ttmix::mcp::McpBridge::get().latestCommandSeq();
    kit.findMissing = [this] (const juce::String& name, juce::int64 size) { return library.findByName (name, size); };
    kit.hostTempo = [this] { return hostBpm.load(); };
    kit.onPatternBankChanged = [this] (const PatternBank& b) { publishPatternBank (b); };
    publishPatternBank (kit.getPatternBank());
    // A preview starts once the sample (and its render at the song's tempo / key) is ready.
    kit.onLoaded = [this] (int slot) {
        if (slot == keysSlot && keysAutoRoot)
        {
            keysAutoRoot = false;
            if (const auto* smp = kit.getSample (keysSlot))
            {
                const int root = rootNoteFor (smp->info);
                auto k = kit.getKeys();
                k.rootNote = root >= 0 ? root : 60;
                kit.setKeys (k);
            }
        }
        // A key zone without a note in its file name: the note the sound plays.
        if (slot >= keyZoneBase && slot < numSlots && kit.getZoneRoot (slot) < 0)
            if (const auto* smp = kit.getSample (slot))
            {
                if (smp->info.note >= 0.0f)
                    kit.setZoneRoot (slot, juce::jlimit (0, 127, (int) std::lround (smp->info.note)));
                else if (smp->info.keyTonic >= 0)
                    kit.setZoneRoot (slot, rootNoteFor (smp->info));
            }
        if (slot >= keyZoneBase && slot < numSlots)
            checkZoneOctave();
        if (slot >= 0 && slot < numPads && autoGateOnLoad[(size_t) slot])
        {
            autoGateOnLoad[(size_t) slot] = false;
            if (const auto* smp = kit.getSample (slot))
            {
                const double sec = smp->sampleRate > 0.0 ? (double) smp->length / smp->sampleRate : 0.0;
                if (sec >= 1.5 || smp->info.bpm > 0.0f)
                {
                    auto p = kit.getPad (slot);
                    if (p.oneShot)
                    {
                        p.oneShot = false;
                        kit.setPad (slot, p);
                    }
                }
            }
        }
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
    ttmix::mcp::McpBridge::get().unregisterInstance (mcpSlot);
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
    currentRate = sampleRate;
    aftertouchPoly = aftertouchChannel = 0.0f;
    keyboard.reset();
    uiHeld.fill (0.0f);
    midiHeld.fill (0.0f);
    numHeld = 0;
    repeater.stop();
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
    // Held: it plays while the mouse is down and stops (short fade) when it goes up.
    p.oneShot = false;
    p.releaseMs = 30.0f;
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

void SamplerProcessor::triggerPad (int pad, bool down, float velocity)
{
    const int vel = juce::jlimit (1, 127, juce::roundToInt (velocity * 127.0f));
    const auto scope = padFifo.write (1);
    if (scope.blockSize1 > 0)
        padEvents[(size_t) scope.startIndex1] = (vel << 16) | (pad * 2 + (down ? 1 : 0));
}

void SamplerProcessor::stopAllSound() noexcept
{
    stopPreview();
    patternPlaying.store (false, std::memory_order_release);
    patternRecording.store (false, std::memory_order_release);
    stopAllRequested.store (true, std::memory_order_release);
}

void SamplerProcessor::publishPatternBank (const PatternBank& b)
{
    const int writeIdx = 1 - patternReadIdx.load (std::memory_order_acquire);
    patternBankBuf[(size_t) writeIdx] = b;
    patternReadIdx.store (writeIdx, std::memory_order_release);
}

int SamplerProcessor::importRecentToPattern()
{
    if (recentNotes.empty())
        return 0;
    std::vector<CapturedNote> cap;
    cap.reserve (recentNotes.size());
    for (const auto& n : recentNotes)
        if (n.velocity > 0.0f)
            cap.push_back ({ n.time, n.note, (uint8_t) juce::jlimit (1, 127, juce::roundToInt (n.velocity * 127.0f)) });
    if (cap.empty())
        return 0;
    auto pat = kit.getPattern();
    int sc = 0, sk = 0;
    keysScaleFor (kit.getKeys(), kit.getSong().key, kit.getSong().minor, sc, sk);
    const int count = quantizeRecentToPattern (cap, kit.currentTempo(), sc, sk, pat);
    if (count > 0)
        kit.setPattern (pat);
    return count;
}

void SamplerProcessor::pushRecHit (int pad, uint8_t vel) noexcept
{
    const int st = patternStep.load (std::memory_order_relaxed);
    if (! patternRecording.load (std::memory_order_relaxed) || ! patternPlaying.load (std::memory_order_relaxed)
        || st < 0 || pad < 0 || pad >= numPads)
        return;
    const auto scope = recFifo.write (1);
    if (scope.blockSize1 > 0)
        recEvents[(size_t) scope.startIndex1] = { pad, st, vel };
}

void SamplerProcessor::drainRecordedSteps()
{
    const int ready = recFifo.getNumReady();
    if (ready <= 0)
        return;
    auto pat = kit.getPattern();
    bool changed = false;
    const auto scope = recFifo.read (ready);
    auto apply = [&] (int start, int n) {
        for (int i = 0; i < n; ++i)
        {
            const auto& h = recEvents[(size_t) (start + i)];
            if (h.step < 0 || h.step >= pat.numSteps)
                continue;
            int row = -1;
            for (int r = 0; r < pat.numRows; ++r)
                if (pat.rows[(size_t) r].pad == h.pad)
                {
                    row = r;
                    break;
                }
            if (row < 0 && pat.numRows < maxPatternRows)
            {
                row = pat.numRows++;
                pat.rows[(size_t) row] = PatternRow {};
                pat.rows[(size_t) row].pad = h.pad;
            }
            if (row >= 0)
            {
                pat.rows[(size_t) row].vel[(size_t) h.step] = std::max<uint8_t> (1, h.vel);
                changed = true;
            }
        }
    };
    apply (scope.startIndex1, scope.blockSize1);
    apply (scope.startIndex2, scope.blockSize2);
    if (changed)
        kit.setPattern (pat);
}

juce::File SamplerProcessor::exportPatternMidi (int filterOutput)
{
    const auto& pat = kit.getPattern();
    std::array<int, maxPatternRows> rowOuts {};
    for (int r = 0; r < pat.numRows && r < maxPatternRows; ++r)
        rowOuts[(size_t) r] = defaultOutputForTag (kit.getTag (pat.rows[(size_t) r].pad));

    const auto notes = collectPatternMidi (pat, patternSwing.load (std::memory_order_relaxed),
                                           filterOutput, filterOutput >= 0 ? &rowOuts : nullptr);
    if (notes.empty())
        return {};

    constexpr short ppq = 960;
    juce::MidiMessageSequence seq;
    const double bpm = kit.currentTempo();
    seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / (bpm > 10.0 ? bpm : 120.0))), 0.0);
    for (const auto& n : notes)
    {
        const double onTick = n.startBeat * ppq;
        const double offTick = (n.startBeat + n.durBeats) * ppq;
        seq.addEvent (juce::MidiMessage::noteOn (1, n.note, (juce::uint8) n.velocity), onTick);
        seq.addEvent (juce::MidiMessage::noteOff (1, n.note), offTick);
    }
    seq.updateMatchedPairs();

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    mf.addTrack (seq);
    const juce::String suffix = filterOutput >= 0 ? ("_out" + juce::String (filterOutput + 1)) : "_all";
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("BepAnhTrung2_Ve" + suffix + ".mid");
    if (auto os = file.createOutputStream())
    {
        os->setPosition (0);
        os->truncate();
        mf.writeTo (*os);
    }
    return file;
}

juce::File SamplerProcessor::exportSingleTrackMidi (int rowIndex)
{
    const auto& pat = kit.getPattern();
    const auto notes = collectSingleTrackMidi (pat, patternSwing.load (std::memory_order_relaxed), rowIndex);
    if (notes.empty())
        return {};

    constexpr short ppq = 960;
    juce::MidiMessageSequence seq;
    const double bpm = kit.currentTempo();
    seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / (bpm > 10.0 ? bpm : 120.0))), 0.0);
    for (const auto& n : notes)
    {
        seq.addEvent (juce::MidiMessage::noteOn (1, n.note, (juce::uint8) n.velocity), n.startBeat * ppq);
        seq.addEvent (juce::MidiMessage::noteOff (1, n.note), (n.startBeat + n.durBeats) * ppq);
    }
    seq.updateMatchedPairs();

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    mf.addTrack (seq);
    const juce::String suffix = rowIndex < 0 ? "_phim" : ("_row" + juce::String (rowIndex + 1));
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("BepAnhTrung2_Track" + suffix + ".mid");
    if (auto os = file.createOutputStream())
    {
        os->setPosition (0);
        os->truncate();
        mf.writeTo (*os);
    }
    return file;
}

juce::File SamplerProcessor::exportPatternWav (int bars)
{
    const auto& pat = kit.getPattern();
    bool hasAny = pat.numKeyEvents > 0;
    for (int r = 0; r < pat.numRows && ! hasAny; ++r)
        if (! pat.rows[(size_t) r].muted)
            for (int s = 0; s < pat.numSteps && ! hasAny; ++s)
                if (pat.rows[(size_t) r].vel[(size_t) s] > 0)
                    hasAny = true;
    if (! hasAny)
        return {};

    const auto* snap = kit.getLatestSnapshot();
    if (snap == nullptr)
        return {};

    constexpr double sr = 48000.0;
    const double bpm = kit.currentTempo() > 10.0 ? kit.currentTempo() : 120.0;
    const int steps = (pat.numSteps == 32) ? 32 : 16;
    const double beatsPerLoop = (double) steps * PatternPlayer::stepBeats;
    const int totalBars = juce::jlimit (1, 4, bars);
    const int totalSamples = juce::jmax (1, (int) std::lround ((beatsPerLoop * (double) totalBars) * (60.0 / bpm) * sr));

    auto offEngine = std::make_unique<SamplerEngine>();
    offEngine->prepare (sr);
    offEngine->setHostTempo (bpm);
    offEngine->setSnapshot (snap);

    PatternPlayer offPlayer;
    offPlayer.reset();
    const float sw = patternSwing.load (std::memory_order_relaxed);

    juce::AudioBuffer<float> rendered (2, totalSamples);
    rendered.clear();
    constexpr int block = 256;
    double ppq = 0.0;
    const double beatsPerSample = bpm / (60.0 * sr);

    for (int off = 0; off < totalSamples; off += block)
    {
        const int n = juce::jmin (block, totalSamples - off);
        offPlayer.process (pat, true, n, sr, bpm, ppq, sw, [&] (const PatternEvent& ev) {
            const float vel = (float) ev.velocity / 127.0f;
            if (ev.isKey)
            {
                if (ev.isNoteOn) offEngine->keyOn (ev.note, vel);
                else offEngine->keyOff (ev.note);
            }
            else if (ev.isNoteOn)
            {
                offEngine->noteOn (ev.pad, vel);
            }
        });
        float* ptrs[2] = { rendered.getWritePointer (0) + off, rendered.getWritePointer (1) + off };
        offEngine->render (ptrs, 1, n);
        ppq += (double) n * beatsPerSample;
    }

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Bep Anh Trung 2");
    dir.createDirectory();
    const auto outFile = dir.getChildFile ("BAT2_Loop_" + juce::String (juce::roundToInt (bpm)) + "BPM_"
                                           + juce::String (juce::Time::getCurrentTime().toMilliseconds()) + ".wav");
    outFile.deleteFile();
    juce::WavAudioFormat wav;
    if (auto stream = std::unique_ptr<juce::FileOutputStream> (outFile.createOutputStream()))
    {
        if (auto writer = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (stream.get(), sr, 2, 24, {}, 0)))
        {
            stream.release();
            writer->writeFromAudioSampleBuffer (rendered, 0, totalSamples);
            return outFile;
        }
    }
    return {};
}

void SamplerProcessor::playKey (int note, float velocity)
{
    if (! juce::isPositiveAndBelow (note, 128))
        return;
    const int vel = velocity > 0.0f ? juce::jlimit (1, 127, juce::roundToInt (velocity * 127.0f)) : 0;
    const auto scope = keyFifo.write (1);
    if (scope.blockSize1 > 0)
        keyEvents[(size_t) scope.startIndex1] = (note << 8) | vel;
}

void SamplerProcessor::assignKeysSound (const juce::File& file, Tag tag)
{
    PadSettings p;
    p.oneShot = false;   // the note sounds while the key is held
    p.releaseMs = 250.0f;
    keysAutoRoot = true;
    if (kit.keyZoneCount() > 0)
        kit.clearKeyZones();
    kit.assign (keysSlot, file, tag, false);
    kit.setPad (keysSlot, p);
    auto k = kit.getKeys();
    k.enabled = true;     // a sound for the keys: the keys play it (drums stay on the pads)
    kit.setKeys (k);
}

juce::Array<juce::File> SamplerProcessor::soundsIn (const juce::File& folder)
{
    // The folder's own sounds; when it holds none, those of its subfolders.
    juce::Array<juce::File> out;
    for (bool deep : { false, true })
    {
        for (const auto& it : juce::RangedDirectoryIterator (folder, deep, "*", juce::File::findFiles))
        {
            if (isAudioFile (it.getFile()))
                out.add (it.getFile());
            if (out.size() >= 4000)
                break;
        }
        if (! out.isEmpty())
            break;
    }
    std::sort (out.begin(), out.end(), [] (const juce::File& a, const juce::File& b) {
        return a.getFullPathName().compareNatural (b.getFullPathName()) < 0;
    });
    return out;
}

SamplerProcessor::KeysLoad SamplerProcessor::assignKeysFiles (const juce::Array<juce::File>& files)
{
    std::vector<int> roots, penalties;
    for (const auto& f : files)
    {
        roots.push_back (noteFromFileName (f.getFileNameWithoutExtension().toStdString()));
        penalties.push_back (zonePenalty (f.getFullPathName().toStdString()));
    }
    std::vector<KitModel::KeyZone> zones;
    KeysLoad r;
    for (int i : pickKeyZones (roots, numKeyZones, penalties))
    {
        zones.push_back ({ files[i], roots[(size_t) i] });
        const int root = roots[(size_t) i];
        if (root >= 0)
        {
            r.lowest = r.lowest < 0 ? root : juce::jmin (r.lowest, root);
            r.highest = juce::jmax (r.highest, root);
        }
    }
    r.sounds = (int) zones.size();
    if (zones.empty())
        return r;
    zoneOctaveCheck = false; // not while the zones are being put in
    kit.assignKeyZones (zones);
    zoneOctaveCheck = true;
    checkZoneOctave();
    auto k = kit.getKeys();
    k.enabled = true;  // the keys play the folder (drums stay on the pads)
    k.multi = false;
    kit.setKeys (k);
    return r;
}

void SamplerProcessor::checkZoneOctave()
{
    // Once every zone has loaded: the octave the names use, checked against the notes heard.
    if (! zoneOctaveCheck || kit.zonesLoading())
        return;
    zoneOctaveCheck = false;
    std::vector<std::pair<int, float>> pairs;
    for (int z = 0; z < numKeyZones; ++z)
        if (const auto* smp = kit.getSample (keyZoneBase + z))
            pairs.push_back ({ kit.getZoneRoot (keyZoneBase + z), smp->info.note });
    if (const int shift = zoneOctaveFix (pairs))
        kit.shiftZoneRoots (shift);
}

juce::String SamplerProcessor::keysSoundName() const
{
    const int zones = kit.keyZoneCount();
    if (zones > 0)
    {
        const juce::File first (kit.getPath (keyZoneBase));
        return first.getParentDirectory().getFileName() + juce::String::fromUTF8 ("  \xc2\xb7  ") + juce::String (zones) + juce::String::fromUTF8 (" \xc3\xa2m");
    }
    return kit.getName (keysSlot);
}

void SamplerProcessor::holdPad (std::array<float, numPads>& which, int pad, float velocity, int offset) noexcept
{
    // A pad counts as held while the UI or MIDI holds it; the first one held starts LAP.
    const auto i = (size_t) pad;
    const bool was = uiHeld[i] > 0.0f || midiHeld[i] > 0.0f;
    which[i] = velocity;
    const bool now = uiHeld[i] > 0.0f || midiHeld[i] > 0.0f;
    if (now && ! was && numHeld++ == 0 && repeat.load())
        repeater.start (offset);
    else if (! now && was && --numHeld == 0)
        repeater.stop();
}

void SamplerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const int numSamples = buffer.getNumSamples();

    // Offline export right after a project opens: the samples are still being read in the
    // background, so wait for them (up to 5 s) instead of rendering silence into the file.
    // Only for an offline render on a non-message thread; real-time playback never waits.
    if (isNonRealtime() && ! juce::MessageManager::existsAndIsCurrentThread()
        && (statesPending.load() > 0 || kit.outstandingLoads() > 0))
    {
        const auto until = juce::Time::getMillisecondCounterHiRes() + 5000.0;
        while ((statesPending.load() > 0 || kit.outstandingLoads() > 0) && juce::Time::getMillisecondCounterHiRes() < until)
            juce::Thread::sleep (2);
    }

    const auto* snap = kit.acquire();
    engine.setSnapshot (snap);

    if (stopAllRequested.exchange (false, std::memory_order_acq_rel))
    {
        engine.allNotesOff();
        uiHeld.fill (0.0f);
        midiHeld.fill (0.0f);
        numHeld = 0;
        repeater.stop();
        patternPlayer.reset();
        patternStep.store (-1, std::memory_order_relaxed);
        keyboard.reset();
    }

    // Adds pad clicks from the UI to the host's MIDI, and lights the pads for host notes.
    keyboard.processNextMidiBuffer (midi, 0, numSamples, true);

    // Tempo from the DAW each block (tape-synced pads follow it; renders follow it on the
    // message thread). None (standalone): the kit's song tempo.
    double bpmNow = 0.0, ppqNow = -1.0, beatsPerBar = 4.0, barStartNow = -1.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm())
                bpmNow = *bpm;
            if (pos->getIsPlaying())
                if (auto ppq = pos->getPpqPosition())
                {
                    ppqNow = juce::jmax (0.0, *ppq);
                    if (auto bar = pos->getPpqPositionOfLastBarStart())
                        barStartNow = *bar;
                }
            if (auto sig = pos->getTimeSignature())
                if (sig->numerator > 0 && sig->denominator > 0)
                    beatsPerBar = sig->numerator * 4.0 / sig->denominator;
        }
    hostBpm.store (bpmNow);
    engine.setHostTempo (bpmNow);
    engine.setBeatsPerBar (beatsPerBar);
    engine.setTransport (ppqNow, barStartNow);

    // MCP Live Pattern Sequencer (lock-free, sample-accurate DAW BPM/PPQ sync):
    if (const auto* br = ttmix::mcp::McpBridge::get().raw())
    {
        if (mcpSlot >= 0)
            ttmix::mcp::McpBridge::get().updateTelemetry (
                mcpSlot, 0, 0, -100.0f, -100.0f, false, 0.0f, 0.0f, 0.0f,
                (float) (bpmNow > 0.0 ? bpmNow : 120.0), ppqNow >= 0.0);

        const auto& pat = br->pattern;
        const int target = pat.targetSlot.load (std::memory_order_relaxed);
        if (pat.active.load (std::memory_order_acquire) != 0
            && (target < 0 || target == mcpSlot)
            && ppqNow >= 0.0 && bpmNow > 0.0 && currentRate > 0.0)
        {
            const double lenBeats = std::max (1.0, (double) pat.lengthBeatsX1000.load (std::memory_order_relaxed) * 0.001);
            const int noteCnt = juce::jlimit (0, ttmix::mcp::kMaxPatternNotes, pat.noteCount.load (std::memory_order_relaxed));
            const double beatsPerSample = bpmNow / (60.0 * currentRate);
            const double blockBeats = (double) numSamples * beatsPerSample;
            const double b0 = std::fmod (ppqNow, lenBeats);
            const double b1 = b0 + blockBeats;

            auto sampleOffsetFor = [&] (double evBeat) -> int {
                double rel = evBeat - b0;
                if (rel < 0.0 && b1 >= lenBeats)
                    rel += lenBeats;
                if (rel >= 0.0 && rel < blockBeats)
                    return juce::jlimit (0, std::max (0, numSamples - 1), (int) std::lround (rel / beatsPerSample));
                return -1;
            };

            for (int i = 0; i < noteCnt; ++i)
            {
                const auto& pn = pat.notes[i];
                const double sBeat = std::fmod ((double) pn.startBeatX1000 * 0.001, lenBeats);
                const double eBeat = std::fmod (sBeat + std::max (0.05, (double) pn.durBeatX1000 * 0.001), lenBeats);
                const int onOff = sampleOffsetFor (sBeat);
                if (onOff >= 0)
                    midi.addEvent (juce::MidiMessage::noteOn (juce::jlimit (1, 16, (int) pn.channel),
                                                              (int) pn.pitch, (juce::uint8) pn.velocity),
                                   onOff);
                const int offOff = sampleOffsetFor (eBeat);
                if (offOff >= 0)
                    midi.addEvent (juce::MidiMessage::noteOff (juce::jlimit (1, 16, (int) pn.channel),
                                                               (int) pn.pitch),
                                   offOff);
            }
            lastSeqPpq = ppqNow;
        }
        else if (lastSeqPpq >= 0.0)
        {
            // Transport stopped or pattern cleared: send all-notes-off cleanly.
            midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
            lastSeqPpq = -1.0;
        }
    }
    const double tempoNow = bpmNow > 0.0 ? bpmNow : (snap != nullptr ? snap->songTempo : 120.0);
    repeater.setStep (repeatStep.load());
    repeater.beginBlock (samplesPlayed, tempoNow, currentRate, ppqNow);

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
                const int pad = (e & 0xffff) / 2;
                const bool down = (e & 1) != 0;
                const float vel = (float) (e >> 16) / 127.0f;
                const double t = (double) samplesPlayed / currentRate;
                if (down)
                    engine.noteOn (pad, vel);
                else
                    engine.noteOff (pad);
                if (pad < numPads)
                {
                    pushNote (t, defaultNoteForPad (pad), down ? vel : 0.0f);
                    holdPad (uiHeld, pad, down ? vel : 0.0f, 0);
                    if (down)
                        pushRecHit (pad, (uint8_t) (e >> 16));
                }
            }
        };
        apply (scope.startIndex1, scope.blockSize1);
        apply (scope.startIndex2, scope.blockSize2);
    }
    {
        const auto scope = keyFifo.read (keyFifo.getNumReady());
        auto apply = [this] (int start, int n) {
            for (int i = 0; i < n; ++i)
            {
                const int e = keyEvents[(size_t) (start + i)];
                const int note = e >> 8;
                const float vel = (float) (e & 0xff) / 127.0f;
                if (vel > 0.0f)
                    engine.keyOn (note, vel);
                else
                    engine.keyOff (note);
                pushNote ((double) samplesPlayed / currentRate, note, vel);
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

    // Tab VE PatternPlayer: collect sample-accurate events for this block (zero allocations).
    std::array<PatternEvent, 128> patEvents {};
    int numPatEvents = 0;
    {
        const auto& bank = patternBankBuf[(size_t) patternReadIdx.load (std::memory_order_acquire)];
        patternPlayer.processBank (bank, requestedPatternSlot.load (std::memory_order_acquire),
                                   patternPlaying.load (std::memory_order_acquire), numSamples, currentRate,
                                   tempoNow, ppqNow, patternSwing.load (std::memory_order_relaxed),
                                   [&] (const PatternEvent& ev) noexcept {
                                       if (numPatEvents < (int) patEvents.size())
                                           patEvents[(size_t) numPatEvents++] = ev;
                                   });
        patternStep.store (patternPlayer.getCurrentStep(), std::memory_order_relaxed);
        playingPatternSlot.store (patternPlayer.getActiveSlot(), std::memory_order_relaxed);
        pendingPatternSlot.store (patternPlayer.getPendingSlot(), std::memory_order_relaxed);
    }
    int patCursor = 0;
    auto dispatchPatternUntil = [&] (int upTo) {
        while (patCursor < numPatEvents && patEvents[(size_t) patCursor].sampleOffset <= upTo)
        {
            const auto& ev = patEvents[(size_t) patCursor++];
            const float vf = (float) ev.velocity / 127.0f;
            if (ev.isKey)
            {
                if (ev.isNoteOn)
                    engine.keyOn (ev.note, vf);
                else
                    engine.keyOff (ev.note);
            }
            else if (ev.pad >= 0 && ev.pad < numPads)
            {
                engine.noteOn (ev.pad, vf);
                pushNote ((double) (samplesPlayed + ev.sampleOffset) / currentRate, defaultNoteForPad (ev.pad), vf);
            }
        }
    };

    auto renderPart = [&] (int start, int num) {
        if (num <= 0)
            return;
        while (num > 0)
        {
            dispatchPatternUntil (start);
            int chunk = num;
            if (patCursor < numPatEvents)
            {
                const int nextAt = patEvents[(size_t) patCursor].sampleOffset;
                if (nextAt > start && nextAt < start + chunk)
                    chunk = nextAt - start;
            }
            std::array<float*, numOutputs * 2> o {};
            for (size_t i = 0; i < o.size(); ++i)
                o[i] = outs[i] != nullptr ? outs[i] + start : nullptr;
            engine.render (o.data(), numPairs, chunk);
            start += chunk;
            num -= chunk;
        }
    };
    // LAP (note repeat): held pads (UI and MIDI) play again every step, on the sample and, while
    // the DAW plays, on its grid.
    const bool repeating = repeat.load();
    repeater.setSwing (repeatSwing.load());
    if (! repeating)
        repeater.stop();
    else if (numHeld > 0 && ! repeater.isActive())
        repeater.start (0); // switched on with pads already held
    auto renderRange = [&] (int start, int num) {
        while (num > 0)
        {
            if (! repeater.isActive())
            {
                renderPart (start, num);
                return;
            }
            const int n = juce::jmin (num, repeater.samplesToNext (start));
            renderPart (start, n);
            start += n;
            num -= n;
            if (num == 0)
                return; // a repeat due exactly here waits for this point's events (a note-off wins)
            const float grooveScale = repeater.velocityScale();
            repeater.fired();
            const double t = (double) (samplesPlayed + start) / currentRate;
            for (int p = 0; p < numPads; ++p)
            {
                const float vel = juce::jmax (uiHeld[(size_t) p], midiHeld[(size_t) p]) * grooveScale;
                if (vel > 0.0f)
                {
                    engine.noteOn (p, vel);
                    pushNote (t, defaultNoteForPad (p), vel);
                }
            }
        }
    };

    // Sample-accurate: render up to each event, then apply it.
    int pos = 0;
    for (const auto meta : midi)
    {
        const int at = juce::jlimit (0, numSamples, meta.samplePosition);
        renderRange (pos, at - pos);
        pos = juce::jmax (pos, at);

        const auto msg = meta.getMessage();
        if (msg.isNoteOnOrOff())
            pushNote ((double) (samplesPlayed + at) / currentRate, msg.getNoteNumber(), msg.isNoteOn() ? msg.getFloatVelocity() : 0.0f);
        if (snap == nullptr)
            continue;
        if (msg.isNoteOn())
        {
            const int pad = snap->noteToPad[(size_t) msg.getNoteNumber()];
            if (routeNote (msg.getNoteNumber(), snap->keys) == NoteRoute::Keys)
                engine.keyOn (msg.getNoteNumber(), msg.getFloatVelocity());
            else if (pad >= 0)
            {
                engine.noteOn (pad, msg.getFloatVelocity());
                if (pad < numPads)
                {
                    holdPad (midiHeld, pad, msg.getFloatVelocity(), at);
                    pushRecHit (pad, (uint8_t) juce::jlimit (1, 127, (int) msg.getVelocity()));
                }
            }
        }
        else if (msg.isNoteOff())
        {
            const int pad = snap->noteToPad[(size_t) msg.getNoteNumber()];
            // Note-offs go to both: a note may have started before keys mode was switched.
            engine.keyOff (msg.getNoteNumber());
            if (pad >= 0)
                engine.noteOff (pad);
            if (pad >= 0 && pad < numPads)
                holdPad (midiHeld, pad, 0.0f, at);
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
            {
                engine.allNotesOff();
                for (int p = 0; p < numPads; ++p)
                    holdPad (midiHeld, p, 0.0f, at);
            }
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
    samplesPlayed += numSamples;
    audioClock.store ((double) samplesPlayed / currentRate);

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

void SamplerProcessor::pushNote (double time, int note, float velocity) noexcept
{
    const auto scope = noteFifo.write (1);
    if (scope.blockSize1 > 0)
        noteEvents[(size_t) scope.startIndex1] = { time, note, velocity };
}

void SamplerProcessor::drainNotes()
{
    const auto scope = noteFifo.read (noteFifo.getNumReady());
    for (int i = 0; i < scope.blockSize1; ++i)
        recentNotes.push_back (noteEvents[(size_t) (scope.startIndex1 + i)]);
    for (int i = 0; i < scope.blockSize2; ++i)
        recentNotes.push_back (noteEvents[(size_t) (scope.startIndex2 + i)]);
    const double oldest = audioClock.load() - 60.0;
    while (! recentNotes.empty() && recentNotes.front().time < oldest)
        recentNotes.pop_front();
}

int SamplerProcessor::notesInLastMinute() const
{
    int n = 0;
    for (const auto& e : recentNotes)
        n += e.velocity > 0.0f ? 1 : 0;
    return n;
}

juce::File SamplerProcessor::keepLastMinute()
{
    drainNotes();
    double first = -1.0;
    for (const auto& e : recentNotes)
        if (e.velocity > 0.0f)
        {
            first = e.time;
            break;
        }
    if (first < 0.0)
        return {};

    constexpr int ppq = 960;
    const double bpm = kit.currentTempo();
    auto ticks = [&] (double t) { return (t - first) * bpm / 60.0 * ppq; };
    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60.0e6 / bpm)), 0.0);
    std::array<bool, 128> on {};
    double last = 0.0;
    for (const auto& e : recentNotes)
    {
        if (e.time < first || e.note < 0 || e.note > 127)
            continue;
        const double t = ticks (e.time);
        if (e.velocity > 0.0f)
        {
            seq.addEvent (juce::MidiMessage::noteOn (1, e.note, juce::jlimit (0.01f, 1.0f, e.velocity)), t);
            on[(size_t) e.note] = true;
        }
        else if (on[(size_t) e.note])
        {
            seq.addEvent (juce::MidiMessage::noteOff (1, e.note), t);
            on[(size_t) e.note] = false;
        }
        last = t;
    }
    // Notes still held end a sixteenth after the last event.
    for (int n = 0; n < 128; ++n)
        if (on[(size_t) n])
            seq.addEvent (juce::MidiMessage::noteOff (1, n), last + ppq / 4.0);
    seq.updateMatchedPairs();

    juce::MidiFile file;
    file.setTicksPerQuarterNote (ppq);
    file.addTrack (seq);
    const auto out = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Bep Anh Trung 2 - y tuong.mid");
    out.deleteFile();
    juce::FileOutputStream stream (out);
    if (! stream.openedOk() || ! file.writeTo (stream))
        return {};
    return out;
}

juce::File SamplerProcessor::saveRecording (const juce::String& name)
{
    std::vector<float> l, r;
    engine.takeCapture (l, r);
    // Trim the silence before the first sound and after the last (-60 dBFS), keep 5 ms.
    const float floor = 0.001f;
    size_t from = 0, to = l.size();
    while (from < to && std::abs (l[from]) < floor && std::abs (r[from]) < floor)
        ++from;
    while (to > from && std::abs (l[to - 1]) < floor && std::abs (r[to - 1]) < floor)
        --to;
    const auto rate = engine.getSampleRate();
    const auto pad = (size_t) (0.005 * rate);
    from = from > pad ? from - pad : 0;
    to = juce::jmin (l.size(), to + pad);
    if (to <= from + 16)
        return {};

    const auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Bep Anh Trung 2").getChildFile ("Resample");
    dir.createDirectory();
    const auto file = dir.getNonexistentChildFile (juce::File::createLegalFileName (name), ".wav", false);
    juce::AudioBuffer<float> buffer (2, (int) (to - from));
    buffer.copyFrom (0, 0, l.data() + from, (int) (to - from));
    buffer.copyFrom (1, 0, r.data() + from, (int) (to - from));
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
    if (stream == nullptr)
        return {};
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
    if (writer == nullptr)
        return {};
    writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    writer.reset();
    return file;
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
    root.setProperty ("padLayout", padLayout.load(), nullptr);
    root.setProperty ("computerKeys", computerKeys.load(), nullptr);
    root.setProperty ("repeatStep", repeatStep.load(), nullptr);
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
    padLayout.store (juce::jlimit (0, 1, (int) root.getProperty ("padLayout", 0)));
    computerKeys.store ((bool) root.getProperty ("computerKeys", true));
    repeatStep.store (juce::jlimit (0, NoteRepeat::numSteps - 1, (int) root.getProperty ("repeatStep", NoteRepeat::defaultStep)));

    // The kit is message-thread data; hosts may call this from another thread.
    auto kitTree = root.getChildWithName (KitModel::kitType()).createCopy();
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        kit.fromTree (kitTree);
        return;
    }
    ++statesPending;
    juce::MessageManager::callAsync ([safe = juce::WeakReference<SamplerProcessor> (this), kitTree] {
        if (auto* p = safe.get())
        {
            p->kit.fromTree (kitTree);
            --p->statesPending;
        }
    });
}

void SamplerProcessor::pollMcpCommands()
{
    ttmix::mcp::McpCommand cmd;
    auto& bridge = ttmix::mcp::McpBridge::get();
    bridge.touch (mcpSlot);
    while (bridge.pollCommand (mcpLastSeq, mcpSlot, ttmix::mcp::InstanceKind::BepAnhTrung2, cmd))
    {
        const auto kind = (ttmix::mcp::CmdKind) cmd.cmd;
        if (kind == ttmix::mcp::CmdKind::TriggerPad)
        {
            const int pad = juce::jlimit (0, numPads - 1, cmd.i0);
            const float vel = juce::jlimit (0.05f, 1.0f, cmd.f0 > 0.0f ? cmd.f0 : 0.85f);
            triggerPad (pad, true, vel);
            juce::Timer::callAfterDelay (120, [safe = juce::WeakReference<SamplerProcessor> (this), pad] {
                if (auto* p = safe.get())
                    p->triggerPad (pad, false, 0.0f);
            });
        }
        else if (kind == ttmix::mcp::CmdKind::PlayNotes)
        {
            const int cnt = juce::jlimit (0, 8, cmd.i0);
            const int holdMs = juce::jlimit (60, 4000, cmd.i1 > 0 ? cmd.i1 : 400);
            for (int i = 0; i < cnt; ++i)
            {
                const int note = juce::jlimit (0, 127, (int) cmd.notes[i]);
                playKey (note, 0.85f);
                juce::Timer::callAfterDelay (holdMs, [safe = juce::WeakReference<SamplerProcessor> (this), note] {
                    if (auto* p = safe.get())
                        p->playKey (note, 0.0f);
                });
            }
        }
        else if (kind == ttmix::mcp::CmdKind::SetParam)
        {
            if (auto* p = state.getParameter (juce::String (cmd.textA)))
                p->setValueNotifyingHost (p->convertTo0to1 (cmd.f0));
        }
    }
}
} // namespace ttmix::sampler

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ttmix::sampler::SamplerProcessor();
}
