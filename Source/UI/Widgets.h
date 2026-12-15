#pragma once

#include <JuceHeader.h>
#include "Theme.h"

using APVTS = juce::AudioProcessorValueTreeState;

//==============================================================================
// Rotary knob with legend above and live, formatted value below.
// Double-click resets to default, shift-drag for fine control, wheel works.
// A knob that a free sequencer lane can modulate accepts a dragged lane
// ("lane:<0..4>") and shows a ring + moving dot per lane on it.
// The rotary inside a Knob: optional snapping (e.g. whole semitones; hold shift
// for fine) and fixed mouse-wheel steps (one snap step, or 1 % of the range).
class KnobSlider : public juce::Slider
{
public:
    double snapStep = 0.0;   // 0 = no snapping

    double snapValue (double attemptedValue, DragMode) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
};

class Knob : public juce::Component, public juce::DragAndDropTarget
{
public:
    Knob (APVTS& state, const juce::String& paramID, const juce::String& legend);

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override { dropHover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { dropHover = false; repaint(); }
    void itemDropped (const SourceDetails&) override;

    // Snap drags to multiples of step (shift = fine, unsnapped); 0 = off
    void setSnapStep (double step) { slider.snapStep = step; }
    const juce::String& getParamID() const { return paramID; }

    // Click on the value text: type a value ("12", "1.5k", "250 ms", "40%").
    // Returns false (and changes nothing) if the text is not a number.
    bool applyTypedValue (const juce::String& text);
    bool isEditingValue() const { return valueEditor != nullptr; }
    void mouseDown (const juce::MouseEvent&) override;

    // Lane target index of this knob's parameter (LaneTargets), 0 if not a target
    int getLaneTargetIndex() const { return laneTargetIndex; }
    // Per free lane: effective normalised value if the lane modulates this knob, else < 0
    void setLaneMarks (const std::array<float, 5>& marks);

    KnobSlider slider;

private:
    void showValueEditor();
    void closeValueEditor (bool apply);

    std::unique_ptr<juce::TextEditor> valueEditor;
    APVTS& state;
    juce::String paramID, legendText;
    std::unique_ptr<APVTS::SliderAttachment> attachment;
    int laneTargetIndex = 0;
    std::array<float, 5> laneMarks { -1.0f, -1.0f, -1.0f, -1.0f, -1.0f };
    bool dropHover = false;
};

//==============================================================================
// A row (or column) of mutually exclusive segments bound to a choice/bool param.
class SegmentedControl : public juce::Component, public juce::SettableTooltipClient
{
public:
    SegmentedControl (APVTS& state, const juce::String& paramID, juce::StringArray segmentLabels,
                      const juce::String& legend = {}, bool vertical = false);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> segmentArea() const;
    juce::Rectangle<float> segmentBounds (int i) const;
    int segmentAt (juce::Point<float>) const;

    juce::StringArray labels;
    juce::String legendText;
    bool vertical;
    int selected = 0, hovered = -1;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

//==============================================================================
// Latching chip with an LED, bound to a bool param.
class ToggleChip : public juce::Component, public juce::SettableTooltipClient
{
public:
    ToggleChip (APVTS& state, const juce::String& paramID, const juce::String& text,
                juce::Colour onColour = Theme::accent);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    bool isOn() const { return on; }

private:
    juce::String label;
    juce::Colour onCol;
    bool on = false;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

//==============================================================================
// A chip that steps through a choice parameter on each click (last wraps to the
// first). Each state has its own label and LED colour; state 0 reads as "off".
class CycleChip : public juce::Component, public juce::SettableTooltipClient
{
public:
    CycleChip (APVTS& state, const juce::String& paramID, juce::StringArray stateLabels,
               juce::Array<juce::Colour> stateColours);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    int getIndex() const { return index; }

private:
    juce::StringArray labels;
    juce::Array<juce::Colour> colours;
    int index = 0;
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

//==============================================================================
// One sequencer lane: 16 drawable bars. Click / drag across to paint values,
// double-click a step to reset it, right-click a step to end the lane there.
// Steps past the lane's length are dimmed. Semitone lanes snap (shift = fine).
class StepLane : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int kSteps = 16;
    StepLane (APVTS& state, const juce::StringArray& paramIDs, bool snapToSemitones, const juce::String& lengthParamID);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    void setActiveStep (int step);
    juce::Rectangle<float> cellBounds (int step) const;
    juce::String paramIdOf (int step) const { return params[(size_t) step] != nullptr ? params[(size_t) step]->paramID : juce::String(); }

private:
    int stepAt (float x) const;
    void setFromMouse (const juce::MouseEvent&);

    std::array<juce::RangedAudioParameter*, kSteps> params {};
    std::array<std::unique_ptr<juce::ParameterAttachment>, kSteps> attachments;
    std::array<float, kSteps> values {};
    std::unique_ptr<juce::ParameterAttachment> lengthAttachment;
    int length = kSteps;
    bool snap, bipolar = false;
    int activeStep = -1, hoverStep = -1, lastDragStep = -1;
    bool dragging = false;
};

//==============================================================================
// STEP row: what each step does. Click cycles PLAY > REST > TIE > x2 > x3 > x4,
// right-click resets to PLAY. Follows the PITCH lane's length and play-head.
class StepModeRow : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int kSteps = 16;
    StepModeRow (APVTS& state, const juce::String& modePrefix, const juce::String& lengthParamID);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    void setActiveStep (int step);
    void cycleStep (int step);
    void resetStep (int step);
    // Cell text: the step number for PLAY, "-" REST, "~" TIE (drawn as an arc), "x2".."x4"
    static juce::String labelFor (int mode, int step);

private:
    juce::Rectangle<float> cellBounds (int step) const;
    int modeOf (int step) const { return juce::roundToInt (modes[(size_t) step]); }
    void setMode (int step, int mode);

    std::array<juce::RangedAudioParameter*, kSteps> params {};
    std::array<std::unique_ptr<juce::ParameterAttachment>, kSteps> attachments;
    std::array<float, kSteps> modes {};
    std::unique_ptr<juce::ParameterAttachment> lengthAttachment;
    int length = kSteps, activeStep = -1, hoverStep = -1;
};

//==============================================================================
// Lane length (1..16) as a small number: drag up/down, double-click = 8.
class LengthBox : public juce::Component, public juce::SettableTooltipClient
{
public:
    LengthBox (APVTS& state, const juce::String& paramID);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    std::unique_ptr<juce::ParameterAttachment> attachment;
    int value = 8, dragStartValue = 8;
};

//==============================================================================
// Trigger-stabilised oscilloscope of the plugin output.
class Scope : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
    void pushSamples (const float* data, int num);

private:
    std::vector<float> samples;
};

//==============================================================================
// Simple flashing LED.
class Led : public juce::Component, public juce::SettableTooltipClient
{
public:
    void paint (juce::Graphics&) override;
    void flash() { level = 1.0f; repaint(); }
    void decay() { if (level > 0.0f) { level = juce::jmax (0.0f, level - 0.12f); repaint(); } }
    juce::Colour colour = Theme::accent;

private:
    float level = 0.0f;
};
