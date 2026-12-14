#include "KitModel.h"
#include "dsp/SfzParser.h"
#include "SharedSync.h"
#include "dsp/KeyZones.h"
#include "SampleLoader.h"
#include "Recipes.h"
#include "dsp/Scales.h"

#include <cstring>
#include <set>

namespace ttmix::sampler
{
namespace
{
    // Pad settings <-> ValueTree. Names are permanent (kits and projects store them).
    void writePad (juce::ValueTree& t, const PadSettings& p)
    {
        t.setProperty ("start", p.start, nullptr);
        t.setProperty ("end", p.end, nullptr);
        t.setProperty ("tune", p.tune, nullptr);
        t.setProperty ("fine", p.fine, nullptr);
        t.setProperty ("gain", p.gainDb, nullptr);
        t.setProperty ("pan", p.pan, nullptr);
        t.setProperty ("attack", p.attackMs, nullptr);
        t.setProperty ("decay", p.decayMs, nullptr);
        t.setProperty ("sustain", p.sustain, nullptr);
        t.setProperty ("release", p.releaseMs, nullptr);
        t.setProperty ("cutoff", p.cutoffHz, nullptr);
        t.setProperty ("reso", p.resonance, nullptr);
        t.setProperty ("fmode", p.filterMode, nullptr);
        t.setProperty ("velvol", p.velToVol, nullptr);
        t.setProperty ("choke", p.choke, nullptr);
        t.setProperty ("mono", p.mono, nullptr);
        t.setProperty ("oneshot", p.oneShot, nullptr);
        t.setProperty ("phaseinv", p.phaseInvert, nullptr);
        t.setProperty ("out", p.output, nullptr);
        t.setProperty ("loopbars", p.loopBars, nullptr);
        t.setProperty ("loopstart", p.loopStart, nullptr);
        t.setProperty ("stretch", p.stretch, nullptr);
        t.setProperty ("sync", p.sync, nullptr);
        t.setProperty ("srcbpm", p.sourceBpm, nullptr);
        t.setProperty ("fkey", p.followKey, nullptr);
        t.setProperty ("gsize", p.grain.sizeMs, nullptr);
        t.setProperty ("gdens", p.grain.density, nullptr);
        t.setProperty ("gspread", p.grain.spread, nullptr);
        t.setProperty ("grev", p.grain.reverse, nullptr);
        t.setProperty ("gfreeze", p.grain.freeze, nullptr);
        for (int i = 0; i < 2; ++i)
        {
            const juce::String n (i + 1);
            const auto& l = p.lfo[(size_t) i];
            t.setProperty ("lfo" + n + "shape", l.shape, nullptr);
            t.setProperty ("lfo" + n + "rate", l.rateHz, nullptr);
            t.setProperty ("lfo" + n + "sync", l.sync, nullptr);
            t.setProperty ("lfo" + n + "div", l.division, nullptr);
            t.setProperty ("lfo" + n + "retrig", l.retrigger, nullptr);
            t.setProperty ("env" + n + "a", p.modEnv[(size_t) i].attackMs, nullptr);
            t.setProperty ("env" + n + "d", p.modEnv[(size_t) i].decayMs, nullptr);
        }
        for (int i = 0; i < modRoutesPerPad; ++i)
        {
            const juce::String n (i + 1);
            const auto& r = p.mod[(size_t) i];
            t.setProperty ("mod" + n + "src", r.source, nullptr);
            t.setProperty ("mod" + n + "dst", r.target, nullptr);
            t.setProperty ("mod" + n + "amt", r.amount, nullptr);
        }
        for (int i = 0; i < maxLayers; ++i)
        {
            const juce::String n (i);
            t.setProperty ("vel" + n + "lo", p.layerVel[(size_t) i].lo, nullptr);
            t.setProperty ("vel" + n + "hi", p.layerVel[(size_t) i].hi, nullptr);
        }
    }

    // FX slots <-> ValueTree: values by parameter ID, so modules can gain parameters later.
    void writeFxSlots (juce::ValueTree& parent, const std::array<FxSlotSettings, fxSlotsPerPad>& slots)
    {
        for (int i = 0; i < fxSlotsPerPad; ++i)
        {
            const auto& sl = slots[(size_t) i];
            const int index = sl.key.empty() ? -1 : dsp::moduleIndexForKey (sl.key);
            if (index < 0)
                continue;
            juce::ValueTree f ("Fx");
            f.setProperty ("slot", i, nullptr);
            f.setProperty ("key", juce::String (sl.key), nullptr);
            f.setProperty ("on", sl.on, nullptr);
            const auto& params = dsp::moduleRegistry()[(size_t) index].params;
            for (size_t j = 0; j < params.size() && j < (size_t) maxFxParams; ++j)
                f.setProperty (params[j].id, sl.values[j], nullptr);
            parent.appendChild (f, nullptr);
        }
    }

    void readFxSlots (const juce::ValueTree& parent, std::array<FxSlotSettings, fxSlotsPerPad>& slots)
    {
        for (const auto& f : parent)
        {
            if (! f.hasType ("Fx"))
                continue;
            const int i = (int) f.getProperty ("slot", -1);
            const auto key = f.getProperty ("key").toString().toStdString();
            if (! juce::isPositiveAndBelow (i, fxSlotsPerPad) || ! isPadFxKey (key))
                continue;
            auto sl = defaultFxSlot (key);
            sl.on = (bool) f.getProperty ("on", true);
            const auto& params = dsp::moduleRegistry()[(size_t) dsp::moduleIndexForKey (key)].params;
            for (size_t j = 0; j < params.size() && j < (size_t) maxFxParams; ++j)
            {
                // Choices are stored as an index (min = max = 0 in the spec).
                const float hi = params[j].unit == dsp::Unit::Choice ? (float) (dsp::countChoices (params[j].choices) - 1)
                               : params[j].unit == dsp::Unit::Toggle ? 1.0f : params[j].max;
                sl.values[j] = juce::jlimit (params[j].min, juce::jmax (params[j].min, hi), (float) f.getProperty (params[j].id, params[j].def));
            }
            slots[(size_t) i] = sl;
        }
    }

    void setFxValue (FxSlotSettings& sl, const char* id, float v)
    {
        const int index = dsp::moduleIndexForKey (sl.key);
        if (index < 0)
            return;
        const auto& params = dsp::moduleRegistry()[(size_t) index].params;
        for (size_t j = 0; j < params.size() && j < (size_t) maxFxParams; ++j)
            if (std::strcmp (params[j].id, id) == 0)
                sl.values[j] = v;
    }

