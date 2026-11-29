#include "PluginEditor.h"

namespace ttmix
{
namespace
{
juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

constexpr int headerHeight = 52;
constexpr int stripHeight = 64;
constexpr int sidebarWidth = 220;
} // namespace

TTMixEditor::TTMixEditor (TTMixProcessor& p)
    : AudioProcessorEditor (p),
      processor (p),
      bypass (p.getApvts(), ids::bypass, "Bypass"),
      strip (p),
      eqPanel (p),
      compPanel (p),
      limPanel (p),
      inGain (p.getApvts(), ids::inGain, "Input"),
      outGain (p.getApvts(), ids::outGain, "Output"),
      phase (p.getApvts(), ids::phaseInvert, utf8 ("\xc4\x90\xe1\xba\xa3o pha")),
      mono (p.getApvts(), ids::mono, "Mono")
{
    setLookAndFeel (&lookAndFeel);

    title.setText ("TT MIX", juce::dontSendNotification);
    title.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    title.setColour (juce::Label::textColourId, ui::colours::accent);
    addAndMakeVisible (title);

    roleBox.addItemList (roleNames(), 1);
    roleBox.setTooltip (utf8 ("Vai tr\xc3\xb2 c\xe1\xbb\xa7" "a k\xc3\xaanh n\xc3\xa0y, d\xc3\xb9ng \xc4\x91\xe1\xbb\x83 l\xe1\xbb\x8d" "c preset"));
    roleAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.getApvts(), ids::role, roleBox);
    addAndMakeVisible (roleBox);

