#include "PluginEditor.h"
#include "SharedSync.h"
#include "dsp/Modules.h"

namespace ttmix
{
namespace
{
juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

constexpr int headerHeight = 46;
constexpr int subBarHeight = 28;
constexpr int trackSidebarWidth = 152;
constexpr int stripHeight = 42;
constexpr int sidebarWidth = 212;
} // namespace

TTMixEditor::TTMixEditor (TTMixProcessor& p)
    : AudioProcessorEditor (p),
      processor (p),
      bypass (p.getApvts(), ids::bypass, "FX BYPASS"),
      strip (p),
      overview (p),
      frequencyMap (p),
      zaiDieuPanel (p),
      spaceStagePanel (p),
      tubeDrive (p.getApvts(), "sat_drive", utf8 ("\xe1\xba\xa4M")),
      tubeAir (p.getApvts(), "air_gain", utf8 ("KH\xc3\x8d")),
      tubeDeess (p.getApvts(), "deess_threshold", utf8 ("X\xc3\x8c")),
      inGain (p.getApvts(), ids::inGain, utf8 ("V\xc3\x80O")),
      outGain (p.getApvts(), ids::outGain, "RA"),
      phase (p.getApvts(), ids::phaseInvert, "PHA"),
      mono (p.getApvts(), ids::mono, "MONO"),
      levelMatch (p)
{
    setLookAndFeel (&lookAndFeel);

    title.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (title);

    // One box for the role and, for instruments, the instrument type.
    {
        const auto roles = roleNames();
        roleBox.addSectionHeading (juce::String::fromUTF8 ("VAI TR\xc3\x92"));
        roleBox.addItem (roles[(int) Role::Vocal], roleIdBase + (int) Role::Vocal);
        roleBox.addItem (roles[(int) Role::Bus], roleIdBase + (int) Role::Bus);
        roleBox.addItem (roles[(int) Role::Master], roleIdBase + (int) Role::Master);
        roleBox.addSectionHeading (juce::String::fromUTF8 ("NH\xe1\xba\xa0" "C C\xe1\xbb\xa4"));
        const auto instruments = instrumentNames();
        for (int i = 0; i < instruments.size(); ++i)
            roleBox.addItem (instruments[i], instrumentIdBase + i);
    }
    roleBox.setTooltip (juce::String::fromUTF8 ("Vai tr\xc3\xb2 c\xe1\xbb\xa7" "a k\xc3\xaanh: Vocal, Bus, Master ho\xe1\xba\xb7" "c lo\xe1\xba\xa1i nh\xe1\xba\xa1" "c c\xe1\xbb\xa5. D\xc3\xb9ng \xc4\x91\xe1\xbb\x83 l\xe1\xbb\x8d" "c preset, ch\xe1\xba\xa5m b\xe1\xba\xa3n \xc4\x91\xe1\xbb\x93 t\xe1\xba\xa7n s\xe1\xbb\x91 v\xc3\xa0 g\xe1\xbb\xa3i \xc3\xbd c\xc3\xa2n b\xe1\xba\xb1ng"));
    roleBox.onChange = [this] { applyRoleBox(); };
    addAndMakeVisible (roleBox);

    presetBox.setTextWhenNothingSelected ("Preset");
    presetBox.onChange = [this]
    {
        const int id = presetBox.getSelectedId();
        if (id > 0)
            loadPresetById (id);
    };
    addAndMakeVisible (presetBox);

    prevPreset.onClick = [this] { stepPreset (-1); };
    nextPreset.onClick = [this] { stepPreset (1); };
    autoMixBtn.setButtonText ("AUTO");
    autoMixBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff133447));
    autoMixBtn.setColour (juce::TextButton::textColourOffId, ui::colours::accent);
    autoMixBtn.onClick = [this] { processor.autoMixChain(); };

    fileMenuBtn.setButtonText (utf8 ("T\xe1\xbb\x86P \xe2\x96\xbe"));
    fileMenuBtn.onClick = [this] {
        juce::PopupMenu zoomMenu;
        zoomMenu.addItem (10, "85%");
        zoomMenu.addItem (11, "100%");
        zoomMenu.addItem (12, "125%");
        zoomMenu.addItem (13, "150%");

        juce::PopupMenu masterMenu;
        masterMenu.addItem (20, "Spotify (-14 LUFS / -1.0 dBTP)");
        masterMenu.addItem (21, "YouTube (-14 LUFS / -1.0 dBTP)");
        masterMenu.addItem (22, "TikTok (-14 LUFS / -1.0 dBTP)");
        masterMenu.addItem (23, "CD (-9 LUFS / -0.5 dBTP)");
        masterMenu.addItem (24, "Club (-8 LUFS / -0.3 dBTP)");

        juce::PopupMenu m;
        m.addItem (1, utf8 ("L\xc6\xb0u Preset"));
        m.addItem (2, utf8 ("H\xe1\xbb\x93 s\xc6\xa1 Preset (.zip)"));
        m.addSubMenu (utf8 ("Master \xc4\x91\xc3\xad" "ch"), masterMenu);
        m.addSubMenu (utf8 ("Ph\xc3\xb3ng to UI"), zoomMenu);
        if (isStandalone)
            m.addItem (3, utf8 ("Xu\xe1\xba\xa5t WAV Mix"), processor.hasStandaloneAudio());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&fileMenuBtn), [this] (int r) {
            if (r == 1) showSavePresetDialog();
            else if (r == 2) showProfileMenu();
            else if (r == 3) exportStandaloneMix();
            else if (r == 10) setScaleFactor (0.85f);
            else if (r == 11) setScaleFactor (1.0f);
            else if (r == 12) setScaleFactor (1.25f);
            else if (r == 13) setScaleFactor (1.5f);
            else if (r == 20) applyMasterTarget (1);
            else if (r == 21) applyMasterTarget (0);
            else if (r == 22) applyMasterTarget (3);
            else if (r == 23) applyMasterTarget (4);
            else if (r == 24) applyMasterTarget (2);
        });
    };

    autoUnmaskBtn.setButtonText (utf8 ("N\xc3\x89 GI\xe1\xbb\x8cNG"));
    autoUnmaskBtn.setClickingTogglesState (true);
    autoUnmaskBtn.setColour (juce::TextButton::buttonOnColourId, ui::colours::accent);
    autoUnmaskBtn.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff0b0d11));
    autoUnmaskBtn.onClick = [this] { toggleAutoUnmask(); };

    targetYtBtn.setButtonText ("YT -14");
    targetSpBtn.setButtonText ("SP -10");
    targetClubBtn.setButtonText ("CLB -8");
    targetYtBtn.onClick = [this] { applyMasterTarget (0); };
    targetSpBtn.onClick = [this] { applyMasterTarget (1); };
    targetClubBtn.onClick = [this] { applyMasterTarget (2); };

    abA.setTooltip (utf8 ("So s\xc3\xa1nh hai b\xe1\xba\xa3n c\xc3\xa0i \xc4\x91\xe1\xba\xb7t A v\xc3\xa0 B"));
    abA.onClick = [this] { processor.selectAB (0); updateABButtons(); refreshPresetList(); };
    abB.onClick = [this] { processor.selectAB (1); updateABButtons(); refreshPresetList(); };

    undoButton.setButtonText (utf8 ("\xe2\x86\xb6"));
    redoButton.setButtonText (utf8 ("\xe2\x86\xb7"));
    undoButton.onClick = [this] { processor.getUndoManager().undo(); };
    redoButton.onClick = [this] { processor.getUndoManager().redo(); };

    // Single unified FX ON / FX OFF button (fixed DAW latency preserved on bypass).
    fxPowerBtn.setClickingTogglesState (false);
    fxPowerBtn.onClick = [this] {
        if (auto* param = processor.getApvts().getParameter (ids::bypass))
        {
            const bool currentlyBypassed = param->getValue() > 0.5f;
            param->beginChangeGesture();
            param->setValueNotifyingHost (currentlyBypassed ? 0.0f : 1.0f);
            param->endChangeGesture();
            updateFxToggleVisual();
        }
    };
    updateFxToggleVisual();
    addAndMakeVisible (fxPowerBtn);

    // Stage I Sub-bar: GON | CHI TIET + TRACKS + Free Tempo (DAW/TAY, 40-240 BPM, TAP, DO) + Genre
    easyModeBtn.setButtonText (utf8 ("G\xe1\xbb\x8cN"));
    detailModeBtn.setButtonText (utf8 ("CHI TI\xe1\xba\xbeT"));
    easyModeBtn.setClickingTogglesState (false);
    detailModeBtn.setClickingTogglesState (false);
    easyModeBtn.onClick = [this] { setEasyMode (true); };
    detailModeBtn.onClick = [this] { setEasyMode (false); };

    trackColToggleBtn.setButtonText ("TRACKS");
    trackColToggleBtn.setClickingTogglesState (true);
    trackColToggleBtn.setToggleState (showTrackSidebar, juce::dontSendNotification);
    trackColToggleBtn.setColour (juce::TextButton::buttonOnColourId, ui::colours::accent.withAlpha (0.25f));
    trackColToggleBtn.setColour (juce::TextButton::textColourOnId, ui::colours::accent);
    trackColToggleBtn.onClick = [this] {
        showTrackSidebar = trackColToggleBtn.getToggleState();
        addTrackBtn.setVisible (showTrackSidebar);
        resized();
        repaint();
    };

    unityBtn.setButtonText (utf8 ("1:1 \xc4\x90\xe1\xbb\x92NG M\xe1\xbb\xa8" "C"));
    unityBtn.setClickingTogglesState (true);
    unityBtn.setToggleState (processor.getLevelMatch(), juce::dontSendNotification);
    unityBtn.setColour (juce::TextButton::buttonOnColourId, ui::colours::warn.withAlpha (0.28f));
    unityBtn.setColour (juce::TextButton::textColourOnId, ui::colours::warn);
    unityBtn.setTooltip (utf8 ("B\xe1\xba\xadt/t\xe1\xba\xaft 1:1 Unity Gain \xc4\x91\xe1\xbb\x83 so s\xc3\xa1nh A/B \xc4\x91\xe1\xbb\x93ng \xc3\xa2m l\xc6\xb0\xe1\xbb\xa3ng"));
    unityBtn.onClick = [this] {
        processor.setLevelMatch (unityBtn.getToggleState());
        levelMatch.refresh();
    };

    addTrackBtn.setButtonText ("+ TRACK");
    addTrackBtn.setColour (juce::TextButton::textColourOffId, ui::colours::accent);
    addTrackBtn.onClick = [this] {
        juce::PopupMenu m;
        m.addItem (1, "Vocal Lead");
        m.addItem (2, utf8 ("Vocal B\xc3\xa8"));
        m.addSeparator();
        m.addItem (3, "Kick");
        m.addItem (4, "808 / Bass");
        m.addItem (5, "Piano / Keys");
        m.addItem (6, "Guitar");
        m.addItem (7, utf8 ("Nh\xe1\xba\xa1" "c c\xe1\xbb\xa5 D\xc3\xa2n gian"));
        m.addSeparator();
        m.addItem (8, utf8 ("Bus Tr\xe1\xbb\x91ng / Beat"));
        m.addItem (9, "Master");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addTrackBtn), [this] (int r) {
            if (r == 1)      createLocalTrack ("Vocal Lead", (int) Role::Vocal, 0, 0xfff59e28u, false);
            else if (r == 2) createLocalTrack (utf8 ("Vocal B\xc3\xa8"), (int) Role::Vocal, 0, 0xfff472b6u, true);
            else if (r == 3) createLocalTrack ("Kick", (int) Role::Instrument, (int) dsp::rules::Instrument::Kick, 0xffef4444u);
            else if (r == 4) createLocalTrack ("808 / Bass", (int) Role::Instrument, (int) dsp::rules::Instrument::Bass808, 0xff38bdf8u);
            else if (r == 5) createLocalTrack ("Piano / Keys", (int) Role::Instrument, (int) dsp::rules::Instrument::Keys, 0xffa78bfau);
            else if (r == 6) createLocalTrack ("Guitar", (int) Role::Instrument, (int) dsp::rules::Instrument::AcousticGuitar, 0xff34d399u);
            else if (r == 7) createLocalTrack (utf8 ("D\xc3\xa2n gian"), (int) Role::Instrument, (int) dsp::rules::Instrument::Folk, 0xfffbbf24u);
            else if (r == 8) createLocalTrack ("Bus Beat", (int) Role::Bus, 0, 0xfff97316u);
            else if (r == 9) createLocalTrack ("Master", (int) Role::Master, 0, 0xff60a5fau);
        });
    };

    tempoModeBtn.setButtonText ("DAW");
    tempoModeBtn.onClick = [this] {
        processor.setManualTempoMode (! processor.isManualTempoMode());
        updateTempoReadout();
    };
    bpmDownBtn.setButtonText ("-");
    bpmDownBtn.onClick = [this] {
        processor.setManualTempoMode (true);
        processor.setManualBpm (processor.getEffectiveBpm() - 1.0);
        updateTempoReadout();
    };
    bpmUpBtn.setButtonText ("+");
    bpmUpBtn.onClick = [this] {
        processor.setManualTempoMode (true);
        processor.setManualBpm (processor.getEffectiveBpm() + 1.0);
        updateTempoReadout();
    };
    bpmHalfBtn.setButtonText (utf8 ("\xc3\xb7" "2"));
    bpmHalfBtn.onClick = [this] {
        processor.setManualTempoMode (true);
        processor.setManualBpm (processor.getEffectiveBpm() * 0.5);
        updateTempoReadout();
    };
    bpmDblBtn.setButtonText (utf8 ("\xc3\x97" "2"));
    bpmDblBtn.onClick = [this] {
        processor.setManualTempoMode (true);
        processor.setManualBpm (processor.getEffectiveBpm() * 2.0);
        updateTempoReadout();
    };
    bpmTapBtn.setButtonText ("TAP");
    bpmTapBtn.onClick = [this] {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (lastTapMs > 0.0 && (now - lastTapMs) > 250.0 && (now - lastTapMs) < 1500.0)
        {
            processor.setManualTempoMode (true);
            processor.setManualBpm (60000.0 / (now - lastTapMs));
        }
        lastTapMs = now;
        updateTempoReadout();
    };
    bpmDetectBtn.setButtonText (utf8 ("D\xc3\x92"));
    bpmDetectBtn.setColour (juce::TextButton::textColourOffId, ui::colours::accent);
    bpmDetectBtn.onClick = [this] {
        const double d = processor.detectAudioBpm();
        if (d >= 40.0)
        {
            processor.setManualTempoMode (true);
            processor.setManualBpm (d);
        }
        updateTempoReadout();
    };
    bpmLabel.setJustificationType (juce::Justification::centred);
    bpmLabel.setFont (ui::hudFont (10.5f, true));
    bpmLabel.setColour (juce::Label::textColourId, ui::colours::accent);
    updateTempoReadout();

    {
        const auto gs = genreNames();
        for (int i = 0; i < gs.size(); ++i)
            genreQuickBox.addItem (gs[i], i + 1);
        genreQuickBox.setSelectedId (processor.getGenre() + 1, juce::dontSendNotification);
        genreQuickBox.onChange = [this] {
            const int gIdx = genreQuickBox.getSelectedId() - 1;
            if (gIdx >= 0)
            {
                if (auto* pG = processor.getApvts().getParameter (ids::genre))
                {
                    pG->beginChangeGesture();
                    pG->setValueNotifyingHost (pG->convertTo0to1 ((float) gIdx));
                    pG->endChangeGesture();
                }
            }
        };
    }

    // Easy Mode 3-Macro Controls (RO / AM / DAY) + 1-click Smart Fix
    auto initMacro = [this] (juce::Slider& s, juce::Label& l, const juce::String& name) {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 52, 18);
        s.setRange (0.0, 100.0, 1.0);
        s.setValue (40.0, juce::dontSendNotification);
        s.setTextValueSuffix (" %");
        s.onValueChange = [this] {
            processor.applyEasyMacros ((float) macroClarity.getValue() / 100.0f,
                                       (float) macroWarmth.getValue() / 100.0f,
                                       (float) macroFullness.getValue() / 100.0f);
        };
        l.setText (name, juce::dontSendNotification);
        l.setJustificationType (juce::Justification::centred);
        l.setFont (ui::hudFont (12.0f, true));
        l.setColour (juce::Label::textColourId, ui::colours::text);
        addChildComponent (s);
        addChildComponent (l);
    };
    initMacro (macroClarity, macroClarityLbl, utf8 ("R\xc3\x95"));
    initMacro (macroWarmth, macroWarmthLbl, utf8 ("\xe1\xba\xa4M"));
    initMacro (macroFullness, macroFullnessLbl, utf8 ("\xc4\x90\xe1\xba\xa6Y"));
    smartAlertLbl.setJustificationType (juce::Justification::centredLeft);
    smartAlertLbl.setFont (ui::hudFont (11.5f, true));
    smartAlertLbl.setColour (juce::Label::textColourId, ui::colours::accent);
    smartFixBtn.setButtonText (utf8 ("S\xe1\xbb\xac" "A"));
    smartFixBtn.setColour (juce::TextButton::buttonColourId, ui::colours::accent);
    smartFixBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff0b0d11));
    smartFixBtn.onClick = [this] { processor.applySmartAlertFix(); };
    easyAutoMixBtn.setButtonText ("AUTO MIX");
    easyAutoMixBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff133447));
    easyAutoMixBtn.setColour (juce::TextButton::textColourOffId, ui::colours::accent);
    easyAutoMixBtn.onClick = [this] { processor.autoMixChain(); };
    addChildComponent (smartAlertLbl);
    addChildComponent (smartFixBtn);
    addChildComponent (easyAutoMixBtn);

    for (auto* c : std::initializer_list<juce::Component*> {
             &easyModeBtn, &detailModeBtn, &trackColToggleBtn, &unityBtn, &addTrackBtn,
             &tempoModeBtn, &bpmDownBtn, &bpmLabel, &bpmUpBtn, &bpmHalfBtn, &bpmDblBtn, &bpmTapBtn, &bpmDetectBtn,
             &tubeCollapseBtn, &phaseBtn, &monoBtn, &monSideBtn, &monPhoneBtn, &monSubBtn, &monRefBtn })
    {
        c->setWantsKeyboardFocus (false);
        addAndMakeVisible (c);
    }
    addChildComponent (allOnOffBtn);    // superseded by single unified button in ModuleStrip
    addChildComponent (chainMixSlider); // superseded by single unified MIX slider in ModuleStrip
    genreQuickBox.setVisible (false);   // Unified single preset flow in Header (no duplicate 2nd dropdown)

    phaseBtn.setClickingTogglesState (true);
    monoBtn.setClickingTogglesState (true);
    phaseBtn.setColour (juce::TextButton::buttonOnColourId, ui::colours::warn.withAlpha (0.28f));
    phaseBtn.setColour (juce::TextButton::textColourOnId, ui::colours::warn);
    monoBtn.setColour (juce::TextButton::buttonOnColourId, ui::colours::accent.withAlpha (0.28f));
    monoBtn.setColour (juce::TextButton::textColourOnId, ui::colours::accent);
    phaseBtnAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.getApvts(), ids::phaseInvert, phaseBtn);
    monoBtnAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.getApvts(), ids::mono, monoBtn);

    monRefBtn.setClickingTogglesState (true);
    monRefBtn.setColour (juce::TextButton::buttonOnColourId, ui::colours::brass.withAlpha (0.28f));
    monRefBtn.setColour (juce::TextButton::textColourOnId, ui::colours::brass);
    monRefBtn.setTooltip (utf8 ("Chuy\xe1\xbb\x83n nhanh A/B \xc4\x91\xe1\xbb\x83 so s\xc3\xa1nh tham chi\xe1\xba\xbfu"));
    monRefBtn.onClick = [this] {
        processor.selectAB (monRefBtn.getToggleState() ? 1 : 0);
        updateABButtons();
    };

    chainMixSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    chainMixSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 18);
    chainMixSlider.setRange (0.0, 100.0, 1.0);
    chainMixSlider.setValue ((double) juce::roundToInt (processor.getChainMix() * 100.0f), juce::dontSendNotification);
    chainMixSlider.setTextValueSuffix ("%");
    chainMixSlider.setTooltip (utf8 ("Tr\xe1\xbb\x99n song song to\xc3\xa0n chu\xe1\xbb\x97i (0% = g\xe1\xbb\x91" "c, 100% = full FX)"));
    chainMixSlider.onValueChange = [this] {
        processor.setChainMix ((float) chainMixSlider.getValue() / 100.0f);
    };

    allOnOffBtn.setButtonText (utf8 ("B\xe1\xba\xacT/T\xe1\xba\xaeT H\xe1\xba\xbeT"));
    allOnOffBtn.onClick = [this] {
        allModulesOn = ! allModulesOn;
        processor.setAllModulesEnabled (allModulesOn);
        allOnOffBtn.setButtonText (allModulesOn ? utf8 ("T\xe1\xba\xaeT H\xe1\xba\xbeT") : utf8 ("B\xe1\xba\xacT H\xe1\xba\xbeT"));
        strip.repaint();
    };

    tubeCollapseBtn.setButtonText ("-");
    tubeCollapseBtn.onClick = [this] {
        tubeCollapsed = ! tubeCollapsed;
        tubeCollapseBtn.setButtonText (tubeCollapsed ? "+" : "-");
        const bool showKnobs = ! tubeCollapsed && ! easyMode && ! overview.isVisible() && ! frequencyMap.isVisible() && ! pitchViewOpen && ! spaceViewOpen;
        tubeDrive.setVisible (showKnobs);
        tubeAir.setVisible (showKnobs);
        tubeDeess.setVisible (showKnobs);
        resized();
        repaint();
    };

    auto wireMon = [this] (juce::TextButton& b, int modeId) {
        b.onClick = [this, modeId] {
            const int next = (processor.getMonitorMode() == modeId) ? 0 : modeId;
            processor.setMonitorMode (next);
            monSideBtn.setColour (juce::TextButton::buttonColourId, next == 1 ? ui::colours::warn : ui::colours::panel);
            monPhoneBtn.setColour (juce::TextButton::buttonColourId, next == 2 ? ui::colours::warn : ui::colours::panel);
            monSubBtn.setColour (juce::TextButton::buttonColourId, next == 3 ? ui::colours::warn : ui::colours::panel);
            monSideBtn.setColour (juce::TextButton::textColourOffId, next == 1 ? juce::Colour (0xff0b0d11) : ui::colours::textDim);
            monPhoneBtn.setColour (juce::TextButton::textColourOffId, next == 2 ? juce::Colour (0xff0b0d11) : ui::colours::textDim);
            monSubBtn.setColour (juce::TextButton::textColourOffId, next == 3 ? juce::Colour (0xff0b0d11) : ui::colours::textDim);
        };
    };
    wireMon (monSideBtn, 1);
    wireMon (monPhoneBtn, 2);
    wireMon (monSubBtn, 3);

    for (auto* c : std::initializer_list<juce::Component*> { &prevPreset, &nextPreset, &autoMixBtn, &fileMenuBtn,
                                                              &abA, &abB, &undoButton, &redoButton })
    {
        c->setWantsKeyboardFocus (false);
        addAndMakeVisible (c);
    }
    addChildComponent (bypass); // hidden; superseded by unified fxPowerBtn
    setEasyMode (false);
    for (auto* c : std::initializer_list<juce::Component*> { &autoUnmaskBtn, &targetYtBtn, &targetSpBtn, &targetClubBtn })
    {
        c->setWantsKeyboardFocus (false);
        addChildComponent (c);
    }

    isStandalone = (p.wrapperType == juce::AudioProcessor::wrapperType_Standalone);
    if (isStandalone)
    {
        stLoadBtn.setButtonText (utf8 ("N\xe1\xba\xa0P"));
        stLoadBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff38bdf8));
        stLoadBtn.onClick = [this] { loadStandaloneFile(); };

        stUnloadBtn.setButtonText (utf8 ("\xc3\x97"));
        stUnloadBtn.setTooltip (utf8 ("G\xe1\xbb\xa1 file \xc4\x91\xc3\xa3 n\xe1\xba\xa1p"));
        stUnloadBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xfff87171));
        stUnloadBtn.onClick = [this] { processor.clearStandaloneAudio(); };

        stPlayBtn.setButtonText (utf8 ("\xe2\x96\xb6 PH\xc3\x81T"));
        stPlayBtn.setColour (juce::TextButton::textColourOffId, ui::colours::good);
        stPlayBtn.onClick = [this] { processor.setStandalonePlaying (! processor.isStandalonePlaying()); };

        stLoopBtn.setButtonText ("LOOP");
        stLoopBtn.setClickingTogglesState (true);
        stLoopBtn.setToggleState (true, juce::dontSendNotification);
        stLoopBtn.onClick = [this] { processor.setStandaloneLoop (stLoopBtn.getToggleState()); };

        stFxBypassBtn.setButtonText ("FX BYPASS");
        stFxBypassBtn.setClickingTogglesState (true);
        stFxBypassBtn.setColour (juce::TextButton::textColourOffId, ui::colours::textDim);
        stFxBypassBtn.setColour (juce::TextButton::textColourOnId, juce::Colour (0xfff87171));
        stFxBypassAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            p.getApvts(), ids::bypass, stFxBypassBtn);

        stSeek.setSliderStyle (juce::Slider::LinearHorizontal);
        stSeek.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        stSeek.setRange (0.0, 1.0, 0.0005);
        stSeek.onDragStart = [this] { stSeeking = true; };
        stSeek.onDragEnd = [this] {
            processor.seekStandaloneNorm (stSeek.getValue());
            stSeeking = false;
        };
        stSeek.onValueChange = [this] {
            if (stSeeking)
                processor.seekStandaloneNorm (stSeek.getValue());
        };

        stInfoLabel.setFont (ui::hudFont (10.5f, true));
        stInfoLabel.setColour (juce::Label::textColourId, ui::colours::textDim);
        stInfoLabel.setJustificationType (juce::Justification::centredRight);

        stExportBtn.setButtonText (utf8 ("XU\xe1\xba\xa4T"));
        stExportBtn.setColour (juce::TextButton::buttonColourId, ui::colours::accent);
        stExportBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff0b0d11));
        stExportBtn.onClick = [this] { exportStandaloneMix(); };

        for (auto* c : std::initializer_list<juce::Component*> { &stLoadBtn, &stUnloadBtn, &stPlayBtn, &stLoopBtn, &stFxBypassBtn, &stSeek, &stInfoLabel, &stExportBtn })
        {
            c->setWantsKeyboardFocus (false);
            addAndMakeVisible (c);
        }
    }

    strip.onSelect = [this] (int m) { selectModule (m); };
    addAndMakeVisible (strip);
    emptyHint.setText (utf8 ("Chu\xe1\xbb\x97i \xc4\x91" "ang tr\xe1\xbb\x91ng. B\xe1\xba\xa5m + \xc4\x91\xe1\xbb\x83 th\xc3\xaam module."),
                       juce::dontSendNotification);
    emptyHint.setJustificationType (juce::Justification::centred);
    emptyHint.setColour (juce::Label::textColourId, ui::colours::textDim);
    emptyHint.setFont (ui::hudFont (14.0f));
    addChildComponent (emptyHint);
    addChildComponent (overview);

    mixViewBtn.setClickingTogglesState (false);
    mixViewBtn.setWantsKeyboardFocus (false);
    mixViewBtn.onClick = [this] {
        if (overview.isVisible())      { overviewButton.setToggleState (false, juce::dontSendNotification); showOverview (false); }
        if (frequencyMap.isVisible())  { frequencyButton.setToggleState (false, juce::dontSendNotification); showFrequencyMap (false); }
        if (pitchViewOpen)             { pitchButton.setToggleState (false, juce::dontSendNotification); showPitchView (false); }
        if (spaceViewOpen)             { spaceButton.setToggleState (false, juce::dontSendNotification); showSpaceView (false); }
        updateNavPillVisuals();
    };
    addAndMakeVisible (mixViewBtn);

    overviewButton.setButtonText (utf8 ("T\xe1\xbb\x94NG"));
    overviewButton.setClickingTogglesState (true);
    overviewButton.setTooltip (utf8 ("T\xe1\xbb\x95ng quan m\xe1\xbb\x8di k\xc3\xaanh B\xe1\xba\xbfp Anh Trung trong project"));
    overviewButton.onClick = [this] { showOverview (overviewButton.getToggleState()); };
    addAndMakeVisible (overviewButton);

    addChildComponent (frequencyMap);
    frequencyMap.onOpenModule = [this] (int m)
    {
        frequencyButton.setToggleState (false, juce::dontSendNotification);
        showFrequencyMap (false);
        selectModule (m);
    };
    frequencyButton.setButtonText (utf8 ("PH\xe1\xbb\x94"));
    frequencyButton.setClickingTogglesState (true);
    frequencyButton.setTooltip (utf8 ("B\xe1\xba\xa3n \xc4\x91\xe1\xbb\x93 t\xe1\xba\xa7n s\xe1\xbb\x91"));
    frequencyButton.onClick = [this] { showFrequencyMap (frequencyButton.getToggleState()); };
    addAndMakeVisible (frequencyButton);

    pitchButton.setButtonText (utf8 ("ZAI \xc4\x90I\xe1\xbb\x86U"));
    pitchButton.setClickingTogglesState (true);
    pitchButton.setWantsKeyboardFocus (false);
    pitchButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff38bdf8));
    pitchButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xfffde68a));
    pitchButton.setTooltip (utf8 ("ZAI \xc4\x90I\xe1\xbb\x86U"));
    pitchButton.onClick = [this] { showPitchView (pitchButton.getToggleState()); };
    addAndMakeVisible (pitchButton);
    addChildComponent (zaiDieuPanel);

    spaceButton.setClickingTogglesState (true);
    spaceButton.setWantsKeyboardFocus (false);
    spaceButton.setColour (juce::TextButton::textColourOffId, ui::colours::accent);
    spaceButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff0b0d11));
    spaceButton.setColour (juce::TextButton::buttonOnColourId, ui::colours::accent);
    spaceButton.setTooltip (utf8 ("Kh\xc3\xb4ng gian 3D: \xc4\x91\xe1\xba\xb7t v\xe1\xbb\x8b tr\xc3\xad X/Y/Z v\xc3\xa0 ph\xc3\xb2ng \xc3\xa2m thanh v\xc3\xb2m"));
    spaceButton.onClick = [this] { showSpaceView (spaceButton.getToggleState()); };
    addAndMakeVisible (spaceButton);
    addChildComponent (spaceStagePanel);

    keyboardBtn.setButtonText (utf8 ("PH\xc3\x8dM"));
    keyboardBtn.setClickingTogglesState (true);
    keyboardBtn.setWantsKeyboardFocus (false);
    keyboardBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff38bdf8));
    keyboardBtn.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff0b0d11));
    keyboardBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff38bdf8));
    keyboardBtn.setTooltip (utf8 ("Ch\xc6\xa1i n\xe1\xbb\x91t MIDI b\xe1\xba\xb1ng b\xc3\xa0n ph\xc3\xadm m\xc3\xa1y t\xc3\xadnh (Z..M = C3..B3, Q..P = C4..E5, [ / ] = \xc4\x91\xe1\xbb\x95i qu\xc3\xa3ng 8). T\xe1\xbb\xb1 b\xe1\xba\xadt ch\xe1\xba\xbf \xc4\x91\xe1\xbb\x99 MIDI cho PitchCorrection"));
    keyboardBtn.onClick = [this] { setKeyboardMidiMode (keyboardBtn.getToggleState()); };
    addAndMakeVisible (keyboardBtn);

    auto wireTubeQuickKnob = [this] (ui::Knob& knob, const char* modKey, const char* onId, bool isSat)
    {
        auto activate = [this, modKey, onId, isSat]
        {
            const int idx = dsp::moduleIndexForKey (modKey);
            if (idx < 0)
                return;
            auto chain = processor.getChain();
            const bool wasMissing = (std::find (chain.begin(), chain.end(), idx) == chain.end());
            if (wasMissing)
            {
                const int rank = dsp::rules::stageRank (modKey);
                auto pos = std::find_if (chain.begin(), chain.end(), [rank] (int m) {
                    return dsp::rules::stageRank (modules()[(size_t) m].key) > rank;
                });
                chain.insert (pos, idx);
                processor.setChain (chain);
                if (isSat)
                {
                    if (auto* pType = processor.getApvts().getParameter ("sat_type"))
                        pType->setValueNotifyingHost (pType->convertTo0to1 (1.0f)); // Tube mode
                    if (auto* pMix = processor.getApvts().getParameter ("sat_mix"))
                        if (pMix->convertFrom0to1 (pMix->getValue()) < 20.0f)
                            pMix->setValueNotifyingHost (pMix->convertTo0to1 (100.0f));
                }
            }
            if (auto* pOn = processor.getApvts().getParameter (onId))
            {
                if (pOn->getValue() < 0.5f)
                    pOn->setValueNotifyingHost (1.0f);
            }
            strip.refreshChain();
            repaint (tubeBayBounds);
        };
        knob.getSlider().onDragStart = activate;
        knob.getSlider().onValueChange = [this, &knob, activate]
        {
            if (knob.getSlider().isMouseOverOrDragging())
                activate();
            else
                repaint (tubeBayBounds);
        };
    };
    wireTubeQuickKnob (tubeDrive, "sat", "sat_on", true);
    wireTubeQuickKnob (tubeAir, "air", "air_on", false);
    wireTubeQuickKnob (tubeDeess, "deess", "deess_on", false);

    for (auto* c : std::initializer_list<juce::Component*> { &tubeDrive, &tubeAir, &tubeDeess })
        addAndMakeVisible (c);

    setWantsKeyboardFocus (true);

    loudness.onReset = [this] { processor.getLoudness().requestReset(); };
    gainLink.setClickingTogglesState (true);
    gainLink.setTooltip (utf8 ("Kh\xc3\xb3" "a ng\xc6\xb0\xe1\xbb\xa3" "c Input v\xc3\xa0 Output \xc4\x91\xe1\xbb\x83 \xc4\x91\xe1\xba\xa9y b\xc3\xa3o ho\xc3\xa0 kh\xc3\xb4ng l\xc3\xa0m to ti\xe1\xba\xbfng"));
    lastInGain = inGain.getSlider().getValue();
    lastOutGain = outGain.getSlider().getValue();
    inGain.getSlider().onValueChange = [this]
    {
        const double v = inGain.getSlider().getValue();
        const double delta = v - lastInGain;
        lastInGain = v;
        if (gainLink.getToggleState() && ! linkingGain && std::abs (delta) > 1e-6)
        {
            linkingGain = true;
            auto& out = outGain.getSlider();
            out.setValue (juce::jlimit (out.getMinimum(), out.getMaximum(), out.getValue() - delta), juce::sendNotificationSync);
            lastOutGain = out.getValue();
            linkingGain = false;
        }
    };
    outGain.getSlider().onValueChange = [this]
    {
        const double v = outGain.getSlider().getValue();
        const double delta = v - lastOutGain;
        lastOutGain = v;
        if (gainLink.getToggleState() && ! linkingGain && std::abs (delta) > 1e-6)
        {
            linkingGain = true;
            auto& in = inGain.getSlider();
            in.setValue (juce::jlimit (in.getMinimum(), in.getMaximum(), in.getValue() - delta), juce::sendNotificationSync);
            lastInGain = in.getValue();
            linkingGain = false;
        }
    };
    for (auto* c : std::initializer_list<juce::Component*> { &inMeter, &outMeter, &loudness, &inGain, &outGain, &gainLink, &levelMatch })
        addAndMakeVisible (c);
    addChildComponent (phase);
    addChildComponent (mono);
    addChildComponent (inputLight);

    // Developer aid (Standalone only): TTMIX_DEV_CHAIN="eq,harmony" opens with that chain,
    // showing the last module. Used to take UI screenshots without a mouse.
    if (p.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    {
        const auto dev = juce::SystemStats::getEnvironmentVariable ("TTMIX_DEV_CHAIN", {});
        if (dev.isNotEmpty())
            p.setChain (TTMixProcessor::parseChain (dev));
    }

    {
        const auto chain = p.getChain();
        const int eqIdx = dsp::moduleIndexForKey ("eq");
        const bool hasEq = eqIdx >= 0 && std::find (chain.begin(), chain.end(), eqIdx) != chain.end();
        selectModule (hasEq ? eqIdx : (chain.empty() ? -1 : chain.front()));
    }
    initLocalTracksIfNeeded();
    updateNavPillVisuals();
    if (p.wrapperType == juce::AudioProcessor::wrapperType_Standalone
        && juce::SystemStats::getEnvironmentVariable ("TTMIX_DEV_OVERVIEW", {}).isNotEmpty())
    {
        overviewButton.setToggleState (true, juce::dontSendNotification);
        showOverview (true);
    }
    if (p.wrapperType == juce::AudioProcessor::wrapperType_Standalone
        && juce::SystemStats::getEnvironmentVariable ("TTMIX_DEV_FREQ", {}).isNotEmpty())
    {
        const auto devRole = juce::SystemStats::getEnvironmentVariable ("TTMIX_DEV_ROLE", {});
        if (devRole.isNotEmpty())
            if (auto* param = p.getApvts().getParameter (ids::role))
                param->setValueNotifyingHost (param->convertTo0to1 ((float) devRole.getIntValue()));
        frequencyButton.setToggleState (true, juce::dontSendNotification);
        showFrequencyMap (true);
    }
    refreshPresetList();
    showRole();
    updateABButtons();
    if (p.wrapperType == juce::AudioProcessor::wrapperType_Standalone
        && juce::SystemStats::getEnvironmentVariable ("TTMIX_DEV_PRESETS", {}).isNotEmpty())
    {
        juce::Component::SafePointer<juce::ComboBox> box (&presetBox);
        juce::Timer::callAfterDelay (1500, [box] { if (box != nullptr) box->showPopup(); });
    }
    if (p.wrapperType == juce::AudioProcessor::wrapperType_Standalone
        && juce::SystemStats::getEnvironmentVariable ("TTMIX_DEV_ROLES", {}).isNotEmpty())
    {
        juce::Component::SafePointer<juce::ComboBox> box (&roleBox);
        juce::Timer::callAfterDelay (1500, [box] { if (box != nullptr) box->showPopup(); });
    }
    if (p.wrapperType == juce::AudioProcessor::wrapperType_Standalone
        && juce::SystemStats::getEnvironmentVariable ("TTMIX_DEV_SORT", {}).isNotEmpty())
        strip.toggleSortMode();

    setResizable (true, true);
    setResizeLimits (1120, 640, 1800, 1150);
    setSize (1280, 720);

    startTimerHz (30);
}

