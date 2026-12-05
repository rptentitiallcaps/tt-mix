#include "LookAndFeel.h"

#include <BinaryData.h>
#include <cmath>

namespace ttmix::ui
{
juce::Typeface::Ptr interfaceTypeface (bool semiBold)
{
    static const auto regular = juce::Typeface::createSystemTypefaceFor (TTMixFonts::InterRegular_ttf,
                                                                          (size_t) TTMixFonts::InterRegular_ttfSize);
    static const auto semi = juce::Typeface::createSystemTypefaceFor (TTMixFonts::InterSemiBold_ttf,
                                                                       (size_t) TTMixFonts::InterSemiBold_ttfSize);
    return semiBold ? semi : regular;
}

juce::Font hudFont (float height, bool bold)
{
    return juce::Font (juce::FontOptions (interfaceTypeface (bold)).withHeight (height));
}

void drawJewelLed (juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour baseColour)
{
    using namespace juce;
    const auto c = bounds.getCentre();
    const float r = jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;

    g.setColour (baseColour.withAlpha (0.28f));
    g.fillEllipse (bounds.expanded (r * 0.45f));

    ColourGradient dome (baseColour.interpolatedWith (Colours::white, 0.7f),
                         c.x - r * 0.35f, c.y - r * 0.35f,
                         baseColour.darker (0.85f),
                         c.x + r * 0.7f, c.y + r * 0.7f, true);
    dome.addColour (0.45, baseColour);
    g.setGradientFill (dome);
    g.fillEllipse (bounds);

    g.setColour (Colours::black.withAlpha (0.75f));
    g.drawEllipse (bounds, 1.0f);
}

void strokeGlow (juce::Graphics& g, const juce::Path& path, juce::Colour colour, float thickness, float glowAlpha)
{
    using namespace juce;
    const PathStrokeType::EndCapStyle cap = PathStrokeType::rounded;
    g.setColour (colour.withAlpha (glowAlpha * 0.35f));
    g.strokePath (path, PathStrokeType (thickness * 4.5f, PathStrokeType::curved, cap));
    g.setColour (colour.withAlpha (glowAlpha));
    g.strokePath (path, PathStrokeType (thickness * 2.2f, PathStrokeType::curved, cap));
    g.setColour (colour);
    g.strokePath (path, PathStrokeType (thickness, PathStrokeType::curved, cap));
}

juce::Path chamferedRect (juce::Rectangle<float> r, float c)
{
    juce::Path p;
    p.addRoundedRectangle (r, juce::jmin (c, 8.0f));
    return p;
}

void drawHudPanel (juce::Graphics& g, juce::Rectangle<float> area, bool highlighted, float chamfer)
{
    using namespace juce;
    const float r = jmin (chamfer, 10.0f);

    // Subtle drop shadow + machined CNC recessed bay.
    g.setColour (Colours::black.withAlpha (0.55f));
    g.fillRoundedRectangle (area.translated (0.0f, 2.0f), r);

    ColourGradient fill (Colour (0xff1a1e25), area.getX(), area.getY(),
                         Colour (0xff12151a), area.getX(), area.getBottom(), false);
    g.setGradientFill (fill);
    g.fillRoundedRectangle (area, r);

    // Subtle top machined specular highlight.
    g.setColour (Colours::white.withAlpha (0.10f));
    g.drawHorizontalLine ((int) area.getY() + 1, area.getX() + r, area.getRight() - r);

    g.setColour (highlighted ? colours::accent.withAlpha (0.75f) : colours::brass.withAlpha (0.28f));
    g.drawRoundedRectangle (area.reduced (0.5f), r, highlighted ? 1.4f : 1.0f);
}

void drawHudBackground (juce::Graphics& g, juce::Rectangle<float> area)
{
    using namespace juce;
    // Outer Grading Tools CNC Monolith metallic rim.
    ColourGradient shell (Colour (0xff2e333c), area.getX(), area.getY(),
                          Colour (0xff0e1014), area.getRight(), area.getBottom(), false);
    shell.addColour (0.22, Colour (0xff1c2027));
    shell.addColour (0.6, Colour (0xff14171d));
    g.setGradientFill (shell);
    g.fillRect (area);

    // Top/left crisp CNC chamfer highlight.
    g.setColour (Colours::white.withAlpha (0.18f));
    g.drawHorizontalLine ((int) area.getY(), area.getX(), area.getRight());
    g.drawVerticalLine ((int) area.getX(), area.getY(), area.getBottom());

    // Inner recessed dark gunmetal plate.
    const auto inner = area.reduced (6.0f);
    ColourGradient plate (Colour (0xff14171d), inner.getX(), inner.getY(),
                          Colour (0xff0c0e12), inner.getX(), inner.getBottom(), false);
    g.setGradientFill (plate);
    g.fillRoundedRectangle (inner, 10.0f);
    g.setColour (Colours::black.withAlpha (0.85f));
    g.drawRoundedRectangle (inner, 10.0f, 1.2f);
    g.setColour (Colours::white.withAlpha (0.07f));
    g.drawRoundedRectangle (inner.reduced (1.0f), 9.0f, 1.0f);

    // 4 Corner CNC recessed rivets (Grading Tools signature).
    const float inset = 12.0f;
    for (auto p : { Point<float> (area.getX() + inset, area.getY() + inset),
                    Point<float> (area.getRight() - inset, area.getY() + inset),
                    Point<float> (area.getX() + inset, area.getBottom() - inset),
                    Point<float> (area.getRight() - inset, area.getBottom() - inset) })
    {
        const auto rv = Rectangle<float> (7.0f, 7.0f).withCentre (p);
        g.setGradientFill (ColourGradient (Colour (0xff4a515e), rv.getX(), rv.getY(),
                                           Colour (0xff0e1116), rv.getRight(), rv.getBottom(), true));
        g.fillEllipse (rv);
        g.setColour (Colours::black.withAlpha (0.85f));
        g.drawEllipse (rv, 0.9f);
    }
}

TTLookAndFeel::TTLookAndFeel()
{
    using namespace juce;
    setColour (ResizableWindow::backgroundColourId, colours::background);
    setColour (Label::textColourId, colours::text);
    setColour (Slider::textBoxTextColourId, colours::accent);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour (Slider::rotarySliderFillColourId, colours::accent);
    setColour (Slider::rotarySliderOutlineColourId, colours::outline);
    setColour (TextButton::buttonColourId, colours::panelLight);
    setColour (TextButton::buttonOnColourId, colours::accent);
    setColour (TextButton::textColourOffId, colours::text);
    setColour (TextButton::textColourOnId, colours::accent);
    setColour (ComboBox::backgroundColourId, Colour (0xff0c0f14));
    setColour (ComboBox::outlineColourId, colours::outline);
    setColour (ComboBox::textColourId, colours::text);
    setColour (ComboBox::arrowColourId, colours::accent);
    setColour (PopupMenu::backgroundColourId, colours::panel);
    setColour (PopupMenu::textColourId, colours::text);
    setColour (PopupMenu::highlightedBackgroundColourId, colours::accentDim);
    setColour (PopupMenu::highlightedTextColourId, colours::text);
    setColour (ToggleButton::textColourId, colours::text);
    setColour (ToggleButton::tickColourId, colours::accent);
    setColour (AlertWindow::backgroundColourId, colours::panel);
    setColour (AlertWindow::textColourId, colours::text);
    setColour (AlertWindow::outlineColourId, colours::accent);
    setColour (TextEditor::backgroundColourId, Colour (0xff0b0d11));
    setColour (TextEditor::textColourId, colours::text);
    setColour (TextEditor::outlineColourId, colours::outline);
    setColour (TextEditor::focusedOutlineColourId, colours::accent);
    setColour (TooltipWindow::backgroundColourId, colours::panelLight);
    setColour (TooltipWindow::textColourId, colours::text);
    setColour (TooltipWindow::outlineColourId, colours::brass);
}

void TTLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                      float startAngle, float endAngle, juce::Slider& slider)
{
    using namespace juce;
    const auto bounds = Rectangle<int> (x, y, width, height).toFloat().reduced (3.0f);
    const float radius = jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float angle = startAngle + sliderPos * (endAngle - startAngle);
    const bool enabled = slider.isEnabled();
    const auto accent = enabled ? colours::accent : colours::accentDim;

    // Recessed track arc.
    const float arcR = radius - 2.5f;
    Path track;
    track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
    g.setColour (Colours::black.withAlpha (0.6f));
    g.strokePath (track, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));

    const auto range = slider.getRange();
    const bool bipolar = range.getStart() < 0.0 && range.getEnd() > 0.0;
    const float fromAngle = bipolar ? startAngle + (float) slider.valueToProportionOfLength (0.0) * (endAngle - startAngle) : startAngle;
    if (std::abs (angle - fromAngle) > 0.01f)
    {
        Path value;
        value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, jmin (fromAngle, angle), jmax (fromAngle, angle), true);
        g.setColour (accent);
        g.strokePath (value, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    // Steampunk knurled brass collar + dark machined cap.
    const float collarR = arcR - 4.5f;
    const auto collar = Rectangle<float> (collarR * 2.0f, collarR * 2.0f).withCentre (centre);
    g.setColour (Colours::black.withAlpha (0.65f));
    g.fillEllipse (collar.translated (0.0f, 2.0f));
    g.setGradientFill (ColourGradient (Colour (0xff4b3d28), collar.getX(), collar.getY(),
                                       Colour (0xff1a1610), collar.getRight(), collar.getBottom(), false));
    g.fillEllipse (collar);
    g.setColour (colours::brass.withAlpha (enabled ? 0.85f : 0.35f));
    g.drawEllipse (collar, 1.4f);

    const float capR = collarR - 3.0f;
    const auto cap = Rectangle<float> (capR * 2.0f, capR * 2.0f).withCentre (centre);
    g.setGradientFill (ColourGradient (Colour (0xff3c3e45), cap.getX() + capR * 0.4f, cap.getY() + capR * 0.3f,
                                       Colour (0xff14161b), cap.getRight(), cap.getBottom(), true));
    g.fillEllipse (cap);
    g.setColour (colours::brass.withAlpha (0.4f));
    g.drawEllipse (cap, 0.8f);

    // Nixie amber pointer line.
    g.setColour (accent);
    g.drawLine (centre.x + capR * 0.25f * std::sin (angle), centre.y - capR * 0.25f * std::cos (angle),
                centre.x + capR * 0.85f * std::sin (angle), centre.y - capR * 0.85f * std::cos (angle), 2.2f);
}

void TTLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool)
{
    using namespace juce;
    auto bounds = button.getLocalBounds().toFloat();
    const bool on = button.getToggleState();

    const float h = jmin (14.0f, bounds.getHeight() - 4.0f);
    auto box = Rectangle<float> (h * 2.1f, h).withY (bounds.getCentreY() - h * 0.5f).withX (bounds.getX() + 3.0f);

    g.setColour (Colour (0xff0b0d11));
    g.fillRoundedRectangle (box, h * 0.5f);
    g.setColour (on ? colours::accent : (highlighted ? colours::textDim : colours::outline));
    g.drawRoundedRectangle (box, h * 0.5f, 1.0f);

    auto knob = (on ? box.removeFromRight (box.getHeight()) : box.removeFromLeft (box.getHeight())).reduced (2.5f);
    if (on)
        drawJewelLed (g, knob, colours::accent);
    else
    {
        g.setColour (colours::textDim);
        g.fillEllipse (knob);
    }

    if (button.getButtonText().isNotEmpty())
    {
        g.setColour (button.isEnabled() ? (on ? colours::text : colours::textDim) : colours::outline);
        g.setFont (hudFont (12.0f, on));
        g.drawText (button.getButtonText(), bounds.withLeft (h * 2.1f + 10.0f), Justification::centredLeft, true);
    }
}

void TTLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                          bool highlighted, bool down)
{
    using namespace juce;
    const auto area = button.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = button.getToggleState();
    const bool enabled = button.isEnabled();

    if (button.isColourSpecified (TextButton::buttonColourId))
    {
        auto base = button.findColour (TextButton::buttonColourId);
        if (! enabled)
            base = base.withMultipliedSaturation (0.25f).withMultipliedBrightness (0.45f);
        else if (down)
            base = base.darker (0.18f);
        else if (highlighted)
            base = base.brighter (0.14f);

        ColourGradient grad (base.brighter (0.12f), area.getX(), area.getY(),
                             base.darker (0.16f), area.getX(), area.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (area, 6.0f);
        g.setColour (Colours::white.withAlpha (enabled ? 0.25f : 0.06f));
        g.drawHorizontalLine ((int) area.getY() + 1, area.getX() + 5.0f, area.getRight() - 5.0f);
        g.setColour (base.brighter (0.35f).withAlpha (enabled ? 0.9f : 0.25f));
        g.drawRoundedRectangle (area, 6.0f, 1.1f);
        return;
    }

    // Grading Tools machined slab button.
    ColourGradient grad (on ? Colour (0xff3a2f1e) : (highlighted ? Colour (0xff2d333e) : Colour (0xff252a33)),
                         area.getX(), area.getY(),
                         on ? Colour (0xff1f1910) : Colour (0xff161920),
                         area.getX(), area.getBottom(), false);
    if (down)
        grad = ColourGradient (Colour (0xff14171d), area.getX(), area.getY(),
                               Colour (0xff1e222b), area.getX(), area.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (area, 6.0f);

    g.setColour (Colours::white.withAlpha (down ? 0.04f : 0.14f));
    g.drawHorizontalLine ((int) area.getY() + 1, area.getX() + 5.0f, area.getRight() - 5.0f);

    g.setColour (on ? colours::accent : (highlighted ? colours::brass.withAlpha (0.85f) : Colours::white.withAlpha (0.12f)));
    g.drawRoundedRectangle (area, 6.0f, on ? 1.2f : 1.0f);
}

juce::Font TTLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return hudFont (juce::jmin (13.0f, (float) buttonHeight * 0.5f), true);
}

void TTLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    using namespace juce;
    const auto area = Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
    g.setGradientFill (ColourGradient (Colour (0xff0a0c10), 0.0f, 0.0f,
                                       Colour (0xff13171e), 0.0f, (float) height, false));
    g.fillRoundedRectangle (area, 6.0f);
    g.setColour (box.hasKeyboardFocus (true) || box.isMouseOver (true) ? colours::accent : Colours::white.withAlpha (0.12f));
    g.drawRoundedRectangle (area, 6.0f, 1.0f);

    Path arrow;
    const float cx = (float) width - 13.0f, cy = (float) height * 0.5f;
    arrow.startNewSubPath (cx - 3.5f, cy - 1.8f);
    arrow.lineTo (cx, cy + 2.2f);
    arrow.lineTo (cx + 3.5f, cy - 1.8f);
    g.setColour (colours::accent);
    g.strokePath (arrow, PathStrokeType (1.5f));
}

juce::Font TTLookAndFeel::getComboBoxFont (juce::ComboBox&) { return hudFont (13.0f); }
juce::Font TTLookAndFeel::getPopupMenuFont() { return hudFont (13.0f); }

juce::Label* TTLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* label = LookAndFeel_V4::createSliderTextBox (slider);
    label->setFont (hudFont (12.0f));
    label->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    label->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    label->setColour (juce::Label::textColourId, colours::accent);
    return label;
}

juce::Typeface::Ptr TTLookAndFeel::getTypefaceForFont (const juce::Font& font)
{
    return interfaceTypeface (font.isBold());
}
} // namespace ttmix::ui
