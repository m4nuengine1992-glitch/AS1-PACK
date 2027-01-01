#include "BinaryData.h"
#include "ReverbEditor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new finsta_reverb::ReverbAudioProcessor();
}

