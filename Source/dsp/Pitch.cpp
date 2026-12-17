#include "Pitch.h"

namespace ttmix::dsp
{
// ---- PitchDetector ------------------------------------------------------------------

void PitchDetector::prepare (double sr, bool lowLatency)
{
    sampleRate = sr;
    const double dsr = sr * 0.5;
    const float effMinHz = lowLatency ? 110.0f : minHz;
    tauMax = (int) std::ceil (dsr / effMinHz);
    tauMin = std::max (2, (int) std::floor (dsr / maxHz));
    window = tauMax;
    hop = std::max (64, (int) std::lround (sr / (lowLatency ? 312.5 : 187.5))) & ~1;

    int s = 1;
    while (s < window + tauMax + 8)
        s <<= 1;
    ring.assign ((size_t) s, 0.0f);
    mask = s - 1;
    frame.assign ((size_t) (window + tauMax + 2), 0.0f);
    diff.assign ((size_t) (tauMax + 2), 0.0f);

    // Pre-allocate O(N log N) FFT YIN buffers & twiddle LUT (0 heap alloc on audio thread).
    fftN = s;
    prefixSq.assign ((size_t) (window + tauMax + 3), 0.0);
    fftRe.assign ((size_t) fftN, 0.0f);
    fftIm.assign ((size_t) fftN, 0.0f);
    fftOutRe.assign ((size_t) fftN, 0.0f);
    fftOutIm.assign ((size_t) fftN, 0.0f);
    twRe.assign ((size_t) (fftN / 2), 0.0f);
    twIm.assign ((size_t) (fftN / 2), 0.0f);
    bitRev.assign ((size_t) fftN, 0);
    int logN = 0;
    for (int t = fftN; t > 1; t >>= 1) ++logN;
    for (int i = 0; i < fftN; ++i)
    {
        int r = 0;
        for (int b = 0; b < logN; ++b)
            if (i & (1 << b)) r |= 1 << (logN - 1 - b);
        bitRev[(size_t) i] = r;
    }
    constexpr double twoPi = 6.283185307179586476925;
    for (int k = 0; k < fftN / 2; ++k)
    {
        const double ang = -twoPi * (double) k / (double) fftN;
        twRe[(size_t) k] = (float) std::cos (ang);
        twIm[(size_t) k] = (float) std::sin (ang);
    }
    reset();
}

void PitchDetector::fftRadix2 (float* re, float* im, bool inverse) const noexcept
{
    const int n = fftN;
    for (int i = 0; i < n; ++i)
    {
        const int j = bitRev[(size_t) i];
        if (i < j)
        {
            std::swap (re[i], re[j]);
            std::swap (im[i], im[j]);
        }
    }
    const float invSign = inverse ? -1.0f : 1.0f;
    for (int len = 2; len <= n; len <<= 1)
    {
        const int half = len >> 1;
        const int step = n / len;
        for (int i = 0; i < n; i += len)
        {
            for (int j = 0; j < half; ++j)
            {
                const int twIdx = j * step;
                const float wr = twRe[(size_t) twIdx];
                const float wi = invSign * twIm[(size_t) twIdx];
                const int u = i + j;
                const int v = u + half;
                const float tr = re[v] * wr - im[v] * wi;
                const float ti = re[v] * wi + im[v] * wr;
                re[v] = re[u] - tr;
                im[v] = im[u] - ti;
                re[u] += tr;
                im[u] += ti;
            }
        }
    }
    if (inverse)
    {
        const float invN = 1.0f / (float) n;
        for (int i = 0; i < n; ++i)
        {
            re[i] *= invN;
            im[i] *= invN;
        }
    }
}

void PitchDetector::reset() noexcept
{
    std::fill (ring.begin(), ring.end(), 0.0f);
    ringPos = 0;
    counter = 0;
    decimPhase = false;
    lp1 = lp2 = 0.0f;
    prevIn = 0.0f;
    zcrCount = 0;
    lastGoodTau = 0.0f;
    lastGoodMidi = -1.0f;
    unvoicedRun = 0;
    voiced = false;
    hz = period = confidence = 0.0f;
    medPeriods.fill (0.0f);
    medVoiced.fill (false);
    medPos = 0;
}

bool PitchDetector::push (float x) noexcept
{
    if ((x >= 0.0f) != (prevIn >= 0.0f))
        ++zcrCount;
    prevIn = x;

    // Two one-pole low-passes (about 0.2 * sample rate) before keeping every second sample.
    lp1 += 0.55f * (x - lp1);
    lp2 += 0.55f * (lp1 - lp2);
    decimPhase = ! decimPhase;
    if (decimPhase)
    {
        ring[(size_t) ringPos] = lp2;
        ringPos = (ringPos + 1) & mask;
    }

    if (++counter >= hop)
    {
        counter = 0;
        analyse();
        zcrCount = 0;
        return true;
    }
    return false;
}

void PitchDetector::analyse() noexcept
{
    const int len = window + tauMax;
    double energy = 0.0;
    for (int i = 0; i < len; ++i)
    {
        const float v = ring[(size_t) ((ringPos - len + i) & mask)];
        frame[(size_t) i] = v;
        if (i < window)
            energy += (double) v * v;
    }

    const double rms = std::sqrt (energy / window);
    const float zcrRate = (float) zcrCount / (float) std::max (1, hop);
    // Reject silence (-55 dBFS) and unvoiced sibilants/fricatives (s, x, t, ch: high ZCR > 0.24).
    if (rms < 0.0018 || zcrRate > 0.24f)
    {
        medVoiced[(size_t) medPos] = false;
        medPeriods[(size_t) medPos] = 0.0f;
        medPos = (medPos + 1) % 3;
        voiced = false;
        confidence = 1.0f;
        return;
    }

    // O(N log N) exact YIN difference function: d(tau) = E0 + E(tau) - 2 * r(tau)
    // Packs a[0..window-1] in Re and b[0..len-1] in Im of a SINGLE forward FFT, then 1 IFFT!
    prefixSq[0] = 0.0;
    for (int i = 0; i < len; ++i)
        prefixSq[(size_t) (i + 1)] = prefixSq[(size_t) i] + (double) frame[(size_t) i] * (double) frame[(size_t) i];

    std::fill (fftRe.begin(), fftRe.end(), 0.0f);
    std::fill (fftIm.begin(), fftIm.end(), 0.0f);
    for (int i = 0; i < window; ++i) fftRe[(size_t) i] = frame[(size_t) i];
    for (int i = 0; i < len; ++i)    fftIm[(size_t) i] = frame[(size_t) i];

    fftRadix2 (fftRe.data(), fftIm.data(), false);

    // Unpack A[k] and B[k] from Z[k] = FFT(a + j*b), compute conj(A[k]) * B[k] -> cross-correlation r(tau).
    const int n = fftN;
    for (int k = 0; k < n; ++k)
    {
        const int nk = (n - k) & (n - 1);
        const float zr = fftRe[(size_t) k],  zi = fftIm[(size_t) k];
        const float nr = fftRe[(size_t) nk], ni = fftIm[(size_t) nk];
        const float ar = 0.5f * (zr + nr);
        const float ai = 0.5f * (zi - ni);
        const float br = 0.5f * (zi + ni);
        const float bi = 0.5f * (nr - zr);
        // conj(A) * B = (ar - j*ai) * (br + j*bi)
        fftOutRe[(size_t) k] = ar * br + ai * bi;
        fftOutIm[(size_t) k] = ar * bi - ai * br;
    }
    fftRadix2 (fftOutRe.data(), fftOutIm.data(), true);

    const double e0 = prefixSq[(size_t) window];
    diff[0] = 1.0f;
    double running = 0.0;
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        const double eTau = prefixSq[(size_t) (tau + window)] - prefixSq[(size_t) tau];
        const double d = std::max (0.0, e0 + eTau - 2.0 * (double) fftOutRe[(size_t) tau]);
        running += d;
        diff[(size_t) tau] = running > 0.0 ? (float) (d * tau / running) : 1.0f;
    }

