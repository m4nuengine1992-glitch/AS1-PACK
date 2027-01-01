#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/** Plugins that are part of the program. Projects store them as "m4nu:" plus the key. */
struct BuiltInPlugin
{
    juce::String key, name;
    juce::String description;       // a few words for the menu
    bool isInstrument = false;
    std::function<std::unique_ptr<juce::AudioProcessor>()> create;
    bool isListed = true;           // false: not in the menu, only for projects that already use it
    bool isOurs = false;            // made for AS1 PAC, not taken over from others. The menu shows the name of the program before it
};

const std::vector<BuiltInPlugin>& getBuiltInPlugins();

/** Null if the key is unknown. */
std::unique_ptr<juce::AudioProcessor> createBuiltInPlugin (const juce::String& key);

std::unique_ptr<juce::AudioProcessor> createVok4lz();
std::unique_ptr<juce::AudioProcessor> createMasterChannel();
std::unique_ptr<juce::AudioProcessor> createDemon();
std::unique_ptr<juce::AudioProcessor> createCompressor();
std::unique_ptr<juce::AudioProcessor> createSmoothComp();
std::unique_ptr<juce::AudioProcessor> createFetCompressor();
std::unique_ptr<juce::AudioProcessor> createEqualiser();
std::unique_ptr<juce::AudioProcessor> createAs1Eq();
std::unique_ptr<juce::AudioProcessor> createLimiter();
std::unique_ptr<juce::AudioProcessor> createIrigHd2Shine();
std::unique_ptr<juce::AudioProcessor> createAbyss();
std::unique_ptr<juce::AudioProcessor> createDrumpad();

// Free plugins of others that are built in, with their licences next to the source.
void addAirwindows (std::vector<BuiltInPlugin>&);
void addMda (std::vector<BuiltInPlugin>&);
