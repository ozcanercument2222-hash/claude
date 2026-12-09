#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <functional>

/** The 5-band EQ's filters (JUCE-free): RBJ cookbook biquads in double precision.
    The same design function feeds the audio path and the editor's curve, so the curve on screen is
    the digital response that is really applied (at the session's sample rate). */
namespace sbm::dsp
{
enum class BandShape { lowShelf, peak, highShelf };

struct Biquad
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    bool isIdentity() const noexcept
    {
        const std::equal_to<double> same;
        return same (b0, 1.0) && same (b1, 0.0) && same (b2, 0.0) && same (a1, 0.0) && same (a2, 0.0);
    }

    /** Frequencies are kept between 10 Hz and 0.45 x the sample rate, Q between 0.1 and 20. */
    static Biquad design (BandShape shape, double freq, double gainDb, double q, double fs) noexcept
    {
        if (! (fs > 0.0) || ! std::isfinite (freq) || ! std::isfinite (gainDb) || ! std::isfinite (q) || std::abs (gainDb) < 1.0e-4)
            return {};
        const double f = std::clamp (freq, 10.0, 0.45 * fs);
        const double Q = std::clamp (q, 0.1, 20.0);
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w0 = 2.0 * 3.14159265358979323846 * f / fs;
        const double cs = std::cos (w0), sn = std::sin (w0);
        const double alpha = sn / (2.0 * Q);
        const double sqA2a = 2.0 * std::sqrt (A) * alpha;
        double b0, b1, b2, a0, a1, a2;
        switch (shape)
        {
            case BandShape::peak:
                b0 = 1.0 + alpha * A; b1 = -2.0 * cs; b2 = 1.0 - alpha * A;
                a0 = 1.0 + alpha / A; a1 = -2.0 * cs; a2 = 1.0 - alpha / A;
                break;
            case BandShape::lowShelf:
                b0 = A * ((A + 1.0) - (A - 1.0) * cs + sqA2a);
                b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cs);
                b2 = A * ((A + 1.0) - (A - 1.0) * cs - sqA2a);
                a0 = (A + 1.0) + (A - 1.0) * cs + sqA2a;
                a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cs);
                a2 = (A + 1.0) + (A - 1.0) * cs - sqA2a;
                break;
            case BandShape::highShelf:
            default:
                b0 = A * ((A + 1.0) + (A - 1.0) * cs + sqA2a);
                b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cs);
                b2 = A * ((A + 1.0) + (A - 1.0) * cs - sqA2a);
                a0 = (A + 1.0) - (A - 1.0) * cs + sqA2a;
                a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cs);
                a2 = (A + 1.0) - (A - 1.0) * cs - sqA2a;
                break;
        }
        return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
    }

    /** |H| in dB at `freq`. */
    double magnitudeDb (double freq, double fs) const noexcept
    {
        if (isIdentity() || ! (fs > 0.0))
            return 0.0;
        const double w = 2.0 * 3.14159265358979323846 * std::clamp (freq, 0.0, 0.5 * fs) / fs;
        const std::complex<double> z1 = std::polar (1.0, -w), z2 = z1 * z1;
        const auto num = b0 + b1 * z1 + b2 * z2;
        const auto den = 1.0 + a1 * z1 + a2 * z2;
        return 20.0 * std::log10 (std::max (1.0e-12, std::abs (num) / std::max (1.0e-12, std::abs (den))));
    }
};

/** Transposed direct form II, one channel. */
struct BiquadState
{
    double z1 = 0.0, z2 = 0.0;

    inline float process (const Biquad& c, float in) noexcept
    {
        const double x = in;
        const double y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return (float) y;
    }

    void reset() noexcept { z1 = z2 = 0.0; }
    bool isFinite() const noexcept { return std::isfinite (z1) && std::isfinite (z2); }
};

/** First-order shelf used for tape's pre-emphasis (gain G above ~fc) and its exact inverse. */
struct OnePole
{
    double b0 = 1.0, b1 = 0.0, a1 = 0.0;

    static OnePole highShelf (double fc, double gain, double fs, bool inverse) noexcept
    {
        const double K = std::tan (3.14159265358979323846 * std::clamp (fc, 10.0, 0.45 * fs) / fs);
        const double G = std::max (1.0e-6, gain);
        if (! inverse)
            return { (G + K) / (1.0 + K), (K - G) / (1.0 + K), (K - 1.0) / (1.0 + K) };
        return { (1.0 + K) / (G + K), (K - 1.0) / (G + K), (K - G) / (G + K) };
    }
};

struct OnePoleState
{
    double x1 = 0.0, y1 = 0.0;

    inline float process (const OnePole& c, float in) noexcept
    {
        const double y = c.b0 * in + c.b1 * x1 - c.a1 * y1;
        x1 = in;
        y1 = y;
        return (float) y;
    }

    void reset() noexcept { x1 = y1 = 0.0; }
};
}
