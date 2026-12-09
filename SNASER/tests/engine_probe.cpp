// Quick JUCE-free probe of the SNASER engine: synthetic voice ("vowel - s - vowel - z - vowel") and an
// optional real vocal (interleaved stereo float32 file). Build:  g++ -O2 -std=c++17 -I Source tests/engine_probe.cpp
#include "DSP/DeEsser.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <random>
#if defined(__SSE__)
 #include <xmmintrin.h>
#endif

using namespace snaser;

static std::vector<float> filt (const std::vector<float>& x, double fs, double lo, double hi, int order2 = 2)
{
    std::vector<float> y (x);
    for (int k = 0; k < order2; ++k)
    {
        if (lo > 0)
        {
            Biquad b; const auto c = Coefs::highPass (fs, lo, DeEsser::kButterQ);
            for (auto& v : y) v = (float) b.process (c, v);
        }
        if (hi > 0)
        {
            Biquad b; const auto c = Coefs::lowPass (fs, hi, DeEsser::kButterQ);
            for (auto& v : y) v = (float) b.process (c, v);
        }
    }
    return y;
}

static double energy (const std::vector<float>& x, size_t a, size_t b)
{
    double e = 0; for (size_t i = a; i < b && i < x.size(); ++i) e += (double) x[i] * x[i]; return e;
}
static double db (double r) { return 10.0 * std::log10 (std::max (r, 1e-30)); }

struct Seg { const char* name; double len; int kind; };   // kind: 0 silence, 1 vowel, 2 s, 3 z

static std::vector<float> sentence (double fs, double peakDb, std::vector<std::pair<size_t, size_t>>& spans, const std::vector<Seg>& segs, double sRelDb)
{
    size_t total = 0; for (auto& s : segs) total += (size_t) (s.len * fs);
    std::vector<float> vowel (total), sib (total);
    // vowel: additive, f0 150 Hz with 5 Hz / 1 % vibrato, formants 700 / 1200 / 2600 / 3500 Hz, 1/h source
    const double F[4] = { 700, 1200, 2600, 3500 }, B[4] = { 110, 120, 160, 250 }, G[4] = { 1.0, 0.6, 0.25, 0.15 };
    double ph = 0;
    std::vector<double> hp (60, 0.0);
    for (size_t i = 0; i < total; ++i)
    {
        const double t = i / fs, f0 = 150.0 * (1.0 + 0.01 * std::sin (2 * kPi * 5 * t));
        ph += f0 / fs;
        double v = 0;
        for (int h = 1; h < 60; ++h)
        {
            const double f = h * f0; if (f > 8000) break;
            double env = 0; for (int k = 0; k < 4; ++k) env += G[k] / (1.0 + std::pow ((f - F[k]) / (0.5 * B[k]), 2));
            v += (env + 0.02) / h * std::sin (2 * kPi * h * ph + h * 0.7);
        }
        vowel[i] = (float) v;
    }
    std::mt19937 rng (7); std::normal_distribution<float> nd (0.f, 1.f);
    for (auto& v : sib) v = nd (rng);
    sib = filt (sib, fs, 4000, 10000, 2);
    double ev = energy (vowel, 0, total) / total, es = energy (sib, 0, total) / total;
    const float gs = (float) std::sqrt (ev / es * std::pow (10.0, sRelDb / 10.0));
    std::vector<float> out (total, 0.f);
    size_t pos = 0;
    spans.clear();
    for (auto& s : segs)
    {
        const size_t n = (size_t) (s.len * fs), fade = (size_t) (0.01 * fs);
        for (size_t i = 0; i < n; ++i)
        {
            const double w = std::min ({ 1.0, (double) i / fade, (double) (n - 1 - i) / fade });
            const double e = 0.5 - 0.5 * std::cos (kPi * w);
            float v = 0;
            if (s.kind == 1) v = vowel[pos + i];
            if (s.kind == 2) v = gs * sib[pos + i];
            if (s.kind == 3) v = 0.5f * vowel[pos + i] + 0.7f * gs * sib[pos + i];
            out[pos + i] = (float) (e * v);
        }
        spans.push_back ({ pos, pos + n });
        pos += n;
    }
    float pk = 0; for (auto v : out) pk = std::max (pk, std::abs (v));
    const float g = (float) (std::pow (10.0, peakDb / 20.0) / pk);
    for (auto& v : out) v *= g;
    return out;
}

static std::vector<float> run (const std::vector<float>& in, double fs, double amount, std::vector<float>* grOut = nullptr, int block = 256)
{
    DeEsser d; d.prepare (fs, 1); d.setAmount (amount);
    std::vector<float> x (in);
    if (grOut) grOut->assign (x.size(), 0.f);
    for (size_t i = 0; i < x.size(); i += block)
    {
        const int n = (int) std::min<size_t> (block, x.size() - i);
        float* p = x.data() + i;
        d.process (&p, 1, n);
        if (grOut) for (int k = 0; k < n; ++k) (*grOut)[i + k] = (float) d.getGainReductionDb();
    }
    return x;
}

