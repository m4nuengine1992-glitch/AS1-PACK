#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/** The window of the plugins on board: a display that measures what the settings do, and rotary knobs below it.
    readReduction adds a gain reduction meter (dB, the most since the last call). */
juce::AudioProcessorEditor* makePluginFace (juce::AudioProcessor&, const juce::String& key, std::function<float()> readReduction = {});

// Those with a face of their own
juce::AudioProcessorEditor* makeAmpFace (juce::AudioProcessor&, const juce::String& key);
juce::AudioProcessorEditor* makeGalaxyFace (juce::AudioProcessor&, const juce::String& key);
juce::AudioProcessorEditor* makeSamplerFace (juce::AudioProcessor&, const juce::String& key);
juce::AudioProcessorEditor* makeCompressorFace (juce::AudioProcessor&, const juce::String& key, std::function<float()> readReduction);
