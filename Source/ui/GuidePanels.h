#pragma once

#include "ModulePanels.h"
#include "dsp/MixRules.h"

#include <juce_dsp/juce_dsp.h>

namespace ttmix::ui
{
// Input level light: is the signal entering the chain at a healthy level?
class InputLight : public juce::Component, public juce::SettableTooltipClient
{
public:
    InputLight();
    void update (float linearPeak); // call from the UI timer (30 Hz)
    void paint (juce::Graphics&) override;

private:
    std::array<float, 90> history {}; // about 3 s of peaks
    size_t pos = 0;
    dsp::rules::InputState state = dsp::rules::InputState::Silent;
};

// Listen at matched loudness: the output follows the input level so louder never fools the ear.
class LevelMatchControl : public juce::Component
{
public:
    explicit LevelMatchControl (TTMixProcessor& p);
    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    TTMixProcessor& processor;
    juce::TextButton button;
    float shownDb = 0.0f;
};

// Frequency map: live spectrum with Vietnamese zones, judged against the track's role.
// Clicking an over-loud zone sets an EQ point to fix it.
class FrequencyMap : public juce::Component
{
public:
    explicit FrequencyMap (TTMixProcessor& p);
    ~FrequencyMap() override;

    void setActive (bool active);
    void refresh(); // UI timer
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    std::function<void (int moduleIndex)> onOpenModule;

private:
    static constexpr int fftOrder = 12, fftSize = 1 << fftOrder, bins = fftSize / 2 + 1;

    void analyse();
    void applyFix (int zone);
    int zoneAt (juce::Point<float>) const;
    float xForFreq (float hz) const;
    juce::Rectangle<float> plotArea() const;

    TTMixProcessor& processor;
    juce::dsp::FFT fft { fftOrder };
    std::vector<float> ring, sideRing, window, work, fast, slow, peakHold, sideSlow, refMemory;
    std::array<float, 32> vecAngleEnergy {};
    float liveCorr = 1.0f, liveAntiPct = 0.0f, liveWidthPct = 100.0f;
    int scaleMode = 0;   // 0 = 52 BARK, 1 = ERB, 2 = LOG FFT
    int detectMode = 0;  // 0 = PEAK, 1 = RMS
    int weightMode = 0;  // 0 = FLAT, 1 = A-WT, 2 = C-WT
    bool hasRefMemory = false;
    int ringPos = 0, newSamples = 0, frames = 0, lastRole = -1, lastInstrument = -1, lastGenre = -1;
    dsp::rules::StereoIssue stereo = dsp::rules::StereoIssue::None;
    dsp::rules::ZoneAnalysis analysis;
    int hoverZone = -1;
    juce::TextButton resetButton, scaleBtn, detectBtn, weightBtn, storeRefButton;
    juce::ComboBox genreBox; // master only: which finished-song curve to judge against
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> genreAttachment;
};
} // namespace ttmix::ui
