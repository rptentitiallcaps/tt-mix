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
    bool keyPressed (const juce::KeyPress&) override;
    void togglePlay();

private:
    void loadAudioFile();
    void unloadAudioFile();
    void exportAudioFile();
    void toggleRecord();
    void toggleHostSync();
    void splitSelected (int sampleOverride = -1);
    void joinSelected();
    void zoomTimeline (double factor, double anchorSec = -1.0);
    void sendToStandaloneMix();
    void commitToProcessorIfSynced();
    void pushUndo();
    void undo();
    void redo();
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
    double timeOfX (float x, juce::Rectangle<float> r) const noexcept;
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
    int dragEdgeMode = 0; // 0 = pitch vertical, 1 = left timing edge, 2 = right timing edge
    float dragStartY = 0.0f;
    float dragStartTarget = 60.0f;
    int dragStartSample = 0;
    float lastAuditionMidi = -999.0f;
    double lastAuditionMs = 0.0;
    double scrubSec = 0.0;
    uint32_t lastSyncSeq = 0;

    std::vector<std::vector<dsp::NoteBlob>> undoStack, redoStack;

    double viewStartSec = 0.0;
    double viewDurSec = 12.0;
    float minMidi = 48.0f, maxMidi = 72.0f;

    // Top bar
    juce::Label keyTag;
    juce::ComboBox scaleBox;
    juce::TextButton relKeyBtn, brushBtn, brushModeBtn, brushDeltaBtn, brushClearBtn;
    juce::TextButton autoPitchBtn, lockScaleBtn, gridSnapBtn, splitBtn, joinBtn, resetBtn, zoomOutBtn, zoomInBtn, hostSyncBtn, toMixBtn, recBtn, playBtn, loadBtn, unloadBtn, exportBtn;

    // Bottom bar: 3 style presets + 6 sliders + Melodyne 5 Leveling Macro (Lift Quiet / Tame Loud)
    juce::TextButton guNatBtn, guFirmBtn, guRobBtn;
    juce::Slider slCenter, slDrift, slVib, slGain, slFormant, slTrans, slLiftQuiet, slTameLoud;
    juce::Label lbCenter, lbDrift, lbVib, lbGain, lbFormant, lbTrans, lbLiftQuiet, lbTameLoud;
    bool brushMode = false;
    int brushActionMode = 0; // 0 = GIAM -18dB, 1 = NOI SUY HEAL, 2 = TANG +6dB
    void updateRelativeKeyBadge();
    void applyLevelingFromSliders();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZaiDieuPanel)
};
} // namespace ttmix::ui
