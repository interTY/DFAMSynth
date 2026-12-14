#include "WaveBanks.h"
#include <array>
#include <cmath>
#include <vector>

namespace
{
    constexpr double twoPi = 6.283185307179586476925286766559;
    constexpr int kOrder = 11;
    constexpr int kSize = 1 << kOrder;   // 2048 samples per cycle
    constexpr int kLevels = 11;         // level L keeps harmonics up to 1024 >> L
    constexpr int kMaxH = kSize / 2 - 1;

    // One frame: mip-mapped single-cycle tables (with a guard point)
    struct Frame
    {
        std::array<std::vector<float>, kLevels> table;

        float read (int level, double p) const
        {
            const auto& t = table[(size_t) level];
            const double x = p * kSize;
            const int i = std::min (static_cast<int> (x), kSize - 1);
            const float f = static_cast<float> (x - i);
            return t[(size_t) i] + (t[(size_t) i + 1] - t[(size_t) i]) * f;
        }
    };

    // Harmonic spectrum: amplitude and phase per harmonic (index 0 unused)
    struct Spectrum
    {
        std::vector<double> amp = std::vector<double> ((size_t) kMaxH + 1, 0.0);
        std::vector<double> phase = std::vector<double> ((size_t) kMaxH + 1, 0.0);
    };

    // Resynthesise each mip level with an inverse FFT; every level gets the
    // gain that brings level 0 to peak 1 (so kLevels crossfade seamlessly).
    Frame build (const Spectrum& s)
    {
        juce::dsp::FFT fft (kOrder);
        Frame fr;
        float peak = 1.0e-9f;
        for (int L = 0; L < kLevels; ++L)
        {
            const int h = std::min (kMaxH, 1024 >> L);
            std::vector<float> buf ((size_t) kSize * 2, 0.0f);
            for (int k = 1; k <= h; ++k)
            {
                buf[(size_t) (2 * k)]     = (float) (s.amp[(size_t) k] * std::cos (s.phase[(size_t) k]));
                buf[(size_t) (2 * k + 1)] = (float) (s.amp[(size_t) k] * std::sin (s.phase[(size_t) k]));
            }
            fft.performRealOnlyInverseTransform (buf.data());
            auto& t = fr.table[(size_t) L];
            t.assign ((size_t) kSize + 1, 0.0f);
            for (int n = 0; n < kSize; ++n)
            {
                t[(size_t) n] = buf[(size_t) n];
                peak = std::max (peak, std::abs (buf[(size_t) n]));
            }
        }
        for (auto& t : fr.table)
        {
            for (auto& x : t) x /= peak;
            t[(size_t) kSize] = t[0];
        }
        return fr;
    }

    // Spectrum of a time-domain cycle (forward FFT; DC dropped)
    template <typename Fn>
    Spectrum analyse (Fn shape)
    {
        juce::dsp::FFT fft (kOrder);
        std::vector<float> buf ((size_t) kSize * 2, 0.0f);
        for (int n = 0; n < kSize; ++n) buf[(size_t) n] = (float) shape ((double) n / kSize);
        fft.performRealOnlyForwardTransform (buf.data());
        Spectrum s;
        for (int k = 1; k <= kMaxH; ++k)
        {
            const double re = buf[(size_t) (2 * k)], im = buf[(size_t) (2 * k + 1)];
            s.amp[(size_t) k] = std::sqrt (re * re + im * im);
            s.phase[(size_t) k] = std::atan2 (im, re);
        }
        return s;
    }

    // ---- VOCAL: formant-shaped harmonics (formants placed for a 110 Hz voice)
    Spectrum vowel (double f1, double f2, double f3)
    {
        Spectrum s;
        const double f[] = { f1, f2, f3 }, bw[] = { 90.0, 110.0, 150.0 }, g[] = { 1.0, 0.55, 0.3 };
        for (int k = 1; k <= 64; ++k)
        {
            const double hz = 110.0 * k;
            double a = 0.03 / k;   // a little glottal body under the formants
            for (int i = 0; i < 3; ++i) a += g[i] * std::exp (-0.5 * std::pow ((hz - f[i]) / bw[i], 2.0));
            s.amp[(size_t) k] = a;
            s.phase[(size_t) k] = 0.37 * k * k;   // spread phases: lower crest factor
        }
        return s;
    }

    // ---- DIGITAL: stepped, quantised cycles (64 steps, 15 kLevels)
    double crush (double v) { return std::round (std::clamp (v, -1.0, 1.0) * 7.0) / 7.0; }
    double stepPhase (double p) { return std::floor (p * 64.0) / 64.0; }

    Spectrum digital (int which)
    {
        return analyse ([which] (double p)
        {
            const double q = stepPhase (p);
            switch (which)
            {
                case 0:  return crush (1.0 - 2.0 * q);                                         // stepped saw
                case 1:  return q < 0.25 ? 1.0 : q < 0.5 ? 0.0 : q < 0.6 ? -1.0 : 0.0;         // pulse with gaps
                case 2:  return std::round (std::sin (twoPi * q) * 3.0) / 3.0;                 // stair sine
                case 3:  return crush (std::sin (twoPi * q * 5.5) * (1.0 - q));               // sync burst
                default:
                {
                    static const double bits[16] = { 0.9, -0.3, 0.6, -1.0, 0.1, 0.8, -0.7, 0.4,
                                                     -0.2, 1.0, -0.9, 0.3, -0.5, 0.7, -0.1, -0.6 };
                    return crush (bits[(int) (q * 16.0) & 15]);                             // bit-noise cycle
                }
            }
        });
    }

