#include "SpaceStagePanel.h"
#include "dsp/TrackClassifier.h"
#include "PluginProcessor.h"
#include "dsp/MixRules.h"

#include <algorithm>
#include <cmath>

namespace ttmix::ui
{
namespace
{
juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

juce::Colour roleColour (int role, int inst)
{
    if (role == (int) Role::Vocal)
        return colours::accent;
    if (role == (int) Role::Instrument)
    {
        if (inst == (int) dsp::rules::Folk)     return colours::good;
        if (inst == (int) dsp::rules::Woodwind) return juce::Colour (0xff38bdf8);
        if (inst == (int) dsp::rules::Bass808 || inst == (int) dsp::rules::Kick || inst == (int) dsp::rules::Bass)
            return juce::Colour (0xffa78bfa);
        return juce::Colour (0xfff472b6);
    }
    return juce::Colour (0xff38bdf8);
}
} // namespace

SpaceStagePanel::SpaceStagePanel (TTMixProcessor& p)
    : processor (p),
      knobZ (p.getApvts(), ids::spaceZ, "CAO (Z)"),
      knobRoom (p.getApvts(), ids::spaceRoomAmt, utf8 ("PH\xc3\x92NG")),
      knobMix (p.getApvts(), ids::spaceMix, "MIX 3D"),
      knobOrbit (p.getApvts(), ids::spaceOrbit, "ORBIT")
{
    powerBtn.setButtonText (utf8 ("B\xe1\xba\xacT 3D"));
    powerBtn.setClickingTogglesState (true);
    powerAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        p.getApvts(), ids::spaceOn, powerBtn);
    addAndMakeVisible (powerBtn);

    presetBox.addItem ("Rap / Pop", 1);
    presetBox.addItem (utf8 ("C\xe1\xbb\x95 phong VN"), 2);
    presetBox.addItem ("Cinematic 3D", 3);
    presetBox.addItem ("Live Band", 4);
    presetBox.addItem (utf8 ("Lo-Fi R\xe1\xbb\x99ng"), 5);
    presetBox.setSelectedId (1, juce::dontSendNotification);
    presetBox.onChange = [this] { applyAutoPreset (presetBox.getSelectedId() - 1); };
    addAndMakeVisible (presetBox);

    autoBtn.setButtonText ("AUTO");
    autoBtn.setColour (juce::TextButton::buttonColourId, colours::accent);
    autoBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff0b0d11));
    autoBtn.onClick = [this] { applyAutoPreset (presetBox.getSelectedId() - 1); };
    addAndMakeVisible (autoBtn);

    resetBtn.setButtonText (utf8 ("T\xc3\x82M"));
    resetBtn.onClick = [this] { resetToCenter(); };
    addAndMakeVisible (resetBtn);

    hpBtn.setButtonText ("TAI NGHE 3D");
    spkBtn.setButtonText ("LOA STEREO");
    hpBtn.setClickingTogglesState (true);
    spkBtn.setClickingTogglesState (true);
    hpBtn.setRadioGroupId (8801);
    spkBtn.setRadioGroupId (8801);
    hpBtn.onClick = [this] { setParam (ids::spaceMode, 0.0f); };
    spkBtn.onClick = [this] { setParam (ids::spaceMode, 1.0f); };
    addAndMakeVisible (hpBtn);
    addAndMakeVisible (spkBtn);

    static const char* roomNames[4] = {
        "KH\xc3\x94",
        "PH\xc3\x92NG THU",
        "S\xc3\x82N KH\xe1\xba\xa4U",
        "NH\xc3\x80 H\xc3\x81T"
    };
    for (int i = 0; i < 4; ++i)
    {
        auto& b = roomBtns[(size_t) i];
        b.setButtonText (utf8 (roomNames[i]));
        b.setClickingTogglesState (true);
        b.setRadioGroupId (8802);
        b.onClick = [this, i] { setParam (ids::spaceRoom, (float) i); };
        b.setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    for (auto* b : { &powerBtn, &autoBtn, &resetBtn, &hpBtn, &spkBtn })
        b->setWantsKeyboardFocus (false);
    presetBox.setWantsKeyboardFocus (false);

    addAndMakeVisible (knobZ);
    addAndMakeVisible (knobRoom);
    addAndMakeVisible (knobMix);
    addAndMakeVisible (knobOrbit);

    startTimerHz (20);
}

