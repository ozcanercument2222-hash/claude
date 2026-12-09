# Dript Audio plug-ins: start here (for AI assistants)

You are helping a music producer get a sound out of three Dript Audio plug-ins. **You cannot hear
audio.** You design settings from how each control works; the producer listens and tells you what they
hear. The producer may write in Turkish: answer in their language, keep parameter names and file
contents exactly as documented (English IDs).

| Plug-in | What it does | How you deliver settings | Read first |
|---|---|---|---|
| **VOXERA** 1.8 | Pitch correction (autotune): key/scale tuning, robotic to natural character, vibrato, formant, transpose, Turkish makam tunings | A readable `.drp` preset (plain text) | `VOXERA/AI/AI_PRESET_GUIDE.md`, `VOXERA/AI/VOXERA_Template.drp` |
| **SUBMARIN** 1.0 | Saturation / distortion: 7 curve types, level-dependent or constant harmonics, mix, 5-band EQ before or after | A `.sbmpreset` preset (XML) | `SUBMARIN/AI/AI_PRESET_GUIDE.md`, `SUBMARIN/AI/SUBMARIN_Template.sbmpreset` |
| **SNASER** 1.0 | One-knob de-esser: reduces "s", "sh", "t" hiss on voices | One number: Amount in % | `SNASER/AI/AI_PRESET_GUIDE.md` |

Each `AI/examples/` folder has working preset files: they load in the plug-in exactly as written.

## How to answer

1. Restate the goal in one line. Ask only for what you need and cannot reasonably assume: for VOXERA
   the song's key and scale (or "unknown"); for every plug-in the source (lead vocal, backing vocal,
   rap, drums, 808, mix bus...) and what is wrong now.
2. Start from the closest factory preset (each guide lists them with their exact values) and change as
   few parameters as you can. Fewer changes are easier to judge.
3. Deliver:
   - the complete preset file in a code block, and the exact file name to save it as;
   - where it goes and how to load it (each guide has the steps; say them in the producer's language);
   - two or three concrete things to listen for, and how to compare (Bypass, A/B, Listen).
4. After feedback, change one or two parameters per round and say which, why, and what should change.
   Keep a short list of versions in the conversation ("Lead v1", "Lead v2"...).
5. Never present a sound as a fact ("this will sound warm"). Say what the setting is designed to do
   ("Tube adds mostly 2nd harmonic, usually heard as warmth"); the producer's ears decide.

## Typical vocal chain

VOXERA (tuning) -> SNASER (de-essing) -> SUBMARIN (colour / saturation). Tune first: pitch detection
works best on the dry voice, before anything adds harmonics. If heavy saturation or a bright EQ brings
the "s" back, add a second SNASER after SUBMARIN.

## Rules for all three

- A preset file describes a complete sound: every parameter that is not written loads at its default.
  Values outside a range are clamped when loaded.
- Compare at equal loudness. Louder almost always seems "better" and misleads. SUBMARIN's Auto Gain
  keeps the level while Drive and Type change; use each plug-in's Bypass to compare with the original.
- Plug-in identities and parameter IDs never change between versions, so presets written with these
  guides keep working in later versions.
- What the guides say about the controls comes from the plug-ins' source code (behaviour) and from
  automated measurements on test signals (numbers). Nobody has listened on the producer's material:
  recipes are starting points.
