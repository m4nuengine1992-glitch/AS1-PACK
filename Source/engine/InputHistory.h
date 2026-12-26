#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

/** The last seconds of some inputs, and where in the song they were sung. The audio thread writes.
    Everything else may only be called once it cannot reach this object any more. */
class InputHistory final
{
public:
    static constexpr double seconds = 30.0;

    InputHistory (std::vector<int> inputChannels, double sampleRate);

    /** True if it has these channels at this rate. */
    bool covers (const std::vector<int>& inputChannels, double sampleRate) const;
    double getRate() const noexcept             { return rate; }

    /** Another one for the same inputs. */
    std::unique_ptr<InputHistory> makeEmpty() const     { return std::make_unique<InputHistory> (channels, rate); }

    /** Any thread. */
    double getSeconds() const noexcept          { return (double) juce::jmin (total.load(), (juce::int64) size) / rate; }

    /** Audio thread. songFrame: what the singer heard along with it, without meaning if nothing played. */
    void add (const float* const* inputs, int numInputs, int offset, int numFrames, bool plays, juce::int64 songFrame) noexcept;

    /** A stretch sung without a jump in the song. */
    struct Run
    {
        juce::int64 start = 0, length = 0;      // frames in the file made by write()
        juce::int64 songFrame = 0;              // where it begins in the song
        bool plays = false;
    };

    std::vector<Run> getRuns() const;

    /** Everything there is, as a WAV file. right -1: mono. */
    bool write (const juce::File&, int left, int right) const;

private:
    struct Mark { juce::int64 frame = 0, songFrame = 0; bool plays = false; };

    int find (int inputChannel) const;
    juce::int64 getOldest() const noexcept      { return juce::jmax ((juce::int64) 0, total.load() - size); }

    const std::vector<int> channels;
    const double rate;
    const int size;
    juce::AudioBuffer<float> ring;
    std::array<Mark, 1024> marks;               // where a run begins, also a ring
    juce::int64 numMarks = 0;
    std::atomic<juce::int64> total { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InputHistory)
};
