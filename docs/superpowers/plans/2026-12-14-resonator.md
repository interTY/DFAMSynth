# Resonator Stage Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a resonator (Metal, Wood, Glass, Gong, String, Tube) after the VCA that the DFAM hits excite, with Tune/Track/Decay/Tone/Structure/Mix, mod-matrix destinations, Random Beat support and its own UI row.

**Architecture:** A JUCE-free DSP class `Resonator` (modal bank of two-pole resonators for Metal/Wood/Glass/Gong, fractional-delay Karplus-Strong comb for String/Tube) processed mono per sample in `PluginProcessor::processBlock` between the VCA and the delay. A new JUCE console app `DFAMTests` (same pattern as `DFAMRender`) runs unit and processor-level tests.

**Tech Stack:** C++17, JUCE 8 via CMake (`build\`, VS 2022 Build Tools), Release builds only.

**Spec:** `docs/superpowers/specs/2026-12-14-resonator-design.md`

## Global Constraints

- Release builds only: `cmake --build build --config Release --target <t>`.
- The standalone may be open while testing: rebuilding the Standalone target needs it closed (exe locked). Warn the user before closing it, relaunch afterwards.
- Old states and presets must sound unchanged: resonator default is Mix 0.
- No allocation, locks or logging on the audio thread.
- Parameter IDs use version 1 like all existing ones: `juce::ParameterID("<id>", 1)`.
- Commit messages end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. Loading an old preset/state (no `reso*` children) while the resonator is on must switch it off (Mix 0), not keep the session value: JUCE `replaceState` keeps current values for missing parameters. Test in Task 3.
2. Extreme settings, incl. mod-matrix pushes (Tune at 20 Hz and at Nyquist, Decay max, Structure 0/1, Tone 0/1, per-sample changes): output stays finite and bounded. Test in Task 1/2.
3. Loudness jumps when switching Model: at default settings all six models within ±6 dB RMS of each other for the same input. Test in Task 2.
4. Switching Model while ringing must not click or explode: state reset with a short fade, finite output. Test in Task 2.
5. Track with large step pitch (±24 st plus Tune near the top) must clamp below 0.45·fs instead of aliasing or blowing up. Test in Task 1.

---

## Parameter set (used by Tasks 3–5)

| ID | Name | Type / range | Default |
|---|---|---|---|
| `resoModel` | Resonator Model | Choice: Metal, Wood, Glass, Gong, String, Tube | 0 |
| `resoTune` | Resonator Tune | Float 30–2000 Hz, skew log (centre 250) | 220 |
| `resoTrack` | Resonator Track | Float 0–1 | 1.0 |
| `resoDecay` | Resonator Decay | Float 0.05–8 s, skew log (centre 1) | 1.5 |
| `resoTone` | Resonator Tone | Float 0–1 | 0.6 |
| `resoStructure` | Resonator Structure | Float 0–1 | 0.5 |
| `resoMix` | Resonator Mix | Float 0–1 | 0.0 |

---

### Task 1: Test harness + Resonator class with the modal models

**Files:**
- Create: `Source/DSP/Resonator.h`, `Source/DSP/Resonator.cpp`
- Create: `Tools/TestMain.cpp`
- Modify: `CMakeLists.txt` (add `DFAMTests` console app, same source list and settings as `DFAMRender` plus `Source/DSP/Resonator.cpp`; add `Source/DSP/Resonator.cpp` to the plugin target and `DFAMRender` too)

**Interfaces:**
- Produces (`Source/DSP/Resonator.h`, no JUCE include):
  ```cpp
  class Resonator {
  public:
      enum class Model { Metal, Wood, Glass, Gong, String, Tube };
      void prepare (double sampleRate);
      void reset();
      void setModel (Model m);           // change resets state with a ~5 ms fade
      void setFrequency (float hz);      // fundamental, clamped to [20, 0.45*fs]
      void setDecay (float seconds);     // T60 of the fundamental, 0.05..8
      void setTone (float t);            // 0..1, damping of upper modes (0 dark, 1 bright)
      void setStructure (float s);       // 0..1; 0.5 = model's natural ratios
      float process (float in);          // wet only, mono
  };
  ```
- `Tools/TestMain.cpp`: tiny runner, `CHECK(cond, msg)` macro counting failures, `main` returns failure count; prints one line per test, `ALL PASSED` at the end.

Model tables (ratios, relative T60, gains), from the approved spike:
- Metal (free bar): 1, 2.76, 5.40, 8.93, 13.34, 18.64; T60 1, .8, .64, .48, .36, .28; gains 1, .8, .6, .5, .4, .3
- Wood (marimba): 1, 3.93, 9.2, 15.7; T60 1, .43, .23, .14 (overall T60 scaled ×0.25 of Decay); gains 1, .6, .3, .15
- Glass: 1, 2.32, 4.25, 6.63, 9.38; T60 1, .8, .6, .43, .33; gains 1, .7, .5, .4, .3
- Gong: 24 modes, ratios `1 + cumulative sum of fixed pseudo-random steps in [0.15, 0.7]` (fixed seed, baked into a table), T60 linearly 1 → .3, gains 1 → .25

Structure on modal models: ratio_i' = 1 + (ratio_i − 1)·w, where s<0.5 blends each ratio towards its nearest integer harmonic (s=0 fully harmonic) and s>0.5 stretches: w = 1 + 1.5·(s − 0.5)·2 at s=1. Tone: per-mode gain × (mode index weight) `pow(1 − 0.85·(1 − tone), i)`; T60 of upper modes × (0.3 + 0.7·tone). Modes above 0.45·fs are muted. Coefficients are recomputed at most every 16 samples (control rate), not per sample.

- [ ] **Step 1: Write the failing tests** in `Tools/TestMain.cpp`:
  - `modalFundamental`: for Metal, Wood, Glass, Gong at 110, 440, 1760 Hz, Structure 0.5: feed one impulse, take 1 s of output, estimate the lowest spectral peak (DFT scan 0.5·f..1.5·f, 0.5 Hz steps) → within 1 % of the set frequency.
  - `modalDecayT60`: Metal at 440 Hz, Decay 1.0: envelope of the impulse response falls 60 dB in 1.0 s ± 20 %.
  - `structureHarmonic`: Metal, Structure 0: second mode peak within 1 % of 3×f (nearest integer to 2.76).
  - `stabilityModal`: every modal model × frequency {20, 1000, 0.45·fs, 30000 (clamped)} × Decay {0.05, 8} × Tone {0, 1} × Structure {0, 1}, white noise ±1 for 3 s at 48 kHz, plus a pass with frequency changed every sample (random 20..20000): every output finite and |y| < 8.
  - `trackClamp`: setFrequency(2000 · 2^(24/12)) on Glass: no output component above 0.45·fs (energy above 0.45·fs < −60 dB of total) and finite.
- [ ] **Step 2: Build and run, verify they fail.** `cmake -S . -B build` then `cmake --build build --config Release --target DFAMTests` → link error / missing `Resonator` symbols (or tests FAIL).
- [ ] **Step 3: Implement `Resonator` modal models** in `Source/DSP/Resonator.cpp` (String/Tube may return 0 for now). Two-pole resonator per mode: `y = b0·x + 2r·cos(w)·y1 − r²·y2`, `r = 10^(−3/(T60·fs))`, `b0 = 1 − r`; output normalised by the sum of mode gains.
- [ ] **Step 4: Run tests, verify they pass.** `build\DFAMTests_artefacts\Release\DFAMTests.exe` → all modal tests PASS.
- [ ] **Step 5: Commit** `git add CMakeLists.txt Source/DSP/Resonator.* Tools/TestMain.cpp` → "Add resonator DSP (modal models) and DFAMTests".

### Task 2: String and Tube models, model switching, level matching

**Files:**
- Modify: `Source/DSP/Resonator.h`, `Source/DSP/Resonator.cpp`, `Tools/TestMain.cpp`

**Interfaces:**
- Consumes: `Resonator` API from Task 1 (unchanged).

String = Karplus-Strong comb: delay = fs/f (fractional, allpass or Hermite interpolation; the loop filter's phase delay is subtracted so the pitch is right), feedback from Decay (T60), one-pole lowpass damping from Tone. Tube = same with inverted feedback and delay = fs/(2f), giving odd harmonics with fundamental f. Structure on combs: 0.5 neutral; away from 0.5 adds a first-order allpass in the loop (dispersion, stretched partials) whose coefficient grows with |s − 0.5|. Delay buffer sized in `prepare` for 20 Hz (no allocation later).

- [ ] **Step 1: Write the failing tests:**
  - `combFundamental`: String and Tube at 110, 440, 1760 Hz, Structure 0.5: lowest spectral peak within 1 % of f.
  - `tubeOddHarmonics`: Tube at 220 Hz: energy at 2f at least 20 dB below energy at 3f.
  - `stabilityComb`: same sweep as `stabilityModal` for String and Tube.
  - `levelMatch`: default settings (440 Hz, Decay 1.5, Tone 0.6, Structure 0.5), input = a recorded-like burst (10 ms decaying noise every 250 ms, 4 s): RMS of every model within ±6 dB of the median model.
  - `modelSwitchWhileRinging`: excite Metal for 0.5 s, switch to each other model every 100 ms while feeding noise: finite, no sample-to-sample jump larger than 0.5 at the switch points.
- [ ] **Step 2: Run, verify they fail** (String/Tube return 0, levelMatch fails).
- [ ] **Step 3: Implement** comb models, fade on model switch, and per-model output gain trims to satisfy `levelMatch`.
- [ ] **Step 4: Run all tests, verify PASS** (Task 1 tests still pass).
- [ ] **Step 5: Commit** "Resonator: string and tube models, level-matched model switching".

### Task 3: Processor integration

**Files:**
- Modify: `Source/PluginProcessor.h`, `Source/PluginProcessor.cpp`, `Tools/TestMain.cpp`

**Interfaces:**
- Consumes: `Resonator` (Tasks 1–2), parameter set table above.
- Produces: parameters `resoModel, resoTune, resoTrack, resoDecay, resoTone, resoStructure, resoMix`; mod destinations appended to the `modDst` StringArray in this order: index 14 "Reso Tune", 15 "Reso Track", 16 "Reso Decay", 17 "Reso Tone", 18 "Reso Struct", 19 "Reso Mix".

Behaviour:
- Signal: `output = filtered * vcaValue * smoothedLevel;` then `output = output + mix·(reso.process(output) − output)` (equal-gain crossfade, wet already level-matched) before "FX ORDER: Delay…". Skip `reso.process` entirely when effective mix is 0 and the resonator has been silent for its decay (keeps old patches bit-identical and saves CPU); when mix returns from 0 the state starts clean.
- Frequency: `resoTune · 2^(resoTrack · stepSemitones / 12)`, `stepSemitones = log2(sequencer.getCurrentPitchMultiplier()) · 12` (independent of the Seq Pitch Mod switch).
- Mod destinations: Tune ±3 octaves, Track ±1 additive, Decay ×/÷ 4, Tone/Structure/Mix ±1 additive, clamped to their ranges.
- Old states: in `setStateInformation` and `loadPreset`, before `replaceState`, add every missing parameter of the new tree as its default (helper `void addMissingParamDefaults (juce::ValueTree& tree)` that walks `getParameters()`), so missing `reso*` values become defaults instead of keeping session values.

- [ ] **Step 1: Write the failing tests** (processor-level, instantiate `DFAMSynthAudioProcessor`, `prepareToPlay(48000, 512)`):
  - `paramsExist`: all seven IDs exist with the defaults from the table; `modDst1` has 20 choices, index 19 is "Reso Mix".
  - `oldStateTurnsResoOff`: set `resoMix` to 0.8, then `setStateInformation` with a state XML from which all `reso*` children were removed → `resoMix` reads 0.
  - `mixZeroUnchanged`: render 2 s with seqRun=1 and resoMix 0 twice from a fresh processor (one with `resoModel` = Gong, `resoDecay` = 8) → buffers bit-identical.
  - `resoAudible`: same patch, resoMix 1 vs 0 → RMS of the difference > 0.01, all samples finite, peak < 1.5.
- [ ] **Step 2: Run, verify they fail.**
- [ ] **Step 3: Implement** parameters, member `Resonator reso;` (prepared in `prepareToPlay`), per-sample processing, mod destinations, `addMissingParamDefaults`.
- [ ] **Step 4: Run all tests, verify PASS.** Then build `DFAMRender` and render `renders\reso_check_metal.wav` with `--set seqRun=1 --set resoMix=0.7 --set resoModel=0`: peak < 1, sounds like the spike.
- [ ] **Step 5: Commit** "Wire the resonator into the voice: params, tracking, mod matrix, old states off".

### Task 4: Random Beat rolls the resonator

**Files:**
- Modify: `Source/Randomizer.cpp`, `Tools/TestMain.cpp`

**Interfaces:**
- Consumes: parameter IDs from Task 3.

In `Randomizer::randomizeBeat`: with probability 0.55 `resoMix = 0`; otherwise `resoModel` uniformly from all six, `resoMix` 0.25–0.6, `resoTune` = 55 Hz · 2^(n/12) with n from the beat's scale degrees across 3 octaves, `resoTrack` 0 or 1 (50/50), `resoDecay` 0.3–2.5 s (Wood/String up to 4 s), `resoTone` 0.3–0.9, `resoStructure` 0.3–0.7. `randomizeGroove` leaves resonator params unchanged.

- [ ] **Step 1: Write the failing test** `randomBeatReso`: 200 rolls with seeds 1..200 → resonator on in 30–60 % of rolls, every model appears, all values inside their ranges; rendering 2 s of 20 of those rolls gives finite output with peak < 1.5.
- [ ] **Step 2: Run, verify it fails** (resonator never on).
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run all tests, verify PASS.**
- [ ] **Step 5: Commit** "Random Beat: roll the resonator".

### Task 5: UI row for the resonator

**Files:**
- Modify: `Source/PluginEditor.cpp`, `Source/PluginEditor.h` (canvas size)

**Interfaces:**
- Consumes: parameter IDs from Task 3; existing `Knob`, `SegmentedControl`, `layoutRow`.

Layout: new `row4` between row3 and the sequencer at y = 442, height 114, containing section "RESONATOR": model `SegmentedControl` ("METAL","WOOD","GLASS","GONG","STRING","TUBE", 4 units), knobs TUNE, TRACK, DECAY, TONE, STRUCT, MIX (1 unit each). The remaining width stays empty for the follow-up Phaser/Granular sections. Sequencer moves to y = 564, bottom row to y = 856; the fixed-aspect canvas grows from 1280×836 to 1280×958 (all places that hard-code 836, incl. the aspect ratio and default editor size).

- [ ] **Step 1: Implement** row4, shifted layout, new canvas size.
- [ ] **Step 2: Build Release VST3 + Standalone** (warn before closing a running standalone), launch the standalone, screenshot it with PrintWindow (no synthetic clicks). Expected: resonator row visible, nothing overlaps, sequencer and mod matrix intact, all seven controls move their parameters (check by reading the settings file after the user or a state round-trip, not by synthetic clicks).
- [ ] **Step 3: Run DFAMTests**, verify ALL PASSED.
- [ ] **Step 4: Commit** "UI: resonator row; canvas grows to 1280x958".

### Task 6: Listening pass

- [ ] **Step 1:** Render `renders\reso_<model>.wav` for all six models with the user's current state (`--state "%APPDATA%\DFAM Synth\DFAM Synth.settings" --set seqRun=1 --set resoMix=0.7 --set resoModel=<i>`), plus `reso_track_on/off`, `reso_structure_0/1` for Metal, and three `--beat N` renders with the resonator on.
- [ ] **Step 2:** Relaunch the standalone and hand over to the user with the file list.
