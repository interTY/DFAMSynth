# Free Sequencer Lanes Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the fixed WAVE / RING / DLY PITCH lanes with 5 free lanes that each modulate any assigned knob per step (offset around the knob), with a per-lane step-fraction glide, drag & drop / menu assignment, and Random Beat / Groove re-rolling them.

**Architecture:** A fixed, append-only target table (`Source/LaneTargets.h`) maps target index → parameter ID. A small DSP class `LaneGlide` ramps each lane's per-step value. In `processBlock`, every 32 samples the processor recomputes the effective value of every targeted knob (`denorm(clamp(norm(base) + Σ offsets))`) and re-derives everything that was computed once per block from it. The editor gets 8 lane rows (PITCH, VEL, PAN + 5 free), lane headers with target label, GLIDE knob, RND, AUTO; knobs become drop targets.

**Tech Stack:** C++17, JUCE 8, CMake, VS 2022 Build Tools. Tests in `Tools/TestMain.cpp` (`DFAMTests`, exit code = failures).

**Spec:** `docs/superpowers/specs/2026-12-14-free-lanes-design.md`

## Global Constraints

- Release builds only: `cmake --build build --config Release --target <DFAMTests|DFAMSynth_Standalone|DFAMSynth_VST3|DFAMRender>` from `D:\myplugin\dfaf`.
- Test run: `build\Tools\Release\DFAMTests.exe [nameFilter]` (find exact exe path with the first build; filter is case-sensitive substring).
- Audio thread never allocates or locks.
- Loading any old state/preset never crashes or yields NaN; unknown/out-of-range target → lane empty.
- Target list is append-only; index 0 = none. Never reorder.
- Lane control rate: effective target values recomputed at most every 32 samples (`kLaneControlInterval = 32`).
- Glide: fraction of the current step length; 0 = jump, 1 = reaches the new value exactly at the end of the step. Applies to PITCH, PAN and free lanes; VEL has none. Drone forces pitch glide ≥ 0.85.
- Lanes hold the current step's value when the sequencer is stopped (no reset to 0).
- Editor stays at design size 1280×958.
- The user keeps the standalone open: warn before killing it, relaunch after.

## Review Focus

1. Old state containing `glide`, `seqWave_*`, `seqRingMod_*`, `seqDelayPitch_*` and a `laneTarget` value outside the choice range → loads, renders finite, lane treated as empty (Task 1 test `oldStateLoadsSafely`).
2. Targets read only at block level (VCO freq → Hz, envelope decay times, delay/reverb coefficients, LFO increment, reverb params) must actually change within the block when a lane moves them (Task 3 test `laneMovesBlockLevelTarget`).
3. Lane at full offset on a knob already at its maximum or minimum, including skewed ranges (resoTune, resoDecay) → clamped, finite, no blow-up (Task 3 test `laneClampAtExtremes`).
4. All lanes on with step values 0 must leave the sound bit-identical to no targets (Task 3 test `zeroStepsUnchanged`).
5. Random Beat pressed repeatedly must not accumulate targets: each roll sets 0–2 targets and clears the rest (Task 5 test `randomBeatLanes`).

---

### Task 1: Parameters and target table

**Files:**
- Create: `Source/LaneTargets.h`
- Modify: `Source/PluginProcessor.h/.cpp`, `Source/Sequencer/Sequencer.h/.cpp`, `Source/Randomizer.cpp`, `Source/PluginEditor.cpp` (only what is needed to compile), `Tools/TestMain.cpp`