SpaceStagePanel::~SpaceStagePanel()
{
    stopTimer();
}

void SpaceStagePanel::setParam (const juce::String& id, float plainVal)
{
    if (auto* p = processor.getApvts().getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (plainVal));
}

float SpaceStagePanel::getParam (const juce::String& id, float fallback) const noexcept
{
    if (auto* raw = processor.getApvts().getRawParameterValue (id))
        return raw->load();
    return fallback;
}

void SpaceStagePanel::resetToCenter()
{
    processor.getUndoManager().beginNewTransaction();
    setParam (ids::spaceX, 0.0f);
    setParam (ids::spaceY, 0.22f);
    setParam (ids::spaceZ, 0.0f);
    repaint();
}

void SpaceStagePanel::applyAutoPreset (int idx)
{
    processor.getUndoManager().beginNewTransaction();
    setParam (ids::spaceOn, 1.0f);

    const int role = processor.getRole();
    const int inst = processor.getInstrument();
    const bool isLowCenter = (role == (int) Role::Master)
                             || (role == (int) Role::Instrument && (inst == (int) dsp::rules::Kick
                                                                    || inst == (int) dsp::rules::Bass808
                                                                    || inst == (int) dsp::rules::Bass));
    const bool isVocal = (role == (int) Role::Vocal);
    const bool isWind = (role == (int) Role::Instrument && inst == (int) dsp::rules::Woodwind);
    const bool isFolk = (role == (int) Role::Instrument && inst == (int) dsp::rules::Folk);

    // 0 = Rap/Pop, 1 = Co phong VN, 2 = Cinematic 3D, 3 = Live Band, 4 = Lo-Fi Rong
    static constexpr int roomMap[5] = { 1, 2, 3, 2, 1 };
    static constexpr float roomAmtMap[5] = { 32.0f, 55.0f, 75.0f, 48.0f, 42.0f };
    const int p = std::clamp (idx, 0, 4);

    float x = 0.0f, y = 0.24f, z = 0.0f;
    if (isLowCenter)
    {
        x = 0.0f;
        y = (p == 2) ? 0.45f : 0.28f;
        z = -10.0f;
    }
    else if (isVocal)
    {
        x = 0.0f;
        y = (p == 0) ? 0.16f : (p == 2 ? 0.30f : 0.22f);
        z = (p == 2) ? 10.0f : 4.0f;
    }
    else if (isWind)
    {
        x = (p == 2) ? 0.62f : 0.46f;
        y = (p == 2) ? 0.68f : 0.54f;
        z = (p == 2) ? 36.0f : 24.0f;
    }
    else if (isFolk)
    {
        x = (p == 2) ? -0.60f : -0.44f;
        y = (p == 2) ? 0.58f : 0.44f;
        z = (p == 2) ? 22.0f : 14.0f;
    }
    else
    {
        // Generic instrument / bus: spread cleanly by preset character
        const int serial = processor.getHubSlot() != nullptr ? processor.getHubSlot()->serial.load() : 1;
        const float sideSign = (serial & 1) ? -1.0f : 1.0f;
        x = sideSign * (p == 2 ? 0.68f : (p == 4 ? 0.62f : 0.42f));
        y = (p == 2) ? 0.66f : 0.46f;
        z = (p == 2) ? 24.0f : 10.0f;
    }

    setParam (ids::spaceX, x);
    setParam (ids::spaceY, y);
    setParam (ids::spaceZ, z);
    setParam (ids::spaceRoom, (float) roomMap[p]);
    setParam (ids::spaceRoomAmt, roomAmtMap[p]);
    repaint();
}

