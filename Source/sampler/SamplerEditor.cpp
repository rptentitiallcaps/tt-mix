#include "SamplerEditor.h"
#include "dsp/Analysis.h"
#include "dsp/LibraryQuery.h"
#include "SampleLoader.h"
#include "dsp/KeyLayout.h"
#include "dsp/KitCombo.h"
#include "dsp/Analysis.h"

namespace ttmix::sampler
{
using namespace ttmix::ui;
using juce::String;

namespace
{
    String noteName (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }
    // Lap o launch: at once, next beat, next bar.
    String loopStartName (int i)
    {
        switch (juce::jlimit (0, numLoopStarts - 1, i))
        {
            case 1: return juce::String::fromUTF8 ("PH\xc3\x81" "CH");
            case 2: return juce::String::fromUTF8 ("\xc4\x90\xe1\xba\xa6U \xc3\x94");
            default: return juce::String::fromUTF8 ("NGAY");
        }
    }
    // Lap o length (1..numLoopLengths - 1): "1/4 O" .. "4 O".
    String loopBarsName (int i)
    {
        static const char* const names[] = { "", "1/4", "1/2", "1", "2", "4" };
        return String (names[juce::jlimit (0, numLoopLengths - 1, i)]) + juce::String::fromUTF8 (" \xc3\x94");
    }

    ui::Family familyForTag (Tag t)
    {
        switch (t)
        {
            case Tag::Kick: case Tag::Snare: case Tag::Clap: case Tag::Hat: case Tag::OpenHat:
            case Tag::Perc: case Tag::Cymbal: return ui::Family::Dynamics;
            case Tag::Bass808: case Tag::Bass: return ui::Family::Rhythm;
            case Tag::Keys: case Tag::Folk: case Tag::Piano: case Tag::Guitar: case Tag::Strings: case Tag::Wind:
            case Tag::Synth: case Tag::Atmos: case Tag::Pluck: case Tag::Bell: return ui::Family::Pitch;
            case Tag::Vox: return ui::Family::Space;
            case Tag::Fx: return ui::Family::Tone;
            case Tag::Other: case Tag::NumTags: return ui::Family::Master;
        }
        return ui::Family::Master;
    }

    juce::Colour tagColour (Tag t)
    {
        switch (familyForTag (t))
        {
            case ui::Family::Dynamics: return juce::Colour (0xff969fa8);
            case ui::Family::Rhythm: return juce::Colour (0xffe8ba46);
            case ui::Family::Pitch: return juce::Colour (0xffa08cff);
            case ui::Family::Space: return juce::Colour (0xff46c8c8);
            case ui::Family::Tone: return juce::Colour (0xfff05a64);
            case ui::Family::Master: return juce::Colour (0xff6d7880);
        }
        return juce::Colour (0xff6d7880);
    }

    // Chips of the library filter: tags shown, in order. -1 = all, numTags = loops.
    struct Chip { const char* name; int filter; };
    const Chip chips[] = {
        { "T\xe1\xba\xa4T C\xe1\xba\xa2", -1 }, { "KICK", (int) Tag::Kick }, { "808", (int) Tag::Bass808 }, { "SNARE", (int) Tag::Snare },
        { "CLAP", (int) Tag::Clap }, { "HAT", (int) Tag::Hat }, { "PERC", (int) Tag::Perc }, { "VOX", (int) Tag::Vox },
        { "FX", (int) Tag::Fx }, { "BASS", (int) Tag::Bass }, { "NH\xe1\xba\xa0" "C C\xe1\xbb\xa4", numTags + 2 }, { "LOOP", numTags },
        { "D\xc3\x82N GIAN", (int) Tag::Folk }, { "\xe2\x98\x85", numTags + 1 },
    };

    bool matchesFilter (const PackLibrary::Entry& e, int filter)
    {
        if (filter < 0)
            return true;
        if (filter == numTags)
            return e.loop;
        if (filter == numTags + 1)
            return e.favourite;
        if (filter == numTags + 2)
            return isInstrument (e.tag);
        if (filter == (int) Tag::Hat)
            return e.tag == Tag::Hat || e.tag == Tag::OpenHat;
        if (filter == (int) Tag::Perc)
            return e.tag == Tag::Perc || e.tag == Tag::Cymbal;
        return (int) e.tag == filter;
    }

    // Length knob of the closed lid: below the top it shortens the sound (decay, no sustain);
    // at the top the sample plays its full length.
    double lengthOf (const PadSettings& p)
    {
        if (p.sustain >= 0.999f)
            return 1.0;
        return juce::jlimit (0.0, 0.99, std::log (p.decayMs / 20.0) / std::log (250.0) * 0.99);
    }

    void setLength (PadSettings& p, double v)
    {
        if (v >= 0.995)
        {
            p.sustain = 1.0f;
            p.decayMs = 2000.0f;
            return;
        }
        p.sustain = 0.0f;
        p.decayMs = (float) (20.0 * std::pow (250.0, v / 0.99));
    }
}

// ---- PadKnob ----------------------------------------------------------------------------

PadKnob::PadKnob (const String& text, double lo, double hi, double mid, double step, const String& suffix, Getter g, Setter s)
    : get (std::move (g)), set (std::move (s))
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
    slider.setRange (lo, hi, step);
    if (mid > lo && mid < hi)
        slider.setSkewFactorFromMidPoint (mid);
    slider.setTextValueSuffix (suffix);
    slider.onValueChange = [this] {
        if (! updating && onEdit)
        {
            const double v = slider.getValue();
            onEdit ([this, v] (PadSettings& p, double) { set (p, v); });
        }
    };
    addAndMakeVisible (slider);

    caption.setText (text, juce::dontSendNotification);
    caption.setJustificationType (juce::Justification::centred);
    caption.setFont (hudFont (11.5f, true));
    addAndMakeVisible (caption);
}

void PadKnob::refresh (const PadSettings& p)
{
    if (slider.isMouseButtonDown())
        return;
    const juce::ScopedValueSetter<bool> svs (updating, true);
    slider.setValue (get (p), juce::dontSendNotification);
}

void PadKnob::resized()
{
    auto r = getLocalBounds();
    caption.setBounds (r.removeFromTop (18));
    slider.setBounds (r);
}

// ---- PadButton --------------------------------------------------------------------------

PadButton::PadButton (SamplerEditor& e) : editor (e) {}

juce::String PadButton::getTooltip()
{
    const auto key = editor.keyLabelForPad (pad);
    return key.isEmpty() ? juce::String() : juce::String::fromUTF8 ("Ph\xc3\xadm t\xe1\xba\xaft: numpad ") + key;
}

void PadButton::setLevel (float l)
{
    const bool lit = l > 0.01f;
    if (lit != (level > 0.01f) || std::abs (l - level) > 0.05f)
    {
        level = l;
        repaint();
    }
}

void PadButton::paint (juce::Graphics& g)
{
    auto& kit = editor.proc.kit;
    auto r = getLocalBounds().toFloat().reduced (3.0f);
    const bool selected = editor.getSelectedPad() == pad;
    const bool lit = level > 0.01f || held;

    // Grading Tools CNC backlit mechanical pad.
    juce::ColourGradient padGrad (lit ? juce::Colour (0xff3a2a14) : (selected ? juce::Colour (0xff2a261f) : juce::Colour (0xff232730)),
                                  r.getX(), r.getY(),
                                  lit ? juce::Colour (0xff1f160a) : juce::Colour (0xff15181e),
                                  r.getX(), r.getBottom(), false);
    g.setGradientFill (padGrad);
    g.fillRoundedRectangle (r, 7.0f);
    if (lit)
    {
        g.setColour (colours::accent.withAlpha (juce::jlimit (0.18f, 0.55f, level)));
        g.fillRoundedRectangle (r, 7.0f);
    }
    g.setColour (hover ? colours::cyan : (selected ? colours::accent : juce::Colours::white.withAlpha (0.12f)));
    g.drawRoundedRectangle (r, 7.0f, selected || hover ? 1.8f : 1.0f);

    const bool hasSample = kit.getPath (pad).isNotEmpty();
    const Tag roleTag = comboLayout()[(size_t) (pad % padsPerBank)];
    const auto barColour = hasSample ? tagColour (kit.getTag (pad)) : tagColour (roleTag).withAlpha (0.45f);
    g.setColour (barColour);
    g.fillRoundedRectangle (r.reduced (8.0f).withHeight (4.0f), 2.0f);

    auto text = r.reduced (9.0f).withTrimmedTop (11.0f);
    g.setFont (hudFont (11.5f, true));
    if (kit.isMissing (pad))
        g.setColour (colours::hot);
    else
        g.setColour (hasSample ? colours::text : colours::textDim);
    const String name = hasSample ? kit.getName (pad) : "PAD " + String (pad % padsPerBank + 1);
    g.drawFittedText (name, text.removeFromTop (30.0f).toNearestInt(), juce::Justification::topLeft, 2, 0.8f);

    g.setFont (hudFont (10.0f));
    g.setColour (colours::textDim);
    const int outIdx = kit.getPad (pad).output;
    auto bottom = text.removeFromBottom (14.0f);
    g.drawText (noteName (defaultNoteForPad (pad)), bottom, juce::Justification::bottomLeft);
    if (outIdx > 0)
    {
        g.setColour (colours::cyan.withAlpha (0.85f));
        g.drawText ("O" + String (outIdx + 1), bottom, juce::Justification::bottomRight);
    }
    if (kit.isLoading (pad))
    {
        g.setColour (colours::accent);
        g.fillEllipse (r.getRight() - 14.0f, r.getBottom() - 14.0f, 6.0f, 6.0f);
    }
    if (const int loopBars = kit.getPad (pad).loopBars; loopBars > 0)
    {
        // Lap o: its length, bottom right (left of the lock).
        g.setFont (hudFont (10.0f, true));
        g.setColour (colours::accent);
        g.drawText (loopBarsName (loopBars), r.reduced (9.0f).withTrimmedRight (kit.isLocked (pad) ? 14.0f : 0.0f).removeFromBottom (14.0f),
                    juce::Justification::bottomRight);
    }
    if (kit.isLocked (pad))
    {
        // Small padlock.
        const auto lockArea = juce::Rectangle<float> (r.getRight() - 17.0f, r.getBottom() - 17.0f, 10.0f, 8.0f);
        g.setColour (colours::warn);
        g.fillRoundedRectangle (lockArea, 1.5f);
        g.drawEllipse (lockArea.getX() + 2.0f, lockArea.getY() - 5.0f, 6.0f, 8.0f, 1.4f);
    }
}

void PadButton::mouseDown (const juce::MouseEvent& e)
{
    editor.selectPad (pad);
    if (e.mods.isPopupMenu())
    {
        const bool isGate = ! editor.proc.kit.getPad (pad).oneShot;
        juce::PopupMenu m;
        m.addItem (2, isGate
                          ? juce::String::fromUTF8 ("Chuy\xe1\xbb\x83n sang M\xe1\xbb\x98T CH\xe1\xba\xa0M (ch\xe1\xba\xa1y h\xe1\xba\xbft)")
                          : juce::String::fromUTF8 ("Chuy\xe1\xbb\x83n sang GI\xe1\xbb\xae (nh\xe1\xba\xa3 tay l\xc3\xa0 d\xe1\xbb\xabng)"));
        m.addItem (3, juce::String::fromUTF8 ("\xe2\x96\xa0 D\xe1\xbb\xaaNG t\xe1\xba\xa5t c\xe1\xba\xa3 ti\xe1\xba\xbfng"));
        m.addSeparator();
        m.addItem (1, juce::String::fromUTF8 ("Xo\xc3\xa1 pad"), editor.proc.kit.getPath (pad).isNotEmpty());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this] (int r) {
            if (r == 1)
                editor.proc.kit.clearPad (pad);
            else if (r == 2)
            {
                auto p = editor.proc.kit.getPad (pad);
                p.oneShot = ! p.oneShot;
                editor.proc.kit.setPad (pad, p);
                editor.refreshPanel();
            }
            else if (r == 3)
                editor.proc.stopAllSound();
        });
        return;
    }
    held = true;
    editor.playPad (pad, true);
    repaint();
}

void PadButton::mouseUp (const juce::MouseEvent&)
{
    if (held)
        editor.playPad (pad, false);
    held = false;
    repaint();
}

bool PadButton::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("file:");
}

void PadButton::itemDropped (const SourceDetails& d)
{
    hover = false;
    juce::StringArray paths;
    paths.addLines (d.description.toString().fromFirstOccurrenceOf ("file:", false, false));
    editor.assignFiles (pad, paths);
}

bool PadButton::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (isAudioFile (juce::File (f)))
            return true;
    return false;
}

void PadButton::filesDropped (const juce::StringArray& files, int, int)
{
    hover = false;
    juce::StringArray audio;
    for (auto& f : files)
        if (isAudioFile (juce::File (f)))
            audio.add (f);
    editor.assignFiles (pad, audio);
}

// ---- WaveView ---------------------------------------------------------------------------

WaveView::WaveView (SamplerEditor& e) : editor (e) {}

juce::Rectangle<float> WaveView::plotArea() const
{
    return getLocalBounds().toFloat().reduced (12.0f).withTrimmedTop (26.0f);
}

void WaveView::paint (juce::Graphics& g)
{
    auto& kit = editor.proc.kit;
    const int pad = editor.getSelectedPad();
    auto bounds = getLocalBounds().toFloat();
    drawHudPanel (g, bounds, false, 8.0f);

    const auto* sample = kit.getSample (pad);
    g.setFont (hudFont (10.5f));
    g.setColour (colours::textDim);
    g.drawText ("// SAMPLE", bounds.reduced (12.0f, 8.0f).removeFromTop (16.0f), juce::Justification::centredLeft);

    auto plot = plotArea();
    drawGlass (g, plot);
    if (sample == nullptr)
        return;

    g.setFont (hudFont (13.0f, true));
    g.setColour (colours::text);
    auto head = bounds.reduced (12.0f, 6.0f).removeFromTop (18.0f).withTrimmedLeft (80.0f);
    g.drawText (kit.getName (pad), head, juce::Justification::centredLeft);
    g.setFont (hudFont (10.5f));
    g.setColour (colours::textDim);
    // What the analysis found: tempo and key of a loop, note of a one-shot.
    String found;
    const auto& info = sample->info;
    if (info.bpm > 0.0)
        found << String (info.bpm, 1) << " BPM";
    if (info.keyTonic >= 0)
        found << (found.isNotEmpty() ? juce::String::fromUTF8 ("  \xc2\xb7  ") : String()) << pitchClassName (info.keyTonic)
              << (info.keyMinor ? "m" : "");
    else if (info.note >= 0.0f)
        found << (found.isNotEmpty() ? juce::String::fromUTF8 ("  \xc2\xb7  ") : String()) << noteName ((int) std::lround (info.note));
    g.drawText (String (sample->seconds(), 2) + " s", head, juce::Justification::centredRight);
    if (found.isNotEmpty())
    {
        g.setFont (hudFont (11.5f, true));
        g.setColour (colours::accent);
        g.drawText (found, head.withTrimmedRight (64.0f), juce::Justification::centredRight);
    }

    // Waveform from the min/max overview.
    const auto& pk = sample->peaks;
    const int n = (int) pk.size() / 2;
    const auto inner = plot.reduced (6.0f);
    const float mid = inner.getCentreY(), half = inner.getHeight() * 0.5f;
    g.setColour (colours::accent.withAlpha (0.85f));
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

    // Start / end markers, the parts cut off dimmed.
    const auto& p = kit.getPad (pad);
    const float sx = inner.getX() + p.start * inner.getWidth();
    const float ex = inner.getX() + p.end * inner.getWidth();
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillRect (juce::Rectangle<float> (inner.getX(), inner.getY(), sx - inner.getX(), inner.getHeight()));
    g.fillRect (juce::Rectangle<float> (ex, inner.getY(), inner.getRight() - ex, inner.getHeight()));
    g.setColour (juce::Colour (0xff78ffaa));
    g.drawLine (sx, plot.getY(), sx, plot.getBottom(), 2.0f);
    g.setColour (colours::hot);
    g.drawLine (ex, plot.getY(), ex, plot.getBottom(), 2.0f);
    g.setFont (hudFont (10.0f, true));
    g.setColour (juce::Colour (0xff78ffaa));
    g.drawText ("S", juce::Rectangle<float> (sx + 3.0f, plot.getY() + 2.0f, 12.0f, 12.0f), juce::Justification::centredLeft);
    g.setColour (colours::hot);
    g.drawText ("E", juce::Rectangle<float> (ex + 3.0f, plot.getY() + 2.0f, 12.0f, 12.0f), juce::Justification::centredLeft);
}

void WaveView::mouseDown (const juce::MouseEvent& e)
{
    const int pad = editor.getSelectedPad();
    if (editor.proc.kit.getSample (pad) == nullptr)
        return;
    const auto inner = plotArea().reduced (6.0f);
    const auto& p = editor.proc.kit.getPad (pad);
    const float t = (e.position.x - inner.getX()) / inner.getWidth();
    dragging = std::abs (t - p.start) <= std::abs (t - p.end) ? 1 : 2;
    mouseDrag (e);
}

void WaveView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging == 0)
        return;
    const int pad = editor.getSelectedPad();
    const auto inner = plotArea().reduced (6.0f);
    const float t = juce::jlimit (0.0f, 1.0f, (e.position.x - inner.getX()) / inner.getWidth());
    auto p = editor.proc.kit.getPad (pad);
    if (dragging == 1)
        p.start = juce::jmin (t, p.end - 0.001f);
    else
        p.end = juce::jmax (t, p.start + 0.001f);
    p.start = juce::jlimit (0.0f, 1.0f, p.start);
    p.end = juce::jlimit (0.0f, 1.0f, p.end);
    editor.proc.kit.setPad (pad, p);
    repaint();
}

// ---- DropButton / KeysSoundBox ---------------------------------------------------------

namespace
{
    // Sounds and folders among dropped paths.
    juce::StringArray droppable (const juce::StringArray& paths)
    {
        juce::StringArray out;
        for (const auto& p : paths)
            if (isAudioFile (juce::File (p)) || juce::File (p).isDirectory())
                out.add (p);
        return out;
    }
    juce::StringArray dragged (const juce::DragAndDropTarget::SourceDetails& d)
    {
        juce::StringArray paths;
        paths.addLines (d.description.toString().fromFirstOccurrenceOf ("file:", false, false));
        paths.removeEmptyStrings();
        return droppable (paths);
    }
}

