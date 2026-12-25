#include "GuidePanels.h"

namespace ttmix::ui
{
namespace
{
juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

constexpr float minHz = 20.0f, maxHz = 20000.0f;
constexpr float floorDb = -90.0f, topDb = -10.0f;

void setParam (juce::AudioProcessorValueTreeState& state, const juce::String& id, float value)
{
    if (auto* p = state.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}
} // namespace

// ---- InputLight ---------------------------------------------------------------------

InputLight::InputLight()
{
    setTooltip (utf8 ("M\xe1\xbb\xa9" "c t\xc3\xadn hi\xe1\xbb\x87u v\xc3\xa0o chu\xe1\xbb\x97i (sau n\xc3\xbam Input). Xanh l\xc3\xa0 t\xe1\xbb\x91t: \xc4\x91\xe1\xbb\x89nh kho\xe1\xba\xa3ng -18 \xc4\x91\xe1\xba\xbfn -6 dB."));
}

void InputLight::update (float linearPeak)
{
    history[pos] = linearPeak;
    pos = (pos + 1) % history.size();
    float peak = 0.0f;
    for (float v : history)
        peak = juce::jmax (peak, v);
    const auto next = dsp::rules::judgeInput (juce::Decibels::gainToDecibels (peak, -100.0f));
    if (next != state)
    {
        state = next;
        repaint();
    }
}

void InputLight::paint (juce::Graphics& g)
{
    using S = dsp::rules::InputState;
    juce::Colour c = colours::textDim;
    const char* text = "M\xe1\xbb\xa9" "c v\xc3\xa0o: ch\xc6\xb0" "a c\xc3\xb3 t\xc3\xadn hi\xe1\xbb\x87u";
    switch (state)
    {
        case S::Silent: break;
        case S::TooLow: c = colours::warn; text = "M\xe1\xbb\xa9" "c v\xc3\xa0o nh\xe1\xbb\x8f: t\xc4\x83ng Input"; break;
        case S::Good: c = juce::Colour (0xff3dff8a); text = "M\xe1\xbb\xa9" "c v\xc3\xa0o t\xe1\xbb\x91t"; break;
        case S::Hot: c = colours::warn; text = "M\xe1\xbb\xa9" "c v\xc3\xa0o h\xc6\xa1i to: gi\xe1\xba\xa3m Input"; break;
        case S::Clipping: c = colours::hot; text = "M\xe1\xbb\xa9" "c v\xc3\xa0o qu\xc3\xa1 to: gi\xe1\xba\xa3m Input"; break;
    }

    auto area = getLocalBounds().toFloat();
    const auto led = area.removeFromLeft (16.0f).withSizeKeepingCentre (9.0f, 9.0f);
    g.setColour (c.withAlpha (0.3f));
    g.fillEllipse (led.expanded (3.0f));
    g.setColour (c);
    g.fillEllipse (led);
    g.setFont (hudFont (11.0f, state != S::Silent));
    g.setColour (state == S::Silent ? colours::textDim : colours::text);
    g.drawFittedText (utf8 (text), area.reduced (4.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
}

// ---- LevelMatchControl --------------------------------------------------------------

LevelMatchControl::LevelMatchControl (TTMixProcessor& p) : processor (p)
{
    button.setButtonText (utf8 ("C\xc3\x82N M\xe1\xbb\xa8" "C"));
    button.setClickingTogglesState (true);
    button.setToggleState (processor.getLevelMatch(), juce::dontSendNotification);
    button.setTooltip (utf8 ("Nghe tr\xc6\xb0\xe1\xbb\x9b" "c v\xc3\xa0 sau \xe1\xbb\x9f c\xc3\xb9ng \xc4\x91\xe1\xbb\x99 to, \xc4\x91\xe1\xbb\x83 kh\xc3\xb4ng b\xe1\xbb\x8b tai \xc4\x91\xc3\xa1nh l\xe1\xbb\xab" "a l\xc3\xa0 to h\xc6\xa1n th\xc3\xac hay h\xc6\xa1n. T\xe1\xba\xaft khi xu\xe1\xba\xa5t b\xc3\xa0i."));
    button.onClick = [this] { processor.setLevelMatch (button.getToggleState()); resized(); repaint(); };
    addAndMakeVisible (button);
}

void LevelMatchControl::refresh()
{
    const float db = processor.getLevelMatchDb();
    if (button.getToggleState() != processor.getLevelMatch())
        button.setToggleState (processor.getLevelMatch(), juce::dontSendNotification);
    if (std::abs (db - shownDb) > 0.05f)
    {
        shownDb = db;
        repaint();
    }
}

void LevelMatchControl::resized()
{
    button.setBounds (button.getToggleState() ? getLocalBounds().withTrimmedRight (50) : getLocalBounds());
}

void LevelMatchControl::paint (juce::Graphics& g)
{
    if (! button.getToggleState())
        return;
    g.setColour (colours::accent);
    g.setFont (hudFont (10.0f, true));
    g.drawText ((shownDb >= 0.0f ? "+" : "") + juce::String (shownDb, 1) + "dB",
                getLocalBounds().removeFromRight (48), juce::Justification::centredRight);
}

// ---- FrequencyMap -------------------------------------------------------------------

FrequencyMap::FrequencyMap (TTMixProcessor& p) : processor (p)
{
    ring.assign ((size_t) fftSize, 0.0f);
    sideRing.assign ((size_t) fftSize, 0.0f);
    sideSlow.assign ((size_t) bins, 0.0f);
    window.resize ((size_t) fftSize);
    for (int i = 0; i < fftSize; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) fftSize);
    work.assign ((size_t) fftSize * 2, 0.0f);
    fast.assign ((size_t) bins, 0.0f);
    slow.assign ((size_t) bins, 0.0f);
    peakHold.assign ((size_t) bins, 0.0f);
    refMemory.assign ((size_t) bins, 0.0f);

    resetButton.setButtonText (utf8 ("XO\xc3\x81 \xc4\x90\xe1\xbb\x88NH"));
    resetButton.setTooltip (utf8 ("\xc4\x90\xe1\xba\xb7t l\xe1\xba\xa1i \xc4\x91\xe1\xbb\x89nh gi\xe1\xbb\xaf (Peak Hold) v\xc3\xa0 \xc4\x91o l\xe1\xba\xa1i"));
    resetButton.onClick = [this] {
        frames = 0; analysis = {}; vecAngleEnergy.fill (0.0f);
        std::fill (peakHold.begin(), peakHold.end(), 0.0f);
        repaint();
    };
    addAndMakeVisible (resetButton);

    scaleBtn.setButtonText ("52 BARK");
    scaleBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff133447));
    scaleBtn.setColour (juce::TextButton::textColourOffId, colours::accent);
    scaleBtn.onClick = [this] {
        scaleMode = (scaleMode + 1) % 3;
        scaleBtn.setButtonText (scaleMode == 0 ? "52 BARK" : (scaleMode == 1 ? "ERB" : "LOG FFT"));
        repaint();
    };
    addAndMakeVisible (scaleBtn);

