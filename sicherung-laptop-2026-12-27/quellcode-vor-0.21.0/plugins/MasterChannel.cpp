// The Master Channel as part of the DAW, see Vok4lz.cpp.

#include <JuceHeader.h>
#include "BuiltInPlugins.h"
#include "MasterData.h"

#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#define JucePlugin_Name "Master Channel"
#define JucePlugin_VersionString "1.0.0"

namespace master
{
namespace BinaryData = MasterData;

#include "master/Source/PluginProcessor.cpp"
#include "master/Source/PluginEditor.cpp"
#include "master/Source/PluginEditorFactory.cpp"
}

std::unique_ptr<juce::AudioProcessor> createMasterChannel()
{
    return std::unique_ptr<juce::AudioProcessor> (master::createPluginFilter());
}
