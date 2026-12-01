# Vocal Prep 0.1.0

Vocal clean-up before the mix: vocal staging plus four cleaning stages (De-noise, De-reverb,
De-breath, De-bleed), with the beat on the sidechain driving De-bleed. JUCE 8, C++17, VST3 and
Standalone (AU optional on macOS). Same manufacturer as VSTM Tune (VSTM Audio, `Vstm`), plug-in
code `Vprp`.

## Signal flow

```
vocal in ──► VOCAL STAGING ──► De-bleed ──► De-noise ──► De-reverb ──► De-breath ──► out
               (gain to the        ▲
               target RMS)         │
beat (sidechain) ──────────────────┘
```

- **VOCAL STAGING**: click it, then play the vocal. It measures the level of the *singing* (100 ms
  blocks, gated at -50 dBFS and 20 dB under the running level, so gaps and breaths do not count) and
  applies one gain that brings it to the target RMS (default -18 dB, the white marker on the RMS
  meter; drag the marker to change it). The gain is smoothed (0.3 s), limited to +-24 dB, and
  applied *before* the cleaning, so every stage sees a consistent level. What it learned is saved
  with the session: a reloaded project is staged from its first note. Double-click the button (or
  right-click, *Learn again*) to learn again, for example for a new take.
- **De-bleed** (needs SC): the beat that leaked from the headphones into the vocal mic is cancelled
  with an adaptive filter that learns the bleed path from the sidechain (the beat itself), then a
  residual suppressor removes what is left. The filter learns only where the voice is quiet relative
  to the beat, and a second (background) filter guards against divergence.
- **De-noise**: removes steady noise (hiss, hum, room tone) under a noise floor it tracks
  continuously.
- **De-reverb**: shortens the room's tail after each note; rising and sustained notes are left alone.
- **De-breath**: finds breaths (unvoiced, quieter than the singing, breath-like spectrum) and turns
  them down.

The bars under the knobs show what each stage removes *now* (dB). The RMS meter shows the staged
vocal (300 ms RMS).

## Sidechain (SC)

Route the beat's track to Vocal Prep's **sidechain input** in your DAW, then switch **SC** on. If SC
is on but no beat arrives, the SC label turns amber and De-bleed shows *NO BEAT*. The sidechain bus
can be mono or stereo; the vocal bus mono or stereo (in = out).

## Latency

| Mode | Latency | Notes |
|---|---|---|
| Quality (default) | 1024 samples at 44.1 / 48 kHz (21-23 ms), 2048 at 88.2 / 96 kHz, 4096 at 176.4 / 192 kHz | reported to the host, which compensates it |
| ZERO LATENCY | 0 samples | for live tracking; minimum-phase filtering, a little less clean |

