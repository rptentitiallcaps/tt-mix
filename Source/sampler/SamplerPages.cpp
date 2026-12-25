#include "SamplerPages.h"
#include "SamplerEditor.h"
#include "SampleLoader.h"
#include "dsp/Scales.h"
#include "dsp/KeyLayout.h"
#include "dsp/Slicer.h"
#include "dsp/Analysis.h"
#include "dsp/SoundClass.h"

namespace ttmix::sampler
{
using namespace ttmix::ui;
using juce::String;

namespace
{
    String noteName (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }

    juce::Colour sliceTagColour (Tag t)
    {
        switch (t)
        {
            case Tag::Kick:    return juce::Colour (0xfff87171);
            case Tag::Snare:
            case Tag::Clap:    return juce::Colour (0xfffb923c);
            case Tag::Hat:
            case Tag::OpenHat:
            case Tag::Perc:    return juce::Colour (0xfffacc15);
            case Tag::Bass808:
            case Tag::Bass:    return juce::Colour (0xffa78bfa);
            case Tag::Vox:     return juce::Colour (0xfff472b6);
            default:           return juce::Colour (0xff38bdf8);
        }
    }

    void setupKnob (juce::Slider& s, juce::LookAndFeel& look, double lo, double hi, double value, double step,
                    const String& suffix)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
        s.setRange (lo, hi, step);
        s.setValue (value, juce::dontSendNotification);
        s.setTextValueSuffix (suffix);
        s.setLookAndFeel (&look);
    }

    void setupCaption (juce::Label& l, const String& text)
    {
        l.setText (text, juce::dontSendNotification);
        l.setJustificationType (juce::Justification::centred);
        l.setFont (hudFont (11.5f, true));
    }

    String bankName (int bank) { return String::charToString ((juce::juce_wchar) ('A' + bank)); }

    const int chokeForChops = numChokeGroups; // slices of a chop cut each other in the last group
}

// ---- ChopView ----------------------------------------------------------------------------------

ChopView::ChopView (SamplerEditor& e) : editor (e)
{
    const String modeNames[] = { juce::String::fromUTF8 ("TH\xc3\x94NG MINH"), "TRANSIENT",
                                 juce::String::fromUTF8 ("L\xc6\xaf\xe1\xbb\x9aI"), juce::String::fromUTF8 ("CHIA \xc4\x90\xe1\xbb\x80U"), "TAY" };
    for (int i = 0; i < 5; ++i)
    {
        auto* b = modeButtons.add (new juce::TextButton (modeNames[i]));
        b->setClickingTogglesState (false);
        b->onClick = [this, i] { setMode (i); };
        addAndMakeVisible (b);
    }

    setupKnob (sensKnob, knobLook, 0.0, 100.0, 50.0, 1.0, " %");
    sensKnob.onValueChange = [this] { if (mode == Transient) recut(); };
    setupKnob (countKnob, knobLook, 2.0, 64.0, 16.0, 1.0, "");
    countKnob.onValueChange = [this] { if (mode == Equal || mode == Smart) recut(); };
    setupKnob (bpmKnob, knobLook, 60.0, 200.0, 120.0, 0.1, "");
    bpmKnob.setSkewFactorFromMidPoint (120.0);
    bpmKnob.onValueChange = [this] { if (mode == Grid) recut(); repaint(); };
    for (auto* k : { &sensKnob, &countKnob, &bpmKnob })
        addAndMakeVisible (k);

    gridBox.addItem ("1/4", 4);
    gridBox.addItem ("1/8", 8);
    gridBox.addItem ("1/16", 16);
    gridBox.addItem ("1/32", 32);
    gridBox.setSelectedId (16, juce::dontSendNotification);
    gridBox.onChange = [this] { if (mode == Grid) recut(); };
    addAndMakeVisible (gridBox);

    for (int b = 0; b < 8; ++b)
        bankBox.addItem (bankName (b), b + 1);
    bankBox.setSelectedId (1, juce::dontSendNotification);
    addAndMakeVisible (bankBox);

    flipBox.addItem (juce::String::fromUTF8 ("FLIP: G\xe1\xbb\x90" "C"), 1);
    flipBox.addItem ("FLIP: BOOM BAP", 2);
    flipBox.addItem ("FLIP: TRAP", 3);
    flipBox.addItem ("FLIP: LO-FI", 4);
    flipBox.addItem ("FLIP: HOUSE", 5);
    flipBox.setSelectedId (1, juce::dontSendNotification);
    addAndMakeVisible (flipBox);

    setupCaption (sensLabel, juce::String::fromUTF8 ("\xc4\x90\xe1\xbb\x98 NH\xe1\xba\xa0Y"));
    setupCaption (gridLabel, juce::String::fromUTF8 ("L\xc6\xaf\xe1\xbb\x9aI"));
    setupCaption (countLabel, juce::String::fromUTF8 ("S\xe1\xbb\x90 L\xc3\x81T"));
    setupCaption (bpmLabel, "BPM");
    setupCaption (bankLabel, "BANK");
    for (auto* l : { &sensLabel, &gridLabel, &countLabel, &bpmLabel, &bankLabel })
        addAndMakeVisible (l);

    chokeToggle.setButtonText (juce::String::fromUTF8 ("CH\xe1\xba\xb6N NHAU"));
    chokeToggle.setToggleState (true, juce::dontSendNotification);
    addAndMakeVisible (chokeToggle);

    gateToggle.setButtonText (juce::String::fromUTF8 ("GI\xe1\xbb\xae"));
    gateToggle.setToggleState (true, juce::dontSendNotification);
    addAndMakeVisible (gateToggle);

    syncToggle.setButtonText (juce::String::fromUTF8 ("KH\xe1\xbb\x9aP BPM"));
    syncToggle.setToggleState (false, juce::dontSendNotification);
    addAndMakeVisible (syncToggle);

    findButton.setButtonText (juce::String::fromUTF8 ("\xe2\x9a\xa1 T\xc3\x8cM L\xc3\x81T"));
    findButton.setColour (juce::TextButton::textColourOffId, colours::accent);
    findButton.onClick = [this] {
        undoSlices = slices;
        ++smartSeed;
        setMode (Smart);
    };
    addAndMakeVisible (findButton);

    undoButton.setButtonText (juce::String::fromUTF8 ("\xe2\x86\xb6"));
    undoButton.onClick = [this] {
        if (! undoSlices.empty())
        {
            slices = undoSlices;
            classifySlices();
            mode = Manual;
            for (int i = 0; i < modeButtons.size(); ++i)
                modeButtons[i]->setToggleState (i == mode, juce::dontSendNotification);
            repaint();
        }
    };
    addAndMakeVisible (undoButton);

    halfBpmBtn.setButtonText (juce::String::fromUTF8 ("\xc3\xb7" "2"));
    halfBpmBtn.onClick = [this] { bpmKnob.setValue (juce::jlimit (60.0, 200.0, bpmKnob.getValue() * 0.5)); };
    dblBpmBtn.setButtonText (juce::String::fromUTF8 ("\xc3\x97" "2"));
    dblBpmBtn.onClick = [this] { bpmKnob.setValue (juce::jlimit (60.0, 200.0, bpmKnob.getValue() * 2.0)); };
    addAndMakeVisible (halfBpmBtn);
    addAndMakeVisible (dblBpmBtn);

    pourButton.setButtonText (juce::String::fromUTF8 ("\xc4\x90\xe1\xbb\x94 BANK"));
    pourButton.onClick = [this] { pourIntoBank (bankBox.getSelectedId() - 1); };
    addAndMakeVisible (pourButton);

    toDrawButton.setButtonText (juce::String::fromUTF8 ("\xe2\x86\x92 V\xe1\xba\xbc"));
    toDrawButton.setColour (juce::TextButton::textColourOffId, colours::accent);
    toDrawButton.onClick = [this] { sendToDraw (bankBox.getSelectedId() - 1); };
    addAndMakeVisible (toDrawButton);

    openButton.setButtonText (juce::String::fromUTF8 ("M\xe1\xbb\x9e FILE"));
    openButton.onClick = [this] {
        chooser = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("Ch\xe1\xbb\x8dn loop"), juce::File(), audioFileWildcard());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc) {
                                  if (fc.getResult().existsAsFile())
                                      load (fc.getResult());
                              });
    };
    addAndMakeVisible (openButton);

    addAndMakeVisible (midiBox);
    setMode (Smart);
}

ChopView::~ChopView()
{
    alive->store (false);
    pool.removeAllJobs (true, 5000);
    for (auto* k : { &sensKnob, &countKnob, &bpmKnob })
        k->setLookAndFeel (nullptr);
}

void ChopView::load (const juce::File& file)
{
    loading = true;
    autoPour = true;
    status = file.getFileNameWithoutExtension();
    repaint();

    auto flag = alive;
    juce::Component::SafePointer<ChopView> safe (this);
    pool.addJob ([flag, safe, file] {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        auto result = std::make_unique<Loaded>();
        result->file = file;
        if (reader != nullptr && reader->lengthInSamples > 1 && reader->sampleRate > 0.0)
        {
            const auto length = (int) juce::jmin<juce::int64> (reader->lengthInSamples, wholeLimitFrames);
            const int ch = (int) juce::jmin (2u, reader->numChannels);
            juce::AudioBuffer<float> buf (ch, length);
            reader->read (&buf, 0, length, 0, true, ch > 1);
            result->sampleRate = reader->sampleRate;
            result->mono.assign ((size_t) length, 0.0f);
            for (int c = 0; c < ch; ++c)
                juce::FloatVectorOperations::addWithMultiply (result->mono.data(), buf.getReadPointer (c), 1.0f / (float) ch, length);
            const auto info = analyseSample (result->mono.data(), length, result->sampleRate);
            result->bpm = info.bpm;
            result->keyTonic = info.keyTonic;
            result->keyMinor = info.keyMinor;
        }
        if (! flag->load())
            return;
        auto* raw = result.release();
        juce::MessageManager::callAsync ([safe, raw] {
            std::unique_ptr<Loaded> owned (raw);
            if (auto* view = safe.getComponent())
                view->loaded (std::move (owned));
        });
    });
}

void ChopView::loaded (std::unique_ptr<Loaded> l)
{
    loading = false;
    if (l == nullptr || l->mono.size() < 2)
    {
        status = juce::String::fromUTF8 ("KH\xc3\x94NG \xc4\x90\xe1\xbb\x8c" "C \xc4\x90\xc6\xaf\xe1\xbb\xa2" "C FILE");
        repaint();
        return;
    }
    source = std::move (l);
    viewStart = 0.0;
    viewSpan = 1.0;
    smartSeed = 0;
    undoSlices.clear();
    status = source->file.getFileNameWithoutExtension();

    // Overview for drawing.
    constexpr int pairs = 2048;
    const auto n = (int64_t) source->mono.size();
    peaks.assign ((size_t) pairs * 2, 0.0f);
    for (int p = 0; p < pairs; ++p)
    {
        const int64_t a = n * p / pairs, b = std::max (a + 1, n * (p + 1) / pairs);
        float lo = 0.0f, hi = 0.0f;
        for (int64_t i = a; i < b && i < n; ++i)
        {
            lo = std::min (lo, source->mono[(size_t) i]);
            hi = std::max (hi, source->mono[(size_t) i]);
        }
        peaks[(size_t) p * 2] = lo;
        peaks[(size_t) p * 2 + 1] = hi;
    }

    // Tempo: detected from the hits, else from the length (a whole number of beats).
    bpmKnob.setValue (source->bpm > 0.0 ? source->bpm : guessLoopBpm ((double) n / source->sampleRate, editor.proc.getHostBpm()),
                      juce::dontSendNotification);
    if (mode == Manual)
        mode = Smart;
    setMode (mode);

    // One touch: the slices go straight into the first empty bank.
    if (autoPour)
    {
        autoPour = false;
        for (int b = 0; b < 8; ++b)
        {
            bool empty = true;
            for (int i = 0; i < padsPerBank && empty; ++i)
                empty = editor.proc.kit.getPath (b * padsPerBank + i).isEmpty();
            if (empty)
            {
                bankBox.setSelectedId (b + 1, juce::dontSendNotification);
                pourIntoBank (b);
                return;
            }
        }
        bankBox.setSelectedId (editor.getBank() + 1, juce::dontSendNotification);
    }
    repaint();
}

void ChopView::setMode (int m)
{
    mode = m;
    for (int i = 0; i < modeButtons.size(); ++i)
        modeButtons[i]->setToggleState (i == mode, juce::dontSendNotification);
    sensKnob.setEnabled (mode == Transient);
    gridBox.setEnabled (mode == Grid);
    countKnob.setEnabled (mode == Equal || mode == Smart);
    recut();
}

void ChopView::classifySlices()
{
    sliceTags.clear();
    sliceRoles.clear();
    if (source == nullptr || slices.empty())
        return;
    const auto n = (int64_t) source->mono.size();
    const double sr = source->sampleRate;
    const size_t lim = std::min<size_t> (slices.size(), 32);
    sliceTags.assign (slices.size(), Tag::Other);
    sliceRoles.assign (slices.size(), 0);
    for (size_t i = 0; i < lim; ++i)
    {
        const int64_t s0 = slices[i];
        const int64_t s1 = (i + 1 < slices.size()) ? slices[i + 1] : n;
        const int64_t len = std::min<int64_t> (std::max<int64_t> (0, s1 - s0), (int64_t) (0.35 * sr));
        if (len > 128)
        {
            const auto feats = measureSound (source->mono.data() + s0, len, sr, -1.0f);
            const Tag t = classifySound (feats, -1.0f);
            sliceTags[i] = t;
            if (t == Tag::Kick || t == Tag::Bass808) sliceRoles[i] = 1;
            else if (t == Tag::Snare || t == Tag::Clap) sliceRoles[i] = 2;
            else if (t == Tag::Hat || t == Tag::OpenHat || t == Tag::Perc) sliceRoles[i] = 3;
            else sliceRoles[i] = 0;
        }
    }
}

void ChopView::recut()
{
    if (source == nullptr)
    {
        repaint();
        return;
    }
    const auto n = (int64_t) source->mono.size();
    const double sr = source->sampleRate;
    switch (mode)
    {
        case Smart:
            slices = smartSelectSlices (source->mono.data(), n, sr, (int) countKnob.getValue(), smartSeed);
            break;
        case Transient:
            slices = detectTransients (source->mono.data(), n, sr, (float) sensKnob.getValue() / 100.0f);
            break;
        case Grid:
            slices = gridSlices (n, sr, bpm(), gridBox.getSelectedId());
            break;
        case Equal:
            slices = equalSlices (n, (int) countKnob.getValue());
            break;
        default:
            if (slices.empty())
                slices = { 0 };
            break;
    }
    if (mode == Grid || mode == Equal)
        for (size_t i = 1; i < slices.size(); ++i)
            slices[i] = snapToZeroCrossing (source->mono.data(), n, slices[i], (int) (0.002 * sr));
    if (mode != Smart)
        tidySlices (slices, n, (int64_t) (0.005 * sr));
    classifySlices();
    playingSlice = -1;
    repaint();
}

juce::Rectangle<float> ChopView::plotArea() const
{
    const float h = juce::jmax (180.0f, (float) getHeight() * 0.46f);
    return { 10.0f, 34.0f, (float) getWidth() - 20.0f, h - 44.0f };
}

juce::Rectangle<float> ChopView::faceArea() const
{
    const float top = plotArea().getBottom() + 22.0f;
    return { 0.0f, top, (float) getWidth(), (float) getHeight() - top };
}

float ChopView::xOf (int64_t frame) const
{
    const auto p = plotArea().reduced (6.0f);
    const auto n = source != nullptr ? (double) source->mono.size() : 1.0;
    const double norm = ((double) frame / n - viewStart) / std::max (0.05, viewSpan);
    return p.getX() + (float) norm * p.getWidth();
}

int64_t ChopView::frameAt (float x) const
{
    const auto p = plotArea().reduced (6.0f);
    const auto n = source != nullptr ? (double) source->mono.size() : 1.0;
    const double norm = viewStart + ((double) (x - p.getX()) / std::max (1.0, (double) p.getWidth())) * viewSpan;
    return (int64_t) juce::jlimit (0.0, n - 1.0, norm * n);
}

int ChopView::markerNear (float x) const
{
    for (size_t i = 1; i < slices.size(); ++i)
        if (std::abs (xOf (slices[i]) - x) <= 5.0f)
            return (int) i;
    return -1;
}

int ChopView::sliceAt (float x) const
{
    const auto f = frameAt (x);
    int s = -1;
    for (size_t i = 0; i < slices.size(); ++i)
        if (slices[i] <= f)
            s = (int) i;
    return s;
}

void ChopView::audition (int slice)
{
    if (source == nullptr || ! juce::isPositiveAndBelow (slice, (int) slices.size()))
        return;
    const auto n = (double) source->mono.size();
    const auto end = slice + 1 < (int) slices.size() ? slices[(size_t) slice + 1] : (int64_t) n;
    playingSlice = slice;
    editor.proc.previewSlice (source->file, (float) ((double) slices[(size_t) slice] / n), (float) ((double) end / n));
    repaint();
}

void ChopView::pourIntoBank (int bank)
{
    if (source == nullptr || slices.empty() || ! juce::isPositiveAndBelow (bank, 8))
        return;
    auto& kit = editor.proc.kit;
    const auto n = (double) source->mono.size();
    const auto& file = source->file;
    const Tag tag = guessTag (file.getFileNameWithoutExtension().toLowerCase().toStdString(),
                              file.getParentDirectory().getFileName().toLowerCase().toStdString());
    for (int i = 0; i < padsPerBank; ++i)
    {
        const int pad = bank * padsPerBank + i;
        if (i >= (int) slices.size())
        {
            kit.clearPad (pad);
            continue;
        }
        const Tag sliceTag = (i < (int) sliceTags.size() && sliceTags[(size_t) i] != Tag::Other)
                                 ? sliceTags[(size_t) i]
                                 : tag;
        kit.assign (pad, file, sliceTag, false, true);
        PadSettings p;
        p.start = (float) ((double) slices[(size_t) i] / n);
        p.end = (float) ((double) (i + 1 < (int) slices.size() ? slices[(size_t) i + 1] : (int64_t) n) / n);
        p.oneShot = ! gateToggle.getToggleState();
        p.releaseMs = 35.0f;
        p.choke = chokeToggle.getToggleState() ? chokeForChops : 0;
        p.sync = syncToggle.getToggleState();
        p.stretch = p.sync ? (int) StretchMode::Beat : 0;
        kit.setPad (pad, p);
    }
    editor.setBank (bank);
    editor.selectPad (bank * padsPerBank);
    status = file.getFileNameWithoutExtension() + "  >  BANK " + bankName (bank);
    repaint();
}

juce::File ChopView::writeMidiFile() const
{
    if (source == nullptr || slices.empty())
        return {};
    const int bank = bankBox.getSelectedId() - 1;
    const int flipSel = flipBox.getSelectedId() - 1;
    const auto notes = (flipSel > 0)
        ? generateFlipGroove ((int) slices.size(), sliceRoles, defaultNoteForPad (bank * padsPerBank),
                              (FlipStyle) flipSel, smartSeed)
        : sliceNotes (slices, (int64_t) source->mono.size(), source->sampleRate, bpm(),
                      defaultNoteForPad (bank * padsPerBank), padsPerBank);
    constexpr int ppq = 960;
    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / bpm())), 0.0);
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
    for (const auto& s : notes)
    {
        const double on = s.startBeat * ppq;
        const double off = juce::jmax (on + 1.0, (s.startBeat + s.lengthBeats) * ppq - 1.0);
        seq.addEvent (juce::MidiMessage::noteOn (1, s.note, (juce::uint8) 100), on);
        seq.addEvent (juce::MidiMessage::noteOff (1, s.note), off);
    }
    seq.updateMatchedPairs();

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    mf.addTrack (seq);
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Bep Anh Trung 2");
    dir.createDirectory();
    auto out = dir.getChildFile (juce::File::createLegalFileName (source->file.getFileNameWithoutExtension() + " chop "
                                                                  + bankName (bank) + ".mid"));
    out.deleteFile();
    juce::FileOutputStream stream (out);
    if (! stream.openedOk() || ! mf.writeTo (stream))
        return {};
    stream.flush();
    return out;
}

void ChopView::paint (juce::Graphics& g)
{
    const auto plotPanel = plotArea().expanded (10.0f, 0.0f).withTop (0.0f).withBottom (plotArea().getBottom() + 10.0f);
    drawHudPanel (g, plotPanel, false, 8.0f);
    g.setFont (hudFont (10.5f));
    g.setColour (colours::textDim);
    g.drawText ("// CHOP", juce::Rectangle<float> (12.0f, 8.0f, 80.0f, 16.0f), juce::Justification::centredLeft);

    auto head = juce::Rectangle<float> (92.0f, 6.0f, plotPanel.getWidth() - 104.0f - 96.0f, 20.0f);
    g.setFont (hudFont (13.0f, true));
    g.setColour (colours::text);
    g.drawText (loading ? status + "  ..." : status, head.withTrimmedRight (130.0f), juce::Justification::centredLeft);
    if (source != nullptr)
    {
        static const char* kNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        String keyTxt;
        if (source->keyTonic >= 0 && source->keyTonic < 12)
            keyTxt = String ("  \xc2\xb7  ") + kNames[source->keyTonic] + (source->keyMinor ? "m" : "");
        g.setFont (hudFont (10.5f));
        g.setColour (colours::textDim);
        g.drawText (String ((int) slices.size()) + juce::String::fromUTF8 (" L\xc3\x81T  \xc2\xb7  ") + String (bpm(), 1) + " BPM" + keyTxt,
                    head, juce::Justification::centredRight);
    }

    const auto plot = plotArea();
    drawGlass (g, plot);
    const auto inner = plot.reduced (6.0f);
    if (source == nullptr)
    {
        g.setFont (hudFont (13.0f, true));
        g.setColour (colours::textDim);
        g.drawText (loading ? juce::String::fromUTF8 ("\xc4\x90" "ANG \xc4\x90\xe1\xbb\x8c" "C") : juce::String::fromUTF8 ("TH\xe1\xba\xa2 LOOP"), plot, juce::Justification::centred);
    }
    else
    {
        // AI color-coded slices (clipped cleanly to zoomed viewport)
        g.saveState();
        g.reduceClipRegion (inner.toNearestInt());
        for (size_t i = 0; i < slices.size(); ++i)
        {
            const float x0 = xOf (slices[i]);
            const float x1 = i + 1 < slices.size() ? xOf (slices[i + 1]) : xOf ((int64_t) source->mono.size());
            if (x1 < inner.getX() || x0 > inner.getRight())
                continue;
            const bool inBank = i < (size_t) padsPerBank;
            const Tag st = i < sliceTags.size() ? sliceTags[i] : Tag::Other;
            const auto tc = st != Tag::Other ? sliceTagColour (st) : colours::accent;
            juce::Colour shade = (int) i == playingSlice ? tc.withAlpha (0.28f)
                                                         : (inBank ? tc.withAlpha (i % 2 == 0 ? 0.11f : 0.06f)
                                                                   : juce::Colours::black.withAlpha (0.45f));
            g.setColour (shade);
            g.fillRect (juce::Rectangle<float> (x0, inner.getY(), x1 - x0, inner.getHeight()));
        }

        const int n = (int) peaks.size() / 2;
        const float mid = inner.getCentreY(), half = inner.getHeight() * 0.5f;
        g.setColour (colours::accent.withAlpha (0.88f));
        for (int x = 0; x < (int) inner.getWidth(); ++x)
        {
            const double normA = viewStart + ((double) x / (double) inner.getWidth()) * viewSpan;
            const double normB = viewStart + ((double) (x + 1) / (double) inner.getWidth()) * viewSpan;
            const int a = juce::jlimit (0, n - 1, (int) (normA * (double) n));
            const int b = juce::jlimit (a + 1, n, (int) (normB * (double) n));
            float lo = 0.0f, hi = 0.0f;
            for (int i = a; i < b && i < n; ++i)
            {
                lo = juce::jmin (lo, peaks[(size_t) i * 2]);
                hi = juce::jmax (hi, peaks[(size_t) i * 2 + 1]);
            }
            g.drawVerticalLine ((int) inner.getX() + x, mid - hi * half, mid - lo * half + 1.0f);
        }

        g.setFont (hudFont (9.5f, true));
        for (size_t i = 0; i < slices.size(); ++i)
        {
            const float x = xOf (slices[i]);
            if (x < inner.getX() - 4.0f || x > inner.getRight() + 4.0f)
                continue;
            const bool inBank = i < (size_t) padsPerBank;
            const Tag st = i < sliceTags.size() ? sliceTags[i] : Tag::Other;
            const auto col = inBank ? (st != Tag::Other ? sliceTagColour (st) : juce::Colour (0xffffd75a)) : colours::textDim;
            g.setColour (col);
            g.drawLine (x, inner.getY(), x, inner.getBottom(), (int) i == dragMarker ? 2.5f : 1.4f);
            const String badge = String ((int) i + 1) + (st != Tag::Other ? (" " + String (tagName (st)).substring (0, 3)) : String());
            g.drawText (badge, juce::Rectangle<float> (x + 3.0f, inner.getY() + 2.0f, 44.0f, 13.0f),
                        juce::Justification::centredLeft);
        }
        g.restoreState();
    }

    // Controls faceplate.
    const auto face = faceArea();
    const auto style = styleOf (Family::Space);
    drawFaceplate (g, face, style);
}

