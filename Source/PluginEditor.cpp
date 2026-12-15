#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "UI/Widgets.h"
#include "Randomizer.h"
#include "LaneTargets.h"
#include "DSP/WaveBanks.h"

namespace
{
    // Auto-randomize modes per lane (stored in the state tree, so they're saved
    // with the session and with presets)
    const juce::StringArray autoModeNames { "OFF", "1 BAR", "4 BARS", "8 BARS", "RANDOM" };

    struct LaneSpec
    {
        const char* name;
        const char* key;        // state property suffix
        const char* idPrefix;   // parameter id prefix (+ step number)
        bool snap;
        float rndMin, rndMax;   // randomize range
        const char* glideId;    // per-lane glide parameter, nullptr = none
        int freeLane;           // 0..4 for the assignable lanes, -1 for the fixed ones
        const char* lenId;      // lane length parameter (1..16)
    };

    const LaneSpec laneSpecs[] = {
        { "PITCH",     "pitch", "seqPitch", true,  -24.0f, 24.0f, "pitchGlide", -1, "lenPitch" },
        { "VELOCITY",  "vel",   "seqVel",   false,   0.0f,  1.0f, nullptr,      -1, "lenVel" },
        { "PAN",       "pan",   "seqPan",   false,  -1.0f,  1.0f, "panGlide",   -1, "lenPan" },
        { "L1",        "lane1", "lane1_",   false,  -1.0f,  1.0f, "laneGlide1",  0, "laneLen1" },
        { "L2",        "lane2", "lane2_",   false,  -1.0f,  1.0f, "laneGlide2",  1, "laneLen2" },
        { "L3",        "lane3", "lane3_",   false,  -1.0f,  1.0f, "laneGlide3",  2, "laneLen3" },
        { "L4",        "lane4", "lane4_",   false,  -1.0f,  1.0f, "laneGlide4",  3, "laneLen4" },
        { "L5",        "lane5", "lane5_",   false,  -1.0f,  1.0f, "laneGlide5",  4, "laneLen5" },
    };
    constexpr int numLanes = 8;
}

//==============================================================================
// ComboBox with a legend above it, bound to a choice parameter.
class LegendCombo : public juce::Component
{
public:
    LegendCombo (APVTS& state, const juce::String& paramID, const juce::String& legend)
        : legendText (legend)
    {
        if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (state.getParameter (paramID)))
            box.addItemList (p->choices, 1);  // explicit items, matching the param's choices
        addAndMakeVisible (box);
        attachment = std::make_unique<APVTS::ComboBoxAttachment> (state, paramID, box);
    }

    void paint (juce::Graphics& g) override
    {
        if (legendText.isEmpty()) return;
        g.setFont (Theme::legend (10.0f));
        g.setColour (Theme::textDim);
        g.drawText (legendText, getLocalBounds().removeFromTop (15), juce::Justification::centred, false);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        if (legendText.isNotEmpty()) r.removeFromTop (17);
        box.setBounds (r.withSizeKeepingCentre (r.getWidth(), juce::jmin (r.getHeight(), 26)));
    }

    juce::ComboBox box;

private:
    juce::String legendText;
    std::unique_ptr<APVTS::ComboBoxAttachment> attachment;
};

//==============================================================================
// Name + target of a free sequencer lane. Drag it onto a knob to modulate that
// knob; click it to pick a target from a menu (or remove it).
class LaneHeader : public juce::Component, public juce::SettableTooltipClient
{
public:
    LaneHeader (APVTS& s, int freeLane, juce::String laneName)
        : state (s), lane (freeLane), name (std::move (laneName))
    {
        if (auto* p = state.getParameter (LaneTargets::targetParamId (lane)))
        {
            attachment = std::make_unique<juce::ParameterAttachment> (*p, [this] (float v)
            {
                target = juce::jlimit (0, (int) LaneTargets::table.size() - 1, juce::roundToInt (v));
                repaint();
            });
            attachment->sendInitialUpdate();
        }
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        setTooltip ("Drag onto a knob to modulate it with this lane. Click to choose a target or remove it.");
    }

    void paint (juce::Graphics& g) override
    {
        const auto col = Theme::laneColour (lane);
        auto r = getLocalBounds().toFloat();
        if (isMouseOver())
        {
            g.setColour (col.withAlpha (0.12f));
            g.fillRoundedRectangle (r.reduced (0.0f, 3.0f), 4.0f);
        }
        g.setColour (col);
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ 6.0f, r.getCentreY() }));
        g.setFont (Theme::legend (10.5f));
        g.setColour (target != 0 ? Theme::text : Theme::textDim);
        const juce::String t = target != 0 ? juce::String (LaneTargets::table[(size_t) target].label) : juce::String ("NO TARGET");
        g.drawText (name + "  " + t, r.withTrimmedLeft (14.0f), juce::Justification::centredLeft, true);
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override { dragStarted = false; }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragStarted || e.getDistanceFromDragStart() < 4) return;
        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
        {
            dragStarted = true;
            container->startDragging ("lane:" + juce::String (lane), this);
        }
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragStarted) return;
        juce::PopupMenu m;
        const std::pair<int, const char*> groups[] = { { 1, "VOICE" }, { 13, "FILTER / VCA" }, { 20, "FX" }, { 29, "RESONATOR" }, { 35, "LFO" } };
        int g = 0;
        for (int t = 1; t < (int) LaneTargets::table.size(); ++t)
        {
            if (g < 5 && t == groups[g].first) m.addSectionHeader (groups[g++].second);
            m.addItem (t, LaneTargets::table[(size_t) t].label, true, t == target);
        }
        m.addSeparator();
        m.addItem (1000, "Remove", target != 0);
        juce::Component::SafePointer<LaneHeader> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int id)
        {
            if (safe == nullptr || id == 0) return;
            if (id == 1000) LaneTargets::clear (safe->state, safe->lane);
            else LaneTargets::assign (safe->state, safe->lane, LaneTargets::table[(size_t) id].paramId);
        });
    }

private:
    APVTS& state;
    int lane;
    juce::String name;
    int target = 0;
    bool dragStarted = false;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

//==============================================================================
class MainPanel : public juce::Component, public juce::DragAndDropContainer
{
public:
    MainPanel (DFAMSynthAudioProcessor& p)
        : proc (p), state (p.getAPVTS()),
          keyboard (p.getKeyboardState(), juce::MidiKeyboardComponent::horizontalKeyboard)
    {
        buildHeader();
        buildVoice();
        buildSequencer();
        buildBottom();
        setSize (DFAMSynthAudioProcessorEditor::designWidth, DFAMSynthAudioProcessorEditor::designHeight);
    }

