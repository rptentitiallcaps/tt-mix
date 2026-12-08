#include "ExtraPanels.h"
#include "dsp/TrackClassifier.h"
#include "dsp/MixRules.h"
#include "dsp/Modules.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace ttmix::ui
{
namespace
{
juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }
const char* bandNames[10] = { "31", "63", "125", "250", "500", "1K", "2K", "4K", "8K", "16K" };
} // namespace

// ---- RefMatchPanel ------------------------------------------------------------------

RefMatchPanel::RefMatchPanel (TTMixProcessor& p, int index)
    : GenericPanel (p, index), juce::Thread ("Bep Anh Trung reference analysis")
{
    loadButton.setButtonText (utf8 ("N\xe1\xba\xa1p b\xc3\xa0i tham chi\xe1\xba\xbfu..."));
    loadButton.onClick = [this] { chooseFile(); };
    clearButton.setButtonText (utf8 ("X\xc3\xb3" "a"));
    clearButton.onClick = [this]
    {
        processor.clearReference();
        updateNameLabel();
    };
    nameLabel.setFont (hudFont (12.0f));
    nameLabel.setColour (juce::Label::textColourId, colours::text);
    for (auto* c : std::initializer_list<juce::Component*> { &loadButton, &clearButton, &nameLabel })
        addAndMakeVisible (c);
    applyInk (*this, style.ink);
    updateNameLabel();
}

RefMatchPanel::~RefMatchPanel()
{
    stopThread (4000);
}

void RefMatchPanel::updateNameLabel()
{
    juce::String name;
    hasReference = processor.getReference (reference, name);
    nameLabel.setText (hasReference ? name : utf8 ("Ch\xc6\xb0" "a c\xc3\xb3 b\xc3\xa0i tham chi\xe1\xba\xbfu (WAV, AIFF, FLAC, MP3)"),
                       juce::dontSendNotification);
    clearButton.setEnabled (hasReference);
    repaint();
}

void RefMatchPanel::chooseFile()
{
    if (isThreadRunning())
        return;
    chooser = std::make_unique<juce::FileChooser> (utf8 ("Ch\xe1\xbb\x8dn b\xc3\xa0i tham chi\xe1\xba\xbfu"), juce::File(),
                                                   "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    juce::Component::SafePointer<RefMatchPanel> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe] (const juce::FileChooser& fc)
    {
        if (safe == nullptr || fc.getResult() == juce::File())
            return;
        safe->pendingFile = fc.getResult();
        safe->nameLabel.setText (utf8 ("\xc4\x90" "ang ph\xc3\xa2n t\xc3\xad" "ch: ") + safe->pendingFile.getFileName(), juce::dontSendNotification);
        safe->startThread();
    });
}

void RefMatchPanel::run()
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (pendingFile));

    juce::Component::SafePointer<RefMatchPanel> safe (this);
    if (reader == nullptr)
    {
        juce::MessageManager::callAsync ([safe]
        {
            if (safe != nullptr)
                safe->nameLabel.setText (utf8 ("Kh\xc3\xb4ng \xc4\x91\xe1\xbb\x8d" "c \xc4\x91\xc6\xb0\xe1\xbb\xa3" "c file n\xc3\xa0y"), juce::dontSendNotification);
        });
        return;
    }

    dsp::ReferenceAnalyser analyser;
    analyser.prepare (reader->sampleRate);
    const int chunk = 65536;
    juce::AudioBuffer<float> buffer ((int) juce::jmax (1u, reader->numChannels), chunk);
    std::vector<float> mono ((size_t) chunk);
    const juce::int64 total = juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 600.0));

    for (juce::int64 pos = 0; pos < total && ! threadShouldExit(); pos += chunk)
    {
        const int n = (int) juce::jmin ((juce::int64) chunk, total - pos);
        reader->read (&buffer, 0, n, pos, true, true);
        const int chans = buffer.getNumChannels();
        for (int i = 0; i < n; ++i)
        {
            float sum = 0.0f;
            for (int c = 0; c < chans; ++c)
                sum += buffer.getSample (c, i);
            mono[(size_t) i] = sum / (float) chans;
        }
        analyser.push (mono.data(), n);
    }

    if (threadShouldExit())
        return;

    const auto bands = analyser.result();
    const auto name = pendingFile.getFileName();
    juce::MessageManager::callAsync ([safe, bands, name]
    {
        if (safe == nullptr)
            return;
        safe->processor.setReference (bands, name);
        safe->updateNameLabel();
    });
}

