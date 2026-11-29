#include "ModulePanels.h"

namespace ttmix::ui
{
namespace
{
constexpr double minFreq = 20.0, maxFreq = 20000.0, curveRangeDb = 18.0;

juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

void layoutRow (juce::Rectangle<int> area, std::initializer_list<juce::Component*> items)
{
    const int w = area.getWidth() / (int) items.size();
    for (auto* c : items)
        c->setBounds (area.removeFromLeft (w).reduced (4));
}
} // namespace

// ---- EqCurve ------------------------------------------------------------------------

float EqCurve::xForFreq (double f, float width)
{
    return (float) (std::log (f / minFreq) / std::log (maxFreq / minFreq)) * width;
}

void EqCurve::refresh()
{
    const auto s = processor.readEqSettings();
    const bool on = processor.getApvts().getRawParameterValue (ids::eqOn)->load() > 0.5f;

    bool changed = firstPaint || on != eqOn;
    for (size_t b = 0; b < s.size() && ! changed; ++b)
        changed = s[b].on != shown[b].on || ! juce::exactlyEqual (s[b].freq, shown[b].freq)
                  || ! juce::exactlyEqual (s[b].gainDb, shown[b].gainDb) || ! juce::exactlyEqual (s[b].q, shown[b].q);

    if (changed)
    {
        shown = s;
        eqOn = on;
        firstPaint = false;
        repaint();
    }
}

void EqCurve::paint (juce::Graphics& g)
{
    using namespace juce;
    auto area = getLocalBounds().toFloat();
    g.setColour (colours::panelLight.darker (0.3f));
    g.fillRoundedRectangle (area, 6.0f);

    const float w = area.getWidth(), h = area.getHeight();
    auto yForDb = [h] (double db) { return (float) jmap (db, curveRangeDb, -curveRangeDb, 8.0, (double) h - 8.0); };

    g.setFont (FontOptions (10.0f));
    for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
    {
        const float x = xForFreq (f, w);
        g.setColour (colours::outline.withAlpha (0.6f));
        g.drawVerticalLine ((int) x, 0.0f, h);
        g.setColour (colours::textDim);
        g.drawText (f >= 1000.0 ? String ((int) (f / 1000.0)) + "k" : String ((int) f), (int) x + 3, (int) h - 14, 30, 12, Justification::left);
    }
    for (double db : { -12.0, -6.0, 0.0, 6.0, 12.0 })
    {
        g.setColour (juce::exactlyEqual (db, 0.0) ? colours::outline.brighter (0.3f) : colours::outline.withAlpha (0.6f));
        g.drawHorizontalLine ((int) yForDb (db), 0.0f, w);
        g.setColour (colours::textDim);
        g.drawText ((db > 0 ? "+" : "") + String ((int) db), 4, (int) yForDb (db) - 12, 30, 12, Justification::left);
    }

    const double sr = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 48000.0;
    Path curve;
    const int points = jmax (2, (int) w / 2);
    for (int i = 0; i < points; ++i)
    {
        const float x = (float) i / (float) (points - 1) * w;
        const double f = minFreq * std::pow (maxFreq / minFreq, (double) i / (double) (points - 1));
        const double db = eqOn ? dsp::EqModule::magnitudeDb (shown, sr, f) : 0.0;
        const float y = yForDb (jlimit (-curveRangeDb * 1.5, curveRangeDb * 1.5, db));
        if (i == 0)
            curve.startNewSubPath (x, y);
        else
            curve.lineTo (x, y);
    }

    Path fill (curve);
    fill.lineTo (w, yForDb (0.0));
    fill.lineTo (0.0f, yForDb (0.0));
    fill.closeSubPath();
    g.setColour (colours::accent.withAlpha (eqOn ? 0.12f : 0.04f));
    g.fillPath (fill);
    g.setColour (eqOn ? colours::accent : colours::textDim);
    g.strokePath (curve, PathStrokeType (2.0f));

    // Band handles.
    for (int b = 0; b < dsp::EqModule::numBands; ++b)
    {
        const auto& band = shown[(size_t) b];
        if (! band.on)
            continue;
        const float x = xForFreq (band.freq, w);
        const float y = dsp::EqModule::bandHasGain (b) ? yForDb (band.gainDb) : yForDb (0.0);
        g.setColour (colours::background);
        g.fillEllipse (x - 8.0f, y - 8.0f, 16.0f, 16.0f);
        g.setColour (eqOn ? colours::accent : colours::textDim);
        g.drawEllipse (x - 8.0f, y - 8.0f, 16.0f, 16.0f, 1.5f);
        g.setColour (colours::text);
        g.drawText (eqBandDefaults[b].shortName, Rectangle<float> (x - 8.0f, y - 8.0f, 16.0f, 16.0f), Justification::centred);
    }
}

// ---- EqPanel ------------------------------------------------------------------------

EqPanel::EqPanel (TTMixProcessor& p) : curve (p)
{
    auto& state = p.getApvts();
    addAndMakeVisible (curve);

    for (int b = 0; b < dsp::EqModule::numBands; ++b)
    {
        auto& col = bands[(size_t) b];
        col.name = std::make_unique<juce::Label> (juce::String(), eqBandDefaults[b].shortName);
        col.name->setJustificationType (juce::Justification::centred);
        col.name->setColour (juce::Label::textColourId, colours::accent);
        col.name->setFont (juce::FontOptions (13.0f, juce::Font::bold));
        col.on = std::make_unique<Switch> (state, ids::eqBand (b, "on"), juce::String());
        col.freq = std::make_unique<Knob> (state, ids::eqBand (b, "freq"), "Freq");
        col.gain = std::make_unique<Knob> (state, ids::eqBand (b, "gain"), "Gain");
        col.q = std::make_unique<Knob> (state, ids::eqBand (b, "q"), "Q");

        addAndMakeVisible (*col.name);
        addAndMakeVisible (*col.on);
        addAndMakeVisible (*col.freq);
        addChildComponent (*col.gain);
        col.gain->setVisible (dsp::EqModule::bandHasGain (b));
        addAndMakeVisible (*col.q);
    }
}

void EqPanel::paint (juce::Graphics& g)
{
    g.setColour (colours::outline);
    const float w = (float) getWidth() / (float) dsp::EqModule::numBands;
    for (int b = 1; b < dsp::EqModule::numBands; ++b)
        g.drawVerticalLine ((int) (w * (float) b), (float) curve.getBottom() + 8.0f, (float) getHeight() - 4.0f);
}

void EqPanel::resized()
{
    auto area = getLocalBounds();
    curve.setBounds (area.removeFromTop ((int) (area.getHeight() * 0.42f)).reduced (4));
    area.removeFromTop (6);

    const int colW = area.getWidth() / dsp::EqModule::numBands;
    for (int b = 0; b < dsp::EqModule::numBands; ++b)
    {
        auto col = area.removeFromLeft (colW).reduced (2, 0);
        auto& c = bands[(size_t) b];
        auto header = col.removeFromTop (22);
        c.name->setBounds (header.removeFromLeft (header.getWidth() / 2));
        c.on->setBounds (header.withSizeKeepingCentre (40, 20));

        const int knobH = col.getHeight() / 3;
        c.freq->setBounds (col.removeFromTop (knobH));
        c.gain->setBounds (col.removeFromTop (knobH));
        c.q->setBounds (col.removeFromTop (knobH));
    }
}

// ---- CompressorPanel ----------------------------------------------------------------

CompressorPanel::CompressorPanel (TTMixProcessor& p)
    : processor (p),
      threshold (p.getApvts(), ids::compThreshold, "Threshold"),
      ratio (p.getApvts(), ids::compRatio, "Ratio"),
      attack (p.getApvts(), ids::compAttack, "Attack"),
      release (p.getApvts(), ids::compRelease, "Release"),
      knee (p.getApvts(), ids::compKnee, "Knee"),
      makeup (p.getApvts(), ids::compMakeup, "Makeup"),
      mix (p.getApvts(), ids::compMix, "Mix")
{
    for (auto* c : std::initializer_list<juce::Component*> { &threshold, &ratio, &attack, &release, &knee, &makeup, &mix, &gr })
        addAndMakeVisible (c);
}

void CompressorPanel::refresh()
{
    gr.setReduction (processor.popCompGainReduction());
}

void CompressorPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    gr.setBounds (area.removeFromRight (60));
    auto top = area.removeFromTop (area.getHeight() / 2);
    layoutRow (top, { &threshold, &ratio, &attack, &release });
    layoutRow (area.withTrimmedRight (area.getWidth() / 4), { &knee, &makeup, &mix });
}

