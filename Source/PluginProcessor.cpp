#include "LfoDivisions.h"
#include "PluginProcessor.h"
#include "DSP/WaveBanks.h"
#include <cstring>
#include "PluginEditor.h"

DFAMSynthAudioProcessor::DFAMSynthAudioProcessor()
    : AudioProcessor(BusesProperties()
                     .withOutput("Output", juce::AudioChannelSet::stereo(), true))
    , apvts(*this, nullptr, "Parameters", createParameterLayout())
{
    // Cache parameter pointers - VCO section
    vcoDecayParam = apvts.getRawParameterValue("vcoDecay");
    seqPitchModParam = apvts.getRawParameterValue("seqPitchMod");
    vco1EgAmtParam = apvts.getRawParameterValue("vco1EgAmt");
    vco1FreqParam = apvts.getRawParameterValue("vco1Freq");
    vco1WaveParam = apvts.getRawParameterValue("vco1Wave");
    vco1LevelParam = apvts.getRawParameterValue("vco1Level");
    subLevelParam = apvts.getRawParameterValue("subLevel");
    noiseLevelParam = apvts.getRawParameterValue("noiseLevel");

    fmAmountParam = apvts.getRawParameterValue("fmAmount");
    hardSyncParam = apvts.getRawParameterValue("hardSync");
    vco2EgAmtParam = apvts.getRawParameterValue("vco2EgAmt");
    vco2FreqParam = apvts.getRawParameterValue("vco2Freq");
    vco2WaveParam = apvts.getRawParameterValue("vco2Wave");
    vco2LevelParam = apvts.getRawParameterValue("vco2Level");

    // Filter section
    filterCutoffParam = apvts.getRawParameterValue("filterCutoff");
    filterModeParam = apvts.getRawParameterValue("filterMode");
    filterResParam = apvts.getRawParameterValue("filterRes");
    vcaEgModeParam = apvts.getRawParameterValue("vcaEgMode");
    vcaLevelParam = apvts.getRawParameterValue("vcaLevel");
    driveParam = apvts.getRawParameterValue("drive");
    foldParam = apvts.getRawParameterValue("fold");
    vco1BankParam = apvts.getRawParameterValue("vco1Bank");
    vco2BankParam = apvts.getRawParameterValue("vco2Bank");

    filterDecayParam = apvts.getRawParameterValue("filterDecay");
    filterEnvAmtParam = apvts.getRawParameterValue("filterEnvAmt");
    noiseVcfModParam = apvts.getRawParameterValue("noiseVcfMod");
    vcaDecayParam = apvts.getRawParameterValue("vcaDecay");

    // Sequencer
    tempoParam = apvts.getRawParameterValue("tempo");
    tempoMultParam = apvts.getRawParameterValue("tempoMult");
    seqRunParam = apvts.getRawParameterValue("seqRun");
    pitchGlideParam = apvts.getRawParameterValue("pitchGlide");
    panGlideParam = apvts.getRawParameterValue("panGlide");
    for (int l = 0; l < LaneTargets::kNumFreeLanes; ++l)
    {
        laneTargetParams[(size_t) l] = apvts.getRawParameterValue(LaneTargets::targetParamId(l));
        laneGlideParams[(size_t) l] = apvts.getRawParameterValue(LaneTargets::glideParamId(l));
        for (int i = 0; i < Sequencer::MAX_STEPS; ++i)
            laneStepParams[(size_t) l][(size_t) i] = apvts.getRawParameterValue(LaneTargets::stepParamId(l, i));
        laneLenParams[(size_t) l] = apvts.getRawParameterValue(LaneTargets::lenParamId(l));
    }
    fixedLenParams[0] = apvts.getRawParameterValue("lenPitch");
    fixedLenParams[1] = apvts.getRawParameterValue("lenVel");
    fixedLenParams[2] = apvts.getRawParameterValue("lenPan");
    fixedLenParams[3] = apvts.getRawParameterValue("lenProb");
    for (size_t t = 1; t < LaneTargets::table.size(); ++t)
        laneTargetRanged[t] = dynamic_cast<juce::RangedAudioParameter*>(apvts.getParameter(LaneTargets::table[t].paramId));
    droneParam = apvts.getRawParameterValue("drone");
    midiHoldParam = apvts.getRawParameterValue("midiHold");

    for (int i = 0; i < Sequencer::MAX_STEPS; ++i)
    {
        seqPitchParams[i] = apvts.getRawParameterValue("seqPitch" + juce::String(i + 1));
        seqVelParams[i] = apvts.getRawParameterValue("seqVel" + juce::String(i + 1));
        seqPanParams[i] = apvts.getRawParameterValue("seqPan" + juce::String(i + 1));
        seqModeParams[i] = apvts.getRawParameterValue("seqMode" + juce::String(i + 1));
        seqProbParams[i] = apvts.getRawParameterValue("seqProb" + juce::String(i + 1));
    }

    // Delay
    delayTimeParam = apvts.getRawParameterValue("delayTime");
    delayFeedbackParam = apvts.getRawParameterValue("delayFeedback");
    delayFilterParam = apvts.getRawParameterValue("delayFilter");
    delayMixParam = apvts.getRawParameterValue("delayMix");
    delaySyncParam = apvts.getRawParameterValue("delaySync");
    delayPingPongParam = apvts.getRawParameterValue("delayPingPong");
    delayDivParam = apvts.getRawParameterValue("delayDiv");

    // Reverb
    reverbDecayParam = apvts.getRawParameterValue("reverbDecay");
    reverbFilterParam = apvts.getRawParameterValue("reverbFilter");
    reverbMixParam = apvts.getRawParameterValue("reverbMix");
    reverbModeParam = apvts.getRawParameterValue("reverbMode");

    // Sequencer swing/direction
    swingParam = apvts.getRawParameterValue("swing");
    seqDirectionParam = apvts.getRawParameterValue("seqDirection");
    hostSyncParam = apvts.getRawParameterValue("hostSync");

    // Ring modulator
    ringModFreqParam = apvts.getRawParameterValue("ringModFreq");
    ringModMixParam = apvts.getRawParameterValue("ringModMix");

    // Resonator
    resoModelParam = apvts.getRawParameterValue("resoModel");
    resoTuneParam = apvts.getRawParameterValue("resoTune");
    resoTrackParam = apvts.getRawParameterValue("resoTrack");
    resoSyncParam = apvts.getRawParameterValue("resoSync");
    resoDecayParam = apvts.getRawParameterValue("resoDecay");
    resoToneParam = apvts.getRawParameterValue("resoTone");
    resoStructureParam = apvts.getRawParameterValue("resoStructure");
    resoMixParam = apvts.getRawParameterValue("resoMix");

    // Scale quantization
    scaleTypeParam = apvts.getRawParameterValue("scaleType");
    scaleRootParam = apvts.getRawParameterValue("scaleRoot");

    // Mod matrix
    lfoRateParam = apvts.getRawParameterValue("lfoRate");
    lfoWaveParam = apvts.getRawParameterValue("lfoWave");
    lfoSyncParam = apvts.getRawParameterValue("lfoSync");

    for (int i = 0; i < NUM_MOD_SLOTS; ++i)
    {
        juce::String num = juce::String(i + 1);
        modSrcParams[i] = apvts.getRawParameterValue("modSrc" + num);
        modDstParams[i] = apvts.getRawParameterValue("modDst" + num);
        modAmtParams[i] = apvts.getRawParameterValue("modAmt" + num);
    }
}

DFAMSynthAudioProcessor::~DFAMSynthAudioProcessor()
{
}

namespace
{
    // Human-readable parameter text, used by the host and by the editor.
    enum class Fmt { Ms, Semis, Hz, HzFine, Percent, Bipolar, Seconds, Bpm, Pan, Wave };

