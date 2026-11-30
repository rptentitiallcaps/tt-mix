#include "LookAndFeel.h"

#include <BinaryData.h>

namespace ttmix::ui
{
juce::Typeface::Ptr interfaceTypeface (bool semiBold)
{
    static const auto regular = juce::Typeface::createSystemTypefaceFor (TTMixFonts::BeVietnamProRegular_ttf,
                                                                          (size_t) TTMixFonts::BeVietnamProRegular_ttfSize);
    static const auto semi = juce::Typeface::createSystemTypefaceFor (TTMixFonts::BeVietnamProSemiBold_ttf,
                                                                       (size_t) TTMixFonts::BeVietnamProSemiBold_ttfSize);
    return semiBold ? semi : regular;
}

juce::Font hudFont (float height, bool bold)
{
    return juce::Font (juce::FontOptions (interfaceTypeface (bold)).withHeight (height));
}

void strokeGlow (juce::Graphics& g, const juce::Path& path, juce::Colour colour, float thickness, float glowAlpha)
{
    using namespace juce;
    const PathStrokeType::EndCapStyle cap = PathStrokeType::rounded;
    g.setColour (colour.withAlpha (glowAlpha * 0.35f));
    g.strokePath (path, PathStrokeType (thickness * 5.0f, PathStrokeType::curved, cap));
    g.setColour (colour.withAlpha (glowAlpha));
    g.strokePath (path, PathStrokeType (thickness * 2.6f, PathStrokeType::curved, cap));
    g.setColour (colour);
    g.strokePath (path, PathStrokeType (thickness, PathStrokeType::curved, cap));
}

juce::Path chamferedRect (juce::Rectangle<float> r, float c)
{
    juce::Path p;
    p.startNewSubPath (r.getX() + c, r.getY());
    p.lineTo (r.getRight(), r.getY());
    p.lineTo (r.getRight(), r.getBottom() - c);
    p.lineTo (r.getRight() - c, r.getBottom());
    p.lineTo (r.getX(), r.getBottom());
    p.lineTo (r.getX(), r.getY() + c);
    p.closeSubPath();
    return p;
}

void drawHudPanel (juce::Graphics& g, juce::Rectangle<float> area, bool highlighted, float chamfer)
{
    using namespace juce;
    const auto shape = chamferedRect (area, chamfer);

    g.setColour (colours::panel.withAlpha (0.85f));
    g.fillPath (shape);

    // Scanlines.
    {
        Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (shape);
        g.setColour (colours::accent.withAlpha (0.025f));
        for (float y = area.getY(); y < area.getBottom(); y += 3.0f)
            g.drawHorizontalLine ((int) y, area.getX(), area.getRight());
    }

    g.setColour ((highlighted ? colours::accent : colours::outline).withAlpha (highlighted ? 0.6f : 1.0f));
    g.strokePath (shape, PathStrokeType (1.0f));

    // Corner brackets.
    const float len = jmin (18.0f, area.getWidth() * 0.2f, area.getHeight() * 0.3f);
    Path brackets;
    brackets.startNewSubPath (area.getRight() - len, area.getY());
    brackets.lineTo (area.getRight(), area.getY());
    brackets.lineTo (area.getRight(), area.getY() + len);
    brackets.startNewSubPath (area.getX() + len, area.getBottom());
    brackets.lineTo (area.getX(), area.getBottom());
    brackets.lineTo (area.getX(), area.getBottom() - len);
    brackets.startNewSubPath (area.getX(), area.getY() + chamfer + len * 0.6f);
    brackets.lineTo (area.getX(), area.getY() + chamfer);
    brackets.lineTo (area.getX() + chamfer, area.getY());
    brackets.lineTo (area.getX() + chamfer + len * 0.6f, area.getY());

    if (highlighted)
        strokeGlow (g, brackets, colours::accent, 1.6f, 0.3f);
    else
    {
        g.setColour (colours::accentDim);
        g.strokePath (brackets, PathStrokeType (1.6f));
    }
}

void drawHudBackground (juce::Graphics& g, juce::Rectangle<float> area)
{
    using namespace juce;
    g.setColour (colours::background);
    g.fillRect (area);

    g.setColour (colours::grid.withAlpha (0.55f));
    for (float x = area.getX(); x < area.getRight(); x += 24.0f)
        g.drawVerticalLine ((int) x, area.getY(), area.getBottom());
    for (float y = area.getY(); y < area.getBottom(); y += 24.0f)
        g.drawHorizontalLine ((int) y, area.getX(), area.getRight());

    // Large dim rings, slightly off-centre.
    const auto c = Point<float> (area.getX() + area.getWidth() * 0.42f, area.getY() + area.getHeight() * 0.58f);
    for (int i = 1; i <= 5; ++i)
    {
        const float r = area.getHeight() * 0.16f * (float) i;
        g.setColour (colours::accent.withAlpha (0.035f));
        g.drawEllipse (Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c), i % 2 == 0 ? 1.0f : 2.0f);
    }

