#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

// Knobs: saw-tooth black grip, yellow stinger pointer, power-bar dial.
class HardwareLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    HardwareLookAndFeel();
    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height, float position,
                          float startAngle, float endAngle, juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
    juce::Font getLabelFont(juce::Label&) override;
};

// Analog needle gain-reduction meter. 0 dB rests on the right.
class VuMeter final : public juce::Component {
public:
    void setReduction(float db) noexcept;   // positive dB, sets the needle target
    void snapTo(float db) noexcept;
    void advance();                         // one animation frame
    void paint(juce::Graphics&) override;
private:
    float target_ = 0.0f, shown_ = 0.0f;
};

// Everything is laid out on a fixed 1000 x 600 faceplate that the editor scales.
class Faceplate final : public juce::Component {
public:
    explicit Faceplate(BummbleGAudioProcessor&);
    ~Faceplate() override;
    void paint(juce::Graphics&) override;
    VuMeter meter;

private:
    void addKnob(juce::Slider&, const char* paramId, const juce::String& suffix, juce::Rectangle<int>);
    void drawBackground();

    BummbleGAudioProcessor& processor_;
    HardwareLookAndFeel look_;
    juce::Image background_;
    juce::Slider threshold_, attack_, release_, sidechain_, mix_;
    // Input and output have no knobs any more. Older projects may have turned them: this puts both back to 0 dB.
    juce::TextButton resetGains_ { "IN/OUT AUF 0" };
    juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> attachments_;
    juce::TextButton ratioButtons_[bummble::allButtonsIndex + 1];
    juce::TextButton autoRelease_ { "AUTO" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoReleaseAttachment_;
    std::unique_ptr<juce::ParameterAttachment> ratioAttachment_;
};

class BummbleGAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                           private juce::Timer {
public:
    explicit BummbleGAudioProcessorEditor(BummbleGAudioProcessor&);
    void paint(juce::Graphics&) override {}
    void resized() override;

private:
    void timerCallback() override;
    BummbleGAudioProcessor& processor_;
    Faceplate plate_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BummbleGAudioProcessorEditor)
};
