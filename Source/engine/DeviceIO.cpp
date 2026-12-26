#include "DeviceIO.h"

void DeviceIO::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    const auto numInputs = (size_t) juce::jmax (0, device->getActiveInputChannels().countNumberOfSetBits());
    filter.prepare (device->getCurrentSampleRate(), (int) numInputs);
    filtered.assign (numInputs, std::vector<float> ((size_t) scratchSize));
    filteredInputs.assign (numInputs, nullptr);
    engine.prepare (device->getCurrentSampleRate(),
                    device->getInputLatencyInSamples() + device->getOutputLatencyInSamples(),
                    device->getOutputLatencyInSamples());
}

void DeviceIO::startTest (std::unique_ptr<InputTest> next)
{
    endTest();
    currentTest = std::move (next);
    test = currentTest.get();
}

std::unique_ptr<InputTest> DeviceIO::endTest()
{
    test = nullptr;

    while (busy.load())
        juce::Thread::yield();

    return std::move (currentTest);
}

void DeviceIO::audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs,
                                                 float* const* outputs, int numOutputs,
                                                     int numFrames, const juce::AudioIODeviceCallbackContext&)
{
    const bool filters = filter.update() && numInputs <= (int) filtered.size();
    const auto getPeak = [] (const float* samples, int count)
    {
        const auto range = juce::FloatVectorOperations::findMinAndMax (samples, count);
        return juce::jmax (-range.getStart(), range.getEnd());
    };

    for (int channel = 0; channel < numInputs; ++channel)
        if (inputs[channel] != nullptr)
            if (const float peak = getPeak (inputs[channel], numFrames); ! filters || peak > 0.97f)
                ChannelStrip::raise (inputPeak, peak);

    busy = true;
    auto* running = test.load();

    for (int offset = 0; offset < numFrames; offset += scratchSize)
    {
        const int frames = juce::jmin (scratchSize, numFrames - offset);

        if (running != nullptr)
            running->process (inputs, numInputs, offset, scratch[0].data(), scratch[1].data(), frames);

        if (filters)
            for (int channel = 0; channel < numInputs; ++channel)
            {
                float* out = inputs[channel] != nullptr ? filtered[(size_t) channel].data() : nullptr;
                filteredInputs[(size_t) channel] = out;

                if (out != nullptr)
                {
                    filter.process (channel, inputs[channel] + offset, out, frames);
                    ChannelStrip::raise (inputPeak, getPeak (out, frames));
                }
            }

        if (running == nullptr && filters)
            engine.process (filteredInputs.data(), numInputs, 0, scratch[0].data(), scratch[1].data(), frames);
        else if (running == nullptr)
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

    busy = false;
}
