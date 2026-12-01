#pragma once
//==============================================================================
//  VSTM Tune ses motoru (JUCE'dan bagimsiz, test edilebilir)
//
//  Akis (her ornek icin, sabit analiz adimi = 32 x seyreltme orani, ~2.9 ms):
//
//    giris --> halka tampon --> alcak geciren + seyreltme --> YIN perde algilayici
//                                                            |
//                         ton bulucu (Auto) <----------------+
//                                                            v
//                                                 PitchCorrector (hedef perde)
//                                                            |
//    perde isaretleri (her periyotta bir, korelasyonla hizali)  v
//    --------------------------------------------> TD-PSOLA sentez (tanecik ekle-topla)
//                                                            |
//    giris (L ornek gecikmeli, "dry") --------------------> MIX / bypass --> cikis
//
//  voiced <-> unvoiced gecisleri (iki farkli tanecik turu: perdeye senkron ve sabit 4 ms):
//    - unvoiced -> voiced: unvoiced (zamana hizali) akis 4 ms daha surer ve voiced akisla
//      capraz gecis yapar; ilk voiced taneciginin eksik yukselen kenari duyulmaz. Eskiden
//      iki tur arka arkaya dikiliyordu: bir periyotluk genlik cukuru asimetrik glottal
//      darbeyi yarim birakip DC'li bir tik / alcak frekans "gumlemesi" yapiyordu.
//    - voiced -> unvoiced: unvoiced tanecikler son voiced taneciginin kaynak ofsetini
//      devralir ve yarilayarak sondurur (iki kopya faz disi ust uste binmez). Yalniz
//      kaydirma kucukken (<= 0.5 yarim ses tam, >= 1.5 yarim ses hic): buyuk kaydirmada
//      icerik zaten farklidir, ofset yalnizca zaman sicramasi olur.
//
//  Gecikme sabittir (REALTIME 20 ms, kapaliyken 40 ms) ve host'a bildirilir. Mod calarken
//  degisirse motor sifirlanmaz ve icerik ne tekrarlanir ne atlanir: gercek gecikme yeni degere
//  yumusak bir rampayla (yukseltilmis kosinus) kayar. Islenmis ses PSOLA ile zamanda esnetilir
//  (perde degismez); dry / bypass ayni rampayla, ara degerlemeyle okunur (rampa boyunca hafif hiz
//  degisimi, en cok ~%1.6 / 27 ct; dry duyulmuyorsa rampa kisa). Giris gecmisi, perde analizi ve
//  bulunan ton korunur.
//  Motor blok boyutundan bagimsizdir: ayni giris her blok boyutunda ayni cikisi verir.
//
//  Otomatik ton (KeyDetector) vokalden bir TAHMINDIR ve bir kez kilitlenir; host'un yeniden
//  hazirlamasi (prepare) onu silmez. Kullanici istekleri (kilitle / yeniden analiz) UI'dan
//  kilitsiz bir posta kutusuyla gelir ve ses is parcaciginda blok basinda uygulanir.
//==============================================================================
#include "DspCommon.h"
#include <array>
#include <limits>
#include "Scales.h"
#include "PitchDetector.h"
#include "KeyDetector.h"
#include "PitchCorrector.h"

namespace vstm
{
class TuneEngine
{
public:
    struct Params
    {
        int   key = -1;                 // -1 = Auto, 0..11 = C..B
        int   scale = kMajor;
        float amount = 1.0f;            // 0..1
        float retuneMs = 15.0f;
        float humanize = 0.35f;         // 0..1
        float robotism = 0.5f;          // 0 = Robotik, 1 = Insansi
        float vibratoScale = 1.0f;      // 0..2
        float formant = 0.0f;           // semitones
        float transpose = 0.0f;         // semitones
        float mix = 1.0f;               // 0..1
        bool  active = true;            // false = bypassed
        int   range = 1;                // 0 = high voice, 1 = mid, 2 = low
        bool  customScale = false;      // true: customMask decides the allowed notes, not the scale
        uint16_t customMask = 0x0AB5;   // bit i = the note i semitones above the key (default: major)
        bool  adaptive = false;         // Adaptive correction (PitchCorrector); off = unchanged engine
        bool  followKeyChanges = false; // Auto key: opt-in modulation tracking after the lock (off = the lock stays)
        bool  peakGuard = true;         // output safety limiter (internal, not a plug-in parameter; tests switch it off)
        bool  backdateSwitch = true;    // hard tune: backdate confirmed note switches (internal; tests switch it off)
        bool  freshAnalysis = true;     // REALTIME: newest-aligned detector windows (internal; tests switch it off)
        int   rtWindow = 256;           // 1.7 experiments: REALTIME detector window, decimated samples (internal)
        bool  swingKeep = true;         // human side: keep the retune speed across a switch in a vibrato swing (internal)
        bool  vibratoBand = true;       // 1.5: Vibrato Scale scales the vibrato band only, the note decision never (internal)
        float tuningRefHz = 440.0f;     // 1.5: A4 reference; the note grid (scale, Auto Key, display) moves with it
        bool  protectConsonants = false; // 1.5: the formant shift leaves unvoiced sound (s, sh, breaths) untouched
        bool  formantFollowsTranspose = false; // 1.5: the formant moves with the transpose ("chipmunk" / "giant")
        float transitionMs = -1.0f;     // 1.5: Note Transition in ms; < 0 = automatic (ROBOTISM)
        uint16_t bypassMask = 0;        // 1.5: custom scale: degrees that pass through uncorrected (relative to key)
        float toleranceCt = 0.0f;       // 1.5: tolerance (cents) around the target, 0 = off
        float confidenceMin = 0.0f;     // 1.5: detector clarity below which the correction fades out, 0 = off
        float synthVibRateHz = 0.0f;    // 1.5: synthetic vibrato rate
        float synthVibDepthCt = 0.0f;   // 1.5: synthetic vibrato depth (cents), 0 = off
        int   octave = 0;               // 1.5: octave shift added to the transpose (-2 .. +2)
        uint16_t midiMask = 0;          // 1.5: pitch classes of the held MIDI notes (MIDI target mode); 0 = none held
        float midiMinNoteS = -1.0f;     // 1.5 notes as MIDI: shorter notes are not sent (slide passing notes, blips);
                                        // < 0 = as long as the look-ahead allows: REALTIME 8 ms, HQ 15 ms (MEASURED)
        float midiMinGapS = 0.020f;     // 1.5 notes as MIDI: a shorter break in the voice keeps the note
        int midiNote = -1;              // 1.5 MIDI perform (roadmap 49): the voice goes to this note, octave as played
        float degreeCents[12] {};       // 1.5 (roadmap 45): cents each degree (from the key's tonic) sits off the equal grid
        int scaleSteps = 0;             // 1.5 (roadmap 41): diatonic transpose in steps of the scale (-7 .. +7)
        float attackMs = -1.0f;         // 1.5 (roadmap 27): correction fade-in at a phrase start (< 0 = automatic)
        float releaseMs = 0.0f;         // 1.5 (roadmap 27): correction fade-out on a decayed note (0 = off)
        bool naturalCentre = true;      // 1.6 (P0): vibrato-free note decision on the natural side (internal switch)
        bool naturalMotion = true;      // 1.6 (P0): only the centre is corrected during a vibrato (internal switch)
        bool naturalTransition = true;  // 1.6 (P0): the automatic glide follows the singer (internal switch)
        bool octaveGuard = true;        // 1.6 (P0): a sudden octave jump of the detection is held 40 ms (internal switch)
        int naturalCentreRef = 0;       // 1.6 experiments (WavProbe): 0 = centre2, 1 = 2-pole 1.5 Hz
    };

    struct DisplayPoint
    {
        float   inMidi = 0.0f;          // detected input pitch (meaningful when voiced)
        float   outMidi = 0.0f;         // corrected output pitch
        float   deviation = 0.0f;       // input minus its target note (semitones, before transpose)
        int16_t note = -1;              // target note incl. transpose, -1 = none
        uint8_t flags = 0;
        float   analysisDelay = 0.0f;   // seconds: the analysed audio is centred this long before the hop (tests, logs)
        float   clarity = 0.0f;         // detector clarity of this hop, 1 - CMND minimum (tests, logs)
    };
    enum : uint8_t { kVoiced = 1, kNoteChange = 2, kSettled = 4 };

    /** The latency in samples. HQ: 40 ms. REALTIME (1.7: by vocal range, 20 ms in every earlier version): Soprano /
        Alto 13 ms, Tenor 15 ms, Bass / Baritone 17 ms. A grain needs about two periods of the voice ahead of it;
        these are the shortest values at which each range sounds at least as clean as 1.6 did at 20 ms (MEASURED,
        null / shift / hard-tune renders of 145 recordings, docs/1.7.0). */
    static int latencyFor (double sampleRate, bool realtime, int range = 1) noexcept
    {
        static constexpr double kRealtimeSeconds[3] = { 0.013, 0.015, 0.017 };
        return (int) std::lround (sampleRate * (realtime ? kRealtimeSeconds[std::clamp (range, 0, 2)] : 0.040));
    }

    /** Tests and experiments: a fixed REALTIME latency in ms instead of the range's (0 = the range's, the
        default). Call before prepare(). */
    void setRealtimeLatencyMs (double ms) noexcept { rtLatencyMs = ms <= 0.0 ? 0.0 : std::clamp (ms, 4.0, 40.0); }

    /** 1.7 LIVE prototype (tests only): REALTIME analysis, but the voice is shifted by reading the input at a
        different speed with pitch-synchronous jumps instead of PSOLA grains, so the output needs no input
        ahead of it: the reported latency is `ms` (the real delay moves between that and one period more).
        Call before prepare(). */
    void setLiveMode (bool on, double ms = 1.0) noexcept { liveMode = on; liveLatencyMs = std::clamp (ms, 0.1, 10.0); }
    int64_t getLiveJumps() const noexcept { return liveJumps; }
    void setLiveSmoothing (double seconds) noexcept
    {
        liveSmoothS = std::clamp (seconds, 0.00005, 0.05);
        liveSmoothCoef = 1.0 - std::exp (-1.0 / (liveSmoothS * sr));
    }
    void setLivePrediction (double k) noexcept      { livePredict = std::clamp (k, 0.0, 2.0); }
    void setLiveJumpSpan (double span) noexcept         { liveJumpSpan = std::clamp (span, 0.02, 0.25); }
    void setLiveCrossfade (double periods) noexcept     { liveXfadePeriods = std::clamp (periods, 0.1, 2.0); }
    /** Experiments (tests / WavProbe), before prepare(): the LIVE formant path's envelope analysis. Negative values
        keep the current setting. order 8..32, floor = white-noise floor under the analysed power (dB), window (ms),
        bandwidth = pole radius factor per order (1 = none), pre = pre-emphasis corner (Hz, 0 = off). */
    void setLiveFormantAnalysis (int order, double floorDb, double windowMs, double bandwidth, double preHz) noexcept
    {
        if (order >= 0)     lpcOrder = std::clamp (order, 8, kLpcMax);
        if (floorDb >= 0.0) lpcFloor = std::pow (10.0, -floorDb / 10.0);
        if (windowMs > 0.0) lpcWinMs = std::clamp (windowMs, 5.0, 80.0);
        if (bandwidth > 0.0) lpcBw = std::clamp (bandwidth, 0.9, 1.0);
        if (preHz >= 0.0)   lpcPreHz = std::min (preHz, 2000.0);
    }
    /** Experiments: the poles widened further by beta * F0 while voiced (0 = off); interpolate: the envelope glides
        between analyses (reflection coefficients blended per 16 samples) instead of switching. */
    void setLiveFormantSmoothing (double beta, bool interpolate) noexcept
    {
        lpcBwF0 = std::clamp (beta, 0.0, 4.0);
        lpcInterp = interpolate;
    }
    /** Experiments: one-pole smoothing of the reflection coefficients from frame to frame (0 = none). */
    void setLiveFormantFrameSmoothing (double a, double changeDb = -1.0) noexcept
    {
        lpcKSmooth = std::clamp (a, 0.0, 0.95);
        if (changeDb >= 0.0)
            lpcKChangeDb = changeDb;
    }
    /** Experiments, before prepare(): the synthesis envelope follows a gliding content position pulled towards
        the read head with this time constant (ms, 0 = the read head itself). */
    void setLiveFormantGlide (double ms) noexcept      { lpcSPullMs = std::clamp (ms, 0.0, 100.0); }
    /** 1.8 LIVE: keep the formants in place while transposing (LPC whitening + recolouring, see liveResidual).
        Off by default: MEASURED it halves the formant shift but costs some periodicity (between-harmonic noise
        +1 to +3 dB) and the measured pitch of the transposed output is less precise (p95 +2.4 ct); pending a
        blind listening decision. Off: the plain read, bit-identical to before. */
    void setLiveFormantPreserve (bool on) noexcept     { liveFormantEnabled = on; }
    /** Experiments, before prepare(): crossover frequency to the plain read (Hz, 0 = none). */
    void setLiveFormantCrossover (double hz) noexcept   { lpcXoverHz = std::max (0.0, hz); }
    /** Experiments: the envelope analysis every `hops` analysis hops. */
    void setLiveFormantAnalysisRate (int hops) noexcept { lpcEvery = std::max (1, hops); }
    /** Experiments: a fixed Butterworth low-pass on the residual (Hz; 0 = automatic by the transpose; order 4 or 8). */
    void setLiveFormantResidualLowpass (double hz, int order) noexcept
    {
        lpcResLpHz = std::max (0.0, hz);
        lpcResLpOrder = order >= 8 ? 8 : 4;
    }
    /** Experiments, before prepare(): the formant path's level lock time constant (ms, 0 = off). */
    void setLiveFormantLevelLock (double ms) noexcept   { liveLockMs = std::clamp (ms, 0.0, 200.0); }
    /** Tests: mean and largest real delay of the LIVE output (samples), over voiced output. */
    double getLiveMeanDelay() const noexcept        { return liveDelayN > 0 ? liveDelaySum / (double) liveDelayN : 0.0; }
    double getLiveMaxDelay() const noexcept         { return liveDelayMax; }
    /** Tests: the real delay of the voiced LIVE output that `p` (0..1) of it stays under, in ms (0.25 ms steps). */
    double getLiveDelayPercentileMs (double p) const noexcept
    {
        int64_t total = 0;
        for (auto c : liveDelayHist) total += c;
        if (total == 0) return 0.0;
        const auto want = (int64_t) std::ceil (p * (double) total);
        int64_t run = 0;
        for (int i = 0; i < kLiveHistBins; ++i)
            if ((run += liveDelayHist[(size_t) i]) >= want)
                return 0.25 * (i + 1);
        return 0.25 * kLiveHistBins;
    }

    int latencyNow (bool rt) const noexcept
    {
        if (rt && liveMode)
            return std::max (4, (int) std::lround (sr * liveLatencyMs / 1000.0));
        if (rt && rtLatencyMs > 0.0)
            return (int) std::lround (sr * rtLatencyMs / 1000.0);
        return latencyFor (sr, rt, params.range);
    }