void SpaceStagePanel::timerCallback()
{
    if (! isVisible())
        return;

    const bool on = getParam (ids::spaceOn, 0.0f) > 0.5f;
    powerBtn.setButtonText (on ? utf8 ("B\xe1\xba\xacT 3D") : utf8 ("T\xe1\xba\xaeT 3D"));

    const int mode = (int) std::lround (getParam (ids::spaceMode, 0.0f));
    hpBtn.setToggleState (mode == 0, juce::dontSendNotification);
    spkBtn.setToggleState (mode == 1, juce::dontSendNotification);

    const int rm = std::clamp ((int) std::lround (getParam (ids::spaceRoom, 1.0f)), 0, 3);
    for (int i = 0; i < 4; ++i)
        roomBtns[(size_t) i].setToggleState (i == rm, juce::dontSendNotification);

    repaint();
}

void SpaceStagePanel::resized()
{
    auto area = getLocalBounds().reduced (12, 10);
    auto top = area.removeFromTop (30);
    top.removeFromLeft (132); // LED + title
    powerBtn.setBounds (top.removeFromLeft (62).reduced (1));
    top.removeFromLeft (6);
    presetBox.setBounds (top.removeFromLeft (120).reduced (1));
    top.removeFromLeft (4);
    autoBtn.setBounds (top.removeFromLeft (52).reduced (1));
    top.removeFromLeft (4);
    resetBtn.setBounds (top.removeFromLeft (44).reduced (1));

    spkBtn.setBounds (top.removeFromRight (84).reduced (1));
    top.removeFromRight (3);
    hpBtn.setBounds (top.removeFromRight (88).reduced (1));

    area.removeFromTop (10);
    auto side = area.removeFromRight (232);
    area.removeFromRight (10);

    // Dual-view ASCII Grid column: ~63% Top View (X/Y), ~37% Front View (X/Z)
    const int topH = (int) ((float) area.getHeight() * 0.62f);
    topViewRect = area.removeFromTop (topH).toFloat();
    area.removeFromTop (8);
    frontViewRect = area.toFloat();

    // Right CNC bays
    auto rBay = side.removeFromTop (88);
    roomBayRect = rBay.toFloat();
    auto rInner = rBay.reduced (8, 8);
    rInner.removeFromTop (18);
    auto row1 = rInner.removeFromTop (28);
    roomBtns[0].setBounds (row1.removeFromLeft (row1.getWidth() / 2).reduced (2, 1));
    roomBtns[1].setBounds (row1.reduced (2, 1));
    rInner.removeFromTop (3);
    auto row2 = rInner.removeFromTop (28);
    roomBtns[2].setBounds (row2.removeFromLeft (row2.getWidth() / 2).reduced (2, 1));
    roomBtns[3].setBounds (row2.reduced (2, 1));

    side.removeFromTop (8);
    auto kBay = side.removeFromTop (118);
    knobBayRect = kBay.toFloat();
    auto kInner = kBay.reduced (6, 8);
    kInner.removeFromTop (18);
    const int kw = kInner.getWidth() / 4;
    knobZ.setBounds (kInner.removeFromLeft (kw).reduced (1));
    knobRoom.setBounds (kInner.removeFromLeft (kw).reduced (1));
    knobMix.setBounds (kInner.removeFromLeft (kw).reduced (1));
    knobOrbit.setBounds (kInner.reduced (1));

    side.removeFromTop (8);
    peerBayRect = side.toFloat();
}