void ChopView::resized()
{
    const auto face = faceArea().toNearestInt().reduced (24, 14);
    openButton.setBounds ((int) plotArea().getRight() - 86, 7, 86, 22);

    auto row = face.withHeight (26);
    const int actionW = 196;
    auto actArea = row.removeFromRight (actionW);
    undoButton.setBounds (actArea.removeFromRight (28));
    actArea.removeFromRight (4);
    flipBox.setBounds (actArea.removeFromRight (96));
    actArea.removeFromRight (4);
    findButton.setBounds (actArea);
    row.removeFromRight (6);
    const int bw = juce::jmin (92, (row.getWidth() - (modeButtons.size() - 1) * 4) / juce::jmax (1, modeButtons.size()));
    for (int i = 0; i < modeButtons.size(); ++i)
        modeButtons[i]->setBounds (row.getX() + i * (bw + 4), row.getY(), bw, 26);

    const int bottomH = 30;
    auto knobs = face.withTrimmedTop (36).withTrimmedBottom (bottomH + 10);
    const int cw = knobs.getWidth() / 4;
    auto cell = [&] (int i) { return juce::Rectangle<int> (knobs.getX() + i * cw, knobs.getY(), cw, knobs.getHeight()); };
    const int knobSize = juce::jmin (cw, 106, knobs.getHeight() - 22);
    auto placeKnob = [&] (juce::Label& l, juce::Slider& s, int i) {
        const auto k = cell (i).withSizeKeepingCentre (knobSize, knobSize).translated (0, 8);
        s.setBounds (k);
        l.setBounds (cell (i).getX(), k.getY() - 18, cw, 16);
    };
    placeKnob (sensLabel, sensKnob, 0);
    {
        const auto k = cell (1).withSizeKeepingCentre (knobSize, knobSize).translated (0, 8);
        gridLabel.setBounds (cell (1).getX(), k.getY() - 18, cw, 16);
        gridBox.setBounds (cell (1).withSizeKeepingCentre (juce::jmin (cw - 16, 92), 26).withY (k.getCentreY() - 18));
    }
    placeKnob (countLabel, countKnob, 2);
    placeKnob (bpmLabel, bpmKnob, 3);
    halfBpmBtn.setBounds (bpmKnob.getX() - 2, bpmKnob.getBottom() - 20, 26, 18);
    dblBpmBtn.setBounds (bpmKnob.getRight() - 24, bpmKnob.getBottom() - 20, 26, 18);

    auto bottom = face.withTop (face.getBottom() - bottomH);
    bankLabel.setBounds (bottom.removeFromLeft (38));
    bankBox.setBounds (bottom.removeFromLeft (46).reduced (0, 2));
    bottom.removeFromLeft (6);
    gateToggle.setBounds (bottom.removeFromLeft (56));
    syncToggle.setBounds (bottom.removeFromLeft (86));
    chokeToggle.setBounds (bottom.removeFromLeft (92));
    midiBox.setBounds (bottom.removeFromRight (84));
    bottom.removeFromRight (4);
    toDrawButton.setBounds (bottom.removeFromRight (56));
    bottom.removeFromRight (4);
    pourButton.setBounds (bottom.removeFromRight (juce::jmin (84, bottom.getWidth())));

    applyInk (*this, styleOf (Family::Space).ink);
}

void ChopView::mouseDown (const juce::MouseEvent& e)
{
    if (source == nullptr || ! plotArea().contains (e.position))
        return;
    const int m = markerNear (e.position.x);
    if (e.mods.isPopupMenu())
    {
        if (m > 0)
        {
            slices.erase (slices.begin() + m);
            setMode (Manual);
        }
        return;
    }
    if (m > 0)
    {
        dragMarker = m;
        return;
    }
    audition (sliceAt (e.position.x));
}

void ChopView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragMarker <= 0 || source == nullptr || dragMarker >= (int) slices.size())
        return;
    const auto minGap = (int64_t) (0.005 * source->sampleRate);
    const int64_t lo = slices[(size_t) dragMarker - 1] + minGap;
    const int64_t hi = dragMarker + 1 < (int) slices.size() ? slices[(size_t) dragMarker + 1] - minGap
                                                             : (int64_t) source->mono.size() - minGap;
    slices[(size_t) dragMarker] = juce::jlimit (lo, juce::jmax (lo, hi), frameAt (e.position.x));
    if (mode != Manual)
    {
        mode = Manual;
        for (int i = 0; i < modeButtons.size(); ++i)
            modeButtons[i]->setToggleState (i == mode, juce::dontSendNotification);
    }
    repaint();
}

void ChopView::mouseUp (const juce::MouseEvent&)
{
    if (dragMarker > 0 && source != nullptr && dragMarker < (int) slices.size())
    {
        const auto n = (int64_t) source->mono.size();
        slices[(size_t) dragMarker] = snapToZeroCrossing (source->mono.data(), n, slices[(size_t) dragMarker],
                                                          (int) (0.002 * source->sampleRate));
        tidySlices (slices, n, (int64_t) (0.005 * source->sampleRate));
    }
    dragMarker = -1;
    repaint();
}

void ChopView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (source == nullptr || ! plotArea().contains (e.position) || markerNear (e.position.x) > 0)
        return;
    const auto n = (int64_t) source->mono.size();
    slices.push_back (snapToZeroCrossing (source->mono.data(), n, frameAt (e.position.x), (int) (0.002 * source->sampleRate)));
    tidySlices (slices, n, (int64_t) (0.005 * source->sampleRate));
    setMode (Manual);
}

void ChopView::mouseMove (const juce::MouseEvent& e)
{
    const bool onMarker = source != nullptr && plotArea().contains (e.position) && markerNear (e.position.x) > 0;
    setMouseCursor (onMarker ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void ChopView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (source == nullptr || ! plotArea().contains (e.position))
        return;
    const auto inner = plotArea().reduced (6.0f);
    const double relX = juce::jlimit (0.0, 1.0, (double) (e.position.x - inner.getX()) / std::max (1.0, (double) inner.getWidth()));
    if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        const double delta = (std::abs (w.deltaX) > 0.001f ? -w.deltaX : -w.deltaY) * viewSpan * 0.35;
        viewStart = juce::jlimit (0.0, std::max (0.0, 1.0 - viewSpan), viewStart + delta);
    }
    else
    {
        const double anchor = viewStart + relX * viewSpan;
        const double factor = w.deltaY > 0.0f ? 0.75 : 1.33;
        viewSpan = juce::jlimit (0.0625, 1.0, viewSpan * factor); // 1x..16x zoom
        viewStart = juce::jlimit (0.0, std::max (0.0, 1.0 - viewSpan), anchor - relX * viewSpan);
    }
    repaint();
}

bool ChopView::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("file:");
}

void ChopView::itemDropped (const SourceDetails& d)
{
    const auto paths = juce::StringArray::fromLines (d.description.toString().fromFirstOccurrenceOf ("file:", false, false));
    if (! paths.isEmpty())
        load (juce::File (paths[0]));
}

bool ChopView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (isAudioFile (juce::File (f)))
            return true;
    return false;
}

void ChopView::filesDropped (const juce::StringArray& files, int, int)
{
    for (const auto& f : files)
        if (isAudioFile (juce::File (f)))
        {
            load (juce::File (f));
            return;
        }
}

void ChopView::MidiDragBox::paint (juce::Graphics& g)
{
    const bool ready = owner.source != nullptr && ! owner.slices.empty();
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (juce::Colour (0xff0b151d).withAlpha (ready ? 1.0f : 0.5f));
    g.fillPath (chamferedRect (r, 5.0f));
    g.setColour (ready ? colours::accent : colours::outline);
    g.strokePath (chamferedRect (r, 5.0f), juce::PathStrokeType (1.2f));

    // Little piano-roll icon.
    auto icon = r.removeFromLeft (30.0f).reduced (8.0f, 9.0f);
    const float bars[] = { 0.1f, 0.55f, 0.3f, 0.8f };
    for (int i = 0; i < 4; ++i)
        g.fillRect (juce::Rectangle<float> (icon.getX() + icon.getWidth() * 0.25f * (float) i, icon.getY() + icon.getHeight() * bars[i] * 0.75f,
                                            icon.getWidth() * 0.2f, 3.0f));
    g.setFont (hudFont (11.5f, true));
    g.drawText (juce::String::fromUTF8 ("K\xc3\x89O MIDI"), r, juce::Justification::centredLeft);
}

void ChopView::MidiDragBox::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 4)
        return;
    dragging = true;
    const auto file = owner.writeMidiFile();
    if (file.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

void ChopView::sendToDraw (int bank)
{
    if (source == nullptr || slices.empty())
        return;
    pourIntoBank (bank);
    const int base = juce::jlimit (0, (numPads / padsPerBank) - 1, bank) * padsPerBank;
    const int nSlices = juce::jlimit (1, juce::jmin (maxPatternRows, (int) slices.size()), (int) slices.size());
    const int flipSel = flipBox.getSelectedId() - 1;
    PatternData pat;
    pat.numSteps = 16;
    pat.numRows = juce::jmin (8, nSlices);
    for (int r = 0; r < pat.numRows; ++r)
    {
        pat.rows[(size_t) r].pad = base + r;
        pat.rows[(size_t) r].vel.fill (0);
    }

    if (flipSel > 0)
    {
        const int baseNote = defaultNoteForPad (base);
        const auto notes = generateFlipGroove ((int) slices.size(), sliceRoles, baseNote, (FlipStyle) flipSel, smartSeed);
        for (const auto& sn : notes)
        {
            const int sliceIdx = sn.note - baseNote;
            const int stepIdx = juce::jlimit (0, pat.numSteps - 1, (int) std::lround (sn.startBeat * 4.0)) % pat.numSteps;
            if (sliceIdx >= 0 && sliceIdx < pat.numRows)
                pat.rows[(size_t) sliceIdx].vel[(size_t) stepIdx] = 108;
        }
    }
    else
    {
        const int stepSpacing = juce::jmax (1, pat.numSteps / pat.numRows);
        for (int r = 0; r < pat.numRows; ++r)
        {
            const int st = (r * stepSpacing) % pat.numSteps;
            pat.rows[(size_t) r].vel[(size_t) st] = 108;
        }
    }
    editor.proc.kit.setPattern (pat);
    editor.setTab (5);
    editor.proc.setPatternPlaying (true);
}

// ---- ScaleKeyboard ----------------------------------------------------------------------------

ScaleKeyboard::ScaleKeyboard (juce::MidiKeyboardState& keyState, const KitModel& k)
    : juce::MidiKeyboardComponent (keyState, juce::KeyboardComponentBase::horizontalKeyboard), kit (k)
{
    setAvailableRange (21, 108);
    setLowestVisibleKey (36);
    setScrollButtonsVisible (true);
    setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, colours::accent);
    setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, colours::accent.withAlpha (0.3f));
    setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
    setColour (juce::MidiKeyboardComponent::upDownButtonBackgroundColourId, colours::panel);
    setColour (juce::MidiKeyboardComponent::upDownButtonArrowColourId, colours::accent);
}

void ScaleKeyboard::drawWhiteNote (int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                                   juce::Colour, juce::Colour)
{
    const auto& k = kit.getKeys();
    int scale = 0, key = 0;
    keysScaleFor (k, kit.getSong().key, kit.getSong().minor, scale, key);
    const bool in = inScale (note, scale, key);
    g.setColour (in ? juce::Colour (0xffdbe6eb) : juce::Colour (0xff6b7880));
    g.fillRect (area);
    if (isOver)
        g.fillAll (colours::accent.withAlpha (0.15f));
    if (isDown)
    {
        g.setColour (colours::accent);
        g.fillRect (area);
    }
    if (kit.keyZoneCount() > 0 ? kit.isZoneRoot (note) : note == k.rootNote)
    {
        g.setColour (juce::Colour (0xffffd75a));
        g.fillEllipse (area.getCentreX() - 4.0f, area.getBottom() - 28.0f, 8.0f, 8.0f);
    }
    // The keys the letter keys play.
    if (lettersFrom != nullptr)
    {
        const int from = lettersFrom();
        if (from >= 0 && note >= from && note < from + (int) keylayout::pianoKeys.back().semitone + 1)
        {
            g.setColour (colours::accent.withAlpha (0.8f));
            g.fillRect (area.getX() + 1.0f, area.getBottom() - 3.0f, area.getWidth() - 2.0f, 3.0f);
        }
    }
    g.setColour (juce::Colour (0xff1a252c));
    g.drawLine (area.getRight(), area.getY(), area.getRight(), area.getBottom(), 1.0f);

    const auto text = getWhiteNoteText (note);
    if (text.isNotEmpty())
    {
        g.setFont (hudFont (9.5f, true));
        g.setColour (juce::Colour (0xff33434c));
        g.drawText (text, area.withTrimmedBottom (4.0f), juce::Justification::centredBottom);
    }
}

void ScaleKeyboard::drawBlackNote (int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                                   juce::Colour)
{
    const auto& k = kit.getKeys();
    int scale = 0, key = 0;
    keysScaleFor (k, kit.getSong().key, kit.getSong().minor, scale, key);
    const bool in = inScale (note, scale, key);
    g.setColour (in ? juce::Colour (0xff05090c) : juce::Colour (0xff2a3238));
    g.fillRect (area);
    if (isOver)
    {
        g.setColour (colours::accent.withAlpha (0.25f));
        g.fillRect (area);
    }
    if (isDown)
    {
        g.setColour (colours::accent);
        g.fillRect (area);
    }
    if (kit.keyZoneCount() > 0 ? kit.isZoneRoot (note) : note == k.rootNote)
    {
        g.setColour (juce::Colour (0xffffd75a));
        g.fillEllipse (area.getCentreX() - 3.5f, area.getBottom() - 14.0f, 7.0f, 7.0f);
    }
}

juce::String ScaleKeyboard::getTooltip()
{
    const int from = lettersFrom ? lettersFrom() : -1;
    if (from < 0)
        return {};
    const int note = getNoteAndVelocityAtPosition (getMouseXYRelative().toFloat()).note;
    for (const auto& k : keylayout::pianoKeys)
        if (from + k.semitone == note)
            return juce::String::fromUTF8 ("Ph\xc3\xadm t\xe1\xba\xaft: ") + juce::String::charToString ((juce::juce_wchar) k.key).toUpperCase();
    return {};
}

String ScaleKeyboard::getWhiteNoteText (int note)
{
    return note % 12 == 0 ? noteName (note) : String();
}

// ---- OctaveSelector ----------------------------------------------------------------------------

OctaveSelector::OctaveSelector()
{
    knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    knob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    knob.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    knob.setMouseDragSensitivity (180);
    knob.setLookAndFeel (&knobLook);
    knob.setRange (lowest, highest, 1.0);
    knob.onValueChange = [this] {
        if (setOctave && getOctave && (int) knob.getValue() != getOctave())
            setOctave ((int) knob.getValue());
        repaint();
    };
    addAndMakeVisible (knob);
}

OctaveSelector::~OctaveSelector()
{
    knob.setLookAndFeel (nullptr);
}

void OctaveSelector::setTip (const juce::String& tip)
{
    setTooltip (tip);
    knob.setTooltip (tip);
}

void OctaveSelector::setRange (int lowestOctave, int highestOctave)
{
    lowest = lowestOctave;
    highest = juce::jmax (lowestOctave + 1, highestOctave);
    knob.setRange (lowest, highest, 1.0);
    knob.setDoubleClickReturnValue (true, juce::jlimit (lowest, highest, keylayout::defaultOctave));
    update();
}

void OctaveSelector::update()
{
    if (getOctave)
        knob.setValue (getOctave(), juce::dontSendNotification);
    repaint();
}

void OctaveSelector::resized()
{
    auto r = getLocalBounds().toFloat().reduced (6.0f);
    r.removeFromTop (16.0f);                       // caption
    auto bottom = r.removeFromBottom (26.0f);      // chevrons and value
    valueArea = bottom;
    const float side = juce::jmin (r.getWidth() - 34.0f, r.getHeight() - 22.0f);
    knobArea = juce::Rectangle<float> (side, side).withCentre (r.getCentre().translated (0.0f, 4.0f));
    knob.setBounds (knobArea.toNearestInt());
}

juce::Point<float> OctaveSelector::labelCentre (int index) const
{
    const auto p = knob.getRotaryParameters();
    const float t = (float) index / (float) juce::jmax (1, highest - lowest);
    const float angle = p.startAngleRadians + t * (p.endAngleRadians - p.startAngleRadians);
    const float radius = knobArea.getWidth() * 0.5f + 13.0f;
    const auto c = knobArea.getCentre();
    return { c.x + radius * std::sin (angle), c.y - radius * std::cos (angle) };
}

juce::Rectangle<float> OctaveSelector::downArea() const
{
    return valueArea.withWidth (26.0f);
}

juce::Rectangle<float> OctaveSelector::upArea() const
{
    return valueArea.withTrimmedLeft (valueArea.getWidth() - 26.0f);
}

int OctaveSelector::partAt (juce::Point<float> p) const
{
    if (downArea().contains (p))
        return down;
    if (upArea().contains (p))
        return up;
    for (int i = 0; i <= highest - lowest; ++i)
        if (p.getDistanceFrom (labelCentre (i)) < 10.0f)
            return i;
    return none;
}

void OctaveSelector::step (int delta)
{
    if (getOctave && setOctave)
        setOctave (juce::jlimit (lowest, highest, getOctave() + delta));
    update();
}

void OctaveSelector::mouseDown (const juce::MouseEvent& e)
{
    pressed = partAt (e.position);
    if (pressed == down)
        step (-1);
    else if (pressed == up)
        step (1);
    else if (pressed >= 0 && setOctave)
    {
        setOctave (lowest + pressed);
        update();
    }
    repaint();
}

void OctaveSelector::mouseUp (const juce::MouseEvent&)
{
    pressed = none;
    repaint();
}

void OctaveSelector::mouseMove (const juce::MouseEvent& e)
{
    const int p = partAt (e.position);
    if (p != hover)
    {
        hover = p;
        repaint();
    }
}

void OctaveSelector::mouseExit (const juce::MouseEvent&)
{
    hover = none;
    repaint();
}

void OctaveSelector::paint (juce::Graphics& g)
{
    using namespace juce;
    const int current = getOctave ? getOctave() : lowest;
    const auto bounds = getLocalBounds().toFloat().reduced (1.0f);
    drawHudPanel (g, bounds, false, 8.0f);

    g.setColour (colours::textDim);
    g.setFont (hudFont (10.0f, true));
    g.drawText (juce::String::fromUTF8 ("QU\xc3\x83NG"), bounds.reduced (6.0f).removeFromTop (16.0f), Justification::centred);

    // Detent ticks and the octaves printed round the knob.
    const auto c = knobArea.getCentre();
    const float rIn = knobArea.getWidth() * 0.5f + 1.0f, rOut = rIn + 4.0f;
    for (int i = 0; i <= highest - lowest; ++i)
    {
        const bool on = lowest + i == current;
        const auto at = labelCentre (i);
        const auto dir = (at - c) / at.getDistanceFrom (c);
        g.setColour (on ? colours::accent : colours::outline.brighter (0.3f));
        g.drawLine (c.x + dir.x * rIn, c.y + dir.y * rIn, c.x + dir.x * rOut, c.y + dir.y * rOut, on ? 2.0f : 1.2f);
        g.setColour (on ? colours::accent : (hover == i ? colours::text : colours::textDim));
        g.setFont (hudFont (on ? 10.5f : 9.5f, on));
        g.drawText (noteName (keylayout::noteFor (0, lowest + i)), Rectangle<float> (30.0f, 14.0f).withCentre (at), Justification::centred);
    }

    // Value between the chevrons.
    g.setColour (colours::accent);
    g.setFont (hudFont (17.0f, true));
    g.drawText (noteName (keylayout::noteFor (0, current)), valueArea, Justification::centred);

    auto chevron = [&] (Rectangle<float> r, bool left, int part) {
        const bool atEnd = left ? current <= lowest : current >= highest;
        const bool lit = ! atEnd && (hover == part || pressed == part);
        const auto ctr = r.getCentre();
        Path p;
        const float s = 5.0f;
        if (left)
            p.addTriangle (ctr.x + s * 0.6f, ctr.y - s, ctr.x + s * 0.6f, ctr.y + s, ctr.x - s * 0.8f, ctr.y);
        else
            p.addTriangle (ctr.x - s * 0.6f, ctr.y - s, ctr.x - s * 0.6f, ctr.y + s, ctr.x + s * 0.8f, ctr.y);
        g.setColour (atEnd ? colours::outline : (lit ? colours::accent : colours::text));
        g.fillPath (p);
        if (lit)
            strokeGlow (g, p, colours::accent, 1.0f, 0.35f);
    };
    chevron (downArea(), true, down);
    chevron (upArea(), false, up);
}

// ---- KeysView ---------------------------------------------------------------------------------

