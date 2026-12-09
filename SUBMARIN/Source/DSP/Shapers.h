#pragma once

#include "DSP/Eq.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

/** SUBMARIN transfer curves and their level compensation (JUCE-free).

    Every curve f is memoryless, passes through 0 with slope 1 (f(0) = 0, f'(0) = 1) and is bounded,
    so Drive alone decides how hard the signal hits it, and quiet signals pass at unity gain:

      Classic     tanh: smooth, odd harmonics
      Tape        x / sqrt(1 + x^2): the softest knee; the engine adds tape's pre/de-emphasis around it
      Tube        biased tanh: asymmetric, 2nd harmonic first
      Diode       exponential knee, harder and lower on the negative side: asymmetric grit
      Transistor  x / (1 + x^4)^(1/4): clean, then a firm knee: odd, brighter harmonics
      Fuzz        biased tanh with 12 dB more gain: square-ish and very asymmetric
      Clip        hard clip with a 0.05 quadratic knee

    Drive maps 0 .. 100 % to -6 .. +36 dB of gain into the curve. */
namespace sbm::dsp
{
enum class Type : int { classic = 0, tape, tube, diode, transistor, fuzz, clip };
constexpr int kNumTypes = 7;

constexpr float kDriveMinDb = -6.0f, kDriveMaxDb = 36.0f;

inline float driveDb (float percent) noexcept
{
    return kDriveMinDb + (kDriveMaxDb - kDriveMinDb) * std::clamp (percent, 0.0f, 100.0f) * 0.01f;
}

namespace curve
{
    constexpr double kTubeBias = 0.3, kFuzzBias = 0.6, kFuzzGain = 4.0, kDiodeNeg = 1.0 / 0.6, kClipKnee = 0.05;

    template <typename T>
    inline T biasedTanh (T x, T gain, T bias) noexcept
    {
        const T tb = std::tanh (bias);
        return (std::tanh (gain * x + bias) - tb) / (gain * (T (1) - tb * tb));
    }

    template <typename T>
    inline T apply (Type t, T x) noexcept
    {
        switch (t)
        {
            case Type::classic:    return std::tanh (x);
            case Type::tape:       return x / std::sqrt (T (1) + x * x);
            case Type::tube:       return biasedTanh (x, T (1), T (kTubeBias));
            case Type::diode:      return x >= T (0) ? T (1) - std::exp (-x)
                                                     : (std::exp (T (kDiodeNeg) * std::max (x, T (-60))) - T (1)) / T (kDiodeNeg);
            case Type::transistor: { const T x2 = x * x; return x / std::sqrt (std::sqrt (T (1) + x2 * x2)); }
            case Type::fuzz:       return biasedTanh (x, T (kFuzzGain), T (kFuzzBias));
            case Type::clip:
            {
                const T a = std::abs (x), k = T (kClipKnee);
                T y;
                if (a <= T (1) - k)      y = a;
                else if (a >= T (1) + k) y = T (1);
                else                     { const T d = a - (T (1) - k); y = a - d * d / (T (4) * k); }
                return x < T (0) ? -y : y;
            }
        }
        return x;
    }
}

/** Make-up gains, computed once from the curves themselves (a sine, one cycle, AC RMS: the DC that an
    asymmetric curve makes is removed by the engine's DC blocker, so it does not count):

      saturation  output RMS = input RMS for a sine at -18 dBFS RMS (the usual mixing level); quieter
                  signals then come out a little louder, hotter ones a little quieter, as with analog
                  gear calibrated at that level
      harmonic    the same for Harmonic mode, whose curve always sees a full-scale (normalised) sine
      peak        Harmonic mode without Auto Gain: output peaks = input peaks */
/** Tape: a first-order shelf of +6 dB at 3 kHz before the curve and its exact inverse after it, so the
    highs saturate first and the linear response stays flat. */
constexpr double kTapeEmphasisDb = 6.0;
constexpr double kTapeEmphasisHz = 3000.0;

class GainTables
{
public:
    static constexpr float kStepDb = 0.5f;
    static constexpr int kPoints = (int) ((kDriveMaxDb - kDriveMinDb) / kStepDb) + 1;
    static constexpr double kReferenceRmsDb = -18.0;

    static const GainTables& get()
    {
        static const GainTables tables;
        return tables;
    }

