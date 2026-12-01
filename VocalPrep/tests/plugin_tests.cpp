//==============================================================================
//  Vocal Prep - plug-in tests (evidence: MEASURED). Not part of the plug-in.
//
//    VocalPrep_Tests [screenshot_folder] [--vst3 "<path>/Vocal Prep.vst3"]
//
//  Linux without a display:  xvfb-run -a VocalPrep_Tests shots --vst3 "build/.../Vocal Prep.vst3"
//  Exit code 0 = every check passed. The cleaning itself is measured by VocalPrep_EngineTests; this
//  program checks what the plug-in adds around it: parameters, buses (the sidechain), latency
//  reporting, bypass, vocal staging, state, the editor, and the built VST3 as a host loads it.
//==============================================================================
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "Parameters/ParameterIDs.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "UI/Controls.h"
#include "test_signals.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <random>
#include <set>
#include <thread>
#include <vector>

namespace
{
int failures = 0;
int checks = 0;

#define CHECK(cond, ...) do { const bool ok_ = (cond); ++checks; std::printf ("  [%s] ", ok_ ? " OK " : "FAIL"); \
                              std::printf (__VA_ARGS__); std::printf ("\n"); if (! ok_) ++failures; } while (0)

using Proc = VocalPrepAudioProcessor;
using Sig = vp::test::Sig;
using Set = juce::AudioChannelSet;
namespace ids = vp::ids;

const juce::ParameterID* const kAll[] = { &ids::denoise, &ids::dereverb, &ids::debreath, &ids::debleed, &ids::sidechain,
                                          &ids::zeroLatency, &ids::staging, &ids::stagingTarget, &ids::bypass };
constexpr int kNumParams = (int) (sizeof (kAll) / sizeof (kAll[0]));

juce::RangedAudioParameter& param (Proc& p, const juce::ParameterID& id) { return *p.getState().getParameter (id.getParamID()); }
juce::String text (Proc& p, const juce::ParameterID& id) { return param (p, id).getCurrentValueAsText(); }
float real (Proc& p, const juce::ParameterID& id) { auto& prm = param (p, id); return prm.convertFrom0to1 (prm.getValue()); }

void setReal (Proc& p, const juce::ParameterID& id, float v)
{
    auto& prm = param (p, id);
    prm.setValueNotifyingHost (prm.convertTo0to1 (v));
}

void setDefaults (Proc& p)
{
    for (auto* id : kAll)
        param (p, *id).setValueNotifyingHost (param (p, *id).getDefaultValue());
}

std::vector<float> values (Proc& p)
{
    std::vector<float> v;
    for (auto* id : kAll)
        v.push_back (real (p, *id));
    return v;
}

juce::MemoryBlock saveState (juce::AudioProcessor& p)
{
    juce::MemoryBlock mb;
    p.getStateInformation (mb);
    return mb;
}

void loadXml (Proc& p, const juce::String& xmlText)
{
    juce::MemoryBlock mb;
    if (auto xml = juce::parseXML (xmlText))
        juce::AudioProcessor::copyXmlToBinary (*xml, mb);
    p.setStateInformation (mb.getData(), (int) mb.getSize());
}

void pumpUi (int ms)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (ms);
}

/** Main bus `main` (in = out) and the sidechain `sc` (Set::disabled(): none), then prepared, the way a
    host does it. Returns whether the layout was accepted. */
bool prepare (juce::AudioProcessor& p, double sr, int block, Set main = Set::stereo(), Set sc = Set::stereo())
{
    juce::AudioProcessor::BusesLayout l;
    l.inputBuses.add (main);
    l.inputBuses.add (sc);
    l.outputBuses.add (main);
    const bool ok = p.setBusesLayout (l);
    p.setRateAndBufferSizeDetails (sr, block);
    p.prepareToPlay (sr, block);
    return ok;
}

/** Plays mono material through `p` in blocks of `block`: `in` on every main input channel, `sc` (if
    given) on every sidechain channel. Returns main output channel 0; channel 1 goes to `right`. */
Sig run (juce::AudioProcessor& p, const Sig& in, const Sig* sc, int block, Sig* right = nullptr, bool hostBypass = false)
{
    const int mainCh = p.getMainBusNumInputChannels();
    const int scCh = p.getBusCount (true) > 1 ? p.getChannelCountOfBus (true, 1) : 0;
    const int scFirst = scCh > 0 ? p.getChannelIndexInProcessBlockBuffer (true, 1, 0) : 0;
    const int total = std::max (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
    juce::AudioBuffer<float> buf (total, block);
    juce::MidiBuffer midi;
    Sig out (in.size());
    if (right != nullptr)
        right->assign (in.size(), 0.0f);
    for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, in.size() - pos);
        buf.setSize (total, n, false, false, true);
        buf.clear();
        for (int c = 0; c < mainCh; ++c)
            buf.copyFrom (c, 0, in.data() + pos, n);
        if (sc != nullptr)
            for (int c = 0; c < scCh; ++c)
                buf.copyFrom (scFirst + c, 0, sc->data() + pos, n);
        if (hostBypass)
            p.processBlockBypassed (buf, midi);
        else
            p.processBlock (buf, midi);
        std::memcpy (out.data() + pos, buf.getReadPointer (0), sizeof (float) * (size_t) n);
        if (right != nullptr && p.getMainBusNumOutputChannels() > 1)
            std::memcpy (right->data() + pos, buf.getReadPointer (1), sizeof (float) * (size_t) n);
    }
    return out;
}

Sig slice (const Sig& s, double sr, double fromSeconds, double toSeconds)
{
    const auto a = std::min (s.size(), (size_t) (fromSeconds * sr)), b = std::min (s.size(), (size_t) (toSeconds * sr));
    return Sig (s.begin() + (long) a, s.begin() + (long) b);
}

/** Largest |out[i] - in[i - lag]| from sample `from` on. */
double maxDiff (const Sig& out, const Sig& in, int lag, size_t from)
{
    double m = 0.0;
    for (size_t i = std::max (from, (size_t) lag); i < out.size(); ++i)
        m = std::max (m, (double) std::abs (out[i] - in[i - (size_t) lag]));
    return m;
}

/** What a vocal mic recorded: the voice (phrases of 1.6 s sung, 0.6 s gap; `voiceDb` RMS while
    singing) and optionally a noise floor, a small room, breaths in the gaps and the beat leaking from
    the headphones (bleed); plus the beat itself, as the DAW sends it to the sidechain. */
struct Scene
{
    double sr = 48000.0;
    Sig voice, mic, beat;
};

Scene makeScene (double sr, double seconds, float voiceDb, bool withNoise, bool withRoom, bool withBreaths, bool withBleed)
{
    Scene s;
    s.sr = sr;
    const Sig env = vp::test::phraseEnvelope (sr, seconds);
    s.voice = vp::test::voice (sr, env, voiceDb);
    s.beat = vp::test::beat (sr, env.size(), -14.0f);
    s.mic = s.voice;
    if (withRoom)    s.mic = vp::test::add (s.mic, vp::test::reverb (s.voice, sr, 0.7, -10.0f));
    if (withNoise)   s.mic = vp::test::add (s.mic, vp::test::noise (s.mic.size(), -50.0f, 1));
    if (withBreaths) s.mic = vp::test::add (s.mic, vp::test::breaths (sr, s.mic.size(), -36.0f));
    if (withBleed)   s.mic = vp::test::add (s.mic, vp::test::bleedPath (s.beat, sr, -24.0f));
    return s;
}

