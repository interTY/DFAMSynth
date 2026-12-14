#include "Resonator.h"
#include <algorithm>
#include <cmath>
#include <complex>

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

    // Output trims per model (Metal, Wood, Glass, Gong, String, Tube) so all
    // models sit near the input level for drum-like hits (test: levelMatch).
    constexpr float modelTrim[6] = { 1.82f, 1.62f, 1.70f, 2.21f, 2.54f, 2.95f };

    // Soft limit on the wet output: a resonator driven at its own pitch by a
    // drone can build up a lot; keep it bounded without hard clipping.
    inline float softLimit (float x)
    {
        constexpr float h = 1.0f;   // never above full scale
        return h * std::tanh (x / h);
    }

    // Phase delay (samples) of a filter with frequency response h at w
    inline float phaseDelay (std::complex<double> h, double w)
    {
        return (float) (-std::arg (h) / w);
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

    line.assign ((size_t) (fs / 20.0) + 8, 0.0f);
    fadeStep = (float) (1.0 / (0.005 * fs));
    dirty = true;
    reset();
}

void Resonator::reset()
{
    if (switching) { model = pendingModel; switching = false; }
    fade = 1.0f;
    clearState();
    updateCoefficients();
}

void Resonator::clearState()
{
    for (auto& m : modes) { m.c = 0; m.s = 0; }
    std::fill (line.begin(), line.end(), 0.0f);
    writePos = 0;
    dampState = apX1 = apY1 = 0.0f;
    dcX1 = dcY1 = 0.0f;
}

void Resonator::setModel (Model m)
{
    const Model target = switching ? pendingModel : model;
    if (m == target) return;
    pendingModel = m;
    switching = true;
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

    const float y = (isComb() ? processComb (in) : processModal (in)) * modelTrim[(int) model];

    if (switching)
    {
        fade -= fadeStep;
        if (fade <= 0.0f)
        {
            fade = 0.0f;
            model = pendingModel;
            switching = false;
            clearState();
            updateCoefficients();
        }
    }
    else if (fade < 1.0f)
    {
        fade = std::min (1.0f, fade + fadeStep);
    }
    return softLimit (y * fade);
}

float Resonator::processModal (float in)
{
    float sum = 0.0f;
    for (int i = 0; i < numModes; ++i)
    {
        Mode& m = modes[(size_t) i];
        const float c = m.rc * m.c - m.rs * m.s + m.b0 * in;
        m.s = m.rs * m.c + m.rc * m.s;
        m.c = c;
        sum += m.gain * m.s;
    }
    return sum * outNorm;
}

float Resonator::processComb (float in)
{
    const int size = (int) line.size();
    const float rp = (float) writePos - readDelay;
    const float fl = std::floor (rp);
    const float f = rp - fl;
    int i = (int) fl;
    auto at = [&] (int k) { k %= size; if (k < 0) k += size; return line[(size_t) k]; };
    const float xm1 = at (i - 1), x0 = at (i), x1 = at (i + 1), x2 = at (i + 2);
    // 4-point Hermite interpolation
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    const float d = ((c3 * f + c2) * f + c1) * f + x0;

    dampState += dampA * (d - dampState);                       // Tone
    const float ap = apC * dampState + apX1 - apC * apY1;       // Structure
    apX1 = dampState;
    apY1 = ap;
    const float hp = ap - dcX1 + dcR * dcY1;                    // no DC mode
    dcX1 = ap;
    dcY1 = hp;

    const float v = in * inGain + loopGain * hp;
    line[(size_t) writePos] = v;
    if (++writePos >= size) writePos = 0;
    return v * combNorm;
}

void Resonator::updateCoefficients()
{
    dirty = false;
    if (isComb()) updateComb();
    else          updateModal();
}

void Resonator::updateModal()
{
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

void Resonator::updateComb()
{
    const bool tube = model == Model::Tube;
    const double w0 = 2.0 * kPi * freq / fs;
    const std::complex<double> z1 = std::polar (1.0, -w0);   // e^{-jw0}

    // Tone: one-pole lowpass in the loop (1 = open)
    dampA = 0.2f + 0.8f * tone;
    const std::complex<double> hDamp = (double) dampA / (1.0 - (1.0 - dampA) * z1);

    // Structure: 0.5 = no dispersion; above stretches partials sharp
    // (negative allpass coefficient), below compresses them flat.
    const float k = std::abs (structure - 0.5f) * 2.0f;
    apC = (structure > 0.5f ? -0.6f : 0.6f) * k;
    const std::complex<double> hAp = ((double) apC + z1) / (1.0 + (double) apC * z1);

    // DC blocker (~2 Hz; higher corners pull the upper partials flat): a String loop with positive feedback would otherwise
    // keep a DC mode whose decay ignores Decay (kicks left an offset)
    dcR = (float) (1.0 - 2.0 * kPi * 2.0 / fs);
    const std::complex<double> hDc = (1.0 - z1) / (1.0 - (double) dcR * z1);

    // Loop delay: one period for String; half a period with inverted
    // feedback for Tube (odd harmonics, fundamental still at freq).
    const double period = fs / freq;
    const double loop = tube ? period * 0.5 : period;
    const float filterDelay = phaseDelay (hDamp, w0) + phaseDelay (hAp, w0) + phaseDelay (hDc, w0);
    readDelay = std::clamp ((float) loop - filterDelay, 3.0f, (float) line.size() - 4.0f);

    // Feedback so the fundamental falls 60 dB in Decay seconds
    const double perLoop = std::pow (10.0, -3.0 * (loop / fs) / decay);
    const float g = (float) std::min (perLoop / std::abs (hDamp), 0.9995);
    loopGain = tube ? -g : g;
    inGain = std::sqrt (1.0f - g * g);
    combNorm = 1.0f;
}
