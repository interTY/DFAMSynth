#include <map>
// DFAMTests: unit and processor-level tests. Exit code = number of failures.
//   DFAMTests [filter]   runs tests whose name contains filter

#include <JuceHeader.h>
#include "DSP/Resonator.h"
#include "PluginProcessor.h"
#include "Randomizer.h"
#include "PluginEditor.h"
#include "LaneTargets.h"
#include "LfoDivisions.h"
#include "UI/Widgets.h"
#include "Sequencer/Sequencer.h"
#include "DSP/LaneGlide.h"
#include "DSP/DfamReverb.h"
#include "DSP/Wavefolder.h"
#include "DSP/WaveBanks.h"
#include "DSP/Oscillator.h"
#include "UI/Widgets.h"
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <functional>
#include <random>
#include <vector>

static int failures = 0;
static bool currentOk = true;

#define CHECK(cond, ...)                                                    \
    do {                                                                    \
        if (! (cond)) {                                                     \
            ++failures; currentOk = false;                                  \
            std::printf ("    FAIL %s:%d: ", __FILE__, __LINE__);           \
            std::printf (__VA_ARGS__); std::printf ("\n");                  \
        }                                                                   \
    } while (0)

static constexpr double kFs = 48000.0;
static constexpr double kPi = 3.14159265358979323846;
using RM = Resonator::Model;
static const char* modelName (RM m)
{
    static const char* n[] = { "Metal", "Wood", "Glass", "Gong", "String", "Tube" };
    return n[(int) m];
}

// ---- helpers ---------------------------------------------------------------

static std::vector<float> run (Resonator& r, int n, const std::function<float (int)>& in)
{
    std::vector<float> y ((size_t) n);
    for (int i = 0; i < n; ++i) y[(size_t) i] = r.process (in (i));
    return y;
}

static std::vector<float> impulse (Resonator& r, int n)
{
    return run (r, n, [] (int i) { return i == 0 ? 1.0f : 0.0f; });
}

static Resonator make (RM m, float hz, float decay = 1.5f, float tone = 0.6f, float structure = 0.5f)
{
    Resonator r;
    r.prepare (kFs);
    r.setModel (m);
    r.setFrequency (hz);
    r.setDecay (decay);
    r.setTone (tone);
    r.setStructure (structure);
    r.reset();
    return r;
}

// Hann-windowed DFT magnitude of x at frequency f
static double magAt (const std::vector<float>& x, double f)
{
    const size_t n = x.size();
    double re = 0, im = 0;
    const double w = 2 * kPi * f / kFs;
    for (size_t i = 0; i < n; ++i)
    {
        const double win = 0.5 - 0.5 * std::cos (2 * kPi * (double) i / (double) (n - 1));
        re += win * x[i] * std::cos (w * (double) i);
        im -= win * x[i] * std::sin (w * (double) i);
    }
    return std::sqrt (re * re + im * im);
}

// frequency of the strongest component in [lo, hi], refined to ~0.05 %
static double peakIn (const std::vector<float>& x, double lo, double hi)
{
    double best = 0, bestF = lo;
    const double step = (hi - lo) / 400.0;
    for (double f = lo; f <= hi; f += step)
        if (const double m = magAt (x, f); m > best) { best = m; bestF = f; }
    const double fine = step / 20.0;
    for (double f = bestF - step; f <= bestF + step; f += fine)
        if (const double m = magAt (x, f); m > best) { best = m; bestF = f; }
    return bestF;
}

static double db (double ratio) { return 20.0 * std::log10 (std::max (ratio, 1e-30)); }

static bool allFiniteAndBelow (const std::vector<float>& y, float limit, float& peak)
{
    peak = 0;
    for (float v : y)
    {
        if (! std::isfinite (v)) { peak = INFINITY; return false; }
        peak = std::max (peak, std::abs (v));
    }
    return peak < limit;
}

// ---- Task 1: modal models --------------------------------------------------

static const RM modalModels[] = { RM::Metal, RM::Wood, RM::Glass, RM::Gong };

static void modalFundamental()
{
    for (RM m : modalModels)
        for (float f : { 110.0f, 440.0f, 1760.0f })
        {
            auto r = make (m, f);
            const auto y = impulse (r, (int) kFs);
            const double p = peakIn (y, 0.5 * f, 1.5 * f);
            CHECK (std::abs (p / f - 1.0) < 0.01, "%s %.0f Hz: peak at %.1f Hz", modelName (m), f, p);
        }
}

// T60 from the slope of the short-time RMS envelope between -10 and -40 dB
static double measureT60 (const std::vector<float>& y)
{
    const int win = 480;
    std::vector<double> env;
    for (size_t i = 0; i + (size_t) win <= y.size(); i += (size_t) win)
    {
        double s = 0;
        for (int k = 0; k < win; ++k) s += (double) y[i + (size_t) k] * y[i + (size_t) k];
        env.push_back (db (std::sqrt (s / win)));
    }
    const size_t start = 5; // skip the first 50 ms (upper modes)
    const double ref = env[start];
    double t10 = -1, t40 = -1;
    for (size_t i = start; i < env.size(); ++i)
    {
        if (t10 < 0 && env[i] <= ref - 10) t10 = (double) i * win / kFs;
        if (t40 < 0 && env[i] <= ref - 40) { t40 = (double) i * win / kFs; break; }
    }
    if (t10 < 0 || t40 < 0) return -1;
    return (t40 - t10) * 2.0;
}

static void modalDecayT60()
{
    auto r = make (RM::Metal, 440.0f, 1.0f);
    const auto y = impulse (r, (int) (3 * kFs));
    const double t60 = measureT60 (y);
    CHECK (t60 > 0.8 && t60 < 1.2, "Metal decay 1.0 s: measured T60 %.3f s", t60);
}

static void structureHarmonic()
{
    const float f = 220.0f;
    auto r = make (RM::Metal, f, 1.5f, 0.6f, 0.0f);
    const auto y = impulse (r, (int) kFs);
    const double p = peakIn (y, 2.5 * f, 3.5 * f);
    CHECK (std::abs (p / (3.0 * f) - 1.0) < 0.01, "Metal structure 0: 2nd mode at %.1f Hz, want %.1f", p, 3.0 * f);
}

static void stabilitySweep (RM m)
{
    std::mt19937 rng (1);
    std::uniform_real_distribution<float> uni (-1.0f, 1.0f);
    for (float f : { 20.0f, 1000.0f, (float) (0.45 * kFs), 30000.0f })
        for (float d : { 0.05f, 8.0f })
            for (float t : { 0.0f, 1.0f })
                for (float s : { 0.0f, 1.0f })
                {
                    auto r = make (m, f, d, t, s);
                    const auto y = run (r, (int) (3 * kFs), [&] (int) { return uni (rng); });
                    float peak;
                    CHECK (allFiniteAndBelow (y, 8.0f, peak), "%s f=%.0f d=%.2f t=%.0f s=%.0f: peak %g",
                           modelName (m), f, d, t, s, peak);
                }
    // frequency changed every sample
    auto r = make (m, 440.0f, 8.0f, 1.0f, 1.0f);
    std::uniform_real_distribution<float> fr (20.0f, 20000.0f);
    const auto y = run (r, (int) (3 * kFs), [&] (int) { r.setFrequency (fr (rng)); return uni (rng); });
    float peak;
    CHECK (allFiniteAndBelow (y, 8.0f, peak), "%s per-sample frequency changes: peak %g", modelName (m), peak);
}

static void stabilityModal()
{
    for (RM m : modalModels) stabilitySweep (m);
}

// Track pushes the fundamental to 2000 Hz * 4 = 8 kHz: Glass modes above
// 0.45 fs must be muted, not folded back. Check where they would alias to.
static void trackClamp()
{
    const float f = 2000.0f * 4.0f;
    auto r = make (RM::Glass, f);
    const auto y = impulse (r, (int) kFs);
    const double fund = magAt (y, f);
    for (double ratio : { 4.25, 6.63, 9.38 })
    {
        double a = std::fmod (ratio * f, kFs);
        if (a > kFs / 2) a = kFs - a;
        const double rel = db (magAt (y, a) / fund);
        CHECK (rel < -60.0, "Glass at 8 kHz: mode %.2f would alias to %.0f Hz, level %.1f dB", ratio, a, rel);
    }
    float peak;
    CHECK (allFiniteAndBelow (y, 8.0f, peak), "Glass at 8 kHz: peak %g", peak);
}

// ---- Task 2: comb models, switching, levels --------------------------------

static void combFundamental()
{
    for (RM m : { RM::String, RM::Tube })
        for (float f : { 110.0f, 440.0f, 1760.0f })
        {
            auto r = make (m, f);
            const auto y = impulse (r, (int) kFs);
            const double p = peakIn (y, 0.5 * f, 1.5 * f);
            CHECK (std::abs (p / f - 1.0) < 0.01, "%s %.0f Hz: peak at %.1f Hz", modelName (m), f, p);
        }
}

static void tubeOddHarmonics()
{
    const float f = 220.0f;
    auto r = make (RM::Tube, f);
    const auto y = impulse (r, (int) kFs);
    const double even = magAt (y, 2 * f), odd = magAt (y, 3 * f);
    CHECK (db (even / odd) < -20.0, "Tube: 2f is %.1f dB relative to 3f", db (even / odd));
}

// A string has its partials at integer multiples: 2f and 3f present and in tune
static void stringHarmonics()
{
    const float f = 220.0f;
    auto r = make (RM::String, f);
    const auto y = impulse (r, (int) kFs);
    for (int h : { 2, 3 })
    {
        const double p = peakIn (y, (h - 0.3) * f, (h + 0.3) * f);
        CHECK (std::abs (p / (h * f) - 1.0) < 0.01, "String: partial %d at %.1f Hz, want %.1f", h, p, h * f);
        const double rel = db (magAt (y, h * f) / magAt (y, f));
        CHECK (rel > -15.0, "String: partial %d is %.1f dB below the fundamental", h, rel);
    }
}

static void stabilityComb()
{
    for (RM m : { RM::String, RM::Tube }) stabilitySweep (m);
}

// 10 ms decaying noise bursts every 250 ms, like drum hits
static std::vector<float> bursts (int n)
{
    std::mt19937 rng (7);
    std::uniform_real_distribution<float> uni (-1.0f, 1.0f);
    std::vector<float> x ((size_t) n);
    const int period = (int) (0.25 * kFs), len = (int) (0.01 * kFs);
    for (int i = 0; i < n; ++i)
    {
        const int k = i % period;
        x[(size_t) i] = k < len ? uni (rng) * std::exp (-5.0f * (float) k / (float) len) : 0.0f;
    }
    return x;
}

static double rms (const std::vector<float>& y)
{
    double s = 0;
    for (float v : y) s += (double) v * v;
    return std::sqrt (s / (double) y.size());
}

static void levelMatch()
{
    const auto x = bursts ((int) (4 * kFs));
    const double inRms = rms (x);
    std::vector<double> lv;
    for (int mi = 0; mi < 6; ++mi)
    {
        auto r = make ((RM) mi, 440.0f);
        lv.push_back (db (rms (run (r, (int) x.size(), [&] (int i) { return x[(size_t) i]; })) / inRms));
    }
    auto sorted = lv;
    std::sort (sorted.begin(), sorted.end());
    const double median = 0.5 * (sorted[2] + sorted[3]);
    for (int mi = 0; mi < 6; ++mi)
    {
        std::printf ("    %s: %+.1f dB re input\n", modelName ((RM) mi), lv[(size_t) mi]);
        CHECK (std::abs (lv[(size_t) mi] - median) <= 6.0, "%s is %.1f dB from the median", modelName ((RM) mi), lv[(size_t) mi] - median);
    }
    CHECK (std::abs (median) <= 6.0, "median wet level %.1f dB re input (want within 6 dB)", median);
}

static void modelSwitchWhileRinging()
{
    std::mt19937 rng (5);
    std::uniform_real_distribution<float> uni (-0.1f, 0.1f);
    auto r = make (RM::Metal, 330.0f, 2.0f);
    const int step = (int) (0.1 * kFs);
    std::vector<float> y;
    int next = 1;
    for (int i = 0; i < (int) (0.5 * kFs) + 6 * step; ++i)
    {
        if (i >= (int) (0.5 * kFs) && (i - (int) (0.5 * kFs)) % step == 0)
            r.setModel ((RM) (next++ % 6));
        y.push_back (r.process (uni (rng)));
    }
    float peak;
    CHECK (allFiniteAndBelow (y, 8.0f, peak), "switching: peak %g", peak);
    float maxJump = 0;
    for (size_t i = 1; i < y.size(); ++i) maxJump = std::max (maxJump, std::abs (y[i] - y[i - 1]));
    CHECK (maxJump <= 0.5f, "switching: largest sample-to-sample jump %.3f", maxJump);
}

// ---- Task 3: processor integration -----------------------------------------

static const char* resoIds[] = { "resoModel", "resoTune", "resoTrack", "resoDecay", "resoTone", "resoStructure", "resoMix" };

static bool setParam (DFAMSynthAudioProcessor& p, const char* id, float value)
{
    auto* prm = dynamic_cast<juce::RangedAudioParameter*> (p.getAPVTS().getParameter (id));
    if (prm == nullptr) return false;
    prm->setValueNotifyingHost (prm->convertTo0to1 (value));
    return true;
}

static float getParam (DFAMSynthAudioProcessor& p, const char* id)
{
    auto* v = p.getAPVTS().getRawParameterValue (id);
    return v != nullptr ? v->load() : NAN;
}

static std::vector<float> renderProc (DFAMSynthAudioProcessor& p, double seconds)
{
    const int block = 512;
    p.setPlayConfigDetails (0, 2, kFs, block);
    p.prepareToPlay (kFs, block);
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    std::vector<float> out;
    for (int pos = 0; pos < (int) (seconds * kFs); pos += block)
    {
        buf.clear();
        midi.clear();
        p.processBlock (buf, midi);
        for (int i = 0; i < block; ++i) out.push_back (buf.getSample (0, i));
    }
    return out;
}

// sequencer running, no noise (the noise source is seeded from random_device)
static void deterministicPatch (DFAMSynthAudioProcessor& p)
{
    setParam (p, "seqRun", 1.0f);
    setParam (p, "noiseLevel", 0.0f);
    setParam (p, "noiseVcfMod", 0.0f);
}

static void paramsExist()
{
    DFAMSynthAudioProcessor p;
    const float defaults[] = { 0.0f, 220.0f, 1.0f, 1.5f, 0.6f, 0.5f, 0.0f };
    for (int i = 0; i < 7; ++i)
    {
        auto* prm = dynamic_cast<juce::RangedAudioParameter*> (p.getAPVTS().getParameter (resoIds[i]));
        CHECK (prm != nullptr, "parameter %s missing", resoIds[i]);
        if (prm == nullptr) continue;
        const float d = prm->convertFrom0to1 (prm->getDefaultValue());
        CHECK (std::abs (d - defaults[i]) < 1e-3f * std::max (1.0f, defaults[i]), "%s default %g, want %g", resoIds[i], d, defaults[i]);
    }
    auto* dst = dynamic_cast<juce::AudioParameterChoice*> (p.getAPVTS().getParameter ("modDst1"));
    CHECK (dst != nullptr && dst->choices.size() == 21, "modDst1 has %d choices, want 21", dst ? dst->choices.size() : -1);
    if (dst != nullptr && dst->choices.size() == 21)
        CHECK (dst->choices[19] == "Reso Mix", "modDst1[19] is %s", dst->choices[19].toRawUTF8());
}

static void oldStateTurnsResoOff()
{
    DFAMSynthAudioProcessor a;
    juce::MemoryBlock mb;
    a.getStateInformation (mb);
    auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
    CHECK (xml != nullptr, "no state xml");
    if (xml == nullptr) return;
    for (int i = xml->getNumChildElements() - 1; i >= 0; --i)
        if (xml->getChildElement (i)->getStringAttribute ("id").startsWith ("reso"))
            xml->removeChildElement (xml->getChildElement (i), true);
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary (*xml, old);

    DFAMSynthAudioProcessor b;
    CHECK (setParam (b, "resoMix", 0.8f), "resoMix missing");
    b.setStateInformation (old.getData(), (int) old.getSize());
    CHECK (getParam (b, "resoMix") == 0.0f, "after loading an old state resoMix is %g, want 0", getParam (b, "resoMix"));
}

static void mixZeroUnchanged()
{
    DFAMSynthAudioProcessor a, b;
    deterministicPatch (a);
    deterministicPatch (b);
    CHECK (setParam (a, "resoMix", 0.0f) && setParam (b, "resoMix", 0.0f), "resoMix missing");
    CHECK (setParam (b, "resoModel", 3.0f) && setParam (b, "resoDecay", 8.0f), "reso params missing");
    const auto ya = renderProc (a, 2.0), yb = renderProc (b, 2.0);
    size_t diff = 0;
    for (size_t i = 0; i < ya.size(); ++i) if (ya[i] != yb[i]) ++diff;
    CHECK (diff == 0, "Mix 0: %zu of %zu samples differ", diff, ya.size());
    CHECK (rms (ya) > 1e-3, "patch is silent (rms %g)", rms (ya));
}

static void resoAudible()
{
    DFAMSynthAudioProcessor a, b;
    deterministicPatch (a);
    deterministicPatch (b);
    CHECK (setParam (b, "resoMix", 1.0f), "resoMix missing");
    const auto ya = renderProc (a, 2.0), yb = renderProc (b, 2.0);
    std::vector<float> d (ya.size());
    for (size_t i = 0; i < ya.size(); ++i) d[i] = yb[i] - ya[i];
    CHECK (rms (d) > 0.01, "Mix 1 vs 0: difference rms %g", rms (d));
    float peak;
    CHECK (allFiniteAndBelow (yb, 1.5f, peak), "Mix 1: peak %g", peak);
}

// ---- Task 4: Random Beat ---------------------------------------------------

static void randomBeatReso()
{
    int on = 0;
    bool seen[6] = {};
    bool rangesOk = true;
    for (int seed = 1; seed <= 200; ++seed)
    {
        DFAMSynthAudioProcessor p;
        juce::Random rng (seed);
        Randomizer::randomizeBeat (p.getAPVTS(), rng);
        const float mix = getParam (p, "resoMix");
        if (mix <= 0.0f) continue;
        ++on;
        const int model = (int) getParam (p, "resoModel");
        seen[juce::jlimit (0, 5, model)] = true;
        const float tune = getParam (p, "resoTune"), decay = getParam (p, "resoDecay");
        const float maxDecay = (model == 1 || model == 4) ? 4.0f : 2.5f;
        const bool ok = mix >= 0.25f && mix <= 0.6f && tune >= 54.9f && tune <= 1761.0f
                     && decay >= 0.3f && decay <= maxDecay + 1e-3f
                     && getParam (p, "resoTone") >= 0.3f && getParam (p, "resoTone") <= 0.9f
                     && getParam (p, "resoStructure") >= 0.3f && getParam (p, "resoStructure") <= 0.7f
                     && (getParam (p, "resoTrack") == 0.0f || getParam (p, "resoTrack") == 1.0f);
        if (! ok)
        {
            rangesOk = false;
            std::printf ("    seed %d: mix %g model %d tune %g decay %g\n", seed, mix, model, tune, decay);
        }
        if (seed <= 60 && on <= 20)
        {
            setParam (p, "seqRun", 1.0f);
            const auto y = renderProc (p, 2.0);
            float peak;
            CHECK (allFiniteAndBelow (y, 1.5f, peak), "seed %d: peak %g", seed, peak);
        }
    }
    CHECK (on >= 60 && on <= 120, "resonator on in %d of 200 rolls, want 60..120", on);
    for (int m = 0; m < 6; ++m) CHECK (seen[m], "model %s never rolled", modelName ((RM) m));
    CHECK (rangesOk, "values out of range (see above)");
}

