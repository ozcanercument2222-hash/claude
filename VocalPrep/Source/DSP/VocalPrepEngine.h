#pragma once

#include "DSP/Fft.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <vector>

/** Vocal Prep DSP engine (no JUCE; allocation only in prepare(); safe on the audio thread).

    Signal chain, per sample block:
      input -> vocal staging gain -> de-bleed (adaptive cancellation of the sidechain beat, then a
      residual suppressor) -> de-noise -> de-reverb -> de-breath -> output

    The four cleaning stages share one analysis: an STFT of the de-bled signal (frame N, hop N/4,
    sqrt-Hann). Their gains are combined per bin and linked across channels (the stereo image does
    not move). Two ways to apply them:
      quality (default)  the STFT is resynthesised (overlap-add): latency N samples (~23 ms)
      zero latency       the gains become a minimum-phase FIR applied to the newest samples:
                         latency 0, the gains follow the signal about half a frame late
    De-bleed's cancellation is a time-domain FIR adapted by a block frequency-domain NLMS (FLMS
    with per-bin power normalisation); it adapts where the input is coherent with the beat (the
    bleed) and slows where the voice dominates, so singing does not disturb it. */
namespace vp::dsp
{
constexpr int kMaxChannels = 2;

struct Settings
{
    float denoise = 0.0f, dereverb = 0.0f, debreath = 0.0f, debleed = 0.0f;   // 0 .. 1
    bool sidechain = false, zeroLatency = false, staging = false, bypass = false;
    float targetDb = -18.0f;          // vocal staging target (RMS of the singing)
};

/** What vocal staging has learned: the gated mean power of the raw input in 100 ms blocks. */
struct StagingState
{
    double sumPower = 0.0;
    int blocks = 0;
};

/** Written by the audio thread, read by the editor (atomics only). */
struct Meters
{
    std::atomic<float> denoiseDb { 0.0f }, dereverbDb { 0.0f }, debreathDb { 0.0f }, debleedDb { 0.0f };
    std::atomic<float> rmsDb { -120.0f };          // staged signal, 300 ms RMS
    std::atomic<float> stagingGainDb { 0.0f };     // the staging gain applied now
    std::atomic<float> learnedSeconds { 0.0f };    // singing the staging has measured
    std::atomic<float> sidechainDb { -120.0f };    // sidechain input, 300 ms RMS (is a beat arriving?)
};

/** Dot product with eight independent sums (the compiler can use SIMD without fast-math); n % 8 == 0. */
inline float dot8 (const float* a, const float* b, int n) noexcept
{
    float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f, s4 = 0.0f, s5 = 0.0f, s6 = 0.0f, s7 = 0.0f;
    for (int i = 0; i < n; i += 8)
    {
        s0 += a[i] * b[i];         s1 += a[i + 1] * b[i + 1];
        s2 += a[i + 2] * b[i + 2]; s3 += a[i + 3] * b[i + 3];
        s4 += a[i + 4] * b[i + 4]; s5 += a[i + 5] * b[i + 5];
        s6 += a[i + 6] * b[i + 6]; s7 += a[i + 7] * b[i + 7];
    }
    return ((s0 + s1) + (s2 + s3)) + ((s4 + s5) + (s6 + s7));
}

inline float dbToGain (float db) noexcept { return std::pow (10.0f, db * 0.05f); }
inline float powerToDb (double p) noexcept { return p > 1.0e-14 ? (float) (10.0 * std::log10 (p)) : -140.0f; }
inline float sanitize (float x) noexcept { return std::isfinite (x) ? std::clamp (x, -64.0f, 64.0f) : 0.0f; }

class Engine
{
public:
    /** Frame of the analysis: ~23 ms at every rate (1024 up to 50 kHz, 2048 up to 100 kHz, 4096). */
    static int frameSizeFor (double sampleRate) noexcept
    {
        return sampleRate <= 50000.0 ? 1024 : (sampleRate <= 100000.0 ? 2048 : 4096);
    }

    int latencySamples (bool zeroLatency) const noexcept { return zeroLatency ? 0 : N; }
    int frameSize() const noexcept { return N; }

    void prepare (double sampleRate, int /*maxBlock*/, int channels)
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        nc = std::clamp (channels, 1, kMaxChannels);
        N = frameSizeFor (sr);
        H = N / 4;
        K = N / 2 + 1;
        // bleed path ~11 ms at every rate (a headphone leak is a few ms plus early reflections).
        // MEASURED: the 23 ms block used at 44.1 / 48 kHz before updated half as often and, with some
        // beats and block positions, never converged (9 - 15 dB instead of 25 - 30); 11 ms blocks are
        // robust across beats and positions, and cheaper.
        L = N / 2;
        Z = N / 4;                               // zero-latency FIR: ~6 ms (N / 2 MEASURED: barely better, twice the work)
        fft.prepare (N);
        aecFft.prepare (2 * L);

        wa.assign ((size_t) N, 0.0f);
        for (int n = 0; n < N; ++n)              // periodic sqrt-Hann (analysis = synthesis window)
            wa[(size_t) n] = (float) std::sqrt (0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * n / N));
        // the window's own autocorrelation, for the voicing measure (unbiased normalisation)
        wac.assign ((size_t) N, 0.0f);
        {
            double e0 = 0.0;
            for (int n = 0; n < N; ++n)
                e0 += (double) wa[(size_t) n] * wa[(size_t) n];
            for (int t = 0; t < N; ++t)
            {
                double s = 0.0;
                for (int n = 0; n + t < N; n += 4)
                    s += (double) wa[(size_t) n] * wa[(size_t) (n + t)];
                wac[(size_t) t] = (float) (4.0 * s / e0);
            }
        }

