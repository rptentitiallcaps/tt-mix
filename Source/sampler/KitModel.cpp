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
        t.setProperty ("stretch", p.stretch, nullptr);
        t.setProperty ("sync", p.sync, nullptr);
        t.setProperty ("srcbpm", p.sourceBpm, nullptr);
        t.setProperty ("fkey", p.followKey, nullptr);
        t.setProperty ("gsize", p.grain.sizeMs, nullptr);
        t.setProperty ("gdens", p.grain.density, nullptr);
        t.setProperty ("gspread", p.grain.spread, nullptr);
        t.setProperty ("grev", p.grain.reverse, nullptr);
        t.setProperty ("gfreeze", p.grain.freeze, nullptr);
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
        p.stretch = juce::jlimit (0, numStretchModes - 1, (int) t.getProperty ("stretch", d.stretch));
        p.sync = (bool) t.getProperty ("sync", d.sync);
        p.sourceBpm = f ("srcbpm", d.sourceBpm, 0.0f, 300.0f);
        p.followKey = (bool) t.getProperty ("fkey", d.followKey);
        p.grain.sizeMs = f ("gsize", d.grain.sizeMs, 10.0f, 500.0f);
        p.grain.density = f ("gdens", d.grain.density, 1.0f, 8.0f);
        p.grain.spread = f ("gspread", d.grain.spread, 0.0f, 1.0f);
        p.grain.reverse = (bool) t.getProperty ("grev", d.grain.reverse);
        p.grain.freeze = (bool) t.getProperty ("gfreeze", d.grain.freeze);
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

void KitModel::setSong (const SongSettings& sg)
{
    song = sg;
    song.tempo = juce::jlimit (40.0, 240.0, song.tempo);
    song.key = juce::jlimit (-1, 11, song.key);
    publish();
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
    for (int i = 0; i < numPads; ++i)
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
}

void KitModel::startRender (const juce::String& key, const juce::String& path, const StretchJob& job)
{
    pendingLoads.push_back (key);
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

        if (d.path.startsWith ("r|"))
        {
            // A render: every pad still waiting for it plays it from now on (null: it failed,
            // the pad plays its sample as it is and does not try again).
            for (auto& sl : slots)
                if (sl.wantKey == d.path)
                {
                    sl.rendered = ptr;
                    sl.renderKey = d.path;
                    changed = true;
                }
            continue;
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
    updateRenders();
    collectGarbage();
}

void KitModel::publish()
{
    auto snap = std::make_unique<KitSnapshot>();
    snap->keys = keys;
    snap->songTempo = song.tempo;
    for (int i = 0; i < numSlots; ++i)
    {
        const auto& s = slots[(size_t) i];
        snap->pads[(size_t) i] = s.settings;
        snap->samples[(size_t) i] = s.loading ? nullptr : s.sample;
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

    // Samples: free those no snapshot, pad, voice or disk read still needs.
    std::set<const SampleData*> used;
    for (auto& s : snapshots)
        for (auto* p : s->samples)
            if (p != nullptr)
                used.insert (p);
    for (auto& s : slots)
    {
        if (s.sample != nullptr)
            used.insert (s.sample);
        if (s.rendered != nullptr)
            used.insert (s.rendered);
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

    juce::ValueTree sg ("Song");
    sg.setProperty ("tempo", song.tempo, nullptr);
    sg.setProperty ("key", song.key, nullptr);
    sg.setProperty ("minor", song.minor, nullptr);
    kit.appendChild (sg, nullptr);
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

    const auto sg = kit.getChildWithName ("Song");
    SongSettings sd;
    song.tempo = juce::jlimit (40.0, 240.0, (double) sg.getProperty ("tempo", sd.tempo));
    song.key = juce::jlimit (-1, 11, (int) sg.getProperty ("key", sd.key));
    song.minor = (bool) sg.getProperty ("minor", sd.minor);
    publish();
}
} // namespace ttmix::sampler
