#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessorEditor* M4NUMasterChannelAudioProcessor::createEditor()
{
    return new M4NUMasterChannelAudioProcessorEditor(*this);
}
