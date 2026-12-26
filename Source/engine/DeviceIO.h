#pragma once

#include "InputFilter.h"
#include "InputTest.h"
#include "PlaybackEngine.h"

#include <juce_audio_devices/juce_audio_devices.h>

/** Connects the playback core to whatever audio device is open. */
class DeviceIO final : public juce::AudioIODeviceCallback
{
public:
    explicit DeviceIO (PlaybackEngine& e) : engine (e) {}

    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs,
                                           float* const* outputs, int numOutputs, int numFrames,
                                           const juce::AudioIODeviceCallbackContext&) override;

    /** What every input goes through on its way in. Only tests get to hear the bare microphone. */
    InputFilter& getInputFilter() noexcept      { return filter; }

    /** The loudest moment of all inputs since the last call, filtered unless the bare microphone clips. Message thread. */
    float readInputPeak() noexcept      { return inputPeak.exchange (0.0f); }

    /** Runs in place of the song until endTest(). Message thread. */
    void startTest (std::unique_ptr<InputTest>);
    const InputTest* getTest() const noexcept   { return currentTest.get(); }
    std::unique_ptr<InputTest> endTest();

private:
    static constexpr int scratchSize = 1024;

    PlaybackEngine& engine;
    InputFilter filter;
    std::vector<std::vector<float>> filtered;   // by channel
    std::vector<const float*> filteredInputs;
    std::atomic<float> inputPeak { 0.0f };
    std::unique_ptr<InputTest> currentTest;     // message thread
    std::atomic<InputTest*> test { nullptr };
    std::atomic<bool> busy { false };           // the callback may be using the test
    std::array<std::array<float, scratchSize>, 2> scratch {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeviceIO)
};