    void prepare (double sampleRate, bool realtimeMode)
    {
        sr = sampleRate;
        decim = std::max (1, (int) std::lround (sr / 11025.0));
        hop = 32 * decim;
        realtime = realtimeMode;
        latency = latencyNow (realtime);
        unvoicedHop = std::max (32.0, std::round (sr * 0.004));
        liveSmoothCoef = 1.0 - std::exp (-1.0 / (liveSmoothS * sr));

        for (auto& b : in)  b.assign ((size_t) kRing, 0.0f);
        for (auto& b : acc) b.assign ((size_t) kRing, 0.0f);
        for (auto& b : accU) b.assign ((size_t) kRing, 0.0f);
        xfade.assign ((size_t) kRing, -1.0f);
        monoLp.assign ((size_t) kRing, 0.0f);
        marks.assign ((size_t) kMarkRing, Mark {});
        // 1.8 LIVE formant preservation: residual rings, the analysis window (25 ms Hann) and its frame buffer;
        // sized here so the audio thread never allocates
        for (auto& b : res) b.assign ((size_t) kRing, 0.0f);
        {
            const int W = std::max (64, (int) std::lround (lpcWinMs / 1000.0 * sr));
            lpcWin.assign ((size_t) W, 0.0f);
            lpcBuf.assign ((size_t) W, 0.0f);
            for (int i = 0; i < W; ++i)
                lpcWin[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * (i + 0.5) / W));
        }
        liveFormantFade = 1.0f / (float) std::max (1.0, 0.010 * sr);
        lpcMu = lpcPreHz > 0.0 ? (float) std::exp (-2.0 * kPi * lpcPreHz / sr) : 0.0f;   // pre-emphasis, same corner at every rate
        lpcResLpN = 0;
        lpcResLpTranspose = -1000.0f;                          // designed when the path switches on
        lpcSPull = lpcSPullMs > 0.0 ? 1.0 - std::exp (-1.0 / (lpcSPullMs / 1000.0 * sr)) : 0.0;
        lpcXoverN = lpcXoverHz > 0.0 && lpcXoverHz < 0.4 * sr ? 2 : 0;
        for (int ch = 0; ch < 2; ++ch)
            for (int k = 0; k < 2; ++k)
            {
                lpcXoverLp[ch][k].setLowpass (sr, std::max (1.0, lpcXoverHz), 0.70710678);
                lpcXoverHp[ch][k].setHighpass (sr, std::max (1.0, lpcXoverHz), 0.70710678);
                lpcXoverPlain[ch][k].setLowpass (sr, std::max (1.0, lpcXoverHz), 0.70710678);
                lpcXoverLp[ch][k].reset(); lpcXoverHp[ch][k].reset(); lpcXoverPlain[ch][k].reset();
            }
        liveLockCoef = liveLockMs > 0.0 ? 1.0 - std::exp (-1.0 / (liveLockMs / 1000.0 * sr)) : 0.0;
        liveLockGainCoef = liveLockMs > 0.0 ? 1.0 - std::exp (-4.0 / (liveLockMs / 1000.0 * sr)) : 0.0;

        detector.prepare (sr, decim);
        detector.setNewestAligned (realtime && params.freshAnalysis);
        detector.setWindow (realtime ? params.rtWindow : 256);
        const double fc = 0.30 * sr / decim;
        aa1.setLowpass (sr, fc, 0.5412);
        aa2.setLowpass (sr, fc, 1.3066);

        levelPowCoef = 1.0f - std::exp (-1.0f / (0.05f * (float) sr));
        levelGainCoef = 1.0f - std::exp (-1.0f / (0.03f * (float) sr));
        levelFastCoef = 1.0f - std::exp (-1.0f / (0.01f * (float) sr));
        levelDownCoef = 1.0f - std::exp (-1.0f / (0.001f * (float) sr));
        peakBlockLen = std::max (1, (int) std::lround (0.005 * sr));
        levelMinCount = (int) std::lround (0.02 * sr);

        applyRange();
        reset();                        // the key analysis (evidence and lock) is kept: it does not depend on the rate
    }

    /** REALTIME (20 ms) <-> HQ (40 ms) while audio runs. Called on the audio thread at a block
        boundary. The reported latency changes at once (the host compensates it); the real delay of
        the output glides to it, so no input is repeated or skipped (1.0 / 1.1 faded out, jumped the
        content by 20 ms and faded in). The synthesis keeps its own fixed time axis (accLatency): the
        offset D between that axis and the content time ramps along a raised cosine. Voiced grains pick
        their source marks along the moving content time (a PSOLA time-stretch: the pitch does not
        change), unvoiced grains follow it, and the dry signal is read at the same moving position
        (interpolated). The ramp takes kRampWetSeconds when only the processed voice is heard (MIX
        100 %, not bypassed) and kRampDrySeconds when the dry is heard: reading the dry at a moving
        position changes its speed by at most (pi/2) x 20 ms / 2 s = 1.6 % (27 ct). A switch during a
        ramp starts a new ramp from where the delay is. Analysis, marks, the input history and the key
        are kept. No allocation, no reset. */
    void setRealtime (bool shouldBeRealtime) noexcept
    {
        if (shouldBeRealtime == realtime)
            return;
        realtime = shouldBeRealtime;
        detector.setNewestAligned (realtime && params.freshAnalysis);   // analysis ~10 ms fresher in REALTIME (1.3)
        detector.setWindow (realtime ? params.rtWindow : 256);
        retargetLatency();
    }

    /** The output's delay glides to latencyNow() (REALTIME <-> HQ, 1.7: a vocal range change in REALTIME). */
    void retargetLatency() noexcept
    {
        latency = latencyNow (realtime);
        const int64_t tNow = nIn - accLatency;                  // the next output sample on the synthesis axis
        const double dNow = contentOffset ((double) tNow);
        rampFrom = dNow;
        rampTo = (double) (latency - accLatency);
        rampStart = tNow;
        const bool dryHeard = ! (params.active && params.mix >= 0.999f && mixSmooth >= 0.999f && wetSmooth >= 0.999f);
        const double full = std::max (1.0, (double) std::abs (latencyNow (true) - latencyNow (false)));
        rampLen = std::max (1.0, std::round (sr * (dryHeard ? kRampDrySeconds : kRampWetSeconds) * std::abs (rampTo - rampFrom) / full));
        ramping = std::abs (rampTo - rampFrom) > 1.0e-9;
    }

    /** True while the output's delay is still gliding to a new latency (tests, display). */
    bool isLatencyRamping() const noexcept  { return ramping; }

    //------------------------------------------------------------ Auto key requests (any thread)
    /** Lock the automatic key to `key` (0..11) now: "Lock now", "Use the suggested key", a restored
        session. conf = the confidence shown / saved with it. Applied at the next block. */
    void requestKeyLock (int key, float conf) noexcept
    {
        if (key < 0 || key > 11)
            return;
        keyRequestConf.store (std::isfinite (conf) ? clamp01 (conf) : 0.0f, std::memory_order_relaxed);
        keyRequest.store (key, std::memory_order_release);
    }
    /** Forget the evidence and the lock and listen again ("Re-analyze"). Applied at the next block. */
    void requestKeyReanalyze() noexcept     { keyRequest.store (kKeyReanalyze, std::memory_order_release); }

    /** What a saved session should hold: a lock request that has not reached the audio thread yet
        counts (a host may save right after restoring a session, before any audio ran). */
    int getKeyLockForState() const noexcept
    {
        const int r = keyRequest.load (std::memory_order_acquire);
        if (r >= 0) return r;
        if (r == kKeyReanalyze) return -1;
        return detectedKey.load();
    }
    float getKeyConfidenceForState() const noexcept
    {
        const int r = keyRequest.load (std::memory_order_acquire);
        if (r >= 0) return keyRequestConf.load (std::memory_order_relaxed);
        if (r == kKeyReanalyze || detectedKey.load() < 0) return 0.0f;
        return keyConfidence.load();
    }

    int getLatencySamples() const noexcept  { return latency; }
    bool isRealtime() const noexcept        { return realtime; }
    double getHopSeconds() const noexcept   { return hop / sr; }

    void reset()
    {
        for (auto& b : in)  std::fill (b.begin(), b.end(), 0.0f);
        for (auto& b : acc) std::fill (b.begin(), b.end(), 0.0f);
        for (auto& b : accU) std::fill (b.begin(), b.end(), 0.0f);
        std::fill (xfade.begin(), xfade.end(), -1.0f);
        std::fill (monoLp.begin(), monoLp.end(), 0.0f);
        aa1.reset(); aa2.reset();
        detector.reset();
        tracker.reset();
        corrector.reset();

        nIn = 0;
        decPhase = 0;
        markHead = markCount = 0;
        lastMarkPos = -unvoicedHop;
        lastMarkVoiced = false;
        curVoiced = false;
        curPeriod = 0.0;
        lastInMidi = 60.0f;
        recCount = 0;
        recWrite = 0;
        sNext = 0.0;
        lastS = -1.0e9;
        lastGrainSrc = -1.0e9;
        usedMarkPos = -1.0e9;
        liveInit = false;
        liveXLeft = 0;
        liveRatio = 1.0;
        liveSeenRecs = liveSeenMarks = -1;
        for (auto& b : res) std::fill (b.begin(), b.end(), 0.0f);
        lpcHead = lpcCount = 0;
        lpcHops = 0;
        for (auto& s : lpcY) std::fill (std::begin (s), std::end (s), 0.0f);
        lpcYPos = 0;
        for (auto& s : lpcXp) std::fill (std::begin (s), std::end (s), 0.0f);
        lpcXpPos = 0;
        lpcDe[0] = lpcDe[1] = 0.0f;
        liveFormantOn = false;
        liveFormantMix = liveXoverMix = 0.0f;
        liveFormantWarm = 0;
        liveJumps = 0;
        liveDelaySum = liveDelayMax = 0.0;
        liveDelayN = 0;
        liveDelayHist.fill (0);
        lastGrainVoiced = false;
        lastSrcOffset = 0.0;
        lastHOut = 0.0;
        tailActive = false;
        xfadeArmed = false;
        tailNext = tailLast = tailOffset = 0.0;
        xfadeEnd = -1;
        planValid = false;
        mixSmooth = params.mix;
        wetSmooth = params.active ? 1.0f : 0.0f;
        accLatency = latency;
        rampFrom = rampTo = 0.0;
        rampStart = 0;
        rampLen = 1.0;
        ramping = false;
        lagNow = (double) latency;
        levelGain = 1.0f;
        guardGain = 1.0f;
        guardHoldLeft = 0;
        levelPd = levelPv = levelFd = levelFv = 0.0f;
        std::fill (std::begin (peakD), std::end (peakD), 0.0f);
        std::fill (std::begin (peakV), std::end (peakV), 0.0f);
        peakDNow = peakVNow = 0.0f;
        peakPos = 0;
        levelCount = 0;
        levelHeld = levelActive ? levelPrior (params.formant - params.transpose) : 1.0f;
        currentNote.store (-1);
        currentVoiced.store (false);
        noteEvHead = noteEvCount = 0;
        midiCand = midiSent = -1;
        midiCandStart = midiLeave = 0.0;
        midiAway = false;
    }

    /** A value that is not a number (damaged preset / session, broken host) keeps the last good one;
        everything is limited to ranges that keep grain sizes and gains sane (the plugin's own ranges
        lie inside them, so normal values pass unchanged). */
    void setParams (const Params& requested) noexcept
    {
        Params p = requested;
        auto keep = [] (float v, float last, float lo, float hi) { return std::isfinite (v) ? std::clamp (v, lo, hi) : last; };
        p.amount       = keep (p.amount,       params.amount,         0.0f,    1.0f);
        p.retuneMs     = keep (p.retuneMs,     params.retuneMs,       0.0f, 1000.0f);
        p.humanize     = keep (p.humanize,     params.humanize,       0.0f,    1.0f);
        p.robotism     = keep (p.robotism,     params.robotism,       0.0f,    1.0f);
        p.vibratoScale = keep (p.vibratoScale, params.vibratoScale,   0.0f,    4.0f);
        p.formant      = keep (p.formant,      params.formant,      -24.0f,   24.0f);
        p.transpose    = keep (p.transpose,    params.transpose,    -24.0f,   24.0f);
        p.tuningRefHz  = keep (p.tuningRefHz,  params.tuningRefHz,  400.0f,  480.0f);
        p.transitionMs = keep (p.transitionMs, params.transitionMs,  -1.0f, 1000.0f);
        p.toleranceCt  = keep (p.toleranceCt,  params.toleranceCt,    0.0f,  100.0f);
        p.confidenceMin = keep (p.confidenceMin, params.confidenceMin, 0.0f,   1.0f);
        p.synthVibRateHz = keep (p.synthVibRateHz, params.synthVibRateHz, 0.0f, 12.0f);
        p.synthVibDepthCt = keep (p.synthVibDepthCt, params.synthVibDepthCt, 0.0f, 200.0f);
        p.octave = std::clamp (p.octave, -2, 2);
        if (p.octave != 0)                       // 1.5 (roadmap 35): octave shift on top of the transpose, up to +-24 st
            p.transpose = std::clamp (p.transpose + 12.0f * (float) p.octave, -24.0f, 24.0f);
        if (p.formantFollowsTranspose)          // 1.5 (roadmap 34): formant + transpose as one creative shift
            p.formant = std::clamp (p.formant + p.transpose, -24.0f, 24.0f);
        p.mix          = keep (p.mix,          params.mix,            0.0f,    1.0f);
        p.customMask = (uint16_t) (p.customMask & 0x0fff);
        p.bypassMask = (uint16_t) (p.bypassMask & 0x0fff);
        p.midiMask = (uint16_t) (p.midiMask & 0x0fff);
        p.midiMinNoteS = keep (p.midiMinNoteS, params.midiMinNoteS, -1.0f, 0.2f);
        p.midiMinGapS = keep (p.midiMinGapS, params.midiMinGapS, 0.0f, 0.2f);
        p.midiNote = std::clamp (p.midiNote, -1, 127);
        p.scaleSteps = std::clamp (p.scaleSteps, -7, 7);
        p.attackMs = keep (p.attackMs, params.attackMs, -1.0f, 1000.0f);
        p.releaseMs = keep (p.releaseMs, params.releaseMs, 0.0f, 2000.0f);
        for (int d = 0; d < 12; ++d)
            p.degreeCents[d] = keep (p.degreeCents[d], params.degreeCents[d], -100.0f, 100.0f);
        detector.setNewestAligned (realtime && p.freshAnalysis);
        p.rtWindow = std::clamp (p.rtWindow, 64, 256);
        detector.setWindow (realtime ? p.rtWindow : 256);
        if (p.key < -1 || p.key > 11) p.key = -1;
        p.scale = std::clamp (p.scale, 0, (int) kNumScales - 1);
        p.range = std::clamp (p.range, 0, 2);

        const bool rangeChanged = p.range != params.range;
        params = p;
        if (rangeChanged)
        {
            applyRange();
            if (realtime && latencyNow (true) != latency)
                retargetLatency();                      // 1.7: the REALTIME latency follows the vocal range
        }

        const bool shifting = std::abs (p.transpose) >= 0.5f || std::abs (p.formant) >= 0.05f;
        if (shifting && ! levelActive)
        {
            levelPd = levelPv = 0.0f;           // new measurement; start from the typical value
            levelCount = 0;
            levelHeld = levelPrior (p.formant - p.transpose);
        }
        levelActive = shifting;
        levelUp = shifting && p.formant - p.transpose < -0.5f;
    }

