#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <limits>

namespace
{
void setBool(M4NUMasterChannelAudioProcessor& processor, const char* id, bool enabled)
{
    if (auto* parameter = processor.parameters.getParameter(id))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(enabled ? 1.0f : 0.0f));
}

void setFloat(M4NUMasterChannelAudioProcessor& processor, const char* id, float value)
{
    if (auto* parameter = processor.parameters.getParameter(id))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

bool runImpulseCase(double sampleRate, float limiterLookaheadMs)
{
    // Larger than the default 1 MB stack, so it has to live on the heap.
    auto owner = std::make_unique<M4NUMasterChannelAudioProcessor>();
    auto& processor = *owner;
    setBool(processor, "globalBypass", false);
    setBool(processor, "compOn", false);
    setBool(processor, "eqModuleOn", false);
    setBool(processor, "satOn", false);
    setBool(processor, "limiterOn", false);
    setBool(processor, "imageOn", false);
    setBool(processor, "clipOn", false);
    setFloat(processor, "limiterAttack", limiterLookaheadMs);

    constexpr int blockSize = 256;
    processor.prepareToPlay(sampleRate, blockSize);
    const int reportedLatency = processor.getLatencySamples();
    const int captureLength = reportedLatency + 8192;
    const int blockCount = (captureLength + blockSize - 1) / blockSize;

    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    double peak = 0.0;
    int peakIndex = -1;
    int absoluteIndex = 0;

    for (int block = 0; block < blockCount; ++block)
    {
        buffer.clear();
        if (block == 0)
        {
            buffer.setSample(0, 0, 0.25f);
            buffer.setSample(1, 0, 0.25f);
        }

        processor.processBlock(buffer, midi);
        for (int i = 0; i < blockSize; ++i)
        {
            const double sample = std::abs((double) buffer.getSample(0, i));
            if (sample > peak)
            {
                peak = sample;
                peakIndex = absoluteIndex + i;
            }
        }
        absoluteIndex += blockSize;
    }

    // Oversampling filters can spread an impulse across adjacent samples. The
    // peak location is a practical diagnostic, not a substitute for a host PDC test.
    const int error = peakIndex < 0 ? std::numeric_limits<int>::max()
                                    : std::abs(peakIndex - reportedLatency);
    const bool passed = peak > 1.0e-5 && error <= 4;
    std::cout << "pdc_impulse sr=" << (int) sampleRate
              << " lookahead_ms=" << limiterLookaheadMs
              << " reported=" << reportedLatency
              << " measured_peak=" << peakIndex
              << " peak=" << peak
              << " delta=" << (peakIndex < 0 ? -1 : peakIndex - reportedLatency)
              << " result=" << (passed ? "PASS" : "FAIL") << "\n";
    processor.releaseResources();
    return passed;
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    bool passed = true;
    passed = runImpulseCase(44100.0, 0.5f) && passed;
    passed = runImpulseCase(48000.0, 1.5f) && passed;
    passed = runImpulseCase(96000.0, 5.0f) && passed;
    passed = runImpulseCase(192000.0, 20.0f) && passed;
    passed = runImpulseCase(384000.0, 20.0f) && passed;
    std::cout << "PDC_IMPULSE_DIAGNOSTIC=" << (passed ? "PASS" : "FAIL") << "\n";
    return passed ? 0 : 1;
}
