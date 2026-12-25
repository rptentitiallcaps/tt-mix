#include "ZaiDieuPanel.h"
#include "PluginProcessor.h"
#include "SharedSync.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace ttmix::ui
{
namespace
{
juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

juce::String midiName (int m)
{
    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int pc = ((m % 12) + 12) % 12;
    return juce::String (names[pc]) + juce::String ((m / 12) - 1);
}

juce::String keyLabelText (int tonic, dsp::VocalPitchEditor::Scale sc)
{
    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const juce::String k (names[((tonic % 12) + 12) % 12]);
    return sc == dsp::VocalPitchEditor::Scale::Major ? (k + utf8 (" TR\xc6\xaf\xe1\xbb\x9eNG"))
                                                     : (k + utf8 (" TH\xe1\xbb\xa8"));
}
} // namespace

ZaiDieuPanel::ZaiDieuPanel (TTMixProcessor& p) : processor (p)
{
    formatManager.registerBasicFormats();

    keyTag.setText (keyLabelText (keyTonic, keyScale), juce::dontSendNotification);
    keyTag.setJustificationType (juce::Justification::centred);
    keyTag.setColour (juce::Label::textColourId, colours::accent);
    keyTag.setFont (hudFont (11.5f, true));
    addAndMakeVisible (keyTag);

    scaleBox.addItemList (juce::StringArray::fromTokens (dsp::scaleChoices, "|", ""), 1);
    scaleBox.setSelectedId ((int) keyScale + 1, juce::dontSendNotification);
    scaleBox.onChange = [this]
    {
        keyScale = (dsp::VocalPitchEditor::Scale) juce::jlimit (0, dsp::numScaleChoices - 1, scaleBox.getSelectedId() - 1);
        keyTag.setText (keyLabelText (keyTonic, keyScale), juce::dontSendNotification);
        updateRelativeKeyBadge();
        repaint();
    };
    addAndMakeVisible (scaleBox);

    relKeyBtn.setColour (juce::TextButton::textColourOffId, colours::brass);
    relKeyBtn.onClick = [this]
    {
        int rk = 0, rs = 0;
        if (dsp::relativeKeyScale (keyTonic, (int) keyScale, rk, rs))
        {
            keyTonic = rk;
            keyScale = (dsp::VocalPitchEditor::Scale) rs;
            scaleBox.setSelectedId (rs + 1, juce::dontSendNotification);
            keyTag.setText (keyLabelText (keyTonic, keyScale), juce::dontSendNotification);
            updateRelativeKeyBadge();
            repaint();
        }
    };
    addAndMakeVisible (relKeyBtn);

    brushBtn.setButtonText (utf8 ("C\xe1\xbb\x8c PH\xe1\xbb\x94"));
    brushBtn.setClickingTogglesState (true);
    brushBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4c1d95));
    brushBtn.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffddd6fe));
    brushBtn.onClick = [this] {
        brushMode = brushBtn.getToggleState();
        brushModeBtn.setVisible (brushMode);
        brushDeltaBtn.setVisible (brushMode);
        brushClearBtn.setVisible (brushMode);
        resized();
        repaint();
    };
    addAndMakeVisible (brushBtn);

    brushModeBtn.setButtonText (utf8 ("GI\xe1\xba\xa2M -18"));
    brushModeBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffc4b5fd));
    brushModeBtn.onClick = [this] {
        brushActionMode = (brushActionMode + 1) % 3;
        brushModeBtn.setButtonText (brushActionMode == 0 ? utf8 ("GI\xe1\xba\xa2M -18")
                                  : (brushActionMode == 1 ? utf8 ("N\xe1\xbb\x98I SUY")
                                                          : utf8 ("T\xc4\x82NG +6")));
    };
    addChildComponent (brushModeBtn);

    brushDeltaBtn.setButtonText (utf8 ("\xce\x94 C\xe1\xbb\x8c"));
    brushDeltaBtn.setColour (juce::TextButton::textColourOffId, colours::warn);
    brushDeltaBtn.onClick = [this]
    {
        if (editor.getNumSamples() <= 0 || editor.getSpectralBrushes().empty())
            return;
        std::vector<float> delta;
        editor.renderSpectralBrushDelta (delta);
        if (! delta.empty())
            processor.startZaiPreview (delta, 0);
    };
    addChildComponent (brushDeltaBtn);

    brushClearBtn.setButtonText (utf8 ("XO\xc3\x81 C\xe1\xbb\x8c"));
    brushClearBtn.onClick = [this] { editor.clearSpectralBrushes(); commitToProcessorIfSynced(); repaint(); };
    addChildComponent (brushClearBtn);
    updateRelativeKeyBadge();

    autoPitchBtn.setButtonText ("AUTO PITCH");
    autoPitchBtn.setColour (juce::TextButton::buttonColourId, colours::accent);
    autoPitchBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff0b0d11));
    autoPitchBtn.onClick = [this] { autoPitchAll(); };
    addAndMakeVisible (autoPitchBtn);

    lockScaleBtn.setButtonText (utf8 ("B\xc3\x81M T\xc3\x94NG"));
    lockScaleBtn.setClickingTogglesState (true);
    lockScaleBtn.setToggleState (true, juce::dontSendNotification);
    lockScaleBtn.onClick = [this] { scaleLocked = lockScaleBtn.getToggleState(); repaint(); };
    addAndMakeVisible (lockScaleBtn);

    gridSnapBtn.setButtonText (utf8 ("C\xc4\x82N NH\xe1\xbb\x8aP"));
    gridSnapBtn.setTooltip (utf8 ("C\xc4\x83n th\xe1\xbb\x9di \xc4\x91i\xe1\xbb\x83m c\xc3\xa1" "c n\xe1\xbb\x91t theo l\xc6\xb0\xe1\xbb\x9bi 1/16 BPM c\xe1\xbb\xa7" "a DAW"));
    gridSnapBtn.onClick = [this]
    {
        if (editor.getBlobs().empty())
            return;
        pushUndo();
        const auto sync = SharedSync::get().readSong();
        const double bpm = (sync.valid && sync.bpm > 40.0) ? sync.bpm : 120.0;
        editor.quantizeTimingToGrid (bpm, 16);
        commitToProcessorIfSynced();
        repaint();
    };
    addAndMakeVisible (gridSnapBtn);

    splitBtn.setButtonText (utf8 ("T\xc3\x81" "CH"));
    splitBtn.onClick = [this] { splitSelected(); };
    addAndMakeVisible (splitBtn);

    joinBtn.setButtonText (utf8 ("N\xe1\xbb\x90I"));
    joinBtn.onClick = [this] { joinSelected(); };
    addAndMakeVisible (joinBtn);

    resetBtn.setButtonText (utf8 ("G\xe1\xbb\x90" "C"));
    resetBtn.onClick = [this] { resetAll(); };
    addAndMakeVisible (resetBtn);

    zoomOutBtn.setButtonText ("-");
    zoomOutBtn.onClick = [this] { zoomTimeline (1.45); };
    addAndMakeVisible (zoomOutBtn);

    zoomInBtn.setButtonText ("+");
    zoomInBtn.onClick = [this] { zoomTimeline (1.0 / 1.45); };
    addAndMakeVisible (zoomInBtn);

    const bool isStandalone = (processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone);
    hostSyncBtn.setButtonText (utf8 ("KH\xe1\xbb\x9aP DAW"));
    hostSyncBtn.setClickingTogglesState (true);
    hostSyncBtn.onClick = [this] { toggleHostSync(); };
    addChildComponent (hostSyncBtn);
    hostSyncBtn.setVisible (! isStandalone);

    toMixBtn.setButtonText (utf8 ("\xe2\x86\x92 MIX"));
    toMixBtn.setColour (juce::TextButton::textColourOffId, colours::accent);
    toMixBtn.onClick = [this] { sendToStandaloneMix(); };
    addChildComponent (toMixBtn);
    toMixBtn.setVisible (isStandalone);

    setWantsKeyboardFocus (true);
    for (auto* b : { &autoPitchBtn, &lockScaleBtn, &gridSnapBtn, &splitBtn, &joinBtn, &resetBtn, &zoomOutBtn, &zoomInBtn,
                     &hostSyncBtn, &toMixBtn, &recBtn, &playBtn, &loadBtn, &unloadBtn, &exportBtn })
        b->setWantsKeyboardFocus (false);

    recBtn.setButtonText (utf8 ("\xe2\x97\x8f THU"));
    recBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xfff87171));
    recBtn.onClick = [this] { toggleRecord(); };
    addAndMakeVisible (recBtn);

    playBtn.setButtonText (utf8 ("\xe2\x96\xb6 NGHE"));
    playBtn.setColour (juce::TextButton::textColourOffId, colours::good);
    playBtn.onClick = [this] { togglePlay(); };
    addAndMakeVisible (playBtn);

    loadBtn.setButtonText (utf8 ("N\xe1\xba\xa0P"));
    loadBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff38bdf8));
    loadBtn.onClick = [this] { loadAudioFile(); };
    addAndMakeVisible (loadBtn);

    unloadBtn.setButtonText (utf8 ("G\xe1\xbb\xa0"));
    unloadBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xfff87171));
    unloadBtn.onClick = [this] { unloadAudioFile(); };
    addAndMakeVisible (unloadBtn);

    exportBtn.setButtonText (utf8 ("XU\xe1\xba\xa4T"));
    exportBtn.setColour (juce::TextButton::buttonColourId, colours::accent);
    exportBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff0b0d11));
    exportBtn.onClick = [this] { exportAudioFile(); };
    addAndMakeVisible (exportBtn);

    guNatBtn.setButtonText (utf8 ("T\xe1\xbb\xb0 NHI\xc3\x8aN"));
    guFirmBtn.setButtonText (utf8 ("CH\xe1\xba\xae" "C N\xe1\xbb\x90T"));
    guRobBtn.setButtonText ("ROBOT");
    for (auto* b : { &guNatBtn, &guFirmBtn, &guRobBtn })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (7701);
        addAndMakeVisible (b);
    }
    guNatBtn.setToggleState (true, juce::dontSendNotification);
    guNatBtn.onClick = [this] { applyGu (0); };
    guFirmBtn.onClick = [this] { applyGu (1); };
    guRobBtn.onClick = [this] { applyGu (2); };

    auto initSl = [this] (juce::Slider& s, juce::Label& l, const char* name, double mn, double mx, double def, const char* suf)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 46, 18);
        s.setRange (mn, mx, suf[0] == ' ' ? 0.5 : 1.0);
        s.setValue (def, juce::dontSendNotification);
        s.setTextValueSuffix (suf);
        s.onValueChange = [this] { syncSlidersToBlobs(); };
        addAndMakeVisible (s);

        l.setText (utf8 (name), juce::dontSendNotification);
        l.setFont (hudFont (10.0f, true));
        l.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (l);
    };
    initSl (slCenter,  lbCenter,  "CHU\xe1\xba\xa8N N\xe1\xbb\x90T", 0.0, 100.0, 70.0, "%");
    initSl (slDrift,   lbDrift,   "TH\xe1\xba\xb2NG H\xc6\xa0I", 0.0, 100.0, 15.0, "%");
    initSl (slVib,     lbVib,     "LUY\xe1\xba\xbeN L\xc3\x81Y",   0.0, 150.0, 100.0, "%");
    initSl (slGain,    lbGain,    "TO / NH\xe1\xbb\x8e",       -12.0, 6.0, 0.0, " dB");
    initSl (slFormant, lbFormant, "FORMANT",                  -12.0, 12.0, 0.0, " st");
    initSl (slTrans,   lbTrans,   "M\xe1\xbb\x80M N\xe1\xbb\x90I", 0.0, 200.0, 100.0, "%");

    auto initMacro = [this] (juce::Slider& s, juce::Label& l, const char* name)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 18);
        s.setRange (0.0, 100.0, 1.0);
        s.setValue (0.0, juce::dontSendNotification);
        s.setTextValueSuffix ("%");
        s.onValueChange = [this] { applyLevelingFromSliders(); };
        addAndMakeVisible (s);
        l.setText (utf8 (name), juce::dontSendNotification);
        l.setFont (hudFont (9.5f, true));
        l.setColour (juce::Label::textColourId, colours::brass);
        addAndMakeVisible (l);
    };
    initMacro (slLiftQuiet, lbLiftQuiet, "N\xc3\x82NG NH\xe1\xbb\x8e");
    initMacro (slTameLoud,  lbTameLoud,  "H\xe1\xba\xa0 TO");
    startTimerHz (20);
}