// ---- Final review fixes ----------------------------------------------------

// A kick-like one-sided pulse must not leave a DC tail longer than Decay
static void stringNoDcTail()
{
    const float decay = 1.5f;
    auto r = make (RM::String, 1000.0f, decay, 0.6f, 0.5f);
    const int pulse = (int) (0.02 * kFs);
    auto out = run (r, (int) (4 * kFs), [&] (int i) { return i < pulse ? 1.0f : 0.0f; });
    double mean = 0;
    const int a = (int) (2.0 * decay * kFs), b = a + (int) (0.5 * kFs);
    for (int i = a; i < b; ++i) mean += out[(size_t) i];
    mean /= (b - a);
    CHECK (std::abs (mean) < 1e-3, "String 1 kHz: DC %.4f left at %.1f s (Decay %.1f s)", mean, 2.0 * decay, decay);
}

// A drone on the resonator's own pitch: wet output stays at or below full scale
static void sustainedDroneCeiling()
{
    for (int mi = 0; mi < 6; ++mi)
    {
        const float f = 220.0f;
        auto r = make ((RM) mi, f, 8.0f, 1.0f, 0.5f);
        const auto y = run (r, (int) (3 * kFs), [&] (int i) { return 0.5f * (float) std::sin (2 * kPi * f * i / kFs); });
        float peak;
        allFiniteAndBelow (y, 100.0f, peak);
        CHECK (peak <= 1.0f, "%s drone at its pitch: peak %.3f (> 0 dBFS)", modelName ((RM) mi), peak);
    }
}

// Editor fit: only a physical work area (JUCE on a non-per-monitor-aware
// thread, i.e. our standalone) is divided by the display scale
static void editorFitScale()
{
    using E = DFAMSynthAudioProcessorEditor;
    const double hostDpiAware = E::fitScale ({ 0, 0, 1920, 1040 }, 2.0, false);   // 4K @ 200 %, logical
    const double want = std::min (1.0, (1040.0 - 70.0) / E::designHeight);   // 992 px tall: a touch under 1 on 1080p
    CHECK (std::abs (hostDpiAware - want) < 1e-9, "4K@200%% in a DPI-aware host: scale %.3f, want %.3f", hostDpiAware, want);
    const double standalone = E::fitScale ({ 0, 0, 2560, 1392 }, 1.5, true);      // 1440p @ 150 %, physical
    CHECK (standalone > 0.85 && standalone < 0.92, "1440p@150%% physical: scale %.3f, want ~0.89", standalone);
    const double tiny = E::fitScale ({ 0, 0, 600, 400 }, 1.0, false);
    CHECK (std::abs (tiny - 0.5) < 1e-9, "600x400: scale %.3f, want the 0.5 floor", tiny);
}


// ---- Free lanes: Task 1 ------------------------------------------------------

static void laneParamsExist()
{
    DFAMSynthAudioProcessor p;
    auto& st = p.getAPVTS();
    CHECK (LaneTargets::table.size() == 37, "table size %d", (int) LaneTargets::table.size());
    CHECK (LaneTargets::indexOf ("filterCutoff") == 13, "filterCutoff index %d", LaneTargets::indexOf ("filterCutoff"));
    CHECK (LaneTargets::indexOf ("tempo") == -1 && LaneTargets::indexOf ("") == -1, "tempo / empty must not be targets");
    for (int L = 1; L <= 5; ++L)
        for (int s = 1; s <= 8; ++s)
        {
            const juce::String id = "lane" + juce::String (L) + "_" + juce::String (s);
            auto* prm = dynamic_cast<juce::RangedAudioParameter*> (st.getParameter (id));
            CHECK (prm != nullptr, "%s missing", id.toRawUTF8());
            if (prm == nullptr) continue;
            const auto& r = prm->getNormalisableRange();
            CHECK (r.start == -1.0f && r.end == 1.0f, "%s range %g..%g", id.toRawUTF8(), r.start, r.end);
            CHECK (std::abs (prm->convertFrom0to1 (prm->getDefaultValue())) < 1e-6f, "%s default not 0", id.toRawUTF8());
        }
    const int want[] = { LaneTargets::indexOf ("vco1Wave"), LaneTargets::indexOf ("ringModFreq"), 0, 0, 0 };
    for (int L = 1; L <= 5; ++L)
    {
        const juce::String id = "laneTarget" + juce::String (L);
        auto* c = dynamic_cast<juce::AudioParameterChoice*> (st.getParameter (id));
        CHECK (c != nullptr && c->choices.size() == 37, "%s missing or wrong size", id.toRawUTF8());
        if (c != nullptr) CHECK (c->getIndex() == want[L - 1], "%s default %d want %d", id.toRawUTF8(), c->getIndex(), want[L - 1]);
        CHECK (st.getParameter ("laneGlide" + juce::String (L)) != nullptr, "laneGlide%d missing", L);
    }
    CHECK (st.getParameter ("pitchGlide") != nullptr && st.getParameter ("panGlide") != nullptr, "pitch/pan glide missing");
    for (auto* gone : { "glide", "seqWave_1", "seqRingMod_1", "seqDelayPitch_1" })
        CHECK (st.getParameter (gone) == nullptr, "%s still exists", gone);
    for (size_t i = 1; i < LaneTargets::table.size(); ++i)
        CHECK (dynamic_cast<juce::AudioParameterFloat*> (st.getParameter (LaneTargets::table[i].paramId)) != nullptr,
               "target %s is not a float parameter", LaneTargets::table[i].paramId);
}

static void oldStateLoadsSafely()
{
    DFAMSynthAudioProcessor a;
    juce::MemoryBlock mb;
    a.getStateInformation (mb);
    auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
    CHECK (xml != nullptr, "no state xml");
    if (xml == nullptr) return;
    auto addParam = [&] (const char* id, const char* value)
    {
        auto* e = xml->createNewChildElement ("PARAM");
        e->setAttribute ("id", id);
        e->setAttribute ("value", value);
    };
    addParam ("glide", "0.9");
    addParam ("seqWave_1", "0.3");
    addParam ("seqDelayPitch_3", "12");
    const char* bad[] = { "999", "-5", "nan" };
    for (int L = 1; L <= 3; ++L)
        for (auto* e : xml->getChildIterator())
            if (e->getStringAttribute ("id") == "laneTarget" + juce::String (L))
                e->setAttribute ("value", bad[L - 1]);
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary (*xml, old);

    DFAMSynthAudioProcessor b;
    b.setStateInformation (old.getData(), (int) old.getSize());
    deterministicPatch (b);
    const auto y = renderProc (b, 2.0);
    float peak;
    CHECK (allFiniteAndBelow (y, 1.5f, peak), "after loading a broken old state: peak %g", peak);
    for (int L = 1; L <= 3; ++L)
    {
        const float t = getParam (b, ("laneTarget" + juce::String (L)).toRawUTF8());
        CHECK (t >= 0.0f && t <= (float) (LaneTargets::table.size() - 1) && t == std::floor (t), "laneTarget%d = %g after load", L, t);
    }
}

// ---- Free lanes: Task 2 (LaneGlide) ----------------------------------------

static void glideZeroJumps()
{
    LaneGlide g;
    g.reset (0.0f);
    g.setTarget (1.0f, 0.0f, 1000.0);
    const float v = g.process();
    CHECK (v == 1.0f, "glide 0: first sample %g, want 1", v);
}

static void glideFullReachesAtStepEnd()
{
    LaneGlide g;
    g.reset (0.0f);
    g.setTarget (1.0f, 1.0f, 1000.0);
    float v = 0;
    for (int i = 0; i < 500; ++i) v = g.process();
    CHECK (std::abs (v - 0.5f) < 0.01f, "half way: %g, want 0.5", v);
    for (int i = 0; i < 500; ++i) v = g.process();
    CHECK (std::abs (v - 1.0f) < 1e-6f, "end of step: %g, want 1", v);
    for (int i = 0; i < 200; ++i) v = g.process();
    CHECK (v == 1.0f, "after the step: %g, want 1", v);
}

static void glideRetargetFromCurrent()
{
    LaneGlide g;
    g.reset (0.0f);
    g.setTarget (1.0f, 0.5f, 1000.0);
    float v = 0;
    for (int i = 0; i < 250; ++i) v = g.process();
    CHECK (std::abs (v - 0.5f) < 0.01f, "quarter step at glide 0.5: %g, want 0.5", v);
    g.setTarget (-1.0f, 0.5f, 1000.0);
    v = g.process();
    CHECK (std::abs (v - 0.5f) < 0.01f, "retarget jumped to %g", v);
    for (int i = 0; i < 500; ++i) v = g.process();
    CHECK (std::abs (v + 1.0f) < 1e-6f, "after the ramp: %g, want -1", v);
    g.setTarget (-1.0f, 0.5f, 1000.0);
    v = g.process();
    CHECK (v == -1.0f, "same target again: %g", v);
}

// ---- Free lanes: Task 3 (processor) ----------------------------------------

static std::vector<float> renderBlocks (DFAMSynthAudioProcessor& p, double seconds, int block, bool prepare = true)
{
    if (prepare)
    {
        p.setPlayConfigDetails (0, 2, kFs, block);
        p.prepareToPlay (kFs, block);
    }
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    std::vector<float> out;
    for (int pos = 0; pos < (int) (seconds * kFs); pos += block)
    {
        buf.clear();
        midi.clear();
        p.processBlock (buf, midi);
        for (int i = 0; i < block; ++i) out.push_back (buf.getSample (0, i));
    }
    return out;
}

static void setNorm (DFAMSynthAudioProcessor& p, const char* id, float norm)
{
    if (auto* prm = p.getAPVTS().getParameter (id)) prm->setValueNotifyingHost (norm);
}

static float normOf (DFAMSynthAudioProcessor& p, const char* id)
{
    auto* prm = dynamic_cast<juce::RangedAudioParameter*> (p.getAPVTS().getParameter (id));
    return prm != nullptr ? prm->convertTo0to1 (getParam (p, id)) : NAN;
}

static void setLane (DFAMSynthAudioProcessor& p, int lane, const char* target, std::initializer_list<float> steps)
{
    setParam (p, LaneTargets::targetParamId (lane).toRawUTF8(), (float) juce::jmax (0, LaneTargets::indexOf (target)));
    int i = 0;
    for (int s = 0; s < 16; ++s)
        setParam (p, LaneTargets::stepParamId (lane, s).toRawUTF8(), *(steps.begin() + (i++ % (int) steps.size())));
}

// 60 BPM, 1x: one step = 0.5 s
static void slowClock (DFAMSynthAudioProcessor& p)
{
    setParam (p, "tempo", 60.0f);
    setParam (p, "tempoMult", 2.0f);
}

static std::vector<float> slice (const std::vector<float>& y, double t0, double t1)
{
    return std::vector<float> (y.begin() + (long) (t0 * kFs), y.begin() + (long) (t1 * kFs));
}

static double brightness (const std::vector<float>& y)
{
    double e = 0, d = 0;
    for (size_t i = 1; i < y.size(); ++i) { e += (double) y[i] * y[i]; d += (double) (y[i] - y[i - 1]) * (y[i] - y[i - 1]); }
    return e > 0 ? d / e : 0;
}

static void zeroStepsUnchanged()
{
    DFAMSynthAudioProcessor a, b;
    deterministicPatch (a);
    deterministicPatch (b);
    for (int l = 0; l < 5; ++l) setLane (a, l, "", { 0.0f });
    const char* t[] = { "filterCutoff", "vco1Freq", "delayMix", "resoTune", "lfoRate" };
    for (int l = 0; l < 5; ++l) setLane (b, l, t[l], { 0.0f });
    const auto ya = renderProc (a, 2.0), yb = renderProc (b, 2.0);
    size_t diff = 0;
    for (size_t i = 0; i < ya.size(); ++i) if (ya[i] != yb[i]) ++diff;
    CHECK (diff == 0, "all steps 0: %zu of %zu samples differ from no targets", diff, ya.size());
}

static void cleanVoice (DFAMSynthAudioProcessor& p)
{
    deterministicPatch (p);
    slowClock (p);
    setParam (p, "seqPitchMod", 1.0f);   // OFF
    setParam (p, "drone", 1.0f);
    setParam (p, "vco1EgAmt", 0.0f);
    setParam (p, "vco2EgAmt", 0.0f);
    setParam (p, "vco1Level", 1.0f);
    setParam (p, "vco2Level", 0.0f);
    setParam (p, "subLevel", 0.0f);
    setParam (p, "fmAmount", 0.0f);
    setNorm (p, "filterCutoff", 1.0f);
    setParam (p, "filterRes", 0.0f);
    for (auto* id : { "resoMix", "delayMix", "reverbMix", "ringModMix" }) setParam (p, id, 0.0f);
    for (int l = 0; l < 5; ++l) setLane (p, l, "", { 0.0f });
}

static void laneMovesBlockLevelTarget()
{
    DFAMSynthAudioProcessor p;
    cleanVoice (p);
    setParam (p, "vco1Freq", 0.0f);
    setLane (p, 0, "vco1Freq", { 0.0f, 0.25f });   // +12 st on even steps
    const auto y = renderProc (p, 2.0);
    const double f1 = peakIn (slice (y, 0.1, 0.4), 30, 1000), f2 = peakIn (slice (y, 0.6, 0.9), 30, 1000);
    const double st1 = 12 * std::log2 (f1 / 65.41), st2 = 12 * std::log2 (f2 / 65.41);
    CHECK (std::abs (st1) < 0.3, "step 1 pitch %.2f st, want 0 (the knob)", st1);
    CHECK (std::abs (st2 - 12.0) < 0.3, "step 2 pitch %.2f st, want +12", st2);
}

static void laneCutoffPerStep()
{
    DFAMSynthAudioProcessor p;
    cleanVoice (p);
    setParam (p, "vco1Wave", 0.66f);   // square: harmonics for the filter to remove
    setNorm (p, "filterCutoff", 0.5f);
    setLane (p, 0, "filterCutoff", { -0.5f, 0.5f });
    const auto y = renderProc (p, 2.0);
    const double b1 = brightness (slice (y, 0.1, 0.4)), b2 = brightness (slice (y, 0.6, 0.9));
    CHECK (b2 > 4.0 * b1, "cutoff lane: brightness step 1 %.5f, step 2 %.5f (want > 4x)", b1, b2);
}

static void laneClampAtExtremes()
{
    for (auto* id : { "resoTune", "resoDecay", "filterCutoff", "delayFeedback", "drive" })
        for (int dir = 0; dir < 2; ++dir)
        {
            DFAMSynthAudioProcessor p;
            deterministicPatch (p);
            setParam (p, "resoMix", 0.5f);
            setNorm (p, id, dir == 0 ? 1.0f : 0.0f);
            for (int l = 0; l < 5; ++l) setLane (p, l, id, { dir == 0 ? 1.0f : -1.0f });
            const auto y = renderProc (p, 1.0);
            float peak;
            CHECK (allFiniteAndBelow (y, 2.0f, peak), "%s at %s with all lanes pushing out: peak %g", id, dir == 0 ? "max" : "min", peak);
        }
}

static void laneGlideIsGradual()
{
    DFAMSynthAudioProcessor p;
    cleanVoice (p);
    setNorm (p, "filterCutoff", 0.4f);
    setLane (p, 0, "filterCutoff", { 0.0f, 0.5f });
    setParam (p, "laneGlide1", 1.0f);
    renderBlocks (p, 0.75, 64);   // middle of step 2
    const float v = p.getLaneDisplayValue (0), base = normOf (p, "filterCutoff");
    CHECK (std::abs (v - (base + 0.25f)) < 0.05f, "glide 1, mid step: display %g, want ~%g", v, base + 0.25f);
}

static void laneHoldsWhenStopped()
{
    DFAMSynthAudioProcessor p;
    cleanVoice (p);
    setNorm (p, "filterCutoff", 0.4f);
    setLane (p, 0, "filterCutoff", { 0.0f, 0.5f });
    renderBlocks (p, 0.75, 64);
    const float atStop = p.getLaneDisplayValue (0);
    CHECK (atStop >= 0.0f, "lane 1 on cutoff shows no value (%g)", atStop);
    setParam (p, "seqRun", 0.0f);
    renderBlocks (p, 0.5, 64, false);
    const float later = p.getLaneDisplayValue (0);
    CHECK (std::abs (later - atStop) < 1e-4f, "stopped: %g -> %g, want held", atStop, later);
    CHECK (std::abs (later - normOf (p, "filterCutoff")) > 0.4f, "held value %g is the knob, not the step", later);
    CHECK (p.getLaneDisplayValue (1) < 0.0f, "lane 2 has no target: display %g, want -1", p.getLaneDisplayValue (1));
}

static void pitchGlideNotExtreme()
{
    DFAMSynthAudioProcessor p;
    cleanVoice (p);
    setParam (p, "drone", 0.0f);
    setNorm (p, "vcaDecay", 1.0f);
    setParam (p, "seqPitchMod", 0.0f);
    setParam (p, "pitchGlide", 0.5f);   // arrives half way through the step
    for (int s = 1; s <= 8; ++s) setParam (p, ("seqPitch" + juce::String (s)).toRawUTF8(), (s % 2 == 0) ? 12.0f : 0.0f);
    setParam (p, "scaleType", 0.0f);
    const auto y = renderProc (p, 1.0);
    const double f = peakIn (slice (y, 0.8, 0.99), 30, 1000);
    const double st = 12 * std::log2 (f / 65.41);
    CHECK (std::abs (st - 12.0) < 0.5, "pitch glide 0.5: second half of step 2 at %.2f st, want +12", st);
}

// ---- Free lanes: Task 4 (assignment + editor) ------------------------------

static void laneAssign()
{
    DFAMSynthAudioProcessor p;
    auto& st = p.getAPVTS();
    CHECK (LaneTargets::assign (st, 2, "filterCutoff") && getParam (p, "laneTarget3") == 13.0f,
           "assign cutoff to lane 3: target %g", getParam (p, "laneTarget3"));
    CHECK (! LaneTargets::assign (st, 2, "tempo") && getParam (p, "laneTarget3") == 13.0f, "tempo must be refused");
    CHECK (! LaneTargets::assign (st, 7, "filterCutoff"), "lane 8 does not exist");
    LaneTargets::clear (st, 2);
    CHECK (getParam (p, "laneTarget3") == 0.0f, "cleared lane 3: target %g", getParam (p, "laneTarget3"));

    const char* t[] = { "filterCutoff", "resoTune", "delayMix", "vco2Freq", "lfoRate" };
    for (int l = 0; l < 5; ++l) LaneTargets::assign (st, l, t[l]);
    deterministicPatch (p);
    renderProc (p, 0.2);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    CHECK (ed != nullptr, "no editor");
    if (ed != nullptr) ed->setSize (ed->getWidth(), ed->getHeight());
}

