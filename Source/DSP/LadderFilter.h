#pragma once

#include <JuceHeader.h>

// Moog-style 4-pole (24dB/oct) transistor-ladder filter, LP/HP, as on the DFAM.
//
// Zero-delay-feedback (TPT) ladder after Zavalishin, "The Art of VA Filter
// Design" ch. 5: the resonance loop is solved within the same sample, so the
// peak sits exactly at the cutoff and stays in tune right up to Nyquist. The
// input stage saturates (tanh), which bounds the loop: at the top of the
// RESONANCE knob the filter self-oscillates like the hardware.
class LadderFilter
{
public:
    enum class Mode { Lowpass, Highpass };

    LadderFilter();

    void prepare(double sampleRate);
    void reset();

    void setCutoff(float frequencyHz);
    void setResonance(float resonance);  // 0 to 1; self-oscillates near 1
    void setMode(Mode mode);

    float process(float input);

private:
    double sampleRate = 44100.0;
    float cutoff = 1000.0f;
    float resonance = 0.0f;
    Mode filterMode = Mode::Lowpass;

    // TPT integrator states of the four one-pole stages
    float s[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

    // Coefficients
    float G = 0.0f;     // g / (1 + g), g = tan(pi fc / fs)
    float k = 0.0f;     // loop gain: 4 = edge of self-oscillation

    void updateCoefficients();
};