    //==========================================================================
    void tick()
    {
        updateResoSyncKnobs();
        if (lfoRateKnob != nullptr && lfoSynced() != shownLfoSync)
        {
            shownLfoSync = lfoSynced();
            lfoRateKnob->repaint();
        }
        for (int v = 0; v < 2; ++v)
            if (waveKnob[(size_t) v] != nullptr && bankOf (v) != shownBank[(size_t) v])
            {
                shownBank[(size_t) v] = bankOf (v);
                waveKnob[(size_t) v]->repaint();
            }
        const bool running = proc.isSequencerRunning();
        const int step = proc.getCurrentSequencerStep();
        const int trig = proc.getStepTriggerCount();
        const int newTriggers = trig - lastTriggerCount;
        lastTriggerCount = trig;

        if (newTriggers > 0)
            stepLed.flash();
        else
            stepLed.decay();

        const int shownStep = running ? step : -1;
        if (shownStep != displayedStep)
        {
            displayedStep = shownStep;
            repaint (stepHeaderArea);
        }
        // every lane has its own play-head (lanes can have different lengths)
        for (int l = 0; l < numLanes && l < (int) lanes.size(); ++l)
        {
            const int pos = running ? proc.getLanePosition (l) : -1;
            if (pos != shownLaneStep[(size_t) l])
            {
                shownLaneStep[(size_t) l] = pos;
                lanes[(size_t) l]->setActiveStep (pos);
            }
        }

        runAutoRandomize (running, newTriggers);
        updateLaneMarks();
        updateDelayTimeKnob();

        // Preset name may change underneath us (host state recall)
        auto name = state.state.getProperty ("presetName", "Init").toString();
        if (name != shownPresetName)
            selectPresetByName (name);

        for (int i = 0; i < numLanes; ++i)
            autoButtons[(size_t) i]->setButtonText ("AUTO " + autoModeNames[getAutoMode (i)]);

        float buf[2048];
        proc.copyScope (buf, 2048);
        scope.pushSamples (buf, 2048);
    }

    //==========================================================================
    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff121419), 0, 0,
                                                 Theme::bg, 0, bounds.getBottom(), false));
        g.fillAll();

        // Header
        auto header = getLocalBounds().removeFromTop (headerHeight).toFloat();
        g.setColour (juce::Colour (0xff111317));
        g.fillRect (header);
        g.setColour (Theme::edge);
        g.fillRect (header.removeFromBottom (1.0f));

        g.setColour (Theme::text);
        g.setFont (juce::Font (juce::FontOptions (25.0f, juce::Font::bold).withKerningFactor (0.06f)));
        g.drawText ("DFAM", 20, 7, 90, 28, juce::Justification::centredLeft, false);
        g.setColour (Theme::accent);
        g.setFont (juce::Font (juce::FontOptions (25.0f).withKerningFactor (0.06f)));
        g.drawText ("SYNTH", 92, 7, 110, 28, juce::Justification::centredLeft, false);
        g.setColour (Theme::textFaint);
        g.setFont (Theme::font (10.5f));
        g.drawText ("drummer from the better father", 21, 32, 240, 14, juce::Justification::centredLeft, false);

        // Section panels
        for (auto& s : sections)
            drawSection (g, s.first, s.second);

        paintSequencerChrome (g);
        paintModMatrixChrome (g);
    }

    void resized() override
    {
        layoutHeader();
        layoutVoice();
        layoutSequencer();
        layoutBottom();
    }

