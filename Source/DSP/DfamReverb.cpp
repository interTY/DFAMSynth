#include "DfamReverb.h"

#include <algorithm>
#include <cmath>

namespace
{
    constexpr double kBaseRate = 29761.0;   // Dattorro's reference sample rate
    constexpr double kTwoPi = 6.283185307179586;

    int scaled (double samplesAtBase, double fs) { return std::max (1, (int) std::lround (samplesAtBase * fs / kBaseRate)); }
    int nextPow2 (int n) { int p = 1; while (p < n) p <<= 1; return p; }

    // decay time per mode / size
    double plateRt60 (float size) { return 0.35 * std::pow (30.0, (double) size); }   // 0.35 s .. 10.5 s
    constexpr double kGateRt60 = 2.8;     // the gated tank itself rings long and dense
    constexpr double kFlushRt60 = 0.12;   // gate shut: empty the tank before the next hit
}

void DfamReverb::Line::init (int maxLen)
{
    const int n = nextPow2 (maxLen + 4);
    buf.assign ((size_t) n, 0.0f);
    mask = n - 1;
    w = 0;
}

void DfamReverb::Line::clear()
{
    std::fill (buf.begin(), buf.end(), 0.0f);
    w = 0;
}

float DfamReverb::Line::tapFrac (float d) const
{
    const int i = (int) d;
    const float f = d - (float) i;
    return tap (i) + f * (tap (i + 1) - tap (i));
}

double DfamReverb::gateHoldSeconds (float size01)
{
    return 0.08 + 0.52 * (double) std::clamp (size01, 0.0f, 1.0f);
}

void DfamReverb::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 44100.0;

    const double inLens[4] = { 142, 107, 379, 277 };
    const float inG[4] = { 0.75f, 0.75f, 0.625f, 0.625f };
    for (int i = 0; i < 4; ++i)
    {
        inputDiffusers[(size_t) i].len = scaled (inLens[i], fs);
        inputDiffusers[(size_t) i].g = inG[i];
        inputDiffusers[(size_t) i].line.init (inputDiffusers[(size_t) i].len);
    }

    modExcursion = (float) (16.0 * fs / kBaseRate);
    const double modLens[2] = { 672, 908 }, aLens[2] = { 4453, 4217 }, apLens[2] = { 1800, 2656 }, bLens[2] = { 3720, 3163 };
    for (int h = 0; h < 2; ++h)
    {
        modApLen[h] = scaled (modLens[h], fs);
        modApLine[h].init (modApLen[h] + (int) modExcursion + 4);
        delayALen[h] = scaled (aLens[h], fs);
        delayA[h].init (delayALen[h]);
        tankAp[h].len = scaled (apLens[h], fs);
        tankAp[h].g = 0.5f;
        tankAp[h].line.init (tankAp[h].len);
        delayBLen[h] = scaled (bLens[h], fs);
        delayB[h].init (delayBLen[h]);
    }

    // Dattorro's output taps: left reads mostly the right half, right the left half
    const double tl[7] = { 266, 2974, 1913, 1996, 1990, 187, 1066 };
    const double tr[7] = { 353, 3627, 1228, 2673, 2111, 335, 121 };
    for (int i = 0; i < 7; ++i) { tapsL[i] = scaled (tl[i], fs); tapsR[i] = scaled (tr[i], fs); }

    lfoInc = kTwoPi * 0.8 / fs;
    keyRel = (float) std::exp (-1.0 / (0.008 * fs));
    peakRel = (float) std::exp (-1.0 / (1.5 * fs));
    gateUp = (float) (1.0 / (0.001 * fs));     // ~1 ms open
    gateDown = (float) (1.0 / (0.010 * fs));   // ~10 ms shut

    updateGains();
    reset();
}

void DfamReverb::reset()
{
    for (auto& d : inputDiffusers) d.line.clear();
    for (int h = 0; h < 2; ++h)
    {
        modApLine[h].clear();
        delayA[h].clear();
        delayB[h].clear();
        tankAp[h].line.clear();
        damp[h] = tankOut[h] = 0.0f;
    }
    bandwidthState = 0.0f;
    lfoPhase = 0.0;
    keyEnv = keyPeak = 0.0f;
    keyAbove = false;
    holdLeft = 0;
    gateGain = 0.0f;
}

void DfamReverb::setMode (int m)
{
    m = m == 1 ? 1 : 0;
    if (m != mode) { mode = m; updateGains(); }
}

void DfamReverb::setSize (float s)
{
    s = std::clamp (s, 0.0f, 1.0f);
    if (s != size) { size = s; updateGains(); }
}

