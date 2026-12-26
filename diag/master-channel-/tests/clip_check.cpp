#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <cmath>
#include <iostream>

void setParam(M4NUMasterChannelAudioProcessor& p, const char* id, float v)
{
    if (auto* parameter = p.parameters.getParameter(id))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(v));
}

void run(bool limiterOn)
{
    auto owner = std::make_unique<M4NUMasterChannelAudioProcessor>();
    auto& p = *owner;
    setParam(p, "compOn", 0);
    setParam(p, "satOn", 0);
    setParam(p, "imageOn", 0);
    setParam(p, "limiterOn", limiterOn ? 1.0f : 0.0f);
    setParam(p, "limiterCeiling", -1.0f);
    setParam(p, "outputLevel", 6.0f);
    p.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buffer(2, 512);
    juce::MidiBuffer midi;
    float minClip = 0.0f, peak = 0.0f, minLim = 0.0f;
    int active = 0;
    for (int block = 0; block < 200; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const int n = block * 512 + i;
            const int beat = n % 12000;
            const float hit = beat < 2400 ? std::exp(-(float) beat / 300.0f) : 0.0f;
            const float body = 0.18f * std::sin(2.0f * juce::MathConstants<float>::pi * 110.0f * (float) n / 48000.0f);
            const float click = 0.85f * hit * std::sin(2.0f * juce::MathConstants<float>::pi * 180.0f * (float) n / 48000.0f);
            buffer.setSample(0, i, body + click);
            buffer.setSample(1, i, body + click * 0.9f);
        }
        p.processBlock(buffer, midi);
        if (block < 20)
            continue;
        const float clip = p.clipReductionDb.load();
        minClip = juce::jmin(minClip, clip);
        minLim = juce::jmin(minLim, p.limiterReductionDb[0].load());
        if (clip < -0.05f)
            ++active;
        peak = juce::jmax(peak, buffer.getMagnitude(0, 512));
    }
    std::cout << (limiterOn ? "limiter on " : "limiter off ")
              << "clip max " << minClip << " dB, blocks active " << active
              << ", limiter max " << minLim << " dB, peak " << juce::Decibels::gainToDecibels(peak) << " dB\n";
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    run(true);
    run(false);
    return 0;
}
