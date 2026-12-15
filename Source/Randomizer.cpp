#include "Randomizer.h"
#include "LaneTargets.h"

namespace
{
    using APVTS = juce::AudioProcessorValueTreeState;

    // Choice indices (must match createParameterLayout)
    enum ModSrc { srcOff = 0, srcLfo = 1, srcVelocity = 5, srcSeqPitch = 7 };
    enum ModDst { dstOff = 0, dstCutoff = 1, dstVco1Lvl = 7, dstVcaDecay = 9, dstVcfEgAmt = 11, dstNoiseLvl = 13 };
    enum TempoMult { mult1x = 2, mult2x = 3 };

    struct Writer
    {
        APVTS& state;
        juce::Random& rng;

        void set (const juce::String& id, float value)
        {
            if (auto* p = state.getParameter (id))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (p->convertTo0to1 (value));
                p->endChangeGesture();
            }
        }
        void step (const char* prefix, int step, float value) { set (prefix + juce::String (step + 1), value); }
        float get (const juce::String& id) const
        {
            auto* v = state.getRawParameterValue (id);
            return v != nullptr ? v->load() : 0.0f;
        }

        float range (float lo, float hi) { return lo + rng.nextFloat() * (hi - lo); }
        bool chance (float p) { return rng.nextFloat() < p; }
        template <typename T> T pick (std::initializer_list<T> items)
        {
            return *(items.begin() + rng.nextInt ((int) items.size()));
        }

        void modSlot (int slot, int src, int dst, float amt)
        {
            const juce::String n (slot);
            set ("modSrc" + n, (float) src);
            set ("modDst" + n, (float) dst);
            set ("modAmt" + n, amt);
        }

        void common (const juce::String& name)
        {
            // Whole-patch randomize: stop lane auto-randomizers from overwriting it
            for (auto* key : { "pitch", "vel", "prob", "pan", "lane1", "lane2", "lane3", "lane4", "lane5" })
                state.state.setProperty (juce::String ("autoRnd_") + key, 0, nullptr);
            state.state.setProperty ("presetName", name, nullptr);
            for (auto* key : { "beatKick", "beatSnare", "beatPattern", "beatStyle", "beatDrums", "beatSnareLane4", "beatSnareLane5" })
                state.state.removeProperty (key, nullptr);

            // every step plays, always (beats write their rests below)
            for (int i = 1; i <= 16; ++i)
            {
                set ("seqMode" + juce::String (i), 0.0f);
                set ("seqProb" + juce::String (i), 1.0f);
            }
            set ("lenProb", 8.0f);
            set ("seqPitchMod", 0.0f);   // sequencer pitch -> both VCOs
            set ("seqDirection", 0.0f);
            set ("drone", 0.0f);
            set ("filterMode", 0.0f);   // lowpass: highpass guts kicks and basslines
            set ("ringModMix", 0.0f);
            set ("ringModFreq", range (200.0f, 1200.0f));
            set ("lfoSync", 1.0f);
            set ("delaySync", 0.0f);
            set ("lfoWave", 0.0f);
        }
    };
}

//==============================================================================
namespace
{
    // Beat styles. Each step lists weighted candidates ("K9 -2" = kick weight 9,
    // rest weight 2). Drums: K kick, S snare, G ghost snare, H closed hat,
    // O open hat, C rim click, T tom, - rest.
    struct BeatStyle
    {
        const char* name;
        int grid;                 // tempoMult index: 2 = 8ths, 3 = 16ths
        bool gridChoice;          // style works on either grid
        const char* steps[8];
        float swingLo, swingHi;
        float driveLo, driveHi;
        float fmLo, fmHi;
        float syncChance, ringChance, ksChance;
    };

    const BeatStyle beatStyles[] = {
        { "Techno",     3, false, { "K9", "H3 -4 C2 G1", "O5 H4 K1", "H4 -3 G2", "S6 K4", "H3 -4 C2", "O5 H4 K1", "H3 -3 G2 K1" },
          0.50f, 0.56f, 0.40f, 0.70f, 0.00f, 0.25f, 0.10f, 0.15f, 0.15f },
        { "Breaks",     3, false, { "K9", "H4 -3 G2", "K4 H4 -2", "K3 H3 G2 -2", "S9", "H4 -3 G3", "K4 H3 G2", "S3 H3 G3 K2" },
          0.55f, 0.66f, 0.50f, 0.80f, 0.00f, 0.30f, 0.15f, 0.10f, 0.20f },
        { "Electro",    3, false, { "K9", "-5 H3 C2", "H5 C3", "K5 -3 H2", "S9", "-4 H3 C3", "K4 H4", "H4 C3 S2" },
          0.50f, 0.58f, 0.45f, 0.75f, 0.20f, 0.50f, 0.50f, 0.30f, 0.10f },
        { "Tribal",     2, true,  { "K9", "T5 H3 -2", "T6 C2 -2", "K3 T4 H2", "S5 T5", "T4 H3 -3", "K4 T4", "T5 H3 S2" },
          0.50f, 0.62f, 0.35f, 0.65f, 0.00f, 0.25f, 0.10f, 0.10f, 0.70f },
        { "Halftime",   2, false, { "K9", "H6 -2 K2", "S7 K3", "H5 G2 K2", "K6 -2 H2", "H5 K3 -2", "S8 G1", "H5 G3 K2" },
          0.50f, 0.60f, 0.35f, 0.70f, 0.00f, 0.30f, 0.15f, 0.15f, 0.25f },
        { "Industrial", 3, true,  { "K9", "C4 -3 K2", "S4 T4 K2", "K4 C3 -2", "S9", "C4 T3 -2", "K5 T3", "S4 C3 G2" },
          0.50f, 0.60f, 0.75f, 1.00f, 0.40f, 0.80f, 0.50f, 0.60f, 0.30f },
    };

    // Not in the RANDOM BEAT pool: only randomizeBasicBeat uses it
    const BeatStyle basicBeat { "Basic", 2, false, { "K9", "H9", "S9", "H9", "K9", "H9", "S9", "H9" },
                                     0.50f, 0.54f, 0.30f, 0.65f, 0.00f, 0.20f, 0.10f, 0.05f, 0.10f };

    // Tunings (sequencer semitones) of the drums of one kit
    struct Drums
    {
        float kick = 0.0f, snare = 14.0f, hat = 24.0f, open = 20.0f;
        float toms[3] { 3.0f, 7.0f, 10.0f };

        juce::String toString() const
        {
            return juce::String (kick) + " " + juce::String (snare) + " " + juce::String (hat) + " " + juce::String (open) + " "
                 + juce::String (toms[0]) + " " + juce::String (toms[1]) + " " + juce::String (toms[2]);
        }
        static bool fromString (const juce::String& s, Drums& d)
        {
            juce::StringArray t;
            t.addTokens (s, " ", "");
            if (t.size() != 7) return false;
            d = { t[0].getFloatValue(), t[1].getFloatValue(), t[2].getFloatValue(), t[3].getFloatValue(),
                  { t[4].getFloatValue(), t[5].getFloatValue(), t[6].getFloatValue() } };
            return true;
        }
    };

