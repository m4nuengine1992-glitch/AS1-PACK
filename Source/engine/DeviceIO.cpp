#include "DeviceIO.h"

void DeviceIO::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    engine.prepare (device->getCurrentSampleRate(),
                    device->getInputLatencyInSamples() + device->getOutputLatencyInSamples(),
                    device->getOutputLatencyInSamples());
}

void DeviceIO::audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs,
                                                 float* const* outputs, int numOutputs,
                                                     int numFrames, const juce::AudioIODeviceCallbackContext&)
{
    for (int channel = 0; channel < numInputs; ++channel)
        if (inputs[channel] != nullptr)
        {
            const auto range = juce::FloatVectorOperations::findMinAndMax (inputs[channel], numFrames);
            ChannelStrip::raise (inputPeak, juce::jmax (-range.getStart(), range.getEnd()));
        }

    for (int offset = 0; offset < numFrames; offset += scratchSize)
    {
        const int frames = juce::jmin (scratchSize, numFrames - offset);
        engine.process (inputs, numInputs, offset, scratch[0].data(), scratch[1].data(), frames);

        int used = 0;

        // Some drivers leave unused channels as null.
        for (int channel = 0; channel < numOutputs; ++channel)
        {
            if (outputs[channel] == nullptr)
                continue;

            float* out = outputs[channel] + offset;

            if (used >= 2)
                juce::FloatVectorOperations::clear (out, frames);
            else
                juce::FloatVectorOperations::copy (out, scratch[(size_t) used].data(), frames);

            ++used;
        }

        if (used == 1) // mono output: hear both sides
        {
            for (int channel = 0; channel < numOutputs; ++channel)
            {
                if (float* out = outputs[channel])
                {
                    juce::FloatVectorOperations::add (out + offset, scratch[1].data(), frames);
                    juce::FloatVectorOperations::multiply (out + offset, 0.5f, frames);
                }
            }
        }
    }
}