ZaiDieuPanel::~ZaiDieuPanel()
{
    stopTimer();
    processor.stopZaiPreview();
    if (processor.isZaiCapturing())
        processor.stopZaiCapture();
}

void ZaiDieuPanel::toggleRecord()
{
    if (processor.isZaiCapturing())
    {
        processor.stopZaiCapture();
        recBtn.setButtonText (utf8 ("\xe2\x97\x8f THU"));
    }
    else
    {
        processor.stopZaiPreview();
        playBtn.setButtonText (utf8 ("\xe2\x96\xb6 NGHE"));
        processor.startZaiCapture();
        recBtn.setButtonText (utf8 ("\xe2\x96\xa0 D\xe1\xbb\xaaNG"));
    }
}

void ZaiDieuPanel::togglePlay()
{
    if (processor.isZaiPlaying())
    {
        // Pause: remember current playhead position so next Space/Play resumes cleanly.
        const double sr = std::max (1.0, editor.getSampleRate());
        const double totalSec = (double) editor.getNumSamples() / sr;
        scrubSec = std::clamp ((double) processor.getZaiPlayPos() / sr, 0.0, totalSec);
        processor.stopZaiPreview();
        playBtn.setButtonText (utf8 ("\xe2\x96\xb6 NGHE"));
        repaint();
        return;
    }
    if (editor.getNumSamples() <= 0)
        return;
    std::vector<float> rendered;
    editor.render (rendered);
    if (rendered.empty())
        return;
    const double sr = std::max (1.0, editor.getSampleRate());
    if (scrubSec * sr >= (double) rendered.size() - 64.0)
        scrubSec = 0.0;
    const int startSamp = (int) std::clamp (scrubSec * sr, 0.0, (double) rendered.size() - 1.0);
    processor.startZaiPreview (rendered, startSamp);
    playBtn.setButtonText (utf8 ("\xe2\x8f\xb8 T\xe1\xba\xa0M D\xe1\xbb\xaaNG"));
    repaint();
}

