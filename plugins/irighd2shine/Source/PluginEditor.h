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

    void drawButtonBackground (juce::Graphics& g, juce::Button& button,
                               const juce::Colour& backgroundColour,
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
    juce::ComboBox micTypeBox;
    juce::ComboBox preampModelBox;
    juce::TextButton autoSetButton { "AUTO SET" };
    juce::Label micTypeLabel, preampModelLabel, statusLabel;

    // Row 1: Input & Cleanup (6 knobs)
    juce::Slider inputGainSlider, hpfSlider, deNoiseSlider, gateSlider, plosiveSlider, boxCutSlider;
    juce::Label  inputGainLabel,  hpfLabel,  deNoiseLabel,  gateLabel,  plosiveLabel,  boxCutLabel;

    // Row 2: Tone, Dynamics & Air (6 knobs)
    juce::Slider bodySlider, presenceSlider, compSlider, deEssSlider, warmthSlider, shineSlider;
    juce::Label  bodyLabel,  presenceLabel,  compLabel,  deEssLabel,  warmthLabel,  shineLabel;

    // Master Output Trim
    juce::Slider outputGainSlider;
    juce::Label  outputGainLabel;

    juce::ToggleButton phaseButton   { "PHASE" };
    juce::ToggleButton monoButton    { "MONO" };
    juce::ToggleButton limiterButton { "LIMITER" };
    juce::ToggleButton bypassButton  { "BYPASS" };

    LevelMeter inputMeter  { "IN" };
    LevelMeter compGrMeter { "GR", true };
    LevelMeter outputMeter { "OUT" };

    juce::Image brandLogo;

    bool  gateClosed  = false;
    float plosiveGrDb = 0.0f;
    float compGrDb    = 0.0f;
    float deEssGrDb   = 0.0f;
    float limiterGrDb = 0.0f;

    using SliderAttachment   = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment   = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    std::unique_ptr<ComboBoxAttachment> micTypeAtt, preampModelAtt;
    std::unique_ptr<SliderAttachment> inputGainAtt, hpfAtt, deNoiseAtt, gateAtt, plosiveAtt, boxCutAtt;
    std::unique_ptr<SliderAttachment> bodyAtt, presenceAtt, compAtt, deEssAtt, warmthAtt, shineAtt;
    std::unique_ptr<SliderAttachment> outputGainAtt;
    std::unique_ptr<ButtonAttachment> phaseAtt, monoAtt, limiterAtt, bypassAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UsbMicPreampAudioProcessorEditor)
};