    juce::String formatValue(Fmt f, float v)
    {
        switch (f)
        {
            case Fmt::Ms:      return v >= 1000.0f ? juce::String(v / 1000.0f, 2) + " s" : juce::String(juce::roundToInt(v)) + " ms";
            case Fmt::Seconds: return v >= 1.0f ? juce::String(v, 2) + " s" : juce::String(v * 1000.0f, v < 0.01f ? 1 : 0) + " ms";
            case Fmt::Semis:
            {
                const bool whole = std::abs(v - std::round(v)) < 0.05f;
                auto t = whole ? juce::String(juce::roundToInt(v)) : juce::String(v, 1);
                return (v > 0.04f ? "+" : "") + t + " st";
            }
            case Fmt::Hz:      return v >= 1000.0f ? juce::String(v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : juce::String(juce::roundToInt(v)) + " Hz";
            case Fmt::HzFine:  return juce::String(v, v < 10.0f ? 2 : 1) + " Hz";
            case Fmt::Percent: return juce::String(juce::roundToInt(v * 100.0f)) + "%";
            case Fmt::Bipolar:
            {
                const int pc = juce::roundToInt(v * 100.0f);
                return (pc > 0 ? "+" : "") + juce::String(pc) + "%";
            }
            case Fmt::Bpm:     return juce::String(v, 1);
            case Fmt::Pan:
            {
                const int pc = juce::roundToInt(std::abs(v) * 100.0f);
                return pc == 0 ? juce::String("C") : (v < 0 ? "L" : "R") + juce::String(pc);
            }
            // The host cannot know the VCO's bank: plain position. The editor's
            // WAVE knob names it per bank ("Tri>Square", "A>E", "REED" ...).
            case Fmt::Wave:    return juce::String(juce::roundToInt(v * 100.0f)) + "%";
        }
        return juce::String(v);
    }

    float parseValue(Fmt f, const juce::String& text)
    {
        auto t = text.trim();
        if (f == Fmt::Pan)
        {
            if (t.startsWithIgnoreCase("L")) return -t.substring(1).getFloatValue() / 100.0f;
            if (t.startsWithIgnoreCase("R")) return t.substring(1).getFloatValue() / 100.0f;
            return 0.0f;
        }
        float v = t.getFloatValue();
        if (f == Fmt::Percent || f == Fmt::Bipolar || f == Fmt::Wave) return v / 100.0f;
        if ((f == Fmt::Hz || f == Fmt::HzFine) && t.containsIgnoreCase("k")) return v * 1000.0f;
        if (f == Fmt::Ms && t.endsWithIgnoreCase(" s")) return v * 1000.0f;
        if (f == Fmt::Seconds && t.containsIgnoreCase("ms")) return v / 1000.0f;
        return v;
    }

    juce::AudioParameterFloatAttributes floatAttr(Fmt f)
    {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([f](float v, int) { return formatValue(f, v); })
            .withValueFromStringFunction([f](const juce::String& t) { return parseValue(f, t); });
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout DFAMSynthAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // ===== ROW 1: VCO DECAY, SEQ PITCH MOD, VCO1 EG AMT, VCO1 FREQ, VCO1 WAVE, VCO1 LEVEL, NOISE LEVEL, CUTOFF, RESONANCE, VCA EG, VOLUME =====

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("vcoDecay", 1), "VCO Decay",
        juce::NormalisableRange<float>(10.0f, 2000.0f, 1.0f, 0.4f), 200.0f, floatAttr(Fmt::Ms)));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("seqPitchMod", 1), "Seq Pitch Mod",
        juce::StringArray("VCO 1&2", "OFF", "VCO 2"), 0));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("vco1EgAmt", 1), "VCO1 EG Amount",
        juce::NormalisableRange<float>(-1.0f, 1.0f, 0.01f), 0.0f, floatAttr(Fmt::Bipolar)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("vco1Freq", 1), "VCO1 Pitch",
        juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f, floatAttr(Fmt::Semis))); // C2 = 0, +/-2 octaves

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("vco1Wave", 1), "VCO1 Wave",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.33f, floatAttr(Fmt::Wave))); // 0=sine, 0.33=tri, 0.66=sq, 1=chaos

    // Wave bank: what the WAVE knob morphs through (CLASSIC = sine > tri > square > chaos)
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("vco1Bank", 1), "VCO1 Bank",
        juce::StringArray("CLASSIC", "VOCAL", "DIGITAL", "ORGAN", "NOISE"), 0));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("vco1Level", 1), "VCO1 Level",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.5f, floatAttr(Fmt::Percent)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("subLevel", 1), "Sub Level",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.5f, floatAttr(Fmt::Percent)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("noiseLevel", 1), "Noise Level",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.0f, floatAttr(Fmt::Percent)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("filterCutoff", 1), "Filter Cutoff",
        juce::NormalisableRange<float>(20.0f, 20000.0f, 0.1f, 0.25f), 1000.0f, floatAttr(Fmt::Hz)));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("filterMode", 1), "Filter HP/LP", false)); // false=LP, true=HP

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("filterRes", 1), "Filter Resonance",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.2f, floatAttr(Fmt::Percent)));

    // Drive: pushes the mix into the ladder's saturating input, plus a post-filter
    // saturation stage. Where the DFAM's grit comes from.
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("drive", 1), "Drive",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.3f, floatAttr(Fmt::Percent)));

    // Fold: a sine wavefolder on the mix before the filter (metallic, glassy overtones)
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("fold", 1), "Fold",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.0f, floatAttr(Fmt::Percent)));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("vcaEgMode", 1), "VCA Attack Fast/Slow", false)); // false=fast, true=slow attack

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("vcaLevel", 1), "Volume",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.8f, floatAttr(Fmt::Percent)));

    // ===== ROW 2: FM AMOUNT, HARD SYNC, VCO2 EG AMT, VCO2 FREQ, VCO2 WAVE, VCO2 LEVEL, VCF DECAY, VCF EG AMT, NOISE/VCF MOD, VCA DECAY =====

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("fmAmount", 1), "1-2 FM Amount (VCO 1 -> VCO 2)",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.0f, floatAttr(Fmt::Percent)));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("hardSync", 1), "Hard Sync (VCO 2 to VCO 1)", false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("vco2EgAmt", 1), "VCO2 EG Amount",
        juce::NormalisableRange<float>(-1.0f, 1.0f, 0.01f), 0.0f, floatAttr(Fmt::Bipolar)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("vco2Freq", 1), "VCO2 Pitch",
        juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f, floatAttr(Fmt::Semis))); // C2 = 0, +/-2 octaves

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("vco2Wave", 1), "VCO2 Wave",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.33f, floatAttr(Fmt::Wave))); // 0=sine, 0.33=tri, 0.66=sq, 1=chaos

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("vco2Bank", 1), "VCO2 Bank",
        juce::StringArray("CLASSIC", "VOCAL", "DIGITAL", "ORGAN", "NOISE"), 0));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("vco2Level", 1), "VCO2 Level",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.5f, floatAttr(Fmt::Percent)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("filterDecay", 1), "VCF Decay",
        juce::NormalisableRange<float>(10.0f, 2000.0f, 1.0f, 0.4f), 200.0f, floatAttr(Fmt::Ms)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("filterEnvAmt", 1), "VCF EG Amount",
        juce::NormalisableRange<float>(-1.0f, 1.0f, 0.01f), 0.5f, floatAttr(Fmt::Bipolar)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("noiseVcfMod", 1), "Noise/VCF Mod",
        juce::NormalisableRange<float>(-1.0f, 1.0f, 0.01f), 0.0f, floatAttr(Fmt::Bipolar)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("vcaDecay", 1), "VCA Decay",
        juce::NormalisableRange<float>(10.0f, 2000.0f, 1.0f, 0.4f), 200.0f, floatAttr(Fmt::Ms)));

    // ===== DELAY =====
    // Very short minimum for Karplus-Strong (0.0001s = 0.1ms = 10kHz)
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("delayTime", 1), "Delay Time",
        juce::NormalisableRange<float>(0.0f, 2.0f, 0.0001f, 0.25f), 0.0f, floatAttr(Fmt::Seconds)));

    // Delay sync: TIME becomes a note value that follows the song tempo
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("delaySync", 1), "Delay Sync", false));
    // Ping-pong: echoes alternate left / right (first echo left)
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("delayPingPong", 1), "Delay Ping Pong", false));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("delayDiv", 1), "Delay Time (Sync)",
        juce::StringArray("1/32", "1/16T", "1/16", "1/16D", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D", "1/2"), 5));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("delayFeedback", 1), "Delay Feedback",
        juce::NormalisableRange<float>(0.0f, 0.95f, 0.01f), 0.3f, floatAttr(Fmt::Percent)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("delayFilter", 1), "Delay Filter",
        juce::NormalisableRange<float>(200.0f, 20000.0f, 1.0f, 0.3f), 8000.0f, floatAttr(Fmt::Hz)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("delayMix", 1), "Delay Mix",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.0f, floatAttr(Fmt::Percent)));

    // ===== REVERB =====
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("reverbDecay", 1), "Reverb Decay",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.5f, floatAttr(Fmt::Percent)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("reverbFilter", 1), "Reverb Filter",
        juce::NormalisableRange<float>(200.0f, 20000.0f, 1.0f, 0.3f), 8000.0f, floatAttr(Fmt::Hz)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("reverbMix", 1), "Reverb Mix",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.0f, floatAttr(Fmt::Percent)));

    // PLATE: SIZE = decay time. GATE: 80s gated reverb, SIZE = gate time (80-600 ms)
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("reverbMode", 1), "Reverb Mode", juce::StringArray("Plate", "Gate"), 0));

    // ===== RING MODULATOR =====
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("ringModFreq", 1), "Ring Mod Freq",
        juce::NormalisableRange<float>(1.0f, 5000.0f, 1.0f, 0.3f), 440.0f, floatAttr(Fmt::Hz)));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("ringModMix", 1), "Ring Mod Mix",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.0f, floatAttr(Fmt::Percent)));

    // ===== RESONATOR (after the VCA, before the FX) =====
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("resoModel", 1), "Resonator Model",
        juce::StringArray("Metal", "Wood", "Glass", "Gong", "String", "Tube"), 0));
    {
        juce::NormalisableRange<float> tune(30.0f, 2000.0f);
        tune.setSkewForCentre(250.0f);
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID("resoTune", 1), "Resonator Tune", tune, 220.0f, floatAttr(Fmt::Hz)));
    }
    // SYNC OSC: tune the resonator to VCO 1's base pitch (FREQ knob), as is or an octave down / up
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("resoSync", 1), "Resonator Sync Osc",
        juce::StringArray("FREE", "OSC", "OSC -1", "OSC +1"), 0));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("resoTrack", 1), "Resonator Track",
        juce::NormalisableRange<float>(0.0f, 1.0f), 1.0f, floatAttr(Fmt::Percent)));
    {
        juce::NormalisableRange<float> decay(0.05f, 8.0f);
        decay.setSkewForCentre(1.0f);
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID("resoDecay", 1), "Resonator Decay", decay, 1.5f, floatAttr(Fmt::Seconds)));
    }
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("resoTone", 1), "Resonator Tone",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.6f, floatAttr(Fmt::Percent)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("resoStructure", 1), "Resonator Structure",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.5f, floatAttr(Fmt::Percent)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("resoMix", 1), "Resonator Mix",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.0f, floatAttr(Fmt::Percent)));

    // ===== SEQUENCER =====

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("tempo", 1), "Tempo",
        juce::NormalisableRange<float>(30.0f, 300.0f, 0.1f), 120.0f, floatAttr(Fmt::Bpm)));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("tempoMult", 1), "Tempo Multiplier",
        juce::StringArray("1/4x", "1/2x", "1x", "2x", "4x"), 2));  // Default: 1x

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("swing", 1), "Swing",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.5f, floatAttr(Fmt::Percent)));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("seqDirection", 1), "Seq Direction",
        juce::StringArray("Forward", "Backward", "PingPong"), 0));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("hostSync", 1), "Host Sync", false));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("seqRun", 1), "Seq Run", false));

    // Lane glides: fraction of a step over which a lane moves to its new value
    // (0 = jump, 1 = arrives exactly at the end of the step)
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("pitchGlide", 1), "Pitch Glide",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.0f, floatAttr(Fmt::Percent)));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("panGlide", 1), "Pan Glide",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.0f, floatAttr(Fmt::Percent)));

    // Drone mode: when ON, envelopes don't retrigger on each step
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("drone", 1), "Drone Mode", false));

    // MIDI Hold: when ON, note-offs are ignored (sustain all notes)
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("midiHold", 1), "MIDI Hold", false));

    // Sequencer step parameters (16 per lane; each lane plays its own length)
    for (int i = 0; i < Sequencer::MAX_STEPS; ++i)
    {
        juce::String num = juce::String(i + 1);

        params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("seqPitch" + num, 1), "Step " + num + " Pitch",
        juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f, floatAttr(Fmt::Semis)));

        params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("seqVel" + num, 1), "Step " + num + " Velocity",
        juce::NormalisableRange<float>(0.0f, 1.0f), 0.8f, floatAttr(Fmt::Percent)));

        params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("seqPan" + num, 1), "Step " + num + " Pan",
        juce::NormalisableRange<float>(-1.0f, 1.0f, 0.01f), 0.0f, floatAttr(Fmt::Pan)));

        // STEP row: what the step does; PROB row: its chance to play
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("seqMode" + num, 1), "Step " + num + " Mode",
        juce::StringArray("PLAY", "REST", "TIE", "x2", "x3", "x4"), 0));

        params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("seqProb" + num, 1), "Step " + num + " Probability",
        juce::NormalisableRange<float>(0.0f, 1.0f), 1.0f, floatAttr(Fmt::Percent)));
    }

    // Lane lengths (1..16 steps): lanes of different lengths drift against each other
    for (auto* id : { "lenPitch", "lenVel", "lenPan", "lenProb" })
        params.push_back(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID(id, 1), juce::String(id).replace("len", "Length "), 1, Sequencer::MAX_STEPS, Sequencer::NUM_STEPS));

    // Free lanes: each modulates one assignable knob per step, as an offset
    // around the knob (-1..+1 = -100..+100 % of the knob's range)
    for (int l = 0; l < LaneTargets::kNumFreeLanes; ++l)
    {
        const juce::String ln (l + 1);
        for (int i = 0; i < Sequencer::MAX_STEPS; ++i)
            params.push_back(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID(LaneTargets::stepParamId(l, i), 1), "Lane " + ln + " Step " + juce::String(i + 1),
                juce::NormalisableRange<float>(-1.0f, 1.0f, 0.01f), 0.0f, floatAttr(Fmt::Bipolar)));

        const int defaultTarget = l == 0 ? LaneTargets::indexOf("vco1Wave")
                                : l == 1 ? LaneTargets::indexOf("ringModFreq") : 0;
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(LaneTargets::targetParamId(l), 1), "Lane " + ln + " Target",
            LaneTargets::choiceNames(), defaultTarget));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(LaneTargets::glideParamId(l), 1), "Lane " + ln + " Glide",
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.0f, floatAttr(Fmt::Percent)));
        params.push_back(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID(LaneTargets::lenParamId(l), 1), "Lane " + ln + " Length", 1, Sequencer::MAX_STEPS, Sequencer::NUM_STEPS));
    }

    // ===== SCALE QUANTIZATION =====
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("scaleType", 1), "Scale Type",
        juce::StringArray("OFF", "Major", "Minor", "Harmonic Min", "Pent Major", "Pent Minor",
                          "Blues", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Locrian", "Whole Tone"), 0));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("scaleRoot", 1), "Scale Root",
        juce::StringArray("C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"), 0));

    // ===== MOD MATRIX =====
    // LFO controls
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("lfoRate", 1), "LFO Rate",
        juce::NormalisableRange<float>(0.1f, 20.0f, 0.01f, 0.4f), 1.0f, floatAttr(Fmt::HzFine)));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("lfoWave", 1), "LFO Wave",
        juce::StringArray("Sine", "Triangle", "Square", "Saw Up", "Saw Down", "S&H"), 0));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("lfoSync", 1), "LFO Tempo Sync", false));

    // Mod slots (4 slots, each with source, destination, amount)
    // Sources: OFF, LFO, Pitch Env, Filter Env, VCA Env, Velocity, Random
    // Destinations: OFF, Flt Cut, Flt Res, VCO1 Pitch, VCO2 Pitch, Ring Freq, Pan, VCO1 Level, VCO2 Level
    for (int i = 0; i < 4; ++i)
    {
        juce::String num = juce::String(i + 1);

        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID("modSrc" + num, 1), "Mod Slot " + num + " Source",
            juce::StringArray("OFF", "LFO", "Pitch Env", "Filter Env", "VCA Env", "Velocity", "Random", "Seq Pitch"), 0));

        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID("modDst" + num, 1), "Mod Slot " + num + " Dest",
            // index 11 modulates the VCF EG *amount* (it was mislabelled "VCF Decay")
            juce::StringArray("OFF", "Flt Cut", "Flt Res", "VCO1 Pitch", "VCO2 Pitch", "Ring Freq", "Pan", "VCO1 Lvl", "VCO2 Lvl", "VCA Decay", "Noise VCF", "VCF EG Amt", "FM Amt", "Noise Lvl",
                             "Reso Tune", "Reso Track", "Reso Decay", "Reso Tone", "Reso Struct", "Reso Mix", "Fold"), 0));

        params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("modAmt" + num, 1), "Mod Slot " + num + " Amount",
        juce::NormalisableRange<float>(-1.0f, 1.0f, 0.01f), 0.0f, floatAttr(Fmt::Bipolar)));
    }

    return { params.begin(), params.end() };
}

