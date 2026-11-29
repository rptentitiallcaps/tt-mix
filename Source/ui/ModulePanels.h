#pragma once

#include "Widgets.h"
#include "PluginProcessor.h"

namespace ttmix::ui
{
// Frequency response of the EQ, redrawn when a band changes.
class EqCurve : public juce::Component
{
public:
    explicit EqCurve (TTMixProcessor& p) : processor (p) {}
    void refresh();
    void paint (juce::Graphics&) override;

private:
    static float xForFreq (double f, float width);

    TTMixProcessor& processor;
    dsp::EqModule::Settings shown {};
    bool eqOn = true;
    bool firstPaint = true;
};

class EqPanel : public juce::Component
{
public:
    explicit EqPanel (TTMixProcessor& p);
    void refresh() { curve.refresh(); }
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct BandColumn
    {
        std::unique_ptr<juce::Label> name;
        std::unique_ptr<Switch> on;
        std::unique_ptr<Knob> freq, gain, q;
    };

    EqCurve curve;
    std::array<BandColumn, dsp::EqModule::numBands> bands;
};

class CompressorPanel : public juce::Component
{
public:
    explicit CompressorPanel (TTMixProcessor& p);
    void refresh();
    void resized() override;

private:
    TTMixProcessor& processor;
    Knob threshold, ratio, attack, release, knee, makeup, mix;
    GainReductionMeter gr;
};

class LimiterPanel : public juce::Component
{
public:
    explicit LimiterPanel (TTMixProcessor& p);
    void refresh();
    void resized() override;

private:
    TTMixProcessor& processor;
    Knob input, ceiling, release;
    GainReductionMeter gr;
    juce::Label note;
};

// One module in the chain strip: click to select, drag onto another slot to reorder.
class ModuleSlot : public juce::Component, public juce::DragAndDropTarget
{
public:
    ModuleSlot (APVTS& state, int moduleId);

    int getModuleId() const noexcept { return moduleId; }
    void setSelected (bool s);

    std::function<void (int)> onSelect;
    std::function<void (int from, int to)> onSwap;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    int moduleId;
    bool selected = false, dragOver = false;
    Switch power;
};

class ModuleStrip : public juce::Component
{
public:
    ModuleStrip (TTMixProcessor& p);

    std::function<void (int)> onSelect;

    void select (int moduleId);
    void refreshOrder();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    TTMixProcessor& processor;
    std::array<std::unique_ptr<ModuleSlot>, numModules> slots;
    TTMixProcessor::Order shownOrder {};
};
} // namespace ttmix::ui