TTMixEditor::~TTMixEditor()
{
    processor.clearUiKeyNotes();
    if (topKeyTarget != nullptr)
        topKeyTarget->removeKeyListener (this);
    removeKeyListener (this);
    stopTimer();
    setLookAndFeel (nullptr);
}

void TTMixEditor::focusLost (FocusChangeType)
{
    // Safety Invariant S3: never leave stuck computer-keyboard MIDI notes when focus leaves the plugin window.
    processor.clearUiKeyNotes();
    if (kbModeOn)
        keyboardBtn.setButtonText (utf8 ("PH\xc3\x8dM C") + juce::String (kbOctave));
}

int TTMixEditor::mapKeyCodeToSemitone (int keyCode) noexcept
{
    const int k = juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) keyCode);
    switch (k)
    {
        // Lower row: base octave - 1 (C..B)
        case 'Z': return 0;
        case 'S': return 1;
        case 'X': return 2;
        case 'D': return 3;
        case 'C': return 4;
        case 'V': return 5;
        case 'G': return 6;
        case 'B': return 7;
        case 'H': return 8;
        case 'N': return 9;
        case 'J': return 10;
        case 'M': return 11;
        // Upper row: base octave (C..E+1)
        case 'Q': return 12;
        case '2': return 13;
        case 'W': return 14;
        case '3': return 15;
        case 'E': return 16;
        case 'R': return 17;
        case '5': return 18;
        case 'T': return 19;
        case '6': return 20;
        case 'Y': return 21;
        case '7': return 22;
        case 'U': return 23;
        case 'I': return 24;
        case '9': return 25;
        case 'O': return 26;
        case '0': return 27;
        case 'P': return 28;
        default:  return -1;
    }
}

