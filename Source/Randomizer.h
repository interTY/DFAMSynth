#pragma once

#include <JuceHeader.h>

// Whole-patch randomizers. Unlike the per-lane RND buttons they write every
// relevant parameter (voice, envelopes, filter, FX, mod matrix, sequencer)
// from musical templates, so the result is a usable starting point.
namespace Randomizer
{
    // A drum pattern on the single voice: kicks on low steps, snares and hats on
    // high steps (the mod matrix turns step pitch into noise, shorter decay and
    // brighter filter), short envelopes, punchy pitch sweeps.
    void randomizeBeat (juce::AudioProcessorValueTreeState& state, juce::Random& rng);

    // A rhythmic bassline: scale-quantized root/fifth/octave movement with
    // accents, ghost notes and rests, resonant filter envelope, drive, glide.
    void randomizeGroove (juce::AudioProcessorValueTreeState& state, juce::Random& rng);
}
