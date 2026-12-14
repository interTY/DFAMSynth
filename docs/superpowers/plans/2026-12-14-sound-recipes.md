# Sound Recipes Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Random Beat picks a kick type × snare type and Random Groove picks a bass type, so that rolls sound clearly different.

**Architecture:** Recipes live in `Source/Randomizer.cpp`.
- Kick and bass types set the whole voice.
- Snare types write per-step offsets on lanes L4 and L5, on the snare steps only.
- `rollFreeLanes` is limited to L1–L3.

**Tech Stack:** C++17, JUCE 8, the existing test executable `Tools/TestMain.cpp`.

**Spec:** docs/superpowers/specs/2026-12-14-sound-recipes-design.md

## Global Constraints
- Release builds only: `cmake --build build --config Release --target DFAMTests`.
- No DSP changes and no new parameters.
- State properties for tests: `beatKick`, `beatSnare`, `bassType` (upper-case type names), and `beatPattern` (8 chars from K S G H O C T -).

## Review Focus
1. Recipe lane offsets plus knob positions push a parameter to its end: the lane clamps, nothing blows up. Covered by the peak checks in `recipesBounded`.
2. METAL with the resonator also rolled globally: the global resonator is overridden, `resoMix` base is 0 and the lane only opens it on snare steps. Covered by `snareLanesOnlySnareSteps`.
3. A pattern with no S or G steps: the snare lanes stay all 0 (also in `snareLanesOnlySnareSteps`).
4. The AUTO lane randomizer is never enabled on L4 or L5, so it can't scramble the recipe. Covered by `snareLanesOnlySnareSteps`, which checks `autoRnd_lane4` and `autoRnd_lane5` are 0.
5. Existing tests `randomBeatLanes` and `grooveNoVco2FreqLane` keep holding for L1–L3.

---

### Task 1: Recipes + tests

**Files:**
- Modify: `Source/Randomizer.cpp`
- Test: `Tools/TestMain.cpp`

- [ ] **Step 1: Write the failing tests**
  - `recipeTypesReached`: 250 seeds each.
    - Beat: every kick type in {BOOM, PUNCH, CLICK, GRIT, THUD} and every snare type in {DRY, CLAP, METAL, DULL, SIZZLE} is seen at least 15 times.
    - Groove: every bass type in {SUB, ACID, FM, PLUCK, REESE} is seen at least 15 times.
  - `snareLanesOnlySnareSteps`: on L4 and L5, offsets are nonzero only on S and G steps of `beatPattern`, for steps 1–8 and 9–16. A pattern without S or G has all zeros. AUTO is off on L4 and L5.
  - `snareTypesSoundDifferent`: render patterns and slice 0–150 ms of each snare step. Medians per type:
    - `brightness` of CLAP > 1.5 × that of DULL;
    - ring ratio (RMS 80–200 ms / RMS 0–40 ms) of METAL > 1.5 × that of DRY.
  - `kickTypesSoundDifferent`: on step 1 (always a kick), the tail ratio (RMS 150–300 ms / RMS 0–40 ms) median of BOOM > 3 × that of CLICK. Render with the step longer than 300 ms (tempo 60, rate 1x).
  - `bassTypesSoundDifferent`: brightness median of ACID > 2 × that of SUB, over the first 2 s of the pattern.
  - `recipesBounded`: 40 beats and 40 grooves render 2 s each, finite, with peak < 1.5.
  - Update `checkLaneRolls`: its curated-target rules apply to L1–L3 only.
- [ ] **Step 2: Run them.** Expected: FAIL (properties missing, all types unseen).
- [ ] **Step 3: Implement the recipes** per the spec tables, in `randomizeBeat` and `randomizeGroove`. Add a lane-count argument to `rollFreeLanes`.
- [ ] **Step 4: Run the full suite.** Expected: ALL PASSED.
- [ ] **Step 5: Renders.** Write `renders/kit_*.wav` (one per snare type) and `renders/bass_*.wav` (one per bass type). Listen-check the peaks.
- [ ] **Step 6: Commit** "Randomizer: kick/snare/bass sound recipes".

### Task 2: Verification
- [ ] Build Standalone + VST3. Before building, check the standalone isn't open.
- [ ] Final review by a fresh opus reviewer, one fix pass, then push. The user asked for commit + push earlier.