private:
    static constexpr int headerHeight = 52;
    static constexpr int margin = 8;
    static constexpr int sectionHeader = 22;

    DFAMSynthAudioProcessor& proc;
    APVTS& state;

    // Ownership of every control
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> sections;

    template <typename T, typename... Args>
    T* make (Args&&... args)
    {
        auto c = std::make_unique<T> (std::forward<Args> (args)...);
        auto* raw = c.get();
        addAndMakeVisible (raw);
        owned.push_back (std::move (c));
        return raw;
    }

    std::vector<Knob*> allKnobs;
    // WAVE knobs name the position within their VCO's bank ("A>E", "REED" ...)
    std::array<Knob*, 2> waveKnob {};
    std::array<Knob*, 2> freqKnob {};
    Knob* lfoRateKnob = nullptr;
    bool shownLfoSync = false;
    // Resonator SYNC OSC: TUNE steps aside and shows the synced base pitch (TRACK stays live)
    CycleChip* resoSyncChip = nullptr;
    Knob* resoTuneKnob = nullptr;
    int shownResoSync = -1;
    float shownVco1Freq = -999.0f;
    int resoSyncMode() const
    {
        const auto* v = state.getRawParameterValue ("resoSync");
        return v != nullptr ? juce::jlimit (0, 3, juce::roundToInt (v->load())) : 0;
    }
    float vco1Semis() const
    {
        const auto* v = state.getRawParameterValue ("vco1Freq");
        return v != nullptr ? v->load() : 0.0f;
    }
    void updateResoSyncKnobs()
    {
        if (resoTuneKnob == nullptr || (resoSyncMode() == shownResoSync && vco1Semis() == shownVco1Freq)) return;
        shownResoSync = resoSyncMode();
        shownVco1Freq = vco1Semis();
        const bool synced = shownResoSync > 0;
        resoTuneKnob->setEnabled (! synced);
        resoTuneKnob->setAlpha (synced ? 0.45f : 1.0f);
        resoTuneKnob->repaint();
    }
    std::array<int, 2> shownBank { -1, -1 };
    bool lfoSynced() const
    {
        const auto* v = state.getRawParameterValue ("lfoSync");
        return v != nullptr && v->load() > 0.5f;
    }

    int bankOf (int vco) const
    {
        const auto* v = state.getRawParameterValue (vco == 0 ? "vco1Bank" : "vco2Bank");
        return v != nullptr ? juce::jlimit (0, WaveBanks::kNumBanks - 1, juce::roundToInt (v->load())) : 0;
    }
    Knob* delayTimeKnob = nullptr;
    Knob* delayDivKnob = nullptr;
    ToggleChip* delaySyncChip = nullptr;
    ToggleChip* delayPingPongChip = nullptr;
    Knob* knob (const juce::String& id, const juce::String& legend)
    {
        auto* k = make<Knob> (state, id, legend);
        allKnobs.push_back (k);
        return k;
    }

    // ---- Header ----
    juce::ComboBox presetBox;
    juce::TextButton prevButton { "<" }, nextButton { ">" }, saveButton { "SAVE" }, initButton { "INIT" }, deleteButton { "DEL" };
    ToggleChip* playChip = nullptr;
    ToggleChip* hostSyncChip = nullptr;
    juce::TextButton trigButton { "TRIG" }, advButton { "ADV" };
    juce::TextButton beatButton, grooveButton, rhythmButton, kitButton;   // icons
    Led stepLed;
    juce::String shownPresetName;
    std::unique_ptr<juce::AlertWindow> dialog;   // owned here so it can't outlive the editor

    // ---- Voice rows: each row is a list of sections; each section a list of (component, units) ----
    struct Item { juce::Component* comp; float units; };
    struct SectionSpec { juce::String name; std::vector<Item> items; };
    std::vector<SectionSpec> row1, row2, row3, row4;
    Scope scope;

    // ---- Sequencer ----
    std::vector<std::unique_ptr<StepLane>> lanes;
    std::array<std::unique_ptr<juce::TextButton>, numLanes> rndButtons, autoButtons;
    Knob* tempoKnob = nullptr;
    Knob* swingKnob = nullptr;
    std::array<std::unique_ptr<juce::Slider>, numLanes> glideSliders;
    std::array<std::unique_ptr<APVTS::SliderAttachment>, numLanes> glideAttachments;
    std::array<std::unique_ptr<LaneHeader>, numLanes> laneHeaders;
    std::array<std::unique_ptr<LengthBox>, numLanes> lengthBoxes;
    std::array<int, numLanes> shownLaneStep {};
    SegmentedControl* rateSeg = nullptr;
    SegmentedControl* dirSeg = nullptr;
    LegendCombo* scaleCombo = nullptr;
    LegendCombo* rootCombo = nullptr;
    ToggleChip* droneChip = nullptr;
    juce::TextButton freezeButton { "FREEZE" };
    juce::Rectangle<int> seqPanel, stepHeaderArea, laneHeaderArea;
    int displayedStep = -1, lastTriggerCount = 0;
    long long autoStepCounter = 0;
    std::array<long long, numLanes> autoLastBlock {};
    juce::Random rng;

    // ---- Bottom ----
    std::array<LegendCombo*, 4> modSrc {}, modDst {};
    std::array<std::unique_ptr<juce::Slider>, 4> modAmt;
    std::array<std::unique_ptr<APVTS::SliderAttachment>, 4> modAmtAtt;
    juce::Rectangle<int> modPanel;
    ToggleChip* holdChip = nullptr;
    juce::MidiKeyboardComponent keyboard;

    //==========================================================================
    void buildHeader()
    {
        presetBox.setTextWhenNothingSelected ("Init");
        presetBox.setTooltip ("Presets");
        presetBox.onChange = [this]
        {
            const int idx = presetBox.getSelectedItemIndex();
            if (idx >= 0 && idx < proc.presetFiles.size())
                loadPreset (idx);
        };
        addAndMakeVisible (presetBox);

        prevButton.setTooltip ("Previous preset");
        nextButton.setTooltip ("Next preset");
        prevButton.onClick = [this] { stepPreset (-1); };
        nextButton.onClick = [this] { stepPreset (+1); };
        saveButton.onClick = [this] { savePresetDialog(); };
        deleteButton.onClick = [this] { deletePresetDialog(); };
        initButton.setTooltip ("Reset every parameter to its default");
        initButton.setName ("init");
        initButton.setTooltip ("INIT: both VCOs on a sine, everything else at its default");
        initButton.onClick = [this] { initPatch(); };
        for (auto* b : { &prevButton, &nextButton, &saveButton, &initButton, &deleteButton })
            addAndMakeVisible (b);

        playChip = make<ToggleChip> (state, "seqRun", "PLAY", Theme::go);
        hostSyncChip = make<ToggleChip> (state, "hostSync", "HOST SYNC");
        trigButton.setTooltip ("Trigger the current step");
        advButton.setTooltip ("Advance to the next step and trigger it");
        trigButton.onClick = [this] { proc.triggerManual(); };
        advButton.onClick = [this] { proc.advanceManual(); };
        addAndMakeVisible (trigButton);
        addAndMakeVisible (advButton);
        beatButton.setTooltip ("RANDOM BEAT: the whole patch becomes a new drum beat (rhythm and kit)");
        rhythmButton.setTooltip ("RANDOM RHYTHM: new rhythm, same kit (drums, tunings and sound stay)");
        kitButton.setTooltip ("RANDOM KIT: new kit, same rhythm (pattern, accents, tempo and swing stay)");
        grooveButton.setTooltip ("RANDOM GROOVE: the whole patch becomes a rhythmic bassline, in a random key");
        beatButton.onClick = [this] { Randomizer::randomizeBeat (state, rng); };
        rhythmButton.onClick = [this] { Randomizer::randomizeRhythm (state, rng); };
        kitButton.onClick = [this] { Randomizer::randomizeKit (state, rng); };
        grooveButton.onClick = [this] { Randomizer::randomizeGroove (state, rng); };
        for (auto [b, name, icon] : { std::tuple { &beatButton, "randomBeat", "beat" }, std::tuple { &rhythmButton, "randomRhythm", "rhythm" },
                                      std::tuple { &kitButton, "randomKit", "kit" }, std::tuple { &grooveButton, "randomGroove", "groove" } })
        {
            b->setName (name);
            b->getProperties().set ("icon", icon);
            b->getProperties().set ("accent", true);
            addAndMakeVisible (b);
        }
        stepLed.setTooltip ("Step trigger");
        addAndMakeVisible (stepLed);

        proc.refreshPresetList();
        refreshPresetBox();
        selectPresetByName (state.state.getProperty ("presetName", "Init").toString());
    }

    void buildVoice()
    {
        row1 = {
            { "PITCH EG", { { knob ("vcoDecay", "DECAY"), 1 }, { knob ("vco1EgAmt", "VCO 1 AMT"), 1 },
                            { knob ("vco2EgAmt", "VCO 2 AMT"), 1 },
                            { make<SegmentedControl> (state, "seqPitchMod", juce::StringArray { "1 + 2", "OFF", "2" }, "SEQ PITCH", true), 1.25f } } },
            { "VCO 1", { { freqKnob[0] = knob ("vco1Freq", "FREQ"), 1 }, { waveKnob[0] = knob ("vco1Wave", "WAVE"), 1 }, { knob ("vco1Level", "LEVEL"), 1 },
                         { make<LegendCombo> (state, "vco1Bank", "BANK"), 1.25f } } },
            { "VCO 2", { { freqKnob[1] = knob ("vco2Freq", "FREQ"), 1 }, { waveKnob[1] = knob ("vco2Wave", "WAVE"), 1 }, { knob ("vco2Level", "LEVEL"), 1 },
                         { make<LegendCombo> (state, "vco2Bank", "BANK"), 1.25f } } },
            { "FM / SYNC", { { knob ("fmAmount", "1-2 FM"), 1 }, { make<ToggleChip> (state, "hardSync", "SYNC"), 1.25f } } },
            { "MIXER", { { knob ("subLevel", "SUB"), 1 }, { knob ("noiseLevel", "NOISE"), 1 } } },
        };

        for (int v = 0; v < 2; ++v)   // after the attachment, which sets its own text function
            waveKnob[(size_t) v]->slider.textFromValueFunction = [this, v] (double x)
                { return WaveBanks::positionName (bankOf (v), (float) x); };

        addAndMakeVisible (scope);
        row2 = {
            { "VCF", { { knob ("filterCutoff", "CUTOFF"), 1.25f }, { knob ("filterRes", "RESONANCE"), 1 }, { knob ("drive", "DRIVE"), 1 }, { knob ("fold", "FOLD"), 1 },
                       { knob ("filterDecay", "DECAY"), 1 }, { knob ("filterEnvAmt", "EG AMT"), 1 },
                       { knob ("noiseVcfMod", "NOISE MOD"), 1 },
                       { make<SegmentedControl> (state, "filterMode", juce::StringArray { "LP", "HP" }, "MODE", true), 0.8f } } },
            { "VCA", { { knob ("vcaDecay", "DECAY"), 1 },
                       { make<SegmentedControl> (state, "vcaEgMode", juce::StringArray { "FAST", "SLOW" }, "ATTACK", true), 0.85f },
                       { knob ("vcaLevel", "VOLUME"), 1.15f } } },
            { "OUTPUT", { { &scope, 3.6f } } },
        };

        auto* lfoWave = make<LegendCombo> (state, "lfoWave", "WAVE");
        // With SYNC on, TIME shows note values: a second knob in the same place
        delayDivKnob = make<Knob> (state, "delayDiv", "TIME");
        delayPingPongChip = make<ToggleChip> (state, "delayPingPong", "PING PONG", Theme::cool);
        row3 = {
            { "DELAY", { { delayTimeKnob = knob ("delayTime", "TIME"), 1 }, { knob ("delayFeedback", "FEEDBACK"), 1 },
                         { knob ("delayFilter", "TONE"), 1 }, { knob ("delayMix", "MIX"), 1 },
                         { delaySyncChip = make<ToggleChip> (state, "delaySync", "SYNC", Theme::cool), 1.45f } } },
            { "RING MOD", { { knob ("ringModFreq", "FREQ"), 1 }, { knob ("ringModMix", "MIX"), 1 } } },
            { "REVERB", { { make<SegmentedControl> (state, "reverbMode", juce::StringArray { "PLATE", "GATE" }, "MODE", true), 0.9f },
                          { knob ("reverbDecay", "SIZE"), 1 }, { knob ("reverbFilter", "TONE"), 1 }, { knob ("reverbMix", "MIX"), 1 } } },
            { "LFO", { { lfoRateKnob = knob ("lfoRate", "RATE"), 1 }, { lfoWave, 1.3f }, { make<ToggleChip> (state, "lfoSync", "SYNC", Theme::cool), 1 } } },
        };

        // LFO SYNC: RATE shows and takes note values ("1/8", "1/4T", "1 bar")
        {
            auto& s = lfoRateKnob->slider;
            s.textFromValueFunction = [this, hz = s.textFromValueFunction] (double x)
                { return lfoSynced() ? LfoDivisions::name ((float) x) : hz (x); };
            s.valueFromTextFunction = [this, parseHz = s.valueFromTextFunction] (const juce::String& t)
            {
                float v = 0.0f;
                if (lfoSynced() && LfoDivisions::parse (t, v)) return (double) v;
                return parseHz (t);
            };
            shownLfoSync = lfoSynced();
        }

        // Resonator: the hits excite a resonant body. The rest of the row is
        // kept free for more FX.
        row4 = {
            { "RESONATOR", { { make<SegmentedControl> (state, "resoModel",
                                   juce::StringArray { "METAL", "WOOD", "GLASS", "GONG", "STRING", "TUBE" }, "MODEL"), 4 },
                             { resoSyncChip = make<CycleChip> (state, "resoSync", juce::StringArray { "SYNC OSC", "OSC", "OSC -1", "OSC +1" },
                                   juce::Array<juce::Colour> { Theme::textFaint, juce::Colour (0xff7bd88f), juce::Colour (0xffff6b6b), juce::Colour (0xffffd166) }), 1.2f },
                             { resoTuneKnob = knob ("resoTune", "TUNE"), 1 }, { knob ("resoTrack", "TRACK"), 1 },
                             { knob ("resoDecay", "DECAY"), 1 }, { knob ("resoTone", "TONE"), 1 },
                             { knob ("resoStructure", "STRUCT"), 1 }, { knob ("resoMix", "MIX"), 1 } } },
        };

        // VCO pitch knobs rast on whole semitones (shift = fine)
        for (auto* k : freqKnob)
            if (k != nullptr) k->setSnapStep (1.0);

        // SYNC OSC (after the attachment, which sets its own text function)
        if (resoTuneKnob != nullptr)   // synced: show the base pitch it is tuned to
        {
            auto plain = resoTuneKnob->slider.textFromValueFunction;
            resoTuneKnob->slider.textFromValueFunction = [this, plain] (double x) -> juce::String
            {
                if (resoSyncMode() == 0) return plain ? plain (x) : juce::String (x);
                const float hz = DFAMSynthAudioProcessor::resoSyncFrequency (resoSyncMode(), vco1Semis());
                return hz >= 1000.0f ? juce::String (hz / 1000.0f, 2) + " kHz" : juce::String (hz, 1) + " Hz";
            };
        }

        updateResoSyncKnobs();
    }

    void buildSequencer()
    {
        tempoKnob = knob ("tempo", "TEMPO");
        swingKnob = knob ("swing", "SWING");
        rateSeg = make<SegmentedControl> (state, "tempoMult", juce::StringArray { "1/4", "1/2", "1x", "2x", "4x" }, "RATE");
        dirSeg = make<SegmentedControl> (state, "seqDirection", juce::StringArray { "FWD", "BWD", "PING" }, "DIRECTION");
        scaleCombo = make<LegendCombo> (state, "scaleType", "SCALE");
        rootCombo = make<LegendCombo> (state, "scaleRoot", "ROOT");
        droneChip = make<ToggleChip> (state, "drone", "DRONE", Theme::cool);
        freezeButton.setTooltip ("Turn every lane's auto-randomize off, keeping the current pattern");
        freezeButton.onClick = [this]
        {
            for (int i = 0; i < numLanes; ++i)
                setAutoMode (i, 0, false);
        };
        addAndMakeVisible (freezeButton);

        for (int l = 0; l < numLanes; ++l)
        {
            juce::StringArray ids;
            for (int s = 1; s <= StepLane::kSteps; ++s)
                ids.add (laneSpecs[l].idPrefix + juce::String (s));
            lanes.push_back (std::make_unique<StepLane> (state, ids, laneSpecs[l].snap, laneSpecs[l].lenId));
            lengthBoxes[(size_t) l] = std::make_unique<LengthBox> (state, laneSpecs[l].lenId);
            addAndMakeVisible (*lengthBoxes[(size_t) l]);
            addAndMakeVisible (*lanes.back());

            rndButtons[(size_t) l] = std::make_unique<juce::TextButton>();
            rndButtons[(size_t) l]->getProperties().set ("icon", "dice");
            rndButtons[(size_t) l]->setTooltip ("Randomize this lane");
            rndButtons[(size_t) l]->onClick = [this, l] { randomizeLane (l); };
            addAndMakeVisible (*rndButtons[(size_t) l]);

            autoButtons[(size_t) l] = std::make_unique<juce::TextButton> ("AUTO OFF");
            autoButtons[(size_t) l]->setTooltip ("Auto-randomize this lane: off / every bar / 4 bars / 8 bars / random (25% per step).\n"
                                                 "Click to cycle. Cycling back to OFF resets the lane to defaults.");
            autoButtons[(size_t) l]->onClick = [this, l] { setAutoMode (l, (getAutoMode (l) + 1) % autoModeNames.size(), true); };
            addAndMakeVisible (*autoButtons[(size_t) l]);

            if (laneSpecs[l].glideId != nullptr)
            {
                auto sl = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
                sl->setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
                sl->setMouseDragSensitivity (160);
                sl->setPopupDisplayEnabled (true, true, this);
                glideAttachments[(size_t) l] = std::make_unique<APVTS::SliderAttachment> (state, laneSpecs[l].glideId, *sl);
                sl->setDoubleClickReturnValue (true, 0.0);
                sl->setTooltip ("Glide: 0 = values jump at each step, full = they slide over the whole step");
                addAndMakeVisible (*sl);
                glideSliders[(size_t) l] = std::move (sl);
            }
            if (laneSpecs[l].freeLane >= 0)
            {
                laneHeaders[(size_t) l] = std::make_unique<LaneHeader> (state, laneSpecs[l].freeLane, laneSpecs[l].name);
                addAndMakeVisible (*laneHeaders[(size_t) l]);
            }
        }
    }

    void buildBottom()
    {
        for (int i = 0; i < 4; ++i)
        {
            const juce::String n (i + 1);
            modSrc[(size_t) i] = make<LegendCombo> (state, "modSrc" + n, "");
            modDst[(size_t) i] = make<LegendCombo> (state, "modDst" + n, "");
            auto s = std::make_unique<juce::Slider> (juce::Slider::LinearBar, juce::Slider::NoTextBox);
            s->setColour (juce::Slider::trackColourId, Theme::cool);
            s->setSliderSnapsToMousePosition (false);
            s->setMouseDragSensitivity (200);
            s->setVelocityModeParameters (0.35, 1, 0.0, true, juce::ModifierKeys::shiftModifier);
            s->setDoubleClickReturnValue (true, 0.0);
            s->setTooltip ("Mod amount - double-click to zero");
            addAndMakeVisible (*s);
            modAmtAtt[(size_t) i] = std::make_unique<APVTS::SliderAttachment> (state, "modAmt" + n, *s);
            modAmt[(size_t) i] = std::move (s);
        }

        holdChip = make<ToggleChip> (state, "midiHold", "HOLD");
        keyboard.setOctaveForMiddleC (4);
        keyboard.setAvailableRange (36, 84);   // C2 (= the VCOs' base pitch) .. C5
        keyboard.setScrollButtonsVisible (false);
        addAndMakeVisible (keyboard);
    }

    //==========================================================================
    void layoutHeader()
    {
        const int y = 12, h = 28;
        int x = getWidth() - 16;
        auto place = [&] (juce::Component& c, int w) { x -= w; c.setBounds (x, y, w, h); x -= 6; };
        place (deleteButton, 44);
        place (initButton, 46);
        place (saveButton, 50);
        place (nextButton, 28);
        x += 4;
        place (presetBox, 210);
        x += 4;
        place (prevButton, 28);

        // Randomizers next to the logo
        beatButton.setBounds (222, y, 46, h);     // beat, then its two halves
        rhythmButton.setBounds (272, y, 46, h);
        kitButton.setBounds (322, y, 46, h);
        grooveButton.setBounds (384, y, 46, h);

        // Transport
        int tx = 496;
        playChip->setBounds (tx, y, 80, h);        tx += 86;
        trigButton.setBounds (tx, y, 50, h);       tx += 56;
        advButton.setBounds (tx, y, 50, h);        tx += 54;
        stepLed.setBounds (tx, y + 4, 20, 20);     tx += 26;
        hostSyncChip->setBounds (tx, y, 100, h);
    }

    void place (juce::Component* c, juce::Rectangle<int> cell)
    {
        if (dynamic_cast<ToggleChip*> (c) != nullptr || dynamic_cast<CycleChip*> (c) != nullptr)
            c->setBounds (cell.reduced (4, 0).withSizeKeepingCentre (cell.getWidth() - 8, 28).translated (0, 4));
        else if (dynamic_cast<LegendCombo*> (c) != nullptr)
            c->setBounds (cell.reduced (3, 0).withSizeKeepingCentre (cell.getWidth() - 6, 45));
        else if (dynamic_cast<SegmentedControl*> (c) != nullptr)
            c->setBounds (cell.reduced (6, 0).withTrimmedBottom (4));
        else if (dynamic_cast<Scope*> (c) != nullptr)
            c->setBounds (cell.reduced (2, 2));
        else
            c->setBounds (cell);
    }

    void layoutRow (std::vector<SectionSpec>& row, juce::Rectangle<int> area)
    {
        float totalUnits = 0;
        for (auto& s : row)
            for (auto& it : s.items)
                totalUnits += it.units;

        const int gaps = margin * (int) (row.size() - 1);
        const int padding = 2 * 10;
        const float unitW = (float) (area.getWidth() - gaps - padding * (int) row.size()) / totalUnits;

        int x = area.getX();
        for (size_t si = 0; si < row.size(); ++si)
        {
            auto& s = row[si];
            float units = 0;
            for (auto& it : s.items) units += it.units;
            int w = juce::roundToInt (units * unitW) + padding;
            if (si == row.size() - 1)
                w = area.getRight() - x;  // absorb rounding

            juce::Rectangle<int> r (x, area.getY(), w, area.getHeight());
            sections.push_back ({ s.name, r });

            auto inner = r.reduced (10, 0).withTrimmedTop (sectionHeader).withTrimmedBottom (6);
            float cx = (float) inner.getX();
            for (auto& it : s.items)
            {
                const float cw = it.units * ((float) inner.getWidth() / units);
                place (it.comp, juce::Rectangle<float> (cx, (float) inner.getY(), cw, (float) inner.getHeight()).toNearestInt());
                cx += cw;
            }
            x += w + margin;
        }
    }

    void layoutVoice()
    {
        sections.clear();
        const int w = getWidth() - 2 * margin;
        layoutRow (row1, { margin, 60, w, 122 });
        layoutRow (row2, { margin, 190, w, 122 });
        layoutRow (row3, { margin, 320, w, 114 });
        delayDivKnob->setBounds (delayTimeKnob->getBounds());
        {
            // PING PONG stacked above SYNC
            auto b = delaySyncChip->getBounds();
            const int gap = 6;
            delaySyncChip->setBounds (b.translated (0, (b.getHeight() + gap) / 2));
            delayPingPongChip->setBounds (b.translated (0, -(b.getHeight() + gap) / 2));
        }
        updateDelayTimeKnob();
        layoutRow (row4, { margin, 442, 960, 114 });
    }

    void layoutSequencer()
    {
        seqPanel = { margin, 564, getWidth() - 2 * margin, 284 };
        sections.push_back ({ "SEQUENCER", seqPanel });

        auto inner = seqPanel.reduced (12, 0).withTrimmedTop (sectionHeader + 4).withTrimmedBottom (10);

        // Clock column
        auto clock = inner.removeFromLeft (252);
        inner.removeFromLeft (18);
        auto knobs = clock.removeFromTop (76);
        const int kw = knobs.getWidth() / 2;
        tempoKnob->setBounds (knobs.removeFromLeft (kw));
        swingKnob->setBounds (knobs);
        clock.removeFromTop (4);
        rateSeg->setBounds (clock.removeFromTop (42));
        clock.removeFromTop (4);
        dirSeg->setBounds (clock.removeFromTop (42));
        clock.removeFromTop (2);
        auto combos = clock.removeFromTop (45);
        scaleCombo->setBounds (combos.removeFromLeft (combos.getWidth() * 3 / 5).withTrimmedRight (6));
        rootCombo->setBounds (combos);
        clock.removeFromTop (6);
        auto chips = clock.removeFromTop (28);
        droneChip->setBounds (chips.removeFromLeft (chips.getWidth() / 2).withTrimmedRight (4));
        freezeButton.setBounds (chips.withTrimmedLeft (4));

        // Lane headers + lanes
        laneHeaderArea = inner.removeFromLeft (300);
        laneHeaderArea.removeFromTop (20);
        inner.removeFromLeft (6);
        stepHeaderArea = inner.removeFromTop (20);

        const int laneH = inner.getHeight() / numLanes;
        for (int l = 0; l < numLanes; ++l)
        {
            auto laneRow = inner.removeFromTop (laneH);
            lanes[(size_t) l]->setBounds (laneRow);

            auto hdr = laneHeaderArea.withY (laneRow.getY()).withHeight (laneH);
            const int bh = juce::jmin (24, laneH - 4);
            auto buttons = hdr.removeFromRight (116).withSizeKeepingCentre (116, bh);
            autoButtons[(size_t) l]->setBounds (buttons.removeFromRight (74));
            buttons.removeFromRight (4);
            rndButtons[(size_t) l]->setBounds (buttons);
            hdr.removeFromRight (4);
            lengthBoxes[(size_t) l]->setBounds (hdr.removeFromRight (28).withSizeKeepingCentre (28, bh));
            hdr.removeFromRight (4);
            auto glideArea = hdr.removeFromRight (laneH);
            if (glideSliders[(size_t) l] != nullptr)
                glideSliders[(size_t) l]->setBounds (glideArea.reduced (1));
            if (laneHeaders[(size_t) l] != nullptr)
                laneHeaders[(size_t) l]->setBounds (hdr.withTrimmedRight (4));
        }
    }

    void layoutBottom()
    {
        const int y = 856, h = 94;
        modPanel = { margin, y, 776, h };
        sections.push_back ({ "MOD MATRIX", modPanel });

        auto inner = modPanel.reduced (12, 0).withTrimmedTop (sectionHeader + 2).withTrimmedBottom (8);
        const int slotW = (inner.getWidth() - 20) / 2;
        for (int i = 0; i < 4; ++i)
        {
            auto slot = juce::Rectangle<int> (inner.getX() + (i % 2) * (slotW + 20),
                                              inner.getY() + (i / 2) * 32, slotW, 26);
            slot.removeFromLeft (18);   // slot number
            modSrc[(size_t) i]->setBounds (slot.removeFromLeft (100));
            slot.removeFromLeft (22);   // arrow
            modDst[(size_t) i]->setBounds (slot.removeFromLeft (104));
            slot.removeFromLeft (8);
            modAmt[(size_t) i]->setBounds (slot);
        }

        auto kb = juce::Rectangle<int> (modPanel.getRight() + margin, y, getWidth() - margin - (modPanel.getRight() + margin), h);
        sections.push_back ({ "KEYBOARD", kb });
        auto kin = kb.reduced (12, 0).withTrimmedTop (sectionHeader + 2).withTrimmedBottom (8);
        holdChip->setBounds (kin.removeFromLeft (70).withSizeKeepingCentre (70, 28));
        kin.removeFromLeft (10);
        keyboard.setBounds (kin);
        keyboard.setKeyWidth ((float) kin.getWidth() / 29.0f);  // 4 octaves of white keys + 1
    }

    //==========================================================================
    void drawSection (juce::Graphics& g, const juce::String& name, juce::Rectangle<int> r)
    {
        auto rf = r.toFloat();
        g.setGradientFill (juce::ColourGradient (Theme::panelHi, 0, rf.getY(), Theme::panel, 0, rf.getBottom(), false));
        g.fillRoundedRectangle (rf, 7.0f);
        g.setColour (Theme::edge);
        g.drawRoundedRectangle (rf.reduced (0.5f), 7.0f, 1.0f);

        g.setColour (Theme::accent);
        g.fillRoundedRectangle (rf.getX() + 11, rf.getY() + 9.5f, 6, 6, 1.5f);
        g.setColour (Theme::text.withAlpha (0.85f));
        g.setFont (Theme::legend (10.5f));
        g.drawText (name, r.getX() + 23, r.getY() + 4, r.getWidth() - 30, 17, juce::Justification::centredLeft, false);
    }

    void paintSequencerChrome (juce::Graphics& g)
    {
        // Step numbers
        if (! lanes.empty())
        {
            for (int s = 0; s < StepLane::kSteps; ++s)
            {
                auto cell = lanes[0]->cellBounds (s).translated ((float) lanes[0]->getX(), 0.0f);
                auto r = juce::Rectangle<float> (cell.getX(), (float) stepHeaderArea.getY(), cell.getWidth(), (float) stepHeaderArea.getHeight());
                const bool active = (s == displayedStep);
                if (active)
                {
                    g.setColour (Theme::accent);
                    g.fillRoundedRectangle (r.withSizeKeepingCentre (26.0f, 15.0f), 7.5f);
                }
                g.setFont (Theme::legend (11.0f));
                g.setColour (active ? Theme::bg : Theme::textDim);
                g.drawText (juce::String (s + 1), r.toNearestInt(), juce::Justification::centred, false);
            }
        }

        // Lane names
        g.setFont (Theme::legend (10.5f));
        for (int l = 0; l < numLanes && l < (int) lanes.size(); ++l)
        {
            auto lr = lanes[(size_t) l]->getBounds();
            g.setColour (getAutoMode (l) != 0 ? Theme::accent : Theme::textDim);
            if (laneSpecs[l].freeLane < 0)
                g.drawText (laneSpecs[l].name, laneHeaderArea.getX(), lr.getY(), 80, lr.getHeight(), juce::Justification::centredLeft, false);
            else if (getAutoMode (l) != 0)
            {
                g.setColour (Theme::accent);   // auto-randomize running: amber tick left of the header
                g.fillRect (laneHeaderArea.getX() - 6, lr.getY() + 6, 2, lr.getHeight() - 12);
            }
        }
    }

    void paintModMatrixChrome (juce::Graphics& g)
    {
        for (int i = 0; i < 4; ++i)
        {
            auto src = modSrc[(size_t) i]->getBounds();
            g.setFont (Theme::legend (11.0f));
            g.setColour (Theme::textFaint);
            g.drawText (juce::String (i + 1), src.getX() - 18, src.getY(), 14, src.getHeight(), juce::Justification::centredLeft, false);

            // arrow
            const float ay = (float) src.getCentreY();
            const float ax = (float) src.getRight() + 5;
            juce::Path p;
            p.startNewSubPath (ax, ay);
            p.lineTo (ax + 12, ay);
            p.startNewSubPath (ax + 8, ay - 4);
            p.lineTo (ax + 12, ay);
            p.lineTo (ax + 8, ay + 4);
            g.setColour (Theme::cool.withAlpha (0.8f));
            g.strokePath (p, { 1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
        }
    }

    //==========================================================================
    // Parameter helpers
    void setParam (const juce::String& id, float value)
    {
        if (auto* p = state.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            p->endChangeGesture();
        }
    }

    // SYNC on: the TIME slot shows the note-value knob instead of the ms knob
    void updateDelayTimeKnob()
    {
        const bool sync = state.getRawParameterValue ("delaySync")->load() > 0.5f;
        delayDivKnob->setVisible (sync);
        delayTimeKnob->setVisible (! sync);
    }

    void updateLaneMarks()
    {
        std::array<int, 5> target {};
        std::array<float, 5> value {};
        for (int l = 0; l < 5; ++l)
        {
            target[(size_t) l] = juce::roundToInt (state.getRawParameterValue (LaneTargets::targetParamId (l))->load());
            value[(size_t) l] = proc.getLaneDisplayValue (l);
        }
        for (auto* k : allKnobs)
        {
            const int idx = k->getLaneTargetIndex();
            std::array<float, 5> marks { -1.0f, -1.0f, -1.0f, -1.0f, -1.0f };
            if (idx > 0)
                for (int l = 0; l < 5; ++l)
                    if (target[(size_t) l] == idx)
                    {
                        // before audio has run, show the knob position itself
                        const float v = value[(size_t) l];
                        marks[(size_t) l] = v >= 0.0f ? v : (float) k->slider.valueToProportionOfLength (k->slider.getValue());
                    }
            k->setLaneMarks (marks);
        }
    }

    // AUTO keeps free lanes moderate (+/-30 %); the manual RND button uses the full range
    void autoRandomizeLane (int l)
    {
        if (laneSpecs[l].freeLane >= 0)
            Randomizer::autoRandomizeFreeLane (state, laneSpecs[l].freeLane, rng);
        else
            randomizeLane (l);
    }

    void randomizeLane (int l)
    {
        const auto& spec = laneSpecs[l];
        for (int s = 1; s <= StepLane::kSteps; ++s)
            setParam (spec.idPrefix + juce::String (s), spec.rndMin + rng.nextFloat() * (spec.rndMax - spec.rndMin));
    }

    void resetLane (int l)
    {
        for (int s = 1; s <= StepLane::kSteps; ++s)
            if (auto* p = state.getParameter (laneSpecs[l].idPrefix + juce::String (s)))
                setParam (p->paramID, p->convertFrom0to1 (p->getDefaultValue()));
    }

    int getAutoMode (int l) const
    {
        return juce::jlimit (0, autoModeNames.size() - 1,
                             (int) state.state.getProperty (juce::String ("autoRnd_") + laneSpecs[l].key, 0));
    }

    void setAutoMode (int l, int mode, bool resetWhenOff)
    {
        state.state.setProperty (juce::String ("autoRnd_") + laneSpecs[l].key, mode, nullptr);
        if (mode == 0 && resetWhenOff)
            resetLane (l);
        autoButtons[(size_t) l]->setButtonText ("AUTO " + autoModeNames[mode]);
        autoButtons[(size_t) l]->setToggleState (mode != 0, juce::dontSendNotification);
        repaint (laneHeaderArea);
    }

    void runAutoRandomize (bool running, int newTriggers)
    {
        if (! running)
        {
            autoStepCounter = 0;
            autoLastBlock.fill (0);
            return;
        }
        if (newTriggers <= 0)
            return;

        autoStepCounter += newTriggers;
        static const int blockLen[] = { 0, 8, 32, 64 };
        for (int l = 0; l < numLanes; ++l)
        {
            const int mode = getAutoMode (l);
            autoButtons[(size_t) l]->setToggleState (mode != 0, juce::dontSendNotification);
            if (mode == 0)
                continue;
            if (mode == 4)
            {
                // 25% chance per elapsed step (counts steps the UI timer skipped)
                const float chance = 1.0f - std::pow (0.75f, (float) newTriggers);
                if (rng.nextFloat() < chance)
                    autoRandomizeLane (l);
                continue;
            }
            const long long block = autoStepCounter / blockLen[mode];
            if (block != autoLastBlock[(size_t) l])
            {
                autoLastBlock[(size_t) l] = block;
                autoRandomizeLane (l);
            }
        }
    }

    //==========================================================================
    // Presets
    void refreshPresetBox()
    {
        presetBox.clear (juce::dontSendNotification);
        for (int i = 0; i < proc.presetNames.size(); ++i)
            presetBox.addItem (proc.presetNames[i], i + 1);
    }

    void selectPresetByName (const juce::String& name)
    {
        shownPresetName = name;
        const int idx = proc.presetNames.indexOf (name);
        if (idx >= 0)
            presetBox.setSelectedItemIndex (idx, juce::dontSendNotification);
        else
        {
            presetBox.setSelectedId (0, juce::dontSendNotification);
            presetBox.setTextWhenNothingSelected (name.isEmpty() ? "Init" : name);
        }
    }

    void loadPreset (int idx)
    {
        auto name = proc.presetNames[idx];
        proc.loadPreset (proc.presetFiles[idx]);
        state.state.setProperty ("presetName", name, nullptr);
        selectPresetByName (name);
    }

    void stepPreset (int delta)
    {
        const int n = proc.presetFiles.size();
        if (n == 0) return;
        int idx = presetBox.getSelectedItemIndex();
        idx = idx < 0 ? (delta > 0 ? 0 : n - 1) : (idx + delta + n) % n;
        loadPreset (idx);
    }

    void initPatch()
    {
        for (auto* param : proc.getParameters())
            if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (param))
            {
                p->beginChangeGesture();
                const bool sine = p->getParameterID() == "vco1Wave" || p->getParameterID() == "vco2Wave";
                p->setValueNotifyingHost (sine ? 0.0f : p->getDefaultValue());   // a plain sine to start from
                p->endChangeGesture();
            }
        for (int l = 0; l < numLanes; ++l)
            setAutoMode (l, 0, false);
        for (auto* key : { "beatKick", "beatSnare", "beatPattern", "beatStyle", "beatDrums", "beatSnareLane4", "beatSnareLane5" })
            state.state.removeProperty (key, nullptr);
        state.state.setProperty ("presetName", "Init", nullptr);
        selectPresetByName ("Init");
    }

    void savePresetDialog()
    {
        dialog = std::make_unique<juce::AlertWindow> ("Save Preset", "Preset name:", juce::MessageBoxIconType::NoIcon);
        auto* w = dialog.get();
        w->setLookAndFeel (&getLookAndFeel());
        const auto current = state.state.getProperty ("presetName", "").toString();
        w->addTextEditor ("name", current == "Init" ? juce::String() : current);
        w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

        juce::Component::SafePointer<MainPanel> safe (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe] (int result)
        {
            if (safe == nullptr || safe->dialog == nullptr)
                return;
            auto name = juce::File::createLegalFileName (safe->dialog->getTextEditorContents ("name").trim());
            safe->dialog.reset();
            if (result != 1 || name.isEmpty())
                return;
            safe->state.state.setProperty ("presetName", name, nullptr);
            safe->proc.savePreset (name);
            safe->refreshPresetBox();
            safe->selectPresetByName (name);
        }), false);
    }

    void deletePresetDialog()
    {
        const int idx = presetBox.getSelectedItemIndex();
        if (idx < 0 || idx >= proc.presetFiles.size())
            return;

        auto file = proc.presetFiles[idx];
        dialog = std::make_unique<juce::AlertWindow> ("Delete Preset", "Delete \"" + file.getFileNameWithoutExtension() + "\"?",
                                                      juce::MessageBoxIconType::NoIcon);
        auto* w = dialog.get();
        w->setLookAndFeel (&getLookAndFeel());
        w->addButton ("Delete", 1);
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

        juce::Component::SafePointer<MainPanel> safe (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, file] (int result)
        {
            if (safe == nullptr)
                return;
            safe->dialog.reset();
            if (result != 1)
                return;
            file.deleteFile();
            safe->proc.refreshPresetList();
            safe->refreshPresetBox();
            safe->state.state.setProperty ("presetName", "Init", nullptr);
            safe->selectPresetByName ("Init");
        }), false);
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainPanel)
};

