#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/** Effects that are part of the program. Projects store them as "m4nu:" plus the key. */
struct BuiltInPlugin
{
    const char* key;
    const char* name;
    const char* description;
    std::unique_ptr<juce::AudioProcessor> (*create)();
};

const std::vector<BuiltInPlugin>& getBuiltInPlugins();

/** Null if the key is unknown. */
std::unique_ptr<juce::AudioProcessor> createBuiltInPlugin (const juce::String& key);

std::unique_ptr<juce::AudioProcessor> createVok4lz();
std::unique_ptr<juce::AudioProcessor> createMasterChannel();
std::unique_ptr<juce::AudioProcessor> createReverb();
std::unique_ptr<juce::AudioProcessor> createDelay();
