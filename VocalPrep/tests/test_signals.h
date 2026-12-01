#pragma once

// Synthetic test material with known parts, shared by the engine tests and the plug-in tests (no
// JUCE): a sung-vowel-like voice (harmonics, formants, vibrato, phrases), noise, a room tail,
// breaths between phrases, and a beat that leaks into the vocal mic (bleed). Every number the tests
// print is MEASURED against this ground truth.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <random>
#include <vector>

namespace vp::test
{
constexpr double kPi = 3.14159265358979323846;
using Sig = std::vector<float>;

/** Phrases: 1.6 s sung, 0.6 s gap, repeating; 25 ms fades. Returns the envelope (0..1). */
inline Sig phraseEnvelope (double sr, double seconds, double on = 1.6, double off = 0.6)
{
    Sig env ((size_t) (sr * seconds));
    const double period = on + off, ramp = 0.025;
    for (size_t i = 0; i < env.size(); ++i)
    {
        const double t = std::fmod ((double) i / sr, period);
        double g = t < on ? 1.0 : 0.0;
        if (t < ramp) g = t / ramp;
        else if (t > on - ramp && t < on) g = (on - t) / ramp;
        env[i] = (float) g;
    }
    return env;
}

/** Sung vowel: F0 around 220 Hz (two notes) with 5.5 Hz vibrato, 24 harmonics under a formant
    envelope (700 / 1200 / 2600 Hz), at `level` RMS while singing. */
inline Sig voice (double sr, const Sig& env, float levelDb)
{
    Sig v (env.size());
    double ph = 0.0;
    const double formants[3][2] = { { 700, 130 }, { 1200, 160 }, { 2600, 250 } };
    std::vector<double> amp (25);
    double sumSq = 0.0;
    for (int h = 1; h <= 24; ++h)
    {
        double a = 0.0;
        for (const auto& f : formants)
        {
            const double x = (h * 220.0 - f[0]) / f[1];
            a += std::exp (-0.5 * x * x);
        }
        amp[(size_t) h] = (0.15 + a) / h;
        sumSq += amp[(size_t) h] * amp[(size_t) h] * 0.5;
    }
    const double norm = std::pow (10.0, levelDb / 20.0) / std::sqrt (sumSq);
    for (size_t i = 0; i < v.size(); ++i)
    {
        const double t = (double) i / sr;
        const double f0 = (std::fmod (t, 4.4) < 2.2 ? 220.0 : 246.9) * std::pow (2.0, 0.3 / 12.0 * std::sin (2 * kPi * 5.5 * t));
        ph += f0 / sr;
        double s = 0.0;
        for (int h = 1; h <= 24 && h * f0 < 0.45 * sr; ++h)
            s += amp[(size_t) h] * std::sin (2 * kPi * h * ph);
        v[i] = (float) (s * norm * env[i]);
    }
    return v;
}

/** Gaussian noise that is the same on every platform. std::mt19937's raw output is specified by
    the C++ standard, std::normal_distribution's algorithm is not: libstdc++, libc++ and MSVC give
    different numbers from the same seed, so the test material, and every number measured on it,
    would differ between Linux, macOS and Windows. Box-Muller on the raw 32-bit output. */
class Gauss
{
public:
    explicit Gauss (unsigned seed) : rng (seed) {}

    float operator()()
    {
        if (haveSpare)
        {
            haveSpare = false;
            return spare;
        }
        const double u1 = ((double) (rng() & 0xffffffffu) + 0.5) / 4294967296.0;
        const double u2 = ((double) (rng() & 0xffffffffu) + 0.5) / 4294967296.0;
        const double r = std::sqrt (-2.0 * std::log (u1)), a = 2.0 * kPi * u2;
        spare = (float) (r * std::sin (a));
        haveSpare = true;
        return (float) (r * std::cos (a));
    }

private:
    std::mt19937 rng;
    float spare = 0.0f;
    bool haveSpare = false;
};

inline Sig noise (size_t n, float levelDb, unsigned seed)
{
    Gauss d (seed);
    Sig s (n);
    const float g = std::pow (10.0f, levelDb / 20.0f);
    for (auto& x : s)
        x = d() * g;
    return s;
}

/** A small room: four feedback combs into two allpasses (exponential tail, T60 ~ `t60` s). */
inline Sig reverb (const Sig& x, double sr, double t60, float wetDb)
{
    const int combs[4] = { 1557, 1617, 1491, 1422 }, aps[2] = { 225, 556 };
    std::vector<Sig> cb (4), ab (2);
    std::vector<size_t> cp (4, 0), apos (2, 0);
    for (int i = 0; i < 4; ++i) cb[(size_t) i].assign ((size_t) (combs[i] * sr / 44100.0), 0.0f);
    for (int i = 0; i < 2; ++i) ab[(size_t) i].assign ((size_t) (aps[i] * sr / 44100.0), 0.0f);
    Sig y (x.size());
    std::vector<float> fb (4);
    for (int i = 0; i < 4; ++i)
        fb[(size_t) i] = (float) std::pow (10.0, -3.0 * (double) cb[(size_t) i].size() / sr / t60);
    double ein = 0.0, eout = 0.0;
    for (size_t n = 0; n < x.size(); ++n)
    {
        float s = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            auto& b = cb[(size_t) i];
            const float o = b[cp[(size_t) i]];
            b[cp[(size_t) i]] = x[n] + o * fb[(size_t) i];
            cp[(size_t) i] = (cp[(size_t) i] + 1) % b.size();
            s += o;
        }
        for (int i = 0; i < 2; ++i)
        {
            auto& b = ab[(size_t) i];
            const float d = b[apos[(size_t) i]];
            const float o = -0.5f * s + d;
            b[apos[(size_t) i]] = s + 0.5f * o;
            apos[(size_t) i] = (apos[(size_t) i] + 1) % b.size();
            s = o;
        }
        y[n] = s;
        ein += (double) x[n] * x[n];
        eout += (double) s * s;
    }
    const float g = (float) (std::pow (10.0, wetDb / 20.0) * std::sqrt (ein / (eout + 1e-20)));
    for (auto& v : y)
        v *= g;
    return y;
}

