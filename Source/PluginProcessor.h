#pragma once

#include <JuceHeader.h>
#include "LfoDivisions.h"
#include "DSP/Oscillator.h"
#include "DSP/Wavefolder.h"
#include "DSP/Envelope.h"
#include "DSP/NoiseGenerator.h"
#include "DSP/LadderFilter.h"
#include "DSP/Resonator.h"
#include "Sequencer/Sequencer.h"
#include "LaneTargets.h"
#include "DSP/LaneGlide.h"
#include "DSP/DfamReverb.h"

class DFAMSynthAudioProcessor : public juce::AudioProcessor
{
public:
    DFAMSynthAudioProcessor();
    ~DFAMSynthAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;

    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() { return apvts; }
    juce::MidiKeyboardState& getKeyboardState() { return keyboardState; }

    // Preset management
    void savePreset(const juce::String& name);
    void loadPreset(const juce::File& presetFile);
    juce::StringArray getPresetList();
    juce::File getPresetsFolder();
    void refreshPresetList();
    juce::StringArray presetNames;
    juce::Array<juce::File> presetFiles;

    // For UI to display current step
    // (atomics: read from the message thread, written by the audio thread)
    int getCurrentSequencerStep() const { return uiStep.load(); }

    // Free lanes (lane 0..4): effective normalised value of the lane's target
    // (published every control tick), or -1 if the lane has no target
    float getLaneDisplayValue(int lane) const { return lane >= 0 && lane < LaneTargets::kNumFreeLanes ? laneDisplay[(size_t) lane].load(std::memory_order_relaxed) : -1.0f; }
    int getLaneTarget(int lane) const { return lane >= 0 && lane < LaneTargets::kNumFreeLanes ? laneTargetNow[(size_t) lane].load(std::memory_order_relaxed) : 0; }
    static constexpr int kLaneControlInterval = 32;
    // Length of a delay-sync note value (delayDiv index) in beats
    static double delayDivisionBeats(int index);
    // Resonator SYNC OSC: the resonator's base pitch from VCO 1's FREQ knob (semitones
    // from C2), in place of TUNE (TRACK still applies); mode 1 = unison, 2 = one octave
    // down, 3 = one octave up, 0 = FREE (returns 0)
    // LFO speed in Hz; synced: rate is cycles per beat, snapped to a note value
    static float lfoHz (float rate, bool sync, float bpm)
    {
        return sync ? LfoDivisions::quantize (rate) * bpm / 60.0f : rate;
    }

    static float resoSyncFrequency(int mode, float vco1Semis);
    // Current step of a sequencer row (0 pitch, 1 velocity, 2 prob, 3 pan, 4..8 = L1..L5)
    int getLanePosition(int row) const { return row >= 0 && row < 9 ? uiLanePos[(size_t) row].load(std::memory_order_relaxed) : 0; }
    bool isSequencerRunning() const { return uiRunning.load(); }
    int getStepTriggerCount() const { return uiTriggerCount.load(); }

    // Oscilloscope: lock-free ring buffer of the mono output
    static constexpr int scopeSize = 4096;
    void copyScope(float* dest, int numSamples) const;

    // Manual trigger and advance (called from UI)
    void triggerManual() { manualTrigger.store(true); }
    void advanceManual() { manualAdvance.store(true); }

private:
    // DSP Components
    Oscillator vco1;
    Oscillator vco2;
    Oscillator subOsc;
    Wavefolder folder;   // FOLD: West-Coast folds before the filter
    NoiseGenerator noise;
    LadderFilter filter;
    Resonator reso;
    bool resoIdle = true;          // not processed: Mix has been 0 for longer than its decay
    int resoSilentSamples = 0;     // samples since Mix went to 0
    Envelope pitchEnv;   // VCO decay envelope
    Envelope filterEnv;
    Envelope vcaEnv;
    Sequencer sequencer;

    // Delay
    std::vector<float> delayBuffer;
    int delayWritePos = 0;
    int delayBufferSize = 0;
    double currentSampleRate = 44100.0;
    float delayFilterState = 0.0f;
    std::vector<float> delayBufferR;     // ping-pong: second line, right side
    float delayFilterStateR = 0.0f;  // Simple one-pole lowpass state

    // Reverb
    DfamReverb reverb;   // plate or 80s gate

    // Reverb pre-delay buffer
    std::vector<float> reverbPreDelayL;
    std::vector<float> reverbPreDelayR;
    int reverbPreDelayWritePos = 0;
    int reverbPreDelaySize = 0;

