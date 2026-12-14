#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "UI/Theme.h"

class MainPanel;

// The editor hosts one fixed-size design canvas (MainPanel) and scales it,
// so the window can be resized freely while keeping its proportions.
class DFAMSynthAudioProcessorEditor : public juce::AudioProcessorEditor,
                                       private juce::Timer
{
public:
    static constexpr int designWidth = 1280;
    static constexpr int designHeight = 958;

    explicit DFAMSynthAudioProcessorEditor (DFAMSynthAudioProcessor&);
    ~DFAMSynthAudioProcessorEditor() override;

    // Scale to open at so the canvas fits the work area (0.5..1). areaIsPhysical:
    // the area is in physical pixels and must be divided by displayScale first.
    static double fitScale (juce::Rectangle<int> userArea, double displayScale, bool areaIsPhysical);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    static juce::Rectangle<int> logicalUserArea();
    static bool workAreaIsPhysical();

    DFAMSynthAudioProcessor& audioProcessor;
    DfamLookAndFeel lookAndFeel;
    std::unique_ptr<MainPanel> panel;
    juce::TooltipWindow tooltipWindow { this, 700 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DFAMSynthAudioProcessorEditor)
};