        for (int c = 0; c < kMaxChannels; ++c)
        {
            ana[c].assign ((size_t) N, 0.0f);
            spec[c].assign ((size_t) N, {});
            ola[c].assign ((size_t) (2 * N), 0.0f);
            dry[c].assign ((size_t) N, 0.0f);
            zlHist[c].assign ((size_t) (2 * Z), 0.0f);
            aecW[c].assign ((size_t) L, 0.0f);
            aecB[c].assign ((size_t) L, 0.0f);
            aecE[c].assign ((size_t) L, 0.0f);
            aecX[c].assign ((size_t) (2 * L), 0.0f);
            aecSxx[c].assign ((size_t) (L + 1), 0.0f);
            aecSxr[c].assign ((size_t) (L + 1), {});
        }
        scAna.assign ((size_t) N, 0.0f);
        scSpec.assign ((size_t) N, {});
        work.assign ((size_t) N, {});
        work2.assign ((size_t) N, {});
        aecR.assign ((size_t) (2 * L), 0.0f);
        aecHist.assign ((size_t) (2 * L), 0.0f);
        aecRf.assign ((size_t) (2 * L), {});
        aecTmp.assign ((size_t) (2 * L), {});
        aecPrr.assign ((size_t) (L + 1), 0.0f);
        aecSrr.assign ((size_t) (L + 1), 0.0f);

        for (auto* v : { &G, &Gs, &Gbl, &Gdn, &Grv, &P, &Pe, &Pr, &rmin, &S, &lam, &prevA2, &Q, &Qprev, &pk, &tmpK })
            v->assign ((size_t) K, 0.0f);
        hCur.assign ((size_t) Z, 0.0f);
        hPrev.assign ((size_t) Z, 0.0f);

