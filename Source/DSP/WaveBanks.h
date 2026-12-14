#pragma once

#include <JuceHeader.h>

// Wave banks for the VCOs. CLASSIC is the oscillator's own sine > tri > square >
// chaos morph; the other banks are single-cycle frames played from band-limited,
// mip-mapped tables, and the WAVE knob morphs across a bank's frames.
namespace WaveBanks
{
    enum Bank { Classic = 0, Vocal, Digital, Organ, Noise, kNumBanks };
    constexpr int kFrames = 5;

    // Build every table (call off the audio thread, e.g. from a constructor)
    void warmUp();

    // One sample of a non-classic bank: frames morph linearly at
    // position01 * (kFrames - 1); the mip level follows phaseInc (cycles/sample).
    float read (int bank, float position01, double phase01, double phaseInc);

    // Readout for the WAVE knob: "A", "A>E", "REED", "Sine", "Tri>Square" ...
    juce::String positionName (int bank, float position01);
}