    char pickWeighted (const char* spec, juce::Random& rng);

    void rollPattern (const BeatStyle& style, juce::Random& rng, char* pattern)
    {
        // weighted per-step choices, at least 4 hits
        for (int attempt = 0; attempt < 20; ++attempt)
        {
            int hits = 0;
            for (int i = 0; i < 8; ++i)
            {
                pattern[i] = pickWeighted (style.steps[i], rng);
                hits += pattern[i] != '-';
            }
            if (hits >= 4) break;
        }
    }

    // Pitch, velocity and pan of steps 1-8 from a pattern; waveSteps gets a
    // per-hit VCO1 WAVE offset (used if a free lane plays VCO1 WAVE)
    void writeHits (Writer& w, const char* pattern, const Drums& d, float* waveSteps)
    {
        bool hatAlt = false;
        for (int i = 0; i < 8; ++i)
        {
            float pitch = d.hat, vel = 0.0f, pan = 0.0f, wave = 0.5f;
            const bool onBeat = (i % 2) == 0;
            switch (pattern[i])
            {
                case 'K': pitch = d.kick;  vel = w.range (0.92f, 1.0f);  wave = w.range (0.3f, 0.45f); break;
                case 'S': pitch = d.snare; vel = w.range (0.8f, 0.92f);  wave = w.range (0.55f, 0.7f); break;
                case 'G': pitch = d.snare; vel = w.range (0.24f, 0.34f); wave = w.range (0.55f, 0.7f);
                          pan = w.range (-0.2f, 0.2f); break;
                case 'H': pitch = d.hat;   vel = (onBeat ? w.range (0.42f, 0.52f) : w.range (0.3f, 0.4f));
                          pan = hatAlt ? 0.28f : -0.28f; hatAlt = ! hatAlt; wave = w.range (0.75f, 1.0f); break;
                case 'O': pitch = d.open;  vel = w.range (0.5f, 0.65f);  pan = hatAlt ? -0.2f : 0.2f;
                          wave = w.range (0.8f, 1.0f); break;
                case 'C': pitch = 24.0f;   vel = w.range (0.16f, 0.24f); pan = w.range (-0.5f, 0.5f);
                          wave = 1.0f; break;
                case 'T':
                {
                    const int t = w.rng.nextInt (3);
                    pitch = d.toms[t]; vel = w.range (0.6f, 0.85f); pan = (float) (t - 1) * 0.3f;
                    wave = w.range (0.35f, 0.55f);
                    break;
                }
                default: break;  // rest: silent trigger
            }
            w.step ("seqPitch", i, pitch);
            w.step ("seqVel", i, vel);
            w.step ("seqPan", i, pan);
            w.step ("seqMode", i, pattern[i] == '-' ? 1.0f : 0.0f);   // a rest lets the last hit ring
            waveSteps[i] = (wave - 0.5f) * 0.5f;
        }
    }

    // The current pattern and drum tunings. A beat remembers both; for an older
    // beat preset the tunings come from its steps, for any other patch both do
    // (lowest step = kick, highest = hat, the rest snares, silent steps rests).
    juce::String currentBeat (APVTS& state, Drums& d)
    {
        auto stepParam = [&state] (const char* prefix, int i)
        {
            auto* v = state.getRawParameterValue (prefix + juce::String (i + 1));
            return v != nullptr ? v->load() : 0.0f;
        };
        const auto stored = state.state.getProperty ("beatPattern").toString();
        const bool haveDrums = Drums::fromString (state.state.getProperty ("beatDrums").toString(), d);
        if (stored.length() == 8)
        {
            if (! haveDrums)
            {
                int tom = 0;
                juce::Array<float> tomPitches;
                bool seen[128] = {};
                for (int i = 0; i < 8; ++i)
                {
                    const float p = stepParam ("seqPitch", i);
                    const char c = (char) stored[i];
                    const bool first = ! seen[(unsigned char) c];
                    seen[(unsigned char) c] = true;
                    if (c == 'K' && first) d.kick = p;
                    if ((c == 'S' || c == 'G') && first) d.snare = p;
                    if (c == 'H' && first) d.hat = p;
                    if (c == 'O' && first) d.open = p;
                    if (c == 'T' && ! tomPitches.contains (p)) tomPitches.add (p);
                }
                for (auto p : tomPitches) if (tom < 3) d.toms[tom++] = p;
                for (; tom < 3; ++tom) d.toms[tom] = d.kick + (float) (tom * 4 + 3);
            }
            return stored;
        }

        juce::String pattern;
        float lo = 1.0e9f, hi = -1.0e9f;
        for (int i = 0; i < 8; ++i)
            if (stepParam ("seqVel", i) > 0.05f)
            {
                lo = std::min (lo, stepParam ("seqPitch", i));
                hi = std::max (hi, stepParam ("seqPitch", i));
            }
        if (lo > hi) return "KHSHKHSH";   // silent patch: the plainest beat on default tunings
        d.kick = lo;
        d.hat = hi > lo ? hi : lo + 24.0f;
        d.open = std::max (d.kick + 1.0f, d.hat - 4.0f);
        d.snare = std::round ((d.kick + d.hat) * 0.5f);
        for (int t = 0; t < 3; ++t) d.toms[t] = d.kick + (float) (t * 4 + 3);
        for (int i = 0; i < 8; ++i)
        {
            const float p = stepParam ("seqPitch", i);
            if (stepParam ("seqVel", i) <= 0.05f) pattern << '-';
            else if (p == lo)                     pattern << 'K';
            else if (p == hi)                     pattern << 'H';
            else { pattern << 'S'; d.snare = p; }
        }
        return pattern;
    }

    const BeatStyle* findStyle (const juce::String& name)
    {
        for (auto& s : beatStyles)
            if (name == s.name) return &s;
        return name == basicBeat.name ? &basicBeat : nullptr;
    }

    char pickWeighted (const char* spec, juce::Random& rng)
    {
        juce::StringArray opts;
        opts.addTokens (spec, " ", "");
        int total = 0;
        for (auto& o : opts) total += o.substring (1).getIntValue();
        int r = rng.nextInt (juce::jmax (1, total));
        for (auto& o : opts)
        {
            r -= o.substring (1).getIntValue();
            if (r < 0) return (char) o[0];
        }
        return '-';
    }
}

namespace
{
    // Free lanes: clear all five, then give 0-2 of them (30 / 45 / 25 %) a target
    // from a curated, musical set with moderate steps (+/-30 %). waveSteps, if
    // given, are used when VCO1 WAVE is rolled (per-hit timbre of a beat).
    // Returns the auto-randomize keys of the lanes that got a target.
    // allowPitch: VCO2 FREQ may be rolled (drums: detuned hits are fine; a
    // groove would go off-scale, the lane steps are not quantised)
    constexpr int kNumRandomLanes = 3;   // free random lanes L1-L3; L4/L5 carry the sound recipe

