# Step modes (REST / TIE / ratchets) and probability — design

**Why:** beats and grooves are static between re-rolls. The user wants
probability and ratchets, and with them explicit rests and ties.
Agreed in chat on 2026-12-15. The user's one change to my sketch: **don't make
rows shorter, make the window taller.**

## What the user sees
- **STEP row** replaces the step-number header above the lanes (all 16 cells).
  - A cell shows the step number for PLAY, `–` for REST, `⌒` for TIE, and
    `×2`/`×3`/`×4` for a ratchet.
  - Click cycles PLAY > REST > TIE > ×2 > ×3 > ×4 > PLAY. Right-click resets to PLAY.
  - The current step is highlighted as before. The row follows the PITCH lane
    (its position and length); cells past that length are dimmed.
- **PROB row**: a new lane under VELOCITY, 0–100 %, default 100 %.
  - It has a length box, RND and AUTO like the other fixed rows.
- The window grows by one lane plus a taller header (+34 px). The rows keep
  their height.

## Behaviour (per clock step)
- The mode is read at the PITCH lane's position. The probability is read at
  the PROB lane's position.
- Every step that is not REST rolls its probability once. A step that fails
  its roll acts as REST, and that includes all of a ratchet's hits.
- **PLAY**: triggers the envelopes. Pitch, velocity and pan move to this step.
- **REST**: nothing happens. The previous hit rings out. Pitch, velocity and
  pan stay on the step that last sounded.
- **TIE**: no trigger. Pitch (with glide) and pan move to this step; velocity
  stays. The note is held: the VCA stops decaying from the hit before the tie
  through the last tied step, then decays normally. The filter envelope keeps
  running, as on a 303. (Changed after the user's report "tie does not seem
  to work": the note had already decayed by the time the tied step came.)
- **×N**: like PLAY, plus N-1 more hits spaced evenly inside the step. The
  spacing follows the actual step length, including swing, in both free and
  host-locked mode. Every hit has the step's velocity.
- **Unchanged**:
  - Manual TRIG and ADV always sound.
  - Drone mode never retriggers.
  - Free lanes L1–L5 follow the clock as before.
  - The step LED and auto-randomize count clock steps.
- **Silent hits** (velocity 0) still cut the sound, as before. Old presets get
  PLAY / 100 % through the existing missing-parameter defaults, so they sound
  the same.

## Parameters
- `seqMode1..16`: choice PLAY, REST, TIE, ×2, ×3, ×4; default PLAY.
- `seqProb1..16`: 0..1; default 1.
- `lenProb`: 1..16; default 8.

## Randomizers
- Whole-patch rolls reset modes to PLAY, probabilities to 1 and `lenProb` to 8.
  The PROB lane's auto-randomize is switched off.
- Beats: a rest in the pattern (`-`) becomes REST (velocity stays 0).
  - The RANDOM BEAT checksum changes on purpose because of this.
  - RANDOM RHYTHM writes the modes for its new pattern.
  - RANDOM KIT keeps modes and probabilities.

## Built by me
- The engine lives in `Sequencer`. It keeps the tick of the step that last
  sounded for each of pitch, velocity and pan, and decides the hits; the
  processor asks `hitNow()`.
- The sequencer has its own RNG, which tests can seed.