//==============================================================================
DFAMSynthAudioProcessorEditor::DFAMSynthAudioProcessorEditor (DFAMSynthAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    setLookAndFeel (&lookAndFeel);
    tooltipWindow.setLookAndFeel (&lookAndFeel);

    panel = std::make_unique<MainPanel> (p);
    addAndMakeVisible (*panel);

    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) designWidth / (double) designHeight);
    setResizeLimits (designWidth / 2, designHeight / 2, designWidth * 2, designHeight * 2);

    // Open at design size, or smaller if that would not fit the screen
    // (e.g. 1440p at 150 % leaves ~930 logical px; leave room for title bars)
    double scale = 1.0;
    if (auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        scale = fitScale (display->userArea, display->scale, workAreaIsPhysical());
    setSize (juce::roundToInt (designWidth * scale), juce::roundToInt (designHeight * scale));

    startTimerHz (30);

    // Standalone only: JUCE restores the saved window position against the
    // physical screen size, which on scaled Windows displays can leave the
    // bottom of the window off-screen. Pull it back up once it exists.
    if (juce::JUCEApplicationBase::isStandaloneApp())
    {
        juce::Component::SafePointer<DFAMSynthAudioProcessorEditor> safe (this);
        juce::MessageManager::callAsync ([safe]
        {
            if (safe == nullptr) return;
            if (auto* top = safe->getTopLevelComponent(); top != nullptr && top != safe.getComponent())
            {
                const auto a = logicalUserArea();
                auto b = top->getBounds();
                b.setY (juce::jlimit (a.getY(), juce::jmax (a.getY(), a.getBottom() - b.getHeight()), b.getY()));
                b.setX (juce::jlimit (a.getX(), juce::jmax (a.getX(), a.getRight() - b.getWidth()), b.getX()));
                top->setBounds (b);
            }
        });
    }
}

