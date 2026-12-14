#include "Randomizer.h"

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
            for (auto* key : { "pitch", "vel", "pan", "wave", "ring", "dly" })
                state.state.setProperty (juce::String ("autoRnd_") + key, 0, nullptr);
            state.state.setProperty ("presetName", name, nullptr);

            set ("seqPitchMod", 0.0f);   // sequencer pitch -> both VCOs
            set ("seqDirection", 0.0f);
            set ("drone", 0.0f);
            set ("filterMode", chance (0.92f) ? 0.0f : 1.0f);
            set ("ringModMix", 0.0f);
            set ("ringModFreq", range (200.0f, 1200.0f));
            set ("lfoSync", 1.0f);
            set ("lfoWave", 0.0f);
        }
    };
}

//==============================================================================
void Randomizer::randomizeBeat (APVTS& state, juce::Random& rng)
{
    Writer w { state, rng };
    w.common ("Random Beat");

    // ---- Pattern (8 x 8th notes = one bar): K kick, S snare, H hat, G ghost/tom, - rest
    static const char* patterns[] = {
        "KHSHKHSH", "KHSHKKSH", "KHSKHKSH", "K-SHKHSS", "KHSGKKSH",
        "KKSH-KSH", "KHHSHKSG", "KSKSKSKS", "KH-SKHSH", "K-HSK-SH",
        "KGSHKGSH", "KHSHK-SK",
    };
    juce::String pattern (patterns[rng.nextInt (juce::numElementsInArray (patterns))]);

    // Light variation on the off-beats
    for (int i = 1; i < 8; i += 2)
        if (pattern[i] == 'H' && w.chance (0.2f))
            pattern = pattern.replaceSection (i, 1, w.chance (0.5f) ? "G" : "-");

    // One pitch per drum, so repeats sound like the same instrument
    const float kickPitch  = (float) w.pick ({ -5, -4, -3, -2, 0 });
    const float ghostPitch = (float) w.pick ({ 5, 7, 9, 10 });
    const float snarePitch = (float) w.pick ({ 12, 14, 15, 17 });
    const float hatPitch   = (float) w.pick ({ 22, 23, 24 });

    bool hatAlt = false;
    for (int i = 0; i < 8; ++i)
    {
        float pitch = 0.0f, vel = 0.0f, pan = 0.0f, wave = 0.5f;
        switch (pattern[i])
        {
            case 'K': pitch = kickPitch;  vel = w.range (0.93f, 1.0f); wave = w.range (0.3f, 0.45f); break;
            case 'S': pitch = snarePitch; vel = w.range (0.78f, 0.9f); wave = w.range (0.55f, 0.7f); break;
            case 'H': pitch = hatPitch;   vel = hatAlt ? w.range (0.3f, 0.38f) : w.range (0.42f, 0.52f);
                      pan = hatAlt ? 0.22f : -0.22f; wave = w.range (0.75f, 0.95f); hatAlt = ! hatAlt; break;
            case 'G': pitch = ghostPitch; vel = w.range (0.28f, 0.38f); pan = w.range (-0.15f, 0.15f); wave = 0.5f; break;
            default:  pitch = hatPitch;   vel = 0.0f; break;  // rest (silent trigger)
        }
        w.step ("seqPitch", i, pitch);
        w.step ("seqVel", i, vel);
        w.step ("seqPan", i, pan);
        w.step ("seqWave_", i, wave);
        w.step ("seqRingMod_", i, 0.5f);
        w.step ("seqDelayPitch_", i, 0.0f);
    }

    // ---- Voice: punchy, short
    w.set ("vco1Freq", 0.0f);
    w.set ("vco2Freq", (float) w.pick ({ 7, 12, 19, 24, 5 }) + w.range (-0.15f, 0.15f));
    w.set ("vco1Wave", w.range (0.0f, 0.25f));
    w.set ("vco2Wave", w.range (0.3f, 0.75f));
    w.set ("vco1Level", w.range (0.8f, 1.0f));
    w.set ("vco2Level", w.range (0.25f, 0.55f));
    w.set ("subLevel", w.range (0.2f, 0.5f));
    w.set ("noiseLevel", w.range (0.0f, 0.1f));
    w.set ("fmAmount", w.chance (0.7f) ? w.range (0.1f, 0.4f) : 0.0f);
    w.set ("hardSync", w.chance (0.15f) ? 1.0f : 0.0f);

    w.set ("vcoDecay", w.range (18.0f, 60.0f));
    w.set ("vco1EgAmt", w.range (0.6f, 0.85f));     // squared curve: ~17..35 st sweep
    w.set ("vco2EgAmt", w.range (0.35f, 0.75f));

    w.set ("filterCutoff", w.range (450.0f, 1400.0f));
    w.set ("filterRes", w.range (0.1f, 0.45f));
    w.set ("filterDecay", w.range (30.0f, 120.0f));
    w.set ("filterEnvAmt", w.range (0.35f, 0.7f));
    w.set ("noiseVcfMod", w.range (0.1f, 0.35f));
    w.set ("drive", w.range (0.35f, 0.75f));

    w.set ("vcaEgMode", 0.0f);
    w.set ("vcaDecay", w.range (110.0f, 280.0f));

    // ---- Step pitch shapes the drum: high = noisy, short, bright
    w.modSlot (1, srcSeqPitch, dstNoiseLvl, w.range (0.7f, 0.95f));
    w.modSlot (2, srcSeqPitch, dstVcaDecay, w.range (-0.5f, -0.3f));   // hats shortest, snares mid
    w.modSlot (3, srcSeqPitch, dstCutoff, w.range (0.5f, 0.72f));      // hats up to ~3.5 oct brighter
    w.modSlot (4, srcSeqPitch, dstVco1Lvl, w.range (-1.0f, -0.75f));   // less tonal body up high

    // ---- Sequencer feel
    w.set ("tempoMult", (float) mult1x);
    w.set ("swing", w.chance (0.5f) ? 0.5f : w.range (0.53f, 0.62f));
    w.set ("glide", 0.0f);
    w.set ("scaleType", 0.0f);

    // ---- FX: dry and tight
    w.set ("delayMix", w.chance (0.3f) ? w.range (0.05f, 0.15f) : 0.0f);
    w.set ("delayTime", 0.0f);
    w.set ("delayFeedback", w.range (0.15f, 0.35f));
    w.set ("delayFilter", w.range (2500.0f, 6000.0f));
    w.set ("reverbDecay", w.range (0.15f, 0.4f));
    w.set ("reverbFilter", w.range (3000.0f, 7000.0f));
    w.set ("reverbMix", w.range (0.04f, 0.14f));
}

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
        w.step ("seqWave_", i, w.range (0.4f, 0.62f));
        w.step ("seqRingMod_", i, 0.5f);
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

    // ---- Accents open the filter more; optional slow filter movement
    w.modSlot (1, srcVelocity, dstCutoff, w.range (0.2f, 0.4f));
    w.modSlot (2, srcVelocity, dstVcfEgAmt, w.range (0.15f, 0.35f));
    if (w.chance (0.5f))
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
    w.set ("glide", w.chance (0.45f) ? w.range (0.15f, 0.35f) : 0.0f);

    // ---- FX: optional dotted-8th echo
    const bool echo = w.chance (0.4f);
    float tempo = 120.0f;
    if (auto* t = state.getRawParameterValue ("tempo"))
        tempo = t->load();
    w.set ("delayTime", echo ? juce::jlimit (0.0f, 2.0f, 60.0f / tempo * 0.75f) : 0.0f);
    w.set ("delayMix", echo ? w.range (0.14f, 0.24f) : 0.0f);
    w.set ("delayFeedback", w.range (0.3f, 0.45f));
    w.set ("delayFilter", w.range (1800.0f, 4000.0f));
    for (int i = 0; i < 8; ++i)
        w.step ("seqDelayPitch_", i, echo ? 48.0f : 0.0f);   // +48 st = ~1 ms comb, i.e. a clean echo
    w.set ("reverbDecay", w.range (0.2f, 0.5f));
    w.set ("reverbFilter", w.range (2500.0f, 6000.0f));
    w.set ("reverbMix", w.range (0.0f, 0.1f));
}
