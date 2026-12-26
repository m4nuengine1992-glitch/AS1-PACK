#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <vector>

namespace
{
void setParam(M4NUMasterChannelAudioProcessor& p, const char* id, float v)
{
    if (auto* parameter = p.parameters.getParameter(id))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(v));
}

float signal(int n, int channel)
{
    const float t = (float) n / 48000.0f;
    const int beat = n % 11025;
    const float kick = beat < 3000 ? std::exp(-(float) beat / 500.0f) * std::sin(2.0f * juce::MathConstants<float>::pi * 55.0f * t) : 0.0f;
    const float bass = 0.22f * std::sin(2.0f * juce::MathConstants<float>::pi * 82.4f * t);
    const float lead = 0.12f * std::sin(2.0f * juce::MathConstants<float>::pi * (channel == 0 ? 880.0f : 1320.0f) * t);
    const float air = 0.04f * std::sin(2.0f * juce::MathConstants<float>::pi * 9000.0f * t + (float) channel);
    return 0.8f * kick + bass + lead + air;
}

struct Scene
{
    const char* name;
    std::function<void(M4NUMasterChannelAudioProcessor&)> apply;
};
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juce;
    const juce::String outPath = argc > 1 ? argv[1] : "golden.bin";
    std::ofstream out(outPath.toStdString(), std::ios::binary);

    std::vector<Scene> scenes {
        { "default", [](auto&) {} },
        { "heavy", [](auto& p) {
            setParam(p, "compOn", 1); setParam(p, "compThreshold", -18); setParam(p, "compRatio", 3);
            setParam(p, "satOn", 1); setParam(p, "satMix", 60); setParam(p, "satDrive", 6); setParam(p, "satType", 2);
            setParam(p, "imageOn", 1); setParam(p, "imageWidth", 140); setParam(p, "imageBass", 80);
            setParam(p, "eq2Gain", 4); setParam(p, "eq5Gain", -3); setParam(p, "eq3Mode", 1); setParam(p, "eq4Mode", 2);
            setParam(p, "limiterOn", 1); setParam(p, "limiterCeiling", -1); setParam(p, "outputLevel", 7);
            setParam(p, "inputLink", 0); setParam(p, "inputGainRight", -2);
        } },
        { "manualRelease", [](auto& p) {
            setParam(p, "limiterOn", 1); setParam(p, "limiterAutoRelease", 0); setParam(p, "limiterRelease", 40);
            setParam(p, "limiterAttack", 5); setParam(p, "limiterLink", 30); setParam(p, "outputLevel", 9);
            setParam(p, "limiterCeiling", -3);
        } },
        { "monitorSide", [](auto& p) { setParam(p, "monitorMode", 2); setParam(p, "compareDelta", 1); } },
        { "bypassMatch", [](auto& p) { setParam(p, "globalBypass", 1); setParam(p, "compareMatch", 1); } },
    };

    juce::MidiBuffer midi;
    for (const auto& scene : scenes)
    {
        auto owner = std::make_unique<M4NUMasterChannelAudioProcessor>();
        auto& p = *owner;
        scene.apply(p);
        p.prepareToPlay(48000.0, 480);
        p.editorOpen.store(true);
        juce::AudioBuffer<float> buffer(2, 480);
        int cursor = 0;
        for (int block = 0; block < 600; ++block)
        {
            if (block == 300)
                setParam(p, "limiterCeiling", -2.0f);
            for (int i = 0; i < 480; ++i)
            {
                buffer.setSample(0, i, signal(cursor + i, 0));
                buffer.setSample(1, i, signal(cursor + i, 1));
            }
            cursor += 480;
            p.processBlock(buffer, midi);
            out.write(reinterpret_cast<const char*>(buffer.getReadPointer(0)), 480 * sizeof(float));
            out.write(reinterpret_cast<const char*>(buffer.getReadPointer(1)), 480 * sizeof(float));
        }
        const float meters[] = {
            p.outputLufsM.load(), p.outputLufsS.load(), p.outputLufsI.load(), p.inputLufsI.load(), p.outputLra.load(),
            p.outputTruePeakDb.load(), p.inputTruePeakDb.load(), p.limiterReductionDb[0].load(), p.limiterReductionDb[1].load(),
            p.reductionDb.load(), p.clipReductionDb.load(), p.matchGainDb.load(), (float) p.getLatencySamples()
        };
        out.write(reinterpret_cast<const char*>(meters), sizeof(meters));
        std::cout << scene.name << " lufsI " << meters[2] << " inI " << meters[3] << " lra " << meters[4]
                  << " tp " << meters[5] << " limGR " << meters[7] << " latency " << meters[12] << "\n";
    }

    {
        auto owner = std::make_unique<M4NUMasterChannelAudioProcessor>();
        auto& p = *owner;
        setParam(p, "limiterOn", 1);
        setParam(p, "outputLevel", 6);
        p.prepareToPlay(48000.0, 512);
        juce::AudioBuffer<float> buffer(2, 512);
        const int blocks = 48000 * 60 * 20 / 512;
        int cursor = 0;
        double worstBlockMs = 0.0, lateWorstMs = 0.0;
        const auto start = std::chrono::steady_clock::now();
        for (int block = 0; block < blocks; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                buffer.setSample(0, i, signal(cursor + i, 0));
                buffer.setSample(1, i, signal(cursor + i, 1));
            }
            cursor += 512;
            const auto t0 = std::chrono::steady_clock::now();
            p.processBlock(buffer, midi);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            worstBlockMs = juce::jmax(worstBlockMs, ms);
            if (block > blocks - 2000)
                lateWorstMs = juce::jmax(lateWorstMs, ms);
        }
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        std::cout << "long session 20 min: load " << (100.0 * seconds / (blocks * 512.0 / 48000.0))
                  << " % worst block " << worstBlockMs << " ms, worst late block " << lateWorstMs
                  << " ms, budget " << (512.0 / 48.0) << " ms, lufsI " << p.outputLufsI.load() << "\n";
    }
    return 0;
}