void DfamReverb::updateGains()
{
    const double rt = mode == 1 ? kGateRt60 : plateRt60 (size);
    auto g = [this] (int samples, double rt60) { return (float) std::pow (10.0, -3.0 * (double) samples / fs / rt60); };
    for (int h = 0; h < 2; ++h)
    {
        gainA[h] = g (modApLen[h] + delayALen[h], rt);
        gainB[h] = g (tankAp[h].len + delayBLen[h], rt);
        flushA[h] = g (modApLen[h] + delayALen[h], kFlushRt60);
        flushB[h] = g (tankAp[h].len + delayBLen[h], kFlushRt60);
    }
    // the plate is a little darker, the gate bright and splashy
    const double bwHz = mode == 1 ? 12000.0 : 8000.0;
    const double dampHz = mode == 1 ? 9000.0 : 4500.0 + 1500.0 * (1.0 - (double) size);
    bandwidthCoef = (float) std::exp (-kTwoPi * std::min (bwHz, 0.45 * fs) / fs);
    dampCoef = (float) std::exp (-kTwoPi * std::min (dampHz, 0.45 * fs) / fs);
    holdSamples = (int) (gateHoldSeconds (size) * fs);
}

void DfamReverb::process (const float* inL, const float* inR, float* outL, float* outR, int n)
{
    const bool gate = mode == 1;
    for (int i = 0; i < n; ++i)
    {
        const float x = 0.5f * (inL[i] + inR[i]);

        // ---- gate key: opens on a hit, holds, stays open while the input sounds
        bool flushing = false;
        if (gate)
        {
            const float a = std::abs (x);
            keyEnv = std::max (a, keyEnv * keyRel);
            keyPeak = std::max (a, keyPeak * peakRel);
            const bool above = keyEnv > std::max (0.002f, 0.25f * keyPeak);
            if (above && ! keyAbove) holdLeft = holdSamples;   // new hit: restart the hold
            keyAbove = above;
            const bool open = above || holdLeft > 0;
            if (holdLeft > 0) --holdLeft;
            gateGain = open ? std::min (1.0f, gateGain + gateUp) : std::max (0.0f, gateGain - gateDown);
            flushing = ! open && gateGain <= 0.0f;
        }

        // ---- input: bandwidth, then four diffusers
        bandwidthState = x * (1.0f - bandwidthCoef) + bandwidthState * bandwidthCoef;
        float d = bandwidthState;
        for (auto& ap : inputDiffusers) d = ap.process (d);

        // ---- tank (figure of eight: each half feeds the other)
        lfoPhase += lfoInc;
        if (lfoPhase >= kTwoPi) lfoPhase -= kTwoPi;
        const float mod[2] = { (float) std::sin (lfoPhase), (float) std::cos (lfoPhase) };
        const float feed[2] = { tankOut[1], tankOut[0] };
        for (int h = 0; h < 2; ++h)
        {
            const float ga = flushing ? flushA[h] : gainA[h];
            const float gb = flushing ? flushB[h] : gainB[h];

            // modulated allpass, decay diffusion 1 (-0.7)
            const float in = d + feed[h];
            const float dl = modApLine[h].tapFrac ((float) modApLen[h] + modExcursion * mod[h]);
            const float gAp = -0.7f;
            const float v = in - gAp * dl;
            modApLine[h].push (v);
            const float apOut = dl + gAp * v;

            const float a = delayA[h].tap (delayALen[h]);
            delayA[h].push (apOut);
            damp[h] = a * (1.0f - dampCoef) + damp[h] * dampCoef;
            const float b = tankAp[h].process (damp[h] * ga);
            const float c = delayB[h].tap (delayBLen[h]);
            delayB[h].push (b);
            tankOut[h] = c * gb;
        }

        // ---- output taps (Dattorro): half 0 = "left tank", half 1 = "right tank"
        float l = delayA[1].tap (tapsL[0]) + delayA[1].tap (tapsL[1]) - tankAp[1].line.tap (tapsL[2])
                + delayB[1].tap (tapsL[3]) - delayA[0].tap (tapsL[4]) - tankAp[0].line.tap (tapsL[5])
                - delayB[0].tap (tapsL[6]);
        float r = delayA[0].tap (tapsR[0]) + delayA[0].tap (tapsR[1]) - tankAp[0].line.tap (tapsR[2])
                + delayB[0].tap (tapsR[3]) - delayA[1].tap (tapsR[4]) - tankAp[1].line.tap (tapsR[5])
                - delayB[1].tap (tapsR[6]);
        l *= 0.6f;
        r *= 0.6f;
        if (gate) { l *= gateGain; r *= gateGain; }
        outL[i] = l;
        outR[i] = r;
    }
}