        const double dt = (double) H / sr;     // one hop
        auto perHop = [dt] (double dbPerSecond) { return (float) std::pow (10.0, dbPerSecond * dt / 10.0); };
        riseNoise = perHop (2.0);               // noise floor tracker may rise 2 dB/s
        riseBleed = perHop (3.0);               // bleed coupling tracker may rise 3 dB/s
        peakFall = perHop (-25.0);              // de-reverb peak tracker falls 25 dB/s
        hopSeconds = (float) dt;
        stageBlockLen = std::max (1, (int) std::lround (0.1 * sr));
        stageCoef = 1.0f - (float) std::exp (-1.0 / (0.3 * sr));
        rmsCoef = 1.0f - (float) std::exp (-1.0 / (0.3 * sr));
        fadeStep = 1.0f / (float) std::max (1.0, 0.005 * sr);
        bypassStep = 1.0f / (float) std::max (1.0, 0.010 * sr);
        reset();
    }

    void reset() noexcept
    {
        for (int c = 0; c < kMaxChannels; ++c)
        {
            std::fill (ana[c].begin(), ana[c].end(), 0.0f);
            std::fill (ola[c].begin(), ola[c].end(), 0.0f);
            std::fill (dry[c].begin(), dry[c].end(), 0.0f);
            std::fill (zlHist[c].begin(), zlHist[c].end(), 0.0f);
            std::fill (aecW[c].begin(), aecW[c].end(), 0.0f);
            std::fill (aecB[c].begin(), aecB[c].end(), 0.0f);
            std::fill (aecE[c].begin(), aecE[c].end(), 0.0f);
            std::fill (aecX[c].begin(), aecX[c].end(), 0.0f);
            std::fill (aecSxx[c].begin(), aecSxx[c].end(), 0.0f);
            std::fill (aecSxr[c].begin(), aecSxr[c].end(), Cpx {});
        }
        std::fill (scAna.begin(), scAna.end(), 0.0f);
        std::fill (aecR.begin(), aecR.end(), 0.0f);
        std::fill (aecHist.begin(), aecHist.end(), 0.0f);
        std::fill (aecPrr.begin(), aecPrr.end(), 0.0f);
        std::fill (aecSrr.begin(), aecSrr.end(), 0.0f);
        std::fill (G.begin(), G.end(), 1.0f);
        std::fill (Gs.begin(), Gs.end(), 1.0f);
        for (auto* v : { &Gbl, &Gdn, &Grv })
            std::fill (v->begin(), v->end(), 1.0f);
        for (auto* v : { &P, &Pe, &Pr, &S, &lam, &prevA2, &Q, &Qprev, &pk })
            std::fill (v->begin(), v->end(), 0.0f);
        std::fill (rmin.begin(), rmin.end(), 1.0e-4f);
        std::fill (hCur.begin(), hCur.end(), 0.0f);
        std::fill (hPrev.begin(), hPrev.end(), 0.0f);
        hCur[0] = hPrev[0] = 1.0f;
        xfade = 1.0f;
        anaPos = hopCount = dryPos = zlPos = aecPos = aecFill = aecQuietHops = 0;
        blkLx = blkLr = 0.0;
        blkEf = blkEb = 0.0;
        minLevDb = 100.0f;
        absTime = 0;
        firstFrame = true;
        Gbr = 1.0f;
        breathRun = 0;
        activeDb = -120.0f;
        rmsPow = scPow = 0.0;
        stageAcc = 0.0;
        stageN = 0;
        stageGain = dbToGain (stageTargetDb());
        fade = 1.0f;
        bypassMix = 0.0f;
        hopEx = hopEe = hopEr = 0.0;
        dnDisp = rvDisp = brDisp = blDisp = 0.0f;
    }

    /** Learned staging, from the message thread (session load); applied at the next block. */
    void setStagingState (StagingState st) noexcept
    {
        st.blocks = std::max (0, st.blocks);
        pendSum.store (st.sumPower);
        pendBlocks.store (st.blocks);
        pendSet.store (true);
        pubSum.store (st.sumPower);              // a save before the next block must already see it
        pubBlocks.store (st.blocks);
    }
    /** Forget what staging has learned (re-learn from now on). */
    void resetStaging() noexcept
    {
        pendReset.store (true);
        pubSum.store (0.0);
        pubBlocks.store (0);
    }
    /** Snapshot of what staging has learned, for the session (any thread). */
    StagingState stagingState() const noexcept { return { pubSum.load(), pubBlocks.load() }; }

    Meters meters;

    void process (float* const* io, int numCh, const float* const* sc, int numSc, int numSamples, const Settings& s) noexcept
    {
        if (N == 0 || io == nullptr)
            return;
        const int chs = std::clamp (numCh, 1, nc);
        const bool useSc = s.sidechain && sc != nullptr && numSc > 0;
        const bool bleedOn = useSc && s.debleed > 0.0f;
        settings = s;

        if (pendReset.exchange (false))
        {
            stSum = 0.0;
            stBlocks = 0;
        }
        if (pendSet.exchange (false))
        {
            stSum = pendSum.load();
            stBlocks = pendBlocks.load();
            stageGain = dbToGain (stageTargetDb());       // a loaded session starts at its gain
        }
        const float targetGain = dbToGain (stageTargetDb());

        for (int i = 0; i < numSamples; ++i)
        {
            // ---- sidechain (the beat): mono
            float r = 0.0f;
            if (useSc)
            {
                for (int c = 0; c < numSc; ++c)
                    r += sc[c] != nullptr ? sanitize (sc[c][i]) : 0.0f;
                r /= (float) numSc;
            }
            scPow += ((double) r * r - scPow) * rmsCoef;
            hopEr += (double) r * r;

            // ---- vocal staging: statistics of the raw input, then the (smoothed) gain
            float raw[kMaxChannels] = { 0.0f, 0.0f };
            double rawPow = 0.0;
            for (int c = 0; c < chs; ++c)
            {
                raw[c] = sanitize (io[c][i]);
                rawPow += (double) raw[c] * raw[c];
            }
            for (int c = chs; c < nc; ++c)
                raw[c] = raw[0];
            stageTick (rawPow / chs, s.staging);
            stageGain += (targetGain - stageGain) * stageCoef;

            float x[kMaxChannels], e[kMaxChannels];
            double stagedPow = 0.0;
            for (int c = 0; c < nc; ++c)
            {
                x[c] = raw[c] * stageGain;
                stagedPow += (double) x[c] * x[c];
            }
            rmsPow += (stagedPow / nc - rmsPow) * rmsCoef;

            // ---- de-bleed, part 1: the adaptive filter's estimate of the bleed, subtracted. It works
            // on the input before staging (and its result is staged), so the path it learns and its
            // learning decision do not move when the staging gain does.
            aecPushRef (r);
            float eb[kMaxChannels];
            const bool sameIn = nc == 2 && chs == 2 && std::memcmp (&raw[0], &raw[1], sizeof (float)) == 0;   // dual mono, bit for bit
            blkDual = blkDual && sameIn;
            float yf = 0.0f, yb = 0.0f;
            for (int c = 0; c < nc; ++c)
            {
                if (bleedOn && (c == 0 || ! sameIn))
                {
                    yf = aecPredict (aecW[c]);
                    yb = aecPredict (aecB[c]);
                }
                const float ef = bleedOn ? raw[c] - yf : raw[c];
                eb[c] = bleedOn ? raw[c] - yb : raw[c];
                e[c] = bleedOn ? ef * stageGain : x[c];
                hopEx += (double) raw[c] * raw[c];
                hopEe += (double) ef * ef;
                blkEf += (double) ef * ef;
                blkEb += (double) eb[c] * eb[c];
            }

            // ---- analysis frame every hop
            for (int c = 0; c < nc; ++c)
                ana[c][(size_t) anaPos] = e[c];
            scAna[(size_t) anaPos] = r;
            anaPos = (anaPos + 1) % N;
            if (++hopCount == H)
            {
                hopCount = 0;
                analyse (useSc, bleedOn);
            }
            aecPushBlock (raw, eb, bleedOn);

            // ---- output
            const bool modeWanted = s.zeroLatency;
            if (modeWanted != zl && fade <= 0.0f)
            {
                zl = modeWanted;                                // switch while silent
                for (int c = 0; c < kMaxChannels; ++c)
                {
                    std::fill (ola[c].begin(), ola[c].end(), 0.0f);
                    std::fill (dry[c].begin(), dry[c].end(), 0.0f);
                    std::fill (zlHist[c].begin(), zlHist[c].end(), 0.0f);
                }
            }
            const float fadeTarget = modeWanted != zl ? 0.0f : 1.0f;
            fade = fadeTarget > fade ? std::min (fadeTarget, fade + fadeStep) : std::max (fadeTarget, fade - fadeStep);
            const float byTarget = s.bypass ? 1.0f : 0.0f;
            bypassMix = byTarget > bypassMix ? std::min (byTarget, bypassMix + bypassStep) : std::max (byTarget, bypassMix - bypassStep);

            for (int c = 0; c < chs; ++c)
            {
                float y, d;
                if (zl)
                {
                    y = zlApply (c, e[c]);
                    d = raw[c];
                }
                else
                {
                    const size_t at = (size_t) ((absTime - N) & (2 * N - 1));   // N samples ago (2N is a power of two)
                    y = absTime >= N ? ola[c][at] : 0.0f;
                    ola[c][at] = 0.0f;
                    d = dry[c][(size_t) dryPos];
                    dry[c][(size_t) dryPos] = raw[c];
                }
                io[c][i] = (bypassMix >= 1.0f ? d : y + bypassMix * (d - y)) * fade;   // fully bypassed: the input, bit for bit
            }
            if (zl)
                zlPos = (zlPos + Z - 1) % Z;
            else
            {
                if (chs < nc)                                   // keep the unused channel's delay line moving
                    for (int c = chs; c < nc; ++c)
                    {
                        ola[c][(size_t) ((absTime - N) & (2 * N - 1))] = 0.0f;
                        dry[c][(size_t) dryPos] = raw[c];
                    }
                dryPos = (dryPos + 1) % N;
            }
            if (xfade < 1.0f)
                xfade = std::min (1.0f, xfade + 1.0f / (float) H);
            ++absTime;
        }

        // ---- meters (per block)
        meters.rmsDb.store (powerToDb (rmsPow));
        meters.sidechainDb.store (useSc ? powerToDb (scPow) : -120.0f);
        meters.stagingGainDb.store (20.0f * std::log10 (std::max (stageGain, 1.0e-6f)));
        meters.learnedSeconds.store ((float) stBlocks * 0.1f);
        pubSum.store (stSum);
        pubBlocks.store (stBlocks);
    }

