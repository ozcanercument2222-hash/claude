# VOXERA: preset guide for AI assistants

VOXERA 1.8 by Dript Audio (formerly "VSTM Tune"): pitch correction for vocals.
Files next to this guide:

- `VOXERA_Template.drp`: every preset parameter at its default, each explained with its range,
  default, choices and the exact engine formula. The plug-in's own code wrote it.
- `examples/*.drp`: working presets written by hand. Each one was loaded with the plug-in's own import
  code before shipping.

## 1. Your job

You cannot hear audio. You turn the producer's goal into settings, the producer listens, and you
adjust from what they report.

1. Find out (ask only what you cannot assume):
   - the song's key and scale, or "unknown";
   - the singer: high (soprano / alto), mid (tenor) or low (bass / baritone);
   - the goal: hard "autotune effect", modern pop, natural polish, or an effect (deep, chipmunk, octave);
   - whether they are recording live through it or mixing a finished take.
2. Start from the closest factory preset (section 6) and change as little as possible.
3. Deliver a readable `.drp` file (section 5) in a code block with its file name, the loading steps,
   the session settings to set by hand (section 4) and what to listen for.
4. After feedback, move one or two parameters per round (section 7) and say why.

## 2. How VOXERA works

1. It detects the sung pitch.
2. It chooses a target note, from one of:
   - Key + Scale;
   - a custom 12-note scale;
   - the MIDI notes being held, when "Target notes from MIDI" is on.
3. It pulls the voice to the target. Retune Speed sets how fast, Humanize relaxes the pull on long
   notes, and Pitch Correction sets how much of the distance is corrected.
4. It keeps or reshapes vibrato (Vibrato Scale; optional Synthetic vibrato).
5. Optional effects: Formant, Pitch Range (transpose), Octave shift, Scale transpose.
6. Mix blends the result with the dry voice.

**ROBOTISM** (`robotism`, 0 Robotic ... 50 Balanced ... 100 Human) is the character control. It does
much more than one setting:

- **Below 50 it speeds the correction up.** At 0 the correction is instant whatever Retune Speed
  says.
- **Above 50 it slows the correction down**, up to 4x at 100. It also:
  - widens the note hysteresis from 15 to 35 cents, so there are fewer flips between neighbouring notes;
  - adds automatic glides that follow the singer's own transitions (up to 110 ms);
  - decides notes on the vibrato-free pitch centre, from 25 upward;
  - adds an octave guard, from 25 upward.
- **The low end keeps the classic hard-tune warble**: a wide vibrato near a note boundary flips
  between notes. That flip is the effect people ask for.

The engine's exact formula (from `VOXERA_Template.drp`):

```
time constant = retune x speedMul x (1 + 6 x humanizeEff x sustain)      (below 0.5 ms: instant)
r = clamp((0.5 - robotism/100) x 2, 0, 1)                 robotic half
h = clamp((robotism/100 - 0.5) x 2, 0, 1) ^ 1.6           human half
speedMul    = (1 - r)(1 - r/2)(1 + 3h)
humanizeEff = clamp(humanize/100 x (1 - r) + 0.4 x h x (1 - humanize/100), 0, 1)
sustain     = smoothstep(0.08 s, 0.40 s, age of the note)
```

Effective correction speed of the factory presets, computed from that formula:

| Preset | Start of a note | Long notes | Note hysteresis | Auto glide | Auto attack |
|---|---|---|---|---|---|
| Hard Tune, Robot Voice | instant | instant | 15 ct | 0 ms | 0 ms |
| Trap Melodic | 1 ms | 1 ms | 15 ct | 0 ms | 0 ms |
| Modern Pop | 9 ms | 23 ms | 15 ct | 0 ms | 0 ms |
| Default Preset | 15 ms | 46 ms | 15 ct | 0 ms | 0 ms |
| Natural Pop | 42 ms | 181 ms | 19.6 ct | 25 ms | 16 ms |
| R&B Smooth | 49 ms | 189 ms | 17.6 ct | 14 ms | 9 ms |
| Vibrato Boost | 186 ms | 934 ms | 23.8 ct | 49 ms | 31 ms |
| Subtle Polish | 176 ms | 997 ms | 27.9 ct | 71 ms | 45 ms |