    PadSettings readPad (const juce::ValueTree& t)
    {
        PadSettings d, p;
        auto f = [&] (const char* id, float def, float lo, float hi) {
            return juce::jlimit (lo, hi, (float) t.getProperty (id, def));
        };
        p.start = f ("start", d.start, 0.0f, 1.0f);
        p.end = f ("end", d.end, 0.0f, 1.0f);
        p.tune = f ("tune", d.tune, -24.0f, 24.0f);
        p.fine = f ("fine", d.fine, -100.0f, 100.0f);
        p.gainDb = f ("gain", d.gainDb, -60.0f, 12.0f);
        p.pan = f ("pan", d.pan, -1.0f, 1.0f);
        p.attackMs = f ("attack", d.attackMs, 0.3f, 2000.0f);
        p.decayMs = f ("decay", d.decayMs, 5.0f, 10000.0f);
        p.sustain = f ("sustain", d.sustain, 0.0f, 1.0f);
        p.releaseMs = f ("release", d.releaseMs, 5.0f, 5000.0f);
        p.cutoffHz = f ("cutoff", d.cutoffHz, 40.0f, 20000.0f);
        p.resonance = f ("reso", d.resonance, 0.0f, 1.0f);
        p.filterMode = juce::jlimit (0, 3, (int) t.getProperty ("fmode", d.filterMode));
        p.velToVol = f ("velvol", d.velToVol, 0.0f, 1.0f);
        p.choke = juce::jlimit (0, numChokeGroups, (int) t.getProperty ("choke", d.choke));
        p.mono = (bool) t.getProperty ("mono", d.mono);
        p.oneShot = (bool) t.getProperty ("oneshot", d.oneShot);
        p.phaseInvert = (bool) t.getProperty ("phaseinv", d.phaseInvert);
        p.output = juce::jlimit (0, numOutputs - 1, (int) t.getProperty ("out", d.output));
        p.loopBars = juce::jlimit (0, numLoopLengths - 1, (int) t.getProperty ("loopbars", d.loopBars));
        p.loopStart = juce::jlimit (0, numLoopStarts - 1, (int) t.getProperty ("loopstart", d.loopStart));
        p.stretch = juce::jlimit (0, numStretchModes - 1, (int) t.getProperty ("stretch", d.stretch));
        p.sync = (bool) t.getProperty ("sync", d.sync);
        p.sourceBpm = f ("srcbpm", d.sourceBpm, 0.0f, 300.0f);
        p.followKey = (bool) t.getProperty ("fkey", d.followKey);
        p.grain.sizeMs = f ("gsize", d.grain.sizeMs, 10.0f, 500.0f);
        p.grain.density = f ("gdens", d.grain.density, 1.0f, 8.0f);
        p.grain.spread = f ("gspread", d.grain.spread, 0.0f, 1.0f);
        p.grain.reverse = (bool) t.getProperty ("grev", d.grain.reverse);
        p.grain.freeze = (bool) t.getProperty ("gfreeze", d.grain.freeze);
        for (int i = 0; i < 2; ++i)
        {
            const juce::String n (i + 1);
            auto& l = p.lfo[(size_t) i];
            l.shape = juce::jlimit (0, 4, (int) t.getProperty ("lfo" + n + "shape", 0));
            l.rateHz = juce::jlimit (0.05f, 30.0f, (float) t.getProperty ("lfo" + n + "rate", 2.0f));
            l.sync = (bool) t.getProperty ("lfo" + n + "sync", false);
            l.division = juce::jlimit (0, 7, (int) t.getProperty ("lfo" + n + "div", 4));
            l.retrigger = (bool) t.getProperty ("lfo" + n + "retrig", true);
            p.modEnv[(size_t) i].attackMs = juce::jlimit (0.0f, 5000.0f, (float) t.getProperty ("env" + n + "a", 5.0f));
            p.modEnv[(size_t) i].decayMs = juce::jlimit (5.0f, 10000.0f, (float) t.getProperty ("env" + n + "d", 300.0f));
        }
        for (int i = 0; i < modRoutesPerPad; ++i)
        {
            const juce::String n (i + 1);
            auto& r = p.mod[(size_t) i];
            r.source = juce::jlimit (0, numModSources - 1, (int) t.getProperty ("mod" + n + "src", 0));
            r.target = juce::jlimit (0, numModTargets - 1, (int) t.getProperty ("mod" + n + "dst", 0));
            r.amount = juce::jlimit (-1.0f, 1.0f, (float) t.getProperty ("mod" + n + "amt", 0.0f));
        }
        for (int i = 0; i < maxLayers; ++i)
        {
            const juce::String n (i);
            p.layerVel[(size_t) i].lo = juce::jlimit (0, 127, (int) t.getProperty ("vel" + n + "lo", 0));
            p.layerVel[(size_t) i].hi = juce::jlimit (0, 127, (int) t.getProperty ("vel" + n + "hi", 127));
        }
        return p;
    }
}

KitModel::KitModel (SamplerEngine& e) : engine (e)
{
    // Send buses: A = reverb, B = delay, fully wet (the pads' send knobs set how much goes in).
    sendFx[0][0] = defaultFxSlot ("reverb");
    setFxValue (sendFx[0][0], "reverb_wet", 100.0f);
    sendFx[1][0] = defaultFxSlot ("delay");
    setFxValue (sendFx[1][0], "delay_wet", 100.0f);
    publish();
    startTimerHz (20);
}

KitModel::~KitModel()
{
    stopTimer();
    alive->store (false);
    pool.removeAllJobs (true, 5000);
}

juce::String KitModel::getName (int slot) const
{
    const auto& p = slots[(size_t) slot].path;
    return p.isEmpty() ? juce::String() : juce::File (p).getFileNameWithoutExtension();
}

void KitModel::setPad (int slot, const PadSettings& p)
{
    slots[(size_t) slot].settings = p;
    publish();
}

void KitModel::setKeys (const KeysSettings& k)
{
    keys = k;
    publish();
}

void KitModel::setFx (int pad, const PadFxSettings& f)
{
    if (! juce::isPositiveAndBelow (pad, numPads))
        return;
    fx[(size_t) pad] = f;
    for (auto& sl : fx[(size_t) pad].slots)
        if (! sl.key.empty() && ! isPadFxKey (sl.key))
            sl = FxSlotSettings {};
    publish();
}

void KitModel::setSendFx (int k, const std::array<FxSlotSettings, fxSlotsPerPad>& newSlots)
{
    if (! juce::isPositiveAndBelow (k, numSends))
        return;
    sendFx[(size_t) k] = newSlots;
    publish();
}

void KitModel::syncChains()
{
    const double sr = playbackRate.load();
    const bool rateChanged = std::abs (sr - chainRate) > 0.5;
    auto keysOf = [] (const std::array<FxSlotSettings, fxSlotsPerPad>& fxSlots) {
        std::array<std::string, fxSlotsPerPad> k;
        for (size_t i = 0; i < k.size(); ++i)
            k[i] = fxSlots[i].key;
        return k;
    };
    auto update = [&] (std::unique_ptr<FxChain>& chain, const std::array<FxSlotSettings, fxSlotsPerPad>& fxSlots, bool wanted) {
        if (! wanted)
        {
            if (chain != nullptr)
                retiredChains.push_back (std::move (chain));
            return;
        }
        const auto k = keysOf (fxSlots);
        if (chain != nullptr && ! rateChanged && chain->getKeys() == k)
            return;
        auto c = std::make_unique<FxChain> (k);
        c->prepare (sr, SamplerEngine::chunkFrames);
        if (chain != nullptr)
            retiredChains.push_back (std::move (chain));
        chain = std::move (c);
    };
    for (int p = 0; p < numPads; ++p)
        update (chains[(size_t) p], fx[(size_t) p].slots, fx[(size_t) p].hasModules());
    for (int k = 0; k < numSends; ++k)
        update (sendChains[(size_t) k], sendFx[(size_t) k], true);
    chainRate = sr;
}

void KitModel::buildZones (KitSnapshot& snap) const
{
    snap.songKey = song.key;
    snap.songMinor = song.minor;

    // The keys' own zones (a folder): each sound from its root, the notes between from the
    // nearest sound (pitched up or down).
    {
        std::vector<int> zoneSlots, roots;
        for (int z = 0; z < numKeyZones; ++z)
        {
            const auto& s = slots[(size_t) (keyZoneBase + z)];
            if (s.loading || s.sample == nullptr || s.root < 0)
                continue;
            zoneSlots.push_back (keyZoneBase + z);
            roots.push_back (s.root);
        }
        if (! roots.empty())
        {
            const auto map = mapKeyZones (roots);
            for (int n = 0; n < 128; ++n)
                if (map[(size_t) n] >= 0)
                {
                    snap.zonePad[(size_t) n] = (int16_t) zoneSlots[(size_t) map[(size_t) n]];
                    snap.zoneRoot[(size_t) n] = (int8_t) roots[(size_t) map[(size_t) n]];
                }
            snap.keyZones = true;
            return;
        }
    }

    if (! keys.multi)
        return;
    // Roots of the pads in the source pad's bank: the source pad's root note, the others their
    // detected note (or key).
    std::vector<std::pair<int, int>> roots; // pad, root
    const int bankStart = (keys.sourcePad / padsPerBank) * padsPerBank;
    for (int p = bankStart; p < bankStart + padsPerBank; ++p)
    {
        const auto* smp = slots[(size_t) p].sample;
        if (smp == nullptr)
            continue;
        int root = -1;
        if (p == keys.sourcePad)
            root = keys.rootNote;
        else if (smp->info.note >= 0.0f)
            root = juce::jlimit (0, 127, (int) std::lround (smp->info.note));
        else if (smp->info.keyTonic >= 0)
            root = 60 + smp->info.keyTonic - (smp->info.keyTonic > 6 ? 12 : 0);
        if (root >= 0)
            roots.push_back ({ p, root });
    }
    for (int n = 0; n < 128; ++n)
    {
        int best = -1, bestDist = 1000;
        for (size_t i = 0; i < roots.size(); ++i)
        {
            const int d = std::abs (n - roots[i].second);
            if (d < bestDist)
            {
                bestDist = d;
                best = (int) i;
            }
        }
        if (best >= 0)
        {
            snap.zonePad[(size_t) n] = (int16_t) roots[(size_t) best].first;
            snap.zoneRoot[(size_t) n] = (int8_t) roots[(size_t) best].second;
        }
    }
}

void KitModel::assignLayer (int slot, int layer, const juce::File& file)
{
    if (! juce::isPositiveAndBelow (slot, numPads) || layer < 1 || layer >= maxLayers)
        return;
    auto& s = slots[(size_t) slot];
    const auto i = (size_t) layer - 1;
    s.layerPath[i] = file.getFullPathName();
    s.layerSize[i] = file.existsAsFile() ? file.getSize() : -1;
    s.layerMissing[i] = false;
    const auto it = registry.find (s.layerPath[i]);
    if (it != registry.end())
    {
        s.layerSample[i] = it->second.get();
        s.layerLoading[i] = false;
    }
    else
    {
        s.layerSample[i] = nullptr;
        s.layerLoading[i] = true;
        startLoad (s.layerPath[i]);
    }
    publish();
}

void KitModel::clearLayer (int slot, int layer)
{
    if (! juce::isPositiveAndBelow (slot, numPads) || layer < 1 || layer >= maxLayers)
        return;
    auto& s = slots[(size_t) slot];
    s.layerPath[(size_t) layer - 1] = {};
    s.layerSample[(size_t) layer - 1] = nullptr;
    s.layerMissing[(size_t) layer - 1] = false;
    s.layerLoading[(size_t) layer - 1] = false;
    publish();
}

juce::String KitModel::getLayerPath (int slot, int layer) const
{
    if (! juce::isPositiveAndBelow (slot, numPads) || layer < 1 || layer >= maxLayers)
        return {};
    return slots[(size_t) slot].layerPath[(size_t) layer - 1];
}

const SampleData* KitModel::getLayerSample (int slot, int layer) const
{
    if (! juce::isPositiveAndBelow (slot, numPads) || layer < 1 || layer >= maxLayers)
        return nullptr;
    return slots[(size_t) slot].layerSample[(size_t) layer - 1];
}

void KitModel::setSong (const SongSettings& sg)
{
    song = sg;
    song.tempo = juce::jlimit (40.0, 240.0, song.tempo);
    song.key = juce::jlimit (-1, 11, song.key);
    ttmix::SharedSync::get().publishSong (song.key, song.minor, currentTempo());
    publish();
}

void KitModel::setActivePatternSlot (int slot)
{
    activePatternSlot = juce::jlimit (0, numPatternSlots - 1, slot);
    ++changeCount;
}

void KitModel::setPattern (const PatternData& p)
{
    auto& dst = patternBank.slots[(size_t) activePatternSlot];
    dst = p;
    dst.numSteps = (dst.numSteps == 32) ? 32 : 16;
    dst.numRows = juce::jlimit (1, maxPatternRows, dst.numRows);
    dst.numKeyEvents = juce::jlimit (0, maxPatternKeyEvents, dst.numKeyEvents);
    ++changeCount;
    if (onPatternBankChanged)
        onPatternBankChanged (patternBank);
}

double KitModel::currentTempo() const
{
    const double h = hostTempo ? hostTempo() : 0.0;
    return h > 0.0 ? h : song.tempo;
}

KitModel::Plan KitModel::planFor (int slot) const
{
    Plan plan;
    const auto& s = slots[(size_t) slot];
    const auto& p = s.settings;
    const auto* smp = s.sample;
    plan.sourceBpm = p.sourceBpm > 0.0f ? (double) p.sourceBpm : (smp != nullptr ? smp->info.bpm : 0.0);
    const double tempo = currentTempo();
    if (p.sync && plan.sourceBpm > 0.0 && tempo > 0.0)
        plan.timeRatio = juce::jlimit (0.25, 4.0, plan.sourceBpm / tempo);
    if (p.followKey && song.key >= 0 && smp != nullptr)
    {
        if (smp->info.keyTonic >= 0)
            plan.keyShift = semitonesToKey (smp->info.keyTonic, smp->info.keyMinor, song.key, song.minor);
        else if (smp->info.note >= 0.0f) // a one-shot moves its note onto the tonic
            plan.keyShift = semitonesToKey (((int) std::lround (smp->info.note)) % 12, song.minor, song.key, song.minor);
    }
    return plan;
}

juce::String KitModel::renderKeyFor (int slot, StretchJob& job) const
{
    const auto& s = slots[(size_t) slot];
    if (s.sample == nullptr || s.loading || s.sample->length > wholeLimitFrames)
        return {};
    const auto& p = s.settings;
    const auto mode = (StretchMode) juce::jlimit (0, numStretchModes - 1, p.stretch);
    if (mode == StretchMode::Tape)
        return {};
    const auto plan = planFor (slot);
    job.mode = mode;
    job.timeRatio = plan.timeRatio;
    job.semitones = juce::jlimit (-24.0, 24.0, plan.keyShift + (double) p.tune);
    job.grain = p.grain;
    job.grain.freezeAt = juce::jmin (p.start, p.end);
    if (mode != StretchMode::Grain && std::abs (job.timeRatio - 1.0) < 1.0e-3 && std::abs (job.semitones) < 1.0e-3)
        return {};
    juce::String key = "r|" + juce::String ((int) mode) + "|" + juce::String (job.timeRatio, 4) + "|" + juce::String (job.semitones, 3);
    if (mode == StretchMode::Grain)
        key << "|" << juce::String (job.grain.sizeMs, 1) << "|" << juce::String (job.grain.density, 2) << "|"
            << juce::String (job.grain.spread, 3) << "|" << (int) job.grain.reverse << (int) job.grain.freeze << "|"
            << juce::String (job.grain.freezeAt, 4);
    return key + "|" + s.path;
}

KitModel::StretchState KitModel::getStretchState (int slot) const
{
    StretchState st;
    if (! juce::isPositiveAndBelow (slot, numSlots))
        return st;
    const auto plan = planFor (slot);
    const auto& s = slots[(size_t) slot];
    st.sourceBpm = plan.sourceBpm;
    st.timeRatio = plan.timeRatio;
    st.semitones = plan.keyShift + (s.settings.stretch != (int) StretchMode::Tape ? (double) s.settings.tune : 0.0);
    st.rendering = s.wantKey.isNotEmpty() && s.wantKey != s.renderKey;
    return st;
}

void KitModel::updateRenders()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    bool changed = false;
    std::vector<int> ready; // slots that got a render made earlier
    for (int i = 0; i < numSlots; ++i) // pads and the preview slot (Nem at the song's tempo / key)
    {
        auto& s = slots[(size_t) i];
        StretchJob job;
        const auto want = renderKeyFor (i, job);
        if (want.isEmpty())
        {
            if (s.rendered != nullptr || s.renderKey.isNotEmpty())
            {
                s.rendered = nullptr;
                s.renderKey = {};
                changed = true;
            }
            s.wantKey = {};
            continue;
        }
        if (want == s.renderKey)
        {
            s.wantKey = want;
            continue;
        }
        const auto it = registry.find (want);
        if (it != registry.end())
        {
            s.rendered = it->second.get();
            s.renderKey = s.wantKey = want;
            changed = true;
            ready.push_back (i);
            continue;
        }
        if (want != s.wantKey)
        {
            s.wantKey = want;
            s.wantSince = now;
            continue;
        }
        // Wait until the knob or the tempo has settled, then render in the background.
        if (now - s.wantSince >= 150.0 && std::find (pendingLoads.begin(), pendingLoads.end(), want) == pendingLoads.end())
            startRender (want, s.path, job);
    }
    if (changed)
        publish();
    if (onRendered)
        for (int i : ready)
            onRendered (i);
}

