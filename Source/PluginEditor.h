#pragma once

#include "PluginProcessor.h"
#include "ui/LookAndFeel.h"
#include "ui/ModulePanels.h"
#include "ui/ExtraPanels.h"
#include "ui/GuidePanels.h"
#include "ui/Widgets.h"

namespace ttmix
{
class TTMixEditor : public juce::AudioProcessorEditor,
                    public juce::DragAndDropContainer,
                    private juce::Timer
{
public:
    explicit TTMixEditor (TTMixProcessor&);
    ~TTMixEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void selectModule (int moduleIndex);
    juce::Rectangle<int> panelBounds() const;
    void refreshPresetList();
    void loadPresetById (int itemId);
    void showRole();     // role box follows the role and instrument parameters
    void applyRoleBox(); // role box choice -> parameters
    void stepPreset (int delta);
    void showSavePresetDialog();
    void updateABButtons();
    void showOverview (bool show);
    void showFrequencyMap (bool show);

    TTMixProcessor& processor;
    ui::TTLookAndFeel lookAndFeel;
    ui::DefaultLookAndFeelScope lookAndFeelScope { lookAndFeel };
    juce::TooltipWindow tooltips { this, 600 };

    // Header
    juce::Label title;
    juce::ComboBox roleBox;
    juce::ComboBox presetBox;
    juce::TextButton prevPreset { "<" }, nextPreset { ">" }, savePreset;
    juce::TextButton abA { "A" }, abB { "B" };
    juce::TextButton undoButton, redoButton;
    ui::Switch bypass;

    // Chain and detail panels
    ui::ModuleStrip strip;
    std::unique_ptr<ui::ModulePanel> panel;
    juce::Label emptyHint;
    ui::MixOverview overview;
    juce::TextButton overviewButton { "OVERVIEW" };
    ui::FrequencyMap frequencyMap;
    juce::TextButton frequencyButton;
    int selectedModule = -1;
    int shownChainVersion = -1;

    // Side bar
    ui::LevelMeter inMeter { "IN" }, outMeter { "OUT" };
    ui::LoudnessDisplay loudness;
    ui::Knob inGain, outGain;
    juce::TextButton gainLink { "LINK" };
    bool linkingGain = false;
    double lastInGain = 0.0, lastOutGain = 0.0;
    ui::Switch phase, mono;
    ui::InputLight inputLight;
    ui::LevelMatchControl levelMatch;

    juce::Array<PresetManager::Entry> presetEntries, moduleEntries;
    int presetModule = -1; // module whose pack the preset box shows
    static constexpr int moduleIdBase = 1, chainIdBase = 1001;
    int lastRole = -1, lastInstrument = -1;
    static constexpr int roleIdBase = 1, instrumentIdBase = 101;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TTMixEditor)
};
} // namespace ttmix