    // pYIN (Probabilistic YIN + Online Viterbi Pitch Tracker, Mauch & Dixon ICASSP 2014).
    // Evaluates local minima across 8 Beta(2,18)-weighted thresholds and decodes with a
    // Markov pitch-continuity prior that strongly suppresses octave jumps during vibrato/chirps.
    static constexpr int kNumThresh = 8;
    static constexpr float kThresh[kNumThresh] = { 0.05f, 0.08f, 0.12f, 0.16f, 0.20f, 0.25f, 0.30f, 0.36f };
    static constexpr float kBetaW[kNumThresh]  = { 0.22f, 0.20f, 0.17f, 0.14f, 0.10f, 0.08f, 0.05f, 0.04f };

    struct PyinCand
    {
        int tauInt = -1;
        float tauRef = 0.0f;
        float diffVal = 1.0f;
        float prob = 0.0f;
    };

    std::array<PyinCand, 8> cands {};
    int numCands = 0;

    for (int tau = tauMin + 1; tau < tauMax - 1 && numCands < 8; ++tau)
    {
        const float d = diff[(size_t) tau];
        if (d < kThresh[kNumThresh - 1] && d <= diff[(size_t) tau - 1] && d < diff[(size_t) tau + 1])
        {
            float refined = (float) tau;
            const float s0 = diff[(size_t) tau - 1], s1 = d, s2 = diff[(size_t) tau + 1];
            const float den = s0 - 2.0f * s1 + s2;
            if (std::abs (den) > 1.0e-9f)
                refined += clampf (0.5f * (s0 - s2) / den, -0.5f, 0.5f);

            float obsProb = 0.0f;
            for (int t = 0; t < kNumThresh; ++t)
                if (d < kThresh[t])
                    obsProb += kBetaW[t];

            // Slight preference for earlier (fundamental) dips over sub-harmonic multiples.
            const float fundPrior = (numCands == 0) ? 1.15f : 1.0f;
            cands[(size_t) numCands++] = { tau, refined, d, obsProb * fundPrior };
        }
    }