    /** In-place processing of up to two channels. */
    void process (float* const* channels, int numChannels, int numSamples) noexcept
    {
        const int nc = std::min (2, std::max (1, numChannels));
        numCh = nc;
        applyKeyRequest();
        const float smoothCoef = 1.0f - std::exp (-1.0f / (0.02f * (float) sr));
        const float guardRelease = 1.0f - std::exp (-1.0f / (kGuardReleaseSeconds * (float) sr));
        const int guardHold = (int) std::lround (kGuardHoldSeconds * sr);
        const float wetTarget = params.active ? 1.0f : 0.0f;
        if (! std::isfinite (mixSmooth)) mixSmooth = params.mix;      // never stay stuck on a bad value
        if (! std::isfinite (wetSmooth)) wetSmooth = wetTarget;

        for (int i = 0; i < numSamples; ++i)
        {
            // ---- input
            float mono = 0.0f;
            for (int ch = 0; ch < nc; ++ch)
            {
                const float x = sanitize (channels[ch][i]);
                in[(size_t) ch][(size_t) (nIn & kMask)] = x;
                mono += x;
            }
            mono /= (float) nc;
            // 1.8 LIVE formant preservation: on while transposing (and until it has faded out)
            {
                const bool liveNow = liveMode && realtime;
                if (! liveNow && liveFormantOn)
                {
                    liveFormantOn = false;                     // LIVE left: nothing of it is played any more
                    liveFormantMix = liveXoverMix = 0.0f;
                }
                if (liveNow && ! liveFormantOn && liveFormantWanted())
                {
                    liveFormantOn = true;
                    liveFormantWarm = 0;
                    for (auto& s : lpcY) std::fill (std::begin (s), std::end (s), 0.0f);
                    lpcDe[0] = lpcDe[1] = 0.0f;
                    liveLockPp = liveLockPf = 0.0;
                    liveLockGain = 1.0;
                    liveUpdateResidualLowpass (true);
                    lpcHead = lpcCount = 0;                    // no stale frame from an earlier use is blended in
                    lpcSPos = livePos;
                    liveXoverMix = 0.0f;
                    for (int ch = 0; ch < 2; ++ch)
                        for (int k = 0; k < 2; ++k)
                        {
                            lpcXoverLp[ch][k].reset();
                            lpcXoverHp[ch][k].reset();
                            lpcXoverPlain[ch][k].reset();
                        }
                    lpcHops = 0;
                    lpcWBlock = lpcSBlock = -1;
                    // the pre-emphasized history the whitening filter needs, from the input ring
                    for (int ch = 0; ch < nc; ++ch)
                        for (int j = 1; j < kLpcRing; ++j)
                        {
                            const int64_t k = nIn - j;
                            lpcXp[ch][(lpcXpPos - j) & (kLpcRing - 1)] = in[(size_t) ch][(size_t) (k & kMask)]
                                                                        - lpcMu * in[(size_t) ch][(size_t) ((k - 1) & kMask)];
                        }
                    liveLpcAnalyse (nc);
                }
                if (liveFormantOn)
                {
                    if (params.transpose != lpcResLpTranspose)
                        liveUpdateResidualLowpass (false);
                    liveResidual (nc);
                }
            }
            const float lp = aa2.process (aa1.process (mono));
            monoLp[(size_t) (nIn & kMask)] = lp;
            if (++decPhase >= decim)
            {
                decPhase = 0;
                detector.pushDecimated (lp);
            }
            ++nIn;

            if (nIn % hop == 0)
            {
                analysisHop();
                if (liveFormantOn && ++lpcHops >= lpcEvery)
                {
                    lpcHops = 0;
                    liveLpcAnalyse (nc);                       // every 2nd hop (~6 ms), from the next sample on
                }
            }

            // ---- output (synthesis axis position t = nIn - 1 - accLatency; the content it shows is
            //      t - D, D = 0 unless the latency changed while playing, see setRealtime())
            const int64_t t = nIn - 1 - accLatency;
            double dOff = rampTo;
            if (ramping)
            {
                dOff = contentOffset ((double) t);
                if ((double) t >= (double) rampStart + rampLen)
                    ramping = false;                         // settled on rampTo
            }
            lagNow = (double) accLatency + dOff;
            mixSmooth += (params.mix - mixSmooth) * smoothCoef;
            wetSmooth += (wetTarget - wetSmooth) * smoothCoef;
            const float wetGain = mixSmooth * wetSmooth;

            if (t < 0)
            {
                for (int ch = 0; ch < nc; ++ch)
                    channels[ch][i] = 0.0f;
                continue;
            }

            const size_t ti = (size_t) (t & kMask);
            const float vg = levelGain;          // level of the shifted voice (exactly 1 without transpose / formant)
            float dryPow = 0.0f, voicedPow = 0.0f, dryPeak = 0.0f, voicedPeak = 0.0f;
            bool onlyVoiced = false;
            float dryCh[2] = { 0.0f, 0.0f }, wetCh[2] = { 0.0f, 0.0f };
            if (liveMode && realtime)
            {
                // 1.7 LIVE prototype: no grains, the read heads (see liveAdvance); the marks follow the newest
                // input on every sample, not only at the analysis hops, so the pitch at the read head is fresh
                generateMarks();
                liveAdvance();
                for (int ch = 0; ch < nc; ++ch)
                {
                    dryCh[ch] = std::abs (dOff) > 0.0 ? dryAt (ch, (double) t - dOff) : in[(size_t) ch][ti];
                    wetCh[ch] = liveSample (ch);
                }
                if (liveFormantOn)
                {
                    // the shifted residual with the envelope of the content being played put back; faded in once
                    // 30 ms of residual exist behind the read head, out when the transpose is gone
                    {
                        // the synthesis envelope follows a content position that glides (no period jumps)
                        if (lpcSPull > 0.0)
                        {
                            lpcSPos += liveRatio;
                            lpcSPos += (livePos - lpcSPos) * lpcSPull;
                            lpcSPos = std::min (lpcSPos, (double) (nIn - 1));
                        }
                        else
                            lpcSPos = livePos;
                        const auto pos = (int64_t) std::floor (lpcSPos);
                        const int64_t block = pos - (((pos % kLpcBlock) + kLpcBlock) % kLpcBlock);
                        if (block != lpcSBlock)
                        {
                            lpcCoefFor (block, lpcSCoef);
                            lpcSBlock = block;
                        }
                    }
                    float yCh[2] = { 0.0f, 0.0f };
                    double pp = 0.0, pf = 0.0;
                    for (int ch = 0; ch < nc; ++ch)
                    {
                        const float u = liveSynth (ch, liveResidualSample (ch));
                        lpcY[ch][lpcYPos] = u;
                        float y = u + lpcMu * lpcDe[ch];                  // de-emphasis
                        if (! std::isfinite (y) || std::abs (y) > 1.0e4f)
                            y = 0.0f;
                        lpcDe[ch] = y;
                        yCh[ch] = y;
                        pp += (double) wetCh[ch] * wetCh[ch];
                        pf += (double) y * y;
                    }
                    // level lock: the envelope model can leave a harmonic in one of its valleys (short level dips);
                    // the plain read of the same content has the right level, so the short-term power follows it
                    float lock = 1.0f;
                    if (liveLockCoef > 0.0)
                    {
                        liveLockPp += (pp - liveLockPp) * liveLockCoef;
                        liveLockPf += (pf - liveLockPf) * liveLockCoef;
                        const double target = std::clamp (std::sqrt ((liveLockPp + 1.0e-12) / (liveLockPf + 1.0e-12)), 0.5, 2.0);
                        liveLockGain += (target - liveLockGain) * liveLockGainCoef;
                        lock = (float) liveLockGain;
                    }
                    for (int ch = 0; ch < nc; ++ch)
                    {
                        const float kept = lock * yCh[ch], plain = wetCh[ch];
                        float voice = kept, ref = plain;
                        if (lpcXoverN > 0)
                        {
                            // Linkwitz-Riley crossover: the formant-kept voice below, the plain read above (the
                            // envelope matters below ~6 kHz; above it the plain read stays clean at sound changes).
                            // The plain reference it fades from is the plain read through the same crossover (an
                            // allpass), itself faded in from the untouched read while the path warms up / ends.
                            float lo = kept, hiP = plain, loP = plain;
                            for (int k = 0; k < 2; ++k)
                            {
                                lo = lpcXoverLp[ch][k].process (lo);
                                hiP = lpcXoverHp[ch][k].process (hiP);
                                loP = lpcXoverPlain[ch][k].process (loP);
                            }
                            voice = lo + hiP;
                            ref = plain + liveXoverMix * (loP + hiP - plain);
                        }
                        wetCh[ch] = ref + liveFormantMix * (voice - ref);
                    }
                    lpcYPos = (lpcYPos + 1) & (kLpcRing - 1);
                    const bool want = liveFormantWanted();
                    const int warmNeed = (int) (0.03 * sr);
                    if (want)
                    {
                        if (lpcXoverN > 0)
                            liveXoverMix = std::min (1.0f, liveXoverMix + liveFormantFade);
                        if (liveFormantWarm <= warmNeed)
                            ++liveFormantWarm;
                        else
                            liveFormantMix = std::min (1.0f, liveFormantMix + liveFormantFade);
                    }
                    else if (liveFormantMix > 0.0f)
                        liveFormantMix = std::max (0.0f, liveFormantMix - liveFormantFade);
                    else
                    {
                        liveXoverMix = std::max (0.0f, liveXoverMix - liveFormantFade);
                        if (liveXoverMix <= 0.0f)
                            liveFormantOn = false;                 // back to the untouched read, nothing left to fade
                    }
                }
                liveEndSample();
                pruneMarks (t);
            }
            else
            {
            placeGrains (t);
            const float xf = xfade[ti];          // < 0: plain sum, else unvoiced -> voiced crossfade
            xfade[ti] = -1.0f;
            onlyVoiced = xf < 0.0f;
            for (int ch = 0; ch < nc; ++ch)
            {
                float& v = acc[(size_t) ch][ti];
                float& u = accU[(size_t) ch][ti];
                const float dry = std::abs (dOff) > 0.0 ? dryAt (ch, (double) t - dOff) : in[(size_t) ch][ti];
                dryPow += dry * dry;
                voicedPow += v * v;
                dryPeak = std::max (dryPeak, std::abs (dry));
                voicedPeak = std::max (voicedPeak, std::abs (v));
                onlyVoiced = onlyVoiced && ! (std::abs (u) > 0.0f);            // no unvoiced grain here
                const float vv = v * vg;
                dryCh[ch] = dry;
                wetCh[ch] = xf < 0.0f ? vv + u : u + xf * (vv - u);
                v = u = 0.0f;
            }
            }

            // Output safety limiter on the processed voice (1.3, P0 peak safety). PSOLA can raise peaks
            // above the dry ones (grains overlapping in phase, transpose / formant) and 1.2 had no
            // protection: a hot vocal could leave the plug-in above 0 dBFS. Zero latency (the reported
            // latency does not change): instant attack, 10 ms hold, 80 ms release, stereo-linked,
            // ceiling -1 dBFS (sample peak). It acts on the processed signal before MIX, so bypass and
            // the dry part of a mix stay exactly the input; below the ceiling the gain is exactly 1 and
            // the output is bit-identical to an unguarded one.
            float g = 1.0f;
            if (params.peakGuard)
            {
                const float pk = std::max (std::abs (wetCh[0]), nc > 1 ? std::abs (wetCh[1]) : 0.0f);
                if (pk > kGuardCeiling && std::isfinite (pk))
                {
                    const float need = kGuardCeiling / pk;
                    if (need < guardGain)
                        guardGain = need;
                    guardHoldLeft = guardHold;
                }
                else if (guardGain < 1.0f)
                {
                    if (guardHoldLeft > 0)
                        --guardHoldLeft;
                    else
                    {
                        guardGain += (1.0f - guardGain) * guardRelease;
                        if (guardGain > 0.99999f)
                            guardGain = 1.0f;
                    }
                }
                g = guardGain;
                guardMin = std::min (guardMin, guardGain);
            }
            for (int ch = 0; ch < nc; ++ch)
            {
                float wet = g < 1.0f ? wetCh[ch] * g : wetCh[ch];
               #if VSTM_TEST_HOOKS
                if (testNonFinite > 0)
                {
                    wet = std::numeric_limits<float>::quiet_NaN();
                    if (ch == nc - 1)
                        --testNonFinite;
                }
               #endif
                // 1.5 fail-safe (roadmap item 80): a processed sample that is not a finite number never
                // reaches the host; the dry sample goes out in its place. The input is sanitised and no
                // fuzz / sanitizer run has produced one, so this is a last line of defence: for finite
                // samples nothing changes.
                if (! std::isfinite (wet))
                {
                    wet = dryCh[ch];
                    failSafeSamples.fetch_add (1, std::memory_order_relaxed);
                }
                channels[ch][i] = dryCh[ch] + wetGain * (wet - dryCh[ch]);
            }
            if (! liveMode && (levelActive || std::abs (vg - 1.0f) > 0.0f))
                updateLevelGain (onlyVoiced && voicedPow > 0.0f, dryPow, voicedPow, dryPeak, voicedPeak);
        }
    }

    //==========================================================================
    //  read by the UI thread
    SpscQueue<DisplayPoint, 4096> display;
    std::atomic<int>   detectedKey { -1 };          // Auto: locked tonic, -1 = not locked
    std::atomic<int>   keyCandidate { -1 };         // Auto: best tonic of the evidence (also before the lock)
    std::atomic<float> keyConfidence { 0.0f };      // Auto: unlocked = the candidate's, locked = at the lock (KeyDetector)
    std::atomic<int>   keyState { KeyDetector::kListening };   // KeyDetector::State
    std::atomic<int>   keySuggestion { -1 };        // locked: a key the evidence now clearly prefers (shown only)
    std::atomic<float> keySuggestionConfidence { 0.0f };
    std::atomic<int>   currentNote { -1 };
    std::atomic<uint32_t> failSafeSamples { 0 };    // 1.5: processed samples replaced by the dry signal (not finite)

   #if VSTM_TEST_HOOKS
    /** Test builds only (EngineTest): the next n output samples of the processed voice are made NaN. */
    void testInjectNonFinite (int n) noexcept { testNonFinite = n; }
    int testNonFinite = 0;
   #endif
    std::atomic<bool>  currentVoiced { false };
    std::atomic<float> currentInMidi { 0.0f };
    std::atomic<float> currentOutMidi { 0.0f };
    std::atomic<float> currentClarity { 0.0f };    // 1.4 developer panel: detector certainty 0..1
    std::atomic<float> currentDelayMs { 0.0f };    // 1.4 developer panel: analysis delay of the last hop

    //------------------------------------------------------------ 1.5 (roadmap 49 / 53): the notes as MIDI
    /** Input samples taken so far (the axis the note changes are placed on). Audio thread. */
    int64_t getInputSampleCount() const noexcept  { return nIn; }

