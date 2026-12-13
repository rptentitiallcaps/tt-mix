#pragma once

// Interface v2: every module is drawn as its own piece of hardware. A painted faceplate per
// family, a glass HUD screen that shows what the module is doing, and analogue knobs.

#include "DeviceStyle.h"
#include "PluginProcessor.h"

#include <map>

namespace ttmix::ui
{
Family familyOf (const juce::String& moduleKey);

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
    std::array<float, 64> grHistory {};
    int grHistPos = 0;
    std::vector<float> extra;
    juce::String lastSignature;
};
} // namespace ttmix::ui
