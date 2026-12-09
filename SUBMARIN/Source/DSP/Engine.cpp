#include "DSP/Engine.h"

#include <algorithm>
#include <cmath>

namespace sbm::dsp
{
namespace
{
    constexpr double kDcHz = 3.0;
    constexpr double kCurveFadeMs = 30.0;
    constexpr double kEnvHoldMs = 20.0, kEnvReleaseMs = 80.0;
    constexpr float kInputLimit = 1.0e4f;        // anything beyond is not audio
    constexpr float kWetLimit = 16.0f;           // +24 dBFS into the curve: keeps every wet-path state sane

    int msToSamples (double fs, double ms) noexcept
    {
        return std::max (1, (int) std::lround (fs * ms * 0.001));
    }

    float dbToGain (float db) noexcept
    {
        return std::pow (10.0f, db * 0.05f);
    }
}

//==============================================================================
void AnalyzerFifo::push (const float* data, int n) noexcept
{
    int s1, n1, s2, n2;
    fifo.prepareToWrite (n, s1, n1, s2, n2);
    if (n1 > 0)
        std::copy (data, data + n1, buffer.data() + s1);
    if (n2 > 0)
        std::copy (data + n1, data + n1 + n2, buffer.data() + s2);
    fifo.finishedWrite (n1 + n2);
}

int AnalyzerFifo::pull (float* dest, int maxN) noexcept
{
    int s1, n1, s2, n2;
    fifo.prepareToRead (maxN, s1, n1, s2, n2);
    if (n1 > 0)
        std::copy (buffer.data() + s1, buffer.data() + s1 + n1, dest);
    if (n2 > 0)
        std::copy (buffer.data() + s2, buffer.data() + s2 + n2, dest + n1);
    fifo.finishedRead (n1 + n2);
    return n1 + n2;
}

void AnalyzerFifo::clear() noexcept
{
    float scratch[1024];
    while (pull (scratch, 1024) > 0) {}
}

//==============================================================================
void Engine::Ramp::setTarget (float t, int length) noexcept
{
    if (juce::exactlyEqual (t, target))
        return;
    target = t;
    if (length <= 0)
    {
        current = t;
        remaining = 0;
        return;
    }
    remaining = length;
    step = (target - current) / (float) length;
}

float Engine::Ramp::advance (int n) noexcept
{
    if (remaining <= 0)
        return current;
    if (n >= remaining)
    {
        current = target;
        remaining = 0;
    }
    else
    {
        current += step * (float) n;
        remaining -= n;
    }
    return current;
}

//==============================================================================
Engine::Engine()
{
    (void) GainTables::get();                    // computed here, never on the audio thread
    prepare (48000.0, 512, 2);
}

Engine::~Engine() = default;

void Engine::prepare (double sampleRate, int, int numChannels)
{
    fs = sampleRate > 0.0 && std::isfinite (sampleRate) ? sampleRate : 48000.0;
    numCh = juce::jlimit (1, kMaxChannels, numChannels);

    latency[0] = 0;
    for (int i = 1; i < kNumOversampling; ++i)
    {
        os[(size_t) i] = std::make_unique<juce::dsp::Oversampling<float>> (
            (size_t) kMaxChannels, (size_t) i, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        os[(size_t) i]->initProcessing ((size_t) kChunk);
        osDry[(size_t) i] = std::make_unique<juce::dsp::Oversampling<float>> (
            (size_t) kMaxChannels, (size_t) i, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        osDry[(size_t) i]->initProcessing ((size_t) kChunk);
        latency[(size_t) i] = (int) std::lround (os[(size_t) i]->getLatencyInSamples());
    }

    int size = 1;
    while (size < *std::max_element (latency.begin(), latency.end()) + kChunk + 2)
        size <<= 1;
    for (auto& d : delay)
        d.assign ((size_t) size, 0.0f);
    delayMask = size - 1;

    dcR = std::exp (-2.0 * 3.14159265358979323846 * kDcHz / fs);
    reset();
}

void Engine::reset() noexcept
{
    for (auto* bank : { &os, &osDry })
        for (auto& o : *bank)
            if (o != nullptr)
                o->reset();
    for (auto& d : delay)
        std::fill (d.begin(), d.end(), 0.0f);
    delayWrite = 0;
    for (auto* eq : { &preEq, &postEq })
        for (auto& ch : eq->state)
            for (auto& s : ch)
                s.reset();
    for (auto& s : emphasisPreState) s.reset();
    for (auto& s : emphasisDeState) s.reset();
    dcX.fill (0.0);
    dcY.fill (0.0);
    current.env = {};
    previous.env = {};
    fading = hasPending = false;
    fadePos = 1.0f;
    osPending = -1;
    dryRunning = false;
    dryWarmup = 0;
    switchFade.reset (1.0f);
    snapNext = true;
    eqDirty = true;
    setTimeConstants();
}

int Engine::latencySamples (int index) const noexcept
{
    return latency[(size_t) juce::jlimit (0, kNumOversampling - 1, index)];
}

void Engine::setTimeConstants() noexcept
{
    const double fsOs = fs * (double) (1 << osIndex);
    envHold = msToSamples (fsOs, kEnvHoldMs);
    envRelease = (float) std::exp (-1.0 / (kEnvReleaseMs * 0.001 * fsOs));
    fadeStep = (float) (1.0 / (kCurveFadeMs * 0.001 * fsOs));
}

void Engine::switchOversampling (int index) noexcept
{
    osIndex = juce::jlimit (0, kNumOversampling - 1, index);
    if (os[(size_t) osIndex] != nullptr)
        os[(size_t) osIndex]->reset();
    dryRunning = false;                                  // restarts with the wet path, during the fade-in
    dryWarmup = 0;
    for (auto& d : delay)
        std::fill (d.begin(), d.end(), 0.0f);
    for (auto& s : emphasisPreState) s.reset();
    for (auto& s : emphasisDeState) s.reset();
    current.env = {};
    previous.env = {};
    setTimeConstants();
}

float Engine::compensation (const Voice& v, float gainDb) const noexcept
{
    const auto& t = GainTables::get();
    if (v.harmonic)
        return v.autoGain ? t.harmonic (v.type, gainDb) : t.peak (v.type, gainDb);
    return v.autoGain ? t.saturation (v.type, gainDb) : 1.0f;
}

//==============================================================================
void Engine::process (float* const* io, int numChannels, int numSamples, const Settings& s) noexcept
{
    const int nc = std::min ({ numChannels, numCh, kMaxChannels });
    if (nc <= 0 || numSamples <= 0 || io == nullptr)
        return;

    // the curve to use: a change cross-fades from the one in use (a change during a fade waits for it)
    Voice want;
    want.type = (Type) juce::jlimit (0, kNumTypes - 1, (int) s.type);
    want.harmonic = s.harmonic;
    want.midSide = s.midSide && nc > 1;
    want.autoGain = s.autoGain;

    const int wantOs = juce::jlimit (0, kNumOversampling - 1, s.oversampling);
    const int t30 = msToSamples (fs, 30.0), t40 = msToSamples (fs, 40.0);

    if (snapNext)
    {
        snapNext = false;
        osIndex = wantOs;
        setTimeConstants();
        current = want;
        fading = hasPending = false;
        driveDbRamp.reset (driveDb (s.drive));
        mixRamp.reset (juce::jlimit (0.0f, 1.0f, s.mix * 0.01f));
        outRamp.reset (dbToGain (juce::jlimit (-24.0f, 24.0f, s.outputDb)));
        bypassRamp.reset (s.bypass ? 0.0f : 1.0f);
        emphasisRamp.reset (want.type == Type::tape ? 1.0f : 0.0f);
        preEq.depth.reset (s.eqPlace == EqPlace::pre ? 1.0f : 0.0f);
        postEq.depth.reset (s.eqPlace == EqPlace::post ? 1.0f : 0.0f);
        for (int b = 0; b < kNumBands; ++b)
        {
            const auto& band = s.bands[(size_t) b];
            bandLogFreq[(size_t) b].reset (std::log (juce::jlimit (10.0f, (float) (0.45 * fs), band.freq)));
            bandGain[(size_t) b].reset (juce::jlimit (-24.0f, 24.0f, band.gainDb));
            bandLogQ[(size_t) b].reset (std::log (juce::jlimit (0.1f, 20.0f, band.q)));
        }
        eqDirty = true;
    }

    // oversampling: fade out, switch, fade in (the latency changes with it)
    if (osPending >= 0)
    {
        if (wantOs == osIndex)
        {
            osPending = -1;
            switchFade.setTarget (1.0f, msToSamples (fs, 5.0));
        }
        else
            osPending = wantOs;
    }
    else if (wantOs != osIndex)
    {
        osPending = wantOs;
        switchFade.setTarget (0.0f, msToSamples (fs, 5.0));
    }

    if (fading)
    {
        hasPending = ! want.sameAs (current);
        if (hasPending)
            pending = want;
    }
    else if (! want.sameAs (current))
    {
        previous = current;
        current = want;
        current.env = previous.midSide == current.midSide ? previous.env : std::array<Envelope, kMaxChannels> {};
        fading = true;
        fadePos = 0.0f;
    }

    driveDbRamp.setTarget (driveDb (std::isfinite (s.drive) ? s.drive : 0.0f), t40);
    mixRamp.setTarget (std::isfinite (s.mix) ? juce::jlimit (0.0f, 1.0f, s.mix * 0.01f) : 1.0f, t30);
    outRamp.setTarget (dbToGain (std::isfinite (s.outputDb) ? juce::jlimit (-24.0f, 24.0f, s.outputDb) : 0.0f), t30);
    bypassRamp.setTarget (s.bypass ? 0.0f : 1.0f, msToSamples (fs, 15.0));
    preEq.depth.setTarget (s.eqPlace == EqPlace::pre ? 1.0f : 0.0f, t30);
    postEq.depth.setTarget (s.eqPlace == EqPlace::post ? 1.0f : 0.0f, t30);
    for (int b = 0; b < kNumBands; ++b)
    {
        const auto& band = s.bands[(size_t) b];
        const float f = std::isfinite (band.freq) ? juce::jlimit (10.0f, (float) (0.45 * fs), band.freq) : 1000.0f;
        const float g = std::isfinite (band.gainDb) ? juce::jlimit (-24.0f, 24.0f, band.gainDb) : 0.0f;
        const float q = std::isfinite (band.q) ? juce::jlimit (0.1f, 20.0f, band.q) : 0.71f;
        bandLogFreq[(size_t) b].setTarget (std::log (f), t40);
        bandGain[(size_t) b].setTarget (g, t40);
        bandLogQ[(size_t) b].setTarget (std::log (q), t40);
    }

    for (int offset = 0; offset < numSamples; offset += kChunk)
        processChunk (io, nc, offset, std::min (kChunk, numSamples - offset), s);
}

//==============================================================================
void Engine::updateEq (EqInstance& eq, bool force) noexcept
{
    const float depth = eq.depth.current;
    if (! force && juce::exactlyEqual (depth, eq.lastDepth))
        return;
    eq.lastDepth = depth;
    bool any = false;
    for (int b = 0; b < kNumBands; ++b)
    {
        const float gain = bandGain[(size_t) b].current * depth;
        eq.coeffs[(size_t) b] = Biquad::design (bandShape (b), std::exp ((double) bandLogFreq[(size_t) b].current), gain,
                                                std::exp ((double) bandLogQ[(size_t) b].current), fs);
        any = any || ! eq.coeffs[(size_t) b].isIdentity();
    }
    if (! any && eq.active)
        for (auto& ch : eq.state)
            for (auto& st : ch)
                st.reset();
    eq.active = any;
}

void Engine::runEq (EqInstance& eq, float* const* data, int nc, int len) noexcept
{
    if (! eq.active)
        return;
    for (int b = 0; b < kNumBands; ++b)
    {
        const auto& c = eq.coeffs[(size_t) b];
        if (c.isIdentity())
        {
            for (int ch = 0; ch < nc; ++ch)
                eq.state[(size_t) ch][(size_t) b].reset();
            continue;
        }
        for (int ch = 0; ch < nc; ++ch)
        {
            auto& st = eq.state[(size_t) ch][(size_t) b];
            float* x = data[ch];
            for (int i = 0; i < len; ++i)
                x[i] = st.process (c, x[i]);
            if (! st.isFinite())
                st.reset();
        }
    }
}

//==============================================================================
void Engine::processChunk (float* const* io, int nc, int offset, int len, const Settings&) noexcept
{
    // a change that waited for the running fade starts now
    if (! fading && hasPending)
    {
        hasPending = false;
        if (! pending.sameAs (current))
        {
            previous = current;
            current = pending;
            current.env = previous.midSide == current.midSide ? previous.env : std::array<Envelope, kMaxChannels> {};
            fading = true;
            fadePos = 0.0f;
        }
    }
    emphasisRamp.setTarget (current.type == Type::tape ? 1.0f : 0.0f, msToSamples (fs, kCurveFadeMs));

    float* wetPtr[kMaxChannels] = { wet[0].data(), wet[1].data() };

    // 1. input (anything that is not audio becomes silence) -> wet, the Mix's dry, and the Bypass delay
    for (int c = 0; c < nc; ++c)
    {
        const float* in = io[c] + offset;
        auto& d = delay[(size_t) c];
        for (int i = 0; i < len; ++i)
        {
            const float x = std::isfinite (in[i]) ? juce::jlimit (-kInputLimit, kInputLimit, in[i]) : 0.0f;
            wet[(size_t) c][(size_t) i] = juce::jlimit (-kWetLimit, kWetLimit, x);
            dryMix[(size_t) c][(size_t) i] = x;
            d[(size_t) ((delayWrite + i) & delayMask)] = x;
        }
        const int lat = latency[(size_t) osIndex];
        for (int i = 0; i < len; ++i)
            dry[(size_t) c][(size_t) i] = d[(size_t) ((delayWrite + i - lat) & delayMask)];
    }
    delayWrite = (delayWrite + len) & delayMask;
    const bool wantDry = osIndex > 0 && osDry[(size_t) osIndex] != nullptr && (mixRamp.current < 1.0f || mixRamp.target < 1.0f);
    if (wantDry && ! dryRunning)
    {
        osDry[(size_t) osIndex]->reset();
        dryRunning = true;
        // from a steady 100 %, the Mix waits until the filters hold real signal (about 1 to 3 ms)
        dryWarmup = mixRamp.current >= 1.0f ? 2 * latency[(size_t) osIndex] + 8 : 0;
    }
    else if (! wantDry)
    {
        dryRunning = false;
        dryWarmup = 0;
    }
    if (dryRunning)
    {
        float* dm[kMaxChannels] = { dryMix[0].data(), dryMix[1].data() };
        juce::dsp::AudioBlock<float> block (dm, (size_t) nc, (size_t) len);
        osDry[(size_t) osIndex]->processSamplesUp (block);
        osDry[(size_t) osIndex]->processSamplesDown (block);
    }

    // 2. EQ settings (both instances share the bands; each has its own depth = placement)
    bool bandsMoved = eqDirty;
    for (int b = 0; b < kNumBands; ++b)
    {
        bandsMoved = bandsMoved || bandLogFreq[(size_t) b].ramping() || bandGain[(size_t) b].ramping() || bandLogQ[(size_t) b].ramping();
        bandLogFreq[(size_t) b].advance (len);
        bandGain[(size_t) b].advance (len);
        bandLogQ[(size_t) b].advance (len);
    }
    preEq.depth.advance (len);
    postEq.depth.advance (len);
    updateEq (preEq, bandsMoved);
    updateEq (postEq, bandsMoved);
    eqDirty = false;

    runEq (preEq, wetPtr, nc, len);

    // 3. tape pre-emphasis
    const float emphasis = emphasisRamp.advance (len);
    if (! juce::exactlyEqual (emphasis, emphasisCoeffAmount))
    {
        emphasisCoeffAmount = emphasis;
        const double g = std::pow (10.0, kTapeEmphasisDb * emphasis / 20.0);
        emphasisPre = OnePole::highShelf (kTapeEmphasisHz, g, fs, false);
        emphasisDe = OnePole::highShelf (kTapeEmphasisHz, g, fs, true);
        if (emphasis <= 0.0f)
        {
            for (auto& st : emphasisPreState) st.reset();
            for (auto& st : emphasisDeState) st.reset();
        }
    }
    if (emphasis > 0.0f)
        for (int c = 0; c < nc; ++c)
            for (int i = 0; i < len; ++i)
                wet[(size_t) c][(size_t) i] = emphasisPreState[(size_t) c].process (emphasisPre, wet[(size_t) c][(size_t) i]);

    // 4. up, curve, down
    const float gDb0 = driveDbRamp.current;
    const float gDb1 = driveDbRamp.advance (len);
    if (osIndex == 0 || os[(size_t) osIndex] == nullptr)
        runVoices (wetPtr, nc, len, gDb0, gDb1);
    else
    {
        juce::dsp::AudioBlock<float> block (wetPtr, (size_t) nc, (size_t) len);
        auto up = os[(size_t) osIndex]->processSamplesUp (block);
        float* upPtr[kMaxChannels] = { up.getChannelPointer (0), nc > 1 ? up.getChannelPointer (1) : nullptr };
        runVoices (upPtr, nc, (int) up.getNumSamples(), gDb0, gDb1);
        os[(size_t) osIndex]->processSamplesDown (block);
    }

    // 5. de-emphasis, DC blocker
    for (int c = 0; c < nc; ++c)
    {
        auto& w = wet[(size_t) c];
        if (emphasis > 0.0f)
            for (int i = 0; i < len; ++i)
                w[(size_t) i] = emphasisDeState[(size_t) c].process (emphasisDe, w[(size_t) i]);
        double x1 = dcX[(size_t) c], y1 = dcY[(size_t) c];
        for (int i = 0; i < len; ++i)
        {
            const double x = w[(size_t) i];
            const double y = x - x1 + dcR * y1;
            x1 = x;
            y1 = y;
            w[(size_t) i] = (float) y;
        }
        dcX[(size_t) c] = std::isfinite (x1) ? x1 : 0.0;
        dcY[(size_t) c] = std::isfinite (y1) ? y1 : 0.0;
    }

    // 6. mix with the (latency-aligned) dry signal
    {
        const float m0 = mixRamp.current, m1 = dryWarmup > 0 ? m0 : mixRamp.advance (len);
        dryWarmup = std::max (0, dryWarmup - len);
        const float inv = 1.0f / (float) len;
        for (int c = 0; c < nc; ++c)
            for (int i = 0; i < len; ++i)
            {
                const float m = m0 + (m1 - m0) * (float) (i + 1) * inv;
                const float d = dryMix[(size_t) c][(size_t) i];
                wet[(size_t) c][(size_t) i] = d + m * (wet[(size_t) c][(size_t) i] - d);
            }
    }

    // 7. Post EQ, output gain, bypass (to the latency-aligned dry), oversampling switch fade
    runEq (postEq, wetPtr, nc, len);
    {
        const float o0 = outRamp.current, o1 = outRamp.advance (len);
        const float b0 = bypassRamp.current, b1 = bypassRamp.advance (len);
        const float f0 = switchFade.current, f1 = switchFade.advance (len);
        const float inv = 1.0f / (float) len;
        for (int c = 0; c < nc; ++c)
        {
            float* out = io[c] + offset;
            for (int i = 0; i < len; ++i)
            {
                const float t = (float) (i + 1) * inv;
                const float o = o0 + (o1 - o0) * t, b = b0 + (b1 - b0) * t, f = f0 + (f1 - f0) * t;
                const float d = dry[(size_t) c][(size_t) i];
                const float y = wet[(size_t) c][(size_t) i] * o;
                const float v = (d + b * (y - d)) * f;
                out[i] = std::isfinite (v) ? v : 0.0f;
            }
        }
    }

    // 8. the analyzer (what leaves the plug-in, mono)
    if (analyzer.active.load (std::memory_order_relaxed))
    {
        for (int i = 0; i < len; ++i)
            monoScratch[(size_t) i] = nc > 1 ? 0.5f * (io[0][offset + i] + io[1][offset + i]) : io[0][offset + i];
        analyzer.push (monoScratch.data(), len);
    }

    // the oversampling switch happens while silent
    if (osPending >= 0 && ! switchFade.ramping() && switchFade.current <= 0.0f)
    {
        switchOversampling (osPending);
        osPending = -1;
        switchFade.setTarget (1.0f, msToSamples (fs, 5.0));
    }
}

//==============================================================================
namespace
{
    template <typename Env>
    inline float shapeOne (Type type, bool harmonic, Env& e, float x, float g, float comp, int hold, float release) noexcept
    {
        if (! harmonic)
            return curve::apply (type, g * x) * comp;

        // Harmonic: the curve sees the signal's shape (x / envelope) and the envelope is put back
        const float a = std::abs (x);
        if (a >= e.value)
        {
            e.value = a;
            e.hold = hold;
        }
        else if (e.hold > 0)
            --e.hold;
        else
            e.value = std::max (a, e.value * release);
        if (e.value < 1.0e-15f)
            return 0.0f;
        return e.value * curve::apply (type, g * (x / e.value)) * comp;
    }
}

void Engine::runVoices (float* const* data, int nc, int m, float gDb0, float gDb1) noexcept
{
    if (m <= 0)
        return;
    const float g0 = dbToGain (gDb0), g1 = dbToGain (gDb1);
    const float c0 = compensation (current, gDb0), c1 = compensation (current, gDb1);
    const float p0 = fading ? compensation (previous, gDb0) : 0.0f, p1 = fading ? compensation (previous, gDb1) : 0.0f;
    const float inv = 1.0f / (float) m;

    const auto voiceSample = [nc, this] (Voice& v, float x0, float x1, float g, float comp, float& y0, float& y1) noexcept
    {
        if (v.midSide && nc > 1)
        {
            const float mid = 0.5f * (x0 + x1), side = 0.5f * (x0 - x1);
            const float ym = shapeOne (v.type, v.harmonic, v.env[0], mid, g, comp, envHold, envRelease);
            const float ys = shapeOne (v.type, v.harmonic, v.env[1], side, g, comp, envHold, envRelease);
            y0 = ym + ys;
            y1 = ym - ys;
        }
        else
        {
            y0 = shapeOne (v.type, v.harmonic, v.env[0], x0, g, comp, envHold, envRelease);
            y1 = nc > 1 ? shapeOne (v.type, v.harmonic, v.env[1], x1, g, comp, envHold, envRelease) : 0.0f;
        }
    };

    float* a = data[0];
    float* b = nc > 1 ? data[1] : nullptr;
    for (int j = 0; j < m; ++j)
    {
        const float t = (float) (j + 1) * inv;
        const float g = g0 + (g1 - g0) * t;
        const float x0 = a[j], x1 = b != nullptr ? b[j] : 0.0f;
        float y0, y1;
        voiceSample (current, x0, x1, g, c0 + (c1 - c0) * t, y0, y1);
        if (fading)
        {
            float q0, q1;
            voiceSample (previous, x0, x1, g, p0 + (p1 - p0) * t, q0, q1);
            fadePos = std::min (1.0f, fadePos + fadeStep);
            y0 = q0 + fadePos * (y0 - q0);
            y1 = q1 + fadePos * (y1 - q1);
            if (fadePos >= 1.0f)
                fading = false;
        }
        a[j] = y0;
        if (b != nullptr)
            b[j] = y1;
    }
}
}