    float saturation (Type t, float gainDb) const noexcept { return lookup (sat, t, gainDb); }
    float harmonic (Type t, float gainDb) const noexcept   { return lookup (harm, t, gainDb); }
    float peak (Type t, float gainDb) const noexcept       { return lookup (pk, t, gainDb); }

    /** One cycle of a sine of peak `amplitude` through f(g x): AC RMS of the result. */
    static double sineRms (Type t, double g, double amplitude)
    {
        constexpr int n = 2048;
        double sum = 0.0, sum2 = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double y = curve::apply (t, g * amplitude * std::sin (2.0 * 3.14159265358979323846 * (i + 0.5) / n));
            sum += y;
            sum2 += y * y;
        }
        const double mean = sum / n;
        return std::sqrt (std::max (1.0e-30, sum2 / n - mean * mean));
    }

    /** Tape: a 1 kHz sine of peak `amplitude` through the pre-emphasis, the curve and the de-emphasis
        (simulated at 192 kHz; steady state): AC RMS of the result. For Harmonic mode the curve sees the
        emphasised signal divided by its peak e, and the result is scaled by e, as in the engine. */
    static double tapeSineRms (double g, double amplitude, bool harmonicMode)
    {
        constexpr double fs = 192000.0, pi = 3.14159265358979323846;
        constexpr int perCycle = 192, cycles = 6, measured = 2, n = perCycle * cycles;
        const double G = std::pow (10.0, kTapeEmphasisDb / 20.0);
        const auto pre = OnePole::highShelf (kTapeEmphasisHz, G, fs, false);
        const auto de = OnePole::highShelf (kTapeEmphasisHz, G, fs, true);

        std::vector<double> xp ((size_t) n);
        double x1 = 0.0, y1 = 0.0, e = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double x = amplitude * std::sin (2.0 * pi * (double) i / perCycle);
            const double y = pre.b0 * x + pre.b1 * x1 - pre.a1 * y1;
            x1 = x;
            y1 = y;
            xp[(size_t) i] = y;
            if (i >= n - measured * perCycle)
                e = std::max (e, std::abs (y));
        }
        e = std::max (e, 1.0e-12);

        double sum = 0.0, sum2 = 0.0;
        x1 = y1 = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double v = xp[(size_t) i];
            const double c = harmonicMode ? e * curve::apply (Type::tape, g * v / e) : curve::apply (Type::tape, g * v);
            const double y = de.b0 * c + de.b1 * x1 - de.a1 * y1;
            x1 = c;
            y1 = y;
            if (i >= n - measured * perCycle)
            {
                sum += y;
                sum2 += y * y;
            }
        }
        const double m = (double) (measured * perCycle), mean = sum / m;
        return std::sqrt (std::max (1.0e-30, sum2 / m - mean * mean));
    }

private:
    using Table = std::array<std::array<float, kPoints>, kNumTypes>;

    GainTables()
    {
        const double refPeak = std::sqrt (2.0) * std::pow (10.0, kReferenceRmsDb / 20.0);
        for (int t = 0; t < kNumTypes; ++t)
            for (int i = 0; i < kPoints; ++i)
            {
                const auto type = (Type) t;
                const double g = std::pow (10.0, (kDriveMinDb + kStepDb * i) / 20.0);
                const bool tape = type == Type::tape;
                sat[(size_t) t][(size_t) i] = (float) (refPeak / std::sqrt (2.0) / (tape ? tapeSineRms (g, refPeak, false) : sineRms (type, g, refPeak)));
                harm[(size_t) t][(size_t) i] = (float) (1.0 / std::sqrt (2.0) / (tape ? tapeSineRms (g, 1.0, true) : sineRms (type, g, 1.0)));
                const double top = std::max (std::abs (curve::apply (type, g)), std::abs (curve::apply (type, -g)));
                pk[(size_t) t][(size_t) i] = (float) (1.0 / std::max (1.0e-9, top));
            }
    }

    static float lookup (const Table& table, Type t, float gainDb) noexcept
    {
        const float pos = std::clamp ((gainDb - kDriveMinDb) / kStepDb, 0.0f, (float) (kPoints - 1));
        const int i = std::min ((int) pos, kPoints - 2);
        const float f = pos - (float) i;
        const auto& row = table[(size_t) std::clamp ((int) t, 0, kNumTypes - 1)];
        return row[(size_t) i] + f * (row[(size_t) i + 1] - row[(size_t) i]);
    }

    Table sat {}, harm {}, pk {};
};
}
