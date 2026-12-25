#include "ModulePanels.h"
#include "ExtraPanels.h"

#include "dsp/MixRules.h"

#include <map>

namespace ttmix::ui
{
namespace
{
constexpr double minFreq = 20.0, maxFreq = 20000.0, curveRangeDb = 18.0;

juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

} // namespace

// ---- EqCurve ------------------------------------------------------------------------

float EqCurve::xForFreq (double f, float width) const
{
    if (barkAxis)
    {
        auto hzToBark = [] (double hz) { return 6.0 * std::asinh (hz / 600.0); };
        const double bMin = hzToBark (minFreq), bMax = hzToBark (maxFreq);
        return (float) ((hzToBark (std::clamp (f, minFreq, maxFreq)) - bMin) / (bMax - bMin)) * width;
    }
    return (float) (std::log (f / minFreq) / std::log (maxFreq / minFreq)) * width;
}

double EqCurve::freqForX (float x, float width) const
{
    const double norm = juce::jlimit (0.0, 1.0, (double) x / std::max (1.0, (double) width));
    if (barkAxis)
    {
        auto hzToBark = [] (double hz) { return 6.0 * std::asinh (hz / 600.0); };
        const double bMin = hzToBark (minFreq), bMax = hzToBark (maxFreq);
        const double b = bMin + norm * (bMax - bMin);
        return std::clamp (600.0 * std::sinh (b / 6.0), minFreq, maxFreq);
    }
    return minFreq * std::pow (maxFreq / minFreq, norm);
}

int EqCurve::hitBand (juce::Point<float> pt) const
{
    const float w = (float) getWidth(), h = (float) getHeight();
    auto yForDb = [h] (double db) { return (float) juce::jmap (db, curveRangeDb, -curveRangeDb, 10.0, (double) h - 18.0); };
    int best = -1;
    float bestDist = 15.0f;
    for (int b = 0; b < dsp::EqModule::numBands; ++b)
    {
        const auto& band = shown[(size_t) b];
        const float x = xForFreq (band.freq, w);
        const float y = dsp::EqModule::bandHasGain (b) ? yForDb (band.gainDb) : yForDb (0.0);
        const float d = pt.getDistanceFrom ({ x, y });
        if (d < bestDist)
        {
            bestDist = d;
            best = b;
        }
    }
    return best;
}

void EqCurve::mouseMove (const juce::MouseEvent& e)
{
    const int hb = hitBand (e.position);
    if (hb != hoverBand)
    {
        hoverBand = hb;
        setMouseCursor (hb >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void EqCurve::mouseDown (const juce::MouseEvent& e)
{
    dragBand = hitBand (e.position);
    if (dragBand >= 0)
    {
        auto& apvts = processor.getApvts();
        if (auto* pf = apvts.getParameter (ids::eqBand (dragBand, "freq"))) pf->beginChangeGesture();
        if (dsp::EqModule::bandHasGain (dragBand))
            if (auto* pg = apvts.getParameter (ids::eqBand (dragBand, "gain"))) pg->beginChangeGesture();
    }
}

void EqCurve::mouseDrag (const juce::MouseEvent& e)
{
    if (dragBand < 0)
        return;
    auto& apvts = processor.getApvts();
    const float w = (float) getWidth(), h = (float) getHeight();
    const float hz = (float) juce::jlimit (minFreq, maxFreq, freqForX (e.position.x, w));
    if (auto* pf = apvts.getParameter (ids::eqBand (dragBand, "freq")))
        pf->setValueNotifyingHost (pf->convertTo0to1 (hz));
    if (dsp::EqModule::bandHasGain (dragBand))
    {
        const float db = (float) juce::jlimit (-curveRangeDb, curveRangeDb,
                                               juce::jmap ((double) e.position.y, 10.0, (double) h - 18.0, curveRangeDb, -curveRangeDb));
        if (auto* pg = apvts.getParameter (ids::eqBand (dragBand, "gain")))
            pg->setValueNotifyingHost (pg->convertTo0to1 (db));
    }
    if (auto* po = apvts.getParameter (ids::eqBand (dragBand, "on")))
        if (po->getValue() < 0.5f)
            po->setValueNotifyingHost (1.0f);
    refresh();
}

void EqCurve::mouseUp (const juce::MouseEvent&)
{
    if (dragBand >= 0)
    {
        auto& apvts = processor.getApvts();
        if (auto* pf = apvts.getParameter (ids::eqBand (dragBand, "freq"))) pf->endChangeGesture();
        if (dsp::EqModule::bandHasGain (dragBand))
            if (auto* pg = apvts.getParameter (ids::eqBand (dragBand, "gain"))) pg->endChangeGesture();
        dragBand = -1;
    }
}

void EqCurve::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int b = hitBand (e.position);
    if (b < 0)
        return;
    auto& apvts = processor.getApvts();
    if (auto* po = apvts.getParameter (ids::eqBand (b, "on")))
    {
        po->beginChangeGesture();
        po->setValueNotifyingHost (po->getValue() > 0.5f ? 0.0f : 1.0f);
        po->endChangeGesture();
    }
    refresh();
}

void EqCurve::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const int b = hitBand (e.position);
    if (b < 0)
        return;
    auto& apvts = processor.getApvts();
    if (auto* pq = apvts.getParameter (ids::eqBand (b, "q")))
    {
        const float cur = pq->convertFrom0to1 (pq->getValue());
        const float next = juce::jlimit (0.1f, 10.0f, cur * (wheel.deltaY > 0.0f ? 1.15f : 0.87f));
        pq->beginChangeGesture();
        pq->setValueNotifyingHost (pq->convertTo0to1 (next));
        pq->endChangeGesture();
        refresh();
    }
}

dsp::EqModule::Settings readEqSettings (APVTS& state)
{
    dsp::EqModule::Settings s {};
    for (int b = 0; b < dsp::EqModule::numBands; ++b)
    {
        auto get = [&] (const char* f) { return state.getRawParameterValue (ids::eqBand (b, f))->load(); };
        s[(size_t) b] = { get ("on") > 0.5f, get ("freq"), get ("gain"), get ("q") };
    }
    return s;
}

void EqCurve::refresh()
{
    const auto s = readEqSettings (processor.getApvts());
    const bool on = processor.getApvts().getRawParameterValue (ids::eqOn)->load() > 0.5f;
    const bool aHpf = processor.getApvts().getRawParameterValue ("eq_auto_hpf") != nullptr
                      && processor.getApvts().getRawParameterValue ("eq_auto_hpf")->load() > 0.5f;
    float liveHpf = autoHpfHz;
    if (aHpf)
    {
        const int eqIdx = dsp::moduleIndexForKey ("eq");
        if (auto* d = processor.getModuleDsp (eqIdx))
            d->getExtraData (&liveHpf, 1);
    }

    bool changed = firstPaint || on != eqOn || aHpf != autoHpfOn || std::abs (liveHpf - autoHpfHz) > 1.0f;
    for (size_t b = 0; b < s.size() && ! changed; ++b)
        changed = s[b].on != shown[b].on || ! juce::exactlyEqual (s[b].freq, shown[b].freq)
                  || ! juce::exactlyEqual (s[b].gainDb, shown[b].gainDb) || ! juce::exactlyEqual (s[b].q, shown[b].q);

    bool specChanged = false;
    if (const auto* slot = processor.getHubSlot())
    {
        for (int z = 0; z < InstanceHub::numZoneBands; ++z)
        {
            const float raw = juce::jlimit (-72.0f, 6.0f, slot->zoneBands[(size_t) z].load (std::memory_order_relaxed));
            const float prev = specSmooth[(size_t) z];
            const float alpha = raw > prev ? 0.45f : 0.16f;
            const float next = prev + alpha * (raw - prev);
            if (std::abs (next - prev) > 0.25f)
                specChanged = true;
            specSmooth[(size_t) z] = next;
        }
    }

    if (changed || specChanged)
    {
        shown = s;
        eqOn = on;
        autoHpfOn = aHpf;
        autoHpfHz = liveHpf;
        firstPaint = false;
        repaint();
    }
}

void EqCurve::paint (juce::Graphics& g)
{
    using namespace juce;
    auto area = getLocalBounds().toFloat();
    drawHudPanel (g, area, false, 8.0f);

    const float w = area.getWidth(), h = area.getHeight();
    auto yForDb = [h] (double db) { return (float) jmap (db, curveRangeDb, -curveRangeDb, 10.0, (double) h - 18.0); };

    g.setFont (hudFont (9.5f));
    for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
    {
        const float x = xForFreq (f, w);
        g.setColour (colours::grid.brighter (0.3f));
        g.drawVerticalLine ((int) x, 4.0f, h - 16.0f);
        g.setColour (colours::textDim);
        g.drawText (f >= 1000.0 ? String ((int) (f / 1000.0)) + "K" : String ((int) f), (int) x - 15, (int) h - 15, 30, 12, Justification::centred);
    }
    for (double db : { -12.0, -6.0, 0.0, 6.0, 12.0 })
    {
        const bool zero = exactlyEqual (db, 0.0);
        g.setColour (zero ? colours::accentDim : colours::grid.brighter (0.3f));
        g.drawHorizontalLine ((int) yForDb (db), 0.0f, w);
        g.setColour (colours::textDim);
        g.drawText ((db > 0 ? "+" : "") + String ((int) db), 6, (int) yForDb (db) - 12, 30, 12, Justification::left);
    }

    // Live real-time psychoacoustic spectrum overlay behind the EQ curve
    {
        Path specPath;
        bool hasSignal = false;
        for (int z = 0; z < InstanceHub::numZoneBands; ++z)
            if (specSmooth[(size_t) z] > -68.0f)
                hasSignal = true;
        if (hasSignal)
        {
            const float baseY = h - 18.0f;
            auto specY = [&] (float db) {
                return jmap (jlimit (-66.0f, -2.0f, db), -66.0f, -2.0f, baseY, 14.0f);
            };
            specPath.startNewSubPath (0.0f, baseY);
            for (int z = 0; z < InstanceHub::numZoneBands; ++z)
            {
                const float sx = xForFreq ((double) InstanceHub::zoneCentres[z], w);
                const float sy = specY (specSmooth[(size_t) z]);
                if (z == 0)
                    specPath.lineTo (0.0f, sy);
                specPath.lineTo (sx, sy);
            }
            specPath.lineTo (w, specY (specSmooth[InstanceHub::numZoneBands - 1] - 6.0f));
            specPath.lineTo (w, baseY);
            specPath.closeSubPath();
            g.setGradientFill (ColourGradient (Colour (0xff38bdf8).withAlpha (0.20f), 0.0f, 14.0f,
                                               Colour (0xff38bdf8).withAlpha (0.01f), 0.0f, baseY, false));
            g.fillPath (specPath);
            g.setColour (Colour (0xff38bdf8).withAlpha (0.38f));
            g.strokePath (specPath, PathStrokeType (1.1f));
        }
    }

    const double sr = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 48000.0;
    if (autoHpfOn && autoHpfHz >= 25.0f)
    {
        const float fx = xForFreq ((double) autoHpfHz, w);
        g.setColour (colours::good.withAlpha (0.55f));
        for (float y = 6.0f; y < h - 18.0f; y += 6.0f)
            g.drawVerticalLine ((int) fx, y, y + 3.0f);
        g.setFont (hudFont (9.0f, true));
        g.setColour (colours::good);
        g.drawText ("AUTO HPF " + String ((int) std::lround (autoHpfHz)) + "Hz",
                    (int) fx + 4, 6, 98, 12, Justification::centredLeft);
    }
    Path curve;
    const int points = jmax (2, (int) w / 2);
    for (int i = 0; i < points; ++i)
    {
        const float x = (float) i / (float) (points - 1) * w;
        const double f = freqForX (x, w);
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
    g.setGradientFill (ColourGradient (colours::accent.withAlpha (eqOn ? 0.18f : 0.04f), 0.0f, yForDb (curveRangeDb),
                                       colours::accent.withAlpha (0.0f), 0.0f, yForDb (0.0), false));
    g.fillPath (fill);

    {
        Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (getLocalBounds().reduced (2));
        strokeGlow (g, curve, eqOn ? colours::accent : colours::textDim, 1.8f, eqOn ? 0.3f : 0.1f);
    }

    // Band handles: target rings with a crosshair.
    for (int b = 0; b < dsp::EqModule::numBands; ++b)
    {
        const auto& band = shown[(size_t) b];
        if (! band.on)
            continue;
        const float x = xForFreq (band.freq, w);
        const float y = dsp::EqModule::bandHasGain (b) ? yForDb (band.gainDb) : yForDb (0.0);
        const auto col = eqOn ? colours::accent : colours::textDim;
        g.setColour (colours::background.withAlpha (0.8f));
        g.fillEllipse (x - 9.0f, y - 9.0f, 18.0f, 18.0f);
        g.setColour (col);
        g.drawEllipse (x - 9.0f, y - 9.0f, 18.0f, 18.0f, 1.2f);
        g.setColour (col.withAlpha (0.5f));
        g.drawLine (x - 13.0f, y, x - 10.0f, y, 1.0f);
        g.drawLine (x + 10.0f, y, x + 13.0f, y, 1.0f);
        g.drawLine (x, y - 13.0f, x, y - 10.0f, 1.0f);
        g.drawLine (x, y + 10.0f, x, y + 13.0f, 1.0f);
        g.setColour (colours::text);
        g.setFont (hudFont (9.0f, true));
        g.drawText (eqBandDefaults[b].shortName, Rectangle<float> (x - 9.0f, y - 9.0f, 18.0f, 18.0f), Justification::centred);
    }
}

// ---- EqPanel ------------------------------------------------------------------------

EqPanel::EqPanel (TTMixProcessor& p) : processor (p), curve (p)
{
    auto& state = p.getApvts();
    addAndMakeVisible (curve);
    autoBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff133447));
    autoBtn.setColour (juce::TextButton::textColourOffId, colours::accent);
    autoBtn.setWantsKeyboardFocus (false);
    autoBtn.onClick = [this] { processor.autoTuneModule (dsp::moduleIndexForKey ("eq")); };
    addAndMakeVisible (autoBtn);

    const int eqIdx = dsp::moduleIndexForKey ("eq");
    lockBtn.setButtonText (utf8 ("KHO\xc3\x81"));
    lockBtn.setClickingTogglesState (true);
    lockBtn.setToggleState (processor.isModuleLocked (eqIdx), juce::dontSendNotification);
    lockBtn.setColour (juce::TextButton::buttonOnColourId, colours::warn.withAlpha (0.28f));
    lockBtn.setColour (juce::TextButton::textColourOnId, colours::warn);
    lockBtn.setWantsKeyboardFocus (false);
    lockBtn.onClick = [this, eqIdx] { processor.setModuleLocked (eqIdx, lockBtn.getToggleState()); };
    addAndMakeVisible (lockBtn);

    for (int b = 0; b < dsp::EqModule::numBands; ++b)
    {
        auto& col = bands[(size_t) b];
        col.tab = std::make_unique<juce::TextButton> (eqBandDefaults[b].shortName);
        col.tab->setWantsKeyboardFocus (false);
        col.tab->onClick = [this, b] { selectBand (b); };
        col.on = std::make_unique<Switch> (state, ids::eqBand (b, "on"), juce::String());
        col.freq = std::make_unique<Knob> (state, ids::eqBand (b, "freq"), "FREQ");
        col.gain = std::make_unique<Knob> (state, ids::eqBand (b, "gain"), "GAIN");
        col.q = std::make_unique<Knob> (state, ids::eqBand (b, "q"), "Q");

        addAndMakeVisible (*col.tab);
        addChildComponent (*col.on);
        addChildComponent (*col.freq);
        addChildComponent (*col.gain);
        addChildComponent (*col.q);
    }

    hpfSlope = std::make_unique<ChoiceBox> (state, "eq_hpf_slope", "HPF");
    phaseBox = std::make_unique<ChoiceBox> (state, "eq_phase", "PHASE");
    msModeBox = std::make_unique<ChoiceBox> (state, "eq_ms_mode", utf8 ("K\xc3\x8aNH"));
    autoHpfSwitch = std::make_unique<Switch> (state, "eq_auto_hpf", "AUTO HPF");
    axisBtn.setButtonText ("BARK");
    axisBtn.setClickingTogglesState (true);
    axisBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff133447));
    axisBtn.setColour (juce::TextButton::textColourOnId, colours::accent);
    axisBtn.setWantsKeyboardFocus (false);
    axisBtn.onClick = [this] {
        curve.setBarkAxis (axisBtn.getToggleState());
        axisBtn.setButtonText (axisBtn.getToggleState() ? "BARK" : "LOG");
    };
    dyn1 = std::make_unique<Knob> (state, "eq_dyn1", "DYN 250");
    dyn2 = std::make_unique<Knob> (state, "eq_dyn2", "DYN 3K");
    addAndMakeVisible (*hpfSlope);
    addAndMakeVisible (*phaseBox);
    addAndMakeVisible (*msModeBox);
    addAndMakeVisible (*autoHpfSwitch);
    addAndMakeVisible (axisBtn);
    addAndMakeVisible (*dyn1);
    addAndMakeVisible (*dyn2);

    setLookAndFeel (&deviceLookAndFeel());
    applyInk (*this, colours::text);
    selectBand (2);
}