void RefMatchPanel::layoutExtra (juce::Rectangle<int> area)
{
    auto top = area.removeFromTop (30);
    loadButton.setBounds (top.removeFromLeft (200));
    top.removeFromLeft (8);
    clearButton.setBounds (top.removeFromLeft (70));
    top.removeFromLeft (12);
    nameLabel.setBounds (top);
    area.removeFromTop (6);
    graphArea = area;
}

void RefMatchPanel::refresh()
{
    GenericPanel::refresh();
    float data[20] {};
    if (auto* dsp = processor.getModuleDsp (moduleIndex))
        if (dsp->getExtraData (data, 20) == 20)
        {
            for (size_t b = 0; b < 10; ++b)
            {
                input[b] = data[b];
                correction[b] = data[b + 10];
            }
            repaint (graphArea);
        }
}

void RefMatchPanel::paint (juce::Graphics& g)
{
    GenericPanel::paint (g);
    if (graphArea.isEmpty())
        return;

    using namespace juce;
    auto area = graphArea.toFloat();
    drawGlass (g, area);
    area = area.reduced (34.0f, 14.0f);
    const float colW = area.getWidth() / 10.0f;

    // Both curves are shown relative to their own average, so only the tonal balance compares.
    auto normalised = [] (const std::array<float, 10>& v)
    {
        std::array<float, 10> out {};
        float mean = 0.0f;
        int used = 0;
        for (float x : v)
            if (x > -90.0f) { mean += x; ++used; }
        mean = used > 0 ? mean / (float) used : 0.0f;
        for (size_t i = 0; i < 10; ++i)
            out[i] = v[i] > -90.0f ? v[i] - mean : -100.0f;
        return out;
    };
    const auto ref = normalised (reference);
    const auto in = normalised (input);
    const auto yFor = [&] (float db) { return jmap (jlimit (-24.0f, 24.0f, db), -24.0f, 24.0f, area.getBottom() - 12.0f, area.getY()); };

    g.setFont (hudFont (9.5f));
    for (int b = 0; b < 10; ++b)
    {
        const float x = area.getX() + colW * ((float) b + 0.5f);
        g.setColour (colours::grid.brighter (0.3f));
        g.drawVerticalLine ((int) x, area.getY(), area.getBottom() - 12.0f);
        g.setColour (colours::textDim);
        g.drawText (bandNames[b], Rectangle<float> (x - 20.0f, area.getBottom() - 11.0f, 40.0f, 11.0f), Justification::centred);

        // Correction bar.
        const float c = correction[(size_t) b];
        const float y0 = yFor (0.0f), y1 = yFor (c);
        g.setColour (colours::warn.withAlpha (0.55f));
        g.fillRect (Rectangle<float> (x - colW * 0.18f, jmin (y0, y1), colW * 0.36f, std::abs (y1 - y0)));
    }
    g.setColour (colours::accentDim);
    g.drawHorizontalLine ((int) yFor (0.0f), area.getX(), area.getRight());

    auto curve = [&] (const std::array<float, 10>& v, Colour col)
    {
        Path p;
        bool started = false;
        for (int b = 0; b < 10; ++b)
        {
            if (v[(size_t) b] < -90.0f)
                continue;
            const float x = area.getX() + colW * ((float) b + 0.5f), y = yFor (v[(size_t) b]);
            if (! started) { p.startNewSubPath (x, y); started = true; }
            else p.lineTo (x, y);
        }
        strokeGlow (g, p, col, 1.8f, 0.3f);
    };
    if (hasReference)
        curve (ref, colours::text);
    curve (in, colours::accent);

    g.setFont (hudFont (10.0f));
    g.setColour (colours::text);
    g.drawText (utf8 ("\xe2\x80\x94 tham chi\xe1\xba\xbfu"), graphArea.withTrimmedLeft (12).withTrimmedTop (6).removeFromTop (12), Justification::left);
    g.setColour (colours::accent);
    g.drawText (utf8 ("\xe2\x80\x94 track n\xc3\xa0y"), graphArea.withTrimmedLeft (110).withTrimmedTop (6).removeFromTop (12), Justification::left);
    g.setColour (colours::warn);
    g.drawText (utf8 ("\xe2\x96\xae EQ \xc3\xa1p d\xe1\xbb\xa5ng"), graphArea.withTrimmedLeft (200).withTrimmedTop (6).removeFromTop (12), Justification::left);
}

