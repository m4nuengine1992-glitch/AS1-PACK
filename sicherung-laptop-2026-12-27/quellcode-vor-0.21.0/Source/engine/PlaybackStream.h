#pragma once

#include "Resampler.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <memory>

/** One uninterrupted run through an audio file, starting at a fixed position.

    The disk thread decodes and resamples ahead into a ring buffer, the audio thread
    only copies out of it. A seek never rewinds a stream: it builds a new one.
*/
class PlaybackStream
{
public:
    PlaybackStream (std::unique_ptr<juce::AudioFormatReader>, double outputRate,
                    double startSeconds, juce::int64 streamID);

    //==============================================================================
    // Disk thread

    /** Decodes a chunk. Returns false when there is nothing to do right now. */
    bool fillNextChunk();
    bool isPrimed() const noexcept;

    //==============================================================================
    // Audio thread: no locks, no allocation

    /** Adds up to numFrames to left/right with a linear gain ramp. Returns the frames delivered. */
    int addTo (float* left, float* right, int numFrames, float startGain, float endGain) noexcept;
    bool hasFinished() const noexcept;

    //==============================================================================
    // Any thread
    double getPositionSeconds() const noexcept      { return (double) playPosition.load (std::memory_order_relaxed) / rate; }
    double getRate() const noexcept                 { return rate; }
    juce::int64 getID() const noexcept              { return id; }
    juce::int64 getPosition() const noexcept        { return playPosition.load (std::memory_order_relaxed); }

private:
    static constexpr int chunkSize = 2048;

    void decode (juce::int64 outputStart, int numFrames);

    std::unique_ptr<juce::AudioFormatReader> reader;
    const double rate;
    const juce::int64 id;
    Resampler resampler;
    const juce::int64 length;       // in output frames
    juce::int64 writePosition;      // disk thread only
    std::atomic<juce::int64> playPosition;
    std::atomic<bool> fullyDecoded { false };

    juce::AbstractFifo fifo;
    juce::AudioBuffer<float> ring, chunk, source;

    static_assert (std::atomic<juce::int64>::is_always_lock_free, "The audio thread must not take locks");
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlaybackStream)
};
