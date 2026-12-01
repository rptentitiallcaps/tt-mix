#pragma once

// Shared by both plug-ins: device faceplates in family colours, glass screens and the
// analogue knob of interface v2.

#include "LookAndFeel.h"

namespace ttmix::ui
{
enum class Family { Dynamics, Tone, Space, Pitch, Rhythm, Master };

struct FamilyStyle
{
    juce::Colour face, ink;
};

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
} // namespace ttmix::ui
