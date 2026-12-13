#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace ttmix::dsp
{
// Zero-Latency Partitioned FFT Stereo Convolution Engine (pure C++20, 0 heap alloc in process()).
// - Direct time-domain head [0 .. B-1]: 0-sample lookahead latency (safe for BAT1 & BAT2 PadFx).
// - Uniform partitioned overlap-save tail [B .. (maxParts+1)*B - 1]: up to 2.0 s IR @ 48 kHz.
// - Includes synthesized studio IR presets (Plate, Hall, WoodRoom, Guitar 4x12 Cab) + loadIr().
class ZeroLatencyConvolution
{
public:
    static constexpr int blockSize = 256;
    static constexpr int fftSize = blockSize * 2; // 512
    static constexpr int maxParts = 376;          // ~2.0 s @ 48 kHz (96,512 taps total)

    enum class BuiltinIr { Plate = 0, Hall = 1, WoodRoom = 2, Cab4x12 = 3 };

    void prepare (double sr, int numChannels = 2)
    {
        sampleRate = std::max (8000.0, sr);
        channels = std::clamp (numChannels, 1, 2);

        if (! prepared)
        {
            for (int c = 0; c < 2; ++c)
            {
                headIr[(size_t) c].assign ((size_t) blockSize, 0.0f);
                headRing[(size_t) c].assign ((size_t) blockSize, 0.0f);
                partH[(size_t) c].assign ((size_t) maxParts, std::vector<std::complex<float>> ((size_t) fftSize, { 0.0f, 0.0f }));
                fdl[(size_t) c].assign ((size_t) maxParts, std::vector<std::complex<float>> ((size_t) fftSize, { 0.0f, 0.0f }));
                inAccum[(size_t) c].assign ((size_t) blockSize, 0.0f);
                prevIn[(size_t) c].assign ((size_t) blockSize, 0.0f);
                outReady[(size_t) c].assign ((size_t) blockSize, 0.0f);
            }
            fftScratch.assign ((size_t) fftSize, { 0.0f, 0.0f });
            irScratchL.assign ((size_t) (blockSize * (maxParts + 1)), 0.0f);
            irScratchR.assign ((size_t) (blockSize * (maxParts + 1)), 0.0f);
            prepared = true;
        }
        reset();
    }

    void reset() noexcept
    {
        if (! prepared)
            return;
        for (int c = 0; c < 2; ++c)
        {
            std::fill (headRing[(size_t) c].begin(), headRing[(size_t) c].end(), 0.0f);
            for (auto& slot : fdl[(size_t) c])
                std::fill (slot.begin(), slot.end(), std::complex<float> { 0.0f, 0.0f });
            std::fill (inAccum[(size_t) c].begin(), inAccum[(size_t) c].end(), 0.0f);
            std::fill (prevIn[(size_t) c].begin(), prevIn[(size_t) c].end(), 0.0f);
            std::fill (outReady[(size_t) c].begin(), outReady[(size_t) c].end(), 0.0f);
        }
        headPos = 0;
        accumPos = 0;
        fdlPos = 0;
    }

    int getLatencySamples() const noexcept { return 0; }
    int getActivePartitions() const noexcept { return activeParts; }

    // Load stereo (or mono when irR == nullptr) impulse response of arbitrary length (clamped to max).
    // Call on setup/background thread (never on audio thread if allocating; pre-allocated buffers here
    // mean loadIr performs 0 heap allocations once prepare() has been called!).
    void loadIr (const float* irL, const float* irR, int length) noexcept
    {
        if (! prepared || irL == nullptr || length <= 0)
            return;
        const int maxLen = blockSize * (maxParts + 1);
        const int n = std::min (length, maxLen);
        const int tailLen = std::max (0, n - blockSize);
        activeParts = (tailLen + blockSize - 1) / blockSize;

        for (int c = 0; c < 2; ++c)
        {
            const float* src = (c == 1 && irR != nullptr) ? irR : irL;
            auto& hHead = headIr[(size_t) c];
            std::fill (hHead.begin(), hHead.end(), 0.0f);
            const int headN = std::min (n, blockSize);
            for (int i = 0; i < headN; ++i)
                hHead[(size_t) i] = std::isfinite (src[i]) ? src[i] : 0.0f;

            for (int p = 0; p < activeParts; ++p)
            {
                auto& hp = partH[(size_t) c][(size_t) p];
                std::fill (hp.begin(), hp.end(), std::complex<float> { 0.0f, 0.0f });
                const int offset = (p + 1) * blockSize;
                const int count = std::min (blockSize, n - offset);
                for (int i = 0; i < count; ++i)
                {
                    const float v = src[offset + i];
                    hp[(size_t) i] = { std::isfinite (v) ? v : 0.0f, 0.0f };
                }
                fftInPlace (hp.data(), fftSize, false);
            }
        }
    }

    // Generate clean studio-grade synthetic IRs (0 disk dependency, deterministic).
    void loadBuiltin (BuiltinIr kind)
    {
        if (! prepared)
            return;
        const int len = kind == BuiltinIr::Cab4x12 ? std::min (512, blockSize * 2)
                      : kind == BuiltinIr::WoodRoom ? (int) std::min<double> (sampleRate * 0.55, blockSize * (maxParts + 1))
                      : kind == BuiltinIr::Plate ? (int) std::min<double> (sampleRate * 1.15, blockSize * (maxParts + 1))
                      : (int) std::min<double> (sampleRate * 1.80, blockSize * (maxParts + 1));

        std::fill (irScratchL.begin(), irScratchL.begin() + len, 0.0f);
        std::fill (irScratchR.begin(), irScratchR.begin() + len, 0.0f);
        auto& irL = irScratchL;
        auto& irR = irScratchR;
        uint32_t rng = 0x51A7C0DEu ^ ((uint32_t) kind * 2654435761u);
        auto nextRand = [&rng]() noexcept {
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            return (float) ((double) rng / 2147483647.5 - 1.0);
        };

        if (kind == BuiltinIr::Cab4x12)
        {
            // Resonant closed-back 4x12 speaker cabinet impulse (120 Hz thump + 2.4 kHz bite + 4.8 kHz rolloff).
            double lp1 = 0.0, lp2 = 0.0;
            const double alpha = 1.0 - std::exp (-6.28318530718 * 4400.0 / sampleRate);
            for (int i = 0; i < len; ++i)
            {
                const double t = (double) i / sampleRate;
                const double body = std::exp (-t * 220.0) * std::cos (6.28318530718 * 125.0 * t) * 0.55
                                  + std::exp (-t * 580.0) * std::cos (6.28318530718 * 2350.0 * t) * 0.35
                                  + (i == 0 ? 0.65 : 0.0) + nextRand() * std::exp (-t * 900.0) * 0.12;
                lp1 += alpha * (body - lp1);
                lp2 += alpha * (lp1 - lp2);
                irL[(size_t) i] = (float) lp2;
                irR[(size_t) i] = (float) lp2;
            }
        }
        else
        {
            const double decaySec = (kind == BuiltinIr::WoodRoom) ? 0.45 : (kind == BuiltinIr::Plate ? 1.05 : 1.70);
            const double dampHz = (kind == BuiltinIr::WoodRoom) ? 5500.0 : (kind == BuiltinIr::Plate ? 9200.0 : 6200.0);
            const double alpha = 1.0 - std::exp (-6.28318530718 * dampHz / sampleRate);
            double lpL = 0.0, lpR = 0.0;
            double energy = 0.0;
            for (int i = 0; i < len; ++i)
            {
                const double t = (double) i / sampleRate;
                const double env = std::exp (-6.907755 * t / decaySec);
                const double build = std::min (1.0, t / (kind == BuiltinIr::Plate ? 0.004 : 0.018));
                const double nL = nextRand() * env * build;
                const double nR = nextRand() * env * build;
                lpL += alpha * (nL - lpL);
                lpR += alpha * (nR - lpR);
                irL[(size_t) i] = (float) lpL;
                irR[(size_t) i] = (float) lpR;
                energy += lpL * lpL + lpR * lpR;
            }
            const float norm = energy > 1.0e-9 ? (float) (0.75 / std::sqrt (energy * 0.5)) : 1.0f;
            for (int i = 0; i < len; ++i)
            {
                irL[(size_t) i] *= norm;
                irR[(size_t) i] *= norm;
            }
        }
        loadIr (irL.data(), irR.data(), len);
    }

    // Convolve stereo/mono buffer in-place (strictly 0 heap allocation, 0 latency).
    void process (float* const* ch, int nch, int n) noexcept
    {
        if (! prepared || n <= 0)
            return;
        const int nc = std::min (nch, channels);
        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < nc; ++c)
            {
                const float x = ch[c][i];
                auto& ring = headRing[(size_t) c];
                const auto& h = headIr[(size_t) c];
                ring[(size_t) headPos] = x;

                // Direct time-domain head [0 .. blockSize-1] -> exact 0 latency.
                float acc = 0.0f;
                int idx = headPos;
                for (int k = 0; k < blockSize; ++k)
                {
                    acc += ring[(size_t) idx] * h[(size_t) k];
                    if (--idx < 0)
                        idx = blockSize - 1;
                }

                // Add pre-computed partitioned FFT tail for sample i.
                if (activeParts > 0)
                {
                    inAccum[(size_t) c][(size_t) accumPos] = x;
                    acc += outReady[(size_t) c][(size_t) accumPos];
                }
                ch[c][i] = acc;
            }

            if (++headPos >= blockSize)
                headPos = 0;

            if (activeParts > 0 && ++accumPos >= blockSize)
            {
                accumPos = 0;
                processTailBlock (nc);
            }
        }
    }