const juce::String DFAMSynthAudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool DFAMSynthAudioProcessor::acceptsMidi() const { return true; }
bool DFAMSynthAudioProcessor::producesMidi() const { return false; }
bool DFAMSynthAudioProcessor::isMidiEffect() const { return false; }
double DFAMSynthAudioProcessor::getTailLengthSeconds() const { return 8.0; }  // delay + reverb tails
int DFAMSynthAudioProcessor::getNumPrograms() { return 1; }
int DFAMSynthAudioProcessor::getCurrentProgram() { return 0; }
void DFAMSynthAudioProcessor::setCurrentProgram(int) {}
const juce::String DFAMSynthAudioProcessor::getProgramName(int) { return {}; }
void DFAMSynthAudioProcessor::changeProgramName(int, const juce::String&) {}

void DFAMSynthAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;

    vco1.prepare(sampleRate);
    vco2.prepare(sampleRate);
    subOsc.prepare(sampleRate);
    noise.prepare(sampleRate);
    filter.prepare(sampleRate);
    folder.prepare(sampleRate);
    reso.prepare(sampleRate);
    resoIdle = true;
    resoSilentSamples = 0;
    pitchEnv.prepare(sampleRate);
    filterEnv.prepare(sampleRate);
    vcaEnv.prepare(sampleRate);
    vcaEnv.setAttackTime(1.5f);  // tiny ramp: kills the retrigger click, keeps the punch
    sequencer.prepare(sampleRate);

    // Initialize delay buffer (max 2 s of delay + up to 1/C2 of Karplus-Strong period)
    // assign() (not resize) so a re-prepare also clears old audio out of the buffer
    delayBufferSize = static_cast<int>(sampleRate * 2.1) + 4;
    delayBuffer.assign(static_cast<size_t>(delayBufferSize), 0.0f);
    delayBufferR.assign(static_cast<size_t>(delayBufferSize), 0.0f);
    delayFilterStateR = 0.0f;
    delayWritePos = 0;
    delayFilterState = 0.0f;

    // Initialize reverb
    reverb.prepare(sampleRate);

    // Initialize reverb pre-delay buffer (max 100ms)
    reverbPreDelaySize = static_cast<int>(sampleRate * 0.1);
    reverbPreDelayL.assign(static_cast<size_t>(reverbPreDelaySize), 0.0f);
    reverbPreDelayR.assign(static_cast<size_t>(reverbPreDelaySize), 0.0f);
    reverbPreDelayWritePos = 0;

    reverbWetL.assign(static_cast<size_t>(juce::jmax(512, samplesPerBlock)), 0.0f);
    reverbMixPerSample.assign(static_cast<size_t>(juce::jmax(512, samplesPerBlock)), 0.0f);
    reverbCoeffPerSample.assign(static_cast<size_t>(juce::jmax(512, samplesPerBlock)), 0.0f);
    pitchGlider.reset(0.0f);
    panGlider.reset(0.0f);
    for (auto& g : laneGliders) g.reset(0.0f);
    laneCarryValid.fill(false);
    reverbWetR.assign(static_cast<size_t>(juce::jmax(512, samplesPerBlock)), 0.0f);
    reverbFilterStateL = reverbFilterStateR = 0.0f;

    smoothedLevel = vcaLevelParam->load();
    smoothedPan = 0.0f;
}

void DFAMSynthAudioProcessor::copyScope(float* dest, int numSamples) const
{
    numSamples = juce::jmin(numSamples, scopeSize);
    const int end = scopeWritePos.load(std::memory_order_acquire);
    for (int i = 0; i < numSamples; ++i)
        dest[i] = scopeBuffer[static_cast<size_t>((end - numSamples + i + scopeSize) % scopeSize)];
}

void DFAMSynthAudioProcessor::releaseResources()
{
}

bool DFAMSynthAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
        && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    return true;
}

float DFAMSynthAudioProcessor::generateLFO(float waveform)
{
    // waveform: 0=Sine, 1=Triangle, 2=Square, 3=Saw Up, 4=Saw Down, 5=S&H
    int wave = static_cast<int>(waveform);
    float phase = static_cast<float>(lfoPhase);

    switch (wave)
    {
        case 0:  // Sine
            return std::sin(phase * 2.0f * juce::MathConstants<float>::pi);

        case 1:  // Triangle
            if (phase < 0.25f)
                return phase * 4.0f;
            else if (phase < 0.75f)
                return 1.0f - (phase - 0.25f) * 4.0f;
            else
                return -1.0f + (phase - 0.75f) * 4.0f;

        case 2:  // Square
            return phase < 0.5f ? 1.0f : -1.0f;

        case 3:  // Saw Up
            return phase * 2.0f - 1.0f;

        case 4:  // Saw Down
            return 1.0f - phase * 2.0f;

        case 5:  // Sample & Hold (random value held until next cycle)
        {
            if (phase < lfoLastPhase)  // Phase wrapped, new random value
                lfoShValue = audioRng.nextFloat() * 2.0f - 1.0f;
            lfoLastPhase = phase;
            return lfoShValue;
        }

        default:
            return 0.0f;
    }
}

