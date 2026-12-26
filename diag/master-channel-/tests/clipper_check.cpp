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
    for (auto id : { "globalBypass", "compareMatch", "compareDelta", "compOn", "satOn", "satMix", "imageOn",
                     "clipOn", "monitorMode", "inputGain", "outputLevel", "ditherMode" })
        setParam(processor, id, 0.0f);
    setParam(processor, "eqModuleOn", 1.0f);
    setParam(processor, "limiterOn", 1.0f);
    setParam(processor, "limiterCeiling", -1.0f);
    setParam(processor, "limiterAttack", 1.0f);
    setParam(processor, "limiterAutoRelease", 1.0f);
    for (int band = 1; band <= 6; ++band)
        setParam(processor, "eq" + juce::String(band) + "Gain", 0.0f);
}

struct Result
{
    float clipDb = 0.0f, limDb = 0.0f, peakDb = -100.0f, tpDb = -100.0f;
};

Result run(M4NUMasterChannelAudioProcessor& processor, int kind, float gain)
{
    processor.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buffer(2, 512);
    juce::MidiBuffer midi;
    Result result;
    juce::Random random(7);
    float clipSum = 0.0f;
    float limSum = 0.0f;
    int counted = 0;
    for (int block = 0; block < 160; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const int n = block * 512 + i;
            const float t = (float) n / 48000.0f;
            float sample = 0.0f;
            if (kind == 0)
                sample = 0.3f * std::sin(juce::MathConstants<float>::twoPi * 220.0f * t);
            else if (kind == 1)
            {
                const int beat = n % 12000;
                const float hit = beat < 480 ? std::exp(-(float) beat / 90.0f) : 0.0f;
                sample = 0.32f * std::sin(juce::MathConstants<float>::twoPi * 110.0f * t)
                    + 0.85f * hit * (random.nextFloat() * 2.0f - 1.0f);
            }
            else
                sample = 0.9f * std::sin(juce::MathConstants<float>::twoPi * 220.0f * t);
            buffer.setSample(0, i, sample * gain);
            buffer.setSample(1, i, sample * gain);
        }
        processor.processBlock(buffer, midi);
        if (block >= 40)
        {
            result.peakDb = juce::jmax(result.peakDb, juce::Decibels::gainToDecibels(
                juce::jmax(buffer.getMagnitude(0, 0, 512), buffer.getMagnitude(1, 0, 512)), -100.0f));
            result.tpDb = juce::jmax(result.tpDb, processor.outputTruePeakDb.load());
            result.clipDb = juce::jmin(result.clipDb, processor.clipReductionDb.load());
            result.limDb = juce::jmin(result.limDb, processor.limiterReductionDb[0].load());
            clipSum += processor.clipReductionDb.load();
            limSum += processor.limiterReductionDb[0].load();
            ++counted;
        }
    }
    std::cout << " avgClip " << clipSum / (float) counted << " avgLim " << limSum / (float) counted;
    return result;
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto owner = std::make_unique<M4NUMasterChannelAudioProcessor>();
    auto& processor = *owner;
    const char* names[] = { "quiet sine -10 dBFS", "drums transients +6 dB", "sustained sine +6 dB" };
    const float gains[] = { 1.0f, 2.0f, 2.0f };
    for (int kind = 0; kind < 3; ++kind)
    {
        flatten(processor);
        std::cout << names[kind] << ":";
        const auto r = run(processor, kind, gains[kind]);
        std::cout << " maxClip " << r.clipDb << " maxLim " << r.limDb
                  << " peak " << r.peakDb << " tp " << r.tpDb << "\n";
    }
    flatten(processor);
    setParam(processor, "limiterOn", 0.0f);
    std::cout << "limiter OFF drums:";
    const auto off = run(processor, 1, 2.0f);
    std::cout << " maxClip " << off.clipDb << " maxLim " << off.limDb << " peak " << off.peakDb << "\n";
    return 0;
}
