#include "Wavefolder.h"
#include <cmath>

namespace
{
    constexpr double pi = 3.14159265358979323846;
    constexpr float halfPi = 1.5707963267948966f;
    constexpr float envFloor = 1.0e-3f;

    // amount -> (dry/wet blend m, sine argument scale k)
    inline void curve (float amount, float& m, float& k)
    {
        m = std::min (1.0f, 4.0f * amount);
        k = (1.0f + 7.0f * amount) * halfPi;
    }

    double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 50; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
            if (term < 1.0e-12 * sum) break;
        }
        return sum;
    }
}

void Wavefolder::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    smooth = 1.0f - std::exp (-1.0f / (0.010f * (float) sampleRate));
    release = std::exp (-1.0f / (0.100f * (float) sampleRate));
    mixStep = (float) (1.0 / (0.010 * sampleRate));

    // Kaiser-windowed sinc lowpass at the oversampled rate: passes the audio
    // band, stops above the base-rate Nyquist (cutoff 0.45 of base rate).
    const double cutoff = 0.45 / factor;   // in cycles per oversampled sample
    const double beta = 9.0;
    const double mid = 0.5 * (firLen - 1);
    double sum = 0.0;
    fir.fill (0.0f);
    for (int n = 0; n < firLen; ++n)
    {
        const double t = n - mid;
        const double sinc = t == 0.0 ? 2.0 * cutoff : std::sin (2.0 * pi * cutoff * t) / (pi * t);
        const double r = t / mid;
        const double w = besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / besselI0 (beta);
        fir[(size_t) n] = (float) (sinc * w);
        sum += sinc * w;
    }
    for (auto& c : fir) c = (float) (c / sum);
    reset();
}

void Wavefolder::clearHistory()
{
    env = 0.0f;
    prevU = 0.0f;
    prevGAmount = -1.0f;
    upHist.fill (0.0f);
    downHist.fill (0.0f);
    levelHist.fill (0.0f);
    upPos = downPos = levelPos = 0;
}

void Wavefolder::reset()
{
    amount = target;
    active = target > 0.0f;
    mix = active ? 1.0f : 0.0f;
    primed = active ? latency + 1 : 0;
    clearHistory();
}

void Wavefolder::setAmount (float amount01)
{
    target = std::clamp (amount01, 0.0f, 1.0f);
}

float Wavefolder::shape (float u, float a)
{
    float m, k;
    curve (a, m, k);
    return (1.0f - m) * u + m * std::sin (k * u);
}

double Wavefolder::antiderivative (double u, float a)
{
    float m, k;
    curve (a, m, k);
    return (1.0 - m) * 0.5 * u * u - (double) m * std::cos ((double) k * u) / (double) k;
}

float Wavefolder::foldOne (float u)
{
    // First-order ADAA, in double: the antiderivative difference cancels badly in float
    const double g = antiderivative (u, amount);
    if (prevGAmount != amount) prevG = antiderivative (prevU, amount);   // amount moved: re-evaluate
    float y;
    const double du = (double) u - (double) prevU;
    if (std::abs (du) < 1.0e-6)
        y = shape (0.5f * (u + prevU), amount);
    else
        y = (float) ((g - prevG) / du);
    prevU = u;
    prevG = g;
    prevGAmount = amount;
    return y;
}

float Wavefolder::process (float x)
{
    amount += (target - amount) * smooth;
    if (std::abs (amount - target) < 1.0e-6f) amount = target;

    if (! active)
    {
        if (target <= 0.0f) return x;   // exact bypass
        active = true;                  // start the folded path; fade in once it has filled
        primed = 0;
        mix = 0.0f;
        clearHistory();
    }

    // Peak follower: instant attack, ~100 ms release
    const float ax = std::abs (x);
    env = ax > env ? ax : env * release + ax * (1.0f - release);
    const float level = std::max (env, envFloor);

    // Upsample (zero-stuffed polyphase FIR), fold, downsample (FIR, keep one of four)
    upPos = (upPos + upTaps - 1) % upTaps;
    upHist[(size_t) upPos] = x / level;
    for (int ph = 0; ph < factor; ++ph)
    {
        float u = 0.0f;
        for (int j = 0; j < upTaps; ++j)
            u += fir[(size_t) (ph + j * factor)] * upHist[(size_t) ((upPos + j) % upTaps)];
        u *= (float) factor;

        downPos = (downPos + taps - 1) % taps;
        downHist[(size_t) downPos] = foldOne (u);
    }
    float folded = 0.0f;
    for (int j = 0; j < taps; ++j)
        folded += fir[(size_t) j] * downHist[(size_t) ((downPos + j) % taps)];

    // Rescale with the level of the same (delayed) moment
    const float delayedLevel = levelHist[(size_t) levelPos];
    levelHist[(size_t) levelPos] = level;
    levelPos = (levelPos + 1) % latency;
    const float wet = folded * delayedLevel;

    // Crossfade dry <-> folded path over 10 ms: in once the path has filled,
    // out when the fold is turned off; then back to the exact bypass
    if (primed <= latency) ++primed;
    if (target > 0.0f)
    {
        if (primed > latency) mix = std::min (1.0f, mix + mixStep);
    }
    else
    {
        mix = std::max (0.0f, mix - mixStep);
        if (mix <= 0.0f)
        {
            active = false;
            return x;
        }
    }
    return x + (wet - x) * mix;
}