// ---- MixOverview --------------------------------------------------------------------

MixOverview::MixOverview (TTMixProcessor& p) : processor (p)
{
    autoBusBtn.setButtonText ("AUTO GOM BUS");
    autoBusBtn.setWantsKeyboardFocus (false);
    autoBusBtn.setColour (juce::TextButton::buttonColourId, colours::accent);
    autoBusBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff0b0d11));
    autoBusBtn.setTooltip (utf8 ("T\xe1\xbb\xb1 \xc4\x91\xe1\xbb\x99ng ph\xc3\xa2n lo\xe1\xba\xa1i m\xe1\xbb\x8di track theo t\xc3\xaan v\xc3\xa0o 5 nh\xc3\xb3m Bus \xe1\xba\xa3o & \xc4\x91\xc3\xa1nh m\xc3\xa0u chu\xe1\xba\xa9n"));
    autoBusBtn.onClick = [this]
    {
        InstanceHub::get().autoGroupAllSlots();
        refresh();
    };
    addAndMakeVisible (autoBusBtn);

    resetPeaks.setButtonText ("Reset peak");
    resetPeaks.setWantsKeyboardFocus (false);
    resetPeaks.onClick = []
    {
        auto& hub = InstanceHub::get();
        for (int i = 0; i < InstanceHub::maxSlots; ++i)
            hub.at (i).peakDb.store (-100.0f);
    };
    addAndMakeVisible (resetPeaks);

    for (int b = 0; b < InstanceHub::numBuses; ++b)
    {
        auto& ui = busUi[(size_t) b];
        ui.trim.setSliderStyle (juce::Slider::LinearHorizontal);
        ui.trim.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 18);
        ui.trim.setRange (-12.0, 6.0, 0.1);
        ui.trim.setDoubleClickReturnValue (true, 0.0);
        ui.trim.setTextValueSuffix (" dB");
        ui.trim.setWantsKeyboardFocus (false);
        ui.trim.onValueChange = [b, &sl = ui.trim] {
            InstanceHub::get().bus (b).trimDb.store ((float) sl.getValue(), std::memory_order_relaxed);
        };
        addAndMakeVisible (ui.trim);

        ui.mute.setClickingTogglesState (true);
        ui.mute.setWantsKeyboardFocus (false);
        ui.mute.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffef4444));
        ui.mute.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        ui.mute.onClick = [b, &btn = ui.mute] {
            InstanceHub::get().bus (b).mute.store (btn.getToggleState(), std::memory_order_relaxed);
        };
        addAndMakeVisible (ui.mute);

        ui.solo.setClickingTogglesState (true);
        ui.solo.setWantsKeyboardFocus (false);
        ui.solo.setColour (juce::TextButton::buttonOnColourId, colours::accent);
        ui.solo.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff0b0d11));
        ui.solo.onClick = [b, &btn = ui.solo] {
            InstanceHub::get().bus (b).solo.store (btn.getToggleState(), std::memory_order_relaxed);
        };
        addAndMakeVisible (ui.solo);
    }
}