void TTMixEditor::setKeyboardMidiMode (bool on)
{
    kbModeOn = on;
    processor.clearUiKeyNotes();
    if (kbModeOn)
    {
        // Auto-enable MIDI target mode on PitchCorrection so pressing keys steers pitch immediately.
        if (auto* pMidi = processor.getApvts().getParameter ("tune_midi"))
            pMidi->setValueNotifyingHost (1.0f);
        keyboardBtn.setButtonText (utf8 ("PH\xc3\x8dM C") + juce::String (kbOctave));
        grabKeyboardFocus();
    }
    else
    {
        keyboardBtn.setButtonText (utf8 ("PH\xc3\x8dM"));
    }
}

void TTMixEditor::syncKeyboardMidiNotes()
{
    if (! kbModeOn || dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr)
    {
        if (processor.getActiveUiKeyNoteCount() > 0)
            processor.clearUiKeyNotes();
        return;
    }

    static constexpr int kPianoKeys[] = {
        'Z', 'S', 'X', 'D', 'C', 'V', 'G', 'B', 'H', 'N', 'J', 'M',
        'Q', '2', 'W', '3', 'E', 'R', '5', 'T', '6', 'Y', '7', 'U', 'I', '9', 'O', '0', 'P'
    };
    const int baseMidi = (kbOctave) * 12; // kbOctave=4 => lower row starts at C3 (48), upper row at C4 (60)
    int lastHeldMidi = -1;
    bool activeMask[128] = {};
    for (int keyCode : kPianoKeys)
    {
        if (juce::KeyPress::isKeyCurrentlyDown (keyCode))
        {
            const int semi = mapKeyCodeToSemitone (keyCode);
            const int midi = baseMidi + semi;
            if (midi >= 0 && midi < 128)
            {
                activeMask[midi] = true;
                lastHeldMidi = midi;
            }
        }
    }
    for (int n = 0; n < 128; ++n)
        processor.setUiKeyNote (n, activeMask[n]);

    if (lastHeldMidi >= 0)
        keyboardBtn.setButtonText (juce::MidiMessage::getMidiNoteName (lastHeldMidi, true, true, 4));
    else
        keyboardBtn.setButtonText (utf8 ("PH\xc3\x8dM C") + juce::String (kbOctave));
}

