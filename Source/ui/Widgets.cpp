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
    resetButton.setButtonText (juce::String::fromUTF8 ("\xc4\x90O L\xe1\xba\xa0I"));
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
    auto top = getLocalBounds().reduced (6, 5).removeFromTop (18);
    resetButton.setBounds (top.removeFromRight (52));
}

void LoudnessDisplay::paint (juce::Graphics& g)
{
    using namespace juce;
    const auto full = getLocalBounds().toFloat();
    g.setGradientFill (ColourGradient (Colour (0xff101821), full.getX(), full.getY(),
                                       Colour (0xff0c1218), full.getX(), full.getBottom(), false));
    g.fillRoundedRectangle (full, 8.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (full, 8.0f, 1.0f);

    auto area = full.reduced (7.0f, 5.0f);
    auto hdr = area.removeFromTop (18.0f);
    g.setColour (colours::textDim);
    g.setFont (hudFont (9.5f, true));
    g.drawText ("LOUDNESS", hdr.withTrimmedRight (56.0f), Justification::centredLeft);

    const bool hasInt = values[2] > -99.0f;
    g.setColour (hasInt ? colours::accent : colours::textDim);
    g.setFont (hudFont (21.0f, true));
    g.drawText (hasInt ? String (values[2], 1) : String ("--"),
                area.removeFromTop (24.0f), Justification::centred);
    g.setColour (colours::textDim);
    g.setFont (hudFont (8.5f, true));
    g.drawText ("LUFS-I", area.removeFromTop (12.0f), Justification::centred);
    area.removeFromTop (3.0f);

    // Compact 2x2 grid: MOM | SHORT / TP | LRA
    const char* names[4] = { "MOM", "SHORT", "TP", "LRA" };
    const int idx[4] = { 0, 1, 3, 4 };
    const float cw = (area.getWidth() - 4.0f) * 0.5f;
    const float ch = (area.getHeight() - 4.0f) * 0.5f;
    for (int k = 0; k < 4; ++k)
    {
        const int col = k & 1;
        const int row = k >> 1;
        const auto cell = Rectangle<float> (area.getX() + col * (cw + 4.0f), area.getY() + row * (ch + 4.0f), cw, ch);
        const bool isLra = (idx[k] == 4);
        const float v = values[idx[k]];
        const bool silent = ! isLra && v <= -99.0f;
        const bool over = idx[k] == 3 && v > -1.0f;

        g.setColour (Colour (0xff080d12));
        g.fillRoundedRectangle (cell, 4.0f);
        g.setColour (isLra ? colours::brass.withAlpha (0.48f) : Colour (0xff1c2a37));
        g.drawRoundedRectangle (cell, 4.0f, 0.9f);

        auto inner = cell.reduced (5.0f, 1.0f);
        g.setColour (colours::textDim);
        g.setFont (hudFont (8.5f, true));
        g.drawText (names[k], inner, Justification::centredLeft);

        g.setColour (over ? colours::hot : (isLra ? colours::brass : colours::text));
        g.setFont (hudFont (9.0f, true));
        const String valTxt = silent ? String ("--") : (String (v, 1) + (isLra ? " LU" : ""));
        g.drawText (valTxt, inner, Justification::centredRight);
    }
}
} // namespace ttmix::ui
