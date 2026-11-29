// DSP checks for TT Mix. Exit code 0 = all passed.

#include "dsp/Compressor.h"
#include "dsp/EqModule.h"
#include "dsp/Limiter.h"
#include "dsp/LoudnessMeter.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace ttmix::dsp;

namespace
{
int failures = 0;

void check (bool ok, const char* name, double value)
{
    std::printf ("[%s] %s (%.4f)\n", ok ? "PASS" : "FAIL", name, value);
    if (! ok)
        ++failures;
}

std::vector<std::vector<float>> sine (int channels, int samples, double sr, double freq, double amplitude)
{
    std::vector<std::vector<float>> out ((size_t) channels, std::vector<float> ((size_t) samples));
    for (int i = 0; i < samples; ++i)
    {
        const float v = (float) (amplitude * std::sin (2.0 * BiquadCoeffs::pi * freq * i / sr));
        for (auto& ch : out)
            ch[(size_t) i] = v;
    }
    return out;
}

std::vector<float*> pointers (std::vector<std::vector<float>>& data)
{
    std::vector<float*> p;
    for (auto& ch : data)
        p.push_back (ch.data());
    return p;
}

double peakOf (const std::vector<float>& v, size_t from = 0)
{
    double m = 0.0;
    for (size_t i = from; i < v.size(); ++i)
        m = std::max (m, (double) std::abs (v[i]));
    return m;
}

void testEqFlatIsTransparent()
{
    EqModule::Settings s {};
    const float freqs[] = { 30, 100, 250, 1000, 3000, 6000, 10000, 20000 };
    for (int b = 0; b < EqModule::numBands; ++b)
        s[(size_t) b] = { EqModule::bandHasGain (b), freqs[b], 0.0f, 0.707f };

    double worst = 0.0;
    for (double f = 20.0; f < 20000.0; f *= 1.1)
        worst = std::max (worst, std::abs (EqModule::magnitudeDb (s, 48000.0, f)));
    check (worst < 0.01, "EQ: all gains at 0 dB is flat", worst);

    s[3] = { true, 1000.0f, 6.0f, 1.0f };
    const double at1k = EqModule::magnitudeDb (s, 48000.0, 1000.0);
    check (std::abs (at1k - 6.0) < 0.05, "EQ: +6 dB peak at 1 kHz", at1k);

    s[0] = { true, 100.0f, 0.0f, 0.707f };
    const double at20 = EqModule::magnitudeDb (s, 48000.0, 20.0);
    check (at20 < -20.0, "EQ: high-pass at 100 Hz cuts 20 Hz by more than 20 dB", at20);

    // Processed signal matches the drawn curve: 1 kHz sine through +6 dB peak.
    EqModule eq;
    eq.prepare (48000.0);
    eq.setTarget (s);
    auto data = sine (2, 48000, 48000.0, 1000.0, 0.25);
    auto p = pointers (data);
    eq.process (p.data(), 2, 48000);
    const double gainDb = 20.0 * std::log10 (peakOf (data[0], 24000) / 0.25);
    check (std::abs (gainDb - 6.0) < 0.2, "EQ: processed 1 kHz sine gains about 6 dB", gainDb);
}

void testCompressor()
{
    Compressor::Params p;
    p.thresholdDb = -20.0f;
    p.ratio = 4.0f;
    p.kneeDb = 0.0f;
    const float gr = Compressor::gainReductionDb (-8.0f, p);
    check (std::abs (gr - 9.0f) < 1.0e-4f, "Compressor: 12 dB over at 4:1 reduces 9 dB", gr);

    p.kneeDb = 6.0f;
    const float grKnee = Compressor::gainReductionDb (-20.0f, p);
    check (grKnee > 0.0f && grKnee < 1.5f, "Compressor: soft knee is gentle at threshold", grKnee);

    Compressor comp;
    p.kneeDb = 0.0f;
    p.attackMs = 1.0f;
    p.releaseMs = 50.0f;
    comp.prepare (48000.0);
    comp.setParams (p);
    auto data = sine (2, 48000, 48000.0, 1000.0, std::pow (10.0, -8.0 / 20.0));
    auto ptr = pointers (data);
    comp.process (ptr.data(), 2, 48000);
    const double outDb = 20.0 * std::log10 (peakOf (data[0], 24000));
    check (std::abs (outDb - (-17.0)) < 1.0, "Compressor: -8 dBFS sine settles near -17 dBFS", outDb);
}

void testLimiter()
{
    const double sr = 48000.0;
    Limiter lim;
    lim.prepare (sr, 2);
    Limiter::Params p;
    p.ceilingDb = -1.0f;
    p.inputGainDb = 12.0f;
    lim.setParams (p);
    lim.prepare (sr, 2);

    const int n = 96000;
    std::vector<std::vector<float>> data (2, std::vector<float> ((size_t) n));
    unsigned seed = 1;
    for (int i = 0; i < n; ++i)
    {
        seed = seed * 1664525u + 1013904223u;
        const float noise = ((float) (seed >> 8) / 16777216.0f) * 2.0f - 1.0f;
        const float burst = (i % 4800 == 0) ? 0.99f : 0.0f;
        data[0][(size_t) i] = 0.5f * noise + burst;
        data[1][(size_t) i] = -0.5f * noise - burst;
    }

    auto ptr = pointers (data);
    for (int start = 0; start < n; start += 512)
    {
        float* block[2] = { ptr[0] + start, ptr[1] + start };
        lim.process (block, 2, std::min (512, n - start));
    }

    const double ceiling = std::pow (10.0, -1.0 / 20.0);
    const double peak = std::max (peakOf (data[0]), peakOf (data[1]));
    check (peak <= ceiling + 1.0e-6, "Limiter: output never exceeds -1 dBFS ceiling", 20.0 * std::log10 (peak));
    check (lim.getLatencySamples() == 72, "Limiter: latency is 1.5 ms at 48 kHz", lim.getLatencySamples());

    // Off: just a delay, signal untouched.
    Limiter off;
    off.prepare (sr, 1);
    Limiter::Params po;
    po.enabled = false;
    off.setParams (po);
    off.prepare (sr, 1);
    std::vector<float> impulse (256, 0.0f);
    impulse[0] = 0.9f;
    float* ip = impulse.data();
    off.process (&ip, 1, 256);
    const int lat = off.getLatencySamples();
    check (std::abs (impulse[(size_t) lat] - 0.9f) < 1.0e-6f, "Limiter: bypassed path is a clean delay", impulse[(size_t) lat]);
}

void testLoudness()
{
    // EBU Tech 3341: 1 kHz stereo sine at -23 dBFS reads -23 LUFS.
    const double sr = 48000.0;
    LoudnessMeter meter;
    meter.prepare (sr, 512, 2);
    auto data = sine (2, (int) sr * 10, sr, 1000.0, std::pow (10.0, -23.0 / 20.0));
    auto ptr = pointers (data);
    const int n = (int) data[0].size();
    for (int start = 0; start < n; start += 512)
    {
        const float* block[2] = { ptr[0] + start, ptr[1] + start };
        meter.process (block, 2, std::min (512, n - start));
    }

    check (std::abs (meter.getIntegratedLufs() - (-23.0f)) < 0.1f, "Loudness: integrated -23 LUFS", meter.getIntegratedLufs());
    check (std::abs (meter.getShortTermLufs() - (-23.0f)) < 0.1f, "Loudness: short-term -23 LUFS", meter.getShortTermLufs());
    check (std::abs (meter.getMomentaryLufs() - (-23.0f)) < 0.1f, "Loudness: momentary -23 LUFS", meter.getMomentaryLufs());
    check (std::abs (meter.getTruePeakDb() - (-23.0f)) < 0.3f, "Loudness: true peak about -23 dBTP", meter.getTruePeakDb());
}
} // namespace

int main()
{
    testEqFlatIsTransparent();
    testCompressor();
    testLimiter();
    testLoudness();

    std::printf (failures == 0 ? "All DSP tests passed\n" : "%d DSP test(s) failed\n", failures);
    return failures == 0 ? 0 : 1;
}