KeysView::KeysView (SamplerEditor& e) : editor (e), keyboard (keyState, e.proc.kit)
{
    keyState.addListener (this);
    keyboard.clearKeyMappings();          // the editor maps the computer keyboard itself
    keyboard.setWantsKeyboardFocus (false);
    playToggle.setButtonText (juce::String::fromUTF8 ("CH\xc6\xa0I PH\xc3\x8dM"));
    playToggle.setClickingTogglesState (true);
    playToggle.setTooltip (juce::String::fromUTF8 ("B\xe1\xba\xadt: n\xe1\xbb\x91t MIDI ch\xc6\xa1i ph\xc3\xadm (khi T\xc3\x81" "CH, n\xe1\xbb\x91t d\xc6\xb0\xe1\xbb\x9bi E2 v\xe1\xba\xabn ch\xc6\xa1i pad)"));
    splitToggle.setButtonText (juce::String::fromUTF8 ("T\xc3\x81" "CH"));
    splitToggle.setClickingTogglesState (true);
    splitToggle.setTooltip (juce::String::fromUTF8 ("N\xe1\xbb\x91t d\xc6\xb0\xe1\xbb\x9bi E2 ch\xc6\xa1i pad, t\xe1\xbb\xab E2 tr\xe1\xbb\x9f l\xc3\xaan ch\xc6\xa1i ph\xc3\xadm"));
    splitToggle.onClick = [this] { edit ([this] (KeysSettings& k) { k.split = splitToggle.getToggleState(); }); };
    addAndMakeVisible (splitToggle);
    clearSound.setButtonText (juce::String::fromUTF8 ("B\xe1\xbb\x8e \xc3\x82M"));
    clearSound.setTooltip (juce::String::fromUTF8 ("B\xe1\xbb\x8f \xc3\xa2m ri\xc3\xaang c\xe1\xbb\xa7" "a ph\xc3\xadm, ph\xc3\xadm m\xc6\xb0\xe1\xbb\xa3n \xc3\xa2m pad ngu\xe1\xbb\x93n"));
    clearSound.onClick = [this] {
        editor.proc.kit.clearPad (keysSlot);
        editor.proc.kit.clearKeyZones();
        refresh();
    };
    addAndMakeVisible (clearSound);
    playToggle.onClick = [this] { edit ([this] (KeysSettings& k) { k.enabled = playToggle.getToggleState(); }); };
    addAndMakeVisible (playToggle);
    multiToggle.setButtonText (juce::String::fromUTF8 ("\xc4\x90" "A M\xe1\xba\xaaU"));
    multiToggle.setClickingTogglesState (true);
    multiToggle.setTooltip (juce::String::fromUTF8 ("M\xe1\xbb\x97i n\xe1\xbb\x91t l\xe1\xba\xa5y pad g\xe1\xba\xa7n nh\xe1\xba\xa5t trong bank theo n\xe1\xbb\x91t g\xe1\xbb\x91" "c"));
    multiToggle.onClick = [this] { edit ([this] (KeysSettings& k) { k.multi = multiToggle.getToggleState(); }); };
    addAndMakeVisible (multiToggle);

    const String modeNames[] = { juce::String::fromUTF8 ("\xc4\x90" "A \xc3\x82M"), juce::String::fromUTF8 ("\xc4\x90\xc6\xa0N"), juce::String::fromUTF8 ("TR\xc6\xaf\xe1\xbb\xa2T") };
    const String modeTips[] = { juce::String::fromUTF8 ("Nhi\xe1\xbb\x81u n\xe1\xbb\x91t c\xc3\xb9ng l\xc3\xba" "c"), juce::String::fromUTF8 ("M\xe1\xbb\x99t n\xe1\xbb\x91t, \xc4\x91\xc3\xa1nh l\xe1\xba\xa1i t\xe1\xbb\xab \xc4\x91\xe1\xba\xa7u"), juce::String::fromUTF8 ("M\xe1\xbb\x99t n\xe1\xbb\x91t, n\xe1\xbb\x91t sau tr\xc6\xb0\xe1\xbb\xa3t t\xe1\xbb\xab n\xe1\xbb\x91t tr\xc6\xb0\xe1\xbb\x9b" "c (808)") };
    for (int i = 0; i < 3; ++i)
    {
        auto* b = modeButtons.add (new juce::TextButton (modeNames[i]));
        b->setTooltip (modeTips[i]);
        b->onClick = [this, i] { edit ([i] (KeysSettings& k) { k.mode = i; }); };
        addAndMakeVisible (b);
    }

    setupKnob (rootKnob, knobLook, 0.0, 127.0, 60.0, 1.0, "");
    rootKnob.textFromValueFunction = [] (double v) { return noteName ((int) v); };
    rootKnob.setTooltip (juce::String::fromUTF8 ("N\xe1\xbb\x91t ph\xc3\xa1t sample \xc4\x91\xc3\xbang cao \xc4\x91\xe1\xbb\x99 g\xe1\xbb\x91" "c"));
    rootKnob.onValueChange = [this] { edit ([this] (KeysSettings& k) { k.rootNote = (int) rootKnob.getValue(); }); };
    setupKnob (glideKnob, knobLook, 0.0, 2000.0, 60.0, 1.0, " ms");
    glideKnob.setSkewFactorFromMidPoint (150.0);
    glideKnob.onValueChange = [this] { edit ([this] (KeysSettings& k) { k.glideMs = (float) glideKnob.getValue(); }); };
    setupKnob (bendKnob, knobLook, 0.0, 24.0, 2.0, 1.0, " st");
    bendKnob.setTooltip (juce::String::fromUTF8 ("T\xe1\xba\xa7m pitch bend"));
    bendKnob.onValueChange = [this] { edit ([this] (KeysSettings& k) { k.bendRange = (int) bendKnob.getValue(); }); };
    for (auto* k : { &rootKnob, &glideKnob, &bendKnob })
        addAndMakeVisible (k);

    for (int i = 0; i < numScales; ++i)
        scaleBox.addItem (juce::String::fromUTF8 (scaleNameVi (i)), i + 1);

    folkPresetBtn.setButtonText (juce::String::fromUTF8 ("D\xc3\x82N T\xe1\xbb\x98" "C"));
    folkPresetBtn.setColour (juce::TextButton::buttonColourId, ui::colours::accent);
    folkPresetBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff0b0d11));
    folkPresetBtn.onClick = [this] {
        juce::PopupMenu menu;
        menu.addItem (1, juce::String::fromUTF8 ("\xc4\x90\xc3\xa0n nh\xe1\xbb\x8b (C\xc3\xb2)  -  Ng\xc5\xa9 cung Nam, Luy\xe1\xba\xbfn 85ms"));
        menu.addItem (2, juce::String::fromUTF8 ("\xc4\x90\xc3\xa0n tranh  -  Ng\xc5\xa9 cung B\xe1\xba\xaf" "c, Poly nh\xe1\xba\xa5n d\xc3\xa2y"));
        menu.addItem (3, juce::String::fromUTF8 ("\xc4\x90\xc3\xa0n b\xe1\xba\xa7u  -  Ng\xc5\xa9 cung Nam, Luy\xe1\xba\xbfn r\xe1\xbb\x99ng \xc2\xb1" "5 st"));
        menu.addItem (4, juce::String::fromUTF8 ("S\xc3\xa1o m\xc3\xa8o / Ti\xc3\xaau  -  Ng\xc5\xa9 cung O\xc3\xa1n, Luy\xe1\xba\xbfn h\xc6\xa1i"));
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&folkPresetBtn), [this] (int ch) {
            if (ch == 1)
                edit ([] (KeysSettings& k) { k.mode = 2; k.glideMs = 85.0f; k.bendRange = 2; k.scale = (int) Scale::PentaSouth; });
            else if (ch == 2)
                edit ([] (KeysSettings& k) { k.mode = 0; k.glideMs = 0.0f; k.bendRange = 2; k.scale = (int) Scale::PentaNorth; });
            else if (ch == 3)
                edit ([] (KeysSettings& k) { k.mode = 2; k.glideMs = 140.0f; k.bendRange = 5; k.scale = (int) Scale::PentaSouth; });
            else if (ch == 4)
                edit ([] (KeysSettings& k) { k.mode = 1; k.glideMs = 65.0f; k.bendRange = 3; k.scale = (int) Scale::PentaOan; });
        });
    };
    addAndMakeVisible (folkPresetBtn);

    loadSfzBtn.setButtonText (juce::String::fromUTF8 ("N\xe1\xba\xa0P .SFZ"));
    loadSfzBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff38bdf8));
    loadSfzBtn.onClick = [this] {
        sfzChooser = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("Ch\xe1\xbb\x8dn file nh\xe1\xba\xa1" "c c\xe1\xbb\xa5 .sfz"),
                                                          juce::File(), "*.sfz");
        sfzChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc) {
                const auto f = fc.getResult();
                if (f.existsAsFile() && editor.proc.kit.loadSfz (f) > 0)
                    refresh();
            });
    };
    addAndMakeVisible (loadSfzBtn);
    scaleBox.onChange = [this] { edit ([this] (KeysSettings& k) { k.scale = scaleBox.getSelectedId() - 1; }); };
    const char* keyNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int i = 0; i < 12; ++i)
        keyBox.addItem (keyNames[i], i + 1);
    keyBox.onChange = [this] { edit ([this] (KeysSettings& k) { k.scaleKey = keyBox.getSelectedId() - 1; }); };
    addAndMakeVisible (scaleBox);
    addAndMakeVisible (keyBox);

    relKeyBtn.setColour (juce::TextButton::textColourOffId, ui::colours::brass);
    relKeyBtn.onClick = [this] {
        const auto k = editor.proc.kit.getKeys();
        int rk = 0, rs = 0;
        if (relativeKeyScale (k.scaleKey, k.scale, rk, rs))
            edit ([rk, rs] (KeysSettings& ks) { ks.scaleKey = rk; ks.scale = rs; });
    };
    addAndMakeVisible (relKeyBtn);

    chordTypeBtn.setButtonText (juce::String::fromUTF8 ("3 N\xe1\xbb\x90T"));
    chordTypeBtn.onClick = [this] {
        chordType = chordType == 3 ? 7 : (chordType == 7 ? 9 : 3);
        chordTypeBtn.setButtonText (chordType == 3 ? juce::String::fromUTF8 ("3 N\xe1\xbb\x90T")
                                  : (chordType == 7 ? juce::String::fromUTF8 ("B\xe1\xba\xac" "C 7")
                                                    : juce::String::fromUTF8 ("B\xe1\xba\xac" "C 9")));
        updateSmartChords();
    };
    addAndMakeVisible (chordTypeBtn);

    chordInvBtn.setButtonText (juce::String::fromUTF8 ("G\xe1\xbb\x90" "C"));
    chordInvBtn.onClick = [this] {
        chordInv = (chordInv + 1) % 3;
        chordInvBtn.setButtonText (chordInv == 0 ? juce::String::fromUTF8 ("G\xe1\xbb\x90" "C")
                                 : (chordInv == 1 ? juce::String::fromUTF8 ("\xc4\x90\xe1\xba\xa2O 1")
                                                  : juce::String::fromUTF8 ("\xc4\x90\xe1\xba\xa2O 2")));
        updateSmartChords();
    };
    addAndMakeVisible (chordInvBtn);

    for (int i = 0; i < 7; ++i)
    {
        auto& b = chordBtns[(size_t) i];
        b.setWantsKeyboardFocus (false);
        b.onStateChange = [this, i] {
            if (chordBtns[(size_t) i].isDown())
                triggerSmartChord (i);
            else if (activeChordIdx == i)
                releaseSmartChord();
        };
        addAndMakeVisible (b);
    }

    for (int i = 0; i < numOutputs; ++i)
        outBox.addItem (i == 0 ? String ("1-2") : String (i * 2 + 1) + "-" + String (i * 2 + 2), i + 1);
    outBox.setTooltip (juce::String::fromUTF8 ("\xc4\x90\xe1\xba\xa7u ra ri\xc3\xaang c\xe1\xbb\xa7" "a PH\xc3\x8dM (Out 7 = 13-14 cho template 8 track FL)"));
    outBox.onChange = [this] { edit ([this] (KeysSettings& k) { k.output = outBox.getSelectedId() - 1; }); };
    addAndMakeVisible (outBox);

    setupCaption (rootLabel, juce::String::fromUTF8 ("N\xe1\xbb\x90T G\xe1\xbb\x90" "C"));
    setupCaption (glideLabel, juce::String::fromUTF8 ("L\xc6\xaf\xe1\xbb\x9aT"));
    setupCaption (bendLabel, juce::String::fromUTF8 ("U\xe1\xbb\x90N"));
    setupCaption (scaleLabel, "THANG");
    setupCaption (keyLabel, juce::String::fromUTF8 ("T\xc3\x94NG"));
    setupCaption (modeLabel, juce::String::fromUTF8 ("CH\xe1\xba\xbe \xc4\x90\xe1\xbb\x98"));
    setupCaption (outLabel, juce::String::fromUTF8 ("\xc4\x90\xe1\xba\xa6U RA"));
    for (auto* l : { &rootLabel, &glideLabel, &bendLabel, &scaleLabel, &keyLabel, &modeLabel, &outLabel })
        addAndMakeVisible (l);

    detectButton.setButtonText (juce::String::fromUTF8 ("D\xc3\x92 N\xe1\xbb\x90T G\xe1\xbb\x90" "C"));
    detectButton.setTooltip (juce::String::fromUTF8 ("N\xe1\xbb\x91t g\xe1\xbb\x91" "c theo cao \xc4\x91\xe1\xbb\x99 d\xc3\xb2 \xc4\x91\xc6\xb0\xe1\xbb\xa3" "c c\xe1\xbb\xa7" "a sample"));
    detectButton.onClick = [this] {
        const auto* smp = editor.proc.kit.getSample (soundSlot());
        if (smp == nullptr)
            return;
        const int root = rootNoteFor (smp->info);
        if (root >= 0)
            edit ([root] (KeysSettings& k) { k.rootNote = root; });
    };
    addAndMakeVisible (detectButton);

    octave.getOctave = [this] { return editor.getKeyOctave(); };
    octave.setOctave = [this] (int o) { editor.setKeyOctave (o); };
    octave.setRange (keylayout::minOctave, keylayout::maxOctave);
    octave.setTip (juce::String::fromUTF8 ("Qu\xc3\xa3ng c\xe1\xbb\xa7" "a ph\xc3\xadm ch\xe1\xbb\xaf: xoay knob ho\xe1\xba\xb7" "c l\xc4\x83n chu\xe1\xbb\x99t, b\xe1\xba\xa5m t\xc3\xaan qu\xc3\xa3ng \xc4\x91\xe1\xbb\x83 nh\xe1\xba\xa3y, Z / X xu\xe1\xbb\x91ng / l\xc3\xaan"));
    addAndMakeVisible (octave);
    followSong.setButtonText (juce::String::fromUTF8 ("THEO T\xc3\x94NG B\xc3\x80I"));
    followSong.setClickingTogglesState (true);
    followSong.setTooltip (juce::String::fromUTF8 ("Kh\xc3\xb3" "a ph\xc3\xadm theo t\xc3\xb4ng c\xe1\xbb\xa7" "a b\xc3\xa0i (\xc3\xb4 t\xc3\xb4ng tr\xc3\xaan c\xc3\xb9ng); thang T\xe1\xba\xaeT th\xc3\xac theo tr\xc6\xb0\xe1\xbb\x9fng / th\xe1\xbb\xa9 c\xe1\xbb\xa7" "a b\xc3\xa0i"));
    followSong.onClick = [this] { edit ([this] (KeysSettings& k) { k.followSong = followSong.getToggleState(); }); };
    addAndMakeVisible (followSong);
    keyboard.lettersFrom = [this] { return editor.getKeyOctave() >= 0 ? keylayout::noteFor (0, editor.getKeyOctave()) : -1; };

    addAndMakeVisible (keyboard);
    refresh();
    octaveChanged();
}

void KeysView::octaveChanged()
{
    const int from = keylayout::noteFor (0, editor.getKeyOctave());
    octave.update();
    // Keep the letter keys' notes on screen.
    const int span = juce::jmax (12, (int) (keyboard.getWidth() / juce::jmax (1.0f, keyboard.getKeyWidth()) * 12.0f / 7.0f) - 2);
    const int lowest = keyboard.getLowestVisibleKey();
    if (from < lowest || from + 18 > lowest + span)
        keyboard.setLowestVisibleKey (juce::jmax (21, from - 12));
    keyboard.repaint();
}

KeysView::~KeysView()
{
    keyState.removeListener (this);
}

int KeysView::soundSlot() const
{
    auto& kit = editor.proc.kit;
    if (kit.keyZoneCount() > 0)
        return keyZoneBase;
    return kit.getPath (keysSlot).isNotEmpty() ? keysSlot : kit.getKeys().sourcePad;
}

void KeysView::pressNote (int note, float velocity)
{
    keyState.noteOn (1, note, velocity);
}

void KeysView::releaseNote (int note)
{
    keyState.noteOff (1, note, 0.0f);
}

void KeysView::handleNoteOn (juce::MidiKeyboardState*, int, int note, float velocity)
{
    editor.proc.playKey (note, velocity);
}

void KeysView::handleNoteOff (juce::MidiKeyboardState*, int, int note, float)
{
    editor.proc.playKey (note, 0.0f);
}

void KeysView::setHover (bool on)
{
    hover = on;
    repaint();
}

void KeysView::usePaths (const juce::StringArray& paths)
{
    setHover (false);
    editor.assignKeysPaths (paths);
    refresh();
}

bool KeysView::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("file:");
}

void KeysView::itemDropped (const SourceDetails& d)
{
    juce::StringArray paths;
    paths.addLines (d.description.toString().fromFirstOccurrenceOf ("file:", false, false));
    paths.removeEmptyStrings();
    if (! paths.isEmpty())
        usePaths (paths);
}

bool KeysView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (isAudioFile (juce::File (f)) || juce::File (f).isDirectory())
            return true;
    return false;
}

void KeysView::filesDropped (const juce::StringArray& files, int, int)
{
    usePaths (files);
}

void KeysView::paintOverChildren (juce::Graphics& g)
{
    if (! hover)
        return;
    g.setColour (colours::accent.withAlpha (0.12f));
    g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), 8.0f);
    g.setColour (colours::accent);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), 8.0f, 2.0f);
    g.setFont (hudFont (16.0f, true));
    g.drawText (juce::String::fromUTF8 ("\xc3\x82M CHO PH\xc3\x8dM"), getLocalBounds(), juce::Justification::centred);
}

void KeysView::edit (const std::function<void (KeysSettings&)>& change)
{
    if (updating)
        return;
    auto k = editor.proc.kit.getKeys();
    change (k);
    editor.proc.kit.setKeys (k);
    refresh();
}

void KeysView::usePad (int pad)
{
    edit ([pad] (KeysSettings& k) { k.sourcePad = pad; });
}

void KeysView::refresh()
{
    const juce::ScopedValueSetter<bool> svs (updating, true);
    const auto& k = editor.proc.kit.getKeys();
    playToggle.setToggleState (k.enabled, juce::dontSendNotification);
    multiToggle.setToggleState (k.multi, juce::dontSendNotification);
    splitToggle.setToggleState (k.split, juce::dontSendNotification);
    splitToggle.setEnabled (k.enabled);
    const bool ownSound = editor.proc.kit.getPath (keysSlot).isNotEmpty() || editor.proc.kit.keyZoneCount() > 0;
    followSong.setToggleState (k.followSong, juce::dontSendNotification);
    clearSound.setEnabled (ownSound);
    multiToggle.setEnabled (! ownSound);
    for (int i = 0; i < modeButtons.size(); ++i)
        modeButtons[i]->setToggleState (i == k.mode, juce::dontSendNotification);
    if (! rootKnob.isMouseButtonDown())
        rootKnob.setValue (k.rootNote, juce::dontSendNotification);
    if (! glideKnob.isMouseButtonDown())
        glideKnob.setValue (k.glideMs, juce::dontSendNotification);
    if (! bendKnob.isMouseButtonDown())
        bendKnob.setValue (k.bendRange, juce::dontSendNotification);
    glideKnob.setEnabled (k.mode != 0);
    scaleBox.setSelectedId (k.scale + 1, juce::dontSendNotification);
    keyBox.setSelectedId (k.scaleKey + 1, juce::dontSendNotification);
    keyBox.setEnabled (k.scale != 0 && ! k.followSong);
    updateSmartChords();
    outBox.setSelectedId (juce::jlimit (0, numOutputs - 1, k.output) + 1, juce::dontSendNotification);
    const auto* smp = editor.proc.kit.getSample (soundSlot());
    detectButton.setEnabled (smp != nullptr && (smp->info.note >= 0.0f || smp->info.keyTonic >= 0));
    keyboard.repaint();
    repaint();
}

juce::Rectangle<float> KeysView::faceArea() const
{
    return { 0.0f, 0.0f, (float) getWidth(), (float) getHeight() - juce::jmin (250.0f, (float) getHeight() * 0.4f) };
}

void KeysView::paint (juce::Graphics& g)
{
    const auto face = faceArea();
    const auto style = styleOf (Family::Pitch);
    drawFaceplate (g, face, style);

    const int pad = soundSlot();
    const String name = pad >= keysSlot ? editor.proc.keysSoundName() : editor.proc.kit.getName (pad);
    g.setColour (style.ink);
    g.setFont (hudFont (13.0f, true));
    const String source = pad >= keysSlot ? String() : juce::String::fromUTF8 ("PAD ") + bankName (pad / padsPerBank) + String (pad % padsPerBank + 1) + juce::String::fromUTF8 ("  \xc2\xb7  ");
    const String label = name.isNotEmpty() ? source + name : String();
    g.drawText (juce::String::fromUTF8 ("PH\xc3\x8dM"), face.reduced (24.0f, 12.0f).removeFromTop (22.0f), juce::Justification::centredLeft);

    // Source sample on a glass screen, in the space under the controls.
    const auto screen = juce::Rectangle<float> (24.0f, 250.0f, face.getWidth() - 48.0f, face.getBottom() - 250.0f - 22.0f);
    if (screen.getHeight() > 50.0f)
    {
        drawGlass (g, screen);
        if (const auto* sample = editor.proc.kit.getSample (pad))
        {
            const auto inner = screen.reduced (6.0f);
            const auto& pk = sample->peaks;
            const int n = (int) pk.size() / 2;
            const float mid = inner.getCentreY(), half = inner.getHeight() * 0.5f;
            g.setColour (juce::Colour (0xffb9a8ff).withAlpha (0.85f));
            for (int x = 0; x < (int) inner.getWidth(); ++x)
            {
                const int a = (int) ((float) x / inner.getWidth() * (float) n);
                const int b = juce::jmax (a + 1, (int) ((float) (x + 1) / inner.getWidth() * (float) n));
                float lo = 0.0f, hi = 0.0f;
                for (int i = a; i < b && i < n; ++i)
                {
                    lo = juce::jmin (lo, pk[(size_t) i * 2]);
                    hi = juce::jmax (hi, pk[(size_t) i * 2 + 1]);
                }
                g.drawVerticalLine ((int) inner.getX() + x, mid - hi * half, mid - lo * half + 1.0f);
            }
            const auto& p = editor.proc.kit.getPad (pad);
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.fillRect (inner.withWidth (p.start * inner.getWidth()));
            g.fillRect (inner.withTrimmedLeft (p.end * inner.getWidth()));
        }
    }

    if (label.isNotEmpty() && screen.getHeight() > 50.0f)
    {
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.setFont (hudFont (12.0f, true));
        g.drawText (label, screen.reduced (12.0f, 8.0f).removeFromTop (18.0f), juce::Justification::centredLeft);
    }

    const auto kb = juce::Rectangle<float> (0.0f, face.getBottom() + 12.0f, (float) getWidth(), (float) getHeight() - face.getBottom() - 12.0f);
    drawHudPanel (g, kb, false, 8.0f);
}

void KeysView::resized()
{
    const auto face = faceArea().toNearestInt().reduced (24, 12);
    playToggle.setBounds (face.getRight() - 150, face.getY(), 150, 28);
    splitToggle.setBounds (playToggle.getX() - 8 - 70, face.getY(), 70, 28);
    multiToggle.setBounds (splitToggle.getX() - 8 - 100, face.getY(), 100, 28);
    folkPresetBtn.setBounds (multiToggle.getX() - 8 - 74, face.getY(), 74, 28);
    loadSfzBtn.setBounds (folkPresetBtn.getX() - 6 - 72, face.getY(), 72, 28);
    clearSound.setBounds (loadSfzBtn.getX() - 6 - 76, face.getY(), 76, 28);

    auto body = face.withTrimmedTop (44);
    auto modeRow = body.removeFromTop (30);
    modeLabel.setBounds (modeRow.removeFromLeft (70));
    for (auto* b : modeButtons)
    {
        b->setBounds (modeRow.removeFromLeft (92).reduced (2, 0));
    }
    modeRow.removeFromLeft (16);
    detectButton.setBounds (modeRow.removeFromLeft (110).reduced (2, 0)); // root note from the analysis
    outBox.setBounds (modeRow.removeFromRight (84).reduced (0, 2));
    outLabel.setBounds (modeRow.removeFromRight (58));
    body.removeFromTop (12);

    auto right = body.removeFromRight (juce::jmin (190, body.getWidth() / 3));
    const int cw = body.getWidth() / 3;
    const int knobSize = juce::jmin (cw, 116, body.getHeight() - 30);
    auto place = [&] (juce::Label& l, juce::Slider& s, int i) {
        l.setBounds (body.getX() + i * cw, body.getY() + 6, cw, 18);
        s.setBounds (juce::Rectangle<int> (body.getX() + i * cw, body.getY() + 26, cw, knobSize).withSizeKeepingCentre (knobSize, knobSize));
    };
    place (rootLabel, rootKnob, 0);
    place (glideLabel, glideKnob, 1);
    place (bendLabel, bendKnob, 2);

    right.removeFromTop (6);
    right.setHeight (juce::jmin (right.getHeight(), 200));
    scaleLabel.setBounds (right.removeFromTop (18));
    scaleBox.setBounds (right.removeFromTop (28).reduced (8, 1));
    right.removeFromTop (8);
    keyLabel.setBounds (right.removeFromTop (18));
    auto keyRow = right.removeFromTop (28).reduced (8, 1);
    if (relKeyBtn.isVisible())
    {
        relKeyBtn.setBounds (keyRow.removeFromRight (66).reduced (1, 0));
        keyRow.removeFromRight (4);
    }
    keyBox.setBounds (keyRow);
    right.removeFromTop (6);
    followSong.setBounds (right.removeFromTop (26).reduced (8, 0));

    auto lower = juce::Rectangle<int> (0, (int) faceArea().getBottom() + 6, getWidth(), getHeight() - (int) faceArea().getBottom() - 6)
                     .reduced (12, 6);
    // Smart Diatonic Chord I-VII strip directly above the scale-locked keyboard.
    auto chordRow = lower.removeFromTop (28);
    chordTypeBtn.setBounds (chordRow.removeFromLeft (60).reduced (2, 1));
    chordInvBtn.setBounds (chordRow.removeFromLeft (56).reduced (2, 1));
    chordRow.removeFromLeft (4);
    const int cbw = chordRow.getWidth() / 7;
    for (int i = 0; i < 7; ++i)
        chordBtns[(size_t) i].setBounds (chordRow.removeFromLeft (cbw).reduced (2, 1));
    lower.removeFromTop (4);

    octave.setBounds (lower.removeFromLeft (136));
    lower.removeFromLeft (8);
    keyboard.setBounds (lower);
    keyboard.setKeyWidth (juce::jmax (14.0f, (float) lower.getWidth() / 29.0f));
    octaveChanged();

    applyInk (*this, styleOf (Family::Pitch).ink);
}

