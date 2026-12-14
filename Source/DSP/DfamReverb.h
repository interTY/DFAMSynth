#pragma once

#include <array>
#include <vector>

// Stereo reverb with two characters:
//  PLATE - Dattorro's figure-of-eight plate tank (modulated, damped, dense).
//          SIZE sets the decay time (~0.5 s .. ~10 s).
//  GATE  - the 80s gated reverb: a bright, long, dense tank whose output is cut
//          off by a gate keyed from the dry input. The gate opens on a hit and
//          stays open for HOLD (80..600 ms from SIZE), longer while the input
//          keeps sounding, then shuts in ~10 ms.
// process() writes the wet signal only (no dry); in == out is allowed.
class DfamReverb
{
public:
    void prepare (double sampleRate);
    void reset();
    void setMode (int mode);          // 0 plate, 1 gate
    void setSize (float size01);
    void process (const float* inL, const float* inR, float* outL, float* outR, int numSamples);

    static double gateHoldSeconds (float size01);

private:
    struct Line
    {
        std::vector<float> buf;
        int mask = 0, w = 0;
        void init (int maxLen);
        void clear();
        void push (float x)              { buf[(size_t) w] = x; w = (w + 1) & mask; }
        float tap (int d) const          { return buf[(size_t) ((w - d) & mask)]; }
        float tapFrac (float d) const;
    };
    struct Allpass
    {
        Line line;
        int len = 1;
        float g = 0.5f;
        float process (float x)
        {
            const float d = line.tap (len);
            const float v = x - g * d;
            line.push (v);
            return d + g * v;
        }
    };

    void updateGains();

    double fs = 44100.0;
    int mode = 0;
    float size = 0.5f;

    std::array<Allpass, 4> inputDiffusers;
    // tank halves: modulated allpass -> delay -> damping -> *decay -> allpass -> delay -> *decay
    Line modApLine[2];
    int modApLen[2] {};
    float modExcursion = 0.0f;
    Line delayA[2], delayB[2];
    int delayALen[2] {}, delayBLen[2] {};
    Allpass tankAp[2];
    float damp[2] {}, tankOut[2] {};
    float gainA[2] {}, gainB[2] {};            // per-stage decay gains (normal)
    float flushA[2] {}, flushB[2] {};          // gate fully closed: clear the tank fast
    double lfoPhase = 0.0, lfoInc = 0.0;

    float bandwidthCoef = 0.0f, bandwidthState = 0.0f, dampCoef = 0.0f;

    // output taps (scaled to the sample rate)
    int tapsL[7] {}, tapsR[7] {};

    // gate
    float keyEnv = 0.0f, keyPeak = 0.0f, keyRel = 0.0f, peakRel = 0.0f;
    bool keyAbove = false;
    int holdLeft = 0, holdSamples = 0;
    float gateGain = 0.0f, gateUp = 0.0f, gateDown = 0.0f;
};