bool DropButton::isInterestedInDragSource (const SourceDetails& d)
{
    return onDrop != nullptr && d.description.toString().startsWith ("file:");
}

void DropButton::itemDropped (const SourceDetails& d)
{
    setHover (false);
    const auto paths = dragged (d);
    if (! paths.isEmpty() && onDrop)
        onDrop (paths);
}

bool DropButton::isInterestedInFileDrag (const juce::StringArray& files)
{
    return onDrop != nullptr && ! droppable (files).isEmpty();
}

void DropButton::filesDropped (const juce::StringArray& files, int, int)
{
    setHover (false);
    const auto paths = droppable (files);
    if (! paths.isEmpty() && onDrop)
        onDrop (paths);
}

void DropButton::paintOverChildren (juce::Graphics& g)
{
    if (! hover)
        return;
    g.setColour (colours::accent);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 4.0f, 2.0f);
}

KeysSoundBox::KeysSoundBox (SamplerEditor& e) : editor (e)
{
    setTooltip (juce::String::fromUTF8 ("\xc3\x82m cho ph\xc3\xadm: ph\xc3\xadm ch\xe1\xbb\xaf v\xc3\xa0 n\xe1\xbb\x91t MIDI t\xe1\xbb\xab E2 tr\xe1\xbb\x9f l\xc3\xaan ch\xc6\xa1i \xc3\xa2m n\xc3\xa0y, pad gi\xe1\xbb\xaf \xc3\xa2m c\xe1\xbb\xa7" "a pad. K\xc3\xa9o \xc3\xa2m v\xc3\xa0o \xc4\x91\xc3\xa2y"));
}

void KeysSoundBox::paint (juce::Graphics& g)
{
    auto& kit = editor.proc.kit;
    const bool zones = kit.keyZoneCount() > 0;
    const bool has = zones || kit.getPath (keysSlot).isNotEmpty();
    const bool on = kit.getKeys().enabled;
    const auto area = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (hover ? juce::Colour (0xff12303c) : juce::Colour (0xff0b141b));
    g.fillRoundedRectangle (area, 5.0f);
    g.setColour (hover ? colours::accent : (has && on ? colours::accent.withAlpha (0.6f) : colours::outline));
    g.drawRoundedRectangle (area, 5.0f, hover ? 2.0f : 1.2f);
    auto r = getLocalBounds().reduced (10, 0);
    g.setFont (hudFont (10.5f, true));
    g.setColour (colours::textDim);
    g.drawText (juce::String::fromUTF8 ("\xc3\x82M PH\xc3\x8dM"), r.removeFromLeft (64), juce::Justification::centredLeft);
    if (has && ! zones)
    {
        g.setFont (hudFont (10.0f));
        g.drawText (noteName (kit.getKeys().rootNote), r.removeFromRight (40), juce::Justification::centredRight);
    }
    g.setFont (hudFont (12.0f, has));
    g.setColour (has ? (on ? colours::text : colours::textDim) : colours::textDim.withAlpha (0.6f));
    g.drawText (has ? editor.proc.keysSoundName() : juce::String (juce::String::fromUTF8 ("\xe2\x80\x94")), r, juce::Justification::centredLeft, true);
}

void KeysSoundBox::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
    {
        editor.setTab (1);
        return;
    }
    juce::PopupMenu m;
    m.addItem (1, juce::String::fromUTF8 ("M\xe1\xbb\x9f tab PH\xc3\x8dM"));
    m.addItem (2, juce::String::fromUTF8 ("B\xe1\xbb\x8f \xc3\xa2m"), editor.proc.kit.getPath (keysSlot).isNotEmpty() || editor.proc.kit.keyZoneCount() > 0);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this] (int r) {
        if (r == 1)
            editor.setTab (1);
        else if (r == 2)
        {
            editor.proc.kit.clearPad (keysSlot);
            editor.proc.kit.clearKeyZones();
            repaint();
        }
    });
}

bool KeysSoundBox::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("file:");
}

void KeysSoundBox::itemDropped (const SourceDetails& d)
{
    hover = false;
    editor.assignKeysPaths (dragged (d));
    repaint();
}

bool KeysSoundBox::isInterestedInFileDrag (const juce::StringArray& files)
{
    return ! droppable (files).isEmpty();
}

void KeysSoundBox::filesDropped (const juce::StringArray& files, int, int)
{
    hover = false;
    editor.assignKeysPaths (droppable (files));
    repaint();
}

// ---- FolderTree -------------------------------------------------------------------------

void FolderTree::rebuild()
{
    rows.clear();
    auto& lib = editor.proc.library;
    const auto packs = lib.getFolders();
    const auto disabled = lib.getDisabledFolders();
    const auto hidden = lib.getHiddenFolders();

    // The folder of every sound not hidden, relative to its pack.
    std::vector<std::vector<std::string>> dirs ((size_t) packs.size());
    for (const auto& e : editor.libraryEntries())
        if (juce::isPositiveAndBelow (e.folder, packs.size()) && PackLibrary::isVisible (e, packs, {}, hidden))
        {
            const auto parent = e.file.getParentDirectory();
            const auto& root = packs.getReference (e.folder);
            dirs[(size_t) e.folder].push_back (parent == root ? std::string() : parent.getRelativePathFrom (root).toStdString());
        }

    for (int p = 0; p < packs.size(); ++p)
    {
        const auto tree = buildFolderTree (dirs[(size_t) p], {});
        const auto& root = packs.getReference (p);
        Row r;
        r.kind = Kind::Pack;
        r.pack = p;
        r.dir = root;
        r.name = root.getFileName();
        r.count = tree[0].count;
        r.enabled = ! disabled.contains (root.getFullPathName());
        r.hasChildren = r.enabled && ! tree[0].children.empty();
        r.open = r.hasChildren && expanded.count (root.getFullPathName()) > 0;
        rows.push_back (r);
        if (r.open)
            for (int c : tree[0].children)
                addFolderRows (p, tree, c);
    }

    Row header;
    header.kind = Kind::CollectionsHeader;
    rows.push_back (header);
    const auto cols = lib.getCollections();
    for (int i = 0; i < (int) cols.size(); ++i)
    {
        Row r;
        r.kind = Kind::Collection;
        r.collection = i;
        r.name = cols[(size_t) i].name;
        r.count = cols[(size_t) i].files.size();
        rows.push_back (r);
    }
    setSize (getWidth(), contentHeight());
    repaint();
}

void FolderTree::addFolderRows (int pack, const std::vector<FolderNode>& tree, int node)
{
    const auto& n = tree[(size_t) node];
    Row r;
    r.kind = Kind::Folder;
    r.pack = pack;
    r.dir = editor.proc.library.getFolders()[pack].getChildFile (String::fromUTF8 (n.rel.c_str()));
    r.name = String::fromUTF8 (n.name.c_str());
    r.count = n.count;
    r.depth = n.depth;
    r.hasChildren = ! n.children.empty();
    r.open = r.hasChildren && expanded.count (r.dir.getFullPathName()) > 0;
    rows.push_back (r);
    if (r.open)
        for (int c : n.children)
            addFolderRows (pack, tree, c);
}

void FolderTree::paint (juce::Graphics& g)
{
    const auto& filterDir = editor.getFolderFilter();
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        const auto& r = rows[(size_t) i];
        auto area = juce::Rectangle<int> (0, i * rowHeight, getWidth(), rowHeight);
        const bool chosen = (r.kind == Kind::Collection && r.collection == editor.getCollectionFilter())
                            || ((r.kind == Kind::Pack || r.kind == Kind::Folder) && filterDir != juce::File() && r.dir == filterDir);
        if (chosen)
        {
            g.setColour (juce::Colour (0xff12303c));
            g.fillRoundedRectangle (area.toFloat().reduced (1.0f), 3.0f);
        }
        if (i == dropRow)
        {
            g.setColour (colours::accent);
            g.drawRoundedRectangle (area.toFloat().reduced (1.0f), 3.0f, 1.5f);
        }

        if (r.kind == Kind::CollectionsHeader)
        {
            g.setColour (colours::outline);
            g.fillRect (4, area.getY() + 2, getWidth() - 8, 1);
            g.setFont (hudFont (10.0f, true));
            g.setColour (colours::textDim);
            g.drawText (juce::String::fromUTF8 ("B\xe1\xbb\x98 S\xc6\xafU T\xe1\xba\xacP"), area.withTrimmedLeft (4), juce::Justification::centredLeft);
            g.setFont (hudFont (14.0f, true));
            g.setColour (colours::accent);
            g.drawText ("+", area.removeFromRight (22), juce::Justification::centred);
            continue;
        }

        int x = 4 + r.depth * 12;
        if (r.hasChildren)
        {
            juce::Path tri;
            const float cx = (float) x + 5.0f, cy = (float) area.getCentreY();
            if (r.open)
                tri.addTriangle (cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
            else
                tri.addTriangle (cx - 2.0f, cy - 4.0f, cx - 2.0f, cy + 4.0f, cx + 3.0f, cy);
            g.setColour (colours::textDim);
            g.fillPath (tri);
        }
        x += 13;
        if (r.kind == Kind::Pack)
        {
            const auto box = juce::Rectangle<float> ((float) x, (float) area.getCentreY() - 5.0f, 10.0f, 10.0f);
            g.setColour (r.enabled ? colours::accent : colours::outline);
            g.drawRoundedRectangle (box, 2.0f, 1.2f);
            if (r.enabled)
                g.fillRoundedRectangle (box.reduced (2.5f), 1.0f);
            x += 15;
        }
        else if (r.kind == Kind::Collection)
        {
            g.setColour (colours::accent.withAlpha (0.8f));
            g.fillEllipse ((float) x - 9.0f, (float) area.getCentreY() - 2.5f, 5.0f, 5.0f);
        }
        const auto countText = String (r.count);
        g.setFont (hudFont (10.0f));
        g.setColour (colours::textDim);
        g.drawText (countText, area.removeFromRight (44).withTrimmedRight (4), juce::Justification::centredRight);
        g.setFont (hudFont (11.0f, r.kind == Kind::Pack));
        g.setColour (r.enabled ? colours::text : colours::textDim.withAlpha (0.6f));
        g.drawText (r.name, area.withTrimmedLeft (x), juce::Justification::centredLeft, true);
    }
}

void FolderTree::mouseDown (const juce::MouseEvent& e)
{
    const int i = rowAt (e.y);
    if (! juce::isPositiveAndBelow (i, (int) rows.size()))
        return;
    const auto r = rows[(size_t) i];
    auto& lib = editor.proc.library;
    const auto filterInside = [this] (const juce::File& dir) {
        const auto& f = editor.getFolderFilter();
        return f != juce::File() && (f == dir || f.isAChildOf (dir));
    };

    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        switch (r.kind)
        {
            case Kind::Pack:
            {
                bool anyHidden = false;
                for (const auto& h : lib.getHiddenFolders())
                    anyHidden = anyHidden || juce::File (h).isAChildOf (r.dir);
                m.addItem (1, juce::String::fromUTF8 ("Qu\xc3\xa9t l\xe1\xba\xa1i"));
                m.addItem (3, juce::String::fromUTF8 ("Hi\xe1\xbb\x87n folder \xc4\x91\xc3\xa3 \xe1\xba\xa9n"), anyHidden);
                m.addSeparator();
                m.addItem (2, juce::String::fromUTF8 ("B\xe1\xbb\x8f folder n\xc3\xa0y"));
                break;
            }
            case Kind::Folder:
                m.addItem (4, juce::String::fromUTF8 ("\xe1\xba\xa8n folder n\xc3\xa0y"));
                break;
            case Kind::CollectionsHeader:
                m.addItem (5, juce::String::fromUTF8 ("B\xe1\xbb\x99 s\xc6\xb0u t\xe1\xba\xadp m\xe1\xbb\x9bi"));
                break;
            case Kind::Collection:
                m.addItem (6, juce::String::fromUTF8 ("\xc4\x90\xe1\xbb\x95i t\xc3\xaan"));
                m.addItem (7, juce::String::fromUTF8 ("X\xc3\xb3" "a b\xe1\xbb\x99 s\xc6\xb0u t\xe1\xba\xadp"));
                break;
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, r, filterInside] (int choice) {
            auto& library = editor.proc.library;
            switch (choice)
            {
                case 1: library.rescan(); break;
                case 2:
                    if (filterInside (r.dir))
                        editor.setFolderFilter ({});
                    library.removeFolder (r.pack);
                    break;
                case 3: library.showHiddenIn (r.dir); break;
                case 4:
                    if (filterInside (r.dir))
                        editor.setFolderFilter ({});
                    library.setFolderHidden (r.dir, true);
                    break;
                case 5: editor.newCollection ({}); break;
                case 6: editor.renameCollection (r.collection); break;
                case 7:
                    if (editor.getCollectionFilter() == r.collection)
                        editor.setCollectionFilter (-1);
                    else if (editor.getCollectionFilter() > r.collection)
                        editor.setCollectionFilter (editor.getCollectionFilter() - 1);
                    library.removeCollection (r.collection);
                    break;
                default: break;
            }
        });
        return;
    }

    const int arrowX = 4 + r.depth * 12;
    switch (r.kind)
    {
        case Kind::Pack:
        case Kind::Folder:
            if (r.hasChildren && e.x < arrowX + 13)
            {
                const auto key = r.dir.getFullPathName();
                if (! expanded.erase (key))
                    expanded.insert (key);
                rebuild();
                editor.resized();
                return;
            }
            if (r.kind == Kind::Pack && e.x < arrowX + 28)
            {
                if (r.enabled && filterInside (r.dir))
                    editor.setFolderFilter ({});
                lib.setFolderEnabled (r.dir, ! r.enabled);
                return;
            }
            if (r.enabled)
                editor.setFolderFilter (editor.getFolderFilter() == r.dir ? juce::File() : r.dir);
            return;
        case Kind::CollectionsHeader:
            if (e.x >= getWidth() - 24)
                editor.newCollection ({});
            return;
        case Kind::Collection:
            editor.setCollectionFilter (editor.getCollectionFilter() == r.collection ? -1 : r.collection);
            return;
    }
}

void FolderTree::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 8)
        return;
    const int i = rowAt (e.getMouseDownY());
    if (! juce::isPositiveAndBelow (i, (int) rows.size()))
        return;
    const auto& r = rows[(size_t) i];
    if (r.kind != Kind::Pack && r.kind != Kind::Folder)
        return;
    if (auto* c = juce::DragAndDropContainer::findParentDragContainerFor (this))
        if (! c->isDragAndDropActive())
            c->startDragging ("file:" + r.dir.getFullPathName(), this);
}

bool FolderTree::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("file:");
}

void FolderTree::itemDragMove (const SourceDetails& d)
{
    const int i = rowAt (d.localPosition.y);
    const bool ok = juce::isPositiveAndBelow (i, (int) rows.size())
                    && (rows[(size_t) i].kind == Kind::Collection || rows[(size_t) i].kind == Kind::CollectionsHeader);
    if ((ok ? i : -1) != dropRow)
    {
        dropRow = ok ? i : -1;
        repaint();
    }
}

void FolderTree::itemDragExit (const SourceDetails&)
{
    dropRow = -1;
    repaint();
}

void FolderTree::itemDropped (const SourceDetails& d)
{
    juce::StringArray paths;
    paths.addLines (d.description.toString().fromFirstOccurrenceOf ("file:", false, false));
    dropFiles (paths, d.localPosition.y);
}

void FolderTree::fileDragMove (const juce::StringArray& files, int, int y)
{
    bool anyFile = false;
    for (const auto& f : files)
        anyFile = anyFile || isAudioFile (juce::File (f));
    const int i = rowAt (y);
    const bool ok = anyFile && juce::isPositiveAndBelow (i, (int) rows.size())
                    && (rows[(size_t) i].kind == Kind::Collection || rows[(size_t) i].kind == Kind::CollectionsHeader);
    if ((ok ? i : -1) != dropRow)
    {
        dropRow = ok ? i : -1;
        repaint();
    }
}

void FolderTree::fileDragExit (const juce::StringArray&)
{
    dropRow = -1;
    repaint();
}

void FolderTree::filesDropped (const juce::StringArray& files, int, int y)
{
    // Folders from Explorer become packs; sound files go into the collection under the mouse.
    for (const auto& f : files)
        if (juce::File (f).isDirectory())
            editor.proc.library.addFolder (juce::File (f));
    dropFiles (files, y);
    editor.resized();
}

void FolderTree::dropFiles (const juce::StringArray& paths, int y)
{
    dropRow = -1;
    repaint();
    juce::StringArray sounds;
    for (const auto& p : paths)
        if (isAudioFile (juce::File (p)))
            sounds.add (p);
    const int i = rowAt (y);
    if (sounds.isEmpty() || ! juce::isPositiveAndBelow (i, (int) rows.size()))
        return;
    if (rows[(size_t) i].kind == Kind::Collection)
        editor.proc.library.addToCollection (rows[(size_t) i].collection, sounds);
    else if (rows[(size_t) i].kind == Kind::CollectionsHeader)
        editor.newCollection (sounds);
}

// ---- CookOverlay ------------------------------------------------------------------------