// ---- LimiterPanel -------------------------------------------------------------------

LimiterPanel::LimiterPanel (TTMixProcessor& p)
    : processor (p),
      input (p.getApvts(), ids::limInput, "Input"),
      ceiling (p.getApvts(), ids::limCeiling, "Ceiling"),
      release (p.getApvts(), ids::limRelease, "Release")
{
    for (auto* c : std::initializer_list<juce::Component*> { &input, &ceiling, &release, &gr, &note })
        addAndMakeVisible (c);

    note.setText (utf8 ("Limiter c\xc3\xb3 look-ahead 1,5 ms. Input \xc4\x91\xe1\xba\xa9y \xc4\x91\xe1\xbb\x99 l\xe1\xbb\x9bn, "
                        "Ceiling l\xc3\xa0 m\xe1\xbb\xa9" "c \xc4\x91\xe1\xbb\x89nh t\xe1\xbb\x91i \xc4\x91" "a."),
                  juce::dontSendNotification);
    note.setColour (juce::Label::textColourId, colours::textDim);
    note.setFont (juce::FontOptions (12.0f));
    note.setJustificationType (juce::Justification::centredLeft);
}

void LimiterPanel::refresh()
{
    gr.setReduction (processor.popLimiterGainReduction());
}

void LimiterPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    gr.setBounds (area.removeFromRight (60));
    note.setBounds (area.removeFromBottom (24));
    auto row = area.withSizeKeepingCentre (area.getWidth(), juce::jmin (area.getHeight(), 170));
    layoutRow (row.withTrimmedRight (row.getWidth() / 4), { &input, &ceiling, &release });
}

