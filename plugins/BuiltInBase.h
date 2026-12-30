#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/** What the effects on board have in common: stereo, no notes, all settings are parameters. */
class BuiltInBase : public juce::AudioProcessor
{
public:
    explicit BuiltInBase (const juce::String& pluginName)
        : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo())), name (pluginName) {}

    using ToText = std::function<juce::String (float)>;

    juce::AudioParameterFloat* add (const juce::String& id, const juce::String& label, float low, float high, float middle, float initially, ToText toText)
    {
        juce::NormalisableRange<float> range (low, high);

        if (low > 0.0f && high / low > 50.0f) // frequencies: every octave gets the same room
            range = { low, high,
                      [] (float a, float b, float x) { return a * std::pow (b / a, x); },
                      [] (float a, float b, float v) { return std::log (juce::jlimit (a, b, v) / a) / std::log (b / a); } };
        else
            range.setSkewForCentre (middle);

        auto* parameter = new juce::AudioParameterFloat (juce::ParameterID (id, 1), label, range, initially,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction ([toText] (float v, int) { return toText (v).replaceCharacter ('.', ','); })
                                                 .withValueFromStringFunction ([] (const juce::String& text) { return text.replaceCharacter (',', '.').getFloatValue() * (text.containsIgnoreCase ("k") ? 1000.0f : 1.0f); }));
        addParameter (parameter);
        all.push_back (parameter);
        return parameter;
    }

    bool isBusesLayoutSupported (const BusesLayout& layout) const override
    {
        return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    const juce::String getName() const override                     { return name; }
    void releaseResources() override                                {}
    bool hasEditor() const override                                 { return true; }
    bool acceptsMidi() const override                               { return false; }
    bool producesMidi() const override                              { return false; }
    double getTailLengthSeconds() const override                    { return 0.0; }
    int getNumPrograms() override                                   { return 1; }
    int getCurrentProgram() override                                { return 0; }
    void setCurrentProgram (int) override                           {}
    const juce::String getProgramName (int) override                { return {}; }
    void changeProgramName (int, const juce::String&) override      {}

    void getStateInformation (juce::MemoryBlock& block) override
    {
        juce::XmlElement xml ("REGLER");

        for (const auto* p : all)
            xml.setAttribute (p->paramID, p->get());

        for (const auto* p : getParameters())
            if (const auto* id = dynamic_cast<const juce::AudioProcessorParameterWithID*> (p))
                if (std::find (all.begin(), all.end(), p) == all.end())
                    xml.setAttribute (id->paramID, (double) p->getValue());

        copyXmlToBinary (xml, block);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (const auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName ("REGLER"))
        {
            for (auto* p : all)
                *p = (float) xml->getDoubleAttribute (p->paramID, p->get());

            for (auto* p : getParameters())
                if (const auto* id = dynamic_cast<const juce::AudioProcessorParameterWithID*> (p))
                    if (std::find (all.begin(), all.end(), p) == all.end() && xml->hasAttribute (id->paramID))
                        p->setValue ((float) xml->getDoubleAttribute (id->paramID, (double) p->getValue()));
        }
    }

private:
    const juce::String name;
    std::vector<juce::AudioParameterFloat*> all;
};