void SpaceStagePanel::paint (juce::Graphics& g)
{
    const auto full = getLocalBounds().toFloat();
    // CNC outer bevel shell + inner obsidian plate + 4 corner rivets
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2b303a), full.getX(), full.getY(),
                                             juce::Colour (0xff0e1014), full.getRight(), full.getBottom(), false));
    g.fillRoundedRectangle (full, 12.0f);
    g.setColour (juce::Colours::white.withAlpha (0.16f));
    g.drawRoundedRectangle (full, 12.0f, 1.0f);

    const auto plate = full.reduced (4.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff14171d), plate.getX(), plate.getY(),
                                             juce::Colour (0xff0d0f14), plate.getX(), plate.getBottom(), false));
    g.fillRoundedRectangle (plate, 9.0f);
    g.setColour (juce::Colours::black.withAlpha (0.85f));
    g.drawRoundedRectangle (plate, 9.0f, 1.0f);

    for (auto pt : std::initializer_list<juce::Point<float>> {
             { plate.getX() + 8.0f, plate.getY() + 8.0f },
             { plate.getRight() - 8.0f, plate.getY() + 8.0f },
             { plate.getX() + 8.0f, plate.getBottom() - 8.0f },
             { plate.getRight() - 8.0f, plate.getBottom() - 8.0f } })
    {
        const auto rr = juce::Rectangle<float> (6.0f, 6.0f).withCentre (pt);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff464c59), rr.getX() + 1.5f, rr.getY() + 1.5f,
                                                 juce::Colour (0xff101318), rr.getRight(), rr.getBottom(), true));
        g.fillEllipse (rr);
        g.setColour (juce::Colours::black);
        g.drawEllipse (rr, 0.8f);
    }

    const bool on = getParam (ids::spaceOn, 0.0f) > 0.5f;
    const float sx = getParam (ids::spaceX, 0.0f);
    const float sy = getParam (ids::spaceY, 0.22f);
    const float sz = getParam (ids::spaceZ, 0.0f);

    // Jewel LED + Title
    drawJewelLed (g, { 18.0f, 19.0f, 10.0f, 10.0f }, on ? colours::accent : juce::Colour (0xff475569));
    g.setColour (colours::accent);
    g.setFont (hudFont (12.5f, true));
    g.drawText (utf8 ("KH\xc3\x94NG GIAN 3D"), 34, 12, 112, 24, juce::Justification::centredLeft);

    // Right bays CNC plates
    auto drawBay = [&] (juce::Rectangle<float> r, const juce::String& leftTitle, const juce::String& rightTag) {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1a1e26), r.getX(), r.getY(),
                                                 juce::Colour (0xff11141a), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.drawRoundedRectangle (r, 8.0f, 1.0f);
        g.setColour (colours::brass);
        g.setFont (hudFont (9.5f, true));
        g.drawText (leftTitle, (int) r.getX() + 9, (int) r.getY() + 6, 120, 14, juce::Justification::centredLeft);
        g.setColour (colours::textDim.withAlpha (0.7f));
        g.drawText (rightTag, (int) r.getRight() - 68, (int) r.getY() + 6, 60, 14, juce::Justification::centredRight);
        g.setColour (colours::brass.withAlpha (0.18f));
        g.drawHorizontalLine ((int) r.getY() + 22, r.getX() + 8.0f, r.getRight() - 8.0f);
    };
    drawBay (roomBayRect, utf8 ("PH\xc3\x92NG"), utf8 ("4 CH\xe1\xba\xbe \xc4\x90\xe1\xbb\x98"));
    drawBay (knobBayRect, utf8 ("\xc4\x90I\xe1\xbb\x80U KHI\xe1\xbb\x82N 3D"), "CNC");
    drawBay (peerBayRect, utf8 ("K\xc3\x8aNH DAW"), "LINK");

    drawAsciiTopView (g, topViewRect, on, sx, sy, sz);
    drawAsciiFrontView (g, frontViewRect, on, sx, sy, sz);
    drawPeerList (g, peerBayRect);
}