void EqPanel::selectBand (int b)
{
    activeBand = juce::jlimit (0, dsp::EqModule::numBands - 1, b);
    for (int i = 0; i < dsp::EqModule::numBands; ++i)
    {
        auto& c = bands[(size_t) i];
        const bool sel = (i == activeBand);
        c.tab->setToggleState (sel, juce::dontSendNotification);
        c.tab->setColour (juce::TextButton::buttonColourId, sel ? juce::Colour (0xff133447) : juce::Colour (0xff101821));
        c.tab->setColour (juce::TextButton::textColourOffId, sel ? colours::accent : colours::textDim);
        c.on->setVisible (sel);
        c.freq->setVisible (sel);
        c.gain->setVisible (sel && dsp::EqModule::bandHasGain (i));
        c.q->setVisible (sel);
    }
    resized();
    repaint();
}

void EqPanel::paint (juce::Graphics& g)
{
    const auto style = styleOf (Family::Master);
    drawFaceplate (g, getLocalBounds().toFloat().reduced (1.0f), style);
    g.setColour (colours::text);
    g.setFont (hudFont (15.0f, true));
    g.drawText ("EQ", getLocalBounds().reduced (16, 10).removeFromTop (24), juce::Justification::centredLeft);
    drawGlass (g, curve.getBounds().toFloat());
}

