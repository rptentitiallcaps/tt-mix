#include "SamplerPages.h"
#include "SamplerEditor.h"
#include "SampleLoader.h"
#include "dsp/Scales.h"
#include "dsp/Slicer.h"

namespace ttmix::sampler
{
using namespace ttmix::ui;
using juce::String;

namespace
{
    String noteName (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }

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
    const String modeNames[] = { "TRANSIENT", juce::String::fromUTF8 ("L\xc6\xaf\xe1\xbb\x9aI"), juce::String::fromUTF8 ("CHIA \xc4\x90\xe1\xbb\x80U"), "TAY" };
    const String modeTips[] = { juce::String::fromUTF8 ("C\xe1\xba\xaft theo ti\xe1\xba\xbfng g\xc3\xb5"), juce::String::fromUTF8 ("C\xe1\xba\xaft theo nh\xe1\xbb\x8bp"), juce::String::fromUTF8 ("Chia \xc4\x91\xe1\xbb\x81u"), juce::String::fromUTF8 ("S\xe1\xbb\xad" "a tay: nh\xc3\xa1y \xc4\x91\xc3\xbap th\xc3\xaam, k\xc3\xa9o d\xe1\xbb\x9di, chu\xe1\xbb\x99t ph\xe1\xba\xa3i xo\xc3\xa1") };
    for (int i = 0; i < 4; ++i)
    {
        auto* b = modeButtons.add (new juce::TextButton (modeNames[i]));
        b->setClickingTogglesState (false);
        b->setTooltip (modeTips[i]);
        b->onClick = [this, i] { setMode (i); };
        addAndMakeVisible (b);
    }

    setupKnob (sensKnob, knobLook, 0.0, 100.0, 50.0, 1.0, " %");
    sensKnob.onValueChange = [this] { if (mode == Transient) recut(); };
    setupKnob (countKnob, knobLook, 2.0, 64.0, 8.0, 1.0, "");
    countKnob.onValueChange = [this] { if (mode == Equal) recut(); };
    setupKnob (bpmKnob, knobLook, 60.0, 200.0, 120.0, 0.1, "");
    bpmKnob.setSkewFactorFromMidPoint (120.0);
    bpmKnob.onValueChange = [this] { if (mode == Grid) recut(); repaint(); };
    bpmKnob.setTooltip (juce::String::fromUTF8 ("Tempo c\xe1\xbb\xa7" "a loop (d\xc3\xb9ng cho l\xc6\xb0\xe1\xbb\x9bi v\xc3\xa0 file MIDI)"));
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

    setupCaption (sensLabel, juce::String::fromUTF8 ("\xc4\x90\xe1\xbb\x98 NH\xe1\xba\xa0Y"));
    setupCaption (gridLabel, juce::String::fromUTF8 ("L\xc6\xaf\xe1\xbb\x9aI"));
    setupCaption (countLabel, juce::String::fromUTF8 ("S\xe1\xbb\x90 L\xc3\x81T"));
    setupCaption (bpmLabel, "BPM");
    setupCaption (bankLabel, "BANK");
    for (auto* l : { &sensLabel, &gridLabel, &countLabel, &bpmLabel, &bankLabel })
        addAndMakeVisible (l);

    chokeToggle.setButtonText (juce::String::fromUTF8 ("CH\xe1\xba\xb6N NHAU"));
    chokeToggle.setToggleState (true, juce::dontSendNotification);
    chokeToggle.setTooltip (juce::String::fromUTF8 ("L\xc3\xa1t sau c\xe1\xba\xaft l\xc3\xa1t tr\xc6\xb0\xe1\xbb\x9b" "c"));
    addAndMakeVisible (chokeToggle);

    pourButton.setButtonText (juce::String::fromUTF8 ("\xc4\x90\xe1\xbb\x94 V\xc3\x80O BANK"));
    pourButton.onClick = [this] { pourIntoBank (bankBox.getSelectedId() - 1); };
    addAndMakeVisible (pourButton);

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

