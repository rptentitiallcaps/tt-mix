#include "Widgets.h"

namespace ttmix::ui
{
namespace
{
// Segmented LED-style bar, lit from the bottom (or from the top).
void drawSegments (juce::Graphics& g, juce::Rectangle<float> bar, float proportion, bool fromTop,
                   const std::function<juce::Colour (float)>& colourAt)
{
    const float segH = 4.0f, gap = 2.0f;
    const int count = juce::jmax (1, (int) (bar.getHeight() / (segH + gap)));
    const int lit = juce::roundToInt (juce::jlimit (0.0f, 1.0f, proportion) * (float) count);

    for (int i = 0; i < count; ++i)
    {
        const float t = (float) i / (float) count;
        const float y = fromTop ? bar.getY() + (float) i * (segH + gap)
                                : bar.getBottom() - (float) (i + 1) * (segH + gap) + gap;
        const auto seg = juce::Rectangle<float> (bar.getX(), y, bar.getWidth(), segH);
        if (i < lit)
        {
            const auto c = colourAt (t);
            g.setColour (c.withAlpha (0.25f));
            g.fillRect (seg.expanded (1.5f, 1.0f));
            g.setColour (c);
        }
        else
        {
            g.setColour (colours::grid.brighter (0.15f));
        }
        g.fillRect (seg);
    }
}
} // namespace

// ---- Knob ---------------------------------------------------------------------------

Knob::Knob (APVTS& state, const juce::String& paramId, const juce::String& caption)
    : attachment (state, paramId, slider)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setDoubleClickReturnValue (true, (double) state.getParameterRange (paramId)
                                                .convertFrom0to1 (state.getParameter (paramId)->getDefaultValue()));
    addAndMakeVisible (slider);

    label.setText (caption.toUpperCase(), juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (hudFont (11.0f));
    label.setColour (juce::Label::textColourId, colours::textDim);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);
}

void Knob::resized()
{
    auto area = getLocalBounds();
    label.setBounds (area.removeFromTop (15));
    slider.setBounds (area);
}

// ---- Switch -------------------------------------------------------------------------

Switch::Switch (APVTS& state, const juce::String& paramId, const juce::String& caption)
    : attachment (state, paramId, button)
{
    button.setButtonText (caption);
    addAndMakeVisible (button);
}

// ---- ChoiceBox ----------------------------------------------------------------------

ChoiceBox::ChoiceBox (APVTS& state, const juce::String& paramId, const juce::String& caption)
{
    // Items must exist before the attachment selects the current one.
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (state.getParameter (paramId)))
        box.addItemList (choice->choices, 1);
    attachment = std::make_unique<APVTS::ComboBoxAttachment> (state, paramId, box);
    addAndMakeVisible (box);
    label.setText (caption.toUpperCase(), juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (hudFont (11.0f));
    label.setColour (juce::Label::textColourId, colours::textDim);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);
}

void ChoiceBox::resized()
{
    auto area = getLocalBounds();
    label.setBounds (area.removeFromTop (15));
    box.setBounds (area.withSizeKeepingCentre (juce::jmin (area.getWidth() - 4, 150), 24));
}

// ---- LabelledSwitch -----------------------------------------------------------------

LabelledSwitch::LabelledSwitch (APVTS& state, const juce::String& paramId, const juce::String& caption)
    : toggle (state, paramId, juce::String())
{
    label.setText (caption.toUpperCase(), juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (hudFont (11.0f));
    label.setColour (juce::Label::textColourId, colours::textDim);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);
    addAndMakeVisible (toggle);
}

void LabelledSwitch::resized()
{
    auto area = getLocalBounds();
    label.setBounds (area.removeFromTop (15));
    toggle.setBounds (area.withSizeKeepingCentre (40, 22));
}

// ---- LevelMeter ---------------------------------------------------------------------

LevelMeter::LevelMeter (juce::String c) : caption (std::move (c)) {}

void LevelMeter::setLevel (float linearPeak)
{
    const float db = juce::jlimit (minDb, maxDb, juce::Decibels::gainToDecibels (linearPeak, minDb));

    // Instant rise, about 20 dB/s fall at 30 fps.
    displayDb = db > displayDb ? db : juce::jmax (db, displayDb - 0.7f);

    if (db >= holdDb)
    {
        holdDb = db;
        holdTicks = 45;
    }
    else if (--holdTicks <= 0)
    {
        holdDb = juce::jmax (minDb, holdDb - 1.0f);
    }

    repaint();
}

float LevelMeter::yForDb (float db, juce::Rectangle<float> area) const
{
    return juce::jmap (db, minDb, maxDb, area.getBottom(), area.getY());
}