    /** The note the voice is tuned to (transpose included; -1 = not voiced), for MIDI: a change counts
        once the new note has lasted Params::midiMinNoteS (a gap: midiMinGapS), so the passing notes
        of a slide, one-hop blips and short breaks in the voicing make no MIDI notes. A change is placed
        where the OUTPUT plays it (analysis centre + the output delay): a note-on after silence and a
        note-off where the voice left the old note, a note-to-note change in the middle of what was skipped
        between them (a slide's passing notes, a break in the voicing). When that sample has been played
        already the change goes out at the sample the decision was made (late by up to the minimum length;
        REALTIME has less look-ahead than HQ). Decided per analysis hop, so the positions do not depend on
        the block size. Calls fn (offset, note) for every change before the end of the audio processed so
        far; offset counts from blockStart (the input sample count before the block) and is never
        negative. Audio thread only, no allocation. */
    template <typename Fn>
    void takeNoteEvents (int64_t blockStart, Fn&& fn) noexcept
    {
        while (noteEvCount > 0)
        {
            const NoteEvent& ev = noteEvs[(size_t) noteEvHead];
            if (ev.when >= nIn)
                break;                                    // plays in a later block
            fn ((int) std::max<int64_t> (0, ev.when - blockStart), ev.note);
            noteEvHead = (noteEvHead + 1) % kNoteEvRing;
            --noteEvCount;
        }
    }

    /** Adaptive's view of the performance (tests, display). Audio thread only. */
    const PitchCorrector::AdaptiveState& getAdaptiveState() const noexcept { return corrector.getAdaptiveState(); }

private:
    static constexpr int kNoKeyRequest = -100;
    static constexpr int kKeyReanalyze = -2;
    std::atomic<int> keyRequest { kNoKeyRequest };
    std::atomic<float> keyRequestConf { 0.0f };

    // 1.5 (roadmap 49 / 53): note changes waiting for the output to reach them (see takeNoteEvents)
    struct NoteEvent { int64_t when; int note; };
    static constexpr int kNoteEvRing = 256;
    std::array<NoteEvent, kNoteEvRing> noteEvs {};
    int noteEvHead = 0, noteEvCount = 0;
    int midiCand = -1, midiSent = -1;      // the note of the last hops / the last one queued
    double midiCandStart = 0.0;            // content time (input samples) the candidate started
    double midiLeave = 0.0;                // content time the hops first differed from the queued note
    bool midiAway = false;

    /** contentTime: the hop's analysis centre; noteFrom: where the output starts this hop's note (earlier
        than contentTime when a hard-tune switch was backdated, HQ). */
    void trackMidiNote (double contentTime, double noteFrom, int note) noexcept
    {
        if (note != midiCand)
        {
            midiCand = note;
            midiCandStart = noteFrom;
        }
        if (note == midiSent)
        {
            midiAway = false;                             // back on the note that sounds: nothing changes
            return;
        }
        if (! midiAway)
        {
            midiAway = true;
            midiLeave = noteFrom;
        }
        const double minNote = params.midiMinNoteS >= 0.0f ? (double) params.midiMinNoteS : (realtime ? 0.008 : 0.015);
        if (contentTime - midiCandStart < (midiCand >= 0 ? minNote : (double) params.midiMinGapS) * sr)
            return;
        const double at = midiSent >= 0 && midiCand >= 0 ? 0.5 * (midiLeave + midiCandStart) : midiLeave;
        midiSent = midiCand;
        midiAway = false;
        auto when = std::max ((int64_t) std::llround (at + lagNow), nIn);
        if (noteEvCount > 0)
        {
            NoteEvent& back = noteEvs[(size_t) ((noteEvHead + noteEvCount - 1) % kNoteEvRing)];
            when = std::max (when, back.when);            // time order holds when the delay shrinks (HQ -> REALTIME)
            if (noteEvCount == kNoteEvRing)
            {
                back.note = midiSent;                     // full (not in practice): the newest state wins
                return;
            }
        }
        noteEvs[(size_t) ((noteEvHead + noteEvCount) % kNoteEvRing)] = { when, midiSent };
        ++noteEvCount;
    }

    /** The note set the corrector uses: the scale's, or the custom one (relative to the key). */
    uint16_t allowedMask() const noexcept
    {
        return params.customScale ? (uint16_t) (params.customMask & 0x0fff) : scaleMask (params.scale);
    }

    void applyKeyRequest() noexcept
    {
        if (keyRequest.load (std::memory_order_relaxed) == kNoKeyRequest)
            return;                                      // the normal case: one relaxed load per block
        const int r = keyRequest.exchange (kNoKeyRequest, std::memory_order_acquire);
        if (r == kKeyReanalyze)
            keys.reset();
        else if (r >= 0 && r <= 11)
        {
            keys.lockTo (r, keyRequestConf.load (std::memory_order_relaxed));
            keys.noteScale (params.customScale ? -1 : params.scale, allowedMask());
        }
        else
            return;
        publishKey();
    }

    void publishKey() noexcept
    {
        detectedKey.store (keys.getKey());
        keyCandidate.store (keys.getCandidate());
        keyConfidence.store (keys.getConfidence());
        keyState.store (keys.getState());
        keySuggestion.store (keys.getSuggestion());
        keySuggestionConfidence.store (keys.getSuggestionConfidence());
    }

    static constexpr int kRing = 1 << 16;
    static constexpr int64_t kMask = kRing - 1;

    //------------------------------------------------------------ level of the shifted voice
    /** TD-PSOLA changes the level of the voiced stream with the shift (formant - transpose):
        transposing up an octave keeps only the input's even harmonics (real voices: -2 ... -9 dB,
        depending on how strong the fundamental is), transposing down or the formant up leaves gaps
        between shorter grains (about +1.9 dB at 12 st). While transpose or formant is in use the
        voiced stream is matched to the dry signal's power, measured only where the output is purely
        voiced: consonants, breaths and silences are never boosted (the gain holds there). Limited
        to -6 ... +12 dB; 50 ms power windows, 30 ms gain glide; until 20 ms of voice has been
        measured the typical value for the shift is used. Shifting up, short grain bursts are kept
        within +4 dB of the dry signal (see below). With transpose and formant at 0 the gain glides
        back to exactly 1 and the output is bit-identical to the engine without it. */
    void updateLevelGain (bool measure, float dryPow, float voicedPow, float dryPeak, float voicedPeak) noexcept
    {
        float target = 1.0f;
        if (levelActive)
        {
            if (measure)
            {
                levelPd += (dryPow - levelPd) * levelPowCoef;
                levelPv += (voicedPow - levelPv) * levelPowCoef;
                if (levelCount < levelMinCount)
                    ++levelCount;
                else if (levelPv > 1.0e-10f && levelPd > 1.0e-10f)
                    levelHeld = std::clamp (std::sqrt (levelPd / levelPv), 0.5f, 4.0f);
            }
            target = levelHeld;

            // Shifting up, overlapping grains sometimes line up for 10-30 ms and the voice jumps
            // 10-16 dB above its own level (also without this gain; measured on real arpeggios at
            // +9 st). The matched gain must not lift such a burst above the dry signal: in 10 ms
            // windows the shifted voice stays within +4 dB of the dry one (fast down, slow back).
            if (levelUp)
            {
                levelFd += (dryPow - levelFd) * levelFastCoef;
                levelFv += (voicedPow - levelFv) * levelFastCoef;
                if (levelFv > 1.0e-10f)
                    target = std::min (target, std::sqrt (levelFd / levelFv) * 1.585f);

                // Peak safety, kept apart from the level match: the gain added for the level must not lift
                // the shifted voice's short peaks above the dry signal's own (sliding ~20 ms peak windows,
                // + kPeakMargin). It never cuts below 1: PSOLA's own peaks are not limited (no hidden limiter).
                peakTrack (dryPeak, voicedPeak);
                const float pv = peakWindow (peakV, peakVNow);
                if (pv > 1.0e-6f)
                    target = std::min (target, std::max (1.0f, kPeakMargin * peakWindow (peakD, peakDNow) / pv));
            }
        }
        levelGain += (target - levelGain) * (target < levelGain ? levelDownCoef : levelGainCoef);
        if (! levelActive && std::abs (levelGain - 1.0f) < 1.0e-4f)
            levelGain = 1.0f;
        if (! std::isfinite (levelGain) || ! std::isfinite (levelPd) || ! std::isfinite (levelPv)
            || ! std::isfinite (levelFd) || ! std::isfinite (levelFv))
        {
            levelGain = 1.0f;
            levelPd = levelPv = levelFd = levelFv = 0.0f;
            levelCount = 0;
        }
    }

    /** Sliding peak windows of the dry signal and the shifted voice: the maximum of the running 5 ms block
        and the last kPeakBlocks blocks (~20 - 25 ms, at least one period of a 50 Hz voice). */
    void peakTrack (float d, float v) noexcept
    {
        peakDNow = std::max (peakDNow, d);
        peakVNow = std::max (peakVNow, v);
        if (++peakPos >= peakBlockLen)
        {
            for (int i = kPeakBlocks - 1; i > 0; --i) { peakD[i] = peakD[i - 1]; peakV[i] = peakV[i - 1]; }
            peakD[0] = peakDNow;
            peakV[0] = peakVNow;
            peakDNow = peakVNow = 0.0f;
            peakPos = 0;
        }
    }
    static float peakWindow (const float* blocks, float now) noexcept
    {
        float m = now;
        for (int i = 0; i < kPeakBlocks; ++i) m = std::max (m, blocks[i]);
        return m;
    }

    /** Typical level correction for a shift of x = formant - transpose semitones: the median level
        change of 50 real recordings, sign flipped (VSTM_TUNE_AUDIT.md 16.2). Transpose and formant
        give the same change for the same x. Only the starting point: the measurement takes over. */
    static float levelPrior (float x) noexcept
    {
        static const float lossDb[9] = { -3.1f, -3.5f, -2.7f, -2.2f, 0.0f, -0.4f, 0.4f, 1.2f, 1.9f };   // x = -12, -9 ... +12
        const float pos = (std::clamp (x, -12.0f, 12.0f) + 12.0f) / 3.0f;
        const int i = std::min (7, (int) pos);
        const float db = lossDb[i] + (pos - (float) i) * (lossDb[i + 1] - lossDb[i]);
        return std::pow (10.0f, -db / 20.0f);
    }

    //------------------------------------------------------------ REALTIME <-> HQ
    /** D at a position s of the synthesis axis: the content shown there is s - D. */
    double contentOffset (double pos) const noexcept
    {
        if (! ramping)
            return rampTo;
        const double x = (pos - (double) rampStart) / rampLen;
        if (x <= 0.0) return rampFrom;
        if (x >= 1.0) return rampTo;
        return rampFrom + (rampTo - rampFrom) * (0.5 - 0.5 * std::cos (kPi * x));
    }
    double contentAt (double pos) const noexcept { return pos - contentOffset (pos); }

    /** The dry input at a content position that is not a whole sample (only while a latency changes,
        or after it changed by a whole number of samples: then it is the plain sample). */
    float dryAt (int ch, double pos) const noexcept
    {
        const double fl = std::floor (pos);
        const auto i0 = (int64_t) fl;
        const float fr = (float) (pos - fl);
        const auto& b = in[(size_t) ch];
        if (! (fr > 0.0f))
            return b[(size_t) (i0 & kMask)];
        return hermite (b[(size_t) ((i0 - 1) & kMask)], b[(size_t) (i0 & kMask)],
                        b[(size_t) ((i0 + 1) & kMask)], b[(size_t) ((i0 + 2) & kMask)], fr);
    }

    /** NaN / Inf from a plugin before this one would stay in the analysis filters for good: they
        become silence. Absurd finite values are limited to +80 dBFS so no sum can overflow.
        Normal audio passes unchanged (one comparison). */
    static float sanitize (float x) noexcept
    {
        constexpr float kMaxInput = 1.0e4f;
        if (std::abs (x) <= kMaxInput)
            return x;
        return std::isfinite (x) ? std::copysign (kMaxInput, x) : 0.0f;
    }
    static constexpr int kMarkRing = 1024;
    static constexpr int kRecRing = 256;

    struct Mark
    {
        double pos = 0.0; float period = 0.0f; bool voiced = false;
        float predT = 0.0f;          // 1.7: the period its position was predicted with
        bool provisional = false;    // 1.7 REALTIME: aligned on the input before it only, see generateMarks()
        bool pastAligned = false;    // 1.7 REALTIME: was provisional and stays so (a grain used it, or the one before)
    };
    struct Rec  { double time = 0.0; float inMidi = 0.0f, outMidi = 0.0f, pass = 1.0f; bool voiced = false; };
    struct Plan { bool voiced = false; double s = 0.0, src = 0.0, hIn = 1.0, hOut = 1.0, spacing = 1.0, shiftSt = 0.0, period = 0.0; float gain = 1.0f;
                  double nextPos = -1.0e9; };     // 1.7: the mark after `src` that gave the period (none: -1e9)

    void applyRange()
    {
        switch (params.range)
        {
            case 0:  detector.setRange (110.0, 1400.0); break;   // soprano / alto
            case 2:  detector.setRange (50.0, 620.0);   break;   // bass / baritone
            default: detector.setRange (72.0, 1050.0);  break;   // tenor and most voices
        }
    }