// ---- Free lanes: Task 5 (Random Beat / Groove) -----------------------------

static void checkLaneRolls (bool beat, int seeds, int (&counts)[3], int& rendered)
{
    static const juce::StringArray subset { "filterCutoff", "filterRes", "resoDecay", "resoTone", "resoMix", "delayMix",
                                            "delayFeedback", "fmAmount", "vco2Freq", "noiseLevel", "vco1Wave", "ringModFreq" };
    for (int seed = 1; seed <= seeds; ++seed)
    {
        DFAMSynthAudioProcessor p;
        for (int l = 0; l < 5; ++l) setLane (p, l, "filterCutoff", { 0.9f });
        juce::Random rng (seed);
        if (beat) Randomizer::randomizeBeat (p.getAPVTS(), rng);
        else      Randomizer::randomizeGroove (p.getAPVTS(), rng);
        int n = 0;
        juce::Array<int> used;
        for (int l = 0; l < 3; ++l)   // L4/L5 belong to the sound recipe
        {
            const int t = (int) getParam (p, LaneTargets::targetParamId (l).toRawUTF8());
            float maxAbs = 0;
            for (int s = 0; s < 8; ++s) maxAbs = std::max (maxAbs, std::abs (getParam (p, LaneTargets::stepParamId (l, s).toRawUTF8())));
            if (t == 0)
            {
                CHECK (maxAbs == 0.0f, "%s seed %d: lane %d has no target but steps up to %g", beat ? "beat" : "groove", seed, l + 1, maxAbs);
                continue;
            }
            ++n;
            CHECK (! used.contains (t), "%s seed %d: target %d used twice", beat ? "beat" : "groove", seed, t);
            used.add (t);
            CHECK (subset.contains (LaneTargets::table[(size_t) t].paramId), "%s seed %d: target %s not in the curated set",
                   beat ? "beat" : "groove", seed, LaneTargets::table[(size_t) t].paramId);
            CHECK (maxAbs <= 0.3001f, "%s seed %d: lane %d steps up to %g", beat ? "beat" : "groove", seed, l + 1, maxAbs);
        }
        CHECK (n <= 2, "%s seed %d: %d lanes have targets", beat ? "beat" : "groove", seed, n);
        ++counts[juce::jlimit (0, 2, n)];
        if (rendered < 10 && n > 0)
        {
            ++rendered;
            setParam (p, "seqRun", 1.0f);
            const auto y = renderProc (p, 2.0);
            float peak;
            CHECK (allFiniteAndBelow (y, 1.5f, peak), "%s seed %d: peak %g", beat ? "beat" : "groove", seed, peak);
        }
    }
}

static void randomBeatLanes()
{
    int beat[3] = {}, groove[3] = {}, rendered = 0;
    checkLaneRolls (true, 200, beat, rendered);
    checkLaneRolls (false, 50, groove, rendered);
    for (int k = 0; k < 3; ++k)
        CHECK (beat[k] >= 20, "Random Beat: %d targets in %d of 200 rolls, want >= 20", k, beat[k]);
    CHECK (groove[0] > 0 && groove[1] + groove[2] > 0, "Random Groove: rolls %d/%d/%d", groove[0], groove[1], groove[2]);
}

// ---- Final review fixes (free lanes) ---------------------------------------

// A lane jumping a level knob at a step must not click
static void laneLevelNoClick()
{
    DFAMSynthAudioProcessor p;
    cleanVoice (p);
    setParam (p, "vco1Wave", 0.0f);   // sine: smooth signal, so any jump shows
    setLane (p, 0, "vco1Level", { 0.0f, -1.0f });
    const auto y = renderProc (p, 2.0);
    float maxJump = 0, peak = 0;
    size_t at = 0;
    for (size_t i = (size_t) (0.01 * kFs); i < y.size(); ++i) { if (std::abs (y[i] - y[i - 1]) > maxJump) { maxJump = std::abs (y[i] - y[i - 1]); at = i; } peak = std::max (peak, std::abs (y[i])); }
    if (maxJump >= 0.05f * peak) std::printf ("    max jump at sample %zu (%.4f s): %g -> %g\n", at, at / kFs, y[at - 1], y[at]);
    CHECK (peak > 0.05f, "voice silent (peak %g)", peak);
    CHECK (maxJump < 0.05f * peak, "level lane: sample jump %g (peak %g), want < 5 %% of peak", maxJump, peak);
}

// AUTO re-rolls of a free lane stay moderate (the manual RND keeps the full range)
static void autoFreeLaneModerate()
{
    DFAMSynthAudioProcessor p;
    juce::Random rng (7);
    float maxAbs = 0;
    for (int n = 0; n < 50; ++n)
    {
        Randomizer::autoRandomizeFreeLane (p.getAPVTS(), 2, rng);
        for (int s = 0; s < 8; ++s) maxAbs = std::max (maxAbs, std::abs (getParam (p, LaneTargets::stepParamId (2, s).toRawUTF8())));
    }
    CHECK (maxAbs <= 0.3001f && maxAbs > 0.2f, "auto re-roll steps up to %g, want within 0.3", maxAbs);
}

// Random Groove never puts an (unquantised) pitch target on a lane
static void grooveNoVco2FreqLane()
{
    int found = 0;
    for (int seed = 1; seed <= 300; ++seed)
    {
        DFAMSynthAudioProcessor p;
        juce::Random rng (seed);
        Randomizer::randomizeGroove (p.getAPVTS(), rng);
        for (int l = 0; l < 5; ++l)
            if ((int) getParam (p, LaneTargets::targetParamId (l).toRawUTF8()) == LaneTargets::indexOf ("vco2Freq")) ++found;
    }
    CHECK (found == 0, "Random Groove put VCO2 FREQ on a lane %d times in 300 rolls", found);
}

// ---- Lane lengths (polymeter) ----------------------------------------------

static void lanePositions()
{
    auto seq = [] (int len, int dir, int n)
    {
        juce::String r;
        for (int t = 0; t < n; ++t) r << Sequencer::lanePosition (t, len, dir) << (t + 1 < n ? "," : "");
        return r;
    };
    struct C { int len, dir, n; const char* want; };
    const C cases[] = {
        { 3, 0, 4, "0,1,2,0" }, { 3, 1, 4, "0,2,1,0" }, { 3, 2, 6, "0,1,2,1,0,1" }, { 1, 2, 2, "0,0" },
        { 1, 0, 3, "0,0,0" }, { 1, 1, 3, "0,0,0" }, { 8, 2, 16, "0,1,2,3,4,5,6,7,6,5,4,3,2,1,0,1" },
        { 16, 0, 17, "0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,0" }, { 8, 1, 9, "0,7,6,5,4,3,2,1,0" },
    };
    for (auto& c : cases)
    {
        const auto got = seq (c.len, c.dir, c.n);
        CHECK (got == c.want, "len %d dir %d: %s, want %s", c.len, c.dir, got.toRawUTF8(), c.want);
    }
    CHECK (Sequencer::lanePosition (5, 0, 0) == 0 && Sequencer::lanePosition (-3, 4, 0) == 0, "bad lengths/ticks must clamp");
}

static void lanePositionsFromHostTick()
{
    for (int dir : { 0, 1, 2 })
    {
        Sequencer s;
        s.prepare (kFs);
        s.setDirection (dir);
        s.setRunning (true);
        for (int k = 0; k <= 40; ++k)
        {
            s.processHost ((double) k + 0.25);
            CHECK (s.getTick() == k, "dir %d: host step %d gives tick %lld", dir, k, s.getTick());
        }
    }
}

static void laneLengthParams()
{
    DFAMSynthAudioProcessor p;
    auto& st = p.getAPVTS();
    for (auto* id : { "lenPitch", "lenVel", "lenPan", "laneLen1", "laneLen5" })
    {
        auto* prm = dynamic_cast<juce::RangedAudioParameter*> (st.getParameter (id));
        CHECK (prm != nullptr, "%s missing", id);
        if (prm != nullptr)
            CHECK (prm->convertFrom0to1 (prm->getDefaultValue()) == 8.0f && prm->getNormalisableRange().start == 1.0f
                   && prm->getNormalisableRange().end == 16.0f, "%s range/default wrong", id);
    }
    CHECK (std::abs (getParam (p, "seqVel16") - 0.8f) < 1e-6f && getParam (p, "seqPitch16") == 0.0f
           && getParam (p, "seqPan16") == 0.0f && getParam (p, "lane5_16") == 0.0f, "step 16 params missing or wrong default");
    CHECK (LaneTargets::lenParamId (2) == "laneLen3", "lenParamId");
}

static void polymeterCutoff()
{
    DFAMSynthAudioProcessor p;
    cleanVoice (p);
    setParam (p, "vco1Wave", 0.66f);
    setNorm (p, "filterCutoff", 0.5f);
    setLane (p, 0, "filterCutoff", { -0.5f, 0.5f, 0.5f });
    setParam (p, "laneLen1", 3.0f);
    const auto y = renderProc (p, 4.6);
    double b[9];
    for (int k = 0; k < 9; ++k) b[k] = brightness (slice (y, k * 0.5 + 0.1, k * 0.5 + 0.4));
    for (int k = 0; k < 9; ++k)
    {
        const bool dark = k % 3 == 0;
        const double other = dark ? b[k + 1 < 9 ? k + 1 : k - 1] : b[(k / 3) * 3];
        CHECK (dark ? b[k] * 4 < other : b[k] > 4 * other, "step %d brightness %.5f vs %.5f (len 3 pattern)", k + 1, b[k], other);
    }
}

static void shrinkLengthWhilePlaying()
{
    DFAMSynthAudioProcessor p;
    cleanVoice (p);
    setParam (p, "tempo", 240.0f);   // 0.125 s per step
    setLane (p, 0, "filterCutoff", { 0.2f, -0.2f });
    setParam (p, "laneLen1", 16.0f);
    renderBlocks (p, 1.5, 64);       // past step 12
    setParam (p, "laneLen1", 4.0f);
    const auto y = renderBlocks (p, 1.0, 64, false);
    float peak;
    CHECK (allFiniteAndBelow (y, 2.0f, peak), "after shrinking: peak %g", peak);
    CHECK (p.getLanePosition (4) >= 0 && p.getLanePosition (4) < 4, "L1 position %d after length 4", p.getLanePosition (4));   // rows: pitch, vel, prob, pan, L1..
}

// ---- Delay sync --------------------------------------------------------------

// One short hit through a 100 % wet, no-feedback delay; returns the echo time in seconds
static double echoTime (float tempo, int div, int rateIdx = 2)
{
    DFAMSynthAudioProcessor p;
    deterministicPatch (p);
    setParam (p, "seqRun", 0.0f);
    setParam (p, "tempo", tempo);
    setParam (p, "tempoMult", (float) rateIdx);
    setParam (p, "vcaDecay", 10.0f);
    setParam (p, "filterCutoff", 5000.0f);
    for (auto* id : { "resoMix", "reverbMix", "ringModMix" }) setParam (p, id, 0.0f);
    setParam (p, "delayMix", 1.0f);
    setParam (p, "delayFeedback", 0.0f);
    setParam (p, "delaySync", 1.0f);
    setParam (p, "delayDiv", (float) div);
    p.setPlayConfigDetails (0, 2, kFs, 512);
    p.prepareToPlay (kFs, 512);
    p.triggerManual();
    const auto y = renderBlocks (p, 2.5, 512, false);
    float hit = 0;
    for (size_t i = 0; i < (size_t) (0.05 * kFs); ++i) hit = std::max (hit, std::abs (y[i]));
    for (size_t i = (size_t) (0.08 * kFs); i < y.size(); ++i)
        if (std::abs (y[i]) > 0.3f * hit) return (double) i / kFs;
    return -1.0;
}

static void delaySyncTime()
{
    // choices: 0 1/32, 1 1/16T, 2 1/16, 3 1/16D, 4 1/8T, 5 1/8, 6 1/8D, 7 1/4T, 8 1/4, 9 1/4D, 10 1/2
    const double a = echoTime (120.0f, 6), b = echoTime (100.0f, 6), c = echoTime (120.0f, 8);
    CHECK (std::abs (a - 0.375) < 0.004, "1/8D at 120 BPM: echo at %.4f s, want 0.375", a);
    CHECK (std::abs (b - 0.45) < 0.004, "1/8D at 100 BPM: echo at %.4f s, want 0.45", b);
    CHECK (std::abs (c - 0.5) < 0.004, "1/4 at 120 BPM: echo at %.4f s, want 0.5", c);
}

static void delaySyncIgnoresRate()
{
    const double a = echoTime (120.0f, 6, 3);
    CHECK (std::abs (a - 0.375) < 0.004, "RATE 2x: echo at %.4f s, want 0.375 (song tempo, not RATE)", a);
}

static void delaySyncClamp()
{
    const double a = echoTime (30.0f, 10);   // 1/2 at 30 BPM = 4 s > buffer
    CHECK (a > 1.5 && a <= 2.05, "1/2 at 30 BPM: echo at %.4f s, want clamped to ~2 s", a);
}

// ---- Reverb (PLATE / GATE) -------------------------------------------------

static void runReverb (DfamReverb& r, const std::vector<float>& in, std::vector<float>& L, std::vector<float>& R)
{
    L.assign (in.size(), 0.0f);
    R.assign (in.size(), 0.0f);
    const int block = 256;
    for (size_t pos = 0; pos < in.size(); pos += block)
    {
        const int n = (int) std::min ((size_t) block, in.size() - pos);
        r.process (in.data() + pos, in.data() + pos, L.data() + pos, R.data() + pos, n);
    }
}

static DfamReverb makeReverb (int mode, float size)
{
    DfamReverb r;
    r.prepare (kFs);
    r.setMode (mode);
    r.setSize (size);
    r.reset();
    return r;
}

static void reverbDecayGrowsWithSize()
{
    double rt[2];
    const float sizes[] = { 0.1f, 0.9f };
    for (int k = 0; k < 2; ++k)
    {
        auto r = makeReverb (0, sizes[k]);
        std::vector<float> in ((size_t) (10 * kFs), 0.0f), L, R;
        in[0] = 1.0f;
        runReverb (r, in, L, R);
        std::vector<float> m (L.size());
        for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (L[i] + R[i]);
        rt[k] = measureT60 (m);
    }
    CHECK (rt[0] > 0.05 && rt[0] < 1.0, "plate size 0.1: RT60 %.2f s, want < 1", rt[0]);
    CHECK (rt[1] > 3.0, "plate size 0.9: RT60 %.2f s, want > 3", rt[1]);
}

static void reverbStereo()
{
    auto r = makeReverb (0, 0.6f);
    std::vector<float> in ((size_t) (2 * kFs), 0.0f), L, R;
    in[0] = 1.0f;
    runReverb (r, in, L, R);
    double lr = 0, ll = 0, rr = 0;
    for (size_t i = (size_t) (0.05 * kFs); i < L.size(); ++i) { lr += (double) L[i] * R[i]; ll += (double) L[i] * L[i]; rr += (double) R[i] * R[i]; }
    const double corr = lr / std::sqrt (ll * rr + 1e-30);
    CHECK (ll > 1e-6 && rr > 1e-6, "reverb silent");
    CHECK (std::abs (corr) < 0.5, "tail L/R correlation %.2f, want < 0.5", corr);
}

static void reverbStableLong()
{
    auto r = makeReverb (0, 1.0f);
    std::mt19937 rng (5);
    std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    std::vector<float> in ((size_t) (60 * kFs));
    for (size_t i = 0; i < in.size(); ++i) in[i] = ((i / (size_t) kFs) % 3 == 0) ? 0.5f * u (rng) : 0.0f;   // 1 s of noise every 3 s
    std::vector<float> L, R;
    runReverb (r, in, L, R);
    float peakL, peakR;
    const bool ok = allFiniteAndBelow (L, 4.0f, peakL) & allFiniteAndBelow (R, 4.0f, peakR);
    CHECK (ok, "size 1, 60 s of noise bursts: peaks %g / %g", peakL, peakR);
}

static double windowRms (const std::vector<float>& y, double t0, double t1)
{
    double s = 0; size_t n = 0;
    for (size_t i = (size_t) (t0 * kFs); i < (size_t) (t1 * kFs) && i < y.size(); ++i, ++n) s += (double) y[i] * y[i];
    return n ? std::sqrt (s / (double) n) : 0.0;
}

static void gateCutsTail()
{
    const float size = 0.3f;
    auto r = makeReverb (1, size);
    const double hold = DfamReverb::gateHoldSeconds (size);
    std::vector<float> in ((size_t) (2 * kFs), 0.0f), L, R;
    for (size_t i = 0; i < (size_t) (0.01 * kFs); ++i) in[i] = 0.5f * (float) std::sin (2 * kPi * 200.0 * (double) i / kFs);
    runReverb (r, in, L, R);
    const double during = windowRms (L, 0.03, hold - 0.03), after = windowRms (L, hold + 0.05, hold + 0.15);
    CHECK (during > 1e-4, "gate: no reverb while open (%g)", during);
    CHECK (db (after / std::max (during, 1e-30)) < -40.0, "gate: tail after close %.1f dB re open, want < -40", db (after / std::max (during, 1e-30)));
    CHECK (hold > 0.07 && DfamReverb::gateHoldSeconds (1.0f) < 0.65, "gate hold range %.3f..%.3f", DfamReverb::gateHoldSeconds (0.0f), DfamReverb::gateHoldSeconds (1.0f));
}

static void gateHoldsOnSustain()
{
    auto r = makeReverb (1, 0.2f);
    std::vector<float> in ((size_t) (2 * kFs)), L, R;
    for (size_t i = 0; i < in.size(); ++i) in[i] = 0.3f * (float) std::sin (2 * kPi * 110.0 * (double) i / kFs);
    runReverb (r, in, L, R);
    const double mean = windowRms (L, 0.3, 2.0);
    double minW = 1e9;
    for (double t = 0.3; t + 0.05 <= 2.0; t += 0.05) minW = std::min (minW, windowRms (L, t, t + 0.05));
    CHECK (mean > 1e-4 && minW > 0.3 * mean, "gate on a sustained input: weakest 50 ms window %.4g vs mean %.4g (chatter)", minW, mean);
}

static void reverbModeParam()
{
    DFAMSynthAudioProcessor p;
    auto* c = dynamic_cast<juce::AudioParameterChoice*> (p.getAPVTS().getParameter ("reverbMode"));
    CHECK (c != nullptr && c->choices.size() == 2 && c->getIndex() == 0, "reverbMode missing or default not Plate");
    setParam (p, "reverbMode", 1.0f);
    setParam (p, "reverbMix", 0.6f);
    deterministicPatch (p);
    const auto y = renderProc (p, 2.0);
    float peak;
    CHECK (allFiniteAndBelow (y, 1.5f, peak) && rms (y) > 1e-3, "gate reverb in the synth: peak %g rms %g", peak, rms (y));
}

static void randomReverbModes()
{
    int gates = 0, grooveGates = 0;
    DFAMSynthAudioProcessor p;
    for (int seed = 1; seed <= 300; ++seed)
    {
        juce::Random rng (seed);
        Randomizer::randomizeBeat (p.getAPVTS(), rng);
        if (getParam (p, "reverbMode") > 0.5f)
        {
            ++gates;
            CHECK (getParam (p, "reverbMix") >= 0.15f, "seed %d: gate reverb mixed in at only %.2f", seed, getParam (p, "reverbMix"));
        }
        Randomizer::randomizeGroove (p.getAPVTS(), rng);
        if (getParam (p, "reverbMode") > 0.5f) ++grooveGates;
    }
    CHECK (gates >= 60 && gates <= 120, "Random Beat chose GATE %d/300 times, want ~30 %%", gates);
    CHECK (grooveGates == 0, "Random Groove chose GATE %d times", grooveGates);
}

