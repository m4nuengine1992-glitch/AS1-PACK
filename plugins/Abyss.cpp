// ABYSS flagship dark synthesizer embedded directly inside AS1 PAC.
// Shares the exact same DSP engine, 24 presets, Dark Arpeggiator, FX rack, and obsidian hardware UI
// as the standalone ABYSS VST3 project (ABYSS/Source/).

#include <JuceHeader.h>
#include "BuiltInPlugins.h"
#include "AbyssAssets.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <vector>

#ifndef JucePlugin_Name
 #define JucePlugin_Name "ABYSS"
#endif

#define ABYSS_EMBEDDED_IN_DAW 1

namespace abyss_embedded
{
#include "abyss/Source/PluginProcessor.cpp"
#include "abyss/Source/PluginEditor.cpp"
}

std::unique_ptr<juce::AudioProcessor> createAbyss()
{
    return std::unique_ptr<juce::AudioProcessor> (abyss_embedded::createPluginFilter());
}
