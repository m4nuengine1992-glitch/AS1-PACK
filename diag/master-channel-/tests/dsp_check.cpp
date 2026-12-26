#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <cmath>
#include <iostream>

namespace
{
void setParam(M4NUMasterChannelAudioProcessor& processor, const juce::String& id, float value)
{
    if (auto* parameter = processor.parameters.getParameter(id))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

void flatten(M4NUMasterChannelAudioProcessor& processor)
{
    setParam(processor, "globalBypass", 0.0f);
    setParam(processor, "compareMatch", 0.0f);
    setParam(processor, "compareDelta", 0.0f);
    setParam(processor, "monitorMode", 0.0f);
    setParam(processor, "compOn", 0.0f);
    setParam(processor, "satOn", 0.0f);
    setParam(processor, "satMix", 0.0f);
    setParam(processor, "imageOn", 0.0f);
    setParam(processor, "clipOn", 0.0f);
    setParam(processor, "limiterOn", 0.0f);
    setParam(processor, "eqModuleOn", 1.0f);
    setParam(processor, "inputGain", 0.0f);
    setParam(processor, "outputLevel", 0.0f);
    setParam(processor, "ditherMode", 0.0f);
    for (int band = 1; band <= 6; ++band)
    {
        setParam(processor, "eq" + juce::String(band) + "Gain", 0.0f);
        setParam(processor, "eq" + juce::String(band) + "On", 1.0f);
        setParam(processor, "eq" + juce::String(band) + "Mode", 0.0f);
        setParam(processor, "eq" + juce::String(band) + "Type", 0.0f);
    }
}

float processTone(M4NUMasterChannelAudioProcessor& processor, juce::AudioBuffer<float>& buffer,
    float hz, float amplitude, int blocks, bool invertRight = false)
{
    float peak = 0.0f;
    juce::MidiBuffer midi;
    for (int block = 0; block < blocks; ++block)
    {
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float t = (float) (block * buffer.getNumSamples() + i) / 48000.0f;
            const float sample = amplitude * std::sin(2.0f * juce::MathConstants<float>::pi * hz * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, invertRight ? -sample : sample);
        }
        processor.processBlock(buffer, midi);
        if (block >= blocks / 2)
            peak = juce::jmax(peak, buffer.getMagnitude(0, buffer.getNumSamples()));
    }
    return peak;
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto owner = std::make_unique<M4NUMasterChannelAudioProcessor>();
    auto& processor = *owner;
    processor.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buffer(2, 512);
    juce::MidiBuffer midi;
    flatten(processor);

    auto impulseLatency = [&](bool bypass)
    {
        flatten(processor);
        setParam(processor, "globalBypass", bypass ? 1.0f : 0.0f);
        processor.prepareToPlay(48000.0, 512);
        int found = -1;
        int cursor = 0;
        for (int block = 0; block < 8; ++block)
        {
            buffer.clear();
            if (block == 0)
            {
                buffer.setSample(0, 0, 0.5f);
                buffer.setSample(1, 0, 0.5f);
            }
            processor.processBlock(buffer, midi);
            for (int i = 0; i < 512; ++i)
            {
                if (found < 0 && std::abs(buffer.getSample(0, i)) > 0.05f)
                    found = cursor + i;
            }
            cursor += 512;
        }
        return found;
    };
    const int processedLatency = impulseLatency(false);
    const int bypassLatency = impulseLatency(true);
    std::cout << "latency reported " << processor.getLatencySamples()
              << " processed " << processedLatency
              << " bypass " << bypassLatency << "\n";
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        flatten(processor);
        processor.prepareToPlay(rate, 512);
        int found = -1;
        int cursor = 0;
        juce::AudioBuffer<float> rateBuffer(2, 512);
        for (int block = 0; block < 12 && found < 0; ++block)
        {
            rateBuffer.clear();
            if (block == 0)
            {
                rateBuffer.setSample(0, 0, 0.5f);
                rateBuffer.setSample(1, 0, 0.5f);
            }
            processor.processBlock(rateBuffer, midi);
            for (int i = 0; i < 512; ++i)
                if (found < 0 && std::abs(rateBuffer.getSample(0, i)) > 0.02f)
                    found = cursor + i;
            cursor += 512;
        }
        std::cout << "rate " << rate << " reported " << processor.getLatencySamples()
                  << " impulse " << found << "\n";
    }
    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    setParam(processor, "monitorMode", 2.0f);
    setParam(processor, "compareDelta", 1.0f);
    const float deltaSideMono = processTone(processor, buffer, 440.0f, 0.4f, 24, false);
    std::cout << "delta side mono peak " << deltaSideMono << "\n";
    for (float attack : { 0.5f, 1.0f, 5.0f, 20.0f })
    {
        flatten(processor);
        setParam(processor, "limiterAttack", attack);
        processor.prepareToPlay(48000.0, 512);
        int found = -1;
        int cursor = 0;
        for (int block = 0; block < 16 && found < 0; ++block)
        {
            buffer.clear();
            if (block == 0)
            {
                buffer.setSample(0, 0, 0.5f);
                buffer.setSample(1, 0, 0.5f);
            }
            processor.processBlock(buffer, midi);
            for (int i = 0; i < 512; ++i)
                if (found < 0 && std::abs(buffer.getSample(0, i)) > 0.02f)
                    found = cursor + i;
            cursor += 512;
        }
        std::cout << "attack " << attack << " reported " << processor.getLatencySamples()
                  << " impulse " << found << "\n";
    }
    setParam(processor, "limiterAttack", 1.0f);

    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    processTone(processor, buffer, 1000.0f, 0.2f, 20);
    setParam(processor, "globalBypass", 1.0f);
    float bypassJump = 0.0f;
    float previous = buffer.getSample(0, 511);
    for (int block = 0; block < 4; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) ((20 + block) * 512 + i) / 48000.0f;
            const float sample = 0.2f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
        }
        processor.processBlock(buffer, midi);
        for (int i = 0; i < 512; ++i)
        {
            bypassJump = juce::jmax(bypassJump, std::abs(buffer.getSample(0, i) - previous));
            previous = buffer.getSample(0, i);
        }
    }
    std::cout << "bypass entry max step " << bypassJump << "\n";

    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    setParam(processor, "monitorMode", 2.0f);
    setParam(processor, "compareMatch", 1.0f);
    setParam(processor, "globalBypass", 1.0f);
    const float matchSide = processTone(processor, buffer, 440.0f, 0.4f, 24, true);
    setParam(processor, "compareMatch", 0.0f);
    setParam(processor, "globalBypass", 0.0f);
    setParam(processor, "compareDelta", 1.0f);
    const float deltaSide = processTone(processor, buffer, 440.0f, 0.4f, 24, true);
    std::cout << "match side peak " << matchSide << " delta side peak " << deltaSide << "\n";

    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    setParam(processor, "limiterOn", 1.0f);
    setParam(processor, "limiterCeiling", -1.0f);
    setParam(processor, "outputLevel", 6.0f);
    setParam(processor, "clipOn", 1.0f);
    const float ceiling = juce::Decibels::decibelsToGain(-1.0f);
    int clipped = 0;
    int counted = 0;
    float samplePeak = 0.0f;
    for (int block = 0; block < 60; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float sample = 0.9f * std::sin(2.0f * juce::MathConstants<float>::pi * 997.0f * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample * 0.86f);
        }
        processor.processBlock(buffer, midi);
        if (block < 20)
            continue;
        for (int i = 0; i < 512; ++i)
        {
            const float magnitude = std::abs(buffer.getSample(0, i));
            samplePeak = juce::jmax(samplePeak, magnitude);
            if (magnitude >= ceiling - 1.0e-6f)
                ++clipped;
            ++counted;
        }
    }
    std::cout << "limiter sample peak " << juce::Decibels::gainToDecibels(samplePeak)
              << " dBTP " << processor.outputTruePeakDb.load()
              << " ceiling hits " << clipped << " of " << counted << "\n";

    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    setParam(processor, "imageOn", 1.0f);
    setParam(processor, "imageBass", 100.0f);
    setParam(processor, "imageFreq", 120.0f);
    setParam(processor, "imageWidth", 100.0f);
    float bassSide = 0.0f, bassMid = 0.0f;
    for (int block = 0; block < 40; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float sample = 0.4f * std::sin(2.0f * juce::MathConstants<float>::pi * 60.0f * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, -sample);
        }
        processor.processBlock(buffer, midi);
        if (block < 20)
            continue;
        for (int i = 0; i < 512; ++i)
        {
            bassSide = juce::jmax(bassSide, std::abs(0.5f * (buffer.getSample(0, i) - buffer.getSample(1, i))));
            bassMid = juce::jmax(bassMid, std::abs(0.5f * (buffer.getSample(0, i) + buffer.getSample(1, i))));
        }
    }
    std::cout << "bass mono side " << bassSide << " mid " << bassMid << "\n";

    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    setParam(processor, "satOn", 1.0f);
    setParam(processor, "satMix", 100.0f);
    setParam(processor, "satDrive", 12.0f);
    setParam(processor, "satType", 2.0f);
    setParam(processor, "satTone", 2500.0f);
    double aliasEnergy = 0.0, totalEnergy = 0.0;
    int aliasCount = 0;
    for (int block = 0; block < 48; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float sample = 0.7f * std::sin(2.0f * juce::MathConstants<float>::pi * 7000.0f * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
        }
        processor.processBlock(buffer, midi);
        if (block < 16)
            continue;
        for (int i = 0; i < 512; ++i)
        {
            const double sample = buffer.getSample(0, i);
            totalEnergy += sample * sample;
            ++aliasCount;
        }
    }
    juce::ignoreUnused(aliasEnergy);
    std::cout << "transistor rms " << std::sqrt(totalEnergy / juce::jmax(1, aliasCount)) << "\n";

    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    setParam(processor, "eq3Freq", 400.0f);
    setParam(processor, "eq3Gain", 9.0f);
    setParam(processor, "eq3Q", 2.0f);
    processTone(processor, buffer, 1000.0f, 0.2f, 12);
    float eqJump = 0.0f;
    previous = 0.0f;
    bool havePrevious = false;
    for (int block = 0; block < 16; ++block)
    {
        setParam(processor, "eq3Freq", 400.0f + (float) block * 180.0f);
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) ((12 + block) * 512 + i) / 48000.0f;
            const float sample = 0.2f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
        }
        processor.processBlock(buffer, midi);
        for (int i = 0; i < 512; ++i)
        {
            if (havePrevious)
                eqJump = juce::jmax(eqJump, std::abs(buffer.getSample(0, i) - previous));
            previous = buffer.getSample(0, i);
            havePrevious = true;
        }
    }
    std::cout << "eq sweep max step " << eqJump << "\n";

    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    setParam(processor, "limiterOn", 1.0f);
    setParam(processor, "limiterCeiling", -1.0f);
    setParam(processor, "outputLevel", 4.0f);
    setParam(processor, "ditherMode", 3.0f);
    float ditherPeak = 0.0f;
    for (int block = 0; block < 40; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float sample = 0.8f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
        }
        processor.processBlock(buffer, midi);
        if (block >= 12)
            ditherPeak = juce::jmax(ditherPeak, buffer.getMagnitude(0, 512));
    }
    std::cout << "dither peak " << juce::Decibels::gainToDecibels(ditherPeak)
              << " dBTP " << processor.outputTruePeakDb.load() << "\n";

    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    setParam(processor, "compareDelta", 1.0f);
    float deltaPeak = 0.0f;
    float flatPeak = 0.0f;
    for (int block = 0; block < 40; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float sample = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
        }
        processor.processBlock(buffer, midi);
        if (block >= 16)
            deltaPeak = juce::jmax(deltaPeak, buffer.getMagnitude(0, 512));
    }
    setParam(processor, "compareDelta", 0.0f);
    for (int block = 0; block < 20; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float sample = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
        }
        processor.processBlock(buffer, midi);
        if (block >= 8)
            flatPeak = juce::jmax(flatPeak, buffer.getMagnitude(0, 512));
    }
    std::cout << "flat peak " << juce::Decibels::gainToDecibels(flatPeak)
              << " delta peak " << juce::Decibels::gainToDecibels(juce::jmax(1.0e-9f, deltaPeak)) << "\n";

    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    std::vector<float> dry, wet;
    for (int block = 0; block < 24; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float sample = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
            dry.push_back(sample);
        }
        processor.processBlock(buffer, midi);
        for (int i = 0; i < 512; ++i)
            wet.push_back(buffer.getSample(0, i));
    }
    int bestDelay = 0;
    double bestError = 1.0e9;
    for (int delay = 250; delay <= 275; ++delay)
    {
        double error = 0.0;
        int count = 0;
        for (int i = 4000; i < (int) wet.size(); ++i)
        {
            const double diff = (double) wet[(size_t) i] - (double) dry[(size_t) (i - delay)];
            error += diff * diff;
            ++count;
        }
        error = std::sqrt(error / juce::jmax(1, count));
        if (error < bestError)
        {
            bestError = error;
            bestDelay = delay;
        }
    }
    std::cout << "best delay " << bestDelay << " residual " << juce::Decibels::gainToDecibels((float) bestError) << "\n";
    return 0;
}
