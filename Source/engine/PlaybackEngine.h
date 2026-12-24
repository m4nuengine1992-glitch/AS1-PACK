#pragma once

#include "Recording.h"
#include "SongStream.h"

#include <mutex>

/** The DAW's core: plays a song and records on top of it. It knows nothing about devices or windows.

    Three threads work together:
      - the message thread calls everything in the first section,
      - the disk thread owns every stream, builds new ones, keeps them filled and writes recordings,
      - the audio thread calls process() and only ever swaps atomic pointers.
*/
class PlaybackEngine  : private juce::Thread
{
public:
    PlaybackEngine();
    ~PlaybackEngine() override;

    //==============================================================================
    // Message thread

    /** Takes over a changed song. While playing, the change blends in without a gap. */
    void setSong (const Song&);

    void play();
    void stop();
    void seek (double seconds);     // negative times are a count-in

    void setMetronome (bool shouldClick) noexcept   { metronome = shouldClick; }
    void setMonitoring (bool shouldMonitor);

    /** Plays from startSeconds and records the given inputs. The metronome always clicks before countInEnd.
        songWhileRecording is what is heard meanwhile. Ends with stopRecording(). */
    juce::Result startRecording (const Song& songWhileRecording, const std::vector<Recording::Input>&,
                                 double startSeconds, double countInEnd);
    std::vector<RecordedTake> stopRecording();
    bool isRecording() const noexcept               { return recording.load() != nullptr; }

    bool isPlaying() const noexcept                 { return playing.load(); }
    double getPositionSeconds() const noexcept;
    double getLengthSeconds() const noexcept        { return song.getLength(); }
    double getSampleRate() const noexcept           { return sampleRate.load(); }

    /** True once the most recent change or seek has reached the audio thread. */
    bool isReady() const noexcept                   { return adoptedID.load() == requestedID.load(); }

    /** Blocks in which the disk could not keep up. */
    int getUnderrunCount() const noexcept           { return underruns.load(); }

    /** Highest output level since the last call. */
    float readPeak (int channel) noexcept           { return peaks[(size_t) channel].exchange (0.0f); }
    float readTrackPeak (juce::int64 trackID, int channel) noexcept;
    float readInputPeak (juce::int64 trackID) noexcept;

    /** Extra correction on top of what the driver reports. Positive moves recordings earlier. */
    void setExtraLatency (double seconds) noexcept  { extraLatency = seconds; }

    /** Writes the mixer settings of a song into its channel strips. */
    static void updateStrips (const Song&, const SongStream::Strips&, bool monitoring);

    //==============================================================================
    // Called while the audio callback is stopped
    void prepare (double sampleRate, int roundTripLatencyFrames = 0);

    // Audio thread. Overwrites both output channels. inputs[c][inputOffset] is the first frame of this block.
    void process (const float* const* inputs, int numInputs, int inputOffset,
                  float* left, float* right, int numFrames) noexcept;

private:
    static constexpr int fadeFrames = 256;

    struct Request
    {
        Song song;
        SongStream::Strips strips;
        double rate = 0.0, seconds = 0.0;
        juce::int64 id = 0;
        bool isJump = true;
    };

    // Message thread
    void requestJump (double seconds, bool blockOlderStreams);
    void requestUpdate();
    void postRequest (double seconds, bool isJump, bool blockOlderStreams);
    SongStream::Strips getStripsFor (const Song&);

    // Disk thread
    void run() override;
    bool collectRetired();
    void drop (SongStream*);

    // Audio thread
    void retire (SongStream*) noexcept;
    bool allRetiredCollected() const noexcept;
    void adoptPending (int numFrames) noexcept;
    bool render (SongStream&, float& level, float target, float* left, float* right, int numFrames) noexcept;
    void addClicks (juce::int64 position, float* left, float* right, int numFrames) noexcept;
    void handleInputs (const float* const* inputs, int numInputs, int offset, float* left, float* right, int numFrames) noexcept;
    bool activeRateMatches() const noexcept;

    // Message thread
    Song song;
    std::map<juce::int64, std::shared_ptr<ChannelStrip>> stripsByTrack;
    std::unique_ptr<Recording> currentRecording;
    bool lastRequestWasJump = true, monitoring = false;
    int latencyFrames = 0;
    double extraLatency = 0.0;

    // Message thread <-> disk thread
    std::mutex requestLock;
    Request request;
    std::mutex recordingLock;
    Recording* recordingToDrain = nullptr;

    // Disk thread
    SourceCache sources;
    std::vector<std::unique_ptr<SongStream>> streams;

    // Disk thread <-> audio thread. A stream in "pending" is primed. Whoever takes a pointer
    // out of "pending" owns the right to use it, "retired" hands it back for deletion.
    std::atomic<SongStream*> pending { nullptr };
    std::array<std::atomic<SongStream*>, 4> retired {};

    // Message thread <-> audio thread. The message thread clears "recording", then waits
    // until "recordingInUse" is false. After that the audio thread cannot see it any more.
    std::atomic<Recording*> recording { nullptr };
    std::atomic<bool> recordingInUse { false };

    // Audio thread
    SongStream* active = nullptr;
    SongStream* incoming = nullptr;     // taken over, waiting for its turn
    SongStream* outgoing = nullptr;     // fading out
    float activeLevel = 0.0f, outgoingLevel = 0.0f;
    float masterGain = 1.0f;
    std::vector<float> click, accent;   // only written in prepare()

    std::atomic<bool> playing { false }, metronome { false };
    std::atomic<double> sampleRate { 44100.0 }, targetSeconds { 0.0 }, countInEnd { -1.0e9 }, bpm { 120.0 };
    std::atomic<int> beatsPerBar { 4 };
    std::atomic<juce::int64> audioFrame { 0 };
    std::atomic<juce::int64> requestedID { 0 }, adoptedID { 0 }, firstPlayableID { 0 };
    std::atomic<float> gain { 1.0f };
    std::array<std::atomic<float>, 2> peaks {};
    std::atomic<int> underruns { 0 };

    static_assert (std::atomic<double>::is_always_lock_free && std::atomic<juce::int64>::is_always_lock_free,
                   "The audio thread must not take locks");
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlaybackEngine)
};
