#include "Resonator.h"
#include <algorithm>
#include <cmath>

namespace
{
    constexpr float kPi = 3.14159265358979323846f;

    struct ModalTable
    {
        int n;
        float ratio[6];
        float t60[6];   // relative to the fundamental
        float gain[6];
        float decayScale;
    };

    // From the approved offline spike (renders/reso_*.wav)
    const ModalTable metal { 6, { 1, 2.76f, 5.40f, 8.93f, 13.34f, 18.64f },
                                { 1, .8f, .64f, .48f, .36f, .28f },
                                { 1, .8f, .6f, .5f, .4f, .3f }, 1.0f };
    const ModalTable wood  { 4, { 1, 3.93f, 9.2f, 15.7f },
                                { 1, .43f, .23f, .14f },
                                { 1, .6f, .3f, .15f }, 0.25f };
    const ModalTable glass { 5, { 1, 2.32f, 4.25f, 6.63f, 9.38f },
                                { 1, .8f, .6f, .43f, .33f },
                                { 1, .7f, .5f, .4f, .3f }, 1.0f };

    // Soft limit on the wet output: a resonator driven at its own pitch by a
    // drone can build up a lot; keep it bounded without hard clipping.
    inline float softLimit (float x)
    {
        constexpr float h = 1.5f;
        return h * std::tanh (x / h);
    }
}

void Resonator::prepare (double sampleRate)
{
    fs = sampleRate;

    // Gong: 24 dense inharmonic modes, ratio = 1 + cumulative steps in
    // [0.15, 0.7], from a fixed-seed LCG so every instance sounds the same.
    unsigned int seed = 3u;
    float acc = 1.0f;
    gongRatios[0] = 1.0f;
    for (int i = 1; i < kMaxModes; ++i)
    {
        seed = seed * 1664525u + 1013904223u;
        const float u = (float) (seed >> 8) / (float) (1u << 24);
        acc += 0.15f + 0.55f * u;
        gongRatios[(size_t) i] = acc;
    }

    dirty = true;
    reset();
}

void Resonator::reset()
{
    for (auto& m : modes) { m.c = 0; m.s = 0; }
    updateCoefficients();
}

void Resonator::setModel (Model m)
{
    if (m != model) { model = m; dirty = true; reset(); }
}

void Resonator::setFrequency (float hz)
{
    const float f = std::clamp (hz, 20.0f, (float) (0.45 * fs));
    if (f != freq) { freq = f; dirty = true; }
}

void Resonator::setDecay (float seconds)
{
    const float d = std::clamp (seconds, 0.05f, 8.0f);
    if (d != decay) { decay = d; dirty = true; }
}

void Resonator::setTone (float t)
{
    const float v = std::clamp (t, 0.0f, 1.0f);
    if (v != tone) { tone = v; dirty = true; }
}

void Resonator::setStructure (float s)
{
    const float v = std::clamp (s, 0.0f, 1.0f);
    if (v != structure) { structure = v; dirty = true; }
}

float Resonator::process (float in)
{
    if (dirty && controlCounter == 0)
        updateCoefficients();
    controlCounter = (controlCounter + 1) & 15;

    float sum = 0.0f;
    for (int i = 0; i < numModes; ++i)
    {
        Mode& m = modes[(size_t) i];
        const float c = m.rc * m.c - m.rs * m.s + m.b0 * in;
        m.s = m.rs * m.c + m.rc * m.s;
        m.c = c;
        sum += m.gain * m.s;
    }
    return softLimit (sum * outNorm);
}

void Resonator::updateCoefficients()
{
    dirty = false;

    // Model table (Gong built from gongRatios)
    float ratio[kMaxModes], t60[kMaxModes], gain[kMaxModes];
    float decayScale = 1.0f;
    int n = 0;
    auto fromTable = [&] (const ModalTable& t)
    {
        n = t.n;
        decayScale = t.decayScale;
        for (int i = 0; i < n; ++i) { ratio[i] = t.ratio[i]; t60[i] = t.t60[i]; gain[i] = t.gain[i]; }
    };
    switch (model)
    {
        case Model::Metal: fromTable (metal); break;
        case Model::Wood:  fromTable (wood);  break;
        case Model::Glass: fromTable (glass); break;
        case Model::Gong:
        default:
            n = kMaxModes;
            for (int i = 0; i < n; ++i)
            {
                const float x = (float) i / (float) (n - 1);
                ratio[i] = gongRatios[(size_t) i];
                t60[i] = 1.0f + (0.3f - 1.0f) * x;
                gain[i] = 1.0f + (0.25f - 1.0f) * x;
            }
            break;
    }

    // Structure: below 0.5 pull ratios towards integer harmonics, above 0.5
    // stretch them apart (fundamental stays put).
    for (int i = 1; i < n; ++i)
    {
        if (structure < 0.5f)
        {
            const float a = (0.5f - structure) * 2.0f;
            const float harmonic = std::max (1.0f, std::round (ratio[i]));
            ratio[i] += a * (harmonic - ratio[i]);
        }
        else
        {
            const float w = 1.0f + 1.5f * (structure - 0.5f) * 2.0f;
            ratio[i] = 1.0f + (ratio[i] - 1.0f) * w;
        }
    }

    // Tone: darker = quieter and shorter upper modes
    const float tilt = 1.0f - 0.85f * (1.0f - tone);
    const float upperDecay = 0.3f + 0.7f * tone;

    const float nyq = (float) (0.45 * fs);
    float gainSum = 0.0f;
    numModes = n;
    for (int i = 0; i < n; ++i)
    {
        Mode& m = modes[(size_t) i];
        const float f = freq * ratio[i];
        float g = gain[i] * std::pow (tilt, (float) i);
        float t = decay * decayScale * t60[i] * (i > 0 ? upperDecay : 1.0f);
        t = std::max (t, 0.005f);
        if (f > nyq)
        {
            g = 0.0f;   // muted, never folded back
            m.b0 = m.rc = m.rs = 0.0f;
            m.c = m.s = 0.0f;
        }
        else
        {
            const float w = 2.0f * kPi * f / (float) fs;
            const float r = std::pow (10.0f, -3.0f / (t * (float) fs));
            // Energy-normalised: an impulse (or white noise) gives the same
            // output energy at any frequency and decay.
            m.b0 = std::sqrt (1.0f - r * r);
            m.rc = r * std::cos (w);
            m.rs = r * std::sin (w);
        }
        m.gain = g;
        gainSum += g;
    }
    outNorm = gainSum > 0.0f ? 1.0f / gainSum : 0.0f;
}