    // Ring modulator oscillator
    double ringModPhase = 0.0;
    double ringModPhaseInc = 0.0;

    // UI-facing state
    std::atomic<int> uiStep { 0 };
    std::array<std::atomic<int>, 9> uiLanePos { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    std::array<std::atomic<float>, LaneTargets::kNumFreeLanes> laneDisplay { -1.0f, -1.0f, -1.0f, -1.0f, -1.0f };
    std::array<std::atomic<int>, LaneTargets::kNumFreeLanes> laneTargetNow { 0, 0, 0, 0, 0 };
    std::atomic<bool> uiRunning { false };
    std::atomic<int> uiTriggerCount { 0 };
    std::array<float, scopeSize> scopeBuffer {};
    std::atomic<int> scopeWritePos { 0 };

    // Audio-thread random state (was function-level statics + rand(): shared
    // between plugin instances and not real-time safe)
    juce::Random audioRng;
    float lfoShValue = 0.0f;
    float lfoLastPhase = 0.0f;
    float randomModValue = 0.0f;
    int randomCounter = 0;

    // Pre-allocated reverb work buffers (no heap allocation in processBlock)
    std::vector<float> reverbWetL, reverbWetR;

    // De-zippered per-sample values
    float smoothedPan = 0.0f;
    float smoothedLevel = 0.8f;

    // Manual trigger/advance flags
    std::atomic<bool> manualTrigger { false };
    std::atomic<bool> manualAdvance { false };

    // Parameter tree
    juce::AudioProcessorValueTreeState apvts;

    // Parameter layout creation
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Parameter pointers for efficient access
    // VCO section
    std::atomic<float>* vcoDecayParam = nullptr;
    std::atomic<float>* seqPitchModParam = nullptr;  // 0=VCO1&2, 1=OFF, 2=VCO2
    std::atomic<float>* vco1EgAmtParam = nullptr;    // bipolar -1 to +1
    std::atomic<float>* vco1FreqParam = nullptr;
    std::atomic<float>* vco1WaveParam = nullptr;
    std::atomic<float>* vco1LevelParam = nullptr;
    std::atomic<float>* subLevelParam = nullptr;
    std::atomic<float>* noiseLevelParam = nullptr;

    std::atomic<float>* fmAmountParam = nullptr;
    std::atomic<float>* hardSyncParam = nullptr;
    std::atomic<float>* vco2EgAmtParam = nullptr;    // bipolar -1 to +1
    std::atomic<float>* vco2FreqParam = nullptr;
    std::atomic<float>* vco2WaveParam = nullptr;
    std::atomic<float>* vco2LevelParam = nullptr;

    // Filter section
    std::atomic<float>* filterCutoffParam = nullptr;
    std::atomic<float>* filterModeParam = nullptr;   // 0=LP, 1=HP
    std::atomic<float>* filterResParam = nullptr;
    std::atomic<float>* vcaEgModeParam = nullptr;    // 0=fast, 1=slow
    std::atomic<float>* vcaLevelParam = nullptr;
    std::atomic<float>* driveParam = nullptr;
    std::atomic<float>* foldParam = nullptr;
    std::atomic<float>* vco1BankParam = nullptr;
    std::atomic<float>* vco2BankParam = nullptr;
    static constexpr double FM_INDEX = 12.0;  // max through-zero FM index

    std::atomic<float>* filterDecayParam = nullptr;
    std::atomic<float>* filterEnvAmtParam = nullptr; // bipolar
    std::atomic<float>* noiseVcfModParam = nullptr;  // bipolar
    std::atomic<float>* vcaDecayParam = nullptr;

    // Sequencer section
    std::atomic<float>* tempoParam = nullptr;
    std::atomic<float>* tempoMultParam = nullptr;
    std::atomic<float>* seqRunParam = nullptr;
    std::atomic<float>* pitchGlideParam = nullptr;
    std::atomic<float>* delaySyncParam = nullptr;
    std::atomic<float>* delayPingPongParam = nullptr;
    std::atomic<float>* delayDivParam = nullptr;
    std::array<juce::RangedAudioParameter*, LaneTargets::table.size()> laneTargetRanged = {};
    LaneGlide pitchGlider, panGlider;
    std::array<LaneGlide, LaneTargets::kNumFreeLanes> laneGliders;
    std::vector<float> reverbMixPerSample, reverbCoeffPerSample;
    std::array<float, LaneTargets::table.size()> laneCarry = {};      // last effective value of each lane target
    std::array<bool, LaneTargets::table.size()> laneCarryValid = {};
    std::atomic<float>* panGlideParam = nullptr;
    std::array<std::atomic<float>*, LaneTargets::kNumFreeLanes> laneTargetParams = {};
    std::array<std::atomic<float>*, LaneTargets::kNumFreeLanes> laneGlideParams = {};
    std::array<std::array<std::atomic<float>*, Sequencer::MAX_STEPS>, LaneTargets::kNumFreeLanes> laneStepParams = {};
    std::array<std::atomic<float>*, LaneTargets::kNumFreeLanes> laneLenParams = {};
    std::array<std::atomic<float>*, 4> fixedLenParams = {};   // pitch, vel, pan, prob
    std::atomic<float>* droneParam = nullptr;

    // Glide/portamento state
    float currentGlidePitch = 0.0f;
    float targetGlidePitch = 0.0f;

    // Smoothed waveform for drone mode
    float smoothedWave1 = 0.33f;
    float smoothedWave2 = 0.33f;

    // MIDI state
    juce::MidiKeyboardState keyboardState;
    float midiNotePitch = 0.0f;  // Pitch offset from MIDI (semitones from C2)
    bool midiNoteActive = false;
    int lastMidiNote = -1;
    std::atomic<float>* midiHoldParam = nullptr;

    std::array<std::atomic<float>*, Sequencer::MAX_STEPS> seqPitchParams = {};
    std::array<std::atomic<float>*, Sequencer::MAX_STEPS> seqVelParams = {};
    std::array<std::atomic<float>*, Sequencer::MAX_STEPS> seqModeParams = {};
    std::array<std::atomic<float>*, Sequencer::MAX_STEPS> seqProbParams = {};
    std::array<std::atomic<float>*, Sequencer::MAX_STEPS> seqPanParams = {};

    // Delay parameters
    std::atomic<float>* delayTimeParam = nullptr;
    std::atomic<float>* delayFeedbackParam = nullptr;
    std::atomic<float>* delayFilterParam = nullptr;
    std::atomic<float>* delayMixParam = nullptr;

    // Reverb parameters
    std::atomic<float>* reverbDecayParam = nullptr;
    std::atomic<float>* reverbFilterParam = nullptr;
    std::atomic<float>* reverbMixParam = nullptr;
    std::atomic<float>* reverbModeParam = nullptr;

    // Reverb filter state
    float reverbFilterStateL = 0.0f;
    float reverbFilterStateR = 0.0f;

    // Sequencer swing/direction
    std::atomic<float>* swingParam = nullptr;
    std::atomic<float>* seqDirectionParam = nullptr;
    std::atomic<float>* hostSyncParam = nullptr;

    // Ring modulator parameters
    std::atomic<float>* ringModFreqParam = nullptr;
    std::atomic<float>* ringModMixParam = nullptr;
    std::atomic<float>* resoModelParam = nullptr;
    std::atomic<float>* resoTuneParam = nullptr;
    std::atomic<float>* resoTrackParam = nullptr;
    std::atomic<float>* resoSyncParam = nullptr;
    std::atomic<float>* resoDecayParam = nullptr;
    std::atomic<float>* resoToneParam = nullptr;
    std::atomic<float>* resoStructureParam = nullptr;
    std::atomic<float>* resoMixParam = nullptr;

    // Parameters a saved state doesn't mention (e.g. added after it was saved)
    // get their defaults; replaceState alone would keep the current values.
    void addMissingParamDefaults(juce::ValueTree& tree);

    // Scale quantization parameters
    std::atomic<float>* scaleTypeParam = nullptr;
    std::atomic<float>* scaleRootParam = nullptr;

    // Scale quantization helper
    float quantizePitchToScale(float pitchSemitones, int scaleType, int root);

    // === MOD MATRIX ===
    // LFO
    double lfoPhase = 0.0;
    std::atomic<float>* lfoRateParam = nullptr;
    std::atomic<float>* lfoWaveParam = nullptr;
    std::atomic<float>* lfoSyncParam = nullptr;  // tempo sync on/off

    // Mod slots (4 slots)
    static constexpr int NUM_MOD_SLOTS = 4;
    std::array<std::atomic<float>*, NUM_MOD_SLOTS> modSrcParams = {};
    std::array<std::atomic<float>*, NUM_MOD_SLOTS> modDstParams = {};
    std::array<std::atomic<float>*, NUM_MOD_SLOTS> modAmtParams = {};

    // Mod matrix helper
    float generateLFO(float waveform);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DFAMSynthAudioProcessor)
};