bool TTMixEditor::keyStateChanged (bool, juce::Component* originatingComponent)
{
    if (! kbModeOn)
        return false;
    if (dynamic_cast<juce::TextEditor*> (originatingComponent) != nullptr)
        return false;
    syncKeyboardMidiNotes();
    return false;
}

void TTMixEditor::parentHierarchyChanged()
{
    if (topKeyTarget != nullptr)
        topKeyTarget->removeKeyListener (this);
    topKeyTarget = getTopLevelComponent();
    if (topKeyTarget != nullptr)
        topKeyTarget->addKeyListener (this);
}

bool TTMixEditor::keyPressed (const juce::KeyPress& key, juce::Component* originatingComponent)
{
    if (kbModeOn && dynamic_cast<juce::TextEditor*> (originatingComponent) == nullptr
        && ! key.getModifiers().isCommandDown() && ! key.getModifiers().isCtrlDown() && ! key.getModifiers().isAltDown())
    {
        const auto ch = key.getTextCharacter();
        if (ch == '[')
        {
            kbOctave = juce::jmax (2, kbOctave - 1);
            processor.clearUiKeyNotes();
            keyboardBtn.setButtonText (utf8 ("PH\xc3\x8dM C") + juce::String (kbOctave));
            return true;
        }
        if (ch == ']')
        {
            kbOctave = juce::jmin (6, kbOctave + 1);
            processor.clearUiKeyNotes();
            keyboardBtn.setButtonText (utf8 ("PH\xc3\x8dM C") + juce::String (kbOctave));
            return true;
        }
        if (mapKeyCodeToSemitone (key.getKeyCode()) >= 0)
        {
            syncKeyboardMidiNotes();
            return true;
        }
    }
    if (key.getKeyCode() == juce::KeyPress::spaceKey)
    {
        if (dynamic_cast<juce::TextEditor*> (originatingComponent) != nullptr)
            return false;
        if (pitchViewOpen)
        {
            zaiDieuPanel.togglePlay();
            return true;
        }
        if (isStandalone && processor.hasStandaloneAudio())
        {
            processor.setStandalonePlaying (! processor.isStandalonePlaying());
            return true;
        }
        return false;
    }
    return false;
}

void TTMixEditor::selectModule (int moduleIndex)
{
    const auto chain = processor.getChain();
    if (std::find (chain.begin(), chain.end(), moduleIndex) == chain.end())
        moduleIndex = chain.empty() ? -1 : chain.front();

    strip.select (moduleIndex);
    emptyHint.setVisible (chain.empty() && ! overview.isVisible());

    if (moduleIndex == selectedModule && panel != nullptr)
        return;

    selectedModule = moduleIndex;
    if (moduleIndex != presetModule)
        refreshPresetList();
    panel = ui::createPanel (processor, moduleIndex);
    if (panel != nullptr)
    {
        addChildComponent (*panel);
        panel->setVisible (! overview.isVisible() && ! frequencyMap.isVisible() && ! pitchViewOpen && ! spaceViewOpen);
        panel->setBounds (panelBounds());
    }
}

// The preset box follows the selected module: its pack comes first (stepped by < and >),
// then the whole-chain presets for the channel's role.
void TTMixEditor::refreshPresetList()
{
    auto& pm = processor.getPresetManager();
    lastRole = processor.getRole();
    lastInstrument = processor.getInstrument();
    presetEntries = pm.getPresets (lastRole, lastInstrument);
    presetModule = selectedModule;
    moduleEntries = presetModule >= 0 ? pm.getModulePresets (presetModule) : juce::Array<PresetManager::Entry>();

    presetBox.clear (juce::dontSendNotification);

    const auto addList = [this] (const juce::Array<PresetManager::Entry>& list, int idBase)
    {
        bool userStarted = false;
        for (int i = 0; i < list.size(); ++i)
        {
            if (! list[i].factory && ! userStarted)
            {
                userStarted = true;
                if (i > 0)
                    presetBox.addSeparator();
            }
            presetBox.addItem (list[i].name, idBase + i);
        }
    };

    if (presetModule >= 0)
    {
        const juce::String name = juce::String::fromUTF8 (dsp::moduleRegistry()[(size_t) presetModule].name);
        presetBox.addSectionHeading ("PRESET " + name.toUpperCase());
        addList (moduleEntries, moduleIdBase);
        presetBox.addSeparator();
    }
    presetBox.addSectionHeading (juce::String::fromUTF8 ("C\xe1\xba\xa2 CHU\xe1\xbb\x96I: ") + (lastRole == (int) Role::Instrument && lastInstrument > 0 ? instrumentNames()[lastInstrument] : roleNames()[lastRole]).toUpperCase());
    addList (presetEntries, chainIdBase);

    // Show the module's current preset; with no module, the chain preset.
    const auto current = presetModule >= 0 ? pm.getModuleCurrentName (presetModule) : pm.getCurrentName();
    const auto& list = presetModule >= 0 ? moduleEntries : presetEntries;
    const int base = presetModule >= 0 ? moduleIdBase : chainIdBase;
    for (int i = 0; i < list.size(); ++i)
        if (list[i].name == current)
            presetBox.setSelectedId (base + i, juce::dontSendNotification);

    if (presetBox.getSelectedId() == 0)
        presetBox.setText (current, juce::dontSendNotification);
}

void TTMixEditor::showRole()
{
    const int role = processor.getRole();
    roleBox.setSelectedId (role == (int) Role::Instrument ? instrumentIdBase + processor.getInstrument() : roleIdBase + role,
                           juce::dontSendNotification);
}

void TTMixEditor::applyRoleBox()
{
    const int id = roleBox.getSelectedId();
    if (id <= 0)
        return;
    const bool isInstrument = id >= instrumentIdBase;
    const int role = isInstrument ? (int) Role::Instrument : id - roleIdBase;
    const int instrument = isInstrument ? id - instrumentIdBase : processor.getInstrument();

    auto& undo = processor.getUndoManager();
    undo.beginNewTransaction ("Change Role & Default Chain");

    auto& apvts = processor.getApvts();
    for (const auto& [paramId, value] : { std::pair<juce::String, int> { ids::role, role }, { ids::instrument, instrument } })
    {
        if (auto* param = apvts.getParameter (paramId))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 ((float) value));
            param->endChangeGesture();
        }
    }

    // Auto-load the verified industry-standard module chain for the chosen role / instrument.
    processor.getPresetManager().loadDefaultForRole (role, instrument);
    shownChainVersion = processor.getChainVersion();
    const auto chain = processor.getChain();
    selectModule (chain.empty() ? -1 : chain.front());
    refreshPresetList();
}

void TTMixEditor::loadPresetById (int id)
{
    auto& pm = processor.getPresetManager();
    if (id >= chainIdBase)
    {
        const int index = id - chainIdBase;
        if (juce::isPositiveAndBelow (index, presetEntries.size()))
            pm.load (presetEntries[index]);
    }
    else
    {
        const int index = id - moduleIdBase;
        if (juce::isPositiveAndBelow (index, moduleEntries.size()))
            pm.loadModulePreset (presetModule, moduleEntries[index]);
    }
    refreshPresetList();
}

void TTMixEditor::stepPreset (int delta)
{
    const bool modulePack = presetModule >= 0;
    const auto& list = modulePack ? moduleEntries : presetEntries;
    const int base = modulePack ? moduleIdBase : chainIdBase;
    if (list.isEmpty())
        return;

    const int selected = presetBox.getSelectedId();
    const int current = (selected >= base && selected < base + list.size()) ? selected - base : -1;
    const int next = current < 0 ? 0 : (current + delta + list.size()) % list.size();
    loadPresetById (base + next);
}