bool KitModel::needsRender (int slot) const
{
    StretchJob job;
    return juce::isPositiveAndBelow (slot, numSlots) && renderKeyFor (slot, job).isNotEmpty();
}

void KitModel::startRender (const juce::String& key, const juce::String& path, const StretchJob& job)
{
    pendingLoads.push_back (key);
    outstanding.store ((int) pendingLoads.size());
    auto flag = alive;
    pool.addJob ([this, flag, key, path, job] {
        juce::String error;
        std::unique_ptr<SampleData> result;
        auto src = loadSample (juce::File (path), error, true, false);
        if (src != nullptr && src->fullyLoaded() && flag->load())
        {
            auto r = std::make_unique<SampleData>();
            if (renderStretch (src->preload, src->numChannels, src->length, src->sampleRate, job, r->preload)
                && r->preload[0].size() >= 2)
            {
                r->numChannels = src->numChannels;
                r->length = r->preloadLength = (int64_t) r->preload[0].size();
                r->sampleRate = src->sampleRate;
                r->path = src->path;
                r->info = src->info;
                result = std::move (r);
            }
        }
        if (! flag->load())
            return;
        const juce::ScopedLock sl (doneLock);
        done.push_back ({ key, std::move (result) });
    });
}

void KitModel::assign (int slot, const juce::File& file, Tag tag, bool applyTagSettings, bool whole)
{
    if (! juce::isPositiveAndBelow (slot, numSlots))
        return;
    auto& s = slots[(size_t) slot];
    s.path = file.getFullPathName();
    s.size = file.existsAsFile() ? file.getSize() : -1;
    s.tag = tag;
    s.whole = whole;
    s.missing = false;
    s.rendered = nullptr; // a render of the previous file must not play
    s.renderKey = s.wantKey = {};
    if (applyTagSettings)
        s.settings = settingsForTag (tag);
    const auto it = registry.find (s.key());
    if (it != registry.end())
    {
        s.sample = it->second.get();
        s.loading = false;
        publish();
        if (onLoaded)
            onLoaded (slot);
        return;
    }
    s.sample = nullptr;
    s.loading = true;
    startLoad (s.key());
    publish();
}