void KeysView::updateSmartChords()
{
    const auto k = editor.proc.kit.getKeys();
    int rk = 0, rs = 0;
    if (relativeKeyScale (k.scaleKey, k.scale, rk, rs))
    {
        relKeyBtn.setVisible (true);
        relKeyBtn.setButtonText (juce::String::fromUTF8 ("\xe2\x86\x94 ") + juce::String (noteNameShort (rk))
                                 + (rs == (int) Scale::Major || rs == (int) Scale::PentaMajor ? " Maj" : " Min"));
    }
    else
    {
        relKeyBtn.setVisible (false);
    }
    const int oct = juce::jlimit (2, 6, editor.getKeyOctave());
    for (int i = 0; i < 7; ++i)
    {
        const auto ch = buildDiatonicChord (k.scaleKey, k.scale, i, chordType, chordInv, oct);
        chordBtns[(size_t) i].setButtonText (juce::String (ch.roman) + " " + juce::String (ch.name));
    }
}

void KeysView::triggerSmartChord (int degIndex)
{
    releaseSmartChord();
    const auto k = editor.proc.kit.getKeys();
    const int oct = juce::jlimit (2, 6, editor.getKeyOctave());
    const auto ch = buildDiatonicChord (k.scaleKey, k.scale, degIndex, chordType, chordInv, oct);
    activeChordIdx = degIndex;
    activeChordCount = ch.noteCount;
    for (int j = 0; j < ch.noteCount; ++j)
    {
        activeChordNotes[(size_t) j] = ch.midiNotes[(size_t) j];
        keyState.noteOn (1, ch.midiNotes[(size_t) j], 0.85f);
    }
}

void KeysView::releaseSmartChord()
{
    for (int j = 0; j < activeChordCount; ++j)
        keyState.noteOff (1, activeChordNotes[(size_t) j], 0.0f);
    activeChordCount = 0;
    activeChordIdx = -1;
}
// ---- StretchView -------------------------------------------------------------------------------

StretchView::StretchView (SamplerEditor& e) : editor (e)
{
    const String names[] = { juce::String::fromUTF8 ("B\xc4\x82NG"), "BEAT", juce::String::fromUTF8 ("GI\xe1\xbb\xae T\xc3\x94NG"), juce::String::fromUTF8 ("GI\xe1\xbb\x8cNG"), juce::String::fromUTF8 ("H\xe1\xba\xa0T") };
    const String tips[] = { juce::String::fromUTF8 ("Nhanh th\xc3\xac cao, ch\xe1\xba\xadm th\xc3\xac tr\xe1\xba\xa7m, nh\xc6\xb0 b\xc4\x83ng c\xe1\xbb\x91i"), juce::String::fromUTF8 ("Gi\xe1\xbb\xaf nguy\xc3\xaan t\xe1\xbb\xabng nh\xc3\xa1t, d\xe1\xbb\x9di theo nh\xe1\xbb\x8bp m\xe1\xbb\x9bi"),
                            juce::String::fromUTF8 ("\xc4\x90\xe1\xbb\x95i tempo kh\xc3\xb4ng \xc4\x91\xe1\xbb\x95i cao \xc4\x91\xe1\xbb\x99"), juce::String::fromUTF8 ("Cho gi\xe1\xbb\x8dng h\xc3\xa1t: gi\xe1\xbb\xaf m\xc3\xa0u gi\xe1\xbb\x8dng khi \xc4\x91\xe1\xbb\x95i cao \xc4\x91\xe1\xbb\x99"),
                            juce::String::fromUTF8 ("M\xc3\xa2y h\xe1\xba\xa1t: k\xc3\xa9o d\xc3\xa0i, \xc4\x91\xe1\xba\xa3o, \xc4\x91\xc3\xb3ng b\xc4\x83ng") };
    for (int i = 0; i < numStretchModes; ++i)
    {
        auto* b = modeButtons.add (new juce::TextButton (names[i]));
        b->setTooltip (tips[i]);
        b->onClick = [this, i] { edit ([i] (PadSettings& p) { p.stretch = i; }); };
        addAndMakeVisible (b);
    }

    auto toggle = [this] (juce::TextButton& b, const String& text, const String& tip, std::function<void (PadSettings&, bool)> set) {
        b.setButtonText (text);
        b.setTooltip (tip);
        b.setClickingTogglesState (true);
        b.onClick = [this, &b, set] {
            const bool on = b.getToggleState();
            edit ([set, on] (PadSettings& p) { set (p, on); });
        };
        addAndMakeVisible (b);
    };
    toggle (syncToggle, juce::String::fromUTF8 ("THEO NH\xe1\xbb\x8aP"), juce::String::fromUTF8 ("Theo tempo c\xe1\xbb\xa7" "a DAW (ho\xe1\xba\xb7" "c tempo b\xc3\xa0i)"), [] (PadSettings& p, bool on) { p.sync = on; });
    toggle (keyToggle, juce::String::fromUTF8 ("THEO T\xc3\x94NG"), juce::String::fromUTF8 ("D\xe1\xbb\x9di v\xe1\xbb\x81 t\xc3\xb4ng b\xc3\xa0i, \xc4\x91\xc6\xb0\xe1\xbb\x9dng ng\xe1\xba\xafn nh\xe1\xba\xa5t"), [] (PadSettings& p, bool on) { p.followKey = on; });
    toggle (reverseToggle, juce::String::fromUTF8 ("\xc4\x90\xe1\xba\xa2O"), juce::String::fromUTF8 ("H\xe1\xba\xa1t ph\xc3\xa1t ng\xc6\xb0\xe1\xbb\xa3" "c"), [] (PadSettings& p, bool on) { p.grain.reverse = on; });
    toggle (freezeToggle, juce::String::fromUTF8 ("\xc4\x90\xc3\x93NG B\xc4\x82NG"), juce::String::fromUTF8 ("M\xe1\xbb\x8di h\xe1\xba\xa1t l\xe1\xba\xa5y t\xe1\xbb\xab \xc4\x91i\xe1\xbb\x83m S"), [] (PadSettings& p, bool on) { p.grain.freeze = on; });

    setupKnob (bpmKnob, knobLook, 39.0, 240.0, 39.0, 0.1, "");
    bpmKnob.setSkewFactorFromMidPoint (110.0);
    bpmKnob.textFromValueFunction = [this] (double v) {
        if (v >= 39.95)
            return String (v, 1);
        const auto st = editor.proc.kit.getStretchState (editor.getSelectedPad());
        return st.sourceBpm > 0.0 ? "AUTO " + String (st.sourceBpm, 1) : String ("AUTO");
    };
    bpmKnob.valueFromTextFunction = [] (const String& t) { return t.getDoubleValue() < 40.0 ? 39.0 : t.getDoubleValue(); };
    bpmKnob.setTooltip (juce::String::fromUTF8 ("Tempo g\xe1\xbb\x91" "c c\xe1\xbb\xa7" "a sample. Tr\xc3\xa1i h\xe1\xba\xbft = t\xe1\xbb\xb1 d\xc3\xb2"));
    bpmKnob.onValueChange = [this] {
        const double v = bpmKnob.getValue();
        edit ([v] (PadSettings& p) { p.sourceBpm = v < 39.95 ? 0.0f : (float) v; });
    };
    setupKnob (sizeKnob, knobLook, 10.0, 500.0, 80.0, 1.0, " ms");
    sizeKnob.setSkewFactorFromMidPoint (80.0);
    sizeKnob.onValueChange = [this] { const auto v = (float) sizeKnob.getValue(); edit ([v] (PadSettings& p) { p.grain.sizeMs = v; }); };
    setupKnob (densityKnob, knobLook, 1.0, 8.0, 4.0, 0.1, "x");
    densityKnob.onValueChange = [this] { const auto v = (float) densityKnob.getValue(); edit ([v] (PadSettings& p) { p.grain.density = v; }); };
    setupKnob (spreadKnob, knobLook, 0.0, 100.0, 10.0, 1.0, " %");
    spreadKnob.onValueChange = [this] { const auto v = (float) spreadKnob.getValue() / 100.0f; edit ([v] (PadSettings& p) { p.grain.spread = v; }); };
    for (auto* k : { &bpmKnob, &sizeKnob, &densityKnob, &spreadKnob })
        addAndMakeVisible (k);

    setupCaption (modeLabel, juce::String::fromUTF8 ("CH\xe1\xba\xbe \xc4\x90\xe1\xbb\x98"));
    modeLabel.setJustificationType (juce::Justification::centredLeft);
    setupCaption (bpmLabel, juce::String::fromUTF8 ("BPM G\xe1\xbb\x90" "C"));
    setupCaption (sizeLabel, juce::String::fromUTF8 ("H\xe1\xba\xa0T"));
    setupCaption (densityLabel, juce::String::fromUTF8 ("M\xe1\xba\xacT \xc4\x90\xe1\xbb\x98"));
    setupCaption (spreadLabel, juce::String::fromUTF8 ("T\xe1\xba\xa2N"));
    for (auto* l : { &modeLabel, &bpmLabel, &sizeLabel, &densityLabel, &spreadLabel })
        addAndMakeVisible (l);
}

void StretchView::edit (const std::function<void (PadSettings&)>& change)
{
    if (updating)
        return;
    const int pad = editor.getSelectedPad();
    auto p = editor.proc.kit.getPad (pad);
    change (p);
    editor.proc.kit.setPad (pad, p);
    refresh();
}

void StretchView::refresh()
{
    const juce::ScopedValueSetter<bool> svs (updating, true);
    const auto& p = editor.proc.kit.getPad (editor.getSelectedPad());
    for (int i = 0; i < modeButtons.size(); ++i)
        modeButtons[i]->setToggleState (i == p.stretch, juce::dontSendNotification);
    syncToggle.setToggleState (p.sync, juce::dontSendNotification);
    keyToggle.setToggleState (p.followKey, juce::dontSendNotification);
    reverseToggle.setToggleState (p.grain.reverse, juce::dontSendNotification);
    freezeToggle.setToggleState (p.grain.freeze, juce::dontSendNotification);
    if (! bpmKnob.isMouseButtonDown())
        bpmKnob.setValue (p.sourceBpm > 0.0f ? (double) p.sourceBpm : 39.0, juce::dontSendNotification);
    bpmKnob.updateText();
    if (! sizeKnob.isMouseButtonDown())
        sizeKnob.setValue (p.grain.sizeMs, juce::dontSendNotification);
    if (! densityKnob.isMouseButtonDown())
        densityKnob.setValue (p.grain.density, juce::dontSendNotification);
    if (! spreadKnob.isMouseButtonDown())
        spreadKnob.setValue (p.grain.spread * 100.0, juce::dontSendNotification);

    const bool grain = p.stretch == (int) StretchMode::Grain;
    for (juce::Component* c : { (juce::Component*) &sizeKnob, (juce::Component*) &densityKnob, (juce::Component*) &spreadKnob,
                                (juce::Component*) &sizeLabel, (juce::Component*) &densityLabel, (juce::Component*) &spreadLabel,
                                (juce::Component*) &reverseToggle, (juce::Component*) &freezeToggle })
        c->setVisible (grain);
    repaint();
}

void StretchView::setInk (juce::Colour c)
{
    ink = c;
    applyInk (*this, c);
    repaint();
}

void StretchView::paint (juce::Graphics& g)
{
    // Readout: where the pad goes (tempo, key shift), on a small glass screen.
    const auto screen = juce::Rectangle<float> ((float) getWidth() - 230.0f, 44.0f, 230.0f, 74.0f);
    drawGlass (g, screen);
    const int pad = editor.getSelectedPad();
    const auto st = editor.proc.kit.getStretchState (pad);
    const auto& p = editor.proc.kit.getPad (pad);
    const auto* smp = editor.proc.kit.getSample (pad);
    auto r = screen.reduced (12.0f, 8.0f);

    g.setFont (hudFont (17.0f, true));
    g.setColour (colours::accent);
    String tempoLine = "--";
    if (p.sync && st.sourceBpm > 0.0)
        tempoLine = String (st.sourceBpm, 1) + juce::String::fromUTF8 (" \xe2\x86\x92 ") + String (editor.proc.kit.currentTempo(), 1);
    else if (st.sourceBpm > 0.0)
        tempoLine = String (st.sourceBpm, 1);
    g.drawText (tempoLine + " BPM", r.removeFromTop (26.0f), juce::Justification::centredLeft);

    g.setFont (hudFont (12.0f, true));
    g.setColour (colours::text);
    String keyText;
    if (smp != nullptr && smp->info.keyTonic >= 0)
        keyText = String (pitchClassName (smp->info.keyTonic)) + (smp->info.keyMinor ? "m" : "");
    else if (smp != nullptr && smp->info.note >= 0.0f)
        keyText = noteName ((int) std::lround (smp->info.note));
    const double semis = std::round (st.semitones * 10.0) / 10.0;
    String line = (keyText.isNotEmpty() ? keyText + juce::String::fromUTF8 ("  \xc2\xb7  ") : String())
                  + (semis > 0.0 ? "+" : "") + String (semis, std::abs (semis - std::round (semis)) > 0.01 ? 1 : 0) + " st";
    if (std::abs (st.timeRatio - 1.0) > 1.0e-3)
        line << juce::String::fromUTF8 ("  \xc2\xb7  x") << String (1.0 / st.timeRatio, 2);
    g.drawText (line, r.removeFromTop (18.0f), juce::Justification::centredLeft);
    if (st.rendering)
    {
        g.setColour (colours::hot);
        g.setFont (hudFont (10.5f, true));
        g.drawText (juce::String::fromUTF8 ("\xc4\x90" "ANG N\xe1\xba\xa4U"), r.removeFromTop (16.0f), juce::Justification::centredLeft);
    }
}

void StretchView::resized()
{
    auto r = getLocalBounds();
    auto row = r.removeFromTop (30);
    modeLabel.setBounds (row.removeFromLeft (70));
    const int bw = juce::jmin (100, row.getWidth() / numStretchModes);
    for (auto* b : modeButtons)
        b->setBounds (row.removeFromLeft (bw).reduced (2, 0));
    r.removeFromTop (14);

    auto bottom = r.removeFromBottom (30);
    for (auto* b : { &syncToggle, &keyToggle, &reverseToggle, &freezeToggle })
    {
        b->setBounds (bottom.removeFromLeft (112).reduced (2, 0));
        bottom.removeFromLeft (4);
    }
    r.removeFromBottom (10);

    auto knobs = r.withTrimmedTop (84); // under the readout
    const int cw = juce::jmin (120, knobs.getWidth() / 4);
    const int size = juce::jmax (40, juce::jmin (cw - 16, knobs.getHeight() - 20 - 22, 100));
    auto place = [&] (juce::Label& l, juce::Slider& s, int i) {
        l.setBounds (knobs.getX() + i * cw, knobs.getY(), cw, 18);
        s.setBounds (knobs.getX() + i * cw + (cw - size - 16) / 2, knobs.getY() + 20, size + 16, size + 22);
    };
    place (bpmLabel, bpmKnob, 0);
    place (sizeLabel, sizeKnob, 1);
    place (densityLabel, densityKnob, 2);
    place (spreadLabel, spreadKnob, 3);
}

// ---- SongBar -----------------------------------------------------------------------------------

SongBar::SongBar (SamplerEditor& e) : editor (e)
{
    tempo.setSliderStyle (juce::Slider::LinearBar);
    tempo.setRange (40.0, 240.0, 0.1);
    tempo.setTextValueSuffix (" BPM");
    tempo.setTooltip (juce::String::fromUTF8 ("Tempo b\xc3\xa0i khi DAW kh\xc3\xb4ng g\xe1\xbb\xadi tempo"));
    tempo.setColour (juce::Slider::trackColourId, colours::accent.withAlpha (0.25f));
    tempo.setColour (juce::Slider::textBoxTextColourId, colours::text);
    tempo.setColour (juce::Slider::textBoxOutlineColourId, colours::outline);
    tempo.onValueChange = [this] {
        if (updating)
            return;
        auto sg = editor.proc.kit.getSong();
        sg.tempo = tempo.getValue();
        editor.proc.kit.setSong (sg);
    };
    addAndMakeVisible (tempo);

    keyBox.addItem (juce::String::fromUTF8 ("\xe2\x80\x93"), 1);
    for (int k = 0; k < 12; ++k)
    {
        keyBox.addItem (pitchClassName (k), 2 + k * 2);
        keyBox.addItem (String (pitchClassName (k)) + "m", 3 + k * 2);
    }
    keyBox.setTooltip (juce::String::fromUTF8 ("T\xc3\xb4ng b\xc3\xa0i: pad b\xe1\xba\xadt THEO T\xc3\x94NG d\xe1\xbb\x9di v\xe1\xbb\x81 \xc4\x91\xc3\xa2y"));
    keyBox.onChange = [this] {
        if (updating)
            return;
        auto sg = editor.proc.kit.getSong();
        const int id = keyBox.getSelectedId();
        sg.key = id <= 1 ? -1 : (id - 2) / 2;
        sg.minor = id > 1 && (id - 2) % 2 == 1;
        editor.proc.kit.setSong (sg);
    };
    addAndMakeVisible (keyBox);
    relKeyBtn.setColour (juce::TextButton::textColourOffId, colours::brass);
    relKeyBtn.setTooltip (juce::String::fromUTF8 ("Chuy\xe1\xbb\x83n nhanh sang \xc3\xa2m giai song song (Relative Major / Minor)"));
    relKeyBtn.onClick = [this] {
        auto sg = editor.proc.kit.getSong();
        if (sg.key < 0) return;
        sg.key = (sg.key + (sg.minor ? 3 : 9)) % 12;
        sg.minor = ! sg.minor;
        editor.proc.kit.setSong (sg);
        refresh();
    };
    addAndMakeVisible (relKeyBtn);
    refresh();
}

void SongBar::refresh()
{
    const juce::ScopedValueSetter<bool> svs (updating, true);
    const auto& sg = editor.proc.kit.getSong();
    const double host = editor.proc.getHostBpm();
    tempo.setEnabled (host <= 0.0);
    if (! tempo.isMouseButtonDown())
        tempo.setValue (host > 0.0 ? host : sg.tempo, juce::dontSendNotification);
    shownHost = host;
    keyBox.setSelectedId (sg.key < 0 ? 1 : 2 + sg.key * 2 + (sg.minor ? 1 : 0), juce::dontSendNotification);
    if (sg.key >= 0)
    {
        const int rk = (sg.key + (sg.minor ? 3 : 9)) % 12;
        relKeyBtn.setVisible (true);
        relKeyBtn.setButtonText (juce::String::fromUTF8 ("\xe2\x86\x94 ") + String (pitchClassName (rk)) + (sg.minor ? "" : "m"));
    }
    else
    {
        relKeyBtn.setVisible (false);
    }
    resized();
}

void SongBar::poll()
{
    if (std::abs (editor.proc.getHostBpm() - shownHost) > 1.0e-6)
        refresh();
}

void SongBar::resized()
{
    auto r = getLocalBounds();
    tempo.setBounds (r.removeFromLeft (r.getWidth() * 46 / 100).reduced (0, 2));
    r.removeFromLeft (4);
    if (relKeyBtn.isVisible() && r.getWidth() > 92)
    {
        relKeyBtn.setBounds (r.removeFromRight (46).reduced (0, 2));
        r.removeFromRight (3);
    }
    keyBox.setBounds (r.reduced (0, 2));
}

// ---- FxView ------------------------------------------------------------------------------------

namespace
{
    const dsp::ModuleInfo* infoFor (const std::string& key)
    {
        const int i = dsp::moduleIndexForKey (key);
        return i >= 0 ? &dsp::moduleRegistry()[(size_t) i] : nullptr;
    }

    String formatSpec (dsp::Unit unit, float v)
    {
        using dsp::Unit;
        switch (unit)
        {
            case Unit::Db: return String (v, 1) + " dB";
            case Unit::Hz: return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : String (juce::roundToInt (v)) + " Hz";
            case Unit::Ms: return v < 10.0f ? String (v, 1) + " ms" : String (juce::roundToInt (v)) + " ms";
            case Unit::Seconds: return String (v, 2) + " s";
            case Unit::Percent: return String (juce::roundToInt (v)) + " %";
            case Unit::Ratio: return String (v, 1) + ":1";
            case Unit::Semitones: return (v > 0.04f ? "+" : "") + String (v, 1) + " st";
            case Unit::Cents: return String (juce::roundToInt (v)) + " ct";
            case Unit::Q: return String (v, 2);
            case Unit::Integer: return String (juce::roundToInt (v));
            case Unit::None:
            case Unit::Choice:
            case Unit::Toggle:
            default: return String (v, 2);
        }
    }

    void setupBar (juce::Slider& s, double lo, double hi, double step)
    {
        s.setSliderStyle (juce::Slider::LinearBar);
        s.setRange (lo, hi, step);
        s.setColour (juce::Slider::trackColourId, colours::accent.withAlpha (0.25f));
        s.setColour (juce::Slider::textBoxTextColourId, colours::text);
        s.setColour (juce::Slider::textBoxOutlineColourId, colours::outline);
    }

    constexpr int fxPerPage = 12;
}

FxView::FxView (SamplerEditor& e) : editor (e)
{
    const String targets[] = { "PAD", "BUS A", "BUS B" };
    const String targetTips[] = { juce::String::fromUTF8 ("FX ri\xc3\xaang c\xe1\xbb\xa7" "a pad"), juce::String::fromUTF8 ("Bus g\xe1\xbb\xadi A, m\xe1\xba\xb7" "c \xc4\x91\xe1\xbb\x8bnh reverb, ra \xc4\x91\xe1\xba\xa7u ra ch\xc3\xadnh"),
                                  juce::String::fromUTF8 ("Bus g\xe1\xbb\xadi B, m\xe1\xba\xb7" "c \xc4\x91\xe1\xbb\x8bnh delay, ra \xc4\x91\xe1\xba\xa7u ra ch\xc3\xadnh") };
    for (int i = 0; i < 3; ++i)
    {
        auto* b = targetButtons.add (new juce::TextButton (targets[i]));
        b->setTooltip (targetTips[i]);
        b->onClick = [this, i] { target = i; slot = 0; page = 0; refresh(); };
        addAndMakeVisible (b);
    }
    for (int i = 0; i < fxSlotsPerPad; ++i)
    {
        auto* b = slotButtons.add (new juce::TextButton ("+"));
        b->onClick = [this, i] {
            const auto s = current();
            if (s[(size_t) i].key.empty() || i == slot)
                chooseModule (i);
            slot = i;
            page = 0;
            refresh();
        };
        b->setTooltip (juce::String::fromUTF8 ("B\xe1\xba\xa5m l\xe1\xba\xa1i \xc4\x91\xe1\xbb\x83 \xc4\x91\xe1\xbb\x95i module"));
        addAndMakeVisible (b);
    }
    onToggle.setButtonText (juce::String::fromUTF8 ("B\xe1\xba\xacT"));
    onToggle.setClickingTogglesState (true);
    onToggle.onClick = [this] {
        if (updating)
            return;
        auto s = current();
        s[(size_t) slot].on = onToggle.getToggleState();
        store (s);
    };
    removeButton.setButtonText (juce::String::fromUTF8 ("G\xe1\xbb\xa0"));
    removeButton.onClick = [this] {
        auto s = current();
        s[(size_t) slot] = FxSlotSettings {};
        store (s);
    };
    prevPage.setButtonText ("<");
    prevPage.onClick = [this] { page = juce::jmax (0, page - 1); refresh(); };
    nextPage.setButtonText (">");
    nextPage.onClick = [this] { ++page; refresh(); };
    for (auto* b : { &onToggle, &removeButton, &prevPage, &nextPage })
        addAndMakeVisible (b);

    auto setupSend = [this] (juce::Slider& s, juce::Label& l, const String& name, int k) {
        setupBar (s, 0.0, 100.0, 1.0);
        s.setTextValueSuffix (" %");
        s.onValueChange = [this, &s, k] {
            if (updating)
                return;
            const int pad = editor.getSelectedPad();
            auto fx = editor.proc.kit.getFx (pad);
            fx.send[(size_t) k] = (float) s.getValue() / 100.0f;
            editor.proc.kit.setFx (pad, fx);
        };
        setupCaption (l, name);
        addAndMakeVisible (s);
        addAndMakeVisible (l);
    };
    setupSend (sendA, sendALabel, juce::String::fromUTF8 ("G\xe1\xbb\xacI A"), 0);
    setupSend (sendB, sendBLabel, juce::String::fromUTF8 ("G\xe1\xbb\xacI B"), 1);
    setupCaption (emptyLabel, juce::String::fromUTF8 ("TR\xe1\xbb\x90NG"));
    addChildComponent (emptyLabel);
}

