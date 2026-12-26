#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include <atomic>
#include <optional>
#include <vector>

/** Looks for the smallest buffer the same two devices run on without dropouts, in another mode of the driver if wanted. It never
    opens a microphone or an output other than the ones in use, and goes back if nothing is gained. For the message thread. */
class LatencyTuner final
{
public:
    explicit LatencyTuner (juce::AudioDeviceManager&);
    ~LatencyTuner();

    struct Mode
    {
        juce::String type;              // of the driver
        bool isExclusive = false;       // other programs are silent meanwhile
        bool isCurrent = false;
    };

    /** The ways to a low latency that know the devices in use. */
    std::vector<Mode> getModes() const;

    struct Result
    {
        enum class State { faster, notFaster, unsteady, failed, lost };     // lost: nor could the old one be opened again

        State state = State::failed;
        double before = 0.0, after = 0.0;       // in and out again, as the driver says. Seconds
        int buffer = 0;                         // frames
        juce::String type;
    };

    void start (const juce::String& type, double now);
    bool isRunning() const noexcept             { return step != Step::idle; }

    /** Call regularly. now: seconds, from any clock. */
    std::optional<Result> update (double now);

    /** Back to where it was. */
    void cancel();

    static constexpr double settling = 0.4, listening = 1.2, smallestBuffer = 0.0026;      // seconds

private:
    enum class Step { idle, listening, returning };

    /** Stands beside the song and watches whether the blocks come on time. */
    struct Watch final : public juce::AudioIODeviceCallback
    {
        void audioDeviceAboutToStart (juce::AudioIODevice*) override    {}
        void audioDeviceStopped() override                              {}
        void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int, const juce::AudioIODeviceCallbackContext&) override;

        std::atomic<juce::int64> frames { 0 };
        std::atomic<double> longest { 0.0 };    // seconds between two blocks
        double last = 0.0;                      // audio thread
    };

    juce::String open (const juce::String& type, int buffer);
    std::unique_ptr<juce::XmlElement> getState() const;
    double getLatency() const;
    bool isSteady (double now) const;
    void listen (double now);
    std::optional<Result> giveUp (Result::State, double now);

    juce::AudioDeviceManager& devices;
    Watch watch;
    Step step = Step::idle;
    std::unique_ptr<juce::XmlElement> old;
    Result result;
    double since = 0.0, nextTry = 0.0;
    int triesLeft = 0, firstXRuns = 0;
    juce::int64 firstFrames = -1;               // -1: still settling
    double firstTime = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LatencyTuner)
};
