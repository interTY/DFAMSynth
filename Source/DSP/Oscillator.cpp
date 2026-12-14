#include "Oscillator.h"
#include "WaveBanks.h"
#include <cmath>

namespace
{
    constexpr double twoPi = 6.283185307179586476925286766559;

    // The chaos wave is wave-folded, so most of its aliasing comes from the
    // fold itself, not from its wrap. It is a fixed shape, so it is played
    // from mip-mapped wavetables: level L keeps harmonics up to 1024 >> L.
    struct ChaosTables
    {
        static constexpr int size = 2048;
        static constexpr int levels = 11;
        std::vector<float> table[levels];

        template <typename Fn>
        explicit ChaosTables (Fn shape)
        {
            std::vector<double> raw (size), cosT (size), sinT (size);
            for (int n = 0; n < size; ++n)
            {
                raw[(size_t) n] = shape (static_cast<double> (n) / size);
                cosT[(size_t) n] = std::cos (twoPi * n / size);
                sinT[(size_t) n] = std::sin (twoPi * n / size);
            }
            // Harmonic analysis (plain DFT, once at startup)
            const int maxH = size / 2 - 1;
            std::vector<double> a ((size_t) maxH + 1), b ((size_t) maxH + 1);
            double dc = 0.0;
            for (int n = 0; n < size; ++n) dc += raw[(size_t) n];
            dc /= size;
            for (int k = 1; k <= maxH; ++k)
            {
                double re = 0.0, im = 0.0;
                for (int n = 0; n < size; ++n)
                {
                    const size_t idx = (size_t) ((k * n) % size);
                    re += raw[(size_t) n] * cosT[idx];
                    im += raw[(size_t) n] * sinT[idx];
                }
                a[(size_t) k] = 2.0 * re / size;
                b[(size_t) k] = 2.0 * im / size;
            }
            // Resynthesis per level
            for (int L = 0; L < levels; ++L)
            {
                const int h = std::min (maxH, 1024 >> L);
                auto& t = table[L];
                t.assign ((size_t) size + 1, 0.0f);
                for (int n = 0; n < size; ++n)
                {
                    double v = dc;
                    for (int k = 1; k <= h; ++k)
                    {
                        const size_t idx = (size_t) ((k * n) % size);
                        v += a[(size_t) k] * cosT[idx] + b[(size_t) k] * sinT[idx];
                    }
                    t[(size_t) n] = static_cast<float> (v);
                }
                t[(size_t) size] = t[0];  // guard point for interpolation
            }
        }

        float read (int level, double p) const
        {
            const auto& t = table[level];
            const double x = p * size;
            const int i = static_cast<int> (x);
            const float f = static_cast<float> (x - i);
            return t[(size_t) i] + (t[(size_t) i + 1] - t[(size_t) i]) * f;
        }
    };

    const ChaosTables& chaosTables()
    {
        static const ChaosTables tables ([] (double p) { return (double) Oscillator::chaosShape (p); });
        return tables;
    }
}

Oscillator::Oscillator()
{
    chaosTables();  // build the shared tables up front, not on the audio thread
    WaveBanks::warmUp();
    updateWeights();
}

void Oscillator::prepare(double newSampleRate)
{
    sampleRate = newSampleRate;
    phase = 0.0;
    carry = 0.0f;
    lastWrapTau = -1.0f;
    fadeStep = static_cast<float>(1.0 / (0.010 * sampleRate));
    fade = 1.0f;
    bank = requestedBank;
    prevBank = bank;
    classicGain = bank == WaveBanks::Classic ? 1.0f : 0.0f;
    updatePhaseIncrement();
}

void Oscillator::setFrequency(float newFrequency)
{
    frequency = newFrequency;
    updatePhaseIncrement();
}

void Oscillator::setWaveformPosition(float position)
{
    const float p = std::clamp(position, 0.0f, 1.0f);
    if (p != waveformPosition)
    {
        waveformPosition = p;
        updateWeights();
    }
}

void Oscillator::setBank(int newBank)
{
    requestedBank = std::clamp(newBank, 0, WaveBanks::kNumBanks - 1);
    startPendingBankFade();
}

