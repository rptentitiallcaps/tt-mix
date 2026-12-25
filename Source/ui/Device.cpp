#include "Device.h"
#include "Parameters.h"
#include "dsp/DspUtil.h"

namespace ttmix::ui
{
using namespace juce;

namespace
{
const Colour hud { 0xff3fe0ff };
const Colour amber { 0xffff9b3d };
const Colour violet { 0xffb89cff };

String utf8 (const char* s) { return String::fromUTF8 (s); }

// ---- Screen drawing helpers ---------------------------------------------------------

float logX (Rectangle<float> r, float hz, float lo = 20.0f, float hi = 20000.0f)
{
    return r.getX() + r.getWidth() * std::log (jlimit (lo, hi, hz) / lo) / std::log (hi / lo);
}

float mapY (Rectangle<float> r, float v, float lo, float hi)
{
    return jmap (jlimit (lo, hi, v), lo, hi, r.getBottom(), r.getY());
}

void grid (Graphics& g, Rectangle<float> r, int cols = 8, int rows = 4)
{
    g.setColour (hud.withAlpha (0.07f));
    for (int i = 1; i < cols; ++i)
        g.drawVerticalLine ((int) (r.getX() + r.getWidth() * (float) i / (float) cols), r.getY(), r.getBottom());
    for (int i = 1; i < rows; ++i)
        g.drawHorizontalLine ((int) (r.getY() + r.getHeight() * (float) i / (float) rows), r.getX(), r.getRight());
}

void text (Graphics& g, const String& s, Rectangle<float> r, Justification j = Justification::topLeft, float size = 12.0f,
           Colour c = hud)
{
    g.setColour (c.withAlpha (0.9f));
    g.setFont (hudFont (size, true));
    g.drawText (s, r, j, true);
}

// Frequency curve: fn(hz) in dB, drawn between lo and hi dB.
template <typename Fn>
void freqCurve (Graphics& g, Rectangle<float> r, Fn fn, float lo, float hi, bool fill = true, Colour c = hud)
{
    Path p;
    for (float x = 0.0f; x <= r.getWidth(); x += 2.0f)
    {
        const float hz = 20.0f * std::pow (1000.0f, x / r.getWidth());
        const float y = mapY (r, fn (hz), lo, hi);
        if (x < 1.0f)
            p.startNewSubPath (r.getX() + x, y);
        else
            p.lineTo (r.getX() + x, y);
    }
    if (fill)
    {
        Path f (p);
        f.lineTo (r.getRight(), r.getBottom());
        f.lineTo (r.getX(), r.getBottom());
        f.closeSubPath();
        g.setColour (c.withAlpha (0.12f));
        g.fillPath (f);
    }
    strokeGlow (g, p, c, 1.8f, 0.25f);
}

// Static transfer curve for compressors and gates: fn(inDb) -> outDb, -60..0 dB.
template <typename Fn>
void transfer (Graphics& g, Rectangle<float> r, Fn fn)
{
    r = r.withSizeKeepingCentre (jmin (r.getWidth(), r.getHeight()), jmin (r.getWidth(), r.getHeight()));
    g.setColour (hud.withAlpha (0.25f));
    g.drawRect (r, 1.0f);
    g.setColour (hud.withAlpha (0.15f));
    g.drawLine (r.getX(), r.getBottom(), r.getRight(), r.getY(), 1.0f);
    Path p;
    for (int i = 0; i <= 60; ++i)
    {
        const float in = -60.0f + (float) i;
        const float x = jmap (in, -60.0f, 0.0f, r.getX(), r.getRight());
        const float y = mapY (r, fn (in), -60.0f, 0.0f);
        if (i == 0)
            p.startNewSubPath (x, y);
        else
            p.lineTo (x, y);
    }
    strokeGlow (g, p, hud, 2.0f, 0.3f);
}

// Needle meter: value 0..1 along a 100 degree arc, with tick labels.
void needle (Graphics& g, Rectangle<float> r, float t, const String& caption, const std::vector<std::pair<float, String>>& ticks)
{
    const float R = jmin (r.getWidth() * 0.48f, r.getHeight() * 0.85f);
    const Point<float> c (r.getCentreX(), r.getBottom() - 6.0f);
    const float a0 = degreesToRadians (-50.0f), a1 = degreesToRadians (50.0f);
    Path arc;
    arc.addCentredArc (c.x, c.y, R, R, 0.0f, a0, a1, true);
    g.setColour (hud.withAlpha (0.5f));
    g.strokePath (arc, PathStrokeType (1.5f));
    g.setFont (hudFont (10.0f));
    for (const auto& [pos, label] : ticks)
    {
        const float a = a0 + pos * (a1 - a0);
        const Point<float> o (c.x + R * std::sin (a), c.y - R * std::cos (a));
        const Point<float> in (c.x + (R - 7.0f) * std::sin (a), c.y - (R - 7.0f) * std::cos (a));
        g.setColour (hud);
        g.drawLine ({ in, o }, 1.2f);
        g.setColour (hud.withAlpha (0.7f));
        g.drawText (label, Rectangle<float> (30.0f, 12.0f).withCentre ({ c.x + (R + 9.0f) * std::sin (a), c.y - (R + 9.0f) * std::cos (a) }),
                    Justification::centred);
    }
    const float a = a0 + jlimit (0.0f, 1.0f, t) * (a1 - a0);
    g.setColour (amber);
    g.drawLine (c.x, c.y, c.x + (R - 4.0f) * std::sin (a), c.y - (R - 4.0f) * std::cos (a), 2.2f);
    g.fillEllipse (Rectangle<float> (8.0f, 8.0f).withCentre (c));
    text (g, caption, Rectangle<float> (r.getX(), c.y - R * 0.55f, r.getWidth(), 14.0f), Justification::centred, 11.0f);
}

// Echo taps that fade with feedback.
void echoTaps (Graphics& g, Rectangle<float> r, float spacing, float feedback, bool pingPong)
{
    const int maxTaps = 14;
    float x = r.getX() + 6.0f;
    float level = 1.0f;
    for (int i = 0; i < maxTaps && x < r.getRight() - 4.0f && level > 0.02f; ++i)
    {
        const float h = r.getHeight() * 0.85f * level;
        const float off = pingPong ? (i % 2 == 0 ? -3.0f : 3.0f) : 0.0f;
        g.setColour (hud.withAlpha (0.25f));
        g.fillRoundedRectangle (x - 4.0f + off, r.getBottom() - h, 8.0f, h, 3.0f);
        g.setColour (hud);
        g.fillRoundedRectangle (x - 2.0f + off, r.getBottom() - h, 4.0f, h, 2.0f);
        x += spacing;
        level *= feedback;
    }
}

// Piano keys over one octave and a half, with lit notes (pitch classes or absolute steps).
void keyboard (Graphics& g, Rectangle<float> r, const std::function<Colour (int)>& keyColour, int keys = 25)
{
    static constexpr bool black[12] = { false, true, false, true, false, false, true, false, true, false, true, false };
    int whites = 0;
    for (int n = 0; n < keys; ++n)
        whites += black[n % 12] ? 0 : 1;
    const float w = r.getWidth() / (float) whites;
    int wi = 0;
    for (int n = 0; n < keys; ++n)
    {
        if (black[n % 12])
            continue;
        g.setColour (keyColour (n));
        g.fillRoundedRectangle (r.getX() + (float) wi * w + 1.0f, r.getY(), w - 2.0f, r.getHeight(), 2.0f);
        ++wi;
    }
    wi = 0;
    for (int n = 0; n < keys; ++n)
    {
        if (! black[n % 12])
        {
            ++wi;
            continue;
        }
        auto c = keyColour (n);
        g.setColour (c == Colour (0xffcfd8dc) ? Colour (0xff111417) : c);
        g.fillRoundedRectangle (r.getX() + (float) wi * w - w * 0.32f, r.getY(), w * 0.64f, r.getHeight() * 0.6f, 2.0f);
    }
}

float peakDb (float hz, float fc, float gainDb, float q)
{
    const float d = std::log2 (hz / fc) * q * 1.6f;
    return gainDb * std::exp (-d * d);
}

float shelfDb (float hz, float fc, float gainDb, bool high)
{
    const float t = 1.0f / (1.0f + std::exp (-std::log2 (hz / fc) * 3.0f));
    return gainDb * (high ? t : 1.0f - t);
}

float filterDb (float hz, float lowCut, float highCut, float slopeDbPerOct = 12.0f)
{
    float db = 0.0f;
    if (hz < lowCut)
        db -= slopeDbPerOct * std::log2 (lowCut / hz);
    if (hz > highCut)
        db -= slopeDbPerOct * std::log2 (hz / highCut);
    return db;
}
} // namespace

// ---- Families -----------------------------------------------------------------------

Family familyOf (const String& key)
{
    static const std::map<String, Family> f {
        { "comp", Family::Dynamics }, { "glue", Family::Dynamics }, { "gate", Family::Dynamics }, { "deess", Family::Dynamics },
        { "breath", Family::Dynamics }, { "trans", Family::Dynamics }, { "parallel", Family::Dynamics },
        { "rider", Family::Dynamics }, { "opto", Family::Dynamics },
        { "sat", Family::Tone }, { "amp", Family::Tone }, { "tele", Family::Tone }, { "trackeq", Family::Tone }, { "air", Family::Tone },
        { "delay", Family::Space }, { "throw", Family::Space }, { "reverb", Family::Space }, { "doubler", Family::Space },
        { "tune", Family::Pitch }, { "formant", Family::Pitch }, { "harmony", Family::Pitch }, { "vocoder", Family::Pitch },
        { "duck", Family::Rhythm }, { "rfilter", Family::Rhythm },
    };
    const auto it = f.find (key);
    return it == f.end() ? Family::Master : it->second;
}

// ---- Screen -------------------------------------------------------------------------

DeviceScreen::DeviceScreen (TTMixProcessor& p, int index)
    : processor (p), moduleIndex (index), key (modules()[(size_t) index].key), meterKind (modules()[(size_t) index].meter)
{
    setInterceptsMouseClicks (false, false);
    for (const auto& spec : modules()[(size_t) index].params)
        params[spec.id] = p.getApvts().getRawParameterValue (spec.id);
    if (key == "vocoder")
        extra.assign (32, -100.0f);
    else if (key == "unmask")
        extra.assign (24, 0.0f);
    else if (key == "imager")
        extra.assign (2, 0.0f);
}

bool DeviceScreen::hasScreen (const String& k)
{
    return k != "eq" && k != "refmatch";
}

float DeviceScreen::val (const char* id)
{
    const auto it = params.find (id);
    return it != params.end() && it->second != nullptr ? it->second->load() : 0.0f;
}

void DeviceScreen::update (float meterValue)
{
    bool changed = false;

    // Meter: instant rise, slow fall, like a needle + scrolling GR history trace.
    if (meterKind != dsp::MeterKind::None)
    {
        const float next = meterKind == dsp::MeterKind::GainReduction ? jmax (meterValue, meter * 0.9f) : meter + 0.3f * (meterValue - meter);
        changed = std::abs (next - meter) > 0.01f || (meterKind == dsp::MeterKind::GainReduction && next > 0.05f);
        meter = next;
        if (meterKind == dsp::MeterKind::GainReduction)
        {
            grHistory[(size_t) grHistPos] = jlimit (0.0f, 24.0f, meter);
            grHistPos = (grHistPos + 1) % (int) grHistory.size();
        }
    }

    if (! extra.empty())
        if (auto* d = processor.getModuleDsp (moduleIndex))
        {
            const int n = d->getExtraData (extra.data(), (int) extra.size());
            if (key == "vocoder")
            {
                extra.resize ((size_t) jmax (8, n));
                if (extra.size() < 32)
                    extra.resize (32, -100.0f);
            }
            changed = true;
        }

    String sig;
    for (const auto& [id, ptr] : params)
        sig << String (ptr != nullptr ? ptr->load() : 0.0f, 3) << ",";
    if (sig != lastSignature)
    {
        lastSignature = sig;
        changed = true;
    }
    if (changed)
        repaint();
}

void DeviceScreen::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (3.0f);
    drawGlass (g, r);
    r = r.reduced (10.0f, 8.0f);
    g.saveState();
    g.reduceClipRegion (r.toNearestInt().expanded (4));
    grid (g, r);