    // A recipe lane: `value` on snare steps (S), 70 % on ghost snares (G), 0 elsewhere
    void snareLane (Writer& w, int lane, const char* target, float value, const char* pattern)
    {
        w.set (LaneTargets::targetParamId (lane), (float) LaneTargets::indexOf (target));
        w.set (LaneTargets::glideParamId (lane), 0.0f);
        w.set (LaneTargets::lenParamId (lane), 8.0f);
        w.state.state.setProperty ("beatSnareLane" + juce::String (lane + 1), value, nullptr);   // RANDOM RHYTHM reuses it
        for (int s = 0; s < 16; ++s)
        {
            const char c = pattern[s % 8];
            w.set (LaneTargets::stepParamId (lane, s), c == 'S' ? value : (c == 'G' ? 0.7f * value : 0.0f));
        }
    }

    // Steps 9-16 of a fixed lane repeat steps 1-8 (so lengthening it stays musical)
    void copyFirstEight (Writer& w, const char* prefix)
    {
        for (int i = 0; i < 8; ++i)
            if (auto* v = w.state.getRawParameterValue (prefix + juce::String (i + 1)))
                w.step (prefix, i + 8, v->load());
    }

    // lengthMode 0: Random Beat (8, or 3/5/6/7 for polymeter), 1: Random Groove (8, or 4/6)
    juce::StringArray rollFreeLanes (Writer& w, const float* waveSteps, bool allowPitch, int lengthMode)
    {
        static const char* subset[] = { "filterCutoff", "filterRes", "resoDecay", "resoTone", "resoMix", "delayMix",
                                        "delayFeedback", "fmAmount", "noiseLevel", "vco1Wave", "ringModFreq", "vco2Freq" };
        const int subsetSize = (int) (sizeof (subset) / sizeof (subset[0])) - (allowPitch ? 0 : 1);   // vco2Freq is last
        for (int l = 0; l < LaneTargets::kNumFreeLanes; ++l)
        {
            w.set (LaneTargets::targetParamId (l), 0.0f);
            w.set (LaneTargets::glideParamId (l), 0.0f);
            w.set (LaneTargets::lenParamId (l), 8.0f);
            for (int i = 0; i < 16; ++i)
                w.set (LaneTargets::stepParamId (l, i), 0.0f);
        }

        const float r = w.rng.nextFloat();
        const int n = r < 0.30f ? 0 : (r < 0.75f ? 1 : 2);
        juce::Array<int> lanes, targets;
        while (lanes.size() < n)
        {
            const int l = w.rng.nextInt (kNumRandomLanes);   // L4/L5 belong to the sound recipe
            if (! lanes.contains (l)) lanes.add (l);
        }
        while (targets.size() < n)
        {
            const int t = w.rng.nextInt (subsetSize);
            if (! targets.contains (t)) targets.add (t);
        }

        juce::StringArray keys;
        for (int k = 0; k < n; ++k)
        {
            const int l = lanes[k];
            const juce::String id (subset[targets[k]]);
            w.set (LaneTargets::targetParamId (l), (float) LaneTargets::indexOf (id));
            for (int i = 0; i < 16; ++i)
            {
                const float v = (waveSteps != nullptr && id == "vco1Wave") ? waveSteps[i % 8] : w.range (-0.3f, 0.3f);
                w.set (LaneTargets::stepParamId (l, i), juce::jlimit (-0.3f, 0.3f, v));
            }
            if (w.chance (0.5f))
                w.set (LaneTargets::lenParamId (l), lengthMode == 0 ? (float) w.pick ({ 3, 5, 6, 7 }) : (float) w.pick ({ 4, 6 }));
            w.set (LaneTargets::glideParamId (l), w.chance (0.5f) ? w.range (0.2f, 0.8f) : 0.0f);
            keys.add ("lane" + juce::String (l + 1));
        }
        return keys;
    }
}

namespace
{
    // fixedPattern / fixedGrid: RANDOM KIT keeps the rhythm (nullptr / -1: roll it)
    void beatInStyle (APVTS& state, juce::Random& rng, const BeatStyle& style, const juce::String& namePrefix,
                      const char* fixedPattern = nullptr, int fixedGrid = -1);

    juce::String namePrefixOf (const BeatStyle& style)
    {
        return &style == &basicBeat ? juce::String (style.name) : juce::String ("Beat: ") + style.name;
    }
}

void Randomizer::randomizeBeat (APVTS& state, juce::Random& rng)
{
    const auto& style = beatStyles[rng.nextInt (juce::numElementsInArray (beatStyles))];
    beatInStyle (state, rng, style, namePrefixOf (style));
}

void Randomizer::randomizeBasicBeat (APVTS& state, juce::Random& rng)
{
    beatInStyle (state, rng, basicBeat, namePrefixOf (basicBeat));
}

void Randomizer::randomizeRhythm (APVTS& state, juce::Random& rng)
{
    Writer w { state, rng };
    Drums d;
    const auto oldPattern = currentBeat (state, d);

    // the beat's own style; Basic has only one rhythm, so it (and a patch that
    // never was a beat) gets a style from the RANDOM BEAT pool
    const auto storedName = state.state.getProperty ("beatStyle").toString();
    const BeatStyle* style = findStyle (storedName);
    if (style == nullptr || style == &basicBeat)
        style = &beatStyles[rng.nextInt (juce::numElementsInArray (beatStyles))];

    char pattern[8];
    for (int attempt = 0; attempt < 12; ++attempt)
    {
        rollPattern (*style, rng, pattern);
        if (juce::String (pattern, 8) != oldPattern) break;
    }

    float waveSteps[8] = {};
    writeHits (w, pattern, d, waveSteps);
    for (auto* prefix : { "seqPitch", "seqVel", "seqPan", "seqMode" })
        copyFirstEight (w, prefix);

    // lanes that follow the hits: a free lane on VCO1 WAVE, the snare lanes L4/L5
    for (int l = 0; l < LaneTargets::kNumFreeLanes; ++l)
    {
        const int target = (int) w.get (LaneTargets::targetParamId (l).toRawUTF8());
        if (target == 0) continue;
        if (l < kNumRandomLanes && target == LaneTargets::indexOf ("vco1Wave"))
        {
            for (int i = 0; i < 16; ++i)
                w.set (LaneTargets::stepParamId (l, i), juce::jlimit (-0.3f, 0.3f, waveSteps[i % 8]));
        }
        else if (l >= kNumRandomLanes && state.state.hasProperty ("beatSnare"))   // a beat: L4/L5 shape its snare
        {
            // the snare amount of the recipe; older presets: the strongest step
            float amount = (float) state.state.getProperty ("beatSnareLane" + juce::String (l + 1), 0.0f);
            for (int i = 0; i < 16 && ! state.state.hasProperty ("beatSnareLane" + juce::String (l + 1)); ++i)
            {
                const float v = w.get (LaneTargets::stepParamId (l, i).toRawUTF8());
                if (std::abs (v) > std::abs (amount)) amount = v;
            }
            if (amount == 0.0f) continue;
            for (int i = 0; i < 16; ++i)
            {
                const char c = pattern[i % 8];
                w.set (LaneTargets::stepParamId (l, i), c == 'S' ? amount : (c == 'G' ? 0.7f * amount : 0.0f));
            }
        }
    }

    state.state.setProperty ("beatPattern", juce::String (pattern, 8), nullptr);
    state.state.setProperty ("beatStyle", style->name, nullptr);
    state.state.setProperty ("beatDrums", d.toString(), nullptr);
    if (storedName == basicBeat.name)   // no longer the Basic rhythm
    {
        const auto name = state.state.getProperty ("presetName").toString();
        state.state.setProperty ("presetName", namePrefixOf (*style) + name.fromFirstOccurrenceOf (basicBeat.name, false, false), nullptr);
    }
}

