#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessorEditor* M4NUVOK4LZAudioProcessor::createEditor()
{
    return new M4NUVOK4LZAudioProcessorEditor(*this);
}