void TTMixEditor::showSavePresetDialog()
{
    auto& pm = processor.getPresetManager();
    const int module = presetModule;
    const bool hasModule = module >= 0;
    const auto moduleName = hasModule ? juce::String::fromUTF8 (dsp::moduleRegistry()[(size_t) module].name) : juce::String();

    auto* dialog = new juce::AlertWindow (juce::String::fromUTF8 ("L\xc6\xb0u preset"), juce::String::fromUTF8 ("T\xc3\xaan preset:"),
                                          juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor ("name", hasModule ? pm.getModuleCurrentName (module) : pm.getCurrentName());
    if (hasModule)
        dialog->addButton (juce::String::fromUTF8 ("L\xc6\xb0u cho ") + moduleName, 2, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton (juce::String::fromUTF8 ("L\xc6\xb0u c\xe1\xba\xa3 chu\xe1\xbb\x97i"), 1, hasModule ? juce::KeyPress() : juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton (juce::String::fromUTF8 ("H\xe1\xbb\xa7y"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<TTMixEditor> safeThis (this);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create ([safeThis, dialog, module] (int result)
    {
        if (safeThis == nullptr || result == 0)
            return;

        auto& presets = safeThis->processor.getPresetManager();
        const auto name = dialog->getTextEditorContents ("name");
        const bool ok = result == 2 ? presets.saveModulePreset (module, name) : presets.saveUserPreset (name);
        if (ok)
            safeThis->refreshPresetList();
        else
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, juce::String::fromUTF8 ("B\xe1\xba\xbfp Anh Trung"),
                                                    juce::String::fromUTF8 ("Kh\xc3\xb4ng l\xc6\xb0u \xc4\x91\xc6\xb0\xe1\xbb\xa3" "c preset. H\xc3\xa3y \xc4\x91\xe1\xba\xb7t t\xc3\xaan cho preset."));
    }), true);
}

void TTMixEditor::showOverview (bool show)
{
    if (show && frequencyMap.isVisible())
    {
        frequencyButton.setToggleState (false, juce::dontSendNotification);
        frequencyMap.setVisible (false);
        frequencyMap.setActive (false);
    }
    if (show && pitchViewOpen)
    {
        pitchButton.setToggleState (false, juce::dontSendNotification);
        pitchViewOpen = false;
        zaiDieuPanel.setVisible (false);
    }
    if (show && spaceViewOpen)
    {
        spaceButton.setToggleState (false, juce::dontSendNotification);
        spaceViewOpen = false;
        spaceStagePanel.setVisible (false);
    }
    overview.setVisible (show);
    setEasyMode (easyMode);
    if (show)
        overview.refresh();
    updateNavPillVisuals();
    repaint();
}

void TTMixEditor::showFrequencyMap (bool show)
{
    if (show && overview.isVisible())
    {
        overviewButton.setToggleState (false, juce::dontSendNotification);
        overview.setVisible (false);
    }
    if (show && pitchViewOpen)
    {
        pitchButton.setToggleState (false, juce::dontSendNotification);
        pitchViewOpen = false;
        zaiDieuPanel.setVisible (false);
    }
    if (show && spaceViewOpen)
    {
        spaceButton.setToggleState (false, juce::dontSendNotification);
        spaceViewOpen = false;
        spaceStagePanel.setVisible (false);
    }
    frequencyMap.setVisible (show);
    frequencyMap.setActive (show);
    setEasyMode (easyMode);
    if (show)
        strip.setVisible (true);
    repaint();
}

void TTMixEditor::showPitchView (bool show)
{
    if (show && overview.isVisible())
    {
        overviewButton.setToggleState (false, juce::dontSendNotification);
        overview.setVisible (false);
    }
    if (show && frequencyMap.isVisible())
    {
        frequencyButton.setToggleState (false, juce::dontSendNotification);
        frequencyMap.setVisible (false);
        frequencyMap.setActive (false);
    }
    if (show && spaceViewOpen)
    {
        spaceButton.setToggleState (false, juce::dontSendNotification);
        spaceViewOpen = false;
        spaceStagePanel.setVisible (false);
    }
    pitchViewOpen = show;
    zaiDieuPanel.setVisible (show);
    setEasyMode (easyMode);
    if (show)
        strip.setVisible (true);
    updateNavPillVisuals();
    repaint();
}

void TTMixEditor::showSpaceView (bool show)
{
    if (show && overview.isVisible())
    {
        overviewButton.setToggleState (false, juce::dontSendNotification);
        overview.setVisible (false);
    }
    if (show && frequencyMap.isVisible())
    {
        frequencyButton.setToggleState (false, juce::dontSendNotification);
        frequencyMap.setVisible (false);
        frequencyMap.setActive (false);
    }
    if (show && pitchViewOpen)
    {
        pitchButton.setToggleState (false, juce::dontSendNotification);
        pitchViewOpen = false;
        zaiDieuPanel.setVisible (false);
    }
    spaceViewOpen = show;
    spaceStagePanel.setVisible (show);
    setEasyMode (easyMode);
    if (show)
        strip.setVisible (true);
    updateNavPillVisuals();
    repaint();
}

void TTMixEditor::updateNavPillVisuals()
{
    const bool inMix = ! overview.isVisible() && ! frequencyMap.isVisible() && ! pitchViewOpen && ! spaceViewOpen;
    const auto activeBg = juce::Colour (0xff133447);
    const auto activeTxt = ui::colours::accent;
    const auto idleBg = juce::Colour (0xff0c131b);
    const auto idleTxt = ui::colours::textDim;

    auto styleBtn = [&] (juce::TextButton& b, bool on) {
        b.setColour (juce::TextButton::buttonColourId, on ? activeBg : idleBg);
        b.setColour (juce::TextButton::buttonOnColourId, activeBg);
        b.setColour (juce::TextButton::textColourOffId, on ? activeTxt : idleTxt);
        b.setColour (juce::TextButton::textColourOnId, activeTxt);
    };
    styleBtn (mixViewBtn, inMix);
    styleBtn (frequencyButton, frequencyMap.isVisible());
    styleBtn (overviewButton, overview.isVisible());
    styleBtn (pitchButton, pitchViewOpen);
    styleBtn (spaceButton, spaceViewOpen);
}

void TTMixEditor::initLocalTracksIfNeeded()
{
    if (! localTracks.empty())
        return;
    LocalTrack t;
    t.role = processor.getRole();
    t.instrument = processor.getInstrument();
    t.colourArgb = processor.getTrackColourArgb();
    t.name = processor.getTrackName().isNotEmpty()
                 ? processor.getTrackName()
                 : (t.role == (int) Role::Instrument && t.instrument > 0
                        ? instrumentNames()[t.instrument]
                        : roleNames()[juce::jlimit (0, 3, t.role)]);
    processor.getStateInformation (t.state);
    localTracks.push_back (std::move (t));
    activeLocalTrack = 0;
}

void TTMixEditor::saveActiveLocalTrack()
{
    initLocalTracksIfNeeded();
    if (! juce::isPositiveAndBelow (activeLocalTrack, (int) localTracks.size()))
        return;
    auto& tr = localTracks[(size_t) activeLocalTrack];
    tr.role = processor.getRole();
    tr.instrument = processor.getInstrument();
    tr.state.reset();
    processor.getStateInformation (tr.state);
}

void TTMixEditor::switchToLocalTrack (int index)
{
    initLocalTracksIfNeeded();
    if (! juce::isPositiveAndBelow (index, (int) localTracks.size()) || index == activeLocalTrack)
        return;
    saveActiveLocalTrack();
    activeLocalTrack = index;
    const auto& tr = localTracks[(size_t) activeLocalTrack];
    if (tr.state.getSize() > 0)
        processor.setStateInformation (tr.state.getData(), (int) tr.state.getSize());
    if (auto* sl = processor.getHubSlot())
    {
        sl->colourArgb.store (tr.colourArgb, std::memory_order_relaxed);
        InstanceHub::get().setName (sl, tr.name);
    }
    showRole();
    refreshPresetList();
    shownChainVersion = processor.getChainVersion();
    const auto chain = processor.getChain();
    selectModule (chain.empty() ? -1 : chain.front());
    chainMixSlider.setValue ((double) juce::roundToInt (processor.getChainMix() * 100.0f), juce::dontSendNotification);
    updateFxToggleVisual();
    updateContextualButtons();
    strip.refreshChain();
    repaint();
}

void TTMixEditor::createLocalTrack (const juce::String& baseName, int role, int instrument, uint32_t colourArgb, bool vocalBack)
{
    saveActiveLocalTrack();
    int dup = 1;
    juce::String uniqueName = baseName;
    auto nameExists = [&] (const juce::String& n) {
        for (const auto& t : localTracks)
            if (t.name.equalsIgnoreCase (n))
                return true;
        return false;
    };
    while (nameExists (uniqueName))
        uniqueName = baseName + " " + juce::String (++dup);

    LocalTrack nt;
    nt.name = uniqueName;
    nt.role = role;
    nt.instrument = instrument;
    nt.colourArgb = colourArgb;
    localTracks.push_back (nt);
    activeLocalTrack = (int) localTracks.size() - 1;

    const int targetBoxId = (role == (int) Role::Instrument && instrument > 0)
                                ? (instrumentIdBase + instrument)
                                : (roleIdBase + juce::jlimit (0, 3, role));
    roleBox.setSelectedId (targetBoxId, juce::dontSendNotification);
    applyRoleBox();
    if (vocalBack)
        processor.getPresetManager().loadDefaultForRole ((int) Role::Vocal, 0);
    if (auto* sl = processor.getHubSlot())
    {
        sl->colourArgb.store (colourArgb, std::memory_order_relaxed);
        InstanceHub::get().setName (sl, uniqueName);
    }
    saveActiveLocalTrack();
    repaint();
}

void TTMixEditor::deleteLocalTrack (int index)
{
    if ((int) localTracks.size() <= 1 || ! juce::isPositiveAndBelow (index, (int) localTracks.size()))
        return;
    const bool deletingActive = (index == activeLocalTrack);
    localTracks.erase (localTracks.begin() + index);
    if (activeLocalTrack >= (int) localTracks.size())
        activeLocalTrack = (int) localTracks.size() - 1;
    else if (! deletingActive && index < activeLocalTrack)
        --activeLocalTrack;

    if (deletingActive)
    {
        const auto& tr = localTracks[(size_t) activeLocalTrack];
        if (tr.state.getSize() > 0)
            processor.setStateInformation (tr.state.getData(), (int) tr.state.getSize());
        if (auto* sl = processor.getHubSlot())
        {
            sl->colourArgb.store (tr.colourArgb, std::memory_order_relaxed);
            InstanceHub::get().setName (sl, tr.name);
        }
        showRole();
        refreshPresetList();
        shownChainVersion = processor.getChainVersion();
        const auto chain = processor.getChain();
        selectModule (chain.empty() ? -1 : chain.front());
        updateFxToggleVisual();
        strip.refreshChain();
    }
    repaint();
}

void TTMixEditor::mouseDown (const juce::MouseEvent& e)
{
    if (showTrackSidebar && trackSidebarBounds.contains (e.getPosition()))
    {
        initLocalTracksIfNeeded();
        const auto ts = trackSidebarBounds.toFloat();
        const float startY = ts.getY() + 28.0f;
        const float maxY = ts.getBottom() - 34.0f;
        const float py = (float) e.getPosition().y;
        if (py >= startY && py < maxY)
        {
            const int rowIdx = (int) ((py - startY) / 28.0f);
            if (juce::isPositiveAndBelow (rowIdx, (int) localTracks.size()))
            {
                if (e.mods.isRightButtonDown())
                {
                    juce::PopupMenu m;
                    m.addItem (1, utf8 ("Nh\xc3\xa2n b\xe1\xba\xa3n track"));
                    m.addItem (2, utf8 ("Xo\xc3\xa1 track"), localTracks.size() > 1);
                    m.showMenuAsync (juce::PopupMenu::Options(), [this, rowIdx] (int r) {
                        if (r == 1 && juce::isPositiveAndBelow (rowIdx, (int) localTracks.size()))
                        {
                            const auto src = localTracks[(size_t) rowIdx];
                            createLocalTrack (src.name, src.role, src.instrument, src.colourArgb);
                        }
                        else if (r == 2)
                        {
                            deleteLocalTrack (rowIdx);
                        }
                    });
                }
                else
                {
                    switchToLocalTrack (rowIdx);
                }
                return;
            }
        }
    }
    juce::AudioProcessorEditor::mouseDown (e);
}

bool TTMixEditor::keyPressed (const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::spaceKey)
    {
        if (dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr)
            return false;
        if (pitchViewOpen)
        {
            zaiDieuPanel.togglePlay();
            return true;
        }
        if (isStandalone && processor.hasStandaloneAudio())
        {
            processor.setStandalonePlaying (! processor.isStandalonePlaying());
            return true;
        }
        return false; // in DAW VST3, let the DAW handle Spacebar transport
    }
    if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0))
    {
        processor.getUndoManager().undo();
        return true;
    }
    if (key == juce::KeyPress ('y', juce::ModifierKeys::commandModifier, 0)
        || key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0))
    {
        processor.getUndoManager().redo();
        return true;
    }
    const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    if (c == 'a')
    {
        processor.selectAB (processor.getActiveAB() == 0 ? 1 : 0);
        updateABButtons();
        refreshPresetList();
        return true;
    }
    if (c == 'b')
    {
        if (auto* p = processor.getApvts().getParameter (ids::bypass))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f);
            p->endChangeGesture();
        }
        return true;
    }
    if (c == 'f')
    {
        frequencyButton.setToggleState (! frequencyButton.getToggleState(), juce::dontSendNotification);
        showFrequencyMap (frequencyButton.getToggleState());
        return true;
    }
    if (c == 'o' && ! kbModeOn)
    {
        overviewButton.setToggleState (! overviewButton.getToggleState(), juce::dontSendNotification);
        showOverview (overviewButton.getToggleState());
        return true;
    }
    if (key.isKeyCode (juce::KeyPress::leftKey))  { stepPreset (-1); return true; }
    if (key.isKeyCode (juce::KeyPress::rightKey)) { stepPreset (1);  return true; }
    return false;
}

void TTMixEditor::updateABButtons()
{
    abA.setToggleState (processor.getActiveAB() == 0, juce::dontSendNotification);
    abB.setToggleState (processor.getActiveAB() == 1, juce::dontSendNotification);
}

void TTMixEditor::timerCallback()
{
    if (kbModeOn)
        syncKeyboardMidiNotes();

    auto& meters = processor.getMeters();
    const float inPk = meters.inPeak.exchange (0.0f);
    const float outPk = meters.outPeak.exchange (0.0f);
    inMeter.setLevel (inPk);
    outMeter.setLevel (outPk);
    lastOutPeakVis = 0.78f * lastOutPeakVis + 0.22f * outPk;
    if (! overview.isVisible() && ! frequencyMap.isVisible() && ! pitchViewOpen && ! spaceViewOpen)
    {
        repaint (miniSpecBounds);
        repaint (tubeBayBounds);
    }

    auto& l = processor.getLoudness();
    loudness.setValues (l.getMomentaryLufs(), l.getShortTermLufs(), l.getIntegratedLufs(), l.getTruePeakDb(), l.getLraLu());

    inputLight.update (meters.inPeakGuide.exchange (0.0f));
    levelMatch.refresh();
    if (unityBtn.getToggleState() != processor.getLevelMatch())
        unityBtn.setToggleState (processor.getLevelMatch(), juce::dontSendNotification);
    updateFxToggleVisual();
    updateTempoReadout();
    if (showTrackSidebar && ! trackSidebarBounds.isEmpty())
        repaint (trackSidebarBounds);
    if (easyMode)
        smartAlertLbl.setText (processor.getSmartAlertSummary(), juce::dontSendNotification);

    if (frequencyMap.isVisible())
        frequencyMap.refresh();
    else if (overview.isVisible())
        overview.refresh();
    else if (panel != nullptr)
        panel->refresh();

    strip.refreshChain();
    if (processor.getChainVersion() != shownChainVersion)
    {
        shownChainVersion = processor.getChainVersion();
        selectModule (selectedModule);
    }

    if (processor.getRole() != lastRole || processor.getInstrument() != lastInstrument)
    {
        refreshPresetList();
        showRole();
        updateContextualButtons();
    }

    // Cross-plugin Key/Scale sync from Bep Anh Trung 2 -> realtime tune module.
    const auto songSync = SharedSync::get().readSong();
    if (songSync.valid && songSync.seq != lastSharedSyncSeq)
    {
        lastSharedSyncSeq = songSync.seq;
        auto& apvts = processor.getApvts();
        if (auto* pKey = apvts.getParameter ("tune_key"))
            pKey->setValueNotifyingHost (pKey->convertTo0to1 ((float) songSync.keyTonic));
        if (auto* pScale = apvts.getParameter ("tune_scale"))
            pScale->setValueNotifyingHost (pScale->convertTo0to1 (songSync.isMinor ? 2.0f : 1.0f));
    }

    auto& undo = processor.getUndoManager();
    undoButton.setEnabled (undo.canUndo());
    redoButton.setEnabled (undo.canRedo());

    // Group parameter changes into one undo step per gesture.
    if (! juce::Desktop::getInstance().getMainMouseSource().isDragging())
        undo.beginNewTransaction();

    if (isStandalone)
    {
        const bool has = processor.hasStandaloneAudio();
        const bool playing = processor.isStandalonePlaying();
        stUnloadBtn.setEnabled (has);
        stPlayBtn.setEnabled (has);
        stExportBtn.setEnabled (has);
        stPlayBtn.setButtonText (playing ? utf8 ("\xe2\x8f\xb8 T\xe1\xba\xa0M D\xe1\xbb\xaaNG") : utf8 ("\xe2\x96\xb6 PH\xc3\x81T"));
        if (has)
        {
            const double prog = processor.getStandaloneProgress();
            if (! stSeeking)
                stSeek.setValue (prog, juce::dontSendNotification);
            const double dur = processor.getStandaloneDurationSec();
            const int curS = (int) (prog * dur);
            const int totS = (int) dur;
            auto fmt = [] (int s) { return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2); };
            stInfoLabel.setText (processor.getStandaloneName() + " " + fmt (curS) + "/" + fmt (totS), juce::dontSendNotification);
        }
        else
        {
            stSeek.setValue (0.0, juce::dontSendNotification);
            stInfoLabel.setText (utf8 ("Ch\xc6\xb0" "a n\xe1\xba\xa1p file"), juce::dontSendNotification);
        }
    }
}