void KitModel::setLocked (int pad, bool on)
{
    if (! juce::isPositiveAndBelow (pad, numPads))
        return;
    slots[(size_t) pad].locked = on;
    ++changeCount;
}

int KitModel::countMissing() const
{
    int n = 0;
    for (int i = 0; i < numSlots; ++i)
    {
        if (i == previewSlot)
            continue;
        const auto& s = slots[(size_t) i];
        n += s.missing ? 1 : 0;
        for (bool m : s.layerMissing)
            n += m ? 1 : 0;
    }
    return n;
}

juce::StringArray KitModel::usedFiles() const
{
    juce::StringArray out;
    for (int i = 0; i < numSlots; ++i)
    {
        if (i == previewSlot)
            continue;
        const auto& s = slots[(size_t) i];
        if (s.path.isNotEmpty())
            out.addIfNotAlreadyThere (s.path);
        for (const auto& lp : s.layerPath)
            if (lp.isNotEmpty())
                out.addIfNotAlreadyThere (lp);
    }
    return out;
}

int KitModel::relinkFrom (const juce::File& folder)
{
    if (! folder.isDirectory() || countMissing() == 0)
        return 0;
    std::multimap<juce::String, juce::File> byName;
    for (const auto& it : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles))
        byName.emplace (it.getFile().getFileName().toLowerCase(), it.getFile());
    auto find = [&] (const juce::String& path, juce::int64 size) {
        juce::File first;
        const auto range = byName.equal_range (juce::File (path).getFileName().toLowerCase());
        for (auto it = range.first; it != range.second; ++it)
        {
            if (size < 0 || it->second.getSize() == size)
                return it->second;
            if (first == juce::File())
                first = it->second;
        }
        return first;
    };

    int found = 0;
    for (int i = 0; i < numSlots; ++i)
    {
        if (i == previewSlot)
            continue;
        auto& s = slots[(size_t) i];
        if (s.missing)
        {
            const auto f = find (s.path, s.size);
            if (f.existsAsFile())
            {
                const auto settings = s.settings;
                assign (i, f, s.tag, false, s.whole);
                s.settings = settings;
                ++found;
            }
        }
        for (int l = 1; l < maxLayers; ++l)
            if (s.layerMissing[(size_t) l - 1])
            {
                const auto f = find (s.layerPath[(size_t) l - 1], s.layerSize[(size_t) l - 1]);
                if (f.existsAsFile())
                {
                    assignLayer (i, l, f);
                    ++found;
                }
            }
    }
    publish();
    return found;
}

