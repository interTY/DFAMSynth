# Sound recipes for Random Beat / Random Groove: design

## Why
The user's words: "ich wünschte der klang, vor allem bass und snare wären irgendwie abwechslungsreicher". Asked what bothers them more, they said **(b): between rolls**. Every Random Beat sounds like the same kit and every Random Groove like the same bass, just with another pattern.

**Cause.** The randomizer has one voice recipe per button, with narrow ranges.
- Beat: kick, snare and hats all come from one voice. Their roles come from step pitch driving the mod matrix (noise, decay, cutoff, VCO1 level), always with similar amounts.
- Groove: always "fat, resonant, driven".

## Goal
Each roll picks clearly different *sound types*:
- Random Beat: a kick type × a snare type.
- Random Groove: a bass type.

The kit or bass should be audibly different from roll to roll, while the drum roles inside one beat stay intact.

**Non-goals**
- No new DSP or voices; this is not a second snare engine.
- No new UI.
- Pattern and rhythm generation stay as they are.

**Anti-goals**
- Recipes that break the beat: a snare louder than the kick, or a clipping output.
- A kit that is no longer recognisable as kick plus snare.

## Approaches (user chose 1)
1. **Recipes in the randomizer (chosen).** Named kick, snare and bass types set the whole voice. Snare types are expressed through per-step lane offsets on the snare steps. It is cheap, uses what exists, and stays DFAM.
2. A second dedicated snare voice. The biggest difference, but a large rebuild and no longer DFAM.
3. A "mutate" knob. It varies around the current sound, but doesn't fix "every roll sounds the same".

## Design
### Kick types (whole voice)

| Type | Character | Settings |
|---|---|---|
| BOOM | 808 | sine, long VCA decay 400–900 ms, gentle pitch sweep, low cutoff |
| PUNCH | 909 | tri/square mix, short, strong pitch envelope, driven |
| CLICK | tight techno | very short, sharp envelope, open filter |
| GRIT | | FM plus heavy drive, sometimes sync |
| THUD | | resonant low-pass thump, little pitch sweep |

### Snare types
Each snare type is a snare pitch choice plus **lane L5 (and L4 if needed)**. The lanes carry offsets only on S and G steps; every other step is 0.

| Type | Snare pitch | Lane offsets on snare steps |
|---|---|---|
| DRY | 12–17 st | noise +, VCA decay − |
| CLAP | 12–17 st | strong noise +, VCO1 level − (less body) |
| METAL | 12–17 st | resonator mix + (model Metal or Glass, global reso mix 0), a little noise |
| DULL | 5–9 st | cutoff −, small noise |
| SIZZLE | 12–17 st | noise +, VCA decay + (long noisy tail) |

### Bass types (Random Groove)

| Type | Settings |
|---|---|
| SUB | sine plus sub, low cutoff, little resonance |
| ACID | square, high resonance, envelope sweep, glide always on, plus a cutoff lane (L5) with accents up |
| FM | FM plus drive, VCO2 at an interval, LFO on cutoff |
| PLUCK | short, resonator String or Wood tracking the pitch |
| REESE | two detuned VCOs, longer, slow LFO on cutoff |

### Rules
- The random free-lane roll now uses **L1–L3 only**. L4 and L5 belong to the recipe; unused recipe lanes are cleared.
- The preset name shows the recipe, e.g. "Beat: Breaks · PUNCH/CLAP" or "Groove · ACID".
- For tests, the state carries the properties `beatKick`, `beatSnare`, `bassType` and `beatPattern` (the 8 step letters).
- Existing style traits stay: Industrial pushes drive and FM, KS, ring and so on.

## Verification
- All types are reached.
- Audio features per type differ in the stated direction:
  - CLAP noisier than DULL
  - METAL rings longer than DRY
  - BOOM longer than CLICK
  - ACID brighter than SUB
- Recipe lanes are zero off the snare steps.
- Peaks stay bounded.

## Left to the builder
Exact ranges, the probabilities for each type, and which existing mod slots get scaled per type.