void TTMixEditor::paint (juce::Graphics& g)
{
    using namespace ui;
    const auto full = getLocalBounds().toFloat();
    drawHudBackground (g, full);

    // v5.1 Minimal-Pro Obsidian-Navy chassis & recessed inner plate
    auto shell = full.reduced (4.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff17222d), shell.getX(), shell.getY(),
                                             juce::Colour (0xff090e14), shell.getRight(), shell.getBottom(), false));
    g.fillRoundedRectangle (shell, 12.0f);
    g.setColour (juce::Colour (0xff2b3c4c));
    g.drawRoundedRectangle (shell, 12.0f, 1.2f);

    auto plate = shell.reduced (4.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0f161e), plate.getX(), plate.getY(),
                                             juce::Colour (0xff070b0f), plate.getX(), plate.getBottom(), false));
    g.fillRoundedRectangle (plate, 9.0f);
    g.setColour (juce::Colour (0xff1c2936));
    g.drawRoundedRectangle (plate, 9.0f, 1.0f);

    // 4 machined corner rivets (.rivet)
    const float rv = 8.0f;
    for (auto pt : std::initializer_list<juce::Point<float>> {
             { plate.getX() + 10.0f, plate.getY() + 10.0f },
             { plate.getRight() - 10.0f, plate.getY() + 10.0f },
             { plate.getX() + 10.0f, plate.getBottom() - 10.0f },
             { plate.getRight() - 10.0f, plate.getBottom() - 10.0f } })
    {
        const auto rr = juce::Rectangle<float> (rv, rv).withCentre (pt);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff464c59), rr.getX() + 2.0f, rr.getY() + 2.0f,
                                                 juce::Colour (0xff101318), rr.getRight(), rr.getBottom(), true));
        g.fillEllipse (rr);
        g.setColour (juce::Colours::black);
        g.drawEllipse (rr, 0.9f);
    }

    auto area = getLocalBounds().reduced (10);
    auto header = area.removeFromTop (headerHeight).reduced (4, 5).toFloat();

    // v5.1 Minimal-Pro top header bar
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff17222d), header.getX(), header.getY(),
                                             juce::Colour (0xff0f161e), header.getX(), header.getBottom(), false));
    g.fillRoundedRectangle (header, 8.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (header, 8.0f, 1.0f);

    // Glowing electric cyan jewel LED + SemiBold wordmark
    const auto logo = title.getBounds().toFloat();
    drawJewelLed (g, juce::Rectangle<float> (9.0f, 9.0f).withCentre ({ logo.getX() + 11.0f, logo.getCentreY() }),
                  colours::accent);

    g.setColour (colours::text);
    g.setFont (hudFont (13.5f, true));
    g.drawText (utf8 ("B\xe1\xba\xbeP ANH TRUNG"), logo.withTrimmedLeft (24.0f), juce::Justification::centredLeft);

    // Segmented Nav Pill capsule behind MIX | PHO | TONG | ZAI DIEU | 3D
    if (! navPillBounds.isEmpty())
    {
        const auto np = navPillBounds.toFloat();
        g.setColour (juce::Colour (0xff080d12));
        g.fillRoundedRectangle (np, 6.0f);
        g.setColour (colours::outline);
        g.drawRoundedRectangle (np, 6.0f, 1.0f);
    }

    // Sub-bar Tempo Pill capsule (right-aligned)
    if (! bpmPillBounds.isEmpty())
    {
        const auto bp = bpmPillBounds.toFloat();
        g.setColour (juce::Colour (0xff080d12));
        g.fillRoundedRectangle (bp, 6.0f);
        g.setColour (colours::outline);
        g.drawRoundedRectangle (bp, 6.0f, 1.0f);
    }

    // Right I/O sidebar panels (.bay for IN/OUT + .slab for CÂN ÂM LƯỢNG)
    auto side = area.removeFromRight (sidebarWidth);
    drawHudPanel (g, side.reduced (4, 6).toFloat(), false, 10.0f);

    // Left Track/Bus Sidebar ("DANG MIX") with real interactive multi-track slots + live DAW InstanceHub slots
    if (showTrackSidebar && ! trackSidebarBounds.isEmpty())
    {
        const auto ts = trackSidebarBounds.toFloat();
        drawHudPanel (g, ts, false, 8.0f);
        auto hdr = ts.reduced (8.0f, 6.0f).removeFromTop (16.0f);
        g.setColour (colours::accent);
        g.setFont (hudFont (10.0f, true));
        g.drawText (utf8 ("\xc4\x90" "ANG MIX (") + juce::String ((int) localTracks.size()) + ")", hdr, juce::Justification::centredLeft);

        float y = ts.getY() + 28.0f;
        const float maxY = ts.getBottom() - 34.0f;
        const float peakDb = lastOutPeakVis > 1.0e-4f ? 20.0f * std::log10 (lastOutPeakVis) : -72.0f;

        for (int i = 0; i < (int) localTracks.size() && y + 25.0f <= maxY; ++i)
        {
            const auto& tr = localTracks[(size_t) i];
            const bool isMe = (i == activeLocalTrack);
            const auto row = juce::Rectangle<float> (ts.getX() + 6.0f, y, ts.getWidth() - 12.0f, 24.0f);
            g.setColour (isMe ? colours::accent.withAlpha (0.20f) : juce::Colour (0xff12161d));
            g.fillRoundedRectangle (row, 4.0f);
            g.setColour (juce::Colour (tr.colourArgb));
            g.fillRoundedRectangle (row.withWidth (3.5f).reduced (0.0f, 2.0f), 1.5f);
            if (isMe)
            {
                g.setColour (colours::accent.withAlpha (0.80f));
                g.drawRoundedRectangle (row, 4.0f, 1.0f);
            }
            g.setColour (isMe ? colours::text : colours::textDim);
            g.setFont (hudFont (10.0f, isMe));
            g.drawText (tr.name, row.withTrimmedLeft (8.0f).withTrimmedRight (isMe && peakDb > -60.0f ? 32.0f : 6.0f),
                        juce::Justification::centredLeft, true);
            if (isMe && peakDb > -60.0f)
            {
                g.setColour (peakDb > -1.0f ? colours::hot : colours::accent);
                g.setFont (hudFont (8.5f, true));
                g.drawText (juce::String (peakDb, 0), row.withTrimmedRight (4.0f), juce::Justification::centredRight);
            }
            y += 28.0f;
        }

        // Also show other live DAW instances from InstanceHub if present
        auto& hub = InstanceHub::get();
        const auto* mySlot = processor.getHubSlot();
        bool drewDawSep = false;
        for (int i = 0; i < InstanceHub::maxSlots && y + 25.0f <= maxY; ++i)
        {
            const auto& sl = hub.at (i);
            if (! sl.used.load() || &sl == mySlot)
                continue;
            if (! drewDawSep)
            {
                g.setColour (juce::Colours::white.withAlpha (0.10f));
                g.drawHorizontalLine ((int) y, ts.getX() + 8.0f, ts.getRight() - 8.0f);
                y += 4.0f;
                drewDawSep = true;
            }
            const auto row = juce::Rectangle<float> (ts.getX() + 6.0f, y, ts.getWidth() - 12.0f, 22.0f);
            const auto nm = hub.getName (i);
            const auto label = nm.isNotEmpty() ? nm : roleNames()[juce::jlimit (0, 3, sl.role.load())];
            g.setColour (juce::Colour (0xff0f131a));
            g.fillRoundedRectangle (row, 4.0f);
            g.setColour (juce::Colour (sl.colourArgb.load()));
            g.fillRoundedRectangle (row.withWidth (3.0f).reduced (0.0f, 2.0f), 1.5f);
            g.setColour (colours::textDim);
            g.setFont (hudFont (9.5f, false));
            g.drawText (label, row.withTrimmedLeft (8.0f).withTrimmedRight (6.0f), juce::Justification::centredLeft, true);
            y += 25.0f;
        }
    }

    if (easyMode && ! easyCardBounds.isEmpty() && ! overview.isVisible() && ! frequencyMap.isVisible() && ! pitchViewOpen && ! spaceViewOpen)
    {
        drawHudPanel (g, easyCardBounds.toFloat(), false, 10.0f);
        // 3-Color Status LED Badge on Easy Mode card header
        const float pkDb = lastOutPeakVis > 1.0e-4f ? 20.0f * std::log10 (lastOutPeakVis) : -72.0f;
        const int st = pkDb < -45.0f ? 0 : (pkDb > -0.8f ? 2 : 1);
        const auto ledCol = st == 0 ? juce::Colour (0xff2c3b4a) : (st == 1 ? colours::warn : colours::hot);
        const auto badge = juce::Rectangle<float> ((float) easyCardBounds.getRight() - 280.0f, (float) easyCardBounds.getY() + 20.0f, 98.0f, 22.0f);
        g.setColour (juce::Colour (0xff080d12));
        g.fillRoundedRectangle (badge, 4.0f);
        g.setColour (colours::outline);
        g.drawRoundedRectangle (badge, 4.0f, 1.0f);
        g.setColour (ledCol);
        g.fillEllipse (badge.getX() + 7.0f, badge.getCentreY() - 4.0f, 8.0f, 8.0f);
        g.setFont (hudFont (9.0f, true));
        g.setColour (st == 0 ? colours::textDim : ledCol);
        g.drawText (st == 0 ? utf8 ("CH\xe1\xbb\x9c") : (st == 1 ? utf8 ("V\xc3\x99NG CHU\xe1\xba\xa8N") : utf8 ("QU\xc3\x81 NG\xc6\xaf\xe1\xbb\xa0NG")),
                    badge.withTrimmedLeft (20.0f), juce::Justification::centredLeft);
    }

    if (! ioBayBounds.isEmpty())
    {
        const auto r = ioBayBounds.toFloat();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff101821), r.getX(), r.getY(),
                                                 juce::Colour (0xff0c1218), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (colours::outline);
        g.drawRoundedRectangle (r, 8.0f, 1.0f);
        g.setColour (colours::textDim);
        g.setFont (hudFont (9.5f, true));
        g.drawText ("I / O", r.reduced (8.0f, 5.0f).removeFromTop (14.0f), juce::Justification::centredLeft);
    }

    if (! monCardBounds.isEmpty())
    {
        const auto r = monCardBounds.toFloat();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff101821), r.getX(), r.getY(),
                                                 juce::Colour (0xff0c1218), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (colours::outline);
        g.drawRoundedRectangle (r, 8.0f, 1.0f);
        auto hdr = r.reduced (8.0f, 5.0f).removeFromTop (14.0f);
        g.setColour (colours::textDim);
        g.setFont (hudFont (9.5f, true));
        g.drawText (utf8 ("KI\xe1\xbb\x82M TRA"), hdr, juce::Justification::centredLeft);
        const int mm = processor.getMonitorMode();
        const juce::String modeTxt = mm == 1 ? "SIDE" : (mm == 2 ? utf8 ("\xc4\x90T") : (mm == 3 ? "SUB" : "STEREO"));
        g.setColour (mm > 0 ? colours::warn : colours::textDim);
        g.drawText (modeTxt, hdr, juce::Justification::centredRight);
    }

    // Always-On Full-Width 8-Zone Psychoacoustic Spectrum (zero duplicate LUFS box!)
    const bool showDevice = ! easyMode && ! overview.isVisible() && ! frequencyMap.isVisible() && ! pitchViewOpen && ! spaceViewOpen;
    if (showDevice && ! miniSpecBounds.isEmpty())
    {
        const auto sr = miniSpecBounds.toFloat();
        g.setColour (juce::Colour (0xff090e13));
        g.fillRoundedRectangle (sr, 8.0f);
        g.setColour (colours::outline);
        g.drawRoundedRectangle (sr, 8.0f, 1.0f);

        auto leftZones = sr.reduced (8.0f, 6.0f);
        static const char* zNames[8] = {
            "TR\xe1\xba\xa6M", "\xe1\xba\xa4M", "\xc4\x90\xe1\xbb\xa4" "C", "H\xe1\xbb\x98P",
            "R\xc3\x95 L\xe1\xbb\x9cI", "CH\xc3\x93I", "X\xc3\x8c", "S\xc3\x81NG"
        };
        static const char* zHz[8] = { "30-120", "120-250", "250-500", "500-1k", "1k-2.5k", "2.5k-5k", "5k-9k", "9k-16k" };
        const float zw = leftZones.getWidth() / 8.0f;
        const auto* slot = processor.getHubSlot();
        for (int z = 0; z < 8; ++z)
        {
            auto cell = juce::Rectangle<float> (leftZones.getX() + zw * z, leftZones.getY(), zw - 5.0f, leftZones.getHeight());
            auto barArea = cell.withTrimmedBottom (22.0f);
            g.setColour (juce::Colour (0xff0d151d));
            g.fillRoundedRectangle (barArea, 4.0f);
            g.setColour (z == 3 ? colours::brass.withAlpha (0.55f) : colours::outline);
            g.drawRoundedRectangle (barArea, 4.0f, 0.8f);
            float db = -72.0f;
            if (slot != nullptr)
                db = slot->zoneBands[(size_t) z].load (std::memory_order_relaxed);
            const float hFrac = juce::jlimit (0.08f, 0.96f, (db + 64.0f) / 56.0f);
            auto fill = barArea.removeFromBottom (barArea.getHeight() * hFrac).reduced (1.0f, 1.0f);
            const bool warnHot = (z == 2 || z == 3 || z == 5) && hFrac > 0.72f;
            g.setGradientFill (juce::ColourGradient (
                warnHot ? colours::warn : (z == 3 ? colours::brass : colours::accent), fill.getX(), fill.getY(),
                warnHot ? juce::Colour (0xff9a5a08) : (z == 3 ? juce::Colour (0xff7c5924) : juce::Colour (0xff115e82)), fill.getX(), fill.getBottom(), false));
            g.fillRoundedRectangle (fill, 2.5f);
            g.setColour (colours::text);
            g.setFont (hudFont (8.5f, true));
            g.drawText (utf8 (zNames[z]), cell.withTop (cell.getBottom() - 21.0f).withHeight (11.0f), juce::Justification::centred);
            g.setColour (colours::textDim);
            g.setFont (hudFont (7.5f, false));
            g.drawText (zHz[z], cell.withTop (cell.getBottom() - 10.0f).withHeight (10.0f), juce::Justification::centred);
        }
    }

    // Pinned Bay 2: Minimal-Pro TUBE & AIR Warm Hardware Bay
    if (showDevice && ! tubeBayBounds.isEmpty())
    {
        const auto tb = tubeBayBounds.toFloat();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff171513), tb.getX(), tb.getY(),
                                                 juce::Colour (0xff0d0c0b), tb.getX(), tb.getBottom(), false));
        g.fillRoundedRectangle (tb, 8.0f);
        g.setColour (colours::brass.withAlpha (0.45f));
        g.drawRoundedRectangle (tb, 8.0f, 1.0f);

        if (tubeCollapsed)
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, tb.getCentreX(), tb.getCentreY() + 12.0f));
            g.setColour (colours::brass);
            g.setFont (hudFont (9.5f, true));
            g.drawText ("TUBE & AIR", juce::Rectangle<float> (tb.getCentreX() - 60.0f, tb.getCentreY() + 2.0f, 120.0f, 20.0f), juce::Justification::centred);
        }
        else
        {
            auto topRow = tb.reduced (9.0f, 7.0f).removeFromTop (18.0f);
            g.setColour (colours::brass);
            g.setFont (hudFont (10.5f, true));
            g.drawText ("TUBE & AIR", topRow.withTrimmedRight (24.0f), juce::Justification::centredLeft);

            // Warm glowing vacuum tube window centered neatly below title & above 3 knobs
            const auto glassZone = tb.reduced (10.0f, 8.0f).withTrimmedTop (24.0f).withTrimmedBottom (102.0f);
            const auto glass = glassZone.withSizeKeepingCentre (glassZone.getWidth(), juce::jmin (glassZone.getHeight(), 148.0f));
            g.setGradientFill (juce::ColourGradient (juce::Colour (0x74f59e28), glass.getCentreX(), glass.getCentreY() + 10.0f,
                                                     juce::Colour (0xff090807), glass.getX(), glass.getY(), true));
            g.fillRoundedRectangle (glass, 6.0f);
            g.setColour (colours::brass.withAlpha (0.35f));
            g.drawRoundedRectangle (glass, 6.0f, 1.0f);

            const float satDrv = processor.getApvts().getRawParameterValue ("sat_drive") != nullptr
                                     ? processor.getApvts().getRawParameterValue ("sat_drive")->load() : 0.0f;
            const float glowAlpha = juce::jlimit (0.50f, 0.98f, 0.55f + satDrv / 24.0f + lastOutPeakVis * 0.30f);
            const auto bulb = juce::Rectangle<float> (30.0f, 52.0f).withCentre (glass.getCentre());
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xffffd682).withAlpha (glowAlpha), bulb.getCentreX(), bulb.getY(),
                                                     juce::Colour (0xfff5821e).withAlpha (glowAlpha * 0.72f), bulb.getCentreX(), bulb.getBottom(), false));
            g.fillRoundedRectangle (bulb, 14.0f);
            g.setColour (juce::Colour (0xffffd58a).withAlpha (0.85f));
            g.drawRoundedRectangle (bulb, 14.0f, 1.0f);
        }
    }

    // Minimalist single-line Bus / Sidechain reminder (only shown when relevant)
    {
        std::vector<std::string> keys;
        for (int idx : processor.getChain())
            if (juce::isPositiveAndBelow (idx, numModules()))
                keys.emplace_back (modules()[(size_t) idx].key);

        bool hasVocal = false, hasBus = false;
        auto& hub = InstanceHub::get();
        for (int i = 0; i < InstanceHub::maxSlots; ++i)
        {
            const auto& sl = hub.at (i);
            if (! sl.used.load()) continue;
            const int r = sl.role.load();
            if (r == (int) Role::Vocal) hasVocal = true;
            if (r == (int) Role::Bus)   hasBus = true;
        }
        if (! isStandalone)
        {
            const auto hint = dsp::rules::routingHint (processor.getRole(), processor.getInstrument(), keys, hasVocal, hasBus);
            if (! hint.empty())
            {
                g.setColour (colours::accent.withAlpha (0.85f));
                g.setFont (hudFont (10.5f, true));
                g.drawText (utf8 (hint.c_str()), 18, getHeight() - 22, getWidth() - sidebarWidth - 36, 14, juce::Justification::centredLeft);
            }
        }
    }
}