**Auto Character** (`autochar = 1`) lets ROBOTISM also set Retune Speed, Humanize and Vibrato Scale:

| robotism | retune | humanize | vibscale |
|---|---|---|---|
| 0 | 0 ms | 0 % | 60 % |
| 25 | 3.75 ms | 2.6 % | 80 % |
| 50 | 15 ms | 35 % | 100 % |
| 75 | 18.5 ms | 42.5 % | 100 % |
| 100 | 25 ms | 50 % | 100 % |

With Auto Character on, the `retune`, `humanize` and `vibscale` values in a file are overridden, so do
not bother writing them. Leave it off (0) when you want exact control, which is the usual case for an
AI.

## 3. Parameters stored in a preset (60)

Choices are written as their **index number**. Switches are 0 or 1. Everything else is in the units
shown.

### Core

| ID | Control | Range (default) | What it does |
|---|---|---|---|
| `correction` | Pitch Correction | 0 .. 100 % (100) | Share of the distance to the note that is corrected. 70-90 keeps some natural deviation. |
| `retune` | Retune Speed | 0 .. 200 ms (15) | Speed of the pull to the note. 0 = instant (hard tune), 5-15 modern pop, 20-40 natural, 60+ subtle. Scaled by ROBOTISM and Humanize (section 2). |
| `humanize` | Humanize | 0 .. 100 % (35) | Relaxes the correction on sustained notes (from 80 ms, full from 400 ms into a note), so long notes keep their movement. |
| `robotism` | ROBOTISM | 0 .. 100 (50) | Character from Robotic to Human (section 2). |
| `vibscale` | Vibrato Scale | 0 .. 200 % (100) | Depth of vibrato and fast pitch movement. 100 = as sung, 0 = almost flat (about 7 % left), 200 = about twice. Fast retune with low ROBOTISM flattens vibrato anyway, so it matters most with slower, more human settings. |
| `mix` | Mix | 0 .. 100 % (100) | Blend with the dry voice. Below 100 the dry and tuned voices overlap, which can sound doubled or chorused when they differ in pitch. |
| `autochar` | Auto Character | 0 / 1 (0) | See section 2. |

### Notes and scale

| ID | Control | Range (default) | What it does |
|---|---|---|---|
| `key` | Key | 0 = Auto, 1 C, 2 C#, 3 D, 4 D#, 5 E, 6 F, 7 F#, 8 G, 9 G#, 10 A, 11 A#, 12 B (0) | Tonic. Auto estimates it from the voice. Prefer the real key when known. |
| `scale` | Scale | 0 Chromatic, 1 Major, 2 Minor, 3 Harmonic Minor, 4 Melodic Minor, 5 Major Pentatonic, 6 Minor Pentatonic, 7 Blues, 8 Dorian, 9 Phrygian, 10 Lydian, 11 Mixolydian, 12 Hicaz (1) | Allowed notes. Chromatic = every semitone (safe when the key is unknown, but it only straightens pitch, it does not fix wrong notes). |
| `customscale` | Custom Scale | 0 / 1 (0) | 1 = the 12 notes below replace Scale. |
| `scalenote0` .. `scalenote11` | Custom Note 1, b2, 2, b3, 3, 4, #4, 5, b6, 6, b7, 7 | 0 / 1 (major: 1,0,1,0,1,1,0,1,0,1,0,1) | Index = semitones above the key. 1 = allowed target. |
| `scalebypass0` .. `scalebypass11` | Bypass Note 1 .. 7 | 0 / 1 (all 0) | 1 = a voice near that degree passes uncorrected (e.g. blue notes, passing notes). |
| `tolerance` | Tolerance | 0 Off, 1 5 ct, 2 10 ct, 3 15 ct, 4 25 ct, 5 35 ct, 6 50 ct (0) | A note may stay this close to the target as sung: more natural, less "perfect". |
| `confidence` | Confidence threshold | 0 Off, 1 0.50, 2 0.60, 3 0.70, 4 0.80 (0) | Below this detector clarity (breath, noise, growl, consonants) the correction fades out in 20 ms. |
| `transition` | Note transition | 0 Auto, 1 0 ms, 2 20 ms, 3 50 ms, 4 100 ms, 5 200 ms (0) | Glide between notes. Auto follows ROBOTISM. 0 ms = hard steps. |
| `attack` | Attack | 0 Auto, 1 0 ms, 2 10, 3 25, 4 50, 5 100, 6 200 ms (0) | Correction fade-in at the start of a phrase, so scoops into the first note survive. Auto = 70 x h ms. |
| `release` | Release | 0 Off, 1 50 ms, 2 100, 3 200, 4 400 ms (0) | Correction fade-out once a note has decayed 12 dB below its recent peak (natural note tails). |
| `adaptive` | Adaptive | 0 / 1 (0) | Follows the performance within fixed limits: vibrato and slides kept, fast runs corrected quicker. |
| `scaletranspose` | Scale transpose | index 0 .. 14 = -7 .. +7 scale steps (7 = 0) | Moves the voice by steps of the scale (C major +2: C -> E). Harmony-like effects. |

