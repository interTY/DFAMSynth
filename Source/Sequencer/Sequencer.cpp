#include "Sequencer.h"
#include <cmath>

Sequencer::Sequencer()
{
    // Initialize all steps with default values
    stepPitch.fill(0.0f);
    stepVelocity.fill(0.8f);
    stepPan.fill(0.0f);       // center
    stepWave.fill(0.33f);     // triangle
    stepRingMod.fill(0.5f);   // middle frequency
    stepDelayPitch.fill(0.0f); // C2 base pitch for Karplus-Strong
}

void Sequencer::prepare(double newSampleRate)
{
    sampleRate = newSampleRate;
    updateTiming();
    reset();
}

void Sequencer::reset()
{
    currentStep = 0;
    sampleCounter = 0.0;
    pingPongDir = 1;
    lastHostTick = -1;
}

void Sequencer::setTempo(float bpm)
{
    // Wide range so the 1/4x..4x multipliers work at any base tempo
    tempo = std::clamp(bpm, 5.0f, 1200.0f);
    updateTiming();
}

void Sequencer::setStepPitch(int step, float semitones)
{
    if (step >= 0 && step < NUM_STEPS)
        stepPitch[step] = std::clamp(semitones, -24.0f, 24.0f);
}

void Sequencer::setStepVelocity(int step, float velocity)
{
    if (step >= 0 && step < NUM_STEPS)
        stepVelocity[step] = std::clamp(velocity, 0.0f, 1.0f);
}

void Sequencer::setStepPan(int step, float pan)
{
    if (step >= 0 && step < NUM_STEPS)
        stepPan[step] = std::clamp(pan, -1.0f, 1.0f);
}

void Sequencer::setStepWave(int step, float wave)
{
    if (step >= 0 && step < NUM_STEPS)
        stepWave[step] = std::clamp(wave, 0.0f, 1.0f);
}

void Sequencer::setStepRingMod(int step, float amount)
{
    if (step >= 0 && step < NUM_STEPS)
        stepRingMod[step] = std::clamp(amount, 0.0f, 1.0f);
}

void Sequencer::setStepDelayPitch(int step, float semitones)
{
    if (step >= 0 && step < NUM_STEPS)
        stepDelayPitch[step] = std::clamp(semitones, -24.0f, 48.0f);  // matches parameter range
}

void Sequencer::setRunning(bool shouldRun)
{
    if (shouldRun && !running)
    {
        // Starting - reset to beginning and fire step 1 immediately
        reset();
        pendingStartTrigger = true;
    }
    running = shouldRun;
}

void Sequencer::setSwing(float amount)
{
    swing = std::clamp(amount, 0.0f, 1.0f);
}

void Sequencer::setDirection(int dir)
{
    direction = std::clamp(dir, 0, 2);
}

void Sequencer::stepForward()
{
    if (direction == 0)  // Forward
    {
        currentStep = (currentStep + 1) % NUM_STEPS;
    }
    else if (direction == 1)  // Backward
    {
        currentStep = (currentStep - 1 + NUM_STEPS) % NUM_STEPS;
    }
    else  // Pingpong
    {
        currentStep += pingPongDir;
        if (currentStep >= NUM_STEPS - 1)
        {
            currentStep = NUM_STEPS - 1;
            pingPongDir = -1;
        }
        else if (currentStep <= 0)
        {
            currentStep = 0;
            pingPongDir = 1;
        }
    }
}

void Sequencer::advanceStep()
{
    stepForward();
    sampleCounter = 0.0;
}

double Sequencer::onBeatFraction() const
{
    // Fraction of a two-step pair taken by the on-beat step.
    // swing 0.5 = straight (0.5), swing 1.0 = 0.75 (heavy shuffle), swing 0 = 0.25
    return 0.5 + (swing - 0.5) * 0.5;
}

bool Sequencer::process()
{
    if (!running)
        return false;

    if (pendingStartTrigger)
    {
        pendingStartTrigger = false;
        sampleCounter = 0.0;
        return true;  // step 1 sounds as soon as the sequencer starts
    }

    sampleCounter += 1.0;

    // Swing: on-beat steps get longer and off-beat steps shorter, so the
    // off-beat lands late (classic shuffle). Pair length is unchanged.
    const bool isOffBeat = (currentStep % 2) == 1;
    const double onFrac = onBeatFraction();
    const double currentStepLength = samplesPerStep * 2.0 * (isOffBeat ? (1.0 - onFrac) : onFrac);

    if (sampleCounter >= currentStepLength)
    {
        sampleCounter -= currentStepLength;
        stepForward();
        return true;
    }

    return false;
}

bool Sequencer::processHost(double stepPosition)
{
    if (!running)
        return false;

    // Convert the host's position (in steps) into a swung tick index
    const double pairPos = stepPosition * 0.5;
    const double pairIndex = std::floor(pairPos);
    const double frac = pairPos - pairIndex;
    const long long tick = static_cast<long long>(pairIndex) * 2 + (frac >= onBeatFraction() ? 1 : 0);

    if (tick == lastHostTick)
        return false;

    const bool firstTick = (lastHostTick < 0);
    lastHostTick = tick;
    pendingStartTrigger = false;

    if (direction == 0)
    {
        // Forward: lock the step to the host bar position
        currentStep = static_cast<int>(((tick % NUM_STEPS) + NUM_STEPS) % NUM_STEPS);
    }
    else if (!firstTick)
    {
        stepForward();
    }
    return true;
}

float Sequencer::getCurrentPitchMultiplier() const
{
    // Convert semitones to frequency multiplier
    // multiplier = 2^(semitones/12)
    float semitones = stepPitch[currentStep];
    return std::pow(2.0f, semitones / 12.0f);
}

float Sequencer::getCurrentVelocity() const
{
    return stepVelocity[currentStep];
}

float Sequencer::getCurrentPan() const
{
    return stepPan[currentStep];
}

float Sequencer::getCurrentWave() const
{
    return stepWave[currentStep];
}

float Sequencer::getCurrentRingMod() const
{
    return stepRingMod[currentStep];
}

float Sequencer::getCurrentDelayPitch() const
{
    return stepDelayPitch[currentStep];
}

void Sequencer::updateTiming()
{
    // Calculate samples per step
    // At 120 BPM with 16th notes: 120 beats/min = 2 beats/sec = 8 16th notes/sec
    // For DFAM-style: we'll use 8th notes (2 steps per beat)
    float beatsPerSecond = tempo / 60.0f;
    float stepsPerSecond = beatsPerSecond * 2.0f;  // 2 steps per beat (8th notes)
    samplesPerStep = sampleRate / stepsPerSecond;
}