void TTMixEditor::resized()
{
    auto area = getLocalBounds().reduced (10);

    auto header = area.removeFromTop (headerHeight).reduced (8, 7);
    title.setBounds (header.removeFromLeft (120));
    roleBox.setBounds (header.removeFromLeft (106));
    header.removeFromLeft (4);
    prevPreset.setBounds (header.removeFromLeft (20));
    presetBox.setBounds (header.removeFromLeft (148).reduced (2, 0));
    nextPreset.setBounds (header.removeFromLeft (20));
    header.removeFromLeft (4);
    autoMixBtn.setBounds (header.removeFromLeft (52));
    header.removeFromLeft (4);
    const auto ctxArea = header.removeFromLeft (122);
    autoUnmaskBtn.setBounds (ctxArea.withWidth (70));
    auto masterCtx = ctxArea;
    targetYtBtn.setBounds (masterCtx.removeFromLeft (40).reduced (1, 0));
    targetSpBtn.setBounds (masterCtx.removeFromLeft (40).reduced (1, 0));
    targetClubBtn.setBounds (masterCtx.removeFromLeft (42).reduced (1, 0));
    updateContextualButtons();

    fxPowerBtn.setBounds (header.removeFromRight (64));
    bypass.setBounds (0, 0, 0, 0);
    header.removeFromRight (4);
    fileMenuBtn.setBounds (header.removeFromRight (46));
    header.removeFromRight (4);
    redoButton.setBounds (header.removeFromRight (24));
    header.removeFromRight (2);
    undoButton.setBounds (header.removeFromRight (24));
    header.removeFromRight (4);
    keyboardBtn.setBounds (header.removeFromRight (46));
    header.removeFromRight (4);

    // Unified Segmented Navigation Pill: MIX | PHO | TONG | ZAI DIEU | 3D
    navPillBounds = header.removeFromRight (224);
    {
        auto np = navPillBounds.reduced (2, 1);
        spaceButton.setBounds (np.removeFromRight (30).reduced (1));
        pitchButton.setBounds (np.removeFromRight (64).reduced (1));
        overviewButton.setBounds (np.removeFromRight (46).reduced (1));
        frequencyButton.setBounds (np.removeFromRight (40).reduced (1));
        mixViewBtn.setBounds (np.reduced (1));
    }
    header.removeFromRight (4);
    abB.setBounds (header.removeFromRight (22));
    header.removeFromRight (2);
    abA.setBounds (header.removeFromRight (22));
    if (isStandalone)
        stExportBtn.setBounds (0, 0, 0, 0); // now cleanly inside TEP menu

    // Right I/O Sidebar (v5.1 Minimal-Pro: Meters -> LOUDNESS 2x2 -> I/O + CAN MUC -> KIEM TRA 3x2)
    auto side = area.removeFromRight (sidebarWidth).reduced (10, 8);
    auto meterRow = side.removeFromTop (94);
    inMeter.setBounds (meterRow.removeFromLeft (meterRow.getWidth() / 2));
    outMeter.setBounds (meterRow);
    side.removeFromTop (6);
    loudness.setBounds (side.removeFromTop (118));
    side.removeFromTop (6);
    inputLight.setBounds (0, 0, 0, 0);

    ioBayBounds = side.removeFromTop (142);
    auto ioInner = ioBayBounds.reduced (7, 5);
    auto ioTop = ioInner.removeFromTop (18);
    gainLink.setBounds (ioTop.removeFromRight (46).reduced (0, 1));
    auto ioBottom = ioInner.removeFromBottom (24);
    levelMatch.setBounds (ioBottom.reduced (1, 1));
    ioInner.removeFromBottom (4);
    inGain.setBounds (ioInner.removeFromLeft (ioInner.getWidth() / 2));
    outGain.setBounds (ioInner);
    matchSlabBounds = {};
    side.removeFromTop (6);

    monCardBounds = side.removeFromTop (76);
    auto mc = monCardBounds.reduced (7, 5);
    mc.removeFromTop (16);
    auto mr1 = mc.removeFromTop (24);
    const int mw = mr1.getWidth() / 3;
    phaseBtn.setBounds (mr1.removeFromLeft (mw).reduced (1));
    monoBtn.setBounds (mr1.removeFromLeft (mw).reduced (1));
    monSideBtn.setBounds (mr1.reduced (1));
    mc.removeFromTop (3);
    auto mr2 = mc.removeFromTop (24);
    monPhoneBtn.setBounds (mr2.removeFromLeft (mw).reduced (1));
    monSubBtn.setBounds (mr2.removeFromLeft (mw).reduced (1));
    monRefBtn.setBounds (mr2.reduced (1));
    phase.setBounds (0, 0, 0, 0);
    mono.setBounds (0, 0, 0, 0);

    // Sub-Bar: Left = GON|CHI TIET + TRACKS + 1:1 DONG MUC | Right = Tempo Pill [DAW - 120 BPM + /2 x2 TAP DO]
    {
        auto sb = area.removeFromTop (subBarHeight).reduced (6, 2);
        easyModeBtn.setBounds (sb.removeFromLeft (46).reduced (1));
        detailModeBtn.setBounds (sb.removeFromLeft (62).reduced (1));
        sb.removeFromLeft (4);
        trackColToggleBtn.setBounds (sb.removeFromLeft (58).reduced (1));
        sb.removeFromLeft (4);
        unityBtn.setBounds (sb.removeFromLeft (92).reduced (1));

        bpmPillBounds = sb.removeFromRight (252);
        auto bp = bpmPillBounds.reduced (3, 1);
        tempoModeBtn.setBounds (bp.removeFromLeft (38).reduced (1));
        bpmDownBtn.setBounds (bp.removeFromLeft (20).reduced (1));
        bpmLabel.setBounds (bp.removeFromLeft (56));
        bpmUpBtn.setBounds (bp.removeFromLeft (20).reduced (1));
        bpmHalfBtn.setBounds (bp.removeFromLeft (24).reduced (1));
        bpmDblBtn.setBounds (bp.removeFromLeft (24).reduced (1));
        bpmTapBtn.setBounds (bp.removeFromLeft (34).reduced (1));
        bpmDetectBtn.setBounds (bp.reduced (1));
        allOnOffBtn.setBounds (0, 0, 0, 0);
        chainMixSlider.setBounds (0, 0, 0, 0);
    }

    // Left Track/Bus Sidebar ("DANG MIX" + "+ TRACK")
    if (showTrackSidebar)
    {
        trackSidebarBounds = area.removeFromLeft (trackSidebarWidth).reduced (4, 4);
        addTrackBtn.setBounds (trackSidebarBounds.withTop (trackSidebarBounds.getBottom() - 28).reduced (6, 3));
        addTrackBtn.setVisible (true);
    }
    else
    {
        trackSidebarBounds = {};
        addTrackBtn.setVisible (false);
    }

    // Compact Standalone Audio Bar inside left/center workspace only (zero overlap with sidebar!)
    if (isStandalone)
    {
        auto stBar = area.removeFromTop (28).reduced (6, 2);
        stLoadBtn.setBounds (stBar.removeFromLeft (48).reduced (1));
        stBar.removeFromLeft (2);
        stUnloadBtn.setBounds (stBar.removeFromLeft (24).reduced (1));
        stBar.removeFromLeft (4);
        stPlayBtn.setBounds (stBar.removeFromLeft (72).reduced (1));
        stBar.removeFromLeft (3);
        stLoopBtn.setBounds (stBar.removeFromLeft (44).reduced (1));
        stFxBypassBtn.setBounds (0, 0, 0, 0); // single unified FX ON/OFF button in Header
        stBar.removeFromLeft (6);
        stInfoLabel.setBounds (stBar.removeFromRight (150));
        stBar.removeFromRight (4);
        stSeek.setBounds (stBar);
    }

    // Chain Strip + Always-On 8-Zone Spectrum + Dual Bay Workspace
    strip.setBounds (area.removeFromTop (stripHeight).reduced (6, 2));

    auto work = area.reduced (6, 4);
    miniSpecBounds = work.removeFromTop (60);
    work.removeFromTop (6);

    const int tubeW = tubeCollapsed ? 28 : juce::jlimit (196, 224, (int) (work.getWidth() * 0.28f));
    tubeBayBounds = work.removeFromRight (tubeW);
    work.removeFromRight (8);
    tubeCollapseBtn.setBounds (tubeBayBounds.getRight() - 24, tubeBayBounds.getY() + 5, 19, 19);

    // Position the 3 TUBE & AIR knobs cleanly at the bottom of Bay 2
    if (! tubeCollapsed)
    {
        auto tbKnobs = tubeBayBounds.reduced (6, 6).removeFromBottom (94);
        const int kw = tbKnobs.getWidth() / 3;
        tubeDrive.setBounds (tbKnobs.removeFromLeft (kw).reduced (1));
        tubeAir.setBounds (tbKnobs.removeFromLeft (kw).reduced (1));
        tubeDeess.setBounds (tbKnobs.reduced (1));
    }

    if (panel != nullptr)
        panel->setBounds (panelBounds());
    emptyHint.setBounds (panelBounds());
    easyCardBounds = area.reduced (6, 4);
    {
        auto ec = easyCardBounds.reduced (18, 16);
        auto alertBar = ec.removeFromTop (32);
        easyAutoMixBtn.setBounds (alertBar.removeFromRight (84).reduced (2));
        alertBar.removeFromRight (4);
        smartFixBtn.setBounds (alertBar.removeFromRight (64).reduced (2));
        alertBar.removeFromRight (114); // space for 3-color status badge
        smartAlertLbl.setBounds (alertBar);
        ec.removeFromTop (12);
        const int cw = ec.getWidth() / 3;
        auto placeM = [&] (juce::Slider& s, juce::Label& l, int idx) {
            auto cell = juce::Rectangle<int> (ec.getX() + idx * cw, ec.getY(), cw, juce::jmin (180, ec.getHeight()));
            l.setBounds (cell.removeFromTop (22));
            s.setBounds (cell.withSizeKeepingCentre (juce::jmin (130, cw - 16), juce::jmin (130, cell.getHeight())));
        };
        placeM (macroClarity, macroClarityLbl, 0);
        placeM (macroWarmth, macroWarmthLbl, 1);
        placeM (macroFullness, macroFullnessLbl, 2);
    }
    frequencyMap.setBounds (area.reduced (6));
    zaiDieuPanel.setBounds (area.reduced (6));
    spaceStagePanel.setBounds (area.reduced (6));
    overview.setBounds (getLocalBounds().reduced (10)
                            .withTrimmedTop (headerHeight + subBarHeight + (isStandalone ? 28 : 0))
                            .withTrimmedLeft (showTrackSidebar ? trackSidebarWidth : 0)
                            .withTrimmedRight (sidebarWidth).reduced (6));
}

