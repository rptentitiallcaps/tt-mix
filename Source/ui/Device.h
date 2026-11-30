#pragma once

// Interface v2: every module is drawn as its own piece of hardware. A painted faceplate per
// family, a glass HUD screen that shows what the module is doing, and analogue knobs.

#include "LookAndFeel.h"
#include "PluginProcessor.h"

#include <map>

namespace ttmix::ui
{
enum class Family { Dynamics, Tone, Space, Pitch, Rhythm, Master };

struct FamilyStyle
{
    juce::Colour face, ink;
};

Family familyOf (const juce::String& moduleKey);
FamilyStyle styleOf (Family);

void drawFaceplate (juce::Graphics&, juce::Rectangle<float> area, const FamilyStyle&);
void drawGlass (juce::Graphics&, juce::Rectangle<float> area);

// Analogue knob: dark cap, white pointer, cyan value arc.
class DeviceLookAndFeel : public TTLookAndFeel
{
public:
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
};

DeviceLookAndFeel& deviceLookAndFeel();

// Colours every label (captions, values) under the component with the faceplate's ink.
void applyInk (juce::Component& root, juce::Colour ink);

// The glass screen of a module: draws from the module's parameters and live readings.
class DeviceScreen : public juce::Component
{
public:
    DeviceScreen (TTMixProcessor& p, int moduleIndex);

    static bool hasScreen (const juce::String& moduleKey);

    void update (float meterValue); // UI timer
    void paint (juce::Graphics&) override;

private:
    float val (const char* id);
    int choice (const char* id) { return (int) std::lround (val (id)); }

    void drawMeter (juce::Graphics&, juce::Rectangle<float>);
    void drawModule (juce::Graphics&, juce::Rectangle<float>);

    TTMixProcessor& processor;
    int moduleIndex;
    juce::String key;
    dsp::MeterKind meterKind;
    std::map<std::string, std::atomic<float>*> params;
    float meter = 0.0f;
    std::vector<float> extra;
    juce::String lastSignature;
};
} // namespace ttmix::ui