std::array<FxSlotSettings, fxSlotsPerPad> FxView::current() const
{
    if (target == 0)
        return editor.proc.kit.getFx (editor.getSelectedPad()).slots;
    return editor.proc.kit.getSendFx (target - 1);
}

void FxView::store (const std::array<FxSlotSettings, fxSlotsPerPad>& s)
{
    if (target == 0)
    {
        const int pad = editor.getSelectedPad();
        auto fx = editor.proc.kit.getFx (pad);
        fx.slots = s;
        editor.proc.kit.setFx (pad, fx);
    }
    else
        editor.proc.kit.setSendFx (target - 1, s);
    refresh();
}

void FxView::chooseModule (int index)
{
    juce::PopupMenu menu;
    const auto& keys = padFxKeys();
    for (size_t i = 0; i < keys.size(); ++i)
        if (const auto* info = infoFor (keys[i]))
            menu.addItem ((int) i + 1, String::fromUTF8 (info->name));
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (slotButtons[index]),
                        [safe = juce::Component::SafePointer<FxView> (this), index] (int result) {
                            if (safe == nullptr || result <= 0)
                                return;
                            auto s = safe->current();
                            s[(size_t) index] = defaultFxSlot (padFxKeys()[(size_t) result - 1]);
                            safe->slot = index;
                            safe->page = 0;
                            safe->store (s);
                        });
}

void FxView::setValue (int index, float v)
{
    if (updating)
        return;
    auto s = current();
    if (s[(size_t) slot].key.empty())
        return;
    s[(size_t) slot].values[(size_t) index] = v;
    if (target == 0)
    {
        const int pad = editor.getSelectedPad();
        auto fx = editor.proc.kit.getFx (pad);
        fx.slots = s;
        editor.proc.kit.setFx (pad, fx);
    }
    else
        editor.proc.kit.setSendFx (target - 1, s);
}

void FxView::rebuild()
{
    for (auto& c : controls)
        if (c->knob != nullptr)
            c->knob->setLookAndFeel (nullptr);
    controls.clear();

    const auto s = current()[(size_t) slot];
    const auto* info = infoFor (s.key);
    if (info == nullptr)
        return;
    const int n = juce::jmin ((int) info->params.size(), maxFxParams);
    const int pages = juce::jmax (1, (n + fxPerPage - 1) / fxPerPage);
    page = juce::jlimit (0, pages - 1, page);
    for (int j = page * fxPerPage; j < juce::jmin (n, (page + 1) * fxPerPage); ++j)
    {
        const auto& spec = info->params[(size_t) j];
        auto c = std::make_unique<Control>();
        c->index = j;
        setupCaption (c->caption, String::fromUTF8 (spec.label));
        c->caption.setFont (hudFont (10.5f, true));
        addAndMakeVisible (c->caption);
        if (spec.unit == dsp::Unit::Choice)
        {
            c->box = std::make_unique<juce::ComboBox>();
            const auto items = juce::StringArray::fromTokens (String::fromUTF8 (spec.choices), "|", {});
            for (int k = 0; k < items.size(); ++k)
                c->box->addItem (items[k], k + 1);
            c->box->onChange = [this, j, box = c->box.get()] { setValue (j, (float) (box->getSelectedId() - 1)); };
            addAndMakeVisible (*c->box);
        }
        else if (spec.unit == dsp::Unit::Toggle)
        {
            c->toggle = std::make_unique<juce::TextButton> (juce::String::fromUTF8 ("B\xe1\xba\xacT"));
            c->toggle->setClickingTogglesState (true);
            c->toggle->onClick = [this, j, t = c->toggle.get()] { setValue (j, t->getToggleState() ? 1.0f : 0.0f); };
            addAndMakeVisible (*c->toggle);
        }
        else
        {
            c->knob = std::make_unique<juce::Slider>();
            auto& k = *c->knob;
            setupKnob (k, knobLook, spec.min, spec.max, s.values[(size_t) j], spec.step, "");
            k.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 72, 16);
            if (spec.centre > spec.min && spec.centre < spec.max)
                k.setSkewFactorFromMidPoint (spec.centre);
            else if (spec.unit == dsp::Unit::Hz && spec.min > 0.0f)
                k.setSkewFactorFromMidPoint (std::sqrt (spec.min * spec.max));
            const auto unit = spec.unit;
            k.textFromValueFunction = [unit] (double v) { return formatSpec (unit, (float) v); };
            k.valueFromTextFunction = [] (const String& t) { return t.retainCharacters ("0123456789.-").getDoubleValue(); };
            k.updateText();
            k.onValueChange = [this, j, &k] { setValue (j, (float) k.getValue()); };
            k.setDoubleClickReturnValue (true, spec.def);
            addAndMakeVisible (k);
        }
        controls.push_back (std::move (c));
    }
    applyInk (*this, ink);
    layoutControls();
}

void FxView::refresh()
{
    const juce::ScopedValueSetter<bool> svs (updating, true);
    const int pad = editor.getSelectedPad();
    const auto s = current();
    slot = juce::jlimit (0, fxSlotsPerPad - 1, slot);
    for (int i = 0; i < targetButtons.size(); ++i)
        targetButtons[i]->setToggleState (i == target, juce::dontSendNotification);
    for (int i = 0; i < slotButtons.size(); ++i)
    {
        const auto* info = infoFor (s[(size_t) i].key);
        slotButtons[i]->setButtonText (info != nullptr ? String (i + 1) + "  " + String::fromUTF8 (info->name) : String ("+"));
        slotButtons[i]->setToggleState (i == slot, juce::dontSendNotification);
        slotButtons[i]->setAlpha (info != nullptr && ! s[(size_t) i].on ? 0.5f : 1.0f);
    }
    const auto& sel = s[(size_t) slot];
    const bool has = ! sel.key.empty();
    onToggle.setToggleState (sel.on, juce::dontSendNotification);
    for (auto* b : { &onToggle, &removeButton })
        b->setVisible (has);
    emptyLabel.setVisible (! has);

    for (juce::Component* c : { (juce::Component*) &sendA, (juce::Component*) &sendB, (juce::Component*) &sendALabel,
                                (juce::Component*) &sendBLabel })
        c->setVisible (target == 0);
    const auto& fx = editor.proc.kit.getFx (pad);
    if (! sendA.isMouseButtonDown())
        sendA.setValue (fx.send[0] * 100.0, juce::dontSendNotification);
    if (! sendB.isMouseButtonDown())
        sendB.setValue (fx.send[1] * 100.0, juce::dontSendNotification);

    const auto* info = infoFor (sel.key);
    const int n = info != nullptr ? juce::jmin ((int) info->params.size(), maxFxParams) : 0;
    const int pages = juce::jmax (1, (n + fxPerPage - 1) / fxPerPage);
    page = juce::jlimit (0, pages - 1, page);
    prevPage.setVisible (pages > 1);
    nextPage.setVisible (pages > 1);
    prevPage.setEnabled (page > 0);
    nextPage.setEnabled (page < pages - 1);

    const String id = String (target) + "|" + String (target == 0 ? pad : -1) + "|" + String (slot) + "|" + String (sel.key) + "|" + String (page);
    if (id != builtFor)
    {
        builtFor = id;
        rebuild();
    }
    for (auto& c : controls)
    {
        const float v = sel.values[(size_t) c->index];
        if (c->knob != nullptr && ! c->knob->isMouseButtonDown())
            c->knob->setValue (v, juce::dontSendNotification);
        if (c->box != nullptr)
            c->box->setSelectedId (juce::roundToInt (v) + 1, juce::dontSendNotification);
        if (c->toggle != nullptr)
            c->toggle->setToggleState (v > 0.5f, juce::dontSendNotification);
    }
    repaint();
}

void FxView::setInk (juce::Colour c)
{
    ink = c;
    applyInk (*this, c);
    repaint();
}

void FxView::paint (juce::Graphics& g)
{
    g.setColour (ink.withAlpha (0.25f));
    g.drawHorizontalLine (70, 0.0f, (float) getWidth());
}

void FxView::resized()
{
    auto r = getLocalBounds();
    auto row = r.removeFromTop (26);
    for (auto* b : targetButtons)
    {
        b->setBounds (row.removeFromLeft (64).reduced (2, 0));
    }
    auto sends = row.removeFromRight (juce::jmin (row.getWidth() - 8, 260));
    const int half = sends.getWidth() / 2;
    auto a = sends.removeFromLeft (half);
    sendALabel.setBounds (a.removeFromLeft (46));
    sendA.setBounds (a.reduced (2, 2));
    sendBLabel.setBounds (sends.removeFromLeft (46));
    sendB.setBounds (sends.reduced (2, 2));

    r.removeFromTop (8);
    row = r.removeFromTop (26);
    auto tools = row.removeFromRight (176);
    nextPage.setBounds (tools.removeFromRight (28).reduced (1, 0));
    prevPage.setBounds (tools.removeFromRight (28).reduced (1, 0));
    tools.removeFromRight (6);
    removeButton.setBounds (tools.removeFromRight (50).reduced (2, 0));
    onToggle.setBounds (tools.removeFromRight (58).reduced (2, 0));
    const int sw = row.getWidth() / fxSlotsPerPad;
    for (auto* b : slotButtons)
        b->setBounds (row.removeFromLeft (sw).reduced (2, 0));
    layoutControls();
}

void FxView::layoutControls()
{
    auto body = getLocalBounds().withTrimmedTop (80);
    emptyLabel.setBounds (body.withHeight (40));
    const int cols = 6, rows = 2;
    const int cw = body.getWidth() / cols, ch = body.getHeight() / rows;
    for (size_t i = 0; i < controls.size(); ++i)
    {
        auto& c = *controls[i];
        auto cell = juce::Rectangle<int> (body.getX() + (int) (i % cols) * cw, body.getY() + (int) (i / cols) * ch, cw, ch).reduced (2, 2);
        c.caption.setBounds (cell.removeFromTop (16));
        if (c.knob != nullptr)
        {
            const int size = juce::jmin (cell.getWidth(), cell.getHeight() - 16);
            c.knob->setBounds (cell.withSizeKeepingCentre (juce::jmax (cell.getWidth(), size), size + 16).withY (cell.getY()));
        }
        if (c.box != nullptr)
            c.box->setBounds (cell.withSizeKeepingCentre (cell.getWidth() - 4, 24));
        if (c.toggle != nullptr)
            c.toggle->setBounds (cell.withSizeKeepingCentre (juce::jmin (cell.getWidth() - 4, 64), 24));
    }
}

// ---- ModView -----------------------------------------------------------------------------------

ModView::ModView (SamplerEditor& e) : editor (e)
{
    const String shapes[] = { "SIN", juce::String::fromUTF8 ("TAM GI\xc3\x81" "C"), juce::String::fromUTF8 ("R\xc4\x82NG C\xc6\xaf" "A"), juce::String::fromUTF8 ("VU\xc3\x94NG"), juce::String::fromUTF8 ("NG\xe1\xba\xaaU NHI\xc3\x8aN") };
    const String divisions[] = { "4 BAR", "2 BAR", "1 BAR", "1/2", "1/4", "1/8", "1/16", "1/32" };
    for (int n = 0; n < 2; ++n)
    {
        auto& l = lfo[(size_t) n];
        for (int i = 0; i < 5; ++i)
            l.shape.addItem (shapes[i], i + 1);
        l.shape.onChange = [this, n] {
            const int v = lfo[(size_t) n].shape.getSelectedId() - 1;
            edit ([n, v] (PadSettings& p) { p.lfo[(size_t) n].shape = v; });
        };
        setupBar (l.rate, 0.05, 30.0, 0.01);
        l.rate.setSkewFactorFromMidPoint (2.0);
        l.rate.setTextValueSuffix (" Hz");
        l.rate.onValueChange = [this, n] {
            const auto v = (float) lfo[(size_t) n].rate.getValue();
            edit ([n, v] (PadSettings& p) { p.lfo[(size_t) n].rateHz = v; });
        };
        l.sync.setButtonText (juce::String::fromUTF8 ("NH\xe1\xbb\x8aP"));
        l.sync.setTooltip (juce::String::fromUTF8 ("T\xe1\xbb\x91" "c \xc4\x91\xe1\xbb\x99 theo tempo b\xc3\xa0i"));
        l.sync.setClickingTogglesState (true);
        l.sync.onClick = [this, n] {
            const bool on = lfo[(size_t) n].sync.getToggleState();
            edit ([n, on] (PadSettings& p) { p.lfo[(size_t) n].sync = on; });
        };
        for (int i = 0; i < 8; ++i)
            l.division.addItem (divisions[i], i + 1);
        l.division.onChange = [this, n] {
            const int v = lfo[(size_t) n].division.getSelectedId() - 1;
            edit ([n, v] (PadSettings& p) { p.lfo[(size_t) n].division = v; });
        };
        l.retrig.setButtonText (juce::String::fromUTF8 ("T\xe1\xbb\xaa \xc4\x90\xe1\xba\xa6U"));
        l.retrig.setTooltip (juce::String::fromUTF8 ("Ch\xe1\xba\xa1y l\xe1\xba\xa1i t\xe1\xbb\xab \xc4\x91\xe1\xba\xa7u m\xe1\xbb\x97i n\xe1\xbb\x91t"));
        l.retrig.setClickingTogglesState (true);
        l.retrig.onClick = [this, n] {
            const bool on = lfo[(size_t) n].retrig.getToggleState();
            edit ([n, on] (PadSettings& p) { p.lfo[(size_t) n].retrigger = on; });
        };
        for (juce::Component* c : { (juce::Component*) &l.shape, (juce::Component*) &l.rate, (juce::Component*) &l.sync,
                                    (juce::Component*) &l.division, (juce::Component*) &l.retrig })
            addAndMakeVisible (c);

        auto& en = env[(size_t) n];
        setupBar (en.attack, 0.0, 5000.0, 0.1);
        en.attack.setSkewFactorFromMidPoint (100.0);
        en.attack.textFromValueFunction = [] (double v) { return "A " + formatSpec (dsp::Unit::Ms, (float) v); };
        en.attack.valueFromTextFunction = [] (const String& t) { return t.retainCharacters ("0123456789.").getDoubleValue(); };
        en.attack.onValueChange = [this, n] {
            const auto v = (float) env[(size_t) n].attack.getValue();
            edit ([n, v] (PadSettings& p) { p.modEnv[(size_t) n].attackMs = v; });
        };
        setupBar (en.decay, 5.0, 10000.0, 1.0);
        en.decay.setSkewFactorFromMidPoint (500.0);
        en.decay.textFromValueFunction = [] (double v) { return "D " + formatSpec (dsp::Unit::Ms, (float) v); };
        en.decay.valueFromTextFunction = [] (const String& t) { return t.retainCharacters ("0123456789.").getDoubleValue(); };
        en.decay.onValueChange = [this, n] {
            const auto v = (float) env[(size_t) n].decay.getValue();
            edit ([n, v] (PadSettings& p) { p.modEnv[(size_t) n].decayMs = v; });
        };
        addAndMakeVisible (en.attack);
        addAndMakeVisible (en.decay);
    }

    const String sources[] = { juce::String::fromUTF8 ("\xe2\x80\x93"), "LFO 1", "LFO 2", juce::String::fromUTF8 ("\xc4\x90" "B 1"), juce::String::fromUTF8 ("\xc4\x90" "B 2"), juce::String::fromUTF8 ("L\xe1\xbb\xb0" "C NH\xe1\xba\xa4N"), "MOD WHEEL", "AFTERTOUCH",
                               juce::String::fromUTF8 ("NG\xe1\xba\xaaU NHI\xc3\x8aN"), "MACRO 1", "MACRO 2", "MACRO 3", "MACRO 4" };
    const String targets[] = { juce::String::fromUTF8 ("\xe2\x80\x93"), juce::String::fromUTF8 ("CAO \xc4\x90\xe1\xbb\x98"), juce::String::fromUTF8 ("C\xe1\xba\xaeT T\xe1\xba\xa6N"), juce::String::fromUTF8 ("\xc3\x82M L\xc6\xaf\xe1\xbb\xa2NG"), "PAN", juce::String::fromUTF8 ("C\xe1\xbb\x98NG H\xc6\xaf\xe1\xbb\x9eNG"), juce::String::fromUTF8 ("\xc4\x90I\xe1\xbb\x82M \xc4\x90\xe1\xba\xa6U") };
    for (int k = 0; k < modRoutesPerPad; ++k)
    {
        auto& rt = route[(size_t) k];
        for (int i = 0; i < numModSources; ++i)
            rt.source.addItem (sources[i], i + 1);
        for (int i = 0; i < numModTargets; ++i)
            rt.target.addItem (targets[i], i + 1);
        rt.source.onChange = [this, k] {
            const int v = route[(size_t) k].source.getSelectedId() - 1;
            edit ([k, v] (PadSettings& p) { p.mod[(size_t) k].source = v; });
        };
        rt.target.onChange = [this, k] {
            const int v = route[(size_t) k].target.getSelectedId() - 1;
            edit ([k, v] (PadSettings& p) { p.mod[(size_t) k].target = v; });
        };
        setupBar (rt.amount, -100.0, 100.0, 1.0);
        rt.amount.setTextValueSuffix (" %");
        rt.amount.setDoubleClickReturnValue (true, 0.0);
        rt.amount.onValueChange = [this, k] {
            const auto v = (float) route[(size_t) k].amount.getValue() / 100.0f;
            edit ([k, v] (PadSettings& p) { p.mod[(size_t) k].amount = v; });
        };
        addAndMakeVisible (rt.source);
        addAndMakeVisible (rt.target);
        addAndMakeVisible (rt.amount);
    }
}

void ModView::edit (const std::function<void (PadSettings&)>& change)
{
    if (updating)
        return;
    const int pad = editor.getSelectedPad();
    auto p = editor.proc.kit.getPad (pad);
    change (p);
    editor.proc.kit.setPad (pad, p);
    refresh();
}

void ModView::refresh()
{
    const juce::ScopedValueSetter<bool> svs (updating, true);
    const auto& p = editor.proc.kit.getPad (editor.getSelectedPad());
    for (size_t n = 0; n < 2; ++n)
    {
        auto& l = lfo[n];
        l.shape.setSelectedId (p.lfo[n].shape + 1, juce::dontSendNotification);
        if (! l.rate.isMouseButtonDown())
            l.rate.setValue (p.lfo[n].rateHz, juce::dontSendNotification);
        l.sync.setToggleState (p.lfo[n].sync, juce::dontSendNotification);
        l.division.setSelectedId (p.lfo[n].division + 1, juce::dontSendNotification);
        l.retrig.setToggleState (p.lfo[n].retrigger, juce::dontSendNotification);
        l.rate.setVisible (! p.lfo[n].sync);
        l.division.setVisible (p.lfo[n].sync);
        if (! env[n].attack.isMouseButtonDown())
            env[n].attack.setValue (p.modEnv[n].attackMs, juce::dontSendNotification);
        if (! env[n].decay.isMouseButtonDown())
            env[n].decay.setValue (p.modEnv[n].decayMs, juce::dontSendNotification);
    }
    for (size_t k = 0; k < route.size(); ++k)
    {
        route[k].source.setSelectedId (p.mod[k].source + 1, juce::dontSendNotification);
        route[k].target.setSelectedId (p.mod[k].target + 1, juce::dontSendNotification);
        if (! route[k].amount.isMouseButtonDown())
            route[k].amount.setValue (p.mod[k].amount * 100.0, juce::dontSendNotification);
    }
    repaint();
}

void ModView::setInk (juce::Colour c)
{
    ink = c;
    applyInk (*this, c);
    repaint();
}

void ModView::paint (juce::Graphics& g)
{
    g.setColour (ink);
    g.setFont (hudFont (11.0f, true));
    const String names[] = { "LFO 1", "LFO 2", juce::String::fromUTF8 ("\xc4\x90" "B 1"), juce::String::fromUTF8 ("\xc4\x90" "B 2"), "1", "2", "3", "4" };
    const int rowH = juce::jmin (32, getHeight() / 8);
    for (int i = 0; i < 8; ++i)
        g.drawText (names[i], 0, i * rowH, 54, rowH - 6, juce::Justification::centredLeft);
    g.setColour (ink.withAlpha (0.25f));
    g.drawHorizontalLine (4 * rowH - 3, 0.0f, (float) getWidth());
}

void ModView::resized()
{
    const int rowH = juce::jmin (32, getHeight() / 8);
    auto rowAt = [&] (int i) { return juce::Rectangle<int> (58, i * rowH, getWidth() - 58, rowH - 6); };
    for (int n = 0; n < 2; ++n)
    {
        auto r = rowAt (n);
        auto& l = lfo[(size_t) n];
        const int w = r.getWidth();
        l.shape.setBounds (r.removeFromLeft (w * 26 / 100).reduced (2, 0));
        auto rate = r.removeFromLeft (w * 32 / 100).reduced (2, 0);
        l.rate.setBounds (rate);
        l.division.setBounds (rate);
        l.sync.setBounds (r.removeFromLeft (w * 18 / 100).reduced (2, 0));
        l.retrig.setBounds (r.reduced (2, 0));

        r = rowAt (2 + n);
        auto& en = env[(size_t) n];
        en.attack.setBounds (r.removeFromLeft (r.getWidth() / 2).reduced (2, 0));
        en.decay.setBounds (r.reduced (2, 0));
    }
    for (int k = 0; k < modRoutesPerPad; ++k)
    {
        auto r = rowAt (4 + k);
        const int w = r.getWidth();
        auto& rt = route[(size_t) k];
        rt.source.setBounds (r.removeFromLeft (w * 34 / 100).reduced (2, 0));
        rt.target.setBounds (r.removeFromLeft (w * 32 / 100).reduced (2, 0));
        rt.amount.setBounds (r.reduced (2, 0));
    }
}

// ---- LayerView ---------------------------------------------------------------------------------

LayerView::LayerView (SamplerEditor& e) : editor (e)
{
    for (int i = 0; i < maxLayers; ++i)
    {
        auto& s = range[(size_t) i];
        s.setSliderStyle (juce::Slider::TwoValueHorizontal);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setRange (0.0, 127.0, 1.0);
        s.setColour (juce::Slider::trackColourId, colours::accent.withAlpha (0.5f));
        s.setTooltip (juce::String::fromUTF8 ("L\xe1\xbb\xb1" "c nh\xe1\xba\xa5n ch\xc6\xa1i l\xe1\xbb\x9bp n\xc3\xa0y"));
        s.onValueChange = [this, i] { editRange (i); };
        addAndMakeVisible (s);

        auto& o = openButtons[(size_t) i];
        o.setButtonText (juce::String::fromUTF8 ("M\xe1\xbb\x9e"));
        o.onClick = [this, i] {
            chooser = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("Ch\xe1\xbb\x8dn sample"), juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe = juce::Component::SafePointer<LayerView> (this), i] (const juce::FileChooser& fc) {
                                      if (safe != nullptr && fc.getResult().existsAsFile())
                                          safe->assign (i, fc.getResult());
                                  });
        };
        addAndMakeVisible (o);
        auto& c = clearButtons[(size_t) i];
        c.setButtonText ("X");
        c.onClick = [this, i] { editor.proc.kit.clearLayer (editor.getSelectedPad(), i); refresh(); };
        if (i > 0)
            addAndMakeVisible (c);
    }
}

void LayerView::assign (int layer, const juce::File& file)
{
    if (! isAudioFile (file))
        return;
    if (layer == 0)
        editor.assignFiles (editor.getSelectedPad(), juce::StringArray (file.getFullPathName()));
    else
        editor.proc.kit.assignLayer (editor.getSelectedPad(), layer, file);
    refresh();
}

void LayerView::editRange (int layer)
{
    if (updating)
        return;
    const int pad = editor.getSelectedPad();
    auto p = editor.proc.kit.getPad (pad);
    auto& s = range[(size_t) layer];
    p.layerVel[(size_t) layer].lo = juce::roundToInt (s.getMinValue());
    p.layerVel[(size_t) layer].hi = juce::roundToInt (s.getMaxValue());
    editor.proc.kit.setPad (pad, p);
    repaint();
}

