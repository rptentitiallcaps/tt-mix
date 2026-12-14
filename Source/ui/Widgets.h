#pragma once

#include "LookAndFeel.h"
#include "../dsp/ModuleApi.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace ttmix::ui
{
using APVTS = juce::AudioProcessorValueTreeState;

// Rotary knob with a caption above and the value below, attached to a parameter.
class Knob : public juce::Component
{
public:
    Knob (APVTS& state, const juce::String& paramId, const juce::String& caption);

    void resized() override;
    juce::Slider& getSlider() noexcept { return slider; }

private:
    juce::Slider slider;
    juce::Label label;
    APVTS::SliderAttachment attachment;
};

// On/off switch attached to a bool parameter.
class Switch : public juce::Component
{
public:
    Switch (APVTS& state, const juce::String& paramId, const juce::String& caption);
    void resized() override { button.setBounds (getLocalBounds()); }
    juce::ToggleButton& getButton() noexcept { return button; }

private:
    juce::ToggleButton button;
    APVTS::ButtonAttachment attachment;
};

// Drop-down attached to a choice parameter, caption above.
class ChoiceBox : public juce::Component
{
public:
    ChoiceBox (APVTS& state, const juce::String& paramId, const juce::String& caption);
    void resized() override;

private:
    juce::ComboBox box;
    juce::Label label;
    std::unique_ptr<APVTS::ComboBoxAttachment> attachment;
};

// On/off switch with a caption above, sized like a knob cell.
class LabelledSwitch : public juce::Component
{
public:
    LabelledSwitch (APVTS& state, const juce::String& paramId, const juce::String& caption);
    void resized() override;

private:
    juce::Label label;
    Switch toggle;
};

// Vertical peak meter in dBFS with peak hold. Feed it with setLevel() from a timer.
class LevelMeter : public juce::Component
{
public:
    explicit LevelMeter (juce::String caption);
    void setLevel (float linearPeak);
    void paint (juce::Graphics&) override;

private:
    static constexpr float minDb = -60.0f, maxDb = 6.0f;
    float yForDb (float db, juce::Rectangle<float> area) const;

    juce::String caption;
    float displayDb = minDb, holdDb = minDb;
    int holdTicks = 0;
};

// Gain reduction bar, grows downward from the top, 0..24 dB.
class GainReductionMeter : public juce::Component
{
public:
    void setReduction (float db);
    void paint (juce::Graphics&) override;

private:
    float displayDb = 0.0f;
};

// Module meter: gain reduction (dB, grows down), correlation (-1..+1) or pitch correction (cents).
class ModuleMeter : public juce::Component
{
public:
    explicit ModuleMeter (dsp::MeterKind k) : kind (k) {}
    void setValue (float v);
    void paint (juce::Graphics&) override;

private:
    dsp::MeterKind kind;
    float display = 0.0f;
};

// Momentary / short-term / integrated loudness and true peak readout.
class LoudnessDisplay : public juce::Component
{
public:
    LoudnessDisplay();
    void setValues (float momentary, float shortTerm, float integrated, float truePeak, float lra = 0.0f);
    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void()> onReset;

private:
    float values[5] { -100.0f, -100.0f, -100.0f, -100.0f, 0.0f };
    juce::TextButton resetButton { "Reset" };
};
} // namespace ttmix::ui