    // Vignette.
    ColourGradient vignette (Colours::transparentBlack, c, colours::background.withAlpha (0.85f),
                             area.getTopLeft(), true);
    g.setGradientFill (vignette);
    g.fillRect (area);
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
    setColour (TextButton::buttonColourId, colours::panel);
    setColour (TextButton::buttonOnColourId, colours::accent);
    setColour (TextButton::textColourOffId, colours::text);
    setColour (TextButton::textColourOnId, colours::background);
    setColour (ComboBox::backgroundColourId, colours::panel);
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
    setColour (TextEditor::backgroundColourId, colours::panelLight);
    setColour (TextEditor::textColourId, colours::text);
    setColour (TextEditor::outlineColourId, colours::outline);
    setColour (TextEditor::focusedOutlineColourId, colours::accent);
    setColour (TooltipWindow::backgroundColourId, colours::panelLight);
    setColour (TooltipWindow::textColourId, colours::text);
    setColour (TooltipWindow::outlineColourId, colours::accent);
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

    // Tick ring.
    const int ticks = 25;
    for (int i = 0; i < ticks; ++i)
    {
        const float t = (float) i / (float) (ticks - 1);
        const float a = startAngle + t * (endAngle - startAngle);
        const bool lit = enabled && a <= angle + 0.001f;
        const bool major = i % 6 == 0;
        const float r1 = radius - (major ? 5.0f : 3.0f), r2 = radius;
        g.setColour (lit ? accent.withAlpha (0.9f) : colours::outline);
        g.drawLine (centre.x + r1 * std::sin (a), centre.y - r1 * std::cos (a),
                    centre.x + r2 * std::sin (a), centre.y - r2 * std::cos (a), major ? 1.4f : 1.0f);
    }

    // Value arc; bipolar ranges (gain) fill from the centre.
    const float arcR = radius - 8.0f;
    const auto range = slider.getRange();
    const bool bipolar = range.getStart() < 0.0 && range.getEnd() > 0.0;
    const float fromAngle = bipolar ? startAngle + (float) slider.valueToProportionOfLength (0.0) * (endAngle - startAngle)
                                    : startAngle;

    Path track;
    track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
    g.setColour (colours::grid.brighter (0.2f));
    g.strokePath (track, PathStrokeType (2.0f));