private:
    //------------------------------------------------------------------ staging
    float stageTargetDb() const noexcept
    {
        if (! settings.staging || stBlocks <= 0)
            return 0.0f;
        const float measured = powerToDb (stSum / stBlocks);
        return std::clamp (settings.targetDb - measured, -24.0f, 24.0f);
    }

    /** 100 ms blocks of the raw input: blocks louder than -50 dBFS and not more than 20 dB under
        the running mean count as singing (silence and room tone between phrases do not). */
    void stageTick (double pow, bool learning) noexcept
    {
        stageAcc += pow;
        if (++stageN < stageBlockLen)
            return;
        const double p = stageAcc / stageN;
        stageAcc = 0.0;
        stageN = 0;
        if (! learning || p < 1.0e-5)
            return;
        if (stBlocks > 0 && powerToDb (p) < powerToDb (stSum / stBlocks) - 20.0f)
            return;
        stSum += p;
        ++stBlocks;
    }

    //------------------------------------------------------------------ de-bleed: adaptive filter
    void aecPushRef (float r) noexcept
    {
        aecPos = (aecPos + L - 1) % L;
        aecHist[(size_t) aecPos] = r;               // double-written: [aecPos, aecPos + L) is r(t), r(t-1), ...
        aecHist[(size_t) (aecPos + L)] = r;
        aecR[(size_t) (L + aecFill)] = r;           // current block, after the previous one
    }

    float aecPredict (const std::vector<float>& taps) const noexcept
    {
        return dot8 (taps.data(), aecHist.data() + aecPos, L);
    }

    void aecPushBlock (const float* x, const float* e, bool adapt) noexcept
    {
        for (int c = 0; c < nc; ++c)
        {
            aecX[c][(size_t) (L + aecFill)] = x[c];
            aecE[c][(size_t) aecFill] = e[c];
        }
        if (++aecFill < L)
            return;
        aecFill = 0;
        if (adapt)
            aecUpdate();
        else
        {
            aecQuietHops = 0;
            blkLx = blkLr = 0.0;
        }
        blkEf = blkEb = 0.0;
        blkDual = true;
        // the current block becomes the previous one
        std::copy (aecR.begin() + L, aecR.end(), aecR.begin());
        for (int c = 0; c < nc; ++c)
            std::copy (aecX[c].begin() + L, aecX[c].end(), aecX[c].begin());
    }

    /** One block of constrained FLMS: W += mu * coherence * conj(R) E / (P + delta), time-domain taps. */
    void aecUpdate() noexcept
    {
        const int M = 2 * L;
        const int quiet = aecQuietHops;
        const double bx = blkLx, br = blkLr;
        aecQuietHops = 0;
        blkLx = blkLr = 0.0;
        if (quiet < L / H)                            // somebody sings in this block: no learning, no comparison
            return;
        if (powerToDb (bx / ((double) L * nc) + 1.0e-14) - powerToDb (br / (double) L + 1.0e-14) > minLevDb + 6.0f)
            return;                                   // ... or the block as a whole is louder than bleed alone
        double refEnergy = 0.0;
        for (int n = L; n < M; ++n)
            refEnergy += (double) aecR[(size_t) n] * aecR[(size_t) n];
        if (refEnergy / L < 1.0e-9)                   // no beat in this block (below -90 dBFS)
            return;
        // only bleed here: whichever filter leaves less of it is the better one
        if (blkEb < 0.7 * blkEf)                      // the background cancels clearly better: use it
            for (int c = 0; c < nc; ++c)
                std::copy (aecB[c].begin(), aecB[c].end(), aecW[c].begin());
        else if (blkEb > 2.0 * blkEf)                 // the background went wrong: restart it from the foreground
            for (int c = 0; c < nc; ++c)
                std::copy (aecW[c].begin(), aecW[c].end(), aecB[c].begin());
        for (int n = 0; n < M; ++n)
            aecRf[(size_t) n] = { aecR[(size_t) n], 0.0f };
        aecFft.forward (aecRf.data());
        double meanP = 0.0;
        for (int k = 0; k <= L; ++k)
        {
            const float p = norm (aecRf[(size_t) k]);
            // the step's normaliser rises at once and falls slowly: at a kick the block's power can be
            // far above a smoothed estimate, and the step would overshoot (MEASURED: with a 0.3 smoother
            // a periodic beat could keep the filter from converging, ~7 dB, depending on where the
            // beat's hits fall in the block grid)
            aecPrr[(size_t) k] = p > aecPrr[(size_t) k] ? p : aecPrr[(size_t) k] + (p - aecPrr[(size_t) k]) * 0.3f;
            aecSrr[(size_t) k] += (p - aecSrr[(size_t) k]) * 0.15f;
            meanP += aecPrr[(size_t) k];
        }
        const float delta = (float) (1.0e-3 * meanP / (L + 1) + 1.0e-12);
        constexpr float mu = 0.5f;

        const bool dual = blkDual && nc == 2;
        for (int c = 0; c < (dual ? 1 : nc); ++c)
        {
            // coherence of the input with the beat: high where bleed dominates (adapt), low where the voice does
            for (int n = 0; n < M; ++n)
                aecTmp[(size_t) n] = { aecX[c][(size_t) n], 0.0f };
            aecFft.forward (aecTmp.data());
            for (int k = 0; k <= L; ++k)
            {
                const Cpx X = aecTmp[(size_t) k], R = aecRf[(size_t) k];
                aecSxx[c][(size_t) k] += (norm (X) - aecSxx[c][(size_t) k]) * 0.15f;
                aecSxr[c][(size_t) k] = aecSxr[c][(size_t) k] + (X * conj (R) - aecSxr[c][(size_t) k]) * 0.15f;
            }
            // error block, zero-padded in front
            for (int n = 0; n < L; ++n)
            {
                aecTmp[(size_t) n] = {};
                aecTmp[(size_t) (L + n)] = { aecE[c][(size_t) n], 0.0f };
            }
            aecFft.forward (aecTmp.data());
            for (int k = 0; k <= L; ++k)
            {
                const float sxx = aecSxx[c][(size_t) k], srr = aecSrr[(size_t) k];
                const float coh = std::clamp (norm (aecSxr[c][(size_t) k]) / (sxx * srr + 1.0e-20f), 0.0f, 1.0f);
                const float step = mu * coh / (aecPrr[(size_t) k] + delta);
                aecTmp[(size_t) k] = conj (aecRf[(size_t) k]) * aecTmp[(size_t) k] * step;
            }
            for (int k = 1; k < L; ++k)                // real gradient: Hermitian spectrum
                aecTmp[(size_t) (M - k)] = conj (aecTmp[(size_t) k]);
            aecFft.inverse (aecTmp.data());
            float* w = aecB[c].data();
            for (int t = 0; t < L; ++t)                // gradient constraint: the first L lags only
            {
                const float v = w[t] + aecTmp[(size_t) t].re;
                w[t] = std::isfinite (v) ? std::clamp (v, -4.0f, 4.0f) : 0.0f;
            }
        }
        if (dual)
        {
            aecB[1] = aecB[0];
            aecW[1] = aecW[0];
            aecSxx[1] = aecSxx[0];
            aecSxr[1] = aecSxr[0];
        }
    }

    //------------------------------------------------------------------ zero latency: min-phase FIR
    float zlApply (int c, float e) noexcept
    {
        float* hist = zlHist[c].data();
        hist[zlPos] = e;
        hist[zlPos + Z] = e;
        const float* h = hist + zlPos;                 // e(t), e(t-1), ...
        const float a = dot8 (hCur.data(), h, Z);
        if (xfade >= 1.0f)
            return a;
        const float b = dot8 (hPrev.data(), h, Z);
        return b + xfade * (a - b);
    }

    /** Minimum-phase impulse response of the gain curve G (real cepstrum, folded), Z taps. */
    void designMinPhase() noexcept
    {
        for (int k = 0; k < K; ++k)
            work[(size_t) k] = { std::log (std::max (G[(size_t) k], 1.0e-4f)), 0.0f };
        for (int k = 1; k < K - 1; ++k)
            work[(size_t) (N - k)] = work[(size_t) k];
        fft.inverse (work.data());                     // real cepstrum
        work[0].im = 0.0f;
        for (int n = 1; n < N / 2; ++n)
            work[(size_t) n] = { 2.0f * work[(size_t) n].re, 0.0f };
        work[(size_t) (N / 2)].im = 0.0f;
        for (int n = N / 2 + 1; n < N; ++n)
            work[(size_t) n] = {};
        fft.forward (work.data());
        for (int k = 0; k < N; ++k)
        {
            const float m = std::exp (std::clamp (work[(size_t) k].re, -20.0f, 4.0f));
            work[(size_t) k] = { m * std::cos (work[(size_t) k].im), m * std::sin (work[(size_t) k].im) };
        }
        fft.inverse (work.data());
        std::copy (hCur.begin(), hCur.end(), hPrev.begin());
        const int fadeFrom = Z * 3 / 4;
        for (int t = 0; t < Z; ++t)
        {
            float v = work[(size_t) t].re;
            if (t >= fadeFrom)
                v *= 0.5f + 0.5f * std::cos (3.14159265358979323846f * (float) (t - fadeFrom) / (float) (Z - fadeFrom));
            hCur[(size_t) t] = std::isfinite (v) ? v : (t == 0 ? 1.0f : 0.0f);
        }
        xfade = 0.0f;
    }

    //------------------------------------------------------------------ analysis (every hop)
    void analyse (bool useSc, bool bleedOn) noexcept
    {
        const Settings& s = settings;
        const float tiny = 1.0e-12f;

        // spectra of the newest frame (oldest sample first)
        for (int c = 0; c < nc; ++c)
        {
            for (int n = 0; n < N; ++n)
                spec[c][(size_t) n] = { ana[c][(size_t) ((anaPos + n) % N)] * wa[(size_t) n], 0.0f };
            fft.forward (spec[c].data());
        }
        if (useSc)
        {
            for (int n = 0; n < N; ++n)
                scSpec[(size_t) n] = { scAna[(size_t) ((anaPos + n) % N)] * wa[(size_t) n], 0.0f };
            fft.forward (scSpec.data());
        }
        double pIn = 0.0;
        for (int k = 0; k < K; ++k)
        {
            float p = 0.0f;
            for (int c = 0; c < nc; ++c)
                p += norm (spec[c][(size_t) k]);
            P[(size_t) k] = p / (float) nc;            // linked across channels
            if (k > 0)
                pIn += P[(size_t) k];
        }

        // ---- de-bleed, part 2: what the cancellation leaves of the beat, suppressed
        if (bleedOn)
        {
            const float beta = 1.0f + 2.0f * s.debleed, floorG = dbToGain (-(6.0f + 24.0f * s.debleed));
            for (int k = 0; k < K; ++k)
            {
                Pe[(size_t) k] += (P[(size_t) k] - Pe[(size_t) k]) * 0.5f;
                Pr[(size_t) k] += (norm (scSpec[(size_t) k]) - Pr[(size_t) k]) * 0.5f;
                if (Pr[(size_t) k] > 1.0e-9f)
                {
                    const float ratio = Pe[(size_t) k] / Pr[(size_t) k];
                    float& m = rmin[(size_t) k];
                    m = ratio < m ? m + (ratio - m) * 0.3f : std::min (m * riseBleed, ratio);
                }
                const float res = rmin[(size_t) k] * Pr[(size_t) k];
                Gbl[(size_t) k] = std::clamp (1.0f - beta * res / (Pe[(size_t) k] + tiny), floorG, 1.0f);
            }
        }
        else
            std::fill (Gbl.begin(), Gbl.end(), 1.0f);

        // ---- de-noise: floor tracker (smoothed minimum, may rise 2 dB/s), decision-directed Wiener gain
        const float aDn = s.denoise, floorDn = dbToGain (-30.0f * aDn);
        double pAfterBl = 0.0, pAfterDn = 0.0;
        for (int k = 0; k < K; ++k)
        {
            const float p1 = P[(size_t) k] * Gbl[(size_t) k] * Gbl[(size_t) k];
            if (k > 0)
                pAfterBl += p1;
            S[(size_t) k] += (p1 - S[(size_t) k]) * 0.3f;
            float& l = lam[(size_t) k];
            if (firstFrame)
                l = S[(size_t) k];
            l = S[(size_t) k] < l ? l + (S[(size_t) k] - l) * 0.2f : std::min (l * riseNoise, S[(size_t) k]);
            float g = 1.0f;
            if (aDn > 0.0f)
            {
                const float noise = 1.5f * l * (1.0f + aDn) + tiny;
                const float gamma = p1 / noise;
                const float xi = 0.98f * prevA2[(size_t) k] / noise + 0.02f * std::max (gamma - 1.0f, 0.0f);
                g = std::max (floorDn, xi / (1.0f + xi));
            }
            Gdn[(size_t) k] = g;
            prevA2[(size_t) k] = g * g * p1;
            tmpK[(size_t) k] = p1 * g * g;           // into de-reverb
            if (k > 0)
                pAfterDn += tmpK[(size_t) k];
        }
        firstFrame = false;

        // ---- de-reverb: per bin, energy that only decays below its own recent peak is a tail
        const float aRv = s.dereverb;
        double pAfterRv = 0.0;
        {
            const float slope = 0.5f + 1.5f * aRv, maxAtt = 6.0f + 18.0f * aRv;
            for (int k = 0; k < K; ++k)
            {
                const float sm = 0.25f * tmpK[(size_t) std::max (0, k - 1)] + 0.5f * tmpK[(size_t) k] + 0.25f * tmpK[(size_t) std::min (K - 1, k + 1)];
                Q[(size_t) k] += (sm - Q[(size_t) k]) * 0.5f;
                const bool rising = Q[(size_t) k] > Qprev[(size_t) k] * 1.41f;
                pk[(size_t) k] = std::max (Q[(size_t) k], pk[(size_t) k] * peakFall);
                float g = 1.0f;
                if (aRv > 0.0f && ! rising && Q[(size_t) k] > 2.0f * 1.5f * lam[(size_t) k])
                {
                    const float below = 10.0f * std::log10 ((pk[(size_t) k] + tiny) / (Q[(size_t) k] + tiny));
                    const float att = std::clamp ((below - 4.0f) * slope, 0.0f, maxAtt);
                    g = dbToGain (-att);
                }
                Grv[(size_t) k] = g;
                Qprev[(size_t) k] = Q[(size_t) k];
                if (k > 0)
                    pAfterRv += tmpK[(size_t) k] * g * g;
            }
        }

        // ---- de-breath: unvoiced, noise-like, well under the singing level, not a sibilant
        breathDetect (s.debreath);

        // ---- combine: smooth over frequency (3 bins) and time (fast down, slower up)
        for (int k = 0; k < K; ++k)
            tmpK[(size_t) k] = Gbl[(size_t) k] * Gdn[(size_t) k] * Grv[(size_t) k];
        for (int k = 0; k < K; ++k)
        {
            const float f = 0.25f * tmpK[(size_t) std::max (0, k - 1)] + 0.5f * tmpK[(size_t) k] + 0.25f * tmpK[(size_t) std::min (K - 1, k + 1)];
            Gs[(size_t) k] += (f - Gs[(size_t) k]) * (f < Gs[(size_t) k] ? 0.7f : 0.35f);
            G[(size_t) k] = Gs[(size_t) k] * Gbr;
        }

        // ---- meters: what each stage takes away now (dB)
        if (pIn > 1.0e-10 * N * N)
        {
            const float blSpec = powerToDb (pAfterBl / pIn);
            const float aec = hopEx > 1.0e-12 ? std::min (0.0f, powerToDb (hopEe / hopEx)) : 0.0f;
            setMeter (blDisp, bleedOn ? std::max (-60.0f, blSpec + aec) : 0.0f, meters.debleedDb);
            setMeter (dnDisp, aDn > 0.0f ? std::max (-60.0f, powerToDb (pAfterDn / (pAfterBl + tiny))) : 0.0f, meters.denoiseDb);
            setMeter (rvDisp, aRv > 0.0f ? std::max (-60.0f, powerToDb (pAfterRv / (pAfterDn + tiny))) : 0.0f, meters.dereverbDb);
        }
        else
        {
            setMeter (blDisp, 0.0f, meters.debleedDb);
            setMeter (dnDisp, 0.0f, meters.denoiseDb);
            setMeter (rvDisp, 0.0f, meters.dereverbDb);
        }
        setMeter (brDisp, 20.0f * std::log10 (std::max (Gbr, 1.0e-6f)), meters.debreathDb);
        // The adaptive filter learns only where nobody sings. Without singing the input is the beat's
        // bleed, so input level minus beat level stays near the coupling, whatever the beat does;
        // singing lifts it. The coupling is the lower envelope of that difference (may rise 1 dB/s).
        // MEASURED on bleed alone, a hop's difference scatters up to ~9 dB above the coupling (a kick
        // and a hi-hat leak through a dull headphone path at different levels, and the bleed arrives
        // a little after the beat), so the decision is made per adaptive-filter block: the block as a
        // whole within 6 dB of the coupling, and no hop in it more than 12 dB above (see aecUpdate).
        {
            const float levX = powerToDb (hopEx / ((double) H * nc) + 1.0e-14), levR = powerToDb (hopEr / (double) H + 1.0e-14);
            blkLx += hopEx;
            blkLr += hopEr;
            if (levR > -80.0f)
            {
                const float d = levX - levR;
                if (d < minLevDb)
                    minLevDb += (d - minLevDb) * 0.3f;
                else
                    minLevDb = std::min (minLevDb + 1.0f * hopSeconds, d);
                if (d < minLevDb + 12.0f)
                    ++aecQuietHops;
            }
        }
        hopEx = hopEe = hopEr = 0.0;

        // ---- apply
        if (zl)
            designMinPhase();
        else
        {
            const int64_t start = absTime - N + 1;        // the frame's first sample (absolute)
            for (int c = 0; c < nc; ++c)
            {
                for (int k = 0; k < K; ++k)
                    work[(size_t) k] = spec[c][(size_t) k] * G[(size_t) k];
                for (int k = 1; k < K - 1; ++k)
                    work[(size_t) (N - k)] = conj (work[(size_t) k]);
                fft.inverse (work.data());
                for (int n = 0; n < N; ++n)
                {
                    const int64_t t = start + n;
                    ola[c][(size_t) (t & (2 * N - 1))] += work[(size_t) n].re * wa[(size_t) n] * 0.5f;
                }
            }
        }
    }

    void setMeter (float& disp, float db, std::atomic<float>& out) noexcept
    {
        disp += (db - disp) * (db < disp ? 0.5f : 0.08f);     // fast down, slow back (readable)
        out.store (disp);
    }

    void breathDetect (float amount) noexcept
    {
        const float binHz = (float) (sr / N);
        auto bin = [&] (float hz) { return std::clamp ((int) std::lround (hz / binHz), 1, K - 1); };
        const int b80 = bin (80.0f), b10k = bin (10000.0f), b250 = bin (250.0f), b300 = bin (300.0f),
                  b1500 = bin (1500.0f), b5k = bin (5000.0f), b6k = bin (6000.0f), b100 = bin (100.0f);
        double tot = 0.0, low = 0.0, high = 0.0;
        for (int k = b80; k <= b10k; ++k)
        {
            const double p = tmpK[(size_t) k];
            tot += p;
            if (k < b250) low += p;
            if (k > b5k) high += p;
        }
        const float levelDb = powerToDb (4.0 * tot / ((double) N * N) + 1.0e-14);
        auto flatness = [&] (int a, int b)
        {
            double lg = 0.0, ar = 0.0;
            for (int k = a; k <= b; ++k)
            {
                const double p = (double) tmpK[(size_t) k] + 1.0e-12;
                lg += std::log (p);
                ar += p;
            }
            const int n = b - a + 1;
            return (float) (std::exp (lg / n) / (ar / n));
        };
        const float flatMid = flatness (b300, b6k), flatLow = flatness (b100, b1500);

        // voicing: normalised autocorrelation (inverse FFT of the power spectrum), 70 - 900 Hz
        for (int k = 0; k < K; ++k)
            work2[(size_t) k] = { tmpK[(size_t) k], 0.0f };
        for (int k = 1; k < K - 1; ++k)
            work2[(size_t) (N - k)] = work2[(size_t) k];
        fft.inverse (work2.data());
        float acfPeak = 0.0f;
        const float r0 = work2[0].re;
        if (r0 > 1.0e-14f)
        {
            const int t0 = std::max (2, (int) (sr / 900.0)), t1 = std::min (N / 2, (int) (sr / 70.0));
            for (int t = t0; t <= t1; ++t)
                acfPeak = std::max (acfPeak, work2[(size_t) t].re / (r0 * std::max (wac[(size_t) t], 0.05f)));
        }
        const bool voiced = acfPeak > 0.45f || flatLow < 0.15f;
        if (voiced && levelDb > activeDb - 25.0f)
            activeDb = std::max (levelDb, activeDb);
        activeDb -= 1.0f * hopSeconds;                       // the singing level forgets slowly (1 dB/s)

        const float t = (float) tot + 1.0e-20f;
        const bool candidate = ! voiced && activeDb > -70.0f && levelDb < activeDb - 10.0f && levelDb > activeDb - 50.0f
                               && flatMid > 0.3f && (float) low / t < 0.35f && (float) high / t < 0.55f;
        breathRun = candidate ? std::min (breathRun + 1, 64) : std::max (breathRun - 2, 0);
        const bool breath = amount > 0.0f && breathRun >= 4;
        const float target = breath ? dbToGain (-30.0f * amount) : 1.0f;
        Gbr += (target - Gbr) * (target < Gbr ? 0.5f : 0.2f);
    }

    //------------------------------------------------------------------ state
    double sr = 44100.0;
    int nc = 2, N = 0, H = 0, K = 0, L = 0, Z = 0;
    Fft fft, aecFft;
    std::vector<float> wa, wac;
    std::vector<float> ana[kMaxChannels], ola[kMaxChannels], dry[kMaxChannels], zlHist[kMaxChannels];
    std::vector<Cpx> spec[kMaxChannels];
    std::vector<float> scAna;
    std::vector<Cpx> scSpec, work, work2;
    std::vector<float> G, Gs, Gbl, Gdn, Grv, P, Pe, Pr, rmin, S, lam, prevA2, Q, Qprev, pk, tmpK;
    std::vector<float> hCur, hPrev;
    float xfade = 1.0f;
    int anaPos = 0, hopCount = 0, dryPos = 0, zlPos = 0;
    int64_t absTime = 0;
    bool zl = false, firstFrame = true;
    Settings settings;

    // de-bleed adaptive filter
    // two filters: the foreground (aecW) cancels, the background (aecB) learns; the background is
    // copied over only when it cancels clearly better in a block where nobody sings
    std::vector<float> aecW[kMaxChannels], aecB[kMaxChannels], aecE[kMaxChannels], aecX[kMaxChannels], aecSxx[kMaxChannels];
    double blkEf = 0.0, blkEb = 0.0;
    bool blkDual = true;                      // both inputs identical over the whole block
    std::vector<Cpx> aecSxr[kMaxChannels];
    std::vector<float> aecR, aecHist, aecPrr, aecSrr;
    std::vector<Cpx> aecRf, aecTmp;
    int aecPos = 0, aecFill = 0, aecQuietHops = 0;
    float minLevDb = 0.0f;
    double hopEx = 0.0, hopEe = 0.0, hopEr = 0.0, blkLx = 0.0, blkLr = 0.0;

    // stage constants and states
    float riseNoise = 1.0f, riseBleed = 1.0f, peakFall = 1.0f, hopSeconds = 0.006f;
    float Gbr = 1.0f, activeDb = -120.0f;
    int breathRun = 0;
    float dnDisp = 0.0f, rvDisp = 0.0f, brDisp = 0.0f, blDisp = 0.0f;

    // staging
    double stSum = 0.0, stageAcc = 0.0;
    int stBlocks = 0, stageN = 0, stageBlockLen = 4410;
    float stageGain = 1.0f, stageCoef = 0.0f;
    std::atomic<double> pendSum { 0.0 }, pubSum { 0.0 };
    std::atomic<int> pendBlocks { 0 }, pubBlocks { 0 };
    std::atomic<bool> pendSet { false }, pendReset { false };

    // meters, fades
    double rmsPow = 0.0, scPow = 0.0;
    float rmsCoef = 0.0f, fade = 1.0f, fadeStep = 0.01f, bypassMix = 0.0f, bypassStep = 0.01f;
};
}
