#include "BinaryData.h"
#include "OneShotData.h"
#include "DrumpadEditor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new finsta_drumpad::DrumpadAudioProcessor();
}