void SpaceStagePanel::drawAsciiTopView (juce::Graphics& g, juce::Rectangle<float> r, bool on, float sx, float sy, float sz)
{
    g.setColour (juce::Colour (0xff05070b));
    g.fillRoundedRectangle (r, 9.0f);
    g.setColour (colours::brass.withAlpha (0.30f));
    g.drawRoundedRectangle (r, 9.0f, 1.0f);

    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (r.reduced (1.0f).toNearestInt());

    const float cx = r.getCentreX();
    const float cy = r.getY() + r.getHeight() * 0.86f;
    const float rMax = r.getHeight() * 0.76f;

    // ASCII Grid matrix
    g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 10.5f, juce::Font::plain)));
    for (float gx = r.getX() + 18.0f; gx < r.getRight() - 8.0f; gx += 22.0f)
    {
        for (float gy = r.getY() + 16.0f; gy < r.getBottom() - 8.0f; gy += 20.0f)
        {
            const bool isAxisY = std::abs (gx - cx) < 11.0f;
            const bool isAxisX = std::abs (gy - cy) < 10.0f;
            const bool isCross = ((int) (gx - r.getX()) % 88 < 22) && ((int) (gy - r.getY()) % 60 < 20);
            const char* sym = "\xc2\xb7";
            float alpha = 0.14f;
            if (isAxisY && ! isAxisX)      { sym = "|"; alpha = 0.24f; }
            else if (isAxisX && ! isAxisY) { sym = "-"; alpha = 0.24f; }
            else if (isCross)              { sym = "+"; alpha = 0.30f; }
            g.setColour ((on ? colours::accent : colours::textDim).withAlpha (alpha));
            g.drawText (utf8 (sym), (int) (gx - 6), (int) (gy - 6), 12, 12, juce::Justification::centred);
        }
    }

    // Distance arcs
    for (float f : { 0.25f, 0.50f, 0.75f, 1.0f })
    {
        const float rad = rMax * f;
        juce::Path arc;
        arc.addCentredArc (cx, cy, rad, rad, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
        g.setColour (colours::accent.withAlpha (0.14f));
        g.strokePath (arc, juce::PathStrokeType (1.0f));
        g.setColour (colours::accent.withAlpha (0.50f));
        g.drawText ("[" + juce::String (0.5f + f * 7.5f, 0) + "m]", (int) cx + 4, (int) (cy - rad + 2), 34, 12, juce::Justification::centredLeft);
    }

    // Listener head icon
    g.setColour (juce::Colour (0xff1b202a));
    g.fillEllipse (cx - 12.0f, cy - 12.0f, 24.0f, 24.0f);
    g.setColour (colours::accent.withAlpha (0.75f));
    g.drawEllipse (cx - 12.0f, cy - 12.0f, 24.0f, 24.0f, 1.5f);
    juce::Path nose;
    nose.addTriangle (cx - 5.0f, cy - 12.0f, cx, cy - 19.0f, cx + 5.0f, cy - 12.0f);
    g.setColour (colours::accent);
    g.fillPath (nose);

    auto drawOrb = [&] (float ox, float oy, float oz, const juce::String& name, juce::Colour col, bool active) {
        const float px = cx + ox * (r.getWidth() * 0.44f);
        const float py = cy - oy * rMax;
        const float zOff = -oz * 0.18f;
        const float rad = active ? 12.5f : 8.5f;

        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillEllipse (px - rad * 0.8f, py + 1.0f, rad * 1.6f, 6.0f);
        if (active && on)
        {
            g.setColour (col.withAlpha (0.35f));
            g.drawLine (cx, cy, px, py + zOff, 1.4f);
        }
        g.setColour (col.withAlpha (active ? 0.28f : 0.14f));
        g.fillEllipse (px - rad * 1.9f, py + zOff - rad * 1.9f, rad * 3.8f, rad * 3.8f);
        g.setColour (on ? col : juce::Colour (0xff64748b));
        g.fillEllipse (px - rad, py + zOff - rad, rad * 2.0f, rad * 2.0f);
        g.setColour (active ? juce::Colours::white : juce::Colours::white.withAlpha (0.35f));
        g.drawEllipse (px - rad, py + zOff - rad, rad * 2.0f, rad * 2.0f, active ? 1.8f : 1.0f);

        g.setColour (active ? juce::Colours::white : colours::textDim);
        g.setFont (hudFont (active ? 10.5f : 9.5f, true));
        g.drawText (name, (int) (px - 50), (int) (py + zOff - rad - 15), 100, 13, juce::Justification::centred);
    };

    // Draw peer DAW tracks from InstanceHub (with Virtual Bus tag!)
    auto& hub = InstanceHub::get();
    for (int i = 0; i < InstanceHub::maxSlots; ++i)
    {
        auto& s = hub.at (i);
        if (&s == processor.getHubSlot() || ! s.used.load())
            continue;
        const int bg = s.busGroup.load (std::memory_order_relaxed);
        const juce::String tag = bg >= 0 && bg < InstanceHub::numBuses
                               ? (hub.getName (i) + " [" + dsp::busGroupName ((dsp::BusGroup) bg) + "]")
                               : hub.getName (i);
        drawOrb (s.spaceX.load(), s.spaceY.load(), s.spaceZ.load(), tag,
                 juce::Colour (s.colourArgb.load (std::memory_order_relaxed)), false);
    }

    // Draw this track's active orb
    const juce::String selfName = processor.getTrackName().isNotEmpty() ? processor.getTrackName() : utf8 ("K\xc3\xaanh n\xc3\xa0y");
    drawOrb (sx, sy, sz, selfName, juce::Colour (processor.getTrackColourArgb()), true);

    // Telemetry HUD + View Tag
    const int az = (int) std::lround (std::atan2 (sx, std::max (0.05f, sy)) * 180.0f / 3.14159265f);
    const float dist = 0.5f + std::hypot (sx, sy) * 7.5f;
    const juce::String hud = utf8 ("G\xc3\x93" "C ") + (az > 0 ? "+" : "") + juce::String (az) + utf8 ("\xc2\xb0   XA ")
                           + juce::String (dist, 1) + "m   CAO " + (sz > 0.5f ? "+" : "") + juce::String ((int) std::lround (sz)) + utf8 ("\xc2\xb0");
    const auto hudR = juce::Rectangle<float> (r.getX() + 10.0f, r.getY() + 8.0f, 224.0f, 22.0f);
    g.setColour (juce::Colour (0xe0080a0f));
    g.fillRoundedRectangle (hudR, 5.0f);
    g.setColour (colours::brass.withAlpha (0.35f));
    g.drawRoundedRectangle (hudR, 5.0f, 1.0f);
    g.setColour (colours::accent);
    g.setFont (hudFont (10.0f, true));
    g.drawText (hud, hudR.toNearestInt(), juce::Justification::centred);

    const auto tagR = juce::Rectangle<float> (r.getRight() - 82.0f, r.getY() + 8.0f, 72.0f, 20.0f);
    g.setColour (juce::Colour (0xe0080a0f));
    g.fillRoundedRectangle (tagR, 5.0f);
    g.setColour (colours::brass.withAlpha (0.30f));
    g.drawRoundedRectangle (tagR, 5.0f, 1.0f);
    g.setColour (colours::brass);
    g.setFont (hudFont (9.5f, true));
    g.drawText ("TOP  X/Y", tagR.toNearestInt(), juce::Justification::centred);
}

