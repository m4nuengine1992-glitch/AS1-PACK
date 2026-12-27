// The own FET compressor (project BUMMBLE-G, WP17) as part of the DAW. Its circuit stays as it came. Changed
// here: no input knob, output is the make-up, attack in microseconds, stronger starting values, a needle that shows the peaks.
// Projects store the key "fet", so the name can change without harming them.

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

#define JucePlugin_Name "Bummble-G"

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
