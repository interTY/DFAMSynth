# Resonator stage — design (short)

## Intent
User: every patch ends up sounding like "this one device" (true of the real DFAM too). Wanted: "frisch, neu, überraschend, anders". A resonator excited by the DFAM hits moves patches into other sound worlds (metal, wood, glass, gong, string, tube). An offline spike (renders/reso_*.wav) confirmed it: user liked all six models.

## Goals
- Resonator stage after the VCA, before Delay → Ring Mod → Reverb.
- Controls: Model (Metal, Wood, Glass, Gong, String, Tube), Tune, Track (0–100 % follow of per-step pitch), Decay, Tone (damping of upper modes), Structure (continuous bend of mode ratios, harmonic → skewed/inharmonic), Mix.
- All continuous controls are mod-matrix destinations.
- Random Beat rolls the resonator too, including "off" (Mix 0).
- Own panel in the UI, existing style; layout adjusted to fit.

## Non-goals
- Polyphonic resonator / voice stealing.
- Sample-based models.

## Anti-goals
- Unstable or exploding output at any setting, including modulation extremes.
- Breaking existing patches when Mix = 0 (default must be off / Mix 0, so old states sound unchanged).

## Approaches considered
- **A. Resonator stage (picked):** largest jump away from the DFAM sound for moderate cost; fits drums; spike confirmed.
- B. Swappable modules per block: most variety, big project, dilutes the DFAM identity.
- C. Audio-rate patch bay: the real DFAM has one and still "sounds the same" per the user.

## Builder's calls
- DSP: modal models as banks of two-pole resonators (per-model ratio/decay/gain tables, Structure warps ratios); String/Tube as Karplus-Strong combs (Tube with negative feedback) with fractional delay and a damping filter; Structure on combs = dispersion/stretch.
- Parameter ranges, smoothing, gain normalisation per model.
- Verification: unit measurements (mode frequencies, Track, stability sweep), renders for listening.

## Follow-ups (separate designs)
1. Gesture recorder (port Huebox `Source/Gesture.h`; loops snap to whole 8-step sequence cycles instead of bars).
2. More FX: Phaser, Granular (granular behaviour still to be clarified with the user).
