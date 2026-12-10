# SUBMARIN: preset guide for AI assistants

SUBMARIN 1.0 by Dript Audio: saturation and distortion with seven curves, two modes and a 5-band EQ.
Files next to this guide:

- `SUBMARIN_Template.sbmpreset`: every preset parameter at its default, each explained in a comment.
- `examples/*.sbmpreset`: working presets written by hand. Each one was checked against the
  plug-in's loading rules before shipping.

## 1. Your job

You cannot hear audio. You turn the producer's goal into settings, the producer listens, and you
adjust from what they report.

1. Find out (ask only what you cannot assume):
   - the source: vocal, 808 / bass, drums, a bus, the master, a guitar or synth;
   - the goal: warmth, weight, edge / presence, glue, grit, fuzz, lo-fi;
   - how strong: "just colour", "clearly driven" or "destroyed";
   - whether the punch (transients) must survive.
2. Start from the closest factory preset (section 6) or example and change as little as possible.
3. Deliver a `.sbmpreset` file (section 5) in a code block with its file name, the loading steps,
   the session setting to check (Oversampling, section 4) and what to listen for.
4. After feedback, move one or two parameters per round (section 7) and say why.

## 2. How SUBMARIN works

```
in ──┬───────────────────────── delay (= oversampling latency) ─────────────── dry ─┐
     └─ Pre EQ ─ tape emphasis ─ up ─ [M/S] curve [M/S] ─ down ─ de-emphasis ─ DC ─ wet ─ Mix ─ Post EQ ─ Output ─ out
```

- **Drive** is gain into the curve, linear in dB: `gain dB = -6 + 0.42 x Drive %`.
  0 % = -6 dB, 10 % = -1.8, 25 % = +4.5, 40 % = +10.8, 50 % = +15, 60 % = +19.2, 75 % = +25.5,
  100 % = +36 dB.
- **The curves** pass quiet signals unchanged (slope 1 at zero) and bend as the signal inside the
  curve approaches full scale. In **Saturation** mode the curve sees the signal itself, so a track
  peaking at -6 dBFS distorts far more than one peaking at -20 dBFS with the same Drive. Ask for or
  estimate the track's level.
- **Harmonic** mode divides the signal by its own envelope (instant attack, 25 ms hold, 100 ms
  release), saturates that, and puts the envelope back. The same harmonics are added at every level
  and peaks and transients are kept. Drive alone sets the amount; the input level does not matter.
- **Auto Gain** (on by default) cancels the level change of Drive and Type, so they change the
  colour, not the loudness. It is calibrated with a sine at -18 dBFS RMS. In Saturation mode a
  quieter signal comes out slightly louder and a hotter one slightly quieter, as with analog gear.
  **Off** in Saturation mode, nothing is compensated: the signal rises by the Drive gain until the
  curve flattens it near full scale. Set Output by hand (often -6 to -20 dB). Off in Harmonic mode,
  output peaks equal input peaks.
- **Mix** blends the dry and the saturated signal. The dry path has the same delay and phase, so
  there is no comb filtering. Lowering Mix lowers the distortion by about `20 x log10(Mix)` dB:
  50 % = -6 dB, 30 % = -10.5 dB.
- **EQ** has 5 bands: band 1 a low shelf, bands 2-4 bells, band 5 a high shelf. **Pre** shapes what
  is saturated: a boost drives that range harder, a cut keeps it clean. **Post** shapes the result
  after the Mix, like a normal EQ. **Off** bypasses the EQ.
- **M/S** saturates the mid (L+R) and side (L-R) separately: a loud centre vocal does not distort the
  sides. A mono signal stays mono.
- Every change is smoothed or cross-faded, so moving or automating anything does not click.

### The seven types