/** Breaths: band-limited noise (two one-pole filters) in the middle of each gap, 350 ms long. */
inline Sig breaths (double sr, size_t n, float levelDb, double on = 1.6, double off = 0.6)
{
    Sig s = noise (n, 0.0f, 7);
    float lp = 0.0f, hp = 0.0f, prev = 0.0f;
    const float a = (float) std::exp (-2 * kPi * 4500.0 / sr), b = (float) std::exp (-2 * kPi * 400.0 / sr);
    double e = 0.0;
    size_t cnt = 0;
    for (size_t i = 0; i < n; ++i)
    {
        lp = (1 - a) * s[i] + a * lp;              // low-pass 4.5 kHz
        hp = b * (hp + lp - prev);                 // high-pass 400 Hz
        prev = lp;
        const double t = std::fmod ((double) i / sr, on + off) - on;
        const double c = off * 0.5, half = 0.175;
        double g = 0.0;
        if (t > c - half && t < c + half)
            g = std::sin (kPi * (t - (c - half)) / (2 * half));
        s[i] = hp * (float) g;
        if (g > 0.5) { e += (double) s[i] * s[i]; ++cnt; }
    }
    const float k = (float) (std::pow (10.0, levelDb / 20.0) / std::sqrt (e / std::max<size_t> (cnt, 1) + 1e-20));
    for (auto& v : s)
        v *= k;
    return s;
}

/** A beat: kick (decaying 55 Hz), snare / hats (noise bursts), bass and a pad chord. */
inline Sig beat (double sr, size_t n, float levelDb, unsigned seed = 3)
{
    Sig s (n);
    Gauss d (seed);
    const double bpm = 92.0, beatLen = 60.0 / bpm;
    for (size_t i = 0; i < n; ++i)
    {
        const double t = (double) i / sr, tb = std::fmod (t, beatLen), t8 = std::fmod (t, beatLen / 2);
        const int beatNo = (int) (t / beatLen);
        double x = std::sin (2 * kPi * 55.0 * tb * (1.0 + 2.0 * std::exp (-tb * 30))) * std::exp (-tb * 9.0);          // kick
        if (beatNo % 2 == 1) x += 0.5 * d() * std::exp (-tb * 25.0);                                               // snare
        x += 0.12 * d() * std::exp (-t8 * 60.0);                                                                   // hats
        const double root = (beatNo / 4) % 2 == 0 ? 110.0 : 98.0;
        x += 0.25 * std::sin (2 * kPi * root * t) + 0.08 * (std::sin (2 * kPi * root * 2.0 * t) + std::sin (2 * kPi * root * 2.52 * t) + std::sin (2 * kPi * root * 3.0 * t));
        s[i] = (float) x;
    }
    double e = 0.0;
    for (auto v : s) e += (double) v * v;
    const float k = (float) (std::pow (10.0, levelDb / 20.0) / std::sqrt (e / n));
    for (auto& v : s) v *= k;
    return s;
}

/** The beat as the mic heard it from the headphones: 1.5 ms later, dull (low-pass), quieter. */
inline Sig bleedPath (const Sig& b, double sr, float gainDb)
{
    Sig y (b.size());
    const size_t delay = (size_t) (0.0015 * sr);
    const float a = (float) std::exp (-2 * kPi * 3000.0 / sr), g = std::pow (10.0f, gainDb / 20.0f);
    float lp = 0.0f;
    for (size_t i = 0; i < b.size(); ++i)
    {
        const float x = i >= delay ? b[i - delay] : 0.0f;
        lp = (1 - a) * x + a * lp;
        y[i] = g * (0.7f * lp + 0.3f * x);
    }
    return y;
}

inline Sig add (const Sig& a, const Sig& b)
{
    Sig s (a.size());
    for (size_t i = 0; i < s.size(); ++i) s[i] = a[i] + (i < b.size() ? b[i] : 0.0f);
    return s;
}

/** Energy (dB) of `x` (shifted by `lag`) over the samples where `mask(i)` holds, from `from` on. */
inline double energyDb (const Sig& x, int lag, const std::function<bool (size_t)>& mask, size_t from)
{
    double e = 0.0;
    size_t n = 0;
    for (size_t i = from; i + (size_t) lag < x.size(); ++i)
        if (mask (i)) { e += (double) x[i + (size_t) lag] * x[i + (size_t) lag]; ++n; }
    return n ? 10.0 * std::log10 (e / n + 1e-20) : -200.0;
}
}