CookOverlay::CookOverlay (SamplerEditor& e) : editor (e)
{
    shuffle.setButtonText (juce::String::fromUTF8 ("X\xc3\x81O"));
    cook.setButtonText (juce::String::fromUTF8 ("N\xe1\xba\xa4U"));
    close.setButtonText ("X");
    addFolder.setButtonText (juce::String::fromUTF8 ("+ TH\xc3\x8aM FOLDER"));
    splitOutToggle.setButtonText ("CHIA OUT 2..8");
    splitOutToggle.setToggleState (true, juce::dontSendNotification);
    splitOutToggle.setTooltip (juce::String::fromUTF8 ("T\xe1\xbb\xb1 chia 16 pad ra Out 2..8 v\xc3\xa0 PH\xc3\x8dM ra Out 7 (kh\xe1\xbb\x9bp template 8 track FL)"));
    cook.setToggleState (true, juce::dontSendNotification);
    shuffle.onClick = [this] { reroll(); };
    close.onClick = [this] { setVisible (false); };
    addFolder.onClick = [this] { editor.addPackFolder(); };
    cook.onClick = [this] {
        const auto& all = genrePresets();
        const auto& g = all[(size_t) juce::jlimit (0, (int) all.size() - 1, recipe)];
        const bool split = splitOutToggle.getToggleState();
        const int base = editor.getBank() * padsPerBank;

        editor.proc.kit.setGenreSlug (g.slug);
        editor.proc.kit.setSplitOutputs (split);

        SongSettings sg = editor.proc.kit.getSong();
        sg.tempo = (double) g.bpm;
        sg.key = g.defaultTonic;
        sg.minor = g.isMinor;
        sg.genreIndex = juce::jlimit (0, (int) all.size() - 1, recipe);
        editor.proc.kit.setSong (sg);

        editor.proc.setRepeatStep (g.repeatStep);
        editor.proc.setRepeatSwing (g.swing);

        for (int i = 0; i < padsPerBank; ++i)
        {
            if (picks[(size_t) i].existsAsFile())
            {
                const auto& r = g.pads[(size_t) i];
                editor.proc.kit.assign (base + i, picks[(size_t) i], r.tag, false);
                auto p = padSettingsForGenre (g, i, split);
                for (const auto& en : editor.entries)
                    if (en.loop && en.file == picks[(size_t) i])
                    {
                        applyLoopSettings (p);
                        break;
                    }
                p.followKey = isPitched (r.tag);
                editor.proc.kit.setPad (base + i, p);

                auto fx = editor.proc.kit.getFx (base + i);
                fx.slots = {};
                int slotIdx = 0;
                for (const char* hint : r.fxHints)
                    if (hint != nullptr && hint[0] != '\0' && isPadFxKey (hint) && slotIdx < fxSlotsPerPad)
                        fx.slots[(size_t) slotIdx++] = defaultFxSlot (hint);
                fx.send[0] = r.sendA;
                fx.send[1] = r.sendB;
                editor.proc.kit.setFx (base + i, fx);
            }
            else
                editor.proc.kit.clearPad (base + i);
        }

        // Keys scale, tonic, output (Out 7 when split is on), and auto-pick instrument when empty.
        auto ks = editor.proc.kit.getKeys();
        ks.scale = (int) g.scale;
        ks.scaleKey = g.defaultTonic;
        ks.output = split ? g.keysOutput : 0;
        editor.proc.kit.setKeys (ks);

        if (editor.keysAreEmpty())
        {
            const auto fromCollections = chosenCollectionFiles();
            auto kpool = editor.entriesFor (g.keysTag, &folderOn, &fromCollections);
            if (kpool.empty())
                for (const auto& en : editor.allEntries())
                    if (! en.loop && isInstrument (en.tag) && en.folder < (int) folderOn.size() && folderOn[(size_t) en.folder])
                        kpool.push_back (en);
            if (! kpool.empty())
            {
                const auto& picked = kpool[(size_t) editor.random.nextInt ((int) kpool.size())];
                editor.proc.assignKeysSound (picked.file, picked.tag);
            }
        }

        editor.selectPad (base);
        editor.showToast (juce::String::fromUTF8 (g.name) + "  " + juce::String ((int) g.bpm) + " BPM"
                          + (split ? juce::String ("  OUT 2..8") : juce::String()));
        setVisible (false);
    };
    addAndMakeVisible (splitOutToggle);
    for (auto* b : { &shuffle, &cook, &close, &addFolder })
        addAndMakeVisible (b);
}

juce::Rectangle<int> CookOverlay::panelArea() const
{
    return getLocalBounds().withSizeKeepingCentre (juce::jmin (getWidth() - 32, 1020), juce::jmin (getHeight() - 32, 668));
}

juce::Rectangle<int> CookOverlay::cardArea (int i) const
{
    const auto p = panelArea().reduced (28);
    constexpr int cols = 5;
    const int w = (p.getWidth() - (cols - 1) * 8) / cols;
    const int row = i / cols, col = i % cols;
    return { p.getX() + col * (w + 8), p.getY() + 56 + row * 78, w, 70 };
}

juce::Rectangle<int> CookOverlay::folderArea (int i) const
{
    const auto p = panelArea().reduced (28);
    const int w = (p.getWidth() - 3 * 10) / 4;
    return { p.getX() + (i % 4) * (w + 10), p.getY() + 250 + (i / 4) * 30, w, 26 };
}

juce::Rectangle<int> CookOverlay::collectionArea (int i) const
{
    return folderArea (editor.proc.library.getFolders().size() + i);
}

std::set<juce::String> CookOverlay::chosenCollectionFiles() const
{
    std::set<juce::String> files;
    const auto cols = editor.proc.library.getCollections();
    for (size_t i = 0; i < cols.size() && i < collectionOn.size(); ++i)
        if (collectionOn[i])
            for (const auto& f : cols[i].files)
                files.insert (f);
    return files;
}

juce::Rectangle<int> CookOverlay::slotArea (int i) const
{
    const auto p = panelArea().reduced (28);
    const int w = (p.getWidth() - 7 * 8) / 8;
    const int row = i / 8, col = i % 8;
    return { p.getX() + col * (w + 8), p.getY() + 362 + row * 72, w, 64 };
}

void CookOverlay::open()
{
    if (const auto* g = findGenreBySlug (editor.proc.kit.getGenreSlug().toStdString()))
        recipe = (int) g->id;
    splitOutToggle.setToggleState (editor.proc.kit.getSplitOutputs(), juce::dontSendNotification);
    folderOn.assign ((size_t) editor.proc.library.getFolders().size(), true);
    collectionOn.assign (editor.proc.library.getCollections().size(), false);
    resized();
    reroll();
    setVisible (true);
    toFront (true);
}

void CookOverlay::libraryChanged()
{
    folderOn.resize ((size_t) editor.proc.library.getFolders().size(), true);
    collectionOn.resize (editor.proc.library.getCollections().size(), false);
    resized();
    reroll();
}

void CookOverlay::reroll()
{
    const auto& all = genrePresets();
    const auto& g = all[(size_t) juce::jlimit (0, (int) all.size() - 1, recipe)];
    std::vector<juce::File> used;
    // Collections switched on: their sounds only, whatever the folders say.
    const auto fromCollections = chosenCollectionFiles();
    for (int i = 0; i < padsPerBank; ++i)
    {
        const Tag wantTag = g.pads[(size_t) i].tag;
        auto pool = editor.entriesFor (wantTag, &folderOn, &fromCollections);
        if (pool.empty())
        {
            // The packs have none of that kind: a close kind (any instrument for KEYS...).
            if (fromCollections.empty())
            {
                for (const auto& e : editor.allEntries())
                    if (e.tag != wantTag && sameGroup (e.tag, wantTag)
                        && e.folder < (int) folderOn.size() && folderOn[(size_t) e.folder])
                        pool.push_back (e);
            }
            else
            {
                for (const auto& e : editor.libraryEntries())
                    if (e.tag != wantTag && sameGroup (e.tag, wantTag)
                        && fromCollections.count (e.file.getFullPathName()) > 0)
                        pool.push_back (e);
            }
        }
        // Prefer files not already on another pad of this bank.
        std::vector<PackLibrary::Entry> fresh;
        // In the song's key first (same key or its relative), when the song has one.
        const auto& song = editor.proc.kit.getSong();
        auto inKey = [&song] (const PackLibrary::Entry& e) {
            if (song.key < 0)
                return true;
            int tonic = e.keyTonic;
            bool minor = e.keyMinor;
            if (tonic < 0 && e.note >= 0.0f)
            {
                tonic = (int) std::lround (e.note) % 12;
                minor = song.minor;
            }
            if (tonic < 0)
                return true; // drums and unknowns fit any key
            const int relative = minor ? (tonic + 3) % 12 : (tonic + 9) % 12;
            return (tonic == song.key && minor == song.minor) || (relative == song.key && minor != song.minor)
                   || semitonesToKey (tonic, minor, song.key, song.minor) == 0;
        };
        for (int pass = 0; pass < 2 && fresh.empty(); ++pass)
            for (auto& e : pool)
                if (std::find (used.begin(), used.end(), e.file) == used.end() && ! e.loop && (pass == 1 || inKey (e)))
                    fresh.push_back (e);
        auto& from = fresh.empty() ? pool : fresh;
        picks[(size_t) i] = from.empty() ? juce::File() : from[(size_t) editor.random.nextInt ((int) from.size())].file;
        used.push_back (picks[(size_t) i]);
    }
    repaint();
}

void CookOverlay::resized()
{
    const auto p = panelArea();
    close.setBounds (p.getRight() - 44, p.getY() + 14, 30, 26);
    splitOutToggle.setBounds (p.getX() + 28, p.getBottom() - 26 - 36, 170, 32);
    shuffle.setBounds (p.getRight() - 28 - 296, p.getBottom() - 26 - 40, 138, 40);
    cook.setBounds (p.getRight() - 28 - 148, p.getBottom() - 26 - 40, 148, 40);
    addFolder.setBounds (collectionArea ((int) editor.proc.library.getCollections().size()).withWidth (160));
}

void CookOverlay::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.75f));
    const auto p = panelArea();
    drawHudPanel (g, p.toFloat(), true, 12.0f);

    const auto inner = p.reduced (28);
    g.setColour (colours::text);
    g.setFont (hudFont (20.0f, true));
    g.drawText (juce::String::fromUTF8 ("TH\xe1\xbb\x82 LO\xe1\xba\xa0I"), inner.getX(), inner.getY(), 400, 28, juce::Justification::centredLeft);

    g.setFont (hudFont (11.0f, true));
    g.setColour (colours::textDim);
    g.drawText ("10 GU", inner.getX(), inner.getY() + 36, 200, 16, juce::Justification::centredLeft);
    g.drawText (editor.proc.library.getCollections().empty() ? String ("FOLDER PACK") : juce::String::fromUTF8 ("FOLDER PACK  \xc2\xb7  B\xe1\xbb\x98 S\xc6\xafU T\xe1\xba\xacP"),
                inner.getX(), inner.getY() + 230, 400, 16, juce::Justification::centredLeft);
    g.drawText (juce::String::fromUTF8 ("KIT  \xc2\xb7  BANK ") + String::charToString ((juce::juce_wchar) ('A' + editor.getBank())), inner.getX(),
                inner.getY() + 342, 300, 16, juce::Justification::centredLeft);

    static constexpr const char* tonicNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const auto& all = genrePresets();
    for (int i = 0; i < (int) all.size(); ++i)
    {
        const auto& gp = all[(size_t) i];
        const auto style = styleOf ((ui::Family) gp.family);
        const auto area = cardArea (i).toFloat();
        drawFaceplate (g, area, style);
        if (i == recipe)
        {
            g.setColour (colours::accent);
            g.drawRoundedRectangle (area.expanded (2.0f), 8.0f, 2.5f);
        }
        g.setColour (style.ink);
        g.setFont (hudFont (13.0f, true));
        g.drawText (String::fromUTF8 (gp.name), area.reduced (12.0f, 6.0f).removeFromTop (20.0f), juce::Justification::centredLeft);
        g.setFont (hudFont (10.5f));
        g.setColour (style.ink.withAlpha (0.78f));
        const String meta = String ((int) gp.bpm) + " BPM  \xc2\xb7  " + String (tonicNames[gp.defaultTonic % 12]) + (gp.isMinor ? "m" : "");
        g.drawText (meta, area.reduced (12.0f, 5.0f).removeFromBottom (16.0f), juce::Justification::centredLeft);
    }

    // Collections switched on take over from the folders (drawn dimmer then).
    const bool byCollection = ! chosenCollectionFiles().empty();
    const auto folders = editor.proc.library.getFolders();
    for (int i = 0; i < folders.size(); ++i)
    {
        const bool packOn = editor.proc.library.isFolderEnabled (folders[i]);
        const bool on = packOn && ! byCollection && i < (int) folderOn.size() && folderOn[(size_t) i];
        const auto a = folderArea (i).toFloat();
        g.setColour (on ? juce::Colour (0xff12303c) : colours::panel);
        g.fillRoundedRectangle (a, 5.0f);
        g.setColour (on ? colours::accent : colours::outline);
        g.drawRoundedRectangle (a, 5.0f, 1.2f);
        g.setFont (hudFont (11.0f));
        g.setColour (packOn ? colours::text : colours::textDim.withAlpha (0.5f));
        g.drawText (folders[i].getFileName(), a.reduced (12.0f, 0.0f), juce::Justification::centredLeft, true);
    }
    const auto cols = editor.proc.library.getCollections();
    for (int i = 0; i < (int) cols.size(); ++i)
    {
        const bool on = i < (int) collectionOn.size() && collectionOn[(size_t) i];
        const auto a = collectionArea (i).toFloat();
        g.setColour (on ? juce::Colour (0xff12303c) : colours::panel);
        g.fillRoundedRectangle (a, 5.0f);
        g.setColour (on ? colours::accent : colours::outline);
        g.drawRoundedRectangle (a, 5.0f, 1.2f);
        g.setColour (colours::accent.withAlpha (on ? 1.0f : 0.5f));
        g.fillEllipse (a.getX() + 10.0f, a.getCentreY() - 2.5f, 5.0f, 5.0f);
        g.setFont (hudFont (11.0f));
        g.setColour (colours::text);
        g.drawText (cols[(size_t) i].name, a.reduced (12.0f, 0.0f).withTrimmedLeft (10.0f), juce::Justification::centredLeft, true);
    }

    const auto& cur = all[(size_t) juce::jlimit (0, (int) all.size() - 1, recipe)];
    for (int i = 0; i < padsPerBank; ++i)
    {
        const auto a = slotArea (i).toFloat();
        const bool has = picks[(size_t) i].existsAsFile();
        g.setColour (juce::Colour (0xff10161c));
        g.fillRoundedRectangle (a, 6.0f);
        g.setColour (juce::Colour (0xff283741));
        g.drawRoundedRectangle (a, 6.0f, 1.0f);
        g.setColour (tagColour (cur.pads[(size_t) i].tag).withAlpha (has ? 1.0f : 0.3f));
        g.fillRoundedRectangle (a.reduced (6.0f).withHeight (4.0f), 2.0f);
        g.setFont (hudFont (10.5f, true));
        g.setColour (has ? colours::text : colours::textDim);
        g.drawText (String::fromUTF8 (tagName (cur.pads[(size_t) i].tag)), a.reduced (8.0f).withTrimmedTop (8.0f),
                    juce::Justification::topLeft);
        if (has)
        {
            g.setFont (hudFont (9.5f));
            g.setColour (colours::textDim);
            g.drawFittedText (picks[(size_t) i].getFileNameWithoutExtension(), a.reduced (8.0f).withTrimmedTop (24.0f).toNearestInt(),
                              juce::Justification::topLeft, 2, 0.8f);
        }
    }
}

void CookOverlay::mouseDown (const juce::MouseEvent& e)
{
    const auto& all = genrePresets();
    for (int i = 0; i < (int) all.size(); ++i)
        if (cardArea (i).contains (e.getPosition()))
        {
            recipe = i;
            reroll();
            return;
        }
    for (int i = 0; i < (int) folderOn.size(); ++i)
        if (folderArea (i).contains (e.getPosition()))
        {
            folderOn[(size_t) i] = ! folderOn[(size_t) i];
            reroll();
            return;
        }
    for (int i = 0; i < (int) collectionOn.size(); ++i)
        if (collectionArea (i).contains (e.getPosition()))
        {
            collectionOn[(size_t) i] = ! collectionOn[(size_t) i];
            reroll();
            return;
        }
    if (! panelArea().contains (e.getPosition()))
        setVisible (false);
}

// ---- SamplerEditor ----------------------------------------------------------------------

