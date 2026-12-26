#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M VOK4LZ"
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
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
    setParam(processor, "inputGainRight", 0.0f);
    setParam(processor, "outputLevel", 0.0f);
    setParam(processor, "outputGainRight", 0.0f);
    setParam(processor, "ditherMode", 0.0f);
    setParam(processor, "limiterCeiling", -1.0f);
    setParam(processor, "limiterAttack", 1.0f);
    setParam(processor, "limiterAutoRelease", 1.0f);
    for (int band = 1; band <= 6; ++band)
    {
        setParam(processor, "eq" + juce::String(band) + "Gain", 0.0f);
        setParam(processor, "eq" + juce::String(band) + "On", 1.0f);
        setParam(processor, "eq" + juce::String(band) + "Mode", 0.0f);
        setParam(processor, "eq" + juce::String(band) + "Type", 0.0f);
    }
}

void fail(const juce::String& text)
{
    ++failures;
    std::cout << "FAIL " << text << "\n";
}

void pass(const juce::String& text)
{
    std::cout << "PASS " << text << "\n";
}

bool finiteBuffer(const juce::AudioBuffer<float>& buffer)
{
    for (int c = 0; c < buffer.getNumChannels(); ++c)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            if (! std::isfinite(buffer.getSample(c, i)))
                return false;
    return true;
}

float bufferPeak(const juce::AudioBuffer<float>& buffer)
{
    float peak = 0.0f;
    for (int c = 0; c < buffer.getNumChannels(); ++c)
        peak = juce::jmax(peak, buffer.getMagnitude(c, 0, buffer.getNumSamples()));
    return peak;
}

void fillTone(juce::AudioBuffer<float>& buffer, double sampleRate, int cursor, float hz, float amplitude, float rightScale = 1.0f)
{
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const float t = (float) ((cursor + i) / sampleRate);
        const float sample = amplitude * std::sin(2.0f * juce::MathConstants<float>::pi * hz * t);
        buffer.setSample(0, i, sample);
        if (buffer.getNumChannels() > 1)
            buffer.setSample(1, i, sample * rightScale);
    }
}