| Type | Index | Curve | Character |
|---|---|---|---|
| Classic | 0 | tanh | Smooth, odd harmonics only. The neutral choice. |
| Tape | 1 | softest knee; +6 dB high-frequency pre-emphasis before it, the exact inverse after | Highs saturate first and the result is the gentlest at high Drive. Glue, bus, master. |
| Tube | 2 | tanh with a bias | 2nd harmonic dominant at low Drive (warm, thick); odd harmonics take over above about 60 %. |
| Diode | 3 | exponential knee, harder on the negative side | 2nd and 3rd harmonics about equal from the start: grit. |
| Transistor | 4 | clean, then a firm knee | Almost clean until the knee, then bright odd harmonics. Punch, crunch. |
| Fuzz | 5 | biased tanh with 12 dB extra gain | Heavy distortion even at 0 % Drive; square-ish. Leads, effects. |
| Clip | 6 | hard clip, small knee | Perfectly clean below full scale, then flat-topped. Loud, aggressive, lo-fi. |

### How much distortion: THD by Drive

THD (total harmonic distortion) for a 1 kHz sine, harmonics 2-10, in dB relative to the
fundamental, at Mix 100 %. Rough reading: below -40 dB (1 %) is colour more than distortion; -30 to
-20 dB (3-10 %) is clear warmth or grit; above -15 dB (18 %) is obvious distortion; -7.4 dB is the
ceiling (a square wave). These are rules of thumb, not listening results. Music has many frequencies
at once, so it also produces intermodulation and sounds more distorted than a sine at the same
setting.

**Saturation mode, track peaking at -15 dBFS (a normal mix level)**

| Drive | Classic | Tape | Tube | Diode | Transistor | Fuzz | Clip |
|---|---|---|---|---|---|---|---|
| 0 % | -64 | -61 | -38 | -38 | clean | -21 | clean |
| 10 % | -55 | -52 | -34 | -34 | -89 | -17 | clean |
| 25 % | -43 | -40 | -28 | -28 | -64 | -13 | clean |
| 40 % | -31 | -29 | -22 | -22 | -39 | -11 | clean |
| 50 % | -24 | -23 | -19 | -19 | -25 | -10 | -48 |
| 60 % | -17 | -19 | -16 | -15 | -16 | -9 | -15 |
| 75 % | -11 | -14 | -11 | -12 | -11 | -8 | -10 |
| 100 % | -8 | -11 | -8 | -8 | -8 | -7 | -8 |

**Saturation mode, track peaking at -6 dBFS (a hot track)**

| Drive | Classic | Tape | Tube | Diode | Transistor | Fuzz | Clip |
|---|---|---|---|---|---|---|---|
| 0 % | -46 | -43 | -29 | -29 | -70 | -14 | clean |
| 10 % | -38 | -35 | -25 | -26 | -53 | -12 | clean |
| 25 % | -26 | -25 | -20 | -20 | -30 | -10 | clean |
| 40 % | -17 | -18 | -15 | -15 | -16 | -9 | -14 |
| 50 % | -12 | -15 | -12 | -12 | -11 | -8 | -10 |
| 60 % | -10 | -13 | -10 | -10 | -9 | -8 | -9 |
| 75 % | -8 | -12 | -8 | -8 | -8 | -7 | -8 |
| 100 % | -7 | -11 | -7 | -8 | -7 | -7 | -7 |

**Harmonic mode, any level**

| Drive | Classic | Tape | Tube | Diode | Transistor | Fuzz | Clip |
|---|---|---|---|---|---|---|---|
| 0 % | -34 | -32 | -23 | -24 | -46 | -12 | clean |
| 10 % | -27 | -26 | -20 | -20 | -31 | -11 | clean |
| 25 % | -17 | -18 | -15 | -15 | -16 | -9 | -15 |
| 40 % | -11 | -14 | -11 | -11 | -10 | -8 | -10 |
| 50 % | -9 | -13 | -9 | -10 | -9 | -8 | -8 |
| 60 % | -8 | -12 | -8 | -9 | -8 | -7 | -8 |
| 75 % | -8 | -11 | -8 | -8 | -8 | -7 | -7 |
| 100 % | -7 | -11 | -7 | -7 | -7 | -7 | -7 |

Harmonic mode is much stronger than Saturation mode at the same Drive, because the curve always
sees a full-scale signal. Use lower Drive (or a lower Mix) there.

## 3. Parameters stored in a preset (23)

Values are written in real units. Choices are written as their index number.