void Randomizer::randomizeKit (APVTS& state, juce::Random& rng)
{
    Drums unused;
    const auto pattern = currentBeat (state, unused);
    const BeatStyle* style = findStyle (state.state.getProperty ("beatStyle").toString());
    if (style == nullptr)
        style = &beatStyles[rng.nextInt (juce::numElementsInArray (beatStyles))];

    // the rhythm: kept as it is
    juce::StringArray keepIds { "tempo", "tempoMult", "swing", "seqDirection", "lenPitch", "lenVel", "lenPan", "lenProb" };
    for (int i = 1; i <= 16; ++i)
        for (auto* prefix : { "seqVel", "seqPan", "seqMode", "seqProb" })
            keepIds.add (prefix + juce::String (i));
    juce::Array<float> kept;
    for (auto& id : keepIds)
        kept.add (state.getRawParameterValue (id)->load());

    beatInStyle (state, rng, *style, namePrefixOf (*style), pattern.toRawUTF8(), (int) kept[1]);

    Writer w { state, rng };
    for (int k = 0; k < keepIds.size(); ++k)
        w.set (keepIds[k].toRawUTF8(), kept[k]);
}

namespace
{
void beatInStyle (APVTS& state, juce::Random& rng, const BeatStyle& style, const juce::String& namePrefix,
                  const char* fixedPattern, int fixedGrid)
{
    Writer w { state, rng };
    w.common (namePrefix);

    // ---- Pattern: weighted per-step choices, at least 4 hits, step 1 is a kick
    char pattern[8];
    if (fixedPattern != nullptr) std::copy (fixedPattern, fixedPattern + 8, pattern);
    else                         rollPattern (style, rng, pattern);

    // ---- One sound per drum; toms get 2-3 tunings so tom runs are melodic
    Drums d;
    d.kick = (float) w.pick ({ -5, -4, -3, -2, 0 });
    static const char* snareTypes[] = { "DRY", "CLAP", "METAL", "DULL", "SIZZLE" };
    const int snare = rng.nextInt (5);
    d.snare = snare == 3 ? (float) w.pick ({ 5, 7, 8, 9 }) : (float) w.pick ({ 12, 14, 15, 17 });
    d.hat   = (float) w.pick ({ 23, 24 });
    d.open  = (float) w.pick ({ 19, 20, 21 });
    const int tomBase = w.pick ({ 2, 3, 5 });
    d.toms[0] = (float) tomBase;
    d.toms[1] = (float) (tomBase + w.pick ({ 3, 4, 5 }));
    d.toms[2] = (float) (tomBase + w.pick ({ 7, 8, 10 }));
    const float hatPitch = d.hat;

    const bool ks = w.chance (style.ksChance);   // tuned Karplus-Strong resonance on the delay
    const bool ring = w.chance (style.ringChance);

    float waveSteps[8] = {};
    writeHits (w, pattern, d, waveSteps);

    // ---- Voice
    const bool industrial = juce::String (style.name) == "Industrial";
    w.set ("vco1Freq", 0.0f);
    w.set ("vco2Freq", (float) w.pick ({ 7, 12, 19, 24, 5, 6 }) + w.range (-0.15f, 0.15f));
    w.set ("vco1Wave", w.range (0.0f, industrial ? 0.6f : 0.25f));
    w.set ("vco2Wave", w.range (0.3f, industrial ? 1.0f : 0.8f));
    w.set ("vco1Level", w.range (0.8f, 1.0f));
    w.set ("vco2Level", w.range (0.25f, 0.6f));
    w.set ("subLevel", w.range (0.2f, 0.5f));
    w.set ("noiseLevel", w.range (0.0f, 0.1f));
    w.set ("fmAmount", w.range (style.fmLo, style.fmHi));
    w.set ("hardSync", w.chance (style.syncChance) ? 1.0f : 0.0f);

    w.set ("vcoDecay", w.range (15.0f, 60.0f));
    w.set ("vco1EgAmt", w.range (0.6f, 0.88f));
    w.set ("vco2EgAmt", w.range (0.3f, 0.8f));

    w.set ("filterCutoff", w.range (600.0f, 1600.0f));
    w.set ("filterRes", w.range (0.1f, industrial ? 0.7f : 0.45f));
    w.set ("filterDecay", w.range (30.0f, 120.0f));
    w.set ("filterEnvAmt", w.range (0.35f, 0.7f));
    w.set ("noiseVcfMod", w.range (0.1f, 0.4f));
    w.set ("drive", w.range (style.driveLo, style.driveHi));

    w.set ("vcaEgMode", 0.0f);
    w.set ("vcaDecay", w.range (110.0f, 300.0f));

    // ---- Kick type: reshapes the whole voice (every drum is this one voice)
    static const char* kickTypes[] = { "BOOM", "PUNCH", "CLICK", "GRIT", "THUD" };
    const int kick = industrial ? w.pick ({ 0, 1, 2, 3, 3, 4 }) : rng.nextInt (5);
    // grid now (BOOM wants room: 8ths where the style allows either grid)
    const int grid = fixedGrid >= 0 ? fixedGrid
                   : (style.gridChoice ? ((kick == 0 || w.chance (0.5f)) ? mult1x : mult2x) : style.grid);
    switch (kick)
    {
        case 0:  // BOOM: 808-style, sine, long, gentle sweep
            w.set ("vco1Wave", w.range (0.0f, 0.08f));
            w.set ("vco2Level", w.range (0.1f, 0.3f));
            w.set ("subLevel", w.range (0.4f, 0.6f));
            w.set ("fmAmount", 0.0f);
            w.set ("hardSync", 0.0f);
            w.set ("vcaDecay", w.range (400.0f, 900.0f));
            w.set ("vcoDecay", w.range (50.0f, 110.0f));
            w.set ("vco1EgAmt", w.range (0.35f, 0.55f));
            w.set ("vco2EgAmt", w.range (0.2f, 0.4f));
            w.set ("filterCutoff", w.range (300.0f, 600.0f));
            w.set ("filterRes", w.range (0.05f, 0.2f));
            w.set ("filterEnvAmt", w.range (0.2f, 0.4f));
            w.set ("drive", w.range (0.15f, 0.4f));
            break;
        case 1:  // PUNCH: 909-style, short and driven
            w.set ("vco1Wave", w.range (0.25f, 0.45f));
            w.set ("vcaDecay", w.range (160.0f, 300.0f));
            w.set ("vcoDecay", w.range (15.0f, 35.0f));
            w.set ("vco1EgAmt", w.range (0.75f, 0.95f));
            w.set ("filterCutoff", w.range (900.0f, 1800.0f));
            w.set ("filterEnvAmt", w.range (0.5f, 0.75f));
            w.set ("drive", w.range (0.55f, 0.85f));
            break;
        case 2:  // CLICK: very short, sharp, open
            w.set ("vco1Wave", w.range (0.3f, 0.6f));
            w.set ("vcaDecay", w.range (40.0f, 90.0f));
            w.set ("vcoDecay", w.range (6.0f, 18.0f));
            w.set ("vco1EgAmt", w.range (0.85f, 1.0f));
            w.set ("filterCutoff", w.range (1800.0f, 4000.0f));
            w.set ("filterDecay", w.range (15.0f, 40.0f));
            w.set ("filterEnvAmt", w.range (0.6f, 0.9f));
            w.set ("drive", w.range (0.4f, 0.7f));
            break;
        case 3:  // GRIT: FM and heavy drive
            w.set ("fmAmount", w.range (0.35f, 0.75f));
            w.set ("drive", w.range (0.8f, 1.0f));
            w.set ("vco1Wave", w.range (0.4f, 0.7f));
            w.set ("vco2Wave", w.range (0.6f, 1.0f));
            w.set ("hardSync", w.chance (0.5f) ? 1.0f : 0.0f);
            w.set ("vcaDecay", w.range (150.0f, 350.0f));
            w.set ("filterCutoff", w.range (700.0f, 1500.0f));
            w.set ("filterRes", w.range (0.3f, 0.6f));
            break;
        default: // THUD: resonant low-pass thump, little sweep
            w.set ("vco1EgAmt", w.range (0.1f, 0.25f));
            w.set ("vcoDecay", w.range (30.0f, 80.0f));
            w.set ("filterCutoff", w.range (150.0f, 350.0f));
            w.set ("filterRes", w.range (0.55f, 0.75f));
            w.set ("filterEnvAmt", w.range (0.4f, 0.7f));
            w.set ("filterDecay", w.range (40.0f, 110.0f));
            w.set ("vcaDecay", w.range (200.0f, 400.0f));
            w.set ("drive", w.range (0.3f, 0.6f));
            break;
    }

    if (industrial)   // the style's grind survives every kick type
    {
        w.set ("drive", std::max (w.get ("drive"), style.driveLo));
        w.set ("fmAmount", std::max (w.get ("fmAmount"), style.fmLo));
    }

    // FOLD: now and then West-Coast folds (often on Industrial); otherwise off,
    // so a fold never leaks in from the previous patch
    w.set ("fold", w.chance (industrial ? 0.5f : 0.15f) ? w.range (0.2f, 0.8f) : 0.0f);
    w.set ("resoSync", 0.0f);   // the recipes tune the resonator themselves

    // Wave banks: CLASSIC stays the base sound; BOOM keeps its sine. Industrial
    // leans on the cold DIGITAL and frayed NOISE tables.
    // (0 CLASSIC, 1 VOCAL, 2 DIGITAL, 3 ORGAN, 4 NOISE)
    auto otherBank = [&w] { return (float) w.pick ({ 1, 2, 3, 4 }); };
    if (industrial)
    {
        w.set ("vco1Bank", kick != 0 && w.chance (0.5f) ? (float) w.pick ({ 2, 4 }) : 0.0f);
        w.set ("vco2Bank", w.chance (0.5f) ? (float) w.pick ({ 2, 4 }) : 0.0f);
    }
    else
    {
        w.set ("vco1Bank", kick != 0 && w.chance (0.45f) ? otherBank() : 0.0f);
        w.set ("vco2Bank", w.chance (0.5f) ? otherBank() : 0.0f);
    }

    // Every following step (a hit or a rest) cuts the VCA: let the kick die away
    // (below -30 dB) before the next step at the current tempo instead of clicking off
    {
        const double stepMs = 60000.0 / std::max (30.0f, w.get ("tempo")) / (grid == mult2x ? 4.0 : 2.0);
        // BOOM fills its step; the others stay clearly shorter
        // BOOM fills its step, PUNCH/GRIT/THUD stay clearly shorter, CLICK is a blip
        const double share = kick == 0 ? 1.3 : (kick == 2 ? 0.45 : 0.9);
        if (kick == 0) w.set ("vcaDecay", (float) (share * stepMs));
        else           w.set ("vcaDecay", std::min (w.get ("vcaDecay"), (float) (share * stepMs)));
    }

    // ---- Step pitch shapes the drum: high = noisy, short, bright, less body
    w.modSlot (1, srcSeqPitch, dstNoiseLvl, w.range (0.7f, 0.95f));
    w.modSlot (2, srcSeqPitch, dstVcaDecay, w.range (-0.5f, -0.3f));
    {
        // seq pitch 24 st = +1 -> 5 octaves per unit: hats open to 6-10 kHz from any base
        const float base = std::max (20.0f, w.get ("filterCutoff"));
        const float amt = std::log2 (w.range (6000.0f, 10000.0f) / base) / 5.0f / (hatPitch / 24.0f);
        w.modSlot (3, srcSeqPitch, dstCutoff, juce::jlimit (0.35f, 1.0f, amt));
    }
    w.modSlot (4, srcSeqPitch, dstVco1Lvl, w.range (-1.0f, -0.75f));

    // ---- Sequencer feel
    w.set ("tempoMult", (float) grid);
    w.set ("swing", w.range (style.swingLo, style.swingHi));
    w.set ("pitchGlide", 0.0f);
    w.set ("scaleType", 0.0f);

    // ---- FX
    w.set ("ringModMix", ring ? w.range (0.15f, industrial ? 0.5f : 0.3f) : 0.0f);
    w.set ("ringModFreq", w.range (150.0f, 900.0f));
    w.set ("delayTime", 0.0f);
    w.set ("delayMix", ks ? w.range (0.15f, 0.3f) : (w.chance (0.25f) ? w.range (0.05f, 0.12f) : 0.0f));
    w.set ("delayFeedback", ks ? w.range (0.6f, 0.85f) : w.range (0.15f, 0.35f));
    w.set ("delayFilter", w.range (2500.0f, 7000.0f));
    if (w.chance (0.3f))
    {
        // 80s gated reverb: loud, bright, cut off after 130-340 ms
        w.set ("reverbMode", 1.0f);
        w.set ("reverbDecay", w.range (0.1f, 0.5f));
        w.set ("reverbFilter", w.range (5000.0f, 9000.0f));
        w.set ("reverbMix", w.range (0.18f, 0.32f));
    }
    else
    {
        w.set ("reverbMode", 0.0f);
        w.set ("reverbDecay", w.range (0.15f, industrial ? 0.6f : 0.4f));
        w.set ("reverbFilter", w.range (3000.0f, 7000.0f));
        w.set ("reverbMix", w.range (0.04f, industrial ? 0.22f : 0.14f));
    }

    // ---- Resonator: about every second beat gets a body (metal, wood, glass,
    // gong, string, tube), tuned to a note over three octaves above 55 Hz
    if (w.chance (0.55f))
    {
        w.set ("resoMix", 0.0f);
    }
    else
    {
        const int model = rng.nextInt (6);
        const bool longRing = model == 1 || model == 4;   // Wood, String
        w.set ("resoModel", (float) model);
        w.set ("resoMix", w.range (0.25f, 0.6f));
        w.set ("resoTune", 55.0f * std::exp2 ((float) w.pick ({ 0, 3, 5, 7, 10, 12, 15, 17, 19, 24, 27, 31, 36 }) / 12.0f));
        w.set ("resoTrack", w.chance (0.5f) ? 1.0f : 0.0f);
        w.set ("resoDecay", w.range (0.3f, longRing ? 4.0f : 2.5f));
        w.set ("resoTone", w.range (0.3f, 0.9f));
        w.set ("resoStructure", w.range (0.3f, 0.7f));
    }

    // ---- Keep it moving: 1-2 timbre lanes mutate on their own (never pitch or
    // velocity, so the rhythm and the drum roles stay intact)
    juce::StringArray evolving { "pan" };
    evolving.addArray (rollFreeLanes (w, waveSteps, true, 0));
    for (auto* prefix : { "seqPitch", "seqVel", "seqPan", "seqMode" })
        copyFirstEight (w, prefix);

    // ---- Snare type: its own character, on the snare steps only (lanes L4/L5)
    switch (snare)
    {
        case 0:  // DRY: a bit of noise, shorter
            snareLane (w, 4, "noiseLevel", w.range (0.25f, 0.4f), pattern);
            snareLane (w, 3, "vcaDecay", w.range (-0.3f, -0.15f), pattern);
            break;
        case 1:  // CLAP: lots of noise, little body
            snareLane (w, 4, "noiseLevel", w.range (0.5f, 0.7f), pattern);
            snareLane (w, 3, "vco1Level", w.range (-0.8f, -0.5f), pattern);
            break;
        case 2:  // METAL: the resonator rings on the snare only
            w.set ("resoModel", (float) w.pick ({ 0, 2 }));   // Metal, Glass
            w.set ("resoMix", 0.0f);
            w.set ("resoTune", 55.0f * std::exp2 ((float) w.pick ({ 24, 27, 29, 31, 36 }) / 12.0f));
            w.set ("resoTrack", 0.0f);
            w.set ("resoDecay", w.range (0.4f, 1.2f));
            w.set ("resoTone", w.range (0.5f, 0.9f));
            w.set ("resoStructure", w.range (0.3f, 0.7f));
            snareLane (w, 4, "resoMix", w.range (0.45f, 0.7f), pattern);
            snareLane (w, 3, "noiseLevel", w.range (0.1f, 0.2f), pattern);
            break;
        case 3:  // DULL: low, dark, hardly any noise
            snareLane (w, 4, "filterCutoff", w.range (-0.3f, -0.15f), pattern);
            snareLane (w, 3, "noiseLevel", w.range (0.1f, 0.2f), pattern);
            break;
        default: // SIZZLE: noisy with a long tail
            snareLane (w, 4, "noiseLevel", w.range (0.4f, 0.6f), pattern);
            snareLane (w, 3, "vcaDecay", w.range (0.15f, 0.3f), pattern);
            break;
    }
    state.state.setProperty ("beatKick", kickTypes[kick], nullptr);
    state.state.setProperty ("beatSnare", snareTypes[snare], nullptr);
    state.state.setProperty ("beatPattern", juce::String (pattern, 8), nullptr);
    state.state.setProperty ("beatStyle", style.name, nullptr);
    state.state.setProperty ("beatDrums", d.toString(), nullptr);
    const bool hasSnare = juce::String (pattern, 8).containsAnyOf ("SG");   // name only the drums that play
    state.state.setProperty ("presetName", namePrefix + " / " + kickTypes[kick] + (hasSnare ? juce::String (" + ") + snareTypes[snare] : juce::String()), nullptr);
    for (auto* id : { "lenPitch", "lenVel", "lenPan" })
        w.set (id, 8.0f);
    const int numEvolving = 1 + rng.nextInt (2);
    for (int n = 0; n < numEvolving && evolving.size() > 0; ++n)
    {
        const int k = rng.nextInt (evolving.size());
        const int mode = w.pick ({ 2, 2, 3, 4 });   // 4 bars, 8 bars, or random
        state.state.setProperty ("autoRnd_" + evolving[k], mode, nullptr);
        evolving.remove (k);
    }
}
}   // namespace

