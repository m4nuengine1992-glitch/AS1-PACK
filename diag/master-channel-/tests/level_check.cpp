#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <cmath>
#include <iostream>
#include <vector>

void setParam(M4NUMasterChannelAudioProcessor& processor, const char* id, float value)
{
    if (auto* parameter = processor.parameters.getParameter(id))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

void flatten(M4NUMasterChannelAudioProcessor& processor)
{
    setParam(processor, "globalBypass", 0);
    setParam(processor, "compOn", 0);
    setParam(processor, "satOn", 0);
    setParam(processor, "satMix", 0);
    setParam(processor, "imageOn", 0);
    setParam(processor, "clipOn", 0);
    setParam(processor, "limiterOn", 0);
    setParam(processor, "eqModuleOn", 1);
    setParam(processor, "inputGain", 0);
    setParam(processor, "outputLevel", 0);
    setParam(processor, "ditherMode", 0);
    setParam(processor, "monitorMode", 0);
    for (int band = 1; band <= 6; ++band)
        setParam(processor, ("eq" + juce::String(band) + "Gain").toRawUTF8(), 0);
}

float measure(M4NUMasterChannelAudioProcessor& processor, float hz, bool eqOn)
{
    setParam(processor, "eqModuleOn", eqOn ? 1.0f : 0.0f);
    processor.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buffer(2, 512);
    juce::MidiBuffer midi;
    const int latency = processor.getLatencySamples();
    std::vector<float> dry, wet;
    for (int block = 0; block < 40; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) ((block * 512 + i) / 48000.0);
            const float sample = 0.2f * std::sin(2.0f * juce::MathConstants<float>::pi * hz * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
            dry.push_back(sample);
        }
        processor.processBlock(buffer, midi);
        for (int i = 0; i < 512; ++i)
            wet.push_back(buffer.getSample(0, i));
    }
    double wetPower = 0.0, dryPower = 0.0;
    int count = 0;
    const int start = latency + 2048;
    for (int i = start; i < (int) wet.size(); ++i)
    {
        wetPower += (double) wet[(size_t) i] * wet[(size_t) i];
        dryPower += (double) dry[(size_t) (i - latency)] * dry[(size_t) (i - latency)];
        ++count;
    }
    const float wetDb = juce::Decibels::gainToDecibels((float) std::sqrt(wetPower / count));
    const float dryDb = juce::Decibels::gainToDecibels((float) std::sqrt(dryPower / count));
    return wetDb - dryDb;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto owner = std::make_unique<M4NUMasterChannelAudioProcessor>();
    flatten(*owner);
    for (bool eqOn : { true, false })
    {
        std::cout << (eqOn ? "eq on" : "eq off") << "\n";
        for (float hz : { 40.0f, 100.0f, 1000.0f, 10000.0f, 16000.0f })
            std::cout << "  " << hz << " Hz level delta " << measure(*owner, hz, eqOn) << " dB\n";
    }
    return 0;
}