double bench(M4NUVOK4LZAudioProcessor& processor, double sampleRate, int blockSize, int blocks, bool heavy)
{
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    flatten(processor);
    if (heavy)
    {
        setParam(processor, "compOn", 1.0f);
        setParam(processor, "satOn", 1.0f);
        setParam(processor, "satMix", 100.0f);
        setParam(processor, "satDrive", 8.0f);
        setParam(processor, "imageOn", 1.0f);
        setParam(processor, "imageWidth", 140.0f);
        setParam(processor, "imageBass", 80.0f);
        setParam(processor, "limiterOn", 1.0f);
        setParam(processor, "outputLevel", 4.0f);
        setParam(processor, "eq3Gain", 6.0f);
    }
    processor.prepareToPlay(sampleRate, blockSize);
    for (int block = 0; block < 24; ++block)
    {
        fillTone(buffer, sampleRate, block * blockSize, 997.0f, 0.35f, 0.82f);
        processor.processBlock(buffer, midi);
    }
    const auto start = std::chrono::steady_clock::now();
    for (int block = 0; block < blocks; ++block)
    {
        fillTone(buffer, sampleRate, (24 + block) * blockSize, 997.0f, 0.35f, 0.82f);
        processor.processBlock(buffer, midi);
    }
    const auto end = std::chrono::steady_clock::now();
    const double seconds = std::chrono::duration<double>(end - start).count();
    const double audioSeconds = (double) blocks * (double) blockSize / sampleRate;
    return 100.0 * seconds / audioSeconds;
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto owner = std::make_unique<M4NUVOK4LZAudioProcessor>();
    auto& processor = *owner;
    juce::MidiBuffer midi;

    std::cout << "engine check start\n";

    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        for (int blockSize : { 64, 512, 2048 })
        {
            flatten(processor);
            processor.prepareToPlay(rate, blockSize);
            juce::AudioBuffer<float> buffer(2, blockSize);
            int found = -1;
            int cursor = 0;
            const int blocks = juce::jmax(8, (processor.getLatencySamples() / blockSize) + 4);
            for (int block = 0; block < blocks && found < 0; ++block)
            {
                buffer.clear();
                if (block == 0)
                {
                    buffer.setSample(0, 0, 0.5f);
                    buffer.setSample(1, 0, 0.5f);
                }
                processor.processBlock(buffer, midi);
                if (! finiteBuffer(buffer))
                    fail("impulse non-finite rate " + juce::String(rate) + " block " + juce::String(blockSize));
                for (int i = 0; i < blockSize; ++i)
                    if (found < 0 && std::abs(buffer.getSample(0, i)) > 0.02f)
                        found = cursor + i;
                cursor += blockSize;
            }
            const int reported = processor.getLatencySamples();
            std::cout << "latency rate " << rate << " block " << blockSize
                      << " reported " << reported << " impulse " << found << "\n";
            if (found < 0 || std::abs(found - reported) > 1)
                fail("latency mismatch rate " + juce::String(rate) + " block " + juce::String(blockSize));
        }
    }
    if (failures == 0)
        pass("latency matches impulse at 44.1/48/96 and blocks 64/512/2048");

    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    processor.editorOpen.store(true);
    juce::AudioBuffer<float> buffer(2, 512);
    const float tones[] = { 100.0f, 1000.0f, 8000.0f };
    const float levels[] = { -6.0f, -18.0f };
    float worstSpectrumError = 0.0f;
    for (float levelDb : levels)
    {
        for (float toneHz : tones)
        {
            const float amplitude = juce::Decibels::decibelsToGain(levelDb);
            for (int block = 0; block < 48; ++block)
            {
                fillTone(buffer, 48000.0, block * 512, toneHz, amplitude);
                processor.processBlock(buffer, midi);
                processor.updateSpectrum();
            }
            float bestDb = -72.0f;
            int bestBand = 0;
            for (int band = 0; band < M4NUVOK4LZAudioProcessor::spectrumBandCount; ++band)
            {
                const float value = processor.spectrumDb[(size_t) band].load();
                if (value > bestDb)
                {
                    bestDb = value;
                    bestBand = band;
                }
            }
            const float error = std::abs(bestDb - levelDb);
            worstSpectrumError = juce::jmax(worstSpectrumError, error);
            std::cout << "spectrum " << levelDb << " dB " << toneHz << " Hz read " << bestDb
                      << " band " << bestBand << " err " << error << "\n";
            if (error > 1.5f)
                fail("spectrum level " + juce::String(levelDb) + " Hz " + juce::String(toneHz));
        }
    }
    std::cout << "spectrum worst err " << worstSpectrumError << "\n";

    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    for (int block = 0; block < 400; ++block)
    {
        fillTone(buffer, 48000.0, block * 512, 1000.0f, 0.1f);
        processor.processBlock(buffer, midi);
    }
    const float lufsQuiet = processor.outputLufsS.load();
    for (int block = 0; block < 400; ++block)
    {
        fillTone(buffer, 48000.0, block * 512, 1000.0f, 0.2f);
        processor.processBlock(buffer, midi);
    }
    const float lufsLoud = processor.outputLufsS.load();
    std::cout << "lufs 0.1 " << lufsQuiet << " 0.2 " << lufsLoud << " delta " << (lufsLoud - lufsQuiet) << "\n";
    if (std::abs((lufsLoud - lufsQuiet) - 6.0206f) > 0.35f)
        fail("lufs delta");
    else
        pass("lufs follows level");

    flatten(processor);
    setParam(processor, "limiterOn", 1.0f);
    setParam(processor, "limiterCeiling", -1.0f);
    setParam(processor, "inputGain", 6.0f);
    setParam(processor, "clipOn", 0.0f);
    processor.prepareToPlay(48000.0, 512);
    float hotPeak = 0.0f;
    float hotTruePeak = -100.0f;
    for (int block = 0; block < 80; ++block)
    {
        fillTone(buffer, 48000.0, block * 512, 997.0f, 0.9f, 0.86f);
        processor.processBlock(buffer, midi);
        if (! finiteBuffer(buffer))
            fail("hot limiter non-finite");
        if (block >= 24)
        {
            hotPeak = juce::jmax(hotPeak, bufferPeak(buffer));
            hotTruePeak = juce::jmax(hotTruePeak, processor.outputTruePeakDb.load());
        }
    }
    const float hotPeakDb = juce::Decibels::gainToDecibels(hotPeak);
    std::cout << "ceiling hot sample " << hotPeakDb << " tp " << hotTruePeak
              << " clipOn param " << processor.parameters.getRawParameterValue("clipOn")->load()
              << " clipRed " << processor.clipReductionDb.load() << "\n";
    if (hotPeakDb > -0.98f)
        fail("sample ceiling exceeded");
    if (hotTruePeak > -0.85f)
        fail("true peak ceiling exceeded");
    if (processor.clipReductionDb.load() > -0.05f && hotPeakDb < -1.2f)
        std::cout << "note clip reduction idle on this tone\n";
    if (processor.parameters.getRawParameterValue("clipOn")->load() < 0.5f
        && processor.clipReductionDb.load() < -0.05f)
        pass("background clipper works with clipOn off");
    else if (processor.clipReductionDb.load() < -0.05f)
        pass("background clipper active");
    else
        std::cout << "note clipper reduction " << processor.clipReductionDb.load() << "\n";

    flatten(processor);
    setParam(processor, "limiterOn", 1.0f);
    setParam(processor, "limiterCeiling", -1.0f);
    setParam(processor, "inputGain", 8.0f);
    setParam(processor, "clipOn", 0.0f);
    processor.prepareToPlay(48000.0, 512);
    float ispPeak = 0.0f;
    float ispTrue = -100.0f;
    for (int block = 0; block < 80; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const int n = block * 512 + i;
            const float sample = ((n & 1) == 0 ? 0.95f : -0.95f);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
        }
        processor.processBlock(buffer, midi);
        if (block >= 24)
        {
            ispPeak = juce::jmax(ispPeak, bufferPeak(buffer));
            ispTrue = juce::jmax(ispTrue, processor.outputTruePeakDb.load());
        }
    }
    std::cout << "isp ceiling sample " << juce::Decibels::gainToDecibels(ispPeak)
              << " tp " << ispTrue << " clipRed " << processor.clipReductionDb.load() << "\n";
    if (juce::Decibels::gainToDecibels(ispPeak) > -0.98f || ispTrue > -0.80f)
        fail("isp ceiling");
    else
        pass("ceiling holds sample and true peak");

    flatten(processor);
    setParam(processor, "globalBypass", 1.0f);
    processor.prepareToPlay(48000.0, 512);
    const int latency = processor.getLatencySamples();
    std::vector<float> dry, wet;
    for (int block = 0; block < 32; ++block)
    {
        fillTone(buffer, 48000.0, block * 512, 997.0f, 0.25f, 0.8f);
        for (int i = 0; i < 512; ++i)
            dry.push_back(buffer.getSample(0, i));
        processor.processBlock(buffer, midi);
        for (int i = 0; i < 512; ++i)
            wet.push_back(buffer.getSample(0, i));
    }
    float bypassError = 0.0f;
    for (int i = latency + 512; i < (int) wet.size(); ++i)
        bypassError = juce::jmax(bypassError, std::abs(wet[(size_t) i] - dry[(size_t) (i - latency)]));
    std::cout << "bypass error " << bypassError << " latency " << latency << "\n";
    if (bypassError > 1.0e-6f)
        fail("bypass not transparent");
    else
        pass("bypass transparent at reported latency");

    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    std::vector<float> flatDry, flatWet;
    for (int block = 0; block < 32; ++block)
    {
        fillTone(buffer, 48000.0, block * 512, 1000.0f, 0.2f);
        for (int i = 0; i < 512; ++i)
            flatDry.push_back(buffer.getSample(0, i));
        processor.processBlock(buffer, midi);
        for (int i = 0; i < 512; ++i)
            flatWet.push_back(buffer.getSample(0, i));
    }
    double flatError = 0.0, flatWetPower = 0.0, flatDryPower = 0.0;
    int flatCount = 0;
    for (int i = latency + 1024; i < (int) flatWet.size(); ++i)
    {
        const double wetSample = flatWet[(size_t) i];
        const double drySample = flatDry[(size_t) (i - latency)];
        const double diff = wetSample - drySample;
        flatError += diff * diff;
        flatWetPower += wetSample * wetSample;
        flatDryPower += drySample * drySample;
        ++flatCount;
    }
    const float flatDb = juce::Decibels::gainToDecibels((float) std::sqrt(flatError / juce::jmax(1, flatCount)));
    const float flatLevel = juce::Decibels::gainToDecibels((float) std::sqrt(flatWetPower / juce::jmax(1, flatCount)))
        - juce::Decibels::gainToDecibels((float) std::sqrt(flatDryPower / juce::jmax(1, flatCount)));
    std::cout << "flat residual " << flatDb << " dB level " << flatLevel << " dB\n";
    if (std::abs(flatLevel) > 0.05f)
        fail("flat chain level");
    else
        pass("flat chain level within 0.05 dB");

    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    buffer.clear();
    for (int block = 0; block < 16; ++block)
        processor.processBlock(buffer, midi);
    std::cout << "silence peak " << bufferPeak(buffer)
              << " out " << processor.outputPeakDb[0].load()
              << " lufs " << processor.outputLufsS.load() << "\n";
    if (bufferPeak(buffer) > 1.0e-7f || ! finiteBuffer(buffer))
        fail("silence");
    else
        pass("silence stays silent");

    flatten(processor);
    processor.prepareToPlay(48000.0, 512);
    bool poisonFinite = true;
    for (int block = 0; block < 8; ++block)
    {
        fillTone(buffer, 48000.0, block * 512, 440.0f, 0.2f);
        if (block == 2)
        {
            buffer.setSample(0, 10, std::numeric_limits<float>::quiet_NaN());
            buffer.setSample(1, 11, std::numeric_limits<float>::infinity());
        }
        processor.processBlock(buffer, midi);
        if (block >= 4 && ! finiteBuffer(buffer))
            poisonFinite = false;
    }
    float recoveredPeak = 0.0f;
    for (int block = 0; block < 24; ++block)
    {
        fillTone(buffer, 48000.0, block * 512, 440.0f, 0.2f);
        processor.processBlock(buffer, midi);
        poisonFinite = poisonFinite && finiteBuffer(buffer);
        if (block >= 8)
            recoveredPeak = juce::jmax(recoveredPeak, bufferPeak(buffer));
    }
    std::cout << "nan recovery finite " << (int) poisonFinite
              << " peak " << juce::Decibels::gainToDecibels(recoveredPeak) << "\n";
    if (! poisonFinite || recoveredPeak < 0.05f)
        fail("nan/inf poison");
    else
        pass("nan/inf does not stick");

    flatten(processor);
    processor.prepareToPlay(48000.0, 64);
    juce::AudioBuffer<float> tiny(2, 64);
    bool tinyFinite = true;
    for (int block = 0; block < 200; ++block)
    {
        for (int i = 0; i < 64; ++i)
        {
            tiny.setSample(0, i, 1.0e-20f);
            tiny.setSample(1, i, -1.0e-20f);
        }
        processor.processBlock(tiny, midi);
        tinyFinite = tinyFinite && finiteBuffer(tiny);
    }
    if (! tinyFinite)
        fail("denormal block");
    else
        pass("denormal input stays finite");

    flatten(processor);
    processor.setPlayConfigDetails(1, 1, 48000.0, 512);
    processor.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> mono(1, 512);
    bool monoFinite = true;
    float monoPeak = 0.0f;
    for (int block = 0; block < 24; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) ((block * 512 + i) / 48000.0);
            mono.setSample(0, i, 0.2f * std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * t));
        }
        processor.processBlock(mono, midi);
        monoFinite = monoFinite && finiteBuffer(mono);
        if (block >= 8)
            monoPeak = juce::jmax(monoPeak, mono.getMagnitude(0, 512));
    }
    std::cout << "mono peak " << juce::Decibels::gainToDecibels(monoPeak) << "\n";
    if (! monoFinite || monoPeak < 0.05f)
        fail("mono");
    else
        pass("mono path");

    flatten(processor);
    processor.setPlayConfigDetails(2, 2, 48000.0, 512);
    processor.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> wide(2, 9000);
    fillTone(wide, 48000.0, 0, 500.0f, 0.2f);
    processor.processBlock(wide, midi);
    if (! finiteBuffer(wide))
        fail("oversized block");
    else
        pass("oversized block");

    juce::MemoryBlock state;
    processor.getStateInformation(state);
    setParam(processor, "limiterCeiling", -4.0f);
    processor.setStateInformation(state.getData(), (int) state.getSize());
    const float restored = processor.parameters.getRawParameterValue("limiterCeiling")->load();
    std::cout << "state ceiling " << restored << "\n";
    if (std::abs(restored + 1.0f) > 0.02f)
        fail("state restore");
    else
        pass("state restore");

    processor.editorOpen.store(false);
    const double closedFlat = bench(processor, 48000.0, 512, 600, false);
    const double closedHeavy = bench(processor, 48000.0, 512, 600, true);
    processor.editorOpen.store(true);
    const double openHeavy = bench(processor, 48000.0, 512, 400, true);
    processor.editorOpen.store(false);
    const double closed96 = bench(processor, 96000.0, 512, 400, true);
    const double closed64 = bench(processor, 48000.0, 64, 1200, true);
    flatten(processor);
    setParam(processor, "globalBypass", 1.0f);
    processor.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> bypassBuffer(2, 512);
    for (int block = 0; block < 24; ++block)
    {
        fillTone(bypassBuffer, 48000.0, block * 512, 997.0f, 0.35f);
        processor.processBlock(bypassBuffer, midi);
    }
    const auto bypassStart = std::chrono::steady_clock::now();
    for (int block = 0; block < 600; ++block)
    {
        fillTone(bypassBuffer, 48000.0, (24 + block) * 512, 997.0f, 0.35f);
        processor.processBlock(bypassBuffer, midi);
    }
    const auto bypassEnd = std::chrono::steady_clock::now();
    const double bypassLoad = 100.0 * std::chrono::duration<double>(bypassEnd - bypassStart).count()
        / (600.0 * 512.0 / 48000.0);

    std::cout << "cpu closed flat " << closedFlat << " %\n";
    std::cout << "cpu closed heavy " << closedHeavy << " %\n";
    std::cout << "cpu open heavy " << openHeavy << " %\n";
    std::cout << "cpu closed heavy 96k " << closed96 << " %\n";
    std::cout << "cpu closed heavy 64 " << closed64 << " %\n";
    std::cout << "cpu bypass " << bypassLoad << " %\n";

    if (closedHeavy > 25.0 || openHeavy > 40.0 || closed96 > 45.0)
        fail("cpu load high");
    else
        pass("cpu load within realtime margin");

    std::cout << "failures " << failures << "\n";
    return failures == 0 ? 0 : 1;
}
