# FOLD knob + VCO wave banks Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a pre-filter wavefolder knob (FOLD) and a per-VCO wave BANK selector (CLASSIC/VOCAL/DIGITAL/ORGAN/NOISE) so the core sound character can change.

**Architecture:** `Wavefolder` is a small anti-aliased DSP unit run on the mixed oscillator signal just before `filter.process`. `WaveBanks` builds band-limited, mip-mapped single-cycle frame tables once at startup; `Oscillator` gains `setBank()` and blends table frames into its existing `shapeAt()` with a short crossfade when the bank changes, so sync/FM/polyBLEP keep working. Processor, editor and randomizer wire both in.

**Tech Stack:** C++17, JUCE 8, CMake, VS2022 (Release only). Tests: `Tools/TestMain.cpp` (`CHECK`, test table at the bottom, exit code = failures).

**Spec:** `docs/superpowers/specs/2026-12-14-fold-and-wavebanks-design.md`

## Global Constraints

- `fold = 0` and bank CLASSIC must be bit-identical to today.
- Append-only: `LaneTargets::table` (append `{ "fold", "FOLD" }`), `modDst` choice list (append `"Fold"`).
- New params: `fold` float 0..1 default 0 (Fmt::Percent); `vco1Bank`, `vco2Bank` choice `{ "CLASSIC", "VOCAL", "DIGITAL", "ORGAN", "NOISE" }` default 0. Bank is NOT a lane target.
- Tables built off the audio thread (in the `Oscillator` constructor path, like `chaosTables()`).
- New `.cpp` files go into all three source lists in `CMakeLists.txt` (plugin, DFAMTests, DFAMRender).
- Build: `cmake --build build --config Release --target DFAMTests` ; run `build/DFAMTests_artefacts/Release/DFAMTests.exe [filter]`.
- Warn the user before killing the running standalone; relaunch it after the final build.

## Review Focus

1. Bank switch while a note rings (lanes/presets/randomizer change bank mid-play) → no click. Pinned by `bankSwitchNoClick` (Task 4).
2. High notes / pitch-EG sweeps in non-classic banks → no audible aliasing. Pinned by `bankNoAlias` (Task 3).
3. Hard sync and through-zero FM in a non-classic bank → finite, pitched output. Pinned by `bankSyncFm` (Task 4).
4. BOOM kick / SUB bass rolled with a non-classic VCO1 bank would lose the sine. Pinned by `sineRecipesKeepClassic` (Task 5).
5. Folder with silent or constant input (ADAA divide-by-near-zero) → finite output. Pinned by `foldConstantInputFinite` (Task 1).

---

### Task 1: Wavefolder DSP

**Files:**
- Create: `Source/DSP/Wavefolder.h`, `Source/DSP/Wavefolder.cpp`
- Modify: `CMakeLists.txt` (three lists), `Tools/TestMain.cpp`

**Interfaces:**
- Produces: `class Wavefolder { void prepare (double sampleRate); void reset(); void setAmount (float amount01); float process (float x); }` — amount smoothed internally (~10 ms); amount 0 (after smoothing settles at exactly 0) returns `x` unchanged.

- [ ] **Step 1: Write failing tests** in `TestMain.cpp` (helper: render a sine of `hz`, `amp`, 48 kHz, 1 s through a prepared folder at fixed amount, skip first 0.1 s):
  - `foldZeroIsIdentity`: amount 0 → every output sample `== x` exactly.
  - `foldAddsHarmonics`: 100 Hz, amp 0.8; `brightness` (existing helper) at amounts 0.25 < 0.5 < 1.0 strictly, and amount 1 ≥ 10× amount 0.
  - `foldLevelSteady`: amps 0.5 and 1.0, amounts 0.25/0.5/1.0 → output RMS within ±3 dB of input RMS.
  - `foldLowAliasing`: 3 kHz, amp 0.8, amount 1 → energy at bins not within ±20 Hz of a multiple of 3 kHz is ≥ 12 dB below the same measurement for a naive (non-anti-aliased) fold computed in the test with the same transfer curve (`Wavefolder::shape(x, amount)` public static), and ≤ −20 dB relative to total.
  - `foldConstantInputFinite`: input 0 for 1000 samples then 0.3 constant for 1000 samples, amount 1 → all finite, and the constant segment's tail equals `Wavefolder::shape(0.3f, 1.0f)` within 1e-4.
