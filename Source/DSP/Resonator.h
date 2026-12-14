#pragma once

#include <array>
#include <vector>

// Resonator stage: the DFAM hits excite a resonant body.
// Metal / Wood / Glass / Gong are modal banks (two-pole resonators per mode);
// String / Tube are Karplus-Strong combs. Mono, wet output only.
// No allocation after prepare(); coefficient updates run at control rate.
class Resonator
{
public:
    enum class Model { Metal, Wood, Glass, Gong, String, Tube };
    static constexpr int kMaxModes = 24;

    void prepare (double sampleRate);
    void reset();

    void setModel (Model m);           // change resets state with a ~5 ms fade
    void setFrequency (float hz);      // fundamental, clamped to [20, 0.45*fs]
    void setDecay (float seconds);     // T60 of the fundamental, 0.05..8
    void setTone (float t);            // 0..1, damping of upper modes (0 dark, 1 bright)
    void setStructure (float s);       // 0..1; 0.5 = model's natural ratios

    float process (float in);          // wet only, mono

private:
    // Coupled-form (rotation) resonator: state (c, s) is rotated by w and
    // scaled by r < 1 each sample. A rotation is energy-preserving, so the
    // mode stays stable however fast its frequency is modulated.
    struct Mode
    {
        float b0 = 0, rc = 0, rs = 0;  // input gain, r*cos(w), r*sin(w)
        float c = 0, s = 0;
        float gain = 0;
    };

    double fs = 48000.0;
    Model model = Model::Metal;
    float freq = 220.0f, decay = 1.5f, tone = 0.6f, structure = 0.5f;
    bool dirty = true;
    int controlCounter = 0;

    std::array<Mode, kMaxModes> modes {};
    int numModes = 0;
    float outNorm = 1.0f;
    std::array<float, kMaxModes> gongRatios {};

    // String / Tube: Karplus-Strong comb with fractional delay, one-pole
    // damping (Tone) and a first-order allpass for dispersion (Structure)
    std::vector<float> line;           // sized in prepare() for 20 Hz
    int writePos = 0;
    float readDelay = 2.0f;            // samples, fractional
    float loopGain = 0.0f;             // signed: negative for Tube
    float inGain = 0.0f;
    float dampA = 1.0f, dampState = 0.0f;
    float apC = 0.0f, apX1 = 0.0f, apY1 = 0.0f;
    float dcR = 0.999f, dcX1 = 0.0f, dcY1 = 0.0f;   // DC blocker in the loop (String's DC mode)
    float combNorm = 1.0f;

    // Model switch: fade out, reset, fade in (~5 ms each way)
    Model pendingModel = Model::Metal;
    bool switching = false;
    float fade = 1.0f, fadeStep = 0.0f;

    bool isComb() const { return model == Model::String || model == Model::Tube; }
    float processModal (float in);
    float processComb (float in);
    void clearState();
    void updateCoefficients();
    void updateModal();
    void updateComb();
};
