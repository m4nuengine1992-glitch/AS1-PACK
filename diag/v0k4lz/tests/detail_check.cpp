#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M VOK4LZ"
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <chrono>
#include <cmath>
#include <iostream>
#include <vector>

namespace
{
int failures = 0;

void setParam(M4NUVOK4LZAudioProcessor& processor, const juce::String& id, float value)
{
    if (auto* parameter = processor.parameters.getParameter(id))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

void flatten(M4NUVOK4LZAudioProcessor& processor)
{
    for (auto* id : { "globalBypass", "compareMatch", "compareDelta", "monitorMode", "compOn", "satOn", "satMix",
                      "imageOn", "clipOn", "limiterOn", "inputGain", "inputGainRight", "outputLevel",
                      "outputGainRight", "ditherMode", "gateOn", "deEssOn", "delayOn", "reverbOn" })
        setParam(processor, id, 0.0f);
    setParam(processor, "eqModuleOn", 1.0f);
    setParam(processor, "chainMix", 100.0f);
    setParam(processor, "limiterCeiling", -1.0f);
    setParam(processor, "limiterAttack", 1.0f);
    for (int band = 1; band <= 6; ++band)
    {
        setParam(processor, "eq" + juce::String(band) + "Gain", 0.0f);
        setParam(processor, "eq" + juce::String(band) + "Type", 0.0f);
    }
}

void report(bool ok, const juce::String& text)
{
    if (! ok)
        ++failures;
    std::cout << (ok ? "PASS " : "FAIL ") << text << "\n";
}

std::vector<float> run(M4NUVOK4LZAudioProcessor& processor, const std::vector<float>& input, int blockSize)
{
    std::vector<float> output(input.size());
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    for (size_t start = 0; start < input.size(); start += (size_t) blockSize)
    {
        const int count = (int) juce::jmin((size_t) blockSize, input.size() - start);
        buffer.setSize(2, count, false, false, true);
        for (int i = 0; i < count; ++i)
            buffer.setSample(0, i, input[start + (size_t) i]), buffer.setSample(1, i, input[start + (size_t) i]);
        processor.processBlock(buffer, midi);
        for (int i = 0; i < count; ++i)
            output[start + (size_t) i] = buffer.getSample(0, i);
    }
    return output;
}

// Delay of a steady sine in samples, resolved around the reported latency.
double phaseDelay(const std::vector<float>& in, const std::vector<float>& out, double hz, double rate, int reported)
{
    double inI = 0, inQ = 0, outI = 0, outQ = 0;
    const size_t from = in.size() / 2;
    for (size_t i = from; i < in.size(); ++i)
    {
        const double w = juce::MathConstants<double>::twoPi * hz * (double) i / rate;
        inI += in[i] * std::cos(w);
        inQ += in[i] * std::sin(w);
        outI += out[i] * std::cos(w);
        outQ += out[i] * std::sin(w);
    }
    const double phase = std::atan2(outQ, outI) - std::atan2(inQ, inI);
    const double period = rate / hz;
    double delay = phase / juce::MathConstants<double>::twoPi * period;
    while (delay < reported - period / 2)
        delay += period;
    while (delay > reported + period / 2)
        delay -= period;
    return delay;
}
}

int main()
{
    std::cout << std::unitbuf;
    juce::ScopedJuceInitialiser_GUI juce;
    auto owner = std::make_unique<M4NUVOK4LZAudioProcessor>();
    auto& processor = *owner;

    for (int eqState = 0; eqState < 2; ++eqState)
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        flatten(processor);
        setParam(processor, "eqModuleOn", (float) eqState);
        processor.prepareToPlay(rate, 512);
        const int reported = processor.getLatencySamples();
        double worst = 0.0;
        std::cout << "latency eq " << eqState << " rate " << rate << " reported " << reported;
        for (double hz : { 50.0, 100.0, 1000.0, 5000.0 })
        {
            processor.prepareToPlay(rate, 512);
            std::vector<float> input((size_t) rate * 2);
            for (size_t i = 0; i < input.size(); ++i)
                input[i] = 0.25f * (float) std::sin(juce::MathConstants<double>::twoPi * hz * (double) i / rate);
            const auto output = run(processor, input, 512);
            const double delay = phaseDelay(input, output, hz, rate, reported);
            worst = juce::jmax(worst, std::abs(delay - reported));
            std::cout << " | " << hz << " Hz " << delay;
        }
        std::cout << "\n";
        report(worst < 0.5, "latency within half a sample at " + juce::String(rate) + " (worst " + juce::String(worst, 3) + ")");
    }

    {
        const double rate = 48000.0;
        bool ok = true;
        for (bool turnOn : { false, true })
        {
            flatten(processor);
            setParam(processor, "deEssOn", turnOn ? 0.0f : 1.0f);
            processor.prepareToPlay(rate, 256);
            std::vector<float> input(48128);
            for (size_t i = 0; i < input.size(); ++i)
                input[i] = 0.5f * (float) std::sin(juce::MathConstants<double>::twoPi * 200.0 * (double) i / rate);
            std::vector<float> output(input.size());
            juce::AudioBuffer<float> buffer(2, 256);
            juce::MidiBuffer midi;
            for (size_t start = 0; start < input.size(); start += 256)
            {
                if (start == 24000)
                    setParam(processor, "deEssOn", turnOn ? 1.0f : 0.0f);
                for (int i = 0; i < 256; ++i)
                    buffer.setSample(0, i, input[start + (size_t) i]), buffer.setSample(1, i, input[start + (size_t) i]);
                processor.processBlock(buffer, midi);
                for (int i = 0; i < 256; ++i)
                    output[start + (size_t) i] = buffer.getSample(0, i);
            }
            float natural = 0.0f, around = 0.0f;
            for (size_t i = 12000; i < 22000; ++i)
                natural = juce::jmax(natural, std::abs(output[i] - output[i - 1]));
            for (size_t i = 23000; i < 30000; ++i)
                around = juce::jmax(around, std::abs(output[i] - output[i - 1]));
            std::cout << "deess " << (turnOn ? "on" : "off") << " step natural " << natural << " at switch " << around << "\n";
            ok = ok && around < natural * 1.05f;
        }
        report(ok, "de-esser on/off without discontinuity");
    }