// Right-click (then a small hand movement) sets the lane length, never the step values
static void rightClickDragKeepsSteps()
{
    DFAMSynthAudioProcessor p;
    juce::StringArray ids;
    for (int i = 1; i <= 16; ++i) ids.add ("seqVel" + juce::String (i));
    StepLane lane (p.getAPVTS(), ids, false, "lenVel");
    lane.setSize (640, 40);
    const float before = getParam (p, "seqVel5");
    auto src = juce::Desktop::getInstance().getMainMouseSource();
    auto ev = [&] (float x, float y)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (src, { x, y }, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier),
                                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &lane, &lane, now, { 170.0f, 20.0f }, now, 1, true);
    };
    lane.mouseDown (ev (170.0f, 20.0f));      // cell 5 of 16 (40 px each)
    lane.mouseDrag (ev (172.0f, 2.0f));
    lane.mouseDrag (ev (215.0f, 35.0f));
    lane.mouseUp (ev (215.0f, 35.0f));
    CHECK ((int) getParam (p, "lenVel") == 5, "right-click on step 5: length %d, want 5", (int) getParam (p, "lenVel"));
    CHECK (std::abs (getParam (p, "seqVel5") - before) < 1e-4f && std::abs (getParam (p, "seqVel6") - before) < 1e-4f,
           "right-click drag painted steps: step5 %.2f step6 %.2f (was %.2f)", getParam (p, "seqVel5"), getParam (p, "seqVel6"), before);
}

// ---- Ping-pong delay -----------------------------------------------------------

// Energy of L and R in a 60 ms window starting at t, for one hit through a 1/4 echo (0.5 s at 120 BPM)
static void pingPongEcho (bool pingPong, double t, double& eL, double& eR)
{
    DFAMSynthAudioProcessor p;
    deterministicPatch (p);
    setParam (p, "seqRun", 0.0f);
    setParam (p, "tempo", 120.0f);
    setParam (p, "vcaDecay", 10.0f);
    for (auto* id : { "resoMix", "reverbMix", "ringModMix" }) setParam (p, id, 0.0f);
    setParam (p, "delayMix", 1.0f);
    setParam (p, "delayFeedback", 0.6f);
    setParam (p, "delayFilter", 16000.0f);
    setParam (p, "delaySync", 1.0f);
    setParam (p, "delayDiv", 8.0f);
    setParam (p, "delayPingPong", pingPong ? 1.0f : 0.0f);
    const int block = 512;
    p.setPlayConfigDetails (0, 2, kFs, block);
    p.prepareToPlay (kFs, block);
    p.triggerManual();
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    std::vector<float> L, R;
    for (int pos = 0; pos < (int) (2.0 * kFs); pos += block)
    {
        buf.clear();
        p.processBlock (buf, midi);
        for (int i = 0; i < block; ++i) { L.push_back (buf.getSample (0, i)); R.push_back (buf.getSample (1, i)); }
    }
    eL = windowRms (L, t, t + 0.06);
    eR = windowRms (R, t, t + 0.06);
}

static void pingPongAlternates()
{
    double l1, r1, l2, r2, l3, r3;
    pingPongEcho (true, 0.49, l1, r1);
    pingPongEcho (true, 0.99, l2, r2);
    pingPongEcho (true, 1.49, l3, r3);
    CHECK (l1 > 1e-3 && db (r1 / l1) < -20.0, "echo 1 should be left: L %.4g R %.4g", l1, r1);
    CHECK (r2 > 1e-3 && db (l2 / r2) < -20.0, "echo 2 should be right: L %.4g R %.4g", l2, r2);
    CHECK (l3 > 1e-3 && db (r3 / l3) < -20.0, "echo 3 should be left again: L %.4g R %.4g", l3, r3);
}

static void pingPongOffIsCentred()
{
    double l1, r1;
    pingPongEcho (false, 0.49, l1, r1);
    CHECK (l1 > 1e-3 && std::abs (db (r1 / l1)) < 1.0, "PING PONG off: echo should be centred, L %.4g R %.4g", l1, r1);
}

// ---- Sound recipes ---------------------------------------------------------------

static juce::String prop (DFAMSynthAudioProcessor& p, const char* key) { return p.getAPVTS().state.getProperty (key).toString(); }

// Random Beat / Groove with a fixed seed, then a dry, slow, swing-free clock (0.5 s per step)
static void rollForListening (DFAMSynthAudioProcessor& p, bool beat, int seed)
{
    juce::Random rng (seed);
    if (beat) Randomizer::randomizeBeat (p.getAPVTS(), rng);
    else      Randomizer::randomizeGroove (p.getAPVTS(), rng);
    setParam (p, "swing", 0.5f);
    setParam (p, "reverbMix", 0.0f);
    setParam (p, "delayMix", 0.0f);
    setParam (p, "seqRun", 1.0f);
}

static double median (std::vector<double> v)
{
    if (v.empty()) return 0.0;
    std::sort (v.begin(), v.end());
    return v[v.size() / 2];
}

static void recipeTypesReached()
{
    std::map<juce::String, int> kicks, snares, basses;
    for (int seed = 1; seed <= 250; ++seed)
    {
        DFAMSynthAudioProcessor p;
        juce::Random rng (seed);
        Randomizer::randomizeBeat (p.getAPVTS(), rng);
        ++kicks[prop (p, "beatKick")];
        ++snares[prop (p, "beatSnare")];
        CHECK (prop (p, "beatPattern").length() == 8, "seed %d: beatPattern '%s'", seed, prop (p, "beatPattern").toRawUTF8());
        Randomizer::randomizeGroove (p.getAPVTS(), rng);
        const auto bass = prop (p, "bassType");
        ++basses[bass];
        if (bass != "ACID")
            for (int l = 3; l < 5; ++l)
                CHECK (getParam (p, LaneTargets::targetParamId (l).toRawUTF8()) == 0.0f, "groove %s: lane %d left assigned", bass.toRawUTF8(), l + 1);
    }
    for (auto* k : { "BOOM", "PUNCH", "CLICK", "GRIT", "THUD" })
        CHECK (kicks[k] >= 15, "kick type %s rolled %d/250 times", k, kicks[k]);
    for (auto* k : { "DRY", "CLAP", "METAL", "DULL", "SIZZLE" })
        CHECK (snares[k] >= 15, "snare type %s rolled %d/250 times", k, snares[k]);
    for (auto* k : { "SUB", "ACID", "FM", "PLUCK", "REESE" })
        CHECK (basses[k] >= 15, "bass type %s rolled %d/250 times", k, basses[k]);
}

static void snareLanesOnlySnareSteps()
{
    for (int seed = 1; seed <= 200; ++seed)
    {
        DFAMSynthAudioProcessor p;
        for (int l = 0; l < 5; ++l) setLane (p, l, "filterCutoff", { 0.9f });
        juce::Random rng (seed);
        Randomizer::randomizeBeat (p.getAPVTS(), rng);
        const auto pat = prop (p, "beatPattern");
        if (pat.length() != 8) { CHECK (false, "seed %d: no beatPattern", seed); continue; }
        for (int l = 3; l < 5; ++l)
        {
            CHECK ((int) p.getAPVTS().state.getProperty ("autoRnd_lane" + juce::String (l + 1)) == 0, "seed %d: AUTO on recipe lane %d", seed, l + 1);
            for (int s = 0; s < 16; ++s)
            {
                const float v = getParam (p, LaneTargets::stepParamId (l, s).toRawUTF8());
                const juce::juce_wchar c = pat[s % 8];
                CHECK (v == 0.0f || c == 'S' || c == 'G', "seed %d: lane %d step %d = %.2f on a '%c' step", seed, l + 1, s + 1, v, (char) c);
            }
        }
    }
}

static void snareTypesSoundDifferent()
{
    std::map<juce::String, std::vector<double>> bright, ring;
    for (int seed = 1; seed <= 150; ++seed)
    {
        DFAMSynthAudioProcessor p;
        rollForListening (p, true, seed);
        slowClock (p);
        const auto pat = prop (p, "beatPattern");
        const int sStep = pat.indexOfChar ('S');
        if (sStep < 0) continue;
        const auto y = renderProc (p, 0.5 * (sStep + 1));
        const double t0 = 0.5 * sStep;
        const auto type = prop (p, "beatSnare");
        bright[type].push_back (brightness (slice (y, t0, t0 + 0.15)));
        ring[type].push_back (rms (slice (y, t0 + 0.08, t0 + 0.2)) / std::max (1e-9, rms (slice (y, t0, t0 + 0.04))));
    }
    const double clap = median (bright["CLAP"]), dull = median (bright["DULL"]);
    const double metal = median (ring["METAL"]), dry = median (ring["DRY"]);
    CHECK (bright["CLAP"].size() >= 8 && bright["DULL"].size() >= 8 && ring["METAL"].size() >= 8 && ring["DRY"].size() >= 8,
           "too few snares: clap %d dull %d metal %d dry %d", (int) bright["CLAP"].size(), (int) bright["DULL"].size(), (int) ring["METAL"].size(), (int) ring["DRY"].size());
    std::printf ("    snare brightness:");
    for (auto& [k, v] : bright) std::printf (" %s %.4g (n=%d)", k.toRawUTF8(), median (v), (int) v.size());
    std::printf ("\n    snare ring:");
    for (auto& [k, v] : ring) std::printf (" %s %.3g", k.toRawUTF8(), median (v));
    std::printf ("\n");
    CHECK (clap > 1.5 * dull, "CLAP brightness %.4g vs DULL %.4g, want > 1.5x", clap, dull);
    CHECK (metal > 1.5 * dry, "METAL ring %.3g vs DRY %.3g, want > 1.5x", metal, dry);
}

static void kickTypesSoundDifferent()
{
    // at the tempo the beat was rolled for (120 BPM): BOOM fills its step and is darker
    std::map<juce::String, std::vector<double>> tail, bright;
    for (int seed = 1; seed <= 150; ++seed)
    {
        DFAMSynthAudioProcessor p;
        rollForListening (p, true, seed);
        setParam (p, "resoMix", 0.0f);
        const double step = 60.0 / 120.0 / (getParam (p, "tempoMult") >= 3.0f ? 4.0 : 2.0);
        const auto y = renderProc (p, step);
        const auto kick = prop (p, "beatKick");
        tail[kick].push_back (rms (slice (y, 0.5 * step, 0.8 * step)) / std::max (1e-9, rms (slice (y, 0.0, 0.03))));
        bright[kick].push_back (brightness (slice (y, 0.0, 0.08)));
    }
    std::printf ("    kick tail:");
    for (auto& [k, v] : tail) std::printf (" %s %.3g", k.toRawUTF8(), median (v));
    std::printf ("\n    kick brightness:");
    for (auto& [k, v] : bright) std::printf (" %s %.3g", k.toRawUTF8(), median (v));
    std::printf ("\n");
    CHECK (tail["BOOM"].size() >= 8 && tail["PUNCH"].size() >= 8, "too few kicks: boom %d punch %d", (int) tail["BOOM"].size(), (int) tail["PUNCH"].size());
    CHECK (median (tail["BOOM"]) > 2.0 * median (tail["PUNCH"]), "BOOM tail %.3g vs PUNCH %.3g, want > 2x", median (tail["BOOM"]), median (tail["PUNCH"]));
    CHECK (median (tail["PUNCH"]) > 2.0 * median (tail["CLICK"]) + 1e-6, "PUNCH tail %.3g vs CLICK %.3g, want > 2x", median (tail["PUNCH"]), median (tail["CLICK"]));
    CHECK (median (bright["BOOM"]) * 2.0 < median (bright["PUNCH"]), "BOOM brightness %.3g vs PUNCH %.3g, want < half", median (bright["BOOM"]), median (bright["PUNCH"]));
}

static void bassTypesSoundDifferent()
{
    std::map<juce::String, std::vector<double>> bright;
    for (int seed = 1; seed <= 120; ++seed)
    {
        DFAMSynthAudioProcessor p;
        rollForListening (p, false, seed);
        const auto y = renderProc (p, 2.0);
        bright[prop (p, "bassType")].push_back (brightness (y));
    }
    const double acid = median (bright["ACID"]), sub = median (bright["SUB"]);
    CHECK (bright["ACID"].size() >= 8 && bright["SUB"].size() >= 8, "too few: acid %d sub %d", (int) bright["ACID"].size(), (int) bright["SUB"].size());
    std::printf ("    bass brightness:");
    for (auto& [k, v] : bright) std::printf (" %s %.4g", k.toRawUTF8(), median (v));
    std::printf ("\n");
    CHECK (acid > 2.0 * sub, "ACID brightness %.4g vs SUB %.4g, want > 2x", acid, sub);
}

static void recipesBounded()
{
    for (int seed = 1; seed <= 40; ++seed)
        for (bool beat : { true, false })
        {
            DFAMSynthAudioProcessor p;
            juce::Random rng (seed * 7 + 3);
            if (beat) Randomizer::randomizeBeat (p.getAPVTS(), rng);
            else      Randomizer::randomizeGroove (p.getAPVTS(), rng);
            setParam (p, "seqRun", 1.0f);
            const auto y = renderProc (p, 2.0);
            float peak;
            CHECK (allFiniteAndBelow (y, 1.5f, peak), "%s seed %d (%s%s): peak %g", beat ? "beat" : "groove", seed,
                   prop (p, beat ? "beatKick" : "bassType").toRawUTF8(), beat ? ("/" + prop (p, "beatSnare")).toRawUTF8() : "", peak);
        }
}

// Every kick type keeps the snare and the hats bright enough to read as snare and hats
static void snareAndHatsBrightForEveryKick()
{
    std::map<juce::String, std::vector<double>> snareRatio, hat;
    for (int seed = 1; seed <= 200; ++seed)
    {
        DFAMSynthAudioProcessor p;
        rollForListening (p, true, seed);
        slowClock (p);
        const auto pat = prop (p, "beatPattern");
        const auto y = renderProc (p, 4.0);
        const double kickB = brightness (slice (y, 0.0, 0.15));
        const auto kick = prop (p, "beatKick");
        for (int i = 1; i < 8; ++i)
        {
            const double b = brightness (slice (y, 0.5 * i, 0.5 * i + 0.1));
            if (pat[i] == 'S') snareRatio[kick].push_back (b / std::max (1e-12, kickB));
            if (pat[i] == 'H') hat[kick].push_back (b);
        }
    }
    std::printf ("    snare/kick brightness:");
    for (auto& [k, v] : snareRatio) std::printf (" %s %.3g", k.toRawUTF8(), median (v));
    std::printf ("\n    hat brightness:");
    for (auto& [k, v] : hat) std::printf (" %s %.3g", k.toRawUTF8(), median (v));
    std::printf ("\n");
    for (auto* k : { "BOOM", "PUNCH", "CLICK", "GRIT", "THUD" })
    {
        CHECK (snareRatio[k].size() >= 5 && median (snareRatio[k]) > 4.0, "%s: snare only %.3gx brighter than the kick", k, median (snareRatio[k]));
        CHECK (hat[k].size() >= 5 && median (hat[k]) > 0.15, "%s: hats too dull (%.3g)", k, median (hat[k]));
    }
}

// The kick has died away before the next step's trigger (a rest or hit cuts the VCA)
static void kickNotCutOff()
{
    std::map<juce::String, std::vector<double>> endLevel;
    for (int seed = 1; seed <= 150; ++seed)
    {
        DFAMSynthAudioProcessor p;
        rollForListening (p, true, seed);
        setParam (p, "tempo", 120.0f);
        setParam (p, "resoMix", 0.0f);
        const double step = 60.0 / 120.0 / (getParam (p, "tempoMult") >= 3.0f ? 4.0 : 2.0);
        const auto y = renderProc (p, step + 0.01);
        const double peak = rms (slice (y, 0.0, 0.03));
        endLevel[prop (p, "beatKick")].push_back (db (rms (slice (y, step - 0.004, step - 0.001)) / std::max (1e-9, peak)));
    }
    std::printf ("    kick level at step end (dB):");
    for (auto& [k, v] : endLevel) std::printf (" %s %.1f", k.toRawUTF8(), median (v));
    std::printf ("\n");
    for (auto& [k, v] : endLevel)
    {
        std::sort (v.begin(), v.end());
        const double p90 = v[(size_t) (0.9 * (double) (v.size() - 1))];
        CHECK (p90 < -30.0, "%s: kick still at %.1f dB when the next step cuts it (90th pct)", k.toRawUTF8(), p90);
    }
}

static void industrialKeepsDrive()
{
    int n = 0;
    for (int seed = 1; seed <= 400; ++seed)
    {
        DFAMSynthAudioProcessor p;
        juce::Random rng (seed * 0x9E3779B97F4A7C15LL + 12345);   // spread seeds (small seeds never pick the last style)
        rng.nextInt(); rng.nextInt();
        Randomizer::randomizeBeat (p.getAPVTS(), rng);
        if (! prop (p, "presetName").contains ("Industrial")) continue;
        ++n;
        CHECK (getParam (p, "drive") >= 0.749f && getParam (p, "fmAmount") >= 0.399f, "Industrial %s: drive %.2f fm %.2f",
               prop (p, "beatKick").toRawUTF8(), getParam (p, "drive"), getParam (p, "fmAmount"));
    }
    CHECK (n >= 30, "only %d Industrial beats", n);
}

// Goertzel power at one frequency
static double toneEnergy (const std::vector<float>& y, double hz)
{
    const double c = 2.0 * std::cos (2.0 * kPi * hz / kFs);
    double s1 = 0, s2 = 0;
    for (float x : y) { const double s0 = x + c * s1 - s2; s2 = s1; s1 = s0; }
    return (s1 * s1 + s2 * s2 - c * s1 * s2) / (double) std::max<size_t> (1, y.size());
}

// METAL: the resonator really rings on the snare (vs the same beat with lane L5 zeroed)
static void metalResonatorAudible()
{
    int metal = 0, audible = 0;
    for (int seed = 1; seed <= 300 && metal < 20; ++seed)
    {
        DFAMSynthAudioProcessor a, b;
        rollForListening (a, true, seed);
        if (prop (a, "beatSnare") != "METAL") continue;
        const int sStep = prop (a, "beatPattern").indexOfChar ('S');
        if (sStep < 0) continue;
        ++metal;
        rollForListening (b, true, seed);
        for (int s = 0; s < 16; ++s) setParam (b, LaneTargets::stepParamId (4, s).toRawUTF8(), 0.0f);
        slowClock (a);
        slowClock (b);
        const double hz = getParam (a, "resoTune"), t0 = 0.5 * sStep;
        const auto ya = renderProc (a, t0 + 0.3), yb = renderProc (b, t0 + 0.3);
        const double gain = db (std::sqrt (toneEnergy (slice (ya, t0 + 0.03, t0 + 0.25), hz) / std::max (1e-20, toneEnergy (slice (yb, t0 + 0.03, t0 + 0.25), hz))));
        audible += gain > 10.0;
    }
    CHECK (metal >= 10 && audible >= (int) (0.8 * metal), "METAL resonator audible (>10 dB at its pitch) on %d of %d snares", audible, metal);
}