    int bestIdx = -1;
    float bestScore = -1.0e9f;
    const bool hasTrack = (lastGoodMidi > 0.0f && unvoicedRun <= 4);

    for (int c = 0; c < numCands; ++c)
    {
        const auto& cd = cands[(size_t) c];
        const float candHz = (float) (sampleRate / std::max (2.0f, cd.tauRef * 2.0f));
        const float candMidi = hzToMidi (candHz);

        // Log-likelihood: observation probability + YIN clarity.
        float score = std::log (std::max (cd.prob, 1.0e-4f)) - 3.2f * cd.diffVal;

        // Sub-harmonic ghost suppression: a periodic signal of period T is also periodic at 2T, 3T.
        // Only prefer a longer period multiple when it is genuinely much cleaner than the shorter dip.
        bool isSubHarmonicGhost = false;
        for (int p = 0; p < c; ++p)
        {
            const float mult = cd.tauRef / std::max (1.0f, cands[(size_t) p].tauRef);
            const float nearestInt = std::round (mult);
            if (nearestInt >= 2.0f && nearestInt <= 4.0f && std::abs (mult - nearestInt) < 0.08f)
            {
                const float dp = cands[(size_t) p].diffVal;
                if (dp < 0.08f || (dp < 0.24f && cd.diffVal >= dp * 0.25f))
                {
                    score -= 3.6f;
                    isSubHarmonicGhost = true;
                }
            }
        }

        if (hasTrack)
        {
            const float dSemi = std::abs (candMidi - lastGoodMidi);
            if (dSemi <= 1.8f)
                score += 1.35f - 0.35f * dSemi; // smooth melodic/vibrato tracking
            else if (std::abs (dSemi - 12.0f) < 1.6f || std::abs (dSemi - 24.0f) < 1.6f)
            {
                // Suppress octave errors, but allow a clean fundamental (diff < 0.08) to escape
                // if an earlier transient briefly latched onto its 2T sub-harmonic.
                const bool cleanUpEscape = (! isSubHarmonicGhost && candMidi > lastGoodMidi && cd.diffVal < 0.08f);
                if (! cleanUpEscape)
                    score -= 3.4f;
            }
            else
                score -= 0.25f * std::min (dSemi, 16.0f);
        }

        // Minimum voicing evidence gate (tighter on fresh onset, relaxed when tracking).
        const float minDiff = hasTrack ? 0.28f : 0.20f;
        if (cd.diffVal < minDiff && score > bestScore)
        {
            bestScore = score;
            bestIdx = c;
        }
    }

    if (bestIdx < 0)
    {
        medVoiced[(size_t) medPos] = false;
        medPeriods[(size_t) medPos] = 0.0f;
        medPos = (medPos + 1) % 3;
        voiced = false;
        confidence = 1.0f;
        ++unvoicedRun;
        return;
    }

    const float refined = cands[(size_t) bestIdx].tauRef;
    const float bestDiff = cands[(size_t) bestIdx].diffVal;
    const float rawPeriod = refined * 2.0f;
    lastGoodTau = refined;
    lastGoodMidi = hzToMidi ((float) (sampleRate / std::max (2.0f, rawPeriod)));
    unvoicedRun = 0;
    medVoiced[(size_t) medPos] = true;
    medPeriods[(size_t) medPos] = rawPeriod;
    medPos = (medPos + 1) % 3;