| id | Range | Default | What it does |
|---|---|---|---|
| `drive` | 0 .. 100 % (step 0.1) | 25 | Gain into the curve, -6 .. +36 dB (section 2). |
| `mix` | 0 .. 100 % | 100 | Dry/wet. 0 % = the input (delayed by the oversampling latency). |
| `output` | -24 .. +24 dB (step 0.1) | 0 | Final level after everything. |
| `type` | 0 Classic, 1 Tape, 2 Tube, 3 Diode, 4 Transistor, 5 Fuzz, 6 Clip | 0 | The curve. |
| `mode` | 0 Saturation, 1 Harmonic | 0 | Level-dependent or level-independent saturation. |
| `stereo` | 0 Stereo, 1 M/S | 0 | Left/right or mid/side processing. |
| `eqPlace` | 0 Pre, 1 Post, 2 Off | 0 | Where the EQ sits. |
| `eq1Freq` / `eq1Gain` / `eq1Q` | 20 .. 20000 Hz / -12 .. +12 dB / 0.3 .. 6 | 50 / 0 / 0.71 | Band 1, low shelf. |
| `eq2Freq` / `eq2Gain` / `eq2Q` | same | 200 / 0 / 0.9 | Band 2, bell. |
| `eq3Freq` / `eq3Gain` / `eq3Q` | same | 1000 / 0 / 0.9 | Band 3, bell. |
| `eq4Freq` / `eq4Gain` / `eq4Q` | same | 5000 / 0 / 0.9 | Band 4, bell. |
| `eq5Freq` / `eq5Gain` / `eq5Q` | same | 12000 / 0 / 0.71 | Band 5, high shelf. |
| `autoGain` | 0 Off, 1 On | 1 | Level compensation for Drive and Type (section 2). |

Any band can sit at any frequency, but keep the shelves at the ends (band 1 low, band 5 high), because
their shapes are fixed by band number.

## 4. Session settings (not stored in presets)

Tell the producer to set these by hand when they matter.

| Setting | Choices | Notes |
|---|---|---|
| Oversampling | Off, 2x, 4x (default), 8x | Removes aliasing (grainy, inharmonic highs) from hard curves. Measured with Clip at 80 % Drive on a 5 kHz sine: Off -11.1, 2x -21.4, 4x -30.4, 8x -29.8 dB of energy off the harmonic series. Latency at 48 kHz: Off 0, 2x 49, 4x 61, 8x 65 samples (the host compensates). CPU, one core, stereo, 48 kHz: Off 0.14 %, 2x 0.8 %, 4x 1.3 %, 8x 2.3-2.4 %. Use Off for live monitoring at very low latency, 4x for mixing. |
| Bypass | Off / On | Also the host's bypass. Bypassed output is the input, delayed by the same latency. |

## 5. The preset file (`.sbmpreset`)

### 5.1 Format

```xml
<?xml version="1.0" encoding="UTF-8"?>
<SUBMARINPreset name="Warm Vocal v2" version="1" plugin="SUBMARIN 1.0.0">
  <Param id="drive" value="30"/>
  <Param id="type" value="2"/>
</SUBMARINPreset>
```

Rules, from the plug-in's loader:

- The root element must be `SUBMARINPreset`. Each sound parameter is a `<Param id=".." value=".."/>`.
- A parameter you leave out loads at its **default** (section 3), not at the current value. Write all
  23 when you change an existing sound; use the template.
- A value outside its range is clamped and snapped to the step. Unknown ids and non-numbers are
  ignored. XML comments are allowed.
- The file must be 256 KB or smaller.
- The **file name** (without `.sbmpreset`) is the name shown in the preset menu.

### 5.2 Loading

1. In SUBMARIN, click the preset name at the top (or the menu icon at the top right) and choose
   **Open Preset Folder**.
2. Save the file there as `<Preset Name>.sbmpreset`.
3. Click the preset name again. The folder is read each time the menu opens, so the preset appears
   at once under **User**. Choose it.

Preset folder:

- Windows: `Documents\Dript Audio\SUBMARIN\Presets`
- macOS: `~/Documents/Dript Audio/SUBMARIN/Presets`

To compare two versions, load the first, press **A/B**, load the second, and switch with A/B.

### 5.3 Reading the producer's current settings

