#pragma once

#include <JuceHeader.h>

// Morphing oscillator: sine (0) -> triangle (0.33) -> square (0.66) -> chaos (1.0)
//
// Band-limited with polyBLEP (steps) and polyBLAMP (corners): square edges,
// triangle corners and hard-sync resets are all
// corrected at their exact sub-sample position, so high notes, pitch sweeps
// and sync no longer alias. The chaos wave plays from mip-mapped
// band-limited wavetables.
class Oscillator
{
public:
    Oscillator();

    void prepare(double sampleRate);
    void setFrequency(float frequency);

    // Continuous waveform: 0=sine, 0.33=triangle, 0.66=square, 1.0=chaos
    // (in the CLASSIC bank; other banks morph across their own frames)
    void setWaveformPosition(float position);

    // Wave bank (WaveBanks::Bank). A change crossfades over 10 ms (no click);
    // a change during a crossfade waits until it is done.
    void setBank(int bank);

    // Render one sample with pitch modulation (semitones).
    // syncTau: if >= 0, the oscillator is hard-synced (phase reset) at that
    // fraction of this sample interval (from the master's getLastWrapTau()).
    // fmIncrement: linear through-zero FM, added to the phase increment
    // (cycles per sample; may push the oscillator to run backwards).
    float processWithPitchMod(float pitchModSemitones, float syncTau = -1.0f, double fmIncrement = 0.0);

    // Phase increment (cycles/sample) used for the last sample
    double getCurrentIncrement() const { return currentInc; }

    // Fraction (0..1) of the last sample interval at which the phase wrapped,
    // or -1 if it didn't wrap. Feed this to a slave's processWithPitchMod.
    float getLastWrapTau() const { return lastWrapTau; }

    double getPhase() const { return phase; }

    // The raw (naive) chaos shape; used to build the band-limited tables
    static float chaosShape(double p);

private:
    double sampleRate = 44100.0;
    float frequency = 100.0f;
    double phase = 0.0;
    double phaseIncrement = 0.0;
    float waveformPosition = 0.0f;
    float lastWrapTau = -1.0f;
    float carry = 0.0f;          // band-limiting residual owed to the next sample
    double currentInc = 0.001;   // phase increment of the current sample

    // Morph weights for the current waveform position
    float wSine = 1.0f, wTri = 0.0f, wSquare = 0.0f, wChaos = 0.0f;

    // Wave bank and the crossfade from the previous one
    int bank = 0, prevBank = 0, requestedBank = 0;
    float fade = 1.0f, fadeStep = 1.0f;   // fade: share of the current bank (1 = done)
    float classicGain = 1.0f;              // share of the CLASSIC shapes this sample

    void updatePhaseIncrement();
    void startPendingBankFade();
    void updateWeights();
    float shapeAt(double p) const;  // naive morphed waveform at phase p
    static float sine(double p);
    static float triangle(double p);
    static float square(double p);
    float chaos(double p) const;   // band-limited (wavetable) chaos

    // Add the residual of a step (h) and/or slope change (m, per sample)
    // happening at fraction tau of the current sample interval.
    void addDiscontinuity(float& out, float tau, float h, float m);
    // Natural discontinuities while the phase runs from p over dp, starting at tau0
    void naturalEvents(float& out, double p, double dp, float tau0, double inc);
};
