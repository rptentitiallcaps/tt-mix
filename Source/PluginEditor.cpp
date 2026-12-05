#include "PluginEditor.h"

namespace ttmix
{
namespace
{
juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

constexpr int headerHeight = 52;
constexpr int stripHeight = 64;
constexpr int sidebarWidth = 240;
} // namespace

TTMixEditor::TTMixEditor (TTMixProcessor& p)
    : AudioProcessorEditor (p),
      processor (p),
      bypass (p.getApvts(), ids::bypass, "BYPASS"),
      strip (p),
      overview (p),
      frequencyMap (p),
      inGain (p.getApvts(), ids::inGain, "Input"),
      outGain (p.getApvts(), ids::outGain, "Output"),
      phase (p.getApvts(), ids::phaseInvert, utf8 ("\xc4\x90\xe1\xba\xa2O PHA")),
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
    savePreset.setButtonText (utf8 ("L\xc6\xb0u"));
    savePreset.setTooltip (utf8 ("L\xc6\xb0u c\xc3\xa0i \xc4\x91\xe1\xba\xb7t hi\xe1\xbb\x87n t\xe1\xba\xa1i th\xc3\xa0nh preset"));
    savePreset.onClick = [this] { showSavePresetDialog(); };

    abA.setTooltip (utf8 ("So s\xc3\xa1nh hai b\xe1\xba\xa3n c\xc3\xa0i \xc4\x91\xe1\xba\xb7t A v\xc3\xa0 B"));
    abA.onClick = [this] { processor.selectAB (0); updateABButtons(); refreshPresetList(); };
    abB.onClick = [this] { processor.selectAB (1); updateABButtons(); refreshPresetList(); };

    undoButton.setButtonText ("Undo");
    redoButton.setButtonText ("Redo");
    undoButton.onClick = [this] { processor.getUndoManager().undo(); };
    redoButton.onClick = [this] { processor.getUndoManager().redo(); };

    for (auto* c : std::initializer_list<juce::Component*> { &prevPreset, &nextPreset, &savePreset, &abA, &abB,
                                                              &undoButton, &redoButton, &bypass })
        addAndMakeVisible (c);

    strip.onSelect = [this] (int m) { selectModule (m); };
    addAndMakeVisible (strip);
    emptyHint.setText (utf8 ("Chu\xe1\xbb\x97i \xc4\x91" "ang tr\xe1\xbb\x91ng. B\xe1\xba\xa5m + \xc4\x91\xe1\xbb\x83 th\xc3\xaam module."),
                       juce::dontSendNotification);
    emptyHint.setJustificationType (juce::Justification::centred);
    emptyHint.setColour (juce::Label::textColourId, ui::colours::textDim);
    emptyHint.setFont (ui::hudFont (14.0f));
    addChildComponent (emptyHint);
    addChildComponent (overview);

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
    frequencyButton.setButtonText (utf8 ("T\xe1\xba\xa6N S\xe1\xbb\x90"));
    frequencyButton.setClickingTogglesState (true);
    frequencyButton.setTooltip (utf8 ("B\xe1\xba\xa3n \xc4\x91\xe1\xbb\x93 t\xe1\xba\xa7n s\xe1\xbb\x91: v\xc3\xb9ng n\xc3\xa0o \xc4\x91" "ang th\xe1\xbb\xab" "a so v\xe1\xbb\x9bi vai tr\xc3\xb2 c\xe1\xbb\xa7" "a k\xc3\xaanh"));
    frequencyButton.onClick = [this] { showFrequencyMap (frequencyButton.getToggleState()); };
    addAndMakeVisible (frequencyButton);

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
    for (auto* c : std::initializer_list<juce::Component*> { &inMeter, &outMeter, &loudness, &inGain, &outGain, &gainLink,
                                                              &phase, &mono, &inputLight, &levelMatch })
        addAndMakeVisible (c);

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
        selectModule (chain.empty() ? -1 : chain.back());
    }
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
    setResizeLimits (1000, 600, 1800, 1150);
    setSize (1040, 640);

    startTimerHz (30);
}

TTMixEditor::~TTMixEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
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
        panel->setVisible (! overview.isVisible() && ! frequencyMap.isVisible());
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
    overview.setVisible (show);
    strip.setVisible (! show);
    if (panel != nullptr)
        panel->setVisible (! show);
    emptyHint.setVisible (! show && processor.getChain().empty());
    if (show)
        overview.refresh();
}

void TTMixEditor::showFrequencyMap (bool show)
{
    if (show && overview.isVisible())
    {
        overviewButton.setToggleState (false, juce::dontSendNotification);
        overview.setVisible (false);
    }
    frequencyMap.setVisible (show);
    frequencyMap.setActive (show);
    strip.setVisible (true);
    if (panel != nullptr)
        panel->setVisible (! show);
    emptyHint.setVisible (! show && processor.getChain().empty());
}

void TTMixEditor::updateABButtons()
{
    abA.setToggleState (processor.getActiveAB() == 0, juce::dontSendNotification);
    abB.setToggleState (processor.getActiveAB() == 1, juce::dontSendNotification);
}

