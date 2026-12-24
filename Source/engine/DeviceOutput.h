#pragma once

#include "PlaybackEngine.h"

#include <juce_audio_devices/juce_audio_devices.h>

/** Connects the playback core to whatever audio device is open. */
class DeviceOutput final : public juce::AudioIODeviceCallback
{
public:
    explicit DeviceOutput (PlaybackEngine& e) : engine (e) {}

    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs,
                                           float* const* outputs, int numOutputs, int numFrames,
                                           const juce::AudioIODeviceCallbackContext&) override;

private:
    static constexpr int scratchSize = 1024;

    PlaybackEngine& engine;
    std::array<std::array<float, scratchSize>, 2> scratch {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeviceOutput)
};
