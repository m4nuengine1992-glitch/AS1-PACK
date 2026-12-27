// V0K4LZ as part of the DAW. Its source stays exactly as in the plugin project. The namespace keeps it
// apart from the Master Channel, which uses many of the same names.

#include <JuceHeader.h>
#include "BuiltInPlugins.h"
#include "Vok4lzData.h"

#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#define JucePlugin_Name "V0K4LZ"

namespace vok4lz
{
namespace BinaryData = Vok4lzData;

#include "vok4lz/Source/PluginProcessor.cpp"
#include "vok4lz/Source/PluginEditor.cpp"
#include "vok4lz/Source/PluginEditorFactory.cpp"
}

std::unique_ptr<juce::AudioProcessor> createVok4lz()
{
    return std::unique_ptr<juce::AudioProcessor> (vok4lz::createPluginFilter());
}
