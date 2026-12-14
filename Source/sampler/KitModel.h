#pragma once

// The kit on the message thread: what each pad plays and how it is set. Every change builds a
// new KitSnapshot for the audio thread; old snapshots and samples nobody plays any more are
// freed later on the message thread (never on the audio thread).

#include "dsp/SamplerEngine.h"
#include "dsp/SampleTags.h"
#include "dsp/PatternPlayer.h"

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

    // A locked pad keeps its sample when the kit is shuffled.
    bool isLocked (int pad) const { return slots[(size_t) pad].locked; }
    void setLocked (int pad, bool);

    // Files of the kit that could not be found (pads and layers).
    int countMissing() const;
    // Looks for the missing files (same name, same size first) in a folder and its subfolders.
    // Returns how many were found.
    int relinkFrom (const juce::File& folder);
    // Every file the kit plays (pads and layers), without repeats.
    juce::StringArray usedFiles() const;

    // Puts a file on a pad. With applyTagSettings the pad gets the settings for its kind of sound.
    // whole: load the entire file to memory (chop slices).
    void assign (int slot, const juce::File&, Tag tag, bool applyTagSettings, bool whole = false);
    void clearPad (int slot);
    void clearAll();

    // Extra layers (1..maxLayers-1) of a pad: more samples picked by velocity / round robin.
    void assignLayer (int slot, int layer, const juce::File&);
    void clearLayer (int slot, int layer);
    juce::String getLayerPath (int slot, int layer) const;
    const SampleData* getLayerSample (int slot, int layer) const;

    // FX of a pad, and the 2 send buses (A reverb, B delay).
    const PadFxSettings& getFx (int pad) const { return fx[(size_t) pad]; }
    void setFx (int pad, const PadFxSettings&);
    const std::array<FxSlotSettings, fxSlotsPerPad>& getSendFx (int k) const { return sendFx[(size_t) k]; }
    void setSendFx (int k, const std::array<FxSlotSettings, fxSlotsPerPad>&);
    // Sample rate of the engine (any thread; the chains are rebuilt on the message thread).
    void setPlayback (double sampleRate) { playbackRate.store (sampleRate); }

    // A folder (or several sounds) on the keys: each sound on its note. root -1: the note the
    // sound plays (found when it loads, see setZoneRoot). Clears the keys' single sound.
    struct KeyZone
    {
        juce::File file;
        int root = -1;
    };
    void assignKeyZones (const std::vector<KeyZone>&);
    int loadSfz (const juce::File& sfzFile);
    void clearKeyZones();
    int keyZoneCount() const;                       // zones with a file
    int getZoneRoot (int slot) const { return slots[(size_t) slot].root; }
    void setZoneRoot (int slot, int root);
    bool isZoneRoot (int note) const;               // a zone plays this note at its own pitch
    void shiftZoneRoots (int semitones);
    bool zonesLoading() const;                      // a zone's sound is still being read

    const KeysSettings& getKeys() const { return keys; }
    void setKeys (const KeysSettings&);

    // Selected genre slug (empty = none / legacy kit) and multi-out split preference.
    const juce::String& getGenreSlug() const noexcept { return genreSlug; }
    void setGenreSlug (const juce::String& slug) { genreSlug = slug; }
    bool getSplitOutputs() const noexcept { return splitOutputs; }
    void setSplitOutputs (bool on) noexcept { splitOutputs = on; }
    bool isEmpty() const;

    // Song tempo and key. The DAW's tempo wins when there is one.
    const SongSettings& getSong() const { return song; }
    void setSong (const SongSettings&);
    double currentTempo() const;
    std::function<double()> hostTempo; // 0 = the host gives none

    // Tab VE step patterns (MAU A..H, message thread; synced to audio thread via onPatternBankChanged).
    const PatternData& getPattern() const noexcept { return patternBank.slots[(size_t) activePatternSlot]; }
    const PatternData& getPattern (int slot) const noexcept
    {
        return patternBank.slots[(size_t) juce::jlimit (0, numPatternSlots - 1, slot)];
    }
    const PatternBank& getPatternBank() const noexcept { return patternBank; }
    int getActivePatternSlot() const noexcept { return activePatternSlot; }
    void setActivePatternSlot (int slot);
    void setPattern (const PatternData& p);
    std::function<void (const PatternBank&)> onPatternBankChanged;

    // Co gian of a pad as it plays now.
    struct StretchState
    {
        double sourceBpm = 0.0;  // the pad's own value, else detected (0 = unknown)
        double timeRatio = 1.0;  // new length / original
        double semitones = 0.0;  // key shift + tune (rendered modes), key shift (tape)
        bool rendering = false;  // a new version is being made (the old one plays meanwhile)
    };
    StretchState getStretchState (int slot) const;

    juce::ValueTree toTree() const;
    void fromTree (const juce::ValueTree&);

    std::function<juce::File (const juce::String& fileName, juce::int64 size)> findMissing; // relink by name (+ size)
    std::function<void (int slot)> onLoaded;   // a pad's sample is ready (or failed)
    std::function<void (int slot)> onRendered; // a pad's co gian render is ready (or failed)
    bool needsRender (int slot) const;         // the slot plays a render (tempo / key / mode)
    int getChangeCount() const noexcept { return changeCount; } // bumps on every change or load
    // Files (samples and renders) still being read or made; any thread. 0 = every pad is ready to play.
    int outstandingLoads() const noexcept { return outstanding.load(); }
    // Message-thread snapshot pointer for offline WAV bounce (owned on message thread).
    const KitSnapshot* getLatestSnapshot() const noexcept { return latest.load(); }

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
        bool loading = false, missing = false, whole = false, locked = false;
        juce::int64 size = -1;            // of the file when it was put on the pad (-1 unknown)
        int root = -1;                    // key zones: the note the sound plays at its own pitch
        std::array<juce::String, maxLayers - 1> layerPath;
        std::array<juce::int64, maxLayers - 1> layerSize { -1, -1, -1 };
        std::array<bool, maxLayers - 1> layerMissing {};
        std::array<SampleData*, maxLayers - 1> layerSample {};
        std::array<bool, maxLayers - 1> layerLoading {};
        SampleData* rendered = nullptr;   // co gian render playing now (null: the sample itself)
        juce::String renderKey, wantKey;  // render playing / render wanted (waits ~150 ms of no change)
        double wantSince = 0.0;
        juce::String key() const { return keyFor (path, whole); }
    };

    struct Plan
    {
        double sourceBpm = 0.0, timeRatio = 1.0, keyShift = 0.0;
    };
    Plan planFor (int slot) const;
    juce::String renderKeyFor (int slot, StretchJob&) const; // empty: no render needed
    void updateRenders();
    void startRender (const juce::String& key, const juce::String& path, const StretchJob&);
    void syncChains();          // chains match the FX settings and the sample rate (message thread)
    void buildZones (KitSnapshot&) const;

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
    SongSettings song;
    juce::String genreSlug;
    bool splitOutputs = true;
    PatternBank patternBank;
    int activePatternSlot = 0;
    std::array<PadFxSettings, numPads> fx {};
    std::array<std::array<FxSlotSettings, fxSlotsPerPad>, numSends> sendFx {};
    std::array<std::unique_ptr<FxChain>, numPads> chains;
    std::array<std::unique_ptr<FxChain>, numSends> sendChains;
    std::vector<std::unique_ptr<FxChain>> retiredChains;   // freed once no snapshot uses them
    std::atomic<double> playbackRate { 44100.0 };
    double chainRate = 0.0;
    std::map<juce::String, std::unique_ptr<SampleData>> registry; // loaded files by key (path, or whole|path)
    std::vector<juce::String> pendingLoads;
    std::atomic<int> outstanding { 0 };       // pendingLoads.size(), readable from the audio thread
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