double DFAMSynthAudioProcessorEditor::fitScale (juce::Rectangle<int> userArea, double displayScale, bool areaIsPhysical)
{
    const double div = areaIsPhysical && displayScale > 0.0 ? displayScale : 1.0;
    const double w = userArea.getWidth() / div, h = userArea.getHeight() / div;
    return juce::jlimit (0.5, 1.0, juce::jmin ((h - 70.0) / designHeight, (w - 20.0) / designWidth));
}

// JUCE lists displays in logical pixels on per-monitor-DPI-aware threads (DAW
// hosts), but our Windows standalone sees physical pixels plus the DPI scale
// (verified on 1440p @ 150 %: 0 0 2560 1392, scale 1.5).
bool DFAMSynthAudioProcessorEditor::workAreaIsPhysical()
{
   #if JUCE_WINDOWS
    return juce::JUCEApplicationBase::isStandaloneApp();
   #else
    return false;
   #endif
}

// The primary display's work area in the editor's (logical) coordinates.
juce::Rectangle<int> DFAMSynthAudioProcessorEditor::logicalUserArea()
{
    auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    if (display == nullptr) return { 0, 0, designWidth, designHeight + 100 };
    if (workAreaIsPhysical())
        return (display->userArea.toDouble() / display->scale).toNearestInt();
    return display->userArea;
}

DFAMSynthAudioProcessorEditor::~DFAMSynthAudioProcessorEditor()
{
    stopTimer();
    tooltipWindow.setLookAndFeel (nullptr);
    panel = nullptr;
    setLookAndFeel (nullptr);
}

void DFAMSynthAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bg);
}

void DFAMSynthAudioProcessorEditor::resized()
{
    const float scale = (float) getWidth() / (float) designWidth;
    panel->setTransform (juce::AffineTransform::scale (scale));
    panel->setBounds (0, 0, designWidth, designHeight);
}

void DFAMSynthAudioProcessorEditor::timerCallback()
{
    panel->tick();
}