- [ ] **Step 2: Run** `DFAMTests.exe fold` → Expected: build fails (no Wavefolder) — that is the RED.
- [ ] **Step 3: Implement.** Transfer curve (my call): `shape(x,a) = sin(g·x·π/2) · comp(a)` blended as `(1−m)·x + m·sin(...)` with `m = min(1, 4a)`, `g = 1 + 7a`, `comp` keeping RMS steady; first-order ADAA using the closed-form antiderivative, falling back to `shape(mid)` when `|x−xPrev| < 1e-5`. If ADAA alone misses the alias bar, add 2× oversampling inside `process` and ledger a ruling.
- [ ] **Step 4: Run** `DFAMTests.exe fold` → Expected: 5 PASS.
- [ ] **Step 5: Commit** `git commit -m "DSP: anti-aliased wavefolder"` (with the attribution line).

### Task 2: FOLD in the synth

**Files:**
- Modify: `Source/PluginProcessor.h/.cpp`, `Source/LaneTargets.h`, `Source/PluginEditor.cpp`, `Source/Randomizer.cpp`, `Tools/TestMain.cpp`

**Interfaces:**
- Consumes: `Wavefolder` (Task 1).
- Produces: param `fold`; lane target `"fold"` (last index, table size 37); mod destination `"Fold"` (last index, adds ±1 to fold, clamped 0..1).

- [ ] **Step 1: Failing tests:**
  - `foldParamExists`: `fold` exists, default 0; `LaneTargets::indexOf("fold") == 36`; `modDst1` choice list's last item is `"Fold"`.
  - `foldBrightensVoice`: `cleanVoice` patch, cutoff 8 kHz, drone on, render 1 s at fold 0 and 0.8 → brightness(0.8) > 2× brightness(0); RMS ratio within ±4 dB.
  - `foldLaneMoves`: lane 1 targets `fold` with steps alternating 0/1 (`setLane`), `slowClock`, seqRun → brightness of a step-1 slice > 2× a step-2 slice.
  - `oldStateDefaultsNewParams`: set `fold` 0.7, `vco1Bank` 2, `vco2Bank` 3 (bank params tolerated as missing until Task 5: test only `fold` now; extend in Task 5), load a state XML lacking them via `setStateInformation` → back to defaults.
  - `randomRollsFold`: 200 `randomizeBeat` (spread seeds as in `industrialKeepsDrive`): some rolls have fold > 0 and most have fold == 0; Industrial share with fold > 0 ≥ 30 %; 200 `randomizeGroove`: never fold > 0 when `bassType == "SUB"`.
- [ ] **Step 2: Run** `DFAMTests.exe fold` → Expected: the new tests FAIL (param missing).
- [ ] **Step 3: Implement.** Param after `drive`; `Wavefolder folder` member prepared in `prepareToPlay`; in the voice loop `mixed = folder.process(mixed)` immediately before `filter.process(...)` only when the smoothed amount is > 0 (keep bypass exact); lane target + mod dest appended; editor: `knob ("fold", "FOLD")` right after DRIVE in the VCF group; randomizer: beat `fold = chance(industrial ? 0.5 : 0.15) ? range(0.2, 0.8) : 0`, groove `fold = bass != SUB && chance(0.2) ? range(0.15, 0.6) : 0`.
- [ ] **Step 4: Run** full `DFAMTests.exe` → Expected: ALL PASSED (existing recipe tests must stay green; if a fold roll breaks one, rule and ledger).
- [ ] **Step 5: UI check:** `DFAMRender.exe --out renders/fold_ui.wav --seconds 1 --ui renders/fold_ui.png` and look at the PNG: FOLD knob visible, labels not truncated.
- [ ] **Step 6: Commit** `"FOLD knob: wavefolder before the filter, lane + mod target, random rolls"`.

### Task 3: Wave bank tables

**Files:**
- Create: `Source/DSP/WaveBanks.h`, `Source/DSP/WaveBanks.cpp`
- Modify: `CMakeLists.txt`, `Tools/TestMain.cpp`