    // ---- ORGAN: drawbars. Footages 16' 5 1/3' 8' 4' 2 2/3' 2' 1 3/5' 1 1/3' 1'
    // as harmonics of 16' (5 1/3' is the 3rd harmonic); ~3 dB per drawbar step
    Spectrum organ (const std::array<int, 9>& bars)
    {
        static const int harmonic[9] = { 1, 3, 2, 4, 6, 8, 10, 12, 16 };
        Spectrum s;
        for (int i = 0; i < 9; ++i)
            if (bars[(size_t) i] > 0)
                s.amp[(size_t) harmonic[i]] += std::pow (10.0, (bars[(size_t) i] - 8) * 3.0 / 20.0);
        return s;
    }

    // ---- NOISE: ever flatter spectra with ever more scrambled phases
    Spectrum fray (double alpha, double spread)
    {
        Spectrum s;
        juce::Random rng (0x5EED);
        for (int k = 1; k <= 700; ++k)
        {
            s.amp[(size_t) k] = std::pow ((double) k, -alpha);
            s.phase[(size_t) k] = -0.5 * juce::MathConstants<double>::pi + spread * twoPi * rng.nextDouble();
        }
        return s;
    }

    struct Banks
    {
        // [bank - 1][frame]
        std::array<std::array<Frame, WaveBanks::kFrames>, WaveBanks::kNumBanks - 1> frames;

        Banks()
        {
            const double v[5][3] = { { 800, 1150, 2900 }, { 400, 1600, 2700 }, { 350, 2300, 3000 },
                                     { 450, 800, 2830 }, { 325, 700, 2530 } };
            const std::array<int, 9> bars[5] = {
                { 8, 0, 6, 0, 4, 0, 0, 0, 0 },   // HOLLOW
                { 8, 4, 8, 4, 0, 0, 0, 0, 0 },   // FLUTE
                { 6, 0, 8, 0, 8, 6, 4, 0, 0 },   // REED
                { 8, 8, 8, 8, 6, 6, 4, 4, 0 },   // FULL
                { 8, 6, 8, 8, 6, 8, 6, 6, 8 } }; // BRIGHT
            const double alpha[5] = { 1.0, 0.8, 0.6, 0.4, 0.2 }, spread[5] = { 0.0, 0.25, 0.5, 0.75, 1.0 };
            for (int f = 0; f < WaveBanks::kFrames; ++f)
            {
                frames[WaveBanks::Vocal - 1][(size_t) f]   = build (vowel (v[f][0], v[f][1], v[f][2]));
                frames[WaveBanks::Digital - 1][(size_t) f] = build (digital (f));
                frames[WaveBanks::Organ - 1][(size_t) f]   = build (organ (bars[f]));
                frames[WaveBanks::Noise - 1][(size_t) f]   = build (fray (alpha[f], spread[f]));
            }
        }
    };

    const Banks& banks()
    {
        static const Banks b;
        return b;
    }

    const char* const frameNames[WaveBanks::kNumBanks][WaveBanks::kFrames] = {
        { "Sine", "Tri", "Square", "Chaos", "Chaos" },   // CLASSIC: 4 shapes at 0, .33, .66, 1
        { "A", "E", "I", "O", "U" },
        { "D1", "D2", "D3", "D4", "D5" },
        { "HOLLOW", "FLUTE", "REED", "FULL", "BRIGHT" },
        { "TONE", "GRIT", "FRAY", "DUST", "NOISE" } };
}

namespace WaveBanks
{
    void warmUp() { banks(); }

    float read (int bank, float position01, double phase01, double phaseInc)
    {
        if (bank <= Classic || bank >= kNumBanks) return 0.0f;
        const auto& fr = banks().frames[(size_t) bank - 1];

        // Mip level: as Oscillator::chaos(), highest harmonic below Nyquist with headroom
        const double lvl = std::log2 (std::max (std::abs (phaseInc), 1.0e-6) * 2048.0) + 1.0;
        const double cl = std::clamp (lvl, 0.0, (double) (kLevels - 1));
        const int l0 = static_cast<int> (cl);
        const int l1 = std::min (l0 + 1, kLevels - 1);
        const float lf = static_cast<float> (cl - l0);

        const float x = std::clamp (position01, 0.0f, 1.0f) * (kFrames - 1);
        const int f0 = std::min (static_cast<int> (x), kFrames - 2);
        const float ff = x - (float) f0;

        auto at = [&] (const Frame& f)
        {
            const float a = f.read (l0, phase01);
            return lf > 0.0f ? a + (f.read (l1, phase01) - a) * lf : a;
        };
        const float a = at (fr[(size_t) f0]);
        return ff > 0.0f ? a + (at (fr[(size_t) f0 + 1]) - a) * ff : a;
    }

    juce::String positionName (int bank, float position01)
    {
        const int b = juce::jlimit (0, kNumBanks - 1, bank);
        const float v = std::clamp (position01, 0.0f, 1.0f);
        // CLASSIC: 4 shapes 0.33 apart; the others: 5 frames 0.25 apart
        const int count = b == Classic ? 4 : kFrames;
        const float pos = b == Classic ? v / 0.33f : v * (kFrames - 1);
        const int lo = juce::jlimit (0, count - 1, static_cast<int> (std::floor (pos)));
        const float frac = pos - static_cast<float> (lo);
        const auto* names = frameNames[b];
        if (lo >= count - 1 || frac < 0.08f) return names[lo];
        if (frac > 0.92f) return names[lo + 1];
        return juce::String (names[lo]) + ">" + names[lo + 1];
    }
}
