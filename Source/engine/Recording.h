#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <memory>
#include <vector>

/** What one track got out of a recording. */
struct RecordedTake
{
    juce::int64 trackID = 0;
    juce::File file;
    double fileStart = 0.0;         // on the timeline, latency already taken out
    double length = 0.0;
    juce::int64 lostFrames = 0;     // replaced by silence because the disk was too slow
    bool writeFailed = false;       // disk full or gone
};

/** Writes the inputs of all armed tracks to WAV files, one file per track. */
class Recording
{
public:
    struct Input
    {
        juce::int64 trackID = 0;
        int left = 0, right = -1; // right -1: mono
        juce::File file;
    };

    /** The files are created here. Check failed() before use. */
    Recording (const std::vector<Input>&, double sampleRate, int latencyFrames, juce::int64 firstStreamID);
    ~Recording();

    bool failed() const noexcept                    { return ! openedAll; }

    /** The disk takes no more, so going on would be in vain. Any thread. */
    bool isDiskFull() const noexcept                { return diskFull.load(); }

    /** Only streams from this one on belong to the recording. */
    juce::int64 getFirstStreamID() const noexcept   { return firstStreamID; }

    // Audio thread. position is the timeline frame being played in this block.
    void capture (const float* const* inputs, int numInputs, int offset, int numFrames, juce::int64 position) noexcept;

    // Disk thread. Returns true if something was written.
    bool drain();

    /** What there is so far, with a length of 0. Empty until the first sound has arrived. Any thread. */
    std::vector<RecordedTake> getRunning() const;

    // Once neither the audio nor the disk thread can reach this object any more.
    std::vector<RecordedTake> finish();

private:
    struct Take;

    const double rate;
    const int latency;
    const juce::int64 firstStreamID;
    bool openedAll = true;
    std::vector<std::unique_ptr<Take>> takes;
    std::atomic<bool> started { false }, diskFull { false };
    juce::int64 startFrame = 0, captured = 0;  // audio thread

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Recording)
};
