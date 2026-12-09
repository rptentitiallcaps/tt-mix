#pragma once

#include "LookAndFeel.h"
#include "Widgets.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>

namespace ttmix { class TTMixProcessor; }

namespace ttmix::ui
{
// CNC Monolith x Steampunk 3D Spatial Mixing Stage ("KHONG GIAN 3D").
// Features synchronized Dual-View ASCII Grid (TOP X/Y + FRONT X/Z), 5 Auto Stage Presets,
// 4 Room modes, Headphone (Binaural) vs Speaker (Stereo-safe) switch, 3 CNC rotary knobs,
// and live peer track visualization via InstanceHub.
class SpaceStagePanel : public juce::Component,
                        private juce::Timer
{
public:
    explicit SpaceStagePanel (TTMixProcessor&);
    ~SpaceStagePanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void timerCallback() override;
    void applyAutoPreset (int presetIndex);
    void resetToCenter();
    void setParam (const juce::String& id, float plainVal);
    float getParam (const juce::String& id, float fallback) const noexcept;

    void drawAsciiTopView (juce::Graphics&, juce::Rectangle<float> r, bool on, float x, float y, float z);
    void drawAsciiFrontView (juce::Graphics&, juce::Rectangle<float> r, bool on, float x, float y, float z);
    void drawPeerList (juce::Graphics&, juce::Rectangle<float> r);

    void updateFromTopPoint (juce::Point<float> p);
    void updateFromFrontPoint (juce::Point<float> p);

    TTMixProcessor& processor;

    // Topbar
    juce::TextButton powerBtn, autoBtn, resetBtn, hpBtn, spkBtn;
    juce::ComboBox presetBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAtt;

    // Right CNC bays: 4 rooms + 4 CNC rotary knobs
    std::array<juce::TextButton, 4> roomBtns;
    Knob knobZ, knobRoom, knobMix, knobOrbit;

    // Cached layout rectangles
    juce::Rectangle<float> topViewRect, frontViewRect, roomBayRect, knobBayRect, peerBayRect;
    int dragMode = 0; // 0 = none, 1 = top view, 2 = front view

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpaceStagePanel)
};
} // namespace ttmix::ui