    midiBox.setTooltip (juce::String::fromUTF8 ("K\xc3\xa9o v\xc3\xa0o DAW: MIDI ph\xc3\xa1t l\xe1\xba\xa1i loop b\xe1\xba\xb1ng c\xc3\xa1" "c l\xc3\xa1t"));
    addAndMakeVisible (midiBox);
    setTooltip (juce::String::fromUTF8 ("B\xe1\xba\xa5m v\xc3\xa0o l\xc3\xa1t \xc4\x91\xe1\xbb\x83 nghe"));
    setMode (Transient);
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

    bpmKnob.setValue (guessLoopBpm ((double) n / source->sampleRate, editor.proc.getHostBpm()), juce::dontSendNotification);
    if (mode == Manual)
        mode = Transient;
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
    countKnob.setEnabled (mode == Equal);
    recut();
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
    tidySlices (slices, n, (int64_t) (0.005 * sr));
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
    return p.getX() + (float) ((double) frame / n) * p.getWidth();
}

int64_t ChopView::frameAt (float x) const
{
    const auto p = plotArea().reduced (6.0f);
    const auto n = source != nullptr ? (double) source->mono.size() : 1.0;
    return (int64_t) juce::jlimit (0.0, n - 1.0, (double) ((x - p.getX()) / p.getWidth()) * n);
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
        kit.assign (pad, file, tag, false, true);
        PadSettings p;
        p.start = (float) ((double) slices[(size_t) i] / n);
        p.end = (float) ((double) (i + 1 < (int) slices.size() ? slices[(size_t) i + 1] : (int64_t) n) / n);
        p.releaseMs = 40.0f;
        p.choke = chokeToggle.getToggleState() ? chokeForChops : 0;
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
    const auto notes = sliceNotes (slices, (int64_t) source->mono.size(), source->sampleRate, bpm(),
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
        g.setFont (hudFont (10.5f));
        g.setColour (colours::textDim);
        g.drawText (String ((int) slices.size()) + juce::String::fromUTF8 (" L\xc3\x81T  \xc2\xb7  ") + String (bpm(), 1) + " BPM", head,
                    juce::Justification::centredRight);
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
        // Slices: alternate shading, the first 16 (what a bank holds) brighter.
        for (size_t i = 0; i < slices.size(); ++i)
        {
            const float x0 = xOf (slices[i]);
            const float x1 = i + 1 < slices.size() ? xOf (slices[i + 1]) : inner.getRight();
            const bool inBank = i < (size_t) padsPerBank;
            juce::Colour shade = (int) i == playingSlice ? colours::accent.withAlpha (0.18f)
                                                         : juce::Colours::white.withAlpha (i % 2 == 0 ? 0.03f : 0.0f);
            if (! inBank)
                shade = juce::Colours::black.withAlpha (0.45f);
            g.setColour (shade);
            g.fillRect (juce::Rectangle<float> (x0, inner.getY(), x1 - x0, inner.getHeight()));
        }

        const int n = (int) peaks.size() / 2;
        const float mid = inner.getCentreY(), half = inner.getHeight() * 0.5f;
        g.setColour (colours::accent.withAlpha (0.85f));
        for (int x = 0; x < (int) inner.getWidth(); ++x)
        {
            const int a = (int) ((float) x / inner.getWidth() * (float) n);
            const int b = juce::jmax (a + 1, (int) ((float) (x + 1) / inner.getWidth() * (float) n));
            float lo = 0.0f, hi = 0.0f;
            for (int i = a; i < b && i < n; ++i)
            {
                lo = juce::jmin (lo, peaks[(size_t) i * 2]);
                hi = juce::jmax (hi, peaks[(size_t) i * 2 + 1]);
            }
            g.drawVerticalLine ((int) inner.getX() + x, mid - hi * half, mid - lo * half + 1.0f);
        }

        g.setFont (hudFont (10.0f, true));
        for (size_t i = 0; i < slices.size(); ++i)
        {
            const float x = xOf (slices[i]);
            const bool inBank = i < (size_t) padsPerBank;
            g.setColour (inBank ? juce::Colour (0xffffd75a) : colours::textDim);
            g.drawLine (x, plot.getY(), x, plot.getBottom(), (int) i == dragMarker ? 2.5f : 1.5f);
            g.drawText (String ((int) i + 1), juce::Rectangle<float> (x + 3.0f, plot.getY() + 3.0f, 22.0f, 12.0f),
                        juce::Justification::centredLeft);
        }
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

    auto row = face.withHeight (28);
    const int bw = juce::jmin (120, (row.getWidth() - 3 * 6) / 4);
    for (int i = 0; i < modeButtons.size(); ++i)
        modeButtons[i]->setBounds (row.getX() + i * (bw + 6), row.getY(), bw, 28);

    const int bottomH = 32;
    auto knobs = face.withTrimmedTop (40).withTrimmedBottom (bottomH + 12);
    const int cw = knobs.getWidth() / 4;
    auto cell = [&] (int i) { return juce::Rectangle<int> (knobs.getX() + i * cw, knobs.getY(), cw, knobs.getHeight()); };
    const int knobSize = juce::jmin (cw, 110, knobs.getHeight() - 20);
    auto placeKnob = [&] (juce::Label& l, juce::Slider& s, int i) {
        const auto k = cell (i).withSizeKeepingCentre (knobSize, knobSize).translated (0, 9);
        s.setBounds (k);
        l.setBounds (cell (i).getX(), k.getY() - 20, cw, 18);
    };
    placeKnob (sensLabel, sensKnob, 0);
    {
        const auto k = cell (1).withSizeKeepingCentre (knobSize, knobSize).translated (0, 9);
        gridLabel.setBounds (cell (1).getX(), k.getY() - 20, cw, 18);
        gridBox.setBounds (cell (1).withSizeKeepingCentre (juce::jmin (cw - 16, 96), 28).withY (k.getCentreY() - 22));
    }
    placeKnob (countLabel, countKnob, 2);
    placeKnob (bpmLabel, bpmKnob, 3);

    auto bottom = face.withTop (face.getBottom() - bottomH);
    bankLabel.setBounds (bottom.removeFromLeft (46));
    bankBox.setBounds (bottom.removeFromLeft (56).reduced (0, 2));
    bottom.removeFromLeft (14);
    chokeToggle.setBounds (bottom.removeFromLeft (112));
    midiBox.setBounds (bottom.removeFromRight (110));
    bottom.removeFromRight (10);
    pourButton.setBounds (bottom.removeFromRight (juce::jmin (140, bottom.getWidth())));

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
    const bool in = inScale (note, k.scale, k.scaleKey);
    g.setColour (in ? juce::Colour (0xffdbe6eb) : juce::Colour (0xff6b7880));
    g.fillRect (area);
    if (isOver)
        g.fillAll (colours::accent.withAlpha (0.15f));
    if (isDown)
    {
        g.setColour (colours::accent);
        g.fillRect (area);
    }
    if (note == k.rootNote)
    {
        g.setColour (juce::Colour (0xffffd75a));
        g.fillEllipse (area.getCentreX() - 4.0f, area.getBottom() - 28.0f, 8.0f, 8.0f);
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
    const bool in = inScale (note, k.scale, k.scaleKey);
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
    if (note == k.rootNote)
    {
        g.setColour (juce::Colour (0xffffd75a));
        g.fillEllipse (area.getCentreX() - 3.5f, area.getBottom() - 14.0f, 7.0f, 7.0f);
    }
}

String ScaleKeyboard::getWhiteNoteText (int note)
{
    return note % 12 == 0 ? noteName (note) : String();
}

// ---- KeysView ---------------------------------------------------------------------------------

KeysView::KeysView (SamplerEditor& e) : editor (e), keyboard (e.proc.keyboard, e.proc.kit)
{
    playToggle.setButtonText (juce::String::fromUTF8 ("CH\xc6\xa0I PH\xc3\x8dM"));
    playToggle.setClickingTogglesState (true);
    playToggle.setTooltip (juce::String::fromUTF8 ("B\xe1\xba\xadt: m\xe1\xbb\x8di n\xe1\xbb\x91t MIDI ch\xc6\xa1i pad ngu\xe1\xbb\x93n tr\xc3\xaan ph\xc3\xadm"));
    playToggle.onClick = [this] { edit ([this] (KeysSettings& k) { k.enabled = playToggle.getToggleState(); }); };
    addAndMakeVisible (playToggle);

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

    const String scaleNames[] = { juce::String::fromUTF8 ("T\xe1\xba\xaeT"), juce::String::fromUTF8 ("NG\xc5\xa8 CUNG B\xe1\xba\xae" "C"), juce::String::fromUTF8 ("NG\xc5\xa8 CUNG TR\xc6\xaf\xe1\xbb\x9eNG"), juce::String::fromUTF8 ("NG\xc5\xa8 CUNG TH\xe1\xbb\xa8"), juce::String::fromUTF8 ("TR\xc6\xaf\xe1\xbb\x9eNG"), juce::String::fromUTF8 ("TH\xe1\xbb\xa8") };
    for (int i = 0; i < numScales; ++i)
        scaleBox.addItem (scaleNames[i], i + 1);
    scaleBox.onChange = [this] { edit ([this] (KeysSettings& k) { k.scale = scaleBox.getSelectedId() - 1; }); };
    const char* keyNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int i = 0; i < 12; ++i)
        keyBox.addItem (keyNames[i], i + 1);
    keyBox.onChange = [this] { edit ([this] (KeysSettings& k) { k.scaleKey = keyBox.getSelectedId() - 1; }); };
    addAndMakeVisible (scaleBox);
    addAndMakeVisible (keyBox);

    setupCaption (rootLabel, juce::String::fromUTF8 ("N\xe1\xbb\x90T G\xe1\xbb\x90" "C"));
    setupCaption (glideLabel, juce::String::fromUTF8 ("L\xc6\xaf\xe1\xbb\x9aT"));
    setupCaption (bendLabel, juce::String::fromUTF8 ("U\xe1\xbb\x90N"));
    setupCaption (scaleLabel, "THANG");
    setupCaption (keyLabel, juce::String::fromUTF8 ("T\xc3\x94NG"));
    setupCaption (modeLabel, juce::String::fromUTF8 ("CH\xe1\xba\xbe \xc4\x90\xe1\xbb\x98"));
    for (auto* l : { &rootLabel, &glideLabel, &bendLabel, &scaleLabel, &keyLabel, &modeLabel })
        addAndMakeVisible (l);

    addAndMakeVisible (keyboard);
    refresh();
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
    keyBox.setEnabled (k.scale != 0);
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

    const auto& k = editor.proc.kit.getKeys();
    const int pad = k.sourcePad;
    const String name = editor.proc.kit.getName (pad);
    g.setColour (style.ink);
    g.setFont (hudFont (13.0f, true));
    g.drawText (juce::String::fromUTF8 ("PH\xc3\x8dM  \xc2\xb7  PAD ") + bankName (pad / padsPerBank) + String (pad % padsPerBank + 1)
                    + (name.isNotEmpty() ? juce::String::fromUTF8 ("  \xc2\xb7  ") + name : String()),
                face.reduced (24.0f, 12.0f).removeFromTop (22.0f).withTrimmedRight (170.0f), juce::Justification::centredLeft);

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

    const auto kb = juce::Rectangle<float> (0.0f, face.getBottom() + 12.0f, (float) getWidth(), (float) getHeight() - face.getBottom() - 12.0f);
    drawHudPanel (g, kb, false, 8.0f);
}

void KeysView::resized()
{
    const auto face = faceArea().toNearestInt().reduced (24, 12);
    playToggle.setBounds (face.getRight() - 150, face.getY(), 150, 28);

    auto body = face.withTrimmedTop (44);
    auto modeRow = body.removeFromTop (30);
    modeLabel.setBounds (modeRow.removeFromLeft (70));
    for (auto* b : modeButtons)
    {
        b->setBounds (modeRow.removeFromLeft (92).reduced (2, 0));
    }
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
    right.setHeight (juce::jmin (right.getHeight(), 140));
    scaleLabel.setBounds (right.removeFromTop (18));
    scaleBox.setBounds (right.removeFromTop (30).reduced (8, 1));
    right.removeFromTop (14);
    keyLabel.setBounds (right.removeFromTop (18));
    keyBox.setBounds (right.removeFromTop (30).reduced (8, 1));

    const auto kb = juce::Rectangle<int> (0, (int) faceArea().getBottom() + 12, getWidth(), getHeight() - (int) faceArea().getBottom() - 12)
                        .reduced (12, 14);
    keyboard.setBounds (kb);
    keyboard.setKeyWidth (juce::jmax (14.0f, (float) kb.getWidth() / 29.0f));

    applyInk (*this, styleOf (Family::Pitch).ink);
}
} // namespace ttmix::sampler
