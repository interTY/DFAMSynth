# FOLD knob + VCO wave banks — design

Date: 2026-12-14 · Branch: `revisit-2026-12` · Status: approved ("klingt super, fang an")

## Intent

The user loves what DFAM Synth does but wants the *whole sound character* to vary more,
not just the per-roll recipes. Today every sound runs through the same chain
(morphing VCOs → Moog-style ladder → one tanh drive → reso/ring/delay/reverb), so the
core character never changes. Two additions change the core:

1. **FOLD** — a wavefolder knob ("West Coast": metallic, glassy, bell-like overtones).
2. **Wave banks** — per-VCO bank selector; the WAVE knob morphs within the chosen bank.

## Approaches considered

- FOLD as a CHARAKTER switch (DFAM | FOLD, drive knob becomes fold amount) vs. **its own
  FOLD knob next to DRIVE** → user picked the knob ("b ist natürlich cooler"): fold and
  drive can be mixed.
- Wavetables: extend the existing WAVE morph range further vs. **a BANK selector per VCO**
  with WAVE morphing inside the bank → bank selector (proposed, approved): keeps the WAVE
  knob's full travel per bank and keeps CLASSIC exactly as today.

## Goals

### FOLD
- New parameter `fold` (0..1, default 0), knob **FOLD** in the VCF section next to DRIVE.
- Placement: on the mixed oscillator/noise signal **before the filter** (West Coast
  order), so filter cutoff and VCF envelope still tame the overtones and drums stay drums.
- `fold = 0` is bit-identical to today (stage bypassed).
- Higher fold → more folds → more upper harmonics, monotonically; loudness stays roughly
  constant (RMS within ±3 dB of fold 0 for the same input).
- Anti-aliased (my call: first-order ADAA on a sine folder, or oversampling — builder's
  choice, as long as the alias test passes). No zipper noise when the knob moves (smoothed).
- Lane target (append `fold` to `LaneTargets::table`, append-only) and mod-matrix
  destination (append "Fold" to the `modDst` list, append-only).
- Randomizer: RANDOM BEAT rolls fold > 0 sometimes (Industrial often, ~50 %; other styles
  ~15 %); RANDOM GROOVE ~20 % (never on SUB bass). Otherwise rolls set fold = 0, so no
  fold leaks from a previous roll.

### Wave banks
- New parameters `vco1Bank`, `vco2Bank`: choice {CLASSIC, VOCAL, DIGITAL, ORGAN, NOISE},
  default CLASSIC. UI: a small selector labelled **BANK** in each VCO section.
- CLASSIC = today's sine → tri → square → chaos morph, bit-identical.
- Other banks: WAVE 0..1 morphs smoothly across that bank's frames (≥ 4 frames each),
  played from band-limited, mip-mapped single-cycle tables (reuse/generalise the chaos
  table machinery) so high notes and pitch sweeps do not alias.
  - **VOCAL**: vowels A → E → I → O → U (formant-shaped harmonic spectra).
  - **DIGITAL**: hard PPG-style 8-bit-ish shapes with steps and gaps; cold, metallic.
  - **ORGAN**: drawbar mixes from hollow to full; soft and tonal.
  - **NOISE**: increasingly frayed cycles (denser, randomised-phase/amplitude spectra
    with a fixed seed), from tone to almost noise. Still pitched; that is expected.
- Bank switch while playing: no click (short crossfade, ~5–20 ms).
- FM, hard sync, pitch EG, lanes on WAVE keep working in every bank.
- The WAVE value readout names the position within the current bank where practical
  (builder's call; at minimum it must not show CLASSIC names for another bank).
- Randomizer: rolls a bank per VCO, biased by style (e.g. Industrial → DIGITAL/NOISE,
  Groove ACID/REESE → CLASSIC/DIGITAL, PLUCK → ORGAN/VOCAL); CLASSIC stays the most
  common overall so the familiar DFAM sound remains the base.
- Bank is not a lane target (stepped; switching per step would click).

### Both
- Saved in presets/state; old presets and sessions load with fold 0 and CLASSIC
  (`addMissingParamDefaults` already does this — covered by a test).

## Non-goals
- CHARAKTER switch, ACID/SCREAM filter models, LO-FI (later, maybe).
- Phaser, Granular (separate roadmap items).
- User-loadable wavetable files.

## Anti-goals
- Changing how existing presets sound.
- Clicks, zipper noise or audible aliasing from the new stages.
- A crowded UI: one knob and two small selectors, nothing more.

## Constraints
- JUCE 8 / CMake / VS2022, Release builds only.
- Real-time safe: tables built up front, not on the audio thread.
- Tests in `Tools/TestMain.cpp` (exit code = failures); render tool for listening.

## Left to the builder
- Exact fold curve, gain range and level compensation.
- Exact frame recipes per bank and frame count.
- Exact UI placement within the VCO/VCF sections (verify by snapshot, `--ui`).
