// FINSTA DRUMPAD 16-pad studio drum machine embedded directly inside AS1 PAC.
// Shares the exact same DSP engine, 8 kits, 42 factory sounds, custom sample embedding,
// MIDI Learn, and 4x4 MPC hardware UI as the standalone DRUMPAD VST3 project (plugins/drumpad/Source/).

#include <JuceHeader.h>
#include "BuiltInPlugins.h"
#include "Vok4lzData.h"
#include "OneShotData.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#define DRUMPAD_EMBEDDED_IN_DAW 1

namespace finsta_drumpad
{
namespace BinaryData = ::Vok4lzData;
}
#include "drumpad/Source/DrumpadEditor.h"

std::unique_ptr<juce::AudioProcessor> createDrumpad()
{
    return std::make_unique<finsta_drumpad::DrumpadAudioProcessor>();
}

