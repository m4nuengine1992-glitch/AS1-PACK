// FINSTA AUDIOWORKS REVERB & DELAY + built-in plugin registry for AS1 PAC.

#include <JuceHeader.h>
#include "BuiltInPlugins.h"
#include "Vok4lzData.h"

#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

namespace finsta_reverb
{
namespace BinaryData = ::Vok4lzData;
}
#include "reverb/Source/ReverbEditor.h"

namespace finsta_delay
{
namespace BinaryData = ::Vok4lzData;
}
#include "delay/Source/DelayEditor.h"

namespace
{
juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }
}

const std::vector<BuiltInPlugin>& getBuiltInPlugins()
{
    static const auto list = []
    {
        std::vector<BuiltInPlugin> made {
            { "vok4lz", "V0K4LZ", "Vocal-Kette", false, createVok4lz, true },
            { "master", "Master Channel", "Mastering-Kette", false, createMasterChannel, true },
            { "eq", "EQ", utf8 ("parametrisch, 7 Bänder, mit Analyzer"), false, createEqualiser, false },
            { "as1eq", "Auto EQ", utf8 ("4 Bänder, Einstellung per Analyse"), false, createAs1Eq, true },
            { "smooth", "Smooth Comp", utf8 ("weicher Kompressor mit Sidechain-Eingang"), false, createSmoothComp, false },
            { "fet", "Bummble-G", utf8 ("FET-Kompressor"), false, createFetCompressor, true },
            { "compressor", "Kompressor", {}, false, createCompressor, false },
            { "limiter", "Limiter", utf8 ("True Peak, für den Master"), false, createLimiter, false },
            { "irig", "Preamp", utf8 ("USB-Mic Studio Preamp & Vocal Channel (Auto-Set, De-Noise, De-Pop, Comp, De-Ess)"), false, createIrigHd2Shine, true },
            { "hall", "REVERB", utf8 ("6 Raum-Modi, Shimmer, Freeze & Ducking"), false, [] { return std::make_unique<finsta_reverb::ReverbAudioProcessor>(); }, true },
            { "delay", "DELAY", utf8 ("5 Echo-Engines, Ping-Pong, Tape & Ducking"), false, [] { return std::make_unique<finsta_delay::DelayAudioProcessor>(); }, true },
            { "abyss", "ABYSS", utf8 ("Flaggschiff Dark-Synth Instrument"), true, createAbyss, true },
            { "drumpad", "DRUMPAD", utf8 ("16-Pad Studio Drum Machine & Sample-Instrument"), true, createDrumpad, true } };

        for (auto& plugin : made)
            plugin.isOurs = true;

        made.push_back ({ "demon", utf8 ("Pitch & Formant"), utf8 ("Tonhöhe und Formanten unabhängig regelbar"), false, createDemon });
        addAirwindows (made);
        addMda (made);

        // The menu offers only our own FINSTA plugins.
        for (auto& plugin : made)
            plugin.isListed = plugin.isListed && plugin.isOurs;

        return made;
    }();
    return list;
}

std::unique_ptr<juce::AudioProcessor> createBuiltInPlugin (const juce::String& key)
{
    for (const auto& plugin : getBuiltInPlugins())
        if (key == plugin.key)
            return plugin.create();

    return nullptr;
}
