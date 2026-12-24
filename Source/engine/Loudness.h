#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <vector>

/** How loud a song is after ITU-R BS.1770, and how high its peaks really get between the samples. Stereo, for a single thread. */
class Loudness
{
public:
    explicit Loudness (double sampleRate);

    void add (const juce::AudioBuffer<float>&, int numFrames);

    /** LUFS, over everything so far and without the quiet places. nothing: too short or silent. */
    double getIntegrated() const;

    /** A gain, 1.0 is full scale. */
    float getTruePeak() const noexcept      { return truePeak; }

    /** How many dB to turn a song so that streaming services leave it alone: up to -14 LUFS as far as its peaks allow, with the headroom
        they ask for. A loud one stays loud, only its peaks come down: 1 dB below full scale, 2 if it is louder than -14. */
    static double getStreamingGain (double integrated, double truePeakDecibels) noexcept;

    static constexpr double nothing = -100.0, streaming = -14.0;

private:
    struct Filter
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        std::array<double, 2> z1 {}, z2 {};

        double process (size_t channel, double x) noexcept
        {
            const double y = b0 * x + z1[channel];
            z1[channel] = b1 * x - a1 * y + z2[channel];
            z2[channel] = b2 * x - a2 * y;
            return y;
        }
    };

    static constexpr int taps = 24, phases = 4;

    Filter shelf, highPass;
    int stepLength, inStep = 0;                     // 100 ms
    double energy = 0.0;
    std::vector<double> steps;                      // the energy of each
    std::array<std::array<float, taps>, phases> interpolation;
    std::array<std::array<float, taps * 2>, 2> history {};
    int position = 0;
    float truePeak = 0.0f;
};
