#include "KitModel.h"
#include "SampleLoader.h"
#include "Recipes.h"
#include "dsp/Scales.h"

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
        t.setProperty ("velvol", p.velToVol, nullptr);
        t.setProperty ("choke", p.choke, nullptr);
        t.setProperty ("mono", p.mono, nullptr);
        t.setProperty ("oneshot", p.oneShot, nullptr);
        t.setProperty ("out", p.output, nullptr);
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
        p.velToVol = f ("velvol", d.velToVol, 0.0f, 1.0f);
        p.choke = juce::jlimit (0, numChokeGroups, (int) t.getProperty ("choke", d.choke));
        p.mono = (bool) t.getProperty ("mono", d.mono);
        p.oneShot = (bool) t.getProperty ("oneshot", d.oneShot);
        p.output = juce::jlimit (0, numOutputs - 1, (int) t.getProperty ("out", d.output));
        return p;
    }
}

KitModel::KitModel (SamplerEngine& e) : engine (e)
{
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

void KitModel::assign (int slot, const juce::File& file, Tag tag, bool applyTagSettings, bool whole)
{
    if (! juce::isPositiveAndBelow (slot, numSlots))
        return;
    auto& s = slots[(size_t) slot];
    s.path = file.getFullPathName();
    s.tag = tag;
    s.whole = whole;
    s.missing = false;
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

void KitModel::clearPad (int slot)
{
    slots[(size_t) slot] = Slot {};
    publish();
}

void KitModel::clearAll()
{
    for (int i = 0; i < numPads; ++i)
        slots[(size_t) i] = Slot {};
    publish();
}

void KitModel::startLoad (const juce::String& key)
{
    if (std::find (pendingLoads.begin(), pendingLoads.end(), key) != pendingLoads.end())
        return;
    pendingLoads.push_back (key);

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
    for (auto& d : ready)
    {
        pendingLoads.erase (std::remove (pendingLoads.begin(), pendingLoads.end(), d.path), pendingLoads.end());
        SampleData* ptr = nullptr;
        if (d.sample != nullptr)
        {
            ptr = d.sample.get();
            if (registry.count (d.path) == 0)
                registry[d.path] = std::move (d.sample);
            else
                ptr = registry[d.path].get(); // already there (loaded twice): keep the one in use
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
                const juce::File again = findMissing ? findMissing (juce::File (d.path).getFileName()) : juce::File();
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

    if (changed)
        publish();
    collectGarbage();
}

void KitModel::publish()
{
    auto snap = std::make_unique<KitSnapshot>();
    snap->keys = keys;
    for (int i = 0; i < numSlots; ++i)
    {
        snap->pads[(size_t) i] = slots[(size_t) i].settings;
        snap->samples[(size_t) i] = slots[(size_t) i].loading ? nullptr : slots[(size_t) i].sample;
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

    // Samples: free those no snapshot, pad, voice or disk read still needs.
    std::set<const SampleData*> used;
    for (auto& s : snapshots)
        for (auto* p : s->samples)
            if (p != nullptr)
                used.insert (p);
    for (auto& s : slots)
        if (s.sample != nullptr)
            used.insert (s.sample);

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
        writePad (pad, s.settings);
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
    kit.appendChild (k, nullptr);
    return kit;
}

void KitModel::fromTree (const juce::ValueTree& kit)
{
    for (int i = 0; i < numPads; ++i)
        slots[(size_t) i] = Slot {};

    for (const auto& pad : kit)
    {
        if (! pad.hasType ("Pad"))
            continue;
        const int i = (int) pad.getProperty ("index", -1);
        const juce::String path = pad.getProperty ("path").toString();
        if (! juce::isPositiveAndBelow (i, numPads) || ! juce::File::isAbsolutePath (path))
            continue;
        const int tag = (int) pad.getProperty ("tag", 0);
        assign (i, juce::File (path), (Tag) juce::jlimit (0, numTags - 1, tag), false, (bool) pad.getProperty ("whole", false));
        slots[(size_t) i].settings = readPad (pad);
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
    publish();
}
} // namespace ttmix::sampler