void EqPanel::resized()
{
    auto area = getLocalBounds().reduced (12, 8);
    auto topBar = area.removeFromTop (32);
    topBar.removeFromLeft (34); // "EQ" title
    if (hpfSlope != nullptr)
        hpfSlope->setBounds (topBar.removeFromLeft (92).reduced (2, 1));
    if (phaseBox != nullptr)
        phaseBox->setBounds (topBar.removeFromLeft (102).reduced (2, 1));
    if (msModeBox != nullptr)
        msModeBox->setBounds (topBar.removeFromLeft (86).reduced (2, 1));
    if (autoHpfSwitch != nullptr)
        autoHpfSwitch->setBounds (topBar.removeFromLeft (90).reduced (2, 2));
    axisBtn.setBounds (topBar.removeFromLeft (46).reduced (2, 4));
    autoBtn.setBounds (topBar.removeFromRight (56).reduced (2, 4));
    lockBtn.setBounds (topBar.removeFromRight (56).reduced (2, 4));

    area.removeFromTop (4);
    curve.setBounds (area.removeFromTop (juce::jmax (130, (int) (area.getHeight() * 0.54f))).reduced (2, 0));
    area.removeFromTop (6);

    // 8 compact band selector pills (HP | LS | 1 | 2 | 3 | 4 | HS | LP)
    auto tabRow = area.removeFromTop (24);
    const int tw = tabRow.getWidth() / dsp::EqModule::numBands;
    for (int b = 0; b < dsp::EqModule::numBands; ++b)
        bands[(size_t) b].tab->setBounds (tabRow.removeFromLeft (tw).reduced (2, 0));

    area.removeFromTop (6);
    // Clean single row of large analog knobs for the active band + DYN 250 / DYN 3K
    auto& ac = bands[(size_t) activeBand];
    const bool hasGain = dsp::EqModule::bandHasGain (activeBand);
    auto onCell = area.removeFromLeft (46);
    ac.on->setBounds (onCell.withSizeKeepingCentre (38, 22));

    const int numKnobs = hasGain ? 5 : 4;
    const int kw = area.getWidth() / numKnobs;
    ac.freq->setBounds (area.removeFromLeft (kw).reduced (2, 0));
    if (hasGain)
        ac.gain->setBounds (area.removeFromLeft (kw).reduced (2, 0));
    ac.q->setBounds (area.removeFromLeft (kw).reduced (2, 0));
    if (dyn1 != nullptr)
        dyn1->setBounds (area.removeFromLeft (kw).reduced (2, 0));
    if (dyn2 != nullptr)
        dyn2->setBounds (area.reduced (2, 0));
}

// ---- GenericPanel -------------------------------------------------------------------

