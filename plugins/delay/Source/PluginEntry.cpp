#include "BinaryData.h"
#include "DelayEditor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new finsta_delay::DelayAudioProcessor();
}