    {
        const double rate = 48000.0;
        bool ok = true;
        for (float maxReduction : { 0.5f, 1.0f, 2.0f })
        {
            flatten(processor);
            setParam(processor, "clipOn", 1.0f);
            setParam(processor, "clipMaxReduction", maxReduction);
            setParam(processor, "limiterOn", 1.0f);
            processor.prepareToPlay(rate, 512);
            std::vector<float> input((size_t) (rate * 2));
            juce::Random random(7);
            for (size_t i = 0; i < input.size(); ++i)
            {
                const size_t phase = i % 12000;
                const float hit = phase < 480 ? std::exp(-(float) phase / 90.0f) * 2.0f : 0.0f;
                input[i] = hit * (random.nextFloat() * 2.0f - 1.0f) + 0.05f * (float) std::sin(0.03 * (double) i);
            }
            juce::AudioBuffer<float> buffer(2, 512);
            juce::MidiBuffer midi;
            float worst = 0.0f;
            for (size_t start = 0; start + 512 <= input.size(); start += 512)
            {
                for (int i = 0; i < 512; ++i)
                    buffer.setSample(0, i, input[start + (size_t) i]), buffer.setSample(1, i, input[start + (size_t) i]);
                processor.processBlock(buffer, midi);
                worst = juce::jmin(worst, processor.clipReductionDb.load());
            }
            std::cout << "clip max " << maxReduction << " measured " << worst << "\n";
            ok = ok && std::abs(-worst - maxReduction) < 0.12f;
        }
        report(ok, "clipper reduction matches its setting");
    }

    {
        flatten(processor);
        setParam(processor, "compOn", 1.0f);
        setParam(processor, "limiterOn", 1.0f);
        setParam(processor, "clipOn", 1.0f);
        setParam(processor, "deEssOn", 1.0f);
        double load[2] {};
        double guiLoad = 0.0;
        for (int open = 0; open < 2; ++open)
        {
            processor.editorOpen.store(open == 1);
            processor.prepareToPlay(48000.0, 512);
            juce::AudioBuffer<float> buffer(2, 512);
            juce::MidiBuffer midi;
            const int blocks = 2000;
            double audioSeconds = 0.0, guiSeconds = 0.0;
            for (int block = 0; block < blocks; ++block)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.3f * (float) std::sin(0.13 * (double) (block * 512 + i));
                    buffer.setSample(0, i, s), buffer.setSample(1, i, s * 0.8f);
                }
                const auto begin = std::chrono::steady_clock::now();
                processor.processBlock(buffer, midi);
                const auto middle = std::chrono::steady_clock::now();
                if (open == 1 && block % 2 == 0)
                    processor.updateSpectrum();
                const auto end = std::chrono::steady_clock::now();
                audioSeconds += std::chrono::duration<double>(middle - begin).count();
                guiSeconds += std::chrono::duration<double>(end - middle).count();
            }
            const double realtime = blocks * 512.0 / 48000.0;
            load[open] = 100.0 * audioSeconds / realtime;
            if (open == 1)
                guiLoad = 100.0 * guiSeconds / realtime;
        }
        processor.editorOpen.store(false);
        std::cout << "cpu audio thread closed " << load[0] << " % open " << load[1]
                  << " % | analyzer on message thread " << guiLoad << " %\n";
        report(load[1] - load[0] < 1.0, "audio thread unaffected by open editor");
    }

    {
        bool ok = true;
        for (int side = 0; side < 2; ++side)
        {
            flatten(processor);
            processor.editorOpen.store(true);
            processor.prepareToPlay(48000.0, 512);
            juce::AudioBuffer<float> buffer(2, 512);
            juce::MidiBuffer midi;
            for (int block = 0; block < 120; ++block)
            {
                buffer.clear();
                for (int i = 0; i < 512; ++i)
                    buffer.setSample(side, i, 0.5f * (float) std::sin(juce::MathConstants<double>::twoPi * 1000.0 * (double) (block * 512 + i) / 48000.0));
                processor.processBlock(buffer, midi);
                processor.updateSpectrum();
            }
            float best = -100.0f;
            for (auto& band : processor.spectrumDb)
                best = juce::jmax(best, band.load());
            std::cout << "spectrum one-sided " << (side == 0 ? "left" : "right") << " 1 kHz -6 dB read " << best << "\n";
            ok = ok && std::abs(best + 6.0206f) < 0.05f;
        }
        processor.editorOpen.store(false);
        report(ok, "analyzer separates left and right exactly");
    }

    std::cout << "failures " << failures << "\n";
    return failures == 0 ? 0 : 1;
}
