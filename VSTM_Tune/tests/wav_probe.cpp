//==============================================================================
//  VSTM Tune - gercek kayitlar icin cevrimdisi render + analiz kaydi (JUCE gerektirmez)
//
//    wav_probe in.wav out.wav [--csv hops.csv] [--notes notes.csv] [name=value ...]
//    --notes: the note changes the plugin sends as MIDI (1.5): output time (s, latency included), note (-1 = off)
//
//  name: key (-1 = Auto, 0..11), scale (0..12), amount (0..1), retune (ms),
//        humanize (0..1), robotism (0..1), vibrato (0..2), formant (st),
//        transpose (st), mix (0..1), realtime (0/1), range (0..2), block (samples),
//        custom (custom scale: note mask 0..4095, bit i = i semitones above the key),
//        adaptive (0/1), follow (Auto key: follow key changes after the lock, 0/1),
//        lock (Auto key: start locked to this tonic 0..11, like a restored session),
//        switch (toggle REALTIME <-> HQ every this many seconds while rendering, at block boundaries;
//                the printed latency is the one at the end)
//
//  CSV: her analiz adimi (~2.9 ms) icin zaman (giris zaman cizgisinde, saniye),
//  voiced, giris perdesi, cikis perdesi (MIDI), hedef nota, sapma ve bayraklar.
//  Cikis WAV'i 32-bit float, motor gecikmesi KORUNUR (host'taki gibi); sona gecikme
//  kadar sessizlik eklenir, boylece girisin son ornekleri de cikar (cikis = giris + gecikme).
//  Desteklenen giris: PCM 16 / 24 / 32 bit ve 32-bit float; bozuk / kisa chunk reddedilir.
//==============================================================================
#include "dsp/TuneEngine.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace vstm;

