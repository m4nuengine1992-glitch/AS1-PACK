#pragma once

#include "InputHistory.h"
#include "Recording.h"
#include "SongStream.h"

#include <optional>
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
    explicit PlaybackEngine (PluginHost::Factory = {});
    ~PlaybackEngine() override;

    //==============================================================================
    // Message thread

    /** Takes over a changed song. While playing, the change blends in without a gap. */
    void setSong (const Song&);

    /** The running plugins, for their windows and settings. */
    PluginHost& getPlugins() noexcept               { return plugins; }

    /** Call regularly: evens out plugins whose latency has changed. */
    void updatePlugins();

    /** Tries the plugins again that could not be loaded. */
    void retryPlugins();

    /** Delay that plugins add to everything, evened out between the tracks. */
    double getPluginLatency() const noexcept        { return mixer.getLatency() / sampleRate.load(); }

    void play();
    void stop();
    void seek (double seconds);     // negative times are a count-in

    /** Plays only a range, once or around and around, with a run-up if wanted. The song itself does not know about it.
        Any other start, stop or jump ends it. */
    void playRange (double from, double to, bool around, double runUp = 0.0);
    bool isPlayingRange() const noexcept            { return playedRange.has_value() && isPlaying(); }

    void setMetronome (bool shouldClick) noexcept   { metronome = shouldClick; }
    void setMonitoring (bool shouldMonitor);
    void setMonitoringDirect (bool isDirect) noexcept       { mixer.setMonitoringDirect (isDirect); }    // past the plugins

    /** Plays from startSeconds and records the given inputs. The metronome always clicks before countInEnd.
        songWhileRecording is what is heard meanwhile. Ends with stopRecording(). */
    juce::Result startRecording (const Song& songWhileRecording, const std::vector<Recording::Input>&,
                                 double startSeconds, double countInEnd);
    std::vector<RecordedTake> stopRecording();

    /** The takes being recorded right now, see Recording::getRunning(). */
    std::vector<RecordedTake> getRunningTakes() const   { return currentRecording != nullptr ? currentRecording->getRunning() : std::vector<RecordedTake>(); }

    /** Plays from startSeconds with clicks before countInEnd and keeps the notes that are played live. */
    void startNoteRecording (double startSeconds, double countInEnd);

    /** A note played live or a wheel that was moved, at the place in the song where the player heard it. */
    struct PlayedNote
    {
        juce::int64 position = 0;   // frames, only ever goes up
        juce::int64 songFrame = 0;
        int pitch = 0;              // -1: a wheel was moved
        float velocity = 0.0f;      // 0: note off. Or where the wheel is
        int wheel = -1;
    };

    std::vector<PlayedNote> readPlayedNotes();

    /** The instrument track that live notes go to. 0: none. */
    void setLiveTrack (juce::int64 trackID);

    /** Live input from a controller or the screen. Any thread but the audio thread. */
    void handleMidi (const juce::MidiMessage&);

    /** Plays a sample on its own, past the mixer and next to the song. Null stops it. It has to be at the rate of the engine. */
    void playPreview (Sample, float volumeDb = 0.0f);
    bool isPreviewing() const noexcept              { return previewPlaying.load() != nullptr; }

    /** A finished song to compare the mix with. It has to be at the rate of the engine, null takes it away. */
    void setReference (Sample);
    void setReferenceStart (double seconds) noexcept    { referenceStart = seconds; }
    void setReferenceGain (float decibels) noexcept     { referenceGain = juce::Decibels::decibelsToGain (decibels); }

    /** While the song plays, the reference is heard in place of the mix, each time from its start. Not during a recording. */
    void listenToReference (bool shouldListen) noexcept { referenceWanted = shouldListen; }
    bool isReferenceWanted() const noexcept             { return referenceWanted.load(); }

    /** Where the reference is in its file, -1: not heard. */
    double getReferenceSeconds() const noexcept         { const auto at = referenceAt.load(); return at < 0 ? -1.0 : (double) at / sampleRate.load(); }

    /** What the mixer has put out since the last call while playing, without reference and clicks. Returns the number of frames. */
    int readMix (juce::AudioBuffer<float>&);

    /** Frees live sounds that are no longer needed. Call now and then. */
    void collectLiveSounds();

    /** True while the audio thread is waiting for an audio recording to end. */
    bool isRecording() const noexcept               { return recording.load() != nullptr; }
    bool isDiskFull() const noexcept                { return currentRecording != nullptr && currentRecording->isDiskFull(); }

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

    /** Highest level of each track between the last two calls of collectTrackPeaks(). */
    void collectTrackPeaks();
    float getTrackPeak (juce::int64 trackID, int channel) const noexcept;
    float readInputPeak (juce::int64 trackID) noexcept;

    /** Volume (dB) and pan as they are right now, with automation. */
    std::pair<float, float> getShownLevels (juce::int64 trackID) const noexcept;

    /** Extra correction on top of what the driver reports. Positive moves recordings earlier. */
    void setExtraLatency (double seconds) noexcept;

    /** What the driver reports for the way out and back in, in seconds. */
    double getDeviceLatency() const noexcept        { return latencyFrames / sampleRate.load(); }

    /** Keeps the last seconds of these inputs, whether the song plays or not. Empty: no longer.
        Call regularly, it does nothing as long as nothing has changed. A recording ends it. */
    void keepInputs (const std::vector<int>& channels);
    double getKeptInputSeconds() const noexcept     { return keptInputs != nullptr ? keptInputs->getSeconds() : 0.0; }

    /** Gives away what was kept and starts anew. Null if there is nothing. */
    std::unique_ptr<InputHistory> takeKeptInputs()  { return exchangeKeptInputs (keptInputs != nullptr ? keptInputs->makeEmpty() : nullptr); }
    std::unique_ptr<InputHistory> exchangeKeptInputs (std::unique_ptr<InputHistory>);

    //==============================================================================
    // Called while the audio callback is stopped
    /** What comes out of the speakers at this very moment, finer than the blocks. For tapping along. */
    double getHeardSeconds() const noexcept;

    void prepare (double sampleRate, int roundTripLatencyFrames = 0, int outputLatencyFrames = 0);

    // Audio thread. Overwrites both output channels. inputs[c][inputOffset] is the first frame of this block.
    void process (const float* const* inputs, int numInputs, int inputOffset,
                  float* left, float* right, int numFrames) noexcept;

