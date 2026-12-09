/*  SNASER tests: engine measurements, processor (parameters, state, audio), editor (interaction,
    screenshots), and the built VST3 loaded the way a host loads it.
    Usage: SNASER_Tests [screenshot-dir] [--vst3 path/to/SNASER.vst3] [--vocal file.f32 rate]
    Everything printed is MEASURED (numbers from this run) unless it says otherwise. */

#include "DSP/DeEsser.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <limits>
#include <complex>
#include <cstdio>
#include <cstring>
#include <functional>
#include <random>

namespace
{
int checks = 0, failures = 0;

#define CHECK(cond, ...)                                              \
    do                                                                \
    {                                                                 \
        ++checks;                                                     \
        const bool ok_ = (cond);                                      \
        if (! ok_)                                                    \
            ++failures;                                               \
        std::printf ("  [%s] ", ok_ ? " ok " : "FAIL");               \
        std::printf (__VA_ARGS__);                                    \
        std::printf ("\n");                                           \
    } while (0)

using Sig = std::vector<float>;
using Proc = SnaserAudioProcessor;
using snaser::DeEsser;
constexpr double kPi = 3.14159265358979323846;

double db10 (double r) { return 10.0 * std::log10 (std::max (r, 1.0e-30)); }

double energy (const Sig& x, size_t a, size_t b)
{
    double e = 0.0;
    for (size_t i = a; i < b && i < x.size(); ++i)
        e += (double) x[i] * x[i];
    return e;
}

/** Butterworth band limiting used only for measuring (lo / hi = 0: that side open), 4th order. */
Sig band (const Sig& x, double sr, double lo, double hi)
{
    Sig y (x);
    for (int k = 0; k < 2; ++k)
    {
        if (lo > 0.0)
        {
            snaser::Biquad b;
            const auto c = snaser::Coefs::highPass (sr, lo, DeEsser::kButterQ);
            for (auto& v : y) v = (float) b.process (c, v);
        }
        if (hi > 0.0)
        {
            snaser::Biquad b;
            const auto c = snaser::Coefs::lowPass (sr, hi, DeEsser::kButterQ);
            for (auto& v : y) v = (float) b.process (c, v);
        }
    }
    return y;
}

/** Synthetic voice: 0 vowel 0.4 s | 1 "s" 0.2 s | 2 vowel 0.4 s | 3 "z" (vowel + s) 0.2 s | 4 vowel 0.4 s | 5 silence 0.2 s.
    Vowel: f0 150 Hz with 1 % vibrato, formants 700 / 1200 / 2600 / 3500 Hz. "s": noise 4 - 10 kHz,
    3 dB below the vowel. `dark`: an "u"-like vowel with nothing above 4 kHz and no sibilants. */
struct Voice
{
    Sig x;
    std::vector<std::pair<size_t, size_t>> seg;
};

Voice makeVoice (double sr, double peakDb, bool dark = false)
{
    const double lens[6] = { 0.4, 0.2, 0.4, 0.2, 0.4, 0.2 };
    const int kinds[6] = { 1, dark ? 1 : 2, 1, dark ? 1 : 3, 1, 0 };
    size_t total = 0;
    for (double l : lens) total += (size_t) (l * sr);

    const double F[4] = { dark ? 320.0 : 700.0, dark ? 800.0 : 1200.0, dark ? 2400.0 : 2600.0, 3500.0 };
    const double B[4] = { 110, 120, 160, 250 }, G[4] = { 1.0, 0.6, dark ? 0.08 : 0.25, dark ? 0.03 : 0.15 };
    const double maxHz = dark ? 4000.0 : 8000.0;
    Sig vowel (total), sib (total);
    double ph = 0.0;
    for (size_t i = 0; i < total; ++i)
    {
        const double t = (double) i / sr, f0 = 150.0 * (1.0 + 0.01 * std::sin (2 * kPi * 5 * t));
        ph += f0 / sr;
        double v = 0.0;
        for (int h = 1; h < 60 && h * f0 < maxHz; ++h)
        {
            double env = 0.0;
            for (int k = 0; k < 4; ++k)
                env += G[k] / (1.0 + std::pow ((h * f0 - F[k]) / (0.5 * B[k]), 2));
            v += (env + (dark ? 0.002 : 0.02)) / h * std::sin (2 * kPi * h * ph + h * 0.7);
        }
        vowel[i] = (float) v;
    }
    std::mt19937 rng (7);
    std::normal_distribution<float> nd (0.0f, 1.0f);
    for (auto& v : sib) v = nd (rng);
    sib = band (sib, sr, 4000.0, 10000.0);
    const float gs = (float) std::sqrt (energy (vowel, 0, total) / energy (sib, 0, total) * std::pow (10.0, -0.3));

    Voice out;
    out.x.assign (total, 0.0f);
    size_t pos = 0;
    for (int s = 0; s < 6; ++s)
    {
        const size_t n = (size_t) (lens[s] * sr), fade = (size_t) (0.01 * sr);
        for (size_t i = 0; i < n; ++i)
        {
            const double w = std::min ({ 1.0, (double) i / (double) fade, (double) (n - 1 - i) / (double) fade });
            const double e = 0.5 - 0.5 * std::cos (kPi * w);
            float v = 0.0f;
            if (kinds[s] == 1) v = vowel[pos + i];
            if (kinds[s] == 2) v = gs * sib[pos + i];
            if (kinds[s] == 3) v = 0.5f * vowel[pos + i] + 0.7f * gs * sib[pos + i];
            out.x[pos + i] = (float) (e * v);
        }
        out.seg.push_back ({ pos, pos + n });
        pos += n;
    }
    float pk = 0.0f;
    for (auto v : out.x) pk = std::max (pk, std::abs (v));
    const float g = (float) (std::pow (10.0, peakDb / 20.0) / pk);
    for (auto& v : out.x) v *= g;
    return out;
}

/** Engine in blocks; optional right channel (same length) and a callback before each block. */
Sig runEngine (DeEsser& d, const Sig& in, int block = 256, Sig* right = nullptr, const Sig* inRight = nullptr,
               const std::function<void (size_t)>& before = {})
{
    Sig l (in), r (inRight != nullptr ? *inRight : Sig());
    for (size_t pos = 0; pos < l.size(); pos += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, l.size() - pos);
        if (before) before (pos);
        float* ch[2] = { l.data() + pos, inRight != nullptr ? r.data() + pos : nullptr };
        d.process (ch, inRight != nullptr ? 2 : 1, n);
    }
    if (right != nullptr) *right = r;
    return l;
}