**Interfaces:**
- Produces (namespace `WaveBanks`):
  - `enum Bank { Classic = 0, Vocal, Digital, Organ, Noise, kNumBanks };`
  - `constexpr int kFrames = 5;`
  - `void warmUp();` — builds every table (call from `Oscillator` ctor).
  - `float read (int bank, float position01, double phase01, double phaseInc);` — bank ≥ 1; morphs linearly between neighbouring frames at `position01·(kFrames−1)`; mip level chosen from `phaseInc` exactly as `Oscillator::chaos()` does.
  - `juce::String positionName (int bank, float position01);` — CLASSIC returns the existing Fmt::Wave text; others name frames: VOCAL `A E I O U`; DIGITAL `D1..D5`; ORGAN `HOLLOW FLUTE REED FULL BRIGHT`; NOISE `TONE GRIT FRAY DUST NOISE`; between frames `"X>Y"` with the same 0.08 snap rule as Fmt::Wave.
- Frame recipes (my calls): VOCAL = harmonics 1..64 weighted by sum of 3 Gaussian formant bumps (A 800/1150/2900, E 400/1600/2700, I 350/2300/3000, O 450/800/2830, U 325/700/2530 Hz, mapped to harmonics assuming a 110 Hz fundamental); DIGITAL = time-domain shapes quantised to 16 levels / 64 steps (stepped saw, pulse-with-gaps, stair sine, sync-like burst, bit-noise cycle) analysed by the existing DFT; ORGAN = drawbar harmonic sets {1,2,4,8 hollow → all 9 drawbars}; NOISE = harmonics 1..256 with amplitude 1/k^α, α 1.0 → 0.2, and phases randomised (fixed seed) with growing spread. Every frame normalised to peak 1 at level 0.

- [ ] **Step 1: Failing tests:**
  - `banksDiffer`: for each bank 1..4, brightness of `read` over one rendered second at 110 Hz differs ≥ 20 % between position 0 and 1, and every bank's position-0.5 spectrum differs from CLASSIC triangle (Oscillator at 0.5) by ≥ 20 % brightness or peak-harmonic index.
  - `bankNoAlias`: 3 kHz, each bank, positions {0, 0.5, 1} → energy away from 3 kHz multiples ≤ −50 dB of total.
  - `bankFramesBounded`: all reads in [−1.05, 1.05] for positions 0..1 in 0.05 steps, every phase in 1/256 steps.
  - `positionNames`: `positionName(Vocal,0)=="A"`, `(Vocal,1)=="U"`, `(Vocal,0.125)=="A>E"`, `(Organ,0.5)=="REED"`, `(Classic,0)=="Sine"`.
- [ ] **Step 2: Run** `DFAMTests.exe bank` and `positionNames` → Expected: build fails / FAIL.
- [ ] **Step 3: Implement.** Generalise the mip-table builder from `Oscillator.cpp` into `WaveBanks.cpp` (`MipTable` from a shape fn via DFT, or directly from harmonic amplitude/phase arrays). Leave `Oscillator`'s chaos path untouched. Measure `warmUp()` time in Release; if > 300 ms, switch synthesis to `juce::dsp::FFT` and ledger it.
- [ ] **Step 4: Run** → Expected: PASS.
- [ ] **Step 5: Commit** `"DSP: VOCAL/DIGITAL/ORGAN/NOISE wave bank tables"`.

### Task 4: Oscillator banks

**Files:**
- Modify: `Source/DSP/Oscillator.h/.cpp`, `Tools/TestMain.cpp`

**Interfaces:**
- Consumes: `WaveBanks::read`, `warmUp` (Task 3).
- Produces: `void Oscillator::setBank (int bank);` (0..4, clamped). Crossfade 10 ms from the previous bank to the new one (linear gain, computed from sample rate). Classic contribution is scaled by its crossfade gain in `shapeAt()` and in the polyBLEP weights (`wSquare`, `wTri` scaled), so sync/FM correction stays consistent; non-classic contribution comes from `WaveBanks::read(bank, waveformPosition, p, currentInc)`.