juce::Rectangle<int> LayerView::rowArea (int layer) const
{
    const int rowH = juce::jmin (48, getHeight() / maxLayers);
    return { 0, layer * rowH, getWidth(), rowH - 8 };
}

int LayerView::rowAt (int y) const
{
    for (int i = 0; i < maxLayers; ++i)
        if (rowArea (i).expanded (0, 4).contains (rowArea (i).getX() + 1, y))
            return i;
    return -1;
}

void LayerView::refresh()
{
    const juce::ScopedValueSetter<bool> svs (updating, true);
    const auto& p = editor.proc.kit.getPad (editor.getSelectedPad());
    for (int i = 0; i < maxLayers; ++i)
    {
        auto& s = range[(size_t) i];
        if (! s.isMouseButtonDown())
            s.setMinAndMaxValues (p.layerVel[(size_t) i].lo, p.layerVel[(size_t) i].hi, juce::dontSendNotification);
        if (i > 0)
            clearButtons[(size_t) i].setEnabled (editor.proc.kit.getLayerPath (editor.getSelectedPad(), i).isNotEmpty());
    }
    repaint();
}

void LayerView::setInk (juce::Colour c)
{
    ink = c;
    applyInk (*this, c);
    repaint();
}

void LayerView::paint (juce::Graphics& g)
{
    const int pad = editor.getSelectedPad();
    const auto& p = editor.proc.kit.getPad (pad);
    for (int i = 0; i < maxLayers; ++i)
    {
        auto r = rowArea (i);
        g.setColour (juce::Colour (0x22000000));
        g.fillRoundedRectangle (r.toFloat(), 4.0f);
        g.setColour (ink.withAlpha (0.3f));
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 4.0f, 1.0f);

        r.reduce (10, 0);
        g.setColour (ink);
        g.setFont (hudFont (13.0f, true));
        g.drawText (String (i + 1), r.removeFromLeft (20), juce::Justification::centredLeft);

        String name;
        bool loaded = true;
        if (i == 0)
        {
            name = editor.proc.kit.getName (pad);
            loaded = editor.proc.kit.getSample (pad) != nullptr;
        }
        else
        {
            const auto path = editor.proc.kit.getLayerPath (pad, i);
            name = path.isNotEmpty() ? juce::File (path).getFileNameWithoutExtension() : String();
            loaded = editor.proc.kit.getLayerSample (pad, i) != nullptr;
        }
        g.setFont (hudFont (12.0f));
        g.setColour (name.isEmpty() ? colours::textDim : (loaded ? colours::text : colours::hot));
        const auto nameArea = r.withRight (range[(size_t) i].getX() - 76);
        g.drawText (name.isEmpty() ? juce::String::fromUTF8 ("\xe2\x80\x93") : name, nameArea, juce::Justification::centredLeft, true);

        g.setColour (ink);
        g.setFont (hudFont (11.0f, true));
        g.drawText (String (p.layerVel[(size_t) i].lo) + juce::String::fromUTF8 ("\xe2\x80\x93") + String (p.layerVel[(size_t) i].hi),
                    juce::Rectangle<int> (range[(size_t) i].getX() - 72, r.getY(), 68, r.getHeight()), juce::Justification::centredRight);
    }
}

void LayerView::resized()
{
    for (int i = 0; i < maxLayers; ++i)
    {
        auto r = rowArea (i).reduced (8, 0);
        auto clear = r.removeFromRight (30);
        clearButtons[(size_t) i].setBounds (clear.withSizeKeepingCentre (28, 24));
        openButtons[(size_t) i].setBounds (r.removeFromRight (52).withSizeKeepingCentre (48, 24));
        r.removeFromRight (6);
        range[(size_t) i].setBounds (r.removeFromRight (juce::jmin (170, r.getWidth() / 3)).withSizeKeepingCentre (juce::jmin (170, r.getWidth() / 3), 24));
    }
}

bool LayerView::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("file:");
}

void LayerView::itemDropped (const SourceDetails& d)
{
    juce::StringArray paths;
    paths.addLines (d.description.toString().fromFirstOccurrenceOf ("file:", false, false));
    int row = rowAt (d.localPosition.y);
    for (const auto& path : paths)
    {
        if (row < 0 || row >= maxLayers)
            break;
        assign (row++, juce::File (path));
    }
}

bool LayerView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (isAudioFile (juce::File (f)))
            return true;
    return false;
}

void LayerView::filesDropped (const juce::StringArray& files, int, int y)
{
    int row = rowAt (y);
    for (const auto& f : files)
    {
        if (row < 0 || row >= maxLayers)
            break;
        if (isAudioFile (juce::File (f)))
            assign (row++, juce::File (f));
    }
}

// ---- MacroStrip --------------------------------------------------------------------------------

MacroStrip::MacroStrip (SamplerProcessor& p) : proc (p)
{
    for (int i = 0; i < numMacros; ++i)
    {
        auto& k = knobs[(size_t) i];
        k.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 50, 16);
        k.setLookAndFeel (&knobLook);
        k.setTooltip (juce::String::fromUTF8 ("Chu\xe1\xbb\x99t ph\xe1\xba\xa3i: h\xe1\xbb\x8d" "c MIDI"));
        k.onMenu = [this, i] {
            juce::PopupMenu menu;
            const bool learning = proc.getLearning() == i;
            menu.addItem (1, learning ? juce::String::fromUTF8 ("HU\xe1\xbb\xb6 H\xe1\xbb\x8c" "C") : juce::String::fromUTF8 ("H\xe1\xbb\x8c" "C MIDI"));
            const int cc = proc.getMacroCC (i);
            if (cc >= 0)
                menu.addItem (2, juce::String::fromUTF8 ("B\xe1\xbb\x8e CC ") + String (cc));
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (knobs[(size_t) i]),
                                [safe = juce::Component::SafePointer<MacroStrip> (this), i, learning] (int r) {
                                    if (safe == nullptr)
                                        return;
                                    if (r == 1)
                                        safe->proc.learnMacro (learning ? -1 : i);
                                    if (r == 2)
                                        safe->proc.clearMacroCC (i);
                                    safe->updateCaptions();
                                });
        };
        addAndMakeVisible (k);
        attachments[(size_t) i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.state, ids::macro[i], k);
        k.textFromValueFunction = [] (double v) { return String (juce::roundToInt (v * 100.0)) + " %"; };
        k.updateText();
        setupCaption (captions[(size_t) i], "M" + String (i + 1));
        addAndMakeVisible (captions[(size_t) i]);
    }
    updateCaptions();
    startTimerHz (8);
}

MacroStrip::~MacroStrip()
{
    stopTimer();
    for (auto& k : knobs)
        k.setLookAndFeel (nullptr);
}

void MacroStrip::timerCallback()
{
    bool changed = proc.getLearning() != shownLearn;
    for (int i = 0; i < numMacros; ++i)
        changed = changed || proc.getMacroCC (i) != shownCC[(size_t) i];
    if (changed)
        updateCaptions();
}

void MacroStrip::updateCaptions()
{
    shownLearn = proc.getLearning();
    for (int i = 0; i < numMacros; ++i)
    {
        const int cc = proc.getMacroCC (i);
        shownCC[(size_t) i] = cc;
        auto& c = captions[(size_t) i];
        if (shownLearn == i)
        {
            c.setText (juce::String::fromUTF8 ("H\xe1\xbb\x8c" "C\xe2\x80\xa6"), juce::dontSendNotification);
            c.setColour (juce::Label::textColourId, colours::hot);
        }
        else
        {
            c.setText ("M" + String (i + 1) + (cc >= 0 ? " CC" + String (cc) : String()), juce::dontSendNotification);
            c.setColour (juce::Label::textColourId, colours::text);
        }
    }
}

void MacroStrip::resized()
{
    const int w = getWidth() / numMacros;
    for (int i = 0; i < numMacros; ++i)
    {
        auto cell = juce::Rectangle<int> (i * w, 0, w, getHeight());
        captions[(size_t) i].setBounds (cell.removeFromTop (18));
        const int size = juce::jmin (cell.getWidth(), cell.getHeight() - 16);
        knobs[(size_t) i].setBounds (cell.withSizeKeepingCentre (cell.getWidth(), size + 16).withY (cell.getY()));
    }
}

// ---- LibraryTable ------------------------------------------------------------------------------

LibraryTable::LibraryTable (SamplerEditor& e) : editor (e)
{
    table.setModel (this);
    table.setRowHeight (24);
    table.setMultipleSelectionEnabled (true);
    table.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    table.setColour (juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    auto& h = table.getHeader();
    const int colFlags = juce::TableHeaderComponent::visible | juce::TableHeaderComponent::sortable;
    h.addColumn (juce::String::fromUTF8 ("\xe2\x98\x85"), Star, 28, 28, 28, juce::TableHeaderComponent::visible);
    h.addColumn (juce::String::fromUTF8 ("T\xc3\x8aN"), Name, 240, 120, 600, colFlags);
    h.addColumn (juce::String::fromUTF8 ("LO\xe1\xba\xa0I"), Kind, 80, 60, 140, colFlags);
    h.addColumn ("BPM", Bpm, 56, 44, 90, colFlags);
    h.addColumn (juce::String::fromUTF8 ("T\xc3\x94NG"), Key, 56, 44, 90, colFlags);
    h.addColumn (juce::String::fromUTF8 ("N\xe1\xbb\x90T"), Note, 52, 44, 90, colFlags);
    h.addColumn (juce::String::fromUTF8 ("D\xc3\x80I"), Length, 56, 44, 90, colFlags);
    h.addColumn ("FOLDER", Folder, 160, 80, 400, colFlags);
    h.setStretchToFitActive (true);
    h.setColour (juce::TableHeaderComponent::backgroundColourId, juce::Colour (0xff0a141b));
    h.setColour (juce::TableHeaderComponent::textColourId, colours::textDim);
    h.setColour (juce::TableHeaderComponent::outlineColourId, colours::outline);
    addAndMakeVisible (table);
    table.addMouseListener (this, true);
}

void LibraryTable::update()
{
    table.updateContent();
    table.repaint();
}

int LibraryTable::getNumRows()
{
    return (int) editor.getFiltered().size();
}

void LibraryTable::paint (juce::Graphics& g)
{
    drawHudPanel (g, getLocalBounds().toFloat(), false, 8.0f);
}

void LibraryTable::resized()
{
    table.setBounds (getLocalBounds().reduced (10));
}

void LibraryTable::paintRowBackground (juce::Graphics& g, int row, int width, int height, bool selected)
{
    if (selected)
    {
        g.setColour (juce::Colour (0xff12303c));
        g.fillRect (0, 1, width, height - 2);
    }
    else if (row % 2 == 1)
    {
        g.setColour (juce::Colour (0x0affffff));
        g.fillRect (0, 0, width, height);
    }
}

void LibraryTable::paintCell (juce::Graphics& g, int row, int column, int width, int height, bool selected)
{
    const auto& list = editor.getFiltered();
    if (! juce::isPositiveAndBelow (row, (int) list.size()))
        return;
    const auto& e = list[(size_t) row];
    g.setFont (hudFont (12.0f, selected && column == Name));
    g.setColour (column == Name ? (selected ? colours::accent : colours::text) : colours::textDim);
    String text;
    switch (column)
    {
        case Star:
            g.setColour (e.favourite ? colours::warn : juce::Colour (0xff33424c));
            text = juce::String::fromUTF8 ("\xe2\x98\x85");
            break;
        case Name: text = e.name; break;
        case Kind: text = e.loop ? String ("LOOP") : String::fromUTF8 (tagName (e.tag)); break;
        case Bpm: text = e.bpm > 0.0 ? String (e.bpm, 1) : String(); break;
        case Key: text = e.keyTonic >= 0 ? String (pitchClassName (e.keyTonic)) + (e.keyMinor ? "m" : "") : String(); break;
        case Note: text = e.note >= 0.0f ? noteName ((int) std::lround (e.note)) : String(); break;
        case Length: text = e.analysed ? String (e.seconds, e.seconds < 10.0f ? 2 : 1) + " s" : String(); break;
        case Folder: text = e.file.getParentDirectory().getFileName(); break;
        default: break;
    }
    g.drawText (text, 6, 0, width - 10, height, column == Star ? juce::Justification::centred : juce::Justification::centredLeft, true);
}

void LibraryTable::cellClicked (int row, int column, const juce::MouseEvent&)
{
    const auto& list = editor.getFiltered();
    if (! juce::isPositiveAndBelow (row, (int) list.size()))
        return;
    if (column == Star)
        editor.toggleFavourite (list[(size_t) row]);
}

void LibraryTable::cellDoubleClicked (int row, int column, const juce::MouseEvent&)
{
    const auto& list = editor.getFiltered();
    if (column == Star || ! juce::isPositiveAndBelow (row, (int) list.size()))
        return;
    editor.assignFiles (editor.getSelectedPad(), juce::StringArray (list[(size_t) row].file.getFullPathName()));
}

void LibraryTable::sortOrderChanged (int column, bool forwards)
{
    editor.setSort (column, forwards);
}

juce::var LibraryTable::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    return editor.dragDescription (rows);
}

void LibraryTable::mouseMove (const juce::MouseEvent& e)
{
    const auto p = e.getEventRelativeTo (&table).getPosition();
    editor.hoverEntry (table.getRowContainingPosition (p.x, p.y));
}

void LibraryTable::mouseDown (const juce::MouseEvent& e)
{
    // A sample plays while the mouse is held on its row (not the star column).
    if (e.mods.isPopupMenu() || (e.eventComponent != &table && ! table.isParentOf (e.eventComponent)))
        return;
    const auto p = e.getEventRelativeTo (&table).getPosition();
    const int row = table.getRowContainingPosition (p.x, p.y);
    const auto& list = editor.getFiltered();
    if (! juce::isPositiveAndBelow (row, (int) list.size()) || p.y < table.getHeaderHeight()
        || table.getHeader().getColumnIdAtX (p.x) == Star)
        return;
    editor.auditionEntry (list[(size_t) row]);
    held = true;
}

void LibraryTable::mouseUp (const juce::MouseEvent&)
{
    if (held)
    {
        held = false;
        editor.proc.stopPreview();
    }
}

void LibraryTable::mouseExit (const juce::MouseEvent& e)
{
    if (! table.getScreenBounds().contains (e.getScreenPosition()))
        editor.hoverEntry (-1);
}

// ---- GuideView ---------------------------------------------------------------------------------

namespace
{
    // Peak, loudest 50 ms and where the sound begins, over the part of the sample in memory.
    void measure (const SampleData& s, GuidePad& g)
    {
        const auto n = (size_t) juce::jmin<int64_t> (s.preloadLength, (int64_t) s.preload[0].size());
        if (n == 0)
            return;
        const float* l = s.preload[0].data();
        const float* r = s.numChannels > 1 && s.preload[1].size() >= n ? s.preload[1].data() : l;
        const size_t win = juce::jmax<size_t> (16, (size_t) (0.05 * s.sampleRate));
        double sum = 0.0, best = 0.0;
        size_t first = n;
        for (size_t i = 0; i < n; ++i)
        {
            const float a = juce::jmax (std::abs (l[i]), std::abs (r[i]));
            g.peak = juce::jmax (g.peak, a);
            if (first == n && a > 0.00316f)
                first = i;
            const double e = 0.5 * ((double) l[i] * l[i] + (double) r[i] * r[i]);
            sum += e;
            if (i >= win)
                sum -= 0.5 * ((double) l[i - win] * l[i - win] + (double) r[i - win] * r[i - win]);
            best = juce::jmax (best, sum);
        }
        g.rmsDb = (float) (10.0 * std::log10 (juce::jmax (1.0e-12, best / (double) win)));
        g.soundStart = first < n ? (float) ((double) first / (double) juce::jmax<int64_t> (1, s.length)) : 0.0f;
        g.seconds = (double) s.length / juce::jmax (1.0, s.sampleRate);
    }

    String padLabel (int pad)
    {
        return String::charToString ((juce::juce_wchar) ('A' + pad / padsPerBank)) + String (pad % padsPerBank + 1);
    }
}

GuideView::GuideView (SamplerEditor& e) : editor (e)
{
    fixAll.setButtonText (juce::String::fromUTF8 ("S\xe1\xbb\xac" "A H\xe1\xba\xbeT"));
    fixAll.onClick = [this] {
        const auto list = issues;
        for (const auto& is : list)
            apply (is);
        refresh();
    };
    addAndMakeVisible (fixAll);
}

void GuideView::refresh()
{
    bank = editor.getBank();
    auto& kit = editor.proc.kit;
    std::array<GuidePad, padsPerBank> pads {};
    for (int i = 0; i < padsPerBank; ++i)
    {
        const int pad = bank * padsPerBank + i;
        const auto* smp = kit.getSample (pad);
        if (smp == nullptr || kit.getPath (pad).isEmpty())
            continue;
        auto& g = pads[(size_t) i];
        const auto& p = kit.getPad (pad);
        g.used = true;
        g.tag = kit.getTag (pad);
        g.loop = smp->info.bpm > 0.0 && smp->length > (int64_t) (1.5 * smp->sampleRate);
        g.gainDb = p.gainDb;
        g.tune = p.tune;
        g.note = smp->info.note;
        g.followKey = p.followKey;
        g.start = p.start;
        g.choke = p.choke;
        measure (*smp, g);
    }
    const auto& song = kit.getSong();
    issues = checkBank (pads, song.key, song.minor);

    fixButtons.clear();
    for (size_t i = 0; i < issues.size(); ++i)
    {
        auto* b = fixButtons.add (new juce::TextButton (juce::String::fromUTF8 ("S\xe1\xbb\xac" "A")));
        const auto is = issues[i];
        b->onClick = [this, is] { apply (is); refresh(); };
        addAndMakeVisible (b);
    }
    fixAll.setVisible (! issues.empty());
    resized();
    repaint();
}

void GuideView::apply (const GuideIssue& is)
{
    auto& kit = editor.proc.kit;
    const int pad = bank * padsPerBank + is.pad;
    auto p = kit.getPad (pad);
    switch (is.kind)
    {
        case GuideKind::Clip:
        case GuideKind::Level: p.gainDb = is.fix; break;
        case GuideKind::OffKey: p.tune = juce::jlimit (-24.0f, 24.0f, is.fix); break;
        case GuideKind::Silence: p.start = juce::jlimit (0.0f, juce::jmax (0.0f, p.end - 0.001f), is.fix); break;
        case GuideKind::Choke:
        {
            p.choke = (int) is.fix;
            const int other = bank * padsPerBank + (int) is.amount;
            auto q = kit.getPad (other);
            q.choke = (int) is.fix;
            kit.setPad (other, q);
            break;
        }
        default: break;
    }
    kit.setPad (pad, p);
}

juce::Rectangle<int> GuideView::rowArea (int i) const
{
    return { 16, 60 + i * 34, getWidth() - 32, 30 };
}

void GuideView::paint (juce::Graphics& g)
{
    drawHudPanel (g, getLocalBounds().toFloat(), false, 8.0f);
    g.setColour (colours::textDim);
    g.setFont (hudFont (10.5f));
    g.drawText (juce::String::fromUTF8 ("// D\xe1\xba\xaaN \xc4\x90\xc6\xaf\xe1\xbb\x9cNG \xc2\xb7 BANK ") + String::charToString ((juce::juce_wchar) ('A' + bank)), 16, 14, 300, 18,
                juce::Justification::centredLeft);

    if (issues.empty())
    {
        g.setColour (colours::accent);
        g.setFont (hudFont (22.0f, true));
        g.drawText (juce::String::fromUTF8 ("\xe1\xbb\x94N"), getLocalBounds().withTrimmedTop (40), juce::Justification::centred);
        return;
    }

    auto& kit = editor.proc.kit;
    for (size_t i = 0; i < issues.size(); ++i)
    {
        const auto& is = issues[i];
        auto r = rowArea ((int) i);
        if (r.getBottom() > getHeight() - 8)
            break;
        g.setColour (juce::Colour (0xff0c171f));
        g.fillRoundedRectangle (r.toFloat(), 4.0f);
        r.reduce (10, 0);
        const int pad = bank * padsPerBank + is.pad;
        g.setFont (hudFont (12.0f, true));
        g.setColour (colours::accent);
        g.drawText (padLabel (pad), r.removeFromLeft (36), juce::Justification::centredLeft);
        g.setFont (hudFont (12.0f));
        g.setColour (colours::text);
        g.drawText (kit.getName (pad), r.removeFromLeft (r.getWidth() * 45 / 100), juce::Justification::centredLeft, true);

        String what;
        switch (is.kind)
        {
            case GuideKind::Clip: what = "CLIP +" + String (is.amount, 1) + " dB"; break;
            case GuideKind::Level: what = (is.amount > 0.0f ? juce::String::fromUTF8 ("TO +") : juce::String::fromUTF8 ("NH\xe1\xbb\x8e ")) + String (is.amount, 1) + " dB"; break;
            case GuideKind::OffKey: what = juce::String::fromUTF8 ("L\xe1\xbb\x86" "CH T\xc3\x94NG ") + String (is.amount > 0.0f ? "+" : "") + String ((int) is.amount) + " st"; break;
            case GuideKind::Silence: what = juce::String::fromUTF8 ("KHO\xe1\xba\xa2NG L\xe1\xba\xb6NG ") + String (juce::roundToInt (is.amount * 1000.0f)) + " ms"; break;
            case GuideKind::Choke: what = juce::String::fromUTF8 ("NH\xc3\x93M CH\xe1\xba\xb6N V\xe1\xbb\x9aI ") + padLabel (bank * padsPerBank + (int) is.amount); break;
            default: break;
        }
        g.setColour (is.kind == GuideKind::Clip ? colours::hot : colours::warn);
        g.setFont (hudFont (11.5f, true));
        g.drawText (what, r.withTrimmedRight (70), juce::Justification::centredLeft);
    }
}

void GuideView::resized()
{
    fixAll.setBounds (getWidth() - 16 - 100, 10, 100, 26);
    for (int i = 0; i < fixButtons.size(); ++i)
    {
        const auto r = rowArea (i);
        fixButtons[i]->setBounds (r.getRight() - 64, r.getY() + 3, 56, r.getHeight() - 6);
        fixButtons[i]->setVisible (r.getBottom() <= getHeight() - 8);
    }
}

// ---- ResampleBar -------------------------------------------------------------------------------

ResampleBar::ResampleBar (SamplerEditor& e) : editor (e), keepBox (e.proc)
{
    padRec.setButtonText ("THU PAD");
    padRec.setTooltip (juce::String::fromUTF8 ("Thu pad \xc4\x91" "ang ch\xe1\xbb\x8dn (c\xe1\xba\xa3 FX) th\xc3\xa0nh sample m\xe1\xbb\x9bi"));
    padRec.onClick = [this] { toggle (editor.getSelectedPad()); };
    kitRec.setButtonText ("THU KIT");
    kitRec.setTooltip (juce::String::fromUTF8 ("Thu c\xe1\xba\xa3 kit th\xc3\xa0nh sample m\xe1\xbb\x9bi (ph\xc3\xadm 1)"));
    kitRec.onClick = [this] { toggle (-1); };
    keepBox.setTooltip (juce::String::fromUTF8 ("K\xc3\xa9o ra DAW: MIDI 60 gi\xc3\xa2y v\xe1\xbb\xab" "a ch\xc6\xa1i; ph\xc3\xadm 3: gi\xe1\xbb\xaf l\xe1\xba\xa1i"));
    for (juce::Component* c : { (juce::Component*) &padRec, (juce::Component*) &kitRec, (juce::Component*) &keepBox })
        addAndMakeVisible (c);
}

void ResampleBar::toggle (int source)
{
    auto& engine = editor.proc.engine;
    if (recording != -2)
    {
        engine.stopCapture();
        stopAsked = juce::Time::getMillisecondCounterHiRes();
        return;
    }
    if (source >= 0 && editor.proc.kit.getPath (source).isEmpty())
        return;
    recording = source;
    recordedPad = source;
    engine.startCapture (source);
}