    Path value;
    value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, jmin (fromAngle, angle), jmax (fromAngle, angle), true);
    if (enabled)
        strokeGlow (g, value, accent, 2.0f, 0.3f);
    else
    {
        g.setColour (accent);
        g.strokePath (value, PathStrokeType (2.0f));
    }

    // Inner disc with a pointer dot.
    const float innerR = arcR - 6.0f;
    g.setColour (colours::panelLight.withAlpha (0.9f));
    g.fillEllipse (Rectangle<float> (innerR * 2.0f, innerR * 2.0f).withCentre (centre));
    g.setColour (colours::outline);
    g.drawEllipse (Rectangle<float> (innerR * 2.0f, innerR * 2.0f).withCentre (centre), 1.0f);

    const Point<float> dot (centre.x + (innerR - 5.0f) * std::sin (angle), centre.y - (innerR - 5.0f) * std::cos (angle));
    g.setColour (accent.withAlpha (0.3f));
    g.fillEllipse (Rectangle<float> (9.0f, 9.0f).withCentre (dot));
    g.setColour (accent);
    g.fillEllipse (Rectangle<float> (4.0f, 4.0f).withCentre (dot));
}

void TTLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool)
{
    using namespace juce;
    auto bounds = button.getLocalBounds().toFloat();
    const bool on = button.getToggleState();

    const float h = jmin (14.0f, bounds.getHeight() - 4.0f);
    auto box = Rectangle<float> (h * 2.2f, h).withY (bounds.getCentreY() - h * 0.5f).withX (bounds.getX() + 3.0f);

    const auto shape = chamferedRect (box, 3.0f);
    g.setColour (on ? colours::accent.withAlpha (0.15f) : colours::panel);
    g.fillPath (shape);
    g.setColour (on ? colours::accent : (highlighted ? colours::textDim : colours::outline));
    g.strokePath (shape, PathStrokeType (1.0f));

    auto knob = on ? box.removeFromRight (box.getWidth() * 0.5f) : box.removeFromLeft (box.getWidth() * 0.5f);
    knob = knob.reduced (2.5f);
    if (on)
    {
        g.setColour (colours::accent.withAlpha (0.3f));
        g.fillRect (knob.expanded (2.0f));
    }
    g.setColour (on ? colours::accent : colours::textDim);
    g.fillRect (knob);

    if (button.getButtonText().isNotEmpty())
    {
        g.setColour (button.isEnabled() ? (on ? colours::text : colours::textDim) : colours::outline);
        g.setFont (hudFont (12.0f));
        g.drawText (button.getButtonText(), bounds.withLeft (h * 2.2f + 10.0f), Justification::centredLeft, true);
    }
}

void TTLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                          bool highlighted, bool down)
{
    using namespace juce;
    const auto shape = chamferedRect (button.getLocalBounds().toFloat().reduced (0.5f), 5.0f);
    const bool on = button.getToggleState();

    g.setColour (on ? colours::accent.withAlpha (down ? 0.45f : 0.3f)
                    : colours::panel.brighter (highlighted ? 0.15f : 0.0f).withAlpha (0.9f));
    g.fillPath (shape);
    g.setColour (on || highlighted ? colours::accent : colours::outline);
    g.strokePath (shape, PathStrokeType (1.0f));
}

juce::Font TTLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return hudFont (juce::jmin (14.0f, (float) buttonHeight * 0.5f), true);
}

void TTLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    using namespace juce;
    const auto area = Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
    const auto shape = chamferedRect (area, 5.0f);
    g.setColour (colours::panel.withAlpha (0.9f));
    g.fillPath (shape);
    g.setColour (box.hasKeyboardFocus (true) || box.isMouseOver (true) ? colours::accent : colours::outline);
    g.strokePath (shape, PathStrokeType (1.0f));

    Path arrow;
    const float cx = (float) width - 14.0f, cy = (float) height * 0.5f;
    arrow.startNewSubPath (cx - 4.0f, cy - 2.0f);
    arrow.lineTo (cx, cy + 2.5f);
    arrow.lineTo (cx + 4.0f, cy - 2.0f);
    g.setColour (colours::accent);
    g.strokePath (arrow, PathStrokeType (1.5f));
}

juce::Font TTLookAndFeel::getComboBoxFont (juce::ComboBox&) { return hudFont (14.0f); }
juce::Font TTLookAndFeel::getPopupMenuFont() { return hudFont (14.0f); }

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