    //------------------------------------------------------------------ analysis
    void analysisHop() noexcept
    {
        const auto r = tracker.process (detector.analyse (monoLp.data(), (int) kMask, nIn));
        const double dt = hop / sr;

        float inMidi = lastInMidi;
        if (r.voiced && r.period > 1.0)
            inMidi = (float) hzToMidi (sr / r.period);
        lastInMidi = inMidi;

        // 1.5 (roadmap 45): A4 reference. The corrector, Auto Key and the display work on the pitch relative
        // to the moved note grid; the grains keep the real pitch. At 440 Hz this path is skipped entirely.
        const bool refShift = std::abs (params.tuningRefHz - 440.0f) > 1.0e-3f;
        const float refSt = refShift ? (float) (12.0 * std::log2 ((double) params.tuningRefHz / 440.0)) : 0.0f;
        const float gridMidi = refShift ? inMidi - refSt : inMidi;

        // allowed notes: the scale's, or the custom set (relative to the key, like a scale)
        // 1.5: bypassed degrees (custom scale only) are targets too, so the note decision can land on them
        const uint16_t bypass = params.customScale ? params.bypassMask : (uint16_t) 0;
        const uint16_t mask = (uint16_t) (allowedMask() | bypass);
        keys.addFrame (r.voiced, gridMidi, r.clarity, dt);
        const int autoKey = keys.update (params.customScale ? -1 : params.scale, mask, dt, params.followKeyChanges);
        publishKey();

        CorrectorSettings cs;
        cs.amount = params.amount;
        cs.retuneMs = params.retuneMs;
        cs.humanize = params.humanize;
        cs.robotism = params.robotism;
        cs.vibratoScale = params.vibratoScale;
        cs.transpose = params.transpose;
        cs.adaptive = params.adaptive;
        cs.swingKeep = params.swingKeep;
        cs.vibratoBand = params.vibratoBand;
        cs.transitionMs = params.transitionMs;
        cs.toleranceCt = params.toleranceCt;
        cs.confidenceMin = params.confidenceMin;
        cs.synthVibRateHz = params.synthVibRateHz;
        cs.synthVibDepthCt = params.synthVibDepthCt;
        cs.scaleSteps = params.scaleSteps;
        cs.attackMs = params.attackMs;
        cs.naturalCentre = params.naturalCentre;
        cs.naturalMotion = params.naturalMotion;
        cs.naturalTransition = params.naturalTransition;
        cs.octaveGuard = params.octaveGuard;
        cs.naturalCentreRef = params.naturalCentreRef;
        cs.releaseMs = params.releaseMs;
        float levelDb = 0.0f;                    // 1.5 release: level of the last hop (only computed when it is used)
        if (params.releaseMs > 0.0f)
        {
            double sum = 0.0;
            for (int64_t k = nIn - hop; k < nIn; ++k)
            {
                const double v = monoLp[(size_t) (k & kMask)];
                sum += v * v;
            }
            levelDb = (float) (10.0 * std::log10 (sum / hop + 1.0e-12));
        }
        if (mask == 0x0fff || mask == 0)         { cs.key = 0; cs.mask = 0x0fff; }    // every note allowed
        else if (params.key >= 0)                { cs.key = params.key; cs.mask = mask; }
        else if (autoKey >= 0)                   { cs.key = autoKey;    cs.mask = mask; }
        else                                     { cs.key = 0; cs.mask = 0x0fff; }    // still listening: nearest semitone
        // 1.5 (roadmap 45): tuning system / microtonal degrees, counted from the key's tonic (chosen, else detected,
        // else C); every target note sits that far off the equal grid. All zero (equal temperament): not used.
        for (int d = 0; d < 12 && ! cs.tuned; ++d)
            cs.tuned = std::abs (params.degreeCents[d]) > 1.0e-4f;
        if (cs.tuned)
        {
            const int tonic = params.key >= 0 ? params.key : (autoKey >= 0 ? autoKey : 0);
            for (int pc = 0; pc < 12; ++pc)
                cs.pcOffset[pc] = 0.01f * params.degreeCents[(pc - tonic + 12) % 12];
        }
        if (params.midiNote >= 0)
        {
            // 1.5 MIDI perform (roadmap 49): the last held MIDI note is the target, octave as played
            cs.key = 0;
            cs.mask = (uint16_t) (1u << (params.midiNote % 12));
            cs.forcedNote = params.midiNote;
        }
        else if (params.midiMask != 0)
        {
            // 1.5 MIDI target notes (roadmap 42 / 46 / 52 / 33): the held MIDI notes are the targets, in any octave,
            // like a scale played live; the scale, the custom notes and note bypass wait until they are released
            cs.key = 0;
            cs.mask = params.midiMask;
        }
        else if (bypass != 0)
        {
            // the bypass degrees count from the same key as the custom notes (chosen, else detected, else C)
            if (cs.mask == 0x0fff)
                cs.key = params.key >= 0 ? params.key : (autoKey >= 0 ? autoKey : 0);
            cs.bypassMask = bypass;
        }

        const auto o = corrector.process (r.voiced, gridMidi, (float) dt, cs, r.clarity, levelDb);
        const float outAbs = refShift ? o.outMidi + refSt : o.outMidi;      // the real output pitch

        // the history must stay in time order: after REALTIME -> HQ the analysis is centred further
        // back than the last REALTIME records, so those (now "in the future") are dropped
        const double recTime = (double) nIn - r.centreDelay;
        while (recCount > 0 && recs[(size_t) ((recWrite - 1 + kRecRing) % kRecRing)].time >= recTime)
        {
            recWrite = (recWrite - 1 + kRecRing) % kRecRing;
            --recCount;
        }
        Rec& rec = recs[(size_t) recWrite];
        rec.time = recTime;
        rec.inMidi = inMidi;
        rec.outMidi = outAbs;
        rec.pass = o.passThrough;
        rec.voiced = r.voiced;
        recWrite = (recWrite + 1) % kRecRing;
        recCount = std::min (recCount + 1, kRecRing);
        ++recVersion;                           // also when this record replaced the previous one (same recWrite)

        // 1.3 (P0, note timing): a hard-tune switch takes effect where the voice crossed the midpoint,
        // not where the decision became certain, for the hops whose grains are not placed yet. HQ has
        // ~5 - 15 ms of such hops (latency 40 ms minus the analysis delay and one grain); in REALTIME the
        // grains have always been placed already, so nothing changes there. The decision itself (and so
        // how often the target switches) is not touched.
        double noteFrom = recTime;               // where the output starts the note of this hop (MIDI, 1.5)
        if (params.backdateSwitch && o.noteChanged && o.instant && o.backdateHops > 0 && o.fromNote >= 0 && r.voiced)
            noteFrom = std::min (noteFrom, backdateSwitch (o.backdateHops, o.amountNow * o.switchShift));

        DisplayPoint dp;
        dp.inMidi = gridMidi;
        dp.outMidi = o.outMidi;
        dp.note = (int16_t) (r.voiced && o.note >= 0 ? (o.stepNote >= 0 ? o.stepNote : o.note) + (int) std::lround (params.transpose) : -1);
        dp.deviation = o.note >= 0 ? gridMidi - (float) o.note : 0.0f;
        dp.flags = (uint8_t) ((r.voiced ? kVoiced : 0) | (o.noteChanged ? kNoteChange : 0) | (o.settled ? kSettled : 0));
        dp.analysisDelay = (float) (r.centreDelay / sr);
        dp.clarity = r.clarity;
        display.push (dp);

        currentVoiced.store (r.voiced);
        currentInMidi.store (inMidi);
        currentOutMidi.store (outAbs);
        currentClarity.store (r.clarity, std::memory_order_relaxed);
        currentDelayMs.store ((float) (1000.0 * r.centreDelay / sr), std::memory_order_relaxed);
        currentNote.store (dp.note);
        trackMidiNote (recTime, noteFrom, dp.note);

        curVoiced = r.voiced;
        curPeriod = r.voiced ? r.period : 0.0;
        generateMarks();
        planValid = false;
    }

    //------------------------------------------------------------- pitch marks
    void pushMark (double pos, float period, bool voiced) noexcept
    {
        if (markCount == kMarkRing)
        {
            markHead = (markHead + 1) % kMarkRing;
            --markCount;
        }
        marks[(size_t) ((markHead + markCount) % kMarkRing)] = { pos, period, voiced };
        ++markCount;
        ++markVersion;
        lastMarkPos = pos;
        lastMarkVoiced = voiced;
    }

    const Mark& markAt (int i) const noexcept { return marks[(size_t) ((markHead + i) % kMarkRing)]; }

    /** 1.7 REALTIME: provisional marks whose surrounding period has arrived are aligned on it again (in order:
        each one on the mark before it), as long as no grain has been placed from them. */
    void refreshProvisionalMarks() noexcept
    {
        // provisional marks are only among the newest ones (a mark older than the latency has been used by a
        // grain and frozen): look at the last 64 at most. LIVE places every mark as soon as it can, so its
        // provisional marks are exactly the newest run of them: start where that run starts (called on every
        // sample there; the 64-mark walk was most of LIVE's extra load)
        int from = std::max (1, markCount - 64);
        if (liveMode)
        {
            from = markCount;
            while (from > std::max (1, markCount - 64) && markAt (from - 1).provisional)
                --from;
        }
        for (int i = from; i < markCount; ++i)
        {
            Mark& m = marks[(size_t) ((markHead + i) % kMarkRing)];
            if (! m.provisional)
                continue;
            const Mark& prev = markAt (i - 1);
            if (m.pos <= usedMarkPos + 0.5 || prev.pastAligned || ! prev.voiced || ! m.voiced)
            {
                // a placed grain took it as its source or for its period (moving it now would shift every grain
                // after it), or the mark before it stays aligned on the input before it (then this one must too,
                // or their spacing jumps), or nothing to align on: it stays as it is
                m.provisional = false;
                m.pastAligned = true;
                continue;
            }
            const double T = m.predT;
            const int half = (int) (T * 0.5);
            // LIVE: searched near where the provisional alignment put it (both find the same pulse), a quarter of
            // the radius: the second alignment of every mark was most of the rest of LIVE's extra load
            const int radius = liveMode ? std::max (2, (int) (T / 24.0)) : std::max (2, (int) (T / 6.0));
            const double predicted = liveMode ? m.pos : prev.pos + T;
            if (predicted + radius + half + 3 > (double) nIn)
                break;                               // not yet, nor the ones after it
            const double pos = refineMarkFrom (prev.pos, predicted, T, half, radius, half);
            const double spacing = pos - prev.pos;
            const double delta = pos - m.pos;
            m.pos = pos;
            m.period = spacing > 0.7 * T && spacing < 1.4 * T ? (float) spacing : (float) T;
            m.provisional = false;
            ++markVersion;
            // the provisional marks after it were placed relative to where it was: they move with it (none of
            // them has been used either), so their spacing stays what it was measured to be
            for (int j = i + 1; j < markCount; ++j)
                marks[(size_t) ((markHead + j) % kMarkRing)].pos += delta;
            if (markCount > 0)
                lastMarkPos = markAt (markCount - 1).pos;
        }
    }

    void generateMarks() noexcept
    {
        if (realtime)
            refreshProvisionalMarks();
        // (tried: no refresh in LIVE, where no grain uses the marks: 15 % less load, but the newest spacings were
        // less exact, hard tune 1.2 -> 1.4 ct off the note; the refresh stays, see liveMode in refreshProvisionalMarks)
        // never let mark generation fall far behind (e.g. after silence at start-up)
        if (lastMarkPos < (double) nIn - kRing / 4)
            lastMarkPos = (double) nIn - kRing / 8;

        for (int guard = 0; guard < 512; ++guard)
        {
            if (curVoiced && curPeriod > 8.0)
            {
                const double T = curPeriod;
                if (lastMarkVoiced)
                {
                    const double predicted = lastMarkPos + T;
                    const int half = (int) (T * 0.5);
                    const int radius = std::max (2, (int) (T / 6.0));
                    // 1.7 REALTIME: a mark is aligned on the period around it (half a period past it). Where that
                    // input is not there yet, it is placed at once on the period BEFORE it, as a provisional mark,
                    // and aligned again on the period around it as soon as the input arrives, unless a grain has
                    // used it by then (refreshProvisionalMarks). Waiting for that half period set how short the
                    // latency could be before low notes lost their marks (MEASURED, null test at 20 ms: notes under
                    // ~156 Hz not transparent); the period before alone puts the pulse on the window's edge and
                    // the marks jitter (hard tune measured +-3 ct in the output), so it is only used until then.
                    const bool centredReady = predicted + radius + half + 3 <= (double) nIn;
                    if (! centredReady && ! (realtime && predicted + radius + 3 <= (double) nIn))
                        break;
                    pushMark (refineMark (predicted, T, half, radius, centredReady ? half : 0), (float) T, true);
                    {
                        Mark& nm = marks[(size_t) ((markHead + markCount - 1) % kMarkRing)];
                        nm.predT = (float) T;
                        nm.provisional = ! centredReady;
                    }
                    // keep the stored period equal to the real spacing (exact local pitch)
                    if (markCount >= 2)
                    {
                        Mark& m = marks[(size_t) ((markHead + markCount - 1) % kMarkRing)];
                        const double spacing = m.pos - markAt (markCount - 2).pos;
                        if (spacing > 0.7 * T && spacing < 1.4 * T)
                            m.period = (float) spacing;
                    }
                }
                else
                {
                    // first voiced mark: the strongest excitation within one period
                    const int64_t start = (int64_t) std::floor (lastMarkPos) + 1;
                    const int64_t end = start + (int64_t) T;
                    if ((double) end + 2 > (double) nIn)
                        break;
                    int64_t bestPos = start;
                    float bestVal = -1.0f;
                    for (int64_t k = start; k < end; ++k)
                    {
                        const float v = std::abs (monoLp[(size_t) (k & kMask)]);
                        if (v > bestVal) { bestVal = v; bestPos = k; }
                    }
                    pushMark ((double) bestPos, (float) T, true);
                }
            }
            else
            {
                const double next = lastMarkPos + unvoicedHop;
                if (next > (double) nIn - 1)
                    break;
                pushMark (next, (float) unvoicedHop, false);
            }
        }
    }

    /** Waveform-similarity alignment: the segment around the previous mark is compared with
        candidates around the predicted position; best normalised correlation wins (sub-sample). */
    double refineMark (double predicted, double T, int half, int radius, int ahead) const noexcept
    {
        return refineMarkFrom (lastMarkPos, predicted, T, half, radius, ahead);
    }

    /** refineMark() against the mark at `prevPos`. */
    double refineMarkFrom (double prevPos, double predicted, double T, int half, int radius, int ahead) const noexcept
    {
        const auto p0 = (int64_t) std::llround (prevPos);
        const double carry = prevPos - (double) p0;
        const auto c0 = (int64_t) std::llround (predicted - carry);
        // 1.8: every (sample rate / 48 kHz)-th sample: the compared signal is low-passed under ~3.4 kHz at every
        // rate, so 48 kHz worth of it says all there is, and the cost no longer grows with the square of the rate
        // (192 kHz: 4x the samples per period and 4x the search positions). 44.1 / 48 kHz: unchanged.
        const int step = std::max (half > 200 ? 2 : 1, (int) std::lround (sr / 48000.0));
        const int jLo = ahead - 2 * half, jHi = ahead;         // a window of 2 * half samples, `ahead` past the mark

        double ea = 0.0;
        for (int j = jLo; j < jHi; j += step)
        {
            const float a = monoLp[(size_t) ((p0 + j) & kMask)];
            ea += (double) a * a;
        }

        double scores[2 * 160 + 1];
        const int r = std::min (radius, 160);
        int best = 0;
        double bestScore = -2.0;
        for (int d = -r; d <= r; ++d)
        {
            double num = 0.0, eb = 0.0;
            for (int j = jLo; j < jHi; j += step)
            {
                const float a = monoLp[(size_t) ((p0 + j) & kMask)];
                const float b = monoLp[(size_t) ((c0 + d + j) & kMask)];
                num += (double) a * b;
                eb += (double) b * b;
            }
            const double sc = num / std::sqrt (ea * eb + 1.0e-20);
            scores[d + r] = sc;
            if (sc > bestScore) { bestScore = sc; best = d; }
        }

        if (bestScore < 0.3)
            return predicted;

        double frac = 0.0;
        if (best > -r && best < r)
        {
            const double a = scores[best + r - 1], b = scores[best + r], c = scores[best + r + 1];
            const double den = a - 2.0 * b + c;
            if (den < -1.0e-12)
                frac = std::clamp (0.5 * (a - c) / den, -0.5, 0.5);
        }

        const double pos = (double) (c0 + best) + frac + carry;
        const double spacing = pos - prevPos;
        if (spacing < 0.7 * T || spacing > 1.4 * T)
            return predicted;
        return pos;
    }

