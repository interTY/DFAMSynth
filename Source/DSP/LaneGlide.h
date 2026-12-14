#pragma once

// Step-fraction glide for a sequencer lane: when the target changes, the value
// moves linearly from where it is now to the new target over glide * stepSamples
// samples. glide 0 jumps; glide 1 arrives exactly at the end of the step.
class LaneGlide
{
public:
    void reset (float v)
    {
        value = goal = v;
        remaining = 0;
        delta = 0.0;
    }

    // minSamples: shortest ramp even at glide 0 (an anti-click ramp; 0 = true jump)
    void setTarget (float target, float glide01, double stepSamples, double minSamples = 0.0)
    {
        if (target == goal) return;
        goal = target;
        double len = glide01 > 0.001f ? (double) glide01 * stepSamples : 0.0;
        if (len < minSamples) len = minSamples;
        if (len < 1.0)
        {
            value = goal;
            remaining = 0;
            return;
        }
        remaining = (long long) (len + 0.5);
        if (remaining < 1) remaining = 1;
        delta = ((double) goal - value) / (double) remaining;
    }

    float process()
    {
        if (remaining > 0)
        {
            value += delta;
            if (--remaining == 0) value = goal;
        }
        return (float) value;
    }

    float current() const { return (float) value; }
    float target() const { return goal; }

private:
    double value = 0.0;
    float goal = 0.0f;
    double delta = 0.0;
    long long remaining = 0;
};
