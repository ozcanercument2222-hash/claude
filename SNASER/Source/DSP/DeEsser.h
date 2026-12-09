#pragma once

// SNASER: one-knob de-esser engine. Free of JUCE so it can be measured on its own.
//
// Signal path, per channel:      y = x - c * BP(x)
//   BP  2nd-order band-pass around 7 kHz (Q 0.5) with 0 dB peak gain. Its response has the form
//       1 / (1 + jX), so |1 - c * BP| <= 1 at every frequency for 0 <= c <= 1: the de-esser only
//       ever cuts (no bump anywhere), and with c = 0 the output is the input bit for bit.
//   c   1 - 10^(-GR / 20), where GR is the gain reduction (dB) at the band centre.
//
// Detector, linked across channels so the stereo image does not move:
//   ratio = power in the sibilance band (4.5 - 12 kHz, 24 dB/oct below) divided by the power of
//   the whole voice (above 80 Hz), both smoothed over 4 ms. Because it is a ratio, a quiet "s" and
//   a loud "s" are treated the same: the input level does not matter above a -60 dB floor.
//   GR = slope * softknee(ratio - threshold), at most "range". Threshold, slope and range all
//   follow the single Amount control; Amount 0 means no processing at all.
//
// Listen plays only what is being removed (input - output). Listen and Bypass fade over 10 ms.
// No look-ahead: zero latency.

#include <algorithm>
#include <cmath>

namespace snaser
{

constexpr double kPi = 3.14159265358979323846;

/** Biquad coefficients, a0 normalised to 1 (RBJ audio-EQ cookbook). */
struct Coefs
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    /** Band-pass with 0 dB gain at f0. */
    static Coefs bandPass (double fs, double f0, double q) noexcept
    {
        const double w = 2.0 * kPi * f0 / fs, alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
        return { alpha / a0, 0.0, -alpha / a0, -2.0 * std::cos (w) / a0, (1.0 - alpha) / a0 };
    }

    static Coefs highPass (double fs, double f0, double q) noexcept
    {
        const double w = 2.0 * kPi * f0 / fs, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
        return { 0.5 * (1.0 + cw) / a0, -(1.0 + cw) / a0, 0.5 * (1.0 + cw) / a0, -2.0 * cw / a0, (1.0 - alpha) / a0 };
    }

    static Coefs lowPass (double fs, double f0, double q) noexcept
    {
        const double w = 2.0 * kPi * f0 / fs, cw = std::cos (w), alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
        return { 0.5 * (1.0 - cw) / a0, (1.0 - cw) / a0, 0.5 * (1.0 - cw) / a0, -2.0 * cw / a0, (1.0 - alpha) / a0 };
    }
};

/** Transposed direct form II state. */
struct Biquad
{
    double s1 = 0.0, s2 = 0.0;

    double process (const Coefs& c, double x) noexcept
    {
        const double y = c.b0 * x + s1;
        s1 = c.b1 * x - c.a1 * y + s2;
        s2 = c.b2 * x - c.a2 * y;
        return y;
    }

    void flushTiny() noexcept                  // keeps long silences out of the denormal range
    {
        if (std::abs (s1) < 1.0e-30) s1 = 0.0;
        if (std::abs (s2) < 1.0e-30) s2 = 0.0;
    }

    bool isFinite() const noexcept { return std::isfinite (s1) && std::isfinite (s2); }
};

class DeEsser
{
public:
    static constexpr int kMaxChannels = 2;

    // Fixed voicing (the one knob moves threshold, slope and range together)
    static constexpr double kBandHz = 7000.0, kBandQ = 0.5;           // what is cut
    static constexpr double kSibLowHz = 4500.0, kSibHighHz = 12000.0;  // what is detected
    static constexpr double kVoiceLowHz = 80.0;                        // reference band starts here
    static constexpr double kButterQ = 0.70710678118654752;
    static constexpr double kPowerMs = 4.0, kAttackMs = 1.0, kReleaseMs = 70.0, kRampMs = 10.0;
    static constexpr double kGateOnDb = -60.0, kGateWidthDb = 6.0;     // below -66 dB nothing is cut
    static constexpr double kMaxRangeDb = 18.0;
    static constexpr double kInputLimit = 16.0;                        // +24 dBFS

    struct Meters
    {
        float inPeak = 0.0f, outPeak = 0.0f;  // linear, maximum over the block
        float grDb = 0.0f;                    // largest reduction in the block (0 while bypassed)
    };

    /** Threshold / slope / range for an Amount in [0, 1]. Public so tests and the UI can show it. */
    struct Curve
    {
        double thresholdDb, slope, rangeDb;
    };

    static Curve curveFor (double amount) noexcept
    {
        const double k = std::clamp (amount, 0.0, 1.0);
        return { -2.0 - 18.0 * k, 1.0 - 1.0 / (2.0 + 6.0 * k), kMaxRangeDb * k };
    }

    void prepare (double sampleRate, int numChannels) noexcept
    {
        fs = sampleRate > 0.0 ? sampleRate : 48000.0;
        channels = std::clamp (numChannels, 1, kMaxChannels);

        cutBand = Coefs::bandPass (fs, std::min (kBandHz, 0.30 * fs), kBandQ);
        sibHp = Coefs::highPass (fs, std::min (kSibLowHz, 0.22 * fs), kButterQ);
        sibLp = Coefs::lowPass (fs, std::min (kSibHighHz, 0.45 * fs), kButterQ);
        voiceHp = Coefs::highPass (fs, kVoiceLowHz, kButterQ);

        powerCoef = onePole (kPowerMs);
        attackCoef = onePole (kAttackMs);
        releaseCoef = onePole (kReleaseMs);
        rampStep = 1.0 / (kRampMs * 0.001 * fs);
        reset();
    }

