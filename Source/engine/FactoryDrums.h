#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

enum class DrumStyle { hard, dirty, soft };

/** Draws one drum of the factory kits, stereo. The pad is in the order of Instrument::makeDrums. */
juce::AudioBuffer<float> makeFactoryDrum (DrumStyle, int pad, double rate);