Sig deess (const Sig& in, double sr, double amount, int block = 256)
{
    DeEsser d;
    d.setAmount (amount);
    d.prepare (sr, 1);
    return runEngine (d, in, block);
}

struct Result { double s, vowel, zHigh, zLow; };

Result measure (const Voice& v, const Sig& out, double sr)
{
    const size_t skipS = (size_t) (0.015 * sr), skipV = (size_t) (0.15 * sr);
    const auto ratio = [&] (const Sig& a, const Sig& b, int s, size_t skip)
    { return db10 (energy (a, v.seg[(size_t) s].first + skip, v.seg[(size_t) s].second) / energy (b, v.seg[(size_t) s].first + skip, v.seg[(size_t) s].second)); };
    Result r;
    r.s = ratio (out, v.x, 1, skipS);
    r.vowel = std::max ({ std::abs (ratio (out, v.x, 0, 0)), std::abs (ratio (out, v.x, 2, skipV)), std::abs (ratio (out, v.x, 4, skipV)) });
    const auto oh = band (out, sr, 4000, 10000), ih = band (v.x, sr, 4000, 10000), ol = band (out, sr, 0, 3000), il = band (v.x, sr, 0, 3000);
    r.zHigh = ratio (oh, ih, 3, skipS);
    r.zLow = ratio (ol, il, 3, skipS);
    return r;
}

double maxStep (const Sig& s, size_t from = 1, size_t to = SIZE_MAX)
{
    double m = 0.0;
    for (size_t i = std::max<size_t> (1, from); i < std::min (to, s.size()); ++i)
        m = std::max (m, (double) std::abs (s[i] - s[i - 1]));
    return m;
}

//==============================================================================
void pumpUi (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

bool prepare (juce::AudioProcessor& p, double sr, int block, juce::AudioChannelSet set = juce::AudioChannelSet::stereo())
{
    juce::AudioProcessor::BusesLayout l;
    l.inputBuses.add (set);
    l.outputBuses.add (set);
    const bool ok = p.setBusesLayout (l);
    p.setRateAndBufferSizeDetails (sr, block);
    p.prepareToPlay (sr, block);
    return ok;
}

Sig runProc (juce::AudioProcessor& p, const Sig& in, int block, bool hostBypass = false, Sig* right = nullptr)
{
    const int nc = p.getMainBusNumInputChannels();
    juce::AudioBuffer<float> buf (std::max (nc, p.getTotalNumOutputChannels()), block);
    juce::MidiBuffer midi;
    Sig out (in.size());
    if (right != nullptr) right->assign (in.size(), 0.0f);
    for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, in.size() - pos);
        buf.setSize (buf.getNumChannels(), n, false, false, true);
        buf.clear();
        for (int c = 0; c < nc; ++c)
            buf.copyFrom (c, 0, in.data() + pos, n);
        if (hostBypass) p.processBlockBypassed (buf, midi);
        else            p.processBlock (buf, midi);
        std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + n, out.data() + pos);
        if (right != nullptr && buf.getNumChannels() > 1)
            std::copy (buf.getReadPointer (1), buf.getReadPointer (1) + n, right->data() + pos);
    }
    return out;
}

bool savePng (juce::Component& c, const juce::File& file, float scale)
{
    if (file == juce::File())
        return true;
    const auto image = c.createComponentSnapshot (c.getLocalBounds(), true, scale);
    file.deleteFile();
    juce::FileOutputStream out (file);
    const bool ok = out.openedOk() && juce::PNGImageFormat().writeImageToStream (image, out);
    if (ok) std::printf ("  wrote %s\n", file.getFullPathName().toRawUTF8());
    return ok;
}

