#pragma once

// The kit on the message thread: what each pad plays and how it is set. Every change builds a
// new KitSnapshot for the audio thread; old snapshots and samples nobody plays any more are
// freed later on the message thread (never on the audio thread).

#include "dsp/SamplerEngine.h"
#include "dsp/SampleTags.h"

#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace ttmix::sampler
{
class KitModel : private juce::Timer
{
public:
    explicit KitModel (SamplerEngine& engine);
    ~KitModel() override;

    // ---- message thread ----
    const PadSettings& getPad (int slot) const { return slots[(size_t) slot].settings; }
    void setPad (int slot, const PadSettings&);

    juce::String getPath (int slot) const { return slots[(size_t) slot].path; }
    juce::String getName (int slot) const;
    Tag getTag (int slot) const { return slots[(size_t) slot].tag; }
    const SampleData* getSample (int slot) const { return slots[(size_t) slot].sample; }
    bool isLoading (int slot) const { return slots[(size_t) slot].loading; }
    bool isMissing (int slot) const { return slots[(size_t) slot].missing; }

    // Puts a file on a pad. With applyTagSettings the pad gets the settings for its kind of sound.
    // whole: load the entire file to memory (chop slices).
    void assign (int slot, const juce::File&, Tag tag, bool applyTagSettings, bool whole = false);
    void clearPad (int slot);
    void clearAll();

    const KeysSettings& getKeys() const { return keys; }
    void setKeys (const KeysSettings&);

    juce::ValueTree toTree() const;
    void fromTree (const juce::ValueTree&);

    std::function<juce::File (const juce::String& fileName)> findMissing; // relink by file name
    std::function<void (int slot)> onLoaded;   // a pad's sample is ready (or failed)
    int getChangeCount() const noexcept { return changeCount; } // bumps on every change or load

    // ---- audio thread ----
    const KitSnapshot* acquire() noexcept
    {
        audioBusy.store (true);
        auto* s = latest.load();
        inUse.store (s);
        audioBusy.store (false);
        return s;
    }

    static juce::Identifier kitType() { return "Kit"; }

private:
    struct Slot
    {
        PadSettings settings;
        juce::String path;
        Tag tag = Tag::Other;
        SampleData* sample = nullptr;
        bool loading = false, missing = false, whole = false;
        juce::String key() const { return keyFor (path, whole); }
    };

    static juce::String keyFor (const juce::String& path, bool whole) { return whole ? "whole|" + path : path; }

    struct Done
    {
        juce::String path;
        std::unique_ptr<SampleData> sample;
    };

    void startLoad (const juce::String& key);
    void publish();
    void collectGarbage();
    void timerCallback() override;

    SamplerEngine& engine;
    std::array<Slot, numSlots> slots {};
    KeysSettings keys;
    std::map<juce::String, std::unique_ptr<SampleData>> registry; // loaded files by key (path, or whole|path)
    std::vector<juce::String> pendingLoads;
    std::vector<std::unique_ptr<KitSnapshot>> snapshots;           // oldest first
    std::atomic<KitSnapshot*> latest { nullptr };
    std::atomic<KitSnapshot*> inUse { nullptr };
    std::atomic<bool> audioBusy { false };
    int changeCount = 0;

    juce::ThreadPool pool { 2 };
    juce::CriticalSection doneLock;
    std::vector<Done> done;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    JUCE_DECLARE_NON_COPYABLE (KitModel)
};
} // namespace ttmix::sampler
