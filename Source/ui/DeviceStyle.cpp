#include "DeviceStyle.h"

#include <cmath>

namespace ttmix::ui
{
using namespace juce;

FamilyStyle styleOf (Family f)
{
    // Steampunk gunmetal-patina family tints: clearly distinguishable by module family inside the CNC frame.
    switch (f)
    {
        case Family::Dynamics: return { Colour (0xff232830), Colour (0xffedf2f7) };
        case Family::Tone:     return { Colour (0xff4a1d1f), Colour (0xfffbe9dc) };
        case Family::Space:    return { Colour (0xff193c40), Colour (0xffe3f6f4) };
        case Family::Pitch:    return { Colour (0xff2d244a), Colour (0xffece8ff) };
        case Family::Rhythm:   return { Colour (0xff4a3b18), Colour (0xfff6e7c1) };
        case Family::Master: break;
    }
    return { Colour (0xff2c333d), Colour (0xffedf2f7) };
}

void drawFaceplate (Graphics& g, Rectangle<float> area, const FamilyStyle&)
{
    // v5.1 Minimal-Pro Obsidian-Navy module faceplate (matching approved preview; keeps analog rotary knobs!)
    ColourGradient metal (Colour (0xff121c26), area.getX(), area.getY(),
                          Colour (0xff0b1118), area.getX(), area.getBottom(), false);
    g.setGradientFill (metal);
    g.fillRoundedRectangle (area, 8.0f);

    g.setColour (Colour (0xff344a5e));
    g.drawRoundedRectangle (area.reduced (0.5f), 8.0f, 1.0f);
}

void drawGlass (Graphics& g, Rectangle<float> r)
{
    // Grading Tools recessed obsidian glass screen.
    g.setColour (Colours::black);
    g.fillRoundedRectangle (r.expanded (2.0f), 9.0f);

    ColourGradient glass (Colour (0xff0c0e12), r.getCentreX(), r.getCentreY(),
                          Colour (0xff030406), r.getX(), r.getY(), true);
    g.setGradientFill (glass);
    g.fillRoundedRectangle (r, 8.0f);

    g.setColour (Colours::white.withAlpha (0.14f));
    g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);

    // Subtle bottom specular reflection line (exact Grading Tools screen detail).
    g.setColour (Colours::white.withAlpha (0.14f));
    g.drawHorizontalLine ((int) r.getBottom() - 3, r.getX() + 12.0f, r.getRight() - 12.0f);
}

// ---- Steampunk Knurled Knob ---------------------------------------------------------

void DeviceLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int width, int height, float pos, float start,
                                          float end, Slider& slider)
{
    const auto bounds = Rectangle<int> (x, y, width, height).toFloat().reduced (2.0f);
    const float radius = jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float angle = start + pos * (end - start);
    const float arcR = radius - 3.0f;

    Path track;
    track.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, start, end, true);
    g.setColour (Colours::black.withAlpha (0.55f));
    g.strokePath (track, PathStrokeType (3.5f, PathStrokeType::curved, PathStrokeType::rounded));

    const auto range = slider.getRange();
    const bool bipolar = range.getStart() < 0.0 && range.getEnd() > 0.0;
    const float from = bipolar ? start + (float) slider.valueToProportionOfLength (0.0) * (end - start) : start;
    if (std::abs (angle - from) > 0.01f)
    {
        Path value;
        value.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, jmin (from, angle), jmax (from, angle), true);
        g.setColour (colours::accent.withAlpha (slider.isEnabled() ? 1.0f : 0.4f));
        g.strokePath (value, PathStrokeType (3.5f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    // Knurled brass outer ring.
    const float ringR = arcR - 5.0f;
    const auto ring = Rectangle<float> (ringR * 2.0f, ringR * 2.0f).withCentre (c);
    g.setColour (Colours::black.withAlpha (0.65f));
    g.fillEllipse (ring.translated (0.0f, 2.0f));
    g.setGradientFill (ColourGradient (Colour (0xff4b3d28), ring.getX(), ring.getY(),
                                       Colour (0xff1a1610), ring.getRight(), ring.getBottom(), false));
    g.fillEllipse (ring);
    g.setColour (colours::brass.withAlpha (slider.isEnabled() ? 0.9f : 0.35f));
    g.drawEllipse (ring, 1.6f);

    // Dark machined inner cap.
    const float capR = ringR - 3.5f;
    const auto cap = Rectangle<float> (capR * 2.0f, capR * 2.0f).withCentre (c);
    g.setGradientFill (ColourGradient (Colour (0xff444852), cap.getX() + capR * 0.45f, cap.getY() + capR * 0.35f,
                                       Colour (0xff14161b), cap.getRight(), cap.getBottom(), true));
    g.fillEllipse (cap);
    g.setColour (colours::brass.withAlpha (0.45f));
    g.drawEllipse (cap, 0.9f);

    // Warm Nixie amber pointer.
    g.setColour (colours::accent);
    g.drawLine (c.x + capR * 0.25f * std::sin (angle), c.y - capR * 0.25f * std::cos (angle),
                c.x + capR * 0.85f * std::sin (angle), c.y - capR * 0.85f * std::cos (angle), 2.4f);
}

DeviceLookAndFeel& deviceLookAndFeel()
{
    static DeviceLookAndFeel lf;
    return lf;
}

void applyInk (Component& root, Colour ink)
{
    for (auto* child : root.getChildren())
    {
        if (auto* label = dynamic_cast<Label*> (child))
            label->setColour (Label::textColourId, ink);
        applyInk (*child, ink);
    }
}
} // namespace ttmix::ui
