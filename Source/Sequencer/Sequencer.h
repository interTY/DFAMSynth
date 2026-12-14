#pragma once

#include <JuceHeader.h>
#include <array>
#include <functional>

class Sequencer
{
public:
    static constexpr int NUM_STEPS = 8;    // default lane length
    static constexpr int MAX_STEPS = 16;

    // Position (0-based) of a lane of the given length after `tick` clock steps
    // since start. direction: 0 forward, 1 backward (1, L, L-1 ...), 2 ping-pong.
    static int lanePosition(long long tick, int length, int direction);

    Sequencer();

    void prepare(double sampleRate);
    void reset();

    // Set tempo in BPM
    void setTempo(float bpm);

    // Set pitch offset for a step (in semitones, -24 to +24)
    void setStepPitch(int step, float semitones);

    // Set velocity for a step (0 to 1)
    void setStepVelocity(int step, float velocity);

    // Set pan for a step (-1 to +1, where -1=left, 0=center, +1=right)
    void setStepPan(int step, float pan);

    // Start/stop the sequencer
    void setRunning(bool shouldRun);
    bool isRunning() const { return running; }

    // Set swing amount (0-1, where 0.5 = no swing)
    void setSwing(float amount);

    // Set direction: 0=forward, 1=backward, 2=pingpong
    void setDirection(int dir);

    // Position of the PITCH lane (0..15)
    int getCurrentStep() const { return lanePosition(tick, laneLength[0], direction); }
    // Clock steps since start (or the host's step index when host-locked)
    long long getTick() const { return tick; }
    int getDirection() const { return direction; }
    // Length (1..16) of a fixed lane: 0 pitch, 1 velocity, 2 pan
    void setLaneLength(int fixedLane, int length);

    // Manually advance to next step
    void advanceStep();

    // Process one sample (free-running). Returns true if a new step was triggered this sample.
    bool process();

    // Process one sample locked to the host. stepPosition = host PPQ * steps-per-beat.
    // Returns true if a new step was triggered this sample.
    bool processHost(double stepPosition);

    // Get the current step's pitch multiplier (for oscillator frequency)
    float getCurrentPitchMultiplier() const;

    // Get the current step's velocity
    float getCurrentVelocity() const;

    // Get the current step's pan (-1 to +1)
    float getCurrentPan() const;

    // Nominal length of one step in samples (without swing)
    double getSamplesPerStep() const { return samplesPerStep; }

private:
    double sampleRate = 44100.0;
    float tempo = 120.0f;          // BPM
    double samplesPerStep = 0.0;
    double sampleCounter = 0.0;
    long long tick = 0;
    std::array<int, 3> laneLength { NUM_STEPS, NUM_STEPS, NUM_STEPS };
    bool running = false;
    float swing = 0.5f;            // 0-1, where 0.5 = no swing
    int direction = 0;             // 0=forward, 1=backward, 2=pingpong
    bool pendingStartTrigger = false;
    long long lastHostTick = -1;

    void stepForward();
    double onBeatFraction() const;

    std::array<float, MAX_STEPS> stepPitch = {};      // semitones
    std::array<float, MAX_STEPS> stepVelocity = {};   // 0-1
    std::array<float, MAX_STEPS> stepPan = {};        // -1 to +1

    void updateTiming();
};