void ResampleBar::poll()
{
    auto& engine = editor.proc.engine;
    auto& kit = editor.proc.kit;
    if (recording != -2 && engine.captureReady())
    {
        const String name = recordedPad >= 0 ? kit.getName (recordedPad) + " resample" : String ("Kit resample");
        const auto tag = recordedPad >= 0 ? kit.getTag (recordedPad) : Tag::Other;
        recording = -2;
        const auto file = editor.proc.saveRecording (name);
        if (file.existsAsFile())
        {
            // The first empty pad from the current bank on.
            for (int i = 0; i < numPads; ++i)
            {
                const int pad = (editor.getBank() * padsPerBank + i) % numPads;
                if (kit.getPath (pad).isEmpty())
                {
                    kit.assign (pad, file, tag, true);
                    editor.setBank (pad / padsPerBank);
                    editor.selectPad (pad);
                    break;
                }
            }
        }
    }

    // No audio running (no device, host stopped): the stop is never confirmed, give up after 1 s.
    if (recording != -2 && stopAsked > 0.0 && ! engine.captureReady() && juce::Time::getMillisecondCounterHiRes() - stopAsked > 1000.0)
        recording = -2;
    if (recording == -2)
        stopAsked = 0.0;

    const bool on = recording != -2;
    const String time = on ? juce::String::fromUTF8 ("D\xe1\xbb\xaaNG ") + String (engine.capturedSeconds(), 1) + " s" : String();
    padRec.setButtonText (on && recording >= 0 ? time : String ("THU PAD"));
    kitRec.setButtonText (on && recording == -1 ? time : String ("THU KIT"));
    padRec.setToggleState (on && recording >= 0, juce::dontSendNotification);
    kitRec.setToggleState (on && recording == -1, juce::dontSendNotification);
    padRec.setEnabled (! on || recording >= 0);
    kitRec.setEnabled (! on || recording == -1);

    const int n = editor.proc.notesInLastMinute();
    if (n != keepBox.shown)
    {
        keepBox.shown = n;
        keepBox.repaint();
    }
}

void ResampleBar::resized()
{
    auto r = getLocalBounds();
    const int w = (r.getWidth() - 12) / 3;
    padRec.setBounds (r.removeFromLeft (w));
    r.removeFromLeft (6);
    kitRec.setBounds (r.removeFromLeft (w));
    r.removeFromLeft (6);
    keepBox.setBounds (r);
}

void ResampleBar::KeepBox::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool has = shown > 0;
    g.setColour (has ? colours::accent.withAlpha (0.15f) : juce::Colour (0xff0c171f));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (has ? colours::accent : colours::outline);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    g.setFont (hudFont (11.5f, true));
    g.setColour (has ? colours::text : colours::textDim);
    g.drawText (juce::String::fromUTF8 ("GI\xe1\xbb\xae L\xe1\xba\xa0I") + (has ? juce::String::fromUTF8 (" \xc2\xb7 ") + String (shown) : String()), getLocalBounds(), juce::Justification::centred);
}

void ResampleBar::KeepBox::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 4)
        return;
    dragging = true;
    const auto file = proc.keepLastMinute();
    if (file.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

// ---- DrawView (Tab VE) -------------------------------------------------------------------------

void DrawView::PatternDragBox::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (juce::Colour (0xff12303c));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (colours::accent);
    g.drawRoundedRectangle (r, 5.0f, 1.2f);
    g.setFont (hudFont (10.5f, true));
    g.setColour (colours::text);
    g.drawText (caption, r, juce::Justification::centred);
}

void DrawView::PatternDragBox::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6)
        return;
    dragging = true;
    // Auto-stop PHAT when dragging MIDI/WAV into DAW.
    owner.editor.proc.setPatternPlaying (false);
    owner.playBtn.setToggleState (false, juce::dontSendNotification);
    juce::File f;
    if (wavMode)
    {
        f = owner.editor.proc.exportPatternWav (1);
    }
    else
    {
        const int filterOut = roleOnly ? defaultOutputForTag (owner.editor.proc.kit.getTag (owner.editor.getSelectedPad())) : -1;
        f = owner.editor.proc.exportPatternMidi (filterOut);
    }
    if (f.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
}

DrawView::DrawView (SamplerEditor& e) : editor (e)
{
    playBtn.setButtonText (juce::String::fromUTF8 ("PH\xc3\x81T"));
    playBtn.setClickingTogglesState (true);
    playBtn.setTooltip (juce::String::fromUTF8 ("Ph\xc3\xa1t l\xc6\xb0\xe1\xbb\x9bi \xc4\x91\xe1\xbb\x93ng b\xe1\xbb\x99 DAW ho\xe1\xba\xb7" "c tempo n\xe1\xbb\x99i b\xe1\xbb\x99"));
    playBtn.onClick = [this] { editor.proc.setPatternPlaying (playBtn.getToggleState()); };

    recBtn.setButtonText ("GHI");
    recBtn.setClickingTogglesState (true);
    recBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffb91c1c));
    recBtn.setTooltip (juce::String::fromUTF8 ("Ghi tr\xe1\xbb\xb1" "c ti\xe1\xba\xbfp pad \xc4\x91" "ang g\xc3\xb5 v\xc3\xa0o \xc3\xb4 nh\xe1\xbb\x8bp hi\xe1\xbb\x87n t\xe1\xba\xa1i"));
    recBtn.onClick = [this] { editor.proc.setPatternRecording (recBtn.getToggleState()); };

    stepsBtn.setButtonText ("16");
    stepsBtn.setTooltip (juce::String::fromUTF8 ("\xc4\x90\xe1\xbb\x95i \xc4\x91\xe1\xbb\x99 d\xc3\xa0i l\xc6\xb0\xe1\xbb\x9bi 16 / 32 b\xc6\xb0\xe1\xbb\x9b" "c"));
    stepsBtn.onClick = [this] {
        auto pat = editor.proc.kit.getPattern();
        pat.numSteps = (pat.numSteps == 16) ? 32 : 16;
        editor.proc.kit.setPattern (pat);
        refresh();
    };

    suggestBtn.setButtonText (juce::String::fromUTF8 ("G\xe1\xbb\xa2I \xc3\x9d"));
    suggestBtn.setTooltip (juce::String::fromUTF8 ("N\xe1\xba\xa1p nh\xe1\xbb\x8bp m\xe1\xba\xabu theo th\xe1\xbb\x83 lo\xe1\xba\xa1i"));
    suggestBtn.onClick = [this] {
        const auto& all = genrePresets();
        const int gIdx = juce::jlimit (0, (int) all.size() - 1, editor.proc.kit.getSong().genreIndex);
        const auto& g = all[(size_t) gIdx];
        const auto pat = patternFromGenre (g, suggestIdx % juce::jmax (1, (int) g.patterns.size()), editor.getBank() * padsPerBank);
        ++suggestIdx;
        editor.proc.kit.setPattern (pat);
        editor.proc.setPatternSwing (g.swing);
        refresh();
    };

    varyBtn.setButtonText (juce::String::fromUTF8 ("BI\xe1\xba\xbeN T\xe1\xba\xa4U"));
    varyBtn.setTooltip (juce::String::fromUTF8 ("Bi\xe1\xba\xbfn t\xe1\xba\xa5u c\xc3\xa1" "c d\xc3\xb2ng kh\xc3\xb4ng kho\xc3\xa1 theo m\xe1\xba\xad" "t \xc4\x91\xe1\xbb\x99"));
    varyBtn.onClick = [this] {
        auto pat = editor.proc.kit.getPattern();
        varyPattern (pat, (float) densitySlider.getValue() * 0.01f, ++varySeed * 2654435761u);
        editor.proc.kit.setPattern (pat);
        repaint();
    };

    addRowBtn.setButtonText ("+ TRACK");
    addRowBtn.setTooltip (juce::String::fromUTF8 ("Th\xc3\xaam track m\xe1\xbb\x9bi cho pad \xc4\x91" "ang ch\xe1\xbb\x8dn"));
    addRowBtn.onClick = [this] {
        auto pat = editor.proc.kit.getPattern();
        if (pat.numRows >= maxPatternRows)
            return;
        const int wantPad = editor.getSelectedPad();
        auto& r = pat.rows[(size_t) pat.numRows++];
        r = PatternRow {};
        r.pad = wantPad;
        editor.proc.kit.setPattern (pat);
        repaint();
    };

    clearBtn.setButtonText (juce::String::fromUTF8 ("XO\xc3\x81"));
    clearBtn.setTooltip (juce::String::fromUTF8 ("Xo\xc3\xa1 n\xe1\xbb\x91t tr\xc3\xaan c\xc3\xa1" "c d\xc3\xb2ng kh\xc3\xb4ng kho\xc3\xa1"));
    clearBtn.onClick = [this] {
        auto pat = editor.proc.kit.getPattern();
        for (int r = 0; r < pat.numRows; ++r)
            if (! pat.rows[(size_t) r].locked)
                pat.rows[(size_t) r].vel.fill (0);
        editor.proc.kit.setPattern (pat);
        repaint();
    };

    densitySlider.setSliderStyle (juce::Slider::LinearHorizontal);
    densitySlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    densitySlider.setRange (10.0, 100.0, 1.0);
    densitySlider.setValue (65.0, juce::dontSendNotification);
    densitySlider.setTooltip (juce::String::fromUTF8 ("M\xe1\xba\xad" "t \xc4\x91\xe1\xbb\x99 n\xe1\xbb\x91t khi b\xe1\xba\xa5m BI\xe1\xba\xbeN T\xe1\xba\xa4U"));
    densityLabel.setText (juce::String::fromUTF8 ("M\xe1\xba\xacT \xc4\x90\xe1\xbb\x98"), juce::dontSendNotification);
    densityLabel.setFont (hudFont (9.5f, true));
    densityLabel.setColour (juce::Label::textColourId, colours::textDim);

    swingBox.addItem ("SW 0%", 1);
    swingBox.addItem ("SW 25%", 2);
    swingBox.addItem ("SW 50%", 3);
    swingBox.addItem ("SW 66%", 4);
    swingBox.setSelectedId (1, juce::dontSendNotification);
    swingBox.onChange = [this] {
        static constexpr float vals[4] = { 0.0f, 0.25f, 0.50f, 0.66f };
        editor.proc.setPatternSwing (vals[juce::jlimit (0, 3, swingBox.getSelectedId() - 1)]);
    };

    bpmDownBtn.setButtonText ("-");
    bpmUpBtn.setButtonText ("+");
    bpmHalfBtn.setButtonText (juce::String::fromUTF8 ("\xc3\xb7" "2"));
    bpmDblBtn.setButtonText (juce::String::fromUTF8 ("\xc3\x97" "2"));
    tapBtn.setButtonText ("TAP");
    bpmDownBtn.onClick = [this] { changeTempo (editor.proc.kit.getSong().tempo - 1.0); };
    bpmUpBtn.onClick = [this] { changeTempo (editor.proc.kit.getSong().tempo + 1.0); };
    bpmHalfBtn.onClick = [this] { changeTempo (editor.proc.kit.getSong().tempo * 0.5); };
    bpmDblBtn.onClick = [this] { changeTempo (editor.proc.kit.getSong().tempo * 2.0); };
    tapBtn.onClick = [this] {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (lastTapMs > 0.0 && now - lastTapMs > 200.0 && now - lastTapMs < 2000.0)
            changeTempo (60000.0 / (now - lastTapMs));
        lastTapMs = now;
    };
    bpmReadout.setFont (hudFont (11.0f, true));
    bpmReadout.setJustificationType (juce::Justification::centred);
    bpmReadout.setColour (juce::Label::textColourId, colours::accent);

    dragAllBox.setTooltip (juce::String::fromUTF8 ("K\xc3\xa9o to\xc3\xa0n b\xe1\xbb\x99 l\xc6\xb0\xe1\xbb\x9bi ra DAW d\xe1\xba\xa1ng MIDI (t\xe1\xbb\xb1 t\xe1\xba\xaft PH\xc3\x81T)"));
    dragRoleBox.setTooltip (juce::String::fromUTF8 ("K\xc3\xa9o ri\xc3\xaang nh\xc3\xb3m vai c\xe1\xbb\xa7" "a pad \xc4\x91" "ang ch\xe1\xbb\x8dn ra DAW d\xe1\xba\xa1ng MIDI (t\xe1\xbb\xb1 t\xe1\xba\xaft PH\xc3\x81T)"));

    keepToGridBtn.setButtonText (juce::String::fromUTF8 ("GI\xe1\xbb\xae L\xe1\xba\xa0I \xe2\x86\x92 L\xc6\xaf\xe1\xbb\x9aI"));
    keepToGridBtn.setTooltip (juce::String::fromUTF8 ("\xc4\x90\xc6\xb0" "a c\xc3\xa1" "c n\xe1\xbb\x91t v\xe1\xbb\xab" "a ch\xc6\xa1i (60 gi\xc3\xa2y) v\xc3\xa0o l\xc6\xb0\xe1\xbb\x9bi \xc4\x91\xc3\xbang l\xc6\xb0\xe1\xbb\xa3ng t\xe1\xbb\xad"));
    keepToGridBtn.onClick = [this] {
        editor.proc.importRecentToPattern();
        refresh();
    };

    for (int i = 0; i < numPatternSlots; ++i)
    {
        auto* b = slotButtons.add (new juce::TextButton (String::charToString ((juce::juce_wchar) ('A' + i))));
        b->setTooltip (juce::String::fromUTF8 ("M\xe1\xba\xabu ") + String::charToString ((juce::juce_wchar) ('A' + i))
                       + juce::String::fromUTF8 (" (khi \xc4\x91" "ang PH\xc3\x81T s\xe1\xba\xbd \xc4\x91\xe1\xbb\x95i \xc4\x91\xc3\xbang \xc4\x91\xe1\xba\xa7u \xc3\xb4 k\xe1\xba\xbf)"));
        b->onClick = [this, i] {
            editor.proc.kit.setActivePatternSlot (i);
            editor.proc.requestPatternSlot (i);
            refresh();
        };
        addAndMakeVisible (b);
    }

    keyLaneLabel.setText (juce::String::fromUTF8 ("\xc4\x90\xc6\xaf\xe1\xbb\x9cNG N\xe1\xbb\x90T:"), juce::dontSendNotification);
    keyLaneLabel.setFont (hudFont (10.0f, true));
    keyLaneLabel.setColour (juce::Label::textColourId, colours::accent);
    keyLaneLabel.setJustificationType (juce::Justification::centredLeft);

    keyInstBox.setTooltip (juce::String::fromUTF8 ("Ch\xe1\xbb\x8dn nh\xe1\xba\xa1" "c c\xe1\xbb\xa5 / pad cho \xc4\x91\xc6\xb0\xe1\xbb\x9dng n\xe1\xbb\x91t"));
    keyInstBox.onChange = [this] {
        const int id = keyInstBox.getSelectedId();
        if (id >= 1 && id <= numPads)
        {
            auto ks = editor.proc.kit.getKeys();
            ks.sourcePad = id - 1;
            editor.proc.kit.setKeys (ks);
        }
    };

    slideBtn.setButtonText (juce::String::fromUTF8 ("L\xc6\xaf\xe1\xbb\x9aT"));
    slideBtn.setClickingTogglesState (true);
    slideBtn.setColour (juce::TextButton::buttonOnColourId, colours::accent.withAlpha (0.28f));
    slideBtn.setColour (juce::TextButton::textColourOnId, colours::accent);
    slideBtn.setTooltip (juce::String::fromUTF8 ("B\xe1\xba\xadt/t\xe1\xba\xaft l\xc6\xb0\xe1\xbb\x9bt n\xe1\xbb\x91t (Slide / Glide 65ms) cho 808 v\xc3\xa0 nh\xe1\xba\xa1" "c c\xe1\xbb\xa5"));
    slideBtn.onClick = [this] {
        auto ks = editor.proc.kit.getKeys();
        ks.mode = slideBtn.getToggleState() ? 2 : 0;
        ks.glideMs = slideBtn.getToggleState() ? 65.0f : 0.0f;
        editor.proc.kit.setKeys (ks);
    };

    chordTypeBtn.setButtonText (juce::String::fromUTF8 ("3 N\xe1\xbb\x90T"));
    chordTypeBtn.setTooltip (juce::String::fromUTF8 ("\xc4\x90\xe1\xbb\x95i lo\xe1\xba\xa1i h\xe1\xbb\xa3p \xc3\xa2m: 3 n\xe1\xbb\x91t / B\xe1\xba\xad" "c 7 / B\xe1\xba\xad" "c 9"));
    chordTypeBtn.onClick = [this] {
        chordType = chordType == 3 ? 7 : (chordType == 7 ? 9 : 3);
        chordTypeBtn.setButtonText (chordType == 3 ? juce::String::fromUTF8 ("3 N\xe1\xbb\x90T")
                                  : (chordType == 7 ? juce::String::fromUTF8 ("B\xe1\xba\xac" "C 7")
                                                    : juce::String::fromUTF8 ("B\xe1\xba\xac" "C 9")));
        updateDrawChords();
    };

    chordInvBtn.setButtonText (juce::String::fromUTF8 ("G\xe1\xbb\x90" "C"));
    chordInvBtn.setTooltip (juce::String::fromUTF8 ("\xc4\x90\xe1\xba\xa3o th\xe1\xba\xbf h\xe1\xbb\xa3p \xc3\xa2m (Voice Leading): G\xe1\xbb\x91" "c / \xc4\x90\xe1\xba\xa3o 1 / \xc4\x90\xe1\xba\xa3o 2"));
    chordInvBtn.onClick = [this] {
        chordInv = (chordInv + 1) % 3;
        chordInvBtn.setButtonText (chordInv == 0 ? juce::String::fromUTF8 ("G\xe1\xbb\x90" "C")
                                 : (chordInv == 1 ? juce::String::fromUTF8 ("\xc4\x90\xe1\xba\xa2O 1")
                                                  : juce::String::fromUTF8 ("\xc4\x90\xe1\xba\xa2O 2")));
        updateDrawChords();
    };

    for (int i = 0; i < 7; ++i)
    {
        auto& b = chordBtns[(size_t) i];
        b.setWantsKeyboardFocus (false);
        b.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0e1923));
        b.setColour (juce::TextButton::textColourOffId, colours::text);
        b.onStateChange = [this, i] {
            if (chordBtns[(size_t) i].isDown())
                triggerDrawChord (i);
            else if (activeChordIdx == i)
                releaseDrawChord();
        };
        addAndMakeVisible (b);
    }

    juce::Component* controls[] = { &playBtn, &recBtn, &stepsBtn, &suggestBtn, &varyBtn, &addRowBtn, &clearBtn, &keepToGridBtn, &slideBtn,
                                    &chordTypeBtn, &chordInvBtn,
                                    &bpmDownBtn, &bpmUpBtn, &bpmHalfBtn, &bpmDblBtn, &tapBtn,
                                    &swingBox, &keyInstBox, &densitySlider, &densityLabel, &bpmReadout, &keyLaneLabel,
                                    &dragAllBox, &dragRoleBox, &dragWavBox };
    for (auto* c : controls)
        addAndMakeVisible (c);
    refresh();
}

void DrawView::updateDrawChords()
{
    int sc = 0, sk = 0;
    keysScaleFor (editor.proc.kit.getKeys(), editor.proc.kit.getSong().key, editor.proc.kit.getSong().minor, sc, sk);
    const int oct = juce::jlimit (2, 6, editor.getKeyOctave());
    for (int i = 0; i < 7; ++i)
    {
        const auto ch = buildDiatonicChord (sk, sc, i, chordType, chordInv, oct);
        chordBtns[(size_t) i].setButtonText (String (ch.roman) + " " + String (ch.name));
    }
}

void DrawView::triggerDrawChord (int degIndex)
{
    releaseDrawChord();
    int sc = 0, sk = 0;
    keysScaleFor (editor.proc.kit.getKeys(), editor.proc.kit.getSong().key, editor.proc.kit.getSong().minor, sc, sk);
    const int oct = juce::jlimit (2, 6, editor.getKeyOctave());
    const auto ch = buildDiatonicChord (sk, sc, degIndex, chordType, chordInv, oct);
    activeChordIdx = degIndex;
    activeChordCount = ch.noteCount;
    for (int j = 0; j < ch.noteCount; ++j)
    {
        activeChordNotes[(size_t) j] = ch.midiNotes[(size_t) j];
        editor.proc.playKey (ch.midiNotes[(size_t) j], 0.85f);
    }
    if (editor.proc.isPatternRecording())
    {
        auto pat = editor.proc.kit.getPattern();
        const int st = juce::jlimit (0, pat.numSteps - 1, editor.proc.getPatternStep());
        for (int j = 0; j < ch.noteCount && pat.numKeyEvents < maxPatternKeyEvents; ++j)
            pat.keyEvents[(size_t) pat.numKeyEvents++] = { st, 4, ch.midiNotes[(size_t) j], 102 };
        editor.proc.kit.setPattern (pat);
        repaint (keyLaneArea());
    }
}

void DrawView::releaseDrawChord()
{
    for (int j = 0; j < activeChordCount; ++j)
        editor.proc.playKey (activeChordNotes[(size_t) j], 0.0f);
    activeChordCount = 0;
    activeChordIdx = -1;
}

void DrawView::changeTempo (double bpm)
{
    auto sg = editor.proc.kit.getSong();
    sg.tempo = juce::jlimit (40.0, 240.0, std::round (bpm));
    editor.proc.kit.setSong (sg);
    refresh();
}

void DrawView::refresh()
{
    const auto& pat = editor.proc.kit.getPattern();
    stepsBtn.setButtonText (String (pat.numSteps));
    playBtn.setToggleState (editor.proc.isPatternPlaying(), juce::dontSendNotification);
    recBtn.setToggleState (editor.proc.isPatternRecording(), juce::dontSendNotification);
    const int active = editor.proc.kit.getActivePatternSlot();
    const int pending = editor.proc.getPendingPatternSlot();
    for (int i = 0; i < slotButtons.size(); ++i)
    {
        slotButtons[i]->setToggleState (i == active, juce::dontSendNotification);
        slotButtons[i]->setColour (juce::TextButton::textColourOffId, i == pending ? colours::warn : colours::text);
    }
    const double host = editor.proc.getHostBpm();
    const double bpm = host > 0.0 ? host : editor.proc.kit.getSong().tempo;
    bpmReadout.setText (String (juce::roundToInt (bpm)) + (host > 0.0 ? " DAW" : " BPM"), juce::dontSendNotification);

    // Sync DUONG NOT instrument picker + LUOT toggle with current bank pads & KeysSettings
    const auto ks = editor.proc.kit.getKeys();
    slideBtn.setToggleState (ks.mode == 2, juce::dontSendNotification);
    keyInstBox.clear (juce::dontSendNotification);
    const int bankBase = (juce::jlimit (0, numPads - 1, ks.sourcePad) / padsPerBank) * padsPerBank;
    for (int i = 0; i < padsPerBank; ++i)
    {
        const int p = bankBase + i;
        const auto nm = editor.proc.kit.getName (p);
        const auto t = editor.proc.kit.getTag (p);
        if (nm.isEmpty() && p != ks.sourcePad)
            continue;
        const String label = bankName (p / padsPerBank) + String (p % padsPerBank + 1) + " - "
                             + (nm.isNotEmpty() ? nm : String::fromUTF8 (tagName (t)));
        keyInstBox.addItem (label, p + 1);
    }
    if (keyInstBox.getNumItems() == 0)
        keyInstBox.addItem ("A1 - Pad 1", 1);
    keyInstBox.setSelectedId (ks.sourcePad + 1, juce::dontSendNotification);
    updateDrawChords();
    repaint();
}

void DrawView::poll()
{
    const int st = editor.proc.getPatternStep();
    const bool playing = editor.proc.isPatternPlaying();
    const int playSlot = editor.proc.getPlayingPatternSlot();
    const int pendSlot = editor.proc.getPendingPatternSlot();
    if (playBtn.getToggleState() != playing)
        playBtn.setToggleState (playing, juce::dontSendNotification);
    if (playSlot != lastPlayingSlot || pendSlot != lastPendingSlot)
    {
        lastPlayingSlot = playSlot;
        lastPendingSlot = pendSlot;
        refresh();
    }
    if (st != lastStep)
    {
        lastStep = st;
        repaint (gridArea());
        repaint (keyLaneArea());
    }
}

juce::Rectangle<int> DrawView::gridArea() const
{
    return getLocalBounds().reduced (12).withTrimmedTop (68).withTrimmedBottom (172);
}

juce::Rectangle<int> DrawView::keyLaneArea() const
{
    return getLocalBounds().reduced (12).withTrimmedBottom (60).removeFromBottom (84);
}

juce::Rectangle<int> DrawView::chordStripArea() const
{
    return getLocalBounds().reduced (12).withTrimmedBottom (30).removeFromBottom (26);
}

juce::Rectangle<int> DrawView::miniKeyArea() const
{
    return getLocalBounds().reduced (12).removeFromBottom (26);
}