    /** Gives the `hops` records before the newest one the new target too (see analysisHop), as far as
        no grain has been placed from them: rec.outMidi moves by `shift` semitones, the new note minus the
        old one times the correction amount (exact while the correction is instantaneous). */
    /** Returns the content time of the oldest record moved (the output plays the new note from there),
        or +infinity when none was. */
    double backdateSwitch (int hops, float shift) noexcept
    {
        double from = std::numeric_limits<double>::infinity();
        for (int b = 1; b <= hops && b < recCount; ++b)
        {
            Rec& r = recs[(size_t) ((recWrite - 1 - b + kRecRing) % kRecRing)];
            if (r.time <= lastGrainSrc)
                break;                               // a placed grain already used this record
            if (r.voiced)
            {
                r.outMidi += shift;
                from = r.time;
            }
        }
        return from;
    }

    //---------------------------------------------------------------- history
    Rec historyAt (double time) const noexcept
    {
        if (recCount == 0)
            return {};

        const auto at = [this] (int back) -> const Rec& { return recs[(size_t) ((recWrite - 1 - back + kRecRing) % kRecRing)]; };

        const Rec& newest = at (0);
        if (time >= newest.time || recCount == 1)
            return newest;

        for (int b = 1; b < recCount; ++b)
        {
            const Rec& older = at (b);
            if (older.time <= time)
            {
                const Rec& newer = at (b - 1);
                if (! older.voiced) return newer;
                if (! newer.voiced) return older;
                const double span = newer.time - older.time;
                const float f = span > 0.0 ? (float) ((time - older.time) / span) : 1.0f;
                Rec r = older;
                r.inMidi  = older.inMidi  + f * (newer.inMidi  - older.inMidi);
                r.outMidi = older.outMidi + f * (newer.outMidi - older.outMidi);
                r.pass    = older.pass    + f * (newer.pass    - older.pass);
                return r;
            }
        }
        return at (recCount - 1);
    }

    //---------------------------------------------------------------- synthesis
    // never longer than the delay that is really there (while a latency glides: the smaller one)
    double maxHalf() const noexcept { return std::max (unvoicedHop, 0.55 * std::min ((double) latency, lagNow)); }

    bool makePlan (Plan& out) noexcept
    {
        const double phi = std::pow (2.0, params.formant / 12.0);
        const double hCap = maxHalf();

        // nearest mark to sNext (its content position) among the marks whose grain data is already available
        const double dNext = contentOffset (sNext);
        const double cNext = sNext - dNext;
        int chosen = -1;
        double bestDist = 1.0e30;
        for (int i = 0; i < markCount; ++i)
        {
            const Mark& m = markAt (i);
            const double hIn = m.voiced ? std::min ((double) m.period, hCap) : unvoicedHop;
            if (m.pos + hIn + 3.0 > (double) nIn)
                break;                                   // marks are sorted by position
            const double d = std::abs (m.pos - cNext);
            if (d < bestDist) { bestDist = d; chosen = i; }
            else if (m.pos > cNext) break;
        }

        // unvoiced -> voiced: the first voiced grain must lie after the last unvoiced grain, so
        // it can sit exactly on its source mark (in phase with the crossfaded unvoiced stream)
        if (chosen >= 0 && markAt (chosen).voiced && ! lastGrainVoiced)
        {
            while (chosen < markCount && markAt (chosen).pos + dNext <= lastS + 0.5)
                ++chosen;
            if (chosen >= markCount || ! markAt (chosen).voiced
                || markAt (chosen).pos + std::min ((double) markAt (chosen).period, hCap) + 3.0 > (double) nIn)
                chosen = -1;                     // not yet: one more unvoiced grain
        }

        if (chosen >= 0 && markAt (chosen).voiced)
        {
            const Mark& m = markAt (chosen);
            const double hIn = std::min ((double) m.period, hCap);

            // the period this grain stands for = distance to the next mark when it is known;
            // with no correction the grains then land exactly on the analysis marks (transparent)
            double period = m.period;
            out.nextPos = -1.0e9;
            if (chosen + 1 < markCount)
            {
                const Mark& next = markAt (chosen + 1);
                const double d = next.pos - m.pos;
                if (next.voiced && d > 0.7 * m.period && d < 1.4 * m.period)
                {
                    period = d;
                    out.nextPos = next.pos;
                }
            }
            const double localMidi = hzToMidi (sr / period);
            const Rec h = historyAt (m.pos);
            double outMidi = localMidi + params.transpose;
            if (recCount > 0)
                outMidi = h.outMidi + h.pass * (localMidi - h.inMidi);

            double spacing = sr / midiToHz (outMidi);
            spacing = std::clamp (spacing, 0.40 * period, 2.5 * period);

            out.voiced = true;
            out.s = lastGrainVoiced ? sNext : std::max (m.pos + dNext, lastS + 1.0);
            out.src = m.pos;
            out.hIn = hIn;
            out.hOut = hIn / phi;
            out.spacing = spacing;
            out.shiftSt = std::abs (12.0 * std::log2 (period / spacing));
            out.period = period;
            out.gain = (float) std::clamp (spacing / out.hOut, 0.25, 4.0);
            return true;
        }

        // unvoiced (or nothing analysed yet): time-aligned grains, 50 % overlap. Right after a
        // voiced stretch the source offset of the last voiced grain is inherited and halved
        // with every grain, so the two grain types do not overlap out of phase.
        const double hIn = unvoicedHop;
        const double offset = lastGrainVoiced ? lastSrcOffset : 0.5 * lastSrcOffset;
        out.voiced = false;
        out.period = 0.0;
        out.shiftSt = 0.0;
        out.s = sNext;
        out.src = std::min (cNext + (std::abs (offset) < 0.5 ? 0.0 : offset), (double) nIn - hIn - 3.0);
        out.hIn = hIn;
        out.hOut = params.protectConsonants ? hIn : hIn / phi;      // 1.5: consonants keep their spectrum if asked
        out.spacing = out.hOut;
        out.gain = 1.0f;
        return true;
    }

    /** unvoiced -> voiced: keep the time-aligned unvoiced grid running past the first voiced
        grain and crossfade (raised cosine, one unvoiced hop long) from the complete unvoiced
        stream to the complete voiced stream. Called again when the plan is remade: the tail
        grid keeps its phase, only its length and the crossfade weights follow the new plan. */
    void armCrossfade (const Plan& p, int64_t t) noexcept
    {
        const double hU = unvoicedHop / std::pow (2.0, params.formant / 12.0);
        if (! xfadeArmed)
        {
            xfadeArmed = true;
            tailNext = lastS + hU;                     // next centre on the unvoiced grid
            tailOffset = 0.5 * lastSrcOffset;          // continue the grid's own offset
        }
        const double start = std::max (p.s, (double) t);
        const double end = start + hU;
        tailLast = lastS + hU * std::ceil ((end - lastS) / hU - 1.0e-9);
        tailActive = tailNext <= tailLast + 0.5;

        for (int64_t k = t; k <= xfadeEnd; ++k)        // drop weights of an earlier plan
            xfade[(size_t) (k & kMask)] = -1.0f;
        const auto k0 = std::max ((int64_t) std::ceil (p.s - p.hOut), t);
        const auto k1 = (int64_t) std::floor (tailLast + hU);
        for (int64_t k = k0; k <= k1; ++k)
        {
            const double x = (double) k;
            float w = 1.0f;
            if (x < start)       w = 0.0f;
            else if (x < end)    w = (float) (0.5 - 0.5 * std::cos (kPi * (x - start) / hU));
            xfade[(size_t) (k & kMask)] = w;
        }
        xfadeEnd = k1;
    }

    /** the remade plan is unvoiced after all: the main stream continues the tail grid */
    void resumeTailGrid (Plan& p, int64_t t) noexcept
    {
        p.s = tailNext;
        p.src = std::min (contentAt (tailNext) + (std::abs (tailOffset) < 0.5 ? 0.0 : tailOffset), (double) nIn - unvoicedHop - 3.0);
        cancelCrossfade (t);
    }

    void cancelCrossfade (int64_t t) noexcept
    {
        tailActive = false;
        xfadeArmed = false;
        for (int64_t k = t; k <= xfadeEnd; ++k)
            xfade[(size_t) (k & kMask)] = -1.0f;
        xfadeEnd = -1;
    }

    /** voiced -> unvoiced while the unvoiced -> voiced handover is still running: the main
        stream continues the running unvoiced grid (same phase and offset, no doubled grains)
        and the output fades back from the voiced to the complete unvoiced stream. */
    void resumeUnvoiced (Plan& p, int64_t t) noexcept
    {
        const double hU = p.hOut;
        const double next = tailActive ? tailNext : tailLast + hU;
        p.s = next;
        p.src = std::min (contentAt (next) + (std::abs (tailOffset) < 0.5 ? 0.0 : tailOffset), (double) nIn - unvoicedHop - 3.0);
        tailActive = false;
        xfadeArmed = false;

        const float now = xfade[(size_t) (t & kMask)];
        const float x0 = now < 0.0f ? 1.0f : now;
        const auto fadeEnd = (int64_t) std::floor ((double) t + hU);
        const auto k1 = std::max ({ fadeEnd, (int64_t) std::ceil (lastS + lastHOut), xfadeEnd });
        for (int64_t k = t; k <= k1; ++k)
        {
            float w = 0.0f;
            if (k < fadeEnd)
                w = x0 * (float) (0.5 + 0.5 * std::cos (kPi * (double) (k - t) / hU));
            xfade[(size_t) (k & kMask)] = w;
        }
        xfadeEnd = k1;
    }

    /** extra time-aligned unvoiced grains for a running crossfade */
    void placeTailGrains (int64_t t) noexcept
    {
        const double phi = params.protectConsonants ? 1.0 : std::pow (2.0, params.formant / 12.0);
        const double hU = unvoicedHop / phi;
        while (tailActive && tailNext - hU <= (double) t)
        {
            Plan g;
            g.voiced = false;
            g.s = tailNext;
            g.src = std::min (contentAt (tailNext) + (std::abs (tailOffset) < 0.5 ? 0.0 : tailOffset),
                              (double) nIn - unvoicedHop - 3.0);
            tailOffset *= 0.5;
            g.hIn = unvoicedHop;
            g.hOut = hU;
            g.spacing = hU;
            g.gain = 1.0f;
            addGrain (g, t);
            tailNext += hU;
            if (tailNext > tailLast + 0.5)
                tailActive = false;
        }
    }

    void placeGrains (int64_t t) noexcept
    {
        placeTailGrains (t);
        if (! (sNext >= (double) t - 4.0 * maxHalf()))  // fell behind or not a number (should not happen): resync
        {
            sNext = (double) t;
            planValid = false;
        }

        for (int guard = 0; guard < 64; ++guard)
        {
            if (! planValid)
            {
                // 1.7 REALTIME: the marks also reach up to the newest input between analysis hops (one more call
                // per grain), so a grain does not wait up to a hop (2.7 ms) for its mark
                if (realtime)
                    generateMarks();
                makePlan (plan);
                planInput = nIn;
                planValid = true;
                // decided right after the previous grain, i.e. before any of the handover
                // region has been output: schedule the crossfade now. The plan is remade on
                // every analysis hop, so an armed handover is updated, never restarted.
                if (! lastGrainVoiced && lastS > -1.0e8)
                {
                    if (plan.voiced)
                        armCrossfade (plan, t);
                    else if (xfadeArmed)
                        resumeTailGrid (plan, t);    // voicing flipped back before the switch
                }
            }
            if (plan.s - plan.hOut > (double) t)
                return;

            // 1.7 REALTIME: due now. The plan was made at the last analysis hop or right after the previous
            // grain, with less input: the mark it wanted, or the next one that gives its real period, was not
            // there yet, so it took an older mark or the detector's period (the grains then drift off the marks
            // and the voice loses its own waveform). With the marks brought up to the newest input it is made
            // again from what is there now.
            if (realtime && plan.voiced && lastGrainVoiced && planInput < nIn)
            {
                generateMarks();
                Plan fresh;
                makePlan (fresh);
                if (fresh.voiced && fresh.s - fresh.hOut <= (double) t)
                    plan = fresh;
            }

            if (plan.voiced && ! lastGrainVoiced)
                xfadeArmed = false;              // handover grain placed; the tail runs on
            if (! plan.voiced && lastGrainVoiced)
            {
                if (xfadeEnd >= t)
                    resumeUnvoiced (plan, t);    // a voiced blip shorter than the handover
                else
                    cancelCrossfade (t);
            }
            addGrain (plan, t);
            if (plan.voiced)
                usedMarkPos = std::max (usedMarkPos, std::max (plan.src, plan.nextPos));
            lastHOut = plan.hOut;
            lastS = plan.s;
            lastGrainSrc = std::max (lastGrainSrc, plan.src);
            // phase continuity only helps while the voiced grains are close to the source pitch
            // (correction); after a large shift the inherited offset is just a time jump
            lastSrcOffset = plan.src - contentAt (plan.s);
            if (plan.voiced)
            {
                // a whole number of periods does not change the phase of periodic content:
                // keep the smallest equivalent offset (|offset| <= T/2), so the decay over the
                // following unvoiced grains makes small time steps
                if (plan.period > 1.0)
                    lastSrcOffset -= plan.period * std::round (lastSrcOffset / plan.period);
                lastSrcOffset *= std::clamp (1.5 - plan.shiftSt, 0.0, 1.0);
            }
            sNext = plan.s + plan.spacing;
            lastGrainVoiced = plan.voiced;
            planValid = false;
            pruneMarks (t);
        }
    }

    void addGrain (const Plan& p, int64_t t) noexcept
    {
        const auto k0 = std::max ((int64_t) std::ceil (p.s - p.hOut), t);
        const auto k1 = (int64_t) std::floor (p.s + p.hOut);
        const double phi = p.hIn / p.hOut;
        const double piOverH = kPi / p.hIn;
        const int nc = numCh;

        for (int64_t k = k0; k <= k1; ++k)
        {
            const double u = ((double) k - p.s) * phi;
            const float w = (float) (0.5 * (1.0 + std::cos (u * piOverH))) * p.gain;
            const double src = p.src + u;
            const auto i0 = (int64_t) std::floor (src);
            const float fr = (float) (src - (double) i0);
            const size_t ko = (size_t) (k & kMask);
            for (int ch = 0; ch < nc; ++ch)
            {
                const auto& b = in[(size_t) ch];
                auto& dst = p.voiced ? acc[(size_t) ch] : accU[(size_t) ch];
                const float x = hermite (b[(size_t) ((i0 - 1) & kMask)], b[(size_t) (i0 & kMask)],
                                         b[(size_t) ((i0 + 1) & kMask)], b[(size_t) ((i0 + 2) & kMask)], fr);
                dst[ko] += w * x;
            }
        }
    }

    void pruneMarks (int64_t t) noexcept
    {
        const double keepFrom = contentAt ((double) t) - 4.0 * maxHalf() - 4096.0;
        while (markCount > 2 && markAt (0).pos < keepFrom)
        {
            markHead = (markHead + 1) % kMarkRing;
            --markCount;
        }
    }

    //------------------------------------------------------------ 1.7 LIVE prototype
    // The output reads the input at speed r = output pitch / input pitch. Its delay d = newest sample - read
    // position then drifts by (1 - r) per sample; it is kept between the reported latency and one period more
    // by jumping one period (back when d reaches the latency, forward when it exceeds it by a period), at a
    // point where the waveform repeats (normalised correlation), with a raised-cosine crossfade between the
    // two read heads. Nothing reads ahead of the newest input sample.

