#pragma once

#include "PluginProcessor.h"
#include "ui/LookAndFeel.h"
#include "ui/ModulePanels.h"
#include "ui/ExtraPanels.h"
#include "ui/GuidePanels.h"
#include "ui/ZaiDieuPanel.h"
#include "ui/SpaceStagePanel.h"
#include "ui/Widgets.h"

namespace ttmix
{
class TTMixEditor : public juce::AudioProcessorEditor,
                    public juce::DragAndDropContainer,
                    private juce::Timer,
                    private juce::KeyListener
{
public:
    explicit TTMixEditor (TTMixProcessor&);
    ~TTMixEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void parentHierarchyChanged() override;
    void focusLost (FocusChangeType cause) override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyPressed (const juce::KeyPress&, juce::Component* originatingComponent) override;
    bool keyStateChanged (bool isKeyDown, juce::Component* originatingComponent) override;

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
    void showPitchView (bool show);
    void showSpaceView (bool show);
    void updateNavPillVisuals();
    void initLocalTracksIfNeeded();
    void saveActiveLocalTrack();
    void switchToLocalTrack (int index);
    void createLocalTrack (const juce::String& name, int role, int instrument, uint32_t colourArgb, bool vocalBack = false);
    void deleteLocalTrack (int index);
    void setEasyMode (bool easy);
    void updateFxToggleVisual();
    void updateTempoReadout();
    void toggleAutoUnmask();
    void applyMasterTarget (int targetIdx);
    void showProfileMenu();
    void updateContextualButtons();
    void loadStandaloneFile();
    void exportStandaloneMix();
    void syncKeyboardMidiNotes();
    void setKeyboardMidiMode (bool on);
    static int mapKeyCodeToSemitone (int keyCode) noexcept;

    TTMixProcessor& processor;
    ui::TTLookAndFeel lookAndFeel;
    ui::DefaultLookAndFeelScope lookAndFeelScope { lookAndFeel };
    juce::TooltipWindow tooltips { this, 600 };

    // Header
    juce::Label title;
    juce::ComboBox roleBox;
    juce::ComboBox presetBox;
    juce::TextButton prevPreset { "<" }, nextPreset { ">" }, autoMixBtn, fileMenuBtn;
    juce::TextButton autoUnmaskBtn, targetYtBtn, targetSpBtn, targetClubBtn;
    std::unique_ptr<juce::FileChooser> profileChooser;
    uint32_t lastSharedSyncSeq = 0;

    // Standalone-only Studio Bar (Import -> Unload -> Play/Loop/Seek -> Export 24-bit WAV Mix)
    bool isStandalone = false;
    juce::Component::SafePointer<juce::Component> topKeyTarget;
    juce::TextButton stLoadBtn, stUnloadBtn, stPlayBtn, stLoopBtn, stFxBypassBtn, stExportBtn;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> stFxBypassAtt;
    juce::Slider stSeek;
    juce::Label stInfoLabel;
    bool stSeeking = false;
    juce::TextButton abA { "A" }, abB { "B" };
    juce::TextButton undoButton, redoButton;
    juce::TextButton fxPowerBtn { "FX ON" };
    ui::Switch bypass;

    // Stage I: Sub-bar (GON|CHI TIET, Left Track Sidebar toggle, 1:1 Unity Gain, Free Tempo DAW/TAY + DO)
    juce::TextButton easyModeBtn, detailModeBtn, trackColToggleBtn, unityBtn, addTrackBtn, allOnOffBtn;
    juce::Slider chainMixSlider;
    juce::TextButton tempoModeBtn, bpmDownBtn, bpmUpBtn, bpmHalfBtn, bpmDblBtn, bpmTapBtn, bpmDetectBtn;
    juce::Label bpmLabel;
    juce::ComboBox genreQuickBox;
    bool easyMode = false;
    bool showTrackSidebar = true;
    bool tubeCollapsed = false;
    bool allModulesOn = true;
    double lastTapMs = 0.0;
    juce::Rectangle<int> trackSidebarBounds, easyCardBounds, navPillBounds, bpmPillBounds, monCardBounds;

    struct LocalTrack
    {
        juce::String name;
        int role = 0;
        int instrument = 0;
        uint32_t colourArgb = 0xfff59e28u;
        juce::MemoryBlock state;
    };
    std::vector<LocalTrack> localTracks;
    int activeLocalTrack = 0;

    // Stage I: Easy Mode 3-macro controls (RO / AM / DAY) + Smart Alert Fix + AUTO MIX
    juce::Slider macroClarity, macroWarmth, macroFullness;
    juce::Label macroClarityLbl, macroWarmthLbl, macroFullnessLbl, smartAlertLbl;
    juce::TextButton smartFixBtn, easyAutoMixBtn;

    // Chain and detail panels
    ui::ModuleStrip strip;
    std::unique_ptr<ui::ModulePanel> panel;
    juce::Label emptyHint;
    ui::MixOverview overview;
    juce::TextButton mixViewBtn { "MIX" };
    juce::TextButton overviewButton { "OVERVIEW" };
    ui::FrequencyMap frequencyMap;
    ui::ZaiDieuPanel zaiDieuPanel;
    ui::SpaceStagePanel spaceStagePanel;
    juce::TextButton frequencyButton;
    juce::TextButton pitchButton;
    juce::TextButton spaceButton { "3D" };
    juce::TextButton keyboardBtn;
    bool kbModeOn = false;
    int kbOctave = 4; // C4 = MIDI 60
    bool pitchViewOpen = false;
    bool spaceViewOpen = false;
    int selectedModule = -1;
    int shownChainVersion = -1;

    // Pinned Bay 2: TUBE & AIR hardware quick bay (collapsible to expand EQ/active module)
    ui::Knob tubeDrive, tubeAir, tubeDeess;
    juce::TextButton tubeCollapseBtn { ">" };
    juce::Rectangle<int> miniSpecBounds, tubeBayBounds, ioBayBounds, matchSlabBounds;
    float lastOutPeakVis = 0.0f;

    // Side bar
    ui::LevelMeter inMeter { juce::String::fromUTF8 ("V\xc3\x80O") }, outMeter { "RA" };
    ui::LoudnessDisplay loudness;
    ui::Knob inGain, outGain;
    juce::TextButton gainLink { "LINK" };
    bool linkingGain = false;
    double lastInGain = 0.0, lastOutGain = 0.0;
    ui::Switch phase, mono;
    juce::TextButton phaseBtn { "PHA" }, monoBtn { "MONO" }, monSideBtn { "SIDE" },
                     monPhoneBtn { juce::String::fromUTF8 ("\xc4\x90T") }, monSubBtn { "SUB" }, monRefBtn { "REF" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> phaseBtnAtt, monoBtnAtt;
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