juce::Rectangle<int> TTMixEditor::panelBounds() const
{
    auto area = getLocalBounds().reduced (10);
    area.removeFromTop (headerHeight + subBarHeight + (isStandalone ? 28 : 0));
    area.removeFromRight (sidebarWidth);
    if (showTrackSidebar)
        area.removeFromLeft (trackSidebarWidth);
    area.removeFromTop (stripHeight);
    auto work = area.reduced (6, 4);
    work.removeFromTop (60 + 6);
    if (! isStandalone)
        work.removeFromBottom (16);
    const int tubeW = tubeCollapsed ? 28 : juce::jlimit (196, 224, (int) (work.getWidth() * 0.28f));
    work.removeFromRight (tubeW + 8);
    return work;
}

void TTMixEditor::setEasyMode (bool easy)
{
    easyMode = easy;
    easyModeBtn.setColour (juce::TextButton::buttonColourId, easy ? juce::Colour (0xff133447) : ui::colours::panel);
    easyModeBtn.setColour (juce::TextButton::textColourOffId, easy ? ui::colours::accent : ui::colours::textDim);
    detailModeBtn.setColour (juce::TextButton::buttonColourId, ! easy ? juce::Colour (0xff133447) : ui::colours::panel);
    detailModeBtn.setColour (juce::TextButton::textColourOffId, ! easy ? ui::colours::accent : ui::colours::textDim);

    const bool modalOpen = overview.isVisible() || frequencyMap.isVisible() || pitchViewOpen || spaceViewOpen;
    const bool showDetail = ! easy && ! modalOpen;
    const bool showEasy = easy && ! modalOpen;

    strip.setVisible (showDetail);
    if (panel != nullptr)
        panel->setVisible (showDetail);
    for (auto* k : std::initializer_list<juce::Component*> { &tubeDrive, &tubeAir, &tubeDeess })
        k->setVisible (showDetail && ! tubeCollapsed);
    tubeCollapseBtn.setVisible (showDetail);
    emptyHint.setVisible (showDetail && processor.getChain().empty());

    for (auto* c : std::initializer_list<juce::Component*> {
             &macroClarity, &macroWarmth, &macroFullness,
             &macroClarityLbl, &macroWarmthLbl, &macroFullnessLbl,
             &smartAlertLbl, &smartFixBtn, &easyAutoMixBtn })
        c->setVisible (showEasy);

    repaint();
}

void TTMixEditor::updateFxToggleVisual()
{
    const bool bypassed = processor.getApvts().getRawParameterValue (ids::bypass)->load() > 0.5f;
    fxPowerBtn.setButtonText (bypassed ? "FX OFF" : "FX ON");
    fxPowerBtn.setColour (juce::TextButton::buttonColourId,
                          bypassed ? juce::Colour (0xff3a1d22) : ui::colours::accent);
    fxPowerBtn.setColour (juce::TextButton::textColourOffId,
                          bypassed ? juce::Colour (0xfff87171) : juce::Colour (0xff0b0d11));
}

void TTMixEditor::updateTempoReadout()
{
    const bool manual = processor.isManualTempoMode();
    tempoModeBtn.setButtonText (manual ? "TAY" : "DAW");
    tempoModeBtn.setColour (juce::TextButton::textColourOffId,
                            manual ? ui::colours::accent : ui::colours::textDim);
    bpmLabel.setText (juce::String (processor.getEffectiveBpm(), 0) + " BPM", juce::dontSendNotification);
}

void TTMixEditor::updateContextualButtons()
{
    const int role = processor.getRole();
    const bool isBeatOrBus = (role == (int) Role::Instrument || role == (int) Role::Bus);
    const bool isMaster = (role == (int) Role::Master);
    autoUnmaskBtn.setVisible (isBeatOrBus);
    if (isBeatOrBus)
        autoUnmaskBtn.setToggleState (processor.readParam ("unmask_on") > 0.5f, juce::dontSendNotification);
    targetYtBtn.setVisible (isMaster);
    targetSpBtn.setVisible (isMaster);
    targetClubBtn.setVisible (isMaster);
}

void TTMixEditor::toggleAutoUnmask()
{
    const int unmaskIdx = dsp::moduleIndexForKey ("unmask");
    if (unmaskIdx < 0)
        return;
    const bool on = autoUnmaskBtn.getToggleState();
    if (on)
    {
        auto chain = processor.getChain();
        if (std::find (chain.begin(), chain.end(), unmaskIdx) == chain.end())
        {
            chain.push_back (unmaskIdx);
            processor.setChain (chain);
        }
    }
    if (auto* p = processor.getApvts().getParameter ("unmask_on"))
        p->setValueNotifyingHost (on ? 1.0f : 0.0f);
    if (on)
    {
        if (auto* pAmt = processor.getApvts().getParameter ("unmask_amount"))
            pAmt->setValueNotifyingHost (pAmt->convertTo0to1 (55.0f));
    }
}

void TTMixEditor::applyMasterTarget (int targetIdx)
{
    const int limIdx = dsp::moduleIndexForKey ("lim");
    if (limIdx >= 0)
    {
        auto chain = processor.getChain();
        if (std::find (chain.begin(), chain.end(), limIdx) == chain.end())
        {
            chain.push_back (limIdx);
            processor.setChain (chain);
        }
    }
    auto& apvts = processor.getApvts();
    auto setVal = [&apvts] (const char* id, float v) {
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (v));
    };
    setVal ("lim_on", 1.0f);
    setVal ("lim_auto", 1.0f);
    if (targetIdx == 0)      { setVal ("lim_ceiling", -1.0f); setVal ("lim_input", 2.0f); }  // YouTube -14 LUFS
    else if (targetIdx == 1) { setVal ("lim_ceiling", -1.0f); setVal ("lim_input", 2.5f); }  // Spotify -14 LUFS
    else if (targetIdx == 3) { setVal ("lim_ceiling", -1.0f); setVal ("lim_input", 3.0f); }  // TikTok -14 LUFS
    else if (targetIdx == 4) { setVal ("lim_ceiling", -0.5f); setVal ("lim_input", 5.5f); }  // CD -9 LUFS
    else                     { setVal ("lim_ceiling", -0.3f); setVal ("lim_input", 7.5f); }  // Club/Rap -8 LUFS
}

void TTMixEditor::showProfileMenu()
{
    juce::PopupMenu m;
    m.addItem (1, utf8 ("Xu\xe1\xba\xa5t H\xe1\xbb\x93 S\xc6\xa1 Preset (.zip)"));
    m.addItem (2, utf8 ("Nh\xe1\xba\xadp H\xe1\xbb\x93 S\xc6\xa1 Preset (.zip)"));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&fileMenuBtn), [this] (int choice) {
        const auto root = PresetManager::userPresetFolder().getParentDirectory();
        if (choice == 1)
        {
            profileChooser = std::make_unique<juce::FileChooser> (utf8 ("Xu\xe1\xba\xa5t H\xe1\xbb\x93 S\xc6\xa1"),
                                                                  juce::File::getSpecialLocation (juce::File::userDesktopDirectory)
                                                                      .getChildFile ("BepAnhTrung_Profile.zip"),
                                                                  "*.zip");
            profileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                [root] (const juce::FileChooser& fc) {
                    auto out = fc.getResult();
                    if (out == juce::File())
                        return;
                    if (! out.hasFileExtension (".zip"))
                        out = out.withFileExtension (".zip");
                    juce::ZipFile::Builder zb;
                    for (const auto& f : root.findChildFiles (juce::File::findFiles, true, "*"))
                        zb.addFile (f, 5, f.getRelativePathFrom (root));
                    out.deleteFile();
                    if (auto s = out.createOutputStream())
                        zb.writeToStream (*s, nullptr);
                });
        }
        else if (choice == 2)
        {
            profileChooser = std::make_unique<juce::FileChooser> (utf8 ("Nh\xe1\xba\xadp H\xe1\xbb\x93 S\xc6\xa1"),
                                                                  juce::File::getSpecialLocation (juce::File::userDesktopDirectory),
                                                                  "*.zip");
            profileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [this, root] (const juce::FileChooser& fc) {
                    const auto in = fc.getResult();
                    if (! in.existsAsFile())
                        return;
                    root.createDirectory();
                    juce::ZipFile zf (in);
                    zf.uncompressTo (root, true);
                    refreshPresetList();
                });
        }
    });
}

void TTMixEditor::loadStandaloneFile()
{
    profileChooser = std::make_unique<juce::FileChooser> (utf8 ("Ch\xe1\xbb\x8dn file Audio"), juce::File(), "*.wav;*.mp3;*.flac;*.aiff;*.ogg");
    profileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fc) {
            const auto f = fc.getResult();
            if (! f.existsAsFile())
                return;
            juce::String name;
            if (processor.loadStandaloneAudio (f, name))
                processor.setStandalonePlaying (true);
        });
}

void TTMixEditor::exportStandaloneMix()
{
    if (! processor.hasStandaloneAudio())
        return;
    const auto defName = processor.getStandaloneName().upToLastOccurrenceOf (".", false, false) + "_MIX.wav";
    profileChooser = std::make_unique<juce::FileChooser> (utf8 ("Xu\xe1\xba\xa5t file WAV \xc4\x91\xc3\xa3 Mix"),
                                                          juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (defName),
                                                          "*.wav");
    profileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fc) {
            const auto out = fc.getResult();
            if (out == juce::File())
                return;
            processor.exportStandaloneMixWav (out);
        });
}
} // namespace ttmix