namespace
{
struct Wav
{
    int channels = 0;
    double rate = 0.0;
    std::vector<std::vector<float>> data;
};

uint32_t rd32 (const unsigned char* p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }
uint16_t rd16 (const unsigned char* p) { return (uint16_t) (p[0] | (p[1] << 8)); }

bool readWav (const char* path, Wav& w)
{
    FILE* f = std::fopen (path, "rb");
    if (! f) return false;
    std::vector<unsigned char> b;
    unsigned char tmp[65536];
    size_t n;
    while ((n = std::fread (tmp, 1, sizeof (tmp), f)) > 0) b.insert (b.end(), tmp, tmp + n);
    std::fclose (f);
    if (b.size() < 12 || std::memcmp (b.data(), "RIFF", 4) != 0 || std::memcmp (b.data() + 8, "WAVE", 4) != 0) return false;

    int fmt = 0, bits = 0;
    size_t pos = 12;
    const unsigned char* pcm = nullptr;
    size_t pcmBytes = 0;
    while (pos + 8 <= b.size())
    {
        const uint32_t size = rd32 (b.data() + pos + 4);
        const size_t avail = b.size() - (pos + 8);                    // bytes really present after the header
        const unsigned char* body = b.data() + pos + 8;
        if (std::memcmp (b.data() + pos, "fmt ", 4) == 0)
        {
            if (size < 16 || avail < 16) return false;                // truncated / malformed fmt chunk
            fmt = rd16 (body);
            w.channels = rd16 (body + 2);
            w.rate = rd32 (body + 4);
            bits = rd16 (body + 14);
            if (fmt == 0xFFFE && size >= 26 && avail >= 26) fmt = rd16 (body + 24);   // WAVE_FORMAT_EXTENSIBLE sub-format
        }
        else if (std::memcmp (b.data() + pos, "data", 4) == 0)
        {
            pcm = body;
            pcmBytes = std::min ((size_t) size, avail);
        }
        pos += 8 + (size_t) size + (size & 1);
    }
    if (! pcm || w.channels <= 0 || w.rate < 8000.0 || w.rate > 768000.0) return false;
    // supported: PCM 16 / 24 / 32 bit and 32-bit float (anything else is refused before any sample is read)
    if (! ((fmt == 1 && (bits == 16 || bits == 24 || bits == 32)) || (fmt == 3 && bits == 32))) return false;

    const int bps = bits / 8;
    const size_t frames = pcmBytes / (size_t) (bps * w.channels);
    w.data.assign ((size_t) w.channels, std::vector<float> (frames));
    for (size_t i = 0; i < frames; ++i)
        for (int c = 0; c < w.channels; ++c)
        {
            const unsigned char* s = pcm + (i * (size_t) w.channels + (size_t) c) * (size_t) bps;
            float v = 0.0f;
            if (fmt == 3 && bits == 32)      { float x; std::memcpy (&x, s, 4); v = x; }
            else if (bits == 16)             v = (int16_t) rd16 (s) / 32768.0f;
            else if (bits == 24)             { int32_t x = (int32_t) ((uint32_t) s[0] << 8 | (uint32_t) s[1] << 16 | (uint32_t) s[2] << 24); v = (float) (x / 2147483648.0); }
            else if (bits == 32)             v = (float) ((int32_t) rd32 (s) / 2147483648.0);
            else return false;
            w.data[(size_t) c][i] = v;
        }
    return true;
}

bool writeWav (const char* path, const Wav& w)
{
    FILE* f = std::fopen (path, "wb");
    if (! f) return false;
    const uint32_t frames = (uint32_t) w.data[0].size();
    const uint32_t dataBytes = frames * (uint32_t) w.channels * 4;
    auto w32 = [&] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
    auto w16 = [&] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); w32 (36 + dataBytes); std::fwrite ("WAVE", 1, 4, f);
    std::fwrite ("fmt ", 1, 4, f); w32 (16); w16 (3); w16 ((uint16_t) w.channels);
    w32 ((uint32_t) w.rate); w32 ((uint32_t) w.rate * (uint32_t) w.channels * 4); w16 ((uint16_t) (w.channels * 4)); w16 (32);
    std::fwrite ("data", 1, 4, f); w32 (dataBytes);
    for (uint32_t i = 0; i < frames; ++i)
        for (int c = 0; c < w.channels; ++c)
            std::fwrite (&w.data[(size_t) c][i], 4, 1, f);
    std::fclose (f);
    return true;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf (stderr, "usage: wav_probe in.wav out.wav [--csv hops.csv] [--notes notes.csv] [name=value ...]\n");
        return 2;
    }
    Wav w;
    if (! readWav (argv[1], w)) { std::fprintf (stderr, "cannot read %s (PCM 16/24/32 or float32 WAV)\n", argv[1]); return 3; }

    TuneEngine::Params p;
    bool realtime = true;
    double rtLatMs = 0.0;      // 0 = the vocal range's REALTIME latency (1.7)
    double liveMs = 0.0;       // 1.7 LIVE prototype: > 0 = on, with this reported latency (ms)
    double liveSmoothMs = 0.0; // 1.7 LIVE prototype: read speed smoothing (ms, 0 = the engine's default)
    double livePredict = -1.0; // 1.7 LIVE prototype: linear pitch prediction (periods, < 0 = the engine's default)
    double liveSpan = -1.0, liveXf = -1.0;  // 1.8 LIVE: jump search span, crossfade periods (< 0 = the engine's defaults)
    double lpcOrder = -1.0, lpcFloor = -1.0, lpcWin = -1.0, lpcBw = -1.0, lpcPre = -1.0;  // 1.8 LIVE formant path
    double lpcBwF0 = 0.0; double lpcInterp = 1.0, lpcKSmooth = -1.0, lpcGlide = -1.0, lpcKChange = -1.0, lpcXover = -1.0, liveFormant = 0.0; double lpcLock = -1.0, lpcResLp = -1.0, lpcResLpOrd = 8.0, lpcEvery = -1.0;
    int block = 512;
    int lockKey = -1;
    double switchEvery = 0.0;
    const char* csvPath = nullptr;
    const char* notesPath = nullptr;
    for (int i = 3; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "--csv" && i + 1 < argc) { csvPath = argv[++i]; continue; }
        if (a == "--notes" && i + 1 < argc) { notesPath = argv[++i]; continue; }
        const auto eq = a.find ('=');
        if (eq == std::string::npos) { std::fprintf (stderr, "bad arg %s\n", a.c_str()); return 2; }
        const std::string k = a.substr (0, eq);
        const double v = std::atof (a.c_str() + eq + 1);
        if      (k == "key")       p.key = (int) v;
        else if (k == "scale")     p.scale = (int) v;
        else if (k == "amount")    p.amount = (float) v;
        else if (k == "retune")    p.retuneMs = (float) v;
        else if (k == "humanize")  p.humanize = (float) v;
        else if (k == "robotism")  p.robotism = (float) v;
        else if (k == "vibrato")   p.vibratoScale = (float) v;
        else if (k == "formant")   p.formant = (float) v;
        else if (k == "transpose") p.transpose = (float) v;
        else if (k == "mix")       p.mix = (float) v;
        else if (k == "range")     p.range = (int) v;
        else if (k == "custom")    { p.customScale = true; p.customMask = (uint16_t) ((int) v & 0x0fff); }
        else if (k == "adaptive")  p.adaptive = v != 0.0;
        else if (k == "follow")    p.followKeyChanges = v != 0.0;
        else if (k == "guard")     p.peakGuard = v != 0.0;
        else if (k == "backdate")  p.backdateSwitch = v != 0.0;
        else if (k == "fresh")     p.freshAnalysis = v != 0.0;
        else if (k == "swingkeep") p.swingKeep = v != 0.0;
        else if (k == "vibband")   p.vibratoBand = v != 0.0;
        else if (k == "tuning")    p.tuningRefHz = (float) v;
        else if (k == "protect")   p.protectConsonants = v != 0.0;
        else if (k == "ffollow")   p.formantFollowsTranspose = v != 0.0;
        else if (k == "transition") p.transitionMs = (float) v;
        else if (k == "bypassnotes") p.bypassMask = (uint16_t) ((int) v & 0x0fff);
        else if (k == "tolerance") p.toleranceCt = (float) v;
        else if (k == "confmin")   p.confidenceMin = (float) v;
        else if (k == "svibrate")  p.synthVibRateHz = (float) v;
        else if (k == "svibdepth") p.synthVibDepthCt = (float) v;
        else if (k == "octave")    p.octave = (int) v;
        else if (k == "midimask")  p.midiMask = (uint16_t) ((int) v & 0x0fff);
        else if (k == "midinote")  p.midiMinNoteS = (float) v;      // notes as MIDI: minimum note (s)
        else if (k == "performnote") p.midiNote = (int) v;          // MIDI perform: target note, octave as played
        else if (k == "scalesteps") p.scaleSteps = (int) v;         // diatonic transpose (steps of the scale)
        else if (k == "attack")    p.attackMs = (float) v;          // correction attack (ms, < 0 = automatic)
        else if (k == "natcentre") p.naturalCentre = v > 0.5;       // 1.6: vibrato-free note decision (internal switch)
        else if (k == "natmotion") p.naturalMotion = v > 0.5;       // 1.6: centre-only correction during a vibrato
        else if (k == "nattrans")  p.naturalTransition = v > 0.5;   // 1.6: the automatic glide follows the singer
        else if (k == "octguard")  p.octaveGuard = v > 0.5;         // 1.6: sudden octave jumps held 40 ms
        else if (k == "natref")    p.naturalCentreRef = (int) v;    // 1.6 experiments: 0 centre2, 1 = 2-pole 1.5 Hz
        else if (k == "release")   p.releaseMs = (float) v;         // correction release (ms, 0 = off)
        else if (k == "midigap")   p.midiMinGapS = (float) v;       // notes as MIDI: shortest break that ends a note (s)
        else if (k == "lock")      lockKey = (int) v;
        else if (k == "realtime")  realtime = v != 0.0;
        else if (k == "rtlat")     rtLatMs = v;                     // 1.7 experiments: fixed REALTIME latency (ms, 0 = by range)
        else if (k == "live")      liveMs = v;                      // 1.7 LIVE prototype (ms, 0 = off)
        else if (k == "livesmooth") liveSmoothMs = v;               // 1.7 LIVE prototype: read speed smoothing (ms)
        else if (k == "livepredict") livePredict = v;               // 1.7 LIVE prototype: pitch prediction (periods)
        else if (k == "livespan")  liveSpan = v;                    // 1.8 LIVE: jump search span (fraction of the period)
        else if (k == "livexf")    liveXf = v;                      // 1.8 LIVE: crossfade length (periods)
        else if (k == "lpcorder")  lpcOrder = v;                    // 1.8 LIVE formant path: envelope order
        else if (k == "lpcfloor")  lpcFloor = v;                    //   white-noise floor (dB under the power)
        else if (k == "lpcwin")    lpcWin = v;                      //   analysis window (ms)
        else if (k == "lpcbw")     lpcBw = v;                       //   bandwidth factor per order (1 = none)
        else if (k == "lpcpre")    lpcPre = v;                      //   pre-emphasis corner (Hz, 0 = off)
        else if (k == "lpcbwf0")   lpcBwF0 = v;                     //   extra pole widening (units of F0)
        else if (k == "lpcinterp") lpcInterp = v;                   //   envelope glides between analyses (1) or switches (0)
        else if (k == "lpcksmooth") lpcKSmooth = v;                 //   frame-to-frame smoothing of the envelope (0..0.95)
        else if (k == "lpckchange") lpcKChange = v;                 //   ... released on a change of sound (Itakura dB, 0 = never)
        else if (k == "lpcxover")  lpcXover = v;                    //   crossover to the plain read (Hz, 0 = none)
        else if (k == "liveformant") liveFormant = v;               // 1.8 LIVE: keep the formants while transposing
        else if (k == "lpcglide")  lpcGlide = v;                    //   gliding synthesis position (ms, 0 = read head)
        else if (k == "lpclock")   lpcLock = v;                     //   level lock time constant (ms, 0 = off)
        else if (k == "lpcreslp")  lpcResLp = v;                    //   residual low-pass (Hz, 0 = off)
        else if (k == "lpcreslpord") lpcResLpOrd = v;               //   ... its order (4 or 8)
        else if (k == "lpcevery")  lpcEvery = v;                    //   analysis every n-th hop
        else if (k == "rtwin")     p.rtWindow = (int) v;            // 1.7 experiments: REALTIME detector window
        else if (k == "block")     block = std::max (1, (int) v);
        else if (k == "switch")    switchEvery = std::max (0.0, v);
        else { std::fprintf (stderr, "unknown param %s\n", k.c_str()); return 2; }
    }

    TuneEngine e;
    e.setRealtimeLatencyMs (rtLatMs);
    if (liveMs > 0.0)
        e.setLiveMode (true, liveMs);
    if (liveSmoothMs > 0.0)
        e.setLiveSmoothing (liveSmoothMs / 1000.0);
    if (livePredict >= 0.0)
        e.setLivePrediction (livePredict);
    if (liveSpan >= 0.0)
        e.setLiveJumpSpan (liveSpan);
    if (liveXf >= 0.0)
        e.setLiveCrossfade (liveXf);
    e.setLiveFormantPreserve (liveFormant != 0.0);
    e.setLiveFormantAnalysis ((int) lpcOrder, lpcFloor, lpcWin, lpcBw, lpcPre);   // negative: engine defaults
    e.setLiveFormantSmoothing (lpcBwF0, lpcInterp != 0.0);
    if (lpcKSmooth >= 0.0 || lpcKChange >= 0.0)
        e.setLiveFormantFrameSmoothing (lpcKSmooth >= 0.0 ? lpcKSmooth : 0.7, lpcKChange);
    if (lpcGlide >= 0.0)
        e.setLiveFormantGlide (lpcGlide);
    if (lpcXover >= 0.0)
        e.setLiveFormantCrossover (lpcXover);
    if (lpcLock >= 0.0)
        e.setLiveFormantLevelLock (lpcLock);
    if (lpcResLp >= 0.0)
        e.setLiveFormantResidualLowpass (lpcResLp, (int) lpcResLpOrd);
    if (lpcEvery > 0.0)
        e.setLiveFormantAnalysisRate ((int) lpcEvery);
    e.setParams (p);                 // 1.7: as the plug-in does (prepareToPlay): the latency fits the range from the start
    e.prepare (w.rate, realtime);
    if (lockKey >= 0)
        e.requestKeyLock (lockKey, 1.0f);
    const int nc = std::min (2, w.channels);
    const int latency = e.getLatencySamples();
    const size_t inFrames = w.data[0].size();
    for (auto& c : w.data)                                  // flush the engine's delay: the end of the input comes out too
        c.resize (inFrames + (size_t) latency, 0.0f);
    const size_t frames = w.data[0].size();

    FILE* csv = csvPath ? std::fopen (csvPath, "w") : nullptr;
    if (csv) std::fprintf (csv, "time_s,voiced,in_midi,out_midi,note,deviation,note_change,settled,auto_key,key_state,key_conf,est_delay_s,clarity\n");
    FILE* notes = notesPath ? std::fopen (notesPath, "w") : nullptr;
    if (notes) std::fprintf (notes, "out_time_s,note\n");
    const double hopS = e.getHopSeconds();
    const double latS = e.getLatencySamples() / w.rate;
    int64_t hopIndex = 0;

    long switches = 0;
    long long processNs = 0;                 // time spent in process() only (no file I/O): the engine's load
    for (size_t pos = 0; pos < frames; pos += (size_t) block)
    {
        if (switchEvery > 0.0 && (double) pos >= (double) (switches + 1) * switchEvery * w.rate)
        {
            realtime = ! realtime;
            e.setRealtime (realtime);
            ++switches;
        }
        const int n = (int) std::min ((size_t) block, frames - pos);
        float* ch[2] = { w.data[0].data() + pos, nc > 1 ? w.data[1].data() + pos : nullptr };
        const int64_t blockStart = e.getInputSampleCount();
        const auto t0 = std::chrono::steady_clock::now();
        e.process (ch, nc, n);
        processNs += std::chrono::duration_cast<std::chrono::nanoseconds> (std::chrono::steady_clock::now() - t0).count();
        if (notes)
            e.takeNoteEvents (blockStart, [&] (int at, int note)
                              { std::fprintf (notes, "%.6f,%d\n", (double) (blockStart + at) / w.rate, note); });
        TuneEngine::DisplayPoint d;
        while (e.display.pop (d))
        {
            ++hopIndex;
            if (csv)
                std::fprintf (csv, "%.5f,%d,%.4f,%.4f,%d,%.4f,%d,%d,%d,%d,%.3f,%.5f,%.4f\n", hopIndex * hopS, (d.flags & TuneEngine::kVoiced) ? 1 : 0,
                              d.inMidi, d.outMidi, (int) d.note, d.deviation,
                              (d.flags & TuneEngine::kNoteChange) ? 1 : 0, (d.flags & TuneEngine::kSettled) ? 1 : 0,
                              e.detectedKey.load(), e.keyState.load(), e.keyConfidence.load(), d.analysisDelay, d.clarity);
        }
    }
    if (csv) std::fclose (csv);
    if (notes) std::fclose (notes);

    Wav out = w;
    out.channels = nc;
    out.data.resize ((size_t) nc);
    if (! writeWav (argv[2], out)) { std::fprintf (stderr, "cannot write %s\n", argv[2]); return 4; }
    std::printf ("rendered %zu frames (+%d flush) @ %.0f Hz, latency %d samples (%.1f ms), hop %.2f ms, guard_min %.6f, live_jumps %lld, "
                 "live_delay_mean_ms %.2f, live_delay_max_ms %.2f, live_delay_p50_ms %.2f, live_delay_p95_ms %.2f, live_delay_p99_ms %.2f, "
                 "process_load_pct %.3f\n",
                 inFrames, latency, w.rate, latency, latS * 1000.0, hopS * 1000.0, (double) e.guardMin, (long long) e.getLiveJumps(),
                 1000.0 * e.getLiveMeanDelay() / w.rate, 1000.0 * e.getLiveMaxDelay() / w.rate,
                 e.getLiveDelayPercentileMs (0.50), e.getLiveDelayPercentileMs (0.95), e.getLiveDelayPercentileMs (0.99),
                 100.0 * (double) processNs * 1.0e-9 / ((double) frames / w.rate));
    return 0;
}
