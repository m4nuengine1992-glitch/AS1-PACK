// The own four-band equaliser (project AS1-EQ) as part of the DAW, see Vok4lz.cpp.
// Its fonts are the same as those of the Master Channel, so they are not included twice.

#include <JuceHeader.h>
#include "BuiltInPlugins.h"
#include "MasterData.h"
#include "as1eq/Source/EqAdvice.h"

#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace as1eq
{
namespace BinaryData = MasterData;

#include "as1eq/Source/PluginProcessor.cpp"
}

std::unique_ptr<juce::AudioProcessor> createAs1Eq()
{
    return std::unique_ptr<juce::AudioProcessor> (as1eq::createPluginFilter());
}
