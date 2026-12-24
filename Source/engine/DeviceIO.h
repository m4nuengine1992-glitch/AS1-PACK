#pragma once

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

    /** The loudest moment of all inputs since the last call. Message thread. */
    float readInputPeak() noexcept      { return inputPeak.exchange (0.0f); }

private:
    static constexpr int scratchSize = 1024;

    PlaybackEngine& engine;
    std::atomic<float> inputPeak { 0.0f };
    std::array<std::array<float, scratchSize>, 2> scratch {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeviceIO)
};