// ---- FOLD + wave banks: Task 1 (wavefolder) ----------------------------------

static std::vector<float> sineWave (double hz, float amp, double seconds)
{
    std::vector<float> x ((size_t) (seconds * kFs));
    for (size_t i = 0; i < x.size(); ++i) x[i] = amp * (float) std::sin (2 * kPi * hz * (double) i / kFs);
    return x;
}

static std::vector<float> foldRun (const std::vector<float>& x, float amount)
{
    Wavefolder f;
    f.prepare (kFs);
    f.setAmount (amount);
    f.reset();   // jump straight to the amount (no ramp)
    std::vector<float> y (x.size());
    for (size_t i = 0; i < x.size(); ++i) y[i] = f.process (x[i]);
    return std::vector<float> (y.begin() + (long) (0.1 * kFs), y.end());
}

// Hann-windowed power spectrum (FFT order 15), bin width kFs / 32768
static std::vector<double> powerSpectrum (const std::vector<float>& x)
{
    constexpr int order = 15, n = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> buf (2 * n, 0.0f);
    for (int i = 0; i < n && i < (int) x.size(); ++i)
        buf[(size_t) i] = x[(size_t) i] * (float) (0.5 - 0.5 * std::cos (2 * kPi * i / (n - 1)));
    fft.performFrequencyOnlyForwardTransform (buf.data());
    std::vector<double> p (n / 2);
    for (int k = 0; k < n / 2; ++k) p[(size_t) k] = (double) buf[(size_t) k] * buf[(size_t) k];
    return p;
}

// energy away from multiples of f0 (+-20 Hz) relative to the total, in dB
static double aliasDb (const std::vector<float>& y, double f0)
{
    const auto p = powerSpectrum (y);
    const double binHz = kFs / 32768.0;
    double total = 0, alias = 0;
    for (size_t k = 1; k < p.size(); ++k)
    {
        const double f = (double) k * binHz;
        total += p[k];
        const double h = std::round (f / f0);
        if (std::abs (f - h * f0) > 20.0) alias += p[k];
    }
    return 10.0 * std::log10 (std::max (alias, 1e-30) / std::max (total, 1e-30));
}

static void foldZeroIsIdentity()
{
    const auto x = sineWave (100.0, 0.8f, 0.5);
    Wavefolder f; f.prepare (kFs); f.setAmount (0.0f); f.reset();
    size_t diff = 0;
    for (float v : x) if (f.process (v) != v) ++diff;
    CHECK (diff == 0, "fold 0: %zu samples changed", diff);
}

static void foldAddsHarmonics()
{
    const auto x = sineWave (100.0, 0.8f, 1.0);
    const double b0 = brightness (foldRun (x, 0.0f)), b1 = brightness (foldRun (x, 0.25f)),
                 b2 = brightness (foldRun (x, 0.5f)), b3 = brightness (foldRun (x, 1.0f));
    std::printf ("    brightness fold 0/.25/.5/1: %.5f %.5f %.5f %.5f\n", b0, b1, b2, b3);
    CHECK (b1 < b2 && b2 < b3, "brightness not rising with fold");
    CHECK (b3 >= 10.0 * b0, "fold 1 only %.1fx brighter than fold 0", b3 / b0);
}

static void foldLevelSteady()
{
    for (float amp : { 0.5f, 1.0f })
        for (float a : { 0.25f, 0.5f, 1.0f })
        {
            const auto x = sineWave (100.0, amp, 1.0);
            const double in = rms (std::vector<float> (x.begin() + (long) (0.1 * kFs), x.end()));
            const double d = db (rms (foldRun (x, a)) / in);
            CHECK (std::abs (d) <= 3.0, "amp %.1f fold %.2f: level %+.1f dB", amp, a, d);
        }
}

static void foldLowAliasing()
{
    const auto x = sineWave (3100.0, 0.8f, 1.0);   // 48k / 3k is an integer: aliases would land on harmonics
    const auto y = foldRun (x, 1.0f);
    std::vector<float> naive (y.size());
    for (size_t i = 0; i < naive.size(); ++i) naive[i] = 0.8f * Wavefolder::shape (x[i + (size_t) (0.1 * kFs)] / 0.8f, 1.0f);   // folder normalises to the peak (0.8)
    const double aa = aliasDb (y, 3100.0), nv = aliasDb (naive, 3100.0);
    std::printf ("    alias: folder %.1f dB, naive %.1f dB\n", aa, nv);
    CHECK (aa <= nv - 12.0, "folder alias %.1f dB not 12 dB below naive %.1f dB", aa, nv);
    CHECK (aa <= -20.0, "folder alias %.1f dB above -20 dB", aa);
}

static void foldConstantInputFinite()
{
    Wavefolder f; f.prepare (kFs); f.setAmount (1.0f); f.reset();
    bool finite = true; float last = 0;
    for (int i = 0; i < 1000; ++i) { last = f.process (0.0f); finite &= std::isfinite (last); }
    for (int i = 0; i < 1000; ++i) { last = f.process (0.3f); finite &= std::isfinite (last); }
    CHECK (finite, "non-finite output on constant input");
    const float want = 0.3f * Wavefolder::shape (1.0f, 1.0f);   // normalised to its own level
    CHECK (std::abs (last - want) < 1e-4f, "constant 0.3 -> %f, want %f", last, want);
}

// ---- FOLD + wave banks: Task 2 (FOLD in the synth) ----------------------------

static void foldParamExists()
{
    DFAMSynthAudioProcessor p;
    auto* prm = dynamic_cast<juce::RangedAudioParameter*> (p.getAPVTS().getParameter ("fold"));
    CHECK (prm != nullptr, "no fold parameter");
    if (prm != nullptr) CHECK (prm->convertFrom0to1 (prm->getDefaultValue()) == 0.0f, "fold default not 0");
    CHECK (LaneTargets::indexOf ("fold") == 36, "fold lane target index %d, want 36", LaneTargets::indexOf ("fold"));
    auto* dst = dynamic_cast<juce::AudioParameterChoice*> (p.getAPVTS().getParameter ("modDst1"));
    CHECK (dst != nullptr && dst->choices[dst->choices.size() - 1] == "Fold", "last mod destination is not Fold");
}

static void foldBrightensVoice()
{
    std::vector<float> y[2];
    const float amounts[] = { 0.0f, 0.8f };
    for (int i = 0; i < 2; ++i)
    {
        DFAMSynthAudioProcessor p;
        cleanVoice (p);
        setParam (p, "filterCutoff", 8000.0f);
        setParam (p, "drive", 0.0f);
        setParam (p, "fold", amounts[i]);
        y[i] = slice (renderProc (p, 1.0), 0.2, 1.0);
    }
    const double b0 = brightness (y[0]), b1 = brightness (y[1]), lvl = db (rms (y[1]) / rms (y[0]));
    std::printf ("    brightness fold 0: %.5f  fold 0.8: %.5f  level %+.1f dB\n", b0, b1, lvl);
    CHECK (b1 > 2.0 * b0, "fold 0.8 only %.2fx brighter", b1 / b0);
    CHECK (std::abs (lvl) <= 4.0, "fold changes level by %+.1f dB", lvl);
}

static void foldLaneMoves()
{
    DFAMSynthAudioProcessor p;
    cleanVoice (p);
    setParam (p, "filterCutoff", 8000.0f);
    setParam (p, "drive", 0.0f);
    setLane (p, 0, "fold", { 1.0f, 0.0f });
    const auto y = renderProc (p, 2.0);
    const double on = brightness (slice (y, 0.1, 0.45)), off = brightness (slice (y, 0.6, 0.95));
    CHECK (on > 2.0 * off, "fold lane: step 1 brightness %.5f vs step 2 %.5f", on, off);
}

static void oldStateDefaultsNewParams()
{
    DFAMSynthAudioProcessor a;
    juce::MemoryBlock mb;
    a.getStateInformation (mb);
    auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
    CHECK (xml != nullptr, "no state xml");
    if (xml == nullptr) return;
    static const juce::StringArray fresh { "fold", "vco1Bank", "vco2Bank" };
    for (int i = xml->getNumChildElements(); --i >= 0;)
        if (fresh.contains (xml->getChildElement (i)->getStringAttribute ("id")))
            xml->removeChildElement (xml->getChildElement (i), true);
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary (*xml, old);

    DFAMSynthAudioProcessor b;
    setParam (b, "fold", 0.7f);
    setParam (b, "vco1Bank", 2.0f);
    setParam (b, "vco2Bank", 3.0f);
    b.setStateInformation (old.getData(), (int) old.getSize());
    for (auto& id : fresh)
        if (b.getAPVTS().getParameter (id) != nullptr)
            CHECK (getParam (b, id.toRawUTF8()) == 0.0f, "%s = %g after loading an old state", id.toRawUTF8(), getParam (b, id.toRawUTF8()));
}

static void randomRollsFold()
{
    int beats = 0, folded = 0, ind = 0, indFolded = 0;
    for (int seed = 1; seed <= 300; ++seed)
    {
        DFAMSynthAudioProcessor p;
        juce::Random rng (seed * 0x9E3779B97F4A7C15LL + 12345);
        rng.nextInt(); rng.nextInt();
        setParam (p, "fold", 0.9f);   // must not leak from an earlier patch
        Randomizer::randomizeBeat (p.getAPVTS(), rng);
        ++beats;
        const bool f = getParam (p, "fold") > 0.0f;
        folded += f;
        if (prop (p, "presetName").contains ("Industrial")) { ++ind; indFolded += f; }
    }
    std::printf ("    beats folded %d/%d, Industrial %d/%d\n", folded, beats, indFolded, ind);
    CHECK (folded > 0 && folded < beats / 2, "beats with fold: %d of %d", folded, beats);
    CHECK (ind > 0 && indFolded >= (int) (0.3 * ind), "Industrial with fold: %d of %d", indFolded, ind);

    int grooves = 0, gFolded = 0;
    for (int seed = 1; seed <= 300; ++seed)
    {
        DFAMSynthAudioProcessor p;
        juce::Random rng (seed * 0x9E3779B97F4A7C15LL + 777);
        rng.nextInt(); rng.nextInt();
        setParam (p, "fold", 0.9f);
        Randomizer::randomizeGroove (p.getAPVTS(), rng);
        ++grooves;
        const bool f = getParam (p, "fold") > 0.0f;
        gFolded += f;
        if (prop (p, "bassType") == "SUB") CHECK (! f, "SUB bass rolled fold %.2f", getParam (p, "fold"));
    }
    std::printf ("    grooves folded %d/%d\n", gFolded, grooves);
    CHECK (gFolded > 0 && gFolded < grooves / 2, "grooves with fold: %d of %d", gFolded, grooves);
}

// ---- FOLD + wave banks: Task 3 (bank tables) ---------------------------------

static std::vector<float> bankRun (int bank, float pos, double hz, double seconds)
{
    const double inc = hz / kFs;
    double ph = 0.0;
    std::vector<float> y ((size_t) (seconds * kFs));
    for (auto& v : y) { v = WaveBanks::read (bank, pos, ph, inc); ph += inc; if (ph >= 1.0) ph -= 1.0; }
    return y;
}

static std::vector<float> classicRun (float pos, double hz, double seconds)
{
    Oscillator o;
    o.prepare (kFs);
    o.setFrequency ((float) hz);
    o.setWaveformPosition (pos);
    std::vector<float> y ((size_t) (seconds * kFs));
    for (auto& v : y) v = o.processWithPitchMod (0.0f);
    return y;
}

static void banksDiffer()
{
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    WaveBanks::warmUp();
    std::printf ("    warmUp %.0f ms (0 if already built)\n", juce::Time::getMillisecondCounterHiRes() - t0);
    const double classic = brightness (classicRun (0.5f, 110.0, 1.0));
    for (int b = 1; b < WaveBanks::kNumBanks; ++b)
    {
        const double b0 = brightness (bankRun (b, 0.0f, 110.0, 1.0)), b1 = brightness (bankRun (b, 1.0f, 110.0, 1.0)),
                     mid = brightness (bankRun (b, 0.5f, 110.0, 1.0));
        std::printf ("    bank %d brightness 0/.5/1: %.5f %.5f %.5f (classic .5: %.5f)\n", b, b0, mid, b1, classic);
        CHECK (std::max (b0, b1) >= 1.2 * std::min (b0, b1), "bank %d: frames 0 and 4 too alike", b);
        CHECK (std::max (mid, classic) >= 1.2 * std::min (mid, classic), "bank %d at 0.5 too close to CLASSIC", b);
    }
}

static void bankNoAlias()
{
    for (int b = 1; b < WaveBanks::kNumBanks; ++b)
        for (float pos : { 0.0f, 0.5f, 1.0f })
        {
            const double a = aliasDb (bankRun (b, pos, 3100.0, 1.0), 3100.0);
            CHECK (a <= -50.0, "bank %d pos %.1f at 3.1 kHz: alias %.1f dB", b, pos, a);
        }
}

static void bankFramesBounded()
{
    float worst = 0.0f;
    for (int b = 1; b < WaveBanks::kNumBanks; ++b)
        for (int i = 0; i <= 20; ++i)
            for (int k = 0; k < 256; ++k)
            {
                const float v = WaveBanks::read (b, (float) i * 0.05f, k / 256.0, 110.0 / kFs);
                worst = std::max (worst, std::isfinite (v) ? std::abs (v) : 99.0f);
            }
    CHECK (worst <= 1.05f, "bank frames reach %.3f", worst);
}

static void positionNames()
{
    using namespace WaveBanks;
    const std::pair<juce::String, juce::String> cases[] = {
        { positionName (Vocal, 0.0f), "A" }, { positionName (Vocal, 1.0f), "U" }, { positionName (Vocal, 0.125f), "A>E" },
        { positionName (Organ, 0.5f), "REED" }, { positionName (Classic, 0.0f), "Sine" }, { positionName (Classic, 0.5f), "Tri>Square" },
        { positionName (Digital, 0.25f), "D2" }, { positionName (Noise, 1.0f), "NOISE" } };
    for (auto& [got, want] : cases)
        CHECK (got == want, "positionName: got %s want %s", got.toRawUTF8(), want.toRawUTF8());
}

// ---- FOLD + wave banks: Task 4 (oscillator banks) ----------------------------

// Slave oscillator synced to and frequency-modulated by a 100 Hz master
static std::vector<float> syncedRun (Oscillator& slave, int n)
{
    Oscillator master;
    master.prepare (kFs);
    master.setFrequency (100.0f);
    master.setWaveformPosition (0.0f);
    std::vector<float> y ((size_t) n);
    for (auto& v : y)
    {
        const float m = master.processWithPitchMod (0.0f);
        const double fm = m * 0.5 * master.getCurrentIncrement();
        v = slave.processWithPitchMod (0.0f, master.getLastWrapTau(), fm);
    }
    return y;
}

static void classicBankUnchanged()
{
    Oscillator a, b;
    for (auto* o : { &a, &b }) { o->prepare (kFs); o->setFrequency (230.0f); o->setWaveformPosition (0.6f); }
    b.setBank (WaveBanks::Digital);
    for (int i = 0; i < 2000; ++i) b.processWithPitchMod (0.0f);
    b.setBank (WaveBanks::Classic);
    for (int i = 0; i < 2000; ++i) b.processWithPitchMod (0.0f);
    for (auto* o : { &a, &b }) o->prepare (kFs);
    const auto ya = syncedRun (a, (int) kFs), yb = syncedRun (b, (int) kFs);
    size_t diff = 0;
    for (size_t i = 0; i < ya.size(); ++i) diff += ya[i] != yb[i];
    CHECK (diff == 0, "CLASSIC after a bank trip: %zu of %zu samples differ", diff, ya.size());
}

static float maxStep (const std::vector<float>& y)
{
    float m = 0.0f;
    for (size_t i = 1; i < y.size(); ++i) m = std::max (m, std::abs (y[i] - y[i - 1]));
    return m;
}

static void bankSwitchNoClick()
{
    float steady = 0.0f;
    for (int b = 0; b < WaveBanks::kNumBanks; ++b)
    {
        Oscillator o; o.prepare (kFs); o.setFrequency (110.0f); o.setWaveformPosition (0.2f); o.setBank (b);
        for (int i = 0; i < 2000; ++i) o.processWithPitchMod (0.0f);   // past any fade
        std::vector<float> y (20000);
        for (auto& v : y) v = o.processWithPitchMod (0.0f);
        steady = std::max (steady, maxStep (y));
    }
    Oscillator o; o.prepare (kFs); o.setFrequency (110.0f); o.setWaveformPosition (0.2f);
    std::vector<float> y;
    for (int b : { 1, 2, 3, 4, 0, 2, 0 })
    {
        o.setBank (b);
        for (int i = 0; i < 2000; ++i) y.push_back (o.processWithPitchMod (0.0f));
    }
    const float sw = maxStep (y);
    std::printf ("    max step: steady %.3f, switching %.3f\n", steady, sw);
    CHECK (sw <= 1.2f * steady, "bank switching jumps %.3f (steady %.3f)", sw, steady);
}

static void bankSyncFm()
{
    Oscillator o; o.prepare (kFs); o.setFrequency (230.0f); o.setWaveformPosition (0.5f); o.setBank (WaveBanks::Digital);
    const auto y = syncedRun (o, (int) kFs);
    float peak;
    CHECK (allFiniteAndBelow (y, 2.0f, peak), "DIGITAL synced + FM: peak %g", peak);
    // the master's 100 Hz period (480 samples) must hold
    const auto s = slice (y, 0.2, 0.9);
    double c = 0, e0 = 0, e1 = 0;
    for (size_t i = 0; i + 480 < s.size(); ++i) { c += (double) s[i] * s[i + 480]; e0 += (double) s[i] * s[i]; e1 += (double) s[i + 480] * s[i + 480]; }
    const double r = c / std::sqrt (std::max (e0 * e1, 1e-30));
    CHECK (r > 0.5, "DIGITAL synced: period correlation %.2f", r);
}

// ---- FOLD + wave banks: Task 5 (banks in the synth) ---------------------------

static void bankParamsExist()
{
    DFAMSynthAudioProcessor p;
    const juce::StringArray want { "CLASSIC", "VOCAL", "DIGITAL", "ORGAN", "NOISE" };
    for (auto* id : { "vco1Bank", "vco2Bank" })
    {
        auto* c = dynamic_cast<juce::AudioParameterChoice*> (p.getAPVTS().getParameter (id));
        CHECK (c != nullptr, "%s missing", id);
        if (c == nullptr) continue;
        CHECK (c->choices == want, "%s choices: %s", id, c->choices.joinIntoString (",").toRawUTF8());
        CHECK (c->getIndex() == 0, "%s default %d", id, c->getIndex());
        CHECK (LaneTargets::indexOf (id) == -1, "%s must not be a lane target", id);
    }
}

static std::vector<float> bankVoice (int bank, double seconds = 1.0)
{
    DFAMSynthAudioProcessor p;
    cleanVoice (p);
    setParam (p, "drive", 0.0f);
    setParam (p, "vco1Wave", 0.5f);
    setParam (p, "vco1Bank", (float) bank);
    return slice (renderProc (p, seconds), 0.2, seconds);
}