bool singingAt (double t) { const double c = std::fmod (t, 2.2); return c > 0.03 && c < 1.57; }
bool gapAt (double t)     { const double c = std::fmod (t, 2.2); return c > 1.85 && c < 2.18; }

/** Level (dB RMS) of x[i + lag] where `mask (time of i)` holds, from `from` seconds on. */
double levelDb (const Sig& x, int lag, double sr, double from, bool (*mask) (double))
{
    return vp::test::energyDb (x, lag, [sr, mask] (size_t i) { return mask ((double) i / sr); }, (size_t) (from * sr));
}

/** Hostile input: noise with full-scale samples, NaN, +-Inf, 1e30, denormals and exact zeros. */
void fillHostile (juce::AudioBuffer<float>& b, std::mt19937& rng)
{
    std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const unsigned k = rng() % 4096;
            float v = u (rng);
            if (k == 0)       v = std::numeric_limits<float>::quiet_NaN();
            else if (k == 1)  v = std::numeric_limits<float>::infinity();
            else if (k == 2)  v = -std::numeric_limits<float>::infinity();
            else if (k == 3)  v = 1.0e30f;
            else if (k < 40)  v = 1.0e-40f;
            else if (k < 80)  v = 0.0f;
            else if (k < 90)  v = (k & 1) ? 1.0f : -1.0f;
            b.setSample (ch, i, v);
        }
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