void ZaiDieuPanel::toggleHostSync()
{
    const bool on = hostSyncBtn.getToggleState();
    processor.setZaiHostSync (on);
    processor.setZaiRouteThruChain (true);
    if (on)
        commitToProcessorIfSynced();
}

void ZaiDieuPanel::commitToProcessorIfSynced()
{
    if (! editor.getBlobs().empty())
        processor.setExtraState ("zaiEdits", juce::String (editor.serializeEdits()));
    if (! processor.isZaiHostSync() || editor.getNumSamples() <= 0)
        return;
    std::vector<float> rendered;
    editor.render (rendered);
    if (! rendered.empty())
        processor.commitZaiBuffer (rendered);
}

void ZaiDieuPanel::pushUndo()
{
    if (editor.getBlobs().empty())
        return;
    undoStack.push_back (editor.getBlobs());
    if (undoStack.size() > 32)
        undoStack.erase (undoStack.begin());
    redoStack.clear();
}

void ZaiDieuPanel::undo()
{
    if (undoStack.empty())
        return;
    redoStack.push_back (editor.getBlobs());
    editor.getBlobs() = std::move (undoStack.back());
    undoStack.pop_back();
    selectedBlobIdx = std::min (selectedBlobIdx, (int) editor.getBlobs().size() - 1);
    commitToProcessorIfSynced();
    repaint();
}

void ZaiDieuPanel::redo()
{
    if (redoStack.empty())
        return;
    undoStack.push_back (editor.getBlobs());
    editor.getBlobs() = std::move (redoStack.back());
    redoStack.pop_back();
    selectedBlobIdx = std::min (selectedBlobIdx, (int) editor.getBlobs().size() - 1);
    commitToProcessorIfSynced();
    repaint();
}

void ZaiDieuPanel::splitSelected (int sampleOverride)
{
    if (! juce::isPositiveAndBelow (selectedBlobIdx, (int) editor.getBlobs().size()))
        return;
    const auto& b = editor.getBlobs()[(size_t) selectedBlobIdx];
    const int pos = sampleOverride >= 0 ? sampleOverride : (b.startSample + b.endSample) / 2;
    pushUndo();
    if (editor.splitBlobAt (selectedBlobIdx, pos))
    {
        commitToProcessorIfSynced();
        repaint();
    }
    else if (! undoStack.empty())
        undoStack.pop_back();
}

void ZaiDieuPanel::joinSelected()
{
    if (! juce::isPositiveAndBelow (selectedBlobIdx, (int) editor.getBlobs().size() - 1))
        return;
    pushUndo();
    if (editor.joinBlobs (selectedBlobIdx))
    {
        commitToProcessorIfSynced();
        repaint();
    }
    else if (! undoStack.empty())
        undoStack.pop_back();
}

void ZaiDieuPanel::zoomTimeline (double factor, double anchorSec)
{
    const double sr = std::max (1.0, editor.getSampleRate());
    const double totalSec = editor.getNumSamples() > 0 ? (double) editor.getNumSamples() / sr : 12.0;
    const double maxDur = std::max (12.0, totalSec);
    const double oldDur = viewDurSec;
    const double newDur = std::clamp (oldDur * factor, 0.5, maxDur);
    const double anchor = anchorSec >= 0.0 ? anchorSec : (viewStartSec + oldDur * 0.5);
    const double rel = oldDur > 1.0e-6 ? (anchor - viewStartSec) / oldDur : 0.5;
    viewDurSec = newDur;
    viewStartSec = std::clamp (anchor - rel * newDur, 0.0, std::max (0.0, totalSec - newDur));
    repaint();
}

void ZaiDieuPanel::sendToStandaloneMix()
{
    if (editor.getNumSamples() <= 0)
        return;
    std::vector<float> rendered;
    editor.render (rendered);
    if (! rendered.empty())
    {
        processor.loadStandaloneFromMono (rendered, editor.getSampleRate(), "ZAI DIEU");
        processor.setStandalonePlaying (true);
    }
}

void ZaiDieuPanel::timerCallback()
{
    if (! isVisible())
        return;

    // Auto-sync Song Key/Scale from Bep Anh Trung 2 via lock-free SharedSync.
    const auto sync = SharedSync::get().readSong();
    if (sync.valid && sync.seq != lastSyncSeq)
    {
        lastSyncSeq = sync.seq;
        keyTonic = sync.keyTonic;
        keyScale = sync.isMinor ? dsp::VocalPitchEditor::Scale::Minor : dsp::VocalPitchEditor::Scale::Major;
        keyTag.setText (keyLabelText (keyTonic, keyScale) + utf8 (" \xe2\x98\x85"), juce::dontSendNotification);
        repaint();
    }

    std::vector<float> cap;
    double capSr = 48000.0;
    if (processor.consumeZaiCapture (cap, capSr))
    {
        recBtn.setButtonText (utf8 ("\xe2\x97\x8f THU"));
        editor.analyze (cap.data(), (int) cap.size(), capSr);
        for (auto& b : editor.getBlobs())
            b.targetMidi = b.medianMidi;
        if (lastSyncSeq == 0)
            estimateKey();
        undoStack.clear();
        redoStack.clear();
        selectedBlobIdx = editor.getBlobs().empty() ? -1 : 0;
        viewStartSec = 0.0;
        scrubSec = 0.0;
        commitToProcessorIfSynced();
        repaint();
    }

    const bool hasAudio = editor.getNumSamples() > 0;
    unloadBtn.setEnabled (hasAudio);
    exportBtn.setEnabled (hasAudio);
    toMixBtn.setEnabled (hasAudio);
    playBtn.setEnabled (hasAudio);
    const bool playing = processor.isZaiPlaying();
    playBtn.setButtonText (playing ? utf8 ("\xe2\x8f\xb8 T\xe1\xba\xa0M D\xe1\xbb\xaaNG") : utf8 ("\xe2\x96\xb6 NGHE"));
    if (playing || processor.isZaiHostSync())
        repaint();
}

void ZaiDieuPanel::updateRelativeKeyBadge()
{
    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    int rk = 0, rs = 0;
    if (dsp::relativeKeyScale (keyTonic, (int) keyScale, rk, rs))
    {
        relKeyBtn.setVisible (true);
        relKeyBtn.setButtonText (utf8 ("\xe2\x86\x94 ") + juce::String (names[rk]) + (rs == 1 || rs == 3 ? " Maj" : " Min"));
    }
    else
    {
        relKeyBtn.setVisible (false);
    }
}

void ZaiDieuPanel::applyLevelingFromSliders()
{
    if (editor.getBlobs().empty())
        return;
    editor.applyLevelingMacro ((float) slLiftQuiet.getValue() / 100.0f,
                               (float) slTameLoud.getValue() / 100.0f);
    commitToProcessorIfSynced();
    repaint();
}

bool ZaiDieuPanel::inScale (int midi) const noexcept
{
    return dsp::noteInScale (midi, keyTonic, dsp::scaleMask ((int) keyScale));
}

int ZaiDieuPanel::snapNote (float midi) const noexcept
{
    const int base = (int) std::lround (midi);
    int best = base;
    float bestD = 99.0f;
    for (int d = -6; d <= 6; ++d)
    {
        const int cand = base + d;
        if ((! scaleLocked || inScale (cand)) && std::abs ((float) cand - midi) < bestD)
        {
            bestD = std::abs ((float) cand - midi);
            best = cand;
        }
    }
    return best;
}