SamplerEditor::SamplerEditor (SamplerProcessor& processorRef) : AudioProcessorEditor (processorRef), proc (processorRef)
{
    setLookAndFeel (&lookAndFeel);

    // Top bar
    cookButton.setButtonText (juce::String::fromUTF8 ("TH\xe1\xbb\x82 LO\xe1\xba\xa0I"));
    cookButton.setTooltip (juce::String::fromUTF8 ("Ch\xe1\xbb\x8dn 1 trong 9 th\xe1\xbb\x83 lo\xe1\xba\xa1i \xc4\x91\xe1\xbb\x83 n\xe1\xba\xa5u kit, chia Out 2..8 v\xc3\xa0 ch\xe1\xbb\x8dn nh\xe1\xba\xa1" "c c\xe1\xbb\xa5 PH\xc3\x8dM"));
    cookButton.onClick = [this] { cookOverlay.open(); cookOverlay.setBounds (getLocalBounds()); };
    kitMenuButton.setButtonText (juce::String::fromUTF8 ("KIT \xe2\x96\xbe"));
    kitMenuButton.onClick = [this] {
        juce::PopupMenu zoom;
        zoom.addItem (10, "85%");
        zoom.addItem (11, "100%");
        zoom.addItem (12, "125%");
        zoom.addItem (13, "150%");

        juce::PopupMenu m;
        m.addItem (1, juce::String::fromUTF8 ("L\xc6\xb0u Kit"));
        m.addItem (2, juce::String::fromUTF8 ("M\xe1\xbb\x9f Kit"));
        m.addItem (3, juce::String::fromUTF8 ("\xc4\x90\xc3\xb3ng g\xc3\xb3i Kit"));
        m.addSubMenu (juce::String::fromUTF8 ("Ph\xc3\xb3ng to UI"), zoom);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&kitMenuButton), [this] (int r) {
            if (r == 1) saveKit();
            else if (r == 2) loadKit();
            else if (r == 3) packKit();
            else if (r == 10) setScaleFactor (0.85f);
            else if (r == 11) setScaleFactor (1.0f);
            else if (r == 12) setScaleFactor (1.25f);
            else if (r == 13) setScaleFactor (1.5f);
        });
    };
    stopAllButton.setButtonText (juce::String::fromUTF8 ("\xe2\x96\xa0 D\xe1\xbb\xaaNG"));
    stopAllButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xfff87171));
    stopAllButton.onClick = [this] {
        proc.stopAllSound();
        showToast (juce::String::fromUTF8 ("\xc4\x90\xc3\x83 D\xe1\xbb\xaaNG T\xe1\xba\xa4T C\xe1\xba\xa2 TI\xe1\xba\xbeNG"));
    };
    for (auto* b : { &cookButton, &stopAllButton, &kitMenuButton })
        addAndMakeVisible (b);

    const char* tabNames[] = { "PAD", "PH\xc3\x8dM", "CHOP", "TH\xc6\xaf VI\xe1\xbb\x86N", "D\xe1\xba\xaaN \xc4\x90\xc6\xaf\xe1\xbb\x9cNG", "V\xe1\xba\xbc" };
    for (int i = 0; i < 6; ++i)
    {
        auto* b = tabs.add (new DropButton (String::fromUTF8 (tabNames[i])));
        b->setToggleState (i == 0, juce::dontSendNotification);
        if (i == 1)
        {
            b->onDrop = [this] (const juce::StringArray& paths) { assignKeysPaths (paths); };
            b->setTooltip (juce::String::fromUTF8 ("Th\xe1\xba\xa3 \xc3\xa2m v\xc3\xa0o \xc4\x91\xc3\xa2y: \xc3\xa2m cho ph\xc3\xadm (MIDI, ph\xc3\xadm ch\xe1\xbb\xaf)"));
        }
        b->onClick = [this, i] { setTab (i); };
        addAndMakeVisible (b);
    }

    // Library
    search.setTextToShowWhenEmpty (juce::String::fromUTF8 ("T\xc3\xacm"), colours::textDim);
    search.setFont (hudFont (13.0f));
    search.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff050c12));
    search.setColour (juce::TextEditor::outlineColourId, colours::outline);
    search.setColour (juce::TextEditor::textColourId, colours::text);
    search.onTextChange = [this] { refilter(); };
    addAndMakeVisible (search);

    for (const auto& c : chips)
    {
        auto* b = tagChips.add (new juce::TextButton (String::fromUTF8 (c.name)));
        const int filter = c.filter;
        b->setToggleState (filter == tagFilter, juce::dontSendNotification);
        b->onClick = [this, filter] {
            tagFilter = filter;
            for (int i = 0; i < tagChips.size(); ++i)
                tagChips[i]->setToggleState (chips[i].filter == tagFilter, juce::dontSendNotification);
            refilter();
        };
        addAndMakeVisible (b);
    }

    addFolderButton.setButtonText (juce::String::fromUTF8 ("+ TH\xc3\x8aM"));
    addFolderButton.onClick = [this] { addPackFolder(); };
    addAndMakeVisible (addFolderButton);
    folderView.setViewedComponent (&folderTree, false);
    folderView.setScrollBarsShown (true, false);
    folderView.setScrollBarThickness (6);
    addAndMakeVisible (folderView);

    sampleList.setModel (this);
    // Every click inside the editor comes here too: hold-to-hear in the list, keyboard focus back
    // to the editor (computer keyboard), and Nem (hover a row to hear it).
    addMouseListener (this, true);
    setWantsKeyboardFocus (true);
    tasteButton.setButtonText (juce::String::fromUTF8 ("N\xe1\xba\xbeM"));
    tasteButton.setClickingTogglesState (true);
    tasteButton.setToggleState (true, juce::dontSendNotification);
    tasteButton.setTooltip (juce::String::fromUTF8 ("R\xc3\xaa chu\xe1\xbb\x99t qua sample l\xc3\xa0 nghe, theo tempo v\xc3\xa0 t\xc3\xb4ng b\xc3\xa0i"));
    addAndMakeVisible (tasteButton);
    missingButton.setTooltip (juce::String::fromUTF8 ("File c\xe1\xbb\xa7" "a kit kh\xc3\xb4ng t\xc3\xacm th\xe1\xba\xa5y. B\xe1\xba\xa5m \xc4\x91\xe1\xbb\x83 ch\xe1\xbb\x8dn th\xc6\xb0 m\xe1\xbb\xa5" "c t\xc3\xacm l\xe1\xba\xa1i"));
    missingButton.setColour (juce::TextButton::textColourOffId, colours::hot);
    missingButton.onClick = [this] { relinkMissing(); };
    addChildComponent (missingButton);
    addChildComponent (libraryTable);
    addChildComponent (guideView);
    addAndMakeVisible (resampleBar);
    sampleList.setRowHeight (24);
    sampleList.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    sampleList.setColour (juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (sampleList);

    // Sample + pad device
    addAndMakeVisible (wave);
    shuffleButton.setButtonText (juce::String::fromUTF8 ("X\xc3\x81O"));
    shuffleButton.onClick = [this] { shufflePad (selectedPad); };
    lidButton.setButtonText (juce::String::fromUTF8 ("M\xe1\xbb\x9e N\xe1\xba\xaeP"));
    lidButton.onClick = [this] {
        lidOpen = devicePage == 0 ? ! lidOpen : lidOpen;
        setDevicePage (0);
    };
    {
        const juce::String names[] = { juce::String::fromUTF8 ("N\xc3\x9aM"), juce::String::fromUTF8 ("CO GI\xc3\x83N"), "FX",
                                       juce::String::fromUTF8 ("\xc4\x90I\xe1\xbb\x80U CH\xe1\xba\xbe"), juce::String::fromUTF8 ("L\xe1\xbb\x9aP") };
        const juce::String tips[] = { {}, juce::String::fromUTF8 ("Theo tempo v\xc3\xa0 t\xc3\xb4ng b\xc3\xa0i"),
                                      juce::String::fromUTF8 ("4 module v\xc3\xa0 2 bus g\xe1\xbb\xadi"),
                                      juce::String::fromUTF8 ("LFO, \xc4\x91\xc6\xb0\xe1\xbb\x9dng bao ph\xe1\xbb\xa5, macro"),
                                      juce::String::fromUTF8 ("Nhi\xe1\xbb\x81u sample theo l\xe1\xbb\xb1" "c nh\xe1\xba\xa5n, lu\xc3\xa2n phi\xc3\xaan") };
        for (int i = 0; i < 5; ++i)
        {
            auto* b = pageButtons.add (new juce::TextButton (names[i]));
            b->setTooltip (tips[i]);
            b->onClick = [this, i] { setDevicePage (i); };
            addAndMakeVisible (b);
        }
    }
    lockButton.setButtonText (juce::String::fromUTF8 ("KHO\xc3\x81"));
    lockButton.setClickingTogglesState (true);
    lockButton.setTooltip (juce::String::fromUTF8 ("Gi\xe1\xbb\xaf pad n\xc3\xa0y khi X\xc3\x81O KIT"));
    lockButton.onClick = [this] { proc.kit.setLocked (selectedPad, lockButton.getToggleState()); for (auto* b : pads) b->repaint(); };
    gateQuickButton.setClickingTogglesState (true);
    gateQuickButton.setColour (juce::TextButton::buttonOnColourId, colours::cyan);
    gateQuickButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff0b0d11));
    gateQuickButton.setTooltip (juce::String::fromUTF8 ("GI\xe1\xbb\xae = nh\xe1\xba\xa3 tay l\xc3\xa0 d\xe1\xbb\xabng ngay | 1 CH\xe1\xba\xa0M = ch\xe1\xba\xa1y h\xe1\xba\xbft sample"));
    gateQuickButton.onClick = [this] {
        auto p = proc.kit.getPad (selectedPad);
        p.oneShot = ! gateQuickButton.getToggleState();
        proc.kit.setPad (selectedPad, p);
        refreshPanel();
    };
    filterModeBtn.setButtonText ("LP12");
    filterModeBtn.setColour (juce::TextButton::textColourOffId, ui::colours::accent);
    filterModeBtn.onClick = [this] {
        auto p = proc.kit.getPad (selectedPad);
        p.filterMode = (p.filterMode + 1) % 4;
        proc.kit.setPad (selectedPad, p);
        refreshPanel();
    };
    addAndMakeVisible (gateQuickButton);
    addAndMakeVisible (filterModeBtn);
    addAndMakeVisible (lockButton);
    addAndMakeVisible (shuffleButton);
    addAndMakeVisible (lidButton);
    addChildComponent (stretchView);
    addChildComponent (fxView);
    addChildComponent (modView);
    addChildComponent (layerView);
    addAndMakeVisible (macroStrip);
    addAndMakeVisible (songBar);

    auto addKnob = [this] (juce::OwnedArray<PadKnob>& to, PadKnob* k) {
        k->slider.setLookAndFeel (&knobLook);
        k->onEdit = [this] (PadKnob::Setter s) {
            auto pad = proc.kit.getPad (selectedPad);
            s (pad, 0.0);
            proc.kit.setPad (selectedPad, pad);
            wave.repaint();
        };
        to.add (k);
        addChildComponent (k);
    };

    using PS = PadSettings;
    // Lid closed: the four that matter most.
    addKnob (closedKnobs, new PadKnob (juce::String::fromUTF8 ("CAO \xc4\x90\xe1\xbb\x98"), -24, 24, 0, 0.1, " st", [] (const PS& p) { return p.tune; },
                                       [] (PS& p, double v) { p.tune = (float) v; }));
    addKnob (closedKnobs, new PadKnob (juce::String::fromUTF8 ("T\xe1\xbb\x90I / S\xc3\x81NG"), 200, 20000, 2000, 1, " Hz", [] (const PS& p) { return p.cutoffHz; },
                                       [] (PS& p, double v) { p.cutoffHz = (float) v; }));
    addKnob (closedKnobs, new PadKnob (juce::String::fromUTF8 ("\xc4\x90\xe1\xbb\x98 D\xc3\x80I"), 0, 1, 0.5, 0.001, "", [] (const PS& p) { return lengthOf (p); },
                                       [] (PS& p, double v) { setLength (p, v); }));
    addKnob (closedKnobs, new PadKnob (juce::String::fromUTF8 ("\xc3\x82M L\xc6\xaf\xe1\xbb\xa2NG"), -40, 12, -6, 0.1, " dB", [] (const PS& p) { return p.gainDb; },
                                       [] (PS& p, double v) { p.gainDb = (float) v; }));
    closedKnobs[2]->slider.textFromValueFunction = [] (double v) { return v >= 0.995 ? String ("MAX") : String (juce::roundToInt (v * 100.0)) + " %"; };
    closedKnobs[2]->slider.updateText();

    // Lid open: everything.
    addKnob (openKnobs, new PadKnob (juce::String::fromUTF8 ("CAO \xc4\x90\xe1\xbb\x98"), -24, 24, 0, 0.1, " st", [] (const PS& p) { return p.tune; },
                                     [] (PS& p, double v) { p.tune = (float) v; }));
    addKnob (openKnobs, new PadKnob ("TINH", -100, 100, 0, 1, " ct", [] (const PS& p) { return p.fine; },
                                     [] (PS& p, double v) { p.fine = (float) v; }));
    addKnob (openKnobs, new PadKnob ("ATTACK", 0.3, 2000, 30, 0.1, " ms", [] (const PS& p) { return p.attackMs; },
                                     [] (PS& p, double v) { p.attackMs = (float) v; }));
    addKnob (openKnobs, new PadKnob ("DECAY", 5, 10000, 600, 1, " ms", [] (const PS& p) { return p.decayMs; },
                                     [] (PS& p, double v) { p.decayMs = (float) v; }));
    addKnob (openKnobs, new PadKnob ("SUSTAIN", 0, 100, 50, 1, " %", [] (const PS& p) { return p.sustain * 100.0; },
                                     [] (PS& p, double v) { p.sustain = (float) (v / 100.0); }));
    addKnob (openKnobs, new PadKnob ("RELEASE", 5, 5000, 300, 1, " ms", [] (const PS& p) { return p.releaseMs; },
                                     [] (PS& p, double v) { p.releaseMs = (float) v; }));
    addKnob (openKnobs, new PadKnob ("CUTOFF", 40, 20000, 2000, 1, " Hz", [] (const PS& p) { return p.cutoffHz; },
                                     [] (PS& p, double v) { p.cutoffHz = (float) v; }));
    addKnob (openKnobs, new PadKnob (juce::String::fromUTF8 ("C\xe1\xbb\x98NG H\xc6\xaf\xe1\xbb\x9eNG"), 0, 100, 50, 1, " %", [] (const PS& p) { return p.resonance * 100.0; },
                                     [] (PS& p, double v) { p.resonance = (float) (v / 100.0); }));
    addKnob (openKnobs, new PadKnob (juce::String::fromUTF8 ("\xc3\x82M L\xc6\xaf\xe1\xbb\xa2NG"), -40, 12, -6, 0.1, " dB", [] (const PS& p) { return p.gainDb; },
                                     [] (PS& p, double v) { p.gainDb = (float) v; }));
    addKnob (openKnobs, new PadKnob ("PAN", -100, 100, 0, 1, "", [] (const PS& p) { return p.pan * 100.0; },
                                     [] (PS& p, double v) { p.pan = (float) (v / 100.0); }));
    addKnob (openKnobs, new PadKnob (juce::String::fromUTF8 ("L\xe1\xbb\xb0" "C NH\xe1\xba\xa4N"), 0, 100, 50, 1, " %", [] (const PS& p) { return p.velToVol * 100.0; },
                                     [] (PS& p, double v) { p.velToVol = (float) (v / 100.0); }));

    auto setupBox = [this] (juce::ComboBox& box, juce::Label& label, const String& caption) {
        label.setText (caption, juce::dontSendNotification);
        label.setFont (hudFont (11.5f, true));
        label.setJustificationType (juce::Justification::centredLeft);
        addChildComponent (box);
        addChildComponent (label);
    };
    modeBox.addItem (juce::String::fromUTF8 ("M\xe1\xbb\x98T CH\xe1\xba\xa0M"), 1);
    modeBox.addItem (juce::String::fromUTF8 ("GI\xe1\xbb\xae"), 2);
    modeBox.onChange = [this] {
        auto p = proc.kit.getPad (selectedPad);
        p.oneShot = modeBox.getSelectedId() == 1;
        proc.kit.setPad (selectedPad, p);
    };
    setupBox (modeBox, modeLabel, juce::String::fromUTF8 ("CH\xe1\xba\xbe \xc4\x90\xe1\xbb\x98"));
    chokeBox.addItem (juce::String::fromUTF8 ("T\xe1\xba\xaeT"), 1);
    for (int i = 1; i <= numChokeGroups; ++i)
        chokeBox.addItem (String (i), i + 1);
    chokeBox.onChange = [this] {
        auto p = proc.kit.getPad (selectedPad);
        p.choke = chokeBox.getSelectedId() - 1;
        proc.kit.setPad (selectedPad, p);
    };
    setupBox (chokeBox, chokeLabel, juce::String::fromUTF8 ("NH\xc3\x93M CH\xe1\xba\xb6N"));
    for (int i = 0; i < numOutputs; ++i)
        outBox.addItem (i == 0 ? String ("1-2") : String (i * 2 + 1) + "-" + String (i * 2 + 2), i + 1);
    outBox.onChange = [this] {
        auto p = proc.kit.getPad (selectedPad);
        p.output = outBox.getSelectedId() - 1;
        proc.kit.setPad (selectedPad, p);
    };
    setupBox (outBox, outLabel, juce::String::fromUTF8 ("\xc4\x90\xe1\xba\xa6U RA"));
    loopBarsBox.addItem (juce::String::fromUTF8 ("T\xe1\xba\xaeT"), 1);
    for (int i = 1; i < numLoopLengths; ++i)
        loopBarsBox.addItem (loopBarsName (i), i + 1);
    loopBarsBox.setTooltip (juce::String::fromUTF8 ("Gi\xe1\xbb\xaf pad l\xc3\xa0 l\xe1\xba\xb7p v\xc3\xb9ng \xc4\x91\xc3\xa3 ch\xe1\xbb\x8dn theo s\xe1\xbb\x91 \xc3\xb4 nh\xe1\xbb\x8bp c\xe1\xbb\xa7" "a b\xc3\xa0i ( ph\xc3\xadm 6, 7 / 8 )"));
    loopBarsBox.onChange = [this] { setLoopBars (selectedPad, loopBarsBox.getSelectedId() - 1); };
    setupBox (loopBarsBox, loopBarsLabel, juce::String::fromUTF8 ("L\xe1\xba\xb6P \xc3\x94"));
    loopBarsLabel.setJustificationType (juce::Justification::centred);
    for (int i = 0; i < numLoopStarts; ++i)
        loopStartBox.addItem (loopStartName (i), i + 1);
    loopStartBox.setTooltip (juce::String::fromUTF8 ("L\xe1\xba\xb7p \xc3\xb4 b\xe1\xba\xaft \xc4\x91\xe1\xba\xa7u: ngay, \xc4\x91\xe1\xbb\xa3i t\xe1\xbb\x9bi ph\xc3\xa1" "ch ti\xe1\xba\xbfp theo, ho\xe1\xba\xb7" "c \xc4\x91\xe1\xba\xa7u \xc3\xb4 ti\xe1\xba\xbfp theo ( ph\xc3\xadm - )"));
    loopStartBox.onChange = [this] { setLoopStart (selectedPad, loopStartBox.getSelectedId() - 1); };
    addChildComponent (loopStartBox);
    monoToggle.setButtonText ("MONO");
    monoToggle.onClick = [this] {
        auto p = proc.kit.getPad (selectedPad);
        p.mono = monoToggle.getToggleState();
        proc.kit.setPad (selectedPad, p);
    };
    addChildComponent (monoToggle);

    // Pads
    for (int i = 0; i < 8; ++i)
    {
        auto* b = bankButtons.add (new juce::TextButton (String::charToString ((juce::juce_wchar) ('A' + i))));
        b->onClick = [this, i] { setBank (i); };
        b->setTooltip (juce::String::fromUTF8 ("Bank ") + String::charToString ((juce::juce_wchar) ('A' + i)) + juce::String::fromUTF8 (" (ph\xc3\xadm 4 / 5: bank tr\xc6\xb0\xe1\xbb\x9b" "c / sau)"));
        addAndMakeVisible (b);
    }
    shuffleKitButton.setButtonText (juce::String::fromUTF8 ("X\xc3\x81O KIT"));
    shuffleKitButton.onClick = [this] { shuffleKit(); };
    shuffleKitButton.setTooltip (juce::String::fromUTF8 ("Bank th\xc3\xa0nh b\xe1\xbb\x99 g\xc3\xb5 c\xc3\xa2n \xc3\xa2m l\xc6\xb0\xe1\xbb\xa3ng, pad kho\xc3\xa1 gi\xe1\xbb\xaf nguy\xc3\xaan"));
    addAndMakeVisible (shuffleKitButton);
    shuffleKeysButton.setButtonText (juce::String::fromUTF8 ("X\xc3\x81O PH\xc3\x8dM"));
    shuffleKeysButton.onClick = [this] { shuffleKeys (true); };
    shuffleKeysButton.setTooltip (juce::String::fromUTF8 ("Ch\xe1\xbb\x8dn m\xe1\xbb\x99t nh\xe1\xba\xa1" "c c\xe1\xbb\xa5 c\xc3\xb3 n\xe1\xbb\x91t cho PH\xc3\x8dM, ch\xe1\xbb\x89 khi PH\xc3\x8dM tr\xe1\xbb\x91ng"));
    addAndMakeVisible (shuffleKeysButton);
    splitOutButton.setButtonText ("CHIA OUT");
    splitOutButton.onClick = [this] { splitOutputsByRole(); };
    splitOutButton.setTooltip (juce::String::fromUTF8 ("Chia nhanh 16 pad ra Out 2..8 theo vai v\xc3\xa0 PH\xc3\x8dM ra Out 7"));
    addAndMakeVisible (splitOutButton);
    for (int i = 0; i < padsPerBank; ++i)
        addAndMakeVisible (pads.add (new PadButton (*this)));

    keysButton.setButtonText (juce::String::fromUTF8 ("B\xc3\x80N PH\xc3\x8dM"));
    keysButton.setClickingTogglesState (true);
    keysButton.setTooltip (juce::String::fromUTF8 ("Ch\xc6\xa1i b\xe1\xba\xb1ng b\xc3\xa0n ph\xc3\xadm m\xc3\xa1y t\xc3\xadnh: pad tr\xc3\xaan numpad (b\xe1\xba\xadt Num Lock), ph\xc3\xadm \xc4\x91\xc3\xa0n tr\xc3\xaan ph\xc3\xadm ch\xe1\xbb\xaf ( ` b\xe1\xba\xadt/t\xe1\xba\xaft )"));
    keysButton.onClick = [this] {
        proc.computerKeys.store (keysButton.getToggleState());
        releaseAllKeys();
        updateKeyButtons();
        if (keysButton.getToggleState())
            grabKeyboardFocus();
    };
    addAndMakeVisible (keysButton);
    loopButton.setButtonText (juce::String::fromUTF8 ("L\xe1\xba\xb6P"));
    loopButton.setClickingTogglesState (true);
    loopButton.setTooltip (juce::String::fromUTF8 ("Gi\xe1\xbb\xaf pad l\xc3\xa0 \xc4\x91\xc3\xa1nh l\xe1\xba\xb7p theo nh\xe1\xbb\x8bp b\xc3\xaan c\xe1\xba\xa1nh, c\xe1\xba\xa3 MIDI t\xe1\xbb\xab DAW ( ph\xc3\xadm 2 )"));
    loopButton.onClick = [this] { proc.setRepeat (loopButton.getToggleState()); };
    addAndMakeVisible (loopButton);
    for (int i = 0; i < NoteRepeat::numSteps; ++i)
        repeatBox.addItem (NoteRepeat::stepNames[i], i + 1);
    repeatBox.setTooltip (juce::String::fromUTF8 ("Nh\xe1\xbb\x8bp L\xe1\xba\xb6P, theo l\xc6\xb0\xe1\xbb\x9bi \xc3\xb4 nh\xe1\xbb\x8bp khi DAW ch\xe1\xba\xa1y ( ph\xc3\xadm 9 / 0 )"));
    repeatBox.onChange = [this] { proc.setRepeatStep (repeatBox.getSelectedId() - 1); };
    addAndMakeVisible (repeatBox);
    swingBox.addItem ("SW 0%", 1);
    swingBox.addItem ("SW 25%", 2);
    swingBox.addItem ("SW 50%", 3);
    swingBox.addItem ("SW 66%", 4);
    swingBox.setSelectedId (1, juce::dontSendNotification);
    swingBox.onChange = [this] {
        static constexpr float vals[4] = { 0.0f, 0.25f, 0.50f, 0.66f };
        const int idx = juce::jlimit (0, 3, swingBox.getSelectedId() - 1);
        proc.setRepeatSwing (vals[idx]);
    };
    addAndMakeVisible (swingBox);
    midiDragButton.setButtonText ("MIDI");
    midiDragButton.onMakeFile = [this] { return proc.keepLastMinute(); };
    midiDragButton.onClick = [this] { keepIdea(); };
    addAndMakeVisible (midiDragButton);
    layoutButton.setTooltip (juce::String::fromUTF8 ("B\xe1\xbb\x91 c\xe1\xbb\xa5" "c pad: PAD TH\xe1\xba\xacT (l\xc6\xb0\xe1\xbb\x9bi 4x4, pad 1 d\xc6\xb0\xe1\xbb\x9bi tr\xc3\xa1i) ho\xe1\xba\xb7" "c M\xc3\x81Y T\xc3\x8dNH (l\xc6\xb0\xe1\xbb\x9bi h\xc3\xacnh numpad, 15 pad, ph\xc3\xadm / l\xc3\xa0 pad 1)"));
    layoutButton.onClick = [this] {
        proc.padLayout.store (proc.padLayout.load() == 0 ? 1 : 0);
        releaseAllKeys();
        updateKeyButtons();
        resized();
    };
    addAndMakeVisible (layoutButton);
    addAndMakeVisible (keysSound);
    buildBindings();
    updateKeyButtons();

    outKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    outKnob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 66, 18);
    outKnob.setTextValueSuffix (" dB");
    outKnob.setLookAndFeel (&knobLook);
    addAndMakeVisible (outKnob);
    outAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.state, ids::outGain, outKnob);
    outKnobLabel.setText (juce::String::fromUTF8 ("\xc4\x90\xe1\xba\xa6U RA"), juce::dontSendNotification);
    outKnobLabel.setFont (hudFont (11.5f, true));
    outKnobLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (outKnobLabel);

    addChildComponent (chopView);
    addChildComponent (drawView);
    addChildComponent (keysView);
    addChildComponent (cookOverlay);

    setBank (0);
    setResizable (true, true);
    setResizeLimits (1180, 680, 1800, 1100);
    setSize (1180, 720);
    startTimerHz (30);

    // Empty kit: start in the genre picker.
    if (proc.kit.isEmpty())
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SamplerEditor> (this)] {
            if (safe != nullptr)
            {
                safe->cookOverlay.setBounds (safe->getLocalBounds());
                safe->cookOverlay.open();
            }
        });
}