float DFAMSynthAudioProcessor::quantizePitchToScale(float pitchSemitones, int scaleType, int root)
{
    // Scale type 0 = OFF (chromatic), return unchanged
    if (scaleType == 0)
        return pitchSemitones;

    // Scale intervals (semitones from root)
    static const std::vector<std::vector<int>> scales = {
        {},                                    // 0: OFF (not used)
        {0, 2, 4, 5, 7, 9, 11},                // 1: Major
        {0, 2, 3, 5, 7, 8, 10},                // 2: Natural Minor
        {0, 2, 3, 5, 7, 8, 11},                // 3: Harmonic Minor
        {0, 2, 4, 7, 9},                       // 4: Pentatonic Major
        {0, 3, 5, 7, 10},                      // 5: Pentatonic Minor
        {0, 3, 5, 6, 7, 10},                   // 6: Blues
        {0, 2, 3, 5, 7, 9, 10},                // 7: Dorian
        {0, 1, 3, 5, 7, 8, 10},                // 8: Phrygian
        {0, 2, 4, 6, 7, 9, 11},                // 9: Lydian
        {0, 2, 4, 5, 7, 9, 10},                // 10: Mixolydian
        {0, 1, 3, 5, 6, 8, 10},                // 11: Locrian
        {0, 2, 4, 6, 8, 10}                    // 12: Whole Tone
    };

    if (scaleType < 1 || scaleType >= static_cast<int>(scales.size()))
        return pitchSemitones;

    const auto& scale = scales[scaleType];

    // Shift pitch relative to root (root = 0 means C, etc.)
    float shiftedPitch = pitchSemitones - static_cast<float>(root);

    // Find octave and position within octave
    int octave = static_cast<int>(std::floor(shiftedPitch / 12.0f));
    float noteInOctave = shiftedPitch - (octave * 12.0f);

    // Make sure noteInOctave is positive (0-11.99)
    if (noteInOctave < 0.0f)
    {
        noteInOctave += 12.0f;
        octave -= 1;
    }

    // Find the closest note in the scale
    float minDistance = 100.0f;
    int closestNote = 0;

    for (int note : scale)
    {
        float distance = std::abs(noteInOctave - static_cast<float>(note));
        // Also check wrapping (e.g., 11.5 should snap to 0 of next octave)
        float wrapDistance = std::abs(noteInOctave - (static_cast<float>(note) + 12.0f));
        float wrapDistanceNeg = std::abs(noteInOctave - (static_cast<float>(note) - 12.0f));

        if (distance < minDistance)
        {
            minDistance = distance;
            closestNote = note;
        }
        if (wrapDistance < minDistance)
        {
            minDistance = wrapDistance;
            closestNote = note + 12;
        }
        if (wrapDistanceNeg < minDistance)
        {
            minDistance = wrapDistanceNeg;
            closestNote = note - 12;
        }
    }

    // Calculate quantized pitch
    float quantizedPitch = static_cast<float>(octave * 12 + closestNote + root);

    return quantizedPitch;
}

void DFAMSynthAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                            juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    auto totalNumOutputChannels = getTotalNumOutputChannels();

    // Clear buffer
    for (auto i = 0; i < totalNumOutputChannels; ++i)
        buffer.clear(i, 0, buffer.getNumSamples());

    // Process MIDI messages
    keyboardState.processNextMidiBuffer(midiMessages, 0, buffer.getNumSamples(), true);

    // Collect note events with their sample positions; they are applied
    // sample-accurately inside the render loop (was: once per block).
    struct NoteEvent { int pos; bool on; int note; float vel; };
    std::array<NoteEvent, 128> noteEvents;
    int numNoteEvents = 0;
    for (const auto metadata : midiMessages)
    {
        const auto& message = metadata.getMessage();
        if (numNoteEvents < static_cast<int>(noteEvents.size()) && (message.isNoteOn() || message.isNoteOff()))
            noteEvents[static_cast<size_t>(numNoteEvents++)] = { metadata.samplePosition, message.isNoteOn(),
                                                                 message.getNoteNumber(), message.getFloatVelocity() };
    }
    int nextNoteEvent = 0;

    // Read all parameters
    float vcoDecay = vcoDecayParam->load();
    int seqPitchMod = static_cast<int>(seqPitchModParam->load());  // 0=VCO1&2, 1=OFF, 2=VCO2
    float vco1EgAmt = vco1EgAmtParam->load();
    float vco1Freq = vco1FreqParam->load();
    float vco1Wave = vco1WaveParam->load();
    float vco1Level = vco1LevelParam->load();
    float subLevel = subLevelParam->load();
    float noiseLevel = noiseLevelParam->load();

    float fmAmount = fmAmountParam->load();
    bool hardSync = hardSyncParam->load() > 0.5f;
    float vco2EgAmt = vco2EgAmtParam->load();
    float vco2Freq = vco2FreqParam->load();
    float vco2Wave = vco2WaveParam->load();
    float vco2Level = vco2LevelParam->load();

    float filterCutoff = filterCutoffParam->load();
    bool filterModeHP = filterModeParam->load() > 0.5f;
    float filterRes = filterResParam->load();
    bool vcaEgSlow = vcaEgModeParam->load() > 0.5f;
    float vcaLevel = vcaLevelParam->load();
    float drive = driveParam->load();
    float fold = foldParam->load();

    float filterDecay = filterDecayParam->load();
    float filterEnvAmt = filterEnvAmtParam->load();
    float noiseVcfMod = noiseVcfModParam->load();
    float vcaDecay = vcaDecayParam->load();

    float tempo = tempoParam->load();
    int tempoMultIdx = static_cast<int>(tempoMultParam->load());
    const float tempoMultipliers[] = { 0.25f, 0.5f, 1.0f, 2.0f, 4.0f };
    float swing = swingParam->load();
    int seqDirection = static_cast<int>(seqDirectionParam->load());
    bool seqRun = seqRunParam->load() > 0.5f;
    bool hostSync = hostSyncParam->load() > 0.5f;

    // Host sync - override tempo and transport with DAW values, and lock the
    // step grid to the host's musical position (was: free-running, drifting)
    bool hostLocked = false;
    double hostPpq = 0.0;
    if (hostSync)
    {
        if (auto* ph = getPlayHead())
        {
            if (auto posInfo = ph->getPosition())
            {
                // Sync tempo to host
                if (posInfo->getBpm().hasValue())
                    tempo = static_cast<float>(*posInfo->getBpm());

                // Sync transport to host (play/stop)
                seqRun = posInfo->getIsPlaying();

                if (seqRun && posInfo->getPpqPosition().hasValue())
                {
                    hostLocked = true;
                    hostPpq = *posInfo->getPpqPosition();
                }
            }
        }
    }

    // Apply tempo multiplier AFTER host sync so it works in both modes
    tempoMultIdx = juce::jlimit(0, 4, tempoMultIdx);
    const float tempoMult = tempoMultipliers[tempoMultIdx];
    tempo *= tempoMult;
    const double stepsPerBeat = 2.0 * tempoMult;  // 8th-note steps
    const double ppqPerSample = (tempo / tempoMult) / 60.0 / currentSampleRate;

    // Ring modulator parameters
    float ringModFreq = ringModFreqParam->load();
    float ringModMix = ringModMixParam->load();

    // Resonator parameters
    reso.setModel(static_cast<Resonator::Model>(juce::jlimit(0, 5, static_cast<int>(resoModelParam->load()))));
    float resoTune = resoTuneParam->load();
    float resoTrack = resoTrackParam->load();
    const int resoSync = juce::jlimit(0, 3, juce::roundToInt(resoSyncParam->load()));
    float resoDecay = resoDecayParam->load();
    float resoTone = resoToneParam->load();
    float resoStructure = resoStructureParam->load();
    float resoMix = resoMixParam->load();
    ringModPhaseInc = ringModFreq / currentSampleRate;

    // Delay parameters
    float delayTimeSeconds = delayTimeParam->load();
    float delayFeedback = delayFeedbackParam->load();
    float delayFilterCutoff = delayFilterParam->load();
    float delayMix = delayMixParam->load();
    const bool delaySync = delaySyncParam->load() > 0.5f;
    const bool delayPingPong = delayPingPongParam->load() > 0.5f;
    // note value in seconds at the song tempo (host tempo with HOST SYNC; not the RATE multiplier),
    // capped at the 2 s the delay line holds
    const float delaySyncSeconds = static_cast<float>(std::min(2.0,
        delayDivisionBeats(juce::roundToInt(delayDivParam->load())) * 60.0 / std::max(1.0f, tempo / tempoMult)));

    // Reverb parameters
    float reverbDecay = reverbDecayParam->load();
    float reverbFilterCutoff = reverbFilterParam->load();
    float reverbMix = reverbMixParam->load();

    // Calculate reverb filter coefficient
    float reverbFilterCoeff = std::exp(-2.0f * juce::MathConstants<float>::pi * reverbFilterCutoff / static_cast<float>(currentSampleRate));

    // Scale quantization parameters
    int scaleType = static_cast<int>(scaleTypeParam->load());
    int scaleRoot = static_cast<int>(scaleRootParam->load());

    // Mod matrix parameters
    float lfoRate = lfoRateParam->load();
    int lfoWave = static_cast<int>(lfoWaveParam->load());
    bool lfoSync = lfoSyncParam->load() > 0.5f;

    // If tempo-synced, convert rate to divisions of tempo
    // Rate 1.0 = 1 bar, 2.0 = 1/2 note, 4.0 = 1/4 note, etc.
    // SYNC: rate = cycles per beat, snapped to a note value (LfoDivisions)
    double lfoPhaseInc = lfoHz(lfoRate, lfoSync, tempo) / currentSampleRate;

    // Read mod slot parameters
    std::array<int, NUM_MOD_SLOTS> modSrc, modDst;
    std::array<float, NUM_MOD_SLOTS> modAmt;
    for (int i = 0; i < NUM_MOD_SLOTS; ++i)
    {
        modSrc[i] = static_cast<int>(modSrcParams[i]->load());
        modDst[i] = static_cast<int>(modDstParams[i]->load());
        modAmt[i] = modAmtParams[i]->load();
    }

    // Base delay time from slider (will be combined with sequencer pitch in the loop)

    // Calculate lowpass filter coefficient for delay feedback
    float delayFilterCoeff = std::exp(-2.0f * juce::MathConstants<float>::pi * delayFilterCutoff / static_cast<float>(currentSampleRate));

    // Update reverb parameters
    // Improved reverb settings for warmer sound
    reverb.setMode(juce::roundToInt(reverbModeParam->load()));
    reverb.setSize(reverbDecay);

    // Update sequencer step parameters (with scale quantization)
    for (int k = 0; k < 4; ++k)
        sequencer.setLaneLength(k, juce::roundToInt(fixedLenParams[(size_t) k]->load()));
    for (int i = 0; i < Sequencer::MAX_STEPS; ++i)
    {
        float rawPitch = seqPitchParams[i]->load();
        float quantizedPitch = quantizePitchToScale(rawPitch, scaleType, scaleRoot);
        sequencer.setStepPitch(i, quantizedPitch);
        sequencer.setStepVelocity(i, seqVelParams[i]->load());
        sequencer.setStepPan(i, seqPanParams[i]->load());
        sequencer.setStepMode(i, juce::roundToInt(seqModeParams[i]->load()));
        sequencer.setStepProbability(i, seqProbParams[i]->load());
    }

    // Convert semitone pitch to Hz (C2 = 65.41 Hz as base)
    // (MIDI pitch is added per sample below, as pitch modulation)
    const float c2Hz = 65.41f;
    float vco1FreqHz = c2Hz * std::pow(2.0f, vco1Freq / 12.0f);
    float vco2FreqHz = c2Hz * std::pow(2.0f, vco2Freq / 12.0f);

    // Set up oscillators (waveform set per-step in the loop)
    vco1.setFrequency(vco1FreqHz);
    vco1.setWaveformPosition(vco1Wave);  // default, will be overridden per-step
    vco1.setBank(juce::jlimit(0, WaveBanks::kNumBanks - 1, juce::roundToInt(vco1BankParam->load())));
    vco2.setBank(juce::jlimit(0, WaveBanks::kNumBanks - 1, juce::roundToInt(vco2BankParam->load())));
    vco2.setFrequency(vco2FreqHz);
    vco2.setWaveformPosition(vco2Wave);  // default, will be overridden per-step
    subOsc.setFrequency(vco1FreqHz * 0.5f);  // 1 octave below VCO1
    subOsc.setWaveformPosition(0.66f);       // Fixed square wave

    // Set up filter
    filter.setResonance(filterRes);
    filter.setMode(filterModeHP ? LadderFilter::Mode::Highpass : LadderFilter::Mode::Lowpass);

    // Set up envelopes
    pitchEnv.setDecayTime(vcoDecay);
    filterEnv.setDecayTime(filterDecay);

    // VCA envelope - fast or slow mode (slow = 4x longer)
    // VCA EG switch selects the attack, as on the DFAM: fast = snappy (1.5 ms
    // anti-click ramp), slow = swelling attack
    vcaEnv.setAttackTime(vcaEgSlow ? 40.0f : 1.5f);
    vcaEnv.setDecayTime(vcaDecay);

    // Set up sequencer
    sequencer.setTempo(tempo);
    sequencer.setSwing(swing);
    sequencer.setDirection(seqDirection);
    sequencer.setRunning(seqRun);

    // ===== FREE LANES =====
    // Each lane adds its (glided) step value to its target knob's normalised
    // position. Effective values are recomputed every kLaneControlInterval
    // samples; everything derived from a target once per block is re-derived.
    std::array<float*, LaneTargets::table.size()> laneLocal {
        nullptr, &vcoDecay, &vco1EgAmt, &vco1Freq, &vco1Wave, &vco1Level, &vco2EgAmt, &vco2Freq, &vco2Wave,
        &vco2Level, &subLevel, &noiseLevel, &fmAmount, &filterCutoff, &filterRes, &filterDecay, &filterEnvAmt,
        &noiseVcfMod, &drive, &vcaDecay, &ringModFreq, &ringModMix, &delayTimeSeconds, &delayFeedback,
        &delayFilterCutoff, &delayMix, &reverbDecay, &reverbFilterCutoff, &reverbMix, &resoTune, &resoTrack,
        &resoDecay, &resoTone, &resoStructure, &resoMix, &lfoRate, &fold };
    std::array<float, LaneTargets::table.size()> laneBase {};
    for (size_t t = 1; t < laneLocal.size(); ++t)
        laneBase[t] = *laneLocal[t];

    std::array<int, LaneTargets::kNumFreeLanes> laneTarget {};
    std::array<std::array<float, Sequencer::MAX_STEPS>, LaneTargets::kNumFreeLanes> laneSteps {};
    std::array<int, LaneTargets::kNumFreeLanes> laneLen {};
    std::array<float, LaneTargets::kNumFreeLanes> laneGlideAmt {};
    bool anyLane = false;
    for (int l = 0; l < LaneTargets::kNumFreeLanes; ++l)
    {
        const float raw = laneTargetParams[(size_t) l]->load();
        int t = std::isfinite(raw) ? static_cast<int>(std::lround(raw)) : 0;
        if (t < 0 || t >= static_cast<int>(LaneTargets::table.size()) || laneTargetRanged[(size_t) t] == nullptr)
            t = 0;
        laneTarget[(size_t) l] = t;
        laneTargetNow[(size_t) l].store(t, std::memory_order_relaxed);
        anyLane |= t != 0;
        laneGlideAmt[(size_t) l] = laneGlideParams[(size_t) l]->load();
        for (int i = 0; i < Sequencer::MAX_STEPS; ++i)
            laneSteps[(size_t) l][(size_t) i] = juce::jlimit(-1.0f, 1.0f, laneStepParams[(size_t) l][(size_t) i]->load());
        laneLen[(size_t) l] = juce::jlimit(1, Sequencer::MAX_STEPS, juce::roundToInt(laneLenParams[(size_t) l]->load()));
    }
    std::array<bool, LaneTargets::table.size()> laneTargeted {};
    for (int l = 0; l < LaneTargets::kNumFreeLanes; ++l)
        laneTargeted[static_cast<size_t>(laneTarget[(size_t) l])] = laneTarget[(size_t) l] != 0;
    const float pitchGlideAmt = pitchGlideParam->load();
    const float panGlideAmt = panGlideParam->load();

    enum : unsigned { kDerivVco = 1, kDerivEnv = 2, kDerivRing = 4, kDerivDelay = 8, kDerivReverb = 16, kDerivLfo = 32 };
    auto derivedGroup = [] (size_t t) -> unsigned   // no allocation: plain C-string compares
    {
        const char* id = LaneTargets::table[t].paramId;
        auto is = [id] (const char* x) { return std::strcmp(id, x) == 0; };
        if (is("vco1Freq") || is("vco2Freq")) return kDerivVco;
        if (is("vcoDecay") || is("filterDecay") || is("vcaDecay")) return kDerivEnv;
        if (is("ringModFreq")) return kDerivRing;
        if (is("delayFilter")) return kDerivDelay;
        if (is("reverbDecay") || is("reverbFilter")) return kDerivReverb;
        if (is("lfoRate")) return kDerivLfo;
        return 0;
    };
    auto rederive = [&] (unsigned groups)
    {
        if (groups & kDerivVco)
        {
            vco1FreqHz = c2Hz * std::pow(2.0f, vco1Freq / 12.0f);
            vco2FreqHz = c2Hz * std::pow(2.0f, vco2Freq / 12.0f);
            vco1.setFrequency(vco1FreqHz);
            vco2.setFrequency(vco2FreqHz);
            subOsc.setFrequency(vco1FreqHz * 0.5f);
        }
        if (groups & kDerivEnv)
        {
            pitchEnv.setDecayTime(vcoDecay);
            filterEnv.setDecayTime(filterDecay);
            vcaEnv.setDecayTime(vcaDecay);
        }
        if (groups & kDerivRing)
            ringModPhaseInc = ringModFreq / currentSampleRate;
        if (groups & kDerivDelay)
            delayFilterCoeff = std::exp(-2.0f * juce::MathConstants<float>::pi * delayFilterCutoff / static_cast<float>(currentSampleRate));
        if (groups & kDerivReverb)
        {
            reverbFilterCoeff = std::exp(-2.0f * juce::MathConstants<float>::pi * reverbFilterCutoff / static_cast<float>(currentSampleRate));
            reverb.setSize(reverbDecay);
        }
        if (groups & kDerivLfo)
            lfoPhaseInc = lfoHz(lfoRate, lfoSync, tempo) / currentSampleRate;
    };
    // Targets read per sample ramp linearly to each new control point over the
    // next kLaneControlInterval samples (no 32-sample staircase, no clicks)
    std::array<float, LaneTargets::table.size()> laneInc {};
    std::array<int, LaneTargets::table.size()> laneRamping {};
    int numLaneRamping = 0;
    const double laneMinRamp = 0.002 * currentSampleRate;   // even "jump" takes 2 ms: no clicks on levels/mixes

    auto applyLanes = [&]
    {
        numLaneRamping = 0;
        std::array<float, LaneTargets::table.size()> sum {};
        std::array<bool, LaneTargets::table.size()> has {};
        for (int l = 0; l < LaneTargets::kNumFreeLanes; ++l)
            if (const int t = laneTarget[(size_t) l]; t != 0)
            {
                sum[(size_t) t] += laneGliders[(size_t) l].current();
                has[(size_t) t] = true;
            }
        unsigned dirty = 0;
        for (size_t t = 1; t < sum.size(); ++t)
        {
            if (! has[t]) continue;
            float eff = laneBase[t];
            if (sum[t] != 0.0f)
            {
                const auto& range = laneTargetRanged[t]->getNormalisableRange();
                eff = range.convertFrom0to1(juce::jlimit(0.0f, 1.0f, range.convertTo0to1(laneBase[t]) + sum[t]));
            }
            const unsigned group = derivedGroup(t);
            if (group == 0)
            {
                // read per sample: ramp there over the next control interval
                laneInc[t] = (eff - *laneLocal[t]) / static_cast<float>(kLaneControlInterval);
                if (laneInc[t] != 0.0f)
                    laneRamping[static_cast<size_t>(numLaneRamping++)] = static_cast<int>(t);
            }
            else if (eff != *laneLocal[t])
            {
                *laneLocal[t] = eff;
                dirty |= group;
            }
        }
        if (dirty != 0)
            rederive(dirty);
        for (int l = 0; l < LaneTargets::kNumFreeLanes; ++l)
        {
            const int t = laneTarget[(size_t) l];
            laneDisplay[(size_t) l].store(t != 0 ? laneTargetRanged[(size_t) t]->getNormalisableRange().convertTo0to1(*laneLocal[(size_t) t]) : -1.0f,
                                          std::memory_order_relaxed);
        }
    };

    // Per-sample targets continue from where the last block left them (their
    // ramps would otherwise restart from the knob value at every block)
    for (size_t t = 1; t < laneTargeted.size(); ++t)
        if (laneTargeted[t] && laneCarryValid[t] && derivedGroup(t) == 0)
            *laneLocal[t] = laneCarry[t];

    // Check for manual trigger/advance
    bool doManualTrigger = manualTrigger.exchange(false);
    bool doManualAdvance = manualAdvance.exchange(false);

    // Process audio
    auto* leftChannel = buffer.getWritePointer(0);
    auto* rightChannel = totalNumOutputChannels > 1 ? buffer.getWritePointer(1) : nullptr;

    const bool droneOn = droneParam->load() > 0.5f;
    const bool holdActive = midiHoldParam->load() > 0.5f;
    const float smoothCoeff = 1.0f - std::exp(-1.0f / (0.005f * static_cast<float>(currentSampleRate)));  // ~5 ms

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        // MIDI notes at their exact sample position
        bool midiTrigger = false;
        float midiTriggerVel = 1.0f;
        while (nextNoteEvent < numNoteEvents && noteEvents[static_cast<size_t>(nextNoteEvent)].pos <= sample)
        {
            const auto& ev = noteEvents[static_cast<size_t>(nextNoteEvent++)];
            if (ev.on)
            {
                lastMidiNote = ev.note;
                midiNoteActive = true;
                // Pitch offset from C2 (MIDI note 36)
                midiNotePitch = static_cast<float>(lastMidiNote - 36);
                midiTrigger = true;
                midiTriggerVel = ev.vel;
            }
            else if (!holdActive && ev.note == lastMidiNote)
            {
                midiNoteActive = false;
            }
        }
        const float midiPitchOffset = midiNoteActive ? midiNotePitch : 0.0f;

        // Process sequencer
        bool stepTrigger = hostLocked ? sequencer.processHost((hostPpq + sample * ppqPerSample) * stepsPerBeat)
                                      : sequencer.process();
        if (stepTrigger)
            uiTriggerCount.fetch_add(1, std::memory_order_relaxed);
        // envelopes fire on steps that sound and on ratchet repeats (not on REST / TIE)
        bool hitTrigger = sequencer.hitNow();

        // Handle manual advance (only on first sample of block)
        if (sample == 0 && doManualAdvance)
        {
            sequencer.advanceStep();
            stepTrigger = hitTrigger = true;
        }

        // Handle manual trigger
        if (sample == 0 && doManualTrigger)
        {
            stepTrigger = hitTrigger = true;
        }

        // Lanes follow the current step (held while the sequencer is stopped)
        {
            const double sps = sequencer.getSamplesPerStep();
            for (int l = 0; l < LaneTargets::kNumFreeLanes; ++l)
            {
                const int cur = Sequencer::lanePosition(sequencer.getTick(), laneLen[(size_t) l], sequencer.getDirection());
                laneGliders[(size_t) l].setTarget(laneSteps[(size_t) l][(size_t) cur], laneGlideAmt[(size_t) l], sps, laneMinRamp);
                laneGliders[(size_t) l].process();
            }
            if (sample % kLaneControlInterval == 0)
            {
                if (anyLane)
                    applyLanes();
                else if (sample == 0)
                    for (auto& d : laneDisplay) d.store(-1.0f, std::memory_order_relaxed);
            }
            for (int k = 0; k < numLaneRamping; ++k)
            {
                const auto t = static_cast<size_t>(laneRamping[static_cast<size_t>(k)]);
                *laneLocal[t] += laneInc[t];
            }
        }

        // a note tied into the next step (TIE) holds its volume
        vcaEnv.setHold(sequencer.isRunning() && sequencer.holdNow() && !droneOn);
        if (hitTrigger && !droneOn)  // drone: envelopes don't retrigger
        {
            float velocity = sequencer.getCurrentVelocity();
            pitchEnv.trigger(velocity);
            filterEnv.trigger(velocity);
            vcaEnv.trigger(velocity);
        }
        else if (midiTrigger && !droneOn && !sequencer.isRunning())
        {
            // Sequencer stopped: MIDI notes / the on-screen keyboard play the voice
            // directly (previously they only shifted pitch, so nothing sounded)
            pitchEnv.trigger(midiTriggerVel);
            filterEnv.trigger(midiTriggerVel);
            vcaEnv.trigger(midiTriggerVel);
        }

        // Get envelope values
        float pitchEnvValue = pitchEnv.process();
        float filterEnvValue = filterEnv.process();
        float vcaEnvValue = vcaEnv.process();

        // Generate LFO value
        float lfoValue = generateLFO(static_cast<float>(lfoWave));
        lfoPhase += lfoPhaseInc;
        if (lfoPhase >= 1.0)
            lfoPhase -= 1.0;

        // Process mod matrix - initialize modulation accumulators
        float filterCutoffMod = 0.0f;
        float filterResMod = 0.0f;
        float vco1PitchModMatrix = 0.0f;
        float vco2PitchModMatrix = 0.0f;
        float ringFreqMod = 0.0f;
        float panMod = 0.0f;
        float vco1LevelMod = 0.0f;
        float vco2LevelMod = 0.0f;
        float vcaDecayMod = 0.0f;
        float noiseVcfModMod = 0.0f;
        float vcfDecayMod = 0.0f;
        float fmAmountMod = 0.0f;
        float noiseLevelMod = 0.0f;
        float resoTuneMod = 0.0f, resoTrackMod = 0.0f, resoDecayMod = 0.0f;
        float resoToneMod = 0.0f, resoStructMod = 0.0f, resoMixMod = 0.0f;
        float foldMod = 0.0f;

        // Current velocity from sequencer (for velocity mod source)
        float currentVelocity = sequencer.getCurrentVelocity();

        // Random mod source, ~50 Hz update
        if (++randomCounter > static_cast<int>(currentSampleRate / 50.0))
        {
            randomModValue = audioRng.nextFloat() * 2.0f - 1.0f;
            randomCounter = 0;
        }

        for (int slot = 0; slot < NUM_MOD_SLOTS; ++slot)
        {
            if (modSrc[slot] == 0 || modDst[slot] == 0)
                continue;  // Skip if source or dest is OFF

            // Get modulation source value (-1 to +1)
            float srcValue = 0.0f;
            switch (modSrc[slot])
            {
                // Envelopes and velocity stay unipolar (0..1). They used to be
                // remapped to -1..+1, so an idle envelope applied a constant full
                // negative offset (e.g. Filter Env -> Cutoff closed the filter 5 octaves).
                case 1: srcValue = lfoValue; break;           // LFO (bipolar)
                case 2: srcValue = pitchEnvValue; break;      // Pitch Env
                case 3: srcValue = filterEnvValue; break;     // Filter Env
                case 4: srcValue = vcaEnvValue; break;        // VCA Env
                case 5: srcValue = currentVelocity; break;    // Velocity
                case 6: srcValue = randomModValue; break;     // Random (bipolar)
                case 7: srcValue = std::log2(sequencer.getCurrentPitchMultiplier()) * 12.0f / 24.0f; break;  // Seq Pitch (-1..+1 over +/-2 oct)
            }

            // Apply amount
            float modValue = srcValue * modAmt[slot];

            // Route to destination
            switch (modDst[slot])
            {
                case 1: filterCutoffMod += modValue; break;    // Filter Cutoff
                case 2: filterResMod += modValue; break;       // Filter Resonance
                case 3: vco1PitchModMatrix += modValue * 12.0f; break;  // VCO1 Pitch (±12 semitones)
                case 4: vco2PitchModMatrix += modValue * 12.0f; break;  // VCO2 Pitch
                case 5: ringFreqMod += modValue; break;        // Ring Freq
                case 6: panMod += modValue; break;             // Pan
                case 7: vco1LevelMod += modValue * 0.5f; break; // VCO1 Level
                case 8: vco2LevelMod += modValue * 0.5f; break; // VCO2 Level
                case 9: vcaDecayMod += modValue; break;        // VCA Decay
                case 10: noiseVcfModMod += modValue; break;    // Noise VCF Mod
                case 11: vcfDecayMod += modValue; break;       // VCF Decay
                case 12: fmAmountMod += modValue * 0.5f; break; // FM Amount
                case 13: noiseLevelMod += modValue; break;      // Noise Level
                case 14: resoTuneMod += modValue * 3.0f; break; // Reso Tune (±3 octaves)
                case 15: resoTrackMod += modValue; break;       // Reso Track
                case 16: resoDecayMod += modValue; break;       // Reso Decay (×/÷ 4)
                case 17: resoToneMod += modValue; break;        // Reso Tone
                case 18: resoStructMod += modValue; break;      // Reso Structure
                case 19: resoMixMod += modValue; break;         // Reso Mix
                case 20: foldMod += modValue; break;            // Fold
            }
        }

        // Calculate pitch modulation from sequencer with glide/portamento
        float seqPitchSemitones = 0.0f;
        if (seqPitchMod != 1)  // Not OFF
        {
            // Get target pitch from sequencer
            targetGlidePitch = std::log2(sequencer.getCurrentPitchMultiplier()) * 12.0f;

            // Glide: a fraction of the step (drone forces at least 85 %)
            const float g = droneOn ? std::max(pitchGlideAmt, 0.85f) : pitchGlideAmt;
            pitchGlider.setTarget(targetGlidePitch, g, sequencer.getSamplesPerStep());
            currentGlidePitch = pitchGlider.process();
            seqPitchSemitones = currentGlidePitch;
        }

        // Calculate pitch envelope modulation (in semitones, scaled by amount)
        // Add mod matrix pitch modulation
        // EG amount uses a squared curve up to +/-48 st: fine control for subtle
        // pitch drops, deep sweeps for kicks and zaps
        float vco1PitchMod = pitchEnvValue * vco1EgAmt * std::abs(vco1EgAmt) * 48.0f + vco1PitchModMatrix + midiPitchOffset;
        float vco2PitchMod = pitchEnvValue * vco2EgAmt * std::abs(vco2EgAmt) * 48.0f + vco2PitchModMatrix + midiPitchOffset;

        // Add sequencer pitch to appropriate oscillators
        if (seqPitchMod == 0)  // VCO 1&2
        {
            vco1PitchMod += seqPitchSemitones;
            vco2PitchMod += seqPitchSemitones;
        }
        else if (seqPitchMod == 2)  // VCO 2 only
        {
            vco2PitchMod += seqPitchSemitones;
        }

        // Combine VCO wave knobs with sequencer wave modulation
        // Sequencer wave (0-1) adds modulation to the base wave position
        float vco1WaveTarget = std::clamp(vco1Wave, 0.0f, 1.0f);
        float vco2WaveTarget = std::clamp(vco2Wave, 0.0f, 1.0f);

        // In drone mode, smooth waveform transitions to avoid clicks
        bool droneModeWave = droneParam->load() > 0.5f;
        if (droneModeWave)
        {
            float waveSmooth = 1.0f - std::exp(-5.0f / static_cast<float>(currentSampleRate));
            smoothedWave1 += (vco1WaveTarget - smoothedWave1) * waveSmooth;
            smoothedWave2 += (vco2WaveTarget - smoothedWave2) * waveSmooth;
            vco1.setWaveformPosition(smoothedWave1);
            vco2.setWaveformPosition(smoothedWave2);
        }
        else
        {
            vco1.setWaveformPosition(vco1WaveTarget);
            vco2.setWaveformPosition(vco2WaveTarget);
        }

        // DFAM routing: VCO 1 is the master. It frequency-modulates VCO 2
        // ("1-2 FM") and, with SYNC on, hard-syncs VCO 2 to its cycle.
        float vco1Sample = vco1.processWithPitchMod(vco1PitchMod);

        // Apply mod matrix to FM amount
        float modulatedFmAmount = std::clamp(fmAmount + fmAmountMod, 0.0f, 1.0f);
        // Through-zero linear FM: VCO 2's frequency swings by up to FM_INDEX times
        // VCO 1's frequency (knob^1.5 curve). Unlike the old exponential FM
        // (which mostly just detuned VCO 2), this creates strong sidebands, low ones
        // included, so it stays audible with the filter down.
        const double fmIndex = std::pow(static_cast<double>(modulatedFmAmount), 1.5) * FM_INDEX;
        const double fmIncrement = vco1Sample * fmIndex * vco1.getCurrentIncrement();
        // Sync reset lands at VCO 1's exact sub-sample wrap point (band-limited)
        float syncTau = hardSync ? vco1.getLastWrapTau() : -1.0f;
        float vco2Sample = vco2.processWithPitchMod(vco2PitchMod, syncTau, fmIncrement);

        // Generate sub oscillator (follows VCO1 pitch modulation, 1 octave below)
        float subSample = 0.0f;
        if (subLevel > 0.0f)
        {
            subSample = subOsc.processWithPitchMod(vco1PitchMod);
        }

        // Generate noise
        float noiseSample = noise.process();

        // Apply mod matrix level modulation (clamped to 0-1)
        float vco1LevelModulated = std::clamp(vco1Level + vco1LevelMod, 0.0f, 1.0f);
        float vco2LevelModulated = std::clamp(vco2Level + vco2LevelMod, 0.0f, 1.0f);

        // Mix all oscillators
        const float noiseLevelModulated = std::clamp(noiseLevel + noiseLevelMod, 0.0f, 1.0f);
        float mixed = vco1Sample * vco1LevelModulated + vco2Sample * vco2LevelModulated + noiseSample * noiseLevelModulated;
        mixed += subSample * subLevel;

        // Calculate filter cutoff modulation
        // Apply mod matrix to noise VCF mod (noiseVcfModMod adds ±1 to the -1 to +1 range)
        float modulatedNoiseVcfMod = std::clamp(noiseVcfMod + noiseVcfModMod, -1.0f, 1.0f);
        // Apply mod matrix to filter envelope amount (vcfDecayMod scales the env amount)
        float modulatedFilterEnvAmt = std::clamp(filterEnvAmt + vcfDecayMod, -1.0f, 1.0f);
        float cutoffMod = filterEnvValue * modulatedFilterEnvAmt * 10.0f;
        // Directional noise modulation: positive = brighten, negative = darken
        float noiseVcfValue = (modulatedNoiseVcfMod >= 0.0f)
            ? std::abs(noiseSample) * modulatedNoiseVcfMod * 2.0f
            : -std::abs(noiseSample) * modulatedNoiseVcfMod * 2.0f;
        cutoffMod += noiseVcfValue;
        cutoffMod += filterCutoffMod * 5.0f;  // Mod matrix: ±5 octaves

        float modulatedCutoff = filterCutoff * std::pow(2.0f, cutoffMod);
        modulatedCutoff = std::clamp(modulatedCutoff, 20.0f, 20000.0f);

        // Apply resonance modulation
        float modulatedRes = std::clamp(filterRes + filterResMod * 0.5f, 0.0f, 1.0f);

        filter.setCutoff(modulatedCutoff);
        filter.setResonance(modulatedRes);
        // Fold before the filter (West-Coast order): cutoff and VCF EG still tame it
        folder.setAmount(std::clamp(fold + foldMod, 0.0f, 1.0f));
        mixed = folder.process(mixed);

        // Drive: hit the ladder's tanh input harder, then saturate the output
        float filtered = filter.process(mixed * (1.0f + drive * drive * 6.0f));
        if (drive > 0.0f)
        {
            const float postGain = 1.0f + drive * 2.5f;
            filtered = std::tanh(filtered * postGain) / (1.0f + drive * 0.15f);  // keep it about as loud: more drive reads as more aggressive, not quieter
        }

        // Apply VCA envelope (in drone mode, keep VCA open)
        // VCA Decay mod affects the envelope curve (positive = longer sustain, negative = faster decay)
        bool droneMode = droneOn;
        float modulatedVcaEnvValue = vcaEnvValue;
        if (vcaDecayMod > 0.0f)
            modulatedVcaEnvValue = std::pow(vcaEnvValue, 1.0f - vcaDecayMod * 0.8f);  // Slower decay
        else if (vcaDecayMod < 0.0f)
            modulatedVcaEnvValue = std::pow(vcaEnvValue, 1.0f - vcaDecayMod * 2.0f);  // Faster decay
        float vcaValue = droneMode ? 1.0f : modulatedVcaEnvValue;
        smoothedLevel += (vcaLevel - smoothedLevel) * smoothCoeff;  // no zipper noise on the volume knob
        float output = filtered * vcaValue * smoothedLevel;

        // === RESONATOR: the hits excite a resonant body ===
        // Mix 0 leaves the signal bit-identical; the resonator keeps running
        // until its tail has died, then idles and restarts clean.
        {
            const float mix = juce::jlimit(0.0f, 1.0f, resoMix + resoMixMod);
            if (mix > 0.0f)
            {
                resoIdle = false;
                resoSilentSamples = 0;
            }
            else if (! resoIdle && ++resoSilentSamples > static_cast<int>(currentSampleRate * (8.0 * 1.5)))
            {
                reso.reset();
                resoIdle = true;
            }

            if (! resoIdle)
            {
                // SYNC OSC replaces the TUNE knob with VCO 1's base pitch; TRACK
                // still decides how far the resonator follows the step pitch
                const float baseHz = resoSync > 0 ? resoSyncFrequency(resoSync, vco1Freq) : resoTune;
                const float track = juce::jlimit(0.0f, 1.0f, resoTrack + resoTrackMod);
                const float stepSemis = std::log2(sequencer.getCurrentPitchMultiplier()) * 12.0f;
                reso.setFrequency(baseHz * std::exp2(resoTuneMod + track * stepSemis / 12.0f));
                reso.setDecay(resoDecay * std::pow(4.0f, juce::jlimit(-1.0f, 1.0f, resoDecayMod)));
                reso.setTone(juce::jlimit(0.0f, 1.0f, resoTone + resoToneMod));
                reso.setStructure(juce::jlimit(0.0f, 1.0f, resoStructure + resoStructMod));
                const float wet = reso.process(output);
                output += mix * (wet - output);
            }
        }

        // === FX ORDER: Delay (with filter) -> Ring Mod -> Reverb ===

        // 1. Calculate Karplus-Strong tuned delay time from sequencer pitch
        // Base frequency C2 = 65.41 Hz, pitch in semitones offsets this
        const float ksBaseFreq = 65.41f; // C2 (the per-step delay pitch lane is gone)
        float ksDelayTimeSeconds = 1.0f / ksBaseFreq;

        // Combine Karplus-Strong pitch-based delay with base delay time slider
        // Base slider adds offset for fine-tuning or longer echo effects
        float totalDelayTime = delaySync ? delaySyncSeconds : ksDelayTimeSeconds + delayTimeSeconds;
        // Fractional delay with linear interpolation - integer delays detuned the
        // Karplus-Strong pitch badly at high notes (e.g. +36 st was ~30 cents off)
        double delaySamplesF = std::clamp(static_cast<double>(totalDelayTime) * currentSampleRate,
                                          1.0, static_cast<double>(delayBufferSize - 2));
        int delayInt = static_cast<int>(delaySamplesF);
        float delayFrac = static_cast<float>(delaySamplesF - delayInt);

        // Apply delay with lowpass filter in feedback
        int readPos = (delayWritePos - delayInt + delayBufferSize) % delayBufferSize;
        int readPosPrev = (readPos - 1 + delayBufferSize) % delayBufferSize;
        float delayedSample = delayBuffer[static_cast<size_t>(readPos)] * (1.0f - delayFrac)
                            + delayBuffer[static_cast<size_t>(readPosPrev)] * delayFrac;

        // Apply lowpass filter to feedback (one-pole filter)
        delayFilterState = delayFilterState * delayFilterCoeff + delayedSample * (1.0f - delayFilterCoeff);
        float filteredFeedback = delayFilterState;

        float pingPongWetL = 0.0f, pingPongWetR = 0.0f;
        if (delayPingPong)
        {
            // Second line: the left echo feeds the right line, the right echo feeds back left
            float delayedR = delayBufferR[static_cast<size_t>(readPos)] * (1.0f - delayFrac)
                           + delayBufferR[static_cast<size_t>(readPosPrev)] * delayFrac;
            delayFilterStateR = delayFilterStateR * delayFilterCoeff + delayedR * (1.0f - delayFilterCoeff);
            delayBuffer[delayWritePos] = output + delayFilterStateR * delayFeedback;
            delayBufferR[delayWritePos] = filteredFeedback * delayFeedback;
            pingPongWetL = delayedSample * delayMix;
            pingPongWetR = delayedR * delayMix;
        }
        else
        {
            delayBuffer[delayWritePos] = output + filteredFeedback * delayFeedback;
            delayBufferR[delayWritePos] = 0.0f;
            delayFilterStateR = 0.0f;
            output = output + delayedSample * delayMix;
        }
        delayWritePos = (delayWritePos + 1) % delayBufferSize;

        // 2. Apply ring modulator with sequencer modulation
        if (ringModMix > 0.0f)
        {
            // The knob is the frequency (lanes can modulate it)
            float freqMult = 1.0f;
            // Apply mod matrix ring freq modulation (±2 octaves)
            freqMult *= std::pow(2.0f, ringFreqMod * 2.0f);
            double modulatedRingInc = ringModPhaseInc * freqMult;

            float ringModSignal = static_cast<float>(std::sin(ringModPhase * 2.0 * juce::MathConstants<double>::pi));
            ringModPhase += modulatedRingInc;
            if (ringModPhase >= 1.0)
                ringModPhase -= 1.0;

            const float ringGain = (1.0f - ringModMix) + ringModSignal * ringModMix;
            output *= ringGain;
            pingPongWetL *= ringGain;   // the ring modulator also colours the stereo echoes
            pingPongWetR *= ringGain;
        }

        // Apply per-step panning with mod matrix modulation
        panGlider.setTarget(sequencer.getCurrentPan(), panGlideAmt, sequencer.getSamplesPerStep());
        float panTarget = std::clamp(panGlider.process() + panMod, -1.0f, 1.0f);
        smoothedPan += (panTarget - smoothedPan) * smoothCoeff;  // per-step pan jumps clicked
        float pan = smoothedPan;
        float panAngle = (pan + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
        float leftGain = std::cos(panAngle);
        float rightGain = std::sin(panAngle);

        // Reverb runs after this loop: remember the (lane-modulated) mix and tone per sample
        if (sample < static_cast<int>(reverbMixPerSample.size()))
        {
            reverbMixPerSample[static_cast<size_t>(sample)] = reverbMix;
            reverbCoeffPerSample[static_cast<size_t>(sample)] = reverbFilterCoeff;
        }

        // Output (store for reverb processing)
        if (rightChannel != nullptr)
        {
            leftChannel[sample] = output * leftGain + pingPongWetL;
            rightChannel[sample] = output * rightGain + pingPongWetR;
        }
        else   // mono output: both sides of the ping-pong
            leftChannel[sample] = output * leftGain + pingPongWetL + pingPongWetR;
    }

    for (size_t t = 1; t < laneTargeted.size(); ++t)
    {
        laneCarryValid[t] = laneTargeted[t];
        laneCarry[t] = *laneLocal[t];
    }

    // 3. Apply reverb (final stage, post-delay, post-ring)
    // Always runs, so turning the mix up never plays stale pre-delay contents and
    // turning it down doesn't freeze a tail. Work buffers are pre-allocated in
    // prepareToPlay; blocks larger than that are processed in chunks.
    {
        // Pre-delay: 30ms gives depth without being noticeable
        int preDelaySamples = static_cast<int>(currentSampleRate * 0.03);
        preDelaySamples = std::min(preDelaySamples, reverbPreDelaySize - 1);

        const int numSamples = buffer.getNumSamples();
        const int chunkMax = static_cast<int>(reverbWetL.size());

        for (int start = 0; start < numSamples; start += chunkMax)
        {
            const int n = std::min(chunkMax, numSamples - start);
            float* wetLeft = reverbWetL.data();
            float* wetRight = reverbWetR.data();

            for (int i = 0; i < n; ++i)
            {
                const int s = start + i;
                int readPos = (reverbPreDelayWritePos - preDelaySamples + reverbPreDelaySize) % reverbPreDelaySize;
                wetLeft[i] = reverbPreDelayL[static_cast<size_t>(readPos)];
                wetRight[i] = reverbPreDelayR[static_cast<size_t>(readPos)];

                reverbPreDelayL[static_cast<size_t>(reverbPreDelayWritePos)] = leftChannel[s];
                reverbPreDelayR[static_cast<size_t>(reverbPreDelayWritePos)] = rightChannel != nullptr ? rightChannel[s] : leftChannel[s];
                reverbPreDelayWritePos = (reverbPreDelayWritePos + 1) % reverbPreDelaySize;
            }

            reverb.process(wetLeft, wetRight, wetLeft, wetRight, n);

            for (int i = 0; i < n; ++i)
            {
                const int s = start + i;
                const bool perSample = s < static_cast<int>(reverbMixPerSample.size());
                const float rvMix = perSample ? reverbMixPerSample[static_cast<size_t>(s)] : reverbMix;
                const float rvCoeff = perSample ? reverbCoeffPerSample[static_cast<size_t>(s)] : reverbFilterCoeff;
                // Filter the wet signal (one-pole lowpass) - softens harsh highs
                reverbFilterStateL = reverbFilterStateL * rvCoeff + wetLeft[i] * (1.0f - rvCoeff);
                reverbFilterStateR = reverbFilterStateR * rvCoeff + wetRight[i] * (1.0f - rvCoeff);

                leftChannel[s] = leftChannel[s] * (1.0f - rvMix) + reverbFilterStateL * rvMix;
                if (rightChannel != nullptr)
                    rightChannel[s] = rightChannel[s] * (1.0f - rvMix) + reverbFilterStateR * rvMix;
            }
        }
    }

    // Publish state for the UI
    uiStep.store(sequencer.getCurrentStep(), std::memory_order_relaxed);
    {
        const auto t = sequencer.getTick();
        const int dir = sequencer.getDirection();
        const int rowOfFixed[] = { 0, 1, 3, 2 };   // pitch, vel, pan, prob -> UI rows (prob under velocity)
        for (int k = 0; k < 4; ++k)
            uiLanePos[(size_t) rowOfFixed[k]].store(Sequencer::lanePosition(t, juce::roundToInt(fixedLenParams[(size_t) k]->load()), dir), std::memory_order_relaxed);
        for (int l = 0; l < LaneTargets::kNumFreeLanes; ++l)
            uiLanePos[(size_t) (4 + l)].store(Sequencer::lanePosition(t, laneLen[(size_t) l], dir), std::memory_order_relaxed);
    }
    uiRunning.store(sequencer.isRunning(), std::memory_order_relaxed);

    int wp = scopeWritePos.load(std::memory_order_relaxed);
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const float mono = rightChannel != nullptr ? 0.5f * (leftChannel[i] + rightChannel[i]) : leftChannel[i];
        scopeBuffer[static_cast<size_t>(wp)] = mono;
        wp = (wp + 1) % scopeSize;
    }
    scopeWritePos.store(wp, std::memory_order_release);
}

