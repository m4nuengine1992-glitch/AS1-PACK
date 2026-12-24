#pragma once

#include "PlaybackStream.h"

#include <array>
#include <mutex>
#include <vector>

/** The DAW's playback core. It knows nothing about devices or windows.

    Three threads work together:
      - the message thread calls load(), play(), stop() and seek(),
      - the disk thread owns every stream, builds new ones and keeps them filled,
      - the audio thread calls process() and only ever swaps two atomic pointers.
*/
class PlaybackEngine  : private juce::Thread
{
public:
    PlaybackEngine();
    ~PlaybackEngine() override;

    //==============================================================================
    // Message thread
    juce::Result load (const juce::File&);
    void play();
    void stop();
    void seek (double seconds);
    void setGain (float newGain) noexcept           { gain = newGain; }

    bool isLoaded() const noexcept                  { return lengthSeconds.load() > 0.0; }
    bool isPlaying() const noexcept                 { return playing.load(); }
    double getPositionSeconds() const noexcept;
    double getLengthSeconds() const noexcept        { return lengthSeconds.load(); }
    float getGain() const noexcept                  { return gain.load(); }

    /** True once the most recent load() or seek() has reached the audio thread. */
    bool isReady() const noexcept                   { return adoptedID.load() == requestedID.load(); }

    /** Blocks in which the disk could not keep up. */
    int getUnderrunCount() const noexcept           { return underruns.load(); }

    /** Highest output level since the last call. */
    float readPeak (int channel) noexcept           { return peaks[(size_t) channel].exchange (0.0f); }

    juce::AudioFormatManager& getFormats() noexcept { return formats; }

    //==============================================================================
    // Called while the audio callback is stopped
    void prepare (double sampleRate);

    // Audio thread. Overwrites both channels.
    void process (float* left, float* right, int numFrames) noexcept;

private:
    static constexpr int fadeFrames = 256;

    struct Request
    {
        juce::File file;
        double rate = 0.0, seconds = 0.0;
        juce::int64 id = 0;
    };

    void run() override;
    void requestStream (double seconds, bool isNewFile);
    bool collectRetired();
    void adoptPending (bool ratesMatch) noexcept;
    static int render (PlaybackStream&, float& level, float target, float* left, float* right, int numFrames) noexcept;

    juce::AudioFormatManager formats;

    // Message thread
    juce::File currentFile;

    // Message thread <-> disk thread
    std::mutex requestLock;
    Request request;

    // Disk thread
    std::vector<std::unique_ptr<PlaybackStream>> streams;

    // Disk thread <-> audio thread. A stream in "pending" is primed. Whoever takes a pointer
    // out of "pending" owns the right to use it, "retired" hands it back for deletion.
    std::atomic<PlaybackStream*> pending { nullptr }, retired { nullptr };

    // Audio thread
    PlaybackStream* active = nullptr;
    PlaybackStream* outgoing = nullptr;     // fading out after a jump
    float activeLevel = 0.0f, outgoingLevel = 0.0f;

    std::atomic<bool> playing { false };
    std::atomic<double> sampleRate { 44100.0 }, lengthSeconds { 0.0 }, targetSeconds { 0.0 }, audioSeconds { 0.0 };
    std::atomic<juce::int64> requestedID { 0 }, adoptedID { 0 }, firstIDOfFile { 0 };
    std::atomic<float> gain { 1.0f };
    std::array<std::atomic<float>, 2> peaks {};
    std::atomic<int> underruns { 0 };

    static_assert (std::atomic<double>::is_always_lock_free, "The audio thread must not take locks");
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlaybackEngine)
};