static void bankChangesVoice()
{
    const double c = brightness (bankVoice (0)), v = brightness (bankVoice (1)), d = brightness (bankVoice (2));
    std::printf ("    brightness CLASSIC %.5f VOCAL %.5f DIGITAL %.5f\n", c, v, d);
    auto apart = [] (double a, double b) { return std::max (a, b) >= 1.2 * std::min (a, b); };
    CHECK (apart (c, v) && apart (c, d) && apart (v, d), "banks sound too alike");
}

static void bankSwitchInSynthNoClick()
{
    auto steadyStep = [] (int bank)
    {
        DFAMSynthAudioProcessor p;
        cleanVoice (p);
        setParam (p, "drive", 0.0f);
        setParam (p, "vco1Wave", 0.2f);
        setParam (p, "vco1Bank", (float) bank);
        return maxStep (slice (renderProc (p, 1.0), 0.2, 1.0));
    };
    const float steady = std::max (steadyStep (0), steadyStep (2));

    DFAMSynthAudioProcessor p;
    cleanVoice (p);
    setParam (p, "drive", 0.0f);
    setParam (p, "vco1Wave", 0.2f);
    const int block = 480;   // 10 ms
    p.setPlayConfigDetails (0, 2, kFs, block);
    p.prepareToPlay (kFs, block);
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    std::vector<float> y;
    for (int b = 0; b < 100; ++b)
    {
        if (b % 10 == 0) setParam (p, "vco1Bank", (b / 10) % 2 == 0 ? 2.0f : 0.0f);
        buf.clear();
        p.processBlock (buf, midi);
        if (b >= 20) for (int i = 0; i < block; ++i) y.push_back (buf.getSample (0, i));
    }
    const float sw = maxStep (y);
    std::printf ("    synth max step: steady %.4f switching %.4f\n", steady, sw);
    CHECK (sw <= 1.2f * steady, "bank flips jump %.4f (steady %.4f)", sw, steady);
}

static void randomRollsBanks()
{
    std::array<std::array<int, WaveBanks::kNumBanks>, 2> count {};
    int ind = 0, indHard = 0;
    for (int beat = 0; beat < 2; ++beat)
        for (int seed = 1; seed <= 300; ++seed)
        {
            DFAMSynthAudioProcessor p;
            juce::Random rng (seed * 0x9E3779B97F4A7C15LL + (beat ? 12345 : 777));
            rng.nextInt(); rng.nextInt();
            setParam (p, "vco1Bank", 3.0f);   // must not leak in
            setParam (p, "vco2Bank", 3.0f);
            if (beat) Randomizer::randomizeBeat (p.getAPVTS(), rng);
            else      Randomizer::randomizeGroove (p.getAPVTS(), rng);
            auto bankOf = [&p] (const char* id) { const float v = getParam (p, id); return std::isfinite (v) ? juce::jlimit (0, WaveBanks::kNumBanks - 1, (int) v) : 0; };
            const int b1 = bankOf ("vco1Bank"), b2 = bankOf ("vco2Bank");
            ++count[0][(size_t) b1]; ++count[1][(size_t) b2];
            if (beat && prop (p, "presetName").contains ("Industrial"))
            {
                ++ind;
                indHard += b1 == WaveBanks::Digital || b1 == WaveBanks::Noise || b2 == WaveBanks::Digital || b2 == WaveBanks::Noise;
            }
        }
    for (int v = 0; v < 2; ++v)
    {
        std::printf ("    vco%d banks: %d %d %d %d %d\n", v + 1, count[v][0], count[v][1], count[v][2], count[v][3], count[v][4]);
        for (int b = 1; b < WaveBanks::kNumBanks; ++b)
            CHECK (count[v][(size_t) b] > count[v][0] / 20 || count[1 - v][(size_t) b] > 0, "bank %d never rolled", b);
        CHECK (*std::max_element (count[v].begin(), count[v].end()) == count[v][0], "CLASSIC is not the most common on vco%d", v + 1);
    }
    std::printf ("    Industrial DIGITAL/NOISE %d/%d\n", indHard, ind);
    CHECK (ind > 0 && indHard >= (int) (0.4 * ind), "Industrial hard banks %d of %d", indHard, ind);
}

static void sineRecipesKeepClassic()
{
    int boom = 0, sub = 0;
    for (int seed = 1; seed <= 300; ++seed)
    {
        DFAMSynthAudioProcessor p;
        juce::Random rng (seed * 0x9E3779B97F4A7C15LL + 12345);
        rng.nextInt(); rng.nextInt();
        Randomizer::randomizeBeat (p.getAPVTS(), rng);
        if (prop (p, "beatKick") == "BOOM") { ++boom; CHECK (getParam (p, "vco1Bank") == 0.0f, "BOOM with vco1Bank %g", getParam (p, "vco1Bank")); }

        DFAMSynthAudioProcessor q;
        juce::Random rng2 (seed * 0x9E3779B97F4A7C15LL + 777);
        rng2.nextInt(); rng2.nextInt();
        Randomizer::randomizeGroove (q.getAPVTS(), rng2);
        if (prop (q, "bassType") == "SUB") { ++sub; CHECK (getParam (q, "vco1Bank") == 0.0f, "SUB with vco1Bank %g", getParam (q, "vco1Bank")); }
    }
    CHECK (boom > 10 && sub > 10, "too few BOOM (%d) / SUB (%d) rolls", boom, sub);
}

// ---- FOLD + wave banks: final review fixes -----------------------------------

static std::vector<float> foldSwitchRun (std::initializer_list<std::pair<int, float>> changes, int n, double hz = 110.0)
{
    Wavefolder f; f.prepare (kFs);
    const auto x = sineWave (hz, 0.8f, (double) n / kFs + 0.01);
    std::vector<float> y ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        for (auto& [at, a] : changes) if (i == at) f.setAmount (a);
        y[(size_t) i] = f.process (x[(size_t) i]);
    }
    return y;
}

static void foldTurnOnOffNoClick()
{
    const float steady = std::max (maxStep (slice (foldSwitchRun ({ { 0, 1.0f } }, 48000), 0.5, 0.99)),
                                   maxStep (slice (foldSwitchRun ({}, 48000), 0.5, 0.99)));
    const auto y = foldSwitchRun ({ { 4800, 1.0f }, { 24000, 0.0f }, { 36000, 0.6f } }, 48000);
    const float sw = maxStep (y);
    std::printf ("    max step: steady %.3f, switching %.3f\n", steady, sw);
    CHECK (sw <= 1.2f * steady, "fold on/off jumps %.3f (steady %.3f)", sw, steady);
}

static void foldLowAmountNoNotch()
{
    for (double hz : { 503.0, 1509.0 })
    {
        const auto x = sineWave (hz, 0.8f, 1.0);
        const auto y = foldRun (x, 0.025f);
        const double d = db (magAt (y, hz) / magAt (std::vector<float> (x.begin() + (long) (0.1 * kFs), x.end()), hz));
        CHECK (d > -3.0, "fold 0.025 at %.0f Hz: %+.1f dB", hz, d);
    }
}

static void bankDoubleSwitchNoClick()
{
    float steady = 0.0f;
    for (int b : { 0, 2, 4 })
    {
        Oscillator o; o.prepare (kFs); o.setFrequency (110.0f); o.setWaveformPosition (0.2f); o.setBank (b);
        for (int i = 0; i < 2000; ++i) o.processWithPitchMod (0.0f);
        std::vector<float> y (20000);
        for (auto& v : y) v = o.processWithPitchMod (0.0f);
        steady = std::max (steady, maxStep (y));
    }
    Oscillator o; o.prepare (kFs); o.setFrequency (110.0f); o.setWaveformPosition (0.2f);
    std::vector<float> y;
    for (int rep = 0; rep < 20; ++rep)
        for (int b : { 2, 4, 0 })
        {
            o.setBank (b);
            for (int i = 0; i < 97 + rep * 13; ++i) y.push_back (o.processWithPitchMod (0.0f));   // mid-fade switches
        }
    const float sw = maxStep (y);
    std::printf ("    max step: steady %.3f, fast switching %.3f\n", steady, sw);
    CHECK (sw <= 1.2f * steady, "fast bank switching jumps %.3f (steady %.3f)", sw, steady);
}

static void waveHostTextNotClassicNames()
{
    DFAMSynthAudioProcessor p;
    auto* prm = p.getAPVTS().getParameter ("vco1Wave");
    const auto t = prm != nullptr ? prm->getText (0.5f, 32) : juce::String();
    CHECK (t == "50%", "host text for vco1Wave 0.5: %s (the host cannot know the bank)", t.toRawUTF8());
    const float back = prm != nullptr ? prm->getValueForText ("25%") : -1.0f;
    CHECK (std::abs (back - 0.25f) < 1e-4f, "host typed 25%% -> %g, want 0.25", back);
}

// ---- Resonator SYNC OSC -------------------------------------------------------

static void resoSyncParam()
{
    DFAMSynthAudioProcessor p;
    auto* c = dynamic_cast<juce::AudioParameterChoice*> (p.getAPVTS().getParameter ("resoSync"));
    CHECK (c != nullptr, "no resoSync parameter");
    if (c == nullptr) return;
    CHECK (c->choices == juce::StringArray ({ "FREE", "OSC", "OSC -1", "OSC +1" }), "choices %s", c->choices.joinIntoString (",").toRawUTF8());
    CHECK (c->getIndex() == 0, "default %d", c->getIndex());
}

static void resoSyncFrequencies()
{
    using P = DFAMSynthAudioProcessor;
    const struct { int mode; float semis; float hz; } cases[] = {
        { 1, 0.0f, 65.41f }, { 2, 0.0f, 32.705f }, { 3, 0.0f, 130.82f },
        { 1, 7.0f, 65.41f * std::exp2 (7.0f / 12.0f) }, { 3, -12.0f, 65.41f } };
    for (auto& c : cases)
    {
        const float got = P::resoSyncFrequency (c.mode, c.semis);
        CHECK (std::abs (got - c.hz) < 0.01f * c.hz, "mode %d at %+.0f st: %.2f Hz, want %.2f", c.mode, c.semis, got, c.hz);
    }
    CHECK (P::resoSyncFrequency (0, 5.0f) == 0.0f, "FREE must return 0");
}

// Resonator alone (dry voice muted out of the measurement by mix 1), String model: its pitch
static double resoPitch (int syncMode, float vco1Semis, float tuneHz, float track = 1.0f)
{
    DFAMSynthAudioProcessor p;
    deterministicPatch (p);
    slowClock (p);
    for (int s = 1; s <= 16; ++s) setParam (p, ("seqPitch" + juce::String (s)).toRawUTF8(), 5.0f);   // pitch must not matter
    setParam (p, "resoTrack", track);
    setParam (p, "resoModel", 4.0f);    // String
    setParam (p, "resoMix", 1.0f);
    setParam (p, "resoDecay", 2.0f);
    setParam (p, "resoTune", tuneHz);
    setParam (p, "vco1Freq", vco1Semis);
    setParam (p, "resoSync", (float) syncMode);
    for (auto* id : { "delayMix", "reverbMix", "ringModMix" }) setParam (p, id, 0.0f);
    for (int l = 0; l < 5; ++l) setLane (p, l, "", { 0.0f });
    const auto y = slice (renderProc (p, 1.5), 0.6, 1.4);
    return peakIn (y, 40.0, 400.0);
}

static void resoSyncInSynth()
{
    // vco1 at +12 st, steps at +5 st: SYNC sets the base pitch (130.8 / 65.4 / 261.6 Hz),
    // TRACK still decides how far the resonator follows the steps. Compare the strongest
    // partial with FREE tuned straight to that base, at the same TRACK.
    const float want[] = { 0.0f, 65.41f * 2.0f, 65.41f, 65.41f * 4.0f };
    for (float track : { 0.0f, 1.0f })
        for (int mode = 1; mode <= 3; ++mode)
        {
            const double got = resoPitch (mode, 12.0f, 1000.0f, track), ref = resoPitch (0, 12.0f, want[mode], track);
            CHECK (std::abs (got - ref) < 0.02 * ref, "SYNC mode %d TRACK %.0f: strongest partial %.1f Hz, FREE at %.1f Hz gives %.1f",
                   mode, track, got, want[mode], ref);
        }
}

static void resoSyncChipCycles()
{
    DFAMSynthAudioProcessor p;
    CycleChip chip (p.getAPVTS(), "resoSync", { "SYNC OSC", "OSC", "OSC -1", "OSC +1" },
                    { juce::Colours::grey, juce::Colours::green, juce::Colours::red, juce::Colours::yellow });
    chip.setSize (80, 26);
    auto src = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent ev (src, { 10.0f, 10.0f }, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                               &chip, &chip, now, { 10.0f, 10.0f }, now, 1, false);
    const int want[] = { 1, 2, 3, 0 };
    for (int w : want)
    {
        chip.mouseDown (ev);
        CHECK ((int) getParam (p, "resoSync") == w, "after click: %d, want %d", (int) getParam (p, "resoSync"), w);
    }
}

static void randomRollsResoFree()
{
    for (int beat = 0; beat < 2; ++beat)
        for (int seed = 1; seed <= 40; ++seed)
        {
            DFAMSynthAudioProcessor p;
            setParam (p, "resoSync", 2.0f);
            juce::Random rng (seed);
            if (beat) Randomizer::randomizeBeat (p.getAPVTS(), rng);
            else      Randomizer::randomizeGroove (p.getAPVTS(), rng);
            CHECK (getParam (p, "resoSync") == 0.0f, "%s seed %d left resoSync %g", beat ? "beat" : "groove", seed, getParam (p, "resoSync"));
        }
}

// ---- Finding values: snapping, typing, wheel steps ----------------------------

static juce::MouseEvent eventOn (juce::Component& c, float x, float y)
{
    auto src = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (src, { x, y }, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                             &c, &c, now, { x, y }, now, 1, false);
}

static void freqKnobSnapsToSemitones()
{
    DFAMSynthAudioProcessor p;
    Knob k (p.getAPVTS(), "vco1Freq", "FREQ");
    k.setSnapStep (1.0);
    juce::ModifierKeys::currentModifiers = juce::ModifierKeys();
    const double snapped = k.slider.snapValue (11.7, juce::Slider::absoluteDrag);
    CHECK (std::abs (snapped - 12.0) < 1e-9, "11.7 snaps to %.2f, want 12", snapped);
    juce::ModifierKeys::currentModifiers = juce::ModifierKeys (juce::ModifierKeys::shiftModifier);
    const double fine = k.slider.snapValue (11.7, juce::Slider::absoluteDrag);
    juce::ModifierKeys::currentModifiers = juce::ModifierKeys();
    CHECK (std::abs (fine - 11.7) < 0.051, "shift: 11.7 became %.2f, want 11.7", fine);
}

static void knobTypedValue()
{
    DFAMSynthAudioProcessor p;
    Knob f (p.getAPVTS(), "vco1Freq", "FREQ");
    f.applyTypedValue ("12");
    CHECK (std::abs (getParam (p, "vco1Freq") - 12.0f) < 1e-4f, "typed 12 -> %g", getParam (p, "vco1Freq"));
    Knob c (p.getAPVTS(), "filterCutoff", "CUTOFF");
    c.applyTypedValue ("1.5k");
    CHECK (std::abs (getParam (p, "filterCutoff") - 1500.0f) < 1.0f, "typed 1.5k -> %g", getParam (p, "filterCutoff"));
    Knob v (p.getAPVTS(), "vcaDecay", "DECAY");
    v.applyTypedValue ("250 ms");
    CHECK (std::abs (getParam (p, "vcaDecay") - 250.0f) < 1.0f, "typed 250 ms -> %g", getParam (p, "vcaDecay"));
    const float before = getParam (p, "vcaDecay");
    v.applyTypedValue ("rubbish");
    CHECK (getParam (p, "vcaDecay") == before, "rubbish changed the value to %g", getParam (p, "vcaDecay"));
}

static void knobClickValueOpensEditor()
{
    DFAMSynthAudioProcessor p;
    Knob k (p.getAPVTS(), "vco1Freq", "FREQ");
    k.setSize (70, 90);
    k.mouseDown (eventOn (k, 35.0f, 50.0f));   // on the dial: no editor
    CHECK (! k.isEditingValue(), "click on the dial opened the editor");
    k.mouseDown (eventOn (k, 35.0f, 84.0f));   // on the value text
    CHECK (k.isEditingValue(), "click on the value did not open the editor");
}

static void knobWheelSteps()
{
    DFAMSynthAudioProcessor p;
    Knob f (p.getAPVTS(), "vco1Freq", "FREQ");
    f.setSnapStep (1.0);
    juce::MouseWheelDetails up {}; up.deltaY = 0.05f;
    juce::MouseWheelDetails down {}; down.deltaY = -0.3f;
    f.slider.mouseWheelMove (eventOn (f.slider, 1.0f, 1.0f), up);
    CHECK (std::abs (getParam (p, "vco1Freq") - 1.0f) < 1e-4f, "wheel up on FREQ: %g, want 1", getParam (p, "vco1Freq"));
    f.slider.mouseWheelMove (eventOn (f.slider, 1.0f, 1.0f), down);
    f.slider.mouseWheelMove (eventOn (f.slider, 1.0f, 1.0f), down);
    CHECK (std::abs (getParam (p, "vco1Freq") + 1.0f) < 1e-4f, "two wheel downs: %g, want -1", getParam (p, "vco1Freq"));

    Knob l (p.getAPVTS(), "vco1Level", "LEVEL");
    const float lv = normOf (p, "vco1Level");
    l.slider.mouseWheelMove (eventOn (l.slider, 1.0f, 1.0f), up);
    CHECK (std::abs (normOf (p, "vco1Level") - (lv + 0.01f)) < 1e-4f, "wheel up on LEVEL: %.4f, want %.4f", normOf (p, "vco1Level"), lv + 0.01f);
}

// ---- 4 on the floor kits --------------------------------------------------------

// Checksum of every parameter and the state properties after RANDOM BEAT, seeds 1..25
static juce::String randomBeatChecksum()
{
    juce::String all;
    for (int seed = 1; seed <= 25; ++seed)
    {
        DFAMSynthAudioProcessor p;
        juce::Random rng (seed * 0x9E3779B97F4A7C15LL + 12345);
        rng.nextInt(); rng.nextInt();
        Randomizer::randomizeBeat (p.getAPVTS(), rng);
        for (auto* prm : p.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm))
                all << r->getParameterID() << '=' << juce::String (r->getValue(), 5) << ';';
        all << p.getAPVTS().state.getProperty ("presetName").toString() << prop (p, "beatPattern");
    }
    return juce::String::toHexString (all.hashCode64());
}

static void randomBeatUnchangedByRefactor()
{
    const auto sum = randomBeatChecksum();
    std::printf ("    checksum %s\n", sum.toRawUTF8());
    // 1bd7122db0e31f3e before the split; 6b67e86c9240784 after naming no snare when a beat has
    // none; now rests are REST steps (step modes)
    CHECK (sum == "5285bb544bfee54b", "RANDOM BEAT results changed: %s", sum.toRawUTF8());
}