SamplerEditor::~SamplerEditor()
{
    stopTimer();
    for (auto* k : closedKnobs)
        k->slider.setLookAndFeel (nullptr);
    for (auto* k : openKnobs)
        k->slider.setLookAndFeel (nullptr);
    outKnob.setLookAndFeel (nullptr);
    sampleList.setModel (nullptr);
    setLookAndFeel (nullptr);
}

std::vector<PackLibrary::Entry> SamplerEditor::entriesFor (Tag tag, const std::vector<bool>* mask,
                                                           const std::set<juce::String>* fromFiles) const
{
    std::vector<PackLibrary::Entry> out;
    if (fromFiles != nullptr && ! fromFiles->empty())
    {
        // Collections hold sounds from any pack, switched off or not.
        for (const auto& e : libraryAll)
            if (e.tag == tag && fromFiles->count (e.file.getFullPathName()) > 0)
                out.push_back (e);
        return out;
    }
    for (const auto& e : entries)
        if (e.tag == tag && (mask == nullptr || (e.folder < (int) mask->size() && (*mask)[(size_t) e.folder])))
            out.push_back (e);
    return out;
}

void SamplerEditor::setFolderFilter (const juce::File& dir)
{
    folderFilter = dir;
    collectionFilter = -1;
    refilter();
    folderTree.repaint();
}

void SamplerEditor::setCollectionFilter (int index)
{
    collectionFilter = index;
    folderFilter = juce::File();
    refilter();
    folderTree.repaint();
}

void SamplerEditor::newCollection (const juce::StringArray& files)
{
    auto* w = new juce::AlertWindow (juce::String::fromUTF8 ("B\xe1\xbb\x99 s\xc6\xb0u t\xe1\xba\xadp m\xe1\xbb\x9bi"), {}, juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", juce::String::fromUTF8 ("B\xe1\xbb\x99 s\xc6\xb0u t\xe1\xba\xadp ") + String ((int) proc.library.getCollections().size() + 1));
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (juce::String::fromUTF8 ("H\xe1\xbb\xa7y"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, files] (int result) {
        if (result == 1)
            proc.library.addCollection (w->getTextEditorContents ("name"), files);
    }), true);
}

void SamplerEditor::renameCollection (int index)
{
    const auto cols = proc.library.getCollections();
    if (! juce::isPositiveAndBelow (index, (int) cols.size()))
        return;
    auto* w = new juce::AlertWindow (juce::String::fromUTF8 ("\xc4\x90\xe1\xbb\x95i t\xc3\xaan"), {}, juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", cols[(size_t) index].name);
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (juce::String::fromUTF8 ("H\xe1\xbb\xa7y"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, index] (int result) {
        if (result == 1)
            proc.library.renameCollection (index, w->getTextEditorContents ("name"));
    }), true);
}

void SamplerEditor::libraryMenu (int row)
{
    // The clicked sound, or every selected one when it is part of the selection.
    juce::StringArray files;
    if (sampleList.isRowSelected (row))
    {
        const auto sel = sampleList.getSelectedRows();
        for (int i = 0; i < sel.size(); ++i)
            if (juce::isPositiveAndBelow (sel[i], (int) filtered.size()))
                files.add (filtered[(size_t) sel[i]].file.getFullPathName());
    }
    else
        files.add (filtered[(size_t) row].file.getFullPathName());

    juce::PopupMenu add;
    const auto cols = proc.library.getCollections();
    for (int i = 0; i < (int) cols.size(); ++i)
        add.addItem (100 + i, cols[(size_t) i].name);
    if (! cols.empty())
        add.addSeparator();
    add.addItem (1, juce::String::fromUTF8 ("B\xe1\xbb\x99 s\xc6\xb0u t\xe1\xba\xadp m\xe1\xbb\x9bi"));
    juce::PopupMenu m;
    m.addItem (3, juce::String::fromUTF8 ("D\xc3\xb9ng cho PH\xc3\x8dM"));
    m.addSubMenu (juce::String::fromUTF8 ("Th\xc3\xaam v\xc3\xa0o b\xe1\xbb\x99 s\xc6\xb0u t\xe1\xba\xadp"), add);
    if (collectionFilter >= 0)
        m.addItem (2, juce::String::fromUTF8 ("B\xe1\xbb\x8f kh\xe1\xbb\x8fi b\xe1\xbb\x99 s\xc6\xb0u t\xe1\xba\xadp n\xc3\xa0y"));
    const auto clicked = filtered[(size_t) row].file;
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, files, clicked] (int r) {
        if (r == 3)
            assignKeysPaths ({ clicked.getFullPathName() });
        else if (r == 1)
            newCollection (files);
        else if (r == 2)
            proc.library.removeFromCollection (collectionFilter, files);
        else if (r >= 100)
            proc.library.addToCollection (r - 100, files);
    });
}

void SamplerEditor::setTab (int t)
{
    tab = juce::jlimit (0, 5, t);
    libraryTable.setVisible (tab == 3);
    guideView.setVisible (tab == 4);
    if (tab == 4)
        guideView.refresh();
    drawView.setVisible (tab == 5);
    if (tab == 5)
        drawView.refresh();
    for (int i = 0; i < tabs.size(); ++i)
        tabs[i]->setToggleState (i == tab, juce::dontSendNotification);
    chopView.setVisible (tab == 2);
    keysView.setVisible (tab == 1);
    if (tab == 1)
        keysView.refresh();
    layoutPanel();
    repaint();
}

void SamplerEditor::selectPad (int pad)
{
    selectedPad = juce::jlimit (0, numPads - 1, pad);
    if (tab == 1)
        keysView.usePad (selectedPad);
    for (auto* b : pads)
        b->repaint();
    refreshPanel();
    wave.repaint();
}

void SamplerEditor::playPad (int pad, bool down)
{
    proc.triggerPad (pad, down);
}

void SamplerEditor::assignFiles (int firstPad, const juce::StringArray& paths)
{
    int pad = firstPad;
    for (auto& path : paths)
    {
        if (pad >= numPads)
            break;
        const juce::File f (path);
        if (! isAudioFile (f))
            continue;
        const auto lower = f.getFileNameWithoutExtension().toLowerCase();
        const auto tag = guessTag (lower.toStdString(), f.getParentDirectory().getFileName().toLowerCase().toStdString());
        proc.markAutoGateOnLoad (pad);
        proc.kit.assign (pad, f, tag, true);
        ++pad;
    }
    selectPad (firstPad);
}

void SamplerEditor::shufflePad (int pad)
{
    const auto tag = proc.kit.getTag (pad);
    if (proc.kit.getPath (pad).isEmpty())
        return;
    auto pool = entriesFor (tag, nullptr);
    pool.erase (std::remove_if (pool.begin(), pool.end(), [&] (const PackLibrary::Entry& e) {
        return e.file.getFullPathName() == proc.kit.getPath (pad) || e.loop;
    }), pool.end());
    if (pool.empty())
        return;
    proc.kit.assign (pad, pool[(size_t) random.nextInt ((int) pool.size())].file, tag, false);
}

bool SamplerEditor::keysAreEmpty() const
{
    return proc.kit.keyZoneCount() == 0 && proc.kit.getPath (keysSlot).isEmpty();
}

void SamplerEditor::shuffleKit()
{
    // Percussion of the packs that are on (the loops stay out), each with its measures.
    std::vector<ComboCandidate> pool;
    std::vector<const PackLibrary::Entry*> source;
    for (const auto& e : entries)
    {
        if (e.loop || ! isComboTag (e.tag))
            continue;
        ComboCandidate c;
        c.id = (int) pool.size();
        c.tag = e.tag;
        c.pack = e.folder;
        c.levelDb = e.levelDb;
        c.note = e.note;
        c.bands = e.bands;
        pool.push_back (c);
        source.push_back (&e);
    }
    if (pool.empty())
    {
        showToast (juce::String::fromUTF8 ("Th\xc6\xb0 vi\xe1\xbb\x87n ch\xc6\xb0" "a c\xc3\xb3 \xc3\xa2m g\xc3\xb5"));
        return;
    }
    const int base = bank * padsPerBank;
    std::array<int, comboPads> fixed;
    fixed.fill (-1);
    for (int i = 0; i < comboPads; ++i)
        if (proc.kit.isLocked (base + i))
            for (size_t k = 0; k < source.size(); ++k)
                if (source[k]->file.getFullPathName() == proc.kit.getPath (base + i))
                {
                    fixed[(size_t) i] = (int) k;
                    break;
                }
    ComboOptions opt;
    opt.seed = (uint32_t) random.nextInt();
    const auto& song = proc.kit.getSong();
    opt.songKey = song.key;
    opt.songMinor = song.minor;
    const auto combo = buildCombo (pool, fixed, opt);

    int filled = 0;
    for (int i = 0; i < comboPads; ++i)
    {
        const int pad = base + i;
        if (proc.kit.isLocked (pad))
            continue;
        const auto& pick = combo[(size_t) i];
        if (pick.id < 0)
        {
            proc.kit.clearPad (pad);
            continue;
        }
        const auto& e = *source[(size_t) pick.id];
        proc.kit.assign (pad, e.file, e.tag, true);
        auto p = proc.kit.getPad (pad);
        if (e.levelDb > -119.0f)
            p.gainDb = pick.gainDb;
        p.tune = pick.tuneSemis;
        p.followKey = isPitched (e.tag);
        proc.kit.setPad (pad, p);
        auto fx = proc.kit.getFx (pad);
        fx.send[0] = (e.tag == Tag::Clap || e.tag == Tag::Snare) ? 0.08f : 0.0f;
        proc.kit.setFx (pad, fx);
        ++filled;
    }
    // The sounds with a note go to the keys, when the keys have nothing yet.
    const bool keysFilled = keysAreEmpty();
    if (keysFilled)
        shuffleKeys (false);
    selectPad (base);
    showToast (juce::String (juce::String::fromUTF8 ("X\xc3\x81O KIT: ")) + juce::String (filled) + juce::String::fromUTF8 (" pad") + (keysFilled && ! keysAreEmpty() ? juce::String::fromUTF8 (", PH\xc3\x8dM \xc4\x91\xc3\xa3 c\xc3\xb3 nh\xe1\xba\xa1" "c c\xe1\xbb\xa5") : juce::String()));
    repaint();
}

void SamplerEditor::splitOutputsByRole()
{
    const int base = bank * padsPerBank;
    const auto* activeGenre = findGenreBySlug (proc.kit.getGenreSlug().toStdString());
    const auto& fallbackRoles = comboLayout();
    for (int i = 0; i < padsPerBank; ++i)
    {
        auto s = proc.kit.getPad (base + i);
        const Tag t = proc.kit.getPath (base + i).isNotEmpty()
                          ? proc.kit.getTag (base + i)
                          : (activeGenre != nullptr ? activeGenre->pads[(size_t) i].tag : fallbackRoles[(size_t) i]);
        s.output = defaultOutputForTag (t);
        proc.kit.setPad (base + i, s);
    }
    auto ks = proc.kit.getKeys();
    ks.output = 6; // Out 7 (KEYS)
    proc.kit.setKeys (ks);
    proc.kit.setSplitOutputs (true);
    keysView.refresh();
    refreshPanel();
    showToast (juce::String::fromUTF8 ("CHIA OUT 2..8: O2 Kick \xc2\xb7 O3 808 \xc2\xb7 O4 Snare \xc2\xb7 O5 Hat \xc2\xb7 O6 Perc \xc2\xb7 O7 Ph\xc3\xadm \xc2\xb7 O8 Vox"));
    repaint();
}