void ZaiDieuPanel::estimateKey()
{
    std::array<double, 12> pcW {};
    float lo = 127.0f, hi = 0.0f;
    for (const auto& b : editor.getBlobs())
    {
        pcW[(size_t) (((int) std::lround (b.medianMidi) % 12 + 12) % 12)] += (double) (b.endSample - b.startSample);
        lo = std::min (lo, b.medianMidi);
        hi = std::max (hi, b.medianMidi);
    }
    static constexpr int majM[7] = { 0, 2, 4, 5, 7, 9, 11 };
    static constexpr int minM[7] = { 0, 2, 3, 5, 7, 8, 10 };
    double bestScore = -1.0;
    for (int t = 0; t < 12; ++t)
    {
        double sMaj = 0.0, sMin = 0.0;
        for (int s : majM) sMaj += pcW[(size_t) ((t + s) % 12)];
        for (int s : minM) sMin += pcW[(size_t) ((t + s) % 12)];
        if (sMaj > bestScore) { bestScore = sMaj; keyTonic = t; keyScale = dsp::VocalPitchEditor::Scale::Major; }
        if (sMin > bestScore) { bestScore = sMin; keyTonic = t; keyScale = dsp::VocalPitchEditor::Scale::Minor; }
    }
    keyTag.setText (keyLabelText (keyTonic, keyScale), juce::dontSendNotification);
    if (lo < hi)
    {
        minMidi = std::max (36.0f, std::floor (lo) - 3.0f);
        maxMidi = std::min (88.0f, std::ceil (hi) + 3.0f);
        if (maxMidi - minMidi < 12.0f) { minMidi -= 4.0f; maxMidi += 4.0f; }
    }
}

void ZaiDieuPanel::loadAudioFile()
{
    fileChooser = std::make_unique<juce::FileChooser> (utf8 ("Ch\xe1\xbb\x8dn file Vocal"), juce::File(), "*.wav;*.mp3;*.flac;*.aiff;*.ogg");
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (! f.existsAsFile())
                return;
            std::unique_ptr<juce::AudioFormatReader> r (formatManager.createReaderFor (f));
            if (r == nullptr || r->lengthInSamples <= 0)
                return;
            const int n = (int) std::min<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * 300.0));
            const int ch = std::min (2, std::max (1, (int) r->numChannels));
            juce::AudioBuffer<float> buf (ch, n);
            r->read (&buf, 0, n, 0, true, ch > 1);
            std::vector<float> mono ((size_t) n);
            for (int i = 0; i < n; ++i)
                mono[(size_t) i] = ch > 1 ? 0.5f * (buf.getSample (0, i) + buf.getSample (1, i)) : buf.getSample (0, i);

            editor.analyze (mono.data(), n, r->sampleRate);
            for (auto& b : editor.getBlobs())
                b.targetMidi = b.medianMidi; // start untouched until user hits AUTO PITCH or edits
            const auto prevPath = processor.getExtraState ("zaiSourcePath");
            if (prevPath == f.getFullPathName())
                editor.applySerializedEdits (processor.getExtraState ("zaiEdits").toStdString());
            else
                processor.setExtraState ("zaiSourcePath", f.getFullPathName());
            estimateKey();
            selectedBlobIdx = editor.getBlobs().empty() ? -1 : 0;
            viewStartSec = editor.getBlobs().empty() ? 0.0 : std::max (0.0, (double) editor.getBlobs().front().startSample / editor.getSampleRate() - 0.5);
            repaint();
        });
}

void ZaiDieuPanel::unloadAudioFile()
{
    processor.clearZaiBuffers();
    editor.clear();
    undoStack.clear();
    redoStack.clear();
    selectedBlobIdx = -1;
    draggingBlobIdx = -1;
    viewStartSec = 0.0;
    viewDurSec = 12.0;
    scrubSec = 0.0;
    hostSyncBtn.setToggleState (false, juce::dontSendNotification);
    recBtn.setButtonText (utf8 ("\xe2\x97\x8f THU"));
    playBtn.setButtonText (utf8 ("\xe2\x96\xb6 NGHE"));
    repaint();
}

void ZaiDieuPanel::exportAudioFile()
{
    if (editor.getNumSamples() <= 0)
        return;
    fileChooser = std::make_unique<juce::FileChooser> (utf8 ("Xu\xe1\xba\xa5t Vocal ZAI \xc4\x90I\xe1\xbb\x86U"), juce::File(), "*.wav");
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File())
                return;
            if (! f.hasFileExtension (".wav"))
                f = f.withFileExtension (".wav");
            std::vector<float> rendered;
            editor.render (rendered);
            if (rendered.empty())
                return;
            juce::AudioBuffer<float> outBuf (2, (int) rendered.size());
            for (int c = 0; c < 2; ++c)
                outBuf.copyFrom (c, 0, rendered.data(), (int) rendered.size());
            juce::WavAudioFormat wav;
            f.deleteFile();
            if (auto s = f.createOutputStream())
            {
                std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (s.get(), editor.getSampleRate(), 2, 24, {}, 0));
                if (w != nullptr)
                {
                    s.release();
                    w->writeFromAudioSampleBuffer (outBuf, 0, outBuf.getNumSamples());
                }
            }
        });
}

void ZaiDieuPanel::autoPitchAll()
{
    pushUndo();
    for (auto& b : editor.getBlobs())
    {
        const float snapped = (float) snapNote (b.medianMidi);
        if (std::abs (snapped - b.medianMidi) <= 1.5f)
            b.targetMidi = snapped;
    }
    syncSlidersToBlobs();
    commitToProcessorIfSynced();
}

void ZaiDieuPanel::resetAll()
{
    pushUndo();
    for (auto& b : editor.getBlobs())
    {
        b.targetMidi = b.medianMidi;
        b.gainDb = 0.0f;
        b.formantShift = 0.0f;
        b.transitionScale = 1.0f;
        b.renderStartSample = -1;
        b.renderEndSample = -1;
    }
    slGain.setValue (0.0, juce::dontSendNotification);
    slFormant.setValue (0.0, juce::dontSendNotification);
    slTrans.setValue (100.0, juce::dontSendNotification);
    commitToProcessorIfSynced();
    repaint();
}

void ZaiDieuPanel::applyGu (int g)
{
    if (g == 0) { slCenter.setValue (70.0, juce::dontSendNotification); slDrift.setValue (15.0, juce::dontSendNotification); slVib.setValue (100.0, juce::dontSendNotification); }
    if (g == 1) { slCenter.setValue (90.0, juce::dontSendNotification); slDrift.setValue (40.0, juce::dontSendNotification); slVib.setValue (80.0,  juce::dontSendNotification); }
    if (g == 2) { slCenter.setValue (100.0, juce::dontSendNotification); slDrift.setValue (95.0, juce::dontSendNotification); slVib.setValue (0.0,   juce::dontSendNotification); }
    syncSlidersToBlobs();
}

