// Vocoder: the voice's band envelopes shape a carrier (synth following the voice's pitch,
// held MIDI notes, the sidechain input, or noise for a whisper).

#include "DspUtil.h"
#include "Modules.h"
#include "Pitch.h"

namespace ttmix::dsp
{
namespace
{
class Vocoder final : public ModuleDsp
{
public:
    enum { carrier, chord, bands, formant, attack, release, sibilance, mix };
    enum Carrier { Pitch = 0, Midi, Sidechain, NoiseCarrier };
    static constexpr int maxBands = 32, maxVoices = 8;
    static constexpr float loHz = 120.0f, hiHz = 7500.0f;

    Vocoder()
    {
        for (auto& s : shown)
            s.store (-100.0f);
    }

    void prepare (double sr, int, int) override
    {
        sampleRate = sr;
        det.prepare (sr);
        glideCoef = onePoleCoef (sr, 25.0);
        sibHp1.set (BiquadCoeffs::highPass (sr, 5000.0, 0.707));
        sibHp2.set (BiquadCoeffs::highPass (sr, 5000.0, 0.707));
        mixSmooth.setTime (sr, 20.0);
        shiftSmooth.setTime (sr, 30.0);
        design (16);
        reset();
    }

    void reset() noexcept override
    {
        det.reset();
        for (int b = 0; b < maxBands; ++b)
        {
            for (auto& f : modF[(size_t) b])
                f.reset();
            for (auto& f : carF[(size_t) b])
                f.reset();
            modEnv[(size_t) b].env = 0.0f;
            carEnv[(size_t) b].env = 0.0f;
            shown[(size_t) b].store (-100.0f);
        }
        sibHp1.reset();
        sibHp2.reset();
        phases.fill (0.0);
        logHz = std::log (220.0f);
        mixSmooth.snap (0.7f);
        shiftSmooth.snap (0.0f);
        lastAttack = lastRelease = -1.0f;
        peakHold.fill (0.0f);
        meterCount = 0;
    }

    int getExtraData (float* out, int max) const noexcept override
    {
        const int n = std::min (max, numBands);
        for (int b = 0; b < n; ++b)
            out[b] = shown[(size_t) b].load();
        return n;
    }

