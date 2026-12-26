#include "MeasuredDisplay.h"
#include "BuiltInPlugins.h"

MeasuredDisplay::MeasuredDisplay (juce::AudioProcessor& p, const juce::String& key, PluginMeasurement::Kind k, double testFrequency)
    : Thread ("Plugin-Anzeige"), playing (p), probe (createBuiltInPlugin (key)), kind (k), frequency (testFrequency)
{
    setComponentID ("measurement");
    setInterceptsMouseClicks (false, false);
    startThread (Priority::low);
    startTimerHz (20);
    timerCallback();
}

MeasuredDisplay::~MeasuredDisplay()
{
    stopTimer();
    stopThread (10000);
}

std::vector<float> MeasuredDisplay::getValues() const
{
    std::vector<float> values;

    for (const auto* parameter : playing.getParameters())
        values.push_back (parameter->getValue());

    values.push_back (0.0f); // so that a plugin without parameters is measured, too
    return values;
}

void MeasuredDisplay::timerCallback()
{
    if (busy.load())
        return;

    if (fresh)
    {
        fresh = false;
        curve = std::move (result);
        curveChanged();
        getProperties().set ("ready", true);
        repaint();
    }

    const auto values = getValues();

    if (probe == nullptr || values == measured)
        return;

    measured = values;
    const auto& parameters = probe->getParameters();

    for (int i = 0; i < parameters.size(); ++i)
        parameters[i]->setValueNotifyingHost (values[(size_t) i]);

    fresh = true;
    busy = true;
    notify();
}

void MeasuredDisplay::run()
{
    while (! threadShouldExit())
    {
        if (busy.load())
        {
            result = PluginMeasurement::measure (*probe, kind, frequency, [this] { return threadShouldExit(); });
            busy = false;
        }

        wait (100);
    }
}

//==============================================================================
FaceKnob::FaceKnob (juce::Component& parent, juce::RangedAudioParameter& parameter, const juce::String& name)
{
    label.setText (name, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setBorderSize ({});
    label.setInterceptsMouseClicks (false, false);
    parent.addAndMakeVisible (label);
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTitle (name);
    parent.addAndMakeVisible (slider);
    attachment = std::make_unique<juce::SliderParameterAttachment> (parameter, slider);
    slider.setDoubleClickReturnValue (true, parameter.convertFrom0to1 (parameter.getDefaultValue()));
}

void FaceKnob::setBounds (juce::Rectangle<int> area, int labelHeight, int valueHeight)
{
    label.setBounds (area.removeFromTop (labelHeight));
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, valueHeight);
    slider.setBounds (area);
}
