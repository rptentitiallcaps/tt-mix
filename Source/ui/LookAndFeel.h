#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace ttmix::ui
{
// Holographic HUD palette: thin glowing cyan lines on a near-black blue background.
namespace colours
{
    inline const juce::Colour background { 0xff04070c };
    inline const juce::Colour panel { 0xff08111a };
    inline const juce::Colour panelLight { 0xff0d1c28 };
    inline const juce::Colour outline { 0xff1b4152 };
    inline const juce::Colour grid { 0xff0e2430 };
    inline const juce::Colour accent { 0xff3ce4ff };
    inline const juce::Colour accentDim { 0xff1a6478 };
    inline const juce::Colour text { 0xffd4f6ff };
    inline const juce::Colour textDim { 0xff5d8c9c };
    inline const juce::Colour good { 0xff3ce4ff };
    inline const juce::Colour warn { 0xffffb347 };
    inline const juce::Colour hot { 0xffff4d5e };
}

// Interface font (Be Vietnam Pro, embedded). bold = the SemiBold weight, for emphasis.
juce::Typeface::Ptr interfaceTypeface (bool semiBold);
juce::Font hudFont (float height, bool bold = false);

// Stroke a path with a soft glow around it.
void strokeGlow (juce::Graphics&, const juce::Path&, juce::Colour, float thickness, float glowAlpha = 0.25f);

// Panel with chamfered corners, faint fill, scanlines and brighter corner brackets.
void drawHudPanel (juce::Graphics&, juce::Rectangle<float> area, bool highlighted, float chamfer = 10.0f);

// Chamfered rectangle outline as a path.
juce::Path chamferedRect (juce::Rectangle<float> area, float chamfer);

// Decorative background: fine grid and dim concentric rings.
void drawHudBackground (juce::Graphics&, juce::Rectangle<float> area);

class TTLookAndFeel : public juce::LookAndFeel_V4
{
public:
    TTLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;

    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool highlighted, bool down) override;

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;

    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown, int buttonX, int buttonY,
                       int buttonW, int buttonH, juce::ComboBox&) override;

    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;

    juce::Label* createSliderTextBox (juce::Slider&) override;

    // Every font JUCE draws without an explicit typeface (alert windows, tooltips) uses ours too.
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
};
// Makes a look-and-feel the default while it is alive, so components created
// afterwards (slider text boxes included) pick it up from the start.
struct DefaultLookAndFeelScope
{
    explicit DefaultLookAndFeelScope (juce::LookAndFeel& lf) { juce::LookAndFeel::setDefaultLookAndFeel (&lf); }
    ~DefaultLookAndFeelScope() { juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }
};
} // namespace ttmix::ui