    detectBtn.setButtonText ("PEAK");
    detectBtn.onClick = [this] {
        detectMode = (detectMode + 1) % 2;
        detectBtn.setButtonText (detectMode == 0 ? "PEAK" : "RMS");
        repaint();
    };
    addAndMakeVisible (detectBtn);

    weightBtn.setButtonText ("FLAT");
    weightBtn.onClick = [this] {
        weightMode = (weightMode + 1) % 3;
        weightBtn.setButtonText (weightMode == 0 ? "FLAT" : (weightMode == 1 ? "A-WT" : "C-WT"));
        repaint();
    };
    addAndMakeVisible (weightBtn);

    storeRefButton.setButtonText (utf8 ("L\xc6\xafU M\xe1\xba\xaaU"));
    storeRefButton.onClick = [this]
    {
        if (frames > 0)
        {
            refMemory = slow;
            hasRefMemory = true;
            repaint();
        }
    };
    addAndMakeVisible (storeRefButton);

    genreBox.addItemList (genreNames(), 1);
    genreBox.setTooltip (utf8 ("Th\xe1\xbb\x83 lo\xe1\xba\xa1i c\xe1\xbb\xa7" "a b\xc3\xa0i: master \xc4\x91\xc6\xb0\xe1\xbb\xa3" "c so v\xe1\xbb\x9bi \xc4\x91\xc6\xb0\xe1\xbb\x9dng c\xc3\xa2n b\xe1\xba\xb1ng c\xe1\xbb\xa7" "a b\xc3\xa0i ph\xc3\xa1t h\xc3\xa0nh c\xc3\xb9ng th\xe1\xbb\x83 lo\xe1\xba\xa1i"));
    genreAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.getApvts(), ids::genre, genreBox);
    addChildComponent (genreBox);
}