void printMeters (Proc& p, const char* when)
{
    const auto& m = p.getMeters();
    std::printf ("       meters %s: de-noise %.1f, de-reverb %.1f, de-breath %.1f, de-bleed %.1f dB | RMS %.1f dB, staging %+.1f dB, %.1f s learned, sidechain %.1f dB\n",
                 when, (double) m.denoiseDb.load(), (double) m.dereverbDb.load(), (double) m.debreathDb.load(), (double) m.debleedDb.load(),
                 (double) m.rmsDb.load(), (double) m.stagingGainDb.load(), (double) m.learnedSeconds.load(), (double) m.sidechainDb.load());
}
}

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
    const juce::ModifierKeys left (juce::ModifierKeys::leftButtonModifier);
    const juce::ModifierKeys shiftLeft (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
    const juce::ModifierKeys released;

    //--------------------------------------------------------------------------
    std::printf ("\n=== 1) Parameters ===\n");
    {
        Proc p;
        const auto& params = p.getParameters();
        CHECK (params.size() == kNumParams, "%d parameters (expected %d)", params.size(), kNumParams);

        bool orderOk = params.size() == kNumParams, versionOk = true, automatable = true;
        std::set<juce::String> idSet, nameSet;
        for (int i = 0; i < params.size(); ++i)
        {
            auto* rp = dynamic_cast<juce::RangedAudioParameter*> (params[i]);
            orderOk = orderOk && rp != nullptr && i < kNumParams && rp->getParameterID() == kAll[i]->getParamID();
            if (rp != nullptr)
            {
                idSet.insert (rp->getParameterID());
                versionOk = versionOk && rp->getVersionHint() == ids::kVersion;
            }
            nameSet.insert (params[i]->getName (64));
            automatable = automatable && params[i]->isAutomatable();
        }
        CHECK (orderOk, "host order: De-noise, De-reverb, De-breath, De-bleed, SC, Zero Latency, Vocal Staging, Staging Target, Bypass");
        CHECK ((int) idSet.size() == kNumParams && (int) nameSet.size() == kNumParams, "IDs and names unique (%d / %d)", (int) idSet.size(), (int) nameSet.size());
        CHECK (automatable && versionOk, "every parameter automatable, version hint %d", ids::kVersion);

        struct Expect { const juce::ParameterID* id; const char* name; const char* text; };
        const Expect expected[] = {
            { &ids::denoise, "De-noise", "0 %" }, { &ids::dereverb, "De-reverb", "0 %" }, { &ids::debreath, "De-breath", "0 %" },
            { &ids::debleed, "De-bleed", "0 %" }, { &ids::sidechain, "Sidechain (SC)", "Off" }, { &ids::zeroLatency, "Zero Latency", "Off" },
            { &ids::staging, "Vocal Staging", "Off" }, { &ids::stagingTarget, "Staging Target", "-18.0 dB" }, { &ids::bypass, "Bypass", "Off" } };
        bool defaultsOk = true;
        for (const auto& e : expected)
            if (text (p, *e.id) != e.text || param (p, *e.id).getName (64) != e.name)
            {
                defaultsOk = false;
                std::printf ("       %s = '%s', named '%s'\n", e.id->getParamID().toRawUTF8(), text (p, *e.id).toRawUTF8(),
                             param (p, *e.id).getName (64).toRawUTF8());
            }
        CHECK (defaultsOk, "names and defaults: every cleaning stage 0 %%, SC / Zero Latency / Vocal Staging / Bypass off, staging target -18.0 dB");
        CHECK (param (p, ids::denoise).getLabel() == "%" && param (p, ids::stagingTarget).getLabel() == "dB", "units shown to the host: %% and dB");

        // typed values: the host's text entry and the editor's "Enter value..."
        auto typed = [&] (const juce::ParameterID& id, const char* t)
        {
            auto& prm = param (p, id);
            prm.setValueNotifyingHost (prm.getValueForText (t));
            return real (p, id);
        };
        const float a = typed (ids::denoise, "62,4 %"), b = typed (ids::denoise, "150"), c = typed (ids::stagingTarget, "-40 dB"),
                    d = typed (ids::stagingTarget, "-24"), e = typed (ids::sidechain, "on"), f = typed (ids::staging, "1"), g = typed (ids::staging, "off");
        CHECK (std::abs (a - 62.4f) < 0.01f && juce::exactlyEqual (b, 100.0f) && juce::exactlyEqual (c, -30.0f) && juce::exactlyEqual (d, -24.0f)
               && juce::exactlyEqual (e, 1.0f) && juce::exactlyEqual (f, 1.0f) && juce::exactlyEqual (g, 0.0f),
               "typed values: '62,4 %%' -> %.1f, '150' -> %.0f (clamped), '-40 dB' -> %.1f (clamped), '-24' -> %.1f, 'on' / '1' / 'off' understood",
               (double) a, (double) b, (double) c, (double) d);

        bool roundTrip = true;
        for (auto* prm : params)
            for (int k = 0; k <= 20; ++k)
            {
                const auto t = prm->getText ((float) k / 20.0f, 64);
                if (prm->getText (prm->getValueForText (t), 64) != t)
                    roundTrip = false;
            }
        CHECK (roundTrip, "text -> value -> text is stable for every parameter");
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 2) Identity, buses, latency ===\n");
    {
        Proc p;
        CHECK (p.getName() == "Vocal Prep" && ! p.acceptsMidi() && ! p.producesMidi() && ! p.isMidiEffect() && juce::exactlyEqual (p.getTailLengthSeconds(), 0.0),
               "name 'Vocal Prep', no MIDI, no tail");
        CHECK (p.getBypassParameter() == &param (p, ids::bypass), "the host's bypass is the Bypass parameter");
        auto* scBus = p.getBus (true, 1);
        CHECK (p.getBusCount (true) == 2 && p.getBusCount (false) == 1 && scBus != nullptr && scBus->getName() == "Sidechain"
               && scBus->isEnabledByDefault() && p.getChannelCountOfBus (true, 0) == 2 && p.getChannelCountOfBus (true, 1) == 2
               && p.getChannelCountOfBus (false, 0) == 2,
               "buses: stereo in / out plus a stereo sidechain input, enabled by default");

        auto layout = [] (Set in, Set out, Set sc)
        {
            juce::AudioProcessor::BusesLayout l;
            l.inputBuses.add (in);
            l.inputBuses.add (sc);
            l.outputBuses.add (out);
            return l;
        };
        bool supported = true;
        for (Set main : { Set::mono(), Set::stereo() })
            for (Set sc : { Set::disabled(), Set::mono(), Set::stereo() })
                supported = supported && p.checkBusesLayoutSupported (layout (main, main, sc));
        const bool refused = ! p.checkBusesLayoutSupported (layout (Set::mono(), Set::stereo(), Set::stereo()))
                          && ! p.checkBusesLayoutSupported (layout (Set::stereo(), Set::mono(), Set::stereo()))
                          && ! p.checkBusesLayoutSupported (layout (Set::create5point1(), Set::create5point1(), Set::disabled()))
                          && ! p.checkBusesLayoutSupported (layout (Set::stereo(), Set::stereo(), Set::create5point1()));
        CHECK (supported && refused, "layouts: mono or stereo in = out, each with no, a mono or a stereo sidechain; mono <-> stereo and surround refused");

        struct LatencyWatch final : juce::AudioProcessorListener
        {
            int changes = 0;
            void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
            void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override { if (d.latencyChanged) ++changes; }
        } watch;
        p.addListener (&watch);
        CHECK (p.getLatencySamples() == 1024, "before prepareToPlay: latency %d samples", p.getLatencySamples());

        bool rateOk = true;
        const std::pair<double, int> rates[] = { { 44100.0, 1024 }, { 48000.0, 1024 }, { 88200.0, 2048 }, { 96000.0, 2048 },
                                                 { 176400.0, 4096 }, { 192000.0, 4096 }, { 48000.0, 1024 } };
        for (const auto& [sr, expect] : rates)
        {
            prepare (p, sr, 512);
            rateOk = rateOk && p.getLatencySamples() == expect;
            std::printf ("       %.1f kHz: %d samples = %.1f ms\n", sr / 1000.0, p.getLatencySamples(), 1000.0 * p.getLatencySamples() / sr);
        }
        CHECK (rateOk, "quality mode latency = the analysis frame: 1024 (44.1 / 48 kHz), 2048 (88.2 / 96 kHz), 4096 (176.4 / 192 kHz)");

        const int before = watch.changes;
        setReal (p, ids::zeroLatency, 1.0f);
        pumpUi (50);
        const int zl = p.getLatencySamples();
        setReal (p, ids::zeroLatency, 0.0f);
        pumpUi (50);
        const int back = p.getLatencySamples();
        CHECK (zl == 0 && back == 1024 && watch.changes >= before + 2,
               "ZERO LATENCY on: the host is told 0 samples; off: 1024 again (%d latency notifications)", watch.changes - before);

        Proc q;
        setReal (q, ids::zeroLatency, 1.0f);
        const auto st = saveState (q);
        p.setStateInformation (st.getData(), (int) st.getSize());
        pumpUi (50);
        CHECK (p.getLatencySamples() == 0, "a session saved with ZERO LATENCY on reports 0 samples once it is loaded");
        p.removeListener (&watch);
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 3) Processing: transparency, bypass, hostile input ===\n");
    {
        double worstQ = 0.0, worstZ = 0.0;
        bool latencyOk = true;
        int runs = 0;
        for (double sr : { 44100.0, 48000.0, 96000.0 })
        {
            const Scene s = makeScene (sr, 0.6, -20.0f, true, false, false, true);
            for (Set set : { Set::mono(), Set::stereo() })
                for (int block : { 1, 37, 256, 1024 })
                    for (bool zl : { false, true })
                    {
                        Proc p;
                        setReal (p, ids::zeroLatency, zl ? 1.0f : 0.0f);
                        prepare (p, sr, block, set, Set::stereo());
                        const int lag = p.getLatencySamples();
                        latencyOk = latencyOk && lag == (zl ? 0 : vp::dsp::Engine::frameSizeFor (sr));
                        Sig right;
                        const Sig out = run (p, s.mic, &s.beat, block, &right);
                        const size_t from = zl ? (size_t) (0.05 * sr) : 0;
                        double d = maxDiff (out, s.mic, lag, from);
                        if (set == Set::stereo())
                            d = std::max (d, maxDiff (right, s.mic, lag, from));
                        if (zl)
                            worstZ = std::max (worstZ, d);
                        else
                            worstQ = std::max (worstQ, d);
                        ++runs;
                    }
        }
        CHECK (latencyOk && worstQ < 1e-4, "everything off, quality: output = input exactly the reported latency later (max error %.1e; 44.1 / 48 / 96 kHz, "
                                           "mono / stereo, blocks 1 / 37 / 256 / 1024, beat on the sidechain)", worstQ);
        CHECK (worstZ < 1e-4, "everything off, zero latency: output = input, no delay (max error %.1e; %d runs in all)", worstZ, runs);

        bool bypassExact = true;
        for (int way = 0; way < 2; ++way)                   // 0: the Bypass parameter, 1: the host's own bypass
            for (bool zl : { false, true })
            {
                Proc p;
                for (auto* id : { &ids::denoise, &ids::dereverb, &ids::debreath, &ids::debleed })
                    setReal (p, *id, 100.0f);
                setReal (p, ids::sidechain, 1.0f);
                setReal (p, ids::staging, 1.0f);
                setReal (p, ids::stagingTarget, -10.0f);
                setReal (p, ids::zeroLatency, zl ? 1.0f : 0.0f);
                if (way == 0)
                    setReal (p, ids::bypass, 1.0f);
                prepare (p, 48000.0, 256);
                const Scene s = makeScene (48000.0, 2.0, -20.0f, true, true, true, true);
                Sig right;
                const Sig out = run (p, s.mic, &s.beat, 256, &right, way == 1);
                const int lag = p.getLatencySamples();
                const size_t from = (size_t) lag + 2048, count = out.size() - from;
                bypassExact = bypassExact && std::memcmp (out.data() + from, s.mic.data() + from - (size_t) lag, sizeof (float) * count) == 0
                                          && std::memcmp (right.data() + from, s.mic.data() + from - (size_t) lag, sizeof (float) * count) == 0;
            }
        CHECK (bypassExact, "Bypass parameter and host bypass, quality and zero latency, everything on: output = input bit for bit, "
                            "delayed by the reported latency (after the 10 ms crossfade)");

        {
            std::mt19937 rng (7);
            std::uniform_real_distribution<float> u01 (0.0f, 1.0f);
            bool finite = true;
            double peak = 0.0;
            long blocks = 0;
            juce::MidiBuffer midi;
            for (Set main : { Set::stereo(), Set::mono() })
                for (Set sc : { Set::stereo(), Set::mono(), Set::disabled() })
                {
                    Proc r;
                    prepare (r, 48000.0, 1024, main, sc);
                    const int total = std::max (r.getTotalNumInputChannels(), r.getTotalNumOutputChannels());
                    for (int n = 0; n < 150; ++n)
                    {
                        for (auto* id : kAll)
                            param (r, *id).setValueNotifyingHost (u01 (rng));
                        const int len = 1 + (int) (rng() % 1024);
                        juce::AudioBuffer<float> blk (total, len);
                        fillHostile (blk, rng);
                        if (n % 9 == 0)
                            r.processBlockBypassed (blk, midi);
                        else
                            r.processBlock (blk, midi);
                        for (int ch = 0; ch < r.getTotalNumOutputChannels(); ++ch)
                            for (int i = 0; i < len; ++i)
                            {
                                const float v = blk.getSample (ch, i);
                                finite = finite && std::isfinite (v);
                                if (std::isfinite (v))
                                    peak = std::max (peak, (double) std::abs (v));
                            }
                        ++blocks;
                    }
                }
            CHECK (finite && peak < 100.0, "hostile input (NaN, +-Inf, 1e30, denormals), every parameter and the block size random, 6 layouts "
                                           "(%ld blocks): output finite, peak %.1f", blocks, peak);
        }

        {
            Proc p;
            prepare (p, 48000.0, 512);
            for (auto* id : kAll)
                param (p, *id).setValueNotifyingHost (std::numeric_limits<float>::quiet_NaN());
            const Scene s = makeScene (48000.0, 1.0, -20.0f, true, false, false, true);
            const Sig out = run (p, s.mic, &s.beat, 512);
            bool fin = true;
            for (float v : out)
                fin = fin && std::isfinite (v);
            CHECK (fin, "NaN sent to every parameter (a broken host or automation lane): the output stays finite");
        }

        {
            Proc u;                                          // never prepared: the constructor prepared the engine for 44.1 kHz stereo
            std::mt19937 rng (3);
            juce::MidiBuffer midi;
            juce::AudioBuffer<float> raw (4, 64), empty (4, 0), big (4, 8192);
            fillHostile (raw, rng);
            u.processBlock (raw, midi);
            bool ok = true;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 64; ++i)
                    ok = ok && std::isfinite (raw.getSample (ch, i));
            prepare (u, 48000.0, 64);
            u.processBlock (empty, midi);
            fillHostile (big, rng);
            u.processBlock (big, midi);                      // larger than announced
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 8192; ++i)
                    ok = ok && std::isfinite (big.getSample (ch, i));
            CHECK (ok, "before prepareToPlay, a zero-length block and a block of 8192 after announcing 64: accepted, output finite");
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 4) Sidechain -> De-bleed ===\n");
    {
        struct Case { double sr; Set main, sc; bool zl; const char* what; };
        const Case cases[] = {
            { 48000.0, Set::stereo(), Set::stereo(), false, "48 kHz, stereo vocal, stereo sidechain" },
            { 48000.0, Set::stereo(), Set::mono(),   false, "48 kHz, stereo vocal, mono sidechain" },
            { 44100.0, Set::mono(),   Set::stereo(), true,  "44.1 kHz, mono vocal, zero latency" },
            { 96000.0, Set::stereo(), Set::stereo(), false, "96 kHz, stereo vocal, stereo sidechain" },
        };
        for (const auto& c : cases)
        {
            const Scene s = makeScene (c.sr, 13.2, -20.0f, false, false, false, true);
            Proc p;
            setReal (p, ids::sidechain, 1.0f);
            setReal (p, ids::debleed, 100.0f);
            setReal (p, ids::zeroLatency, c.zl ? 1.0f : 0.0f);
            prepare (p, c.sr, 512, c.main, c.sc);
            const int lag = p.getLatencySamples();
            const Sig out = run (p, s.mic, &s.beat, 512);
            const double gapIn = levelDb (s.mic, 0, c.sr, 4.4, gapAt), gapOut = levelDb (out, lag, c.sr, 4.4, gapAt);
            const double singIn = levelDb (s.mic, 0, c.sr, 4.4, singingAt), singOut = levelDb (out, lag, c.sr, 4.4, singingAt);
            const float scDb = p.getMeters().sidechainDb.load();
            CHECK (p.isSidechainConnected() && gapIn - gapOut > (c.zl ? 12.0 : 15.0) && std::abs (singOut - singIn) < 1.0 && scDb > -30.0f,
                   "%s: bleed between phrases %.1f -> %.1f dB (%.1f dB less), singing %+.2f dB, sidechain meter %.1f dB",
                   c.what, gapIn, gapOut, gapIn - gapOut, singOut - singIn, (double) scDb);
        }
        for (int k = 0; k < 2; ++k)
        {
            const Scene s = makeScene (48000.0, 6.6, -20.0f, false, false, false, true);
            Proc p;
            setReal (p, ids::sidechain, k == 0 ? 0.0f : 1.0f);
            setReal (p, ids::debleed, 100.0f);
            prepare (p, 48000.0, 512, Set::stereo(), k == 0 ? Set::stereo() : Set::disabled());
            const Sig out = run (p, s.mic, &s.beat, 512);
            const double change = levelDb (out, p.getLatencySamples(), 48000.0, 2.2, gapAt) - levelDb (s.mic, 0, 48000.0, 2.2, gapAt);
            CHECK (std::abs (change) < 0.5 && p.getMeters().debleedDb.load() > -0.1f && p.isSidechainConnected() == (k == 0),
                   "%s: De-bleed 100 %% changes nothing (%+.2f dB between phrases), its meter reads %.1f dB",
                   k == 0 ? "SC off (with the beat on the sidechain)" : "SC on, but the host gives no sidechain bus", change,
                   (double) p.getMeters().debleedDb.load());
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 5) Vocal staging ===\n");
    {
        const double sr = 48000.0;
        const Scene quiet = makeScene (sr, 13.2, -31.0f, false, false, false, false);
        Proc p;
        setReal (p, ids::staging, 1.0f);
        prepare (p, sr, 512);
        const int lag = p.getLatencySamples();
        const Sig out = run (p, quiet.mic, nullptr, 512);
        const double lvl = levelDb (out, lag, sr, 6.6, singingAt);
        const float gain = p.getMeters().stagingGainDb.load(), learned = p.getMeters().learnedSeconds.load();
        CHECK (std::abs (lvl + 18.0) < 1.0 && learned >= 5.0f && std::abs (gain - 13.0f) < 1.5f,
               "singing at -31 dB RMS -> %.2f dB RMS (target -18), gain %+.1f dB, %.1f s of singing learned", lvl, (double) gain, (double) learned);

        const Sig part = slice (quiet.mic, sr, 0.0, 4.4);
        setReal (p, ids::stagingTarget, -24.0f);
        const double lvl2 = levelDb (run (p, part, nullptr, 512), lag, sr, 1.0, singingAt);
        CHECK (std::abs (lvl2 + 24.0) < 1.0, "target moved to -24 dB: the singing follows (%.2f dB RMS)", lvl2);
        setReal (p, ids::stagingTarget, -18.0f);
        run (p, part, nullptr, 512);

        const auto st = saveState (p);
        Proc q;
        q.setStateInformation (st.getData(), (int) st.getSize());
        CHECK (saveState (q) == st, "load + save before any audio has played gives the same bytes (the learned staging is kept)");
        prepare (q, sr, 512);
        const double lvl3 = levelDb (run (q, part, nullptr, 512), q.getLatencySamples(), sr, 0.0, singingAt);
        CHECK (std::abs (lvl3 + 18.0) < 1.0, "a loaded session is staged from its first note (%.2f dB RMS)", lvl3);

        q.relearnStaging();
        run (q, Sig (512, 0.0f), nullptr, 512);
        const float forgotten = q.getMeters().learnedSeconds.load();
        const Scene louder = makeScene (sr, 8.8, -25.0f, false, false, false, false);
        const double lvl4 = levelDb (run (q, louder.mic, nullptr, 512), q.getLatencySamples(), sr, 6.6, singingAt);
        CHECK (forgotten < 0.2f && std::abs (lvl4 + 18.0) < 1.0, "Learn again: forgotten (%.1f s left), then a louder take (-25 dB RMS) -> %.2f dB RMS",
               (double) forgotten, lvl4);

        setReal (q, ids::staging, 0.0f);
        run (q, part, nullptr, 512);                         // the gain glides back to 0 dB (0.3 s)
        const double in5 = levelDb (part, 0, sr, 0.0, singingAt), out5 = levelDb (run (q, part, nullptr, 512), q.getLatencySamples(), sr, 0.0, singingAt);
        CHECK (std::abs (out5 - in5) < 0.01, "VOCAL STAGING off: the level is untouched (%.3f dB in, %.3f dB out)", in5, out5);

        Proc d;
        prepare (d, sr, 512);
        loadXml (d, "<VocalPrep stagingSum=\"0.0477\" stagingBlocks=\"60\"><PARAM id=\"staging\" value=\"1\"/></VocalPrep>");
        run (d, Sig (512, 0.0f), nullptr, 512);
        const float validGain = d.getMeters().stagingGainDb.load(), validLearned = d.getMeters().learnedSeconds.load();
        bool damagedIgnored = true;
        for (const char* bad : { "stagingSum=\"nan\" stagingBlocks=\"60\"", "stagingSum=\"-3\" stagingBlocks=\"60\"",
                                 "stagingSum=\"0\" stagingBlocks=\"60\"", "stagingSum=\"1e300\" stagingBlocks=\"1\"",
                                 "stagingSum=\"0.0477\" stagingBlocks=\"-60\"", "stagingSum=\"0.0477\" stagingBlocks=\"hello\"" })
        {
            loadXml (d, juce::String ("<VocalPrep ") + bad + "><PARAM id=\"staging\" value=\"1\"/></VocalPrep>");
            run (d, Sig (512, 0.0f), nullptr, 512);
            damagedIgnored = damagedIgnored && d.getMeters().learnedSeconds.load() < 0.05f && std::abs (d.getMeters().stagingGainDb.load()) < 0.05f;
        }
        CHECK (std::abs (validGain - 13.0f) < 0.3f && std::abs (validLearned - 6.0f) < 0.05f && damagedIgnored,
               "a session's learned staging: a valid one applies at once (%+.1f dB, %.1f s); damaged ones (NaN, negative, zero, huge, bad count) are "
               "forgotten instead of applying up to 24 dB", (double) validGain, (double) validLearned);
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 6) State save / load ===\n");
    {
        Proc a;
        const auto saved0 = saveState (a);
        CHECK (saveState (a) == saved0, "saving twice gives the same bytes (%d bytes)", (int) saved0.getSize());

        std::mt19937 rng (11);
        std::uniform_real_distribution<float> u01 (0.0f, 1.0f);
        for (auto* id : kAll)
            param (a, *id).setValueNotifyingHost (u01 (rng));
        a.setUiScale (1.25f);
        const auto changed = values (a);
        const auto saved1 = saveState (a);

        Proc b;
        b.setStateInformation (saved1.getData(), (int) saved1.getSize());
        CHECK (values (b) == changed, "all %d changed values come back exactly in a new instance", kNumParams);
        CHECK (juce::exactlyEqual (b.getUiScale(), 1.25f), "the interface size comes back (%.2f)", (double) b.getUiScale());
        CHECK (saveState (b) == saved1, "restore + save gives the same bytes");

        const auto xml = juce::AudioProcessor::getXmlFromBinary (saved1.getData(), (int) saved1.getSize());
        CHECK (xml != nullptr && xml->getIntAttribute ("stateVersion") == VocalPrepAudioProcessor::kStateVersion
               && xml->getStringAttribute ("pluginVersion") == VP_VERSION_STRING,
               "the state carries stateVersion %d and pluginVersion %s", VocalPrepAudioProcessor::kStateVersion, VP_VERSION_STRING);

        Proc c;
        c.setStateInformation (saved1.getData(), (int) saved1.getSize());
        c.setStateInformation (nullptr, 100);
        c.setStateInformation (saved1.getData(), 0);
        std::vector<char> garbage (4096);
        for (auto& g : garbage)
            g = (char) (rng() & 0xff);
        c.setStateInformation (garbage.data(), (int) garbage.size());
        c.setStateInformation (saved1.getData(), (int) saved1.getSize() / 2);
        loadXml (c, "<OtherPlugin><PARAM id=\"denoise\" value=\"3\"/></OtherPlugin>");
        CHECK (values (c) == changed, "null, empty, random bytes, truncated data and another plug-in's state are ignored");

        loadXml (c, "<VocalPrep uiScale=\"99\">"
                    "<PARAM id=\"denoise\" value=\"nan\"/><PARAM id=\"dereverb\" value=\"inf\"/>"
                    "<PARAM id=\"debreath\" value=\"250\"/><PARAM id=\"debleed\" value=\"-40\"/>"
                    "<PARAM id=\"stagingtarget\" value=\"hello\"/><PARAM id=\"zerolatency\" value=\"0.7\"/>"
                    "<PARAM id=\"sidechain\" value=\"1\"/><PARAM id=\"sidechain\" value=\"0\"/>"
                    "<PARAM id=\"no_such_param\" value=\"1\"/>"
                    "</VocalPrep>");
        CHECK (text (c, ids::denoise) == "0 %" && text (c, ids::dereverb) == "0 %" && text (c, ids::stagingTarget) == "-18.0 dB",
               "NaN, inf and text become the default (%s, %s, %s)", text (c, ids::denoise).toRawUTF8(), text (c, ids::dereverb).toRawUTF8(),
               text (c, ids::stagingTarget).toRawUTF8());
        CHECK (text (c, ids::debreath) == "100 %" && text (c, ids::debleed) == "0 %" && text (c, ids::zeroLatency) == "On",
               "out of range is clamped (De-breath %s, De-bleed %s), 0.7 reads as On", text (c, ids::debreath).toRawUTF8(), text (c, ids::debleed).toRawUTF8());
        CHECK (text (c, ids::sidechain) == "On" && text (c, ids::staging) == "Off" && text (c, ids::bypass) == "Off"
               && juce::exactlyEqual (c.getUiScale(), VocalPrepAudioProcessor::kMaxUiScale),
               "a repeated id keeps its first value, missing parameters take their default (Vocal Staging %s, Bypass %s), interface size clamped to %.1f",
               text (c, ids::staging).toRawUTF8(), text (c, ids::bypass).toRawUTF8(), (double) VocalPrepAudioProcessor::kMaxUiScale);

        Proc d;
        loadXml (d, "<VocalPrep stateVersion=\"7\" futureFeature=\"x\"><PARAM id=\"denoise\" value=\"33\"/>"
                    "<PARAM id=\"future_param\" value=\"5\"/><FUTURE_NODE a=\"1\"/></VocalPrep>");
        CHECK (text (d, ids::denoise) == "33 %" && text (d, ids::stagingTarget) == "-18.0 dB",
               "a state from a newer version: known values load, unknown ones are ignored");

        // session restores while audio runs on another thread: both states leave the audio untouched
        Proc s0, s1;
        setReal (s0, ids::debleed, 40.0f);
        setReal (s0, ids::stagingTarget, -12.0f);
        setReal (s1, ids::debleed, 80.0f);
        setReal (s1, ids::stagingTarget, -26.0f);
        const auto stA = saveState (s0), stB = saveState (s1);
        Proc e;
        e.setStateInformation (stA.getData(), (int) stA.getSize());
        prepare (e, 48000.0, 64);
        std::atomic<bool> stop { false }, bad { false };
        std::atomic<long> processed { 0 };
        std::thread audio ([&]
        {
            juce::AudioBuffer<float> buf (4, 64);
            juce::MidiBuffer midi;
            std::vector<float> ring (4096, 0.0f);
            long long n = 0;
            while (! stop)
            {
                buf.clear();
                for (int i = 0; i < 64; ++i)
                {
                    const float x = 0.5f * (float) std::sin (2.0 * vp::test::kPi * 440.0 * (double) (n + i) / 48000.0);
                    buf.setSample (0, i, x);
                    buf.setSample (1, i, x);
                    ring[(size_t) ((n + i) & 4095)] = x;
                }
                e.processBlock (buf, midi);
                for (int i = 0; i < 64; ++i)
                {
                    const long long src = n + i - 1024;
                    const float expect = src >= 0 ? ring[(size_t) (src & 4095)] : 0.0f;
                    if (std::abs (buf.getSample (0, i) - expect) > 1.0e-4f || std::abs (buf.getSample (1, i) - expect) > 1.0e-4f)
                        bad = true;
                }
                n += 64;
                ++processed;
            }
        });
        for (int i = 0; i < 300; ++i)
        {
            const auto& stx = (i % 2) ? stB : stA;
            e.setStateInformation (stx.getData(), (int) stx.getSize());
        }
        stop = true;
        audio.join();
        CHECK (! bad && processed > 0, "300 session restores while audio runs on another thread: the audio stays exact, no crash (%ld blocks)", processed.load());
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 7) Editor ===\n");
    {
        Proc p;
        prepare (p, 48000.0, 480);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditorIfNeeded());
        auto* editor = dynamic_cast<VocalPrepAudioProcessorEditor*> (ed.get());
        auto* cons = ed != nullptr ? ed->getConstrainer() : nullptr;
        CHECK (editor != nullptr && ed->getWidth() == 960 && ed->getHeight() == 540 && ed->isResizable() && cons != nullptr
               && cons->getMinimumWidth() == 672 && cons->getMaximumWidth() == 1536 && cons->getMinimumHeight() == 378 && cons->getMaximumHeight() == 864
               && std::abs (cons->getFixedAspectRatio() - 960.0 / 540.0) < 1e-9,
               "editor opens at %d x %d, resizable from 672 x 378 to 1536 x 864 at a fixed 16:9", ed ? ed->getWidth() : 0, ed ? ed->getHeight() : 0);

        if (editor != nullptr)
        {
            auto knobs = findAll<vp::ui::Knob> (*ed);
            auto switches = findAll<vp::ui::Switch> (*ed);
            auto stagingButtons = findAll<vp::ui::StagingButton> (*ed);
            auto rmsMeters = findAll<vp::ui::RmsMeter> (*ed);
            auto bars = findAll<vp::ui::ReductionBar> (*ed);
            bool bound = knobs.size() == 4 && switches.size() == 2 && stagingButtons.size() == 1 && rmsMeters.size() == 1 && bars.size() == 4;
            for (size_t i = 0; bound && i < 4; ++i)
                bound = knobs[i]->param.getParameterID() == kAll[i]->getParamID();
            CHECK (bound, "4 knobs bound to De-noise / De-reverb / De-breath / De-bleed, 4 reduction bars, SC and ZERO LATENCY switches, VOCAL STAGING, RMS meter");

            if (bound)
            {
                auto& k = *knobs[0];
                const auto c = k.getLocalBounds().toFloat().getCentre();
                k.mouseDown (mouse (k, c, left, 1, c));
                k.mouseDrag (mouse (k, c.translated (0.0f, -130.0f), left, 1, c));
                k.mouseUp (mouse (k, c.translated (0.0f, -130.0f), released, 1, c));
                const float afterDrag = real (p, ids::denoise);
                k.mouseDown (mouse (k, c, shiftLeft, 1, c));
                k.mouseDrag (mouse (k, c.translated (0.0f, -130.0f), shiftLeft, 1, c));
                k.mouseUp (mouse (k, c.translated (0.0f, -130.0f), released, 1, c));
                const float afterFine = real (p, ids::denoise);
                k.mouseDoubleClick (mouse (k, c, left, 2, c));
                const float afterReset = real (p, ids::denoise);
                CHECK (std::abs (afterDrag - 50.0f) < 0.11f && std::abs (afterFine - afterDrag - 6.25f) < 0.11f && juce::exactlyEqual (afterReset, 0.0f),
                       "knob: drag up 130 px -> %.1f %%, Shift + 130 px -> +%.1f %% (fine), double-click -> %.1f %% (default)",
                       (double) afterDrag, (double) (afterFine - afterDrag), (double) afterReset);

                auto& scSw = *switches[0];
                auto& zlSw = *switches[1];
                scSw.mouseDown (mouse (scSw, { 10.0f, 10.0f }, left));
                const bool scOn = real (p, ids::sidechain) > 0.5f;
                scSw.mouseDown (mouse (scSw, { 10.0f, 10.0f }, left));
                const bool scOff = real (p, ids::sidechain) < 0.5f;
                zlSw.mouseDown (mouse (zlSw, { 10.0f, 10.0f }, left));
                const bool zlOn = real (p, ids::zeroLatency) > 0.5f;
                zlSw.mouseDown (mouse (zlSw, { 10.0f, 10.0f }, left));
                pumpUi (30);
                CHECK (scOn && scOff && zlOn && real (p, ids::zeroLatency) < 0.5f && p.getLatencySamples() == 1024,
                       "SC and ZERO LATENCY switches: a click toggles the parameter (and the reported latency follows)");

                auto& sb = *stagingButtons[0];
                sb.mouseDown (mouse (sb, { 20.0f, 20.0f }, left, 1));
                const bool stagingOn = real (p, ids::staging) > 0.5f;
                const Scene v = makeScene (48000.0, 4.4, -26.0f, false, false, false, false);
                run (p, v.mic, nullptr, 480);
                const float learnedBefore = p.getMeters().learnedSeconds.load();
                sb.mouseDown (mouse (sb, { 20.0f, 20.0f }, left, 1));        // a double-click arrives as click, click #2, double-click
                sb.mouseDown (mouse (sb, { 20.0f, 20.0f }, left, 2));
                sb.mouseDoubleClick (mouse (sb, { 20.0f, 20.0f }, left, 2));
                run (p, Sig (480, 0.0f), nullptr, 480);
                CHECK (stagingOn && learnedBefore > 2.0f && real (p, ids::staging) > 0.5f && p.getMeters().learnedSeconds.load() < 0.2f,
                       "VOCAL STAGING: a click turns it on (it learned %.1f s of singing), a double-click learns again and leaves it on", (double) learnedBefore);

                auto& m = *rmsMeters[0];
                const float aw = (float) m.getWidth() - 66.0f;
                auto xFor = [aw] (float db) { return 4.0f + (db + 48.0f) / 48.0f * aw; };
                m.mouseDown (mouse (m, { xFor (-18.0f), 40.0f }, left));
                m.mouseDrag (mouse (m, { xFor (-12.0f), 40.0f }, left));
                m.mouseUp (mouse (m, { xFor (-12.0f), 40.0f }, released));
                const float dragged = real (p, ids::stagingTarget);
                m.mouseDown (mouse (m, { xFor (-40.0f), 40.0f }, left));     // away from the marker: nothing
                m.mouseDrag (mouse (m, { xFor (-44.0f), 40.0f }, left));
                m.mouseUp (mouse (m, { xFor (-44.0f), 40.0f }, released));
                const float away = real (p, ids::stagingTarget);
                m.mouseDown (mouse (m, { xFor (-12.0f), 40.0f }, left));
                m.mouseDrag (mouse (m, { xFor (-45.0f), 40.0f }, left));
                m.mouseUp (mouse (m, { xFor (-45.0f), 40.0f }, released));
                const float clamped = real (p, ids::stagingTarget);
                m.mouseDoubleClick (mouse (m, { xFor (-30.0f), 40.0f }, left, 2));
                CHECK (juce::exactlyEqual (dragged, -12.0f) && juce::exactlyEqual (away, -12.0f) && juce::exactlyEqual (clamped, -30.0f)
                       && juce::exactlyEqual (real (p, ids::stagingTarget), -18.0f),
                       "RMS meter: dragging the white marker sets the staging target (%.1f dB, clamped at %.1f dB), a drag elsewhere does nothing, "
                       "double-click on the marker -> -18 dB", (double) dragged, (double) clamped);
            }

            if (shotDir != juce::File())
            {
                shotDir.createDirectory();
                const double sr = 48000.0;
                setDefaults (p);
                setReal (p, ids::denoise, 62.0f);
                setReal (p, ids::dereverb, 45.0f);
                setReal (p, ids::debreath, 70.0f);
                setReal (p, ids::debleed, 80.0f);
                setReal (p, ids::sidechain, 1.0f);
                setReal (p, ids::staging, 1.0f);
                p.relearnStaging();
                const Scene s = makeScene (sr, 24.0, -27.0f, true, true, true, true);
                auto play = [&] (double from, double to, bool beat)
                {
                    const Sig mic = slice (s.mic, sr, from, to), sc = beat ? slice (s.beat, sr, from, to) : Sig (mic.size(), 0.0f);
                    run (p, mic, &sc, 480);
                    editor->refreshNow();
                    pumpUi (80);
                    editor->refreshNow();
                };

                play (0.0, 11.8, true);                      // stops in the middle of a phrase
                printMeters (p, "mid-phrase");
                CHECK (savePng (*ed, shotDir.getChildFile ("01_main_singing.png"), 1.0f) && savePng (*ed, shotDir.getChildFile ("01_main_singing@2x.png"), 2.0f),
                       "screenshots: working, in the middle of a phrase (1x, 2x)");
                play (11.8, 12.9, true);                     // ... and in the breath between two phrases
                printMeters (p, "in a gap (breath)");
                CHECK (savePng (*ed, shotDir.getChildFile ("02_main_gap.png"), 1.0f), "screenshot: working, a breath between two phrases");

                setReal (p, ids::sidechain, 0.0f);
                play (12.9, 14.1, true);
                CHECK (savePng (*ed, shotDir.getChildFile ("04_sc_off.png"), 1.0f), "screenshot: SC off (De-bleed dimmed)");

                setReal (p, ids::sidechain, 1.0f);
                play (14.1, 20.3, false);                    // SC on, but the beat stops arriving
                pumpUi (1700);                               // the editor waits 1.5 s before it calls the beat missing
                editor->refreshNow();
                printMeters (p, "no beat");
                CHECK (savePng (*ed, shotDir.getChildFile ("05_no_beat.png"), 1.0f), "screenshot: SC on, no beat arriving (warning)");

                setReal (p, ids::zeroLatency, 1.0f);
                p.relearnStaging();
                play (22.0, 24.0, true);                     // staging learning again
                CHECK (savePng (*ed, shotDir.getChildFile ("06_zero_latency_learning.png"), 1.0f), "screenshot: zero latency, staging learning");

                setReal (p, ids::bypass, 1.0f);
                editor->refreshNow();
                pumpUi (60);
                CHECK (savePng (*ed, shotDir.getChildFile ("09_bypassed.png"), 1.0f), "screenshot: bypassed by the host (dimmed, BYPASSED)");
                setReal (p, ids::bypass, 0.0f);
                editor->refreshNow();

                editor->setUiScale (0.7f);
                pumpUi (60);
                CHECK (ed->getWidth() == 672 && ed->getHeight() == 378 && savePng (*ed, shotDir.getChildFile ("07_scale70.png"), 1.0f),
                       "70 %% size: %d x %d", ed->getWidth(), ed->getHeight());
                editor->setUiScale (1.6f);
                pumpUi (60);
                CHECK (ed->getWidth() == 1536 && ed->getHeight() == 864 && savePng (*ed, shotDir.getChildFile ("08_scale160.png"), 1.0f),
                       "160 %% size: %d x %d", ed->getWidth(), ed->getHeight());
                editor->setUiScale (1.0f);

                Proc fresh;
                prepare (fresh, sr, 480);
                std::unique_ptr<juce::AudioProcessorEditor> e0 (fresh.createEditorIfNeeded());
                if (auto* ve = dynamic_cast<VocalPrepAudioProcessorEditor*> (e0.get()))
                    ve->refreshNow();
                pumpUi (60);
                CHECK (e0 != nullptr && savePng (*e0, shotDir.getChildFile ("03_default.png"), 1.0f), "screenshot: a new instance, nothing played yet");
            }
        }
        ed.reset();

        p.setUiScale (1.25f);
        std::unique_ptr<juce::AudioProcessorEditor> scaled (p.createEditorIfNeeded());
        CHECK (scaled != nullptr && scaled->getWidth() == 1200 && scaled->getHeight() == 675, "the editor reopens at the saved size (%d x %d)",
               scaled ? scaled->getWidth() : 0, scaled ? scaled->getHeight() : 0);
        scaled.reset();
        p.setUiScale (1.0f);

        std::atomic<bool> stop { false };
        std::thread audio ([&]
        {
            juce::AudioBuffer<float> buf (4, 480);
            juce::MidiBuffer midi;
            std::mt19937 r (1);
            while (! stop)
            {
                fillHostile (buf, r);
                p.processBlock (buf, midi);
            }
        });
        bool opened = true;
        for (int i = 0; i < 20; ++i)
        {
            std::unique_ptr<juce::AudioProcessorEditor> e2 (p.createEditorIfNeeded());
            opened = opened && e2 != nullptr;
            pumpUi (20);
        }
        stop = true;
        audio.join();
        CHECK (opened, "editor opened and closed 20 times while audio runs: no crash");
    }

    //--------------------------------------------------------------------------
    std::printf ("\n=== 8) CPU (MEASURED here, informational) ===\n");
    {
        for (double sr : { 48000.0, 96000.0 })
            for (bool zl : { false, true })
            {
                Proc p;
                setReal (p, ids::denoise, 60.0f);
                setReal (p, ids::dereverb, 50.0f);
                setReal (p, ids::debreath, 70.0f);
                setReal (p, ids::debleed, 80.0f);
                setReal (p, ids::sidechain, 1.0f);
                setReal (p, ids::staging, 1.0f);
                setReal (p, ids::zeroLatency, zl ? 1.0f : 0.0f);
                prepare (p, sr, 512);
                const Scene s = makeScene (sr, 10.0, -20.0f, true, true, true, true);
                const auto t0 = std::chrono::steady_clock::now();
                run (p, s.mic, &s.beat, 512);
                const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
                std::printf ("  %.0f kHz, %s, stereo vocal + stereo sidechain, everything on: %.2f %% of one core\n", sr / 1000.0,
                             zl ? "zero latency" : "quality", 100.0 * sec / 10.0);
            }
    }

    //--------------------------------------------------------------------------
    if (vst3File != juce::File())
    {
        std::printf ("\n=== 9) Built VST3, loaded like a host ===\n");
        juce::VST3PluginFormat format;
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile (found, vst3File.getFullPathName());
        CHECK (found.size() == 1, "scan: %d plug-in(s) in %s", found.size(), vst3File.getFileName().toRawUTF8());
        if (found.size() == 1)
        {
            const auto& desc = *found[0];
            CHECK (desc.name == "Vocal Prep" && desc.manufacturerName == "VSTM Audio" && desc.version == VP_VERSION_STRING && ! desc.isInstrument
                   && desc.category.contains ("Restoration"),
                   "identity: %s %s by %s, effect, category %s", desc.name.toRawUTF8(), desc.version.toRawUTF8(), desc.manufacturerName.toRawUTF8(),
                   desc.category.toRawUTF8());

            juce::AudioPluginFormatManager manager;
            manager.addFormat (new juce::VST3PluginFormat());
            for (int channels : { 2, 1 })
            {
                const char* what = channels == 2 ? "stereo" : "mono";
                juce::String error;
                auto plugin = manager.createPluginInstance (desc, 48000.0, 512, error);
                CHECK (plugin != nullptr, "%s instance created %s", what, error.toRawUTF8());
                if (plugin == nullptr)
                    continue;
                const auto set = channels == 2 ? Set::stereo() : Set::mono();
                const bool buses = plugin->getBusCount (true) == 2;
                CHECK (buses && prepare (*plugin, 48000.0, 512, set, set), "%s vocal + %s sidechain accepted by the VST3 (%d input buses)", what, what,
                       plugin->getBusCount (true));
                if (! buses)
                    continue;

                auto byName = [&] (const char* name) -> juce::AudioProcessorParameter*
                {
                    for (auto* prm : plugin->getParameters())
                        if (prm->getName (64) == name)
                            return prm;
                    return nullptr;
                };
                auto* pDenoise = byName ("De-noise");
                auto* pDebleed = byName ("De-bleed");
                auto* pSc = byName ("Sidechain (SC)");
                auto* pZl = byName ("Zero Latency");
                if (pDenoise == nullptr || pDebleed == nullptr || pSc == nullptr || pZl == nullptr)
                {
                    CHECK (false, "parameters not found in the VST3");
                    continue;
                }
                const int lag = plugin->getLatencySamples();
                const Scene s = makeScene (48000.0, 13.2, -20.0f, false, false, false, true);
                const Sig head = slice (s.mic, 48000.0, 0.0, 2.0), headSc = slice (s.beat, 48000.0, 0.0, 2.0);
                const double nullDiff = maxDiff (run (*plugin, head, &headSc, 512), head, lag, 0);
                CHECK (lag == 1024 && nullDiff < 1e-4, "%s: latency %d samples; everything off, the output is the input that much later (max error %.1e)",
                       what, lag, nullDiff);

                pSc->setValueNotifyingHost (1.0f);
                pDebleed->setValueNotifyingHost (1.0f);
                const Sig out = run (*plugin, s.mic, &s.beat, 512);
                const double gapIn = levelDb (s.mic, 0, 48000.0, 4.4, gapAt), gapOut = levelDb (out, lag, 48000.0, 4.4, gapAt);
                CHECK (gapIn - gapOut > 15.0, "%s: the beat on the VST3's sidechain bus drives De-bleed, switched on mid-song (bleed between phrases %.1f dB less)",
                       what, gapIn - gapOut);

                if (channels == 2)
                {
                    pZl->setValueNotifyingHost (1.0f);
                    run (*plugin, Sig (2048, 0.0f), nullptr, 512);
                    pumpUi (200);
                    const int zlLatency = plugin->getLatencySamples();
                    pZl->setValueNotifyingHost (0.0f);
                    run (*plugin, Sig (2048, 0.0f), nullptr, 512);
                    pumpUi (200);
                    CHECK (zlLatency == 0 && plugin->getLatencySamples() == 1024, "ZERO LATENCY through the VST3: the host is told %d samples, then %d again",
                           zlLatency, plugin->getLatencySamples());
                    CHECK (plugin->getBypassParameter() != nullptr && plugin->getBypassParameter()->getName (64) == "Bypass"
                           && plugin->getParameters().size() >= kNumParams,
                           "the VST3 declares its Bypass parameter as the host bypass; %d parameters visible", plugin->getParameters().size());

                    pDenoise->setValueNotifyingHost (0.2f);
                    juce::MemoryBlock st;
                    plugin->getStateInformation (st);
                    pDenoise->setValueNotifyingHost (0.9f);
                    plugin->setStateInformation (st.getData(), (int) st.getSize());
                    CHECK (std::abs (pDenoise->getValue() - 0.2f) < 1e-4f, "state round trip through the VST3 (De-noise %s)", pDenoise->getCurrentValueAsText().toRawUTF8());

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