    /** The input pitch at the read head: the spacing of the newest voiced marks (about a period old), else
        the detector's (about 12 ms old). */
    double liveLocalMidi (double fallback) const noexcept
    {
        // the newest voiced mark spacing: the freshest pitch there is (the mean of 4 spacings was worse, hard tune
        // 5.6 -> 10.1 ct median off the note: the voice moves, a later estimate leaves more of it uncorrected)
        int used = 0;
        double first = 0.0, last = 0.0;
        for (int i = markCount - 1; i >= 1 && used < 1; --i)
        {
            const Mark& m = markAt (i);
            const Mark& p = markAt (i - 1);
            if (! m.voiced || ! p.voiced || m.period < 8.0f)
                break;
            const double sp = m.pos - p.pos;
            if (sp < 0.7 * m.period || sp > 1.4 * m.period)
                break;
            if (used == 0) last = m.pos;
            first = p.pos;
            ++used;
        }
        if (used >= 1)
        {
            const double m1 = hzToMidi (sr * used / (last - first));
            if (livePredict > 0.0 && markCount >= 3)
            {
                const Mark& a = markAt (markCount - 2);
                const Mark& b = markAt (markCount - 3);
                const double sp = a.pos - b.pos;
                if (a.voiced && b.voiced && sp > 0.7 * a.period && sp < 1.4 * a.period)
                {
                    const double m2 = hzToMidi (sr / sp);
                    return m1 + livePredict * std::clamp (m1 - m2, -0.5, 0.5);   // one period on, at most 1/2 st
                }
            }
            return m1;
        }
        return fallback;
    }

    /** The newest voiced mark spacing (samples), 0 when there is none. */
    double liveLocalPeriod() const noexcept
    {
        if (markCount < 2)
            return 0.0;
        const Mark& m = markAt (markCount - 1);
        const Mark& p = markAt (markCount - 2);
        const double sp = m.pos - p.pos;
        return m.voiced && p.voiced && m.period >= 8.0f && sp > 0.7 * m.period && sp < 1.4 * m.period ? sp : 0.0;
    }

    double liveJumpSpan = 0.10;              // jumps are searched within +-10 % of the period (experiments: setLiveJump;
                                             // MEASURED 73 recordings: +-8 % band 1.08 periods but hard tune p90 16.9 ct,
                                             // -15/+18 % 16.6 ct with a 1.18-period band, +-10 % 16.8 ct)
    double liveMaxPeriodS = 0.015;           // longer periods (under ~67 Hz: vocal fry, the lowest bass) are not shifted

    // 1.8 LIVE formant preservation (while transposing): the input is whitened by its own LPC envelope (residual
    // rings `res`), the read heads shift the residual, and the envelope of the content being played is put back.
    // With no shift the two filters are exact inverses: the output is the input again.
    static constexpr int kLpcMax = 32;                    // highest order
    static constexpr int kLpcRing = 64;                   // the short filter rings: a power of two above kLpcMax
    static_assert ((kLpcRing & (kLpcRing - 1)) == 0 && kLpcRing > kLpcMax, "kLpcRing: power of two above kLpcMax");
    static constexpr int kLpcFrames = 64;
    static constexpr int kLpcBlock = 16;                  // coefficients change every 16 samples of content
    struct LpcFrame { int64_t from = 0; double k[kLpcMax + 1] {}; };   // reflection coefficients (stable to blend)
    std::array<LpcFrame, kLpcFrames> lpcFrames {};
    int lpcHead = 0, lpcCount = 0;
    int lpcOrder = 32;                        // MEASURED: 32 keeps the formants better than 24 (envelope distance)
    int lpcHops = 0, lpcEvery = 8;            // analysis on every lpcEvery-th hop (~23 ms)
    std::vector<float> res[2], lpcWin, lpcBuf;
    float lpcY[2][kLpcRing] {};                // synthesis filter states (the last outputs, circular)
    int lpcYPos = 0;
    // pre-emphasis (1 - mu z^-1) before the envelope, so the weak upper bands (2-8 kHz, 30-60 dB under the
    // first formant) are modelled too; undone (de-emphasis) after the synthesis filter
    float lpcMu = 0.97f;
    double lpcFloor = 1.0e-4;                 // white-noise floor (-40 dB), analysis window (ms), bandwidth factor,
    double lpcWinMs = 25.0, lpcBw = 0.994;    // pre-emphasis corner (Hz): setLiveFormantAnalysis()
    double lpcPreHz = 1000.0;
    double lpcBwF0 = 0.0;                     // extra pole widening in units of F0 (setLiveFormantSmoothing)
    bool lpcInterp = true;                    // envelope glides between analyses (setLiveFormantSmoothing)
    double lpcKChangeDb = 6.0;                // ... not across a change of sound (Itakura ratio, dB; 0 = always)
    double lpcKSmooth = 0.7;                  // one-pole smoothing of the reflection coefficients across frames:
                                              // an envelope that moves while the read heads shift the residual
                                              // leaves sidebands between the harmonics (MEASURED: +2.6 dB noise with
                                              // a 6 ms update, none with this ~65 ms smoothing)
    double lpcSPos = 0.0, lpcSPull = 0.0, lpcSPullMs = 0.0;   // gliding synthesis position (pull time constant, ms)
    int64_t lpcWBlock = -1, lpcSBlock = -1;   // the content blocks the whitening / synthesis coefficients are for
    double lpcWCoef[kLpcMax + 1] {}, lpcSCoef[kLpcMax + 1] {};
    double lpcResLpHz = 0.0;                  // low-pass on the residual (Hz, 0 = off) and its order (4 or 8)
    int lpcResLpOrder = 8, lpcResLpN = 0;
    float lpcResLpTranspose = -1000.0f;       // the transpose the low-pass was designed for
    Biquad lpcResLp[2][4];
    double lpcXoverHz = 6000.0;               // crossover to the plain read above this (Hz, 0 = none): MEASURED,
                                              // the plain read keeps the top band free of bursts at sound changes
    int lpcXoverN = 0;
    Biquad lpcXoverLp[2][2], lpcXoverHp[2][2], lpcXoverPlain[2][2];   // the plain read gets the same allpass sum
    float liveXoverMix = 0.0f;                // 0 = untouched plain read, 1 = through the crossover (10 ms fades)
    double liveLockMs = 20.0;                 // level lock: power followers (ms, 0 = off), the gain follows in 1/4 of it
    double liveLockCoef = 0.0, liveLockGainCoef = 0.0;
    double liveLockPp = 0.0, liveLockPf = 0.0, liveLockGain = 1.0;
    float lpcXp[2][kLpcRing] {};               // the pre-emphasized input (the last samples, circular)
    int lpcXpPos = 0;
    float lpcDe[2] {};                        // de-emphasis states (the last outputs)
    bool liveFormantEnabled = false;          // setLiveFormantPreserve()
    bool liveFormantOn = false;               // residual and frames being made
    float liveFormantMix = 0.0f;              // 0 = plain LIVE output, 1 = formant-preserved (10 ms fades)
    float liveFormantFade = 0.0001f;
    int liveFormantWarm = 0;                  // samples of residual made since it was switched on
    double liveXfadePeriods = 0.5;            // crossfade length in periods (16 samples .. 4 ms)

    /** The jump (samples, sign = direction) near one period T that lands where the waveform repeats best:
        the period before the read head against the period before the jumped-to position. */
    double liveFindJump (double T, int dir) const noexcept
    {
        const int lo = (int) std::floor ((1.0 - liveJumpSpan) * T), hi = (int) std::ceil ((1.0 + liveJumpSpan) * T);
        const int win = std::max (16, (int) std::lround (T));
        const int step = win > 400 ? 2 : 1;
        const auto p0 = (int64_t) std::llround (livePos);
        const int64_t newest = nIn - 1;
        double ea = 0.0;
        for (int j = 0; j < win; j += step)
        {
            const float a = monoLp[(size_t) ((p0 - win + j) & kMask)];
            ea += (double) a * a;
        }
        int bestJ = (int) std::lround (T);
        double bestScore = -2.0;
        for (int J = lo; J <= hi; ++J)
        {
            const int64_t q = p0 + (int64_t) dir * J;
            if (q + 2 > newest)
                break;
            double num = 0.0, eb = 0.0;
            for (int j = 0; j < win; j += step)
            {
                const float a = monoLp[(size_t) ((p0 - win + j) & kMask)];
                const float b = monoLp[(size_t) ((q - win + j) & kMask)];
                num += (double) a * b;
                eb += (double) b * b;
            }
            const double sc = num / std::sqrt (ea * eb + 1.0e-20);
            if (sc > bestScore) { bestScore = sc; bestJ = J; }
        }
        return (double) dir * bestJ;
    }

    void liveStartJump (double jump, int len) noexcept
    {
        liveXPos = livePos + jump;
        liveXLen = std::max (1, len);
        liveXLeft = liveXLen;
        ++liveJumps;
    }

    /** One output sample's worth: the read speed from the newest decision, the heads moved, a jump started
        when the delay leaves its range. */
    void liveAdvance() noexcept
    {
        const double newest = (double) (nIn - 1);
        const double dMin = (double) latency;
        if (! liveInit)
        {
            livePos = newest - dMin;
            liveXLeft = 0;
            liveRatio = 1.0;
            liveInit = true;
        }

        // the target speed changes only with a new decision (analysis hop) or new marks (about once a period):
        // computed then, not on every sample (pow / log2 per sample cost more than the rest of LIVE together)
        if (recVersion != liveSeenRecs || markVersion != liveSeenMarks || curVoiced != liveSeenVoiced)
        {
            liveSeenRecs = recVersion;
            liveSeenMarks = markVersion;
            liveSeenVoiced = curVoiced;
            liveTarget = 1.0;
            liveTargetVoiced = false;
            if (recCount > 0)
            {
                const Rec& h = recs[(size_t) ((recWrite - 1 + kRecRing) % kRecRing)];
                // a period longer than liveMaxPeriodS is not shifted: every jump is a whole period, so its delay
                // would swing by that much (vocal fry at 48 Hz: up to 22 ms); the voice goes through as it is
                if (h.voiced && curVoiced && curPeriod > liveMaxPeriodS * sr)
                    liveTargetVoiced = true;
                else if (h.voiced && curVoiced)
                {
                    const double local = liveLocalMidi (h.inMidi);
                    const double outMidi = h.outMidi + h.pass * (local - h.inMidi);
                    // (tried: passing the voice through while it has moved > 0.35 / 0.5 st from the pitch the decision
                    // saw: note changes were not reached sooner, 29.7 -> 29.5 ms, and more output was off the note)
                    liveTarget = std::clamp (std::pow (2.0, (outMidi - local) / 12.0), 0.5, 2.0);
                    liveTargetVoiced = true;
                }
            }
        }
        const double target = liveTarget;
        const bool voiced = liveTargetVoiced;
        liveRatio += (target - liveRatio) * liveSmoothCoef;

        livePos += liveRatio;
        if (liveXLeft > 0)
            liveXPos += liveRatio;

        if (liveXLeft == 0)
        {
            const double d = newest - livePos;
            // the period to jump: the newest mark spacing (about a period old) rather than the detector's (~12 ms
            // old, and twice the period when it reads an octave low), searched within +-8 % instead of -15 / +18 %:
            // the delay then stays within the latency + 1.08 periods
            const double tl = voiced ? liveLocalPeriod() : 0.0;
            const double td = voiced && curPeriod > 8.0 ? curPeriod : 0.0;
            // the mark spacing only where it agrees with the detector within 15 % (in noise or at a vibrato's turn
            // one spacing alone made the delay larger, not smaller: noise 5 dB max 15.0 -> 16.6 ms)
            const double T = tl > 8.0 && td > 0.0 && std::abs (tl / td - 1.0) < 0.15 ? tl : td;
            if (td > liveMaxPeriodS * sr)
            {
                // not shifted (see liveTarget): no jumps; the delay stays where it is until the next gap
            }
            else if (T > 0.0)
            {
                const int len = (int) std::clamp (liveXfadePeriods * T, 16.0, 0.004 * sr);
                const double guard = std::max (0.0, liveRatio - 1.0) * len + 2.0;
                if (d < dMin + guard)
                    liveStartJump (liveFindJump (T, -1), len);                 // pitch up: one period back
                else if (d > dMin + (1.0 + liveJumpSpan) * T + guard)
                    liveStartJump (liveFindJump (T, +1), len);                 // pitch down: one period forward
            }
            else if (d > dMin + 1.0)
                liveStartJump (d - dMin, (int) (0.004 * sr));                   // no period: forward to the shortest delay
        }
        // never at or past the newest sample (the interpolation reads two samples on)
        livePos = std::min (livePos, newest - 2.0);
        if (liveXLeft > 0)
            liveXPos = std::min (liveXPos, newest - 2.0);
        if (voiced)
        {
            const double dNow = newest - livePos;
            liveDelaySum += dNow;
            liveDelayMax = std::max (liveDelayMax, dNow);
            ++liveDelayN;
            ++liveDelayHist[(size_t) std::clamp ((int) (dNow / sr * 4000.0), 0, kLiveHistBins - 1)];
        }
    }

    float liveSample (int ch) const noexcept
    {
        const float a = dryAt (ch, livePos);
        if (liveXLeft <= 0)
            return a;
        const float b = dryAt (ch, liveXPos);
        const float f = 1.0f - (float) liveXLeft / (float) liveXLen;
        const float w = 0.5f - 0.5f * std::cos ((float) kPi * f);
        return a + w * (b - a);
    }

    void liveEndSample() noexcept
    {
        if (liveXLeft > 0 && --liveXLeft == 0)
            livePos = liveXPos;
    }

