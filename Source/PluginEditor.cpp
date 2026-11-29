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
      inGain (p.getApvts(), ids::inGain, "Input"),
      outGain (p.getApvts(), ids::outGain, "Output"),
      phase (p.getApvts(), ids::phaseInvert, utf8 ("\xc4\x90\xe1\xba\xa2O PHA")),
      mono (p.getApvts(), ids::mono, "MONO")
{
    setLookAndFeel (&lookAndFeel);

    title.setInterceptsMouseClicks (false, false);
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
    emptyHint.setText (utf8 ("Chuá»i Äang trá»ng. Báº¥m + Äá» thÃªm module."),
                       juce::dontSendNotification);
    emptyHint.setJustificationType (juce::Justification::centred);
    emptyHint.setColour (juce::Label::textColourId, ui::colours::textDim);
    emptyHint.setFont (ui::hudFont (14.0f));
    addChildComponent (emptyHint);

    loudness.onReset = [this] { processor.getLoudness().requestReset(); };
    for (auto* c : std::initializer_list<juce::Component*> { &inMeter, &outMeter, &loudness, &inGain, &outGain, &phase, &mono })
        addAndMakeVisible (c);

    {
        const auto chain = p.getChain();
        selectModule (chain.empty() ? -1 : chain.front());
    }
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

void TTMixEditor::selectModule (int moduleIndex)
{
    const auto chain = processor.getChain();
    if (std::find (chain.begin(), chain.end(), moduleIndex) == chain.end())
        moduleIndex = chain.empty() ? -1 : chain.front();

    strip.select (moduleIndex);
    emptyHint.setVisible (chain.empty());

    if (moduleIndex == selectedModule && panel != nullptr)
        return;

    selectedModule = moduleIndex;
    panel = ui::createPanel (processor, moduleIndex);
    if (panel != nullptr)
    {
        addAndMakeVisible (*panel);
        panel->setBounds (panelBounds());
    }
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

    processor.getPresetManager().load (presetEntries[index]);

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

    if (panel != nullptr)
        panel->refresh();

    strip.refreshChain();
    if (processor.getChainVersion() != shownChainVersion)
    {
        shownChainVersion = processor.getChainVersion();
        selectModule (selectedModule);
    }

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
    using namespace ui;
    drawHudBackground (g, getLocalBounds().toFloat());

    auto area = getLocalBounds();
    auto header = area.removeFromTop (headerHeight);

    // Header bar with a glowing baseline.
    g.setColour (colours::panel.withAlpha (0.9f));
    g.fillRect (header);
    juce::Path base;
    base.startNewSubPath (0.0f, (float) header.getBottom() - 1.0f);
    base.lineTo ((float) getWidth(), (float) header.getBottom() - 1.0f);
    strokeGlow (g, base, colours::accentDim, 1.0f, 0.2f);

    // Logo: ring mark + wordmark.
    const auto logo = title.getBounds().toFloat();
    const auto ringC = juce::Point<float> (logo.getX() + 16.0f, logo.getCentreY());
    juce::Path ring;
    ring.addCentredArc (ringC.x, ringC.y, 11.0f, 11.0f, 0.0f, 0.4f, juce::MathConstants<float>::twoPi - 0.4f, true);
    strokeGlow (g, ring, colours::accent, 1.6f, 0.35f);
    g.setColour (colours::accent);
    g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (ringC));

    g.setColour (colours::text);
    g.setFont (hudFont (19.0f, true));
    g.drawText ("TT MIX", logo.withTrimmedLeft (34.0f).withTrimmedBottom (12.0f), juce::Justification::bottomLeft);
    g.setColour (colours::textDim);
    g.setFont (hudFont (9.5f));
    g.drawText ("// MIX CORE 0.1", logo.withTrimmedLeft (35.0f).withTrimmedTop (21.0f), juce::Justification::topLeft);

    auto side = area.removeFromRight (sidebarWidth);
    drawHudPanel (g, side.reduced (6, 8).toFloat(), false, 12.0f);

    area.removeFromTop (stripHeight);
    drawHudPanel (g, area.reduced (10).toFloat(), false, 14.0f);
}

void TTMixEditor::resized()
{
    auto area = getLocalBounds();

    auto header = area.removeFromTop (headerHeight).reduced (10, 10);
    title.setBounds (header.removeFromLeft (150));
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

    auto side = area.removeFromRight (sidebarWidth).reduced (16, 18);
    auto meterRow = side.removeFromTop (juce::jmax (150, side.getHeight() / 4));
    inMeter.setBounds (meterRow.removeFromLeft (meterRow.getWidth() / 2));
    outMeter.setBounds (meterRow);
    side.removeFromTop (10);
    loudness.setBounds (side.removeFromTop (juce::jmax (230, side.getHeight() - 162)));
    side.removeFromTop (8);
    auto knobs = side.removeFromTop (92);
    inGain.setBounds (knobs.removeFromLeft (knobs.getWidth() / 2));
    outGain.setBounds (knobs);
    side.removeFromTop (6);
    phase.setBounds (side.removeFromTop (26));
    mono.setBounds (side.removeFromTop (26));

    strip.setBounds (area.removeFromTop (stripHeight).reduced (0, 6));

    if (panel != nullptr)
        panel->setBounds (panelBounds());
    emptyHint.setBounds (panelBounds());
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