void SpaceStagePanel::drawAsciiFrontView (juce::Graphics& g, juce::Rectangle<float> r, bool on, float sx, float sy, float sz)
{
    g.setColour (juce::Colour (0xff05070b));
    g.fillRoundedRectangle (r, 9.0f);
    g.setColour (colours::brass.withAlpha (0.30f));
    g.drawRoundedRectangle (r, 9.0f, 1.0f);

    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (r.reduced (1.0f).toNearestInt());

    const float cx = r.getCentreX();
    const float cy = r.getY() + r.getHeight() * 0.64f; // 0° ear horizon

    g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 10.5f, juce::Font::plain)));
    for (float gx = r.getX() + 18.0f; gx < r.getRight() - 8.0f; gx += 22.0f)
    {
        for (float gy = r.getY() + 14.0f; gy < r.getBottom() - 6.0f; gy += 18.0f)
        {
            const bool isH = std::abs (gy - cy) < 9.0f;
            const bool isC = std::abs (gx - cx) < 11.0f;
            const char* sym = "\xc2\xb7";
            float alpha = 0.12f;
            if (isH && ! isC)      { sym = "-"; alpha = 0.28f; }
            else if (isC && ! isH) { sym = "|"; alpha = 0.24f; }
            else if (isH && isC)   { sym = "+"; alpha = 0.45f; }
            g.setColour ((on ? colours::accent : colours::textDim).withAlpha (alpha));
            g.drawText (utf8 (sym), (int) (gx - 6), (int) (gy - 6), 12, 12, juce::Justification::centred);
        }
    }

    g.setColour (colours::accent.withAlpha (0.52f));
    g.drawText ("[+90]", (int) r.getX() + 8, (int) r.getY() + 6, 40, 12, juce::Justification::centredLeft);
    g.drawText ("[ 0 ]", (int) r.getX() + 8, (int) cy - 6, 40, 12, juce::Justification::centredLeft);
    g.drawText ("[-45]", (int) r.getX() + 8, (int) r.getBottom() - 16, 40, 12, juce::Justification::centredLeft);

    // Listener silhouette
    g.setColour (juce::Colour (0xff1b202a));
    g.fillEllipse (cx - 9.0f, cy - 9.0f, 18.0f, 18.0f);
    g.setColour (colours::accent.withAlpha (0.50f));
    g.drawEllipse (cx - 9.0f, cy - 9.0f, 18.0f, 18.0f, 1.3f);

    auto drawFrontOrb = [&] (float ox, float oy, float oz, const juce::String& name, juce::Colour col, bool active) {
        const float px = cx + ox * (r.getWidth() * 0.44f);
        const float py = cy - (oz / 90.0f) * (r.getHeight() * 0.52f);
        const float rad = (active ? 11.0f : 8.0f) * (1.14f - oy * 0.36f);

        if (active && on)
        {
            g.setColour (col.withAlpha (0.35f));
            g.drawLine (px, cy, px, py, 1.2f);
        }
        g.setColour (col.withAlpha (active ? 0.28f : 0.14f));
        g.fillEllipse (px - rad * 1.8f, py - rad * 1.8f, rad * 3.6f, rad * 3.6f);
        g.setColour (on ? col : juce::Colour (0xff64748b));
        g.fillEllipse (px - rad, py - rad, rad * 2.0f, rad * 2.0f);
        g.setColour (active ? juce::Colours::white : juce::Colours::white.withAlpha (0.35f));
        g.drawEllipse (px - rad, py - rad, rad * 2.0f, rad * 2.0f, active ? 1.8f : 1.0f);

        g.setColour (active ? juce::Colours::white : colours::textDim);
        g.setFont (hudFont (active ? 10.0f : 9.0f, true));
        g.drawText (name, (int) (px - 46), (int) (py - rad - 13), 92, 12, juce::Justification::centred);
    };

    auto& hub = InstanceHub::get();
    for (int i = 0; i < InstanceHub::maxSlots; ++i)
    {
        auto& s = hub.at (i);
        if (&s == processor.getHubSlot() || ! s.used.load())
            continue;
        drawFrontOrb (s.spaceX.load(), s.spaceY.load(), s.spaceZ.load(), hub.getName (i),
                      juce::Colour (s.colourArgb.load (std::memory_order_relaxed)), false);
    }

    const juce::String selfName = processor.getTrackName().isNotEmpty() ? processor.getTrackName() : utf8 ("K\xc3\xaanh n\xc3\xa0y");
    drawFrontOrb (sx, sy, sz, selfName, juce::Colour (processor.getTrackColourArgb()), true);

    const auto tagR = juce::Rectangle<float> (r.getRight() - 92.0f, r.getY() + 7.0f, 82.0f, 20.0f);
    g.setColour (juce::Colour (0xe0080a0f));
    g.fillRoundedRectangle (tagR, 5.0f);
    g.setColour (colours::brass.withAlpha (0.30f));
    g.drawRoundedRectangle (tagR, 5.0f, 1.0f);
    g.setColour (colours::brass);
    g.setFont (hudFont (9.5f, true));
    g.drawText ("FRONT  X/Z", tagR.toNearestInt(), juce::Justification::centred);
}

