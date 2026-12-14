#include "LadderFilter.h"
#include <cmath>
#include <algorithm>

LadderFilter::LadderFilter()
{
}

void LadderFilter::prepare(double newSampleRate)
{
    sampleRate = newSampleRate;
    reset();
    updateCoefficients();
}

void LadderFilter::reset()
{
    for (int i = 0; i < 4; ++i)
    {
        stage[i] = 0.0f;
        stageOut[i] = 0.0f;
    }
    lastInput = 0.0f;
}

void LadderFilter::setCutoff(float frequencyHz)
{
    cutoff = std::clamp(frequencyHz, 20.0f, static_cast<float>(sampleRate * 0.45));
    updateCoefficients();
}

void LadderFilter::setResonance(float newResonance)
{
    resonance = std::clamp(newResonance, 0.0f, 1.0f);
    updateCoefficients();
}

void LadderFilter::setMode(Mode mode)
{
    filterMode = mode;
}

float LadderFilter::process(float input)
{
    // Feedback with resonance
    float feedback = stage[3] * k;

    // Input with feedback subtracted (inverted feedback for ladder topology)
    float u = input - feedback;

    // Soft clip the input to prevent runaway with high resonance
    u = std::tanh(u);

    // Four cascaded one-pole lowpass filters
    // Using TPT (topology-preserving transform) style integration
    for (int i = 0; i < 4; ++i)
    {
        float v = (u - stage[i]) * g;
        float y = v + stage[i];
        stage[i] = y + v;
        stageOut[i] = y;
        u = y;
    }

    float lpOutput = stage[3];

    if (filterMode == Mode::Highpass)
    {
        // True 24dB/oct highpass from the ladder's stage taps:
        // HP4 = x - 4*y1 + 6*y2 - 4*y3 + y4  (binomial expansion of (1 - LP)^4)
        // The old "input - lowpass" was only a gentle, resonance-smeared shelf.
        const float x = std::tanh(input - feedback);
        return x - 4.0f * stageOut[0] + 6.0f * stageOut[1] - 4.0f * stageOut[2] + stageOut[3];
    }

    // Compensate the ladder's passband loss at high resonance (classic Moog
    // 'bass suck'), so resonance adds bite instead of thinning the sound
    return lpOutput * (1.0f + k * 0.5f);
}

void LadderFilter::updateCoefficients()
{
    // TPT coefficient for one-pole filter
    // g = tan(pi * fc / fs)
    float fc = cutoff / static_cast<float>(sampleRate);
    fc = std::min(fc, 0.45f);  // Limit to below Nyquist
    g = std::tan(juce::MathConstants<float>::pi * fc);
    g = g / (1.0f + g);  // Normalize for TPT integration

    // Resonance coefficient (capped at 3.6 to prevent self-oscillation squeaking)
    k = resonance * 3.6f;
}