static void basicBeatKits()
{
    juce::StringArray kicks, snares;
    for (int seed = 1; seed <= 30; ++seed)
    {
        DFAMSynthAudioProcessor p;
        juce::Random rng (seed * 0x9E3779B97F4A7C15LL + 4444);
        Randomizer::randomizeBasicBeat (p.getAPVTS(), rng);
        CHECK (prop (p, "beatPattern") == "KHSHKHSH", "seed %d pattern %s", seed, prop (p, "beatPattern").toRawUTF8());
        CHECK ((int) getParam (p, "tempoMult") == 2, "seed %d: not on 8ths", seed);
        CHECK (prop (p, "presetName").startsWith ("Basic"), "seed %d name %s", seed, prop (p, "presetName").toRawUTF8());
        const float kickPitch = getParam (p, "seqPitch1");
        for (int s : { 1, 5 })
        {
            const auto i = juce::String (s);
            CHECK (getParam (p, ("seqPitch" + i).toRawUTF8()) == kickPitch && getParam (p, ("seqVel" + i).toRawUTF8()) >= 0.9f,
                   "seed %d: step %d is not the kick", seed, s);
        }
        CHECK (getParam (p, "seqPitch3") == getParam (p, "seqPitch7") && getParam (p, "seqPitch3") > kickPitch,
               "seed %d: steps 3 and 7 are not the same snare", seed);
        kicks.addIfNotAlreadyThere (prop (p, "beatKick"));
        snares.addIfNotAlreadyThere (prop (p, "beatSnare"));
    }
    CHECK (kicks.size() >= 4 && snares.size() >= 4, "only %d kick / %d snare types over 30 kits", kicks.size(), snares.size());
}

// ---- RANDOM RHYTHM / RANDOM KIT -------------------------------------------------

static void rollBeat (DFAMSynthAudioProcessor& p, int seed)
{
    juce::Random rng (seed * 0x9E3779B97F4A7C15LL + 777);
    Randomizer::randomizeBeat (p.getAPVTS(), rng);
}

static bool isSeqStep (const juce::String& id)
{
    return id.startsWith ("seqPitch") || id.startsWith ("seqVel") || id.startsWith ("seqPan") || id.startsWith ("seqMode");
}

// pitch of every hit matches its drum letter: same letter, same pitch; kick lowest
static bool hitsConsistent (DFAMSynthAudioProcessor& p, const juce::String& pattern)
{
    std::map<char, float> pitchOf;
    for (int i = 0; i < 16; ++i)
    {
        const char c = (char) pattern[i % 8];
        const float pitch = getParam (p, ("seqPitch" + juce::String (i + 1)).toRawUTF8());
        const float vel = getParam (p, ("seqVel" + juce::String (i + 1)).toRawUTF8());
        const int mode = (int) getParam (p, ("seqMode" + juce::String (i + 1)).toRawUTF8());
        if (mode != (c == '-' ? 1 : 0)) return false;   // rests are REST steps, hits PLAY
        if (c == '-') { if (vel > 0.001f) return false; continue; }
        if (c == 'T') continue;   // three tom tunings
        if (pitchOf.count (c) && pitchOf[c] != pitch) return false;
        pitchOf[c] = pitch;
    }
    for (auto& [c, pitch] : pitchOf)
        if (c != 'K' && pitchOf.count ('K') && pitch <= pitchOf['K']) return false;
    return true;
}

static void randomRhythmKeepsKit()
{
    int changed = 0;
    for (int seed = 1; seed <= 30; ++seed)
    {
        DFAMSynthAudioProcessor p;
        rollBeat (p, seed);
        const auto before = prop (p, "beatPattern");
        std::map<juce::String, float> snap;
        for (auto* prm : p.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm))
                snap[r->getParameterID()] = r->getValue();
        const float kick = getParam (p, "seqPitch1");
        const auto name = prop (p, "presetName");

        juce::Random rng (seed);
        Randomizer::randomizeRhythm (p.getAPVTS(), rng);
        const auto after = prop (p, "beatPattern");
        changed += after != before;
        CHECK (after.length() == 8 && after[0] == 'K', "seed %d pattern %s", seed, after.toRawUTF8());
        CHECK (hitsConsistent (p, after), "seed %d: hits do not follow pattern %s", seed, after.toRawUTF8());
        CHECK (getParam (p, "seqPitch1") == kick, "seed %d: kick retuned", seed);
        CHECK (prop (p, "presetName") == name, "seed %d: name changed", seed);

        for (auto* prm : p.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm))
            {
                const auto id = r->getParameterID();
                if (isSeqStep (id) || (id.startsWith ("lane") && id.contains ("_"))) continue;   // rhythm + lane steps that follow it
                CHECK (r->getValue() == snap[id], "seed %d: %s changed", seed, id.toRawUTF8());
            }

        // snare lanes follow the new snare steps
        for (int lane : { 3, 4 })
        {
            if ((int) getParam (p, LaneTargets::targetParamId (lane).toRawUTF8()) == 0) continue;
            for (int s = 0; s < 8; ++s)
            {
                const float v = getParam (p, LaneTargets::stepParamId (lane, s).toRawUTF8());
                const bool snareStep = after[s] == 'S' || after[s] == 'G';
                CHECK ((v != 0.0f) == snareStep, "seed %d lane %d step %d: %f on '%c'", seed, lane, s, v, (char) after[s]);
            }
        }
    }
    CHECK (changed >= 28, "pattern changed only %d/30 times", changed);
}

static void randomKitKeepsRhythm()
{
    juce::StringArray kits;
    for (int seed = 1; seed <= 30; ++seed)
    {
        DFAMSynthAudioProcessor p;
        rollBeat (p, seed);
        const auto pattern = prop (p, "beatPattern");
        std::map<juce::String, float> keep;
        for (auto* id : { "tempo", "tempoMult", "swing" })
            keep[id] = getParam (p, id);
        for (int i = 1; i <= 16; ++i)
            for (auto* pre : { "seqVel", "seqPan" })
                keep[pre + juce::String (i)] = getParam (p, (pre + juce::String (i)).toRawUTF8());
        const auto kitBefore = prop (p, "beatKick") + prop (p, "beatSnare") + juce::String (getParam (p, "vcaDecay"));

        juce::Random rng (seed + 100);
        Randomizer::randomizeKit (p.getAPVTS(), rng);
        CHECK (prop (p, "beatPattern") == pattern, "seed %d: pattern %s -> %s", seed, pattern.toRawUTF8(), prop (p, "beatPattern").toRawUTF8());
        for (auto& [id, v] : keep)
            CHECK (getParam (p, id.toRawUTF8()) == v, "seed %d: %s changed", seed, id.toRawUTF8());
        CHECK (hitsConsistent (p, pattern), "seed %d: hits do not follow pattern", seed);
        kits.addIfNotAlreadyThere (prop (p, "beatKick") + prop (p, "beatSnare") + juce::String (getParam (p, "vcaDecay")));
        CHECK (kits.size() > 0 && kitBefore.isNotEmpty(), "");
    }
    CHECK (kits.size() >= 20, "only %d different kits over 30 rolls", kits.size());
}

// Beats saved before the kit was remembered: RHYTHM takes the drum tunings from the steps
static void randomRhythmOnOldBeatPreset()
{
    DFAMSynthAudioProcessor p;
    rollBeat (p, 5);
    const auto pattern = prop (p, "beatPattern");
    std::map<char, float> pitchOf;
    for (int i = 0; i < 8; ++i)
        pitchOf[(char) pattern[i]] = getParam (p, ("seqPitch" + juce::String (i + 1)).toRawUTF8());
    p.getAPVTS().state.removeProperty ("beatDrums", nullptr);
    p.getAPVTS().state.removeProperty ("beatStyle", nullptr);

    juce::Random rng (3);
    Randomizer::randomizeRhythm (p.getAPVTS(), rng);
    const auto after = prop (p, "beatPattern");
    CHECK (hitsConsistent (p, after), "hits do not follow %s", after.toRawUTF8());
    for (int i = 0; i < 8; ++i)
        if (pitchOf.count ((char) after[i]) && after[i] != 'T' && after[i] != '-')
            CHECK (getParam (p, ("seqPitch" + juce::String (i + 1)).toRawUTF8()) == pitchOf[(char) after[i]],
                   "step %d '%c' not the old tuning", i + 1, (char) after[i]);
}

// A patch that never was a beat (groove, init): no crash, a drum pattern on its own tunings
static void randomRhythmAndKitOnGroove()
{
    DFAMSynthAudioProcessor p;
    juce::Random g (9);
    Randomizer::randomizeGroove (p.getAPVTS(), g);
    CHECK (prop (p, "beatPattern").isEmpty(), "groove left a beat pattern");
    juce::Random rng (4);
    Randomizer::randomizeRhythm (p.getAPVTS(), rng);
    CHECK (prop (p, "beatPattern").length() == 8, "no pattern after RHYTHM on a groove");
    Randomizer::randomizeKit (p.getAPVTS(), rng);
    CHECK (hitsConsistent (p, prop (p, "beatPattern")), "KIT on groove: hits off pattern");
}

static juce::Button* findButton (juce::Component& root, const juce::String& name)
{
    if (auto* b = dynamic_cast<juce::Button*> (&root); b != nullptr && b->getName() == name)
        return b;
    for (auto* c : root.getChildren())
        if (auto* b = findButton (*c, name))
            return b;
    return nullptr;
}

static int countIconButtons (juce::Component& root, const juce::String& icon)
{
    int n = 0;
    if (auto* b = dynamic_cast<juce::Button*> (&root); b != nullptr && b->getProperties()["icon"].toString() == icon && b->getButtonText().isEmpty())
        ++n;
    for (auto* c : root.getChildren())
        n += countIconButtons (*c, icon);
    return n;
}

// All random buttons are icons (no text, a tooltip); RHYTHM and KIT do their job from the editor
static void randomButtonsAreIcons()
{
    DFAMSynthAudioProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ed->setSize (DFAMSynthAudioProcessorEditor::designWidth, DFAMSynthAudioProcessorEditor::designHeight);
    for (auto* name : { "randomBeat", "randomGroove", "randomRhythm", "randomKit" })
    {
        auto* b = findButton (*ed, name);
        CHECK (b != nullptr, "no button %s", name);
        if (b == nullptr) continue;
        CHECK (b->getButtonText().isEmpty() && b->getProperties()["icon"].toString().isNotEmpty(), "%s is not an icon", name);
        CHECK (b->getTooltip().isNotEmpty() && b->isVisible() && b->getWidth() <= 50, "%s: no tooltip / hidden / too wide", name);
    }
    CHECK (countIconButtons (*ed, "dice") == 9, "lane RND buttons: %d dice icons", countIconButtons (*ed, "dice"));
    for (auto* name : { "randomBeat", "randomRhythm", "randomKit" })
        if (findButton (*ed, name) == nullptr) return;

    findButton (*ed, "randomBeat")->onClick();
    const auto kit = prop (p, "beatKick") + prop (p, "beatSnare") + juce::String (getParam (p, "vcaDecay"));
    const auto pattern = prop (p, "beatPattern");
    findButton (*ed, "randomRhythm")->onClick();
    CHECK (prop (p, "beatKick") + prop (p, "beatSnare") + juce::String (getParam (p, "vcaDecay")) == kit, "RHYTHM button changed the kit");
    const auto pattern2 = prop (p, "beatPattern");
    findButton (*ed, "randomKit")->onClick();
    CHECK (prop (p, "beatPattern") == pattern2 && pattern2 != pattern, "KIT button changed the rhythm (%s %s %s)",
           pattern.toRawUTF8(), pattern2.toRawUTF8(), prop (p, "beatPattern").toRawUTF8());
}

// INIT: both VCOs on a pure sine, every other parameter at its default, no beat left over
static void initPatchIsSine()
{
    DFAMSynthAudioProcessor p;
    juce::Random rng (11);
    Randomizer::randomizeBeat (p.getAPVTS(), rng);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    auto* b = findButton (*ed, "init");
    CHECK (b != nullptr, "no INIT button");
    if (b == nullptr) return;
    b->onClick();
    CHECK (getParam (p, "vco1Wave") == 0.0f && getParam (p, "vco2Wave") == 0.0f, "waves %f %f", getParam (p, "vco1Wave"), getParam (p, "vco2Wave"));
    for (auto* prm : p.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            const auto id = r->getParameterID();
            if (id == "vco1Wave" || id == "vco2Wave") continue;
            CHECK (r->getValue() == r->getDefaultValue(), "%s not at default", id.toRawUTF8());
        }
    CHECK (prop (p, "beatPattern").isEmpty() && prop (p, "presetName") == "Init", "leftover beat / name %s", prop (p, "presetName").toRawUTF8());
}

// ---- LFO SYNC shows note values ----
static void lfoDivisionNames()
{
    struct { float rate; const char* name; } cases[] = { { 1.0f, "1/4" }, { 0.25f, "1 bar" }, { 0.13f, "2 bars" }, { 0.125f, "2 bars" },
                                                          { 2.0f, "1/8" }, { 3.0f, "1/8T" }, { 1.333f, "1/8." }, { 4.0f, "1/16" }, { 20.0f, "1/32" } };
    for (auto& c : cases)
        CHECK (LfoDivisions::name (c.rate) == c.name, "%f -> %s, expected %s", c.rate, LfoDivisions::name (c.rate).toRawUTF8(), c.name);
    float v = 0.0f;
    CHECK (LfoDivisions::parse ("1/16", v) && v == 4.0f, "1/16 -> %f", v);
    CHECK (LfoDivisions::parse (" 1 BAR ", v) && v == 0.25f, "1 BAR -> %f", v);
    CHECK (LfoDivisions::parse ("1/8 t", v) && v == 3.0f, "1/8 t -> %f", v);
    CHECK (! LfoDivisions::parse ("3 Hz", v), "3 Hz parsed as a division");
}

static void lfoSyncRateUsesDivision()
{
    CHECK (std::abs (DFAMSynthAudioProcessor::lfoHz (0.9f, true, 120.0f) - 2.0f) < 1.0e-5f, "synced 0.9 @120: %f", DFAMSynthAudioProcessor::lfoHz (0.9f, true, 120.0f));
    CHECK (std::abs (DFAMSynthAudioProcessor::lfoHz (0.13f, true, 120.0f) - 0.25f) < 1.0e-5f, "synced 0.13 @120: %f", DFAMSynthAudioProcessor::lfoHz (0.13f, true, 120.0f));
    CHECK (std::abs (DFAMSynthAudioProcessor::lfoHz (0.9f, false, 120.0f) - 0.9f) < 1.0e-5f, "free 0.9: %f", DFAMSynthAudioProcessor::lfoHz (0.9f, false, 120.0f));
}

static Knob* findKnob (juce::Component& root, const juce::String& paramID)
{
    if (auto* k = dynamic_cast<Knob*> (&root); k != nullptr && k->getParamID() == paramID)
        return k;
    for (auto* c : root.getChildren())
        if (auto* k = findKnob (*c, paramID))
            return k;
    return nullptr;
}

static void lfoKnobShowsDivisionsWhenSynced()
{
    DFAMSynthAudioProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    auto* k = findKnob (*ed, "lfoRate");
    CHECK (k != nullptr, "no LFO RATE knob");
    if (k == nullptr) return;
    setParam (p, "lfoSync", 0.0f);
    CHECK (k->slider.getTextFromValue (1.0).contains ("Hz"), "free: %s", k->slider.getTextFromValue (1.0).toRawUTF8());
    setParam (p, "lfoSync", 1.0f);
    CHECK (k->slider.getTextFromValue (1.0) == "1/4", "synced: %s", k->slider.getTextFromValue (1.0).toRawUTF8());
    CHECK (k->applyTypedValue ("1/8") && std::abs (getParam (p, "lfoRate") - 2.0f) < 1.0e-4f, "typed 1/8 -> %f", getParam (p, "lfoRate"));
}

// ---- Step modes and probability ----

struct SeqRun { std::vector<long> clockAt, hitAt; std::vector<float> pitchAt, velAt; };

// Run a free-running sequencer for `steps` clock steps; pitch/vel are sampled at each clock step
static SeqRun runSeq (Sequencer& s, int steps)
{
    SeqRun r;
    s.setRunning (true);
    for (long n = 0; (int) r.clockAt.size() <= steps && n < 10000000; ++n)
    {
        const bool clock = s.process();
        if (clock)
        {
            r.clockAt.push_back (n);
            r.pitchAt.push_back (std::log2 (s.getCurrentPitchMultiplier()) * 12.0f);
            r.velAt.push_back (s.getCurrentVelocity());
        }
        if (s.hitNow()) r.hitAt.push_back (n);
    }
    return r;
}

static int hitsBetween (const SeqRun& r, long a, long b)
{
    int n = 0;
    for (auto h : r.hitAt) n += h >= a && h < b;
    return n;
}

static void stepModesRestAndTie()
{
    Sequencer s;
    s.prepare (kFs);
    s.setTempo (120.0f);
    for (int i = 0; i < 16; ++i) { s.setStepPitch (i, (float) i); s.setStepVelocity (i, 0.1f * (float) (i + 1)); }
    s.setStepMode (1, Sequencer::Rest);
    s.setStepMode (2, Sequencer::Tie);
    auto r = runSeq (s, 4);
    CHECK (hitsBetween (r, r.clockAt[0], r.clockAt[1]) == 1, "PLAY: %d hits", hitsBetween (r, r.clockAt[0], r.clockAt[1]));
    CHECK (hitsBetween (r, r.clockAt[1], r.clockAt[2]) == 0, "REST hit");
    CHECK (r.pitchAt[1] == 0.0f && std::abs (r.velAt[1] - 0.1f) < 1e-6f, "REST moved pitch/vel: %f %f", r.pitchAt[1], r.velAt[1]);
    CHECK (hitsBetween (r, r.clockAt[2], r.clockAt[3]) == 0, "TIE hit");
    CHECK (std::abs (r.pitchAt[2] - 2.0f) < 1e-4f && std::abs (r.velAt[2] - 0.1f) < 1e-6f, "TIE: pitch %f (want 2), vel %f (want 0.1)", r.pitchAt[2], r.velAt[2]);
    CHECK (hitsBetween (r, r.clockAt[3], r.clockAt[4]) == 1 && std::abs (r.pitchAt[3] - 3.0f) < 1e-4f, "PLAY after TIE");
}

static void ratchetsSpreadInsideTheStep()
{
    for (float swing : { 0.5f, 0.65f })
    {
        Sequencer s;
        s.prepare (kFs);
        s.setTempo (120.0f);
        s.setSwing (swing);
        s.setStepMode (0, Sequencer::Ratchet3);
        s.setStepMode (1, Sequencer::Ratchet4);
        s.setStepMode (2, Sequencer::Ratchet2);
        auto r = runSeq (s, 3);
        for (int k = 0; k < 3; ++k)
        {
            const int want = k == 0 ? 3 : (k == 1 ? 4 : 2);
            const long a = r.clockAt[(size_t) k], b = r.clockAt[(size_t) k + 1];
            CHECK (hitsBetween (r, a, b) == want, "swing %.2f step %d: %d hits, want %d", swing, k, hitsBetween (r, a, b), want);
            int j = 0;
            for (auto h : r.hitAt)
                if (h >= a && h < b)
                {
                    const double ideal = a + (double) (b - a) * j / want;
                    CHECK (std::abs ((double) h - ideal) <= 2.0, "swing %.2f step %d hit %d at %ld, want %.0f", swing, k, j, h, ideal);
                    ++j;
                }
        }
    }
}

