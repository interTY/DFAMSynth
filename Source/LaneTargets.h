#pragma once

#include <JuceHeader.h>
#include <array>

// The knobs a free sequencer lane can modulate. APPEND-ONLY: a lane's target is
// saved as an index into this table, so never reorder or remove entries.
namespace LaneTargets
{
    struct Info { const char* paramId; const char* label; };

    constexpr int kNumFreeLanes = 5;

    inline const std::array<Info, 37> table { {
        { "",              "-" },
        { "vcoDecay",      "VCO DECAY" },
        { "vco1EgAmt",     "VCO1 EG" },
        { "vco1Freq",      "VCO1 FREQ" },
        { "vco1Wave",      "VCO1 WAVE" },
        { "vco1Level",     "VCO1 LEVEL" },
        { "vco2EgAmt",     "VCO2 EG" },
        { "vco2Freq",      "VCO2 FREQ" },
        { "vco2Wave",      "VCO2 WAVE" },
        { "vco2Level",     "VCO2 LEVEL" },
        { "subLevel",      "SUB" },
        { "noiseLevel",    "NOISE" },
        { "fmAmount",      "FM" },
        { "filterCutoff",  "CUTOFF" },
        { "filterRes",     "RESONANCE" },
        { "filterDecay",   "VCF DECAY" },
        { "filterEnvAmt",  "VCF EG" },
        { "noiseVcfMod",   "NOISE>VCF" },
        { "drive",         "DRIVE" },
        { "vcaDecay",      "VCA DECAY" },
        { "ringModFreq",   "RING FREQ" },
        { "ringModMix",    "RING MIX" },
        { "delayTime",     "DLY TIME" },
        { "delayFeedback", "DLY FDBK" },
        { "delayFilter",   "DLY TONE" },
        { "delayMix",      "DLY MIX" },
        { "reverbDecay",   "REV SIZE" },
        { "reverbFilter",  "REV TONE" },
        { "reverbMix",     "REV MIX" },
        { "resoTune",      "RESO TUNE" },
        { "resoTrack",     "RESO TRACK" },
        { "resoDecay",     "RESO DECAY" },
        { "resoTone",      "RESO TONE" },
        { "resoStructure", "RESO STRUCT" },
        { "resoMix",       "RESO MIX" },
        { "lfoRate",       "LFO RATE" },
        { "fold",          "FOLD" },
    } };

    // Index of a target parameter, or -1 if the parameter is not a lane target.
    inline int indexOf (const juce::String& paramId)
    {
        if (paramId.isEmpty()) return -1;
        for (size_t i = 1; i < table.size(); ++i)
            if (paramId == table[i].paramId) return (int) i;
        return -1;
    }

    inline bool isTarget (const juce::String& paramId) { return indexOf (paramId) > 0; }

    inline juce::StringArray choiceNames()
    {
        juce::StringArray names;
        for (auto& t : table) names.add (t.label);
        return names;
    }

    inline juce::String targetParamId (int lane)   { return "laneTarget" + juce::String (lane + 1); }   // lane 0..4
    inline juce::String glideParamId (int lane)    { return "laneGlide" + juce::String (lane + 1); }
    inline juce::String lenParamId (int lane)      { return "laneLen" + juce::String (lane + 1); }
    inline juce::String stepParamId (int lane, int step) { return "lane" + juce::String (lane + 1) + "_" + juce::String (step + 1); }

    // Point a free lane (0..4) at a knob. False (and nothing changes) if the lane
    // does not exist or the knob is not a lane target.
    inline bool assign (juce::AudioProcessorValueTreeState& state, int lane, const juce::String& paramId)
    {
        const int t = indexOf (paramId);
        if (lane < 0 || lane >= kNumFreeLanes || t <= 0) return false;
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (state.getParameter (targetParamId (lane)));
        if (p == nullptr) return false;
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) t));
        p->endChangeGesture();
        return true;
    }

    inline void clear (juce::AudioProcessorValueTreeState& state, int lane)
    {
        if (lane < 0 || lane >= kNumFreeLanes) return;
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (state.getParameter (targetParamId (lane))))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (0.0f));
            p->endChangeGesture();
        }
    }
}