    void process (const float* v, const ProcessContext& ctx, float* const* ch, int nch, int n) noexcept override
    {
        const int wantBands = 8 * (1 + choiceIndex (v[bands], 4));
        if (wantBands != numBands)
            design (wantBands);
        if (std::abs (v[attack] - lastAttack) > 1.0e-4f || std::abs (v[release] - lastRelease) > 1.0e-4f)
        {
            lastAttack = v[attack];
            lastRelease = v[release];
            for (int b = 0; b < maxBands; ++b)
            {
                modEnv[(size_t) b].setTimes (sampleRate, lastAttack, lastRelease);
                carEnv[(size_t) b].setTimes (sampleRate, 5.0, 80.0);
            }
        }

        const int mode = choiceIndex (v[carrier], 4);
        const int chordIndex = choiceIndex (v[chord], 5);
        mixSmooth.set (clampf (v[mix] / 100.0f, 0.0f, 1.0f));
        // Formant: semitones moved into band steps (the bank spans log2(hi/lo) octaves).
        const float bandsPerSemi = (float) (numBands - 1) / (12.0f * std::log2 (hiHz / loHz));
        shiftSmooth.set (v[formant] * bandsPerSemi);
        const float sib = clampf (v[sibilance] / 100.0f, 0.0f, 1.0f) * 0.8f;

        // MIDI carrier: up to 8 held notes, lowest first.
        int midiCount = 0;
        std::array<float, maxVoices> midiHz {};
        if (mode == Midi && ctx.heldNotes != nullptr)
            for (int note = 0; note < 128 && midiCount < maxVoices; ++note)
                if ((*ctx.heldNotes)[(size_t) note])
                    midiHz[(size_t) midiCount++] = midiToHz ((float) note);

        static constexpr int chordSizes[] = { 1, 2, 2, 3, 3 };
        static constexpr float chordRatios[5][3] = {
            { 1.0f, 1.0f, 1.0f },
            { 1.0f, 0.5f, 1.0f },
            { 1.0f, 1.4983071f, 1.0f },
            { 1.0f, 1.2599210f, 1.4983071f },
            { 1.0f, 1.1892071f, 1.4983071f }
        };
        const int pitchCount = chordSizes[chordIndex];
        const float invSqrtPitch = 1.0f / std::sqrt ((float) pitchCount);
        const float invSqrtMidi = midiCount > 0 ? 1.0f / std::sqrt ((float) midiCount) : 1.0f;

        for (int i = 0; i < n; ++i)
        {
            float m = ch[0][i];
            if (nch > 1)
                m = 0.5f * (m + ch[1][i]);

            float c = 0.0f;
            if (mode == Pitch)
            {
                if (det.push (m) && det.isVoiced())
                    targetLogHz = std::log (det.getHz());
                logHz += glideCoef * (targetLogHz - logHz);
                const float baseHz = std::exp (logHz);
                for (int k = 0; k < pitchCount; ++k)
                    c += saw (k, baseHz * chordRatios[chordIndex][k]);
                c *= invSqrtPitch;
            }
            else if (mode == Midi)
            {
                for (int k = 0; k < midiCount; ++k)
                    c += saw (k, midiHz[(size_t) k]);
                c *= invSqrtMidi;
            }
            else if (mode == Sidechain)
            {
                if (ctx.sidechain != nullptr && ctx.sidechainChannels > 0)
                {
                    c = ctx.sidechain[0][i];
                    if (ctx.sidechainChannels > 1)
                        c = 0.5f * (c + ctx.sidechain[1][i]);
                }
            }
            else
            {
                c = noise.next() * 0.5f;
            }

            // Analyse the voice and the carrier in the same bands.
            std::array<float, maxBands> env {};
            for (int b = 0; b < numBands; ++b)
            {
                auto& mf = modF[(size_t) b];
                env[(size_t) b] = modEnv[(size_t) b].process (mf[1].process (mf[0].process (m)));
            }

            const float shift = shiftSmooth.next();
            float wet = 0.0f;
            for (int b = 0; b < numBands; ++b)
            {
                auto& cf = carF[(size_t) b];
                const float cb = cf[1].process (cf[0].process (c));
                const float ce = carEnv[(size_t) b].process (cb);

                // Lower formant = this carrier band takes the envelope of a higher voice band.
                const float src = clampf ((float) b - shift, 0.0f, (float) (numBands - 1));
                const int s0 = (int) src;
                const int s1 = std::min (numBands - 1, s0 + 1);
                const float frac = src - (float) s0;
                const float e = env[(size_t) s0] + frac * (env[(size_t) s1] - env[(size_t) s0]);

                // Flatten the carrier so every band follows the voice, not the carrier's own tilt.
                wet += cb * std::min (40.0f, e / std::max (ce, 0.002f));
                peakHold[(size_t) b] = std::max (peakHold[(size_t) b], e);
            }
            wet *= bandGain;
            wet += sibHp2.process (sibHp1.process (m)) * sib;

            const float mx = mixSmooth.next();
            for (int k = 0; k < nch; ++k)
                ch[k][i] = ch[k][i] * (1.0f - mx) + wet * mx;
        }

        // Band levels for the screen, about 30 times a second.
        meterCount += n;
        if (meterCount >= (int) (sampleRate / 30.0))
        {
            meterCount = 0;
            for (int b = 0; b < numBands; ++b)
            {
                shown[(size_t) b].store (gainToDb (peakHold[(size_t) b], -100.0f));
                peakHold[(size_t) b] = 0.0f;
            }
        }
    }

private:
    void design (int count) noexcept
    {
        numBands = std::clamp (count, 8, maxBands);
        const double ratio = std::pow ((double) hiHz / loHz, 1.0 / (numBands - 1));
        const double q = 0.8 / (std::sqrt (ratio) - 1.0 / std::sqrt (ratio));
        for (int b = 0; b < numBands; ++b)
        {
            const double f = loHz * std::pow (ratio, b);
            const auto coeffs = BiquadCoeffs::bandPass (sampleRate, f, q);
            for (auto& x : modF[(size_t) b])
            {
                x.set (coeffs);
                x.reset();
            }
            for (auto& x : carF[(size_t) b])
            {
                x.set (coeffs);
                x.reset();
            }
        }
        // Wider banks pass more of the carrier: keep the output level about the same.
        bandGain = 0.41f * std::pow ((float) numBands, 0.65f);
    }

