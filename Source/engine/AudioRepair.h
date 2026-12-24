#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

/** Repairs of a recording. They work on the whole file in memory and leave everything they do not mean exactly as it is. */
namespace AudioRepair
{
/** A rectangle in the spectrum. Seconds and Hz. */
struct Region
{
    double from = 0.0, to = 0.0, low = 0.0, high = 1.0e6;

    bool isEmpty() const noexcept       { return to <= from || high <= low; }
};

/** Single jumps of up to 3 ms: digital clicks, dropouts, a bad cable. Draws the wave through again. Returns how many there were. */
int removeClicks (juce::AudioBuffer<float>&, double sampleRate, juce::Range<double> seconds);

/** The short smacking of lips and tongue in the pauses. Returns how many there were. */
int removeSmacks (juce::AudioBuffer<float>&, double sampleRate, juce::Range<double> seconds);

/** Mains hum with its overtones, in the whole recording. Returns the frequencies it took out, none if there is no hum. */
std::vector<double> removeHum (juce::AudioBuffer<float>&, double sampleRate);

/** Makes a region louder or softer. */
void change (juce::AudioBuffer<float>&, double sampleRate, const Region&, float decibels);

/** Brings a region down to what is to be heard before and after it. For a cough, a bump or a squeak. */
void heal (juce::AudioBuffer<float>&, double sampleRate, const Region&);
}