FrequencyMap::~FrequencyMap()
{
    processor.setSpectrumWanted (false);
}

void FrequencyMap::setActive (bool active)
{
    processor.setSpectrumWanted (active);
    if (active)
    {
        std::vector<float> discard (8192), discardSide (8192);
        while (processor.readSpectrumSamples (discard.data(), (int) discard.size(), discardSide.data()) > 0) {}
    }
}

void FrequencyMap::refresh()
{
    genreBox.setVisible (processor.getRole() == (int) Role::Master);

    float buffer[2048], side[2048];
    for (;;)
    {
        const int n = processor.readSpectrumSamples (buffer, 2048, side);
        if (n <= 0)
            break;
        for (int i = 0; i < n; ++i)
        {
            ring[(size_t) ringPos] = buffer[i];
            sideRing[(size_t) ringPos] = side[i];
            ringPos = (ringPos + 1) % fftSize;
            if (++newSamples >= fftSize / 4)
            {
                newSamples = 0;
                analyse();
            }
        }
    }
    repaint();
}

void FrequencyMap::analyse()
{
    const int role = processor.getRole(), instrument = processor.getInstrument(), genre = processor.getGenre();
    if (role != lastRole || instrument != lastInstrument || genre != lastGenre)
    {
        lastRole = role;
        lastInstrument = instrument;
        lastGenre = genre;
        frames = 0;
    }

    // About 2 s of averaging for the judgement; the drawn line reacts faster.
    const float a = frames < 50 ? 1.0f / (float) (frames + 1) : 0.01f;

    // Side spectrum first (work is reused), averaged the same way.
    for (int i = 0; i < fftSize; ++i)
        work[(size_t) i] = sideRing[(size_t) ((ringPos + i) % fftSize)] * window[(size_t) i];
    std::fill (work.begin() + fftSize, work.end(), 0.0f);
    fft.performFrequencyOnlyForwardTransform (work.data(), true);
    for (int k = 0; k < bins; ++k)
        sideSlow[(size_t) k] += a * (work[(size_t) k] * work[(size_t) k] - sideSlow[(size_t) k]);

    for (int i = 0; i < fftSize; ++i)
        work[(size_t) i] = ring[(size_t) ((ringPos + i) % fftSize)] * window[(size_t) i];
    std::fill (work.begin() + fftSize, work.end(), 0.0f);
    fft.performFrequencyOnlyForwardTransform (work.data(), true);
    for (int k = 0; k < bins; ++k)
    {
        const float p = work[(size_t) k] * work[(size_t) k];
        fast[(size_t) k] = frames == 0 ? p : 0.6f * fast[(size_t) k] + 0.4f * p;
        slow[(size_t) k] += a * (p - slow[(size_t) k]);
        peakHold[(size_t) k] = std::max (peakHold[(size_t) k] * 0.996f, p);
    }
    ++frames;

    // PAZ Position Vectorscope: compute L-C-R angular distribution + Anti-Phase energy % + Stereo Width %.
    {
        double lr = 0.0, ll = 0.0, rr = 0.0, antiE = 0.0, totE = 0.0, midE = 0.0, sideE = 0.0;
        std::array<float, 32> curAngle {};
        for (int i = 0; i < fftSize; i += 4)
        {
            const float m = ring[(size_t) ((ringPos + i) % fftSize)];
            const float s = sideRing[(size_t) ((ringPos + i) % fftSize)];
            const float l = m + s, r = m - s;
            const double p = (double) l * r;
            const double e = (double) l * l + (double) r * r;
            lr += p; ll += (double) l * l; rr += (double) r * r;
            midE += (double) m * m; sideE += (double) s * s;
            totE += e;
            if (p < 0.0) antiE += e;
            if (e > 1.0e-7)
            {
                const float ang = std::atan2 (std::abs (m), s); // 0..pi
                const int bin = std::clamp ((int) (ang / juce::MathConstants<float>::pi * 31.99f), 0, 31);
                curAngle[(size_t) bin] += (float) std::sqrt (e);
            }
        }
        liveCorr = ll * rr > 1.0e-12 ? (float) (lr / std::sqrt (ll * rr)) : 1.0f;
        liveAntiPct = totE > 1.0e-12 ? (float) (100.0 * antiE / totE) : 0.0f;
        liveWidthPct = (midE + sideE) > 1.0e-12 ? (float) std::clamp (200.0 * std::sqrt (sideE / (midE + sideE)), 0.0, 200.0) : 0.0f;
        float maxA = 1.0e-5f;
        for (float v : curAngle) maxA = std::max (maxA, v);
        for (size_t b = 0; b < 32; ++b)
            vecAngleEnergy[b] = 0.72f * vecAngleEnergy[b] + 0.28f * (curAngle[b] / maxA);
    }

    analysis = frames >= 20 ? dsp::rules::analyseZones (slow.data(), bins, processor.getSampleRateForUi(), fftSize, role, instrument, genre)
                            : dsp::rules::ZoneAnalysis {};

    // Mono safety on buses and the master (big systems sum subs, and often everything, to mono).
    stereo = dsp::rules::StereoIssue::None;
    if (analysis.valid && role >= (int) Role::Bus)
    {
        const double binHz = processor.getSampleRateForUi() / fftSize;
        double lowMid = 0, lowSide = 0, allMid = 0, allSide = 0;
        for (int k = 1; k < bins; ++k)
        {
            allMid += slow[(size_t) k];
            allSide += sideSlow[(size_t) k];
            if (k * binHz < 120.0)
            {
                lowMid += slow[(size_t) k];
                lowSide += sideSlow[(size_t) k];
            }
        }
        auto ratio = [] (double s, double m) { return (float) (10.0 * std::log10 ((s + 1.0e-20) / (m + 1.0e-20))); };
        if (lowMid > allMid * 1.0e-4) // only judge lows that are really there
            stereo = dsp::rules::judgeStereo (ratio (lowSide, lowMid), ratio (allSide, allMid));
        else
            stereo = dsp::rules::judgeStereo (-100.0f, ratio (allSide, allMid));
    }
}