void Oscillator::startPendingBankFade()
{
    if (fade < 1.0f || requestedBank == bank) return;   // mid-fade: wait for it to finish
    prevBank = bank;
    bank = requestedBank;
    fade = 0.0f;
}

void Oscillator::updatePhaseIncrement()
{
    phaseIncrement = frequency / sampleRate;
}

void Oscillator::updateWeights()
{
    // Morph: sine (0) -> triangle (0.33) -> square (0.66) -> chaos (1.0)
    const float pos = waveformPosition;
    wSine = wTri = wSquare = wChaos = 0.0f;
    if (pos <= 0.33f)
    {
        const float b = pos / 0.33f;
        wSine = 1.0f - b;  wTri = b;
    }
    else if (pos <= 0.66f)
    {
        const float b = (pos - 0.33f) / 0.33f;
        wTri = 1.0f - b;  wSquare = b;
    }
    else
    {
        const float b = (pos - 0.66f) / 0.34f;
        wSquare = 1.0f - b;  wChaos = b;
    }
}

float Oscillator::sine(double p)     { return static_cast<float>(std::sin(p * twoPi)); }
float Oscillator::triangle(double p) { return static_cast<float>(p < 0.5 ? 4.0 * p - 1.0 : 3.0 - 4.0 * p); }
float Oscillator::square(double p)   { return p < 0.5 ? 1.0f : -1.0f; }

float Oscillator::chaosShape(double phase)
{
    // Aggressive wavetable-style waveform: saw + harmonics, wave-folded
    const double p = phase * twoPi;
    const float saw = static_cast<float>(1.0 - 2.0 * phase);
    const float complex = saw
        + static_cast<float>(std::sin(p * 2.0) * 0.7)
        + static_cast<float>(std::sin(p * 3.0) * 0.6)
        + static_cast<float>(std::sin(p * 4.0) * 0.5)
        + static_cast<float>(std::sin(p * 5.0) * 0.45)
        + static_cast<float>(std::sin(p * 7.0) * 0.35)
        + static_cast<float>(std::sin(p * 9.0) * 0.25)
        + static_cast<float>(std::sin(p * 11.0) * 0.2);

    float c = std::sin(complex * 2.5f);
    c = std::tanh(c * 3.0f);
    if (c > 0.8f)  c = 0.8f + (c - 0.8f) * 0.3f;
    if (c < -0.8f) c = -0.8f + (c + 0.8f) * 0.3f;
    return std::clamp(c, -1.0f, 1.0f);
}

float Oscillator::shapeAt(double p) const
{
    float v = 0.0f;
    if (classicGain > 0.0f)
    {
        if (wSine > 0.0f)   v += wSine * sine(p);
        if (wTri > 0.0f)    v += wTri * triangle(p);
        if (wSquare > 0.0f) v += wSquare * square(p);
        if (wChaos > 0.0f)  v += wChaos * chaos(p);
        v *= classicGain;
    }
    if (bank != WaveBanks::Classic)
        v += fade * WaveBanks::read(bank, waveformPosition, p, currentInc);
    if (fade < 1.0f && prevBank != WaveBanks::Classic)
        v += (1.0f - fade) * WaveBanks::read(prevBank, waveformPosition, p, currentInc);
    return v;
}

float Oscillator::chaos(double p) const
{
    // Pick mip levels so the highest harmonic stays below Nyquist
    // (one level of headroom), crossfading between neighbours for sweeps.
    const double lvl = std::log2(std::max(std::abs(currentInc), 1.0e-6) * 2048.0) + 1.0;
    const double clamped = std::clamp(lvl, 0.0, (double) (ChaosTables::levels - 1));
    const int l0 = static_cast<int>(clamped);
    const int l1 = std::min(l0 + 1, ChaosTables::levels - 1);
    const float frac = static_cast<float>(clamped - l0);
    const auto& t = chaosTables();
    const float v0 = t.read(l0, p);
    return frac > 0.0f ? v0 + (t.read(l1, p) - v0) * frac : v0;
}