// ---- ModuleSlot ---------------------------------------------------------------------

namespace
{
juce::String onParamFor (int moduleId)
{
    return moduleId == moduleEq ? ids::eqOn : moduleId == moduleComp ? ids::compOn : ids::limOn;
}
}

ModuleSlot::ModuleSlot (APVTS& state, int id)
    : moduleId (id), power (state, onParamFor (id), juce::String())
{
    addAndMakeVisible (power);
}

void ModuleSlot::setSelected (bool s)
{
    if (selected != s)
    {
        selected = s;
        repaint();
    }
}

void ModuleSlot::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (selected ? colours::panelLight : colours::panel);
    g.fillRoundedRectangle (area, 6.0f);
    g.setColour (dragOver ? colours::text : (selected ? colours::accent : colours::outline));
    g.drawRoundedRectangle (area, 6.0f, selected || dragOver ? 2.0f : 1.0f);

    const bool on = power.getButton().getToggleState();
    g.setColour (on ? colours::text : colours::textDim);
    g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    g.drawText (moduleName (moduleId), area.reduced (12.0f, 0.0f).withTrimmedRight (50.0f), juce::Justification::centredLeft);

    g.setColour (colours::textDim);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText (utf8 ("k\xc3\xa9o \xc4\x91\xe1\xbb\x83 \xc4\x91\xe1\xbb\x95i th\xe1\xbb\xa9 t\xe1\xbb\xb1"),
                area.reduced (12.0f, 4.0f), juce::Justification::bottomLeft);
}

void ModuleSlot::resized()
{
    power.setBounds (getLocalBounds().removeFromRight (52).withSizeKeepingCentre (44, 22));
}

void ModuleSlot::mouseDown (const juce::MouseEvent&)
{
    if (onSelect)
        onSelect (moduleId);
}

void ModuleSlot::mouseDrag (const juce::MouseEvent& e)
{
    if (e.getDistanceFromDragStart() < 6)
        return;

    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
        if (! container->isDragAndDropActive())
            container->startDragging (juce::var (moduleId), this);
}

bool ModuleSlot::isInterestedInDragSource (const SourceDetails& details)
{
    return details.description.isInt() && (int) details.description != moduleId;
}

void ModuleSlot::itemDragEnter (const SourceDetails&)
{
    dragOver = true;
    repaint();
}

void ModuleSlot::itemDragExit (const SourceDetails&)
{
    dragOver = false;
    repaint();
}

void ModuleSlot::itemDropped (const SourceDetails& details)
{
    dragOver = false;
    repaint();
    if (onSwap)
        onSwap ((int) details.description, moduleId);
}

// ---- ModuleStrip --------------------------------------------------------------------

ModuleStrip::ModuleStrip (TTMixProcessor& p) : processor (p)
{
    for (int id = 0; id < numModules; ++id)
    {
        auto slot = std::make_unique<ModuleSlot> (p.getApvts(), id);
        slot->onSelect = [this] (int m) { if (onSelect) onSelect (m); };
        slot->onSwap = [this] (int from, int to)
        {
            auto order = processor.getModuleOrder();
            auto a = std::find (order.begin(), order.end(), from);
            auto b = std::find (order.begin(), order.end(), to);
            if (a != order.end() && b != order.end())
            {
                std::iter_swap (a, b);
                processor.setModuleOrder (order);
                refreshOrder();
            }
        };
        addAndMakeVisible (*slot);
        slots[(size_t) id] = std::move (slot);
    }
    shownOrder = processor.getModuleOrder();
}

void ModuleStrip::select (int moduleId)
{
    for (auto& s : slots)
        s->setSelected (s->getModuleId() == moduleId);
}

void ModuleStrip::refreshOrder()
{
    const auto order = processor.getModuleOrder();
    if (order != shownOrder)
    {
        shownOrder = order;
        resized();
        repaint();
    }

    for (auto& s : slots)
        s->repaint();
}

void ModuleStrip::paint (juce::Graphics& g)
{
    // Arrows between slots show the signal direction.
    const int gap = 28;
    const int slotW = (getWidth() - gap * (numModules + 1)) / numModules;
    g.setColour (colours::textDim);
    for (int i = 0; i <= numModules; ++i)
    {
        const float x = (float) (i * (slotW + gap));
        const float y = (float) getHeight() * 0.5f;
        juce::Path arrow;
        arrow.addArrow ({ x + 4.0f, y, x + (float) gap - 4.0f, y }, 1.5f, 8.0f, 6.0f);
        g.fillPath (arrow);
    }
}

void ModuleStrip::resized()
{
    const int gap = 28;
    const int slotW = (getWidth() - gap * (numModules + 1)) / numModules;
    for (int pos = 0; pos < numModules; ++pos)
    {
        const int id = shownOrder[(size_t) pos];
        slots[(size_t) id]->setBounds (gap + pos * (slotW + gap), 4, slotW, getHeight() - 8);
    }
}
} // namespace ttmix::ui