void SpaceStagePanel::drawPeerList (juce::Graphics& g, juce::Rectangle<float> r)
{
    auto area = r.reduced (8.0f, 8.0f);
    area.removeFromTop (20.0f);
    auto& hub = InstanceHub::get();
    int shown = 0;

    for (int i = 0; i < InstanceHub::maxSlots && area.getHeight() >= 22.0f; ++i)
    {
        auto& s = hub.at (i);
        if (! s.used.load())
            continue;
        const bool isSelf = (&s == processor.getHubSlot());
        auto row = area.removeFromTop (22.0f);
        area.removeFromTop (4.0f);

        g.setColour (isSelf ? colours::accent.withAlpha (0.14f) : juce::Colours::white.withAlpha (0.03f));
        g.fillRoundedRectangle (row, 5.0f);
        g.setColour (isSelf ? colours::accent.withAlpha (0.75f) : juce::Colours::white.withAlpha (0.07f));
        g.drawRoundedRectangle (row, 5.0f, 1.0f);

        const auto col = roleColour (s.role.load(), s.instrument.load());
        g.setColour (col);
        g.fillEllipse (row.getX() + 7.0f, row.getCentreY() - 3.5f, 7.0f, 7.0f);

        const float ox = s.spaceX.load(), oy = s.spaceY.load();
        const int az = (int) std::lround (std::atan2 (ox, std::max (0.05f, oy)) * 180.0f / 3.14159265f);
        const float dist = 0.5f + std::hypot (ox, oy) * 7.5f;

        g.setColour (isSelf ? juce::Colours::white : colours::text);
        g.setFont (hudFont (10.0f, isSelf));
        g.drawText (hub.getName (i), (int) row.getX() + 18, (int) row.getY(), 112, (int) row.getHeight(), juce::Justification::centredLeft);

        g.setColour (colours::textDim);
        g.setFont (hudFont (9.5f));
        g.drawText (juce::String (az) + utf8 ("\xc2\xb0 ") + juce::String (dist, 1) + "m",
                    (int) row.getRight() - 74, (int) row.getY(), 68, (int) row.getHeight(), juce::Justification::centredRight);
        ++shown;
    }
    (void) shown;
}

