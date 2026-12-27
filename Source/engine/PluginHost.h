#pragma once

#include "Song.h"

#include <juce_audio_processors_headless/juce_audio_processors_headless.h>
#include <atomic>
#include <limits>
#include <map>
#include <memory>

/** Delays a stereo signal. The audio thread uses it, the message thread makes it. */
class DelayLine
{
public:
    explicit DelayLine (int longestDelay);

    bool canHold (int delay) const noexcept     { return delay + maxBlock <= ring.getNumSamples(); }

    /** In and out may be the same. */
    void process (const float* const* in, float* const* out, int numFrames, int delay) noexcept;

    static constexpr int maxBlock = 256;

private:
    juce::AudioBuffer<float> ring;
    int writeIndex = 0;
};

/** Tells plugins tempo and place in the song. */
struct SongPlayHead final : public juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override   { return info; }

    /** Everything that depends on the place, for a moment in the song. */
    void moveTo (juce::int64 frame, double seconds) noexcept
    {
        info.setTimeInSamples (frame);
        info.setTimeInSeconds (seconds);

        if (beats == nullptr)
            return;

        const double beat = beats->toBeats (seconds);
        const auto bar = beats->getBar (beat);
        info.setBpm (beats->getTempoAt (beat));
        info.setTimeSignature (TimeSignature { bar.length, 4 });
        info.setPpqPosition (beat);
        info.setPpqPositionOfLastBarStart (bar.start);
    }

    PositionInfo info;
    const BeatMap* beats = nullptr;     // only valid while processing
};

/** Calls into plugins. One that crashes there does not take the program with it.
    On Windows this relies on /EHa, which lets a crash arrive as an exception. */
struct PluginGuard
{
    /** Returns false if the call crashed. Any thread, no allocation as long as all goes well. */
    template <typename Function>
    static bool run (Function&& function) noexcept
    {
        try
        {
            function();
            return true;
        }
        catch (...)
        {
            return false;
        }
    }
};

/** Owns the running plugins of a song. Message thread, except where noted. */
class PluginHost
{
public:
    static constexpr int blockSize = DelayLine::maxBlock;

    /** Makes a plugin that is not prepared yet, or explains why it cannot. */
    using Factory = std::function<std::unique_ptr<juce::AudioProcessor> (const Insert&, double rate, int blockSize, juce::String& error)>;

    class Slot  : private juce::AudioProcessorListener
    {
    public:
        Slot (const Insert&, std::unique_ptr<juce::AudioProcessor>, const juce::String& error);
        ~Slot() override;

        /** Null if the plugin could not be loaded or has crashed. */
        juce::AudioProcessor* getProcessor() const noexcept     { return hasCrashed() ? nullptr : processor.get(); }
        juce::String getError() const;

        /** It is not called any more, the sound goes past it. Any thread. */
        bool hasCrashed() const noexcept                        { return crashed.load (std::memory_order_acquire); }

        /** Calls something in the plugin that may go wrong. Returns false if it crashed or had done so before. */
        template <typename Function>
        bool run (Function&& function) noexcept
        {
            if (getProcessor() == nullptr)
                return false;

            if (PluginGuard::run (function))
                return true;

            crashed.store (true, std::memory_order_release);
            return false;
        }

        /** Its settings. False if there are none to be had, then state stays as it was. */
        bool getState (juce::MemoryBlock& state);
        juce::int64 getID() const noexcept                      { return id; }
        int getLatency() const noexcept                         { return latency; }

        /** True if it can listen to another track. */
        bool acceptsSidechain() const noexcept                  { return getProcessor() != nullptr && processor->getBusCount (true) > 1; }

        /** Null if there is none of that key. */
        juce::AudioProcessorParameter* findParameter (const juce::String& key) const;
        static juce::String getKey (const juce::AudioProcessorParameter&);

        std::atomic<bool> bypass { false };

        /** True while there is nothing for it to do and it is left out. Any thread. */
        bool isResting() const noexcept                         { return resting.load (std::memory_order_relaxed); }

