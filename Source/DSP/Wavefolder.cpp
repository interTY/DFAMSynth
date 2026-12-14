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

    // Kaiser-windowed sinc lowpass at the oversampled rate: passes the audio
    // band, stops above the base-rate Nyquist (cutoff 0.45 of base rate).
    const double cutoff = 0.45 / factor;   // in cycles per oversampled sample
    const double beta = 9.0;
    const double mid = 0.5 * (taps - 1);
    double sum = 0.0;
    for (int n = 0; n < taps; ++n)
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

void Wavefolder::reset()
{
    amount = target;
    env = 0.0f;
    prevU = 0.0f;
    upHist.fill (0.0f);
    downHist.fill (0.0f);
    upPos = downPos = 0;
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
    float y;
    const double du = (double) u - (double) prevU;
    if (std::abs (du) < 1.0e-6)
        y = shape (0.5f * (u + prevU), amount);
    else
        y = (float) ((antiderivative (u, amount) - antiderivative (prevU, amount)) / du);
    prevU = u;
    return y;
}

float Wavefolder::process (float x)
{
    amount += (target - amount) * smooth;
    if (std::abs (amount - target) < 1.0e-6f) amount = target;
    if (amount <= 0.0f)
    {
        if (env != 0.0f || prevU != 0.0f) reset();   // bypass is exact; start clean next time
        return x;
    }

    // Peak follower: instant attack, ~100 ms release
    const float ax = std::abs (x);
    env = ax > env ? ax : env * release + ax * (1.0f - release);
    const float level = std::max (env, envFloor);

    // Upsample (zero-stuffed polyphase FIR), fold, downsample (FIR, keep one of four)
    constexpr int upTaps = taps / factor;
    upPos = (upPos + upTaps - 1) % upTaps;
    upHist[(size_t) upPos] = x / level;
    float out = 0.0f;
    for (int ph = 0; ph < factor; ++ph)
    {
        float u = 0.0f;
        for (int j = 0; j < upTaps; ++j)
            u += fir[(size_t) (ph + j * factor)] * upHist[(size_t) ((upPos + j) % upTaps)];
        u *= (float) factor;

        downPos = (downPos + taps - 1) % taps;
        downHist[(size_t) downPos] = foldOne (u);
    }
    for (int j = 0; j < taps; ++j)
        out += fir[(size_t) j] * downHist[(size_t) ((downPos + j) % taps)];

    // Fade in from the dry signal while the fold turns on (the filters add latency)
    const float wet = std::min (1.0f, amount * 20.0f);
    return x + (out * level - x) * wet;
}