void KitModel::clearPad (int slot)
{
    slots[(size_t) slot] = Slot {};
    if (slot < numPads)
        fx[(size_t) slot] = PadFxSettings {};
    publish();
}

void KitModel::assignKeyZones (const std::vector<KeyZone>& zones)
{
    for (int z = 0; z < numKeyZones; ++z)
        slots[(size_t) (keyZoneBase + z)] = Slot {};
    slots[(size_t) keysSlot] = Slot {};
    PadSettings p;
    p.oneShot = false;   // the note sounds while the key is held
    p.releaseMs = 250.0f;
    for (int z = 0; z < numKeyZones && z < (int) zones.size(); ++z)
    {
        const int slot = keyZoneBase + z;
        slots[(size_t) slot].root = zones[(size_t) z].root;
        slots[(size_t) slot].settings = p;
        assign (slot, zones[(size_t) z].file, Tag::Keys, false);
    }
    publish();
}

int KitModel::loadSfz (const juce::File& sfzFile)
{
    if (! sfzFile.existsAsFile())
        return 0;
    const auto text = sfzFile.loadFileAsString().toStdString();
    const auto regions = parseSfzText (text);
    if (regions.empty())
        return 0;

    const auto baseDir = sfzFile.getParentDirectory();
    struct Resolved { juce::File file; SfzRegion reg; };
    std::map<int, std::vector<Resolved>> byRoot;
    for (const auto& r : regions)
    {
        auto f = baseDir.getChildFile (juce::String::fromUTF8 (r.samplePath.c_str()));
        if (! f.existsAsFile())
            continue;
        byRoot[r.rootNote].push_back ({ f, r });
    }
    if (byRoot.empty())
        return 0;

    std::vector<KeyZone> zones;
    std::vector<std::vector<Resolved>> grouped;
    zones.reserve ((size_t) std::min<int> (numKeyZones, (int) byRoot.size()));
    for (auto& [root, list] : byRoot)
    {
        if ((int) zones.size() >= numKeyZones)
            break;
        std::sort (list.begin(), list.end(), [] (const Resolved& a, const Resolved& b) { return a.reg.loVel < b.reg.loVel; });
        zones.push_back ({ list.front().file, root });
        grouped.push_back (list);
    }

    assignKeyZones (zones);
    for (int z = 0; z < (int) grouped.size(); ++z)
    {
        const int slot = keyZoneBase + z;
        const auto& list = grouped[(size_t) z];
        if (list.front().reg.attackSec >= 0.0f)
            slots[(size_t) slot].settings.attackMs = juce::jlimit (0.0f, 2000.0f, list.front().reg.attackSec * 1000.0f);
        if (list.front().reg.releaseSec >= 0.0f)
            slots[(size_t) slot].settings.releaseMs = juce::jlimit (5.0f, 5000.0f, list.front().reg.releaseSec * 1000.0f);
        for (int l = 1; l < maxLayers && l < (int) list.size(); ++l)
            assignLayer (slot, l, list[(size_t) l].file);
    }
    keys.enabled = true;
    keys.multi = true;
    publish();
    return (int) zones.size();
}

void KitModel::clearKeyZones()
{
    for (int z = 0; z < numKeyZones; ++z)
        slots[(size_t) (keyZoneBase + z)] = Slot {};
    publish();
}

int KitModel::keyZoneCount() const
{
    int n = 0;
    for (int z = 0; z < numKeyZones; ++z)
        n += slots[(size_t) (keyZoneBase + z)].path.isNotEmpty() ? 1 : 0;
    return n;
}

void KitModel::setZoneRoot (int slot, int root)
{
    if (slot < keyZoneBase || slot >= numSlots)
        return;
    slots[(size_t) slot].root = juce::jlimit (-1, 127, root);
    publish();
}

void KitModel::shiftZoneRoots (int semitones)
{
    for (int z = 0; z < numKeyZones; ++z)
    {
        auto& s = slots[(size_t) (keyZoneBase + z)];
        if (s.root >= 0)
            s.root = juce::jlimit (0, 127, s.root + semitones);
    }
    publish();
}

bool KitModel::zonesLoading() const
{
    for (int z = 0; z < numKeyZones; ++z)
        if (slots[(size_t) (keyZoneBase + z)].loading)
            return true;
    return false;
}

bool KitModel::isZoneRoot (int note) const
{
    for (int z = 0; z < numKeyZones; ++z)
    {
        const auto& s = slots[(size_t) (keyZoneBase + z)];
        if (s.path.isNotEmpty() && s.root == note)
            return true;
    }
    return false;
}

void KitModel::clearAll()
{
    for (int i = 0; i < numPads; ++i)
        slots[(size_t) i] = Slot {};
    fx.fill (PadFxSettings {});
    publish();
}

void KitModel::startLoad (const juce::String& key)
{
    if (std::find (pendingLoads.begin(), pendingLoads.end(), key) != pendingLoads.end())
        return;
    pendingLoads.push_back (key);
    outstanding.store ((int) pendingLoads.size());

    auto flag = alive;
    pool.addJob ([this, flag, key] {
        juce::String error;
        const bool whole = key.startsWith ("whole|");
        const juce::String path = whole ? key.fromFirstOccurrenceOf ("|", false, false) : key;
        auto sample = loadSample (juce::File (path), error, whole);
        if (! flag->load())
            return;
        const juce::ScopedLock sl (doneLock);
        done.push_back ({ key, std::move (sample) });
    });
}