int DrawView::hitTestMiniKey (juce::Point<int> pt) const
{
    const auto ma = miniKeyArea();
    if (! ma.contains (pt))
        return -1;
    const int base = (juce::jlimit (2, 6, editor.getKeyOctave()) + 1) * 12;
    const float wKeyW = (float) ma.getWidth() / 8.0f;
    static constexpr int whiteOffsets[8] = { 0, 2, 4, 5, 7, 9, 11, 12 };
    static constexpr int blackAfter[5] = { 0, 1, 3, 4, 5 };
    static constexpr int blackOffsets[5] = { 1, 3, 6, 8, 10 };
    if (pt.y < ma.getY() + ma.getHeight() * 62 / 100)
    {
        const float bkW = wKeyW * 0.62f;
        for (int i = 0; i < 5; ++i)
        {
            const float cx = (float) ma.getX() + (float) (blackAfter[i] + 1) * wKeyW;
            if ((float) pt.x >= cx - bkW * 0.5f && (float) pt.x <= cx + bkW * 0.5f)
                return juce::jlimit (0, 127, base + blackOffsets[i]);
        }
    }
    const int wi = juce::jlimit (0, 7, (int) ((float) (pt.x - ma.getX()) / juce::jmax (1.0f, wKeyW)));
    return juce::jlimit (0, 127, base + whiteOffsets[wi]);
}

int DrawView::rowHeight() const
{
    const int rows = juce::jmax (1, editor.proc.kit.getPattern().numRows);
    return juce::jlimit (22, 46, gridArea().getHeight() / rows);
}

void DrawView::resized()
{
    auto full = getLocalBounds().reduced (12);
    auto top = full.removeFromTop (62);

    // Compact 2-Row Toolbar (62 px total — +36 px more breathing room for the step grid)
    auto r1 = top.removeFromTop (28);
    playBtn.setBounds (r1.removeFromLeft (54).reduced (1));
    recBtn.setBounds (r1.removeFromLeft (42).reduced (1));
    stepsBtn.setBounds (r1.removeFromLeft (34).reduced (1));
    r1.removeFromLeft (4);
    suggestBtn.setBounds (r1.removeFromLeft (56).reduced (1));
    varyBtn.setBounds (r1.removeFromLeft (68).reduced (1));
    r1.removeFromLeft (4);
    densityLabel.setBounds (r1.removeFromLeft (40));
    densitySlider.setBounds (r1.removeFromLeft (juce::jmin (72, juce::jmax (36, r1.getWidth() - 200))));
    r1.removeFromLeft (4);
    for (auto* b : slotButtons)
        b->setBounds (r1.removeFromLeft (24).reduced (1));
    swingBox.setBounds (r1.removeFromRight (74).reduced (1));

    top.removeFromTop (5);
    auto r2 = top.removeFromTop (28);
    bpmDownBtn.setBounds (r2.removeFromLeft (22).reduced (1));
    bpmReadout.setBounds (r2.removeFromLeft (58));
    bpmUpBtn.setBounds (r2.removeFromLeft (22).reduced (1));
    bpmHalfBtn.setBounds (r2.removeFromLeft (26).reduced (1));
    bpmDblBtn.setBounds (r2.removeFromLeft (26).reduced (1));
    tapBtn.setBounds (r2.removeFromLeft (32).reduced (1));
    r2.removeFromLeft (4);
    addRowBtn.setBounds (r2.removeFromLeft (58).reduced (1));
    clearBtn.setBounds (r2.removeFromLeft (40).reduced (1));
    keepToGridBtn.setBounds (r2.removeFromLeft (86).reduced (1));
    dragWavBox.setBounds (r2.removeFromRight (64).reduced (1));
    r2.removeFromRight (3);
    dragRoleBox.setBounds (r2.removeFromRight (60).reduced (1));
    r2.removeFromRight (3);
    dragAllBox.setBounds (r2.removeFromRight (64).reduced (1));

    // DUONG NOT compact instrument selector + LUOT + Smart Chord mode controls right above keyLaneArea
    const auto ka = keyLaneArea();
    auto klHdr = juce::Rectangle<int> (ka.getX(), ka.getY() - 24, ka.getWidth(), 22);
    keyLaneLabel.setBounds (klHdr.removeFromLeft (78));
    keyInstBox.setBounds (klHdr.removeFromLeft (180).reduced (1));
    klHdr.removeFromLeft (4);
    slideBtn.setBounds (klHdr.removeFromLeft (52).reduced (1));
    chordInvBtn.setBounds (klHdr.removeFromRight (56).reduced (1));
    klHdr.removeFromRight (3);
    chordTypeBtn.setBounds (klHdr.removeFromRight (60).reduced (1));

    // Smart Diatonic Chord I-VII Strip directly below keyLaneArea
    auto ca = chordStripArea();
    const int cbw = ca.getWidth() / 7;
    for (int i = 0; i < 7; ++i)
        chordBtns[(size_t) i].setBounds (ca.removeFromLeft (cbw).reduced (2, 1));
}

void DrawView::paint (juce::Graphics& g)
{
    drawHudPanel (g, getLocalBounds().toFloat(), false, 8.0f);
    const auto ga = gridArea();
    const auto& pat = editor.proc.kit.getPattern();
    const int steps = (pat.numSteps == 32) ? 32 : 16;
    const int rh = rowHeight();
    const int hw = headerWidth();
    const float cellW = (float) juce::jmax (1, ga.getWidth() - hw) / (float) steps;
    const int curStep = editor.proc.getPatternStep();

    for (int r = 0; r < pat.numRows; ++r)
    {
        const auto& row = pat.rows[(size_t) r];
        const int y = ga.getY() + r * rh;
        if (y + rh > ga.getBottom() + 2)
            break;

        const auto hdr = juce::Rectangle<float> ((float) ga.getX(), (float) y + 1.0f, (float) hw - 4.0f, (float) rh - 2.0f);
        g.setColour (row.pad == editor.getSelectedPad() ? juce::Colour (0xff152834) : juce::Colour (0xff0e141a));
        g.fillRoundedRectangle (hdr, 4.0f);
        const Tag t = editor.proc.kit.getTag (row.pad);
        const auto col = sliceTagColour (t);
        g.setColour (col.withAlpha (row.muted ? 0.25f : 0.95f));
        g.fillRoundedRectangle (hdr.withWidth (4.0f).reduced (0.0f, 3.0f), 2.0f);

        const String padLabel = bankName (row.pad / padsPerBank) + String (row.pad % padsPerBank + 1) + " "
                                + (editor.proc.kit.getName (row.pad).isNotEmpty()
                                       ? editor.proc.kit.getName (row.pad)
                                       : String::fromUTF8 (tagName (t)));
        g.setFont (hudFont (10.5f, row.pad == editor.getSelectedPad()));
        g.setColour (row.muted ? colours::textDim.withAlpha (0.45f) : colours::text);
        g.drawText (padLabel, hdr.withTrimmedLeft (8.0f).withTrimmedRight (88.0f), juce::Justification::centredLeft, true);

        const auto dBox = juce::Rectangle<float> (hdr.getRight() - 86.0f, hdr.getY() + 3.0f, 19.0f, hdr.getHeight() - 6.0f);
        const auto sBox = juce::Rectangle<float> (hdr.getRight() - 65.0f, hdr.getY() + 3.0f, 19.0f, hdr.getHeight() - 6.0f);
        const auto kBox = juce::Rectangle<float> (hdr.getRight() - 44.0f, hdr.getY() + 3.0f, 19.0f, hdr.getHeight() - 6.0f);
        const auto mBox = juce::Rectangle<float> (hdr.getRight() - 22.0f, hdr.getY() + 3.0f, 19.0f, hdr.getHeight() - 6.0f);
        g.setColour (colours::accent.withAlpha (0.16f));
        g.fillRoundedRectangle (dBox, 3.0f);
        g.setColour (colours::accent);
        g.setFont (hudFont (9.5f, true));
        g.drawText (juce::String::fromUTF8 ("\xe2\xa4\x93"), dBox, juce::Justification::centred);

        g.setColour (row.solo ? colours::accent.withAlpha (0.30f) : juce::Colour (0xff19232c));
        g.fillRoundedRectangle (sBox, 3.0f);
        g.setColour (row.solo ? colours::accent : colours::textDim);
        g.drawText ("S", sBox, juce::Justification::centred);

        g.setColour (row.locked ? colours::warn.withAlpha (0.28f) : juce::Colour (0xff19232c));
        g.fillRoundedRectangle (kBox, 3.0f);
        g.setColour (row.locked ? colours::warn : colours::textDim);
        g.drawText ("K", kBox, juce::Justification::centred);

        g.setColour (row.muted ? colours::hot.withAlpha (0.28f) : juce::Colour (0xff19232c));
        g.fillRoundedRectangle (mBox, 3.0f);
        g.setColour (row.muted ? colours::hot : colours::textDim);
        g.drawText ("M", mBox, juce::Justification::centred);

        for (int s = 0; s < steps; ++s)
        {
            const auto cell = juce::Rectangle<float> ((float) (ga.getX() + hw) + (float) s * cellW + 1.0f,
                                                      (float) y + 2.0f, cellW - 2.0f, (float) rh - 4.0f);
            const bool beatAlt = ((s / 4) & 1) != 0;
            const uint8_t v = row.vel[(size_t) s];
            const uint8_t rc = row.ratchet[(size_t) s];
            g.setColour (beatAlt ? juce::Colour (0xff121920) : juce::Colour (0xff0c1116));
            g.fillRoundedRectangle (cell, 3.0f);
            if (v > 0)
            {
                const float alpha = row.muted ? 0.25f : (0.35f + 0.65f * ((float) v / 127.0f));
                g.setColour (col.withAlpha (alpha));
                g.fillRoundedRectangle (cell.reduced (1.0f), 3.0f);
                if (rc >= 2)
                {
                    g.setColour (juce::Colour (0xff081016));
                    g.setFont (hudFont (8.5f, true));
                    g.drawText (juce::String::fromUTF8 ("\xc3\x97") + String ((int) rc), cell, juce::Justification::centred);
                }
            }
            if (s == curStep)
            {
                g.setColour (colours::accent.withAlpha (0.75f));
                g.drawRoundedRectangle (cell, 3.0f, 1.4f);
            }
        }
    }

    // Scale-locked PHIM note lane (5 scale degrees x numSteps).
    const auto ka = keyLaneArea();
    int sc = 0, sk = 0;
    keysScaleFor (editor.proc.kit.getKeys(), editor.proc.kit.getSong().key, editor.proc.kit.getSong().minor, sc, sk);
    const int oct = juce::jlimit (2, 6, editor.getKeyOctave());
    constexpr int laneRows = 5;
    const float lh = (float) ka.getHeight() / (float) laneRows;
    const float kCellW = (float) juce::jmax (1, ka.getWidth() - hw) / (float) steps;
    for (int lr = 0; lr < laneRows; ++lr)
    {
        const int note = scaleLaneNote (sc, sk, oct, (laneRows - 1) - lr);
        const float y = (float) ka.getY() + (float) lr * lh;
        const auto hdr = juce::Rectangle<float> ((float) ka.getX(), y + 1.0f, (float) hw - 4.0f, lh - 2.0f);
        g.setColour (juce::Colour (0xff101824));
        g.fillRoundedRectangle (hdr, 3.0f);
        g.setColour (juce::Colour (0xff14b8a6));
        g.fillRect (hdr.withWidth (3.0f));
        g.setFont (hudFont (9.5f, lr == laneRows - 1));
        g.setColour (colours::text);
        g.drawText (juce::String::fromUTF8 ("PH\xc3\x8dM  ") + noteName (note), hdr.withTrimmedLeft (8.0f).withTrimmedRight (24.0f), juce::Justification::centredLeft);
        if (lr == 0)
        {
            const auto kdBox = juce::Rectangle<float> (hdr.getRight() - 22.0f, hdr.getY() + 1.5f, 20.0f, hdr.getHeight() - 3.0f);
            g.setColour (colours::accent.withAlpha (0.18f));
            g.fillRoundedRectangle (kdBox, 3.0f);
            g.setColour (colours::accent);
            g.drawText (juce::String::fromUTF8 ("\xe2\xa4\x93"), kdBox, juce::Justification::centred);
        }

        for (int s = 0; s < steps; ++s)
        {
            const auto cell = juce::Rectangle<float> ((float) (ka.getX() + hw) + (float) s * kCellW + 1.0f,
                                                      y + 1.0f, kCellW - 2.0f, lh - 2.0f);
            const bool beatAlt = ((s / 4) & 1) != 0;
            g.setColour (beatAlt ? juce::Colour (0xff121a24) : juce::Colour (0xff0c121a));
            g.fillRoundedRectangle (cell, 2.5f);
            for (int k = 0; k < pat.numKeyEvents; ++k)
                if (pat.keyEvents[(size_t) k].velocity > 0 && pat.keyEvents[(size_t) k].step == s && pat.keyEvents[(size_t) k].note == note)
                {
                    g.setColour (juce::Colour (0xff14b8a6).withAlpha (0.85f));
                    g.fillRoundedRectangle (cell.reduced (1.0f), 2.5f);
                    break;
                }
            if (s == curStep)
            {
                g.setColour (colours::accent.withAlpha (0.65f));
                g.drawRoundedRectangle (cell, 2.5f, 1.1f);
            }
        }
    }

    // Live 1-octave mini-keyboard at bottom of Tab VE (playable simultaneously with pads/pattern).
    const auto ma = miniKeyArea();
    const int base = (oct + 1) * 12;
    const float wKeyW = (float) ma.getWidth() / 8.0f;
    static constexpr int whiteOffsets[8] = { 0, 2, 4, 5, 7, 9, 11, 12 };
    static constexpr int blackAfter[5] = { 0, 1, 3, 4, 5 };
    static constexpr int blackOffsets[5] = { 1, 3, 6, 8, 10 };
    for (int i = 0; i < 8; ++i)
    {
        const int note = base + whiteOffsets[i];
        const bool down = (note == heldMiniNote);
        const bool inSc = inScale (note, sc, sk);
        const auto kr = juce::Rectangle<float> ((float) ma.getX() + (float) i * wKeyW + 0.5f, (float) ma.getY(),
                                                wKeyW - 1.0f, (float) ma.getHeight());
        g.setColour (down ? colours::accent : (inSc ? juce::Colour (0xffdbe6ef) : juce::Colour (0xff7c8b99)));
        g.fillRoundedRectangle (kr, 2.5f);
        g.setColour (juce::Colour (0xff0d1218));
        g.drawRoundedRectangle (kr, 2.5f, 0.8f);
        g.setFont (hudFont (8.5f, i == 0 || down));
        g.setColour (down ? juce::Colour (0xff071018) : juce::Colour (0xff1a222b));
        g.drawText (noteName (note), kr.withTop (kr.getBottom() - 11.0f), juce::Justification::centred);
    }
    const float bkW = wKeyW * 0.62f;
    const float bkH = (float) ma.getHeight() * 0.62f;
    for (int i = 0; i < 5; ++i)
    {
        const int note = base + blackOffsets[i];
        const bool down = (note == heldMiniNote);
        const bool inSc = inScale (note, sc, sk);
        const float cx = (float) ma.getX() + (float) (blackAfter[i] + 1) * wKeyW;
        const auto kr = juce::Rectangle<float> (cx - bkW * 0.5f, (float) ma.getY(), bkW, bkH);
        g.setColour (down ? colours::accent : (inSc ? juce::Colour (0xff192632) : juce::Colour (0xff0b1016)));
        g.fillRoundedRectangle (kr, 2.0f);
        g.setColour (inSc ? colours::accent.withAlpha (0.45f) : juce::Colour (0xff27323d));
        g.drawRoundedRectangle (kr, 2.0f, 0.8f);
    }
}

bool DrawView::hitTestKeyLane (juce::Point<int> pt, int& laneRow, int& step) const
{
    const auto ka = keyLaneArea();
    if (! ka.contains (pt) || pt.x < ka.getX() + headerWidth())
        return false;
    constexpr int laneRows = 5;
    laneRow = juce::jlimit (0, laneRows - 1, (int) ((float) (pt.y - ka.getY()) / ((float) ka.getHeight() / (float) laneRows)));
    const int steps = (editor.proc.kit.getPattern().numSteps == 32) ? 32 : 16;
    const float cellW = (float) juce::jmax (1, ka.getWidth() - headerWidth()) / (float) steps;
    step = juce::jlimit (0, steps - 1, (int) ((float) (pt.x - (ka.getX() + headerWidth())) / cellW));
    return true;
}

void DrawView::toggleKeyCell (int laneRow, int step, bool removeOnly)
{
    auto pat = editor.proc.kit.getPattern();
    int sc = 0, sk = 0;
    keysScaleFor (editor.proc.kit.getKeys(), editor.proc.kit.getSong().key, editor.proc.kit.getSong().minor, sc, sk);
    const int note = scaleLaneNote (sc, sk, juce::jlimit (2, 6, editor.getKeyOctave()), 4 - laneRow);

    for (int k = 0; k < pat.numKeyEvents; ++k)
    {
        if (pat.keyEvents[(size_t) k].step == step && pat.keyEvents[(size_t) k].note == note)
        {
            for (int j = k; j + 1 < pat.numKeyEvents; ++j)
                pat.keyEvents[(size_t) j] = pat.keyEvents[(size_t) (j + 1)];
            --pat.numKeyEvents;
            editor.proc.kit.setPattern (pat);
            repaint (keyLaneArea());
            return;
        }
    }
    if (! removeOnly && pat.numKeyEvents < maxPatternKeyEvents)
    {
        pat.keyEvents[(size_t) pat.numKeyEvents++] = { step, 2, note, 100 };
        editor.proc.kit.setPattern (pat);
        editor.proc.playKey (note, 0.8f);
        editor.proc.playKey (note, 0.0f);
        repaint (keyLaneArea());
    }
}

bool DrawView::hitTestGrid (juce::Point<int> pt, int& row, int& step) const
{
    const auto ga = gridArea();
    if (! ga.contains (pt))
        return false;
    const auto& pat = editor.proc.kit.getPattern();
    const int rh = rowHeight();
    row = (pt.y - ga.getY()) / rh;
    if (row < 0 || row >= pat.numRows)
        return false;
    const int hw = headerWidth();
    if (pt.x < ga.getX() + hw)
    {
        step = -1;
        return true;
    }
    const int steps = (pat.numSteps == 32) ? 32 : 16;
    const float cellW = (float) juce::jmax (1, ga.getWidth() - hw) / (float) steps;
    step = juce::jlimit (0, steps - 1, (int) ((float) (pt.x - (ga.getX() + hw)) / cellW));
    return true;
}

void DrawView::setCell (int row, int step, uint8_t vel)
{
    auto pat = editor.proc.kit.getPattern();
    if (row < 0 || row >= pat.numRows || step < 0 || step >= pat.numSteps)
        return;
    if (pat.rows[(size_t) row].vel[(size_t) step] == vel)
        return;
    pat.rows[(size_t) row].vel[(size_t) step] = vel;
    editor.proc.kit.setPattern (pat);
    repaint (gridArea());
}

void DrawView::mouseDown (const juce::MouseEvent& e)
{
    const int miniNote = hitTestMiniKey (e.getPosition());
    if (miniNote >= 0)
    {
        heldMiniNote = miniNote;
        editor.proc.playKey (miniNote, 0.85f);
        if (editor.proc.isPatternRecording())
        {
            auto pat = editor.proc.kit.getPattern();
            const int st = juce::jlimit (0, pat.numSteps - 1, editor.proc.getPatternStep());
            if (pat.numKeyEvents < maxPatternKeyEvents)
            {
                pat.keyEvents[(size_t) pat.numKeyEvents++] = { st, 2, miniNote, 104 };
                editor.proc.kit.setPattern (pat);
            }
        }
        repaint (miniKeyArea());
        return;
    }
    const auto ka = keyLaneArea();
    if (ka.contains (e.getPosition()) && e.x < ka.getX() + headerWidth())
    {
        if (e.x >= ka.getX() + headerWidth() - 26)
        {
            editor.proc.setPatternPlaying (false);
            playBtn.setToggleState (false, juce::dontSendNotification);
            const auto f = editor.proc.exportSingleTrackMidi (-1);
            if (f.existsAsFile())
                juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
        }
        else
        {
            constexpr int laneRows = 5;
            const int lr = juce::jlimit (0, laneRows - 1, (int) ((float) (e.y - ka.getY()) / ((float) ka.getHeight() / (float) laneRows)));
            int sc = 0, sk = 0;
            keysScaleFor (editor.proc.kit.getKeys(), editor.proc.kit.getSong().key, editor.proc.kit.getSong().minor, sc, sk);
            const int note = scaleLaneNote (sc, sk, juce::jlimit (2, 6, editor.getKeyOctave()), 4 - lr);
            heldMiniNote = note;
            editor.proc.playKey (note, 0.85f);
            repaint (miniKeyArea());
        }
        return;
    }
    int lr = -1, ks = -1;
    if (hitTestKeyLane (e.getPosition(), lr, ks))
    {
        toggleKeyCell (lr, ks, e.mods.isPopupMenu());
        return;
    }
    int r = -1, s = -1;
    if (! hitTestGrid (e.getPosition(), r, s))
        return;
    auto pat = editor.proc.kit.getPattern();
    if (s < 0)
    {
        const auto ga = gridArea();
        const int hdrRight = ga.getX() + headerWidth() - 4;
        if (e.x >= hdrRight - 86 && e.x < hdrRight - 66)
        {
            editor.proc.setPatternPlaying (false);
            playBtn.setToggleState (false, juce::dontSendNotification);
            const auto f = editor.proc.exportSingleTrackMidi (r);
            if (f.existsAsFile())
                juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
            return;
        }
        if (e.x >= hdrRight - 65 && e.x < hdrRight - 45)
        {
            pat.rows[(size_t) r].solo = ! pat.rows[(size_t) r].solo;
            editor.proc.kit.setPattern (pat);
            repaint();
            return;
        }
        if (e.x >= hdrRight - 44 && e.x < hdrRight - 24)
        {
            pat.rows[(size_t) r].locked = ! pat.rows[(size_t) r].locked;
            editor.proc.kit.setPattern (pat);
            repaint();
            return;
        }
        if (e.x >= hdrRight - 22)
        {
            pat.rows[(size_t) r].muted = ! pat.rows[(size_t) r].muted;
            editor.proc.kit.setPattern (pat);
            repaint();
            return;
        }
        editor.selectPad (pat.rows[(size_t) r].pad);
        editor.playPad (pat.rows[(size_t) r].pad, true);
        editor.playPad (pat.rows[(size_t) r].pad, false);
        return;
    }

    const uint8_t cur = pat.rows[(size_t) r].vel[(size_t) s];
    if (e.mods.isPopupMenu())
    {
        // Right-click cycles Ratchet/Roll (x2 -> x3 -> x4 -> off) for Trap/Drill/Vinahouse hi-hat & snare rolls.
        const uint8_t rc = pat.rows[(size_t) r].ratchet[(size_t) s];
        const uint8_t nextRc = (rc < 2) ? 2 : (rc < 4 ? (uint8_t) (rc + 1) : 0);
        pat.rows[(size_t) r].ratchet[(size_t) s] = nextRc;
        if (pat.rows[(size_t) r].vel[(size_t) s] == 0)
            pat.rows[(size_t) r].vel[(size_t) s] = 104;
        editor.proc.kit.setPattern (pat);
        repaint (gridArea());
        return;
    }
    paintVal = (cur > 0) ? 0 : 104;
    if (paintVal == 0)
    {
        pat.rows[(size_t) r].ratchet[(size_t) s] = 0;
        editor.proc.kit.setPattern (pat);
    }
    painting = true;
    setCell (r, s, paintVal);
}

void DrawView::mouseDrag (const juce::MouseEvent& e)
{
    if (! painting)
        return;
    int r = -1, s = -1;
    if (hitTestGrid (e.getPosition(), r, s) && s >= 0)
        setCell (r, s, paintVal);
}

void DrawView::mouseUp (const juce::MouseEvent&)
{
    if (heldMiniNote >= 0)
    {
        editor.proc.playKey (heldMiniNote, 0.0f);
        heldMiniNote = -1;
        repaint (miniKeyArea());
    }
    painting = false;
}

bool DrawView::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("file:");
}

void DrawView::itemDropped (const SourceDetails& d)
{
    int r = -1, s = -1;
    if (! hitTestGrid (d.localPosition, r, s))
        return;
    juce::StringArray paths;
    paths.addLines (d.description.toString().fromFirstOccurrenceOf ("file:", false, false));
    paths.removeEmptyStrings();
    if (! paths.isEmpty())
    {
        const int pad = editor.proc.kit.getPattern().rows[(size_t) r].pad;
        editor.assignFiles (pad, { paths[0] });
        repaint();
    }
}
} // namespace ttmix::sampler
