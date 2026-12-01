// Vocal Prep DSP engine tests (no JUCE). Synthetic material with known parts, so every number is
// MEASURED against a ground truth: a sung-vowel-like voice (harmonics, formants, vibrato, phrases),
// noise, a room tail, breaths between phrases, and a beat that leaks into the vocal mic (bleed).
#include "DSP/VocalPrepEngine.h"
#include "test_signals.h"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <random>
#include <string>
#include <vector>

using namespace vp::dsp;

namespace
{
int failures = 0;
void check (bool ok, const std::string& what)
{
    std::printf ("  [%s] %s\n", ok ? " OK " : "FAIL", what.c_str());
    if (! ok)
        ++failures;
}

using namespace vp::test;

/** Runs the engine over a mono signal (optionally with a mono sidechain) in 512-sample blocks. */
Sig run (Engine& e, const Sig& in, const Settings& s, const Sig* sc = nullptr, int block = 512)
{
    Sig out = in;
    for (size_t pos = 0; pos < out.size(); pos += (size_t) block)
    {
        const int n = (int) std::min ((size_t) block, out.size() - pos);
        float* io[1] = { out.data() + pos };
        const float* scp[1] = { sc != nullptr ? sc->data() + pos : nullptr };
        e.process (io, 1, sc != nullptr ? scp : nullptr, sc != nullptr ? 1 : 0, n, s);
    }
    return out;
}


/** Signal-to-distortion of the output against a reference part (both aligned), where mask holds. */
double sdrDb (const Sig& out, int lag, const Sig& ref, const std::function<bool (size_t)>& mask, size_t from)
{
    double es = 0.0, ed = 0.0;
    for (size_t i = from; i + (size_t) lag < out.size(); ++i)
        if (mask (i))
        {
            const double d = out[i + (size_t) lag] - ref[i];
            es += (double) ref[i] * ref[i];
            ed += d * d;
        }
    return 10.0 * std::log10 (es / (ed + 1e-20));
}

/** Phase-blind distance of the output's singing from a reference (both aligned): mean absolute
    difference of the log magnitude spectra (bins within 40 dB of each frame's peak), 2048-point frames. */
double lsdDb (const Sig& out, int lag, const Sig& ref, const std::function<bool (size_t)>& mask, size_t from)
{
    const int n = 2048;
    Fft f;
    f.prepare (n);
    std::vector<Cpx> a ((size_t) n), b ((size_t) n);
    double sum = 0.0;
    size_t frames = 0;
    for (size_t s = from; s + n + (size_t) lag < out.size(); s += n)
    {
        if (! mask (s) || ! mask (s + n - 1))
            continue;
        for (int i = 0; i < n; ++i)
        {
            const float w = (float) (0.5 - 0.5 * std::cos (2 * kPi * i / n));
            a[(size_t) i] = { out[s + i + (size_t) lag] * w, 0.0f };
            b[(size_t) i] = { ref[s + i] * w, 0.0f };
        }
        f.forward (a.data());
        f.forward (b.data());
        double peak = 0.0;
        for (int k = 1; k < n / 2; ++k) peak = std::max (peak, (double) norm (b[(size_t) k]));
        double d = 0.0;
        int cnt = 0;
        for (int k = 1; k < n / 2; ++k)
            if (norm (b[(size_t) k]) > peak * 1e-4)
            {
                d += std::abs (10.0 * std::log10 ((norm (a[(size_t) k]) + 1e-20) / (norm (b[(size_t) k]) + 1e-20)));
                ++cnt;
            }
        if (cnt) { sum += d / cnt; ++frames; }
    }
    return frames ? sum / frames : 0.0;
}

struct Material
{
    double sr;
    Sig env, clean;
    std::function<bool (size_t)> singing, gap, breathZone;
};

Material makeMaterial (double sr, double seconds)
{
    Material m;
    m.sr = sr;
    m.env = phraseEnvelope (sr, seconds);
    m.clean = voice (sr, m.env, -20.0f);
    const auto* env = &m.env;
    m.singing = [env] (size_t i) { return (*env)[i] > 0.99f; };
    const double period = 2.2, on = 1.6;
    m.gap = [sr, period, on] (size_t i) { const double t = std::fmod ((double) i / sr, period); return t > on + 0.25 && t < period - 0.02; };
    m.breathZone = [sr, period, on] (size_t i) { const double t = std::fmod ((double) i / sr, period) - on; return t > 0.3 - 0.12 && t < 0.3 + 0.12; };
    return m;
}
}