    // 3-hop median filter rejects isolated single-hop glitches.
    float vals[3];
    int vCount = 0;
    for (int i = 0; i < 3; ++i)
        if (medVoiced[(size_t) i] && medPeriods[(size_t) i] > 4.0f)
            vals[vCount++] = medPeriods[(size_t) i];

    if (vCount == 3)
    {
        if (vals[0] > vals[1]) std::swap (vals[0], vals[1]);
        if (vals[1] > vals[2]) std::swap (vals[1], vals[2]);
        if (vals[0] > vals[1]) std::swap (vals[0], vals[1]);
        period = vals[1];
    }
    else
    {
        period = rawPeriod;
    }

    voiced = true;
    confidence = bestDiff;
    hz = (float) (sampleRate / period);
}

// ---- PsolaEngine --------------------------------------------------------------------

void PsolaEngine::prepare (double sr, int sourceChannels, int numVoices, bool lowLatency)
{
    sampleRate = sr;
    channels = std::clamp (sourceChannels, 1, 2);
    voicesUsed = std::clamp (numVoices, 1, maxVoices);
    det.prepare (sr, lowLatency);

    latency = (int) std::lround (sr * (lowLatency ? 0.0135 : 0.0427));
    lookBack = latency / 2;

    size = 1;
    while (size < latency * 4 + 64)
        size <<= 1;
    mask = size - 1;

    for (int c = 0; c < 2; ++c)
        src[(size_t) c].assign ((size_t) (c < channels ? size : 1), 0.0f);
    monoRing.assign ((size_t) size, 0.0f);
    lpRing.assign ((size_t) size, 0.0f);
    markLpCoef = 1.0f - std::exp (-kTwoPi * 750.0f / (float) sr);

    window.resize (1025);
    for (size_t i = 0; i < window.size(); ++i)
        window[i] = 0.5f * (1.0f + std::cos (kPi * (float) i / 1024.0f));

    marks.assign (512, {});

    for (int v = 0; v < maxVoices; ++v)
    {
        auto& voice = voices[(size_t) v];
        const bool used = v < voicesUsed;
        for (int c = 0; c < 2; ++c)
            voice.acc[(size_t) c].assign ((size_t) (used && c < channels ? size : 1), 0.0f);
        voice.norm.assign ((size_t) (used ? size : 1), 0.0f);
    }
    reset();
}

void PsolaEngine::reset() noexcept
{
    det.reset();
    inPos = 0;
    hopIndex = 0;
    for (auto& s : src)
        std::fill (s.begin(), s.end(), 0.0f);
    std::fill (monoRing.begin(), monoRing.end(), 0.0f);
    std::fill (lpRing.begin(), lpRing.end(), 0.0f);
    markLp1 = markLp2 = 0.0f;
    periodHist.fill (0.0f);
    voicedHist.fill (false);
    markCount = 0;
    pendingMark = 0;

    for (auto& v : voices)
    {
        v.nextSynth = 0;
        v.synthFrac = 0.0;
        v.markIndex = 0;
        v.ratio.fill (1.0f);
        v.formant.fill (1.0f);
        v.unvoiced.fill (1.0f);
        for (auto& a : v.acc)
            std::fill (a.begin(), a.end(), 0.0f);
        std::fill (v.norm.begin(), v.norm.end(), 0.0f);
        v.out = {};
        v.voicedMix = 0.0f;
    }
}

void PsolaEngine::setVoice (int v, float pitchRatio, float formantRatio, float unvoicedGain) noexcept
{
    if (v < 0 || v >= voicesUsed)
        return;
    auto& voice = voices[(size_t) v];
    const size_t k = (size_t) (hopIndex % ratioHistory);
    voice.ratio[k] = clampf (pitchRatio, 0.25f, 4.0f);
    voice.formant[k] = clampf (formantRatio, 0.5f, 2.0f);
    voice.unvoiced[k] = unvoicedGain;
}

float PsolaEngine::sourceAt (int c, double pos) const noexcept
{
    const long long i = (long long) std::floor (pos);
    const float t = (float) (pos - (double) i);
    const auto& s = src[(size_t) c];
    const float a = s[(size_t) (i & mask)];
    const float b = s[(size_t) ((i + 1) & mask)];
    return a + (b - a) * t;
}