juce::Rectangle<float> FrequencyMap::plotArea() const
{
    auto r = getLocalBounds().toFloat().reduced (18.0f, 12.0f).withTrimmedTop (30.0f).withTrimmedBottom (40.0f);
    if (r.getWidth() > 540.0f)
        r.removeFromRight (214.0f); // reserve right column for PAZ Position Vectorscope
    return r;
}

float FrequencyMap::xForFreq (float hz) const
{
    const auto r = plotArea();
    return r.getX() + r.getWidth() * std::log (hz / minHz) / std::log (maxHz / minHz);
}

int FrequencyMap::zoneAt (juce::Point<float> p) const
{
    if (! plotArea().contains (p))
        return -1;
    const auto& z = dsp::rules::zones();
    for (int i = 0; i < dsp::rules::numZones; ++i)
        if (p.x >= xForFreq (z[(size_t) i].lo) && p.x < xForFreq (z[(size_t) i].hi))
            return i;
    return -1;
}

void FrequencyMap::resized()
{
    auto top = getLocalBounds().reduced (18, 12).removeFromTop (24);
    resetButton.setBounds (top.removeFromRight (72));
    top.removeFromRight (4);
    storeRefButton.setBounds (top.removeFromRight (68));
    top.removeFromRight (6);
    weightBtn.setBounds (top.removeFromRight (48));
    top.removeFromRight (4);
    detectBtn.setBounds (top.removeFromRight (46));
    top.removeFromRight (4);
    scaleBtn.setBounds (top.removeFromRight (68));
    top.removeFromRight (6);
    genreBox.setBounds (top.removeFromRight (150));
}