void ZaiDieuPanel::syncSlidersToBlobs()
{
    const float c = (float) slCenter.getValue() / 100.0f;
    const float d = (float) slDrift.getValue() / 100.0f;
    const float v = (float) slVib.getValue() / 100.0f;
    const float tr = (float) slTrans.getValue() / 100.0f;
    for (auto& b : editor.getBlobs())
    {
        b.pitchCenter = c;
        b.pitchDrift = d;
        b.vibratoScale = v;
        b.transitionScale = tr;
    }
    if (juce::isPositiveAndBelow (selectedBlobIdx, (int) editor.getBlobs().size()))
    {
        editor.getBlobs()[(size_t) selectedBlobIdx].gainDb = (float) slGain.getValue();
        editor.getBlobs()[(size_t) selectedBlobIdx].formantShift = (float) slFormant.getValue();
    }
    repaint();
}

juce::Rectangle<float> ZaiDieuPanel::rollBounds() const noexcept
{
    auto r = getLocalBounds().reduced (10);
    r.removeFromTop (40);
    r.removeFromBottom (66);
    return r.toFloat();
}

float ZaiDieuPanel::xOfTime (double sec, juce::Rectangle<float> r) const noexcept
{
    constexpr float keyW = 46.0f;
    return r.getX() + keyW + (float) ((sec - viewStartSec) / viewDurSec) * (r.getWidth() - keyW - 8.0f);
}

double ZaiDieuPanel::timeOfX (float x, juce::Rectangle<float> r) const noexcept
{
    constexpr float keyW = 46.0f;
    const float w = std::max (1.0f, r.getWidth() - keyW - 8.0f);
    return viewStartSec + (double) ((x - (r.getX() + keyW)) / w) * viewDurSec;
}

float ZaiDieuPanel::yOfMidi (float midi, juce::Rectangle<float> r) const noexcept
{
    constexpr float rulerH = 20.0f;
    const float span = std::max (1.0f, maxMidi - minMidi);
    return r.getY() + rulerH + 10.0f + ((maxMidi - midi) / span) * (r.getHeight() - rulerH - 20.0f);
}

int ZaiDieuPanel::hitTestBlob (juce::Point<float> p) const noexcept
{
    const auto r = rollBounds();
    const double sr = std::max (1.0, editor.getSampleRate());
    const float center = (float) slCenter.getValue() / 100.0f;
    const auto& blobs = editor.getBlobs();
    for (int i = 0; i < (int) blobs.size(); ++i)
    {
        const auto& b = blobs[(size_t) i];
        const int rStart = b.renderStartSample >= 0 ? b.renderStartSample : b.startSample;
        const int rEnd = b.renderEndSample > rStart ? b.renderEndSample : b.endSample;
        const float x0 = xOfTime ((double) rStart / sr, r);
        const float x1 = std::max (x0 + 16.0f, xOfTime ((double) rEnd / sr, r));
        const float eff = b.medianMidi + (b.targetMidi - b.medianMidi) * center;
        const float y = yOfMidi (eff, r);
        if (p.x >= x0 - 4.0f && p.x <= x1 + 4.0f && std::abs (p.y - y) <= 17.0f)
            return i;
    }
    return -1;
}

