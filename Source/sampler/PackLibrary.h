#pragma once

// The user's pack folders on this computer (added once, remembered for every session) and the
// samples found in them. Files are read where they are: nothing is copied.

#include <array>
#include "dsp/SampleTags.h"

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include <atomic>
#include <map>
#include <vector>

namespace ttmix::sampler
{
class PackLibrary : private juce::Thread
{
public:
    struct Entry
    {
        juce::File file;
        juce::String name;       // file name without extension
        juce::String search;     // lower-case name + folders, for the search box
        Tag tag = Tag::Other;
        bool loop = false;
        int folder = 0;          // index in getFolders()
        bool analysed = false;   // tempo / key / note below are known
        double bpm = 0.0;        // loops
        int keyTonic = -1;
        bool keyMinor = false;
        float note = -1.0f;      // pitched one-shots
        float levelDb = -120.0f; // level of a one-shot's first 300 ms, -120 = not measured
        std::array<float, 6> bands {}; // spectrum shares of a one-shot, all 0 = not measured
        float seconds = 0.0f;
        juce::int64 size = 0;
        bool favourite = false;
    };

    PackLibrary();
    ~PackLibrary() override;

    juce::Array<juce::File> getFolders() const;
    void addFolder (const juce::File&);
    void removeFolder (int index);
    void rescan();

    std::vector<Entry> getEntries() const;
    int getVersion() const noexcept { return version.load(); }
    bool isScanning() const noexcept { return scanning.load(); }

    // Same file name somewhere in the packs (for kits whose files moved); the same size wins
    // when there are several (size < 0: unknown).
    juce::File findByName (const juce::String& fileName, juce::int64 size = -1) const;

    bool isFavourite (const juce::File&) const;
    void setFavourite (const juce::File&, bool);
    int numAnalysed() const noexcept { return analysedCount.load(); }

    // What the user keeps out of the list: packs switched off, and folders hidden inside packs.
    // Saved on this computer, shared by every project. Each change bumps getVersion().
    bool isFolderEnabled (const juce::File& packFolder) const;
    void setFolderEnabled (const juce::File& packFolder, bool);
    juce::StringArray getHiddenFolders() const;    // full paths
    void setFolderHidden (const juce::File& folder, bool);
    void showHiddenIn (const juce::File& packFolder);
    // The pack switched on and the file outside every hidden folder.
    static bool isVisible (const Entry&, const juce::Array<juce::File>& packs, const juce::StringArray& disabledPacks,
                           const juce::StringArray& hidden);
    juce::StringArray getDisabledFolders() const;

    // Collections: the user's own lists of sounds from any pack.
    struct Collection
    {
        juce::String name;
        juce::StringArray files; // full paths
    };
    std::vector<Collection> getCollections() const;
    int addCollection (const juce::String& name, const juce::StringArray& files = {});
    void renameCollection (int index, const juce::String& name);
    void removeCollection (int index);
    void addToCollection (int index, const juce::StringArray& files);
    void removeFromCollection (int index, const juce::StringArray& files);

    static constexpr int maxEntries = 100000;

private:
    struct CacheItem
    {
        juce::int64 size = 0, modified = 0;
        double bpm = 0.0;
        int keyTonic = -1;
        bool keyMinor = false;
        float note = -1.0f, seconds = 0.0f;
        int soundClass = -1;     // Tag by the sound (one-shots), -1 = none
        float levelDb = -120.0f;
        std::array<float, 6> bands {};
    };

    void run() override;
    bool scan();             // true when the list changed
    void analyseNew();
    void saveFolders();
    void savePrefs();
    void loadCache();
    void saveCache();
    static void applyInfo (Entry&, const CacheItem&);

    std::unique_ptr<juce::PropertiesFile> settings;
    mutable juce::CriticalSection lock;
    juce::Array<juce::File> folders;
    std::vector<Entry> entries;
    std::map<juce::String, CacheItem> cache;   // by full path (scan thread only)
    juce::StringArray favourites;               // full paths, sorted
    juce::StringArray disabledFolders, hiddenFolders;
    std::vector<Collection> collections;
    bool cacheDirty = false;
    std::atomic<int> analysedCount { 0 };
    std::atomic<int> version { 0 };
    std::atomic<bool> scanning { false };
};
} // namespace ttmix::sampler
