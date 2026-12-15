#pragma once

#include <JuceHeader.h>

class Envelope
{
public:
    Envelope();

    void prepare(double sampleRate);
    void setDecayTime(float decayMs);
    void setAttackTime(float attackMs);  // 0 = instant (default)
    void trigger(float velocity = 1.0f);
    // While held the level stays where it is (after the attack): a tied note
    void setHold(bool shouldHold) { hold = shouldHold; }

    // Get next envelope value (0 to 1)
    float process();

    bool isActive() const { return active; }

private:
    double sampleRate = 44100.0;
    float decayTime = 0.2f;   // in seconds
    float decayCoeff = 0.0f;
    float currentValue = 0.0f;
    float targetVelocity = 1.0f;
    bool active = false;
    float attackSamples = 0.0f;
    float attackStep = 0.0f;   // per-sample increment while attacking
    bool attacking = false;
    bool hold = false;

    void updateCoefficients();
};
