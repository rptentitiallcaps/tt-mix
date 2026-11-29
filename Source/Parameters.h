#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace ttmix
{
enum class Role { Vocal = 0, Instrument, Bus, Master };

// Modules in the processing chain. The order is user-defined (drag and drop).
enum ModuleId { moduleEq = 0, moduleComp = 1, moduleLimiter = 2, numModules = 3 };

namespace ids
{
    inline const juce::String role { "role" };
    inline const juce::String bypass { "bypass" };
    inline const juce::String inGain { "in_gain" };
    inline const juce::String outGain { "out_gain" };
    inline const juce::String phaseInvert { "phase_invert" };
    inline const juce::String mono { "mono" };

    inline const juce::String eqOn { "eq_on" };
    inline juce::String eqBand (int band, const char* field) { return "eq" + juce::String (band + 1) + "_" + field; }

    inline const juce::String compOn { "comp_on" };
    inline const juce::String compThreshold { "comp_threshold" };
    inline const juce::String compRatio { "comp_ratio" };
    inline const juce::String compAttack { "comp_attack" };
    inline const juce::String compRelease { "comp_release" };
    inline const juce::String compKnee { "comp_knee" };
    inline const juce::String compMakeup { "comp_makeup" };
    inline const juce::String compMix { "comp_mix" };

    inline const juce::String limOn { "lim_on" };
    inline const juce::String limInput { "lim_input" };
    inline const juce::String limCeiling { "lim_ceiling" };
    inline const juce::String limRelease { "lim_release" };
}

struct EqBandDefault
{
    const char* shortName;
    bool on;
    float freq;
    float q;
};

inline constexpr EqBandDefault eqBandDefaults[8] = {
    { "HP", false, 30.0f, 0.707f },
    { "LS", true, 100.0f, 0.707f },
    { "1", true, 250.0f, 1.0f },
    { "2", true, 1000.0f, 1.0f },
    { "3", true, 3000.0f, 1.0f },
    { "4", true, 6000.0f, 1.0f },
    { "HS", true, 10000.0f, 0.707f },
    { "LP", false, 20000.0f, 0.707f },
};

juce::String moduleName (int moduleId);
juce::StringArray roleNames();

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
} // namespace ttmix