**Interfaces:**
- Produces:
  - `namespace LaneTargets { struct Info { const char* paramId; const char* label; }; constexpr int kNumFreeLanes = 5; extern/inline const std::array<Info, 36> table; int indexOf (const juce::String& paramId); /* -1 if not a target */ bool isTarget (const juce::String& paramId); juce::StringArray choiceNames(); }`
  - `table[0] = { "", "—" }`, then in this order: vcoDecay, vco1EgAmt, vco1Freq, vco1Wave, vco1Level, vco2EgAmt, vco2Freq, vco2Wave, vco2Level, subLevel, noiseLevel, fmAmount, filterCutoff, filterRes, filterDecay, filterEnvAmt, noiseVcfMod, drive, vcaDecay, ringModFreq, ringModMix, delayTime, delayFeedback, delayFilter, delayMix, reverbDecay, reverbFilter, reverbMix, resoTune, resoTrack, resoDecay, resoTone, resoStructure, resoMix, lfoRate. Labels short uppercase ("CUTOFF", "VCO1 WAVE", ...).
  - Parameters: `lane{L}_{s}` (L 1..5, s 1..8), float −1..1, default 0, name "Lane L Step s"; `laneTarget{L}` choice over `choiceNames()`, defaults: lane 1 → index of vco1Wave, lane 2 → index of ringModFreq, lanes 3–5 → 0; `pitchGlide`, `panGlide`, `laneGlide{L}` float 0..1 default 0.
  - Removed parameters: `glide`, `seqWave_*`, `seqRingMod_*`, `seqDelayPitch_*`. Sequencer loses wave / ring / delay-pitch setters and getters; gains `double getSamplesPerStep() const`.
  - Removed behaviour: Karplus delay pitch is fixed at 0 semitones (delay = 1/65.41 s + delayTime); ring frequency multiplier base becomes 1.0 (the knob is the frequency).

- [ ] **Step 1: Write failing tests** `laneParamsExist` and `oldStateLoadsSafely` in `Tools/TestMain.cpp`, registered in `tests[]`.

```cpp
// laneParamsExist
CHECK (LaneTargets::table.size() == 36 && LaneTargets::indexOf ("filterCutoff") == 13 && LaneTargets::indexOf ("tempo") == -1, "...");
for L in 1..5, s in 1..8: lane{L}_{s} exists, range -1..1, default 0
laneTarget1 default == indexOf("vco1Wave"); laneTarget2 == indexOf("ringModFreq"); laneTarget3..5 == 0
pitchGlide, panGlide, laneGlide1..5 exist; "glide", "seqWave_1", "seqDelayPitch_1" do NOT exist
// every table paramId (except [0]) names an existing float parameter of the processor

// oldStateLoadsSafely
take default state XML; append PARAM children id="glide" value 0.9, id="seqWave_1" value 0.3,
id="seqDelayPitch_3" value 12; set laneTarget1 value attribute to 999 and laneTarget2 to -5 and
laneTarget3 to "nan"; setStateInformation; then deterministicPatch + renderProc 2 s:
CHECK all finite and peak < 1.5; CHECK laneTarget1/2/3 each in [0, 35].
```

- [ ] **Step 2:** Build `DFAMTests`. Expected: compile error / FAIL (LaneTargets missing).
- [ ] **Step 3: Implement** the table, parameters, removals and compile fixes. Editor: temporarily point lane rows 4–6 at `lane1_`, `lane2_`, `lane3_` (bipolar, no snap); remove the GLIDE knob from the clock column. Randomizer: replace writes to removed IDs (`glide` → `pitchGlide`; `seqWave_` → `lane1_` with value mapped to bipolar `(v-0.5)*2*0.5`; `seqRingMod_`/`seqDelayPitch_` writes dropped; the "evolving" list uses keys `lane1`, `lane2`, `pan`). `addMissingParamDefaults` stays; make target reads robust by clamping the loaded index to [0, 35] (JUCE choice params already clamp; the test proves it).
- [ ] **Step 4:** Run `DFAMTests`. Expected: all tests pass (21 now: the 19 existing + 2). If an existing test breaks because it depended on removed behaviour, ledger a ruling.
- [ ] **Step 5: Commit** `git commit -m "Lanes: free lane parameters and target table; drop fixed wave/ring/delay-pitch lanes"`

### Task 2: LaneGlide