static void ratchetsFollowTheHost()
{
    Sequencer s;
    s.prepare (kFs);
    s.setStepMode (0, Sequencer::Ratchet4);
    s.setRunning (true);
    int hits = 0;
    for (int n = 0; n < 1000; ++n)   // step 0 spans host positions 0..1
    {
        s.processHost (n / 1000.0);
        hits += s.hitNow();
    }
    CHECK (hits == 4, "host-locked x4: %d hits", hits);
}

static void probabilityGatesSteps()
{
    {
        Sequencer s;
        s.prepare (kFs);
        s.setTempo (600.0f);
        s.setRandomSeed (42);
        for (int i = 0; i < 16; ++i) s.setStepProbability (i, 0.5f);
        auto r = runSeq (s, 400);
        const int hits = hitsBetween (r, 0, r.clockAt.back());
        CHECK (hits > 160 && hits < 240, "50 %%: %d of 400 steps", hits);
    }
    {
        Sequencer s;
        s.prepare (kFs);
        s.setTempo (600.0f);
        s.setLaneLength (3, 2);   // PROB lane: 2 steps, 100 % / 0 %
        s.setStepProbability (0, 1.0f);
        s.setStepProbability (1, 0.0f);
        s.setStepMode (2, Sequencer::Ratchet3);   // step 3 sits on PROB step 1 (100 %)
        s.setStepMode (3, Sequencer::Ratchet3);   // step 4 sits on PROB step 2 (0 %): no hit at all
        auto r = runSeq (s, 8);
        for (int k = 0; k < 8; ++k)
        {
            const int want = (k % 2 == 1) ? 0 : (k == 2 ? 3 : 1);
            CHECK (hitsBetween (r, r.clockAt[(size_t) k], r.clockAt[(size_t) k + 1]) == want, "step %d: %d hits, want %d",
                   k, hitsBetween (r, r.clockAt[(size_t) k], r.clockAt[(size_t) k + 1]), want);
        }
    }
}

// Whole processor: REST lets a hit ring out instead of a new attack; old presets play every step
static void restStepsInTheSynth()
{
    auto energy = [] (bool rests)
    {
        DFAMSynthAudioProcessor p;
        deterministicPatch (p);
        slowClock (p);
        setParam (p, "vcaDecay", 60.0f);
        for (int i = 2; i <= 8 && rests; ++i)
            setParam (p, ("seqMode" + juce::String (i)).toRawUTF8(), 1.0f);   // REST
        const auto buf = renderProc (p, 1.5);
        return std::pair<double, double> { rms (slice (buf, 0.0, 0.2)), rms (slice (buf, 1.0, 1.3)) };
    };
    const auto play = energy (false), rest = energy (true);
    CHECK (play.second > 0.01 && rest.second < play.second * 0.05, "REST steps still sound: %f vs %f", rest.second, play.second);
    CHECK (std::abs (rest.first - play.first) < play.first * 0.05, "step 1 changed: %f vs %f", rest.first, play.first);

    DFAMSynthAudioProcessor p;
    CHECK ((int) getParam (p, "seqMode5") == 0 && getParam (p, "seqProb5") == 1.0f && (int) getParam (p, "lenProb") == 8, "defaults");
}

template <typename T>
static void findAll (juce::Component& root, std::vector<T*>& out)
{
    if (auto* t = dynamic_cast<T*> (&root)) out.push_back (t);
    for (auto* c : root.getChildren()) findAll (*c, out);
}

// STEP row above the lanes: click cycles PLAY > REST > TIE > x2 > x3 > x4, right-click = PLAY
static void stepRowCyclesModes()
{
    DFAMSynthAudioProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    std::vector<StepModeRow*> rows;
    findAll (*ed, rows);
    CHECK (rows.size() == 1, "%zu STEP rows", rows.size());
    if (rows.size() != 1) return;
    auto* row = rows[0];
    for (int want : { 1, 2, 3, 4, 5, 0, 1 })
    {
        row->cycleStep (4);
        CHECK ((int) getParam (p, "seqMode5") == want, "after click: %d, want %d", (int) getParam (p, "seqMode5"), want);
    }
    row->resetStep (4);
    CHECK ((int) getParam (p, "seqMode5") == 0, "right-click did not reset");
    CHECK ((int) getParam (p, "seqMode4") == 0, "other step changed");
    CHECK (row->labelFor (0, 0) == "1" && row->labelFor (1, 6) == "-" && row->labelFor (2, 6) == "~" && row->labelFor (4, 6) == "x3",
           "labels %s %s %s %s", row->labelFor (0, 0).toRawUTF8(), row->labelFor (1, 6).toRawUTF8(),
           row->labelFor (2, 6).toRawUTF8(), row->labelFor (4, 6).toRawUTF8());
}

// PROB row under VELOCITY; the window grew, the rows did not shrink
static void probRowAndTallerWindow()
{
    DFAMSynthAudioProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ed->setSize (DFAMSynthAudioProcessorEditor::designWidth, DFAMSynthAudioProcessorEditor::designHeight);
    CHECK (DFAMSynthAudioProcessorEditor::designHeight == 992, "design height %d", DFAMSynthAudioProcessorEditor::designHeight);
    std::vector<StepLane*> lanes;
    findAll (*ed, lanes);
    CHECK (lanes.size() == 9, "%zu lanes", lanes.size());
    for (auto* l : lanes)
        CHECK (l->getHeight() >= 27, "lane height %d", l->getHeight());
    if (lanes.size() == 9)
    {
        std::sort (lanes.begin(), lanes.end(), [] (auto* a, auto* b) { return a->getY() < b->getY(); });
        CHECK (lanes[2]->getTooltip().isNotEmpty() && lanes[2]->paramIdOf (0) == "seqProb1", "third row is %s", lanes[2]->paramIdOf (0).toRawUTF8());
    }
    CHECK (countIconButtons (*ed, "dice") == 9, "%d RND dice", countIconButtons (*ed, "dice"));
}

// PROB dice: gentle. Step 1 always plays, most steps stay 100 %, none below 50 %
static void probDiceIsGentle()
{
    double sum = 0.0;
    int below = 0;
    for (int seed = 1; seed <= 50; ++seed)
    {
        DFAMSynthAudioProcessor p;
        juce::Random rng (seed);
        Randomizer::randomizeProbability (p.getAPVTS(), rng);
        CHECK (getParam (p, "seqProb1") == 1.0f, "seed %d: step 1 at %f", seed, getParam (p, "seqProb1"));
        for (int i = 1; i <= 16; ++i)
        {
            const float v = getParam (p, ("seqProb" + juce::String (i)).toRawUTF8());
            CHECK (v >= 0.5f && v <= 1.0f, "seed %d step %d: %f", seed, i, v);
            sum += v;
            below += v < 1.0f;
        }
    }
    CHECK (sum / 800.0 > 0.85 && below > 80, "mean %f, %d steps below 100 %%", sum / 800.0, below);
}

// PROB row's RND button uses the gentle dice
static void probRowDiceButton()
{
    DFAMSynthAudioProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ed->setSize (DFAMSynthAudioProcessorEditor::designWidth, DFAMSynthAudioProcessorEditor::designHeight);
    std::vector<juce::TextButton*> dice;
    findAll (*ed, dice);
    dice.erase (std::remove_if (dice.begin(), dice.end(), [] (auto* b) { return b->getProperties()["icon"].toString() != "dice"; }), dice.end());
    std::sort (dice.begin(), dice.end(), [] (auto* a, auto* b) { return a->getScreenY() < b->getScreenY(); });
    CHECK (dice.size() == 9, "%zu dice", dice.size());
    if (dice.size() != 9) return;
    for (int n = 0; n < 20; ++n)
    {
        dice[2]->onClick();   // third row: PROB
        CHECK (getParam (p, "seqProb1") == 1.0f, "step 1 at %f", getParam (p, "seqProb1"));
        for (int i = 1; i <= 16; ++i)
            CHECK (getParam (p, ("seqProb" + juce::String (i)).toRawUTF8()) >= 0.5f, "step %d below 50 %%", i);
    }
}

// RANDOM GROOVE uses the step modes: rests are REST, slides are TIEs, the odd ghost ratchets or may drop out
static void grooveUsesStepModes()
{
    int ties = 0, ratchets = 0, chancy = 0, rests = 0;
    for (int seed = 1; seed <= 40; ++seed)
    {
        DFAMSynthAudioProcessor p;
        juce::Random rng (seed);
        Randomizer::randomizeGroove (p.getAPVTS(), rng);
        CHECK ((int) getParam (p, "seqMode1") == 0 && getParam (p, "seqProb1") == 1.0f, "seed %d: step 1 not a sure hit", seed);
        for (int i = 1; i <= 8; ++i)
        {
            const auto n = juce::String (i);
            const int mode = (int) getParam (p, ("seqMode" + n).toRawUTF8());
            const float vel = getParam (p, ("seqVel" + n).toRawUTF8());
            CHECK ((vel == 0.0f) == (mode == 1), "seed %d step %d: vel %f with mode %d", seed, i, vel, mode);
            ties += mode == 2;
            ratchets += mode >= 3;
            rests += mode == 1;
            chancy += getParam (p, ("seqProb" + n).toRawUTF8()) < 1.0f;
            CHECK (getParam (p, ("seqMode" + juce::String (i + 8)).toRawUTF8()) == (float) mode, "seed %d: bar 2 step %d mode differs", seed, i);
        }
    }
    CHECK (ties >= 10 && ratchets >= 4 && chancy >= 8 && rests >= 20, "ties %d ratchets %d chancy %d rests %d", ties, ratchets, chancy, rests);
}

// TIE holds the note: no decay through the tied step, pitch moves on, then it decays
static void tieHoldsTheNote()
{
    auto render = [] (bool tie)
    {
        DFAMSynthAudioProcessor p;
        deterministicPatch (p);
        slowClock (p);                       // 0.5 s steps
        setParam (p, "vcaDecay", 250.0f);
        setParam (p, "pitchGlide", 0.0f);
        setParam (p, "vco1EgAmt", 0.0f);
        setParam (p, "vco2EgAmt", 0.0f);
        setParam (p, "seqPitch2", 12.0f);
        setParam (p, "seqMode2", tie ? 2.0f : 1.0f);   // TIE or REST
        for (int i = 3; i <= 8; ++i) setParam (p, ("seqMode" + juce::String (i)).toRawUTF8(), 1.0f);
        return renderProc (p, 1.6);
    };
    const auto t = render (true), r = render (false);
    const double start = rms (slice (t, 0.02, 0.08)), tied = rms (slice (t, 0.85, 0.95)), after = rms (slice (t, 1.4, 1.5));
    CHECK (tied > start * 0.5, "tied step decayed: %f vs %f at the hit", tied, start);
    CHECK (after < tied * 0.1, "no decay after the tie: %f vs %f", after, tied);
    CHECK (rms (slice (r, 0.85, 0.95)) < start * 0.05, "REST should have decayed: %f", rms (slice (r, 0.85, 0.95)));
    auto crossings = [] (const std::vector<float>& y) { int n = 0; for (size_t i = 1; i < y.size(); ++i) n += (y[i - 1] < 0) != (y[i] < 0); return n; };
    const int c1 = crossings (slice (t, 0.1, 0.4)), c2 = crossings (slice (t, 0.6, 0.9));
    CHECK (c2 > c1 * 1.6, "pitch did not move up on the tie: %d vs %d crossings", c2, c1);
}

// ---- runner ----------------------------------------------------------------

struct Test { const char* name; void (*fn)(); };
static const Test tests[] = {
    { "modalFundamental", modalFundamental },
    { "modalDecayT60", modalDecayT60 },
    { "structureHarmonic", structureHarmonic },
    { "stabilityModal", stabilityModal },
    { "trackClamp", trackClamp },
    { "combFundamental", combFundamental },
    { "tubeOddHarmonics", tubeOddHarmonics },
    { "stringHarmonics", stringHarmonics },
    { "stabilityComb", stabilityComb },
    { "levelMatch", levelMatch },
    { "modelSwitchWhileRinging", modelSwitchWhileRinging },
    { "paramsExist", paramsExist },
    { "oldStateTurnsResoOff", oldStateTurnsResoOff },
    { "mixZeroUnchanged", mixZeroUnchanged },
    { "resoAudible", resoAudible },
    { "randomBeatReso", randomBeatReso },
    { "stringNoDcTail", stringNoDcTail },
    { "sustainedDroneCeiling", sustainedDroneCeiling },
    { "editorFitScale", editorFitScale },
    { "laneParamsExist", laneParamsExist },
    { "oldStateLoadsSafely", oldStateLoadsSafely },
    { "glideZeroJumps", glideZeroJumps },
    { "glideFullReachesAtStepEnd", glideFullReachesAtStepEnd },
    { "glideRetargetFromCurrent", glideRetargetFromCurrent },
    { "zeroStepsUnchanged", zeroStepsUnchanged },
    { "laneMovesBlockLevelTarget", laneMovesBlockLevelTarget },
    { "laneCutoffPerStep", laneCutoffPerStep },
    { "laneClampAtExtremes", laneClampAtExtremes },
    { "laneGlideIsGradual", laneGlideIsGradual },
    { "laneHoldsWhenStopped", laneHoldsWhenStopped },
    { "pitchGlideNotExtreme", pitchGlideNotExtreme },
    { "laneAssign", laneAssign },
    { "randomBeatLanes", randomBeatLanes },
    { "laneLevelNoClick", laneLevelNoClick },
    { "autoFreeLaneModerate", autoFreeLaneModerate },
    { "grooveNoVco2FreqLane", grooveNoVco2FreqLane },
    { "lanePositions", lanePositions },
    { "lanePositionsFromHostTick", lanePositionsFromHostTick },
    { "laneLengthParams", laneLengthParams },
    { "polymeterCutoff", polymeterCutoff },
    { "shrinkLengthWhilePlaying", shrinkLengthWhilePlaying },
    { "delaySyncTime", delaySyncTime },
    { "delaySyncIgnoresRate", delaySyncIgnoresRate },
    { "delaySyncClamp", delaySyncClamp },
    { "reverbDecayGrowsWithSize", reverbDecayGrowsWithSize },
    { "reverbStereo", reverbStereo },
    { "reverbStableLong", reverbStableLong },
    { "gateCutsTail", gateCutsTail },
    { "gateHoldsOnSustain", gateHoldsOnSustain },
    { "reverbModeParam", reverbModeParam },
    { "randomReverbModes", randomReverbModes },
    { "rightClickDragKeepsSteps", rightClickDragKeepsSteps },
    { "pingPongAlternates", pingPongAlternates },
    { "pingPongOffIsCentred", pingPongOffIsCentred },
    { "recipeTypesReached", recipeTypesReached },
    { "snareLanesOnlySnareSteps", snareLanesOnlySnareSteps },
    { "snareTypesSoundDifferent", snareTypesSoundDifferent },
    { "kickTypesSoundDifferent", kickTypesSoundDifferent },
    { "bassTypesSoundDifferent", bassTypesSoundDifferent },
    { "recipesBounded", recipesBounded },
    { "snareAndHatsBrightForEveryKick", snareAndHatsBrightForEveryKick },
    { "kickNotCutOff", kickNotCutOff },
    { "industrialKeepsDrive", industrialKeepsDrive },
    { "metalResonatorAudible", metalResonatorAudible },
    { "foldZeroIsIdentity", foldZeroIsIdentity },
    { "foldAddsHarmonics", foldAddsHarmonics },
    { "foldLevelSteady", foldLevelSteady },
    { "foldLowAliasing", foldLowAliasing },
    { "foldConstantInputFinite", foldConstantInputFinite },
    { "foldParamExists", foldParamExists },
    { "foldBrightensVoice", foldBrightensVoice },
    { "foldLaneMoves", foldLaneMoves },
    { "oldStateDefaultsNewParams", oldStateDefaultsNewParams },
    { "randomRollsFold", randomRollsFold },
    { "banksDiffer", banksDiffer },
    { "bankNoAlias", bankNoAlias },
    { "bankFramesBounded", bankFramesBounded },
    { "positionNames", positionNames },
    { "classicBankUnchanged", classicBankUnchanged },
    { "bankSwitchNoClick", bankSwitchNoClick },
    { "bankSyncFm", bankSyncFm },
    { "bankParamsExist", bankParamsExist },
    { "bankChangesVoice", bankChangesVoice },
    { "bankSwitchInSynthNoClick", bankSwitchInSynthNoClick },
    { "randomRollsBanks", randomRollsBanks },
    { "sineRecipesKeepClassic", sineRecipesKeepClassic },
    { "foldTurnOnOffNoClick", foldTurnOnOffNoClick },
    { "foldLowAmountNoNotch", foldLowAmountNoNotch },
    { "bankDoubleSwitchNoClick", bankDoubleSwitchNoClick },
    { "waveHostTextNotClassicNames", waveHostTextNotClassicNames },
    { "resoSyncParam", resoSyncParam },
    { "resoSyncFrequencies", resoSyncFrequencies },
    { "resoSyncInSynth", resoSyncInSynth },
    { "resoSyncChipCycles", resoSyncChipCycles },
    { "randomRollsResoFree", randomRollsResoFree },
    { "freqKnobSnapsToSemitones", freqKnobSnapsToSemitones },
    { "knobTypedValue", knobTypedValue },
    { "knobClickValueOpensEditor", knobClickValueOpensEditor },
    { "knobWheelSteps", knobWheelSteps },
    { "randomBeatUnchangedByRefactor", randomBeatUnchangedByRefactor },
    { "basicBeatKits", basicBeatKits },
    { "randomRhythmKeepsKit", randomRhythmKeepsKit },
    { "randomKitKeepsRhythm", randomKitKeepsRhythm },
    { "randomRhythmOnOldBeatPreset", randomRhythmOnOldBeatPreset },
    { "randomRhythmAndKitOnGroove", randomRhythmAndKitOnGroove },
    { "randomButtonsAreIcons", randomButtonsAreIcons },
    { "initPatchIsSine", initPatchIsSine },
    { "lfoDivisionNames", lfoDivisionNames },
    { "lfoSyncRateUsesDivision", lfoSyncRateUsesDivision },
    { "lfoKnobShowsDivisionsWhenSynced", lfoKnobShowsDivisionsWhenSynced },
    { "stepModesRestAndTie", stepModesRestAndTie },
    { "ratchetsSpreadInsideTheStep", ratchetsSpreadInsideTheStep },
    { "ratchetsFollowTheHost", ratchetsFollowTheHost },
    { "probabilityGatesSteps", probabilityGatesSteps },
    { "restStepsInTheSynth", restStepsInTheSynth },
    { "stepRowCyclesModes", stepRowCyclesModes },
    { "probRowAndTallerWindow", probRowAndTallerWindow },
    { "probDiceIsGentle", probDiceIsGentle },
    { "probRowDiceButton", probRowDiceButton },
    { "grooveUsesStepModes", grooveUsesStepModes },
    { "tieHoldsTheNote", tieHoldsTheNote },
};

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::String filter = argc > 1 ? juce::String (argv[1]) : juce::String();
    for (auto& t : tests)
    {
        if (filter.isNotEmpty() && ! juce::String (t.name).contains (filter)) continue;
        currentOk = true;
        t.fn();
        std::printf ("%s %s\n", currentOk ? "PASS" : "FAIL", t.name);
    }
    std::printf (failures == 0 ? "ALL PASSED\n" : "%d FAILURE(S)\n", failures);
    return failures;
}
