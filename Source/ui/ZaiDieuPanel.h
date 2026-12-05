#pragma once

#include "LookAndFeel.h"
#include "dsp/VocalPitchEditor.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace ttmix { class TTMixProcessor; }

namespace ttmix::ui
{
// Minimalist Melodyne-style pitch editor view ("ZAI DIEU") wired directly to VocalPitchEditor.
// Runs entirely on the message thread (zero audio-thread impact).
class ZaiDieuPanel : public juce::Component,
                     private juce::Timer
{
public:
    explicit ZaiDieuPanel (TTMixProcessor&);
    ~ZaiDieuPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void loadAudioFile();
    void exportAudioFile();
    void toggleRecord();
    void togglePlay();
    void timerCallback() override;
    void autoPitchAll();
    void resetAll();
    void applyGu (int guIndex);
    void syncSlidersToBlobs();
    void estimateKey();

    int snapNote (float midi) const noexcept;
    bool inScale (int midi) const noexcept;
    int hitTestBlob (juce::Point<float> p) const noexcept;
    juce::Rectangle<float> rollBounds() const noexcept;
    float xOfTime (double sec, juce::Rectangle<float> r) const noexcept;
    float yOfMidi (float midi, juce::Rectangle<float> r) const noexcept;

    TTMixProcessor& processor;
    dsp::VocalPitchEditor editor;
    juce::AudioFormatManager formatManager;
    std::unique_ptr<juce::FileChooser> fileChooser;

    int keyTonic = 2; // D
    dsp::VocalPitchEditor::Scale keyScale = dsp::VocalPitchEditor::Scale::Minor;
    bool scaleLocked = true;
    int selectedBlobIdx = -1;
    int draggingBlobIdx = -1;
    float dragStartY = 0.0f;
    float dragStartTarget = 60.0f;

    double viewStartSec = 0.0;
    double viewDurSec = 12.0;
    float minMidi = 48.0f, maxMidi = 72.0f;

    // Top bar
    juce::Label keyTag;
    juce::TextButton autoPitchBtn, lockScaleBtn, resetBtn, recBtn, playBtn, loadBtn, exportBtn;

    // Bottom bar: 3 style presets + 4 simplified Vietnamese sliders
    juce::TextButton guNatBtn, guFirmBtn, guRobBtn;
    juce::Slider slCenter, slDrift, slVib, slGain;
    juce::Label lbCenter, lbDrift, lbVib, lbGain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZaiDieuPanel)
};
} // namespace ttmix::ui
