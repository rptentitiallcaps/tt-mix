#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace ttmix::ui
{
namespace colours
{
    inline const juce::Colour background { 0xff14161b };
    inline const juce::Colour panel { 0xff1d2027 };
    inline const juce::Colour panelLight { 0xff272b34 };
    inline const juce::Colour outline { 0xff343945 };
    inline const juce::Colour accent { 0xffff8a3d };
    inline const juce::Colour accentDim { 0xff8a4a22 };
    inline const juce::Colour text { 0xffe8e8ea };
    inline const juce::Colour textDim { 0xff8c919b };
    inline const juce::Colour good { 0xff4cc38a };
    inline const juce::Colour warn { 0xffe8c547 };
    inline const juce::Colour hot { 0xffe5534b };
}

class TTLookAndFeel : public juce::LookAndFeel_V4
{
public:
    TTLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;

    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool highlighted, bool down) override;

};
} // namespace ttmix::ui
