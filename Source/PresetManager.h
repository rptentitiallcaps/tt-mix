#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace ttmix
{
class TTMixProcessor;

// Factory presets (built in) and user presets (XML files in Documents/TT Mix/Presets).
// Message thread only.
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

    TTMixProcessor& processor;
    std::vector<FactoryPreset> factory;
    juce::String currentName;
};
} // namespace ttmix