**Files:**
- Create: `Source/DSP/LaneGlide.h` (header-only)
- Modify: `CMakeLists.txt` if needed, `Tools/TestMain.cpp`

**Interfaces:**
- Produces: `class LaneGlide { public: void reset (float v); void setTarget (float target, float glide01, double stepSamples); float process(); /* one sample */ float current() const; float target() const; };`
- Behaviour: `setTarget` with a target different from the current target starts a linear ramp from the *current* value to the target lasting `glide01 * stepSamples` samples; `glide01 <= 0.001` or ramp length < 1 sample → jump immediately. Calling `setTarget` with the same target again does not restart the ramp. `process()` advances one sample and returns the value.

- [ ] **Step 1: Write failing tests** `glideZeroJumps`, `glideFullReachesAtStepEnd`, `glideRetargetFromCurrent`.

```cpp
LaneGlide g; g.reset (0.0f); g.setTarget (1.0f, 0.0f, 1000.0); CHECK (g.process() == 1.0f);
g.reset (0.0f); g.setTarget (1.0f, 1.0f, 1000.0);
  after 500 process(): |v - 0.5| < 0.01; after 1000: v == 1.0f (±1e-6); after 1200: still 1.0
g.reset (0.0f); g.setTarget (1.0f, 0.5f, 1000.0); after 250: ~0.5; g.setTarget (-1.0f, 0.5f, 1000.0);
  next process() within 0.01 of 0.5 (no jump), after 500 more: == -1.0
g.setTarget (-1.0f, 0.5f, 1000.0) again → value stays -1.0
```

- [ ] **Step 2:** Run `DFAMTests glide`. Expected: compile error / FAIL.
- [ ] **Step 3: Implement** `LaneGlide`.
- [ ] **Step 4:** Run `DFAMTests`. Expected: all pass.
- [ ] **Step 5: Commit** `git commit -m "LaneGlide: step-fraction linear glide"`

### Task 3: Processor applies lanes

**Files:**
- Modify: `Source/PluginProcessor.h/.cpp`, `Tools/TestMain.cpp`

**Interfaces:**
- Consumes: Task 1 parameters and `LaneTargets::table`, Task 2 `LaneGlide`, `Sequencer::getSamplesPerStep()`.
- Produces:
  - `static constexpr int kLaneControlInterval = 32;`
  - `float getLaneDisplayValue (int lane) const;` lane 0..4 → current effective normalised value (0..1) of that lane's target, or −1 if the lane has no target (atomic, published at each control tick, for the knob dot in Task 4).
  - `int getLaneTarget (int lane) const;` current clamped target index.
- Behaviour:
  - Per sample: free-lane `LaneGlide`s get `setTarget (stepValue[currentStep], laneGlide, samplesPerStep)` and `process()`; pitch uses a `LaneGlide` on the quantised step semitones with `pitchGlide` (drone: `max(g, 0.85)`), replacing the old one-pole glide; pan uses a `LaneGlide` with `panGlide`, followed by the existing ~5 ms anti-click smoothing.
  - Every `kLaneControlInterval` samples (and at sample 0): for each target t with ≥1 lane on it, `eff[t] = range.convertFrom0to1 (clamp (range.convertTo0to1 (base[t]) + Σ laneValue, 0, 1))`, using each parameter's own `NormalisableRange` (cache `RangedAudioParameter*` per target in the constructor). Then re-derive what is today computed once per block: VCO1/VCO2/sub frequencies, wave positions, envelope decay times, filter base cutoff/res, ring phase increment, delay time and filter coefficient, reverb parameters and filter coefficient, LFO increment, reso values. Untargeted values keep their per-block values untouched (bit-identical when no lane is assigned or all steps are 0).
  - Sequencer stopped: current step's values held.
- [ ] **Step 1: Write failing tests**