void ZaiDieuPanel::paint (juce::Graphics& g)
{
    const auto full = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff0c0f15));
    g.fillRoundedRectangle (full, 10.0f);
    g.setColour (colours::brass.withAlpha (0.35f));
    g.drawRoundedRectangle (full, 10.0f, 1.0f);

    g.setColour (colours::accent);
    g.setFont (hudFont (13.5f, true));
    g.drawText (utf8 ("ZAI \xc4\x90I\xe1\xbb\x86U"), 16, 10, 100, 26, juce::Justification::centredLeft);

    const auto r = rollBounds();
    g.setColour (juce::Colour (0xff05070b));
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.drawRoundedRectangle (r, 8.0f, 1.0f);

    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (r.reduced (1.0f).toNearestInt());

    constexpr float keyW = 46.0f;
    constexpr float rulerH = 20.0f;
    const int loI = (int) std::floor (minMidi), hiI = (int) std::ceil (maxMidi);
    const float rowH = (r.getHeight() - rulerH - 20.0f) / std::max (1.0f, maxMidi - minMidi);

    for (int m = loI; m <= hiI; ++m)
    {
        const float y = yOfMidi ((float) m, r);
        const bool ok = ! scaleLocked || inScale (m);
        const int pc = ((m % 12) + 12) % 12;
        const bool isBlack = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;

        g.setColour (ok ? colours::accent.withAlpha (0.045f) : juce::Colours::white.withAlpha (0.008f));
        g.fillRect (r.getX() + keyW, y - rowH * 0.5f, r.getWidth() - keyW, rowH);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawHorizontalLine ((int) y, r.getX() + keyW, r.getRight());

        g.setColour (isBlack ? juce::Colour (0xff12151c) : juce::Colour (0xff232833));
        g.fillRect (r.getX(), y - rowH * 0.5f, keyW - 2.0f, rowH - 1.0f);
        g.setColour (ok ? juce::Colour (0xfffde68a) : juce::Colour (0xff475569));
        g.setFont (hudFont (9.5f, true));
        g.drawText (midiName (m), (int) r.getX(), (int) (y - 6), (int) keyW - 6, 12, juce::Justification::centredRight);
    }

    const auto& blobs = editor.getBlobs();
    const auto& src = editor.getSource();
    const double sr = std::max (1.0, editor.getSampleRate());
    const float center = (float) slCenter.getValue() / 100.0f;

    // Dedicated 20 px time ruler strip along top of Piano Roll (zero clipping).
    {
        g.setColour (juce::Colour (0xff0e121a));
        g.fillRect (r.getX(), r.getY(), r.getWidth(), rulerH);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawHorizontalLine ((int) (r.getY() + rulerH), r.getX(), r.getRight());

        const double stepSec = viewDurSec <= 3.0 ? 0.5 : (viewDurSec <= 10.0 ? 1.0 : (viewDurSec <= 25.0 ? 2.0 : 5.0));
        const double firstTick = std::ceil (viewStartSec / stepSec) * stepSec;
        g.setFont (hudFont (9.5f, true));
        for (double t = firstTick; t <= viewStartSec + viewDurSec; t += stepSec)
        {
            const float tx = xOfTime (t, r);
            if (tx < r.getX() + keyW || tx > r.getRight() - 26.0f)
                continue;
            g.setColour (juce::Colours::white.withAlpha (0.07f));
            g.drawVerticalLine ((int) tx, r.getY() + rulerH, r.getBottom());
            g.setColour (colours::textDim.withAlpha (0.85f));
            const int mm = (int) t / 60;
            const double ss = t - mm * 60;
            const juce::String lbl = stepSec < 1.0 ? juce::String (t, 1) + "s"
                                                   : juce::String (mm) + ":" + juce::String ((int) ss).paddedLeft ('0', 2);
            g.drawText (lbl, (int) tx + 3, (int) r.getY() + 3, 38, 14, juce::Justification::centredLeft);
        }
    }

    // Render Elliptical Spectral Brush strokes (VoiceAssist / SpectraLayers style).
    for (const auto& br : editor.getSpectralBrushes())
    {
        const float x0 = xOfTime (br.startSec, r);
        const float x1 = std::max (x0 + 18.0f, xOfTime (br.endSec, r));
        const float normLo = std::clamp (std::log10 (std::max (100.0f, br.minHz) / 100.0f) / 2.0f, 0.0f, 1.0f);
        const float normHi = std::clamp (std::log10 (std::max (100.0f, br.maxHz) / 100.0f) / 2.0f, 0.0f, 1.0f);
        const float yTop = r.getBottom() - normHi * r.getHeight();
        const float yBot = std::max (yTop + 16.0f, r.getBottom() - normLo * r.getHeight());
        auto el = juce::Rectangle<float> (x0, yTop, x1 - x0, yBot - yTop);
        g.setColour ((br.heal ? colours::accent : juce::Colour (0xffef4444)).withAlpha (0.24f));
        g.fillEllipse (el);
        g.setColour (juce::Colour (0xffa78bfa));
        g.drawEllipse (el, 1.5f);
    }

    // Track peak for clear waveform scaling inside blobs.
    float srcPeak = 0.05f;
    if (! src.empty())
    {
        const size_t stride = std::max<size_t> (1, src.size() / 4096);
        for (size_t i = 0; i < src.size(); i += stride)
            srcPeak = std::max (srcPeak, std::abs (src[i]));
    }

    // Draw smart adaptive Melodyne-style pitch transition S-curves connecting close adjacent blobs.
    for (int i = 0; i + 1 < (int) blobs.size(); ++i)
    {
        const auto& b0 = blobs[(size_t) i];
        const auto& b1 = blobs[(size_t) (i + 1)];
        const double gapSec = (double) (b1.startSample - b0.endSample) / sr;
        if (gapSec > 0.075)
            continue;
        const double tEnd0 = (double) b0.endSample / sr;
        const double tStart1 = (double) b1.startSample / sr;
        if (tStart1 < viewStartSec || tEnd0 > viewStartSec + viewDurSec)
            continue;

        const float eff0 = b0.medianMidi + (b0.targetMidi - b0.medianMidi) * center;
        const float eff1 = b1.medianMidi + (b1.targetMidi - b1.medianMidi) * center;
        const float y0 = yOfMidi (eff0, r);
        const float y1 = yOfMidi (eff1, r);
        const float px0 = std::max (xOfTime ((double) b0.startSample / sr, r) + 16.0f, xOfTime (tEnd0, r));
        const float px1 = xOfTime (tStart1, r);
        const float midX = 0.5f * (px0 + px1);
        const float span = std::max (8.0f, std::abs (px1 - px0) * 0.5f + 10.0f);

        juce::Path curve;
        curve.startNewSubPath (px0 - 6.0f, y0);
        curve.cubicTo (midX + span * 0.15f, y0, midX - span * 0.15f, y1, px1 + 6.0f, y1);
        g.setColour (colours::accent.withAlpha (0.85f));
        g.strokePath (curve, juce::PathStrokeType (2.0f));
    }

    for (int i = 0; i < (int) blobs.size(); ++i)
    {
        const auto& b = blobs[(size_t) i];
        const int rStart = b.renderStartSample >= 0 ? b.renderStartSample : b.startSample;
        const int rEnd = b.renderEndSample > rStart ? b.renderEndSample : b.endSample;
        const double t0 = (double) rStart / sr;
        const double t1 = (double) rEnd / sr;
        if (t1 < viewStartSec || t0 > viewStartSec + viewDurSec)
            continue;

        const float x0 = xOfTime (t0, r);
        const float x1 = std::max (x0 + 16.0f, xOfTime (t1, r));
        const float eff = b.medianMidi + (b.targetMidi - b.medianMidi) * center;
        const float yEff = yOfMidi (eff, r);
        const float err = std::abs (eff - (float) snapNote (eff));
        const auto col = err < 0.15f ? colours::good : (err < 0.35f ? colours::accent : juce::Colour (0xffef4444));
        const bool sel = (i == selectedBlobIdx);

        const auto box = juce::Rectangle<float> (x0, yEff - 16.0f, x1 - x0, 32.0f);
        g.setColour (col.withAlpha (sel ? 0.38f : 0.22f));
        g.fillRoundedRectangle (box, 7.0f);

        // Draw real audio waveform envelope inside each Melodyne blob!
        if (! src.empty() && b.endSample > b.startSample)
        {
            const int bw = std::max (2, (int) (x1 - x0) - 6);
            const int nBlobSamp = b.endSample - b.startSample;
            g.setColour (col.withAlpha (sel ? 0.92f : 0.76f));
            for (int px = 0; px < bw; px += 2)
            {
                const int sA = b.startSample + (int) ((int64_t) px * nBlobSamp / bw);
                const int sB = std::min ((int) src.size(), b.startSample + (int) ((int64_t) (px + 2) * nBlobSamp / bw) + 1);
                float pk = 0.0f;
                const int step = std::max (1, (sB - sA) / 16);
                for (int s = std::max (0, sA); s < sB; s += step)
                    pk = std::max (pk, std::abs (src[(size_t) s]));
                const float hAmp = std::clamp (pk / srcPeak, 0.08f, 1.0f) * 13.5f;
                const float wx = x0 + 3.0f + (float) px;
                g.drawVerticalLine ((int) wx, yEff - hAmp, yEff + hAmp);
            }
        }

        // Draw fine continuous Pitch Curve inside each Melodyne blob (shows real vibrato / luyen lay!)
        const auto& frames = editor.getFrames();
        if (! frames.empty() && b.lastFrame > b.firstFrame)
        {
            const float shift = (b.targetMidi - b.medianMidi) * center;
            const float vibScale = std::clamp (b.vibratoScale, 0.0f, 2.0f) * (1.0f - 0.5f * b.pitchDrift);
            juce::Path pitchLine;
            bool started = false;
            const int fStart = std::max (0, b.firstFrame);
            const int fEnd = std::min ((int) frames.size() - 1, b.lastFrame);
            for (int fi = fStart; fi <= fEnd; ++fi)
            {
                const auto& fr = frames[(size_t) fi];
                if (! fr.voiced)
                    continue;
                const double u = (b.endSample > b.startSample)
                               ? std::clamp ((double) (fr.sampleCenter - b.startSample) / (double) (b.endSample - b.startSample), 0.0, 1.0)
                               : 0.0;
                const float fx = x0 + (float) u * (x1 - x0);
                const float curMidi = b.medianMidi + shift + (fr.midiNote - b.medianMidi) * vibScale;
                const float fy = std::clamp (yOfMidi (curMidi, r), yEff - 14.0f, yEff + 14.0f);
                if (! started) { pitchLine.startNewSubPath (fx, fy); started = true; }
                else           { pitchLine.lineTo (fx, fy); }
            }
            if (started)
            {
                g.setColour (juce::Colour (0xfffef08a).withAlpha (sel ? 0.98f : 0.80f));
                g.strokePath (pitchLine, juce::PathStrokeType (1.5f));
            }
        }

        g.setColour (sel ? juce::Colours::white : col);
        g.drawRoundedRectangle (box, 7.0f, sel ? 2.0f : 1.3f);
    }

    // Top-right legend badges (Loi Cao Do | Am Xi / Hoi) matching v6 preview
    {
        auto legR = juce::Rectangle<float> (r.getRight() - 252.0f, r.getY() + 6.0f, 246.0f, 18.0f);
        auto b1 = legR.removeFromLeft (98.0f);
        g.setColour (juce::Colour (0xd80a131c));
        g.fillRoundedRectangle (b1, 4.0f);
        g.setColour (colours::accent.withAlpha (0.75f));
        g.drawRoundedRectangle (b1, 4.0f, 1.0f);
        g.setFont (hudFont (8.5f, true));
        g.drawText (utf8 ("\xe2\x96\xa0 L\xc3\x95I CAO \xc4\x90\xe1\xbb\x98"), b1, juce::Justification::centred);

        legR.removeFromLeft (6.0f);
        g.setColour (juce::Colour (0xd80a131c));
        g.fillRoundedRectangle (legR, 4.0f);
        g.setColour (colours::warn.withAlpha (0.75f));
        g.drawRoundedRectangle (legR, 4.0f, 1.0f);
        g.drawText (utf8 ("\xe2\x96\xa8 \xc3\x82M X\xc3\x8c / H\xc6\xa0I (GI\xe1\xbb\xae)"), legR, juce::Justification::centred);
    }

    // Scrub cursor & live playhead line
    if (editor.getNumSamples() > 0)
    {
        if (scrubSec >= viewStartSec && scrubSec <= viewStartSec + viewDurSec)
        {
            const float sx = xOfTime (scrubSec, r);
            g.setColour (colours::accent.withAlpha (0.55f));
            g.drawVerticalLine ((int) sx, r.getY(), r.getBottom());
        }
        if (processor.isZaiPlaying() || processor.isZaiHostSync())
        {
            const double playSec = (double) processor.getZaiPlayPos() / sr;
            if (playSec >= viewStartSec && playSec <= viewStartSec + viewDurSec)
            {
                const float px = xOfTime (playSec, r);
                g.setColour (colours::good);
                g.drawVerticalLine ((int) px, r.getY(), r.getBottom());
            }
        }
    }
}

