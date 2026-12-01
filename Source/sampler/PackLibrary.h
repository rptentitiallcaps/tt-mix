#pragma once

// The user's pack folders on this computer (added once, remembered for every session) and the
// samples found in them. Files are read where they are: nothing is copied.

#include "dsp/SampleTags.h"

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include <atomic>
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

    // Same file name somewhere in the packs (for kits whose files moved).
    juce::File findByName (const juce::String& fileName) const;

    static constexpr int maxEntries = 100000;

private:
    void run() override;
    void saveFolders();

    std::unique_ptr<juce::PropertiesFile> settings;
    mutable juce::CriticalSection lock;
    juce::Array<juce::File> folders;
    std::vector<Entry> entries;
    std::atomic<int> version { 0 };
    std::atomic<bool> scanning { false };
};
} // namespace ttmix::sampler
