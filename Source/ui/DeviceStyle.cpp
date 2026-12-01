#include "DeviceStyle.h"

namespace ttmix::ui
{
using namespace juce;

namespace
{
const Colour hud { 0xff3fe0ff };
}

FamilyStyle styleOf (Family f)
{
    switch (f)
    {
        case Family::Dynamics: return { Colour (0xff2b2f33), Colour (0xfff0e6d2) };
        case Family::Tone: return { Colour (0xff7a1f24), Colour (0xfffbe9dc) };
        case Family::Space: return { Colour (0xff1f5a5e), Colour (0xffe3f6f4) };
        case Family::Pitch: return { Colour (0xff3a2f6b), Colour (0xffece8ff) };
        case Family::Rhythm: return { Colour (0xffb8902a), Colour (0xff1b1606) };
        case Family::Master: break;
    }
    return { Colour (0xff8d949b), Colour (0xff111417) };
}

void drawFaceplate (Graphics& g, Rectangle<float> area, const FamilyStyle& s)
{
    // Drop shadow, painted metal with a light top edge, and four screws.
    g.setColour (Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (area.translated (0.0f, 4.0f), 10.0f);
    ColourGradient metal (s.face.interpolatedWith (Colours::white, 0.08f), area.getX(), area.getY(),
                          s.face.interpolatedWith (Colours::black, 0.25f), area.getX(), area.getBottom(), false);
    metal.addColour (0.3, s.face);
    g.setGradientFill (metal);
    g.fillRoundedRectangle (area, 10.0f);
    g.setColour (Colours::white.withAlpha (0.25f));
    g.drawHorizontalLine ((int) area.getY() + 1, area.getX() + 8.0f, area.getRight() - 8.0f);
    g.setColour (Colours::black.withAlpha (0.6f));
    g.drawRoundedRectangle (area, 10.0f, 1.0f);

    for (auto p : { Point<float> (area.getX() + 10.0f, area.getY() + 10.0f), Point<float> (area.getRight() - 10.0f, area.getY() + 10.0f),
                    Point<float> (area.getX() + 10.0f, area.getBottom() - 10.0f), Point<float> (area.getRight() - 10.0f, area.getBottom() - 10.0f) })
    {
        const auto screw = Rectangle<float> (9.0f, 9.0f).withCentre (p);
        g.setGradientFill (ColourGradient (Colour (0xffdddddd), screw.getX(), screw.getY(), Colour (0xff555555), screw.getRight(),
                                           screw.getBottom(), false));
        g.fillEllipse (screw);
        g.setColour (Colours::black.withAlpha (0.55f));
        g.drawLine (screw.getX() + 2.0f, screw.getCentreY(), screw.getRight() - 2.0f, screw.getCentreY(), 1.0f);
    }
}

void drawGlass (Graphics& g, Rectangle<float> r)
{
    g.setColour (Colours::black);
    g.fillRoundedRectangle (r.expanded (2.0f), 8.0f);
    g.setGradientFill (ColourGradient (Colour (0xff04161b), r.getX(), r.getY(), Colour (0xff020a0d), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 7.0f);
    g.setColour (hud.withAlpha (0.12f));
    g.drawRoundedRectangle (r.reduced (1.0f), 7.0f, 1.0f);
    g.setColour (Colours::white.withAlpha (0.18f));
    g.drawHorizontalLine ((int) r.getBottom() + 2, r.getX() + 6.0f, r.getRight() - 6.0f);
}

// ---- Knob ---------------------------------------------------------------------------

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
    g.setColour (Colours::black.withAlpha (0.45f));
    g.strokePath (track, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));

    const auto range = slider.getRange();
    const bool bipolar = range.getStart() < 0.0 && range.getEnd() > 0.0;
    const float from = bipolar ? start + (float) slider.valueToProportionOfLength (0.0) * (end - start) : start;
    if (std::abs (angle - from) > 0.01f)
    {
        Path value;
        value.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, jmin (from, angle), jmax (from, angle), true);
        g.setColour (hud.withAlpha (slider.isEnabled() ? 1.0f : 0.4f));
        g.strokePath (value, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    const float capR = arcR - 6.0f;
    const auto cap = Rectangle<float> (capR * 2.0f, capR * 2.0f).withCentre (c);
    g.setColour (Colours::black.withAlpha (0.45f));
    g.fillEllipse (cap.translated (0.0f, 2.0f));
    g.setGradientFill (ColourGradient (Colour (0xff5b6168), cap.getX() + capR * 0.6f, cap.getY() + capR * 0.5f, Colour (0xff15181b),
                                       cap.getRight(), cap.getBottom(), true));
    g.fillEllipse (cap);
    g.setColour (Colours::black.withAlpha (0.7f));
    g.drawEllipse (cap, 1.0f);

    g.setColour (Colours::white);
    g.drawLine (c.x + capR * 0.3f * std::sin (angle), c.y - capR * 0.3f * std::cos (angle), c.x + capR * 0.85f * std::sin (angle),
                c.y - capR * 0.85f * std::cos (angle), 2.6f);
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