```cpp
// zeroStepsUnchanged: a = default patch with laneTarget1..5 = 0;
// b = laneTarget1..5 = cutoff, vco1Freq, delayMix, resoTune, lfoRate, all steps 0.
// deterministicPatch both, render 2 s: every sample identical.

// laneMovesBlockLevelTarget: deterministicPatch, seqPitchMod OFF (1), drone on, vco1Level 1,
// vco2Level 0, subLevel 0, filterCutoff max, resoMix 0, delayMix 0, reverbMix 0, ringModMix 0;
// laneTarget1 = vco1Freq, lane1 steps alternate 0 / +0.25, tempo such that one step ≥ 0.25 s.
// Render 2 s; estimate pitch (peakIn / zero crossings) in the middle of step 1 and step 2:
// CHECK they differ by > 1 semitone, and step 1 ≈ knob pitch (±0.3 st).

// laneCutoffPerStep: laneTarget1 = filterCutoff, steps -0.5 / +0.5 alternating, filterCutoff
// knob mid; spectral energy above 2 kHz in step 2 > 4× that in step 1.

// laneClampAtExtremes: for targets resoTune, resoDecay, filterCutoff, delayFeedback, drive:
// knob at max, all lane steps +1, and knob at min, all steps -1, resoMix 0.5:
// render 1 s each, all finite, peak < 2.0.

// laneGlideIsGradual: laneTarget1 = filterCutoff, laneGlide1 = 1; after rendering into the
// middle of a step following a change, getLaneDisplayValue(0) is strictly between the two
// step values' effective norms (render with block size 64 for this test).

// laneHoldsWhenStopped: steps set, render 0.5 s running, seqRun 0, render 0.5 s more:
// getLaneDisplayValue(0) unchanged from the value at stop (±1e-4) and != knob norm.

// pitchGlideNotExtreme: pitchGlide 1, step pitches 0 / +12, measured pitch at the end of
// step 2 within 0.5 st of +12 (old glide never got there).
```

- [ ] **Step 2:** Run `DFAMTests lane` and `DFAMTests pitchGlide`. Expected: FAIL (no lane application yet).
- [ ] **Step 3: Implement** in `processBlock`: collect per-block base values into an array indexed by target, keep the existing locals as the values the loop reads, and add the control tick that rewrites them and re-derives the dependants. Keep the mod-matrix accumulators untouched; they add on top of the effective values as today.
- [ ] **Step 4:** Run `DFAMTests`. Expected: all pass. Also check that `DFAMRender` builds.
- [ ] **Step 5: Commit** `git commit -m "Processor: lanes modulate their targets at 32-sample control rate; step-fraction glides"`

### Task 4: Editor — 8 lanes, headers, assignment, knob marks

**Files:**
- Modify: `Source/PluginEditor.h/.cpp`, `Source/UI/Widgets.h/.cpp`, `Tools/TestMain.cpp`

**Interfaces:**
- Consumes: Task 1 params/table, Task 3 `getLaneDisplayValue`, `getLaneTarget`.
- Produces:
  - `namespace LaneTargets { bool assign (APVTS&, int lane, const juce::String& paramId); /* false if not a target */ void clear (APVTS&, int lane); }` (in `LaneTargets.h`, used by drop and menu).
  - `Knob` gains `juce::DragAndDropTarget`; drag description `"lane:<L>"` (L 0..4); `isInterestedInDragSource` true only if `LaneTargets::isTarget(paramID)`. Knob paints a ring per assigned lane in that lane's colour plus a dot at the effective value (`getLaneDisplayValue`), repainted from the editor's timer.
  - `MainPanel` derives from `juce::DragAndDropContainer`; dragging a free lane's name starts `startDragging ("lane:<L>", nameComponent)`.