void LevelMeter::paint (juce::Graphics& g)
{
    using namespace juce;
    auto bounds = getLocalBounds().toFloat();
    auto captionArea = bounds.removeFromBottom (16.0f);
    auto readout = bounds.removeFromTop (18.0f);
    auto bar = bounds.reduced (bounds.getWidth() * 0.32f, 4.0f).translated (6.0f, 0.0f);

    const auto toT = [] (float db) { return jmap (db, minDb, maxDb, 0.0f, 1.0f); };
    const float tWarn = toT (-6.0f), tHot = toT (0.0f);
    drawSegments (g, bar, toT (displayDb), false, [=] (float t)
    {
        return t >= tHot ? colours::hot : t >= tWarn ? colours::warn : colours::accent;
    });

    g.setFont (hudFont (9.0f));
    for (float db : { 0.0f, -12.0f, -24.0f, -48.0f })
    {
        const float y = yForDb (db, bar);
        g.setColour (colours::textDim);
        g.drawText (String ((int) db), Rectangle<float> (bar.getX() - 28.0f, y - 5.0f, 24.0f, 10.0f), Justification::centredRight);
    }

    if (holdDb > minDb)
    {
        g.setColour (holdDb > 0.0f ? colours::hot : colours::text);
        g.fillRect (bar.getX() - 2.0f, yForDb (holdDb, bar) - 1.0f, bar.getWidth() + 4.0f, 1.5f);
    }

    g.setFont (hudFont (12.0f, true));
    g.setColour (holdDb > 0.0f ? colours::hot : colours::accent);
    g.drawText (holdDb <= minDb ? String ("-INF") : String (holdDb, 1), readout, Justification::centred);
    g.setFont (hudFont (11.0f));
    g.setColour (colours::textDim);
    g.drawText (caption, captionArea, Justification::centred);
}

// ---- GainReductionMeter -------------------------------------------------------------

void GainReductionMeter::setReduction (float db)
{
    db = juce::jlimit (0.0f, 24.0f, db);
    displayDb = db > displayDb ? db : juce::jmax (db, displayDb - 0.5f);
    repaint();
}

void GainReductionMeter::paint (juce::Graphics& g)
{
    using namespace juce;
    auto bounds = getLocalBounds().toFloat();
    auto captionArea = bounds.removeFromBottom (16.0f);
    auto readout = bounds.removeFromTop (18.0f);
    auto bar = bounds.reduced (bounds.getWidth() * 0.32f, 4.0f);

    drawSegments (g, bar, displayDb / 24.0f, true, [] (float t) { return t > 0.5f ? colours::warn : colours::accent; });

    g.setFont (hudFont (12.0f, true));
    g.setColour (colours::accent);
    g.drawText (String (-displayDb, 1), readout, Justification::centred);
    g.setFont (hudFont (11.0f));
    g.setColour (colours::textDim);
    g.drawText ("GR dB", captionArea, Justification::centred);
}

// ---- ModuleMeter --------------------------------------------------------------------

void ModuleMeter::setValue (float v)
{
    using dsp::MeterKind;
    if (kind == MeterKind::GainReduction)
    {
        v = juce::jlimit (0.0f, 24.0f, v);
        display = v > display ? v : juce::jmax (v, display - 0.5f);
    }
    else if (kind == MeterKind::Correlation)
    {
        display += 0.25f * (juce::jlimit (-1.0f, 1.0f, v) - display);
    }
    else
    {
        v = juce::jlimit (0.0f, 100.0f, v);
        display = v > display ? v : juce::jmax (v, display - 2.0f);
    }
    repaint();
}

void ModuleMeter::paint (juce::Graphics& g)
{
    using namespace juce;
    using dsp::MeterKind;
    auto bounds = getLocalBounds().toFloat();
    auto captionArea = bounds.removeFromBottom (16.0f);
    auto readout = bounds.removeFromTop (18.0f);
    auto bar = bounds.reduced (bounds.getWidth() * 0.32f, 4.0f);

    String text, caption;
    if (kind == MeterKind::GainReduction)
    {
        drawSegments (g, bar, display / 24.0f, true, [] (float t) { return t > 0.5f ? colours::warn : colours::accent; });
        text = String (-display, 1);
        caption = "GR dB";
    }
    else if (kind == MeterKind::Correlation)
    {
        // Centre line at 0, bar grows up for positive, down for negative correlation.
        g.setColour (colours::grid.brighter (0.15f));
        g.fillRect (bar);
        const float mid = bar.getCentreY();
        const float h = display * bar.getHeight() * 0.5f;
        g.setColour (display < 0.0f ? colours::hot : colours::accent);
        g.fillRect (Rectangle<float> (bar.getX(), jmin (mid, mid - h), bar.getWidth(), std::abs (h)));
        g.setColour (colours::textDim);
        g.drawHorizontalLine ((int) mid, bar.getX() - 3.0f, bar.getRight() + 3.0f);
        text = String (display, 2);
        caption = "CORR";
    }
    else
    {
        drawSegments (g, bar, display / 100.0f, false, [] (float t) { return t > 0.5f ? colours::warn : colours::accent; });
        text = String (roundToInt (display));
        caption = "CENTS";
    }

    g.setFont (hudFont (12.0f, true));
    g.setColour (colours::accent);
    g.drawText (text, readout, Justification::centred);
    g.setFont (hudFont (11.0f));
    g.setColour (colours::textDim);
    g.drawText (caption, captionArea, Justification::centred);
}

// ---- LoudnessDisplay ----------------------------------------------------------------