    presetBox.setTextWhenNothingSelected ("Preset");
    presetBox.onChange = [this]
    {
        const int index = presetBox.getSelectedItemIndex();
        if (index >= 0)
            loadPresetAt (index);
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
    addChildComponent (eqPanel);
    addChildComponent (compPanel);
    addChildComponent (limPanel);

    loudness.onReset = [this] { processor.getLoudness().requestReset(); };
    for (auto* c : std::initializer_list<juce::Component*> { &inMeter, &outMeter, &loudness, &inGain, &outGain, &phase, &mono })
        addAndMakeVisible (c);

    selectModule (moduleEq);
    refreshPresetList();
    updateABButtons();

    setResizable (true, true);
    setResizeLimits (900, 580, 1800, 1150);
    setSize (1040, 640);

    startTimerHz (30);
}

TTMixEditor::~TTMixEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void TTMixEditor::selectModule (int moduleId)
{
    selectedModule = moduleId;
    strip.select (moduleId);
    eqPanel.setVisible (moduleId == moduleEq);
    compPanel.setVisible (moduleId == moduleComp);
    limPanel.setVisible (moduleId == moduleLimiter);
}

void TTMixEditor::refreshPresetList()
{
    lastRole = processor.getRole();
    presetEntries = processor.getPresetManager().getPresets (lastRole);

    presetBox.clear (juce::dontSendNotification);
    int factoryCount = 0;
    for (const auto& e : presetEntries)
        if (e.factory)
            ++factoryCount;

    for (int i = 0; i < presetEntries.size(); ++i)
    {
        if (i == factoryCount && factoryCount > 0)
            presetBox.addSeparator();
        presetBox.addItem (presetEntries[i].name, i + 1);
    }

    const auto current = processor.getPresetManager().getCurrentName();
    for (int i = 0; i < presetEntries.size(); ++i)
        if (presetEntries[i].name == current)
            presetBox.setSelectedId (i + 1, juce::dontSendNotification);

    if (presetBox.getSelectedId() == 0)
        presetBox.setText (current, juce::dontSendNotification);
}

void TTMixEditor::loadPresetAt (int index)
{
    if (! juce::isPositiveAndBelow (index, presetEntries.size()))
        return;

    if (processor.getPresetManager().load (presetEntries[index]))
        strip.refreshOrder();

    presetBox.setSelectedId (index + 1, juce::dontSendNotification);
}

void TTMixEditor::stepPreset (int delta)
{
    if (presetEntries.isEmpty())
        return;

    const int current = presetBox.getSelectedItemIndex();
    const int next = current < 0 ? 0 : (current + delta + presetEntries.size()) % presetEntries.size();
    loadPresetAt (next);
}

void TTMixEditor::showSavePresetDialog()
{
    auto* dialog = new juce::AlertWindow (utf8 ("L\xc6\xb0u preset"), utf8 ("T\xc3\xaan preset:"),
                                          juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor ("name", processor.getPresetManager().getCurrentName());
    dialog->addButton (utf8 ("L\xc6\xb0u"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton (utf8 ("Hu\xe1\xbb\xb7"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<TTMixEditor> safeThis (this);
    dialog->enterModalState (true, juce::ModalCallbackFunction::create ([safeThis, dialog] (int result)
    {
        if (safeThis == nullptr || result != 1)
            return;

        const auto name = dialog->getTextEditorContents ("name");
        if (safeThis->processor.getPresetManager().saveUserPreset (name))
            safeThis->refreshPresetList();
        else
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "TT Mix",
                                                    juce::String::fromUTF8 ("Kh\xc3\xb4ng l\xc6\xb0u \xc4\x91\xc6\xb0\xe1\xbb\xa3" "c preset."));
    }), true);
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

    if (eqPanel.isVisible())
        eqPanel.refresh();
    if (compPanel.isVisible())
        compPanel.refresh();
    else
        processor.popCompGainReduction();
    if (limPanel.isVisible())
        limPanel.refresh();
    else
        processor.popLimiterGainReduction();

    strip.refreshOrder();

    if (processor.getRole() != lastRole)
        refreshPresetList();

    auto& undo = processor.getUndoManager();
    undoButton.setEnabled (undo.canUndo());
    redoButton.setEnabled (undo.canRedo());

    // Group parameter changes into one undo step per gesture.
    if (! juce::Desktop::getInstance().getMainMouseSource().isDragging())
        undo.beginNewTransaction();
}

void TTMixEditor::paint (juce::Graphics& g)
{
    g.fillAll (ui::colours::background);

    auto area = getLocalBounds();
    auto header = area.removeFromTop (headerHeight);
    g.setColour (ui::colours::panel);
    g.fillRect (header);
    g.setColour (ui::colours::outline);
    g.drawHorizontalLine (header.getBottom() - 1, 0.0f, (float) getWidth());

    auto side = area.removeFromRight (sidebarWidth);
    g.setColour (ui::colours::panel);
    g.fillRect (side);
    g.setColour (ui::colours::outline);
    g.drawVerticalLine (side.getX(), (float) side.getY(), (float) side.getBottom());

    area.removeFromTop (stripHeight);
    g.setColour (ui::colours::panel);
    g.fillRoundedRectangle (area.reduced (10).toFloat(), 8.0f);
}

void TTMixEditor::resized()
{
    auto area = getLocalBounds();

    auto header = area.removeFromTop (headerHeight).reduced (10, 10);
    title.setBounds (header.removeFromLeft (100));
    roleBox.setBounds (header.removeFromLeft (120));
    header.removeFromLeft (16);
    prevPreset.setBounds (header.removeFromLeft (28));
    presetBox.setBounds (header.removeFromLeft (220).reduced (4, 0));
    nextPreset.setBounds (header.removeFromLeft (28));
    header.removeFromLeft (6);
    savePreset.setBounds (header.removeFromLeft (56));

    bypass.setBounds (header.removeFromRight (90));
    header.removeFromRight (10);
    redoButton.setBounds (header.removeFromRight (56));
    header.removeFromRight (4);
    undoButton.setBounds (header.removeFromRight (56));
    header.removeFromRight (14);
    abB.setBounds (header.removeFromRight (32));
    header.removeFromRight (2);
    abA.setBounds (header.removeFromRight (32));

    auto side = area.removeFromRight (sidebarWidth).reduced (12);
    auto meterRow = side.removeFromTop (juce::jmax (180, side.getHeight() / 3));
    inMeter.setBounds (meterRow.removeFromLeft (meterRow.getWidth() / 2));
    outMeter.setBounds (meterRow);
    side.removeFromTop (10);
    loudness.setBounds (side.removeFromTop (170));
    side.removeFromTop (8);
    auto knobs = side.removeFromTop (100);
    inGain.setBounds (knobs.removeFromLeft (knobs.getWidth() / 2));
    outGain.setBounds (knobs);
    side.removeFromTop (6);
    phase.setBounds (side.removeFromTop (26));
    mono.setBounds (side.removeFromTop (26));

    strip.setBounds (area.removeFromTop (stripHeight).reduced (0, 6));

    const auto panelArea = area.reduced (18);
    eqPanel.setBounds (panelArea);
    compPanel.setBounds (panelArea);
    limPanel.setBounds (panelArea);
}
} // namespace ttmix
