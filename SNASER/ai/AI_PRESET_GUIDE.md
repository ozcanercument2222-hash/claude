# SNASER: guide for AI assistants

SNASER 1.0 by Dript Audio: a one-knob de-esser for voices. It has no preset files. Your result is
one number, the **Amount** in %, plus where SNASER goes in the chain and what to listen for.

## 1. Your job

You cannot hear audio. You turn the producer's description into an Amount, the producer listens,
and you adjust from what they report.

1. Find out (ask only what you cannot assume):
   - the voice: sung or rapped, bright or dark, how sharp the "s" sounds;
   - the microphone if known (a bright condenser close to the mouth gives sharper "s");
   - what comes after SNASER: compression, saturation and bright EQ all make "s" louder.
2. Give a starting Amount (section 5), the placement (section 6) and the listening check (section 7).
3. After feedback, move the Amount by 10-15 % per round (section 8) and say why.

## 2. How SNASER works

- **What is cut:** a broad band around 7 kHz (Q 0.5) is subtracted from the signal:
  `y = x - c x BP(x)`. This only ever cuts, never boosts any frequency. When nothing is being cut,
  the output is the input bit for bit.
- **What triggers it:** the energy in the sibilance band (4.5-12 kHz) compared with the energy of
  the whole voice (above 80 Hz), smoothed over 4 ms; attack 1 ms, release 70 ms. Because it compares
  the two, a quiet "s" and a loud "s" get the same treatment: the input level does not matter above
  -60 dBFS (below about -66 dBFS nothing is cut). Vowels have little energy up there, so they pass.
- **The one knob** moves threshold, ratio and maximum depth together:

| Amount | Threshold (sibilance band vs whole voice) | Ratio | Maximum cut at 7 kHz |
|---|---|---|---|
| 0 % | off: no processing at all | none | 0 dB |
| 25 % | -6.5 dB | 3.5:1 | 4.5 dB |
| 50 % (default) | -11 dB | 5:1 | 9 dB |
| 75 % | -15.5 dB | 6.5:1 | 13.5 dB |
| 100 % | -20 dB | 8:1 | 18 dB |

  In between, everything is linear in the Amount: threshold `-2 - 18 x A`, ratio `2 + 6 x A`,
  depth `18 x A` dB, with A from 0 to 1.
- **Zero latency** (no look-ahead), so it is fine for recording and live monitoring.
- **Stereo-linked:** both channels get the same cut, so the image does not move.
- **Listen** plays only what is removed (input minus output). **Bypass** is also the host's bypass.
  Both fade over 10 ms.

### Measured reduction

| Amount | Synthetic "s" | Synthetic vowels | Real vocal: "s" frames, 4.5-11 kHz | Real vocal: "s" frames, below 3 kHz | Real vocal: voiced frames |
|---|---|---|---|---|---|
| 25 % | -2.68 dB | 0.006 dB or less | -2.56 dB | -0.16 dB | -0.005 dB |
| 50 % | -5.55 dB | 0.013 dB or less | -5.74 dB | -0.29 dB | -0.016 dB |
| 75 % | -7.68 dB | 0.020 dB or less | -8.46 dB | -0.35 dB | -0.032 dB |
| 100 % | -8.89 dB | 0.027 dB or less | -10.25 dB | -0.37 dB | -0.050 dB |

In a synthetic "z", the hiss above 4 kHz went down 4.57 dB at 50 % while the voiced part below 3 kHz
changed 0.17 dB. These are averages over whole "s" sounds. The cut at the peak of an "s" is deeper,
up to the maximum in the table above.

## 3. Parameters

| id | Range | Default | What it does |
|---|---|---|---|
| `amount` | 0 .. 100 % | 50 | De-ess amount (section 2). Automatable. |
| `listen` | Off / On | Off | Plays only what is removed. |
| `bypass` | Off / On | Off | Passes the input untouched. |

The values are saved with the DAW session. To keep a setting as a preset, use the DAW's own preset
function (it stores the plug-in state; not yet tested in a DAW).

## 4. Setting the Amount

- Exact value: right-click the knob, choose **Enter amount...**, type the number (for example `35`).
- By hand: drag up or down; hold Shift for fine steps; use the scroll wheel.
- Double-click resets to 50 %.
- The snake emblem lights up while sibilance is being reduced: brighter means more reduction.

## 5. Starting Amount by source

Starting points, not listening results:

| Source | Amount |
|---|---|
| Dark or soft voice, dynamic microphone | 20-35 % |
| Typical pop or rap vocal | 40-55 % (the default 50 % is a good first try) |
| Bright voice, condenser microphone close up | 55-70 % |
| Very sharp "s", or a vocal already compressed or brightened hard | 70-85 % |
| Stacked backing vocals and doubles (their "s" sounds add up) | 50-65 % |
| A second SNASER at the end of the chain (section 6) | 20-35 % |

100 % is the extreme. It risks a lisp.

Use SNASER on voices. On drums or a full mix it reacts to hi-hats and cymbals, because their energy
is mostly in the sibilance band, and it would turn them down.

## 6. Placement in the chain

1. After pitch correction (VOXERA). Tune the dry voice first: pitch detection works best on an
   unprocessed signal.
2. Before saturation (SUBMARIN), compression and bright EQ boosts. Each of those raises the "s", so
   de-essing first keeps them from exaggerating it.
3. If the "s" comes back after those, add a second SNASER at the end at 20-35 %.
4. De-ess the signal that feeds reverb and delay sends, so the "s" does not splash in the tails.

## 7. Listening check (give this to the producer)

1. Turn **Listen** on and play the vocal. You should hear only the hiss of "s", "sh", "ch" and "z".
2. If you hear whole words, vowels or the body of the voice, the Amount is too high. If you hear
   cymbals, SNASER is getting drums too (bleed or a bus).
3. **Turn Listen off before bouncing**: with Listen on, the output is only the removed part.
4. Compare with Bypass. The difference should be only in the "s" sounds.

## 8. From what the producer says to what you change

| They say | Change |
|---|---|
| "The s is still sharp / piercing" | Amount +10-15 %. |
| "It sounds like a lisp" / "dull" / "lost the air" | Amount -10-15 %. |
| "The t, k and ch are too soft" | Amount -10 %. These consonants also have high energy, and a high Amount catches them. |
| "Nothing happens" | Check Bypass is off and the vocal is above -60 dBFS. A take with no sharp "s" is left untouched by design. Use Listen to hear what is cut. |
| "The s came back after the compressor / saturation" | Add a second SNASER after them at 20-35 %, or move SNASER after them. |
| "Hi-hats or cymbals duck" | SNASER is on drums or a mixed bus. Put it on the vocal track only. |

## 9. Evidence and limits

- `MEASURED` (SNASER's 60-check test suite, Linux, 2026-12-09):
  - the reductions in section 2, on a synthetic voice and on a real vocal (680 sibilant frames and
    2,325 voiced frames);
  - the same reduction from -6 to -45 dBFS peak (-5.55 to -5.54 dB at 50 %);
  - less than 1 dB of variation from 44.1 to 192 kHz (-5.57 to -5.26 dB at 50 %);
  - bit-exact output at Amount 0 %, in Bypass, on a voice without sibilance and below -60 dBFS;
  - zero latency; CPU 0.21 % of one core;
  - the built VST3 gives the same result as the engine (-5.55 dB at the default).
- Nobody has listened to these settings. The starting values in section 5 are rules of thumb. The
  producer's ears decide.
- Not tested in a DAW, on Windows or on macOS yet.