void KitModel::timerCallback()
{
    std::vector<Done> ready;
    {
        const juce::ScopedLock sl (doneLock);
        ready.swap (done);
    }

    bool changed = false;
    std::vector<int> rendered;
    for (auto& d : ready)
    {
        pendingLoads.erase (std::remove (pendingLoads.begin(), pendingLoads.end(), d.path), pendingLoads.end());
        outstanding.store ((int) pendingLoads.size());
        SampleData* ptr = nullptr;
        if (d.sample != nullptr)
        {
            ptr = d.sample.get();
            if (registry.count (d.path) == 0)
                registry[d.path] = std::move (d.sample);
            else
                ptr = registry[d.path].get(); // already there (loaded twice): keep the one in use
        }

        if (d.path.startsWith ("r|"))
        {
            // A render: every pad still waiting for it plays it from now on (null: it failed,
            // the pad plays its sample as it is and does not try again).
            for (int i = 0; i < numSlots; ++i)
            {
                auto& sl = slots[(size_t) i];
                if (sl.wantKey == d.path)
                {
                    sl.rendered = ptr;
                    sl.renderKey = d.path;
                    changed = true;
                    rendered.push_back (i);
                }
            }
            continue;
        }

        for (auto& sl : slots)
            for (size_t l = 0; l < sl.layerPath.size(); ++l)
                if (sl.layerLoading[l] && sl.layerPath[l] == d.path)
                {
                    sl.layerLoading[l] = false;
                    sl.layerSample[l] = ptr; // null: file gone, the layer stays silent until relinked
                    changed = true;
                    if (ptr != nullptr)
                        continue;
                    const juce::File again = findMissing ? findMissing (juce::File (d.path).getFileName(), sl.layerSize[l]) : juce::File();
                    if (again.existsAsFile() && again.getFullPathName() != d.path)
                    {
                        sl.layerPath[l] = again.getFullPathName();
                        sl.layerLoading[l] = true;
                        startLoad (sl.layerPath[l]);
                    }
                    else
                        sl.layerMissing[l] = true;
                }

        for (int i = 0; i < numSlots; ++i)
        {
            auto& s = slots[(size_t) i];
            if (! s.loading || s.key() != d.path)
                continue;
            s.loading = false;
            s.sample = ptr;
            if (ptr == nullptr)
            {
                // The file is gone or unreadable: look for the same name in the pack folders.
                const juce::File again = findMissing ? findMissing (juce::File (d.path).getFileName(), s.size) : juce::File();
                if (again.existsAsFile() && again.getFullPathName() != d.path)
                {
                    s.path = again.getFullPathName();
                    s.loading = true;
                    startLoad (s.key());
                }
                else
                    s.missing = true;
            }
            changed = true;
            if (onLoaded)
                onLoaded (i);
        }
    }

    if (changed || std::abs (playbackRate.load() - chainRate) > 0.5)
        publish();
    if (onRendered)
        for (int i : rendered)
            onRendered (i);
    updateRenders();
    collectGarbage();
}

void KitModel::publish()
{
    syncChains();
    auto snap = std::make_unique<KitSnapshot>();
    snap->keys = keys;
    snap->songTempo = song.tempo;
    snap->fx = fx;
    snap->sendFx = sendFx;
    for (int p = 0; p < numPads; ++p)
        snap->fxChain[(size_t) p] = chains[(size_t) p].get();
    for (int k = 0; k < numSends; ++k)
        snap->sendChain[(size_t) k] = sendChains[(size_t) k].get();
    buildZones (*snap);
    for (int i = 0; i < numSlots; ++i)
    {
        const auto& s = slots[(size_t) i];
        snap->pads[(size_t) i] = s.settings;
        snap->samples[(size_t) i] = s.loading ? nullptr : s.sample;
        for (size_t l = 0; l < s.layerSample.size(); ++l)
            snap->layers[(size_t) i][l] = s.layerLoading[l] ? nullptr : s.layerSample[l];
        if (s.loading || s.sample == nullptr)
            continue;
        auto& play = snap->play[(size_t) i];
        if (s.rendered != nullptr)
        {
            snap->samples[(size_t) i] = s.rendered;
            play.baked = true;
        }
        else if (s.settings.stretch == (int) StretchMode::Tape)
        {
            const auto plan = planFor (i);
            play.extraSemis = (float) plan.keyShift;
            play.tapeBpm = s.settings.sync ? (float) plan.sourceBpm : 0.0f;
        }
    }
    latest.store (snap.get());
    snapshots.push_back (std::move (snap));
    ++changeCount;
}

void KitModel::collectGarbage()
{
    // Snapshots: everything older than the one the audio thread uses now can go. The newest is
    // always kept (the audio thread may be picking it up right now).
    if (! audioBusy.load() && snapshots.size() > 1)
    {
        auto* current = inUse.load();
        size_t keepFrom = snapshots.size() - 1;
        for (size_t i = 0; i < snapshots.size(); ++i)
            if (snapshots[i].get() == current)
            {
                keepFrom = i;
                break;
            }
        snapshots.erase (snapshots.begin(), snapshots.begin() + (std::ptrdiff_t) keepFrom);
    }

    // FX chains taken out of the kit: free once no snapshot holds them.
    retiredChains.erase (std::remove_if (retiredChains.begin(), retiredChains.end(),
                                         [this] (const std::unique_ptr<FxChain>& c) {
                                             for (auto& snap : snapshots)
                                             {
                                                 for (auto* p : snap->fxChain)
                                                     if (p == c.get())
                                                         return false;
                                                 for (auto* p : snap->sendChain)
                                                     if (p == c.get())
                                                         return false;
                                             }
                                             return true;
                                         }),
                         retiredChains.end());

    // Samples: free those no snapshot, pad, voice or disk read still needs.
    std::set<const SampleData*> used;
    for (auto& s : snapshots)
    {
        for (auto* p : s->samples)
            if (p != nullptr)
                used.insert (p);
        for (auto& ls : s->layers)
            for (auto* p : ls)
                if (p != nullptr)
                    used.insert (p);
    }
    for (auto& s : slots)
    {
        if (s.sample != nullptr)
            used.insert (s.sample);
        if (s.rendered != nullptr)
            used.insert (s.rendered);
        for (auto* l : s.layerSample)
            if (l != nullptr)
                used.insert (l);
    }

    for (auto it = registry.begin(); it != registry.end();)
    {
        auto* p = it->second.get();
        if (used.count (p) == 0 && p->voiceRefs.load() == 0 && engine.sampleInUseByDisk() != p)
            it = registry.erase (it);
        else
            ++it;
    }
}

