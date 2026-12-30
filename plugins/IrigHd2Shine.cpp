// iRig HD2 Shine (FINSTA AUDIOWORKS) built-in vocal/mic preamp integration.

#include <JuceHeader.h>
#include "BuiltInPlugins.h"
#include "IrigData.h"

#include <array>
#include <atomic>
#include <cmath>
#include <vector>

#ifndef JucePlugin_Name
 #define JucePlugin_Name "iRig HD2 Shine"
#endif

namespace irighd2shine
{
namespace BinaryData = IrigData;

#include "irighd2shine/Source/PluginProcessor.cpp"
#include "irighd2shine/Source/PluginEditor.cpp"
}

std::unique_ptr<juce::AudioProcessor> createIrigHd2Shine()
{
    return std::unique_ptr<juce::AudioProcessor> (irighd2shine::createPluginFilter());
}

