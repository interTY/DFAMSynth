# Lane Lengths, Delay Sync, Reverb Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Per-lane step counts 1–16 (polymeter), a tempo-synced delay, and a new PLATE/GATE reverb replacing Freeverb.

**Architecture:** The sequencer keeps a global tick counter; every lane's position is a pure function of tick, length and direction. Delay sync converts a note-value choice to seconds from the musical tempo. A new `DfamReverb` class (Dattorro-style plate with a keyed gate mode) replaces `juce::Reverb` behind the existing pre-delay and tone filter.

**Tech Stack:** C++17, JUCE 8, CMake; tests in `Tools/TestMain.cpp` (`DFAMTests`).

**Spec:** `docs/superpowers/specs/2026-12-14-lane-lengths-delay-sync-reverb-design.md`

## Global Constraints

- Release builds: `cmake --build build --config Release --target <target>`; tests `build/DFAMTests_artefacts/Release/DFAMTests.exe [filter]`.
- No allocation or locks on the audio thread.
- Default length 8 keeps current timing; old states load safely (missing params get defaults).
- Editor stays at 1280×958.

## Review Focus

1. Host sync with lanes of different lengths and BWD/PING: all lanes locked to the host position (Task 1 test `lanePositionsFromHostTick`).
2. Changing a lane's length while it plays past the new end → position wraps immediately, no out-of-range read (Task 1 test `shrinkLengthWhilePlaying`).
3. Delay SYNC at very slow tempo (1/2 at 30 BPM = 4 s > buffer) → clamped, no crash (Task 2 test `delaySyncClamp`).
4. Reverb at SIZE 1 with feedback for minutes → stays bounded (Task 3 test `reverbStableLong`).
5. GATE mode with sustained input (drone) → gate stays open, no chatter (Task 3 test `gateHoldsOnSustain`).

---

### Task 1: Per-lane lengths

**Files:** Modify `Source/Sequencer/Sequencer.h/.cpp`, `Source/PluginProcessor.h/.cpp`, `Source/LaneTargets.h`, `Source/UI/Widgets.h/.cpp`, `Source/PluginEditor.cpp`, `Source/Randomizer.cpp`, `Tools/TestMain.cpp`.

**Interfaces (produces):**
- `Sequencer::MAX_STEPS = 16`; `static int Sequencer::lanePosition (long long tick, int length, int direction)`; `long long Sequencer::getTick() const`; `void setLaneLength (int fixedLane /*0 pitch,1 vel,2 pan*/, int len)`; step setters accept 0..15; `getCurrentStep()` returns the PITCH lane position.
- Params: `seqPitch/Vel/Pan{1..16}`, `lane{L}_{1..16}`, `lenPitch`, `lenVel`, `lenPan`, `laneLen{1..5}` (AudioParameterInt 1..16, default 8). `LaneTargets::lenParamId (lane)`.
- `DFAMSynthAudioProcessor::getLanePosition (int row /*0..7: pitch, vel, pan, L1..L5*/) const`.

- [ ] **Step 1: Failing tests**: `lanePositions` (FWD/BWD/PING for L = 1, 3, 8, 16 against hand-computed sequences: FWD L3: 0,1,2,0; BWD L3: 0,2,1,0; PING L3: 0,1,2,1,0,1; PING L1: 0,0), `lanePositionsFromHostTick` (processHost at step positions 0..40 with direction 1 and 2: getTick == floor(pos) for swing 0.5), `laneLengthParams` (all new params exist, defaults 8 / 0 / 0.8), `polymeterCutoff` (L1 → cutoff, len 3, steps -0.5,+0.5,+0.5: brightness pattern repeats every 3 steps over 9 steps), `shrinkLengthWhilePlaying` (len 16, play to step 12, set len 4, render: finite, `getLanePosition(3) < 4`).
- [ ] **Step 2:** Run → FAIL.
- [ ] **Step 3: Implement** sequencer tick model, 16-step params, per-lane positions in the processor (free lanes use `lanePosition(tick, laneLen, dir)`), UI: 16 cells, per-lane play-head, dimmed cells past the end, right-click sets end, LEN box in the header; Randomizer per spec Part 1.
- [ ] **Step 4:** Run full suite → PASS; build DFAMRender, `--ui` snapshot looks right.
- [ ] **Step 5: Commit** "Sequencer: per-lane lengths 1-16 (polymeter)".

### Task 2: Delay sync

**Files:** Modify `Source/PluginProcessor.cpp/.h`, `Source/PluginEditor.cpp`, `Source/Randomizer.cpp`, `Tools/TestMain.cpp`.

**Interfaces:** params `delaySync` (bool, off), `delayDiv` (choice 1/32 … 1/2, default "1/8"); `static double DFAMSynthAudioProcessor::delayDivisionBeats (int index)`.

- [ ] **Step 1: Failing tests**: `delaySyncTime` (sync on, 1/8D at 120 BPM: first echo of an impulse-like hit at 0.375 s ± 2 ms; at 100 BPM 0.45 s), `delaySyncIgnoresRate` (RATE 2x: same echo time), `delaySyncClamp` (30 BPM 1/2: finite, echo ≤ 2.0 s).
- [ ] **Step 2:** Run → FAIL.
- [ ] **Step 3: Implement**; TIME knob swaps to the `delayDiv` knob while SYNC is on; Random Groove echo uses SYNC.
- [ ] **Step 4:** Full suite → PASS.
- [ ] **Step 5: Commit** "Delay: tempo sync with note values".

### Task 3: PLATE / GATE reverb

**Files:** Create `Source/DSP/DfamReverb.h/.cpp`; modify `CMakeLists.txt` (all three targets), `Source/PluginProcessor.cpp/.h`, `Source/PluginEditor.cpp`, `Source/Randomizer.cpp`, `Tools/TestMain.cpp`.

**Interfaces:** `class DfamReverb { void prepare (double sr); void reset(); void setMode (int /*0 plate,1 gate*/); void setSize (float 0..1); void process (const float* inL, const float* inR, float* outL, float* outR, int n); /* wet only */ }`; param `reverbMode` choice {"Plate","Gate"} default Plate.

- [ ] **Step 1: Failing tests**: `reverbDecayGrowsWithSize` (impulse, plate: RT60 at size 0.1 < 1 s, at 0.9 > 3 s), `reverbStereo` (L/R correlation of the tail < 0.5), `reverbStableLong` (size 1, white noise bursts for 60 s: finite, peak < 4), `gateCutsTail` (gate, size 0.3: energy 50 ms after hold end ≥ 40 dB below energy during hold), `gateHoldsOnSustain` (gate, continuous sine input 2 s: output RMS in every 50 ms window after the first > 0.3× the mean, i.e. no chatter), `reverbModeParam` (param exists, default Plate).
- [ ] **Step 2:** Run → FAIL.
- [ ] **Step 3: Implement** DfamReverb; processor uses it instead of juce::Reverb (lane target REV SIZE → setSize); UI segmented PLATE/GATE in REVERB; Random Beat rolls GATE ~30 % when reverb mix > 0.
- [ ] **Step 4:** Full suite → PASS.
- [ ] **Step 5: Commit** "Reverb: own plate reverb with 80s gate mode".

### Task 4: Verification

- [ ] Full suite green; renders `renders/poly_*.wav`, `renders/delay_sync.wav`, `renders/reverb_plate.wav`, `renders/reverb_gate.wav`; build Standalone + VST3; UI snapshot; final review by a fresh opus reviewer; fix Important findings TDD; relaunch the standalone.