juce::ValueTree KitModel::toTree() const
{
    juce::ValueTree kit (kitType());
    kit.setProperty ("version", 1, nullptr);
    if (genreSlug.isNotEmpty())
        kit.setProperty ("genre", genreSlug, nullptr);
    kit.setProperty ("splitOut", splitOutputs, nullptr);
    for (int i = 0; i < numPads; ++i)
    {
        const auto& s = slots[(size_t) i];
        if (s.path.isEmpty())
            continue;
        juce::ValueTree pad ("Pad");
        pad.setProperty ("index", i, nullptr);
        pad.setProperty ("path", s.path, nullptr);
        pad.setProperty ("tag", (int) s.tag, nullptr);
        if (s.whole)
            pad.setProperty ("whole", true, nullptr);
        if (s.size >= 0)
            pad.setProperty ("size", juce::String (s.size), nullptr);
        if (s.locked)
            pad.setProperty ("lock", true, nullptr);
        writePad (pad, s.settings);
        writeFxSlots (pad, fx[(size_t) i].slots);
        pad.setProperty ("sendA", fx[(size_t) i].send[0], nullptr);
        pad.setProperty ("sendB", fx[(size_t) i].send[1], nullptr);
        for (int l = 1; l < maxLayers; ++l)
            if (s.layerPath[(size_t) l - 1].isNotEmpty())
            {
                juce::ValueTree layer ("Layer");
                layer.setProperty ("i", l, nullptr);
                layer.setProperty ("path", s.layerPath[(size_t) l - 1], nullptr);
                if (s.layerSize[(size_t) l - 1] >= 0)
                    layer.setProperty ("size", juce::String (s.layerSize[(size_t) l - 1]), nullptr);
                pad.appendChild (layer, nullptr);
            }
        kit.appendChild (pad, nullptr);
    }

    juce::ValueTree k ("Keys");
    k.setProperty ("on", keys.enabled, nullptr);
    k.setProperty ("pad", keys.sourcePad, nullptr);
    k.setProperty ("root", keys.rootNote, nullptr);
    k.setProperty ("mode", keys.mode, nullptr);
    k.setProperty ("glide", keys.glideMs, nullptr);
    k.setProperty ("scale", keys.scale, nullptr);
    k.setProperty ("key", keys.scaleKey, nullptr);
    k.setProperty ("bend", keys.bendRange, nullptr);
    k.setProperty ("multi", keys.multi, nullptr);
    k.setProperty ("split", keys.split, nullptr);
    k.setProperty ("followSong", keys.followSong, nullptr);
    k.setProperty ("out", keys.output, nullptr);
    for (int z = 0; z < numKeyZones; ++z)
    {
        const auto& zs = slots[(size_t) (keyZoneBase + z)];
        if (zs.path.isEmpty())
            continue;
        juce::ValueTree zone ("Zone");
        zone.setProperty ("path", zs.path, nullptr);
        zone.setProperty ("root", zs.root, nullptr);
        if (zs.size >= 0)
            zone.setProperty ("size", juce::String (zs.size), nullptr);
        writePad (zone, zs.settings);
        k.appendChild (zone, nullptr);
    }
    {
        const auto& ks = slots[(size_t) keysSlot];
        if (ks.path.isNotEmpty())
        {
            juce::ValueTree sound ("Sound");
            sound.setProperty ("path", ks.path, nullptr);
            sound.setProperty ("tag", (int) ks.tag, nullptr);
            if (ks.size >= 0)
                sound.setProperty ("size", juce::String (ks.size), nullptr);
            writePad (sound, ks.settings);
            k.appendChild (sound, nullptr);
        }
    }
    kit.appendChild (k, nullptr);

    juce::ValueTree sg ("Song");
    sg.setProperty ("tempo", song.tempo, nullptr);
    sg.setProperty ("key", song.key, nullptr);
    sg.setProperty ("minor", song.minor, nullptr);
    sg.setProperty ("genre", song.genreIndex, nullptr);
    kit.appendChild (sg, nullptr);

    for (int i = 0; i < numSends; ++i)
    {
        juce::ValueTree send ("Send");
        send.setProperty ("i", i, nullptr);
        writeFxSlots (send, sendFx[(size_t) i]);
        kit.appendChild (send, nullptr);
    }

    auto writePatternTree = [] (const PatternData& pat, int slotIndex) {
        juce::ValueTree pt ("Pattern");
        pt.setProperty ("slot", slotIndex, nullptr);
        pt.setProperty ("steps", pat.numSteps, nullptr);
        pt.setProperty ("rows", pat.numRows, nullptr);
        bool hasData = false;
        for (int r = 0; r < pat.numRows && r < maxPatternRows; ++r)
        {
            const auto& row = pat.rows[(size_t) r];
            juce::String stepsHex;
            bool any = false;
            for (int s = 0; s < pat.numSteps; ++s)
            {
                if (row.vel[(size_t) s] > 0)
                    any = true;
                if (s > 0)
                    stepsHex << ",";
                stepsHex << (int) row.vel[(size_t) s];
            }
            if (! any && ! row.locked && ! row.muted && row.pad == r)
                continue;
            hasData = true;
            juce::ValueTree rt ("Row");
            rt.setProperty ("i", r, nullptr);
            rt.setProperty ("pad", row.pad, nullptr);
            rt.setProperty ("lock", row.locked, nullptr);
            rt.setProperty ("mute", row.muted, nullptr);
            rt.setProperty ("vel", stepsHex, nullptr);
            pt.appendChild (rt, nullptr);
        }
        for (int k = 0; k < pat.numKeyEvents && k < maxPatternKeyEvents; ++k)
        {
            const auto& ke = pat.keyEvents[(size_t) k];
            if (ke.velocity == 0)
                continue;
            hasData = true;
            juce::ValueTree kt ("Key");
            kt.setProperty ("s", ke.step, nullptr);
            kt.setProperty ("l", ke.lengthSteps, nullptr);
            kt.setProperty ("n", ke.note, nullptr);
            kt.setProperty ("v", (int) ke.velocity, nullptr);
            pt.appendChild (kt, nullptr);
        }
        return std::pair<juce::ValueTree, bool> { pt, hasData };
    };
    for (int sl = 0; sl < numPatternSlots; ++sl)
    {
        auto [pt, hasData] = writePatternTree (patternBank.slots[(size_t) sl], sl);
        if (hasData || sl == activePatternSlot)
            kit.appendChild (pt, nullptr);
    }
    return kit;
}