GenericPanel::GenericPanel (TTMixProcessor& p, int index) : processor (p), moduleIndex (index)
{
    auto& state = p.getApvts();
    const auto& info = modules()[(size_t) index];

    autoBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff133447));
    autoBtn.setColour (juce::TextButton::textColourOffId, colours::accent);
    autoBtn.setWantsKeyboardFocus (false);
    autoBtn.onClick = [this] { processor.autoTuneModule (moduleIndex); };
    addAndMakeVisible (autoBtn);

    for (const auto& spec : info.params)
    {
        const auto caption = utf8 (spec.label);
        std::unique_ptr<juce::Component> c;
        if (spec.unit == dsp::Unit::Toggle)
            c = std::make_unique<LabelledSwitch> (state, spec.id, caption);
        else if (spec.unit == dsp::Unit::Choice)
            c = std::make_unique<ChoiceBox> (state, spec.id, caption);
        else
            c = std::make_unique<Knob> (state, spec.id, caption);

        const auto groupName = spec.group != nullptr ? utf8 (spec.group) : juce::String();
        auto it = std::find_if (groups.begin(), groups.end(), [&] (const Group& g) { return g.name == groupName; });
        if (it == groups.end())
        {
            groups.push_back ({ groupName, {} });
            it = groups.end() - 1;
        }
        it->controls.push_back (c.get());
        addAndMakeVisible (*c);
        owned.push_back (std::move (c));
    }

    // Many small groups (voices, bands) read best as columns; big groups stay as rows on top.
    size_t small = 0;
    firstColumnGroup = (int) groups.size();
    for (size_t g = 0; g < groups.size(); ++g)
    {
        if (groups[g].controls.size() <= 4 && groups[g].name.isNotEmpty())
        {
            if (small == 0)
                firstColumnGroup = (int) g;
            ++small;
        }
    }
    columns = small >= 4;
    if (! columns)
        firstColumnGroup = (int) groups.size();

    for (auto& g : groups)
    {
        auto label = std::make_unique<juce::Label> (juce::String(), g.name.toUpperCase());
        label->setFont (hudFont (11.5f, true));
        label->setColour (juce::Label::textColourId, colours::accent);
        label->setJustificationType (juce::Justification::centred);
        addAndMakeVisible (*label);
        groupLabels.push_back (std::move (label));
    }

    if (info.meter != dsp::MeterKind::None)
    {
        meter = std::make_unique<ModuleMeter> (info.meter);
        addAndMakeVisible (*meter);
    }

    // Interface v2: the module is a piece of hardware with its own screen.
    style = styleOf (familyOf (info.key));
    deviceName = utf8 (info.name);
    setTooltip (utf8 (info.description));
    lockBtn.setButtonText (utf8 ("KHO\xc3\x81"));
    lockBtn.setClickingTogglesState (true);
    lockBtn.setToggleState (processor.isModuleLocked (index), juce::dontSendNotification);
    lockBtn.setColour (juce::TextButton::buttonOnColourId, colours::warn);
    lockBtn.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff0b0d11));
    lockBtn.setWantsKeyboardFocus (false);
    lockBtn.onClick = [this, index] { processor.setModuleLocked (index, lockBtn.getToggleState()); };
    addAndMakeVisible (lockBtn);
    if (DeviceScreen::hasScreen (info.key))
    {
        screen = std::make_unique<DeviceScreen> (p, index);
        addAndMakeVisible (*screen);
        if (meter != nullptr)
        {
            removeChildComponent (meter.get());
            meter.reset(); // the screen draws the meter
        }
    }
    setLookAndFeel (&deviceLookAndFeel());
    applyInk (*this, style.ink);
}

void GenericPanel::refresh()
{
    const float m = processor.popModuleMeter (moduleIndex);
    if (meter != nullptr)
        meter->setValue (m);
    if (screen != nullptr)
        screen->update (m);

    const auto& key = dsp::moduleRegistry()[(size_t) moduleIndex].key;
    if (std::strcmp (key, "comp") == 0 || std::strcmp (key, "lim") == 0)
    {
        float st = 0.0f;
        if (auto* dspMod = processor.getModuleDsp (moduleIndex))
            if (dspMod->getExtraData (&st, 1) >= 1)
            {
                const int next = juce::jlimit (0, 2, (int) std::lround (st));
                if (next != statusLevel)
                {
                    statusLevel = next;
                    repaint();
                }
            }
    }
}

void GenericPanel::paint (juce::Graphics& g)
{
    drawFaceplate (g, getLocalBounds().toFloat().reduced (2.0f), style);
    g.setColour (style.ink);
    g.setFont (hudFont (17.0f, true));
    g.drawText (deviceName.toUpperCase(), getLocalBounds().reduced (24, 10).removeFromTop (24), juce::Justification::centredLeft);

    // 3-color status indicator (R-Axx / Pro-L 2 style) for Comp & Limiter.
    if (statusLevel >= 0)
    {
        auto badge = juce::Rectangle<float> ((float) getWidth() - 208.0f, 12.0f, 84.0f, 20.0f);
        g.setColour (juce::Colour (0xff090e14));
        g.fillRoundedRectangle (badge, 4.0f);
        g.setColour (colours::grid);
        g.drawRoundedRectangle (badge, 4.0f, 1.0f);
        const auto dotCol = statusLevel == 0 ? juce::Colour (0xff2c3b4a)
                          : (statusLevel == 1 ? colours::warn : colours::hot);
        g.setColour (dotCol);
        g.fillEllipse (badge.getX() + 6.0f, badge.getCentreY() - 4.0f, 8.0f, 8.0f);
        g.setColour (statusLevel == 0 ? colours::textDim : dotCol);
        g.setFont (hudFont (9.0f, true));
        const juce::String txt = statusLevel == 0 ? utf8 ("CH\xe1\xbb\x9c")
                               : (statusLevel == 1 ? utf8 ("CHU\xe1\xba\xa8N") : utf8 ("QU\xc3\x81 M\xe1\xbb\xa8" "C"));
        g.drawText (txt, badge.withTrimmedLeft (18.0f), juce::Justification::centredLeft);
    }

    // Dotted separators between column groups.
    if (! columns || firstColumnGroup >= (int) groups.size())
        return;
    g.setColour (style.ink.withAlpha (0.35f));
    for (size_t i = (size_t) firstColumnGroup + 1; i < groups.size(); ++i)
    {
        if (groups[i].controls.empty())
            continue;
        const auto b = groups[i].controls.front()->getBounds();
        for (float y = (float) b.getY() - 18.0f; y < (float) getHeight() - 30.0f; y += 6.0f)
            g.drawVerticalLine (b.getX() - 3, y, y + 3.0f);
    }
}

juce::Rectangle<int> GenericPanel::getControlArea() const
{
    auto area = getLocalBounds().reduced (18, 12);
    area.removeFromTop (28);
    if (screen != nullptr)
        area.removeFromTop (screen->getHeight() + 8);
    if (meter != nullptr)
        area.removeFromRight (64);
    return area;
}

void GenericPanel::resized()
{
    auto area = getLocalBounds().reduced (18, 12);
    auto headerRow = area.removeFromTop (28);
    autoBtn.setBounds (headerRow.removeFromRight (58).reduced (2, 3));
    lockBtn.setBounds (headerRow.removeFromRight (54).reduced (2, 3));
    description.setVisible (false);
    if (screen != nullptr)
    {
        screen->setBounds (area.removeFromTop (columns ? juce::jlimit (80, 130, (int) ((float) area.getHeight() * 0.22f))
                                                         : juce::jlimit (100, 200, (int) ((float) area.getHeight() * 0.36f))));
        area.removeFromTop (8);
    }
    if (meter != nullptr)
        meter->setBounds (area.removeFromRight (60));

    if (const int extra = extraHeight(); extra > 0)
    {
        layoutExtra (area.removeFromBottom (extra));
        area.removeFromBottom (6);
    }

    const int rowGroups = firstColumnGroup;
    const int colGroups = (int) groups.size() - firstColumnGroup;

    // Rows: each group gets a row; long rows wrap.
    std::vector<int> rowsPerGroup;
    int totalRows = 0;
    const int maxPerRow = juce::jmax (3, area.getWidth() / 96);
    for (int g = 0; g < rowGroups; ++g)
    {
        const int n = (int) groups[(size_t) g].controls.size();
        const int r = juce::jmax (1, (n + maxPerRow - 1) / maxPerRow);
        rowsPerGroup.push_back (r);
        totalRows += r;
    }

    const int columnHeight = colGroups > 0 ? juce::jmax (area.getHeight() / 2, area.getHeight() - totalRows * 96) : 0;
    auto rowArea = area.removeFromTop (area.getHeight() - columnHeight);
    const int rowH = totalRows > 0 ? juce::jmin (colGroups > 0 ? 110 : 140, rowArea.getHeight() / totalRows) : 0;
    if (colGroups == 0) // rows only: centre them in the panel
        rowArea = rowArea.withSizeKeepingCentre (rowArea.getWidth(), rowH * totalRows);

    for (int g = 0; g < rowGroups; ++g)
    {
        auto& group = groups[(size_t) g];
        const bool named = group.name.isNotEmpty();
        auto block = rowArea.removeFromTop (rowH * rowsPerGroup[(size_t) g]);
        auto labelArea = named ? block.removeFromLeft (76) : juce::Rectangle<int>();
        groupLabels[(size_t) g]->setBounds (labelArea);
        groupLabels[(size_t) g]->setVisible (named);

        const int n = (int) group.controls.size();
        const int perRow = juce::jmin (n, maxPerRow);
        const int cellW = juce::jmin (130, block.getWidth() / juce::jmax (1, perRow));
        for (int r = 0; r < rowsPerGroup[(size_t) g]; ++r)
        {
            auto row = block.removeFromTop (rowH);
            const int inRow = juce::jmin (perRow, n - r * perRow);
            row = row.withSizeKeepingCentre (cellW * inRow, row.getHeight());
            for (int k = 0; k < inRow; ++k)
                group.controls[(size_t) (r * perRow + k)]->setBounds (row.removeFromLeft (cellW).reduced (3));
        }
    }

    if (colGroups > 0)
    {
        auto cols = area;
        const int colW = cols.getWidth() / colGroups;
        for (int g = firstColumnGroup; g < (int) groups.size(); ++g)
        {
            auto& group = groups[(size_t) g];
            auto col = cols.removeFromLeft (colW).reduced (3, 0);
            groupLabels[(size_t) g]->setBounds (col.removeFromTop (18));
            const int n = (int) group.controls.size();
            const int cellH = juce::jmin (92, col.getHeight() / juce::jmax (1, n));
            for (auto* c : group.controls)
                c->setBounds (col.removeFromTop (cellH).reduced (1));
        }
    }
}