    if (meterKind != dsp::MeterKind::None)
    {
        auto m = r.removeFromRight (jmin (220.0f, r.getWidth() * 0.32f));
        r.removeFromRight (10.0f);
        g.setColour (hud.withAlpha (0.15f));
        g.drawVerticalLine ((int) m.getX() - 5, m.getY(), m.getBottom());
        drawMeter (g, m);
    }
    drawModule (g, r);
    g.restoreState();
}

void DeviceScreen::drawMeter (Graphics& g, Rectangle<float> r)
{
    switch (meterKind)
    {
        case dsp::MeterKind::GainReduction:
        {
            // Scrolling GR history waveform trace behind the classic needle (Pro-C 2 / Pro-L 2 style).
            auto histR = r.reduced (4.0f, 4.0f);
            Path hp;
            const int n = (int) grHistory.size();
            for (int i = 0; i < n; ++i)
            {
                const float gVal = grHistory[(size_t) ((grHistPos + i) % n)];
                const float x = histR.getX() + histR.getWidth() * (float) i / (float) (n - 1);
                const float y = histR.getY() + jlimit (0.0f, 1.0f, gVal / 20.0f) * histR.getHeight();
                if (i == 0) hp.startNewSubPath (x, y);
                else        hp.lineTo (x, y);
            }
            Path hFill (hp);
            hFill.lineTo (histR.getRight(), histR.getY());
            hFill.lineTo (histR.getX(), histR.getY());
            hFill.closeSubPath();
            g.setColour (Colour (0xfff87171).withAlpha (0.20f));
            g.fillPath (hFill);
            g.setColour (Colour (0xfff87171).withAlpha (0.75f));
            g.strokePath (hp, PathStrokeType (1.4f));

            needle (g, r, meter / 20.0f, "GR " + String (meter, 1) + " dB",
                    { { 0.0f, "0" }, { 0.15f, "3" }, { 0.3f, "6" }, { 0.5f, "10" }, { 1.0f, "20" } });
            break;
        }
        case dsp::MeterKind::Cents:
            needle (g, r, 0.5f + meter / 100.0f, (meter >= 0.0f ? "+" : "") + String (meter, 0) + " cent",
                    { { 0.0f, "-50" }, { 0.5f, "0" }, { 1.0f, "+50" } });
            break;
        case dsp::MeterKind::Correlation:
            needle (g, r, 0.5f + meter * 0.5f, "CORR " + String (meter, 2), { { 0.0f, "-1" }, { 0.5f, "0" }, { 1.0f, "+1" } });
            break;
        case dsp::MeterKind::None: break;
    }
}