juce::MouseEvent mouse (juce::Component& c, juce::Point<float> pos, juce::ModifierKeys mods, int clicks = 1, juce::Point<float> downPos = {})
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), pos, mods, juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
             &c, &c, now, downPos, now, clicks, false };
}

void setPlain (juce::RangedAudioParameter& p, float plain)
{
    p.beginChangeGesture();
    p.setValueNotifyingHost (p.convertTo0to1 (plain));
    p.endChangeGesture();
}
} // namespace

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::ScopedNoDenormals noDenormals;

    juce::File shotDir, vst3File, vocalFile;
    double vocalRate = 44100.0;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String arg (argv[i]);
        if (arg == "--vst3" && i + 1 < argc)
            vst3File = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[++i]));
        else if (arg == "--vocal" && i + 2 < argc)
        {
            vocalFile = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[++i]));
            vocalRate = juce::String (argv[++i]).getDoubleValue();
        }
        else
            shotDir = juce::File::getCurrentWorkingDirectory().getChildFile (arg);
    }
    if (shotDir != juce::File())
        shotDir.createDirectory();
    const auto shot = [&] (const char* name) { return shotDir == juce::File() ? juce::File() : shotDir.getChildFile (name); };
    const double sr = 48000.0;

    //--------------------------------------------------------------------------
    std::printf ("\n=== 1) Engine: untouched when it should be ===\n");
    {
        const auto v = makeVoice (sr, -12.0);
        std::mt19937 rng (3);
        std::uniform_real_distribution<float> u (-0.9f, 0.9f);
        Sig noise ((size_t) sr);
        for (auto& x : noise) x = u (rng);
        Sig mixed (v.x);
        mixed.insert (mixed.end(), noise.begin(), noise.end());

        const auto a0 = deess (mixed, sr, 0.0);
        CHECK (std::memcmp (a0.data(), mixed.data(), mixed.size() * sizeof (float)) == 0, "Amount 0 %%: output = input bit for bit (voice + full-scale noise)");

        const auto dark = makeVoice (sr, -6.0, true);
        DeEsser d;
        d.setAmount (1.0);
        d.prepare (sr, 1);
        float maxGr = 0.0f;
        Sig out (dark.x);
        for (size_t pos = 0; pos < out.size(); pos += 256)
        {
            float* p = out.data() + pos;
            maxGr = std::max (maxGr, d.process (&p, 1, (int) std::min<size_t> (256, out.size() - pos)).grDb);
        }
        CHECK (std::memcmp (out.data(), dark.x.data(), out.size() * sizeof (float)) == 0 && maxGr <= 0.0f,
               "Amount 100 %% on a voice without sibilance: no reduction (max %.4f dB), output = input bit for bit", maxGr);

        DeEsser b;
        b.setAmount (1.0);
        b.setBypass (true);
        b.prepare (sr, 1);
        const auto by = runEngine (b, mixed);
        CHECK (std::memcmp (by.data(), mixed.data(), mixed.size() * sizeof (float)) == 0, "Bypass: output = input bit for bit");

        const auto quiet = makeVoice (sr, -80.0);
        const auto q = deess (quiet.x, sr, 1.0);
        CHECK (std::memcmp (q.data(), quiet.x.data(), q.size() * sizeof (float)) == 0, "below the -60 dB floor (voice peaking at -80 dBFS): nothing is cut");
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 2) Engine: what it removes (synthetic voice, 48 kHz, peak -12 dBFS) ===\n");
    {
        const auto v = makeVoice (sr, -12.0);
        double last = 1.0;
        bool monotonic = true;
        for (double a : { 0.25, 0.5, 0.75, 1.0 })
        {
            const auto r = measure (v, deess (v.x, sr, a), sr);
            std::printf ("  Amount %3.0f %%: \"s\" %6.2f dB | vowels max %.3f dB | \"z\" above 4 kHz %6.2f dB, below 3 kHz %6.2f dB\n",
                         a * 100, r.s, r.vowel, r.zHigh, r.zLow);
            monotonic = monotonic && r.s < last;
            last = r.s;
            if (juce::approximatelyEqual (a, 0.5))
            {
                CHECK (r.s < -4.5, "50 %%: the \"s\" is reduced by more than 4.5 dB (%.2f dB)", r.s);
                CHECK (r.vowel < 0.05, "50 %%: vowels change by less than 0.05 dB (%.3f dB)", r.vowel);
                CHECK (r.zHigh < -3.0 && r.zLow > -0.3, "50 %%: in a \"z\" the hiss is cut (%.2f dB) and the voiced part kept (%.2f dB)", r.zHigh, r.zLow);
            }
            if (juce::approximatelyEqual (a, 1.0))
                CHECK (r.vowel < 0.1, "100 %%: vowels change by less than 0.1 dB (%.3f dB)", r.vowel);
        }
        CHECK (monotonic, "more Amount always removes more");

        // Level does not matter (the detector is a ratio)
        double lo = 1e9, hi = -1e9;
        for (double peak : { -6.0, -12.0, -30.0, -45.0 })
        {
            const auto vv = makeVoice (sr, peak);
            const double s = measure (vv, deess (vv.x, sr, 0.5), sr).s;
            lo = std::min (lo, s);
            hi = std::max (hi, s);
        }
        CHECK (hi - lo < 0.2, "same reduction from -6 to -45 dBFS peak: %.2f to %.2f dB", lo, hi);

        // Sample rates
        lo = 1e9; hi = -1e9;
        for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        {
            const auto vv = makeVoice (rate, -12.0);
            const double s = measure (vv, deess (vv.x, rate, 0.5), rate).s;
            std::printf ("  %6.0f Hz: \"s\" %.2f dB\n", rate, s);
            lo = std::min (lo, s);
            hi = std::max (hi, s);
        }
        CHECK (hi - lo < 1.0, "44.1 to 192 kHz: the reduction varies by less than 1 dB (%.2f to %.2f)", lo, hi);
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 3) Engine: cut only, never a boost ===\n");
    {
        double worst = -1e9;
        for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            const auto c = snaser::Coefs::bandPass (rate, std::min (DeEsser::kBandHz, 0.3 * rate), DeEsser::kBandQ);
            for (double cut : { 0.05, 0.3, 0.6, 0.874 })
                for (int i = 1; i < 400; ++i)
                {
                    const double f = 20.0 * std::pow (rate * 0.4999 / 20.0, i / 400.0), w = 2 * kPi * f / rate;
                    const std::complex<double> z1 = std::polar (1.0, -w), z2 = z1 * z1;
                    const auto h = (c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2);
                    worst = std::max (worst, 20.0 * std::log10 (std::abs (1.0 - cut * h)));
                }
        }
        CHECK (worst < 1.0e-9, "|1 - c * band-pass| <= 0 dB everywhere (largest %.2e dB, 4 rates, 4 depths, 400 frequencies)", worst);
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 4) Engine: Listen, stereo, toggles, garbage ===\n");
    {
        const auto v = makeVoice (sr, -12.0);
        DeEsser a, b;
        a.setAmount (0.7); b.setAmount (0.7); b.setListen (true);
        a.prepare (sr, 1); b.prepare (sr, 1);
        const auto wet = runEngine (a, v.x), removed = runEngine (b, v.x);
        double err = 0.0, removedPeak = 0.0;
        for (size_t i = 0; i < wet.size(); ++i)
        {
            err = std::max (err, (double) std::abs (wet[i] + removed[i] - v.x[i]));
            removedPeak = std::max (removedPeak, (double) std::abs (removed[i]));
        }
        CHECK (err < 1.0e-6 && removedPeak > 0.01, "Listen plays exactly what is removed: output + listen = input (max error %.1e)", err);

        // Stereo: one gain for both channels
        DeEsser s;
        s.setAmount (0.7);
        s.prepare (sr, 2);
        Sig half (v.x);
        for (auto& x : half) x *= 0.5f;
        Sig right;
        const auto left = runEngine (s, v.x, 256, &right, &half);
        double img = 0.0;
        for (size_t i = 0; i < left.size(); ++i)
            img = std::max (img, (double) std::abs (right[i] - 0.5f * left[i]));
        CHECK (img < 1.0e-6, "stereo-linked: right = half of left in, right = half of left out (max error %.1e)", img);
        DeEsser m;
        m.setAmount (0.7);
        m.prepare (sr, 2);
        const Sig silence (v.x.size(), 0.0f);
        runEngine (m, v.x, 256, &right, &silence);
        CHECK (std::all_of (right.begin(), right.end(), [] (float x) { return std::equal_to<float>() (x, 0.0f); }), "a silent channel stays exactly silent next to a de-essed one");

        // Toggles and Amount moves do not click: steps stay within what the signal itself does
        const double natural = maxStep (v.x);
        for (int what = 0; what < 3; ++what)
        {
            DeEsser t;
            t.setAmount (0.8);
            t.prepare (sr, 1);
            const auto out = runEngine (t, v.x, 64, nullptr, nullptr, [&] (size_t pos)
            {
                const int phase = (int) (pos / (size_t) (0.07 * sr)) % 2;
                if (what == 0) t.setListen (phase == 1);
                if (what == 1) t.setBypass (phase == 1);
                if (what == 2) t.setAmount (phase == 1 ? 1.0 : 0.0);
            });
            const char* names[] = { "Listen", "Bypass", "Amount 0 <-> 100 %" };
            CHECK (maxStep (out) <= natural * 1.05, "%s switched every 70 ms: largest step %.4f (the voice's own %.4f)", names[what], maxStep (out), natural);
        }

        // Garbage in: finite out, and back to normal straight after
        DeEsser g, ref;
        g.setAmount (0.5); ref.setAmount (0.5);
        g.prepare (sr, 1); ref.prepare (sr, 1);
        Sig junk (4096);
        for (size_t i = 0; i < junk.size(); ++i)
            junk[i] = (i % 4 == 0) ? std::numeric_limits<float>::quiet_NaN() : (i % 4 == 1 ? std::numeric_limits<float>::infinity()
                                                                              : (i % 4 == 2 ? 1.0e30f : -3.0e38f));
        const auto jo = runEngine (g, junk);
        const bool finite = std::all_of (jo.begin(), jo.end(), [] (float x) { return std::isfinite (x); });
        Sig gap ((size_t) (1.0 * sr), 0.0f);          // the 70 ms release of whatever the junk triggered
        runEngine (g, gap);
        const auto after = runEngine (g, v.x), clean = runEngine (ref, v.x);
        double diff = 0.0;
        for (size_t i = 0; i < after.size(); ++i)
            diff = std::max (diff, (double) std::abs (after[i] - clean[i]));
        CHECK (finite && diff < 1.0e-4, "NaN / Inf / 1e30 / -3e38 in: finite out; 1 s later it behaves like a fresh one (max diff %.1e)", diff);
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 5) Engine: CPU ===\n");
    {
        const auto v = makeVoice (sr, -12.0);
        Sig l, r;
        while (l.size() < (size_t) (60 * sr)) l.insert (l.end(), v.x.begin(), v.x.end());
        r = l;
        DeEsser d;
        d.setAmount (0.5);
        d.prepare (sr, 2);
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t pos = 0; pos + 512 <= l.size(); pos += 512)
        {
            float* ch[2] = { l.data() + pos, r.data() + pos };
            d.process (ch, 2, 512);
        }
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        CHECK (secs / 60.0 < 0.02, "60 s of stereo at 48 kHz in %.3f s: %.2f %% of one core", secs, secs / 60.0 * 100.0);
    }

    if (vocalFile.existsAsFile())
    {
        std::printf ("\n=== 5b) Engine: real vocal (%s, %.0f Hz) ===\n", vocalFile.getFileName().toRawUTF8(), vocalRate);
        juce::MemoryBlock mb;
        vocalFile.loadFileAsData (mb);
        const auto* f = static_cast<const float*> (mb.getData());
        Sig in (mb.getSize() / 8);
        for (size_t i = 0; i < in.size(); ++i) in[i] = 0.5f * (f[2 * i] + f[2 * i + 1]);
        const auto hiIn = band (in, vocalRate, 4500, 11000), loIn = band (in, vocalRate, 0, 3000), vIn = band (in, vocalRate, 80, 0);
        const size_t hop = (size_t) (0.02 * vocalRate);
        for (double a : { 0.25, 0.5, 0.75, 1.0 })
        {
            const auto out = deess (in, vocalRate, a);
            const auto hiOut = band (out, vocalRate, 4500, 11000), loOut = band (out, vocalRate, 0, 3000);
            double sI = 0, sO = 0, lI = 0, lO = 0, vI = 0, vO = 0;
            int nS = 0, nV = 0;
            for (size_t i = 0; i + hop < in.size(); i += hop)
            {
                const double eh = energy (hiIn, i, i + hop), ev = energy (vIn, i, i + hop);
                if (ev / (double) hop < 1e-6) continue;
                const double ratio = db10 (eh / ev);
                if (ratio > -6) { sI += eh; sO += energy (hiOut, i, i + hop); lI += energy (loIn, i, i + hop); lO += energy (loOut, i, i + hop); ++nS; }
                else if (ratio < -25) { vI += energy (in, i, i + hop); vO += energy (out, i, i + hop); ++nV; }
            }
            std::printf ("  Amount %3.0f %%: sibilant frames (%d): 4.5-11 kHz %6.2f dB, below 3 kHz %5.2f dB | voiced frames (%d): %6.3f dB\n",
                         a * 100, nS, db10 (sO / sI), db10 (lO / lI), nV, db10 (vO / vI));
            if (juce::approximatelyEqual (a, 0.5))
                CHECK (db10 (sO / sI) < -4.0 && std::abs (db10 (vO / vI)) < 0.05, "50 %%: sibilants down %.2f dB, voiced frames %.3f dB", db10 (sO / sI), db10 (vO / vI));
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 6) Processor: identity, parameters, layouts ===\n");
    {
        Proc p;
        CHECK (p.getName() == "SNASER", "name: %s", p.getName().toRawUTF8());
        CHECK (p.getLatencySamples() == 0 && p.getTailLengthSeconds() <= 0.0, "no latency, no tail");
        const auto& params = p.getParameters();
        CHECK (params.size() == 3, "3 parameters (%d)", params.size());
        juce::StringArray ids;
        for (auto* q : params)
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (q))
                ids.add (rp->getParameterID() + "=" + rp->getName (32) + "=" + rp->getCurrentValueAsText());
        std::printf ("  %s\n", ids.joinIntoString (", ").toRawUTF8());
        CHECK (ids.joinIntoString (",") == "amount=Amount=50 %,listen=Listen=Off,bypass=Bypass=Off", "ids, names and defaults");
        CHECK (p.getBypassParameter() == &p.bypassParam, "the host's bypass is SNASER's Bypass");
        CHECK (juce::approximatelyEqual (p.amountParam.getValueForText ("72 %"), 0.72f) && p.amountParam.getText (0.335f, 8) == "34 %",
               "text <-> value: \"72 %%\" -> %.2f, 0.335 -> \"%s\"", p.amountParam.getValueForText ("72 %"), p.amountParam.getText (0.335f, 8).toRawUTF8());

        juce::AudioProcessor::BusesLayout lay;
        const auto supports = [&] (juce::AudioChannelSet i, juce::AudioChannelSet o)
        {
            lay.inputBuses.clear(); lay.outputBuses.clear();
            lay.inputBuses.add (i); lay.outputBuses.add (o);
            return p.checkBusesLayoutSupported (lay);
        };
        CHECK (supports (juce::AudioChannelSet::mono(), juce::AudioChannelSet::mono()) && supports (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo())
               && ! supports (juce::AudioChannelSet::mono(), juce::AudioChannelSet::stereo()) && ! supports (juce::AudioChannelSet::create5point1(), juce::AudioChannelSet::create5point1()),
               "mono and stereo; not mono -> stereo or 5.1");
    }

    std::printf ("\n=== 7) Processor: state ===\n");
    {
        Proc a;
        setPlain (a.amountParam, 33.3f);
        a.listenParam.setValueNotifyingHost (1.0f);
        a.bypassParam.setValueNotifyingHost (1.0f);
        a.setUiScale (1.5f);
        juce::MemoryBlock st;
        a.getStateInformation (st);
        Proc b;
        b.setStateInformation (st.getData(), (int) st.getSize());
        CHECK (b.amountParam.getCurrentValueAsText() == "33 %" && b.listenParam.get() && b.bypassParam.get() && juce::approximatelyEqual (b.getUiScale(), 1.5f),
               "round trip: Amount %s, Listen %d, Bypass %d, window x%.2f", b.amountParam.getCurrentValueAsText().toRawUTF8(), (int) b.listenParam.get(), (int) b.bypassParam.get(), b.getUiScale());

        juce::ValueTree t;
        {
            const auto parsed = juce::AudioProcessor::getXmlFromBinary (st.getData(), (int) st.getSize());
            t = juce::ValueTree::fromXml (*parsed);
        }
        for (int i = 0; i < t.getNumChildren(); ++i)
            if (t.getChild (i).getProperty ("id").toString() == "amount")
                t.getChild (i).setProperty ("value", "nan", nullptr);
        t.setProperty ("uiScale", 9.0, nullptr);
        juce::MemoryBlock bad;
        juce::AudioProcessor::copyXmlToBinary (*t.createXml(), bad);
        Proc c;
        setPlain (c.amountParam, 80.0f);
        c.setStateInformation (bad.getData(), (int) bad.getSize());
        CHECK (c.amountParam.getCurrentValueAsText() == "50 %" && juce::approximatelyEqual (c.getUiScale(), 2.0f),
               "a damaged state: Amount \"nan\" -> default (%s), window x9 -> x%.1f", c.amountParam.getCurrentValueAsText().toRawUTF8(), c.getUiScale());
        Proc d;
        setPlain (d.amountParam, 80.0f);
        const char junk[] = "not a state at all";
        d.setStateInformation (junk, (int) sizeof (junk));
        CHECK (d.amountParam.getCurrentValueAsText() == "80 %", "garbage bytes are ignored (Amount stays %s)", d.amountParam.getCurrentValueAsText().toRawUTF8());
    }

    std::printf ("\n=== 8) Processor: audio ===\n");
    {
        const auto v = makeVoice (sr, -12.0);
        Proc p;
        prepare (p, sr, 512);
        Sig right;
        const auto out = runProc (p, v.x, 512, false, &right);
        const auto r = measure (v, out, sr);
        CHECK (r.s < -4.5 && r.vowel < 0.05 && std::equal (out.begin(), out.end(), right.begin()),
               "default 50 %%, stereo: \"s\" %.2f dB, vowels %.3f dB, both channels identical", r.s, r.vowel);
        const float gr = p.meters.grDb.exchange (0.0f), inPk = p.meters.inPeak.exchange (0.0f);
        CHECK (gr > 3.0f && std::abs (20 * std::log10 (inPk) + 12.0f) < 0.1f, "meters: gain reduction %.1f dB, input peak %.2f dBFS", gr, 20 * std::log10 (inPk));

        Proc mono;
        CHECK (prepare (mono, sr, 300, juce::AudioChannelSet::mono()), "mono layout accepted");
        const auto mo = runProc (mono, v.x, 300);
        CHECK (measure (v, mo, sr).s < -4.5, "mono: \"s\" %.2f dB", measure (v, mo, sr).s);

        Proc hb;
        prepare (hb, sr, 512);
        const auto bo = runProc (hb, v.x, 512, true);
        bool exact = true;
        for (size_t i = (size_t) (0.02 * sr); i < bo.size(); ++i) exact = exact && std::equal_to<float>() (bo[i], v.x[i]);
        CHECK (exact, "host bypass (processBlockBypassed): input bit for bit after the 10 ms fade");

        Proc z;
        setPlain (z.amountParam, 0.0f);
        prepare (z, sr, 128);
        const auto zo = runProc (z, v.x, 128);
        CHECK (std::memcmp (zo.data(), v.x.data(), zo.size() * sizeof (float)) == 0, "Amount 0 %%: input bit for bit through the processor");
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 9) Editor ===\n");
    {
        Proc p;
        prepare (p, sr, 512);
        std::unique_ptr<juce::AudioProcessorEditor> base (p.createEditor());
        auto* ed = dynamic_cast<SnaserAudioProcessorEditor*> (base.get());
        CHECK (ed != nullptr && ed->getWidth() == 300 && ed->getHeight() == 300, "opens at 300 x 300 (%d x %d)", base->getWidth(), base->getHeight());
        if (ed != nullptr)
        {
            ed->setVisible (true);
            CHECK (ed->getLabelText() == "DE-ESS" && ed->getReadoutText (false) == juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e dB")),
                   "idle: label \"%s\", readouts \"%s\"", ed->getLabelText().toRawUTF8(), ed->getReadoutText (false).toRawUTF8());
            savePng (*ed, shot ("snaser_default.png"), 1.0f);
            savePng (*ed, shot ("snaser_default@2x.png"), 2.0f);

            // Knob: drag up, Shift drag, double-click, wheel
            auto& knob = ed->getKnob();
            const auto c = knob.getLocalBounds().toFloat().getCentre();
            knob.mouseDown (mouse (knob, c, juce::ModifierKeys::leftButtonModifier, 1, c));
            CHECK (ed->getLabelText() == "50 %", "dragging shows the value: \"%s\"", ed->getLabelText().toRawUTF8());
            knob.mouseDrag (mouse (knob, c + juce::Point<float> (0, -44), juce::ModifierKeys::leftButtonModifier, 1, c));
            const auto afterDrag = p.amountParam.getCurrentValueAsText();
            savePng (*ed, shot ("snaser_drag.png"), 2.0f);
            knob.mouseUp (mouse (knob, c + juce::Point<float> (0, -44), juce::ModifierKeys::leftButtonModifier, 1, c));
            CHECK (afterDrag == "70 %", "44 px up = +20 %%: %s", afterDrag.toRawUTF8());
            knob.mouseDown (mouse (knob, c, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier), 1, c));
            knob.mouseDrag (mouse (knob, c + juce::Point<float> (0, -88), juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier), 1, c));
            knob.mouseUp (mouse (knob, c + juce::Point<float> (0, -88), juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier), 1, c));
            CHECK (p.amountParam.getCurrentValueAsText() == "75 %", "with Shift 88 px = +5 %%: %s", p.amountParam.getCurrentValueAsText().toRawUTF8());
            knob.mouseDoubleClick (mouse (knob, c, juce::ModifierKeys::leftButtonModifier, 2, c));
            CHECK (p.amountParam.getCurrentValueAsText() == "50 %", "double-click resets to %s", p.amountParam.getCurrentValueAsText().toRawUTF8());
            CHECK (! knob.hitTest (2, 2) && knob.hitTest ((int) c.x, (int) c.y), "the knob reacts inside its circle only");

            // Text entry
            ed->beginTextEntry();
            if (auto* te = ed->getTextEntry())
            {
                te->setText ("72", true);
                if (te->onReturnKey) te->onReturnKey();
            }
            pumpUi (50);
            CHECK (p.amountParam.getCurrentValueAsText() == "72 %" && ed->getTextEntry() == nullptr, "typed \"72\" + Return: Amount %s", p.amountParam.getCurrentValueAsText().toRawUTF8());

            // Icons
            ed->getListenButton().triggerClick();
            pumpUi (30);
            CHECK (p.listenParam.get() && ed->getLabelText() == "LISTEN", "the wave icon turns Listen on (label \"%s\")", ed->getLabelText().toRawUTF8());
            savePng (*ed, shot ("snaser_listen.png"), 2.0f);
            ed->getListenButton().triggerClick();
            pumpUi (30);
            ed->getBypassButton().triggerClick();
            pumpUi (30);
            CHECK (p.bypassParam.get() && ed->getLabelText() == "BYPASSED", "the power icon bypasses (label \"%s\")", ed->getLabelText().toRawUTF8());
            savePng (*ed, shot ("snaser_bypass.png"), 2.0f);
            ed->getBypassButton().triggerClick();
            pumpUi (30);
            CHECK (! p.bypassParam.get() && ! p.listenParam.get(), "both icons toggle back off");

            // Meters and the emblem with real audio
            const auto v = makeVoice (sr, -6.0);
            setPlain (p.amountParam, 72.0f);
            Sig sOnly (v.x.begin() + (long) v.seg[1].first, v.x.begin() + (long) v.seg[1].second);
            runProc (p, sOnly, 512);
            ed->updateMeters (0.03);
            const float grShown = ed->getGainReductionShown();
            CHECK (grShown > 4.0f, "during an \"s\" the emblem lights up (gain reduction %.1f dB)", grShown);
            CHECK (ed->getReadoutText (false).startsWith ("-") && ed->getReadoutText (false) != ed->getReadoutText (true),
                   "readouts: IN %s, OUT %s", ed->getReadoutText (false).toRawUTF8(), ed->getReadoutText (true).toRawUTF8());
            savePng (*ed, shot ("snaser_active.png"), 1.0f);
            savePng (*ed, shot ("snaser_active@2x.png"), 2.0f);

            // Sizes
            ed->setScale (1.5f);
            CHECK (ed->getWidth() == 450 && juce::approximatelyEqual (p.getUiScale(), 1.5f), "150 %%: %d x %d, saved x%.2f", ed->getWidth(), ed->getHeight(), p.getUiScale());
            savePng (*ed, shot ("snaser_150.png"), 1.0f);
            ed->setScale (2.0f);
            savePng (*ed, shot ("snaser_200.png"), 1.0f);
            ed->setBoundsConstrained ({ 0, 0, 700, 700 });
            CHECK (ed->getWidth() <= 600, "the host cannot make it larger than 600 x 600 (%d)", ed->getWidth());
        }
        base.reset();
        Proc q;
        q.setUiScale (1.5f);
        std::unique_ptr<juce::AudioProcessorEditor> e2 (q.createEditor());
        CHECK (e2->getWidth() == 450, "reopens at the saved size (%d x %d)", e2->getWidth(), e2->getHeight());
    }

    //--------------------------------------------------------------------------
    if (vst3File.exists())
    {
        std::printf ("\n=== 10) The built VST3, loaded like a host ===\n");
        juce::OwnedArray<juce::PluginDescription> found;
        juce::VST3PluginFormat format;
        format.findAllTypesForFile (found, vst3File.getFullPathName());
        CHECK (found.size() == 1, "one plug-in in %s", vst3File.getFileName().toRawUTF8());
        if (found.size() == 1)
        {
            const auto& desc = *found[0];
            std::printf ("  %s by %s, %s, uid %08x\n", desc.name.toRawUTF8(), desc.manufacturerName.toRawUTF8(), desc.category.toRawUTF8(), (unsigned) desc.uniqueId);
            CHECK (desc.name == "SNASER" && desc.manufacturerName == "Dript Audio", "name and maker");
            juce::AudioPluginFormatManager manager;
            manager.addFormat (new juce::VST3PluginFormat());
            juce::String error;
            auto plugin = manager.createPluginInstance (desc, sr, 512, error);
            CHECK (plugin != nullptr, "instance created %s", error.toRawUTF8());
            if (plugin != nullptr)
            {
                prepare (*plugin, sr, 512);
                juce::StringArray names;
                for (auto* q : plugin->getParameters()) names.add (q->getName (32));
                std::printf ("  parameters: %s\n", names.joinIntoString (", ").toRawUTF8());
                const auto v = makeVoice (sr, -12.0);
                const auto out = runProc (*plugin, v.x, 512);
                const auto r = measure (v, out, sr);
                CHECK (r.s < -4.5 && r.vowel < 0.05, "through the VST3 at the default: \"s\" %.2f dB, vowels %.3f dB", r.s, r.vowel);
                juce::AudioProcessorParameter* amount = nullptr;
                for (auto* q : plugin->getParameters()) if (q->getName (32) == "Amount") amount = q;
                if (amount != nullptr)
                {
                    amount->setValueNotifyingHost (0.3f);
                    juce::MemoryBlock st;
                    plugin->getStateInformation (st);
                    amount->setValueNotifyingHost (0.9f);
                    plugin->setStateInformation (st.getData(), (int) st.getSize());
                    CHECK (std::abs (amount->getValue() - 0.3f) < 1e-4f, "state round trip through the VST3 (Amount %s)", amount->getCurrentValueAsText().toRawUTF8());
                }
                CHECK (plugin->getBypassParameter() != nullptr && plugin->getBypassParameter()->getName (32) == "Bypass", "the host bypass is SNASER's Bypass");
                std::unique_ptr<juce::AudioProcessorEditor> e (plugin->createEditorIfNeeded());
                CHECK (e != nullptr && e->getWidth() == 300 && e->getHeight() == 300, "the VST3's editor opens (%d x %d)", e ? e->getWidth() : 0, e ? e->getHeight() : 0);
                e.reset();
                plugin->releaseResources();
            }
        }
    }

    std::printf ("\n%s: %d checks, %d failure%s\n", failures == 0 ? "ALL PASSED" : "FAILED", checks, failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
