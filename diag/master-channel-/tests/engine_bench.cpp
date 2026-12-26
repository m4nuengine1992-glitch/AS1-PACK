#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <memory>
#include <chrono>
#include <iostream>

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto processorOwner = std::make_unique<M4NUMasterChannelAudioProcessor>();
    auto& processor = *processorOwner;
    processor.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buffer(2, 512);
    juce::MidiBuffer midi;

    auto fill = [&](int block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            buffer.setSample(0, i, 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 110.0f * t)
                + 0.12f * std::sin(2.0f * juce::MathConstants<float>::pi * 880.0f * t));
            buffer.setSample(1, i, 0.20f * std::sin(2.0f * juce::MathConstants<float>::pi * 110.0f * t)
                + 0.10f * std::sin(2.0f * juce::MathConstants<float>::pi * 1320.0f * t));
        }
    };

    for (int block = 0; block < 40; ++block)
    {
        fill(block);
        processor.processBlock(buffer, midi);
    }

    constexpr int blocks = 800;
    const auto start = std::chrono::steady_clock::now();
    for (int block = 0; block < blocks; ++block)
    {
        fill(block);
        processor.processBlock(buffer, midi);
    }
    const auto end = std::chrono::steady_clock::now();
    const double seconds = std::chrono::duration<double>(end - start).count();
    const double audioSeconds = (double) blocks * 512.0 / 48000.0;
    std::cout << "process " << seconds << " s for " << audioSeconds << " s audio, load "
              << (100.0 * seconds / audioSeconds) << " %\n";
    std::cout << "peak " << processor.outputPeakDb[0].load() << " limGR "
              << processor.limiterReductionDb[0].load() << "\n";
    return 0;
}