int main (int argc, char** argv)
{
#if defined(__SSE__)
    _mm_setcsr (_mm_getcsr() | 0x8040);
#endif
    const std::vector<Seg> segs = { { "vowel", 0.4, 1 }, { "s", 0.2, 2 }, { "vowel", 0.4, 1 }, { "z", 0.2, 3 }, { "vowel", 0.4, 1 }, { "sil", 0.2, 0 } };
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    for (double peak : { -12.0, -30.0 })
    {
        std::vector<std::pair<size_t, size_t>> sp;
        const auto in = sentence (fs, peak, sp, segs, -3.0);
        const auto inHi = filt (in, fs, 4000, 10000), inLo = filt (in, fs, 0, 3000);
        std::printf ("fs %6.0f peak %5.1f |", fs, peak);
        for (double a : { 0.25, 0.5, 0.75, 1.0 })
        {
            std::vector<float> gr;
            const auto out = run (in, fs, a, &gr);
            const auto outHi = filt (out, fs, 4000, 10000), outLo = filt (out, fs, 0, 3000);
            const size_t skipS = (size_t) (0.015 * fs), skipV = (size_t) (0.15 * fs);
            const double sRed = db (energy (out, sp[1].first + skipS, sp[1].second) / energy (in, sp[1].first + skipS, sp[1].second));
            const double v1 = db (energy (out, sp[2].first + skipV, sp[2].second) / energy (in, sp[2].first + skipV, sp[2].second));
            const double v2 = db (energy (out, sp[4].first + skipV, sp[4].second) / energy (in, sp[4].first + skipV, sp[4].second));
            const double v0 = db (energy (out, sp[0].first, sp[0].second) / energy (in, sp[0].first, sp[0].second));
            const double zHi = db (energy (outHi, sp[3].first + skipS, sp[3].second) / energy (inHi, sp[3].first + skipS, sp[3].second));
            const double zLo = db (energy (outLo, sp[3].first + skipS, sp[3].second) / energy (inLo, sp[3].first + skipS, sp[3].second));
            float grV = 0; for (size_t i = sp[0].first; i < sp[0].second; ++i) grV = std::max (grV, gr[i]);
            float grS = 0; for (size_t i = sp[1].first; i < sp[1].second; ++i) grS = std::max (grS, gr[i]);
            std::printf (" a%.2f S %5.2f V0 %5.2f V1 %5.2f V2 %5.2f zHi %5.2f zLo %5.2f grV %4.2f grS %4.1f |", a, sRed, v0, v1, v2, zHi, zLo, grV, grS);
        }
        std::printf ("\n");
    }

    if (argc > 1)          // real vocal: interleaved stereo float32 at argv[2] Hz
    {
        const double fs = argc > 2 ? std::atof (argv[2]) : 44100.0;
        FILE* f = std::fopen (argv[1], "rb"); if (! f) return 1;
        std::fseek (f, 0, SEEK_END); const long bytes = std::ftell (f); std::fseek (f, 0, SEEK_SET);
        std::vector<float> st ((size_t) bytes / 4); std::fread (st.data(), 4, st.size(), f); std::fclose (f);
        std::vector<float> in (st.size() / 2); for (size_t i = 0; i < in.size(); ++i) in[i] = 0.5f * (st[2 * i] + st[2 * i + 1]);
        const auto inHi = filt (in, fs, 4500, 11000), inLo = filt (in, fs, 0, 3000), inV = filt (in, fs, 80, 0, 1);
        const size_t hop = (size_t) (0.02 * fs);
        for (double a : { 0.25, 0.5, 0.75, 1.0 })
        {
            const auto out = run (in, fs, a);
            const auto outHi = filt (out, fs, 4500, 11000), outLo = filt (out, fs, 0, 3000);
            double sibIn = 0, sibOut = 0, vowIn = 0, vowOut = 0, sibLoIn = 0, sibLoOut = 0; int nS = 0, nV = 0;
            for (size_t i = 0; i + hop < in.size(); i += hop)
            {
                const double eH = energy (inHi, i, i + hop), eV = energy (inV, i, i + hop);
                if (eV / hop < 1e-6) continue;                                 // below -60 dB
                const double r = db (eH / eV);
                if (r > -6) { sibIn += eH; sibOut += energy (outHi, i, i + hop); sibLoIn += energy (inLo, i, i + hop); sibLoOut += energy (outLo, i, i + hop); ++nS; }
                else if (r < -25) { vowIn += energy (in, i, i + hop); vowOut += energy (out, i, i + hop); ++nV; }
            }
            std::printf ("vocal a%.2f: sibilant frames %d  HF %6.2f dB  (<3k in them %5.2f dB) | voiced frames %d  level %6.3f dB\n",
                         a, nS, db (sibOut / sibIn), db (sibLoOut / sibLoIn), nV, db (vowOut / vowIn));
        }
    }
    return 0;
}