void GenericPanel::setGenericControlsVisible (bool visible)
{
    for (auto& c : owned)
        c->setVisible (visible);
    for (auto& l : groupLabels)
        l->setVisible (visible && l->getText().isNotEmpty());
    if (screen != nullptr)
        screen->setVisible (visible);
    if (meter != nullptr)
        meter->setVisible (visible);
}

// ---- PitchPanel (12-Note Interactive Scale Strip + Relative Key) --------------------

PitchPanel::PitchPanel (TTMixProcessor& p, int index) : GenericPanel (p, index)
{
    static const char* noteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int i = 0; i < 12; ++i)
    {
        auto& b = noteBtns[(size_t) i];
        b.setButtonText (noteNames[i]);
        b.setWantsKeyboardFocus (false);
        b.setTooltip (utf8 ("Click \xc4\x91\xe1\xbb\x83 \xc4\x91\xe1\xbb\x95i: Xanh = Ch\xe1\xbb\x8dn | V\xc3\xa0ng = B\xe1\xbb\x8f qua | T\xe1\xbb\x91i = Xo\xc3\xa1 n\xe1\xbb\x91t"));
        b.onClick = [this, i] {
            noteStates[(size_t) i] = noteStates[(size_t) i] == 1 ? 2 : (noteStates[(size_t) i] == 2 ? 0 : 1);
            pushNoteStatesToDsp();
            updateNoteButtons();
        };
        addAndMakeVisible (b);
    }

    relKeyBtn.setWantsKeyboardFocus (false);
    relKeyBtn.setColour (juce::TextButton::textColourOffId, colours::brass);
    relKeyBtn.setTooltip (utf8 ("Chuy\xe1\xbb\x83n nhanh sang \xc3\xa2m giai song song (Relative Key)"));
    relKeyBtn.onClick = [this] {
        auto& apvts = processor.getApvts();
        const int curK = apvts.getRawParameterValue ("tune_key") != nullptr ? (int) std::lround (apvts.getRawParameterValue ("tune_key")->load()) : 0;
        const int curS = apvts.getRawParameterValue ("tune_scale") != nullptr ? (int) std::lround (apvts.getRawParameterValue ("tune_scale")->load()) : 0;
        int rk = 0, rs = 0;
        if (dsp::relativeKeyScale (curK, curS, rk, rs))
        {
            if (auto* pK = apvts.getParameter ("tune_key")) pK->setValueNotifyingHost (pK->convertTo0to1 ((float) rk));
            if (auto* pS = apvts.getParameter ("tune_scale")) pS->setValueNotifyingHost (pS->convertTo0to1 ((float) rs));
            syncFromScaleIfNeeded();
        }
    };
    addAndMakeVisible (relKeyBtn);
    syncFromScaleIfNeeded();
}

void PitchPanel::syncFromScaleIfNeeded()
{
    auto& apvts = processor.getApvts();
    const int k = apvts.getRawParameterValue ("tune_key") != nullptr ? (int) std::lround (apvts.getRawParameterValue ("tune_key")->load()) : 0;
    const int sc = apvts.getRawParameterValue ("tune_scale") != nullptr ? (int) std::lround (apvts.getRawParameterValue ("tune_scale")->load()) : 0;
    if (k == lastKey && sc == lastScale)
        return;
    lastKey = k;
    lastScale = sc;

    const int mask = dsp::scaleMask (sc);
    for (int i = 0; i < 12; ++i)
        noteStates[(size_t) i] = dsp::noteInScale (i, k, mask) ? 1 : 0;

    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    int rk = 0, rs = 0;
    if (dsp::relativeKeyScale (k, sc, rk, rs))
    {
        relKeyBtn.setVisible (true);
        relKeyBtn.setButtonText (utf8 ("\xe2\x86\x94 ") + juce::String (names[rk]) + (rs == 1 ? " Maj" : " Min"));
    }
    else
    {
        relKeyBtn.setVisible (false);
    }
    updateNoteButtons();
}

void PitchPanel::pushNoteStatesToDsp()
{
    float data[12] {};
    for (int i = 0; i < 12; ++i)
        data[i] = (float) noteStates[(size_t) i];
    if (auto* d = processor.getModuleDsp (moduleIndex))
        d->setExtraData (data, 12);
}

void PitchPanel::updateNoteButtons()
{
    for (int i = 0; i < 12; ++i)
    {
        const int st = noteStates[(size_t) i];
        auto& b = noteBtns[(size_t) i];
        b.setColour (juce::TextButton::buttonColourId,
                     st == 1 ? juce::Colour (0xff143347) : (st == 2 ? colours::warn.withAlpha (0.24f) : juce::Colour (0xff090d11)));
        b.setColour (juce::TextButton::textColourOffId,
                     st == 1 ? colours::accent : (st == 2 ? colours::warn : juce::Colour (0xff475a6b)));
    }
}

void PitchPanel::refresh()
{
    GenericPanel::refresh();
    syncFromScaleIfNeeded();
}

void PitchPanel::paint (juce::Graphics& g)
{
    GenericPanel::paint (g);
}

void PitchPanel::layoutExtra (juce::Rectangle<int> area)
{
    auto top = area.removeFromTop (20);
    if (relKeyBtn.isVisible())
        relKeyBtn.setBounds (top.removeFromRight (74).reduced (1));
    area.removeFromTop (4);
    const int bw = area.getWidth() / 12;
    for (int i = 0; i < 12; ++i)
        noteBtns[(size_t) i].setBounds (area.removeFromLeft (bw).reduced (1, 0));
}

// ---- CompPanel (R-Vox 3-Slider Easy Mode + Detail Mode) -----------------------------