        /** Audio thread. dry is needed if the plugin has latency, side is stereo or null. Never returns anything but numbers. */
        void process (float* left, float* right, int numFrames, juce::MidiBuffer&, DelayLine* dry, int dryDelay, const float* const* side = nullptr) noexcept;

    private:
        friend class PluginHost;

        void setUp (const Insert&);
        void prepare (double rate, bool offline);
        void prepareUnguarded (double rate, bool offline);
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override;
        void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override;
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override;

        /** Leaves out a plugin that has had silence at its inputs and output for long enough. */
        bool canSkip (const float* left, const float* right, const float* const* side, int numFrames) noexcept;

        const juce::int64 id;
        const bool listens;     // its second input is open
        const bool mayRest;     // known to do nothing but answer to its input
        const juce::String error;
        std::unique_ptr<juce::AudioProcessor> processor;
        juce::AudioBuffer<float> work;
        std::array<std::array<float, blockSize>, 2> dryCopy {};
        float wet = 1.0f;       // audio thread
        int latency = 0;        // as last told to the mixer
        juce::int64 restAfter = std::numeric_limits<juce::int64>::max(), silentFrames = 0;     // the second one: audio thread
        std::atomic<bool> resting { false };
        std::atomic<juce::int64> busyTicks { 0 };   // spent in the plugin, only ever goes up. Written by the audio thread
        juce::int64 lastBusyTicks = 0;              // message thread
        bool prepared = false;
        std::atomic<bool> latencyChanged { false }, touched { false };
        std::atomic<int> lastParameter { -1 };
        std::atomic<bool> crashed { false };
        bool crashTold = false;                 // message thread, like the next one
        juce::MemoryBlock lastState;            // from the last time somebody asked
    };

    explicit PluginHost (Factory = {});
    ~PluginHost();

    void setFactory (Factory f)     { factory = std::move (f); }

    /** Loads what is new. What the song no longer has keeps running until releaseUnused(). Returns true if anything changed. */
    bool update (const Song&);

    /** Call once the audio thread has let go of the old plugins. Their settings are kept for an undo. */
    void releaseUnused();

    /** Forgets settings kept for undo. */
    void forget()                   { keptStates.clear(); }

    /** Tries the plugins again that could not be loaded. Call with the audio thread away from them. */
    void retryFailed (const Song&);

    /** For another sample rate. The audio callback must be stopped. */
    void prepare (double newRate, bool offline = false);

    std::shared_ptr<Slot> find (juce::int64 insertID) const;

    /** Writes the current settings of all plugins into the song. */
    void storeStates (Song&) const;

    using States = std::map<juce::int64, juce::MemoryBlock>;    // by insert

    /** The settings of every plugin in the song, also of those that do not run right now or were removed. */
    States getStates (const Song&) const;

    /** Gives plugins these settings, now or when they get loaded again. Those that have them already are left alone. */
    void setStates (const States&);

    /** The share of the time each plugin has kept the audio thread busy since the last call, the heaviest first. */
    std::vector<std::pair<juce::int64, double>> readLoads();

    /** Plugins that have crashed since the last call. */
    std::vector<juce::int64> takeCrashed();

    /** True if a plugin has a new latency since the last call. The mixer has to be rebuilt then. */
    bool updateLatencies();

    /** True if somebody turned a knob in a plugin window since the last call. */
    bool wasTouched();

    /** The knob that was turned last: insert and parameter key. */
    std::pair<juce::int64, juce::String> getLastTouched() const     { return lastTouched; }

    /** Called right before a plugin goes away, so its window can close first. */
    std::function<void (juce::int64 insertID)> onRelease;

    SongPlayHead playHead;          // written by the audio thread

private:
    std::shared_ptr<Slot> load (const Insert&);

    Factory factory;
    double rate = 44100.0;
    bool offline = false;
    std::map<juce::int64, std::shared_ptr<Slot>> slots;
    std::vector<std::shared_ptr<Slot>> unused;
    States keptStates;
    std::pair<juce::int64, juce::String> lastTouched;
    juce::int64 lastLoadTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginHost)
};