- [ ] **Step 1: Failing tests:**
  - `classicBankUnchanged`: osc A default; osc B `setBank(2)`, run 2000 samples, `setBank(0)`, run past the fade; then both from `prepare()` again with the same settings over 1 s with sync from a master + FM → identical sample-for-sample.
  - `bankSwitchNoClick`: 110 Hz, switch bank every 2000 samples through 0→1→2→3→4→0 at position 0.6; the max |Δ| between consecutive samples ≤ 1.2 × max |Δ| seen when rendering each bank steady.
  - `bankSyncFm`: bank DIGITAL, slave synced to a 100 Hz master with FM 0.5 → finite, peak ≤ 2, and the strongest of `magAt` at 100/200/300 Hz is 100 Hz-family (period of 100 Hz holds: autocorrelation at 480 samples > 0.5).
- [ ] **Step 2: Run** `DFAMTests.exe Bank` / `bankS` → Expected: FAIL to build (no setBank).
- [ ] **Step 3: Implement** as in Interfaces.
- [ ] **Step 4: Run** full suite → Expected: ALL PASSED.
- [ ] **Step 5: Commit** `"Oscillator: wave banks with click-free switching"`.

### Task 5: Banks in the synth

**Files:**
- Modify: `Source/PluginProcessor.h/.cpp`, `Source/PluginEditor.cpp` (+ `Source/UI/Widgets.h/.cpp` if needed), `Source/Randomizer.cpp`, `Tools/TestMain.cpp`

**Interfaces:**
- Consumes: `Oscillator::setBank`, `WaveBanks::positionName`.
- Produces: params `vco1Bank`, `vco2Bank`; per-block `vco1.setBank(...)`, `vco2.setBank(...)` (sub oscillator stays CLASSIC); editor: a `LegendCombo` labelled `BANK` in each VCO section; WAVE knobs show `positionName(bank, value)` (set the slider's `textFromValueFunction` after the attachment and refresh on bank change); state property `vco1Bank`/`vco2Bank` names appear nowhere in preset names (unchanged).

- [ ] **Step 1: Failing tests:**
  - `bankParamsExist`: both exist, default 0, 5 choices with the spec names; not lane targets (`LaneTargets::indexOf("vco1Bank") == -1`).
  - extend `oldStateDefaultsNewParams` to banks.
  - `bankChangesVoice`: `cleanVoice`, drone, VCO1 only, position 0.5: brightness/peak harmonic for CLASSIC vs VOCAL vs DIGITAL differ pairwise ≥ 20 %.
  - `randomRollsBanks`: 300 beats + 300 grooves (spread seeds): every bank appears on vco1 or vco2; CLASSIC is the most common bank on each VCO; Industrial uses DIGITAL or NOISE on some VCO in ≥ 40 % of its rolls.
  - `sineRecipesKeepClassic`: every BOOM beat and every SUB groove has `vco1Bank == 0`.
  - `bankSwitchInSynthNoClick`: drone, render while flipping `vco1Bank` between 0 and 2 every 0.1 s → max |Δ| ≤ 1.2 × steady max |Δ| of either bank.
- [ ] **Step 2: Run** `DFAMTests.exe bank` → Expected: FAIL.
- [ ] **Step 3: Implement.** Randomizer: after the voice/kick/bass sections, roll `vco1Bank` (forced 0 for BOOM and SUB; otherwise CLASSIC 55 %, rest spread; Industrial DIGITAL/NOISE 50 %), `vco2Bank` (CLASSIC 50 %, rest spread; PLUCK prefers ORGAN/VOCAL). Existing recipe tests must stay green — they assume CLASSIC shapes, so if one breaks, rule (e.g. force CLASSIC for the role that test protects) and ledger.
- [ ] **Step 4: Run** full suite → Expected: ALL PASSED.
- [ ] **Step 5: UI check** with `--ui` PNG: BANK selectors visible in VCO 1 and VCO 2, WAVE readout correct, nothing truncated; check with `--set vco1Bank=1` that the WAVE readout shows a vowel.
- [ ] **Step 6: Commit** `"Wave banks: BANK selectors per VCO, bank-aware readout, random rolls"`.

## Finish

- Build `DFAMSynth_Standalone` and `DFAMSynth_VST3` Release (warn before stopping the standalone the user runs, relaunch after).
- Renders into `renders/`: `fold_beat.wav` (a beat with fold 0.6), `bank_vocal.wav`, `bank_digital.wav`, `bank_organ.wav`, `bank_noise.wav` (groove with each VCO1 bank).