    void reset() noexcept
    {
        for (auto& ch : state)
            ch = {};
        eSib = eVoice = 0.0;
        gr = 0.0;
        listenMix = listen ? 1.0 : 0.0;
        bypassMix = bypass ? 1.0 : 0.0;
    }

    void setAmount (double amount01) noexcept { amount = std::clamp (amount01, 0.0, 1.0); }
    void setListen (bool on) noexcept { listen = on; }
    void setBypass (bool on) noexcept { bypass = on; }

    double getAmount() const noexcept { return amount; }
    double getGainReductionDb() const noexcept { return gr; }

    /** In place. Channels beyond the prepared count are left untouched. Non-finite input samples
        are treated as silence (they come out as 0); samples beyond +24 dBFS pass through but the
        filters and the detector see them clipped there, so the engine recovers at once. */
    Meters process (float* const* io, int numChannels, int numSamples) noexcept
    {
        Meters m;
        const int nch = std::min (numChannels, channels);
        if (nch <= 0 || numSamples <= 0)
            return m;

        const Curve curve = curveFor (amount);
        const double gateFloor = kGateOnDb - kGateWidthDb;
        const double voiceFloor = std::pow (10.0, gateFloor / 10.0) * nch;   // below this: no cut, no log

        for (int i = 0; i < numSamples; ++i)
        {
            float x[kMaxChannels] {};
            double band[kMaxChannels] {};
            double pSib = 0.0, pVoice = 0.0;

            for (int c = 0; c < nch; ++c)
            {
                float v = io[c][i];
                if (! std::isfinite (v))
                    v = 0.0f;
                x[c] = v;
                m.inPeak = std::max (m.inPeak, std::abs (v));

                auto& st = state[(size_t) c];
                const double xd = std::clamp ((double) v, -kInputLimit, kInputLimit);   // the filters and detector
                                                                                         // see at most +24 dBFS
                const double s = st.sibLp.process (sibLp, st.sibHp2.process (sibHp, st.sibHp1.process (sibHp, xd)));
                const double f = st.voice.process (voiceHp, xd);
                pSib += s * s;
                pVoice += f * f;
                band[c] = st.cut.process (cutBand, xd);
            }

            eSib += powerCoef * (pSib - eSib);
            eVoice += powerCoef * (pVoice - eVoice);

            double target = 0.0;
            if (curve.rangeDb > 0.0 && eVoice > voiceFloor)
            {
                const double levelDb = 10.0 * std::log10 (eVoice / nch);
                const double gate = std::clamp ((levelDb - gateFloor) / kGateWidthDb, 0.0, 1.0);
                const double ratioDb = 10.0 * std::log10 ((eSib + 1.0e-30) / eVoice);
                const double over = ratioDb - curve.thresholdDb;
                const double knee = over <= -3.0 ? 0.0 : (over >= 3.0 ? over : (over + 3.0) * (over + 3.0) / 12.0);
                target = std::min (curve.rangeDb, curve.slope * knee) * gate;
            }

            gr += (target > gr ? attackCoef : releaseCoef) * (target - gr);
            if (target <= 0.0 && gr < 1.0e-4)
                gr = 0.0;                               // exactly idle: output == input
            const double cut = gr > 0.0 ? 1.0 - std::exp (-gr * (std::log (10.0) / 20.0)) : 0.0;

            listenMix = listen ? std::min (1.0, listenMix + rampStep) : std::max (0.0, listenMix - rampStep);
            bypassMix = bypass ? std::min (1.0, bypassMix + rampStep) : std::max (0.0, bypassMix - rampStep);
            m.grDb = std::max (m.grDb, (float) (gr * (1.0 - bypassMix)));

            for (int c = 0; c < nch; ++c)
            {
                const float xf = x[c];
                float y;

                if (bypassMix >= 1.0 || (cut <= 0.0 && listenMix <= 0.0))
                {
                    y = xf;
                }
                else
                {
                    const double removed = cut * band[c];
                    const double wet = (double) xf - removed;
                    const double out = listenMix <= 0.0 ? wet : (1.0 - listenMix) * wet + listenMix * removed;
                    y = (float) (bypassMix <= 0.0 ? out : (1.0 - bypassMix) * out + bypassMix * (double) xf);
                }

                io[c][i] = y;
                m.outPeak = std::max (m.outPeak, std::abs (y));
            }
        }

        if (eSib < 1.0e-30) eSib = 0.0;
        if (eVoice < 1.0e-30) eVoice = 0.0;
        for (int c = 0; c < nch; ++c)
        {
            auto& st = state[(size_t) c];
            for (auto* b : { &st.sibHp1, &st.sibHp2, &st.sibLp, &st.voice, &st.cut })
            {
                if (! b->isFinite())
                    *b = {};
                b->flushTiny();
            }
        }
        if (! std::isfinite (eSib) || ! std::isfinite (eVoice) || ! std::isfinite (gr))
            eSib = eVoice = gr = 0.0;

        return m;
    }

private:
    double onePole (double ms) const noexcept { return 1.0 - std::exp (-1.0 / (ms * 0.001 * fs)); }

    struct Channel
    {
        Biquad sibHp1, sibHp2, sibLp, voice, cut;
    };

    double fs = 48000.0;
    int channels = 2;
    Coefs cutBand, sibHp, sibLp, voiceHp;
    double powerCoef = 0.0, attackCoef = 0.0, releaseCoef = 0.0, rampStep = 0.0;

    Channel state[kMaxChannels];
    double eSib = 0.0, eVoice = 0.0, gr = 0.0;
    double amount = 0.5, listenMix = 0.0, bypassMix = 0.0;
    bool listen = false, bypass = false;
};

} // namespace snaser
