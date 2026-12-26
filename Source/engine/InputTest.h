#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <atomic>
#include <map>
#include <optional>
#include <vector>

/** Plays a signal in place of the song and records one input meanwhile. */
class InputTest final
{
public:
    /** Records for as long as the signal is. */
    InputTest (std::vector<float> signalToPlay, int inputChannel, double sampleRate)
        : rate (sampleRate), signal (std::move (signalToPlay)), recorded (signal.size(), 0.0f), channel (inputChannel) {}

    /** Audio thread. */
    void process (const float* const* inputs, int numInputs, int offset, float* left, float* right, int numFrames) noexcept;

    /** Any thread. */
    bool isDone() const noexcept                            { return position.load() >= (int) signal.size(); }
    double getProgress() const noexcept                     { return signal.empty() ? 1.0 : (double) position.load() / (double) signal.size(); }

    /** Once it is done. */
    const std::vector<float>& getRecorded() const noexcept  { return recorded; }

    const double rate;

private:
    const std::vector<float> signal;
    std::vector<float> recorded;
    const int channel;
    std::atomic<int> position { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InputTest)
};

/** How long sound takes from the program through headphones and microphone back into the program. */
namespace LatencyTest
{
constexpr int passes = 3;
constexpr double longest = 0.6;             // seconds that can be recognised
constexpr double tolerance = 0.001;         // between the passes

/** Three short sweeps, each with time to come back. */
std::vector<float> makeSignal (double rate);

struct Result
{
    enum class State { good, silent, notFound, unsteady };

    State state = State::silent;
    double seconds = 0.0;                   // of the whole round trip
    double spread = 0.0;                    // between the passes
};

Result evaluate (const std::vector<float>& recorded, double rate);
}

/** The correction in milliseconds for every device and buffer size it was set for. */
class LatencyCorrections final
{
public:
    static juce::String getKey (const juce::String& type, const juce::String& input, const juce::String& output, double rate, int bufferSize);

    struct Correction { double ms = 0.0; bool measured = false; };

    std::optional<Correction> get (const juce::String& key) const;
    void set (const juce::String& key, Correction c)        { corrections[key] = c; }

    std::unique_ptr<juce::XmlElement> toXml() const;
    void fromXml (const juce::XmlElement*);

private:
    std::map<juce::String, Correction> corrections;
};
