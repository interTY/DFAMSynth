#include "Sequencer.h"
#include <cmath>

Sequencer::Sequencer()
{
    // Initialize all steps with default values
    stepPitch.fill(0.0f);
    stepVelocity.fill(0.8f);
    stepPan.fill(0.0f);       // center
    stepMode.fill(Play);
    stepProb.fill(1.0f);
}

void Sequencer::prepare(double newSampleRate)
{
    sampleRate = newSampleRate;
    updateTiming();
    reset();
}

void Sequencer::reset()
{
    tick = 0;
    sampleCounter = 0.0;
    lastHostTick = -1;
    pitchTick = velTick = panTick = 0;
    ratchetHits = ratchetDone = 0;
    hit = holding = false;
}

void Sequencer::setStepMode(int step, int mode)
{
    if (step >= 0 && step < MAX_STEPS)
        stepMode[static_cast<size_t>(step)] = std::clamp(mode, static_cast<int>(Play), static_cast<int>(Ratchet4));
}

void Sequencer::setStepProbability(int step, float probability)
{
    if (step >= 0 && step < MAX_STEPS)
        stepProb[static_cast<size_t>(step)] = std::clamp(probability, 0.0f, 1.0f);
}

bool Sequencer::nextIsTie() const
{
    return stepMode[static_cast<size_t>(lanePosition(tick + 1, laneLength[0], direction))] == Tie;
}

void Sequencer::beginStep()
{
    ratchetHits = ratchetDone = 0;
    holding = false;
    const int mode = stepMode[static_cast<size_t>(lanePosition(tick, laneLength[0], direction))];
    if (mode == Rest)
        return;
    const float p = stepProb[static_cast<size_t>(lanePosition(tick, laneLength[3], direction))];
    if (p < 1.0f && rng.nextFloat() >= p)
        return;   // failed its chance: a rest, ratchets included
    pitchTick = panTick = tick;
    // a note held into a TIE, and the tied step itself: the VCA holds until the
    // first step after the tie starts
    holding = mode == Tie || nextIsTie();
    if (mode == Tie)
        return;
    velTick = tick;
    ratchetHits = mode == Play ? 1 : mode - Ratchet2 + 2;
    ratchetDone = 1;
    hit = true;
}

void Sequencer::ratchetAt(double fractionOfStep)
{
    if (ratchetDone < ratchetHits && fractionOfStep * ratchetHits >= ratchetDone)
    {
        ++ratchetDone;
        hit = true;
    }
}

void Sequencer::setTempo(float bpm)
{
    // Wide range so the 1/4x..4x multipliers work at any base tempo
    tempo = std::clamp(bpm, 5.0f, 1200.0f);
    updateTiming();
}

void Sequencer::setStepPitch(int step, float semitones)
{
    if (step >= 0 && step < MAX_STEPS)
        stepPitch[step] = std::clamp(semitones, -24.0f, 24.0f);
}

void Sequencer::setStepVelocity(int step, float velocity)
{
    if (step >= 0 && step < MAX_STEPS)
        stepVelocity[step] = std::clamp(velocity, 0.0f, 1.0f);
}

void Sequencer::setStepPan(int step, float pan)
{
    if (step >= 0 && step < MAX_STEPS)
        stepPan[step] = std::clamp(pan, -1.0f, 1.0f);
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

int Sequencer::lanePosition(long long t, int length, int dir)
{
    if (length < 1) length = 1;
    if (length > MAX_STEPS) length = MAX_STEPS;
    if (t < 0) t = 0;
    if (length == 1) return 0;
    const long long L = length;
    if (dir == 1)  // backward: step 1, then L, L-1, ...
        return static_cast<int>((L - t % L) % L);
    if (dir == 2)  // ping-pong: 0..L-1..1, period 2(L-1)
    {
        const long long period = 2 * (L - 1);
        const long long m = t % period;
        return static_cast<int>(m < L ? m : period - m);
    }
    return static_cast<int>(t % L);
}

void Sequencer::setLaneLength(int fixedLane, int length)
{
    if (fixedLane >= 0 && fixedLane < 4)
        laneLength[static_cast<size_t>(fixedLane)] = std::clamp(length, 1, MAX_STEPS);
}

void Sequencer::stepForward()
{
    ++tick;
}

void Sequencer::advanceStep()
{
    // manual: always sounds (the caller triggers), whatever the mode
    stepForward();
    sampleCounter = 0.0;
    pitchTick = velTick = panTick = tick;
    ratchetHits = ratchetDone = 0;
    holding = false;
}

double Sequencer::onBeatFraction() const
{
    // Fraction of a two-step pair taken by the on-beat step.
    // swing 0.5 = straight (0.5), swing 1.0 = 0.75 (heavy shuffle), swing 0 = 0.25
    return 0.5 + (swing - 0.5) * 0.5;
}

bool Sequencer::process()
{
    hit = false;
    if (!running)
        return false;

    if (pendingStartTrigger)
    {
        pendingStartTrigger = false;
        sampleCounter = 0.0;
        beginStep();
        return true;  // step 1 sounds as soon as the sequencer starts
    }

    sampleCounter += 1.0;

    // Swing: on-beat steps get longer and off-beat steps shorter, so the
    // off-beat lands late (classic shuffle). Pair length is unchanged.
    const bool isOffBeat = (tick % 2) == 1;
    const double onFrac = onBeatFraction();
    const double currentStepLength = samplesPerStep * 2.0 * (isOffBeat ? (1.0 - onFrac) : onFrac);

    if (sampleCounter >= currentStepLength)
    {
        sampleCounter -= currentStepLength;
        stepForward();
        beginStep();
        return true;
    }

    ratchetAt(sampleCounter / currentStepLength);
    return false;
}

bool Sequencer::processHost(double stepPosition)
{
    hit = false;
    if (!running)
        return false;

    // Convert the host's position (in steps) into a swung tick index
    const double pairPos = stepPosition * 0.5;
    const double pairIndex = std::floor(pairPos);
    const double frac = pairPos - pairIndex;
    const long long hostTick = static_cast<long long>(pairIndex) * 2 + (frac >= onBeatFraction() ? 1 : 0);

    if (hostTick == lastHostTick)
    {
        // ratchets: how far into the (swung) step the host is
        const double onFrac = onBeatFraction();
        const bool off = (hostTick % 2) != 0;
        const double start = off ? onFrac : 0.0, len = off ? 1.0 - onFrac : onFrac;
        ratchetAt((frac - start) / len);
        return false;
    }

    lastHostTick = hostTick;
    pendingStartTrigger = false;
    // Every lane is locked to the host's song position, in every direction
    tick = hostTick < 0 ? 0 : hostTick;
    beginStep();
    return true;
}

float Sequencer::getCurrentPitchMultiplier() const
{
    // Convert semitones to frequency multiplier
    // multiplier = 2^(semitones/12)
    float semitones = stepPitch[static_cast<size_t>(lanePosition(pitchTick, laneLength[0], direction))];
    return std::pow(2.0f, semitones / 12.0f);
}

float Sequencer::getCurrentVelocity() const
{
    return stepVelocity[static_cast<size_t>(lanePosition(velTick, laneLength[1], direction))];
}

float Sequencer::getCurrentPan() const
{
    return stepPan[static_cast<size_t>(lanePosition(panTick, laneLength[2], direction))];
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