bool PsolaEngine::push (const float* frame) noexcept
{
    const size_t idx = (size_t) (inPos & mask);
    float mono = 0.0f;
    for (int c = 0; c < channels; ++c)
    {
        src[(size_t) c][idx] = frame[c];
        mono += frame[c];
    }
    mono /= (float) channels;
    monoRing[idx] = mono;
    markLp1 += markLpCoef * (mono - markLp1);
    markLp2 += markLpCoef * (markLp1 - markLp2);
    lpRing[idx] = markLp2;

    const bool estimate = det.push (mono);
    if (estimate)
    {
        ++hopIndex;
        const size_t k = (size_t) (hopIndex % ratioHistory);
        voicedHist[k] = det.isVoiced();
        periodHist[k] = det.isVoiced() ? det.getPeriod() : 0.0f;
        // Until the module sets new ratios, keep the previous hop's.
        const size_t prev = (size_t) ((hopIndex - 1) % ratioHistory);
        for (int v = 0; v < voicesUsed; ++v)
        {
            auto& voice = voices[(size_t) v];
            voice.ratio[k] = voice.ratio[prev];
            voice.formant[k] = voice.formant[prev];
            voice.unvoiced[k] = voice.unvoiced[prev];
        }
    }

    ++inPos;
    placeMarks();

    const long long synthLimit = inPos - 1 - lookBack;
    for (int v = 0; v < voicesUsed; ++v)
    {
        auto& voice = voices[(size_t) v];
        int guard = 0;
        while (voice.nextSynth <= synthLimit && guard++ < 64)
            placeGrain (voice);
    }

    // Emit the sample that is now complete.
    const long long t = inPos - 1 - latency;
    const size_t ti = (size_t) (t & mask);
    const int hop = det.getHop();
    long long kt = (t + det.getAnalysisCentre()) / hop;
    kt = std::clamp (kt, (long long) hopIndex - ratioHistory + 2, (long long) hopIndex);
    const size_t hkt = (size_t) (((kt % ratioHistory) + ratioHistory) % ratioHistory);
    const bool voicedAtT = t >= 0 && voicedHist[hkt] && periodHist[hkt] > 4.0f;
    const float vMixCoef = 1.0f - std::exp (-1.0f / (float) std::max (1.0, sampleRate * 0.008)); // 8 ms smooth crossfade

    for (int v = 0; v < voicesUsed; ++v)
    {
        auto& voice = voices[(size_t) v];
        voice.voicedMix += vMixCoef * ((voicedAtT ? 1.0f : 0.0f) - voice.voicedMix);
        const float nrm = std::max (voice.norm[ti], 0.15f);
        const bool passDryUnvoiced = std::abs (voice.formant[hkt] - 1.0f) < 0.01f;
        const float uvGain = voice.unvoiced[hkt];
        for (int c = 0; c < channels; ++c)
        {
            const float wet = t >= 0 ? voice.acc[(size_t) c][ti] / nrm : 0.0f;
            if (passDryUnvoiced && t >= 0)
            {
                const float dryU = src[(size_t) c][ti] * uvGain;
                voice.out[(size_t) c] = dryU + (wet - dryU) * voice.voicedMix;
            }
            else
            {
                voice.out[(size_t) c] = wet;
            }
            voice.acc[(size_t) c][ti] = 0.0f;
        }
        voice.norm[ti] = 0.0f;
    }
    return estimate;
}

void PsolaEngine::placeMarks() noexcept
{
    const int hop = det.getHop();
    const int centre = det.getAnalysisCentre();
    const float unvoicedPeriod = (float) (sampleRate * 0.004);

    for (int guard = 0; guard < 8; ++guard)
    {
        // Exact hop alignment with YIN analysis window centre.
        long long k = (pendingMark + centre) / hop;
        k = std::clamp (k, (long long) hopIndex - ratioHistory + 2, (long long) hopIndex);
        const size_t hk = (size_t) (((k % ratioHistory) + ratioHistory) % ratioHistory);
        const bool voiced = voicedHist[hk] && periodHist[hk] > 4.0f;
        const float period = voiced ? periodHist[hk] : unvoicedPeriod;
        const int search = voiced ? (int) (period * 0.22f) : 0;
        const int corrHalf = voiced ? std::max (4, (int) (period * 0.25f)) : 0;

        if (pendingMark + search + corrHalf >= inPos)
            return;

        long long pos = pendingMark;
        if (voiced && search > 0)
        {
            // Phase-Locked Cross-Correlation against previous voiced mark (zero left/right bias).
            const bool hasPrev = markCount > 0 && marks[(markCount - 1) % marks.size()].voiced;
            const long long lastPos = hasPrev ? marks[(markCount - 1) % marks.size()].pos : -1000000;
            const long long from = std::max (pendingMark - search, lastPos + (long long) (period * 0.65f));
            const int corrStep = std::max (1, corrHalf / 4);

            float best = -1.0e9f;
            for (long long p = from; p <= pendingMark + search; ++p)
            {
                float score = lpRing[(size_t) (p & mask)];
                if (hasPrev)
                {
                    float dot = 0.0f;
                    for (int d = -corrHalf; d <= corrHalf; d += corrStep)
                        dot += lpRing[(size_t) ((p + d) & mask)] * lpRing[(size_t) ((lastPos + d) & mask)];
                    score = dot * 4.0f + score * 0.35f;
                }
                if (score > best)
                {
                    best = score;
                    pos = p;
                }
            }
        }

        marks[markCount % marks.size()] = { pos, period, voiced };
        ++markCount;
        pendingMark = pos + std::max (8LL, (long long) std::lround (period));
    }
}