void SamplerEditor::shuffleKeys (bool announce)
{
    if (! keysAreEmpty())
    {
        if (announce)
            showToast (juce::String::fromUTF8 ("PH\xc3\x8dM \xc4\x91\xc3\xa3 c\xc3\xb3 \xc3\xa2m: xo\xc3\xa1 ho\xe1\xba\xb7" "c th\xe1\xba\xa3 \xc3\xa2m m\xe1\xbb\x9bi v\xc3\xa0o"));
        return;
    }
    // A folder with many sounds of one instrument (spread over the keys), else a single sound.
    std::map<juce::String, int> perFolder;
    std::vector<const PackLibrary::Entry*> instruments;
    for (const auto& e : entries)
        if (! e.loop && isInstrument (e.tag))
        {
            instruments.push_back (&e);
            ++perFolder[e.file.getParentDirectory().getFullPathName()];
        }
    if (instruments.empty())
    {
        if (announce)
            showToast (juce::String::fromUTF8 ("Th\xc6\xb0 vi\xe1\xbb\x87n ch\xc6\xb0" "a c\xc3\xb3 nh\xe1\xba\xa1" "c c\xe1\xbb\xa5 c\xc3\xb3 n\xe1\xbb\x91t"));
        return;
    }
    std::vector<juce::String> folders;
    for (const auto& [dir, n] : perFolder)
        if (n >= 6)
            folders.push_back (dir);
    if (! folders.empty())
        assignKeysPaths (juce::StringArray (folders[(size_t) random.nextInt ((int) folders.size())]));
    else
        assignKeysPaths (juce::StringArray (instruments[(size_t) random.nextInt ((int) instruments.size())]->file.getFullPathName()));
}

void SamplerEditor::assignKeysPaths (const juce::StringArray& paths)
{
    // One sound: the keys play it from its root note. A folder or several sounds: each sound on
    // its note (from the file name), the notes between from the nearest sound.
    juce::Array<juce::File> sounds;
    bool folder = false;
    for (const auto& p : paths)
    {
        const juce::File f (p);
        if (f.isDirectory())
        {
            folder = true;
            sounds.addArray (SamplerProcessor::soundsIn (f));
        }
        else if (isAudioFile (f) && f.existsAsFile())
            sounds.add (f);
    }
    if (sounds.isEmpty())
    {
        if (folder)
            showToast (juce::String::fromUTF8 ("Folder kh\xc3\xb4ng c\xc3\xb3 \xc3\xa2m"));
        return;
    }
    if (sounds.size() == 1 && ! folder)
    {
        const auto& file = sounds.getReference (0);
        const auto name = file.getFileNameWithoutExtension().toLowerCase();
        const auto dir = file.getParentDirectory().getFileName().toLowerCase();
        const Tag tag = guessTag (name.toStdString(), dir.toStdString());
        proc.assignKeysSound (file, tag == Tag::Other ? Tag::Keys : tag);
        showToast (juce::String::fromUTF8 ("PH\xc3\x8dM: ") + file.getFileNameWithoutExtension());
    }
    else
    {
        const auto r = proc.assignKeysFiles (sounds);
        const String text = juce::String::fromUTF8 ("PH\xc3\x8dM: ") + String (r.sounds) + juce::String::fromUTF8 (" \xc3\xa2m");
        showToast (text);
    }
    keysView.refresh();
    keysSound.repaint();
}

void SamplerEditor::setKeyOctave (int octave)
{
    keyOctave = juce::jlimit (keylayout::minOctave, keylayout::maxOctave, octave);
    // Named like the on-screen keyboard: the note under the A key.
    showToast (juce::String::fromUTF8 ("QU\xc3\x83NG ") + noteName (keylayout::noteFor (0, keyOctave)));
    keysView.octaveChanged();
}

void SamplerEditor::addPackFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Folder pack", juce::File::getSpecialLocation (juce::File::userHomeDirectory));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc) {
                              const auto dir = fc.getResult();
                              if (dir.isDirectory())
                                  proc.library.addFolder (dir);
                              resized();
                          });
}

void SamplerEditor::saveKit()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Bep Anh Trung 2").getChildFile ("Kit");
    dir.createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Kit", dir.getChildFile ("Kit.bat2kit"), "*.bat2kit");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc) {
                              auto f = fc.getResult();
                              if (f == juce::File())
                                  return;
                              f = f.withFileExtension ("bat2kit");
                              if (auto xml = proc.kit.toTree().createXml())
                                  xml->writeTo (f);
                          });
}

void SamplerEditor::loadKit()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Bep Anh Trung 2").getChildFile ("Kit");
    chooser = std::make_unique<juce::FileChooser> ("Kit", dir, "*.bat2kit");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc) {
                              const auto f = fc.getResult();
                              if (auto xml = juce::XmlDocument::parse (f))
                              {
                                  auto tree = juce::ValueTree::fromXml (*xml);
                                  // A packed kit: its samples sit next to the kit file, wherever it is now.
                                  auto useRelative = [&f] (juce::ValueTree node) {
                                      const auto rel = node.getProperty ("rel").toString();
                                      const auto local = f.getParentDirectory().getChildFile (rel);
                                      if (rel.isNotEmpty() && local.existsAsFile())
                                          node.setProperty ("path", local.getFullPathName(), nullptr);
                                  };
                                  for (auto pad : tree)
                                      if (pad.hasType ("Pad"))
                                      {
                                          useRelative (pad);
                                          for (auto layer : pad)
                                              if (layer.hasType ("Layer"))
                                                  useRelative (layer);
                                      }
                                  if (tree.hasType (KitModel::kitType()))
                                      proc.kit.fromTree (tree);
                              }
                          });
}

void SamplerEditor::auditionEntry (const PackLibrary::Entry& e)
{
    const bool pitched = e.note >= 0.0f || isPitched (e.tag);
    proc.preview (e.file, e.loop, pitched);
}

void SamplerEditor::hoverEntry (int row)
{
    if (row == hoverRow)
        return;
    hoverRow = row;
    hoverSince = juce::Time::getMillisecondCounterHiRes();
    if (row < 0)
    {
        if (tastedRow >= 0 && tasteButton.getToggleState())
            proc.stopPreview();
        tastedRow = -1;
    }
}

void SamplerEditor::mouseMove (const juce::MouseEvent& e)
{
    if (! sampleList.isParentOf (e.eventComponent))
        return;
    const auto p = e.getEventRelativeTo (&sampleList).getPosition();
    hoverEntry (sampleList.getRowContainingPosition (p.x, p.y));
}

void SamplerEditor::mouseExit (const juce::MouseEvent& e)
{
    if (sampleList.isParentOf (e.eventComponent) && ! sampleList.getScreenBounds().contains (e.getScreenPosition()))
        hoverEntry (-1);
}

void SamplerEditor::toggleFavourite (const PackLibrary::Entry& e)
{
    proc.library.setFavourite (e.file, ! proc.library.isFavourite (e.file));
}

void SamplerEditor::setSort (int column, bool forwards)
{
    sortColumn = column;
    sortForwards = forwards;
    refilter();
}

void SamplerEditor::relinkMissing()
{
    chooser = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("Th\xc6\xb0 m\xe1\xbb\xa5" "c c\xc3\xb3 file thi\xe1\xba\xbfu"), juce::File::getSpecialLocation (juce::File::userHomeDirectory));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc) {
                              const auto dir = fc.getResult();
                              if (dir.isDirectory())
                                  proc.kit.relinkFrom (dir);
                          });
}

void SamplerEditor::packKit()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Bep Anh Trung 2").getChildFile ("Kit");
    dir.createDirectory();
    chooser = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("\xc4\x90\xc3\xb3ng g\xc3\xb3i kit"), dir.getChildFile ("Kit.bat2kit"), "*.bat2kit");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc) {
        auto f = fc.getResult();
        if (f == juce::File())
            return;
        // Kit.bat2kit -> folder Kit/ holding Kit.bat2kit and Samples/.
        const auto folder = f.getParentDirectory().getChildFile (f.getFileNameWithoutExtension());
        const auto samples = folder.getChildFile ("Samples");
        const auto kitFile = folder.getChildFile (f.getFileNameWithoutExtension() + ".bat2kit");
        auto tree = proc.kit.toTree();

        // Source path -> name in Samples/ (same names from different folders get a number).
        std::map<juce::String, juce::String> names;
        juce::StringArray taken;
        for (const auto& path : proc.kit.usedFiles())
        {
            const juce::File src (path);
            auto name = src.getFileName();
            for (int n = 2; taken.contains (name, true); ++n)
                name = src.getFileNameWithoutExtension() + " " + String (n) + src.getFileExtension();
            taken.add (name);
            names[path] = name;
        }
        auto relink = [&] (juce::ValueTree node) {
            const auto it = names.find (node.getProperty ("path").toString());
            if (it == names.end())
                return;
            node.setProperty ("path", samples.getChildFile (it->second).getFullPathName(), nullptr);
            node.setProperty ("rel", "Samples/" + it->second, nullptr);
        };
        for (auto pad : tree)
            if (pad.hasType ("Pad"))
            {
                relink (pad);
                for (auto layer : pad)
                    if (layer.hasType ("Layer"))
                        relink (layer);
            }

        // Copying may take a while: in the background, then the kit file.
        juce::Thread::launch ([names, samples, kitFile, xml = std::shared_ptr<juce::XmlElement> (tree.createXml())] {
            samples.createDirectory();
            for (const auto& [path, name] : names)
            {
                const juce::File src (path), dst = samples.getChildFile (name);
                if (src.existsAsFile() && ! (dst.existsAsFile() && dst.getSize() == src.getSize()))
                    src.copyFileTo (dst);
            }
            if (xml != nullptr)
                xml->writeTo (kitFile);
        });
    });
}

void SamplerEditor::setBank (int b)
{
    bank = juce::jlimit (0, 7, b);
    for (int i = 0; i < bankButtons.size(); ++i)
        bankButtons[i]->setToggleState (i == bank, juce::dontSendNotification);
    for (int i = 0; i < pads.size(); ++i)
        pads[i]->setPad (bank * padsPerBank + i);
    selectPad (bank * padsPerBank + (selectedPad % padsPerBank));
    if (tab == 4)
        guideView.refresh();
}

void SamplerEditor::refilter()
{
    const auto query = parseLibraryQuery (search.getText().toLowerCase().trim().toStdString());
    filtered.clear();
    std::set<juce::String> inCollection;
    if (collectionFilter >= 0)
    {
        const auto cols = proc.library.getCollections();
        if (juce::isPositiveAndBelow (collectionFilter, (int) cols.size()))
            for (const auto& f : cols[(size_t) collectionFilter].files)
                inCollection.insert (f);
    }
    for (const auto& e : collectionFilter >= 0 ? libraryAll : entries)
    {
        if (! matchesFilter (e, tagFilter))
            continue;
        if (collectionFilter >= 0 && inCollection.count (e.file.getFullPathName()) == 0)
            continue;
        if (folderFilter != juce::File() && ! e.file.isAChildOf (folderFilter))
            continue;
        const auto text = e.search.toStdString();
        if (matchesLibraryQuery (query, { text, e.loop, e.favourite, e.bpm, e.keyTonic, e.keyMinor }))
            filtered.push_back (e);
    }
    if (sortColumn > LibraryTable::Name)
    {
        // Unknown values go last whichever way the column is sorted.
        auto keyOf = [this] (const PackLibrary::Entry& e) -> double {
            switch (sortColumn)
            {
                case LibraryTable::Kind: return e.loop ? 100.0 : (double) e.tag;
                case LibraryTable::Bpm: return e.bpm > 0.0 ? e.bpm : -1.0;
                case LibraryTable::Key: return e.keyTonic >= 0 ? e.keyTonic * 2 + (e.keyMinor ? 1 : 0) : -1.0;
                case LibraryTable::Note: return e.note >= 0.0f ? (double) e.note : -1.0;
                case LibraryTable::Length: return e.analysed ? (double) e.seconds : -1.0;
                default: return 0.0;
            }
        };
        if (sortColumn == LibraryTable::Folder)
            std::stable_sort (filtered.begin(), filtered.end(), [this] (const PackLibrary::Entry& a, const PackLibrary::Entry& b) {
                const int c = a.file.getParentDirectory().getFileName().compareNatural (b.file.getParentDirectory().getFileName());
                return sortForwards ? c < 0 : c > 0;
            });
        else
            std::stable_sort (filtered.begin(), filtered.end(), [&] (const PackLibrary::Entry& a, const PackLibrary::Entry& b) {
                const double ka = keyOf (a), kb = keyOf (b);
                if ((ka < 0.0) != (kb < 0.0))
                    return kb < 0.0;
                return sortForwards ? ka < kb : ka > kb;
            });
    }
    else if (sortColumn == LibraryTable::Name && ! sortForwards)
        std::reverse (filtered.begin(), filtered.end());
    sampleList.updateContent();
    sampleList.repaint();
    libraryTable.update();
}

void SamplerEditor::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) filtered.size()))
        return;
    const auto& e = filtered[(size_t) row];
    if (selected)
    {
        g.setColour (juce::Colour (0xff12303c));
        g.fillRoundedRectangle (juce::Rectangle<float> (0.0f, 1.0f, (float) width, (float) height - 2.0f), 3.0f);
    }
    g.setColour (tagColour (e.tag));
    g.fillRect (4, height / 2 - 3, 3, 6);
    g.setFont (hudFont (12.0f, selected));
    g.setColour (selected ? colours::accent : colours::text);
    g.drawText (e.name, 14, 0, width - 96, height, juce::Justification::centredLeft, true);
    // Tempo and key when known, else the kind of sound.
    String info;
    if (e.bpm > 0.0 && e.loop)
        info << juce::roundToInt (e.bpm);
    if (e.keyTonic >= 0)
        info << (info.isEmpty() ? "" : " ") << pitchClassName (e.keyTonic) << (e.keyMinor ? "m" : "");
    else if (e.note >= 0.0f && ! e.loop)
        info << juce::MidiMessage::getMidiNoteName ((int) std::lround (e.note), true, true, 3);
    if (info.isEmpty())
        info = e.loop ? String ("LOOP") : String::fromUTF8 (tagName (e.tag));
    g.setFont (hudFont (9.5f));
    g.setColour (colours::textDim);
    g.drawText (info, width - 84, 0, 60, height, juce::Justification::centredRight);
    g.setFont (hudFont (12.0f));
    g.setColour (e.favourite ? colours::warn : juce::Colour (0xff2a3842));
    g.drawText (juce::String::fromUTF8 ("\xe2\x98\x85"), width - 20, 0, 18, height, juce::Justification::centred);
}

void SamplerEditor::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (row, (int) filtered.size()))
        return;
    if (e.mods.isPopupMenu())
    {
        libraryMenu (row);
        return;
    }
    if (e.getEventRelativeTo (&sampleList).x >= sampleList.getVisibleRowWidth() - 22)
        toggleFavourite (filtered[(size_t) row]);
}

void SamplerEditor::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    if (! juce::isPositiveAndBelow (row, (int) filtered.size()))
        return;
    if (tab == 2)
        chopView.load (filtered[(size_t) row].file);
    else
        assignFiles (selectedPad, { filtered[(size_t) row].file.getFullPathName() });
}

juce::var SamplerEditor::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    return dragDescription (rows);
}

juce::var SamplerEditor::dragDescription (const juce::SparseSet<int>& rows) const
{
    juce::StringArray paths;
    for (int i = 0; i < rows.size(); ++i)
        if (juce::isPositiveAndBelow (rows[i], (int) filtered.size()))
            paths.add (filtered[(size_t) rows[i]].file.getFullPathName());
    return paths.isEmpty() ? juce::var() : juce::var ("file:" + paths.joinIntoString ("\n"));
}

void SamplerEditor::refreshPanel()
{
    const auto& p = proc.kit.getPad (selectedPad);
    static const char* kFilterNames[4] = { "LP12", "LP24", "HP12", "BP12" };
    filterModeBtn.setButtonText (kFilterNames[juce::jlimit (0, 3, p.filterMode)]);
    for (auto* k : closedKnobs)
        k->refresh (p);
    for (auto* k : openKnobs)
        k->refresh (p);
    modeBox.setSelectedId (p.oneShot ? 1 : 2, juce::dontSendNotification);
    gateQuickButton.setToggleState (! p.oneShot, juce::dontSendNotification);
    gateQuickButton.setButtonText (p.oneShot ? juce::String::fromUTF8 ("1 CH\xe1\xba\xa0M") : juce::String::fromUTF8 ("GI\xe1\xbb\xae"));
    chokeBox.setSelectedId (p.choke + 1, juce::dontSendNotification);
    outBox.setSelectedId (p.output + 1, juce::dontSendNotification);
    monoToggle.setToggleState (p.mono, juce::dontSendNotification);
    loopBarsBox.setSelectedId (p.loopBars + 1, juce::dontSendNotification);
    loopStartBox.setSelectedId (p.loopStart + 1, juce::dontSendNotification);
    loopStartBox.setEnabled (p.loopBars > 0);
    lockButton.setToggleState (proc.kit.isLocked (selectedPad), juce::dontSendNotification);

    const auto style = styleOf (familyForTag (proc.kit.getTag (selectedPad)));
    for (auto* k : closedKnobs)
        applyInk (*k, style.ink);
    for (auto* k : openKnobs)
        applyInk (*k, style.ink);
    for (auto* l : { &modeLabel, &chokeLabel, &outLabel, &loopBarsLabel })
        l->setColour (juce::Label::textColourId, style.ink);
    monoToggle.setColour (juce::ToggleButton::textColourId, style.ink);
    stretchView.setInk (style.ink);
    stretchView.refresh();
    fxView.setInk (style.ink);
    fxView.refresh();
    modView.setInk (style.ink);
    modView.refresh();
    layerView.setInk (style.ink);
    layerView.refresh();
    songBar.refresh();
    repaint (panelArea());
}

