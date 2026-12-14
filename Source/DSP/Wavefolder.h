#pragma once

#include <JuceHeader.h>
#include <array>
#include <vector>

// West-Coast style sine wavefolder, run on the mixed oscillators before the filter.
//
// The input is normalised to its own peak level (instant attack, slow release),
// folded, then scaled back, so the fold depth and the loudness do not depend on
// how loud the mixer is. The fold runs 4x oversampled with first-order ADAA
// (antiderivative anti-aliasing), so even high notes fold cleanly.
// Amount 0 is an exact bypass; turning it on crossfades from the dry signal.
class Wavefolder
{
public:
    void prepare (double sampleRate);
    void reset();                      // forget history, jump to the target amount
    void setAmount (float amount01);   // 0..1, smoothed (~10 ms)
    float process (float x);

    // Static fold curve on a normalised input (peak ~1)
    static float shape (float u, float amount);

private:
    static double antiderivative (double u, float amount);
    float foldOne (float u);           // one oversampled ADAA step

    static constexpr int factor = 4;
    static constexpr int taps = 192;   // FIR length at the oversampled rate (multiple of factor)

    double sampleRate = 48000.0;
    float target = 0.0f, amount = 0.0f, smooth = 0.0f;
    float env = 0.0f, release = 0.0f;
    float prevU = 0.0f;

    std::array<float, taps> fir {};                // lowpass, gain 1 at DC (oversampled rate)
    std::array<float, taps / factor> upHist {};    // last input samples (base rate)
    std::array<float, taps> downHist {};           // last folded samples (oversampled rate)
    int upPos = 0, downPos = 0;
};