CompPanel::CompPanel (TTMixProcessor& p, int index) : GenericPanel (p, index)
{
    auto& state = p.getApvts();
    rvoxModeBtn.setButtonText (utf8 ("1 N\xc3\x9aM (R-VOX)"));
    rvoxModeBtn.setClickingTogglesState (true);
    rvoxModeBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff133447));
    rvoxModeBtn.setColour (juce::TextButton::textColourOnId, colours::accent);
    rvoxModeBtn.setWantsKeyboardFocus (false);
    rvoxModeBtn.onClick = [this] {
        if (auto* param = processor.getApvts().getParameter ("comp_rvox"))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (rvoxModeBtn.getToggleState() ? 1.0f : 0.0f);
            param->endChangeGesture();
        }
        syncRvoxLayout();
    };
    addAndMakeVisible (rvoxModeBtn);

    auto initV = [this] (juce::Slider& s, juce::Label& l, const juce::String& name, juce::Colour accentCol) {
        s.setSliderStyle (juce::Slider::LinearVertical);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 18);
        s.setColour (juce::Slider::trackColourId, accentCol);
        s.setColour (juce::Slider::thumbColourId, accentCol);
        addChildComponent (s);
        l.setText (name, juce::dontSendNotification);
        l.setJustificationType (juce::Justification::centred);
        l.setFont (hudFont (10.5f, true));
        l.setColour (juce::Label::textColourId, accentCol);
        addChildComponent (l);
    };
    initV (rvGate, rvGateLbl, utf8 ("GATE (M\xe1\xbb\x80M)"), juce::Colour (0xff14b8a6));
    initV (rvComp, rvCompLbl, "COMP (AUTO)", colours::warn);
    initV (rvCeil, rvCeilLbl, utf8 ("TR\xe1\xba\xa6N RA / GAIN"), colours::accent);

    rvGateAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, "comp_rvox_gate", rvGate);
    rvCompAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, ids::compThreshold, rvComp);
    rvCeilAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, ids::compMakeup, rvCeil);
    syncRvoxLayout();
}

void CompPanel::syncRvoxLayout()
{
    const bool on = processor.getApvts().getRawParameterValue ("comp_rvox") != nullptr
                    && processor.getApvts().getRawParameterValue ("comp_rvox")->load() > 0.5f;
    rvoxActive = on;
    rvoxModeBtn.setToggleState (on, juce::dontSendNotification);
    setGenericControlsVisible (! on);
    for (auto* c : std::initializer_list<juce::Component*> { &rvGate, &rvComp, &rvCeil, &rvGateLbl, &rvCompLbl, &rvCeilLbl })
        c->setVisible (on);
    repaint();
}

void CompPanel::refresh()
{
    GenericPanel::refresh();
    const bool on = processor.getApvts().getRawParameterValue ("comp_rvox") != nullptr
                    && processor.getApvts().getRawParameterValue ("comp_rvox")->load() > 0.5f;
    if (on != rvoxActive)
        syncRvoxLayout();
}

void CompPanel::paint (juce::Graphics& g)
{
    GenericPanel::paint (g);
    if (rvoxActive && ! rvoxArea.isEmpty())
    {
        const int cw = rvoxArea.getWidth() / 3;
        for (int i = 0; i < 3; ++i)
        {
            const auto card = juce::Rectangle<float> ((float) (rvoxArea.getX() + i * cw), (float) rvoxArea.getY(),
                                                      (float) cw, (float) rvoxArea.getHeight()).reduced (10.0f, 4.0f);
            g.setColour (juce::Colour (0xff0a1016));
            g.fillRoundedRectangle (card, 8.0f);
            g.setColour (i == 1 ? colours::accent.withAlpha (0.75f) : colours::grid);
            g.drawRoundedRectangle (card, 8.0f, 1.0f);
        }
    }
}

void CompPanel::resized()
{
    GenericPanel::resized();
    rvoxModeBtn.setBounds (getWidth() - 318, 11, 102, 22);
    rvoxArea = getLocalBounds().reduced (28, 16).withTrimmedTop (36);
    const int cw = rvoxArea.getWidth() / 3;
    auto placeCol = [&] (juce::Slider& s, juce::Label& l, int i) {
        auto col = juce::Rectangle<int> (rvoxArea.getX() + i * cw, rvoxArea.getY(), cw, rvoxArea.getHeight()).reduced (18, 12);
        l.setBounds (col.removeFromTop (20));
        col.removeFromTop (6);
        s.setBounds (col);
    };
    placeCol (rvGate, rvGateLbl, 0);
    placeCol (rvComp, rvCompLbl, 1);
    placeCol (rvCeil, rvCeilLbl, 2);
}

std::unique_ptr<ModulePanel> createPanel (TTMixProcessor& p, int index)
{
    if (! juce::isPositiveAndBelow (index, numModules()))
        return {};
    const juce::String key (modules()[(size_t) index].key);
    if (key == "eq")
        return std::make_unique<EqPanel> (p);
    if (key == "refmatch")
        return std::make_unique<RefMatchPanel> (p, index);
    if (key == "tune")
        return std::make_unique<PitchPanel> (p, index);
    if (key == "comp")
        return std::make_unique<CompPanel> (p, index);
    return std::make_unique<GenericPanel> (p, index);
}

// ---- ModuleSlot ---------------------------------------------------------------------

ModuleSlot::ModuleSlot (APVTS& state, int index)
    : moduleIndex (index), power (state, modules()[(size_t) index].onId, juce::String())
{
    addChildComponent (power);   // state-backed attachment; drawn as compact LED dot
    remove.onClick = [this] { if (onRemove) onRemove (moduleIndex); };
    addChildComponent (remove);  // accessible via right-click menu
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void ModuleSlot::setSelected (bool s)
{
    if (selected != s)
    {
        selected = s;
        repaint();
    }
}

void ModuleSlot::setWarning (const juce::String& text)
{
    if (warning != text)
    {
        warning = text;
        setTooltip (text);
        repaint();
    }
}

void ModuleSlot::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (0.5f, 1.0f);
    const bool on = power.getButton().getToggleState();

    // v5.1 Minimal-Pro compact module pill
    g.setColour (selected || dragOver ? juce::Colour (0xff153143) : juce::Colour (0xff121b24));
    g.fillRoundedRectangle (area, 6.0f);

    if (warning.isNotEmpty())
    {
        g.setColour (colours::warn.withAlpha (0.85f));
        g.drawRoundedRectangle (area, 6.0f, 1.2f);
    }
    else
    {
        g.setColour (selected || dragOver ? colours::accent : juce::Colour (0xff243444));
        g.drawRoundedRectangle (area, 6.0f, selected ? 1.2f : 1.0f);
    }

    // Glowing status LED dot on left (click to toggle ON/OFF)
    const auto dot = juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ area.getX() + 11.0f, area.getCentreY() });
    if (on)
    {
        g.setColour (colours::good.withAlpha (0.28f));
        g.fillEllipse (dot.expanded (2.5f));
        g.setColour (colours::good);
        g.fillEllipse (dot);
    }
    else
    {
        g.setColour (juce::Colour (0xff334556));
        g.fillEllipse (dot);
        g.setColour (juce::Colour (0xff485e72));
        g.drawEllipse (dot, 0.8f);
    }

    auto textArea = area.withTrimmedLeft (19.0f).withTrimmedRight (6.0f);
    g.setColour (selected ? juce::Colours::white : (on ? colours::text : colours::textDim));
    g.setFont (hudFont (10.5f, true));
    g.drawFittedText (moduleName (moduleIndex), textArea.toNearestInt(), juce::Justification::centredLeft, 1, 0.85f);
}

void ModuleSlot::resized()
{
    power.setBounds (0, 0, 0, 0);
    remove.setBounds (0, 0, 0, 0);
}

