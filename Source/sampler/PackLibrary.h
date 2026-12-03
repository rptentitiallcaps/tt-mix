#pragma once

// The user's pack folders on this computer (added once, remembered for every session) and the
// samples found in them. Files are read where they are: nothing is copied.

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
    };

    void run() override;
    bool scan();             // true when the list changed
    void analyseNew();
    void saveFolders();
    void loadCache();
    void saveCache();
    static void applyInfo (Entry&, const CacheItem&);

    std::unique_ptr<juce::PropertiesFile> settings;
    mutable juce::CriticalSection lock;
    juce::Array<juce::File> folders;
    std::vector<Entry> entries;
    std::map<juce::String, CacheItem> cache;   // by full path (scan thread only)
    juce::StringArray favourites;               // full paths, sorted
    bool cacheDirty = false;
    std::atomic<int> analysedCount { 0 };
    std::atomic<int> version { 0 };
    std::atomic<bool> scanning { false };
};
} // namespace ttmix::sampler
