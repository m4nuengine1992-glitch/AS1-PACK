#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <vector>

/** Takes rumble and mains hum out of the microphones before anything else hears them: meter, monitoring and recording. */
class InputFilter final
{
public:
    /** Hertz, 0: off. mains is 50 or 60, its overtones go as well. Any thread. */
    void setLowCut (double hertz) noexcept      { lowCut = hertz; }
    void setHum (double mains) noexcept         { hum = mains; }
    double getLowCut() const noexcept           { return lowCut.load(); }
    double getHum() const noexcept              { return hum.load(); }

    /** While the audio is stopped. */
    void prepare (double sampleRate, int numChannels);

    /** Audio thread, once before each block. False: everything is off, the inputs can stay as they are. */
    bool update() noexcept;

    /** Audio thread. Channels it was not prepared for are only copied. */
    void process (int channel, const float* in, float* out, int numFrames) noexcept;

private:
    static constexpr int numOvertones = 8, fadeLength = 256;

    struct Filter
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    };

    struct Memory { double z1 = 0.0, z2 = 0.0; };

    struct Channel
    {
        std::array<Memory, 2 + numOvertones> memory;
        int faded = 0;                          // after a change, so it does not click
    };

    std::atomic<double> lowCut { 0.0 }, hum { 0.0 };
    double rate = 0.0, usedLowCut = 0.0, usedHum = 0.0;
    std::array<Filter, 2 + numOvertones> filters;
    int numFilters = 0;
    std::vector<Channel> channels;
};