int main()
{
    std::printf ("Vocal Prep engine tests\n");

    for (const double sr : { 44100.0, 48000.0, 96000.0 })
    {
        std::printf ("\n== %.0f Hz ==\n", sr);
        const Material m = makeMaterial (sr, 13.2);
        const size_t from = (size_t) (4.4 * sr);       // after the trackers have settled
        const int Nf = Engine::frameSizeFor (sr);

        // ---- latency and transparency (everything off)
        {
            Engine e;
            e.prepare (sr, 512, 1);
            Settings s;
            Sig imp ((size_t) (sr * 0.5), 0.0f);
            imp[1000] = 1.0f;
            const Sig hq = run (e, imp, s);
            size_t peak = 0;
            for (size_t i = 0; i < hq.size(); ++i) if (std::abs (hq[i]) > std::abs (hq[peak])) peak = i;
            check ((int) peak - 1000 == e.latencySamples (false) && std::abs (hq[peak] - 1.0f) < 1e-3f,
                   "quality mode: an impulse comes out " + std::to_string ((int) peak - 1000) + " samples later (reported " + std::to_string (e.latencySamples (false)) + ")");
            const Sig out = run (e, m.clean, s);
            double err = 0.0;
            for (size_t i = (size_t) Nf; i < out.size(); ++i) err = std::max (err, (double) std::abs (out[i] - m.clean[i - (size_t) Nf]));
            check (err < 1e-4, "everything off: output = input delayed (max error " + std::to_string (err) + ")");

            Engine z;
            z.prepare (sr, 512, 1);
            Settings sz;
            sz.zeroLatency = true;
            z.process (nullptr, 0, nullptr, 0, 0, sz);
            const Sig zo = run (z, m.clean, sz);
            double zerr = 0.0;
            for (size_t i = (size_t) (0.05 * sr); i < zo.size(); ++i) zerr = std::max (zerr, (double) std::abs (zo[i] - m.clean[i]));
            check (zerr < 1e-4 && z.latencySamples (true) == 0, "zero latency, everything off: output = input, no delay (max error " + std::to_string (zerr) + ")");
        }

        for (const bool zlMode : { false, true })
        {
            const char* mode = zlMode ? "zero latency" : "quality";
            Engine probe;
            probe.prepare (sr, 512, 1);
            const int lag = probe.latencySamples (zlMode);

            // ---- de-noise: voice + noise 30 dB under it
            {
                const Sig nz = noise (m.clean.size(), -50.0f, 11);
                const Sig in = add (m.clean, nz);
                Engine e;
                e.prepare (sr, 512, 1);
                Settings s;
                s.zeroLatency = zlMode;
                s.denoise = 1.0f;
                const Sig out = run (e, in, s);
                const double red = energyDb (in, 0, m.gap, from) - energyDb (out, lag, m.gap, from);
                const double lvl = energyDb (out, lag, m.singing, from) - energyDb (m.clean, 0, m.singing, from);
                const double sdrIn = sdrDb (in, 0, m.clean, m.singing, from), sdrOut = sdrDb (out, lag, m.clean, m.singing, from);
                const double lsdIn = lsdDb (in, 0, m.clean, m.singing, from), lsdOut = lsdDb (out, lag, m.clean, m.singing, from);
                std::printf ("  %s de-noise 100%%: noise in gaps -%.1f dB, singing level %+.2f dB, SDR %.1f -> %.1f dB, spectral distance %.2f -> %.2f dB\n",
                             mode, red, lvl, sdrIn, sdrOut, lsdIn, lsdOut);
                // MEASURED over 20 noise realisations (build-engine/denoise_seeds.cpp): quality mean 18.0 -
                // 18.2 dB, sd <= 1.2, min 15.8; zero latency mean 19.9 - 20.1 dB, sd <= 1.4, min 17.2. The
                // limits sit about 3 sd under the mean: they catch a real regression, not one noise draw.
                check (red > 15.0 && std::abs (lvl) < 1.5 && lsdOut < (zlMode ? 3.5 : 2.0), std::string (mode) + " de-noise removes the noise between phrases and keeps the singing");
            }

            // ---- de-reverb: voice in a room (T60 0.7 s, tail 6 dB under the voice)
            {
                const Sig wet = reverb (m.clean, sr, 0.7, -6.0f);
                const Sig in = add (m.clean, wet);
                Engine e;
                e.prepare (sr, 512, 1);
                Settings s;
                s.zeroLatency = zlMode;
                s.dereverb = 1.0f;
                const Sig out = run (e, in, s);
                const double tail = energyDb (in, 0, m.gap, from) - energyDb (out, lag, m.gap, from);
                const double lvl = energyDb (out, lag, m.singing, from) - energyDb (in, 0, m.singing, from);
                std::printf ("  %s de-reverb 100%%: tail between phrases -%.1f dB, singing level %+.2f dB\n", mode, tail, lvl);
                check (tail > 6.0 && lvl > -3.0, std::string (mode) + " de-reverb shortens the tail without pulling the singing down");
            }

            // ---- de-breath: breaths 16 dB under the singing, in the gaps
            {
                const Sig br = breaths (sr, m.clean.size(), -36.0f);
                const Sig in = add (m.clean, add (br, noise (m.clean.size(), -75.0f, 5)));
                Engine e;
                e.prepare (sr, 512, 1);
                Settings s;
                s.zeroLatency = zlMode;
                s.debreath = 1.0f;
                const Sig out = run (e, in, s);
                const double red = energyDb (in, 0, m.breathZone, from) - energyDb (out, lag, m.breathZone, from);
                const double lvl = energyDb (out, lag, m.singing, from) - energyDb (m.clean, 0, m.singing, from);
                std::printf ("  %s de-breath 100%%: breaths -%.1f dB, singing level %+.2f dB\n", mode, red, lvl);
                check (red > 12.0 && std::abs (lvl) < 1.0, std::string (mode) + " de-breath turns the breaths down and leaves the singing");
            }

            // ---- de-bleed: the beat leaks into the mic 24 dB under the beat; the beat is on the sidechain
            {
                const Sig b = beat (sr, m.clean.size(), -14.0f);
                const Sig bl = bleedPath (b, sr, -24.0f);
                const Sig in = add (m.clean, bl);
                Engine e;
                e.prepare (sr, 512, 1);
                Settings s;
                s.zeroLatency = zlMode;
                s.sidechain = true;
                s.debleed = 1.0f;
                const Sig out = run (e, in, s, &b);
                const double red = energyDb (in, 0, m.gap, from) - energyDb (out, lag, m.gap, from);
                const double lvl = energyDb (out, lag, m.singing, from) - energyDb (m.clean, 0, m.singing, from);
                const double sdrIn = sdrDb (in, 0, m.clean, m.singing, from), sdrOut = sdrDb (out, lag, m.clean, m.singing, from);
                const double lsdIn = lsdDb (in, 0, m.clean, m.singing, from), lsdOut = lsdDb (out, lag, m.clean, m.singing, from);
                std::printf ("  %s de-bleed 100%% (sidechain): bleed between phrases -%.1f dB, singing level %+.2f dB, SDR %.1f -> %.1f dB, spectral distance %.2f -> %.2f dB\n",
                             mode, red, lvl, sdrIn, sdrOut, lsdIn, lsdOut);
                check (red > 15.0 && std::abs (lvl) < 1.5 && lsdOut <= lsdIn + (zlMode ? 0.5 : 0.0), std::string (mode) + " de-bleed removes the beat that leaked in, the singing stays");

                Settings off = s;
                off.sidechain = false;
                Engine e2;
                e2.prepare (sr, 512, 1);
                const Sig o2 = run (e2, in, off, &b);
                const double red2 = energyDb (in, 0, m.gap, from) - energyDb (o2, lag, m.gap, from);
                check (std::abs (red2) < 0.5, std::string (mode) + " de-bleed without SC does nothing (" + std::to_string (red2) + " dB)");
            }

            // ---- de-bleed in the ways it is really used: switched on while the song plays, the song
            // starting anywhere in the filter's block grid, staging learning at the same time, a loud
            // leak, bleed with nobody singing. (Before the fixes, switching on after 2 s at 48 kHz left
            // only ~2 - 15 dB per gap; MEASURED.)
            if (! zlMode)
            {
                const Sig b = beat (sr, m.clean.size(), -14.0f);
                const Sig bl = bleedPath (b, sr, -24.0f);
                const Sig in = add (m.clean, bl);
                Settings s;
                s.sidechain = true;
                s.debleed = 1.0f;
                auto gapReduction = [&] (const Sig& input, const Sig& output, size_t offset)
                {
                    return energyDb (input, 0, m.gap, from) - energyDb (output, lag + (int) offset, m.gap, from);
                };
                double worst = 1.0e9, loudRed = 0.0;
                std::string detail;
                auto note = [&] (const char* what, double red)
                {
                    if (std::string (what) == "loud")
                        loudRed = red;
                    else
                        worst = std::min (worst, red);
                    char t[96];
                    std::snprintf (t, sizeof t, " %s %.1f", what, red);
                    detail += t;
                };
                {   // switched on after 2 s of the song with SC off
                    Engine e;
                    e.prepare (sr, 512, 1);
                    Settings offS;
                    run (e, Sig (in.begin(), in.begin() + (long) (2.0 * sr)), offS, &b);
                    note ("late", gapReduction (in, run (e, in, s, &b), 0));
                }
                for (const size_t offset : { (size_t) 256, (size_t) 512, (size_t) 768 })
                {   // the song starts `offset` samples into the filter's block grid
                    Sig in2 (offset, 0.0f), b2 (offset, 0.0f);
                    in2.insert (in2.end(), in.begin(), in.end());
                    b2.insert (b2.end(), b.begin(), b.end());
                    Engine e;
                    e.prepare (sr, 512, 1);
                    note (offset == 256 ? "+256" : (offset == 512 ? "+512" : "+768"), gapReduction (in, run (e, in2, s, &b2), offset));
                }
                {   // staging learns at the same time (a quiet take, staged up about 13 dB)
                    const Sig q = add (voice (sr, m.env, -31.0f), bleedPath (b, sr, -35.0f));
                    Settings st = s;
                    st.staging = true;
                    Engine e;
                    e.prepare (sr, 512, 1);
                    const Sig o = run (e, q, st, &b);
                    const float g = std::pow (10.0f, e.meters.stagingGainDb.load() / 20.0f);
                    Sig ref = q;
                    for (auto& v : ref)
                        v *= g;
                    note ("staging", gapReduction (ref, o, 0));
                }
                {   // a loud leak, only 10 dB under the voice
                    const Sig loud = add (m.clean, bleedPath (b, sr, -16.0f));
                    Engine e;
                    e.prepare (sr, 512, 1);
                    note ("loud", gapReduction (loud, run (e, loud, s, &b), 0));
                }
                double bleedOnly = 0.0;
                {   // bleed with nobody singing: every block is a learning block
                    Engine e;
                    e.prepare (sr, 512, 1);
                    const Sig o = run (e, bl, s, &b);
                    bleedOnly = energyDb (bl, 0, [] (size_t) { return true; }, from) - energyDb (o, lag, [] (size_t) { return true; }, from);
                }
                std::printf ("  de-bleed as used: bleed between phrases removed (dB):%s; bleed alone: %.1f dB\n", detail.c_str(), bleedOnly);
                // MEASURED over 8 beat realisations (build-engine/debleed_seeds.cpp): these cases 24.9 - 31 dB,
                // bleed alone 35 - 41 dB; before the 11 ms filter blocks they could fall to 9 - 15 dB
                check (worst > 18.0 && bleedOnly > 25.0, "de-bleed switched on mid-song, at any block position, with staging learning: "
                                                         "at least 18 dB of the bleed removed (worst " + std::to_string (worst) + " dB), bleed alone > 25 dB");
                // the hardest case (a leak only 10 dB under the voice leaves few clean blocks to learn
                // from): a known weak spot (7.5 - 20 dB over the 8 beats), guarded against collapsing
                check (loudRed > 6.0, "de-bleed with a loud leak (10 dB under the voice): at least 6 dB removed (" + std::to_string (loudRed) + " dB)");
            }
        }

        // ---- vocal staging: singing at -31 dB RMS with gaps -> -18 dB RMS while singing
        {
            const Sig quiet = voice (sr, m.env, -31.0f);
            Engine e;
            e.prepare (sr, 512, 1);
            Settings s;
            s.staging = true;
            const Sig out = run (e, quiet, s);
            const double lvl = energyDb (out, e.latencySamples (false), m.singing, (size_t) (6.6 * sr));
            std::printf ("  staging: singing at -31.0 dB RMS -> %.2f dB RMS (gain %+.2f dB, %.1f s learned)\n", lvl,
                         e.meters.stagingGainDb.load(), e.meters.learnedSeconds.load());
            check (std::abs (lvl + 18.0) < 1.0, "vocal staging brings the singing to -18 dB RMS");

            // the learned state survives a session reload
            const StagingState st = e.stagingState();
            Engine r;
            r.prepare (sr, 512, 1);
            r.setStagingState (st);
            const Sig o2 = run (r, quiet, s);
            const double lvl2 = energyDb (o2, r.latencySamples (false), m.singing, (size_t) (0.5 * sr));
            check (std::abs (lvl2 + 18.0) < 1.0, "a reloaded session is staged at once (" + std::to_string (lvl2) + " dB RMS)");
        }

        // ---- robustness: NaN / Inf / huge input, mode and bypass switching, stereo, odd block sizes
        {
            Engine e;
            e.prepare (sr, 512, 2);
            Settings s;
            s.denoise = s.dereverb = s.debreath = s.debleed = 1.0f;
            s.sidechain = s.staging = true;
            std::mt19937 rng (9);
            std::uniform_int_distribution<int> blk (1, 777);
            Sig l = add (m.clean, noise (m.clean.size(), -40.0f, 2)), rgt = l, scs = beat (sr, l.size(), -10.0f);
            l[(size_t) (2.0 * sr)] = std::numeric_limits<float>::quiet_NaN();
            rgt[(size_t) (3.0 * sr)] = std::numeric_limits<float>::infinity();
            l[(size_t) (5.0 * sr)] = 1.0e9f;
            bool finite = true;
            for (size_t pos = 0; pos < l.size();)
            {
                const int n = std::min (blk (rng), (int) (l.size() - pos));
                s.zeroLatency = (pos / (size_t) sr) % 3 == 1;
                s.bypass = (pos / (size_t) sr) % 5 == 4;
                float* io[2] = { l.data() + pos, rgt.data() + pos };
                const float* scp[2] = { scs.data() + pos, scs.data() + pos };
                e.process (io, 2, scp, 2, n, s);
                for (int i = 0; i < n; ++i)
                    finite = finite && std::isfinite (io[0][i]) && std::isfinite (io[1][i]) && std::abs (io[0][i]) < 100.0f;
                pos += (size_t) n;
            }
            check (finite, "stereo, everything on, NaN / Inf / huge input, mode and bypass switching, random blocks: output finite and bounded");
        }
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