private:
    static constexpr int fadeFrames = 256, maxLiveVoices = 48;

    struct Request
    {
        std::shared_ptr<const Song> song;
        SongStream::Strips strips;
        double rate = 0.0, seconds = 0.0;
        juce::int64 id = 0;
        bool isJump = true;
    };

    // Message thread
    void requestJump (double seconds, bool blockOlderStreams);
    void requestUpdate();
    void postRequest (double seconds, bool isJump, bool blockOlderStreams);
    void rebuildMixer();
    void dropRange() noexcept;      // a jump has to follow
    void forgetRange();

    void updateLiveSound();

    struct LiveSound
    {
        juce::int64 trackID = 0;
        Instrument source;
        double bpm = 0.0;
        std::shared_ptr<const PlayableInstrument> instrument;
        std::shared_ptr<ChannelStrip> strip;
        std::array<std::shared_ptr<ChannelStrip>, Instrument::numPads> padStrips; // drums: null if a pad has no channel of its own
        std::atomic<int> voices { 0 };      // still sounding. Written by the audio thread
    };

    struct Preview
    {
        Sample sample;
        float gain = 1.0f;
        int position = 0;                   // audio thread, like the level
        float level = 1.0f;
    };

    struct LiveEvent
    {
        double time = 0.0;                  // milliseconds, juce::Time::getMillisecondCounterHiRes()
        int pitch = 0;                      // -1: everything off, or no note
        float velocity = 0.0f;              // or where the wheel is
        int wheel = -1;
        std::array<juce::uint8, 3> other {}; // for a plugin, as it came in. Only without a wheel
        int otherSize = 0;
    };

    struct LiveVoice
    {
        Voice voice;
        LiveSound* sound = nullptr;
        ChannelStrip* strip = nullptr;  // belongs to the sound
    };

    // Disk thread
    void run() override;
    bool collectRetired();
    void drop (SongStream*);

    // Audio thread
    void retire (SongStream*) noexcept;
    bool allRetiredCollected() const noexcept;
    void adoptPending (int numFrames) noexcept;
    void processBlock (const float* const* inputs, int numInputs, int inputOffset, float* left, float* right, int numFrames) noexcept;
    bool render (SongStream&, float& level, float target, int numFrames) noexcept;
    void playLiveNotes (bool captureNotes, int numFrames) noexcept;
    void addPreview (float* left, float* right, int numFrames) noexcept;
    void keepMix (const float* left, const float* right, int numFrames) noexcept;
    void blendReference (bool shouldPlay, float* left, float* right, int numFrames) noexcept;
    void addClicks (juce::int64 position, float* left, float* right, int numFrames) noexcept;
    bool activeRateMatches() const noexcept;
    int getFramesToRangeEnd() const noexcept;

    // Message thread
    Song song;
    PluginHost plugins;
    Mixer mixer;                        // its audio side belongs to the audio thread
    std::map<juce::int64, std::array<float, 2>> trackPeaks;
    std::unique_ptr<Recording> currentRecording;
    bool lastRequestWasJump = true, monitoring = false;
    struct Range { double from, to; bool around; };
    std::optional<Range> playedRange;
    int latencyFrames = 0;
    double extraLatency = 0.0;
    std::unique_ptr<InputHistory> keptInputs;

    // Message thread <-> disk thread
    std::mutex requestLock;
    Request request;
    std::mutex recordingLock;
    Recording* recordingToDrain = nullptr;

    // Disk thread
    SourceCache sources;
    ParallelLoop decoders { juce::jlimit (0, 3, juce::SystemStats::getNumCpus() - 2) };
    std::vector<std::unique_ptr<SongStream>> streams;

    // Disk thread <-> audio thread. A stream in "pending" is primed. Whoever takes a pointer
    // out of "pending" owns the right to use it, "retired" hands it back for deletion.
    std::atomic<SongStream*> pending { nullptr };
    std::array<std::atomic<SongStream*>, 4> retired {};

    // Message thread <-> audio thread. The message thread clears "recording", then waits
    // until "audioBusy" is false. After that the audio thread cannot see it any more.
    // The same goes for "live" and "history".
    std::atomic<Recording*> recording { nullptr };
    std::atomic<InputHistory*> history { nullptr };
    std::atomic<int> roundTrip { 0 };             // of the device with the extra correction, frames
    std::atomic<LiveSound*> live { nullptr };
    std::atomic<bool> audioBusy { false };

    // Message thread
    juce::int64 liveTrack = 0;
    std::vector<std::unique_ptr<LiveSound>> liveSounds;
    std::vector<std::unique_ptr<Preview>> previews;
    std::atomic<Preview*> previewWanted { nullptr };    // written by the message thread
    std::atomic<Preview*> previewPlaying { nullptr };   // written by the audio thread

    std::vector<std::unique_ptr<Sample>> references;
    std::atomic<const Sample*> reference { nullptr };
    std::atomic<bool> referenceWanted { false };
    std::atomic<double> referenceStart { 0.0 };
    std::atomic<float> referenceGain { 1.0f };
    std::atomic<juce::int64> referenceAt { -1 };        // written by the audio thread
    const Sample* referencePlaying = nullptr;           // the rest: audio thread
    int referencePosition = 0;
    float referenceLevel = 0.0f;

    // Audio thread -> message thread
    juce::AbstractFifo mixFifo { 1 << 17 };
    std::array<std::vector<float>, 2> mixFrames;

    // Any thread -> audio thread, senders take the lock
    std::mutex liveLock;
    juce::AbstractFifo liveFifo { 1024 };
    std::array<LiveEvent, 1024> liveEvents;
    bool pedalDown = false;
    std::array<bool, 128> heldByPedal {};

    // Audio thread -> message thread
    juce::AbstractFifo playedFifo { 4096 };
    std::array<PlayedNote, 4096> playedNotes;
    std::atomic<bool> capturingNotes { false }, runPastEnd { false };
    std::atomic<int> outputLatency { 0 };
    std::atomic<double> heardOffset { 0.0 };                 // to the clock, in seconds

    // Audio thread
    SongStream* active = nullptr;
    SongStream* incoming = nullptr;     // taken over, waiting for its turn
    SongStream* outgoing = nullptr;     // fading out
    float activeLevel = 0.0f, outgoingLevel = 0.0f;
    bool wasPlaying = false;
    std::array<LiveVoice, maxLiveVoices> liveVoices;
    std::array<float, numWheels> liveWheels {};
    std::vector<float> click, accent;   // only written in prepare()

    std::atomic<bool> playing { false }, stoppedAtEnd { false }, metronome { false };
    std::atomic<double> sampleRate { 44100.0 }, targetSeconds { 0.0 }, countInEnd { -1.0e9 };
    static constexpr juce::int64 noRangeEnd = std::numeric_limits<juce::int64>::max();
    std::atomic<juce::int64> rangeEnd { noRangeEnd }, rangeID { 0 };     // the frame in the song to stop at, and the first stream it counts for
    std::atomic<juce::int64> audioFrame { 0 }, audioPosition { 0 }; // place in the song, and position of the active stream
    std::atomic<juce::int64> requestedID { 0 }, adoptedID { 0 }, firstPlayableID { 0 };
    std::array<std::atomic<float>, 2> peaks {};
    std::atomic<int> underruns { 0 };

    static_assert (std::atomic<double>::is_always_lock_free && std::atomic<juce::int64>::is_always_lock_free,
                   "The audio thread must not take locks");
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlaybackEngine)
};