Ask the producer to choose **Save Preset As...**, then open the saved file in a text editor and paste
it to you. That shows every current value.

## 6. Factory presets (exact values)

All have Auto Gain on. EQ bands not listed are at their defaults (0 dB).

| Preset | Drive | Mix | Out | Type | Mode | Stereo | EQ | Changed bands (freq Hz, gain dB, Q) |
|---|---|---|---|---|---|---|---|---|
| Default Preset | 25 | 100 | 0 | Classic | Saturation | Stereo | Pre | none |
| Blue Glow | 6 | 100 | 0 | Classic | Saturation | M/S | Pre | 1: 35, -3, 0.71; 2: 150, +2.7, 0.8; 3: 1300, +9.4, 0.6; 4: 5000, +2.7, 0.9; 5: 15000, -1, 0.71 |
| Warm Vocal | 32 | 75 | 0 | Tube | Saturation | Stereo | Pre | 1: 80, -2, 0.71; 2: 300, -1.5, 1.0; 4: 3500, +2, 0.8; 5: 12000, +2, 0.71 |
| Tape Glue | 38 | 100 | 0 | Tape | Saturation | Stereo | Post | 1: 60, +1, 0.71; 5: 14000, -1, 0.71 |
| Tube Bass | 48 | 65 | 0 | Tube | Saturation | Stereo | Pre | 1: 80, +3, 0.71; 2: 400, -2.5, 1.2; 5: 8000, -4, 0.71 |
| Drum Crunch | 62 | 50 | 0 | Transistor | Saturation | Stereo | Pre | 2: 180, +3, 0.8; 4: 4000, +2, 0.9 |
| Fuzz Lead | 72 | 100 | -2 | Fuzz | Saturation | Stereo | Pre | 1: 120, -6, 0.71; 3: 1200, +3, 0.7 |
| Gentle Master | 14 | 100 | 0 | Tape | Saturation | M/S | Pre | none |
| Lo-Fi Clip | 78 | 85 | 0 | Clip | Saturation | Stereo | Pre | 1: 200, -8, 0.71; 5: 5000, -10, 0.71 |
| Harmonic Air | 40 | 35 | 0 | Classic | Harmonic | Stereo | Pre | 1: 2000, -12, 0.71; 5: 9000, +3, 0.71 |
| Diode Grit | 55 | 70 | 0 | Diode | Saturation | Stereo | Pre | 3: 900, +2, 0.9 |
| Punchy Harmonics | 45 | 60 | 0 | Transistor | Harmonic | Stereo | Pre | none |

Examples in `examples/`: **808 Weight** (Tube, Harmonic, Drive 45, Mix 55, Pre low shelf 90 Hz +3,
high shelf 6 kHz -6), **Rap Vocal Edge** (Diode, Drive 55, Mix 30, Pre 200 Hz -6, 1.5 kHz +3 Q 0.7),
**Bus Glue MS** (Tape, Drive 18, M/S, Post high shelf 14 kHz -1).

## 7. From what the producer says to what you change

| They say | Change (in this order) |
|---|---|
| "I can't hear it" / "not enough" | Drive +10 to +15. In Saturation mode a quiet track saturates little (section 2): raise Drive more, or switch to Harmonic. Raise Mix if it is below 100. |
| "Too much" / "too distorted" | Drive -10 to -15, or Mix down (50 % = 6 dB less distortion). |
| "Harsh" / "fizzy" / "brittle highs" | Pre EQ high shelf cut (band 5: 6-10 kHz, -3 to -6 dB) so the highs saturate less; or Type Tape; or Drive down. Check that Oversampling is 4x or 8x. |
| "Muddy" / "boomy" / "farty low end" | Pre EQ low shelf cut (band 1: 100-200 Hz, -3 to -6 dB) so the lows stay clean; or a Post bell cut at 200-400 Hz. |
| "Thin" | Type Tube (2nd harmonic), or a Pre low shelf boost (+2 to +4 dB at 80-120 Hz). |
| "Lost the punch" / "squashed" | Mode Harmonic, or Mix 40-60 % (parallel), or Drive down. |
| "Louder than bypass" | Auto Gain on (`autoGain` 1). With it off, lower Output by about the Drive gain. |
| "Quieter than bypass" | Output up a little. A hot track with Auto Gain on comes out slightly quieter. |
| "The 808 disappears on a phone" | Tube or Classic, Harmonic mode, Drive 40-55, Mix 50-70: adds upper harmonics that small speakers can play. |
| "The vocal needs presence, not grit" | Harmonic mode, Classic, Drive 30-45, Mix 25-40, Pre low shelf at 1.5-2 kHz, -12 dB, so only the highs are saturated. |
| "Sides are too wide or crunchy" | Stereo M/S, or a lower Drive. |
| "The tail swells right after a hit" (Harmonic mode) | Drive down, Mix down, or Mode Saturation. |
| "Grainy" / "metallic" on Clip or Fuzz | Oversampling 4x or 8x; then Drive down or a Pre high shelf cut. |

