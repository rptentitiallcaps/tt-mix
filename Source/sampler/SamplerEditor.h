#pragma once

#include "SamplerProcessor.h"
#include "ui/LookAndFeel.h"

namespace ttmix::sampler
{
// One pad of the 4x4 grid. Click to play; lights while its note is held (UI or MIDI).
class PadButton : public juce::Component
{
public:
    PadButton (juce::MidiKeyboardState&, int padIndex, int note);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void refresh();

private:
    juce::MidiKeyboardState& keyboard;
    int padIndex, note;
    bool lit = false;
};

class SamplerEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SamplerEditor (SamplerProcessor&);
    ~SamplerEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int firstPadNote = 36; // C1 = pad 1

private:
    void timerCallback() override;
    juce::Rectangle<int> padArea() const;

    SamplerProcessor& processor;
    ui::TTLookAndFeel lookAndFeel;
    ui::DefaultLookAndFeelScope lookAndFeelScope { lookAndFeel };

    juce::OwnedArray<PadButton> pads;
    juce::OwnedArray<juce::TextButton> tabs;
    juce::Slider outKnob;
    juce::Label outLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerEditor)
};
} // namespace ttmix::sampler
