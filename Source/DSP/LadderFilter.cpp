#include "LadderFilter.h"
#include <cmath>
#include <algorithm>

namespace
{
    // Loop gain at RESONANCE = 1. 4.0 is the linear self-oscillation point;
    // a little above it the saturating input stage sets a stable sine level.
    constexpr float maxLoopGain = 4.3f;
}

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
    for (auto& st : s)
        st = 0.0f;
}

void LadderFilter::setCutoff(float frequencyHz)
{
    const float maxHz = static_cast<float>(sampleRate * 0.45);
    const float hz = std::clamp(frequencyHz, 20.0f, maxHz);
    if (hz != cutoff)
    {
        cutoff = hz;
        updateCoefficients();
    }
}

void LadderFilter::setResonance(float newResonance)
{
    resonance = std::clamp(newResonance, 0.0f, 1.0f);
    // Gentle taper: most of the knob is "more bite", the last bit rings and
    // then sings, as on the hardware.
    k = maxLoopGain * resonance * (0.6f + 0.4f * resonance);
}

void LadderFilter::setMode(Mode mode)
{
    filterMode = mode;
}

float LadderFilter::process(float input)
{
    // Each TPT one-pole stage: y = G*x + B*s with B = 1 - G.
    // Cascaded: y4 = G^4 * u + S, where S collects the state contributions.
    const float B = 1.0f - G;
    const float G2 = G * G;
    const float G4 = G2 * G2;
    const float S = B * (G * G2 * s[0] + G2 * s[1] + G * s[2] + s[3]);

    // Solve u = x - k * y4 instantly, then saturate the ladder's input
    // (the differential pair at the bottom of the ladder).
    const float uLinear = (input - k * S) / (1.0f + k * G4);
    const float u = std::tanh(uLinear);

    // Run the four stages (trapezoidal integrators), keeping each tap.
    float y[4];
    float x = u;
    for (int i = 0; i < 4; ++i)
    {
        const float v = (x - s[i]) * G;
        y[i] = v + s[i];
        s[i] = y[i] + v;
        x = y[i];
    }

    if (filterMode == Mode::Highpass)
    {
        // 24 dB/oct highpass from the taps: (1 - LP)^4 expanded. Uses the
        // same feedback-corrected u, so the resonant peak is shared with LP.
        return u - 4.0f * y[0] + 6.0f * y[1] - 4.0f * y[2] + y[3];
    }

    // Partly compensate the ladder's passband loss at high resonance
    // (Moog 'bass suck'), so resonance adds bite instead of thinning out.
    return y[3] * (1.0f + k * 0.5f);
}

void LadderFilter::updateCoefficients()
{
    const float g = std::tan(juce::MathConstants<float>::pi
                             * cutoff / static_cast<float>(sampleRate));
    G = g / (1.0f + g);
}