float DFAMSynthAudioProcessor::resoSyncFrequency(int mode, float vco1Semis)
{
    static const float octave[] = { 0.0f, 1.0f, 0.5f, 2.0f };
    if (mode < 1 || mode > 3) return 0.0f;
    return 65.41f * std::exp2(vco1Semis / 12.0f) * octave[mode];   // C2 = 65.41 Hz, as VCO 1
}

double DFAMSynthAudioProcessor::delayDivisionBeats(int index)
{
    static const double beats[] = { 0.125, 1.0 / 6.0, 0.25, 0.375, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0 };
    return beats[juce::jlimit(0, 10, index)];
}

bool DFAMSynthAudioProcessor::hasEditor() const
{
    return true;
}

juce::AudioProcessorEditor* DFAMSynthAudioProcessor::createEditor()
{
    return new DFAMSynthAudioProcessorEditor(*this);
}

void DFAMSynthAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void DFAMSynthAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));

    if (xmlState.get() != nullptr)
        if (xmlState->hasTagName(apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml(*xmlState);
            addMissingParamDefaults(tree);
            apvts.replaceState(tree);
        }
}

void DFAMSynthAudioProcessor::addMissingParamDefaults(juce::ValueTree& tree)
{
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*>(p))
            if (! tree.getChildWithProperty("id", rp->getParameterID()).isValid())
            {
                juce::ValueTree child("PARAM");
                child.setProperty("id", rp->getParameterID(), nullptr);
                child.setProperty("value", rp->convertFrom0to1(rp->getDefaultValue()), nullptr);
                tree.appendChild(child, nullptr);
            }
}

