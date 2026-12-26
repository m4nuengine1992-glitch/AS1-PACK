#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
// The editor polls the meters 30 times a second while audio arrives in blocks of any size.
// One single loud sample must reach the display, wherever it lands and whatever the block size.
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <cmath>
#include <iostream>
#include <memory>

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    constexpr double sampleRate = 48000.0;
    constexpr float peak = 0.5f;
    const float peakDb = juce::Decibels::gainToDecibels(peak);
    int failures = 0;

    for (const int blockSize : { 64, 128, 256, 512, 1024 })
    {
        auto processor = std::make_unique<M4NUMasterChannelAudioProcessor>();
        processor->setRateAndBufferSizeDetails(sampleRate, blockSize);
        processor->prepareToPlay(sampleRate, blockSize);
        juce::AudioBuffer<float> buffer(2, blockSize);
        juce::MidiBuffer midi;
        const int blocksPerPoll = juce::jmax(1, juce::roundToInt(sampleRate / 30.0 / blockSize));

        int seen = 0, seenOutput = 0, seenByOldMeter = 0;
        constexpr int bursts = 40;
        for (int burst = 0; burst < bursts; ++burst)
        {
            // The peak walks through every block position inside a poll interval.
            const int loudBlock = burst % blocksPerPoll;
            float held = -1000.0f, heldOutput = -1000.0f, old = -1000.0f;
            for (int poll = 0; poll < 6; ++poll)
            {
                for (int block = 0; block < blocksPerPoll; ++block)
                {
                    buffer.clear();
                    if (poll == 1 && block == loudBlock)
                        for (int channel = 0; channel < 2; ++channel)
                            buffer.setSample(channel, (burst * 37) % blockSize, peak);
                    processor->processBlock(buffer, midi);
                }
                old = juce::jmax(old, processor->inputPeakDb[0].load());
                const float input = processor->inputPeakHeld[0].take();
                processor->inputPeakHeld[1].take();
                const float output = processor->outputPeakHeld[0].take();
                if (poll > 0)
                {
                    held = juce::jmax(held, input);
                    heldOutput = juce::jmax(heldOutput, output);
                }
            }
            seen += std::abs(held - peakDb) < 0.1f ? 1 : 0;
            // The chain rounds a single sample off, so the output only has to show that it arrived.
            seenOutput += heldOutput > -20.0f ? 1 : 0;
            seenByOldMeter += std::abs(old - peakDb) < 0.1f ? 1 : 0;
        }
        const bool ok = seen == bursts && seenOutput == bursts;
        failures += ok ? 0 : 1;
        std::cout << "block " << blockSize << ": input " << seen << "/" << bursts << ", output " << seenOutput << "/" << bursts
                  << ", polling only the last block would show " << seenByOldMeter << "/" << bursts << "  " << (ok ? "PASS" : "FAIL") << "\n";
    }

    M4NUMasterChannelAudioProcessor::HeldPeak held;
    held.push(-3.0f);
    held.push(-9.0f);
    const bool takes = held.take() == -3.0f && held.take() == M4NUMasterChannelAudioProcessor::HeldPeak::nothing();
    failures += takes ? 0 : 1;
    std::cout << "a value is handed out once  " << (takes ? "PASS" : "FAIL") << "\n";
    return failures == 0 ? 0 : 1;
}