//==============================================================================
void Randomizer::randomizeGroove (APVTS& state, juce::Random& rng)
{
    Writer w { state, rng };
    w.common ("Random Groove");

    // ---- Key
    struct Scale { int type; std::vector<int> notes; };
    static const Scale scales[] = {
        { 2, { 0, 2, 3, 5, 7, 8, 10 } },    // Minor
        { 5, { 0, 3, 5, 7, 10 } },          // Pent Minor
        { 7, { 0, 2, 3, 5, 7, 9, 10 } },    // Dorian
        { 8, { 0, 1, 3, 5, 7, 8, 10 } },    // Phrygian
        { 6, { 0, 3, 5, 6, 7, 10 } },       // Blues
    };
    const auto& scale = scales[rng.nextInt (juce::numElementsInArray (scales))];
    const int root = rng.nextInt (12);
    w.set ("scaleType", (float) scale.type);
    w.set ("scaleRoot", (float) root);
    const int base = root > 6 ? root - 12 : root;   // keep the root near C2

    auto degree = [&] (int d) { return scale.notes[(size_t) (d % (int) scale.notes.size())]; };
    auto nearestInScale = [&] (int semis)
    {
        for (int off = 0; off < 6; ++off)
            for (int sgn : { 1, -1 })
                if (std::find (scale.notes.begin(), scale.notes.end(), ((semis + sgn * off) % 12 + 12) % 12) != scale.notes.end())
                    return semis + sgn * off;
        return semis;
    };

    // Weighted note choices relative to the root
    auto randomNote = [&]
    {
        const float r = w.range (0.0f, 10.0f);
        if (r < 4.0f) return 0;                        // root
        if (r < 5.8f) return 12;                       // octave
        if (r < 7.4f) return nearestInScale (7);       // fifth
        if (r < 8.4f) return degree (2);               // third
        if (r < 9.2f) return degree ((int) scale.notes.size() - 1) - 12;  // 7th below
        return degree (3);                             // fourth-ish
    };

    // ---- Rhythm: A accent, N normal, G ghost, - rest
    static const char* rhythms[] = {
        "AN-NAGN-", "A-NA-NGN", "AGN-AN-G", "ANN-NANG", "A--NA-NN",
        "A-GNA-GN", "ANGNA-NA", "A-NNG-AN",
    };
    const juce::String rhythm (rhythms[rng.nextInt (juce::numElementsInArray (rhythms))]);

    // Call and response: steps 5-8 echo steps 1-4 with variations
    int notes[8];
    for (int i = 0; i < 4; ++i)
        notes[i] = (i == 0) ? 0 : randomNote();
    for (int i = 4; i < 8; ++i)
        notes[i] = w.chance (0.55f) ? notes[i - 4] : randomNote();
    if (w.chance (0.4f)) notes[4] = 12;   // octave lift on the "response"

    float lastPitch = (float) base;
    bool anyTie = false;
    for (int i = 0; i < 8; ++i)
    {
        float vel = 0.0f;
        switch (rhythm[i])
        {
            case 'A': vel = w.range (0.95f, 1.0f); break;
            case 'N': vel = w.range (0.65f, 0.78f); break;
            case 'G': vel = w.range (0.38f, 0.48f); break;
            default:  vel = 0.0f; break;
        }
        // Rests keep the previous pitch, so glide doesn't swoop into silence
        const float pitch = vel > 0.0f ? (float) (base + notes[i]) : lastPitch;
        lastPitch = pitch;
        w.step ("seqPitch", i, juce::jlimit (-24.0f, 24.0f, pitch));
        w.step ("seqVel", i, vel);
        w.step ("seqPan", i, w.range (-0.08f, 0.08f));

        // Step modes: rests let the note ring, some notes slide in from the one
        // before (TIE, no new attack), ghosts now and then roll (x2) or drop out
        int mode = 0;
        float prob = 1.0f;
        if (vel == 0.0f)
            mode = 1;   // REST
        else if (i > 0 && rhythm[i] == 'N' && rhythm[i - 1] != '-' && w.chance (0.25f))
        {
            mode = 2;   // TIE: slide
            anyTie = true;
        }
        else if (rhythm[i] == 'G')
        {
            if (w.chance (0.3f)) mode = 3;   // x2
            if (w.chance (0.45f)) prob = w.range (0.55f, 0.85f);
        }
        w.step ("seqMode", i, (float) mode);
        w.step ("seqProb", i, prob);
    }

    // ---- Voice: fat, resonant, driven
    w.set ("vco1Freq", 0.0f);
    w.set ("vco2Freq", w.pick ({ 0.12f, -0.1f, 12.0f, -12.0f, 7.0f }));
    w.set ("vco1Wave", w.range (0.45f, 0.8f));
    w.set ("vco2Wave", w.range (0.4f, 0.85f));
    w.set ("vco1Level", w.range (0.7f, 0.9f));
    w.set ("vco2Level", w.range (0.4f, 0.8f));
    w.set ("subLevel", w.range (0.3f, 0.7f));
    w.set ("noiseLevel", w.range (0.0f, 0.03f));
    w.set ("fmAmount", w.chance (0.5f) ? w.range (0.08f, 0.3f) : 0.0f);
    w.set ("hardSync", w.chance (0.2f) ? 1.0f : 0.0f);

    w.set ("vcoDecay", w.range (30.0f, 100.0f));
    w.set ("vco1EgAmt", w.chance (0.5f) ? w.range (0.05f, 0.2f) : 0.0f);   // slight pluck
    w.set ("vco2EgAmt", w.chance (0.5f) ? w.range (0.05f, 0.25f) : 0.0f);

    w.set ("filterCutoff", w.range (110.0f, 480.0f));
    w.set ("filterRes", w.range (0.35f, 0.75f));
    w.set ("filterDecay", w.range (110.0f, 350.0f));
    w.set ("filterEnvAmt", w.range (0.45f, 0.85f));
    w.set ("noiseVcfMod", 0.0f);
    w.set ("drive", w.range (0.4f, 0.85f));

    w.set ("vcaEgMode", w.chance (0.2f) ? 1.0f : 0.0f);
    w.set ("vcaDecay", w.range (170.0f, 450.0f));

    // ---- Bass type
    static const char* bassTypes[] = { "SUB", "ACID", "FM", "PLUCK", "REESE" };
    const int bass = rng.nextInt (5);
    w.set ("resoMix", 0.0f);
    switch (bass)
    {
        case 0:  // SUB: clean and deep
            w.set ("vco1Wave", w.range (0.0f, 0.1f));
            w.set ("vco2Level", w.range (0.0f, 0.15f));
            w.set ("subLevel", w.range (0.6f, 0.85f));
            w.set ("noiseLevel", 0.0f);
            w.set ("fmAmount", 0.0f);
            w.set ("hardSync", 0.0f);
            w.set ("filterCutoff", w.range (140.0f, 260.0f));
            w.set ("filterRes", w.range (0.05f, 0.2f));
            w.set ("filterEnvAmt", w.range (0.1f, 0.3f));
            w.set ("drive", w.range (0.1f, 0.3f));
            break;
        case 1:  // ACID: square, screaming resonance, slides
            w.set ("vco1Wave", w.range (0.6f, 0.7f));
            w.set ("vco2Level", w.range (0.0f, 0.2f));
            w.set ("subLevel", w.range (0.1f, 0.3f));
            w.set ("fmAmount", 0.0f);
            w.set ("filterCutoff", w.range (130.0f, 300.0f));
            w.set ("filterRes", w.range (0.72f, 0.88f));
            w.set ("filterEnvAmt", w.range (0.65f, 0.95f));
            w.set ("filterDecay", w.range (120.0f, 280.0f));
            w.set ("drive", w.range (0.5f, 0.8f));
            break;
        case 2:  // FM: growl
            w.set ("fmAmount", w.range (0.35f, 0.65f));
            w.set ("vco2Freq", (float) w.pick ({ 7, 12, 19 }));
            w.set ("vco2Level", w.range (0.5f, 0.8f));
            w.set ("drive", w.range (0.6f, 0.9f));
            w.set ("filterCutoff", w.range (300.0f, 800.0f));
            w.set ("filterRes", w.range (0.3f, 0.5f));
            break;
        case 3:  // PLUCK: short, a tuned string or wood body
            w.set ("vcaEgMode", 0.0f);
            w.set ("vcaDecay", w.range (80.0f, 180.0f));
            w.set ("vco1EgAmt", w.range (0.1f, 0.2f));
            w.set ("filterCutoff", w.range (400.0f, 900.0f));
            w.set ("resoModel", (float) w.pick ({ 4, 1 }));   // String, Wood
            w.set ("resoMix", w.range (0.35f, 0.55f));
            w.set ("resoTune", 110.0f);
            w.set ("resoTrack", 1.0f);
            w.set ("resoDecay", w.range (0.5f, 1.5f));
            w.set ("resoTone", w.range (0.4f, 0.8f));
            w.set ("resoStructure", w.range (0.3f, 0.7f));
            break;
        default: // REESE: two detuned VCOs, long
            w.set ("vco1Wave", w.range (0.5f, 0.7f));
            w.set ("vco2Wave", w.range (0.5f, 0.7f));
            w.set ("vco2Freq", (w.chance (0.5f) ? 1.0f : -1.0f) * w.range (0.12f, 0.25f));
            w.set ("vco2Level", w.range (0.75f, 0.95f));
            w.set ("fmAmount", 0.0f);
            w.set ("hardSync", 0.0f);
            w.set ("vcaDecay", w.range (350.0f, 700.0f));
            w.set ("vcaEgMode", w.chance (0.4f) ? 1.0f : 0.0f);
            w.set ("filterCutoff", w.range (250.0f, 600.0f));
            break;
    }

    // ---- Accents open the filter more; optional slow filter movement
    w.modSlot (1, srcVelocity, dstCutoff, w.range (0.2f, 0.4f));
    w.modSlot (2, srcVelocity, dstVcfEgAmt, w.range (0.15f, 0.35f));
    if (bass == 2 || bass == 4 || w.chance (0.5f))   // FM and REESE always move
    {
        w.set ("lfoRate", w.pick ({ 0.125f, 0.25f, 0.5f }));   // cycles per beat (synced)
        w.modSlot (3, srcLfo, dstCutoff, w.range (0.06f, 0.16f));
    }
    else
        w.modSlot (3, srcOff, dstOff, 0.0f);
    w.modSlot (4, srcOff, dstOff, 0.0f);

    // ---- Sequencer feel
    w.set ("tempoMult", (float) (w.chance (0.5f) ? mult2x : mult1x));
    w.set ("swing", w.chance (0.4f) ? 0.5f : w.range (0.54f, 0.66f));
    w.set ("pitchGlide", bass == 1 ? w.range (0.3f, 0.5f) : (w.chance (0.45f) ? w.range (0.15f, 0.35f) : 0.0f));
    if (anyTie && w.get ("pitchGlide") < 0.2f)
        w.set ("pitchGlide", w.range (0.25f, 0.4f));   // a TIE slides: needs some glide

    // ---- FX: optional dotted-8th echo
    const bool echo = w.chance (0.4f);
    w.set ("delayTime", 0.0f);
    w.set ("delaySync", echo ? 1.0f : 0.0f);                       // echo follows the tempo
    w.set ("delayDiv", (float) w.pick ({ 6, 6, 8, 4 }));          // 1/8 dotted, 1/4, 1/8 triplet
    w.set ("delayMix", echo ? w.range (0.14f, 0.24f) : 0.0f);
    w.set ("delayFeedback", w.range (0.3f, 0.45f));
    w.set ("delayFilter", w.range (1800.0f, 4000.0f));
    w.set ("reverbMode", 0.0f);
    w.set ("reverbDecay", w.range (0.2f, 0.5f));
    w.set ("reverbFilter", w.range (2500.0f, 6000.0f));
    w.set ("reverbMix", w.range (0.0f, 0.1f));

    rollFreeLanes (w, nullptr, false, 1);
    if (bass == 1)
    {
        // ACID: accents push the cutoff up, with a slide between steps (lane L5)
        w.set (LaneTargets::targetParamId (4), (float) LaneTargets::indexOf ("filterCutoff"));
        w.set (LaneTargets::glideParamId (4), 0.4f);
        w.set (LaneTargets::lenParamId (4), 8.0f);
        for (int s = 0; s < 16; ++s)
            w.set (LaneTargets::stepParamId (4, s), rhythm[s % 8] == 'A' ? w.range (0.12f, 0.22f) : w.range (-0.05f, 0.08f));
    }
    // Wave banks: SUB keeps its clean sine; PLUCK likes ORGAN / VOCAL, ACID and
    // REESE now and then go DIGITAL (0 CLASSIC, 1 VOCAL, 2 DIGITAL, 3 ORGAN, 4 NOISE)
    switch (bass)
    {
        case 0:  w.set ("vco1Bank", 0.0f); break;
        case 3:  w.set ("vco1Bank", w.chance (0.5f) ? (float) w.pick ({ 3, 1 }) : 0.0f); break;
        case 1:
        case 4:  w.set ("vco1Bank", w.chance (0.3f) ? 2.0f : 0.0f); break;
        default: w.set ("vco1Bank", w.chance (0.3f) ? (float) w.pick ({ 1, 2, 3, 4 }) : 0.0f); break;
    }
    w.set ("vco2Bank", bass == 3 ? (w.chance (0.6f) ? (float) w.pick ({ 3, 1 }) : 0.0f)
                                 : (w.chance (0.4f) ? (float) w.pick ({ 1, 2, 3, 4 }) : 0.0f));

    w.set ("resoSync", 0.0f);   // free resonator, as the recipes expect

    // FOLD: sometimes, never on the clean SUB bass
    w.set ("fold", bass != 0 && w.chance (0.2f) ? w.range (0.15f, 0.6f) : 0.0f);

    state.state.setProperty ("bassType", bassTypes[bass], nullptr);
    state.state.setProperty ("presetName", juce::String ("Groove / ") + bassTypes[bass], nullptr);

    // 8 or 16 steps: the second bar repeats the first with two notes changed
    for (auto* prefix : { "seqPitch", "seqVel", "seqPan", "seqMode", "seqProb" })
        copyFirstEight (w, prefix);
    const bool longBar = w.chance (0.5f);
    if (longBar)
        for (int n = 0; n < 2; ++n)
        {
            const int i = 8 + rng.nextInt (8);
            if (state.getRawParameterValue ("seqVel" + juce::String (i + 1))->load() > 0.0f)
                w.step ("seqPitch", i, juce::jlimit (-24.0f, 24.0f, (float) (base + randomNote())));
        }
    w.set ("lenPitch", longBar ? 16.0f : 8.0f);
    w.set ("lenVel", longBar ? 16.0f : 8.0f);
    w.set ("lenPan", 8.0f);
}

//==============================================================================
void Randomizer::randomizeProbability (APVTS& state, juce::Random& rng)
{
    Writer w { state, rng };
    for (int i = 0; i < 16; ++i)
        w.step ("seqProb", i, i > 0 && w.chance (0.25f) ? w.pick ({ 0.5f, 0.6f, 0.7f, 0.75f, 0.85f }) : 1.0f);
}

//==============================================================================
void Randomizer::autoRandomizeFreeLane (APVTS& state, int lane, juce::Random& rng)
{
    if (lane < 0 || lane >= LaneTargets::kNumFreeLanes) return;
    Writer w { state, rng };
    for (int i = 0; i < 16; ++i)
        w.set (LaneTargets::stepParamId (lane, i), w.range (-0.3f, 0.3f));
}
