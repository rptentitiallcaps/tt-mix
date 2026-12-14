#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace ttmix::ui
{
// v5.1 Minimal-Pro Obsidian-Navy + Electric Cyan + Brass palette (matching approved UI preview)
namespace colours
{
    inline const juce::Colour background { 0xff070b0f };
    inline const juce::Colour panel { 0xff0f161e };
    inline const juce::Colour panelLight { 0xff16222d };
    inline const juce::Colour outline { 0xff22313f };
    inline const juce::Colour grid { 0xff15202b };
    inline const juce::Colour accent { 0xff38bdf8 };
    inline const juce::Colour accentDim { 0xff154b66 };
    inline const juce::Colour text { 0xffe6eef5 };
    inline const juce::Colour textDim { 0xff8298ad };
    inline const juce::Colour good { 0xff22c55e };
    inline const juce::Colour warn { 0xfff59e0b };
    inline const juce::Colour hot { 0xffef4444 };
    inline const juce::Colour cyan { 0xff38bdf8 };
    inline const juce::Colour brass { 0xffc89b53 };
}

// Interface font (Inter, SIL OFL 1.1 Helvetica-style neo-grotesque, embedded). bold = SemiBold.
juce::Typeface::Ptr interfaceTypeface (bool semiBold);
juce::Font hudFont (float height, bool bold = false);

// Draw a 3D domed jewel LED lamp (used on title bar and Grading Tools action slabs).
void drawJewelLed (juce::Graphics&, juce::Rectangle<float> bounds, juce::Colour baseColour);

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
