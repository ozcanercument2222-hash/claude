# SNASER (Dript Audio)

One-knob de-esser. VST3 (Windows, macOS, Linux), AU (macOS) and a standalone app.
Zero latency, mono or stereo (stereo-linked).

## Controls

| Control | What it does |
|---|---|
| Knob (DE-ESS) | Amount, 0 to 100 % (default 50 %). Drag up/down, Shift for fine steps, double-click to reset, scroll wheel, right-click to type a value or change the window size. While you drag or hover, the label shows the value. |
| Wave icon (top left) | Listen: plays only what is being removed. |
| Power icon (top right) | Bypass (also the host's bypass). |
| IN / OUT | Peak meters; the readouts hold the peak for 1.5 s and turn red at 0 dBFS. |
| Snake emblem | Lights up while sibilance is being reduced (brighter = more reduction). |

Window: 300 x 300, 450 x 450 or 600 x 600 (right-click menu or the host's window frame). The size
is saved with the session.

## How it works

`y = x - c * BP(x)`: a 7 kHz band-pass (Q 0.5) is subtracted from the signal. This only ever cuts
(never boosts any frequency), and when nothing is being cut the output is the input bit for bit.
The amount `c` comes from a detector that compares the energy of the sibilance band (4.5 - 12 kHz)
with the energy of the whole voice, so a quiet "s" and a loud "s" are treated the same (input level
does not matter above -60 dB). The knob moves threshold, ratio and maximum depth together
(up to 18 dB at the band centre). Source: `Source/DSP/DeEsser.h` (no JUCE dependency).

## Build

```
cmake -S . -B build -G Ninja -DSNS_JUCE_PATH=/path/to/JUCE      # JUCE 8.0.6; without it JUCE is downloaded
cmake --build build --target SNASER_VST3
```

Options: `SNS_BUILD_STANDALONE` (ON), `SNS_BUILD_AU` (ON, macOS), `SNS_BUILD_TESTS` (OFF).

## Tests

```
cmake -S . -B build -DSNS_BUILD_TESTS=ON && cmake --build build --target SNASER_Tests SNASER_VST3
build/SNASER_Tests_artefacts/Release/SNASER_Tests <screenshot-dir> --vst3 build/SNASER_artefacts/Release/VST3/SNASER.vst3
```

60 checks: bit-exact passthrough (Amount 0, no sibilance, Bypass, below -60 dB), reduction of a
synthetic "s" and "z" against vowels, level and sample-rate independence, cut-only response,
Listen = input - output, stereo link, click-free switching, garbage input, CPU, parameters, state,
editor interaction and screenshots, and the built VST3 loaded like a host. `--vocal file.f32 rate`
adds a real vocal (interleaved stereo float32). `tests/engine_probe.cpp` is a JUCE-free quick probe.

## Identity (never change after release)

Manufacturer code `Drpt`, plug-in code `Snsr`, bundle id `com.driptaudio.snaser`,
parameter ids `amount`, `listen`, `bypass`.

## Credits

Interface art: Dript Audio mockup. Font: Michroma (SIL Open Font License 1.1,
`Resources/fonts/OFL-Michroma.txt`).
