#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/** Plugins that are part of the program. Projects store them as "m4nu:" plus the key. */
struct BuiltInPlugin
{
    juce::String key, name;
    juce::String description;       // a few words for the menu
    juce::String group;             // submenu, empty: at the top
    bool isInstrument = false;
    std::function<std::unique_ptr<juce::AudioProcessor>()> create;
};

const std::vector<BuiltInPlugin>& getBuiltInPlugins();

/** Null if the key is unknown. */
std::unique_ptr<juce::AudioProcessor> createBuiltInPlugin (const juce::String& key);

std::unique_ptr<juce::AudioProcessor> createVok4lz();
std::unique_ptr<juce::AudioProcessor> createMasterChannel();
std::unique_ptr<juce::AudioProcessor> createDemon();
std::unique_ptr<juce::AudioProcessor> createCompressor();
std::unique_ptr<juce::AudioProcessor> createEqualiser();
std::unique_ptr<juce::AudioProcessor> createLimiter();

// Free plugins of others that are built in, with their licences next to the source.
void addAirwindows (std::vector<BuiltInPlugin>&);
void addMda (std::vector<BuiltInPlugin>&);