void KitModel::fromTree (const juce::ValueTree& kit)
{
    for (int i = 0; i < numPads; ++i)
        slots[(size_t) i] = Slot {};
    slots[(size_t) keysSlot] = Slot {};
    for (int z = 0; z < numKeyZones; ++z)
        slots[(size_t) (keyZoneBase + z)] = Slot {};
    fx.fill (PadFxSettings {});

    for (const auto& pad : kit)
    {
        if (! pad.hasType ("Pad"))
            continue;
        const int i = (int) pad.getProperty ("index", -1);
        const juce::String path = pad.getProperty ("path").toString();
        if (! juce::isPositiveAndBelow (i, numPads) || ! juce::File::isAbsolutePath (path))
            continue;
        const int tag = (int) pad.getProperty ("tag", 0);
        // The size saved with the kit (relinks by name + size) until the file is found again.
        const auto savedSize = pad.getProperty ("size", "-1").toString().getLargeIntValue();
        slots[(size_t) i].size = savedSize;
        assign (i, juce::File (path), (Tag) juce::jlimit (0, numTags - 1, tag), false, (bool) pad.getProperty ("whole", false));
        if (slots[(size_t) i].size < 0)
            slots[(size_t) i].size = savedSize;
        slots[(size_t) i].locked = (bool) pad.getProperty ("lock", false);
        slots[(size_t) i].settings = readPad (pad);
        readFxSlots (pad, fx[(size_t) i].slots);
        fx[(size_t) i].send[0] = juce::jlimit (0.0f, 1.0f, (float) pad.getProperty ("sendA", 0.0f));
        fx[(size_t) i].send[1] = juce::jlimit (0.0f, 1.0f, (float) pad.getProperty ("sendB", 0.0f));
        for (const auto& layer : pad)
            if (layer.hasType ("Layer"))
            {
                const int l = (int) layer.getProperty ("i", 0);
                const auto lp = layer.getProperty ("path").toString();
                if (l >= 1 && l < maxLayers && juce::File::isAbsolutePath (lp))
                {
                    assignLayer (i, l, juce::File (lp));
                    if (slots[(size_t) i].layerSize[(size_t) l - 1] < 0)
                        slots[(size_t) i].layerSize[(size_t) l - 1] = layer.getProperty ("size", "-1").toString().getLargeIntValue();
                }
            }
    }

    const auto k = kit.getChildWithName ("Keys");
    KeysSettings d;
    keys.enabled = (bool) k.getProperty ("on", d.enabled);
    keys.sourcePad = juce::jlimit (0, numPads - 1, (int) k.getProperty ("pad", d.sourcePad));
    keys.rootNote = juce::jlimit (0, 127, (int) k.getProperty ("root", d.rootNote));
    keys.mode = juce::jlimit (0, 2, (int) k.getProperty ("mode", d.mode));
    keys.glideMs = juce::jlimit (0.0f, 2000.0f, (float) k.getProperty ("glide", d.glideMs));
    keys.scale = juce::jlimit (0, numScales - 1, (int) k.getProperty ("scale", d.scale));
    keys.scaleKey = juce::jlimit (0, 11, (int) k.getProperty ("key", d.scaleKey));
    keys.bendRange = juce::jlimit (0, 24, (int) k.getProperty ("bend", d.bendRange));
    keys.multi = (bool) k.getProperty ("multi", d.multi);
    // Kits saved before the split existed: every note played the keys.
    keys.split = (bool) k.getProperty ("split", k.isValid() ? false : d.split);
    const auto sound = k.getChildWithName ("Sound");
    const juce::String soundPath = sound.getProperty ("path").toString();
    if (juce::File::isAbsolutePath (soundPath))
    {
        const auto savedSize = sound.getProperty ("size", "-1").toString().getLargeIntValue();
        slots[(size_t) keysSlot].size = savedSize;
        assign (keysSlot, juce::File (soundPath), (Tag) juce::jlimit (0, numTags - 1, (int) sound.getProperty ("tag", 0)), false);
        if (slots[(size_t) keysSlot].size < 0)
            slots[(size_t) keysSlot].size = savedSize;
        slots[(size_t) keysSlot].settings = readPad (sound);
    }
    keys.followSong = (bool) k.getProperty ("followSong", false);
    keys.output = juce::jlimit (0, numOutputs - 1, (int) k.getProperty ("out", d.output));
    int z = 0;
    for (const auto& zone : k)
    {
        if (! zone.hasType ("Zone") || z >= numKeyZones)
            continue;
        const juce::String zp = zone.getProperty ("path").toString();
        if (! juce::File::isAbsolutePath (zp))
            continue;
        const int slot = keyZoneBase + z++;
        const auto savedSize = zone.getProperty ("size", "-1").toString().getLargeIntValue();
        slots[(size_t) slot].size = savedSize;
        slots[(size_t) slot].root = juce::jlimit (-1, 127, (int) zone.getProperty ("root", -1));
        slots[(size_t) slot].settings = readPad (zone);
        assign (slot, juce::File (zp), Tag::Keys, false);
        if (slots[(size_t) slot].size < 0)
            slots[(size_t) slot].size = savedSize;
    }

    for (const auto& send : kit)
        if (send.hasType ("Send"))
        {
            const int i = (int) send.getProperty ("i", -1);
            if (juce::isPositiveAndBelow (i, numSends) && send.getNumChildren() > 0)
            {
                std::array<FxSlotSettings, fxSlotsPerPad> slotsIn {};
                readFxSlots (send, slotsIn);
                sendFx[(size_t) i] = slotsIn;
            }
        }

    const auto sg = kit.getChildWithName ("Song");
    SongSettings sd;
    song.tempo = juce::jlimit (40.0, 240.0, (double) sg.getProperty ("tempo", sd.tempo));
    song.key = juce::jlimit (-1, 11, (int) sg.getProperty ("key", sd.key));
    song.minor = (bool) sg.getProperty ("minor", sd.minor);
    song.genreIndex = std::max (0, (int) sg.getProperty ("genre", sd.genreIndex));
    genreSlug = kit.getProperty ("genre", "").toString();
    splitOutputs = (bool) kit.getProperty ("splitOut", true);

    patternBank = PatternBank {};
    activePatternSlot = 0;
    for (const auto& pt : kit)
    {
        if (! pt.hasType ("Pattern"))
            continue;
        const int sl = juce::jlimit (0, numPatternSlots - 1, (int) pt.getProperty ("slot", 0));
        auto& pat = patternBank.slots[(size_t) sl];
        pat.numSteps = ((int) pt.getProperty ("steps", 16) == 32) ? 32 : 16;
        pat.numRows = juce::jlimit (1, maxPatternRows, (int) pt.getProperty ("rows", 6));
        pat.numKeyEvents = 0;
        for (const auto& child : pt)
        {
            if (child.hasType ("Row"))
            {
                const int r = (int) child.getProperty ("i", -1);
                if (! juce::isPositiveAndBelow (r, maxPatternRows))
                    continue;
                auto& row = pat.rows[(size_t) r];
                row.pad = juce::jlimit (0, numPads - 1, (int) child.getProperty ("pad", r));
                row.locked = (bool) child.getProperty ("lock", false);
                row.muted = (bool) child.getProperty ("mute", false);
                row.vel.fill (0);
                const auto toks = juce::StringArray::fromTokens (child.getProperty ("vel").toString(), ",", "");
                for (int s = 0; s < toks.size() && s < maxPatternSteps; ++s)
                    row.vel[(size_t) s] = (uint8_t) juce::jlimit (0, 127, toks[s].getIntValue());
            }
            else if (child.hasType ("Key") && pat.numKeyEvents < maxPatternKeyEvents)
            {
                auto& ke = pat.keyEvents[(size_t) pat.numKeyEvents++];
                ke.step = juce::jlimit (0, maxPatternSteps - 1, (int) child.getProperty ("s", 0));
                ke.lengthSteps = juce::jlimit (1, maxPatternSteps, (int) child.getProperty ("l", 2));
                ke.note = juce::jlimit (0, 127, (int) child.getProperty ("n", 60));
                ke.velocity = (uint8_t) juce::jlimit (0, 127, (int) child.getProperty ("v", 96));
            }
        }
    }
    if (onPatternBankChanged)
        onPatternBankChanged (patternBank);
    publish();
}

bool KitModel::isEmpty() const
{
    for (int i = 0; i < numPads; ++i)
        if (slots[(size_t) i].path.isNotEmpty())
            return false;
    if (slots[(size_t) keysSlot].path.isNotEmpty())
        return false;
    return keyZoneCount() == 0;
}
} // namespace ttmix::sampler
