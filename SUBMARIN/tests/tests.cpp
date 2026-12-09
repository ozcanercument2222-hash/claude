/*  SUBMARIN tests: engine measurements, parameters, state, presets, A/B, undo, editor screenshots.
    Usage: SUBMARIN_Tests [screenshot-dir] [--vst3 path/to/SUBMARIN.vst3]
    Everything printed is MEASURED (numbers from this run) unless it says otherwise. */

#include "DSP/Engine.h"
#include "Parameters.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Presets.h"
#include "UI/EqDisplay.h"
#include "UI/Widgets.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <chrono>
#include <cstdio>
#include <functional>
#include <random>
#include <set>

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
using namespace sbm;
using Proc = SubmarinAudioProcessor;
constexpr double kPi = 3.14159265358979323846;

Sig sine (double sr, double hz, double seconds, double amp)
{
    Sig s ((size_t) (sr * seconds));
    for (size_t i = 0; i < s.size(); ++i)
        s[i] = (float) (amp * std::sin (2.0 * kPi * hz * (double) i / sr));
    return s;
}

Sig pinkNoise (double sr, double seconds, double rmsDb, unsigned seed = 7)
{
    std::mt19937 rng (seed);
    std::normal_distribution<float> n (0.0f, 1.0f);
    Sig s ((size_t) (sr * seconds));
    float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    for (auto& v : s)
    {
        const float w = n (rng);
        b0 = 0.99886f * b0 + w * 0.0555179f; b1 = 0.99332f * b1 + w * 0.0750759f; b2 = 0.96900f * b2 + w * 0.1538520f;
        b3 = 0.86650f * b3 + w * 0.3104856f; b4 = 0.55000f * b4 + w * 0.5329522f; b5 = -0.7616f * b5 - w * 0.0168980f;
        v = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f;
        b6 = w * 0.115926f;
    }
    double sum = 0.0;
    for (auto v : s) sum += (double) v * v;
    const double g = std::pow (10.0, rmsDb / 20.0) / std::sqrt (sum / (double) s.size());
    for (auto& v : s) v = (float) (v * g);
    return s;
}

Sig multiSine (double sr, double seconds, std::initializer_list<double> freqs, double amp)
{
    Sig s ((size_t) (sr * seconds), 0.0f);
    int k = 0;
    for (double f : freqs)
    {
        const double ph = 0.7 * ++k;
        for (size_t i = 0; i < s.size(); ++i)
            s[i] += (float) (amp * std::sin (2.0 * kPi * f * (double) i / sr + ph));
    }
    return s;
}

double rmsDb (const Sig& s, size_t from, size_t to)
{
    double sum = 0.0;
    to = std::min (to, s.size());
    for (size_t i = from; i < to; ++i)
        sum += (double) s[i] * s[i];
    return 10.0 * std::log10 (std::max (1.0e-30, sum / (double) std::max<size_t> (1, to - from)));
}

/** Amplitude of the component at `hz` (projection over n samples; n should hold whole cycles). */
double toneAmp (const Sig& s, size_t from, size_t n, double hz, double sr)
{
    double re = 0.0, im = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        const double ph = 2.0 * kPi * hz * (double) i / sr;
        re += s[from + i] * std::cos (ph);
        im += s[from + i] * std::sin (ph);
    }
    return 2.0 * std::sqrt (re * re + im * im) / (double) n;
}

double db (double x) { return 20.0 * std::log10 (std::max (1.0e-30, x)); }

dsp::Settings flatSettings()
{
    dsp::Settings s;
    for (int b = 0; b < dsp::kNumBands; ++b)
        s.bands[(size_t) b] = { kBandFreq[b], 0.0f, kBandQ[b] };
    return s;
}

/** Plays `inL` (and `inR`, or the same signal) through the engine in blocks; `change` may alter the
    settings before each block (pos = first sample of the block). */
void runEngine (dsp::Engine& e, const Sig& inL, const Sig* inR, dsp::Settings s, int block, Sig& outL, Sig& outR,
                const std::function<void (size_t, dsp::Settings&)>& change = {})
{
    outL = inL;
    outR = inR != nullptr ? *inR : inL;
    for (size_t pos = 0; pos < inL.size(); pos += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, inL.size() - pos);
        if (change)
            change (pos, s);
        float* ch[2] = { outL.data() + pos, outR.data() + pos };
        e.process (ch, 2, n, s);
    }
}

juce::RangedAudioParameter& param (Proc& p, const juce::ParameterID& id)
{
    return *p.getState().getParameter (id.getParamID());
}

float real (Proc& p, const juce::ParameterID& id)
{
    auto& q = param (p, id);
    return q.convertFrom0to1 (q.getValue());
}

void setReal (Proc& p, const juce::ParameterID& id, float v)
{
    auto& q = param (p, id);
    q.setValueNotifyingHost (q.convertTo0to1 (v));
}

void pumpUi (int ms)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (ms);
}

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
    if (right != nullptr)
        right->assign (in.size(), 0.0f);
    for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, in.size() - pos);
        buf.setSize (buf.getNumChannels(), n, false, false, true);
        buf.clear();
        for (int c = 0; c < nc; ++c)
            buf.copyFrom (c, 0, in.data() + pos, n);
        if (hostBypass)
            p.processBlockBypassed (buf, midi);
        else
            p.processBlock (buf, midi);
        std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + n, out.data() + pos);
        if (right != nullptr && buf.getNumChannels() > 1)
            std::copy (buf.getReadPointer (1), buf.getReadPointer (1) + n, right->data() + pos);
    }
    return out;
}

/** RMS of (out - in delayed by lag) relative to the RMS of in, in dB, from sample `from`. */
double residualDb (const Sig& out, const Sig& in, int lag, size_t from)
{
    double e = 0.0, r = 0.0;
    for (size_t i = std::max (from, (size_t) lag); i < out.size(); ++i)
    {
        const double d = (double) out[i] - in[i - (size_t) lag];
        e += d * d;
        r += (double) in[i - (size_t) lag] * in[i - (size_t) lag];
    }
    return 10.0 * std::log10 (std::max (1.0e-30, e) / std::max (1.0e-30, r));
}

double maxDiffDelayed (const Sig& out, const Sig& in, int lag, size_t skip = 0)
{
    double m = 0.0;
    for (size_t i = std::max<size_t> (skip, (size_t) lag); i < out.size(); ++i)
        m = std::max (m, (double) std::abs (out[i] - in[i - (size_t) lag]));
    return m;
}