void PsolaEngine::placeGrain (Voice& v) noexcept
{
    const long long s = v.nextSynth;
    const size_t cap = marks.size();

    if (markCount == 0)
    {
        v.nextSynth += 64;
        return;
    }

    if (markCount > cap && v.markIndex < markCount - cap)
        v.markIndex = markCount - cap;
    while (v.markIndex + 1 < markCount && marks[(v.markIndex + 1) % cap].pos <= s)
        ++v.markIndex;

    const Mark* m = &marks[v.markIndex % cap];
    if (v.markIndex + 1 < markCount)
    {
        const Mark& next = marks[(v.markIndex + 1) % cap];
        if (std::llabs (next.pos - s) < std::llabs (m->pos - s))
            m = &next;
    }

    const int hop = det.getHop();
    long long k = (s + det.getAnalysisCentre()) / hop;
    k = std::clamp (k, (long long) hopIndex - ratioHistory + 2, (long long) hopIndex);
    const size_t hk = (size_t) (((k % ratioHistory) + ratioHistory) % ratioHistory);

    const float ratio = m->voiced ? v.ratio[hk] : 1.0f;
    // Formant-envelope protection: on large pitch intervals (|ratio - 1| > 0.22, e.g. Harmony 5th/Octave),
    // mildly counter-compensate formant shift when user left formant neutral (1.0) to reduce nasal/chipmunk color.
    float formant = v.formant[hk];
    if (m->voiced && std::abs (formant - 1.0f) < 0.01f && (ratio > 1.22f || ratio < 0.80f))
        formant = clampf (std::pow (ratio, -0.18f), 0.78f, 1.28f);
    const float gain = m->voiced ? 1.0f : v.unvoiced[hk];
    const float period = m->period;
    const float synthPeriod = period / ratio;

    // Complete Hann overlap for both up- and down-shifts (clamped cleanly to lookBack),
    // reducing multi-grain comb-filter phasiness on up-shifts while keeping norm >= 1.20.
    float half = std::max (synthPeriod * 1.15f, period * 0.90f);
    half = std::min (half, ((float) lookBack - period * 0.5f) / formant - 2.0f);
    half = std::min (half, (float) (latency - lookBack - 2));
    half = std::max (half, 8.0f);
    const int h = (int) half;
    const float toTable = 1024.0f / half;

    if (gain > 0.0f)
    {
        for (int n = -h + 1; n < h; ++n)
        {
            const float w = window[(size_t) std::min (1024, (int) ((float) std::abs (n) * toTable))];
            const size_t o = (size_t) ((s + n) & mask);
            const double srcPos = (double) m->pos + (double) n * formant;
            for (int c = 0; c < channels; ++c)
                v.acc[(size_t) c][o] += w * gain * sourceAt (c, srcPos);
            v.norm[o] += w;
        }
    }

    v.synthFrac += std::max (8.0f, synthPeriod);
    const long long step = (long long) v.synthFrac;
    v.synthFrac -= (double) step;
    v.nextSynth += step;
}

float PsolaEngine::read (int v, int c) const noexcept
{
    return voices[(size_t) v].out[(size_t) std::min (c, channels - 1)];
}

float PsolaEngine::readDry (int c) const noexcept
{
    const long long t = inPos - 1 - latency;
    if (t < 0)
        return 0.0f;
    return src[(size_t) std::min (c, channels - 1)][(size_t) (t & mask)];
}
} // namespace ttmix::dsp
