#include "SamplerEditor.h"

namespace ttmix::sampler
{
using namespace ttmix::ui;
using juce::String;

namespace
{
    String utf8 (const char* s) { return String::fromUTF8 (s); }

    // Pad colours follow the device families of Bep Anh Trung (drums grey, 808 gold...).
    juce::Colour padColour (int padIndex)
    {
        static const juce::uint32 cols[] = { 0xff969fa8, 0xffe8ba46, 0xff969fa8, 0xff969fa8 };
        return juce::Colour (cols[padIndex % 4]);
    }
}

PadButton::PadButton (juce::MidiKeyboardState& k, int index, int n) : keyboard (k), padIndex (index), note (n) {}

void PadButton::refresh()
{
    const bool on = keyboard.isNoteOnForChannels (0xffff, note);
    if (on != lit)
    {
        lit = on;
        repaint();
    }
}

void PadButton::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    g.setColour (lit ? juce::Colour (0xff163240) : juce::Colour (0xff10161c));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (lit ? colours::accent : juce::Colour (0xff283741));
    g.drawRoundedRectangle (r, 6.0f, lit ? 2.0f : 1.0f);

    g.setColour (padColour (padIndex));
    g.fillRoundedRectangle (r.reduced (8.0f).withHeight (5.0f), 2.0f);

    g.setFont (hudFont (13.0f, true));
    g.setColour (colours::text);
    g.drawText ("PAD " + String (padIndex + 1), r.reduced (10.0f).withTrimmedTop (12.0f).withHeight (18.0f),
                juce::Justification::centredLeft);
    g.setFont (hudFont (11.0f));
    g.setColour (colours::textDim);
    g.drawText (String (note), r.reduced (10.0f).removeFromBottom (16.0f), juce::Justification::centredLeft);
}

void PadButton::mouseDown (const juce::MouseEvent&) { keyboard.noteOn (1, note, 0.85f); }
void PadButton::mouseUp (const juce::MouseEvent&) { keyboard.noteOff (1, note, 0.0f); }

SamplerEditor::SamplerEditor (SamplerProcessor& p) : AudioProcessorEditor (p), processor (p)
{
    setLookAndFeel (&lookAndFeel);

    // Bottom row of the grid is pads 1-4, as on hardware pad controllers.
    for (int i = 0; i < 16; ++i)
        addAndMakeVisible (pads.add (new PadButton (processor.keyboard, i, firstPadNote + i)));

    const char* tabNames[] = { "PAD", "PH\xc3\x8dM", "CHOP", "TH\xc6\xaf VI\xe1\xbb\x86N" };
    for (int i = 0; i < 4; ++i)
    {
        auto* b = tabs.add (new juce::TextButton (utf8 (tabNames[i])));
        b->setClickingTogglesState (false);
        b->setToggleState (i == 0, juce::dontSendNotification);
        b->setEnabled (i == 0); // other tabs arrive in later phases
        addAndMakeVisible (b);
    }

    outKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    outKnob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 18);
    outKnob.setTextValueSuffix (" dB");
    addAndMakeVisible (outKnob);
    outAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.state, ids::outGain, outKnob);

    outLabel.setText (utf8 ("\xc4\x90\xe1\xba\xa6U RA"), juce::dontSendNotification);
    outLabel.setJustificationType (juce::Justification::centred);
    outLabel.setFont (hudFont (12.0f, true));
    outLabel.setColour (juce::Label::textColourId, colours::text);
    addAndMakeVisible (outLabel);

    setSize (900, 640);
    startTimerHz (30);
}

SamplerEditor::~SamplerEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void SamplerEditor::timerCallback()
{
    for (auto* pad : pads)
        pad->refresh();
}

void SamplerEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    drawHudBackground (g, getLocalBounds().toFloat());

    auto top = getLocalBounds().removeFromTop (64).toFloat();
    g.setColour (juce::Colour (0xff060c12));
    g.fillRect (top);
    g.setColour (colours::outline);
    g.drawHorizontalLine (64, 0.0f, (float) getWidth());

    // Logo: ring + dot, name, core line.
    const juce::Point<float> c (32.0f, 32.0f);
    g.setColour (colours::accent);
    g.drawEllipse (c.x - 13.0f, c.y - 13.0f, 26.0f, 26.0f, 2.5f);
    g.fillEllipse (c.x - 5.0f, c.y - 5.0f, 10.0f, 10.0f);
    g.setColour (colours::text);
    g.setFont (hudFont (16.0f, true));
    g.drawText (utf8 ("B\xe1\xba\xbeP ANH TRUNG 2"), 54, 12, 260, 22, juce::Justification::centredLeft);
    g.setColour (colours::textDim);
    g.setFont (hudFont (10.0f));
    g.drawText ("// SAMPLER CORE 0.1", 54, 34, 260, 16, juce::Justification::centredLeft);

    drawHudPanel (g, padArea().toFloat().expanded (12.0f), false);
}

juce::Rectangle<int> SamplerEditor::padArea() const
{
    return { 40, 96, 520, 520 };
}

void SamplerEditor::resized()
{
    int x = 330;
    for (auto* t : tabs)
    {
        const int w = t->getButtonText().length() > 5 ? 100 : 74;
        t->setBounds (x, 17, w, 30);
        x += w + 6;
    }

    const auto area = padArea();
    const int cell = area.getWidth() / 4;
    for (int i = 0; i < 16; ++i)
    {
        const int row = 3 - i / 4, col = i % 4;
        pads[i]->setBounds (area.getX() + col * cell, area.getY() + row * cell, cell, cell);
    }

    outLabel.setBounds (640, 120, 180, 20);
    outKnob.setBounds (670, 144, 120, 130);
}
} // namespace ttmix::sampler