bool savePng (juce::Component& c, const juce::File& file, float scale)
{
    const auto image = c.createComponentSnapshot (c.getLocalBounds(), true, scale);
    file.deleteFile();
    juce::FileOutputStream out (file);
    const bool ok = out.openedOk() && juce::PNGImageFormat().writeImageToStream (image, out);
    if (ok)
        std::printf ("  wrote %s\n", file.getFullPathName().toRawUTF8());
    return ok;
}

template <typename T>
std::vector<T*> findAll (juce::Component& root)
{
    std::vector<T*> found;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
    {
        for (auto* child : c.getChildren())
        {
            if (auto* t = dynamic_cast<T*> (child))
                found.push_back (t);
            walk (*child);
        }
    };
    walk (root);
    return found;
}

juce::MouseEvent mouse (juce::Component& c, juce::Point<float> pos, juce::ModifierKeys mods, int clicks = 1, juce::Point<float> downPos = {})
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), pos, mods, juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
             &c, &c, now, downPos, now, clicks, false };
}

/** Power spectrum (Blackman-Harris) of n = 2^order samples from `from`; returns |X|^2 per bin. */
std::vector<double> powerSpectrum (const Sig& s, size_t from, int order)
{
    const int n = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> data ((size_t) n * 2, 0.0f);
    for (int i = 0; i < n; ++i)
    {
        const double t = 2.0 * kPi * i / n;
        const double w = 0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t);
        data[(size_t) i] = (float) (s[from + (size_t) i] * w);
    }
    fft.performFrequencyOnlyForwardTransform (data.data(), true);
    std::vector<double> p ((size_t) n / 2);
    for (int i = 0; i < n / 2; ++i)
        p[(size_t) i] = (double) data[(size_t) i] * data[(size_t) i];
    return p;
}

/** Energy that is not at DC, the fundamental or its in-band harmonics, relative to the fundamental (dB). */
double inharmonicDb (const Sig& s, size_t from, double f0, double sr)
{
    const int order = 15;
    const auto p = powerSpectrum (s, from, order);
    const double binHz = sr / (double) (1 << order);
    std::vector<bool> harmonic (p.size(), false);
    for (int k = 0; k * f0 < sr * 0.5; ++k)
    {
        const int c = (int) std::lround (k * f0 / binHz);
        for (int d = -6; d <= 6; ++d)
            if (c + d >= 0 && c + d < (int) p.size())
                harmonic[(size_t) (c + d)] = true;
    }
    double fund = 0.0, rest = 0.0;
    const int c1 = (int) std::lround (f0 / binHz);
    for (int d = -6; d <= 6; ++d)
        fund += p[(size_t) (c1 + d)];
    for (size_t i = 0; i < p.size(); ++i)
        if (! harmonic[i])
            rest += p[i];
    return 10.0 * std::log10 (std::max (1.0e-30, rest / fund));
}

/** Harmonics 2..10 against the fundamental (dB). */
double thdDb (const Sig& s, size_t from, size_t n, double f0, double sr)
{
    const double a1 = toneAmp (s, from, n, f0, sr);
    double h = 0.0;
    for (int k = 2; k <= 10 && k * f0 < sr * 0.5; ++k)
    {
        const double a = toneAmp (s, from, n, k * f0, sr);
        h += a * a;
    }
    return 10.0 * std::log10 (std::max (1.0e-30, h)) - db (a1);
}
}