Bypass (the host's, or the Bypass parameter) is latency-compensated: the output is the input, bit
for bit, delayed by the reported latency.

## Parameters

Permanent IDs (`Source/Parameters/ParameterIDs.h`, version hint 1). Never rename or reuse one.

| ID | Name | Range | Default |
|---|---|---|---|
| `denoise` | De-noise | 0 - 100 % | 0 % |
| `dereverb` | De-reverb | 0 - 100 % | 0 % |
| `debreath` | De-breath | 0 - 100 % | 0 % |
| `debleed` | De-bleed | 0 - 100 % | 0 % |
| `sidechain` | Sidechain (SC) | Off / On | Off |
| `zerolatency` | Zero Latency | Off / On | Off |
| `staging` | Vocal Staging | Off / On | Off |
| `stagingtarget` | Staging Target | -30 - -10 dB (0.5 dB steps) | -18 dB |
| `bypass` | Bypass | Off / On | Off |

The saved state is XML (`<VocalPrep stateVersion="1" pluginVersion="0.1.0" ...>`) with the
parameters, the learned staging and the interface size. Loading validates everything: NaN,
infinite or text values take the default, out-of-range values are clamped, missing parameters take
their default, and damaged staging data is forgotten (staging learns again) instead of applying a
wrong gain.

## Interface

The approved mockup, on a 960 x 540 canvas, scalable from 70 to 160 % (fixed 16:9, the size is
saved). Knobs: drag up / right, **Shift** for fine, **double-click** = default, mouse wheel,
**right-click** = enter a value / default / the host's parameter menu. When the host bypasses the
plug-in, the interface dims and shows **BYPASSED**.

## Build

You need CMake 3.22+, a C++17 compiler and git. JUCE 8.0.6 is downloaded automatically, or pass a
local copy with `-DVP_JUCE_PATH=...`.

```
cmake -B build -DCMAKE_BUILD_TYPE=Release [-DVP_BUILD_TESTS=ON] [-DVP_JUCE_PATH=/path/to/JUCE]
cmake --build build --config Release --parallel 4
```

The VST3 lands in `build/VocalPrep_artefacts/Release/VST3/Vocal Prep.vst3`. On Windows the C++
runtime is linked statically (no Visual C++ Redistributable needed). On Linux install the usual
JUCE dependencies (ALSA, X11, Freetype, fontconfig, GL).

## Tests

- `VocalPrep_EngineTests`: the JUCE-free engine (`Source/DSP`) on synthetic material with known
  parts (voice, noise, room, breaths, beat + bleed), at 44.1 / 48 / 96 kHz, both modes.
- `VocalPrep_Tests [screenshot_folder] [--vst3 "<path>/Vocal Prep.vst3"]`: parameters, buses and
  the sidechain, latency reporting, bypass, staging, state, the editor (with screenshots) and the
  built VST3 loaded the way a host loads it. On Linux without a display: `xvfb-run -a ...`.

## Measured (synthetic material, 44.1 / 48 / 96 kHz)

All numbers are MEASURED by the tests on synthetic material with known parts (a sung vowel with
vibrato and phrases, noise 30 dB under it, a small room, breaths, a beat leaking in 24 dB under
the beat). They are not listening results.

| Stage at 100 % | Removed | Singing level |
|---|---|---|
| De-noise | noise between phrases -18.5 to -20.6 dB | -0.03 to -0.11 dB |
| De-reverb | room tail -18.7 to -19.8 dB | -0.2 to -0.35 dB |
| De-breath | breaths -29.8 to -30.0 dB | -0.13 to -0.19 dB |
| De-bleed (SC) | bleed between phrases -25.6 to -35.9 dB | 0.00 to -0.01 dB |

- **De-bleed as it is really used** (switched on while the song plays, the song starting anywhere
  in the filter's block grid, staging learning at the same time): at least 15 dB, typically
  23 - 30 dB of the bleed removed. A leak only 10 dB under the voice is the weak spot: 11 - 23 dB.
- **Vocal staging**: singing at -31 dB RMS comes out at -17.9 dB RMS (target -18).
- **CPU** (everything on, stereo vocal + stereo sidechain, one core of the test machine): 2.2 %
  at 48 kHz, 2.9 % in zero latency, 4.3 % / 6.4 % at 96 kHz.
- **pluginval** (Linux, strictness 10, 44.1 / 48 / 96 kHz, blocks 64 - 1024, fuzzing): passed.

## Not verified yet

- Not yet tried in a real DAW (sidechain routing, latency compensation, automation, HiDPI on
  Windows, resizing in the host's window).
- No listening test yet: every number above is MEASURED on synthetic material, not judged by ear.
  Real vocals (strong reverb, loud bleed, very breathy singers) still need a listening check.
- De-bleed models a bleed path up to the filter length (1024 samples: 21 - 23 ms at 44.1 / 48 kHz,
  about 11 ms at higher rates); bleed through a longer room path, or a path that keeps changing
  (a singer moving a lot), is only partly removed.
- macOS (AU) is not built or tested.