private:
    static void fftInPlace (std::complex<float>* data, int n, bool inverse) noexcept
    {
        for (int i = 1, j = 0; i < n; ++i)
        {
            int bit = n >> 1;
            for (; j & bit; bit >>= 1)
                j ^= bit;
            j ^= bit;
            if (i < j)
                std::swap (data[i], data[j]);
        }
        constexpr float twoPi = 6.283185307179586476925f;
        for (int len = 2; len <= n; len <<= 1)
        {
            const float ang = (inverse ? twoPi : -twoPi) / (float) len;
            const std::complex<float> wlen (std::cos (ang), std::sin (ang));
            for (int i = 0; i < n; i += len)
            {
                std::complex<float> w (1.0f, 0.0f);
                const int half = len >> 1;
                for (int j = 0; j < half; ++j)
                {
                    const auto u = data[i + j];
                    const auto v = data[i + j + half] * w;
                    data[i + j] = u + v;
                    data[i + j + half] = u - v;
                    w *= wlen;
                }
            }
        }
        if (inverse)
        {
            const float invN = 1.0f / (float) n;
            for (int i = 0; i < n; ++i)
                data[i] *= invN;
        }
    }

    void processTailBlock (int nc) noexcept
    {
        const int parts = std::min (activeParts, maxParts);
        for (int c = 0; c < nc; ++c)
        {
            auto& cur = fdl[(size_t) c][(size_t) fdlPos];
            const auto& prev = prevIn[(size_t) c];
            const auto& inA = inAccum[(size_t) c];
            for (int i = 0; i < blockSize; ++i)
            {
                cur[(size_t) i] = { prev[(size_t) i], 0.0f };
                cur[(size_t) (blockSize + i)] = { inA[(size_t) i], 0.0f };
            }
            prevIn[(size_t) c] = inA;
            fftInPlace (cur.data(), fftSize, false);

            std::fill (fftScratch.begin(), fftScratch.end(), std::complex<float> { 0.0f, 0.0f });
            for (int p = 0; p < parts; ++p)
            {
                const int slot = (fdlPos - p + maxParts) % maxParts;
                const auto& xk = fdl[(size_t) c][(size_t) slot];
                const auto& hk = partH[(size_t) c][(size_t) p];
                for (int k = 0; k < fftSize; ++k)
                    fftScratch[(size_t) k] += xk[(size_t) k] * hk[(size_t) k];
            }
            fftInPlace (fftScratch.data(), fftSize, true);

            auto& outR = outReady[(size_t) c];
            for (int i = 0; i < blockSize; ++i)
                outR[(size_t) i] = fftScratch[(size_t) (blockSize + i)].real();
        }
        fdlPos = (fdlPos + 1) % maxParts;
    }

    double sampleRate = 48000.0;
    int channels = 2;
    bool prepared = false;
    int activeParts = 0;
    int headPos = 0, accumPos = 0, fdlPos = 0;

    std::array<std::vector<float>, 2> headIr, headRing, inAccum, prevIn, outReady;
    std::array<std::vector<std::vector<std::complex<float>>>, 2> partH, fdl;
    std::vector<std::complex<float>> fftScratch;
    std::vector<float> irScratchL, irScratchR;
};
} // namespace ttmix::dsp
