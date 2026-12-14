#pragma once

#include <JuceHeader.h>
#include <array>

// West-Coast style sine wavefolder, run on the mixed oscillators before the filter.
//
// The input is normalised to its own peak level (instant attack, slow release),
// folded, then scaled back, so the fold depth and the loudness do not depend on
// how loud the mixer is. The fold runs 4x oversampled with first-order ADAA
// (antiderivative anti-aliasing), so even high notes fold cleanly.
//
// The oversampling filters delay the folded path by exactly `latency` samples;
// the level is delayed to match. Amount 0 is an exact, undelayed bypass, and
// leaving or entering it crossfades over 10 ms (after the path has filled), so
// the fold switches on and off without clicks or dropouts.
class Wavefolder
{
public:
    static constexpr int latency = 48;   // base-rate samples of the folded path

    void prepare (double sampleRate);
    void reset();                      // forget history, jump to the target amount
    void setAmount (float amount01);   // 0..1, smoothed (~10 ms)
    float process (float x);

    // Static fold curve on a normalised input (peak ~1)
    static float shape (float u, float amount);

private:
    static double antiderivative (double u, float amount);
    float foldOne (float u);           // one oversampled ADAA step
    void clearHistory();

    static constexpr int factor = 4;
    static constexpr int firLen = 193;                          // odd: 96 samples delay each way
    static constexpr int taps = 196;                            // padded to a multiple of factor
    static constexpr int upTaps = taps / factor;
    static_assert ((firLen - 1) / 2 * 2 == latency * factor, "folded path latency must be whole samples");

    double sampleRate = 48000.0;
    float target = 0.0f, amount = 0.0f, smooth = 0.0f;
    float env = 0.0f, release = 0.0f;
    float prevU = 0.0f;
    double prevG = 0.0;                // antiderivative at prevU (for the current amount)
    float prevGAmount = -1.0f;

    bool active = false;               // folded path running
    int primed = 0;                    // samples since the path started
    float mix = 0.0f, mixStep = 1.0f;  // 0 = dry (undelayed), 1 = folded path

    std::array<float, taps> fir {};                // lowpass, gain 1 at DC (oversampled rate)
    std::array<float, upTaps> upHist {};           // last normalised inputs (base rate)
    std::array<float, taps> downHist {};           // last folded samples (oversampled rate)
    std::array<float, latency> levelHist {};       // level, delayed to match the folded path
    int upPos = 0, downPos = 0, levelPos = 0;
};
