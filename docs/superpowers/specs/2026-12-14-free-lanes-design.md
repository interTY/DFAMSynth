# Free sequencer lanes — design

Date: 2026-12-14 · Project: DFAM Synth (`D:\myplugin\dfaf`) · Branch: `revisit-2026-12`

## Intent

The user's complaint: every patch "sounds like this one device" (the real DFAM has the same problem).
They want sounds that are fresh, new, surprising. The resonator (done) widened the palette of
*timbres*; this feature widens the palette of *movement*: any knob can be sequenced per step, so
a patch's filter, resonator, FX etc. can move with the pattern instead of staying static.

This replaces the planned gesture recorder (Huebox port). The user proposed this instead,
because the movement is tied to the sequencer, visible and editable.

## Goals

- The sequencer keeps three fixed lanes **PITCH, VEL, PAN** and gets **5 free lanes** below them
  (today's WAVE, RING, DLY PITCH lanes become free lanes 1–3; two new ones are added).
- Each free lane has one **target**: any continuous knob of the synth. The lane modulates that knob
  step by step.
- Step values are an **offset around the knob** (user's choice "A", like CV adding to the knob on
  the real DFAM): step range −100 %…+100 % of the knob's full (normalised) range; 0 = exactly where
  the knob stands. Result = clamp(knobNorm + stepValue, 0, 1). Turning the knob moves the whole
  pattern; the knob stays a live performance control.
- **Assign by drag & drop**: drag a free lane's name onto a knob. Alternative: click the lane name →
  popup menu listing all targets plus "Remove" (also the accessible path).
- A knob with a lane on it shows a coloured ring in the lane's colour and a dot following the
  current effective value. The lane header shows the target ("→ CUTOFF").
- **Per-lane GLIDE** knob in each lane header (PITCH, PAN and all free lanes): 0 = values jump at
  the step, max = glides over the whole step length (glide time is a fraction of the current step
  length, so it follows tempo). **VEL gets no glide** (velocity only acts at the hit).
- The global **GLIDE** knob is removed; its role becomes the PITCH lane's glide, with the new
  step-fraction range (the old range was too extreme). Drone mode still forces a minimum pitch glide.
- Two lanes on the same knob add up (then clamp).
- RND and AUTO buttons stay on every lane, free lanes included.
- Target and per-lane glide are ordinary APVTS parameters → saved in presets/state, automatable.
- Random Beat re-rolls the free lanes' targets and steps (see "Calls made" below); targets come from a
  curated, musically sensible subset (e.g. cutoff, resonance, reso decay/tone/mix, delay mix/feedback,
  FM, VCO2 freq, noise level).

## Non-goals

- No gesture recorder.
- No special "Delay Pitch" target. The current DLY PITCH behaviour (Karplus delay tuned per step) is
  dropped; user: "old presets don't matter".
- The mod matrix (LFO/Velocity/Random → destination) stays untouched.
- Switches, choice menus, Tempo, Volume (`vcaLevel`), Swing, and the step knobs themselves are not
  targets.
- No per-lane depth knob (step values are the depth).

## Anti-goals

- Loading any old preset or state must never crash or produce NaN/garbage, even when parameters are
  missing, extra (e.g. old `seqDelayPitch_*`), or a stored target index points to nothing.
  Unknown/out-of-range target → lane is empty. (User: "make sure they load without the plugin
  crashing, even if a value runs into nothing".) Old presets may sound different; that's fine.
- No zipper noise: a slow glide on e.g. cutoff or resonator tune must sound smooth. Applying lane
  values only once per audio block (up to 512+ samples) is not enough for smooth glides; use a
  control rate of at most ~32 samples or per-sample smoothing where the target is read.
- The audio thread never allocates or locks for this.

## Constraints

- JUCE 8, CMake, Release builds only. Existing test app `DFAMTests` (Tools/TestMain.cpp) — new
  behaviour gets tests there (TDD).
- Target list is a **fixed, append-only** list of parameter IDs, stored as a choice parameter
  (`laneTarget1..5`, index 0 = none). Never reorder it, only append, so saved indices stay valid.
- Parameters are read into locals once per block in `processBlock` today (`PluginProcessor.cpp`
  ~line 690 on); lane modulation hooks in there and must also reach values used inside the sample
  loop at control rate.
- Window: the sequencer gains two rows; lanes get flatter so the editor does not grow beyond the
  current 1280×958 design size.
- Standalone verification: user keeps the standalone open — warn before killing, relaunch after.

## Approaches considered

1. **Gesture recorder (Huebox port)** — record knob movements as loops snapped to 8-step cycles.
   Rejected by the user in favour of 2: movement hidden in a recording, not editable per step.
2. **Free assignable sequencer lanes (chosen)** — movement is part of the pattern, visible,
   editable, randomisable with the existing RND/AUTO machinery.
3. **Absolute per-step values (parameter locks)** — rejected by the user ("A" chosen): knob would
   go dead while a lane is on it.

## Left to the builder

- Data layout of the free lanes (rename `seqWave_`/`seqRingMod_`/`seqDelayPitch_` to generic
  `lane1_..lane5_` step parameters, bipolar −1..1, default 0) and how the Sequencer exposes current
  per-lane values with glide.
- Glide curve (linear vs exponential within the step), and how swing/step length is obtained.
- Exact UI: drag source (lane name label), drop target (Knob component via
  `DragAndDropTarget`), ring/dot drawing, header layout with the small glide knob, lane colours.
- How effective values are shown on the knob without moving the APVTS parameter itself.
- How `Randomizer.cpp` code and the built-in presets using the old lane IDs are rewritten (remap
  or re-roll; old sound need not be preserved).

## Calls made after the builder check (my calls, user may override)

- **Sequencer not stepping** (stopped, MIDI-triggered, drone): lanes **hold the last step's offset**,
  like a stopped DFAM holds its step CV. Knob ring/dot show that held value. No jump on Stop/Start.
- **One glide engine for all lanes, pitch included** (user: the old glide's range was too extreme).
  Glide = fraction of the current step length: 0 = jump, max = glides over the whole step, never
  longer. The old tempo-independent lag (which could smear far beyond a step) is gone. Drone still
  forces a minimum pitch glide (my call: 0.85 of the new range).
- **Random Beat and whole-patch Randomize** (user's choice "A"): re-roll the free lanes completely,
  targets and steps; each roll leaves a random share of the free lanes empty (my call: 0–2 lanes
  get a target, from the curated subset, steps within ±30 %). User assignments are not protected.
- **Target list v1** (append-only, in this order after "none"): VCO decay, VCO1 EG amt, VCO1 freq,
  VCO1 wave, VCO1 level, VCO2 EG amt, VCO2 freq, VCO2 wave, VCO2 level, sub level, noise level,
  FM amount, filter cutoff, filter res, filter decay, filter EG amt, noise→VCF, drive, VCA decay,
  ring freq, ring mix, delay time, delay feedback, delay filter, delay mix, reverb decay,
  reverb filter, reverb mix, reso tune, reso track, reso decay, reso tone, reso structure, reso mix,
  LFO rate. Not targets: mod-matrix amounts, lane glide knobs, tempo, swing, volume, scale/MIDI,
  step knobs. Delay time is included on purpose (per-step warble is a sound). Only knobs in this
  list accept a drop.
- **Default targets** approximate today's sound: lane 1 → VCO1 wave, lane 2 → ring freq,
  lanes 3–5 empty.