### Effects

| ID | Control | Range (default) | What it does |
|---|---|---|---|
| `formant` | Formant | -12 .. +12 semitones, step 0.1 (0) | Vocal character without changing pitch. Negative = bigger, darker throat; positive = smaller, brighter. +-1..3 is subtle, beyond +-5 is an effect. |
| `transpose` | Pitch Range | -12 .. +12 semitones (0) | Transposes the corrected voice. |
| `octave` | Octave shift | 0 = -2, 1 = -1, 2 = 0, 3 = +1, 4 = +2 octaves (2) | Added to Pitch Range (total clamped to +-24 st). |
| `formantfollow` | Formant follows transpose | 0 / 1 (0) | 1 = the formant moves with the transpose (chipmunk / monster). 0 = the timbre stays natural. |
| `protectcons` | Protect consonants from formant | 0 / 1 (0) | 1 = unvoiced sounds (s, t, f) are not formant-shifted. Use it with Formant. |
| `synthvib` | Synthetic vibrato | 0 Off, 1 Light (5 Hz, 15 ct), 2 Medium (5.5 Hz, 30 ct), 3 Wide (6 Hz, 50 ct) (0) | Adds vibrato 250 ms into a note (200 ms fade-in). For flat, robotic long notes. |

### Tuning systems

| ID | Control | Range (default) | What it does |
|---|---|---|---|
| `tuningsys` | Tuning system | 0 Equal, 1 Just, 2 Pythagorean, 3 Rast (quarter-tone), 4 Bayati (quarter-tone), 5 Custom (0) | Cents of each degree from the key's tonic. |
| `tunecents0` .. `tunecents11` | Custom tuning 1 .. 7 | -50 .. +50 cents (0) | Per-degree offset from the equal grid. Used only when `tuningsys = 5`. |

Quarter-tone systems, from the plug-in's tables:

- **Rast** (`tuningsys = 3`): the major 3rd and the major 7th are 50 cents flat. Use it with Major
  (`scale = 1`) on the makam's tonic, e.g. Rast on G: `key = 8`, `scale = 1`, `tuningsys = 3`.
- **Bayati** (`tuningsys = 4`): the minor 2nd is 50 cents sharp (half-flat second). Use it with Phrygian
  (`scale = 9`), e.g. Bayati on D: `key = 3`, `scale = 9`, `tuningsys = 4`.
  See `examples/Bayati on D (AI example).drp`.
- **Hicaz** is a scale (`scale = 12`: 1, b2, 3, 4, 5, b6, b7) in equal tuning.
- **Other makams or exact commas**: `tuningsys = 5` with `tunecents0..11`, plus `customscale = 1` and
  `scalenote0..11` to choose the degrees.
- All of these are tonal settings. They only load from a preset when "Presets keep key and scale" is
  off (section 5.2).

## 4. Session settings (not stored in presets)

These belong to the session. A preset never changes them. Tell the producer to set them on the
plug-in:

| Control | Choices | Advice |
|---|---|---|
| REALTIME | On (default) / Off | On: low latency for recording and live use (13 / 15 / 17 ms by Vocal Range). Off: high quality (40 ms), better for deep voices, for mixing; the DAW compensates the delay. For mixing, recommend Off (see the known issue in section 9). |
| Vocal Range | Soprano / Alto, Tenor / Mid (default), Bass / Baritone | Set it to the singer. A wrong range is a common cause of octave jumps and missed notes on low voices. |
| Tuning (A4) | 415 .. 466 Hz (440) | Only if the track is not tuned to 440 Hz. |
| Target notes from MIDI, Send notes as MIDI, MIDI: octave as played | On / Off | MIDI routing (VST3 and standalone only; Audio Unit effects get no MIDI). Held MIDI notes become the exact targets. |
| Bypass | On / Off | For comparing with the original. |

## 5. The preset file (readable `.drp`)

### 5.1 Format

```
# comment lines start with # or ;
[Preset]
format = VSTM-DRP-TEXT
format_version = 2
plugin = VOXERA
plugin_version = 1.8.0
state_version = 2
name = Lead v1

[Parameters]
retune = 30
humanize = 55
robotism = 75
tolerance = 2
```

- The `[Preset]` section with `format = VSTM-DRP-TEXT`, `format_version = 2` and `plugin = VOXERA`
  is required. Keep `plugin_version`, `state_version` and `name` as shown.
- `[Parameters]`: one `id = number` per line, with `.` as the decimal separator.
- **Every parameter you do not write loads at its default.** A preset is a complete sound, not a list
  of changes to the current one. Start from a factory preset's values (section 6) and add your
  changes.
- Values outside a range are clamped. Unknown IDs are ignored. A damaged line is skipped.
- Plain UTF-8 text with the `.drp` extension, at most 512 KB. Windows or Unix line endings both work.
- On import the preset is named from the `name =` line (or from the file name when there is none). An
  existing name is never overwritten: the new one gets a free name such as "Lead v1 (2)". Name the
  file the same, e.g. `Lead v1.drp`.

### 5.2 Key, scale and tuning are kept by default

