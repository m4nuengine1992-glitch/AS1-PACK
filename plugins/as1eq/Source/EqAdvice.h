#pragma once

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <vector>

/** Listens to a signal and suggests four bands for it. No parameters and no window in here, so it can be tested alone. */
namespace EqAdvice
{
constexpr int numBands = 4, numPoints = 53;     // six points per octave from 40 Hz to 16 kHz
using Levels = std::array<float, numPoints>;    // dB in a third of an octave around each point

enum Profile { neutral, vocal, mix };

inline float getFrequency (int point)   { return 40.0f * std::pow (2.0f, (float) point / 6.0f); }

/** Where a profile wants to be, in dB. Only the shape matters. Not for neutral, which compares a signal with itself. */
float getTarget (Profile, float frequency);

struct Band { int type = 0; float frequency = 1000.0f, gain = 0.0f, q = 1.0f; }; // types as in EqResponse

struct Suggestion
{
    std::array<Band, numBands> bands;
    Levels wish {};                     // the correction the bands were fitted to
};

Suggestion suggest (const Levels&, Profile);

/** The average spectrum of both channels, silence left out. */
class Listener
{
public:
    explicit Listener (double sampleRate, double seconds = 8.0);

    void add (const float* left, const float* right, int count);
    float getProgress() const           { return juce::jmin (1.0f, (float) numHeard / (float) numWanted); }
    bool isHearing() const              { return hearing; }
    Levels getLevels() const;

private:
    void analyse();

    const double rate;
    const int order, size, numWanted;
    juce::dsp::FFT fft;
    std::vector<juce::dsp::Complex<float>> recent, work, bins;
    std::vector<float> window;
    std::vector<double> power;
    int filled = 0, numHeard = 0;
    bool hearing = false;
};
}