void MixOverview::refresh()
{
    auto& hub = InstanceHub::get();
    rows.clear();
    for (auto& ui : busUi)
        ui.trackCount = 0;

    for (int i = 0; i < InstanceHub::maxSlots; ++i)
    {
        auto& s = hub.at (i);
        if (! s.used.load())
            continue;
        Row r;
        r.slot = i;
        r.name = hub.getName (i);
        r.role = s.role.load();
        r.instrument = s.instrument.load();
        r.busGroup = s.busGroup.load (std::memory_order_relaxed);
        r.colourArgb = s.colourArgb.load (std::memory_order_relaxed);
        if (r.busGroup >= 0 && r.busGroup < InstanceHub::numBuses)
            busUi[(size_t) r.busGroup].trackCount++;
        r.shortTerm = s.shortTerm.load();
        r.integrated = s.integrated.load();
        r.peak = s.peakDb.load();
        for (size_t b = 0; b < 6; ++b)
            r.bands[b] = s.bands[b].load();
        r.self = &s == processor.getHubSlot();

        const unsigned beat = s.heartbeat.load();
        idleTicks[(size_t) i] = beat == lastBeat[(size_t) i] ? idleTicks[(size_t) i] + 1 : 0;
        lastBeat[(size_t) i] = beat;
        r.idle = idleTicks[(size_t) i] > 30;
        rows.push_back (r);
    }

    for (int b = 0; b < InstanceHub::numBuses; ++b)
    {
        auto& ui = busUi[(size_t) b];
        const auto& st = hub.bus (b);
        if (! ui.trim.isMouseButtonDown())
            ui.trim.setValue (st.trimDb.load (std::memory_order_relaxed), juce::dontSendNotification);
        ui.mute.setToggleState (st.mute.load (std::memory_order_relaxed), juce::dontSendNotification);
        ui.solo.setToggleState (st.solo.load (std::memory_order_relaxed), juce::dontSendNotification);
    }
    repaint();
}

void MixOverview::resized()
{
    auto top = getLocalBounds().reduced (16, 10).removeFromTop (24);
    resetPeaks.setBounds (top.removeFromRight (92).reduced (1));
    top.removeFromRight (6);
    autoBusBtn.setBounds (top.removeFromRight (112).reduced (1));

    auto busRow = getLocalBounds().reduced (16, 10).withTrimmedTop (30).removeFromTop (64);
    const int gap = 6;
    const int cardW = (busRow.getWidth() - gap * (InstanceHub::numBuses - 1)) / InstanceHub::numBuses;
    for (int b = 0; b < InstanceHub::numBuses; ++b)
    {
        auto card = busRow.removeFromLeft (cardW);
        busUi[(size_t) b].cardRect = card.toFloat();
        auto inner = card.reduced (7, 6);
        auto hdr = inner.removeFromTop (20);
        busUi[(size_t) b].solo.setBounds (hdr.removeFromRight (22).reduced (1));
        busUi[(size_t) b].mute.setBounds (hdr.removeFromRight (22).reduced (1));
        inner.removeFromTop (4);
        busUi[(size_t) b].trim.setBounds (inner);
        if (b < InstanceHub::numBuses - 1)
            busRow.removeFromLeft (gap);
    }
}

void MixOverview::mouseUp (const juce::MouseEvent& e)
{
    const auto pt = e.position;
    auto& hub = InstanceHub::get();
    for (const auto& r : rows)
    {
        if (r.busBadgeRect.contains (pt) && r.slot >= 0 && r.slot < InstanceHub::maxSlots)
        {
            const int next = (r.busGroup + 1) % (InstanceHub::numBuses + 1);
            auto& sl = hub.at (r.slot);
            sl.busGroup.store (next, std::memory_order_relaxed);
            sl.colourArgb.store (dsp::colourForRoleAndBus (r.role, r.instrument, (dsp::BusGroup) next),
                                 std::memory_order_relaxed);
            refresh();
            return;
        }
    }
}

