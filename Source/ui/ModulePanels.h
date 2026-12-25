#pragma once

#include "Widgets.h"
#include "PluginProcessor.h"
#include "dsp/EqModule.h"
#include "Device.h"

namespace ttmix::ui
{
// Detail view of one module, refreshed by the editor's timer.
class ModulePanel : public juce::Component
{
public:
    virtual void refresh() {}
};

dsp::EqModule::Settings readEqSettings (APVTS& state);

// Frequency response of the EQ, interactive drag/wheel/double-click handles.
class EqCurve : public juce::Component
{
public:
    explicit EqCurve (TTMixProcessor& p) : processor (p) {}
    void refresh();
    void setBarkAxis (bool useBark) { if (barkAxis != useBark) { barkAxis = useBark; repaint(); } }
    bool isBarkAxis() const noexcept { return barkAxis; }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    float xForFreq (double f, float width) const;
    double freqForX (float x, float width) const;
    int hitBand (juce::Point<float> pt) const;

    TTMixProcessor& processor;
    dsp::EqModule::Settings shown {};
    bool eqOn = true;
    bool firstPaint = true;
    bool barkAxis = false;
    bool autoHpfOn = false;
    float autoHpfHz = 80.0f;
    int dragBand = -1;
    int hoverBand = -1;
    std::array<float, InstanceHub::numZoneBands> specSmooth { -72.0f, -72.0f, -72.0f, -72.0f, -72.0f, -72.0f, -72.0f, -72.0f };
};

class EqPanel : public ModulePanel
{
public:
    explicit EqPanel (TTMixProcessor& p);
    ~EqPanel() override { setLookAndFeel (nullptr); }
    void refresh() override { curve.refresh(); }
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct BandColumn
    {
        std::unique_ptr<juce::TextButton> tab;
        std::unique_ptr<Switch> on;
        std::unique_ptr<Knob> freq, gain, q;
    };

    void selectBand (int b);
    int activeBand = 2; // default Band 1 (280 Hz)
    TTMixProcessor& processor;
    EqCurve curve;
    juce::TextButton axisBtn { "LOG" };
    juce::TextButton autoBtn { "AUTO" };
    juce::TextButton lockBtn { "KHOA" };
    std::array<BandColumn, dsp::EqModule::numBands> bands;
    std::unique_ptr<ChoiceBox> hpfSlope;
    std::unique_ptr<ChoiceBox> phaseBox, msModeBox;
    std::unique_ptr<Switch> autoHpfSwitch;
    std::unique_ptr<Knob> dyn1, dyn2;
};

// Built from the module's parameter list: knobs, switches and drop-downs, grouped in rows
// (or in columns for modules with many small groups, such as Harmony voices).
class GenericPanel : public ModulePanel, public juce::SettableTooltipClient
{
public:
    GenericPanel (TTMixProcessor& p, int moduleIndex);
    ~GenericPanel() override { setLookAndFeel (nullptr); }
    void refresh() override;
    void paint (juce::Graphics&) override;
    void resized() override;

protected:
    juce::Rectangle<int> getControlArea() const;
    virtual int extraHeight() const { return 0; }
    virtual void layoutExtra (juce::Rectangle<int>) {}
    void setGenericControlsVisible (bool visible);

    TTMixProcessor& processor;
    int moduleIndex;
    FamilyStyle style;
    std::unique_ptr<DeviceScreen> screen;

private:
    struct Group
    {
        juce::String name;
        std::vector<juce::Component*> controls;
    };

    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<Group> groups;
    std::vector<std::unique_ptr<juce::Label>> groupLabels;
    std::unique_ptr<ModuleMeter> meter;
    juce::String deviceName;
    juce::Label description;
    juce::TextButton autoBtn { "AUTO" };
    juce::TextButton lockBtn { "KHOA" };
    int statusLevel = -1; // -1 = none, 0 = idle, 1 = optimal (yellow), 2 = over (red)
    bool columns = false;
    int firstColumnGroup = 0;
};

// PitchCorrection panel: adds Relative Key flip badge + interactive 12-note scale mask strip (Active / Bypass / Removed).
class PitchPanel final : public GenericPanel
{
public:
    PitchPanel (TTMixProcessor& p, int index);
    void refresh() override;
    void paint (juce::Graphics&) override;

private:
    int extraHeight() const override { return 52; }
    void layoutExtra (juce::Rectangle<int>) override;
    void syncFromScaleIfNeeded();
    void pushNoteStatesToDsp();
    void updateNoteButtons();

    std::array<int, 12> noteStates { 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1 };
    std::array<juce::TextButton, 12> noteBtns;
    juce::TextButton relKeyBtn;
    int lastKey = -1, lastScale = -1;
};

// Compressor panel: adds 1-click switch to R-Vox 3-Slider Easy Mode (Gate | Comp Auto | Ceiling).
class CompPanel final : public GenericPanel
{
public:
    CompPanel (TTMixProcessor& p, int index);
    void refresh() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void syncRvoxLayout();

    juce::TextButton rvoxModeBtn;
    juce::Slider rvGate, rvComp, rvCeil;
    juce::Label rvGateLbl, rvCompLbl, rvCeilLbl;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> rvGateAtt, rvCompAtt, rvCeilAtt;
    juce::Rectangle<int> rvoxArea;
    bool rvoxActive = false;
};

std::unique_ptr<ModulePanel> createPanel (TTMixProcessor& p, int moduleIndex);

// One module in the chain strip: click to select, drag onto another slot to move it there.
class ModuleSlot : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient
{
public:
    ModuleSlot (APVTS& state, int moduleIndex);

    int getModuleIndex() const noexcept { return moduleIndex; }
    void setSelected (bool s);
    void setWarning (const juce::String& text);

    std::function<void (int)> onSelect;
    std::function<void (int moving, int target)> onMove;
    std::function<void (int)> onRemove;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    int moduleIndex;
    bool selected = false, dragOver = false;
    juce::String warning;
    Switch power;
    juce::TextButton remove { "x" };
};

class ModuleStrip : public juce::Component
{
public:
    explicit ModuleStrip (TTMixProcessor& p);

    std::function<void (int)> onSelect;

    void select (int moduleIndex);
    void refreshChain();
    void resized() override;
    void paint (juce::Graphics&) override;
    bool isSorting() const noexcept { return sorting; }
    void toggleSortMode();

private:
    class Content : public juce::Component
    {
    public:
        void paint (juce::Graphics&) override;
        int slotWidth = 166, gap = 20;
        int count = 0;
    };

    void showAddMenu();
    void rebuild();
    // Sort mode: the first press puts the chain in the standard order and lets the user drag
    // slots around; pressing again saves the order and leaves the mode, Cancel restores it.
    void cancelSortMode();
    void updateSortButtons();
    void updateAllToggleButton();

    TTMixProcessor& processor;
    juce::Viewport viewport;
    Content content;
    std::vector<std::unique_ptr<ModuleSlot>> slots;
    juce::TextButton addButton { "+ MODULE" };
    juce::TextButton allOffButton { "B\xe1\xba\xacT H\xe1\xba\xbeT" };
    juce::Label mixLabel;
    juce::Slider mixSlider;
    juce::TextButton sortButton, cancelSortButton;
    juce::Label sortHint;
    bool sorting = false, hasOrderWarning = false;
    TTMixProcessor::Chain chainBeforeSort;
    int shownVersion = -1;
    int selected = -1;
};
} // namespace ttmix::ui
