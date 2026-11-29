#include "Widgets.h"

namespace ttmix::ui
{
// ---- Knob ---------------------------------------------------------------------------

Knob::Knob (APVTS& state, const juce::String& paramId, const juce::String& caption)
    : attachment (state, paramId, slider)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 72, 16);
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setDoubleClickReturnValue (true, (double) state.getParameterRange (paramId)
                                                .convertFrom0to1 (state.getParameter (paramId)->getDefaultValue()));
    addAndMakeVisible (slider);

    label.setText (caption, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (juce::FontOptions (12.0f));
    label.setColour (juce::Label::textColourId, colours::textDim);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);
}

void Knob::resized()
{
    auto area = getLocalBounds();
    label.setBounds (area.removeFromTop (16));
    slider.setBounds (area);
}

// ---- Switch -------------------------------------------------------------------------

Switch::Switch (APVTS& state, const juce::String& paramId, const juce::String& caption)
    : attachment (state, paramId, button)
{
    button.setButtonText (caption);
    addAndMakeVisible (button);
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
    auto readout = bounds.removeFromTop (16.0f);
    auto bar = bounds.reduced (bounds.getWidth() * 0.25f, 2.0f);

    g.setColour (colours::panelLight);
    g.fillRoundedRectangle (bar, 3.0f);

    const float zeroY = yForDb (0.0f, bar);
    const float level = yForDb (displayDb, bar);
    auto fill = bar.withTop (level);

    ColourGradient grad (colours::good, 0.0f, bar.getBottom(), colours::hot, 0.0f, bar.getY(), false);
    grad.addColour (jmap (-12.0f, minDb, maxDb, 0.0f, 1.0f), colours::good);
    grad.addColour (jmap (-3.0f, minDb, maxDb, 0.0f, 1.0f), colours::warn);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (fill, 3.0f);

    g.setColour (colours::text.withAlpha (0.5f));
    g.drawHorizontalLine ((int) zeroY, bar.getX() - 3.0f, bar.getRight() + 3.0f);

    if (holdDb > minDb)
    {
        g.setColour (holdDb > 0.0f ? colours::hot : colours::text);
        g.fillRect (bar.getX(), yForDb (holdDb, bar) - 1.0f, bar.getWidth(), 2.0f);
    }

    g.setFont (FontOptions (11.0f));
    g.setColour (holdDb > 0.0f ? colours::hot : colours::text);
    g.drawText (holdDb <= minDb ? String ("-inf") : String (holdDb, 1), readout, Justification::centred);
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
    auto readout = bounds.removeFromTop (16.0f);
    auto bar = bounds.reduced (bounds.getWidth() * 0.3f, 2.0f);

    g.setColour (colours::panelLight);
    g.fillRoundedRectangle (bar, 3.0f);

    const float h = bar.getHeight() * displayDb / 24.0f;
    g.setColour (colours::accent);
    g.fillRoundedRectangle (bar.withHeight (h), 3.0f);

    g.setFont (FontOptions (11.0f));
    g.setColour (colours::text);
    g.drawText (String (-displayDb, 1), readout, Justification::centred);
    g.setColour (colours::textDim);
    g.drawText ("GR", captionArea, Justification::centred);
}

// ---- LoudnessDisplay ----------------------------------------------------------------

LoudnessDisplay::LoudnessDisplay()
{
    resetButton.setTooltip (juce::String::fromUTF8 ("\xc4\x90o l\xe1\xba\xa1i t\xe1\xbb\xab \xc4\x91\xe1\xba\xa7u"));
    resetButton.onClick = [this] { if (onReset) onReset(); };
    addAndMakeVisible (resetButton);
}

void LoudnessDisplay::setValues (float momentary, float shortTerm, float integrated, float truePeak)
{
    const float next[4] { momentary, shortTerm, integrated, truePeak };
    bool changed = false;
    for (int i = 0; i < 4; ++i)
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
    resetButton.setBounds (getLocalBounds().removeFromBottom (22).reduced (20, 0));
}

void LoudnessDisplay::paint (juce::Graphics& g)
{
    using namespace juce;
    auto area = getLocalBounds().toFloat();
    area.removeFromBottom (28.0f);

    g.setColour (colours::textDim);
    g.setFont (FontOptions (12.0f));
    g.drawText ("LOUDNESS", area.removeFromTop (18.0f), Justification::centredLeft);

    const char* names[4] = { "Momentary", "Short-term", "Integrated", "True peak" };
    const char* units[4] = { "LUFS", "LUFS", "LUFS", "dBTP" };
    const float rowH = area.getHeight() / 4.0f;

    for (int i = 0; i < 4; ++i)
    {
        auto row = area.removeFromTop (rowH);
        g.setColour (colours::textDim);
        g.setFont (FontOptions (12.0f));
        g.drawText (names[i], row.removeFromLeft (row.getWidth() * 0.5f), Justification::centredLeft);

        const bool silent = values[i] <= -99.0f;
        const bool over = i == 3 && values[i] > -1.0f;
        g.setColour (over ? colours::hot : (i == 2 ? colours::accent : colours::text));
        g.setFont (FontOptions (i == 2 ? 17.0f : 14.0f, Font::bold));
        g.drawText ((silent ? String ("--") : String (values[i], 1)) + " " + units[i], row, Justification::centredRight);
    }
}
} // namespace ttmix::ui