juce::File DFAMSynthAudioProcessor::getPresetsFolder()
{
    auto userAppData = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
    auto presetsFolder = userAppData.getChildFile("DFAM Synth").getChildFile("Presets");

    if (!presetsFolder.exists())
        presetsFolder.createDirectory();

    return presetsFolder;
}

void DFAMSynthAudioProcessor::savePreset(const juce::String& name)
{
    auto presetsFolder = getPresetsFolder();
    auto presetFile = presetsFolder.getChildFile(name + ".xml");

    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());

    if (xml != nullptr)
        xml->writeTo(presetFile);

    refreshPresetList();
}

void DFAMSynthAudioProcessor::loadPreset(const juce::File& presetFile)
{
    if (!presetFile.existsAsFile())
        return;

    std::unique_ptr<juce::XmlElement> xml = juce::XmlDocument::parse(presetFile);

    if (xml != nullptr && xml->hasTagName(apvts.state.getType()))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        addMissingParamDefaults(tree);
        apvts.replaceState(tree);
    }
}

void DFAMSynthAudioProcessor::refreshPresetList()
{
    presetNames.clear();
    presetFiles.clear();

    auto presetsFolder = getPresetsFolder();
    auto files = presetsFolder.findChildFiles(juce::File::findFiles, false, "*.xml");

    files.sort();

    for (auto& file : files)
    {
        presetNames.add(file.getFileNameWithoutExtension());
        presetFiles.add(file);
    }
}

juce::StringArray DFAMSynthAudioProcessor::getPresetList()
{
    return presetNames;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DFAMSynthAudioProcessor();
}