void MixOverview::paint (juce::Graphics& g)
{
    using namespace juce;
    auto area = getLocalBounds().toFloat();
    drawHudPanel (g, area, false, 14.0f);
    area = area.reduced (16.0f, 10.0f);

    auto titleRow = area.removeFromTop (24.0f);
    g.setColour (colours::accent);
    g.setFont (hudFont (13.0f, true));
    g.drawText ("// MIX OVERVIEW  -  VIRTUAL AUTO-BUS", titleRow.removeFromLeft (280.0f), Justification::centredLeft);
    if (InstanceHub::get().anyBusSolo())
    {
        auto soloBadge = titleRow.removeFromLeft (86.0f).reduced (0.0f, 3.0f);
        g.setColour (colours::accent);
        g.fillRoundedRectangle (soloBadge, 4.0f);
        g.setColour (Colour (0xff0b0d11));
        g.setFont (hudFont (9.5f, true));
        g.drawText ("BUS SOLO", soloBadge, Justification::centred);
    }

    // 5 CNC Virtual Auto-Bus VCA cards
    area.removeFromTop (6.0f);
    area.removeFromTop (64.0f);
    for (int b = 0; b < InstanceHub::numBuses; ++b)
    {
        const auto& ui = busUi[(size_t) b];
        const auto cr = ui.cardRect;
        const auto col = Colour (dsp::busGroupColourArgb ((dsp::BusGroup) b));
        g.setGradientFill (ColourGradient (Colour (0xff1c2028), cr.getX(), cr.getY(),
                                           Colour (0xff12151b), cr.getX(), cr.getBottom(), false));
        g.fillRoundedRectangle (cr, 7.0f);
        g.setColour (col.withAlpha (ui.trackCount > 0 ? 0.65f : 0.25f));
        g.drawRoundedRectangle (cr, 7.0f, 1.0f);
        g.setColour (col);
        g.fillRoundedRectangle (cr.withHeight (3.0f).reduced (6.0f, 0.0f), 1.5f);

        auto lbl = cr.reduced (7.0f, 6.0f).removeFromTop (20.0f).withTrimmedRight (48.0f);
        g.setFont (hudFont (10.5f, true));
        g.setColour (col);
        g.drawText (String (dsp::busGroupName ((dsp::BusGroup) b)) + " (" + String (ui.trackCount) + ")",
                    lbl, Justification::centredLeft);
    }
    area.removeFromTop (8.0f);

    const auto roles = roleNames();
    const float cols[] = { 0.20f, 0.08f, 0.09f, 0.08f, 0.08f, 0.08f, 0.13f, 0.26f };
    const char* headers[] = { "TRACK", "BUS", "ROLE", "SHORT-T", "INTEGR.", "PEAK", "VOCAL BANDS", "G\xe1\xbb\xa2I \xc3\x9d C\xc3\x82N B\xe1\xba\xb0NG" };
    auto header = area.removeFromTop (20.0f);
    g.setFont (hudFont (10.0f));
    g.setColour (colours::textDim);
    {
        auto h = header;
        for (int c = 0; c < 8; ++c)
            g.drawText (String::fromUTF8 (headers[c]), h.removeFromLeft (header.getWidth() * cols[c]), Justification::centredLeft);
    }

    // Guidance: the lead vocal (loudest active vocal without an adlib-style name) is the reference.
    int reference = -1;
    float vocalLufs = -100.0f;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const auto& r = rows[i];
        float typical = 0.0f;
        if (r.idle || r.role != (int) Role::Vocal || r.shortTerm <= vocalLufs
            || ! dsp::rules::typicalLevelVsVocal (r.role, r.name.toStdString(), typical) || typical < 0.0f)
            continue;
        vocalLufs = r.shortTerm;
        reference = (int) i;
    }
    g.setColour (colours::outline);
    g.drawHorizontalLine ((int) area.getY(), area.getX(), area.getRight());

    if (rows.empty())
        return;

    const float rowH = jmin (30.0f, area.getHeight() / (float) rows.size());
    for (size_t ri = 0; ri < rows.size(); ++ri)
    {
        auto& r = rows[ri];
        auto row = area.removeFromTop (rowH);
        const auto trkCol = Colour (r.colourArgb);
        if (r.self)
        {
            g.setColour (trkCol.withAlpha (0.10f));
            g.fillRect (row);
        }
        // Track colour bar on left edge
        g.setColour (trkCol);
        g.fillRoundedRectangle (row.getX(), row.getY() + 4.0f, 3.5f, row.getHeight() - 8.0f, 1.5f);

        auto cell = [&] (int c) { return row.removeFromLeft (header.getWidth() * cols[c]); };
        const auto fmt = [] (float v) { return v <= -99.0f ? String ("--") : String (v, 1); };

        g.setFont (hudFont (12.0f, r.self));
        g.setColour (r.idle ? colours::textDim : colours::text);
        g.drawText (r.name + (r.self ? "  <" : "") + (r.idle ? "  (idle)" : ""),
                    cell (0).withTrimmedLeft (8.0f), Justification::centredLeft);

        // Clickable Virtual Bus badge
        auto busCell = cell (1).reduced (2.0f, 4.0f);
        r.busBadgeRect = busCell;
        g.setColour (trkCol.withAlpha (0.20f));
        g.fillRoundedRectangle (busCell, 4.0f);
        g.setColour (trkCol.withAlpha (0.75f));
        g.drawRoundedRectangle (busCell, 4.0f, 0.9f);
        g.setFont (hudFont (9.0f, true));
        g.drawText (dsp::busGroupName ((dsp::BusGroup) jlimit (0, InstanceHub::numBuses, r.busGroup)),
                    busCell, Justification::centred);

        g.setFont (hudFont (11.5f));
        g.setColour (colours::textDim);
        g.drawFittedText (r.role == (int) Role::Instrument && r.instrument > 0 ? instrumentNames()[r.instrument]
                                                                             : roles[jlimit (0, roles.size() - 1, r.role)],
                          cell (2).toNearestInt(), Justification::centredLeft, 1, 0.8f);
        g.setColour (colours::accent);
        g.drawText (fmt (r.shortTerm), cell (3), Justification::centredLeft);
        g.drawText (fmt (r.integrated), cell (4), Justification::centredLeft);
        g.setColour (r.peak > -1.0f ? colours::hot : colours::text);
        g.drawText (fmt (r.peak), cell (5), Justification::centredLeft);

        auto bands = cell (6).reduced (0.0f, rowH * 0.2f);
        if (r.role == (int) Role::Vocal)
        {
            const float w = bands.getWidth() / 6.0f;
            for (size_t b = 0; b < 6; ++b)
            {
                const float t = jlimit (0.0f, 1.0f, jmap (r.bands[b], -70.0f, -10.0f, 0.0f, 1.0f));
                auto bar = bands.removeFromLeft (w).reduced (2.0f, 0.0f);
                g.setColour (colours::grid.brighter (0.2f));
                g.fillRect (bar);
                g.setColour (colours::accent);
                g.fillRect (bar.removeFromBottom (bar.getHeight() * t));
            }
        }

        auto hintCell = cell (7);
        g.setFont (hudFont (11.5f));
        if ((int) ri == reference)
        {
            g.setColour (colours::textDim);
            g.drawText (String::fromUTF8 ("M\xe1\xbb\x91" "c so s\xc3\xa1nh (vocal ch\xc3\xadnh)"), hintCell, Justification::centredLeft);
        }
        else if (! r.idle)
        {
            const auto hint = dsp::rules::balanceHint (r.role, r.name.toStdString(), r.shortTerm, vocalLufs, r.instrument);
            if (hint.show)
            {
                g.setColour (std::abs (hint.differenceDb) < 2.5f ? Colour (0xff3dff8a) : colours::warn);
                g.drawFittedText (String::fromUTF8 (hint.text.c_str()), hintCell.toNearestInt(), Justification::centredLeft, 1, 0.8f);
            }
        }
        g.setColour (colours::outline.withAlpha (0.5f));
        g.drawHorizontalLine ((int) row.getBottom(), area.getX(), area.getRight());
    }
}
} // namespace ttmix::ui
