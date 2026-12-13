#include "Stretch.h"
#include "Slicer.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>

namespace ttmix::sampler
{
namespace
{
    constexpr double pi = 3.14159265358979323846;
    constexpr double twoPi = 2.0 * pi;

    double princarg (double p) { return p - twoPi * std::floor ((p + pi) / twoPi); }

    // 16-tap Blackman-Harris band-limited sinc when pitching upward (inc > 1.05), else Hermite.
    float readAt (const std::vector<float>& x, double pos, double inc = 1.0)
    {
        const auto n = (int64_t) x.size();
        const auto i = (int64_t) std::floor (pos);
        if (i < -8 || i > n + 8)
            return 0.0f;
        auto s = [&x, n] (int64_t k) { return k >= 0 && k < n ? x[(size_t) k] : 0.0f; };
        const double frac = pos - (double) i;
        if (inc > 1.05)
        {
            constexpr int half = 16;
            const double fc = std::min (0.84, 0.80 / inc);
            double sum = 0.0, wSum = 0.0;
            for (int k = -half + 1; k <= half; ++k)
            {
                const double dx = (double) k - frac;
                const double u = (dx + (double) half) / (double) (2 * half);
                if (u <= 0.0 || u >= 1.0)
                    continue;
                const double win = 0.35875 - 0.48829 * std::cos (twoPi * u)
                                 + 0.14128 * std::cos (2.0 * twoPi * u)
                                 - 0.01168 * std::cos (3.0 * twoPi * u);
                const double arg = pi * fc * dx;
                const double sc = std::abs (arg) < 1.0e-7 ? fc : (std::sin (arg) / (pi * dx));
                const double w = sc * win;
                sum += (double) s (i + k) * w;
                wSum += w;
            }
            return wSum > 1.0e-9 ? (float) (sum / wSum) : s (i);
        }
        const float t = (float) frac;
        const float xm1 = s (i - 1), x0 = s (i), x1 = s (i + 1), x2 = s (i + 2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    std::vector<float> mixToMono (const std::vector<float>* in, int numChannels, int64_t length)
    {
        std::vector<float> m ((size_t) length, 0.0f);
        for (int c = 0; c < numChannels; ++c)
            for (size_t i = 0; i < (size_t) length; ++i)
                m[i] += in[c][i] / (float) numChannels;
        return m;
    }

    // Overlap-added output divided by the window sum where the windows overlap more than once.
    void normalise (std::vector<float>* out, int numChannels, const std::vector<float>& wsum, float floor)
    {
        for (int c = 0; c < numChannels; ++c)
            for (size_t i = 0; i < out[c].size(); ++i)
                out[c][i] /= std::max (floor, wsum[i]);
    }

    // ---- Giu tong: 8x-overlap phase vocoder, identity phase locking, phase reset on transients
    void renderTonal (const std::vector<float>* in, int numChannels, int64_t length, double timeRatio, double pitch,
                      std::vector<float>* out)
    {
        constexpr int order = 11, n = 1 << order, bins = n / 2 + 1, hs = n / 8;
        const double stretch = timeRatio * pitch; // the vocoder stretches; resampling then moves the pitch
        const double ha = hs / stretch;
        const auto pvLength = (int64_t) std::ceil ((double) length * stretch);

        juce::dsp::FFT fft (order);
        std::vector<float> window ((size_t) n);
        for (int i = 0; i < n; ++i)
            window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (twoPi * i / n));

        const auto mid = mixToMono (in, numChannels, length);
        std::vector<float> acc[2], wsum ((size_t) pvLength + n, 0.0f);
        for (int c = 0; c < numChannels; ++c)
            acc[c].assign ((size_t) pvLength + n, 0.0f);

        std::vector<float> bufMid ((size_t) n * 2), bufCh ((size_t) n * 2);
        std::vector<double> mag ((size_t) bins), phi ((size_t) bins), theta ((size_t) bins, 0.0),
            prevPhi ((size_t) bins, 0.0), prevLog ((size_t) bins, 0.0);
        std::vector<int> peaks, owner ((size_t) bins);
        double fluxAverage = 0.0;
        int64_t prevStart = 0;

        auto fill = [&] (std::vector<float>& buf, const float* src, int64_t start) {
            std::fill (buf.begin(), buf.end(), 0.0f);
            for (int i = 0; i < n; ++i)
            {
                const int64_t k = start + i;
                if (k >= 0 && k < length)
                    buf[(size_t) i] = src[k] * window[(size_t) i];
            }
        };

        for (int64_t m = 0;; ++m)
        {
            const double anaPos = (double) m * ha;
            if (anaPos > (double) length + n / 2)
                break;
            const int64_t start = (int64_t) std::llround (anaPos) - n / 2;
            const int64_t outStart = m * hs - n / 2;

            fill (bufMid, mid.data(), start);
            fft.performRealOnlyForwardTransform (bufMid.data(), true);
            double flux = 0.0, peakMag = 0.0;
            for (int k = 0; k < bins; ++k)
            {
                const double re = bufMid[(size_t) k * 2], im = bufMid[(size_t) k * 2 + 1];
                mag[(size_t) k] = std::sqrt (re * re + im * im);
                phi[(size_t) k] = std::atan2 (im, re);
                const double lg = std::log1p (100.0 * mag[(size_t) k]);
                flux += std::max (0.0, lg - prevLog[(size_t) k]);
                prevLog[(size_t) k] = lg;
                peakMag = std::max (peakMag, mag[(size_t) k]);
            }

            // A hit: start the phases again from the input so the attack stays sharp.
            const bool reset = m == 0 || (flux > 2.5 * fluxAverage && flux > 1.0);
            fluxAverage = m == 0 ? flux : 0.9 * fluxAverage + 0.1 * flux;

            if (reset)
                for (int k = 0; k < bins; ++k) theta[(size_t) k] = phi[(size_t) k];
            else
            {
                const double hop = (double) (start - prevStart);
                peaks.clear();
                for (int k = 2; k < bins - 2; ++k)
                {
                    const double v = mag[(size_t) k];
                    if (v > peakMag * 1.0e-4 && v > mag[(size_t) k - 1] && v > mag[(size_t) k - 2] && v >= mag[(size_t) k + 1]
                        && v >= mag[(size_t) k + 2])
                        peaks.push_back (k);
                }
                if (peaks.empty() || hop <= 0.0)
                    for (int k = 0; k < bins; ++k) theta[(size_t) k] = phi[(size_t) k];
                else
                {
                    // Each bin follows the peak of its region (boundary half-way between peaks).
                    size_t p = 0;
                    for (int k = 0; k < bins; ++k)
                    {
                        while (p + 1 < peaks.size() && k > (peaks[p] + peaks[p + 1]) / 2)
                            ++p;
                        owner[(size_t) k] = peaks[p];
                    }
                    for (auto k : peaks)
                    {
                        const double omega = twoPi * k / n;
                        const double dev = princarg (phi[(size_t) k] - prevPhi[(size_t) k] - omega * hop);
                        theta[(size_t) k] += (omega + dev / hop) * hs;
                    }
                    for (int k = 0; k < bins; ++k)
                    {
                        const int o = owner[(size_t) k];
                        if (o != k)
                            theta[(size_t) k] = theta[(size_t) o] + phi[(size_t) k] - phi[(size_t) o];
                    }
                }
            }
            for (int k = 0; k < bins; ++k) prevPhi[(size_t) k] = phi[(size_t) k];
            prevStart = start;

            // Each channel keeps its own phase offset to the mid: the stereo image stays put.
            for (int c = 0; c < numChannels; ++c)
            {
                auto& buf = numChannels == 1 ? bufMid : bufCh; // mono: the mid spectrum is the channel
                if (numChannels > 1)
                {
                    fill (bufCh, in[c].data(), start);
                    fft.performRealOnlyForwardTransform (bufCh.data(), true);
                }
                for (int k = 0; k < bins; ++k)
                {
                    const double re = buf[(size_t) k * 2], im = buf[(size_t) k * 2 + 1];
                    const double a = std::sqrt (re * re + im * im);
                    const double th = theta[(size_t) k] + (numChannels == 1 ? 0.0 : std::atan2 (im, re) - phi[(size_t) k]);
                    buf[(size_t) k * 2] = (float) (a * std::cos (th));
                    buf[(size_t) k * 2 + 1] = (float) (a * std::sin (th));
                }
                for (int k = bins; k < n; ++k)
                    buf[(size_t) k * 2] = buf[(size_t) k * 2 + 1] = 0.0f;
                fft.performRealOnlyInverseTransform (buf.data());
                for (int i = 0; i < n; ++i)
                {
                    const int64_t k = outStart + i;
                    if (k >= 0 && k < (int64_t) acc[c].size())
                        acc[c][(size_t) k] += buf[(size_t) i] * window[(size_t) i];
                }
            }
            for (int i = 0; i < n; ++i)
            {
                const int64_t k = outStart + i;
                if (k >= 0 && k < (int64_t) wsum.size())
                    wsum[(size_t) k] += window[(size_t) i] * window[(size_t) i];
            }
        }
        normalise (acc, numChannels, wsum, 0.05f);

        const auto outLength = (int64_t) std::llround ((double) length * timeRatio);
        for (int c = 0; c < numChannels; ++c)
        {
            out[c].assign ((size_t) outLength, 0.0f);
            for (int64_t i = 0; i < outLength; ++i)
                out[c][(size_t) i] = readAt (acc[c], (double) i * pitch, pitch);
        }
    }

    // ---- Giong: TD-PSOLA ---------------------------------------------------------------------

    struct Mark
    {
        double pos = 0.0, period = 0.0;
        bool voiced = false;
    };

    // Period (frames) of each hop of the mid signal by the YIN difference (from the FFT
    // autocorrelation). 0 = unvoiced.
    std::vector<double> periods (const std::vector<float>& x, double sampleRate, int hop)
    {
        constexpr int order = 11, n = 1 << order, w = n / 2;
        const int tauMin = std::max (2, (int) (sampleRate / 900.0));
        const int tauMax = std::min (w - 2, (int) (sampleRate / 60.0));
        const auto length = (int64_t) x.size();
        std::vector<double> result ((size_t) (length / hop + 1), 0.0);
        juce::dsp::FFT fft (order);
        std::vector<float> buf ((size_t) n * 2);
        std::vector<double> cmnd ((size_t) tauMax + 2);

        for (size_t f = 0; f < result.size(); ++f)
        {
            const int64_t start = (int64_t) f * hop - w / 2;
            std::fill (buf.begin(), buf.end(), 0.0f);
            double energy = 0.0;
            for (int i = 0; i < w; ++i)
            {
                const int64_t k = start + i;
                if (k >= 0 && k < length)
                {
                    buf[(size_t) i] = x[(size_t) k];
                    energy += (double) x[(size_t) k] * x[(size_t) k];
                }
            }
            if (energy / w < 1.0e-6)
                continue;
            fft.performRealOnlyForwardTransform (buf.data(), true);
            for (int k = 0; k <= n / 2; ++k)
            {
                const float re = buf[(size_t) k * 2], im = buf[(size_t) k * 2 + 1];
                buf[(size_t) k * 2] = re * re + im * im;
                buf[(size_t) k * 2 + 1] = 0.0f;
            }
            for (int k = n / 2 + 1; k < n; ++k)
                buf[(size_t) k * 2] = buf[(size_t) k * 2 + 1] = 0.0f;
            fft.performRealOnlyInverseTransform (buf.data());
            const double r0 = buf[0];
            if (r0 <= 0.0)
                continue;

            double running = 0.0;
            int found = -1;
            for (int tau = 1; tau <= tauMax + 1; ++tau)
            {
                const double r = (double) buf[(size_t) tau] * w / (double) (w - tau);
                const double d = std::max (0.0, 2.0 * (r0 - r));
                running += d;
                cmnd[(size_t) tau] = running > 0.0 ? d * tau / running : 1.0;
            }
            for (int tau = tauMin; tau <= tauMax; ++tau)
                if (cmnd[(size_t) tau] < 0.2)
                {
                    while (tau + 1 <= tauMax && cmnd[(size_t) tau + 1] < cmnd[(size_t) tau])
                        ++tau;
                    found = tau;
                    break;
                }
            if (found < 0)
                continue;
            double tau = found;
            const double a = cmnd[(size_t) found - 1], b = cmnd[(size_t) found], c = cmnd[(size_t) found + 1];
            const double denom = a - 2.0 * b + c;
            if (std::abs (denom) > 1.0e-12)
                tau += std::clamp (0.5 * (a - c) / denom, -0.5, 0.5);
            result[f] = tau;
        }

        // Median of 3: one wrong frame does not break the marks.
        auto smooth = result;
        for (size_t f = 1; f + 1 < result.size(); ++f)
        {
            double v[3] = { result[f - 1], result[f], result[f + 1] };
            std::sort (v, v + 3);
            smooth[f] = v[1];
        }
        return smooth;
    }

    void renderVoice (const std::vector<float>* in, int numChannels, int64_t length, double sampleRate, double timeRatio,
                      double pitch, std::vector<float>* out)
    {
        constexpr int hop = 256;
        const auto mid = mixToMono (in, numChannels, length);
        const auto per = periods (mid, sampleRate, hop);
        const double unvoicedPeriod = 0.008 * sampleRate;

        std::vector<Mark> marks;
        for (double t = 0.0; t < (double) length;)
        {
            const double p = per[std::min (per.size() - 1, (size_t) std::llround (t / hop))];
            Mark mk;
            mk.pos = t;
            mk.voiced = p >= 2.0;
            mk.period = mk.voiced ? p : unvoicedPeriod;
            marks.push_back (mk);
            t += mk.period;
        }

        const auto outLength = (int64_t) std::llround ((double) length * timeRatio);
        std::vector<float> wsum ((size_t) outLength, 0.0f);
        for (int c = 0; c < numChannels; ++c)
            out[c].assign ((size_t) outLength, 0.0f);

        size_t m = 0;
        for (double ts = 0.0; ts < (double) outLength;)
        {
            const double tin = ts / timeRatio;
            while (m + 1 < marks.size() && std::abs (marks[m + 1].pos - tin) <= std::abs (marks[m].pos - tin))
                ++m;
            const auto& mk = marks[m];
            // Voiced: the grain of the nearest pitch mark, repeated at the new period. Unvoiced:
            // the input at this very place, so noise is not repeated into a buzz.
            const double centre = mk.voiced ? mk.pos : tin;
            const double period = mk.period;
            const int half = std::max (2, (int) std::lround (period));
            const auto at = (int64_t) std::llround (ts);
            for (int i = -half; i <= half; ++i)
            {
                const int64_t k = at + i;
                if (k < 0 || k >= outLength)
                    continue;
                const float w = (float) (0.5 + 0.5 * std::cos (pi * i / half));
                for (int c = 0; c < numChannels; ++c)
                    out[c][(size_t) k] += w * readAt (in[c], centre + i);
                wsum[(size_t) k] += w;
            }
            ts += mk.voiced ? period / pitch : period;
        }
        normalise (out, numChannels, wsum, 1.0f);
    }

    // ---- Beat: slices moved to the new grid ---------------------------------------------------
    void renderBeat (const std::vector<float>* in, int numChannels, int64_t length, double sampleRate, double timeRatio,
                     double pitch, std::vector<float>* out)
    {
        const auto mid = mixToMono (in, numChannels, length);
        const auto cuts = detectTransients (mid.data(), length, sampleRate, 0.5f);
        const auto outLength = (int64_t) std::llround ((double) length * timeRatio);
        const int fadeOut = std::max (8, (int) (0.005 * sampleRate));
        const int fadeIn  = std::max (4, (int) (0.0015 * sampleRate));
        for (int c = 0; c < numChannels; ++c)
            out[c].assign ((size_t) outLength, 0.0f);

        for (size_t i = 0; i < cuts.size(); ++i)
        {
            const int64_t s = cuts[i], e = i + 1 < cuts.size() ? cuts[i + 1] : length;
            const auto os = (int64_t) std::llround ((double) s * timeRatio);
            const int64_t oe = i + 1 < cuts.size() ? (int64_t) std::llround ((double) e * timeRatio) : outLength;
            const auto avail = (int64_t) std::floor ((double) (e - s) / pitch);
            const int64_t count = std::min (oe - os, avail);
            const bool cut = count < oe - os || count < avail; // silence after it, or the slice is shortened
            for (int64_t j = 0; j < count && os + j < outLength; ++j)
            {
                float g = 1.0f;
                if (i > 0 && j < fadeIn)
                    g *= (float) (0.5 - 0.5 * std::cos (pi * (double) j / (double) fadeIn));
                if (cut && j > count - fadeOut)
                    g *= (float) (0.5 - 0.5 * std::cos (pi * (double) (count - j) / (double) fadeOut));
                for (int c = 0; c < numChannels; ++c)
                    out[c][(size_t) (os + j)] += g * readAt (in[c], (double) s + (double) j * pitch);
            }
        }

        // Transparent soft safety ceiling at -0.3 dBFS (0.966) so brickwalled breaks never clip.
        constexpr float knee = 0.88f;
        constexpr float ceiling = 0.966f;
        constexpr float range = ceiling - knee;
        for (int c = 0; c < numChannels; ++c)
        {
            for (float& v : out[c])
            {
                const float av = std::abs (v);
                if (av > knee)
                {
                    const float shaped = knee + range * std::tanh ((av - knee) / range);
                    v = v >= 0.0f ? shaped : -shaped;
                }
            }
        }
    }

    // ---- Hat: granular -------------------------------------------------------------------------
    void renderGrain (const std::vector<float>* in, int numChannels, int64_t length, double sampleRate, double timeRatio,
                      double pitch, const GrainSettings& gs, std::vector<float>* out)
    {
        const double size = std::max (16.0, std::clamp ((double) gs.sizeMs, 10.0, 500.0) * 0.001 * sampleRate);
        const double hop = size / std::clamp ((double) gs.density, 1.0, 8.0);
        const double jitter = std::clamp ((double) gs.spread, 0.0, 1.0) * 0.2 * sampleRate;
        const auto outLength = (int64_t) std::llround ((double) length * timeRatio);
        std::vector<float> wsum ((size_t) outLength, 0.0f);
        for (int c = 0; c < numChannels; ++c)
            out[c].assign ((size_t) outLength, 0.0f);

        juce::Random rnd (1234);
        const int g = (int) size;
        for (double to = 0.0; to < (double) outLength; to += hop)
        {
            double centre = gs.freeze ? std::clamp ((double) gs.freezeAt, 0.0, 1.0) * (double) length
                                      : (to + 0.5 * size) / timeRatio;
            centre += jitter * (rnd.nextDouble() * 2.0 - 1.0);
            centre = std::clamp (centre, 0.0, (double) length - 1.0);
            const auto at = (int64_t) std::llround (to);
            for (int i = 0; i < g; ++i)
            {
                const int64_t k = at + i;
                if (k >= outLength)
                    break;
                const float w = (float) (0.5 - 0.5 * std::cos (twoPi * i / g));
                const double off = ((double) i - 0.5 * size) * pitch;
                const double src = gs.reverse ? centre - off : centre + off;
                for (int c = 0; c < numChannels; ++c)
                    out[c][(size_t) k] += w * readAt (in[c], src);
                wsum[(size_t) k] += w;
            }
        }
        normalise (out, numChannels, wsum, 1.0f);

        // Compensate uncorrelated granular overlap RMS drop (clamped to safe 0.5x..2.0x) + soft ceiling.
        if (! gs.freeze && length > 0 && outLength > 0)
        {
            double inSq = 0.0, outSq = 0.0;
            for (int c = 0; c < numChannels; ++c)
            {
                for (int64_t i = 0; i < length; ++i) inSq += (double) in[c][(size_t) i] * in[c][(size_t) i];
                for (int64_t i = 0; i < outLength; ++i) outSq += (double) out[c][(size_t) i] * out[c][(size_t) i];
            }
            const double inRms = std::sqrt (inSq / (double) (numChannels * length));
            const double outRms = std::sqrt (outSq / (double) (numChannels * outLength));
            if (inRms > 1e-5 && outRms > 1e-5)
            {
                const float makeup = (float) std::clamp (inRms / outRms, 0.5, 2.0);
                constexpr float knee = 0.80f, ceiling = 0.912f, range = ceiling - knee;
                for (int c = 0; c < numChannels; ++c)
                    for (float& v : out[c])
                    {
                        v *= makeup;
                        const float av = std::abs (v);
                        if (av > knee)
                        {
                            const float shaped = knee + range * std::tanh ((av - knee) / range);
                            v = v >= 0.0f ? shaped : -shaped;
                        }
                    }
            }
        }
    }
}

bool renderStretch (const std::vector<float>* in, int numChannels, int64_t length, double sampleRate, const StretchJob& job,
                    std::vector<float>* out)
{
    if (in == nullptr || out == nullptr || numChannels < 1 || numChannels > 2 || length < 64 || sampleRate <= 0.0
        || job.timeRatio < 0.25 || job.timeRatio > 4.0 || std::abs (job.semitones) > 24.0)
        return false;
    for (int c = 0; c < numChannels; ++c)
        if ((int64_t) in[c].size() < length)
            return false;

    const double pitch = std::pow (2.0, job.semitones / 12.0);
    switch (job.mode)
    {
        case StretchMode::Beat:  renderBeat (in, numChannels, length, sampleRate, job.timeRatio, pitch, out); return true;
        case StretchMode::Tonal: renderTonal (in, numChannels, length, job.timeRatio, pitch, out); return true;
        case StretchMode::Voice: renderVoice (in, numChannels, length, sampleRate, job.timeRatio, pitch, out); return true;
        case StretchMode::Grain: renderGrain (in, numChannels, length, sampleRate, job.timeRatio, pitch, job.grain, out); return true;
        case StretchMode::Tape:
        {
            const auto outLength = (int64_t) std::llround ((double) length * job.timeRatio);
            for (int c = 0; c < numChannels; ++c)
            {
                out[c].assign ((size_t) outLength, 0.0f);
                for (int64_t i = 0; i < outLength; ++i)
                    out[c][(size_t) i] = readAt (in[c], (double) i / job.timeRatio);
            }
            return true;
        }
    }
    return false;
}
} // namespace ttmix::sampler