void SamplerEditor::timerCallback()
{
    if (proc.library.getVersion() != lastLibraryVersion)
    {
        lastLibraryVersion = proc.library.getVersion();
        libraryAll = proc.library.getEntries();
        const auto packs = proc.library.getFolders();
        const auto disabled = proc.library.getDisabledFolders();
        const auto hidden = proc.library.getHiddenFolders();
        entries.clear();
        for (const auto& e : libraryAll)
            if (PackLibrary::isVisible (e, packs, disabled, hidden))
                entries.push_back (e);
        if (collectionFilter >= (int) proc.library.getCollections().size())
            collectionFilter = -1;
        refilter();
        folderTree.rebuild();
        resized();
        if (cookOverlay.isVisible())
            cookOverlay.libraryChanged();
    }

    if (proc.kit.getChangeCount() != lastKitChange)
    {
        lastKitChange = proc.kit.getChangeCount();
        refreshPanel();
        if (tab == 1)
            keysView.refresh();
        if (tab == 4)
            guideView.refresh();
        if (tab == 5)
            drawView.refresh();
        keysSound.repaint();
        wave.repaint();
        for (auto* b : pads)
            b->repaint();
    }

    for (auto* b : pads)
        b->setLevel (proc.engine.padLevel (b->getPad()));
    // A key let go while the window had no focus (no key-up came): stop what it played.
    for (auto& b : bindings)
        if (b.down && ! juce::KeyPress::isKeyCurrentlyDown (b.code))
        {
            b.down = false;
            keyUp (b);
        }
    if (toastUntil > 0.0 && juce::Time::getMillisecondCounterHiRes() > toastUntil)
    {
        toastUntil = 0.0;
        repaint();
    }
    if (loopButton.getToggleState() != proc.getRepeat() || repeatBox.getSelectedId() != proc.getRepeatStep() + 1)
        updateKeyButtons();
    songBar.poll();
    resampleBar.poll();
    if (tab == 5)
        drawView.poll();

    // Nem: a row hovered for a moment plays.
    if (tasteButton.getToggleState() && hoverRow >= 0 && hoverRow != tastedRow
        && juce::Time::getMillisecondCounterHiRes() - hoverSince > 220.0 && juce::isPositiveAndBelow (hoverRow, (int) filtered.size()))
    {
        tastedRow = hoverRow;
        auditionEntry (filtered[(size_t) hoverRow]);
    }

    const int missing = proc.kit.countMissing();
    if (missing != shownMissing)
    {
        shownMissing = missing;
        missingButton.setButtonText (juce::String::fromUTF8 ("THI\xe1\xba\xbeU ") + String (missing));
        missingButton.setVisible (missing > 0);
    }
    if (stretchView.isVisible())
        stretchView.repaint(); // render progress, DAW tempo
}

juce::Rectangle<int> SamplerEditor::panelArea() const
{
    const int left = 262, right = getWidth() - 380;
    const int waveH = juce::jmax (180, (getHeight() - 64) * 36 / 100);
    return { left, 64 + waveH + 12, right - left, getHeight() - (64 + waveH + 12) - 10 };
}

void SamplerEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    const auto full = getLocalBounds().toFloat();
    drawHudBackground (g, full);

    // Outer Grading Tools CNC anodized bevel shell (.gt-shell) + inner obsidian plate (.gt-plate)
    auto shell = full.reduced (2.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff323741), shell.getX(), shell.getY(),
                                             juce::Colour (0xff0e1014), shell.getRight(), shell.getBottom(), false));
    g.fillRoundedRectangle (shell, 14.0f);
    g.setColour (juce::Colours::white.withAlpha (0.20f));
    g.drawRoundedRectangle (shell, 14.0f, 1.0f);

    auto plate = shell.reduced (4.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff14171d), plate.getX(), plate.getY(),
                                             juce::Colour (0xff0d0f14), plate.getX(), plate.getBottom(), false));
    g.fillRoundedRectangle (plate, 10.0f);
    g.setColour (juce::Colours::black.withAlpha (0.85f));
    g.drawRoundedRectangle (plate, 10.0f, 1.0f);

    for (auto pt : std::initializer_list<juce::Point<float>> {
             { plate.getX() + 9.0f, plate.getY() + 9.0f },
             { plate.getRight() - 9.0f, plate.getY() + 9.0f },
             { plate.getX() + 9.0f, plate.getBottom() - 9.0f },
             { plate.getRight() - 9.0f, plate.getBottom() - 9.0f } })
    {
        const auto rr = juce::Rectangle<float> (7.5f, 7.5f).withCentre (pt);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff464c59), rr.getX() + 2.0f, rr.getY() + 2.0f,
                                                 juce::Colour (0xff101318), rr.getRight(), rr.getBottom(), true));
        g.fillEllipse (rr);
        g.setColour (juce::Colours::black);
        g.drawEllipse (rr, 0.9f);
    }

    // Grading Tools raised CNC title bar capsule.
    const auto bar = juce::Rectangle<float> (10.0f, 8.0f, (float) getWidth() - 20.0f, 44.0f);
    juce::ColourGradient barGrad (juce::Colour (0xff252a33), bar.getX(), bar.getY(),
                                  juce::Colour (0xff14171d), bar.getX(), bar.getBottom(), false);
    g.setGradientFill (barGrad);
    g.fillRoundedRectangle (bar, 9.0f);
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.drawRoundedRectangle (bar, 9.0f, 1.0f);

    drawJewelLed (g, juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ 28.0f, bar.getCentreY() }), colours::good);
    g.setColour (colours::text);
    g.setFont (hudFont (15.0f, true));
    g.drawText (juce::String::fromUTF8 ("B\xe1\xba\xbeP ANH TRUNG 2"), 42, 8, 240, 44, juce::Justification::centredLeft);

    // Library panel (.bay brass-trimmed frame).
    const auto lib = juce::Rectangle<float> (8.0f, 64.0f, 246.0f, (float) getHeight() - 74.0f);
    drawHudPanel (g, lib, false, 9.0f);
    g.setColour (colours::brass.withAlpha (0.35f));
    g.drawRoundedRectangle (lib, 9.0f, 1.0f);
    g.setFont (hudFont (10.5f, true));
    g.setColour (colours::accent);
    g.drawText (juce::String::fromUTF8 ("TH\xc6\xaf VI\xe1\xbb\x86N"), 20, 72, 200, 16, juce::Justification::centredLeft);
    g.setColour (colours::textDim);
    g.drawText ("FOLDER PACK", 20, addFolderButton.getY(), 120, addFolderButton.getHeight(), juce::Justification::centredLeft);

    // Subtle ruby & amber jewel glow indicators on XÁO KIT / CHIA OUT slabs.
    if (shuffleKitButton.isVisible())
        drawJewelLed (g, juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ (float) shuffleKitButton.getX() - 4.0f, (float) shuffleKitButton.getBounds().getCentreY() }), juce::Colour (0xffef4444));
    if (splitOutButton.isVisible())
        drawJewelLed (g, juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ (float) splitOutButton.getRight() + 5.0f, (float) splitOutButton.getBounds().getCentreY() }), colours::accent);

    // Minimalist header & clean footer (no cluttered text notes).

    // Pad device (tab PAD only).
    const auto panel = panelArea().toFloat();
    if (tab == 0)
    {
    const auto tag = proc.kit.getTag (selectedPad);
    const auto style = styleOf (familyForTag (tag));
    drawFaceplate (g, panel, style);
    g.setColour (style.ink);
    g.setFont (hudFont (13.0f, true));
    const String name = proc.kit.getName (selectedPad);
    g.drawText ("PAD " + String::charToString ((juce::juce_wchar) ('A' + selectedPad / padsPerBank))
                    + String (selectedPad % padsPerBank + 1) + (name.isNotEmpty() ? juce::String::fromUTF8 ("  \xc2\xb7  ") + name : String()),
                panel.reduced (18.0f, 12.0f).removeFromTop (24.0f).withTrimmedRight (devicePage == 0 ? 330.0f : 210.0f),
                juce::Justification::centredLeft, true);
    }

    // Pads column.
    const auto padsPanel = juce::Rectangle<float> ((float) getWidth() - 372.0f, 64.0f, 364.0f, (float) getHeight() - 74.0f);
    drawHudPanel (g, padsPanel, false, 8.0f);
    g.setFont (hudFont (10.5f));
    g.setColour (colours::textDim);
    g.drawText ("// BANK", (int) padsPanel.getX() + 12, 72, 60, 16, juce::Justification::centredLeft);

    // Output meter (main).
    float level = 0.0f;
    for (int i = 0; i < numSlots; ++i)
        level = juce::jmax (level, proc.engine.padLevel (i));
    const auto meter = juce::Rectangle<float> (padsPanel.getRight() - 40.0f, (float) outKnob.getY(), 14.0f, (float) outKnob.getHeight());
    g.setColour (juce::Colour (0xff14222b));
    g.fillRoundedRectangle (meter, 3.0f);
    const float h = meter.getHeight() * juce::jlimit (0.0f, 1.0f, level);
    g.setColour (level > 0.9f ? colours::hot : colours::accent);
    g.fillRoundedRectangle (meter.withTop (meter.getBottom() - h), 3.0f);
}

void SamplerEditor::setDevicePage (int p)
{
    devicePage = juce::jlimit (0, 4, p);
    layoutPanel();
    refreshPanel();
}

void SamplerEditor::layoutPanel()
{
    const auto panel = panelArea();
    const bool padTab = tab == 0;
    for (juce::Component* c : { (juce::Component*) &wave, (juce::Component*) &shuffleButton,
                                (juce::Component*) &lockButton, (juce::Component*) &gateQuickButton })
        c->setVisible (padTab);
    lidButton.setVisible (padTab && devicePage == 0);
    filterModeBtn.setVisible (padTab && devicePage == 0);
    for (auto* b : pageButtons)
        b->setVisible (padTab);
    stretchView.setVisible (padTab && devicePage == 1);
    fxView.setVisible (padTab && devicePage == 2);
    modView.setVisible (padTab && devicePage == 3);
    layerView.setVisible (padTab && devicePage == 4);
    if (! padTab || devicePage != 0)
    {
        for (auto* k : closedKnobs)
            k->setVisible (false);
        for (auto* k : openKnobs)
            k->setVisible (false);
        for (juce::Component* c : { (juce::Component*) &modeBox, (juce::Component*) &chokeBox, (juce::Component*) &outBox,
                                    (juce::Component*) &modeLabel, (juce::Component*) &chokeLabel, (juce::Component*) &outLabel,
                                    (juce::Component*) &monoToggle, (juce::Component*) &loopBarsBox, (juce::Component*) &loopBarsLabel,
                                (juce::Component*) &loopStartBox })
            c->setVisible (false);
    }
    if (! padTab)
        return;
    lidButton.setBounds (panel.getRight() - 18 - 84, panel.getY() + 12, 84, 24);
    shuffleButton.setBounds ((devicePage == 0 ? lidButton.getX() - 62 : panel.getRight() - 18 - 58), panel.getY() + 12, 58, 24);
    lockButton.setBounds (shuffleButton.getX() - 58, panel.getY() + 12, 54, 24);
    gateQuickButton.setBounds (lockButton.getX() - 64, panel.getY() + 12, 60, 24);
    filterModeBtn.setBounds (gateQuickButton.getX() - 48, panel.getY() + 12, 44, 24);
    lidButton.setToggleState (lidOpen, juce::dontSendNotification);
    {
        auto row = juce::Rectangle<int> (panel.getX() + 24, panel.getY() + 44, panel.getWidth() - 48, 24);
        const int bw = juce::jmin (104, row.getWidth() / pageButtons.size());
        for (int i = 0; i < pageButtons.size(); ++i)
        {
            pageButtons[i]->setBounds (row.removeFromLeft (bw).reduced (2, 0));
            pageButtons[i]->setToggleState (i == devicePage, juce::dontSendNotification);
        }
    }

    auto body = panel.reduced (24, 0).withTrimmedTop (80).withTrimmedBottom (14);
    if (devicePage != 0)
    {
        juce::Component* views[] = { nullptr, &stretchView, &fxView, &modView, &layerView };
        views[devicePage]->setBounds (body);
        return;
    }
    for (auto* k : closedKnobs)
        k->setVisible (! lidOpen);
    for (auto* k : openKnobs)
        k->setVisible (lidOpen);
    for (juce::Component* c : { (juce::Component*) &modeBox, (juce::Component*) &chokeBox, (juce::Component*) &outBox,
                                (juce::Component*) &modeLabel, (juce::Component*) &chokeLabel, (juce::Component*) &outLabel,
                                (juce::Component*) &monoToggle, (juce::Component*) &loopBarsBox, (juce::Component*) &loopBarsLabel,
                                (juce::Component*) &loopStartBox })
        c->setVisible (lidOpen);

    if (! lidOpen)
    {
        const int w = body.getWidth() / 4;
        const int size = juce::jmin (w, body.getHeight());
        for (int i = 0; i < closedKnobs.size(); ++i)
            closedKnobs[i]->setBounds (juce::Rectangle<int> (body.getX() + i * w, body.getY(), w, body.getHeight())
                                           .withSizeKeepingCentre (juce::jmin (w, 150), juce::jmin (size, 170)));
        return;
    }

    auto choices = body.removeFromBottom (30);
    auto place = [&] (juce::Label& l, juce::ComboBox& b, int labelW, int boxW) {
        l.setBounds (choices.removeFromLeft (labelW));
        b.setBounds (choices.removeFromLeft (boxW).reduced (0, 3));
        choices.removeFromLeft (18);
    };
    place (modeLabel, modeBox, 62, 118);
    place (chokeLabel, chokeBox, 84, 70);
    place (outLabel, outBox, 58, 76);
    body.removeFromBottom (12);
    const int cols = 6, rows = 2, rowGap = 14;
    const int kw = body.getWidth() / cols, kh = (body.getHeight() - rowGap) / rows;
    for (int i = 0; i < openKnobs.size(); ++i)
        openKnobs[i]->setBounds (body.getX() + (i % cols) * kw, body.getY() + (i / cols) * (kh + rowGap), kw, kh);
    // LAP O and MONO share the free last cell of the knob grid.
    {
        auto cell = juce::Rectangle<int> (body.getX() + (cols - 1) * kw, body.getY() + kh + rowGap, kw, kh)
                        .withSizeKeepingCentre (juce::jmin (kw - 4, 100), 16 + 24 + 4 + 24 + 6 + 24);
        loopBarsLabel.setBounds (cell.removeFromTop (16));
        loopBarsBox.setBounds (cell.removeFromTop (24));
        cell.removeFromTop (4);
        loopStartBox.setBounds (cell.removeFromTop (24));
        cell.removeFromTop (6);
        monoToggle.setBounds (cell.removeFromTop (24));
    }
}

void SamplerEditor::resized()
{
    // Top bar
    cookButton.setBounds (290, 13, 110, 30);
    int x = 412;
    for (auto* t : tabs)
    {
        const int w = t->getButtonText().length() > 5 ? 92 : 64;
        t->setBounds (x, 13, w, 30);
        x += w + 6;
    }
    kitMenuButton.setBounds (getWidth() - 20 - 66, 13, 66, 30);
    stopAllButton.setBounds (kitMenuButton.getX() - 78, 13, 72, 30);
    {
        const int from = x + 6, to = stopAllButton.getX() - 10;
        const int w = juce::jmin (180, to - from);
        songBar.setBounds (to - w, 13, w, 30);
    }
    tasteButton.setBounds (196, 70, 48, 20);
    missingButton.setBounds (112, 70, 80, 20);

    // Library
    search.setBounds (18, 94, 226, 28);
    int cx = 18, cy = 130;
    for (auto* c : tagChips)
    {
        const int w = (int) juce::GlyphArrangement::getStringWidth (hudFont (11.0f, true), c->getButtonText()) + 20;
        if (cx + w > 244)
        {
            cx = 18;
            cy += 26;
        }
        c->setBounds (cx, cy, w, 22);
        cx += w + 5;
    }
    cy += 34;
    addFolderButton.setBounds (172, cy, 72, 22);
    cy += 28;
    {
        const int treeH = folderTree.contentHeight();
        const int viewH = juce::jmin (treeH, FolderTree::rowHeight * 10, juce::jmax (FolderTree::rowHeight * 3, (getHeight() - cy) / 3));
        folderView.setBounds (14, cy, 234, viewH);
        folderTree.setSize (234 - (treeH > viewH ? 8 : 0), treeH);
        cy += viewH + 8;
    }
    sampleList.setBounds (14, cy, 234, getHeight() - cy - 16);

    // Sample view
    const int left = 262, right = getWidth() - 380;
    const int waveH = juce::jmax (180, (getHeight() - 64) * 36 / 100);
    wave.setBounds (left, 64, right - left, waveH);
    chopView.setBounds (left, 64, right - left, getHeight() - 74);
    drawView.setBounds (left, 64, right - left, getHeight() - 74);
    keysView.setBounds (left, 64, right - left, getHeight() - 74);
    libraryTable.setBounds (left, 64, right - left, getHeight() - 74);
    guideView.setBounds (left, 64, right - left, getHeight() - 74);
    layoutPanel();

    // Pads column
    const int px = getWidth() - 372;
    for (int i = 0; i < bankButtons.size(); ++i)
        bankButtons[i]->setBounds (px + 64 + i * 26, 68, 24, 24);
    shuffleKitButton.setBounds (px + 64 + 8 * 26 + 6, 68, 76, 24);

    const int cell = 84, gx = px + 14, gy = 100;
    const auto layout = (keylayout::PadLayout) proc.padLayout.load();
    for (int i = 0; i < padsPerBank; ++i)
    {
        pads[i]->setVisible (i < keylayout::padsShown (layout));
        if (layout == keylayout::PadLayout::Computer)
        {
            // The keypad's shape in the same square: 5 rows instead of 4.
            if (i >= keylayout::numpadPads)
                continue;
            const auto& c = keylayout::numpadCells[(size_t) i];
            const float rowH = (float) (4 * cell) / (float) keylayout::numpadRows;
            const int y0 = gy + juce::roundToInt ((float) c.row * rowH), y1 = gy + juce::roundToInt ((float) (c.row + c.rowSpan) * rowH);
            pads[i]->setBounds (gx + c.col * cell, y0, c.colSpan * cell, y1 - y0);
        }
        else
        {
            const int row = screenRowOfPad (i), col = i % 4;
            pads[i]->setBounds (gx + col * cell, gy + row * cell, cell, cell);
        }
    }
    const int below = gy + 4 * cell + 10;
    const int knobH = juce::jmin (110, getHeight() - below - 30);
    macroStrip.setBounds (px + 10, below, 248, knobH + 18);
    resampleBar.setBounds (px + 12, macroStrip.getBottom() + 12, 340, 30);
    {
        const int ky = resampleBar.getBottom() + 8;
        keysButton.setBounds (px + 14, ky, 96, 26);
        loopButton.setBounds (px + 116, ky, 52, 26);
        layoutButton.setBounds (px + 172, ky, 74, 26);
        repeatBox.setBounds (px + 250, ky, 50, 26);
        swingBox.setBounds (px + 304, ky, 48, 26);
        keysSound.setBounds (px + 14, ky + 34, 134, 28);
        shuffleKeysButton.setBounds (px + 152, ky + 34, 70, 28);
        splitOutButton.setBounds (px + 226, ky + 34, 70, 28);
        midiDragButton.setBounds (px + 300, ky + 34, 52, 28);
    }
    outKnobLabel.setBounds (px + 254, below, 70, 18);
    outKnob.setBounds (px + 254, below + 18, 70, knobH);

    if (cookOverlay.isVisible())
        cookOverlay.setBounds (getLocalBounds());
}