void ZaiDieuPanel::resized()
{
    auto top = getLocalBounds().reduced (10, 8).removeFromTop (28);
    top.removeFromLeft (74);
    keyTag.setBounds (top.removeFromLeft (56).reduced (1));
    top.removeFromLeft (2);
    scaleBox.setBounds (top.removeFromLeft (106).reduced (1));
    top.removeFromLeft (2);
    if (relKeyBtn.isVisible())
    {
        relKeyBtn.setBounds (top.removeFromLeft (56).reduced (1));
        top.removeFromLeft (2);
    }
    autoPitchBtn.setBounds (top.removeFromLeft (72).reduced (1));
    top.removeFromLeft (2);
    lockScaleBtn.setBounds (top.removeFromLeft (58).reduced (1));
    top.removeFromLeft (2);
    gridSnapBtn.setBounds (top.removeFromLeft (56).reduced (1));
    top.removeFromLeft (2);
    brushBtn.setBounds (top.removeFromLeft (56).reduced (1));
    if (brushMode)
    {
        top.removeFromLeft (2);
        brushModeBtn.setBounds (top.removeFromLeft (64).reduced (1));
        brushDeltaBtn.setBounds (top.removeFromLeft (40).reduced (1));
        brushClearBtn.setBounds (top.removeFromLeft (48).reduced (1));
    }
    top.removeFromLeft (2);
    splitBtn.setBounds (top.removeFromLeft (38).reduced (1));
    joinBtn.setBounds (top.removeFromLeft (34).reduced (1));
    resetBtn.setBounds (top.removeFromLeft (34).reduced (1));
    zoomOutBtn.setBounds (top.removeFromLeft (22).reduced (1));
    zoomInBtn.setBounds (top.removeFromLeft (22).reduced (1));

    exportBtn.setBounds (top.removeFromRight (52).reduced (1));
    top.removeFromRight (2);
    unloadBtn.setBounds (top.removeFromRight (40).reduced (1));
    top.removeFromRight (2);
    loadBtn.setBounds (top.removeFromRight (46).reduced (1));
    top.removeFromRight (3);
    if (toMixBtn.isVisible())
    {
        toMixBtn.setBounds (top.removeFromRight (52).reduced (1));
        top.removeFromRight (3);
    }
    if (hostSyncBtn.isVisible())
    {
        hostSyncBtn.setBounds (top.removeFromRight (72).reduced (1));
        top.removeFromRight (3);
    }
    playBtn.setBounds (top.removeFromRight (74).reduced (1));
    top.removeFromRight (2);
    recBtn.setBounds (top.removeFromRight (56).reduced (1));

    auto bot = getLocalBounds().reduced (10, 8).removeFromBottom (54);
    auto guArea = bot.removeFromLeft (186).reduced (2, 12);
    const int gw = guArea.getWidth() / 3;
    guNatBtn.setBounds (guArea.removeFromLeft (gw).reduced (1));
    guFirmBtn.setBounds (guArea.removeFromLeft (gw).reduced (1));
    guRobBtn.setBounds (guArea.reduced (1));

    bot.removeFromLeft (4);
    const int sw = bot.getWidth() / 8;
    auto placeSl = [&] (juce::Slider& s, juce::Label& l)
    {
        auto cell = bot.removeFromLeft (sw).reduced (2, 2);
        l.setBounds (cell.removeFromTop (14));
        s.setBounds (cell);
    };
    placeSl (slCenter,    lbCenter);
    placeSl (slDrift,     lbDrift);
    placeSl (slVib,       lbVib);
    placeSl (slGain,      lbGain);
    placeSl (slFormant,   lbFormant);
    placeSl (slTrans,     lbTrans);
    placeSl (slLiftQuiet, lbLiftQuiet);
    placeSl (slTameLoud,  lbTameLoud);
}