void Oscillator::addDiscontinuity(float& out, float tau, float h, float m)
{
    // 2-point polyBLEP / polyBLAMP residuals for an event at fraction tau
    // between this sample and the next. d = distance from event to next sample.
    const float d = 1.0f - tau;
    out   += h * 0.5f * d * d          + m * d * d * d / 6.0f;
    carry += -h * 0.5f * tau * tau     + m * tau * tau * tau / 6.0f;
}

void Oscillator::naturalEvents(float& out, double p, double dp, float tau0, double inc)
{
    const double speed = std::abs(inc);
    // Triangle slope is +4/-4 per cycle: corners change slope by 8 per cycle
    const float corner = 8.0f * static_cast<float>(speed) * wTri * classicGain;  // per-sample slope change
    const float sq = wSquare * classicGain;   // square steps (CLASSIC share only)

    if (dp >= 0.0)
    {
        // Mid-cycle: square falls (-2), triangle peaks (slope -8)
        if (p < 0.5 && p + dp >= 0.5)
        {
            const float tau = tau0 + static_cast<float>((0.5 - p) / speed);
            addDiscontinuity(out, tau, -2.0f * sq, -corner);
        }
        // Wrap: square rises (+2), triangle trough (slope +8)
        // (chaos tables are already band-limited)
        if (p + dp >= 1.0)
        {
            const float tau = tau0 + static_cast<float>((1.0 - p) / speed);
            addDiscontinuity(out, tau, 2.0f * sq, corner);
            lastWrapTau = tau;
        }
    }
    else
    {
        // Running backwards (through-zero FM): same corners, mirrored steps
        if (p >= 0.5 && p + dp < 0.5)
        {
            const float tau = tau0 + static_cast<float>((p - 0.5) / speed);
            addDiscontinuity(out, tau, 2.0f * sq, -corner);
        }
        if (p + dp < 0.0)
        {
            const float tau = tau0 + static_cast<float>(p / speed);
            addDiscontinuity(out, tau, -2.0f * sq, corner);
            lastWrapTau = tau;
        }
    }
}

float Oscillator::processWithPitchMod(float pitchModSemitones, float syncTau, double fmIncrement)
{
    // Exponential pitch (envelopes, sequencer, MIDI) plus linear, through-zero FM
    double inc = phaseIncrement * std::pow(2.0, pitchModSemitones / 12.0);
    inc = std::min(inc, 0.45);
    inc = std::clamp(inc + fmIncrement, -0.45, 0.45);  // may run backwards
    if (std::abs(inc) < 1.0e-9)
        inc = 1.0e-9;
    currentInc = inc;

    // Bank crossfade: advance, then the CLASSIC share for this sample
    if (fade < 1.0f) fade = std::min(1.0f, fade + fadeStep);
    else if (requestedBank != bank) startPendingBankFade();
    classicGain = (bank == WaveBanks::Classic ? fade : 0.0f)
                + (fade < 1.0f && prevBank == WaveBanks::Classic ? 1.0f - fade : 0.0f);

    float out = shapeAt(phase) + carry;
    carry = 0.0f;
    lastWrapTau = -1.0f;

    if (syncTau >= 0.0f && syncTau < 1.0f)
    {
        // Run up to the sync point, reset the phase there, then run the rest
        const double before = syncTau * inc;
        naturalEvents(out, phase, before, 0.0f, inc);
        double p = phase + before;
        if (p >= 1.0) p -= 1.0;
        if (p < 0.0)  p += 1.0;

        const float jump = shapeAt(0.0) - shapeAt(p);
        addDiscontinuity(out, syncTau, jump, 0.0f);

        const double after = (1.0 - syncTau) * inc;
        naturalEvents(out, 0.0, after, syncTau, inc);
        phase = after;
        lastWrapTau = syncTau;  // a sync reset counts as a new cycle
    }
    else
    {
        naturalEvents(out, phase, inc, 0.0f, inc);
        phase += inc;
    }

    while (phase >= 1.0) phase -= 1.0;
    while (phase < 0.0)  phase += 1.0;

    return out;
}
