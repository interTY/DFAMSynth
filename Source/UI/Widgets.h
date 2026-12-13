#pragma once

#include <JuceHeader.h>
#include "Theme.h"

using APVTS = juce::AudioProcessorValueTreeState;

//==============================================================================
// Rotary knob with legend above and live, formatted value below.
// Double-click resets to default, shift-drag for fine control, wheel works.
class Knob : public juce::Component
{
public:
    Knob (APVTS& state, const juce::String& paramID, const juce::String& legend);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    juce::Slider slider;

private:
    juce::String legendText;
    std::unique_ptr<APVTS::SliderAttachment> attachment;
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
// One sequencer lane: 8 drawable bars. Click / drag across to paint values,
// double-click a step to reset it. Semitone lanes snap (hold shift for fine).
class StepLane : public juce::Component, public juce::SettableTooltipClient
{
public:
    StepLane (APVTS& state, const juce::StringArray& paramIDs, bool snapToSemitones);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    void setActiveStep (int step);
    juce::Rectangle<float> cellBounds (int step) const;

private:
    int stepAt (float x) const;
    void setFromMouse (const juce::MouseEvent&);

    std::array<juce::RangedAudioParameter*, 8> params {};
    std::array<std::unique_ptr<juce::ParameterAttachment>, 8> attachments;
    std::array<float, 8> values {};
    bool snap, bipolar = false;
    int activeStep = -1, hoverStep = -1, lastDragStep = -1;
    bool dragging = false;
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
