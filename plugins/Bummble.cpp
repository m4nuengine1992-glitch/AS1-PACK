// The own FET compressor (project BUMMBLE-G, WP17) as part of the DAW. Its source stays as it came, but for the name
// on the panel. Projects store the key "fet", so the name can change without harming them.

#include <JuceHeader.h>
#include "BuiltInPlugins.h"
#include "BummbleData.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <memory>
#include <vector>

#define JucePlugin_Name "Zepp 76"

namespace fetcomp
{
namespace BinaryData = BummbleData;

#include "bummble/Source/FETCircuitModel.cpp"
#include "bummble/Source/PluginProcessor.cpp"
#include "bummble/Source/PluginEditor.cpp"
}

std::unique_ptr<juce::AudioProcessor> createFetCompressor()
{
    return std::unique_ptr<juce::AudioProcessor> (fetcomp::createPluginFilter());
}