bool SamplerEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (juce::File (f).isDirectory())
            return true;
    return false;
}

void SamplerEditor::filesDropped (const juce::StringArray& files, int, int)
{
    int added = 0;
    for (const auto& f : files)
    {
        const juce::File dir (f);
        if (dir.isDirectory())
        {
            proc.library.addFolder (dir);
            ++added;
        }
    }
    if (added > 0)
    {
        resized();
        showToast (juce::String::fromUTF8 ("+\xc4\x90\xc3\xa3 th\xc3\xaam ") + juce::String (added)
                   + juce::String::fromUTF8 (" th\xc6\xb0 m\xe1\xbb\xa5" "c v\xc3\xa0o th\xc6\xb0 vi\xe1\xbb\x87n"));
    }
}
// ---- Computer keyboard -------------------------------------------------------------------------

namespace
{
    // Key code for KeyPress::isKeyCurrentlyDown. Windows: ' and ` have no translation in JUCE,
    // so their virtual key codes are used.
    int keyCodeFor (char c)
    {
       #if JUCE_WINDOWS
        if (c == '\'')
            return 0xde; // VK_OEM_7
        if (c == '`')
            return 0xc0; // VK_OEM_3
       #endif
        return (int) c;
    }

    int keyCodeFor (keylayout::PadKey k)
    {
        using K = keylayout::PadKey;
        using P = juce::KeyPress;
        switch (k)
        {
            case K::N0: return P::numberPad0;
            case K::N1: return P::numberPad1;
            case K::N2: return P::numberPad2;
            case K::N3: return P::numberPad3;
            case K::N4: return P::numberPad4;
            case K::N5: return P::numberPad5;
            case K::N6: return P::numberPad6;
            case K::N7: return P::numberPad7;
            case K::N8: return P::numberPad8;
            case K::N9: return P::numberPad9;
            case K::Add: return P::numberPadAdd;
            case K::Subtract: return P::numberPadSubtract;
            case K::Multiply: return P::numberPadMultiply;
            case K::Divide: return P::numberPadDivide;
            case K::Decimal: return P::numberPadDecimalPoint;
            case K::Enter: return P::returnKey; // the keypad Enter is Enter for the system
        }
        return 0;
    }
}

void SamplerEditor::buildBindings()
{
    bindings.clear();
    auto add = [this] (char c, KeyAction a, int arg) {
        KeyBinding b;
        b.ch = c;
        b.code = keyCodeFor (c);
        b.action = a;
        b.arg = arg;
        bindings.push_back (b);
    };
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col)
        {
            KeyBinding b;
            b.code = keyCodeFor (keylayout::padKeys[row][col]);
            b.action = KeyAction::Pad;
            b.arg = (int) keylayout::padKeys[row][col];
            bindings.push_back (b);
        }
    for (const auto& k : keylayout::pianoKeys)
        add (k.key, KeyAction::Piano, k.semitone);
    add (keylayout::octaveDown, KeyAction::OctaveDown, 0);
    add (keylayout::octaveUp, KeyAction::OctaveUp, 0);
    add (keylayout::softer, KeyAction::Softer, 0);
    add (keylayout::harder, KeyAction::Harder, 0);
    add (keylayout::recordKey, KeyAction::Record, 0);
    add (keylayout::loopKey, KeyAction::Loop, 0);
    add (keylayout::keepKey, KeyAction::Keep, 0);
    add (keylayout::bankDown, KeyAction::BankDown, 0);
    add (keylayout::bankUp, KeyAction::BankUp, 0);
    add (keylayout::toggleKey, KeyAction::Toggle, 0);
    add (keylayout::barLoopKey, KeyAction::BarLoop, 0);
    add (keylayout::barLoopShorter, KeyAction::BarLoopShorter, 0);
    add (keylayout::barLoopLonger, KeyAction::BarLoopLonger, 0);
    add (keylayout::repeatSlower, KeyAction::RepeatSlower, 0);
    add (keylayout::repeatFaster, KeyAction::RepeatFaster, 0);
    add (keylayout::loopStartKey, KeyAction::LoopStart, 0);
}

void SamplerEditor::setLoopStart (int pad, int loopStart)
{
    loopStart = juce::jlimit (0, numLoopStarts - 1, loopStart);
    auto p = proc.kit.getPad (pad);
    p.loopStart = loopStart;
    proc.kit.setPad (pad, p);
    if (pad == selectedPad)
        loopStartBox.setSelectedId (loopStart + 1, juce::dontSendNotification);
    showToast ("PAD " + String::charToString ((juce::juce_wchar) ('A' + pad / padsPerBank)) + String (pad % padsPerBank + 1)
               + juce::String::fromUTF8 ("  \xc2\xb7  L\xe1\xba\xb6P \xc3\x94 ") + loopStartName (loopStart));
}

void SamplerEditor::setLoopBars (int pad, int loopBars)
{
    loopBars = juce::jlimit (0, numLoopLengths - 1, loopBars);
    auto p = proc.kit.getPad (pad);
    p.loopBars = loopBars;
    proc.kit.setPad (pad, p);
    if (loopBars > 0)
        lastLoopBars = loopBars;
    if (pad == selectedPad)
    {
        loopBarsBox.setSelectedId (loopBars + 1, juce::dontSendNotification);
        loopStartBox.setEnabled (loopBars > 0);
    }
    pads[pad % padsPerBank]->repaint();
    showToast ("PAD " + String::charToString ((juce::juce_wchar) ('A' + pad / padsPerBank)) + String (pad % padsPerBank + 1)
               + juce::String::fromUTF8 ("  \xc2\xb7  L\xe1\xba\xb6P \xc3\x94 ")
               + (loopBars > 0 ? loopBarsName (loopBars) : juce::String::fromUTF8 ("T\xe1\xba\xaeT")));
}

void SamplerEditor::setRepeatStep (int step)
{
    proc.setRepeatStep (step);
    updateKeyButtons();
    showToast (juce::String::fromUTF8 ("L\xe1\xba\xb6P ") + NoteRepeat::stepNames[proc.getRepeatStep()]);
}

int SamplerEditor::screenRowOfPad (int indexInBank) const
{
    return keylayout::rowOfPad (indexInBank, (keylayout::PadLayout) proc.padLayout.load());
}

juce::String SamplerEditor::keyLabelForPad (int pad) const
{
    if (! proc.computerKeys.load() || pad / padsPerBank != bank)
        return {};
    const int key = keylayout::keyForPad (pad % padsPerBank, (keylayout::PadLayout) proc.padLayout.load());
    return key < 0 ? juce::String() : juce::String::fromUTF8 (keylayout::padKeyLabel ((keylayout::PadKey) key));
}

void SamplerEditor::updateKeyButtons()
{
    keysButton.setToggleState (proc.computerKeys.load(), juce::dontSendNotification);
    loopButton.setToggleState (proc.getRepeat(), juce::dontSendNotification);
    repeatBox.setSelectedId (proc.getRepeatStep() + 1, juce::dontSendNotification);
    layoutButton.setButtonText (proc.padLayout.load() == (int) keylayout::PadLayout::Computer ? juce::String::fromUTF8 ("M\xc3\x81Y T\xc3\x8dNH") : juce::String::fromUTF8 ("PAD TH\xe1\xba\xacT"));
    for (auto* b : pads)
        b->repaint();
}

bool SamplerEditor::typingInText() const
{
    auto* f = juce::Component::getCurrentlyFocusedComponent();
    return dynamic_cast<juce::TextEditor*> (f) != nullptr;
}

bool SamplerEditor::keyPressed (const juce::KeyPress& key)
{
    if (key.isKeyCode (juce::KeyPress::escapeKey) || (! typingInText() && key.isKeyCode (juce::KeyPress::spaceKey)))
    {
        proc.stopAllSound();
        showToast (juce::String::fromUTF8 ("\xc4\x90\xc3\x83 D\xe1\xbb\xaaNG T\xe1\xba\xa4T C\xe1\xba\xa2 TI\xe1\xba\xbeNG"));
        return true;
    }
    if (typingInText())
        return false;

    // Dedicated loop shortcuts (always active outside text inputs, zero clash with piano keys):
    // Ctrl+L = toggle LAP O, [ / ] = shorter / longer loop bars, Shift+L = cycle launch mode.
    if (key == juce::KeyPress ('l', juce::ModifierKeys::commandModifier, 0))
    {
        const int cur = proc.kit.getPad (selectedPad).loopBars;
        setLoopBars (selectedPad, cur > 0 ? 0 : lastLoopBars);
        if (cur > 0)
            proc.triggerPad (selectedPad, true); // stop latched loop if turning off
        return true;
    }
    if (key == juce::KeyPress ('l', juce::ModifierKeys::shiftModifier, 0))
    {
        setLoopStart (selectedPad, (proc.kit.getPad (selectedPad).loopStart + 1) % numLoopStarts);
        return true;
    }
    if (! key.getModifiers().isCommandDown() && ! key.getModifiers().isCtrlDown() && ! key.getModifiers().isAltDown())
    {
        const auto ch = key.getTextCharacter();
        if (ch == '[' || ch == ']')
        {
            const int now = proc.kit.getPad (selectedPad).loopBars;
            const int next = now == 0 ? lastLoopBars : now + (ch == ']' ? 1 : -1);
            setLoopBars (selectedPad, juce::jlimit (1, numLoopLengths - 1, next));
            return true;
        }
    }

    if (key.getModifiers().isCommandDown() || key.getModifiers().isAltDown()
        || key.getModifiers().isCtrlDown())
        return false;
    // Our keys are handled on up / down (keyStateChanged); here they are only swallowed so the
    // host does not get them as shortcuts while the keyboard plays.
    const auto lower = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) key.getKeyCode());
    const auto text = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    for (const auto& b : bindings)
        if (key.getKeyCode() == b.code || lower == (juce::juce_wchar) b.code || (b.ch != 0 && text == (juce::juce_wchar) b.ch))
            return proc.computerKeys.load() || b.action == KeyAction::Toggle;
    return false;
}

bool SamplerEditor::keyStateChanged (bool)
{
    const bool blocked = typingInText();
    const auto mods = juce::ModifierKeys::currentModifiers;
    const bool shortcut = mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown();
    bool used = false;
    for (auto& b : bindings)
    {
        const bool down = juce::KeyPress::isKeyCurrentlyDown (b.code);
        if (down == b.down)
            continue;
        if (down && (blocked || shortcut || (! proc.computerKeys.load() && b.action != KeyAction::Toggle)))
            continue;
        b.down = down;
        if (down)
            keyDown (b);
        else
            keyUp (b);
        used = true;
    }
    return used;
}

void SamplerEditor::keyDown (KeyBinding& b)
{
    const float velocity = (float) keylayout::velocitySteps[(size_t) velocityStep] / 127.0f;
    switch (b.action)
    {
        case KeyAction::Pad:
        {
            const int inBank = keylayout::padForKey ((keylayout::PadKey) b.arg, (keylayout::PadLayout) proc.padLayout.load());
            if (inBank < 0)
                break;
            const int pad = bank * padsPerBank + inBank;
            b.playing = pad;
            proc.triggerPad (pad, true, velocity);
            break;
        }
        case KeyAction::Piano:
        {
            const int note = keylayout::noteFor (b.arg, keyOctave);
            b.playing = note;
            keysView.pressNote (note, velocity);
            break;
        }
        case KeyAction::OctaveDown: setKeyOctave (keyOctave - 1); break;
        case KeyAction::OctaveUp: setKeyOctave (keyOctave + 1); break;
        case KeyAction::Softer: velocityStep = juce::jmax (0, velocityStep - 1); showToast (juce::String::fromUTF8 ("L\xe1\xbb\xb0" "C ") + String (keylayout::velocitySteps[(size_t) velocityStep])); break;
        case KeyAction::Harder: velocityStep = juce::jmin ((int) keylayout::velocitySteps.size() - 1, velocityStep + 1); showToast (juce::String::fromUTF8 ("L\xe1\xbb\xb0" "C ") + String (keylayout::velocitySteps[(size_t) velocityStep])); break;
        case KeyAction::Record: resampleBar.toggle (-1); break;
        case KeyAction::Loop:
            proc.setRepeat (! proc.getRepeat());
            updateKeyButtons();
            break;
        case KeyAction::Keep: keepIdea(); break;
        case KeyAction::BankDown: setBank (bank - 1); break;
        case KeyAction::BankUp: setBank (bank + 1); break;
        case KeyAction::Toggle:
            proc.computerKeys.store (! proc.computerKeys.load());
            releaseAllKeys();
            updateKeyButtons();
            break;
        case KeyAction::BarLoop:
            setLoopBars (selectedPad, proc.kit.getPad (selectedPad).loopBars > 0 ? 0 : lastLoopBars);
            break;
        case KeyAction::BarLoopShorter:
        case KeyAction::BarLoopLonger:
        {
            // From off, either key switches it on at the last length.
            const int now = proc.kit.getPad (selectedPad).loopBars;
            const int next = now == 0 ? lastLoopBars : now + (b.action == KeyAction::BarLoopLonger ? 1 : -1);
            setLoopBars (selectedPad, juce::jlimit (1, numLoopLengths - 1, next));
            break;
        }
        // Slower = longer step (lower index), faster = shorter.
        case KeyAction::LoopStart:
            setLoopStart (selectedPad, (proc.kit.getPad (selectedPad).loopStart + 1) % numLoopStarts);
            break;
        case KeyAction::RepeatSlower: setRepeatStep (proc.getRepeatStep() - 1); break;
        case KeyAction::RepeatFaster: setRepeatStep (proc.getRepeatStep() + 1); break;
    }
}

void SamplerEditor::keyUp (KeyBinding& b)
{
    if (b.playing < 0)
        return;
    if (b.action == KeyAction::Pad)
        proc.triggerPad (b.playing, false);
    else if (b.action == KeyAction::Piano)
        keysView.releaseNote (b.playing);
    b.playing = -1;
}

void SamplerEditor::releaseAllKeys()
{
    for (auto& b : bindings)
    {
        keyUp (b);
        b.down = false;
    }
}

void SamplerEditor::keepIdea()
{
    const auto temp = proc.keepLastMinute();
    if (! temp.existsAsFile())
    {
        showToast (juce::String::fromUTF8 ("CH\xc6\xaf" "A C\xc3\x93 N\xe1\xbb\x90T N\xc3\x80O"));
        return;
    }
    const auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                            .getChildFile ("Bep Anh Trung 2")
                            .getChildFile ("Y tuong");
    folder.createDirectory();
    const auto dest = folder.getNonexistentChildFile ("Y tuong " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M%S"), ".mid");
    if (temp.copyFileTo (dest))
        showToast (juce::String::fromUTF8 ("\xc4\x90\xc3\x83 GI\xe1\xbb\xae  \xc2\xb7  ") + dest.getFileName());
}

void SamplerEditor::paintOverChildren (juce::Graphics& g)
{
    if (toastUntil <= 0.0 || toastText.isEmpty())
        return;
    const auto f = hudFont (13.0f, true);
    const int w = (int) juce::GlyphArrangement::getStringWidth (f, toastText) + 40;
    const auto box = juce::Rectangle<int> (w, 34).withCentre ({ getWidth() / 2, getHeight() - 40 }).toFloat();
    g.setColour (juce::Colour (0xee08121a));
    g.fillRoundedRectangle (box, 6.0f);
    g.setColour (colours::accent);
    g.drawRoundedRectangle (box, 6.0f, 1.5f);
    g.setFont (f);
    g.drawText (toastText, box, juce::Justification::centred);
}

void SamplerEditor::showToast (const juce::String& text)
{
    toastText = text;
    toastUntil = juce::Time::getMillisecondCounterHiRes() + 1800.0;
    repaint();
}

void SamplerEditor::holdPreview (bool held)
{
    previewHeld = held;
}

void SamplerEditor::mouseDown (const juce::MouseEvent& e)
{
    // The keyboard plays again after a click anywhere but a text field.
    if (proc.computerKeys.load() && dynamic_cast<juce::TextEditor*> (e.eventComponent) == nullptr
        && dynamic_cast<juce::ComboBox*> (e.eventComponent) == nullptr && ! e.eventComponent->isCurrentlyBlockedByAnotherModalComponent())
        grabKeyboardFocus();

    // Library list: a sample plays while the mouse is held on it.
    if (e.eventComponent != &sampleList && ! sampleList.isParentOf (e.eventComponent))
        return;
    if (e.mods.isPopupMenu())
        return;
    const auto p = e.getEventRelativeTo (&sampleList).getPosition();
    const int row = sampleList.getRowContainingPosition (p.x, p.y);
    if (! juce::isPositiveAndBelow (row, (int) filtered.size()) || p.x >= sampleList.getVisibleRowWidth() - 22)
        return;
    auditionEntry (filtered[(size_t) row]);
    tastedRow = row;
    previewHeld = true;
}

void SamplerEditor::mouseUp (const juce::MouseEvent&)
{
    if (previewHeld)
    {
        previewHeld = false;
        proc.stopPreview();
    }
}

} // namespace ttmix::sampler