    // Band-limited sawtooth (polyBLEP).
    float saw (int voice, float hz) noexcept
    {
        auto& ph = phases[(size_t) voice];
        const double dt = std::min (0.45, (double) hz / sampleRate);
        double out = 2.0 * ph - 1.0;
        if (ph < dt)
        {
            const double t = ph / dt;
            out -= t + t - t * t - 1.0;
        }
        else if (ph > 1.0 - dt)
        {
            const double t = (ph - 1.0) / dt;
            out -= t * t + t + t + 1.0;
        }
        ph += dt;
        if (ph >= 1.0)
            ph -= 1.0;
        return (float) out;
    }

    double sampleRate = 44100.0;
    PitchDetector det;
    float logHz = 0.0f, targetLogHz = 5.4f, glideCoef = 0.0f;
    std::array<double, maxVoices> phases {};
    Noise noise;

    int numBands = 16;
    float bandGain = 0.5f;
    std::array<std::array<Biquad, 2>, maxBands> modF {}, carF {};
    std::array<EnvFollower, maxBands> modEnv {}, carEnv {};
    Biquad sibHp1, sibHp2;
    Smooth mixSmooth, shiftSmooth;
    float lastAttack = -1.0f, lastRelease = -1.0f;

    std::array<float, maxBands> peakHold {};
    std::array<std::atomic<float>, maxBands> shown {};
    int meterCount = 0;
};
} // namespace

ModuleInfo makeVocoderInfo()
{
    return { "vocoder", "Vocoder", "Vocoder",
             "Gi\xe1\xbb\x8dng n\xc3\xb3i \xc4\x91i\xe1\xbb\x81u khi\xe1\xbb\x83n m\xe1\xbb\x99t ti\xe1\xba\xbfng synth: robot, gi\xe1\xbb\x8dng m\xc3\xa1y, b\xc3\xa8 vocoder. Carrier theo cao \xc4\x91\xe1\xbb\x99 gi\xe1\xbb\x8dng, n\xe1\xbb\x91t MIDI, sidechain ho\xe1\xba\xb7" "c ti\xe1\xba\xbfng x\xc3\xac",
             Category::Pitch, "vocoder_on", true,
             {
                 P::choice ("vocoder_carrier", "Vocoder Carrier", "Carrier", "Pitch|MIDI|Sidechain|Noise", 0),
                 P::choice ("vocoder_chord", "Vocoder Chord", "Chord", "Unison|Octave|Fifth|Major|Minor", 0),
                 P::choice ("vocoder_bands", "Vocoder Bands", "Bands", "8|16|24|32", 1),
                 P::semis ("vocoder_formant", "Vocoder Formant", "Formant", -12.0f, 12.0f, 0.0f),
                 P::ms ("vocoder_attack", "Vocoder Attack", "Attack", 1.0f, 100.0f, 5.0f, 10.0f),
                 P::ms ("vocoder_release", "Vocoder Release", "Release", 5.0f, 500.0f, 60.0f, 80.0f),
                 P::pct ("vocoder_sibilance", "Vocoder Sibilance", "Sibilance", 0.0f, 100.0f, 40.0f),
                 P::pct ("vocoder_mix", "Vocoder Mix", "Mix", 0.0f, 100.0f, 70.0f),
             },
             [] { return std::make_unique<Vocoder>(); } };
}
} // namespace ttmix::dsp