- Layout: 8 lane rows in the sequencer panel (same panel rect `{8, 564, 1264, 284}`); lane header width 240: name/target label ("L1 → CUTOFF", empty: "L1 —"), small GLIDE knob (none for VEL), RND, AUTO. Lane colours: 5 distinct colours from `Theme` (add if needed). Clicking a free lane's name opens a `PopupMenu` of all target labels + "Remove". Clock column loses the GLIDE knob (TEMPO and SWING share the row). Auto-randomize keys: `pitch`, `vel`, `pan`, `lane1`..`lane5`; RND for free lanes rolls bipolar ±1.
- [ ] **Step 1: Write failing test** `laneAssign`:

```cpp
DFAMSynthAudioProcessor p;
CHECK (LaneTargets::assign (p.getAPVTS(), 2, "filterCutoff") && getParam (p, "laneTarget3") == 13);
CHECK (! LaneTargets::assign (p.getAPVTS(), 2, "tempo") && getParam (p, "laneTarget3") == 13);
LaneTargets::clear (p.getAPVTS(), 2); CHECK (getParam (p, "laneTarget3") == 0);
// editor constructs and is destroyed without crash with targets on all 5 lanes
```

- [ ] **Step 2:** Run `DFAMTests laneAssign`. Expected: compile error / FAIL.
- [ ] **Step 3: Implement** the UI.
- [ ] **Step 4:** Run `DFAMTests` (all pass); build `DFAMRender`, run `DFAMRender --ui <scratchpad>\lanes_ui.png`, look at the image: 8 lanes, headers readable, no overlaps, clock column without GLIDE. Build `DFAMSynth_Standalone` and `DFAMSynth_VST3`.
- [ ] **Step 5: Commit** `git commit -m "UI: 8 lanes with target, glide, drag & drop assignment and knob marks"`

### Task 5: Random Beat / Groove roll the free lanes

**Files:**
- Modify: `Source/Randomizer.cpp`, `Tools/TestMain.cpp`

**Interfaces:**
- Consumes: Task 1 params and table.
- Behaviour (both `randomizeBeat` and `randomizeGroove`): clear all 5 targets and set all free-lane steps to 0 and lane glides to 0; then choose n ∈ {0,1,2} (my call: weights 30 / 45 / 25 %), give n distinct random free lanes a distinct target from the curated subset { filterCutoff, filterRes, resoDecay, resoTone, resoMix, delayMix, delayFeedback, fmAmount, vco2Freq, noiseLevel, vco1Wave, ringModFreq }, steps uniformly in [−0.3, 0.3], lane glide 0 or random 0.2–0.8 (50/50). Lanes with a target may get an AUTO mode via the existing "evolving" logic (keys `lane<L>`); lanes without a target never do. `pitchGlide` replaces `glide` in both randomizers.
- [ ] **Step 1: Write failing test** `randomBeatLanes`: 200 seeds of `randomizeBeat` on a processor whose 5 lanes were all pre-assigned to filterCutoff with steps 0.9: per roll, targets count ∈ [0,2], targets distinct, all in the subset, steps of targeted lanes |v| ≤ 0.3 (+1e-4), untargeted lanes all steps 0; over all rolls counts 0, 1 and 2 each occur ≥ 20 times. Same check for 50 seeds of `randomizeGroove`. Render 10 rolls 2 s each: finite, peak < 1.5.
- [ ] **Step 2:** Run `DFAMTests randomBeatLanes`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4:** Run `DFAMTests`. Expected: all pass (incl. `randomBeatReso`).
- [ ] **Step 5: Commit** `git commit -m "Random Beat/Groove: re-roll the free lanes"`

### Task 6: Verification

- [ ] Full `DFAMTests` run: all pass.
- [ ] Renders to `renders\`: `lanes_cutoff.wav` (lane on cutoff, glide 0), `lanes_cutoff_glide.wav` (glide 1), `lanes_reso.wav` (resonator decay/tone), `lanes_beat3/7/11.wav` (Random Beat seeds) via `DFAMRender` (extend its options if needed); all finite, peak < 1.0 after normalisation of the render tool's usual handling.
- [ ] Build Standalone + VST3 Release; relaunch the standalone for the user (warn first if it is running).