//==============================================================================
int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;

    juce::File shotDir, vst3File;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String arg (argv[i]);
        if (arg == "--vst3" && i + 1 < argc)
            vst3File = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[++i]));
        else
            shotDir = juce::File::getCurrentWorkingDirectory().getChildFile (arg);
    }
    const double sr = 48000.0;
    const char* const typeNames[] = { "Classic", "Tape", "Tube", "Diode", "Transistor", "Fuzz", "Clip" };

    //--------------------------------------------------------------------------
    std::printf ("\n=== 1) Engine: latency, null, bypass ===\n");
    {
        dsp::Engine e;
        e.prepare (sr, 512, 2);
        std::printf ("  latency: Off %d, 2x %d, 4x %d, 8x %d samples at 48 kHz\n", e.latencySamples (0), e.latencySamples (1),
                     e.latencySamples (2), e.latencySamples (3));
        for (int os = 0; os < dsp::kNumOversampling; ++os)
        {
            auto s = flatSettings();
            s.drive = 0.0f;
            s.oversampling = os;
            Sig imp (8192, 0.0f), l, r;
            imp[2000] = 0.001f;
            e.reset();
            runEngine (e, imp, nullptr, s, 512, l, r);
            size_t peak = 0;
            for (size_t i = 1; i < l.size(); ++i)
                if (std::abs (l[i]) > std::abs (l[peak]))
                    peak = i;
            CHECK ((int) peak - 2000 == e.latencySamples (os), "oversampling %s: an impulse comes out %d samples later (reported %d)",
                   choices::oversampling[os].toRawUTF8(), (int) peak - 2000, e.latencySamples (os));

            const Sig in = pinkNoise (sr, 1.0, -14.0);
            const int lat = e.latencySamples (os);
            s.drive = 80.0f;
            s.type = dsp::Type::fuzz;
            s.bypass = true;
            e.reset();
            runEngine (e, in, nullptr, s, 300, l, r);
            const double d1 = maxDiffDelayed (l, in, lat);
            CHECK (juce::exactlyEqual (d1, 0.0), "  Bypass: the input, %d samples later, bit for bit (max error %.1e)", lat, d1);
            s.bypass = false;
            s.mix = 0.0f;
            e.reset();
            if (os == 0)
            {
                runEngine (e, in, nullptr, s, 300, l, r);
                const double d0 = maxDiffDelayed (l, in, lat);
                CHECK (juce::exactlyEqual (d0, 0.0), "  Mix 0 %%: the input, bit for bit (max error %.1e)", d0);
                continue;
            }
            // with oversampling, the Mix's dry takes the oversampling filters (as the wet does)
            const Sig low = multiSine (sr, 1.5, { 60.0, 440.0, 1500.0 }, 0.15);
            runEngine (e, low, nullptr, s, 300, l, r);
            const double res = residualDb (l, low, lat, 12000);
            const Sig high = multiSine (sr, 1.5, { 9000.0, 17000.0, 19500.0 }, 0.15);
            e.reset();
            runEngine (e, high, nullptr, s, 300, l, r);
            double worst = 0.0;
            for (double f : { 9000.0, 17000.0, 19500.0 })
                worst = std::max (worst, std::abs (db (toneAmp (l, 12000, 48000, f, sr)) - db (0.15)));
            CHECK (res < -60.0 && worst < 0.02, "  Mix 0 %%: 60 Hz .. 1.5 kHz is the input %d samples later (residual %.0f dB); 9 .. 19.5 kHz within %.3f dB",
                   lat, res, worst);
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 2) Engine: anything in, finite audio out, and back to normal right after ===\n");
    {
        dsp::Engine e, ref;
        e.prepare (sr, 512, 2);
        ref.prepare (sr, 512, 2);
        std::mt19937 rng (3);
        std::uniform_real_distribution<float> u (-4.0f, 4.0f);
        Sig in (24000);
        for (size_t i = 0; i < in.size(); ++i)
        {
            const unsigned k = rng() % 2048;
            float v = u (rng);
            if (k == 0) v = std::numeric_limits<float>::quiet_NaN();
            else if (k == 1) v = std::numeric_limits<float>::infinity();
            else if (k == 2) v = -1.0e30f;
            else if (k < 30) v = 1.0e-40f;
            else if (k < 60) v = 0.0f;
            in[i] = v;
        }
        const Sig clean = sine (sr, 220.0, 1.0, std::sqrt (2.0) * std::pow (10.0, -18.0 / 20.0));
        Sig withGarbage (in), withSilence (in.size(), 0.0f);
        withGarbage.insert (withGarbage.end(), clean.begin(), clean.end());
        withSilence.insert (withSilence.end(), clean.begin(), clean.end());
        bool finite = true;
        float peak = 0.0f;
        double worstRecovery = -300.0;
        int combos = 0;
        for (int t = 0; t < dsp::kNumTypes; ++t)
            for (int mode = 0; mode < 2; ++mode)
                for (int ms = 0; ms < 2; ++ms)
                    for (int os = 0; os < dsp::kNumOversampling; ++os)
                    {
                        auto s = flatSettings();
                        s.type = (dsp::Type) t;
                        s.harmonic = mode == 1;
                        s.midSide = ms == 1;
                        s.oversampling = os;
                        s.drive = 100.0f;
                        s.bands[2].gainDb = 12.0f;
                        s.autoGain = (t + os) % 2 == 0;
                        Sig l, r, rl, rr;
                        e.reset();
                        ref.reset();
                        runEngine (e, withGarbage, nullptr, s, 257, l, r);
                        runEngine (ref, withSilence, nullptr, s, 257, rl, rr);
                        double err = 0.0, sig = 0.0;
                        for (size_t i = 0; i < l.size(); ++i)
                        {
                            finite = finite && std::isfinite (l[i]) && std::isfinite (r[i]);
                            peak = std::max ({ peak, std::abs (l[i]), std::abs (r[i]) });
                            if (i >= l.size() - 12000)
                            {
                                err = std::max ({ err, (double) std::abs (l[i] - rl[i]), (double) std::abs (r[i] - rr[i]) });
                                sig = std::max ({ sig, (double) std::abs (rl[i]), (double) std::abs (rr[i]) });
                            }
                        }
                        worstRecovery = std::max (worstRecovery, db (err) - db (sig));
                        ++combos;
                    }
        CHECK (finite && peak < 200.0f, "%d combinations (type x mode x stereo x oversampling, drive 100 %%, +12 dB EQ) of 0.5 s of noise with NaN, "
               "inf, 1e30 and denormals: always finite (peak %.1f)", combos, (double) peak);
        CHECK (worstRecovery < -60.0, "0.75 s after the garbage stops, the output is what a fresh engine gives (difference %.0f dB or less)", worstRecovery);
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 3) Auto Gain: same loudness at the calibration level (1 kHz sine, -18 dBFS RMS) ===\n");
    {
        dsp::Engine e;
        e.prepare (sr, 512, 2);
        const Sig in = sine (sr, 1000.0, 0.6, std::sqrt (2.0) * std::pow (10.0, -18.0 / 20.0));
        for (int mode = 0; mode < 2; ++mode)
        {
            double worst = 0.0;
            for (int t = 0; t < dsp::kNumTypes; ++t)
            {
                std::printf ("    %-10s %-10s", typeNames[t], mode == 0 ? "Saturation" : "Harmonic");
                for (float drive : { 0.0f, 25.0f, 50.0f, 75.0f, 100.0f })
                {
                    auto s = flatSettings();
                    s.type = (dsp::Type) t;
                    s.harmonic = mode == 1;
                    s.drive = drive;
                    Sig l, r;
                    e.reset();
                    runEngine (e, in, nullptr, s, 512, l, r);
                    const double d = rmsDb (l, 9600, 28800) - (-18.0);
                    worst = std::max (worst, std::abs (d));
                    std::printf ("  %3.0f%%: %+5.2f dB", (double) drive, d);
                }
                std::printf ("\n");
            }
            CHECK (worst < 0.6, "%s mode: output level within %.2f dB of the input for every type and drive", mode == 0 ? "Saturation" : "Harmonic", worst);
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 4) Harmonic mode: the same harmonics at any level; Saturation: more when louder ===\n");
    {
        dsp::Engine e;
        e.prepare (sr, 512, 2);
        for (int mode = 0; mode < 2; ++mode)
        {
            std::vector<double> thd;
            for (double peakDb : { -40.0, -20.0, -6.0 })
            {
                auto s = flatSettings();
                s.harmonic = mode == 1;
                s.drive = 50.0f;
                Sig l, r;
                e.reset();
                runEngine (e, sine (sr, 1000.0, 0.5, std::pow (10.0, peakDb / 20.0)), nullptr, s, 512, l, r);
                thd.push_back (thdDb (l, 9600, 9600, 1000.0, sr));
            }
            std::printf ("    %-10s THD at -40 / -20 / -6 dBFS peak: %.1f / %.1f / %.1f dB\n", mode == 0 ? "Saturation" : "Harmonic", thd[0], thd[1], thd[2]);
            if (mode == 1)
                CHECK (std::abs (thd[2] - thd[0]) < 3.0 && std::abs (thd[1] - thd[0]) < 3.0, "Harmonic: THD spread %.1f dB over 34 dB of level",
                       std::max (std::abs (thd[2] - thd[0]), std::abs (thd[1] - thd[0])));
            else
                CHECK (thd[2] - thd[0] > 20.0, "Saturation: THD rises %.1f dB from -40 to -6 dBFS", thd[2] - thd[0]);
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 5) Oversampling against aliasing (Clip, drive 80 %%, 5 kHz sine at 48 kHz) ===\n");
    {
        dsp::Engine e;
        e.prepare (sr, 512, 2);
        std::array<double, dsp::kNumOversampling> alias {};
        for (int os = 0; os < dsp::kNumOversampling; ++os)
        {
            auto s = flatSettings();
            s.type = dsp::Type::clip;
            s.drive = 80.0f;
            s.oversampling = os;
            Sig l, r;
            e.reset();
            runEngine (e, sine (sr, 5000.0, 1.2, 0.5), nullptr, s, 512, l, r);
            alias[(size_t) os] = inharmonicDb (l, 12000, 5000.0, sr);
        }
        std::printf ("    energy off the harmonic series, relative to the fundamental: Off %.1f, 2x %.1f, 4x %.1f, 8x %.1f dB\n",
                     alias[0], alias[1], alias[2], alias[3]);
        CHECK (alias[2] < alias[0] - 15.0 && alias[3] <= alias[2] + 1.0, "4x removes %.1f dB of aliasing compared with Off", alias[0] - alias[2]);
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 6) EQ: the applied response is the drawn response ===\n");
    {
        dsp::Engine e;
        e.prepare (sr, 512, 2);
        for (int place = 0; place < 2; ++place)
        {
            auto s = flatSettings();
            s.drive = 0.0f;
            s.eqPlace = (dsp::EqPlace) place;
            s.mix = place == 1 ? 50.0f : 100.0f;
            s.bands[0] = { 100.0f, -4.0f, 0.71f };
            s.bands[2] = { 1000.0f, 6.0f, 1.0f };
            s.bands[4] = { 10000.0f, 3.0f, 0.71f };
            double worst = 0.0;
            for (double f : { 50.0, 100.0, 300.0, 1000.0, 3000.0, 10000.0, 16000.0 })
            {
                double expected = 0.0;
                for (int b = 0; b < dsp::kNumBands; ++b)
                    expected += dsp::Biquad::design (dsp::bandShape (b), s.bands[(size_t) b].freq, s.bands[(size_t) b].gainDb, s.bands[(size_t) b].q, sr)
                                    .magnitudeDb (f, sr);
                Sig l, r;
                e.reset();
                runEngine (e, sine (sr, f, 0.5, 0.001), nullptr, s, 512, l, r);
                const size_t n = (size_t) (std::floor (0.2 * f) * sr / f);
                const double got = db (toneAmp (l, 12000, n, f, sr)) - db (0.001);
                worst = std::max (worst, std::abs (got - expected));
                std::printf ("    %-24s %6.0f Hz: curve %+6.2f dB, measured %+6.2f dB\n", place == 0 ? "Pre, Mix 100 %" : "Post, Mix 50 %", f, expected, got);
            }
            CHECK (worst < 0.25, "%s: measured gain within %.3f dB of the curve at 50 Hz .. 16 kHz", place == 0 ? "Pre EQ (Mix 100 %)" : "Post EQ (Mix 50 %)", worst);
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 7) M/S, and changes without clicks ===\n");
    {
        dsp::Engine e;
        e.prepare (sr, 512, 2);
        auto s = flatSettings();
        s.midSide = true;
        s.type = dsp::Type::fuzz;
        s.drive = 60.0f;
        const Sig in = pinkNoise (sr, 0.5, -16.0);
        Sig l, r;
        runEngine (e, in, nullptr, s, 512, l, r);
        double d = 0.0;
        for (size_t i = 0; i < l.size(); ++i)
            d = std::max (d, (double) std::abs (l[i] - r[i]));
        CHECK (d < 1.0e-6, "M/S with a mono-compatible input (L = R): the output stays L = R (max difference %.1e)", d);

        // every Type / Mode / Stereo change, 0.25 s apart, on a 100 Hz sine
        const Sig tone = sine (sr, 100.0, 9.0, 0.35);
        const size_t seg = (size_t) (0.25 * sr);
        std::vector<dsp::Settings> plan;
        for (int t = 0; t < dsp::kNumTypes; ++t)
            for (int m = 0; m < 2; ++m)
                for (int ms = 0; ms < 2; ++ms)
                {
                    auto x = flatSettings();
                    x.type = (dsp::Type) t;
                    x.harmonic = m == 1;
                    x.midSide = ms == 1;
                    x.drive = 55.0f;
                    plan.push_back (x);
                }
        e.reset();
        Sig left (tone), right (tone);
        for (size_t pos = 0; pos < tone.size(); pos += 256)
        {
            const size_t k = std::min (plan.size() - 1, pos / seg);
            float* ch[2] = { left.data() + pos, right.data() + pos };
            e.process (ch, 2, (int) std::min<size_t> (256, tone.size() - pos), plan[k]);
        }
        const int lat = e.latencySamples (2);
        double worstRatio = 0.0;
        for (size_t k = 1; k < plan.size() && (k + 1) * seg + (size_t) lat < left.size(); ++k)
        {
            const auto maxStep = [&] (size_t a, size_t b)
            {
                double m = 0.0;
                for (size_t i = a + 1; i < b; ++i)
                    m = std::max (m, (double) std::abs (left[i] - left[i - 1]));
                return m;
            };
            const size_t change = k * seg + (size_t) lat;
            const double before = maxStep (change - seg / 2, change), after = maxStep (change + (size_t) (0.06 * sr), change + seg - 10);
            const double during = maxStep (change, change + (size_t) (0.06 * sr));
            worstRatio = std::max (worstRatio, during / std::max (before, after));
        }
        CHECK (worstRatio < 1.25, "%d changes of Type / Mode / Stereo while playing: the steepest step during a change is %.2f x the steadier "
               "settings' own (no click)", (int) plan.size() - 1, worstRatio);

        // Mix leaves 100 % while playing (the dry's filters start then): no click, at every oversampling
        {
            double worst = 0.0;
            for (int os = 1; os < dsp::kNumOversampling; ++os)
            {
                auto m = flatSettings();
                m.drive = 70.0f;
                m.type = dsp::Type::clip;
                m.oversampling = os;
                Sig ml, mr;
                e.reset();
                const Sig t100 = sine (sr, 100.0, 1.0, 0.4);
                runEngine (e, t100, nullptr, m, 256, ml, mr, [&] (size_t pos, dsp::Settings& st) { st.mix = pos < 24000 ? 100.0f : 30.0f; });
                const auto maxStep = [&] (size_t a, size_t b)
                {
                    double v = 0.0;
                    for (size_t i = a + 1; i < b; ++i)
                        v = std::max (v, (double) std::abs (ml[i] - ml[i - 1]));
                    return v;
                };
                const size_t c = 24000 + (size_t) e.latencySamples (os);
                const double steady = std::max (maxStep (c - 12000, c - 10), maxStep (c + 4800, c + 16000));
                worst = std::max (worst, maxStep (c - 10, c + 4800) / steady);
            }
            CHECK (worst < 1.05, "Mix 100 -> 30 %% while playing (Clip, drive 70 %%, 2x / 4x / 8x): the steepest step is %.2f x the steady sound's (no click)", worst);
        }

        // Oversampling changes while playing: fades, finite, the latency follows
        auto o = flatSettings();
        o.drive = 50.0f;
        Sig ol, orr;
        e.reset();
        bool fine = true;
        runEngine (e, pinkNoise (sr, 2.0, -14.0), nullptr, o, 480, ol, orr, [&] (size_t pos, dsp::Settings& st)
        {
            st.oversampling = (int) ((pos / 24000) % 4);
        });
        for (auto v : ol)
            fine = fine && std::isfinite (v) && std::abs (v) < 4.0f;
        CHECK (fine && e.activeOversampling() == 3, "oversampling switched 4 times while playing: finite, ends at 8x");
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 8) CPU (one core, stereo, 48 kHz, drive 60 %%, EQ on) ===\n");
    {
        dsp::Engine e;
        e.prepare (sr, 512, 2);
        const Sig in = pinkNoise (sr, 10.0, -16.0);
        for (int os = 0; os < dsp::kNumOversampling; ++os)
            for (int mode = 0; mode < 2; ++mode)
            {
                auto s = flatSettings();
                s.oversampling = os;
                s.harmonic = mode == 1;
                s.drive = 60.0f;
                s.bands[2].gainDb = 4.0f;
                s.type = dsp::Type::tape;
                Sig l, r;
                e.reset();
                const auto t0 = std::chrono::steady_clock::now();
                runEngine (e, in, nullptr, s, 512, l, r);
                const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
                std::printf ("    %s, %s: %.2f %%\n", choices::oversampling[os].toRawUTF8(), mode == 0 ? "Saturation" : "Harmonic", 100.0 * sec / 10.0);
            }
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 9) Parameters ===\n");
    {
        Proc p;
        const auto& params = p.getParameters();
        juce::StringArray expectedIds { "drive", "mix", "output", "type", "mode", "stereo", "eqPlace" };
        for (int b = 1; b <= 5; ++b)
            expectedIds.addArray ({ "eq" + juce::String (b) + "Freq", "eq" + juce::String (b) + "Gain", "eq" + juce::String (b) + "Q" });
        expectedIds.addArray ({ "oversampling", "autoGain", "bypass" });
        bool order = params.size() == expectedIds.size();
        std::set<juce::String> names;
        for (int i = 0; order && i < params.size(); ++i)
        {
            auto* rp = dynamic_cast<juce::RangedAudioParameter*> (params[i]);
            order = rp != nullptr && rp->getParameterID() == expectedIds[i] && rp->getVersionHint() == 1;
            names.insert (params[i]->getName (64));
        }
        CHECK (order && (int) names.size() == params.size(), "%d parameters, ids and host order as designed, names unique", params.size());
        CHECK (! param (p, ids::oversampling).isAutomatable() && param (p, ids::drive).isAutomatable() && param (p, ids::bandGain (2)).isAutomatable(),
               "Oversampling is not automatable (it changes the latency); the sound parameters are");

        struct Expect { juce::ParameterID id; const char* text; };
        const Expect ex[] = { { ids::drive, "25.0 %" }, { ids::mix, "100 %" }, { ids::output, "0.0 dB" }, { ids::type, "Classic" },
                              { ids::mode, "Saturation" }, { ids::stereo, "Stereo" }, { ids::eqPlace, "Pre" }, { ids::oversampling, "4x" },
                              { ids::autoGain, "On" }, { ids::bypass, "Off" }, { ids::bandFreq (0), "50 Hz" }, { ids::bandFreq (2), "1.00 kHz" },
                              { ids::bandFreq (4), "12.0 kHz" }, { ids::bandGain (1), "0.0 dB" }, { ids::bandQ (1), "0.90" } };
        bool texts = true;
        for (const auto& e : ex)
        {
            const auto t = param (p, e.id).getCurrentValueAsText();
            if (t != e.text)
            {
                texts = false;
                std::printf ("    %s: \"%s\" (expected \"%s\")\n", e.id.getParamID().toRawUTF8(), t.toRawUTF8(), e.text);
            }
        }
        CHECK (texts, "defaults and their texts (Drive 25.0 %%, Mix 100 %%, Output 0.0 dB, Classic, Saturation, Stereo, Pre, 4x, ...)");
        CHECK (std::abs (param (p, ids::bandFreq (0)).getValueForText ("1.2k") - param (p, ids::bandFreq (0)).convertTo0to1 (1200.0f)) < 1e-4f
                   && std::abs (param (p, ids::output).convertFrom0to1 (param (p, ids::output).getValueForText ("-3 dB")) + 3.0f) < 1e-3f,
               "typed values: \"1.2k\" = 1200 Hz, \"-3 dB\" = -3 dB");

        juce::AudioProcessor::BusesLayout bad;
        bad.inputBuses.add (juce::AudioChannelSet::stereo());
        bad.outputBuses.add (juce::AudioChannelSet::mono());
        CHECK (prepare (p, sr, 512, juce::AudioChannelSet::mono()) && prepare (p, sr, 512, juce::AudioChannelSet::stereo()) && ! p.checkBusesLayoutSupported (bad),
               "mono and stereo accepted; stereo in to mono out refused");
        CHECK (p.getLatencySamples() == p.latencyFor (2), "the host is told the 4x latency: %d samples", p.getLatencySamples());
        setReal (p, ids::oversampling, 0.0f);
        pumpUi (100);
        const int l0 = p.getLatencySamples();
        setReal (p, ids::oversampling, 3.0f);
        pumpUi (100);
        CHECK (l0 == 0 && p.getLatencySamples() == p.latencyFor (3), "Oversampling Off / 8x: the host is told %d / %d samples", l0, p.getLatencySamples());
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 10) Processor: null, host bypass, state ===\n");
    {
        Proc p;
        prepare (p, sr, 512);
        setReal (p, ids::mix, 0.0f);
        setReal (p, ids::drive, 90.0f);
        const Sig low = multiSine (sr, 1.5, { 60.0, 440.0, 1500.0 }, 0.15);
        const int lag = p.getLatencySamples();
        const double res = residualDb (runProc (p, low, 512), low, lag, 12000);
        CHECK (res < -60.0, "Mix 0 %% (4x): 60 Hz .. 1.5 kHz come out %d samples later, as reported (residual %.0f dB)", lag, res);
        setReal (p, ids::mix, 100.0f);
        p.releaseResources();
        prepare (p, sr, 512);
        const Sig in = pinkNoise (sr, 1.0, -14.0);
        runProc (p, in, 512, true);
        const double d1 = maxDiffDelayed (runProc (p, in, 512, true), in, lag);
        CHECK (juce::exactlyEqual (d1, 0.0), "the host's bypass: the input, %d samples later, bit for bit (%.1e)", lag, d1);

        Proc a;
        setReal (a, ids::drive, 61.5f);
        setReal (a, ids::type, 4.0f);
        setReal (a, ids::mode, 1.0f);
        setReal (a, ids::stereo, 1.0f);
        setReal (a, ids::bandGain (3), -5.5f);
        setReal (a, ids::bandFreq (3), 3300.0f);
        setReal (a, ids::oversampling, 1.0f);
        a.getSounds().toggleAB();
        setReal (a, ids::drive, 12.0f);
        a.setUiScale (1.5f);
        a.setAnalyzerOn (false);
        juce::MemoryBlock mb;
        a.getStateInformation (mb);
        Proc b;
        b.setStateInformation (mb.getData(), (int) mb.getSize());
        bool same = true;
        for (auto* prm : a.getParameters())
        {
            auto* ra = dynamic_cast<juce::RangedAudioParameter*> (prm);
            auto* rb = dynamic_cast<juce::RangedAudioParameter*> (b.getState().getParameter (ra->getParameterID()));
            same = same && rb != nullptr && std::abs (ra->getValue() - rb->getValue()) < 1e-6f;
        }
        CHECK (same && b.getSounds().activeSlot() == 1 && std::abs (b.getUiScale() - 1.5f) < 1e-4f && ! b.isAnalyzerOn(),
               "state round trip: every parameter, A/B slot (B), size 150 %%, analyzer off");
        b.getSounds().toggleAB();
        CHECK (std::abs (real (b, ids::drive) - 61.5f) < 0.05f, "after loading, A still holds Drive 61.5 %% (now %.1f %%)", (double) real (b, ids::drive));

        Proc c;
        juce::MemoryBlock bad;
        if (auto xml = juce::parseXML ("<SUBMARIN uiScale=\"nan\"><PARAM id=\"drive\" value=\"nan\"/><PARAM id=\"drive\" value=\"80\"/>"
                                       "<PARAM id=\"mix\" value=\"1e9\"/><PARAM id=\"output\" value=\"abc\"/><Junk/><Sounds preset=\"\" abActive=\"7\"/></SUBMARIN>"))
            juce::AudioProcessor::copyXmlToBinary (*xml, bad);
        c.setStateInformation (bad.getData(), (int) bad.getSize());
        CHECK (std::abs (real (c, ids::drive) - 25.0f) < 1e-3f && std::abs (real (c, ids::mix) - 100.0f) < 1e-3f && std::abs (real (c, ids::output)) < 1e-3f
                   && c.getSounds().activeSlot() == 1 && c.getSounds().presetName() == "Default Preset",
               "a damaged state: NaN and text take the default, the first of a repeated id wins, out of range is clamped");
        c.setStateInformation ("garbage", 7);
        CHECK (std::abs (real (c, ids::drive) - 25.0f) < 1e-3f, "garbage state ignored");
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 11) Presets, A/B, undo ===\n");
    {
        Proc p;
        auto& s = p.getSounds();
        const auto list = s.presets();
        int factory = 0;
        for (const auto& e : list)
            factory += e.factory ? 1 : 0;
        CHECK (factory == (int) factoryPresets().size() && factory >= 10 && s.presetName() == "Default Preset" && ! s.isModified(),
               "%d factory presets; a new instance is \"Default Preset\", unmodified", factory);
        bool allLoad = true;
        for (const auto& e : list)
            if (e.factory)
            {
                allLoad = allLoad && s.load (e) && s.presetName() == e.name && ! s.isModified();
                const auto& want = std::find_if (factoryPresets().begin(), factoryPresets().end(), [&] (const FactoryPreset& f) { return f.name == e.name; })->sound;
                for (const auto& [id, v] : want.values)
                {
                    auto* prm = p.getState().getParameter (id);
                    allLoad = allLoad && std::abs (prm->convertFrom0to1 (prm->getValue()) - v) < 0.02f * std::max (1.0f, std::abs (v));
                }
            }
        CHECK (allLoad, "every factory preset loads exactly what it stores");
        const int osBefore = (int) real (p, ids::oversampling);
        s.step (1);
        const auto afterStep = s.presetName();
        s.step (-1);
        CHECK (afterStep == list[0].name && s.presetName() == list.back().name && (int) real (p, ids::oversampling) == osBefore,
               "next / previous wrap around (%s -> %s); Oversampling untouched by presets", afterStep.toRawUTF8(), s.presetName().toRawUTF8());

        s.load (list[1]);
        const float d0 = real (p, ids::drive);
        s.checkpoint();
        setReal (p, ids::drive, 77.0f);
        CHECK (s.isModified(), "a change marks the preset modified");
        s.checkpoint();
        setReal (p, ids::type, 5.0f);
        s.undo();
        const bool u1 = std::abs (real (p, ids::type) - 0.0f) < 0.5f && std::abs (real (p, ids::drive) - 77.0f) < 0.05f;
        s.undo();
        const bool u2 = std::abs (real (p, ids::drive) - d0) < 0.05f && ! s.isModified();
        s.redo();
        const bool r1 = std::abs (real (p, ids::drive) - 77.0f) < 0.05f;
        CHECK (u1 && u2 && r1, "undo, undo, redo walk back and forth through the steps");
        s.undo();
        s.undo();
        CHECK (s.presetName() == list.back().name, "undoing the preset load brings back the preset before it (%s)", s.presetName().toRawUTF8());

        s.load (list[0]);
        setReal (p, ids::drive, 10.0f);
        s.toggleAB();                         // A = 10 %, B starts as a copy
        setReal (p, ids::drive, 90.0f);       // B = 90 %
        s.toggleAB();
        const float inA = real (p, ids::drive);
        s.toggleAB();
        const float inB = real (p, ids::drive);
        s.copyToOther();                      // B -> A
        s.toggleAB();
        CHECK (std::abs (inA - 10.0f) < 0.05f && std::abs (inB - 90.0f) < 0.05f && std::abs (real (p, ids::drive) - 90.0f) < 0.05f && s.activeSlot() == 0,
               "A/B: A %.0f %%, B %.0f %%; Copy B to A, then A plays %.0f %%", (double) inA, (double) inB, (double) real (p, ids::drive));

        setReal (p, ids::drive, 33.3f);
        CHECK (s.saveUserPreset ("Test Preset") && SoundManager::userFolder().getChildFile ("Test Preset.sbmpreset").existsAsFile(),
               "Save Preset As: %s", SoundManager::userFolder().getChildFile ("Test Preset.sbmpreset").getFullPathName().toRawUTF8());
        setReal (p, ids::drive, 70.0f);
        bool found = false;
        for (const auto& e : s.presets())
            if (! e.factory && e.name == "Test Preset")
                found = s.load (e);
        CHECK (found && std::abs (real (p, ids::drive) - 33.3f) < 0.05f && s.presetName() == "Test Preset", "the user preset is listed and loads back");
        SoundManager::userFolder().getChildFile ("Test Preset.sbmpreset").deleteFile();
        CHECK (! s.saveUserPreset ("   ") && ! s.saveUserPreset ("."), "an empty or unusable name is refused");
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 12) Editor ===\n");
    {
        Proc p;
        prepare (p, sr, 512);
        std::unique_ptr<juce::AudioProcessorEditor> base (p.createEditor());
        auto* ed = dynamic_cast<SubmarinAudioProcessorEditor*> (base.get());
        CHECK (ed != nullptr && ed->getWidth() == 960 && ed->getHeight() == 540, "the editor opens at 960 x 540 (%d x %d)", base->getWidth(), base->getHeight());
        if (ed != nullptr)
        {
            ed->setVisible (true);
            auto& sounds = p.getSounds();

            // knobs drag, segmented, selector, EQ node: one undo step each
            auto knobs = findAll<ui::Knob> (*ed);
            CHECK (knobs.size() == 3, "three knobs (Drive, Mix, Output)");
            if (knobs.size() == 3)
            {
                auto& k = *knobs[0];
                const float before = real (p, ids::drive);
                const juce::ModifierKeys left (juce::ModifierKeys::leftButtonModifier);
                k.mouseDown (mouse (k, { 75.0f, 60.0f }, left));
                k.mouseDrag (mouse (k, { 75.0f, 30.0f }, left));
                k.mouseUp (mouse (k, { 75.0f, 30.0f }, juce::ModifierKeys()));
                const float after = real (p, ids::drive);
                sounds.undo();
                CHECK (after > before + 5.0f && std::abs (real (p, ids::drive) - before) < 0.05f, "drag Drive up 30 px: %.1f -> %.1f %%; undo: %.1f %%",
                       (double) before, (double) after, (double) real (p, ids::drive));
            }
            auto segs = findAll<ui::Segmented> (*ed);
            if (segs.size() == 2)
            {
                auto& st = *segs[0];                 // stereo first in the z-order? find by title
                for (auto* sgm : segs)
                    if (sgm->getTitle() == "Stereo Mode")
                    {
                        sgm->mouseDown (mouse (*sgm, { 20.0f, 15.0f }, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier)));
                        CHECK (real (p, ids::stereo) > 0.5f, "click M/S: Stereo Mode = %s", param (p, ids::stereo).getCurrentValueAsText().toRawUTF8());
                    }
                juce::ignoreUnused (st);
            }
            auto sel = findAll<ui::Selector> (*ed);
            if (sel.size() == 1)
            {
                sel[0]->mouseDown (mouse (*sel[0], { 150.0f, 14.0f }, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier)));
                const auto t1 = param (p, ids::type).getCurrentValueAsText();
                sel[0]->mouseDown (mouse (*sel[0], { 10.0f, 14.0f }, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier)));
                sel[0]->mouseDown (mouse (*sel[0], { 10.0f, 14.0f }, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier)));
                CHECK (t1 == "Tape" && param (p, ids::type).getCurrentValueAsText() == "Clip", "type arrows: next = %s, previous twice = %s",
                       t1.toRawUTF8(), param (p, ids::type).getCurrentValueAsText().toRawUTF8());
            }
            auto disp = findAll<ui::EqDisplay> (*ed);
            if (disp.size() == 1)
            {
                auto& d = *disp[0];
                const juce::ModifierKeys left (juce::ModifierKeys::leftButtonModifier);
                const juce::Point<float> node (ui::EqDisplay::xForFreq (1000.0f), ui::EqDisplay::yForDb (0.0f));
                d.mouseDown (mouse (d, node, left));
                d.mouseDrag (mouse (d, node + juce::Point<float> (60.0f, -31.0f), left, 1, node));
                d.mouseUp (mouse (d, node + juce::Point<float> (60.0f, -31.0f), juce::ModifierKeys()));
                const float f = real (p, ids::bandFreq (2)), g = real (p, ids::bandGain (2));
                CHECK (f > 1300.0f && f < 1800.0f && std::abs (g - 5.0f) < 0.2f, "drag the 1 kHz node right and up: %.0f Hz, %+.1f dB", (double) f, (double) g);
                d.mouseDoubleClick (mouse (d, juce::Point<float> (ui::EqDisplay::xForFreq (f), ui::EqDisplay::yForDb (g)), left, 2));
                CHECK (std::abs (real (p, ids::bandGain (2))) < 0.01f && std::abs (real (p, ids::bandFreq (2)) - 1000.0f) < 1.0f, "double-click the node: band reset");
                sounds.undo();
                CHECK (std::abs (real (p, ids::bandGain (2)) - g) < 0.05f, "undo: the band is back (%+.1f dB)", (double) real (p, ids::bandGain (2)));
            }

            // screenshots: default, a preset with the analyzer showing music-like noise, sizes
            if (shotDir != juce::File())
            {
                shotDir.createDirectory();
                sounds.resetToDefault();
                setReal (p, ids::oversampling, 2.0f);
                ed->refreshNow();
                runProc (p, pinkNoise (sr, 0.4, -16.0), 512);
                ed->refreshNow();
                CHECK (savePng (*ed, shotDir.getChildFile ("submarin_default.png"), 2.0f), "screenshot: default");

                for (const auto& e : sounds.presets())
                    if (e.name == "Blue Glow")
                        sounds.load (e);
                Sig music = pinkNoise (sr, 1.0, -15.0, 11);
                const Sig bass = sine (sr, 110.0, 1.0, 0.12);
                for (size_t i = 0; i < music.size(); ++i)
                    music[i] += bass[i];
                for (int i = 0; i < 4; ++i)
                {
                    runProc (p, music, 512);
                    ed->refreshNow();
                }
                CHECK (savePng (*ed, shotDir.getChildFile ("submarin_blue_glow.png"), 2.0f), "screenshot: Blue Glow, analyzer running");

                if (disp.size() == 1)
                {
                    auto& d = *disp[0];
                    d.mouseMove (mouse (d, { ui::EqDisplay::xForFreq (real (p, ids::bandFreq (2))), ui::EqDisplay::yForDb (real (p, ids::bandGain (2))) },
                                        juce::ModifierKeys()));
                    CHECK (savePng (*ed, shotDir.getChildFile ("submarin_node_hover.png"), 2.0f), "screenshot: a node's values on hover");
                    d.mouseExit (mouse (d, { 0.0f, 0.0f }, juce::ModifierKeys()));
                }
                setReal (p, ids::mode, 1.0f);
                setReal (p, ids::type, 2.0f);
                setReal (p, ids::eqPlace, 2.0f);
                setReal (p, ids::autoGain, 0.0f);
                sounds.toggleAB();
                p.setAnalyzerOn (false);
                ed->refreshNow();
                CHECK (savePng (*ed, shotDir.getChildFile ("submarin_states.png"), 2.0f), "screenshot: Harmonic, Tube, EQ off, Auto Gain off, B, analyzer off");
                ed->setUiScale (0.75f);
                ed->refreshNow();
                CHECK (ed->getWidth() == 720 && savePng (*ed, shotDir.getChildFile ("submarin_75.png"), 1.0f), "75 %%: %d x %d", ed->getWidth(), ed->getHeight());
                ed->setUiScale (2.0f);
                ed->refreshNow();
                CHECK (ed->getWidth() == 1920 && savePng (*ed, shotDir.getChildFile ("submarin_200.png"), 1.0f), "200 %%: %d x %d", ed->getWidth(), ed->getHeight());
            }
        }
        base.reset();
    }

    //--------------------------------------------------------------------------
    if (vst3File != juce::File())
    {
        std::printf ("\n=== 13) Built VST3, loaded like a host ===\n");
        juce::VST3PluginFormat format;
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile (found, vst3File.getFullPathName());
        CHECK (found.size() == 1, "scan: %d plug-in(s) in %s", found.size(), vst3File.getFileName().toRawUTF8());
        if (found.size() == 1)
        {
            const auto& desc = *found[0];
            CHECK (desc.name == "SUBMARIN" && desc.manufacturerName == "Dript Audio" && desc.version == SBM_VERSION_STRING && ! desc.isInstrument
                       && desc.category.contains ("Distortion"),
                   "identity: %s %s by %s, effect, category %s", desc.name.toRawUTF8(), desc.version.toRawUTF8(), desc.manufacturerName.toRawUTF8(),
                   desc.category.toRawUTF8());
            juce::AudioPluginFormatManager manager;
            manager.addFormat (new juce::VST3PluginFormat());
            for (int channels : { 2, 1 })
            {
                juce::String error;
                auto plugin = manager.createPluginInstance (desc, sr, 512, error);
                CHECK (plugin != nullptr, "%s instance created %s", channels == 2 ? "stereo" : "mono", error.toRawUTF8());
                if (plugin == nullptr)
                    continue;
                CHECK (prepare (*plugin, sr, 512, channels == 2 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::mono()),
                       "%s layout accepted", channels == 2 ? "stereo" : "mono");
                juce::AudioProcessorParameter* mixP = nullptr;
                for (auto* prm : plugin->getParameters())
                    if (prm->getName (64) == "Mix")
                        mixP = prm;
                if (mixP == nullptr)
                {
                    CHECK (false, "Mix not found in the VST3");
                    continue;
                }
                mixP->setValueNotifyingHost (0.0f);
                const Sig low = multiSine (sr, 1.5, { 60.0, 440.0, 1500.0 }, 0.15);
                const int lag = plugin->getLatencySamples();
                const double res = residualDb (runProc (*plugin, low, 512), low, lag, 12000);
                CHECK (res < -60.0, "Mix 0 %%: the input %d samples later, as reported (residual %.0f dB)", lag, res);
                if (channels == 2)
                {
                    mixP->setValueNotifyingHost (0.3f);
                    juce::MemoryBlock st;
                    plugin->getStateInformation (st);
                    mixP->setValueNotifyingHost (0.9f);
                    plugin->setStateInformation (st.getData(), (int) st.getSize());
                    CHECK (std::abs (mixP->getValue() - 0.3f) < 1e-4f, "state round trip through the VST3 (Mix %s)", mixP->getCurrentValueAsText().toRawUTF8());
                    CHECK (plugin->getBypassParameter() != nullptr && plugin->getBypassParameter()->getName (64) == "Bypass", "the host bypass is SUBMARIN's Bypass");
                    std::unique_ptr<juce::AudioProcessorEditor> e (plugin->createEditorIfNeeded());
                    CHECK (e != nullptr && e->getWidth() == 960 && e->getHeight() == 540, "the VST3's editor opens (%d x %d)", e ? e->getWidth() : 0, e ? e->getHeight() : 0);
                    e.reset();
                }
                plugin->releaseResources();
            }
        }
    }

    std::printf ("\n%s: %d checks, %d failure%s\n", failures == 0 ? "ALL PASSED" : "FAILED", checks, failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