void TTMixEditor::timerCallback()
{
    auto& meters = processor.getMeters();
    inMeter.setLevel (meters.inPeak.exchange (0.0f));
    outMeter.setLevel (meters.outPeak.exchange (0.0f));

    auto& l = processor.getLoudness();
    loudness.setValues (l.getMomentaryLufs(), l.getShortTermLufs(), l.getIntegratedLufs(), l.getTruePeakDb());

    inputLight.update (meters.inPeakGuide.exchange (0.0f));
    levelMatch.refresh();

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
    }

    auto& undo = processor.getUndoManager();
    undoButton.setEnabled (undo.canUndo());
    redoButton.setEnabled (undo.canRedo());

    // Group parameter changes into one undo step per gesture.
    if (! juce::Desktop::getInstance().getMainMouseSource().isDragging())
        undo.beginNewTransaction();
}

void TTMixEditor::paint (juce::Graphics& g)
{
    using namespace ui;
    drawHudBackground (g, getLocalBounds().toFloat());

    auto area = getLocalBounds();
    auto header = area.removeFromTop (headerHeight).reduced (10, 6).toFloat();

    // Grading Tools raised CNC title bar capsule.
    juce::ColourGradient barGrad (juce::Colour (0xff252a33), header.getX(), header.getY(),
                                  juce::Colour (0xff14171d), header.getX(), header.getBottom(), false);
    g.setGradientFill (barGrad);
    g.fillRoundedRectangle (header, 9.0f);
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.drawRoundedRectangle (header, 9.0f, 1.0f);

    // Glowing emerald jewel LED + SemiBold wordmark.
    const auto logo = title.getBounds().toFloat();
    drawJewelLed (g, juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ logo.getX() + 14.0f, logo.getCentreY() }), colours::good);

    g.setColour (colours::text);
    g.setFont (hudFont (14.0f, true));
    g.drawText (utf8 ("B\xe1\xba\xbeP ANH TRUNG"), logo.withTrimmedLeft (28.0f), juce::Justification::centredLeft);

    auto side = area.removeFromRight (sidebarWidth);
    drawHudPanel (g, side.reduced (6, 8).toFloat(), false, 10.0f);

    area.removeFromTop (stripHeight);
    drawHudPanel (g, area.reduced (10).toFloat(), false, 10.0f);

    // Subtle Grading Tools signature.
    g.setColour (colours::textDim.withAlpha (0.6f));
    g.setFont (hudFont (10.0f));
    g.drawText ("by ENTITI", getWidth() - 90, getHeight() - 18, 76, 14, juce::Justification::centredRight);
}

void TTMixEditor::resized()
{
    auto area = getLocalBounds();

    auto header = area.removeFromTop (headerHeight).reduced (10, 10);
    title.setBounds (header.removeFromLeft (150));
    roleBox.setBounds (header.removeFromLeft (140));
    header.removeFromLeft (8);
    prevPreset.setBounds (header.removeFromLeft (24));
    presetBox.setBounds (header.removeFromLeft (150).reduced (4, 0));
    nextPreset.setBounds (header.removeFromLeft (24));
    header.removeFromLeft (6);
    savePreset.setBounds (header.removeFromLeft (48));

    bypass.setBounds (header.removeFromRight (90));
    header.removeFromRight (10);
    redoButton.setBounds (header.removeFromRight (56));
    header.removeFromRight (4);
    undoButton.setBounds (header.removeFromRight (56));
    header.removeFromRight (14);
    overviewButton.setBounds (header.removeFromRight (86));
    header.removeFromRight (4);
    frequencyButton.setBounds (header.removeFromRight (74));
    header.removeFromRight (10);
    abB.setBounds (header.removeFromRight (32));
    header.removeFromRight (2);
    abA.setBounds (header.removeFromRight (32));

    auto side = area.removeFromRight (sidebarWidth).reduced (16, 18);
    auto meterRow = side.removeFromTop (juce::jmax (120, side.getHeight() / 5));
    inMeter.setBounds (meterRow.removeFromLeft (meterRow.getWidth() / 2));
    outMeter.setBounds (meterRow);
    side.removeFromTop (10);
    loudness.setBounds (side.removeFromTop (juce::jmax (200, side.getHeight() - 214)));
    side.removeFromTop (8);
    auto knobs = side.removeFromTop (92);
    inGain.setBounds (knobs.removeFromLeft (knobs.getWidth() / 2));
    outGain.setBounds (knobs);
    gainLink.setBounds (inGain.getRight() - 22, inGain.getY() + 2, 44, 18);
    side.removeFromTop (4);
    inputLight.setBounds (side.removeFromTop (22));
    side.removeFromTop (4);
    phase.setBounds (side.removeFromTop (26));
    mono.setBounds (side.removeFromTop (26));
    side.removeFromTop (2);
    levelMatch.setBounds (side.removeFromTop (26));

    strip.setBounds (area.removeFromTop (stripHeight).reduced (0, 6));

    if (panel != nullptr)
        panel->setBounds (panelBounds());
    emptyHint.setBounds (panelBounds());
    frequencyMap.setBounds (panelBounds().expanded (8));
    overview.setBounds (getLocalBounds().withTrimmedTop (headerHeight).withTrimmedRight (sidebarWidth).reduced (10));
}

juce::Rectangle<int> TTMixEditor::panelBounds() const
{
    auto area = getLocalBounds();
    area.removeFromTop (headerHeight);
    area.removeFromRight (sidebarWidth);
    area.removeFromTop (stripHeight);
    return area.reduced (18);
}
} // namespace ttmix
