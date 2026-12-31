#pragma once

#include "PluginHost.h"

#include <limits>

/** One channel of the mixer. It stays the same object while the song changes around it. */
struct ChannelStrip
{
    static constexpr int blockSize = PluginHost::blockSize;

    ChannelStrip();

    // Message thread -> audio thread
    std::atomic<float> gain { 1.0f }, pan { 0.0f };
    std::atomic<bool> audible { true };
    std::atomic<int> inputLeft { -1 }, inputRight { -1 };   // -1: not armed / mono
    std::atomic<bool> direct { true };                      // drum tracks: false while one of their pad channels is on solo
    std::atomic<bool> monitor { false };
    std::atomic<bool> connected { false };                  // the mixer picks up what is added

    // Audio thread -> message thread
    std::array<std::atomic<float>, 2> peaks {};             // after the fader
    std::atomic<float> inputPeak { 0.0f };
    std::atomic<float> shownVolume { 0.0f }, shownPan { 0.0f }; // where automation is right now, dB

    // Audio thread only. Streams, live notes and the microphone add to these, the mixer empties them.
    std::array<std::array<float, blockSize>, 2> input {};
    std::array<float, 2> directGain {};                     // where that of the last block ended
    juce::MidiBuffer midi;
    std::array<std::array<float, blockSize>, 2> tap {};     // the last block before the fader, if somebody listens

    /** offset is a place in the current block, start and end are stream positions. */
    void startNote (int pitch, float velocity, int offset, juce::int64 start, juce::int64 end) noexcept;

    /** Sends the note-offs that are due in this block. */
    void endNotes (int offset, int numFrames, juce::int64 position) noexcept;
    void releaseNotes() noexcept;

    /** Tells a plugin where a wheel is, unless it knows. Those the song has moved go back with releaseNotes(). */
    void setWheel (int wheel, float value, int offset, bool fromSong) noexcept;

    static void raise (std::atomic<float>& peak, float level) noexcept
    {
        if (level > peak.load (std::memory_order_relaxed))
            peak.store (level, std::memory_order_relaxed);
    }

    /** A gain that moves in a straight line. Thread-safe for audio thread use. */
    struct Ramp
    {
        std::atomic<float> value { 0.0f };
        std::atomic<float> target { 0.0f };
        std::atomic<float> step { 0.0f };
        std::atomic<int> framesLeft { -1 };        // -1: never set, so the first value counts at once

        void moveTo (float newTarget, int frames) noexcept;

        float next() noexcept
        {
            int frames = framesLeft.load(std::memory_order_relaxed);
            if (frames > 0)
            {
                frames--;
                framesLeft.store(frames, std::memory_order_release);

                float v = value.load(std::memory_order_relaxed);
                if (frames == 0)
                    value.store(target.load(std::memory_order_relaxed), std::memory_order_release);
                else
                    value.store(v + step.load(std::memory_order_relaxed), std::memory_order_release);
            }

            return value.load(std::memory_order_relaxed);
        }
    };

    std::array<Ramp, 2> ramps;

private:
    static constexpr juce::int64 silent = std::numeric_limits<juce::int64>::max();
    std::array<juce::int64, 128> noteEnds;
    std::array<int, numWheels> wheelPositions {};       // as sent
    std::array<bool, numWheels> movedBySong {};
};

/** Runs every channel through its plugins, fader and sends into groups, effect tracks and the master.

    The message thread builds a new graph for each change of the routing and swaps it in. Plugins with
    latency are evened out: whatever meets on a bus has been delayed by the same time.
*/
class Mixer
{
public:
    using Strips = std::vector<std::shared_ptr<ChannelStrip>>;

    Mixer();
    ~Mixer();

    //==============================================================================
    // Message thread

    /** One per track, in song order. Makes those that are missing. */
    Strips getStrips (const Song&);
    std::shared_ptr<ChannelStrip> findStrip (juce::int64 trackID) const;    // or null

    /** Faders, mute, solo and inputs. */
    void updateStrips (const Song&, bool monitoring);

    /** The microphone goes straight to the output, past all plugins and their latency. Fader, balance and mute still count. */
    void setMonitoringDirect (bool isDirect) noexcept       { monitorsDirectly = isDirect; }

    /** Builds a new graph and hands it to the audio thread. */
    void rebuild (const Song&, const PluginHost&, double rate);

    /** Call once the audio thread cannot be inside process() with the old graph any more. */
    void releaseOldGraph();

    /** Keeps what this track plays before its fader, for reading from its strip. Counts from the next rebuild on. 0: none. */
    void setTapped (juce::int64 trackID)        { tapped = trackID; }

    /** Frames a track is late at that point. */
    int getDeparture (juce::int64 trackID) const;

    /** Frames everything comes out late because of plugins. Any thread. */
    int getLatency() const noexcept             { return latency.load(); }

    //==============================================================================
    // Audio thread: no locks of our own, no allocation

    /** Adds what comes from a microphone to the armed channels. */
    void addInputs (const float* const* inputs, int numInputs, int inputOffset, int numFrames) noexcept;

    /** Works through one block of at most blockSize frames and overwrites left and right.
        toSongFrame (n) says which place in the song the sound belongs to that is n frames older than the start of the block. */
    template <typename ToSongFrame>
    void process (float* left, float* right, int numFrames, SongPlayHead& playHead, ToSongFrame&& toSongFrame) noexcept
    {
        if (auto* current = graph.load())
        {
            delayOwnSound (*current, numFrames);

            for (size_t i = 0; i < getNumNodes (*current); ++i)
                processNode (*current, i, toSongFrame (getArrival (*current, i)), toSongFrame (getDeparture (*current, i)), playHead, numFrames);
        }

        takeMaster (left, right, numFrames);
    }

    void releaseNotes() noexcept;

private:
    struct Graph;

    struct SendLevel
    {
        std::atomic<float> gain { 0.0f };
        std::atomic<bool> preFader { false };
        ChannelStrip::Ramp before, after;   // of the fader. One of them is on its way to 0. Audio thread
    };

    static size_t getNumNodes (const Graph&) noexcept;
    static int getArrival (const Graph&, size_t node) noexcept;
    static int getDeparture (const Graph&, size_t node) noexcept;
    void processNode (Graph&, size_t node, juce::int64 arrivalFrame, juce::int64 departureFrame, SongPlayHead&, int numFrames) noexcept;
    static void delayOwnSound (Graph&, int numFrames) noexcept;
    void takeMaster (float* left, float* right, int numFrames) noexcept;

    std::map<juce::int64, std::shared_ptr<ChannelStrip>> strips;
    std::map<std::pair<juce::int64, juce::int64>, std::shared_ptr<SendLevel>> sendLevels; // from track, to effect track
    std::unique_ptr<Graph> newest, old;
    std::atomic<Graph*> graph { nullptr };
    std::atomic<int> latency { 0 };
    juce::int64 tapped = 0;
    std::array<std::array<float, ChannelStrip::blockSize>, 2> output {}, direct {};
    std::atomic<bool> monitorsDirectly { false };
    bool hasDirect = false;                                 // audio thread

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Mixer)
};
