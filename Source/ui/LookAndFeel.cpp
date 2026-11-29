#include "LookAndFeel.h"

namespace ttmix::ui
{
TTLookAndFeel::TTLookAndFeel()
{
    using namespace juce;
    setColour (ResizableWindow::backgroundColourId, colours::background);
    setColour (Label::textColourId, colours::text);
    setColour (Slider::textBoxTextColourId, colours::text);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour (Slider::rotarySliderFillColourId, colours::accent);
    setColour (Slider::rotarySliderOutlineColourId, colours::outline);
    setColour (TextButton::buttonColourId, colours::panelLight);
    setColour (TextButton::buttonOnColourId, colours::accent);
    setColour (TextButton::textColourOffId, colours::text);
    setColour (TextButton::textColourOnId, colours::background);
    setColour (ComboBox::backgroundColourId, colours::panelLight);
    setColour (ComboBox::outlineColourId, colours::outline);
    setColour (ComboBox::textColourId, colours::text);
    setColour (ComboBox::arrowColourId, colours::textDim);
    setColour (PopupMenu::backgroundColourId, colours::panel);
    setColour (PopupMenu::textColourId, colours::text);
    setColour (PopupMenu::highlightedBackgroundColourId, colours::accent);
    setColour (PopupMenu::highlightedTextColourId, colours::background);
    setColour (ToggleButton::textColourId, colours::text);
    setColour (ToggleButton::tickColourId, colours::accent);
    setColour (AlertWindow::backgroundColourId, colours::panel);
    setColour (AlertWindow::textColourId, colours::text);
    setColour (TextEditor::backgroundColourId, colours::panelLight);
    setColour (TextEditor::textColourId, colours::text);
    setColour (TextEditor::outlineColourId, colours::outline);
}

void TTLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                      float startAngle, float endAngle, juce::Slider& slider)
{
    using namespace juce;
    const auto bounds = Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
    const float radius = jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float lineW = jmax (2.0f, radius * 0.16f);
    const float arcRadius = radius - lineW * 0.5f;
    const float angle = startAngle + sliderPos * (endAngle - startAngle);
    const bool enabled = slider.isEnabled();

    Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    g.setColour (colours::outline);
    g.strokePath (track, PathStrokeType (lineW, PathStrokeType::curved, PathStrokeType::rounded));

    // Bipolar ranges (gain) fill from the centre, others from the start.
    const auto range = slider.getRange();
    const bool bipolar = range.getStart() < 0.0 && range.getEnd() > 0.0;
    const float fromAngle = bipolar ? startAngle + (float) slider.valueToProportionOfLength (0.0) * (endAngle - startAngle)
                                    : startAngle;

    Path value;
    value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, jmin (fromAngle, angle), jmax (fromAngle, angle), true);
    g.setColour (enabled ? colours::accent : colours::accentDim);
    g.strokePath (value, PathStrokeType (lineW, PathStrokeType::curved, PathStrokeType::rounded));

    const float knobR = arcRadius - lineW * 1.2f;
    g.setColour (colours::panelLight);
    g.fillEllipse (Rectangle<float> (knobR * 2.0f, knobR * 2.0f).withCentre (centre));

    const Point<float> tip (centre.x + (knobR - 2.0f) * std::sin (angle), centre.y - (knobR - 2.0f) * std::cos (angle));
    const Point<float> base (centre.x + knobR * 0.35f * std::sin (angle), centre.y - knobR * 0.35f * std::cos (angle));
    g.setColour (enabled ? colours::text : colours::textDim);
    g.drawLine ({ base, tip }, jmax (1.5f, lineW * 0.6f));
}

void TTLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool)
{
    using namespace juce;
    auto bounds = button.getLocalBounds().toFloat();
    const bool on = button.getToggleState();

    // A small pill switch followed by the button text.
    const float h = jmin (16.0f, bounds.getHeight() - 2.0f);
    auto pill = Rectangle<float> (h * 1.8f, h).withY (bounds.getCentreY() - h * 0.5f).withX (bounds.getX() + 2.0f);

    g.setColour (on ? colours::accent : colours::outline);
    g.fillRoundedRectangle (pill, h * 0.5f);
    g.setColour (highlighted ? Colours::white : colours::text);
    const float dot = h - 4.0f;
    g.fillEllipse (on ? pill.getRight() - dot - 2.0f : pill.getX() + 2.0f, pill.getY() + 2.0f, dot, dot);

    if (button.getButtonText().isNotEmpty())
    {
        g.setColour (button.isEnabled() ? colours::text : colours::textDim);
        g.setFont (FontOptions (13.0f));
        g.drawText (button.getButtonText(), bounds.withLeft (pill.getRight() + 6.0f), Justification::centredLeft, true);
    }
}

void TTLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& background,
                                          bool highlighted, bool down)
{
    auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
    auto colour = button.getToggleState() ? colours::accent : background;
    if (down)
        colour = colour.darker (0.2f);
    else if (highlighted)
        colour = colour.brighter (0.1f);

    g.setColour (colour);
    g.fillRoundedRectangle (bounds, 4.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (bounds, 4.0f, 1.0f);
}

} // namespace ttmix::ui