void FrequencyMap::mouseMove (const juce::MouseEvent& e)
{
    const int z = zoneAt (e.position);
    if (z != hoverZone)
    {
        hoverZone = z;
        const bool fixable = z >= 0 && analysis.valid && dsp::rules::zoneFixable (analysis.zone[(size_t) z].state, processor.getRole());
        setMouseCursor (fixable ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void FrequencyMap::mouseExit (const juce::MouseEvent&)
{
    hoverZone = -1;
    repaint();
}

void FrequencyMap::mouseUp (const juce::MouseEvent& e)
{
    const int z = zoneAt (e.position);
    if (z >= 0 && analysis.valid && dsp::rules::zoneFixable (analysis.zone[(size_t) z].state, processor.getRole()))
        applyFix (z);
}

void FrequencyMap::applyFix (int zone)
{
    auto& state = processor.getApvts();
    const int eq = moduleIndex ("eq");
    if (eq < 0)
        return;

    processor.getUndoManager().beginNewTransaction();

    auto chain = processor.getChain();
    if (std::find (chain.begin(), chain.end(), eq) == chain.end())
    {
        const int rank = dsp::rules::stageRank ("eq");
        auto pos = std::find_if (chain.begin(), chain.end(), [rank] (int m)
                                 { return dsp::rules::stageRank (modules()[(size_t) m].key) > rank; });
        chain.insert (pos, eq);
        processor.setChain (chain);
    }

    std::array<float, 8> freqs {}, gains {};
    for (int b = 0; b < 8; ++b)
    {
        freqs[(size_t) b] = state.getRawParameterValue (ids::eqBand (b, "freq"))->load();
        gains[(size_t) b] = state.getRawParameterValue (ids::eqBand (b, "gain"))->load();
    }
    const auto fix = dsp::rules::suggestEqFix (zone, analysis.zone[(size_t) zone].deviation, processor.getRole(), freqs, gains,
                                               processor.getInstrument());
    if (fix.band < 0)
        return;

    setParam (state, ids::eqOn, 1.0f);
    setParam (state, ids::eqBand (fix.band, "on"), 1.0f);
    setParam (state, ids::eqBand (fix.band, "freq"), fix.freq);
    setParam (state, ids::eqBand (fix.band, "gain"), fix.gainDb);
    setParam (state, ids::eqBand (fix.band, "q"), fix.q);

    frames = juce::jmin (frames, 25); // re-judge soon with the new EQ
    if (onOpenModule)
        onOpenModule (eq);
}

void FrequencyMap::paint (juce::Graphics& g)
{
    using namespace juce;
    using ZS = dsp::rules::ZoneState;
    auto bounds = getLocalBounds().toFloat();
    drawHudPanel (g, bounds, false, 14.0f);

    const auto roles = roleNames();
    const int role = jlimit (0, roles.size() - 1, processor.getRole());
    const int instrument = processor.getInstrument();
    const auto roleText = role == (int) Role::Instrument && instrument > 0 ? instrumentNames()[instrument] : roles[role];
    g.setColour (colours::accent);
    g.setFont (hudFont (13.0f, true));
    g.drawText (utf8 ("// B\xe1\xba\xa2N \xc4\x90\xe1\xbb\x92 T\xe1\xba\xa6N S\xe1\xbb\x90 \xc2\xb7 ") + roleText.toUpperCase(),
                bounds.reduced (18.0f, 12.0f).removeFromTop (24.0f), Justification::centredLeft);

    const auto r = plotArea();
    const auto& z = dsp::rules::zones();

    // Zones.
    for (int i = 0; i < dsp::rules::numZones; ++i)
    {
        const float x0 = xForFreq (z[(size_t) i].lo), x1 = xForFreq (z[(size_t) i].hi);
        const auto col = Rectangle<float> (x0, r.getY(), x1 - x0, r.getHeight());
        const auto& zr = analysis.zone[(size_t) i];
        Colour fill = colours::accent.withAlpha (0.05f);
        Colour ink = colours::textDim;
        if (analysis.valid)
        {
            if (zr.state == ZS::TooHigh) { fill = colours::hot.withAlpha (0.22f); ink = colours::hot; }
            else if (zr.state == ZS::High) { fill = colours::warn.withAlpha (0.18f); ink = colours::warn; }
            else if (zr.state == ZS::Low) { fill = colours::grid.withAlpha (0.5f); ink = colours::textDim; }
            else { fill = colours::accent.withAlpha (0.07f); ink = colours::accent; }
        }
        g.setColour (fill);
        g.fillRect (col.reduced (1.0f, 0.0f));
        if (i == hoverZone)
        {
            g.setColour (ink.withAlpha (0.8f));
            g.drawRect (col.reduced (1.0f, 0.0f), 1.2f);
        }

        g.setColour (ink);
        g.setFont (hudFont (11.5f, true));
        g.drawFittedText (utf8 (z[(size_t) i].name), col.withHeight (18.0f).translated (0.0f, 4.0f).toNearestInt(),
                          Justification::centred, 1, 0.7f);
        if (analysis.valid)
        {
            g.setFont (hudFont (10.5f));
            const float d = zr.deviation;
            String label = (d >= 0.0f ? "+" : "") + String (d, 0) + " dB";
            if (dsp::rules::zoneFixable (zr.state, role) && i == hoverZone)
                label = utf8 ("B\xe1\xba\xa5m \xc4\x91\xe1\xbb\x83 s\xe1\xbb\xad" "a");
            g.drawFittedText (label, col.withHeight (16.0f).translated (0.0f, 22.0f).toNearestInt(), Justification::centred, 1, 0.7f);
        }
    }

    // Frequency grid.
    g.setFont (hudFont (10.0f));
    for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const float x = xForFreq (hz);
        g.setColour (colours::grid);
        g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
        g.setColour (colours::textDim);
        g.drawText (hz >= 1000.0f ? String ((int) (hz / 1000.0f)) + "k" : String ((int) hz),
                    Rectangle<float> (x - 20.0f, r.getBottom() + 2.0f, 40.0f, 14.0f), Justification::centred);
    }

    // Spectrum with IEC 61672 A-Weighting / C-Weighting / Flat + Peak/RMS + 52 Bark / ERB / Log FFT.
    const double sr = processor.getSampleRateForUi();
    const double norm = 16.0 / (1.5 * (double) fftSize * (double) fftSize);
    auto weightDb = [this] (float hz) -> float {
        if (weightMode == 0) return 0.0f;
        const double f2 = (double) hz * hz;
        const double cNum = 12194.0 * 12194.0 * f2;
        const double cDen = (f2 + 20.6 * 20.6) * (f2 + 12194.0 * 12194.0);
        if (weightMode == 2)
            return (float) (20.0 * std::log10 (std::max (1.0e-9, cNum / cDen)) + 0.06);
        const double aNum = 12194.0 * 12194.0 * f2 * f2;
        const double aDen = (f2 + 20.6 * 20.6) * std::sqrt ((f2 + 107.7 * 107.7) * (f2 + 737.9 * 737.9)) * (f2 + 12194.0 * 12194.0);
        return (float) (20.0 * std::log10 (std::max (1.0e-9, aNum / aDen)) + 2.0);
    };
    auto yFor = [&] (float p, float hz)
    {
        const float db = 10.0f * std::log10 ((float) (p * norm * 0.5) + 1.0e-20f)
                         + 3.0f * std::log2 (hz / 1000.0f) + weightDb (hz);
        return jmap (jlimit (floorDb, topDb, db), floorDb, topDb, r.getBottom(), r.getY() + 40.0f);
    };
    if (frames > 0)
    {
        const auto& srcVec = (detectMode == 0) ? fast : slow;
        if (scaleMode == 0 || scaleMode == 1)
        {
            // PAZ 52 Critical Bands (Bark) or 40 ERB Psychoacoustic Bands + Peak Hold caps.
            const int numBands = (scaleMode == 0) ? 52 : 40;
            const float bw = r.getWidth() / (float) numBands;
            for (int b = 0; b < numBands; ++b)
            {
                float fLo = 25.0f, fHi = 20000.0f;
                if (scaleMode == 0)
                {
                    auto barkToHz = [] (float z) { return 600.0f * std::sinh (z / 6.0f); };
                    fLo = std::max (25.0f, barkToHz (24.0f * (float) b / (float) numBands));
                    fHi = std::min ((float) (sr * 0.48), std::max (fLo + 20.0f, barkToHz (24.0f * (float) (b + 1) / (float) numBands)));
                }
                else
                {
                    auto erbToHz = [] (float e) { return (std::pow (10.0f, e / 21.4f) - 1.0f) / 0.00437f; };
                    fLo = std::max (25.0f, erbToHz (41.0f * (float) b / (float) numBands));
                    fHi = std::min ((float) (sr * 0.48), std::max (fLo + 20.0f, erbToHz (41.0f * (float) (b + 1) / (float) numBands)));
                }
                const int k0 = std::clamp ((int) std::floor (fLo * fftSize / sr), 1, bins - 1);
                const int k1 = std::clamp ((int) std::ceil (fHi * fftSize / sr), k0, bins - 1);
                float pSum = 0.0f, pkMax = 0.0f;
                for (int k = k0; k <= k1; ++k)
                {
                    pSum += srcVec[(size_t) k];
                    pkMax = std::max (pkMax, peakHold[(size_t) k]);
                }
                const float fc = 0.5f * (fLo + fHi);
                const float y = yFor (pSum / (float) std::max (1, k1 - k0 + 1), fc);
                const float bx = r.getX() + (float) b * bw + 1.0f;
                const float barW = std::max (2.0f, bw - 2.0f);
                g.setColour (colours::accent.withAlpha (0.65f));
                g.fillRect (bx, y, barW, r.getBottom() - y);
                if (detectMode == 0)
                {
                    const float yPk = yFor (pkMax, fc);
                    g.setColour (colours::warn.withAlpha (0.78f));
                    g.fillRect (bx, yPk, barW, 2.0f);
                }
            }
        }
        else
        {
            Path area, line;
            bool started = false;
            float lastX = -1.0f;
            for (int k = 1; k < bins; ++k)
            {
                const float hz = (float) (k * sr / fftSize);
                if (hz < minHz || hz > maxHz)
                    continue;
                const float x = xForFreq (hz);
                if (x - lastX < 1.5f)
                    continue;
                lastX = x;
                const float ys = yFor (slow[(size_t) k], hz), yf = yFor (srcVec[(size_t) k], hz);
                if (! started)
                {
                    area.startNewSubPath (x, r.getBottom());
                    line.startNewSubPath (x, yf);
                    started = true;
                }
                area.lineTo (x, ys);
                line.lineTo (x, yf);
            }
            area.lineTo (lastX, r.getBottom());
            area.closeSubPath();
            g.setColour (colours::accent.withAlpha (0.16f));
            g.fillPath (area);
            strokeGlow (g, line, colours::accent, 1.4f, 0.2f);
        }

        // PAZ Memory Reference Overlay curve (gold).
        if (hasRefMemory)
        {
            Path refPath;
            bool st = false;
            float lx = -1.0f;
            for (int k = 1; k < bins; ++k)
            {
                const float hz = (float) (k * sr / fftSize);
                if (hz < minHz || hz > maxHz) continue;
                const float x = xForFreq (hz);
                if (x - lx < 2.0f) continue;
                lx = x;
                const float yr = yFor (refMemory[(size_t) k], hz);
                if (! st) { refPath.startNewSubPath (x, yr); st = true; }
                else refPath.lineTo (x, yr);
            }
            g.setColour (colours::brass.withAlpha (0.85f));
            g.strokePath (refPath, PathStrokeType (1.6f));
        }
    }

    // PAZ Position Vectorscope (L-C-R fan + Red Anti-Phase danger wings).
    auto fullPlot = getLocalBounds().toFloat().reduced (18.0f, 12.0f).withTrimmedTop (30.0f).withTrimmedBottom (40.0f);
    if (fullPlot.getWidth() > 540.0f)
    {
        auto vr = fullPlot.removeFromRight (202.0f);
        g.setColour (Colour (0xff070c11));
        g.fillRoundedRectangle (vr, 7.0f);
        g.setColour (colours::grid);
        g.drawRoundedRectangle (vr, 7.0f, 1.0f);

        const float cx = vr.getCentreX();
        const float cy = vr.getBottom() - 34.0f;
        const float rad = std::min (vr.getWidth() * 0.43f, vr.getHeight() - 62.0f);
        if (rad > 20.0f)
        {
            // Red anti-phase danger sectors (outer 45 deg wings).
            Path antiL, antiR, safeFan;
            antiL.addPieSegment (cx - rad, cy - rad, rad * 2.0f, rad * 2.0f, -MathConstants<float>::halfPi, -MathConstants<float>::pi * 0.25f, 0.0f);
            antiR.addPieSegment (cx - rad, cy - rad, rad * 2.0f, rad * 2.0f, MathConstants<float>::pi * 0.25f, MathConstants<float>::halfPi, 0.0f);
            safeFan.addPieSegment (cx - rad, cy - rad, rad * 2.0f, rad * 2.0f, -MathConstants<float>::pi * 0.25f, MathConstants<float>::pi * 0.25f, 0.0f);
            g.setColour (colours::hot.withAlpha (0.14f));
            g.fillPath (antiL); g.fillPath (antiR);
            g.setColour (colours::accent.withAlpha (0.08f));
            g.fillPath (safeFan);

            // Live energy polygon.
            Path blob;
            blob.startNewSubPath (cx, cy);
            for (int i = 0; i < 32; ++i)
            {
                const float ang = -MathConstants<float>::pi + (float) i / 31.0f * MathConstants<float>::pi;
                const float rVal = rad * (0.08f + 0.88f * vecAngleEnergy[(size_t) i]);
                blob.lineTo (cx + std::cos (ang) * rVal, cy + std::sin (ang) * rVal);
            }
            blob.closeSubPath();
            g.setColour ((liveAntiPct > 20.0f ? colours::hot : colours::accent).withAlpha (0.35f));
            g.fillPath (blob);
            g.setColour (liveAntiPct > 20.0f ? colours::hot : colours::accent);
            g.strokePath (blob, PathStrokeType (1.5f));

            g.setFont (hudFont (9.0f, true));
            g.setColour (colours::textDim);
            g.drawText ("C", (int) (cx - 8), (int) (cy - rad - 13), 16, 12, Justification::centred);
            g.drawText ("L", (int) (cx - rad * 0.78f - 8), (int) (cy - rad * 0.74f - 6), 16, 12, Justification::centred);
            g.drawText ("R", (int) (cx + rad * 0.78f - 8), (int) (cy - rad * 0.74f - 6), 16, 12, Justification::centred);
            g.setColour (colours::hot);
            g.drawText ("ANTI", (int) (vr.getX() + 4), (int) (cy - 14), 32, 12, Justification::centredLeft);
            g.drawText ("ANTI", (int) (vr.getRight() - 36), (int) (cy - 14), 32, 12, Justification::centredRight);
        }
        auto foot = vr.removeFromBottom (26.0f).reduced (4.0f, 2.0f);
        const float cw = foot.getWidth() / 3.0f;
        auto drawCell = [&] (float x, const String& k, const String& v, Colour vc) {
            auto cr = Rectangle<float> (x, foot.getY(), cw - 2.0f, foot.getHeight());
            g.setColour (Colour (0xff0b1219));
            g.fillRoundedRectangle (cr, 3.0f);
            g.setFont (hudFont (7.5f, true));
            g.setColour (colours::textDim);
            g.drawText (k, cr.removeFromTop (10.0f), Justification::centred);
            g.setFont (hudFont (9.0f, true));
            g.setColour (vc);
            g.drawText (v, cr, Justification::centred);
        };
        drawCell (foot.getX(), "CORR", (liveCorr >= 0.0f ? "+" : "") + String (liveCorr, 2), liveCorr < 0.0f ? colours::hot : colours::good);
        drawCell (foot.getX() + cw, "ANTI", String ((int) std::lround (liveAntiPct)) + "%", liveAntiPct > 15.0f ? colours::hot : colours::warn);
        drawCell (foot.getX() + cw * 2.0f, utf8 ("R\xe1\xbb\x98NG"), String ((int) std::lround (liveWidthPct)) + "%", colours::accent);
    }

    // One status line.
    String status;
    if (! analysis.valid)
        status = utf8 ("Ph\xc3\xa1t nh\xe1\xba\xa1" "c \xc4\x91\xe1\xbb\x83 \xc4\x91o...");
    else
    {
        bool high = false, low = false;
        for (const auto& zr : analysis.zone)
        {
            high = high || zr.state >= ZS::High;
            low = low || zr.state == ZS::Low;
        }
        const bool master = role == (int) Role::Master;
        if (stereo != dsp::rules::StereoIssue::None)
            status = utf8 (dsp::rules::stereoAdvice (stereo));
        else if (high)
            status = utf8 ("V\xc3\xb9ng cam, \xc4\x91\xe1\xbb\x8f \xc4\x91" "ang th\xe1\xbb\xab" "a so v\xe1\xbb\x9bi m\xe1\xbb\xa9" "c th\xc6\xb0\xe1\xbb\x9dng g\xe1\xba\xb7p. B\xe1\xba\xa5m v\xc3\xa0o v\xc3\xb9ng \xc4\x91\xc3\xb3 \xc4\x91\xe1\xbb\x83 EQ \xc4\x91\xe1\xba\xb7t \xc4\x91i\xe1\xbb\x83m s\xe1\xbb\xad" "a.");
        else if (low && master)
            status = utf8 ("V\xc3\xb9ng x\xc3\xa1m \xc4\x91" "ang thi\xe1\xba\xbfu so v\xe1\xbb\x9bi b\xc3\xa0i ph\xc3\xa1t h\xc3\xa0nh c\xc3\xb9ng th\xe1\xbb\x83 lo\xe1\xba\xa1i. B\xe1\xba\xa5m v\xc3\xa0o \xc4\x91\xe1\xbb\x83 EQ b\xc3\xb9 nh\xe1\xba\xb9.");
        else
            status = utf8 ("C\xc3\xa2n b\xe1\xba\xb1ng t\xe1\xba\xa7n s\xe1\xbb\x91 \xe1\xbb\x95n.");
    }
    g.setColour (stereo != dsp::rules::StereoIssue::None ? colours::warn : colours::text);
    g.setFont (hudFont (12.0f));
    g.drawFittedText (status, bounds.reduced (18.0f, 12.0f).removeFromBottom (20.0f).toNearestInt(), Justification::centredLeft, 1, 0.8f);
}
} // namespace ttmix::ui