### Starting ranges by source

| Source | Type | Mode | Drive | Mix | EQ |
|---|---|---|---|---|---|
| Vocal, warmth | Tube | Saturation | 20-35 | 50-80 | Pre: low shelf 80 Hz -2 |
| Vocal, edge (rap) | Diode / Transistor | Saturation | 45-60 | 25-40 | Pre: 200 Hz -6, 1.5-3 kHz +3 |
| Vocal, air | Classic | Harmonic | 30-45 | 25-40 | Pre: low shelf 2 kHz -12 |
| 808 / bass | Tube | Harmonic | 40-55 | 50-70 | Pre: low shelf 80-90 Hz +3, high shelf 6-8 kHz -4 to -6 |
| Drums, crunch | Transistor | Saturation | 55-70 | 40-55 | Pre: 180 Hz +3, 4 kHz +2 |
| Drums, keep punch | Transistor | Harmonic | 35-50 | 50-65 | none |
| Mix bus, glue | Tape | Saturation | 15-40 | 100 | Post: high shelf 14 kHz -1 |
| Master | Tape | Saturation, M/S | 8-18 | 100 | none |
| Guitar / synth lead | Fuzz | Saturation | 60-80 | 100 | Pre: low shelf 120 Hz -6; Output -2 |
| Lo-fi | Clip | Saturation | 70-85 | 80-90 | Pre: low shelf 200 Hz -8, high shelf 5 kHz -10 |

## 8. Working method

1. Ask for the track's peak level if they use Saturation mode: it decides how hard the curve is hit.
2. Give one preset at a time. Name versions ("Vocal Warm v1", "v2") and list what changed.
3. Ask concrete listening questions:
   - "Does it sound warmer, or just louder?" (Auto Gain should keep the level the same.)
   - "Do the s and t sounds get harsher?" (Saturation brings sibilance up; SNASER before SUBMARIN
     helps.)
   - "Is the low end cleaner or muddier?"
   - "Do the hits still punch?"
4. Have them compare with Bypass at the same loudness. Never accept "better" because it is louder.
5. On the master or mix bus keep Drive low and use 4x or 8x Oversampling.

## 9. Evidence and limits

- `MEASURED` (the plug-in's test suite, Linux, 48 kHz, 2026-12-10):
  - Auto Gain keeps a -18 dBFS RMS sine within 0.03 dB (Saturation) and 0.07 dB (Harmonic) for
    every Type and Drive.
  - Classic at Drive 50: THD -71.6 / -32.2 / -12.4 dB at -40 / -20 / -6 dBFS peak in Saturation
    mode, and -9.2 dB at all three levels in Harmonic mode.
  - The EQ's applied response is within 0.02 dB of the drawn curve (Pre and Post).
  - Mix 0 %, Bypass and an M/S mono input are exact; changes of Type, Mode, Stereo and Mix do not
    click.
  - Latency, aliasing and CPU are as in section 4.
- The THD tables in section 2 are computed from the curve formulas in `Source/DSP/Shapers.h`. They
  reproduce the four measured Classic values above exactly. They hold for a steady 1 kHz sine at Mix
  100 %.
- Nobody has listened to these settings. The source ranges in section 7 are starting points from the
  factory presets and the measurements, not listening results. The producer's ears decide.
- Not tested in a DAW, on Windows or on macOS yet.
