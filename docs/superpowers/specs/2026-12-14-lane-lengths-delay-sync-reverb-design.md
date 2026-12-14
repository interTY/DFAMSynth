# Lane lengths, delay sync, new reverb — design

Date: 2026-12-14 · Project: DFAM Synth (`D:\myplugin\dfaf`) · Branch: `revisit-2026-12`
User approved the design in conversation ("leg los, frag nicht mehr"); no further questions.

## Intent

Same goal as the previous two features: more variety and surprise, and fix things that sound or
read wrong. Three independent parts, built in this order.

## Part 1 — Per-lane step count (polymeter)

User: lanes should have individual lengths; a step count per lane (1–16) is better than a rate per lane.

- RATE stays global; the clock ticks for everyone.
- Every lane (PITCH, VELOCITY, PAN, L1–L5) has up to **16 steps** and its own **length 1–16**
  (default 8 → existing patches behave as before). A lane wraps at its length.
- Every clock tick is a hit, as today; VELOCITY decides loud/quiet/silent.
- Direction (FWD/BWD/PING) stays global; each lane moves within its own length. Positions are derived
  from a global tick counter `t` (0 at start): FWD `t % L`; BWD `(L - t % L) % L` (starts on step 1,
  then L, L-1 …, as today); PING period `2(L-1)` (L = 1 → always step 1). Host sync derives `t` from the
  host position, so every lane is locked to the song position in all directions.
- Each lane has its own play-head (the active step lights per lane).
- Length control: a small **LEN** number in each lane header (drag up/down, double-click = 8), and
  right-click on a step sets the lane's end there. Steps beyond the end are dimmed (still editable).
- Parameters: steps 9–16 added for `seqPitch`, `seqVel`, `seqPan`, `lane{L}_`; lengths `lenPitch`,
  `lenVel`, `lenPan`, `laneLen1..5` (int 1–16, default 8).
- Random Beat: PITCH/VEL/PAN length 8, steps 9–16 copy 1–8; rolled free lanes get length 8 or (≈50 %)
  one of 3, 5, 6, 7. Random Groove: PITCH/VEL length 8 or 16 (16: steps 9–16 are a variation of 1–8,
  2 steps changed), free lanes 8 or 4/6. AUTO and RND re-roll all 16 steps.
- AUTO "bars" keep counting 8 global ticks per bar.

## Part 2 — Delay sync

User: the delay seems synced but shows ms. (It is not synced: Random Groove computes a dotted 8th once.)

- New **SYNC** switch in DELAY (like the LFO's). On: TIME picks a note value from
  1/32, 1/16T, 1/16, 1/16D, 1/8T, 1/8, 1/8D, 1/4T, 1/4, 1/4D, 1/2 and follows the tempo (host tempo
  with HOST SYNC), not the RATE multiplier. Off: free time in ms as today.
- In sync mode the delay time is exactly the note value (no Karplus base offset); capped at the 2 s
  buffer. A lane on DLY TIME has no effect while SYNC is on (my call).
- UI: the TIME knob shows the note-value parameter while SYNC is on (same place).
- Random Groove's echo uses SYNC with 1/8D (or 1/4, 1/8T).
- Params: `delaySync` (bool, default off), `delayDiv` (choice above, default 1/8).

## Part 3 — Reverb: PLATE and GATE

User: the reverb sounds unbelievably cheap; also wants an 80s gated reverb — both.

- Replace `juce::Reverb` (Freeverb) with an own algorithmic reverb (Dattorro-style plate: input
  diffusers + modulated figure-eight tank, stereo taps). Dense, bright, smooth modulated tail, no
  flutter/metallic ringing.
- **Mode switch PLATE / GATE** (`reverbMode` choice, default PLATE). SIZE, TONE, MIX stay.
- PLATE: SIZE sets decay (short room-like to long plate, RT60 roughly 0.3–6 s).
- GATE: a large dense reverb cut hard by a gate that the dry signal opens (classic 80s: room + keyed
  noise gate). Each hit opens the gate; SIZE sets the hold time ≈ 80–600 ms; fast attack, ~10 ms
  release. No tail after the gate closes.
- Existing 30 ms pre-delay and TONE low-pass on the wet signal stay.
- Random Beat rolls GATE sometimes (my call ≈ 30 % when reverb is used).

## Constraints

- Release builds, TDD in `DFAMTests`, no allocation/locks on the audio thread.
- Old states/presets load safely (new params get defaults; length 8 keeps old timing).
- Editor stays 1280×958.

## Approaches

- Lanes: per-lane rate (user's first idea) vs per-lane step count — user chose step count.
- Reverb: tweak Freeverb vs new algorithm — user approved a new algorithm; GATE as a mode of the same
  engine rather than a second reverb, so one set of knobs serves both.

## Left to the builder

Reverb internals (delay lengths, diffusion and modulation amounts, gate threshold), exact LEN widget
look, the groove variation rule, test details.
