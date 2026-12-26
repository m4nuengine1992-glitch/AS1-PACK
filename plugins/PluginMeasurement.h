#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/** Sends a test signal through a plugin and turns the answer into a curve. */
namespace PluginMeasurement
{
enum class Kind { none, response, waveform, dynamics, decay, note, pitch, spectrum };

struct Curve
{
    Kind kind = Kind::none;
    std::vector<float> in, out;         // response, dynamics, decay, spectrum: dB. waveform, note: samples. pitch: cents
    std::vector<float> harmonics;       // waveform: dB below the loudest, the fundamental first
};

constexpr double rate = 44100.0, decaySeconds = 4.0, noteSeconds = 2.5, pitchSeconds = 2.0;
constexpr float lowestFrequency = 20.0f, highestFrequency = 20000.0f, lowestLevel = -60.0f, wavePeak = 0.5f;

/** The plugin must not be playing. shouldStop is asked between blocks; the curve is empty if it said yes. */
Curve measure (juce::AudioProcessor&, Kind, double testFrequency, const std::function<bool()>& shouldStop);
}
