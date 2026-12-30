#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

class PreampLookAndFeel : public juce::LookAndFeel_V4
{
public:
    PreampLookAndFeel();

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider& slider) override;

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                           bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
};

class LevelMeter : public juce::Component
{
public:
    explicit LevelMeter (juce::String title, bool isGainReduction = false);

    void setLevel (float value);
    void paint (juce::Graphics& g) override;

private:
    juce::String label;
    bool grMode = false;
    float currentDb = -60.0f;
    float peakHoldDb = -60.0f;
    int peakHoldFrames = 0;
    bool clipped = false;
};

class UsbMicPreampAudioProcessorEditor : public juce::AudioProcessorEditor,
                                         private juce::Timer
{
public:
    explicit UsbMicPreampAudioProcessorEditor (UsbMicPreampAudioProcessor&);
    ~UsbMicPreampAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void setupKnob (juce::Slider& slider, juce::Label& label, const juce::String& text, juce::Colour accent);

    UsbMicPreampAudioProcessor& audioProcessor;
    PreampLookAndFeel lookAndFeel;

    juce::ComboBox presetBox;

    juce::Slider inputGainSlider, hpfSlider, gateSlider, bodySlider, boxCutSlider;
    juce::Slider compSlider, deEssSlider, warmthSlider, shineSlider, outputGainSlider;

    juce::Label inputGainLabel, hpfLabel, gateLabel, bodyLabel, boxCutLabel;
    juce::Label compLabel, deEssLabel, warmthLabel, shineLabel, outputGainLabel;

    juce::ToggleButton phaseButton   { "PHASE" };
    juce::ToggleButton monoButton    { "MONO" };
    juce::ToggleButton limiterButton { "LIMITER" };
    juce::ToggleButton bypassButton  { "BYPASS" };

    LevelMeter inputMeter  { "IN" };
    LevelMeter compGrMeter { "GR", true };
    LevelMeter outputMeter { "OUT" };

    juce::Image brandLogo;

    bool gateClosed = false;
    float compGrDb = 0.0f;
    float deEssGrDb = 0.0f;
    float limiterGrDb = 0.0f;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    std::unique_ptr<SliderAttachment> inputGainAtt, hpfAtt, gateAtt, bodyAtt, boxCutAtt;
    std::unique_ptr<SliderAttachment> compAtt, deEssAtt, warmthAtt, shineAtt, outputGainAtt;
    std::unique_ptr<ButtonAttachment> phaseAtt, monoAtt, limiterAtt, bypassAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UsbMicPreampAudioProcessorEditor)
};