void DeviceScreen::drawModule (Graphics& g, Rectangle<float> r)
{
    const auto top = r.removeFromTop (16.0f);
    auto head = [&] (const String& s) { text (g, s, top, Justification::topLeft, 12.0f); };
    auto right = [&] (const String& s) { text (g, s, top, Justification::topRight, 12.0f); };
    const auto divisions = StringArray::fromTokens (dsp::divisionChoices, "|", "");
    const auto keys = StringArray::fromTokens (dsp::keyChoices, "|", "");
    const auto scales = StringArray::fromTokens (dsp::scaleChoices, "|", "");
    auto division = [&] (const char* id) { return divisions[jlimit (0, divisions.size() - 1, choice (id))]; };

    if (key == "comp")
    {
        const float thr = val ("comp_threshold"), ratio = val ("comp_ratio"), knee = val ("comp_knee");
        head ("THR " + String (thr, 1) + " dB  " + String (ratio, 1) + ":1");
        transfer (g, r, [&] (float in)
        {
            const float over = in - thr;
            if (over > knee * 0.5f) return thr + over / ratio;
            if (knee > 0.0f && over > -knee * 0.5f) return in + (1.0f / ratio - 1.0f) * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);
            return in;
        });
    }
    else if (key == "glue")
    {
        const float thr = val ("glue_threshold");
        const float ratio = std::array<float, 3> { 2.0f, 4.0f, 10.0f }[(size_t) jlimit (0, 2, choice ("glue_ratio"))];
        head ("THR " + String (thr, 1) + " dB  " + String ((int) ratio) + ":1");
        transfer (g, r, [&] (float in) { return in > thr ? thr + (in - thr) / ratio : in; });
    }
    else if (key == "gate")
    {
        const float thr = val ("gate_threshold"), range = val ("gate_range");
        head ("GATE " + String (thr, 0) + " dB  RANGE " + String (range, 0));
        transfer (g, r, [&] (float in) { return in < thr ? in - range : in; });
    }
    else if (key == "deess")
    {
        const float f = val ("deess_freq"), range = val ("deess_range");
        const bool split = choice ("deess_mode") == 0;
        head (String (f / 1000.0f, 1) + " kHz  " + (split ? "SPLIT" : "WIDE"));
        freqCurve (g, r, [&] (float hz) { return split ? shelfDb (hz, f, -range, true) : -range * 0.5f; }, -24.0f, 3.0f);
        const float x = logX (r, f);
        g.setColour (amber);
        g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
    }
    else if (key == "breath" || key == "denoise" || key == "parallel" || key == "lim")
    {
        String line;
        if (key == "breath") line = utf8 ("H\xc6\xa0I TH\xe1\xbb\x9e -") + String (val ("breath_reduction"), 0) + " dB";
        else if (key == "denoise") line = utf8 ("GI\xe1\xba\xa2M \xe1\xbb\x92N T\xe1\xbb\x90I \xc4\x90" "A ") + String (val ("denoise_reduction"), 0) + " dB";
        else if (key == "parallel") line = "BLEND " + String (val ("parallel_amount"), 0) + " %";
        else line = "CEILING " + String (val ("lim_ceiling"), 1) + " dBTP";
        head (line);
        // Big readout of the live reduction.
        text (g, String (meter, 1) + " dB", r, Justification::centred, jmin (48.0f, r.getHeight() * 0.45f));
        auto bar = r.removeFromBottom (10.0f);
        g.setColour (hud.withAlpha (0.15f));
        g.fillRoundedRectangle (bar, 4.0f);
        g.setColour (amber);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * jlimit (0.0f, 1.0f, meter / 24.0f)), 4.0f);
    }
    else if (key == "trans")
    {
        const float a = val ("trans_attack") / 100.0f, s = val ("trans_sustain") / 100.0f;
        head ("ATTACK " + String (a * 100.0f, 0) + "  SUSTAIN " + String (s * 100.0f, 0));
        Path base, shaped;
        for (float x = 0.0f; x <= r.getWidth(); x += 2.0f)
        {
            const float t = x / r.getWidth();
            const float env = t < 0.05f ? t / 0.05f : std::exp (-(t - 0.05f) * 6.0f);
            const float boost = t < 0.12f ? 1.0f + a * 0.6f * (1.0f - t / 0.12f) : 1.0f;
            const float tail = t > 0.12f ? std::pow (env, 1.0f - s * 0.6f) / jmax (env, 1.0e-4f) : 1.0f;
            const float yb = r.getBottom() - env * r.getHeight() * 0.6f;
            const float ys = r.getBottom() - jmin (1.6f, env * boost * tail) * r.getHeight() * 0.6f;
            if (x < 1.0f) { base.startNewSubPath (r.getX(), yb); shaped.startNewSubPath (r.getX(), ys); }
            else { base.lineTo (r.getX() + x, yb); shaped.lineTo (r.getX() + x, ys); }
        }
        g.setColour (Colours::white.withAlpha (0.3f));
        g.strokePath (base, PathStrokeType (1.2f));
        strokeGlow (g, shaped, hud, 2.0f, 0.3f);
    }
    else if (key == "sat" || key == "amp")
    {
        const bool amp = key == "amp";
        const float drive = amp ? val ("amp_gain") / 100.0f * 30.0f : val ("sat_drive");
        const auto types = amp ? StringArray { "CLEAN", "CRUNCH", "LEAD", "METAL" } : StringArray { "TAPE", "TUBE", "HARD", "FUZZ" };
        const int type = jlimit (0, 3, choice (amp ? "amp_character" : "sat_type"));
        head (types[type] + "  DRIVE " + String (drive, 0) + (amp ? "" : " dB"));
        const float k = 1.0f + Decibels::decibelsToGain (drive) * 0.5f;
        auto tube = r.removeFromLeft (jmin (r.getWidth() * 0.3f, r.getHeight()));
        const float glow = jlimit (0.0f, 1.0f, drive / 30.0f);
        const auto bulb = tube.reduced (tube.getWidth() * 0.15f);
        g.setColour (amber.withAlpha (0.1f + 0.4f * glow));
        g.fillEllipse (bulb);
        g.setColour (amber.withAlpha (0.25f + 0.7f * glow));
        g.fillEllipse (bulb.reduced (bulb.getWidth() * 0.32f));
        g.setColour (amber.withAlpha (0.6f));
        g.drawEllipse (bulb, 1.0f);
        Path p;
        for (int i = 0; i <= 80; ++i)
        {
            const float x = (float) i / 40.0f - 1.0f;
            float y = std::tanh (k * x) / std::tanh (k);
            if (type == 2 || type == 3) y = jlimit (-1.0f, 1.0f, x * k * (type == 3 ? 2.0f : 1.0f)) * (type == 3 ? 0.8f : 1.0f);
            const float px = jmap (x, -1.0f, 1.0f, r.getX(), r.getRight());
            const float py = jmap (y, -1.0f, 1.0f, r.getBottom(), r.getY());
            if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
        }
        g.setColour (hud.withAlpha (0.2f));
        g.drawHorizontalLine ((int) r.getCentreY(), r.getX(), r.getRight());
        strokeGlow (g, p, hud, 2.0f, 0.3f);
    }
    else if (key == "tele")
    {
        const float lo = val ("tele_lowcut"), hi = val ("tele_highcut");
        head ("BAND " + String ((int) lo) + " - " + String (hi / 1000.0f, 1) + " kHz  " + String ((int) val ("tele_bits")) + " BIT");
        freqCurve (g, r, [&] (float hz) { return filterDb (hz, lo, hi, 18.0f); }, -36.0f, 3.0f);
    }
    else if (key == "trackeq")
    {
        const int h = jlimit (1, 8, (int) std::lround (val ("trackeq_harmonic")));
        const float gain = val ("trackeq_gain");
        head (utf8 ("H\xc3\x80I ") + String (h) + "  " + (gain >= 0.0f ? "+" : "") + String (gain, 1) + " dB");
        const float f0 = 180.0f;
        for (int k = 1; k <= 10; ++k)
        {
            const float x = logX (r, f0 * (float) k, 100.0f, 4000.0f);
            const bool lit = k == h;
            const float bh = r.getHeight() * (lit ? jlimit (0.15f, 1.0f, 0.55f + gain / 36.0f) : 0.55f / std::sqrt ((float) k));
            g.setColour (lit ? amber : hud.withAlpha (0.7f));
            g.fillRoundedRectangle (x - 3.0f, r.getBottom() - bh, 6.0f, bh, 2.0f);
        }
    }
    else if (key == "delay" || key == "throw")
    {
        const bool dly = key == "delay";
        const float fb = (dly ? val ("delay_feedback") : val ("throw_feedback")) / 100.0f;
        const String time = dly && val ("delay_sync") < 0.5f ? String ((int) val ("delay_time")) + " ms" : division (dly ? "delay_division" : "throw_division");
        head ("ECHO " + time + "  FB " + String (fb * 100.0f, 0) + "%");
        if (dly)
        {
            const float lo = val ("delay_lowcut"), hi = val ("delay_highcut");
            right (String ((int) lo) + " Hz - " + String (hi / 1000.0f, 1) + " kHz");
            freqCurve (g, r, [&] (float hz) { return filterDb (hz, lo, hi); }, -30.0f, 3.0f, true, hud.withAlpha (0.5f));
        }
        else
        {
            right (StringArray { "CLEAN", "TELEPHONE", "DARK" }[jlimit (0, 2, choice ("throw_tone"))]);
        }
        const float beats = (float) dsp::divisionBeats (choice (dly ? "delay_division" : "throw_division"));
        const float spacing = jlimit (14.0f, r.getWidth() / 3.0f, r.getWidth() * 0.12f * beats);
        echoTaps (g, r, spacing, jmax (0.2f, fb), dly && val ("delay_pingpong") > 0.5f);
    }
    else if (key == "reverb")
    {
        const float pre = val ("reverb_predelay") / 1000.0f, decay = val ("reverb_decay"), size = val ("reverb_size") / 100.0f;
        head ("DECAY " + String (decay, 1) + " s  PRE " + String ((int) (pre * 1000.0f)) + " ms");
        const float span = jmax (2.0f, decay * 1.4f);
        auto px = [&] (float t) { return r.getX() + r.getWidth() * t / span; };
        Path p;
        p.startNewSubPath (r.getX(), r.getBottom());
        p.lineTo (px (pre), r.getBottom());
        for (int i = 0; i <= 120; ++i)
        {
            const float t = pre + (span - pre) * (float) i / 120.0f;
            p.lineTo (px (t), r.getBottom() - r.getHeight() * 0.85f * std::exp (-(t - pre) * 6.9f / decay));
        }
        p.lineTo (r.getRight(), r.getBottom());
        p.closeSubPath();
        g.setColour (hud.withAlpha (0.14f));
        g.fillPath (p);
        strokeGlow (g, p, hud, 1.4f, 0.2f);
        g.setColour (Colours::white.withAlpha (0.7f));
        for (int i = 0; i < 8; ++i)
        {
            const float t = pre + (0.004f + 0.01f * size) * (float) i;
            g.drawVerticalLine ((int) px (t), r.getBottom() - r.getHeight() * (0.8f - 0.07f * (float) i), r.getBottom());
        }
    }
    else if (key == "doubler")
    {
        const float width = val ("doubler_width") / 100.0f, detune = val ("doubler_detune");
        head ("DETUNE " + String (detune, 0) + " cent  " + String ((int) val ("doubler_delay")) + " ms");
        const auto c = r.getCentre();
        const float spread = r.getWidth() * 0.42f * width;
        for (int s : { -1, 1 })
        {
            const auto dot = Rectangle<float> (22.0f, 22.0f).withCentre ({ c.x + spread * (float) s, c.y });
            g.setColour (violet.withAlpha (0.3f));
            g.fillEllipse (dot.expanded (6.0f));
            g.setColour (violet);
            g.drawEllipse (dot, 2.0f);
        }
        g.setColour (Colours::white);
        g.fillEllipse (Rectangle<float> (12.0f, 12.0f).withCentre (c));
        text (g, "L", r, Justification::centredLeft);
        text (g, "R", r, Justification::centredRight);
    }
    else if (key == "duck")
    {
        const float depth = val ("duck_depth") / 100.0f, rel = val ("duck_release") / 100.0f, curve = val ("duck_curve") / 100.0f;
        const bool sc = choice ("duck_source") == 1;
        head ((sc ? String ("SIDECHAIN") : division ("duck_division")) + "  DEPTH " + String (depth * 100.0f, 0) + "%");
        const int beats = 4;
        const float bw = r.getWidth() / (float) beats;
        Path p;
        for (float x = 0.0f; x <= r.getWidth(); x += 2.0f)
        {
            const float t = std::fmod (x / bw, 1.0f);
            const float u = jlimit (0.0f, 1.0f, t / jmax (0.05f, rel));
            const float shape = std::pow (u, 0.4f + curve * 2.0f);
            const float gain = 1.0f - depth * (1.0f - shape);
            const float y = r.getY() + 6.0f + (1.0f - gain) * (r.getHeight() - 12.0f);
            if (x < 1.0f) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + x, y);
        }
        for (int b = 0; b < beats; ++b)
        {
            g.setColour (Colour (0xffffd24a).withAlpha (0.35f));
            g.drawVerticalLine ((int) (r.getX() + bw * (float) b), r.getY(), r.getBottom());
        }
        Path fill (p);
        fill.lineTo (r.getRight(), r.getBottom());
        fill.lineTo (r.getX(), r.getBottom());
        fill.closeSubPath();
        g.setColour (hud.withAlpha (0.12f));
        g.fillPath (fill);
        strokeGlow (g, p, hud, 2.0f, 0.3f);
    }
    else if (key == "rfilter")
    {
        const int shape = jlimit (0, 5, choice ("rfilter_shape"));
        const float depth = val ("rfilter_depth") / 100.0f;
        head (StringArray { "LOW-PASS", "HIGH-PASS", "BAND-PASS" }[jlimit (0, 2, choice ("rfilter_type"))] + "  " + division ("rfilter_division"));
        right (String ((int) val ("rfilter_cutoff")) + " Hz");
        Path p;
        for (float x = 0.0f; x <= r.getWidth(); x += 2.0f)
        {
            const float t = std::fmod (x / (r.getWidth() / 2.0f), 1.0f);
            float y = 0.0f;
            switch (shape)
            {
                case 0: y = std::sin (t * MathConstants<float>::twoPi); break;
                case 1: y = 1.0f - 4.0f * std::abs (t - 0.5f); break;
                case 2: y = 2.0f * t - 1.0f; break;
                case 3: y = 1.0f - 2.0f * t; break;
                case 4: y = t < 0.5f ? 1.0f : -1.0f; break;
                default: y = std::sin (std::floor (t * 8.0f) * 2.3f); break;
            }
            const float py = r.getCentreY() - y * depth * r.getHeight() * 0.42f;
            if (x < 1.0f) p.startNewSubPath (r.getX(), py); else p.lineTo (r.getX() + x, py);
        }
        strokeGlow (g, p, hud, 2.0f, 0.3f);
    }
    else if (key == "tune")
    {
        const int k = jlimit (0, 11, choice ("tune_key")), sc = jlimit (0, scales.size() - 1, choice ("tune_scale"));
        head (keys[k] + " " + scales[sc].toUpperCase());
        right (StringArray { "NATURAL", "HARD", "ORNAMENT" }[jlimit (0, 2, choice ("tune_mode"))]);
        const int mask = dsp::scaleMask (sc);
        keyboard (g, r.reduced (0.0f, 4.0f), [&] (int n)
        {
            const int pc = n % 12;
            if (! dsp::noteInScale (pc, k, mask))
                return Colour (0xff2a3238);
            return pc == k ? amber : hud;
        }, 24);
    }
    else if (key == "harmony")
    {
        const int k = jlimit (0, 11, choice ("harm_key")), sc = jlimit (0, scales.size() - 1, choice ("harm_scale"));
        const int mode = jlimit (0, 2, choice ("harm_mode"));
        head (keys[k] + " " + scales[sc].toUpperCase());
        right (StringArray { "SCALE", "SEMITONES", "MIDI" }[mode]);
        auto circle = r.removeFromLeft (jmin (r.getWidth() * 0.45f, r.getHeight() * 1.6f));
        const auto c = circle.getCentre();
        const float R = jmin (circle.getWidth(), circle.getHeight()) * 0.45f;
        g.setColour (hud.withAlpha (0.35f));
        g.drawEllipse (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (c), 1.0f);
        g.setColour (Colours::white);
        g.fillEllipse (Rectangle<float> (10.0f, 10.0f).withCentre (c));
        const int rootIdx = k <= 5 ? 12 + k : k;
        std::vector<int> lit { rootIdx };
        const int mask = dsp::scaleMask (sc);
        for (int v = 1; v <= 8; ++v)
        {
            const String p = "harm_v" + String (v) + "_";
            if (val ((p + "on").toRawUTF8()) < 0.5f)
                continue;
            const int interval = (int) std::lround (val ((p + "interval").toRawUTF8()));
            const float pan = val ((p + "pan").toRawUTF8()) / 100.0f;
            const float lvl = Decibels::decibelsToGain (val ((p + "level").toRawUTF8()));
            const float rr = R * jlimit (0.25f, 1.0f, 0.3f + (float) std::abs (interval) / 24.0f * 0.7f);
            const float a = pan * MathConstants<float>::halfPi + (interval < 0 ? MathConstants<float>::pi : 0.0f);
            const Point<float> pt (c.x + rr * std::sin (a), c.y - rr * std::cos (a));
            g.setColour (hud.withAlpha (0.3f));
            g.drawLine ({ c, pt }, 1.0f);
            const auto dot = Rectangle<float> (22.0f, 22.0f).withCentre (pt);
            g.setColour (Colour (0xff04161b));
            g.fillEllipse (dot);
            g.setColour (violet.withAlpha (0.4f + 0.6f * jlimit (0.0f, 1.0f, lvl * 2.0f)));
            g.drawEllipse (dot, 2.0f);
            text (g, (interval > 0 ? "+" : "") + String (interval), dot, Justification::centred, 10.0f);
            if (mode != 2)
                lit.push_back (rootIdx + (mode == 0 ? dsp::shiftByScaleDegrees (60 + k, interval, k, mask) - (60 + k) : interval));
        }
        keyboard (g, r.reduced (8.0f, r.getHeight() * 0.15f), [&] (int n)
        {
            return std::find (lit.begin(), lit.end(), n) != lit.end() ? (n == rootIdx ? Colours::white : hud) : Colour (0xffcfd8dc);
        });
    }
    else if (key == "formant")
    {
        const float pitch = val ("formant_pitch"), formant = val ("formant_formant");
        head ("PITCH " + String (pitch, 1) + " st  FORMANT " + String (formant, 1) + " st");
        right (formant < -0.5f ? utf8 ("D\xc3\x80Y, T\xe1\xbb\x90I") : formant > 0.5f ? utf8 ("M\xe1\xbb\x8eNG, S\xc3\x81NG") : utf8 ("GI\xe1\xbb\xae NGUY\xc3\x8aN"));
        const float shift = std::pow (2.0f, formant / 12.0f);
        auto voice = [&] (float hz, float s)
        {
            float a = 0.0f;
            for (auto [f, gdb] : { std::pair { 500.0f, 0.0f }, std::pair { 1500.0f, -4.0f }, std::pair { 2500.0f, -8.0f }, std::pair { 3500.0f, -12.0f } })
                a += Decibels::decibelsToGain (gdb) * std::exp (-std::pow (std::log (hz / (f * s)) * 5.0f, 2.0f));
            return Decibels::gainToDecibels (a + 0.01f);
        };
        freqCurve (g, r, [&] (float hz) { return voice (hz, 1.0f); }, -40.0f, 3.0f, false, Colours::white.withAlpha (0.35f));
        freqCurve (g, r, [&] (float hz) { return voice (hz, shift); }, -40.0f, 3.0f);
    }
    else if (key == "vocoder")
    {
        const int mode = jlimit (0, 3, choice ("vocoder_carrier"));
        const int bands = 8 * (1 + jlimit (0, 3, choice ("vocoder_bands")));
        head (String (bands) + " BANDS  " + StringArray { "PITCH", "MIDI", "SIDECHAIN", "NOISE" }[mode]);
        if (mode == 0)
            right (StringArray { "UNISON", "OCTAVE", "FIFTH", "MAJOR", "MINOR" }[jlimit (0, 4, choice ("vocoder_chord"))]);
        const float bw = r.getWidth() / (float) bands;
        for (int b = 0; b < bands; ++b)
        {
            const float db = b < (int) extra.size() ? extra[(size_t) b] : -100.0f;
            const float t = jlimit (0.03f, 1.0f, jmap (db, -60.0f, -6.0f, 0.0f, 1.0f));
            const auto bar = Rectangle<float> (r.getX() + bw * (float) b + 1.5f, r.getBottom() - r.getHeight() * t, bw - 3.0f, r.getHeight() * t);
            g.setColour (violet.withAlpha (0.45f + 0.55f * t));
            g.fillRoundedRectangle (bar, 2.0f);
        }
    }
    else if (key == "imager")
    {
        const float width = val ("imager_width") / 100.0f;
        const float corr = extra.size() >= 2 ? extra[0] : 1.0f;
        const float anti = extra.size() >= 2 ? extra[1] : 0.0f;
        head ("WIDTH " + String (width * 100.0f, 0) + "%" + (val ("imager_bass_mono") > 0.5f ? "  BASS MONO " + String ((int) val ("imager_mono_freq")) + " Hz" : String()));
        right ("CORR " + String (corr, 2) + "  ANTI " + String ((int) std::lround (anti)) + "%");
        const Point<float> c (r.getCentreX(), r.getBottom());
        const float R = jmin (r.getWidth() * 0.48f, r.getHeight() * 0.95f);
        // Red anti-phase danger sectors on outer wings
        Path antiL, antiR;
        antiL.addPieSegment (c.x - R, c.y - R, R * 2.0f, R * 2.0f, -MathConstants<float>::halfPi, -MathConstants<float>::pi * 0.25f, 0.0f);
        antiR.addPieSegment (c.x - R, c.y - R, R * 2.0f, R * 2.0f, MathConstants<float>::pi * 0.25f, MathConstants<float>::halfPi, 0.0f);
        g.setColour (colours::hot.withAlpha (0.14f));
        g.fillPath (antiL); g.fillPath (antiR);
        const float spread = jlimit (0.05f, 1.0f, width * 0.5f) * MathConstants<float>::halfPi;
        Path fan;
        fan.startNewSubPath (c);
        fan.addCentredArc (c.x, c.y, R, R, 0.0f, -spread, spread, false);
        fan.closeSubPath();
        g.setColour ((anti > 20.0f ? colours::hot : hud).withAlpha (0.20f));
        g.fillPath (fan);
        strokeGlow (g, fan, anti > 20.0f ? colours::hot : hud, 1.4f, 0.2f);
        Path half;
        half.addCentredArc (c.x, c.y, R, R, 0.0f, -MathConstants<float>::halfPi, MathConstants<float>::halfPi, true);
        g.setColour (hud.withAlpha (0.3f));
        g.strokePath (half, PathStrokeType (1.0f));
    }
    else if (key == "unmask")
    {
        const float amount = val ("unmask_amount") / 100.0f;
        const bool presence = choice ("unmask_focus") == 1;
        const bool barkCast = choice ("unmask_mode") == 1;
        head (String (barkCast ? "24 BARK CAST  " : "6 BAND UNMASK  ") + String (amount * 100.0f, 0) + "%");
        right (presence ? "PRESENCE" : "FULL");
        if (barkCast)
        {
            const auto barBox = r.withTrimmedTop (18.0f);
            const float bw = barBox.getWidth() / 24.0f;
            for (int b = 0; b < 24; ++b)
            {
                const float dipDb = b < (int) extra.size() ? std::abs (extra[(size_t) b]) : 0.0f;
                const float frac = jlimit (0.05f, 1.0f, dipDb / 10.0f);
                auto col = Rectangle<float> (barBox.getX() + (float) b * bw + 1.0f, barBox.getY(), jmax (2.0f, bw - 2.0f), barBox.getHeight());
                g.setColour (Colour (0xff0c141c));
                g.fillRoundedRectangle (col, 2.0f);
                auto dip = col.withHeight (col.getHeight() * frac);
                g.setGradientFill (ColourGradient (amber, dip.getX(), dip.getY(), amber.withAlpha (0.25f), dip.getX(), dip.getBottom(), false));
                g.fillRoundedRectangle (dip, 2.0f);
            }
        }
        else
        {
            freqCurve (g, r, [&] (float hz)
            {
                const float lo = presence ? 1500.0f : 250.0f;
                return -8.0f * amount * (hz > lo && hz < 8000.0f ? 1.0f : 0.0f) * std::exp (-std::pow (std::log2 (hz / (presence ? 3000.0f : 1500.0f)) * 0.5f, 2.0f));
            }, -12.0f, 2.0f);
        }
    }
    else if (key == "mband")
    {
        const float xl = val ("mband_xlow"), xh = val ("mband_xhigh");
        head ("X " + String ((int) xl) + " Hz / " + String (xh / 1000.0f, 1) + " kHz");
        const float x1 = logX (r, xl), x2 = logX (r, xh);
        const std::array<float, 3> gains { val ("mband_low_gain"), val ("mband_mid_gain"), val ("mband_high_gain") };
        const std::array<float, 4> edges { r.getX(), x1, x2, r.getRight() };
        for (int b = 0; b < 3; ++b)
        {
            const auto col = Rectangle<float> (edges[(size_t) b] + 2.0f, r.getY(), edges[(size_t) b + 1] - edges[(size_t) b] - 4.0f, r.getHeight());
            g.setColour (hud.withAlpha (0.08f + 0.05f * (float) b));
            g.fillRoundedRectangle (col, 4.0f);
            const float y = mapY (col, gains[(size_t) b], -12.0f, 12.0f);
            g.setColour (amber);
            g.drawLine (col.getX() + 6.0f, y, col.getRight() - 6.0f, y, 2.0f);
            text (g, StringArray { "LOW", "MID", "HIGH" }[b], col.reduced (6.0f), Justification::topLeft, 11.0f);
        }
    }
    else if (key == "mseq")
    {
        head ("MID / SIDE");
        auto mid = [&] (float hz)
        {
            return shelfDb (hz, val ("mseq_mid_low_freq"), val ("mseq_mid_low_gain"), false)
                   + peakDb (hz, val ("mseq_mid_bell_freq"), val ("mseq_mid_bell_gain"), 1.0f)
                   + shelfDb (hz, val ("mseq_mid_high_freq"), val ("mseq_mid_high_gain"), true);
        };
        auto side = [&] (float hz)
        {
            return filterDb (hz, val ("mseq_side_lowcut"), 40000.0f)
                   + peakDb (hz, val ("mseq_side_bell_freq"), val ("mseq_side_bell_gain"), 1.0f)
                   + shelfDb (hz, val ("mseq_side_high_freq"), val ("mseq_side_high_gain"), true);
        };
        freqCurve (g, r, side, -15.0f, 15.0f, false, violet);
        freqCurve (g, r, mid, -15.0f, 15.0f, false);
        text (g, "MID", r, Justification::bottomLeft, 11.0f);
        text (g, "SIDE", r, Justification::bottomRight, 11.0f, violet);
    }
    else if (key == "dither")
    {
        const auto bits = StringArray { "24", "20", "16", "12", "8" }[jlimit (0, 4, choice ("dither_bits"))];
        const auto curve = StringArray { "BASIC", "WEIGHTED", "OPTIMIZED" }[jlimit (0, 2, choice ("dither_curve"))];
        head (val ("dither_shaping") > 0.5f ? ("NOISE SHAPING · " + curve) : "FLAT TPDF");
        text (g, bits + " BIT", r, Justification::centred, jmin (54.0f, r.getHeight() * 0.5f));
    }
    else if (key == "denoise")
    {
        const float rec = val ("denoise_recover_highs");
        const float hHz = val ("denoise_highs_freq");
        head ("REDUCE -" + String (val ("denoise_reduction"), 0) + " dB  RECOVER HIGHS +" + String (rec, 0) + "%");
        right (val ("denoise_delta") > 0.5f ? "DELTA" : (val ("denoise_declip") > 0.5f ? "DE-CLIP ON" : "STFT"));
        freqCurve (g, r.withTrimmedTop (14.0f), [rec, hHz] (float hz)
        {
            return shelfDb (hz, hHz, rec * 0.06f, true);
        }, -6.0f, 9.0f, true, amber);
    }
    else if (key == "deplosive")
    {
        const float amt = val ("deplosive_amount");
        const float fc = val ("deplosive_freq");
        const bool autoPh = val ("deplosive_phase_auto") > 0.5f;
        head ("DE-PLOSIVE " + String (amt, 0) + "% <" + String ((int) fc) + " Hz");
        right (autoPh ? "AUTO PHASE ROTATION" : ("PHASE " + String ((int) val ("deplosive_phase_deg")) + " deg"));
        freqCurve (g, r.withTrimmedTop (14.0f), [amt, fc] (float hz)
        {
            return hz < fc ? -amt * 0.14f * (1.0f - hz / fc) : 0.0f;
        }, -15.0f, 3.0f, true, amber);
    }
    else if (key == "rider")
    {
        head ("TARGET " + String (val ("rider_target"), 0) + " dB  +/-" + String (val ("rider_range"), 0) + " dB");
        needle (g, r.withTrimmedTop (14.0f), jlimit (0.0f, 1.0f, meter / 12.0f), "RIDE",
                { { 0.0f, "0" }, { 0.5f, "6" }, { 1.0f, "12" } });
    }
    else if (key == "opto")
    {
        head (choice ("opto_mode") == 1 ? "LIMIT · 2-STAGE" : "COMP · 2-STAGE");
        needle (g, r.withTrimmedTop (14.0f), jlimit (0.0f, 1.0f, meter / 20.0f), "GR dB",
                { { 0.0f, "0" }, { 0.5f, "-10" }, { 1.0f, "-20" } });
    }
    else if (key == "air")
    {
        static constexpr float airHz[5] = { 2500.0f, 5000.0f, 10000.0f, 20000.0f, 40000.0f };
        const float fc = airHz[jlimit (0, 4, choice ("air_band"))];
        const float ag = val ("air_gain"), sg = val ("air_sub");
        head ("AIR " + String (fc / 1000.0f, 1) + " kHz  +" + String (ag, 1) + " dB");
        freqCurve (g, r.withTrimmedTop (14.0f), [fc, ag, sg] (float hz)
        {
            return shelfDb (hz, 65.0f, sg, false) + shelfDb (hz, jmin (fc, 19000.0f), ag, true);
        }, -3.0f, 15.0f, true, amber);
    }
    else if (key == "clipper")
    {
        const float drv = std::pow (10.0f, val ("clip_drive") / 20.0f);
        const float ceil = std::pow (10.0f, val ("clip_ceiling") / 20.0f);
        const float soft = val ("clip_soft") / 100.0f;
        head ("DRIVE +" + String (val ("clip_drive"), 1) + " dB  CEIL " + String (val ("clip_ceiling"), 1) + " dB");
        transfer (g, r.withTrimmedTop (14.0f), [drv, ceil, soft] (float inDb)
        {
            const float x = std::pow (10.0f, inDb / 20.0f) * drv;
            const float ks = ceil * (1.0f - 0.5f * soft);
            float y = x;
            if (x > ks)
                y = soft < 0.01f ? std::min (x, ceil) : ks + (ceil - ks) * std::tanh ((x - ks) / std::max (1.0e-5f, ceil - ks));
            return 20.0f * std::log10 (std::max (y, 1.0e-4f));
        });
    }
}
} // namespace ttmix::ui
