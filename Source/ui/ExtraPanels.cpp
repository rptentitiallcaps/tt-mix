#include "ExtraPanels.h"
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
    resetPeaks.setButtonText ("Reset peak");
    resetPeaks.onClick = []
    {
        auto& hub = InstanceHub::get();
        for (int i = 0; i < InstanceHub::maxSlots; ++i)
            hub.at (i).peakDb.store (-100.0f);
    };
    addAndMakeVisible (resetPeaks);
}

void MixOverview::refresh()
{
    auto& hub = InstanceHub::get();
    rows.clear();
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
    repaint();
}

void MixOverview::resized()
{
    resetPeaks.setBounds (getLocalBounds().removeFromTop (30).removeFromRight (110).reduced (2));
}

void MixOverview::paint (juce::Graphics& g)
{
    using namespace juce;
    auto area = getLocalBounds().toFloat();
    drawHudPanel (g, area, false, 14.0f);
    area = area.reduced (16.0f, 10.0f);

    g.setColour (colours::accent);
    g.setFont (hudFont (13.0f, true));
    g.drawText ("// MIX OVERVIEW", area.removeFromTop (24.0f), Justification::centredLeft);

    const auto roles = roleNames();
    const float cols[] = { 0.22f, 0.10f, 0.09f, 0.09f, 0.08f, 0.14f, 0.28f };
    const char* headers[] = { "TRACK", "ROLE", "SHORT-T", "INTEGR.", "PEAK", "VOCAL BANDS", "G\xe1\xbb\xa2I \xc3\x9d C\xc3\x82N B\xe1\xba\xb0NG" };
    auto header = area.removeFromTop (20.0f);
    g.setFont (hudFont (10.0f));
    g.setColour (colours::textDim);
    {
        auto h = header;
        for (int c = 0; c < 7; ++c)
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
        const auto& r = rows[ri];
        auto row = area.removeFromTop (rowH);
        if (r.self)
        {
            g.setColour (colours::accent.withAlpha (0.08f));
            g.fillRect (row);
        }
        auto cell = [&] (int c) { return row.removeFromLeft (header.getWidth() * cols[c]); };
        const auto fmt = [] (float v) { return v <= -99.0f ? String ("--") : String (v, 1); };

        g.setFont (hudFont (12.0f, r.self));
        g.setColour (r.idle ? colours::textDim : colours::text);
        g.drawText (r.name + (r.self ? "  <" : "") + (r.idle ? "  (idle)" : ""), cell (0), Justification::centredLeft);
        g.setColour (colours::textDim);
        g.drawFittedText (r.role == (int) Role::Instrument && r.instrument > 0 ? instrumentNames()[r.instrument]
                                                                             : roles[jlimit (0, roles.size() - 1, r.role)],
                          cell (1).toNearestInt(), Justification::centredLeft, 1, 0.8f);
        g.setColour (colours::accent);
        g.drawText (fmt (r.shortTerm), cell (2), Justification::centredLeft);
        g.drawText (fmt (r.integrated), cell (3), Justification::centredLeft);
        g.setColour (r.peak > -1.0f ? colours::hot : colours::text);
        g.drawText (fmt (r.peak), cell (4), Justification::centredLeft);

        auto bands = cell (5).reduced (0.0f, rowH * 0.2f);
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

        auto hintCell = cell (6);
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