LoudnessDisplay::LoudnessDisplay()
{
    resetButton.setTooltip (juce::String::fromUTF8 ("\xc4\x90o l\xe1\xba\xa1i t\xe1\xbb\xab \xc4\x91\xe1\xba\xa7u"));
    resetButton.onClick = [this] { if (onReset) onReset(); };
    addAndMakeVisible (resetButton);
}

void LoudnessDisplay::setValues (float momentary, float shortTerm, float integrated, float truePeak, float lra)
{
    const float next[5] { momentary, shortTerm, integrated, truePeak, lra };
    bool changed = false;
    for (int i = 0; i < 5; ++i)
    {
        if (std::abs (next[i] - values[i]) > 0.05f)
        {
            values[i] = next[i];
            changed = true;
        }
    }
    if (changed)
        repaint();
}

void LoudnessDisplay::resized()
{
    resetButton.setBounds (getLocalBounds().removeFromBottom (22).reduced (30, 0));
}

void LoudnessDisplay::paint (juce::Graphics& g)
{
    using namespace juce;
    auto area = getLocalBounds().toFloat();
    area.removeFromBottom (28.0f);

    g.setColour (colours::textDim);
    g.setFont (hudFont (11.0f));
    g.drawText ("// LOUDNESS", area.removeFromTop (16.0f), Justification::centredLeft);

    // Radial gauge: short-term loudness on the arc, momentary as a needle, integrated in the centre.
    auto gaugeArea = area.removeFromTop (area.getHeight() * 0.64f);
    const float r = jmin (gaugeArea.getWidth(), gaugeArea.getHeight()) * 0.5f - 10.0f;
    const auto c = gaugeArea.getCentre();
    const float start = -MathConstants<float>::pi * 0.75f, end = MathConstants<float>::pi * 0.75f;
    const float lo = -36.0f, hi = 0.0f;
    const auto angleFor = [&] (float lufs) { return jmap (jlimit (lo, hi, lufs), lo, hi, start, end); };

    for (int i = 0; i <= 36; ++i)
    {
        const float a = jmap ((float) i, 0.0f, 36.0f, start, end);
        const bool major = i % 6 == 0;
        g.setColour (major ? colours::textDim : colours::outline);
        const float r1 = r + 4.0f, r2 = r + (major ? 10.0f : 7.0f);
        g.drawLine (c.x + r1 * std::sin (a), c.y - r1 * std::cos (a), c.x + r2 * std::sin (a), c.y - r2 * std::cos (a), 1.0f);
    }

    Path track;
    track.addCentredArc (c.x, c.y, r, r, 0.0f, start, end, true);
    g.setColour (colours::grid.brighter (0.25f));
    g.strokePath (track, PathStrokeType (3.0f));

    if (values[1] > -99.0f)
    {
        Path st;
        st.addCentredArc (c.x, c.y, r, r, 0.0f, start, angleFor (values[1]), true);
        strokeGlow (g, st, values[1] > -9.0f ? colours::warn : colours::accent, 3.0f, 0.3f);
    }

    if (values[0] > -99.0f)
    {
        const float a = angleFor (values[0]);
        g.setColour (colours::text);
        g.drawLine (c.x + (r - 8.0f) * std::sin (a), c.y - (r - 8.0f) * std::cos (a),
                    c.x + (r + 4.0f) * std::sin (a), c.y - (r + 4.0f) * std::cos (a), 2.0f);
    }

    const bool hasInt = values[2] > -99.0f;
    g.setColour (hasInt ? colours::accent : colours::textDim);
    g.setFont (hudFont (jmax (12.0f, r * 0.42f), true));
    g.drawText (hasInt ? String (values[2], 1) : String ("--"),
                Rectangle<float> (r * 2.0f, r * 0.5f).withCentre (c.translated (0.0f, -2.0f)), Justification::centred);
    g.setColour (colours::textDim);
    g.setFont (hudFont (10.0f));
    g.drawText ("LUFS-I", Rectangle<float> (r * 2.0f, 12.0f).withCentre (c.translated (0.0f, r * 0.34f)), Justification::centred);

    const char* names[4] = { "MOM", "SHORT", "TRUE PEAK", "LRA" };
    const int index[4] = { 0, 1, 3, 4 };
    const char* units[4] = { "LUFS", "LUFS", "dBTP", "LU" };
    const float rowH = area.getHeight() / 4.0f;

    for (int k = 0; k < 4; ++k)
    {
        auto row = area.removeFromTop (rowH);
        const float v = values[index[k]];
        g.setColour (colours::textDim);
        g.setFont (hudFont (9.8f));
        g.drawText (names[k], row.removeFromLeft (row.getWidth() * 0.48f), Justification::centredLeft);

        const bool isLra = (index[k] == 4);
        const bool silent = ! isLra && v <= -99.0f;
        const bool over = index[k] == 3 && v > -1.0f;
        g.setColour (over ? colours::hot : (isLra ? juce::Colour (0xffc89b53) : colours::text));
        g.setFont (hudFont (11.5f, true));
        g.drawText ((silent ? String ("--") : String (v, 1)) + " " + units[k], row, Justification::centredRight);
    }
}
} // namespace ttmix::ui