void ModuleSlot::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isRightButtonDown())
    {
        juce::PopupMenu m;
        const bool on = power.getButton().getToggleState();
        m.addItem (1, utf8 (on ? "T\xe1\xba\xaft module" : "B\xe1\xba\xadt module"));
        m.addItem (2, utf8 ("G\xe1\xbb\xa1 kh\xe1\xbb\x8fi chu\xe1\xbb\x97i"));
        m.showMenuAsync (juce::PopupMenu::Options(), [this] (int r) {
            if (r == 1)
            {
                power.getButton().triggerClick();
                repaint();
            }
            else if (r == 2 && onRemove)
            {
                onRemove (moduleIndex);
            }
        });
        return;
    }
    if (e.x <= 20)
    {
        power.getButton().triggerClick();
        repaint();
        return;
    }
    if (onSelect)
        onSelect (moduleIndex);
}

void ModuleSlot::mouseDrag (const juce::MouseEvent& e)
{
    if (e.getDistanceFromDragStart() < 6)
        return;

    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
        if (! container->isDragAndDropActive())
            container->startDragging (juce::var (moduleIndex), this);
}

bool ModuleSlot::isInterestedInDragSource (const SourceDetails& details)
{
    return details.description.isInt() && (int) details.description != moduleIndex;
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
    if (onMove)
        onMove ((int) details.description, moduleIndex);
}

// ---- ModuleStrip --------------------------------------------------------------------

void ModuleStrip::Content::paint (juce::Graphics&)
{
    // Compact v5.1 pill row — no legacy dashed chevron clutter
}

ModuleStrip::ModuleStrip (TTMixProcessor& p) : processor (p)
{
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollBarThickness (4);
    addAndMakeVisible (viewport);

    addButton.setButtonText ("+ MODULE");
    addButton.setWantsKeyboardFocus (false);
    addButton.setTooltip (utf8 ("Th\xc3\xaam module v\xc3\xa0o chu\xe1\xbb\x97i"));
    addButton.onClick = [this] { showAddMenu(); };
    addAndMakeVisible (addButton);

    allOffButton.setWantsKeyboardFocus (false);
    allOffButton.setTooltip (utf8 ("B\xe1\xba\xad" "t / t\xe1\xba\xaft to\xc3\xa0n b\xe1\xbb\x99 FX c\xe1\xbb\xa7" "a c\xc3\xa1" "c module trong chu\xe1\xbb\x97i"));
    allOffButton.onClick = [this] {
        const auto chain = processor.getChain();
        if (chain.empty())
            return;
        auto& apvts = processor.getApvts();
        const auto& reg = dsp::moduleRegistry();
        bool anyOn = false;
        for (int idx : chain)
            if (juce::isPositiveAndBelow (idx, (int) reg.size()) && reg[(size_t) idx].onId != nullptr)
                if (auto* raw = apvts.getRawParameterValue (reg[(size_t) idx].onId))
                    if (raw->load() > 0.5f)
                        anyOn = true;

        const float target = anyOn ? 0.0f : 1.0f;
        processor.getUndoManager().beginNewTransaction();
        for (int idx : chain)
            if (juce::isPositiveAndBelow (idx, (int) reg.size()) && reg[(size_t) idx].onId != nullptr)
                if (auto* pOn = apvts.getParameter (reg[(size_t) idx].onId))
                    pOn->setValueNotifyingHost (target);
        updateAllToggleButton();
    };
    addAndMakeVisible (allOffButton);

    mixLabel.setText ("MIX", juce::dontSendNotification);
    mixLabel.setFont (hudFont (9.5f, true));
    mixLabel.setColour (juce::Label::textColourId, colours::textDim);
    mixLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (mixLabel);

    mixSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    mixSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 34, 18);
    mixSlider.setRange (0.0, 100.0, 1.0);
    mixSlider.setValue ((double) juce::roundToInt (processor.getChainMix() * 100.0f), juce::dontSendNotification);
    mixSlider.setTextValueSuffix ("%");
    mixSlider.setWantsKeyboardFocus (false);
    mixSlider.setTooltip (utf8 ("Tr\xe1\xbb\x99n song song to\xc3\xa0n chu\xe1\xbb\x97i (0% = g\xe1\xbb\x91" "c, 100% = full FX)"));
    mixSlider.onValueChange = [this] {
        processor.setChainMix ((float) mixSlider.getValue() / 100.0f);
    };
    addAndMakeVisible (mixSlider);

    sortButton.setClickingTogglesState (false);
    sortButton.setWantsKeyboardFocus (false);
    sortButton.onClick = [this] { toggleSortMode(); };
    addChildComponent (sortButton); // kept accessible via + MODULE menu
    cancelSortButton.setButtonText (juce::String::fromUTF8 ("H\xe1\xbb\xa7y"));
    cancelSortButton.onClick = [this] { cancelSortMode(); };
    addChildComponent (cancelSortButton);
    addChildComponent (sortHint);
    updateSortButtons();
    rebuild();
}

void ModuleStrip::select (int index)
{
    selected = index;
    for (auto& s : slots)
        s->setSelected (s->getModuleIndex() == index);
}

void ModuleStrip::refreshChain()
{
    updateAllToggleButton();
    if (processor.getChainVersion() != shownVersion)
        rebuild();

    for (auto& s : slots)
        s->repaint();
}

void ModuleStrip::updateAllToggleButton()
{
    const auto chain = processor.getChain();
    auto& apvts = processor.getApvts();
    const auto& reg = dsp::moduleRegistry();
    bool anyOn = false;
    for (int idx : chain)
        if (juce::isPositiveAndBelow (idx, (int) reg.size()) && reg[(size_t) idx].onId != nullptr)
            if (auto* raw = apvts.getRawParameterValue (reg[(size_t) idx].onId))
                if (raw->load() > 0.5f)
                    anyOn = true;

    const juce::String want = anyOn ? utf8 ("T\xe1\xba\xaeT H\xe1\xba\xbeT") : utf8 ("B\xe1\xba\xacT H\xe1\xba\xbeT");
    if (allOffButton.getButtonText() != want)
        allOffButton.setButtonText (want);
    allOffButton.setColour (juce::TextButton::buttonColourId, anyOn ? juce::Colour (0xff133447) : juce::Colour (0xff131e28));
    allOffButton.setColour (juce::TextButton::textColourOffId, anyOn ? colours::accent : colours::textDim);
    const double curMix = (double) juce::roundToInt (processor.getChainMix() * 100.0f);
    if (std::abs (mixSlider.getValue() - curMix) > 0.5)
        mixSlider.setValue (curMix, juce::dontSendNotification);
}

void ModuleStrip::rebuild()
{
    shownVersion = processor.getChainVersion();
    const auto chain = processor.getChain();
    slots.clear();

    for (int index : chain)
    {
        auto slot = std::make_unique<ModuleSlot> (processor.getApvts(), index);
        slot->onSelect = [this] (int m) { if (onSelect) onSelect (m); };
        slot->onMove = [this] (int moving, int target)
        {
            auto c = processor.getChain();
            auto from = std::find (c.begin(), c.end(), moving);
            if (from == c.end())
                return;
            const int fromPos = (int) (from - c.begin());
            const int toPos = (int) (std::find (c.begin(), c.end(), target) - c.begin());
            c.erase (from);
            c.insert (c.begin() + juce::jmin (toPos, (int) c.size()), moving);
            juce::ignoreUnused (fromPos);
            processor.getUndoManager().beginNewTransaction();
            processor.setChain (c);
        };
        slot->onRemove = [this] (int m)
        {
            auto c = processor.getChain();
            c.erase (std::remove (c.begin(), c.end(), m), c.end());
            processor.getUndoManager().beginNewTransaction();
            processor.setChain (c);
            if (onSelect)
                onSelect (c.empty() ? -1 : c.front());
        };
        slot->setSelected (index == selected);
        content.addAndMakeVisible (*slot);
        slots.push_back (std::move (slot));
    }

    // Guidance: mark clear order mistakes and offer the standard order.
    std::vector<std::string> keys;
    for (int index : chain)
        keys.push_back (modules()[(size_t) index].key);
    const auto warnings = dsp::rules::checkChain (keys);
    for (auto& s : slots)
    {
        juce::String text;
        for (const auto& w : warnings)
            if (w.key == modules()[(size_t) s->getModuleIndex()].key)
                text << (text.isEmpty() ? "" : "\n") << juce::String::fromUTF8 (w.message.c_str());
        s->setWarning (text);
    }
    hasOrderWarning = ! warnings.empty();
    updateSortButtons();

    resized();
    content.repaint();
}

