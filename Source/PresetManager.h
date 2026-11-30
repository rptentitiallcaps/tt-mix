#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <map>

namespace ttmix
{
class TTMixProcessor;

// Chain presets (the whole channel: chain order and every parameter) and module presets
// (one module's parameters). Both come built in (factory) or as the user's XML files in
// Documents/Bep Anh Trung/Presets (module presets in Presets/Modules/<key>). Message thread only.
class PresetManager
{
public:
    struct Entry
    {
        juce::String name;
        bool factory = false;
        int factoryIndex = -1;
        juce::File file;
    };

    explicit PresetManager (TTMixProcessor& processor);

    static juce::File userPresetFolder();

    juce::Array<Entry> getPresets (int role) const;
    bool load (const Entry& entry);
    bool saveUserPreset (const juce::String& name);

    juce::String getCurrentName() const { return currentName; }
    void setCurrentName (const juce::String& n) { currentName = n; }

    // Module pack: "default" first, then the factory pack, then the user's own presets.
    juce::Array<Entry> getModulePresets (int moduleIndex) const;
    bool loadModulePreset (int moduleIndex, const Entry& entry);
    bool saveModulePreset (int moduleIndex, const juce::String& name);
    juce::String getModuleCurrentName (int moduleIndex) const;
    static juce::File modulePresetFolder (int moduleIndex);

private:
    struct FactoryPreset
    {
        juce::String name;
        int role; // -1 = every role
        std::vector<std::pair<juce::String, float>> values;
        juce::String order;
    };

    static std::vector<FactoryPreset> makeFactoryPresets();
    void applyFactory (const FactoryPreset& preset);
    void resetModule (int moduleIndex);

    TTMixProcessor& processor;
    std::vector<FactoryPreset> factory;
    juce::String currentName;
    std::map<int, juce::String> moduleNames;
};
} // namespace ttmix
