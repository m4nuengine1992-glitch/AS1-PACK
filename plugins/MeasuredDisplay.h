#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginMeasurement.h"

#include <atomic>

/** Measures a second copy of the plugin on its own thread, so nothing of this touches the one that plays. */
class MeasuredDisplay : public juce::Component, private juce::Timer, private juce::Thread
{
public:
    MeasuredDisplay (juce::AudioProcessor&, const juce::String& key, PluginMeasurement::Kind, double testFrequency = 1000.0);
    ~MeasuredDisplay() override;

protected:
    /** There is a new curve. It gets painted right after this. */
    virtual void curveChanged() {}

    PluginMeasurement::Curve curve;

private:
    std::vector<float> getValues() const;
    void timerCallback() override;
    void run() override;

    juce::AudioProcessor& playing;
    const std::unique_ptr<juce::AudioProcessor> probe;
    const PluginMeasurement::Kind kind;
    const double frequency;
    std::vector<float> measured;
    PluginMeasurement::Curve result;    // belongs to the thread while busy
    std::atomic<bool> busy { false };
    bool fresh = false;
};

/** A knob with its name above and its value below, which can be typed in. The look comes from the window. */
struct FaceKnob
{
    FaceKnob (juce::Component& parent, juce::RangedAudioParameter&, const juce::String& name);

    /** labelHeight above and valueHeight below the knob. */
    void setBounds (juce::Rectangle<int> area, int labelHeight, int valueHeight);

    juce::Label label;
    juce::Slider slider;
    std::unique_ptr<juce::SliderParameterAttachment> attachment;
};