    //---------------------------------------------- 1.8 LIVE formant preservation
    /** The envelope of the newest 25 ms (mono, Hann), order lpcOrder: autocorrelation + Levinson-Durbin, a slight
        bandwidth widening (0.994^k) so no resonance is too sharp; it applies from the next sample on. */
    void liveLpcAnalyse (int nc) noexcept
    {
        const int W = (int) lpcWin.size();
        const int p = lpcOrder;
        auto mono = [this, nc] (int64_t k)
        {
            const float s = in[0][(size_t) (k & kMask)];
            return nc > 1 ? 0.5f * (s + in[1][(size_t) (k & kMask)]) : s;
        };
        float prev = mono (nIn - W - 1);
        for (int i = 0; i < W; ++i)
        {
            const float s = mono (nIn - W + i);
            lpcBuf[(size_t) i] = (s - lpcMu * prev) * lpcWin[(size_t) i];      // pre-emphasized, windowed
            prev = s;
        }
        double r[kLpcMax + 1];
        for (int lag = 0; lag <= p; ++lag)
        {
            double acc = 0.0;
            for (int i = lag; i < W; ++i)
                acc += (double) lpcBuf[(size_t) i] * lpcBuf[(size_t) (i - lag)];
            r[lag] = acc;
        }
        LpcFrame& f = lpcFrames[(size_t) ((lpcHead + lpcCount) % kLpcFrames)];
        f.from = nIn;
        std::fill (std::begin (f.k), std::end (f.k), 0.0);
        if (r[0] > 1.0e-10)
        {
            r[0] *= 1.0 + lpcFloor;                           // a little white noise: always well conditioned
            double a[kLpcMax + 1] = { 1.0 }, tmp[kLpcMax + 1];
            double err = r[0];
            for (int i = 1; i <= p; ++i)
            {
                double acc = r[i];
                for (int j = 1; j < i; ++j)
                    acc += a[j] * r[i - j];
                const double k = -acc / err;
                if (! (std::abs (k) < 0.9999))
                    break;                                    // keep the order reached (stable)
                for (int j = 1; j < i; ++j)
                    tmp[j] = a[j] + k * a[i - j];
                for (int j = 1; j < i; ++j)
                    a[j] = tmp[j];
                a[i] = k;
                err *= (1.0 - k * k);
            }
            // the bandwidth widening (with lpcBwF0 the poles are widened further by beta * F0), then the
            // reflection coefficients of the widened polynomial (step-down; all |k| < 1: its roots moved inwards)
            const double extra = lpcBwF0 > 0.0 && curVoiced && curPeriod > 1.0 ? std::exp (-kPi * lpcBwF0 / curPeriod) : 1.0;
            double g = 1.0;
            for (int j = 1; j <= p; ++j)
            {
                g *= lpcBw * extra;
                a[j] *= g;
            }
            // temporal smoothing with the previous frame, but not across a change of sound: when the previous
            // envelope predicts this window clearly worse than the new one (Itakura ratio of the prediction error
            // energies, both widened), the new envelope is taken as it is
            double smooth = lpcCount > 0 ? lpcKSmooth : 0.0;
            if (smooth > 0.0 && lpcKChangeDb > 0.0)
            {
                const LpcFrame& prev = lpcFrames[(size_t) ((lpcHead + lpcCount - 1) % kLpcFrames)];
                double ao[kLpcMax + 1] = { 1.0 };
                for (int i = 1; i <= p; ++i)                  // step-up of the previous envelope
                {
                    for (int m = 1; m < i; ++m)
                        tmp[m] = ao[m] + prev.k[i] * ao[i - m];
                    for (int m = 1; m < i; ++m)
                        ao[m] = tmp[m];
                    ao[i] = prev.k[i];
                }
                auto quad = [&r, p] (const double* c)          // c' R c, R = Toeplitz (r)
                {
                    double q = 0.0;
                    for (int i = 0; i <= p; ++i)
                    {
                        double acc = r[0] * c[i];
                        for (int j = 0; j < i; ++j)
                            acc += 2.0 * r[i - j] * c[j];
                        q += c[i] * acc;
                    }
                    return q;
                };
                const double eNew = quad (a), eOld = quad (ao);
                const double ratioDb = eNew > 0.0 && eOld > 0.0 ? 10.0 * std::log10 (eOld / eNew) : 100.0;
                smooth *= std::clamp ((lpcKChangeDb - ratioDb) / (0.5 * lpcKChangeDb), 0.0, 1.0);
            }
            for (int i = p; i >= 1; --i)
            {
                const double k = std::clamp (a[i], -0.9999, 0.9999);
                f.k[i] = k;
                if (smooth > 0.0)
                    f.k[i] = smooth * lpcFrames[(size_t) ((lpcHead + lpcCount - 1) % kLpcFrames)].k[i]
                           + (1.0 - smooth) * k;
                const double d = 1.0 - k * k;
                for (int j = 1; j < i; ++j)
                    tmp[j] = (a[j] - k * a[i - j]) / d;
                for (int j = 1; j < i; ++j)
                    a[j] = tmp[j];
            }
        }
        if (lpcCount < kLpcFrames)
            ++lpcCount;
        else
            lpcHead = (lpcHead + 1) % kLpcFrames;
    }

    /** Reading the residual faster than it was written (transposing up) folds its top band back down, and unlike the
        voice the residual is as strong up there as anywhere: an 8th-order Butterworth low-pass keeps the band that
        would fold below ~11 kHz out of it (transpose above ~+4 st, 2 st of correction headroom). */
    void liveUpdateResidualLowpass (bool resetStates) noexcept
    {
        lpcResLpTranspose = params.transpose;
        const double rUp = std::pow (2.0, (std::max (0.0, (double) params.transpose) + 2.0) / 12.0);
        const double fc = lpcResLpHz > 0.0 ? lpcResLpHz : (rUp > 1.4 ? 0.45 * sr / rUp : 0.0);
        const int stages = fc > 0.0 && fc < 0.45 * sr ? (lpcResLpOrder >= 8 ? 4 : 2) : 0;
        static constexpr double q4[] = { 0.5412, 1.3066 }, q8[] = { 0.5098, 0.6013, 0.9000, 2.5629 };
        for (auto& chain : lpcResLp)
            for (int k = 0; k < stages; ++k)
            {
                chain[k].setLowpass (sr, fc, stages == 4 ? q8[k] : q4[k]);
                if (resetStates || k >= lpcResLpN)
                    chain[k].reset();
            }
        lpcResLpN = stages;
    }

    /** The plain read moves the formants with the pitch (by the transpose); this path keeps them in place. It is used
        when the formant wanted (params.formant, st: 0 = kept, = transpose with "formant follows transpose") is
        nearer to "kept" than to "moved with the pitch", i.e. while transposing with the formant kept. */
    bool liveFormantWanted() const noexcept
    {
        const float moved = std::abs (params.formant - params.transpose), kept = std::abs (params.formant);
        return liveFormantEnabled && moved >= 0.5f && kept < moved;
    }

    /** The direct-form coefficients for the content block starting at `blockStart`: the reflection coefficients of
        the frame before and of the frame in force there, blended by how far into that frame the block is (so the
        envelope glides instead of jumping every analysis), stepped up. A function of the content position only:
        the synthesis of some content uses exactly the coefficients its whitening used. */
    void lpcCoefFor (int64_t blockStart, double* out) const noexcept
    {
        int j = 0;
        for (int i = lpcCount - 1; i > 0; --i)
            if (lpcFrames[(size_t) ((lpcHead + i) % kLpcFrames)].from <= blockStart) { j = i; break; }
        const LpcFrame& cur = lpcFrames[(size_t) ((lpcHead + j) % kLpcFrames)];
        const int p = lpcCount > 0 ? lpcOrder : 0;
        double k[kLpcMax + 1];
        if (lpcInterp && j > 0)
        {
            const LpcFrame& prev = lpcFrames[(size_t) ((lpcHead + j - 1) % kLpcFrames)];
            const double len = (double) std::max<int64_t> (1, cur.from - prev.from);
            const double w = std::clamp ((double) (blockStart - cur.from) / len, 0.0, 1.0);
            for (int m = 1; m <= p; ++m)
                k[m] = prev.k[m] + w * (cur.k[m] - prev.k[m]);
        }
        else
            for (int m = 1; m <= p; ++m)
                k[m] = cur.k[m];
        out[0] = 1.0;
        double tmp[kLpcMax + 1];
        for (int i = 1; i <= p; ++i)                          // step-up
        {
            for (int m = 1; m < i; ++m)
                tmp[m] = out[m] + k[i] * out[i - m];
            for (int m = 1; m < i; ++m)
                out[m] = tmp[m];
            out[i] = k[i];
        }
        for (int i = p + 1; i <= kLpcMax; ++i)
            out[i] = 0.0;
    }

    /** The newest input sample whitened by the envelope in force now (all channels). */
    void liveResidual (int nc) noexcept
    {
        const int64_t n = nIn;                                // the sample just stored (before ++nIn)
        const int64_t block = n - (n % kLpcBlock);
        if (block != lpcWBlock)
        {
            lpcCoefFor (block, lpcWCoef);
            lpcWBlock = block;
        }
        const int p = lpcCount > 0 ? lpcOrder : 0;
        constexpr int m = kLpcRing - 1;
        for (int ch = 0; ch < nc; ++ch)
        {
            const auto& b = in[(size_t) ch];
            const float xp = b[(size_t) (n & kMask)] - lpcMu * b[(size_t) ((n - 1) & kMask)];
            float* const h = lpcXp[ch];
            h[lpcXpPos] = xp;
            double e = xp;
            for (int k = 1; k <= p; ++k)
                e += lpcWCoef[k] * h[(lpcXpPos - k) & m];
            float v = (float) e;
            for (int k = 0; k < lpcResLpN; ++k)
                v = lpcResLp[ch][k].process (v);
            res[(size_t) ch][(size_t) (n & kMask)] = v;
        }
        lpcXpPos = (lpcXpPos + 1) & m;
    }

    float liveResidualSample (int ch) const noexcept
    {
        auto at = [this, ch] (double pos)
        {
            const double fl = std::floor (pos);
            const auto i0 = (int64_t) fl;
            const float fr = (float) (pos - fl);
            const auto& b = res[(size_t) ch];
            return hermite (b[(size_t) ((i0 - 1) & kMask)], b[(size_t) (i0 & kMask)],
                            b[(size_t) ((i0 + 1) & kMask)], b[(size_t) ((i0 + 2) & kMask)], fr);
        };
        const float a = at (livePos);
        if (liveXLeft <= 0)
            return a;
        const float b = at (liveXPos);
        const float f = 1.0f - (float) liveXLeft / (float) liveXLen;
        const float w = 0.5f - 0.5f * std::cos ((float) kPi * f);
        return a + w * (b - a);
    }

    /** The envelope of the content being played (the coefficients of the read head's content block) put back on
        the shifted residual: all-pole filter, one state per channel. */
    float liveSynth (int ch, float e) noexcept
    {
        double y = e;
        const int p = lpcCount > 0 ? lpcOrder : 0;
        for (int k = 1; k <= p; ++k)
            y -= lpcSCoef[k] * lpcY[ch][(lpcYPos - k) & (kLpcRing - 1)];
        if (! std::isfinite (y) || std::abs (y) > 1.0e4)
            y = 0.0;                                          // never let the filter run away
        return (float) y;
    }

    //------------------------------------------------------------------ state
    double sr = 44100.0;
    int decim = 4, hop = 128, latency = 882;
    double rtLatencyMs = 0.0;           // setRealtimeLatencyMs(): 0 = the vocal range's REALTIME latency
    int64_t planInput = 0;              // nIn when the current plan was made (placeGrains)
    // 1.7 LIVE prototype (setLiveMode): read heads on the input, crossfade between them at a jump
    bool liveMode = false;
    double liveLatencyMs = 1.0;
    bool liveInit = false;
    double livePos = 0.0, liveXPos = 0.0;      // input positions of the read head and, while crossfading, the next one
    int liveXLeft = 0, liveXLen = 1;           // crossfade samples left (0 = none) and its length
    double liveRatio = 1.0;                    // read speed (output pitch / input pitch), smoothed
    double liveSmoothS = 0.0002;               // its smoothing time constant (experiments: setLiveSmoothing; MEASURED
                                               // hard tune off the note: 2 ms 4.2 ct, 0.5 ms 2.6 ct, 0.1 ms 2.2 ct)
    double liveSmoothCoef = 0.1;               // 1 - exp (-1 / (liveSmoothS * sr)), set in prepare()
    double liveTarget = 1.0;                   // the target speed, recomputed when its inputs change (liveAdvance)
    bool liveTargetVoiced = false, liveSeenVoiced = false;
    int64_t liveSeenRecs = -1, liveSeenMarks = -1;
    int64_t markVersion = 0;                   // changes whenever a mark is added or moved
    int64_t recVersion = 0;                    // changes whenever a record is written
    double livePredict = 0.75;                 // linear prediction of the pitch from the last 2 spacings (periods;
                                               // MEASURED hard tune off the note: 0 2.3 ct, 0.5 1.2 ct, 1 1.4 ct)
    double liveDelaySum = 0.0, liveDelayMax = 0.0;   // tests: the real delay (samples) of the read head
    int64_t liveDelayN = 0;
    static constexpr int kLiveHistBins = 256;        // tests: delay histogram, 0.25 ms bins (up to 64 ms)
    std::array<int64_t, kLiveHistBins> liveDelayHist {};
    int64_t liveJumps = 0;                     // jumps so far (tests)
    bool realtime = true;
    double unvoicedHop = 176.0;
    Params params;

    std::vector<float> in[2], acc[2], accU[2], xfade, monoLp;
    Biquad aa1, aa2;
    int decPhase = 0;
    int numCh = 2;
    int64_t nIn = 0;

    PitchDetector detector;
    PitchTracker tracker;
    KeyDetector keys;
    PitchCorrector corrector;
    bool curVoiced = false;
    double curPeriod = 0.0;
    float lastInMidi = 60.0f;

    std::vector<Mark> marks;
    int markHead = 0, markCount = 0;
    double lastMarkPos = 0.0;
    bool lastMarkVoiced = false;

    Rec recs[kRecRing];
    int recWrite = 0, recCount = 0;

    Plan plan;
    bool planValid = false;
    double sNext = 0.0, lastS = -1.0e9, lastHOut = 0.0, lastSrcOffset = 0.0;
    double lastGrainSrc = -1.0e9;       // content position of the newest placed grain (records before it are used up)
    double usedMarkPos = -1.0e9;        // 1.7: the newest mark a placed grain used (source or period): marks up to it stay
    bool lastGrainVoiced = false;
    bool tailActive = false, xfadeArmed = false;
    double tailNext = 0.0, tailLast = 0.0, tailOffset = 0.0;
    int64_t xfadeEnd = -1;

    float mixSmooth = 1.0f, wetSmooth = 1.0f;

    // level of the shifted voice (updateLevelGain)
    bool levelActive = false, levelUp = false;
    float levelGain = 1.0f, levelHeld = 1.0f, levelPd = 0.0f, levelPv = 0.0f, levelFd = 0.0f, levelFv = 0.0f;
    float guardGain = 1.0f;             // output safety limiter (see process)
    int guardHoldLeft = 0;
public:
    float guardMin = 1.0f;              // lowest guard gain since this was last set to 1 (tests, logs)
private:
    static constexpr float kGuardCeiling = 0.89125094f;          // -1 dBFS
    static constexpr float kGuardReleaseSeconds = 0.080f;
    static constexpr double kGuardHoldSeconds = 0.010;
    float levelPowCoef = 0.0f, levelGainCoef = 0.0f, levelFastCoef = 0.0f, levelDownCoef = 0.0f;
    int levelCount = 0, levelMinCount = 960;
    static constexpr int kPeakBlocks = 4;
    static constexpr float kPeakMargin = 1.26f;                  // shifted peaks may exceed the dry's by this much (x)
    float peakD[kPeakBlocks] {}, peakV[kPeakBlocks] {}, peakDNow = 0.0f, peakVNow = 0.0f;
    int peakPos = 0, peakBlockLen = 240;

    // REALTIME <-> HQ: synthesis axis offset and the content offset ramp (setRealtime)
    static constexpr double kRampWetSeconds = 0.4;    // only the processed voice is heard
    static constexpr double kRampDrySeconds = 2.0;    // the dry is heard (MIX < 100 %% or bypass)
    int accLatency = 882;
    double rampFrom = 0.0, rampTo = 0.0, rampLen = 1.0, lagNow = 882.0;
    int64_t rampStart = 0;
    bool ramping = false;
};
} // namespace vstm