The preset menu option **"Presets keep key and scale"** (Turkish UI: "Presetler ton ve diziyi
korur") is **on by default**. While it is on, loading a preset does not change the song's tonal
settings:

- `key` and `scale`;
- `customscale` and `scalenote0..11`;
- `scalebypass0..11`;
- `tuningsys` and `tunecents0..11`.

So, if your preset sets any of these:

- tell the producer to switch that option off before importing, **or**
- tell them to set those controls on the plug-in themselves (often simpler: the key belongs to the
  song, not to the sound).

All the other values (character, vibrato, effects, transitions) always load.

### 5.3 Loading

1. Click the preset name in VOXERA to open the preset menu.
2. Choose **"Import preset..."** (Turkish UI: "Preset içe aktar...") and pick the `.drp` file.

VOXERA checks the file, copies it into its preset folder and loads it. It then stays in the menu.
Alternatively, copy the file into the preset folder and reopen the menu:

- Windows: `%APPDATA%\VSTM Audio\VSTM Tune\Presets\`
- macOS: `~/Library/VSTM Audio/VSTM Tune/Presets/`

The folder keeps the product's former name so that old presets keep working.

### 5.4 Reading the producer's current settings

VOXERA saves the producer's own presets as binary `.drp` (unreadable for you). Ask for the values shown
on screen, or a screenshot, instead.

## 6. Factory presets (exact values)

Every parameter not listed is at its default. The default preset is retune 15, humanize 35,
robotism 50, correction 100, vibscale 100, everything else off or 0.

| Preset | Category | Non-default values |
|---|---|---|
| Default Preset | | (all defaults) |
| Hard Tune | Robotic | retune 0, humanize 0, robotism 0 |
| Robot Voice | Robotic | retune 0, humanize 0, robotism 0, formant -1 |
| Trap Melodic | Robotic | retune 4, humanize 15, robotism 18 |
| Modern Pop | Natural | retune 12, humanize 30, robotism 42 |
| Natural Pop | Natural | retune 25, humanize 50, robotism 70 |
| R&B Smooth | Natural | retune 35, humanize 45, robotism 64, vibscale 115 |
| Subtle Polish | Natural | correction 80, retune 60, humanize 70, robotism 88 |
| Vibrato Boost | Natural | retune 80, humanize 60, robotism 80, vibscale 170 |
| Deep Voice | Effects | robotism 55, formant -2.5, transpose -5 |
| Octave Down Monster | Effects | retune 5, robotism 25, formant -4, transpose -12 |
| Chipmunk | Effects | robotism 40, formant 4, transpose 7 |

## 7. From what the producer says to what you change

| The producer says | Try (one or two at a time) |
|---|---|
| "Too robotic / fake" | robotism +10..20; retune +10 ms; humanize +10..20; tolerance 2 (10 ct). |
| "Not tuned enough / still pitchy" | First check key and scale (wrong key = wrong notes). Then robotism -10, retune -5..10 ms, correction 100, tolerance 0. |
| "I want the hard autotune effect" | Hard Tune values; transition 1 (0 ms) for hard steps; correct key and scale matter even more. |
| "Notes jump to the wrong note / it flips between two notes" | Check key and scale and the Vocal Range (session). Then robotism +10 (wider hysteresis, centre on vibrato); confidence 2..3; scalebypass on the passing degree (a tonal setting, section 5.2). On the robotic side a little flipping is the effect itself. |
| "The vibrato sounds flattened" | vibscale 110..130; retune slower; humanize up; robotism above 60. |
| "Too much wobble in the vibrato" | vibscale 60..85. |
| "Long notes sound dead / static" | humanize +15; synthvib 1 (Light) for robotic styles. |
| "The start of phrases sounds too corrected" | attack 3..4 (25..50 ms). |
| "Note endings / tails sound processed" | release 2..3 (100..200 ms). |
| "Breaths, rasp or consonants sound weird" | confidence 2..3; protectcons 1 when Formant is used. |
| "Fast runs are smeared" | adaptive 1; or retune faster (-5 ms). |
| "Deeper / bigger voice, same notes" | formant -1.5..-3, protectcons 1. |
| "Brighter / younger voice, same notes" | formant +1..+3, protectcons 1. |
| "Octave lower / higher effect" | octave 1 (-1) or 3 (+1), or transpose -12 / +12; formantfollow 1 for monster or chipmunk, 0 to keep a natural timbre. |
| "Blend some of the real voice back" | mix 60..85 (expect some doubling where the pitches differ). |
| "Turkish makam melody" | Section 3, tuning systems; confirm the makam and its tonic with the producer. |

Typical ranges by style (starting points, not rules):

- **Hard tune / T-Pain**: retune 0, humanize 0, robotism 0..10.
- **Melodic trap**: retune 2..6, humanize 10..20, robotism 15..25.
- **Modern pop**: retune 10..15, humanize 25..35, robotism 40..50.
- **Natural pop / ballad**: retune 25..40, humanize 45..60, robotism 65..80, tolerance 1..2.
- **Transparent polish**: correction 70..85, retune 50..80, humanize 60..75, robotism 80..95.

## 8. Working method

1. Confirm the key and scale before anything else when the goal is "in tune": most "bad autotune"
   is a wrong key.
2. Give one preset at a time. Name versions ("Lead v1", "Lead v2") and list what changed.
3. Ask concrete listening questions:
   - "Do you hear steps between notes?"
   - "Does the vibrato sound flattened?"
   - "Do long notes waver?"
   - "Are the s and t sounds or the breaths strange?"
4. Compare with Bypass at the same level. VOXERA barely changes loudness, so differences are pitch
   and character.
5. Detection limits: heavy reverb, doubled takes, bleed or noise confuse any pitch detector.
   Recommend tuning the dry, single voice before effects.

## 9. Evidence and limits

- **Known issue (`MEASURED`, 2026-12-10, not fixed yet):** with REALTIME on, a train of short
  unpitched clicks (6-9 ms apart) sometimes makes the processed output slip 6-8 ms later than the
  reported latency and stay there, dropping some of the clicks. It happened with about 1 in 8 random
  click trains, on Linux and macOS (Windows runs the same engine code). On the same click trains with
  REALTIME off (HQ), the delay stayed exact. Real vocals were not measured for this. If the producer reports late or missing transients, smeared consonants or a
  flam against other tracks, advise REALTIME off.
- Parameter behaviour, formulas, factory values and the effective-speed table come from the
  plug-in's source code. The template was generated by the plug-in itself.
- The example presets were checked by importing them with the plug-in's own code.
- The recipes are reasoned starting points, **not** listening results. Nobody has heard them on the
  producer's material. Never present a setting's sound as a fact; the producer's ears decide.
