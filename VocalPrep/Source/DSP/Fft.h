#pragma once

#include <cmath>
#include <utility>
#include <vector>

/** Vocal Prep DSP: no JUCE, no allocation after prepare(), safe on the audio thread. */
namespace vp::dsp
{
/** Complex value with plain arithmetic (std::complex<float> multiplies through a slow NaN-safe
    library call on some compilers). */
struct Cpx
{
    float re = 0.0f, im = 0.0f;
};

inline Cpx operator+ (Cpx a, Cpx b) noexcept { return { a.re + b.re, a.im + b.im }; }
inline Cpx operator- (Cpx a, Cpx b) noexcept { return { a.re - b.re, a.im - b.im }; }
inline Cpx operator* (Cpx a, Cpx b) noexcept { return { a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re }; }
inline Cpx operator* (Cpx a, float s) noexcept { return { a.re * s, a.im * s }; }
inline Cpx conj (Cpx a) noexcept { return { a.re, -a.im }; }
inline float norm (Cpx a) noexcept { return a.re * a.re + a.im * a.im; }

/** In-place iterative radix-2 FFT for power-of-two sizes; twiddles and bit reversal precomputed.
    forward: X[k] = sum x[n] e^(-2 pi i k n / N); inverse includes the 1/N factor. */
class Fft
{
public:
    void prepare (int size)
    {
        n = size;
        bits = 0;
        while ((1 << bits) < n)
            ++bits;
        rev.assign ((size_t) n, 0);
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b)
                if (i & (1 << b))
                    r |= 1 << (bits - 1 - b);
            rev[(size_t) i] = r;
        }
        tw.assign ((size_t) (n / 2), {});
        for (int k = 0; k < n / 2; ++k)
        {
            const double a = -2.0 * 3.14159265358979323846 * (double) k / (double) n;
            tw[(size_t) k] = { (float) std::cos (a), (float) std::sin (a) };
        }
    }

    int size() const noexcept { return n; }

    void forward (Cpx* x) const noexcept { run (x, false); }

    void inverse (Cpx* x) const noexcept
    {
        run (x, true);
        const float s = 1.0f / (float) n;
        for (int i = 0; i < n; ++i)
            x[i] = x[i] * s;
    }

private:
    void run (Cpx* x, bool inv) const noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const int j = rev[(size_t) i];
            if (i < j)
                std::swap (x[i], x[j]);
        }
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len >> 1, step = n / len;
            for (int i = 0; i < n; i += len)
                for (int j = 0; j < half; ++j)
                {
                    Cpx w = tw[(size_t) (j * step)];
                    if (inv)
                        w.im = -w.im;
                    const Cpx u = x[i + j], v = x[i + j + half] * w;
                    x[i + j] = u + v;
                    x[i + j + half] = u - v;
                }
        }
    }

    int n = 0, bits = 0;
    std::vector<int> rev;
    std::vector<Cpx> tw;
};
}
