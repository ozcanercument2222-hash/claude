#pragma once

#include "DSP/Eq.h"
#include "DSP/Shapers.h"

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

/** SUBMARIN's signal path (one instance per plug-in; audio thread only, except the analyzer FIFO).

        in ──┬──────────────────────── delay (= oversampling latency) ───────────── dry ─┐
             └─ Pre EQ ─ tape emphasis ─ up ─ [M/S] curve [M/S] ─ down ─ de-emphasis ─ DC ─ wet ─ Mix ─ Post EQ ─ Output ─ Bypass ─ out

    - Saturation mode: the curve sees the signal itself (louder = more saturation, peaks are rounded).
    - Harmonic mode: the curve sees the signal normalised by its own envelope (instant attack, 25 ms hold,
      100 ms release) and the envelope is put back afterwards, so the same harmonics are added at any level
      and the dynamics (peaks, transients) are kept.
    - Auto Gain: make-up from GainTables, so Drive and Type change the colour, not the loudness.
    - Oversampling: JUCE half-band FIR (linear phase) with integer latency; the dry path is delayed by
      the same amount, so Mix never comb-filters. Changing it fades out and in (5 ms each).
    - Every change is smoothed or cross-faded: Drive, Mix, Output, EQ (40 ms), Type / Mode / Stereo
      (30 ms cross-fade of the two curves at the oversampled rate), EQ placement (30 ms), Bypass (15 ms). */
namespace sbm::dsp
{
constexpr int kMaxChannels = 2;
constexpr int kNumBands = 5;
constexpr int kNumOversampling = 4;          // Off, 2x, 4x, 8x
constexpr int kChunk = 128;

enum class EqPlace : int { pre = 0, post, off };

inline BandShape bandShape (int band) noexcept
{
    return band == 0 ? BandShape::lowShelf : band == kNumBands - 1 ? BandShape::highShelf : BandShape::peak;
}

struct Band
{
    float freq = 1000.0f, gainDb = 0.0f, q = 0.71f;
};

struct Settings
{
    float drive = 25.0f;                     // %
    float mix = 100.0f;                      // %
    float outputDb = 0.0f;
    Type type = Type::classic;
    bool harmonic = false;
    bool midSide = false;
    EqPlace eqPlace = EqPlace::pre;
    std::array<Band, kNumBands> bands {};
    int oversampling = 2;                    // 0 Off, 1 2x, 2 4x, 3 8x
    bool autoGain = true;
    bool bypass = false;
};

/** Single producer (audio thread) / single consumer (editor) sample FIFO; never blocks, never allocates.
    When the editor does not read, the audio thread drops samples. */
class AnalyzerFifo
{
public:
    static constexpr int kSize = 1 << 15;

    void push (const float* data, int n) noexcept;
    int pull (float* dest, int maxN) noexcept;
    void clear() noexcept;

    std::atomic<bool> active { false };      // set by the editor while the analyzer is shown

private:
    juce::AbstractFifo fifo { kSize };
    std::vector<float> buffer = std::vector<float> ((size_t) kSize, 0.0f);
};

class Engine
{
public:
    Engine();
    ~Engine();

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset() noexcept;

    /** In place; numChannels 1 or 2 (more are ignored). Any host buffer size. */
    void process (float* const* channels, int numChannels, int numSamples, const Settings&) noexcept;

    /** Latency of an oversampling choice, in samples at the session rate (0 for Off). */
    int latencySamples (int oversamplingIndex) const noexcept;
    /** The oversampling choice in use (it follows the setting after a 10 ms fade). */
    int activeOversampling() const noexcept { return osIndex; }
    double sampleRate() const noexcept { return fs; }

    AnalyzerFifo analyzer;

private:
    struct Ramp
    {
        float current = 0.0f, target = 0.0f, step = 0.0f;
        int remaining = 0;

        void reset (float v) noexcept { current = target = v; step = 0.0f; remaining = 0; }
        void setTarget (float t, int length) noexcept;
        float advance (int n) noexcept;
        bool ramping() const noexcept { return remaining > 0; }
    };

    struct Envelope
    {
        float value = 0.0f;
        int hold = 0;
    };

    struct Voice
    {
        Type type = Type::classic;
        bool harmonic = false, midSide = false, autoGain = true;
        std::array<Envelope, kMaxChannels> env {};

        bool sameAs (const Voice& o) const noexcept
        {
            return type == o.type && harmonic == o.harmonic && midSide == o.midSide && autoGain == o.autoGain;
        }
    };

    struct EqInstance
    {
        std::array<Biquad, kNumBands> coeffs {};
        std::array<std::array<BiquadState, kNumBands>, kMaxChannels> state {};
        Ramp depth;
        float lastDepth = -1.0f;
        bool active = false;
    };

    void processChunk (float* const* io, int nc, int offset, int len, const Settings&) noexcept;
    void updateEq (EqInstance&, bool force) noexcept;
    void runEq (EqInstance&, float* const* data, int nc, int len) noexcept;
    void runVoices (float* const* data, int nc, int len, float g0, float g1) noexcept;
    float compensation (const Voice&, float gainDb) const noexcept;
    void switchOversampling (int index) noexcept;
    void setTimeConstants() noexcept;

    double fs = 48000.0;
    int numCh = 2;
    bool snapNext = true;                                // the next block starts at the settings, without ramps

    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, kNumOversampling> os;
    // the Mix's dry signal goes through the same oversampling filters (up and down, nothing between),
    // so dry and wet keep the same delay and phase at every frequency and Mix never combs the highs
    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, kNumOversampling> osDry;
    bool dryRunning = false;                             // only while Mix is below 100 % (it costs as much as the wet's filters)
    int dryWarmup = 0;                                   // samples the Mix waits, coming from 100 %, until those filters are filled
    std::array<int, kNumOversampling> latency {};
    int osIndex = 2, osPending = -1;
    Ramp switchFade;                                     // 1 = running, 0 = silent while switching

    // dry path for Bypass: the input, delayed by the oversampling latency (bit for bit)
    std::array<std::vector<float>, kMaxChannels> delay;
    int delayMask = 0, delayWrite = 0;

    std::array<std::array<float, kChunk>, kMaxChannels> dry {}, dryMix {}, wet {};

    // smoothing
    Ramp driveDbRamp, mixRamp, outRamp, bypassRamp, emphasisRamp;
    std::array<Ramp, kNumBands> bandLogFreq, bandGain, bandLogQ;
    EqInstance preEq, postEq;
    bool eqDirty = true;

    // tape emphasis
    OnePole emphasisPre, emphasisDe;
    std::array<OnePoleState, kMaxChannels> emphasisPreState {}, emphasisDeState {};
    float emphasisCoeffAmount = -1.0f;

    // the curve(s): current, and the previous one while cross-fading
    Voice current, previous, pending;
    bool fading = false, hasPending = false;
    float fadePos = 1.0f, fadeStep = 0.0f;               // at the oversampled rate
    float envRelease = 0.999f;
    int envHold = 1000;

    // DC blocker on the wet path
    std::array<double, kMaxChannels> dcX {}, dcY {};
    double dcR = 0.9996;

    std::array<float, kChunk> monoScratch {};

    JUCE_DECLARE_NON_COPYABLE (Engine)
};
}