void ZaiDieuPanel::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const auto r = rollBounds();
    if (brushMode && r.contains (e.position) && editor.getNumSamples() > 0)
    {
        // Elliptical Spectral Brush stroke centered at click position (120 ms x 240 Hz, -18 dB).
        const double tSec = std::max (0.0, timeOfX (e.position.x, r));
        const float normY = std::clamp ((r.getBottom() - e.position.y) / std::max (1.0f, r.getHeight()), 0.0f, 1.0f);
        const float fc = 100.0f * std::pow (100.0f, normY); // 100 Hz .. 10 kHz log mapping
        dsp::SpectralBrushStroke st;
        st.startSec = (float) std::max (0.0, tSec - 0.06);
        st.endSec = (float) (tSec + 0.06);
        st.minHz = std::max (60.0f, fc * 0.78f);
        st.maxHz = std::min (16000.0f, fc * 1.28f);
        st.gainDb = (brushActionMode == 2) ? 6.0f : -18.0f;
        st.heal = (brushActionMode == 1) || e.mods.isShiftDown();
        editor.addSpectralBrush (st);
        commitToProcessorIfSynced();
        repaint();
        return;
    }
    const int idx = hitTestBlob (e.position);
    if (idx < 0)
    {
        // Click anywhere on the roll to scrub playhead!
        if (r.contains (e.position) && editor.getNumSamples() > 0)
        {
            const double sr = std::max (1.0, editor.getSampleRate());
            const double totalSec = (double) editor.getNumSamples() / sr;
            scrubSec = std::clamp (timeOfX (e.position.x, r), 0.0, totalSec);
            if (processor.isZaiPlaying())
            {
                std::vector<float> rendered;
                editor.render (rendered);
                if (! rendered.empty())
                    processor.startZaiPreview (rendered, (int) std::clamp (scrubSec * sr, 0.0, (double) rendered.size() - 1.0));
            }
            repaint();
        }
        return;
    }
    selectedBlobIdx = idx;
    if (e.mods.isPopupMenu())
    {
        const double sr = std::max (1.0, editor.getSampleRate());
        const int clickSample = (int) std::lround (timeOfX (e.position.x, r) * sr);
        juce::PopupMenu menu;
        menu.addItem (1, utf8 ("T\xc3\xa1" "ch n\xe1\xbb\x91t t\xe1\xba\xa1i \xc4\x91\xc3\xa2y"));
        menu.addItem (2, utf8 ("N\xe1\xbb\x91i v\xe1\xbb\x9bi n\xe1\xbb\x91t sau"), idx + 1 < (int) editor.getBlobs().size());
        menu.addItem (3, utf8 ("V\xe1\xbb\x81 g\xe1\xbb\x91" "c"));
        menu.showMenuAsync (juce::PopupMenu::Options(), [this, idx, clickSample] (int choice) {
            if (choice == 1)
                splitSelected (clickSample);
            else if (choice == 2)
                joinSelected();
            else if (choice == 3 && juce::isPositiveAndBelow (idx, (int) editor.getBlobs().size()))
            {
                pushUndo();
                auto& b = editor.getBlobs()[(size_t) idx];
                b.targetMidi = b.medianMidi;
                b.gainDb = 0.0f;
                slGain.setValue (0.0, juce::dontSendNotification);
                commitToProcessorIfSynced();
                repaint();
            }
        });
        return;
    }
    pushUndo();
    draggingBlobIdx = idx;
    dragStartY = e.position.y;
    const auto& curB = editor.getBlobs()[(size_t) idx];
    const double sr = std::max (1.0, editor.getSampleRate());
    const int rStart = curB.renderStartSample >= 0 ? curB.renderStartSample : curB.startSample;
    const int rEnd = curB.renderEndSample > rStart ? curB.renderEndSample : curB.endSample;
    const float bx0 = xOfTime ((double) rStart / sr, r);
    const float bx1 = std::max (bx0 + 16.0f, xOfTime ((double) rEnd / sr, r));
    if (std::abs (e.position.x - bx0) <= 6.0f)
    {
        dragEdgeMode = 1;
        dragStartSample = rStart;
    }
    else if (std::abs (e.position.x - bx1) <= 6.0f)
    {
        dragEdgeMode = 2;
        dragStartSample = rEnd;
    }
    else
    {
        dragEdgeMode = 0;
        dragStartTarget = curB.targetMidi;
    }
    lastAuditionMidi = curB.targetMidi;
    slGain.setValue (curB.gainDb, juce::dontSendNotification);
    slFormant.setValue (curB.formantShift, juce::dontSendNotification);
    slTrans.setValue (curB.transitionScale * 100.0, juce::dontSendNotification);
    repaint();
}

void ZaiDieuPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (draggingBlobIdx, (int) editor.getBlobs().size()))
        return;
    const auto r = rollBounds();
    auto& blobs = editor.getBlobs();
    auto& b = blobs[(size_t) draggingBlobIdx];

    if (dragEdgeMode == 1 || dragEdgeMode == 2)
    {
        const double sr = std::max (1.0, editor.getSampleRate());
        const int nTotal = editor.getNumSamples();
        const int minLen = std::max (64, (int) std::lround (sr * 0.025));
        const int curStart = b.renderStartSample >= 0 ? b.renderStartSample : b.startSample;
        const int curEnd = b.renderEndSample > curStart ? b.renderEndSample : b.endSample;
        const int dragSample = (int) std::lround (timeOfX (e.position.x, r) * sr);
        const int prevBound = draggingBlobIdx > 0
            ? (blobs[(size_t) draggingBlobIdx - 1].renderEndSample > 0
                   ? blobs[(size_t) draggingBlobIdx - 1].renderEndSample
                   : blobs[(size_t) draggingBlobIdx - 1].endSample)
            : 0;
        const int nextBound = (draggingBlobIdx + 1 < (int) blobs.size())
            ? (blobs[(size_t) draggingBlobIdx + 1].renderStartSample >= 0
                   ? blobs[(size_t) draggingBlobIdx + 1].renderStartSample
                   : blobs[(size_t) draggingBlobIdx + 1].startSample)
            : nTotal;
        if (dragEdgeMode == 1)
        {
            b.renderStartSample = std::clamp (dragSample, prevBound, std::max (prevBound, curEnd - minLen));
            b.renderEndSample = curEnd;
        }
        else
        {
            b.renderStartSample = curStart;
            b.renderEndSample = std::clamp (dragSample, std::min (nextBound, curStart + minLen), nextBound);
        }
        repaint();
        return;
    }

    const float dy = e.position.y - dragStartY;
    const float dMidi = -(dy / std::max (1.0f, r.getHeight() - 24.0f)) * (maxMidi - minMidi);
    const float raw = juce::jlimit (minMidi, maxMidi, dragStartTarget + dMidi);
    const float snapped = (float) snapNote (raw);
    b.targetMidi = snapped;

    // Audition on Drag: play crisp 350 ms snippet whenever note changes (throttled 120 ms).
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    if (std::abs (snapped - lastAuditionMidi) >= 0.5f && (nowMs - lastAuditionMs) > 120.0)
    {
        lastAuditionMidi = snapped;
        lastAuditionMs = nowMs;
        std::vector<float> snip;
        editor.renderBlobAudition (draggingBlobIdx, snip);
        if (! snip.empty())
            processor.startZaiPreview (snip, 0);
    }
    repaint();
}

void ZaiDieuPanel::mouseUp (const juce::MouseEvent&)
{
    if (draggingBlobIdx >= 0)
        commitToProcessorIfSynced();
    draggingBlobIdx = -1;
}

void ZaiDieuPanel::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int idx = hitTestBlob (e.position);
    if (! juce::isPositiveAndBelow (idx, (int) editor.getBlobs().size()))
        return;
    pushUndo();
    auto& b = editor.getBlobs()[(size_t) idx];
    b.targetMidi = (float) snapNote (b.medianMidi);
    selectedBlobIdx = idx;
    std::vector<float> snip;
    editor.renderBlobAudition (idx, snip);
    if (! snip.empty())
        processor.startZaiPreview (snip, 0);
    commitToProcessorIfSynced();
    repaint();
}

bool ZaiDieuPanel::keyPressed (const juce::KeyPress& k)
{
    if (k.getModifiers().isCommandDown())
    {
        if (k.getKeyCode() == 'Z' || k.getKeyCode() == 'z')
        {
            if (k.getModifiers().isShiftDown())
                redo();
            else
                undo();
            return true;
        }
        if (k.getKeyCode() == 'Y' || k.getKeyCode() == 'y')
        {
            redo();
            return true;
        }
    }
    if (k.getKeyCode() == juce::KeyPress::spaceKey)
    {
        togglePlay();
        return true;
    }
    return false;
}

void ZaiDieuPanel::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (editor.getNumSamples() <= 0)
        return;
    if (e.mods.isCommandDown() || e.mods.isAltDown())
    {
        const double anchor = timeOfX (e.position.x, rollBounds());
        zoomTimeline (wheel.deltaY > 0.0f ? (1.0 / 1.3) : 1.3, anchor);
        return;
    }
    const double totalSec = (double) editor.getNumSamples() / std::max (1.0, editor.getSampleRate());
    viewStartSec = std::clamp (viewStartSec - (double) wheel.deltaY * (viewDurSec * 0.2), 0.0, std::max (0.0, totalSec - viewDurSec));
    repaint();
}
} // namespace ttmix::ui