void ModuleStrip::toggleSortMode()
{
    if (sorting)
    {
        // Second press: keep the order as it is now and leave the mode.
        sorting = false;
        processor.getUndoManager().beginNewTransaction();
        updateSortButtons();
        resized();
        repaint();
        return;
    }

    sorting = true;
    chainBeforeSort = processor.getChain();
    std::vector<std::string> keys;
    for (int index : chainBeforeSort)
        keys.push_back (modules()[(size_t) index].key);
    TTMixProcessor::Chain sorted;
    for (const auto& k : dsp::rules::standardOrder (keys))
        sorted.push_back (moduleIndex (k.c_str()));

    processor.getUndoManager().beginNewTransaction();
    if (sorted != chainBeforeSort)
        processor.setChain (sorted);
    updateSortButtons();
    resized();
    repaint();
}

void ModuleStrip::cancelSortMode()
{
    if (! sorting)
        return;
    sorting = false;
    if (processor.getChain() != chainBeforeSort)
        processor.setChain (chainBeforeSort);
    processor.getUndoManager().beginNewTransaction();
    updateSortButtons();
    resized();
    repaint();
}

void ModuleStrip::updateSortButtons()
{
    sortButton.setButtonText (juce::String::fromUTF8 (sorting ? "L\xc6\xb0u th\xe1\xbb\xa9 t\xe1\xbb\xb1" : "S\xe1\xba\xafp x\xe1\xba\xbfp"));
    sortButton.setTooltip (juce::String::fromUTF8 (sorting
        ? "L\xc6\xb0u th\xe1\xbb\xa9 t\xe1\xbb\xb1 hi\xe1\xbb\x87n t\xe1\xba\xa1i v\xc3\xa0 tho\xc3\xa1t ch\xe1\xba\xbf \xc4\x91\xe1\xbb\x99 s\xe1\xba\xafp x\xe1\xba\xbfp"
        : "V\xc3\xa0o ch\xe1\xba\xbf \xc4\x91\xe1\xbb\x99 s\xe1\xba\xafp x\xe1\xba\xbfp: x\xe1\xba\xbfp chu\xe1\xbb\x97i theo th\xe1\xbb\xa9 t\xe1\xbb\xb1 chu\xe1\xba\xa9n (s\xe1\xbb\xad" "a l\xe1\xbb\x97i, cao \xc4\x91\xe1\xbb\x99, EQ, n\xc3\xa9n, m\xc3\xa0u ti\xe1\xba\xbfng, kh\xc3\xb4ng gian, b\xe1\xba\xa3o v\xe1\xbb\x87 cu\xe1\xbb\x91i), r\xe1\xbb\x93i k\xc3\xa9o \xc4\x91\xe1\xbb\x83 ch\xe1\xbb\x89nh th\xc3\xaam. B\xe1\xba\xa5m l\xe1\xba\xa7n n\xe1\xbb\xaf" "a \xc4\x91\xe1\xbb\x83 l\xc6\xb0u."));
    // Lit while sorting, or when the current order has a clear mistake.
    sortButton.setToggleState (sorting || hasOrderWarning, juce::dontSendNotification);
    cancelSortButton.setVisible (sorting);
    sortHint.setVisible (sorting);
    allOffButton.setVisible (! sorting);
}

void ModuleStrip::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff0a1016));
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (r, 8.0f, 1.0f);

    // Subtle divider between module pills and right controls (+ MODULE | BAT HET | MIX)
    const int divX = addButton.getX() - 6;
    if (divX > 20)
    {
        g.setColour (colours::outline);
        g.drawVerticalLine (divX, r.getY() + 6.0f, r.getBottom() - 6.0f);
    }
}

void ModuleStrip::showAddMenu()
{
    const auto chain = processor.getChain();
    juce::PopupMenu menu;

    // Dedicated FX VOCAL submenu inside + MODULE (Harmony, Formant, Telephone, Throw, Doubler, Chorus, Vocoder).
    static const char* vocalFxKeys[] = { "harmony", "formant", "tele", "throw", "doubler", "chorus", "vocoder" };
    juce::PopupMenu vocalFxMenu;
    for (const char* k : vocalFxKeys)
    {
        const int idx = dsp::moduleIndexForKey (k);
        if (idx >= 0)
        {
            const bool used = std::find (chain.begin(), chain.end(), idx) != chain.end();
            vocalFxMenu.addItem (idx + 1, utf8 (modules()[(size_t) idx].name), ! used, used);
        }
    }
    menu.addSubMenu ("FX Vocal", vocalFxMenu);
    menu.addSeparator();

    std::map<int, juce::PopupMenu> byCategory;
    for (int i = 0; i < numModules(); ++i)
    {
        const auto& m = modules()[(size_t) i];
        const bool used = std::find (chain.begin(), chain.end(), i) != chain.end();
        byCategory[(int) m.category].addItem (i + 1, utf8 (m.name), ! used, used);
    }
    for (auto& [cat, sub] : byCategory)
        menu.addSubMenu (categoryName ((dsp::Category) cat), sub);

    juce::Component::SafePointer<ModuleStrip> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addButton), [safe] (int result)
    {
        if (safe == nullptr || result <= 0)
            return;
        auto c = safe->processor.getChain();
        const int index = result - 1;
        if (std::find (c.begin(), c.end(), index) != c.end())
            return;
        // Insert at its standard place: before the first module that belongs after it.
        const int rank = dsp::rules::stageRank (modules()[(size_t) index].key);
        auto pos = std::find_if (c.begin(), c.end(), [rank] (int m)
                                 { return dsp::rules::stageRank (modules()[(size_t) m].key) > rank; });
        c.insert (pos, index);
        safe->processor.getUndoManager().beginNewTransaction();
        safe->processor.setChain (c);
        if (safe->onSelect)
            safe->onSelect (index);
    });
}

void ModuleStrip::resized()
{
    auto bounds = getLocalBounds().reduced (6, 5);

    // Right controls in one clean line: + MODULE | BAT HET | MIX [===] 100%
    mixSlider.setBounds (bounds.removeFromRight (96));
    mixLabel.setBounds (bounds.removeFromRight (24));
    bounds.removeFromRight (4);
    allOffButton.setBounds (bounds.removeFromRight (64).reduced (0, 1));
    bounds.removeFromRight (4);
    addButton.setBounds (bounds.removeFromRight (74).reduced (0, 1));
    bounds.removeFromRight (10);

    viewport.setBounds (bounds);
    const int h = bounds.getHeight();
    const int pillH = juce::jmin (26, h - 2);
    const int pillY = (h - pillH) / 2;
    const auto font = hudFont (10.5f, true);
    int x = 0;
    for (auto& s : slots)
    {
        const int textW = (int) std::ceil (font.getStringWidthFloat (moduleName (s->getModuleIndex())));
        const int w = juce::jlimit (54, 146, textW + 28);
        s->setBounds (x, pillY, w, pillH);
        x += w + 5;
    }
    content.setSize (juce::jmax (viewport.getWidth(), x + 4), h);
}
} // namespace ttmix::ui