void SpaceStagePanel::updateFromTopPoint (juce::Point<float> p)
{
    const float cx = topViewRect.getCentreX();
    const float cy = topViewRect.getY() + topViewRect.getHeight() * 0.86f;
    const float rMax = std::max (1.0f, topViewRect.getHeight() * 0.76f);
    const float nx = std::clamp ((p.x - cx) / std::max (1.0f, topViewRect.getWidth() * 0.44f), -1.0f, 1.0f);
    const float ny = std::clamp ((cy - p.y) / rMax, 0.06f, 1.0f);
    setParam (ids::spaceX, nx);
    setParam (ids::spaceY, ny);
    if (getParam (ids::spaceOn, 0.0f) < 0.5f)
        setParam (ids::spaceOn, 1.0f);
    repaint();
}

void SpaceStagePanel::updateFromFrontPoint (juce::Point<float> p)
{
    const float cx = frontViewRect.getCentreX();
    const float cy = frontViewRect.getY() + frontViewRect.getHeight() * 0.64f;
    const float nx = std::clamp ((p.x - cx) / std::max (1.0f, frontViewRect.getWidth() * 0.44f), -1.0f, 1.0f);
    const float nz = std::clamp (((cy - p.y) / std::max (1.0f, frontViewRect.getHeight() * 0.52f)) * 90.0f, -45.0f, 90.0f);
    setParam (ids::spaceX, nx);
    setParam (ids::spaceZ, nz);
    if (getParam (ids::spaceOn, 0.0f) < 0.5f)
        setParam (ids::spaceOn, 1.0f);
    repaint();
}

void SpaceStagePanel::mouseDown (const juce::MouseEvent& e)
{
    if (topViewRect.contains (e.position))
    {
        dragMode = 1;
        processor.getUndoManager().beginNewTransaction();
        updateFromTopPoint (e.position);
    }
    else if (frontViewRect.contains (e.position))
    {
        dragMode = 2;
        processor.getUndoManager().beginNewTransaction();
        updateFromFrontPoint (e.position);
    }
}

void SpaceStagePanel::mouseDrag (const juce::MouseEvent& e)
{
    if (dragMode == 1)
        updateFromTopPoint (e.position);
    else if (dragMode == 2)
        updateFromFrontPoint (e.position);
}

void SpaceStagePanel::mouseUp (const juce::MouseEvent&)
{
    dragMode = 0;
}

void SpaceStagePanel::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (topViewRect.contains (e.position) || frontViewRect.contains (e.position))
    {
        const float z = std::clamp (getParam (ids::spaceZ, 0.0f) + (wheel.deltaY > 0.0f ? 5.0f : -5.0f), -45.0f, 90.0f);
        setParam (ids::spaceZ, z);
        repaint();
    }
}
} // namespace ttmix::ui
