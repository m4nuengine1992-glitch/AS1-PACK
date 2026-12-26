#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M VOK4LZ"
#endif
#include "../Source/PluginProcessor.h"
#include <cmath>
#include <iostream>
#include <memory>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace
{
void setParam(M4NUVOK4LZAudioProcessor& processor, const juce::String& id, float value)
{
    if (auto* parameter = processor.parameters.getParameter(id))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

float rms(const juce::AudioBuffer<float>& buffer, int start)
{
    double sum = 0.0;
    const int count = juce::jmax(1, buffer.getNumSamples() - start);
    for (int i = start; i < buffer.getNumSamples(); ++i)
    {
        const float sample = buffer.getSample(0, i);
        sum += (double) sample * (double) sample;
    }
    return (float) std::sqrt(sum / (double) count);
}

float goertzel(const juce::AudioBuffer<float>& buffer, int start, double sampleRate, double hz)
{
    const int count = buffer.getNumSamples() - start;
    const double omega = 2.0 * juce::MathConstants<double>::pi * hz / sampleRate;
    const double coeff = 2.0 * std::cos(omega);
    double s0 = 0.0, s1 = 0.0, s2 = 0.0;
    for (int i = 0; i < count; ++i)
    {
        s0 = buffer.getSample(0, start + i) + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    const double real = s1 - s2 * std::cos(omega);
    const double imag = s2 * std::sin(omega);
    return (float) (2.0 * std::sqrt(real * real + imag * imag) / (double) count);
}

void fillSine(juce::AudioBuffer<float>& buffer, double sampleRate, float hz, float amplitude)
{
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const float t = (float) i / (float) sampleRate;
        const float sample = amplitude * std::sin(2.0f * juce::MathConstants<float>::pi * hz * t);
        buffer.setSample(0, i, sample);
        if (buffer.getNumChannels() > 1)
            buffer.setSample(1, i, sample);
    }
}

void processAll(M4NUVOK4LZAudioProcessor& processor, juce::AudioBuffer<float>& buffer, int block)
{
    juce::MidiBuffer midi;
    int offset = 0;
    while (offset < buffer.getNumSamples())
    {
        const int count = juce::jmin(block, buffer.getNumSamples() - offset);
        juce::AudioBuffer<float> slice(buffer.getArrayOfWritePointers(), buffer.getNumChannels(), offset, count);
        processor.processBlock(slice, midi);
        processor.updateSpectrum();
        offset += count;
    }
}

void neutralChain(M4NUVOK4LZAudioProcessor& processor)
{
    setParam(processor, "gateOn", 0.0f);
    setParam(processor, "deEssOn", 0.0f);
    setParam(processor, "eqModuleOn", 1.0f);
    for (int band = 1; band <= 6; ++band)
    {
        setParam(processor, "eq" + juce::String(band) + "Gain", 0.0f);
        setParam(processor, "eq" + juce::String(band) + "On", 1.0f);
        setParam(processor, "eq" + juce::String(band) + "Type", 0.0f);
    }
    setParam(processor, "compOn", 1.0f);
    setParam(processor, "compRatio", 1.0f);
    setParam(processor, "compThreshold", 0.0f);
    setParam(processor, "compMakeup", 0.0f);
    setParam(processor, "satOn", 1.0f);
    setParam(processor, "satMix", 0.0f);
    setParam(processor, "satDrive", 0.0f);
    setParam(processor, "clipOn", 0.0f);
    setParam(processor, "limiterOn", 0.0f);
    setParam(processor, "imageOn", 0.0f);
    setParam(processor, "inputGain", 0.0f);
    setParam(processor, "outputLevel", 0.0f);
    setParam(processor, "chainMix", 100.0f);
    setParam(processor, "monitorMode", 0.0f);
    setParam(processor, "globalBypass", 0.0f);
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    constexpr double sampleRate = 48000.0;
    constexpr int block = 256;
    constexpr int samples = 48000;
    auto processorOwner = std::make_unique<M4NUVOK4LZAudioProcessor>();
    auto& processor = *processorOwner;
    processor.prepareToPlay(sampleRate, block);
    neutralChain(processor);

    juce::AudioBuffer<float> tone(2, samples);
    fillSine(tone, sampleRate, 1000.0f, 0.25f);
    auto processed = tone;
    processAll(processor, processed, block);
    const int latency = processor.getLatencySamples();
    const int start = juce::jlimit(0, samples - 8000, latency + 4000);
    const float fundamental = goertzel(processed, start, sampleRate, 1000.0);
    float harmonicPower = 0.0f;
    for (int harmonic = 2; harmonic <= 8; ++harmonic)
    {
        const float magnitude = goertzel(processed, start, sampleRate, 1000.0 * harmonic);
        harmonicPower += magnitude * magnitude;
    }
    const float thd = fundamental > 1.0e-6f ? std::sqrt(harmonicPower) / fundamental : 1.0f;
    const float levelRatio = rms(processed, start) / juce::jmax(1.0e-6f, rms(tone, start));

    processor.prepareToPlay(sampleRate, block);
    neutralChain(processor);
    setParam(processor, "satMix", 100.0f);
    setParam(processor, "satDrive", 12.0f);
    setParam(processor, "satType", 3.0f);
    juce::AudioBuffer<float> driven(2, samples);
    fillSine(driven, sampleRate, 9000.0f, 0.4f);
    processAll(processor, driven, block);
    const float alias = goertzel(driven, start, sampleRate, 21000.0);
    const float drivenFundamental = goertzel(driven, start, sampleRate, 9000.0);
    const float aliasRatio = alias / juce::jmax(1.0e-6f, drivenFundamental);

    processor.prepareToPlay(sampleRate, block);
    neutralChain(processor);
    setParam(processor, "compOn", 1.0f);
    setParam(processor, "compRatio", 4.0f);
    setParam(processor, "compThreshold", -18.0f);
    setParam(processor, "compKnee", 6.0f);
    setParam(processor, "compDetect", 2.0f);
    juce::AudioBuffer<float> compressed(2, samples);
    fillSine(compressed, sampleRate, 220.0f, 0.5f);
    processAll(processor, compressed, block);
    const float compressedRatio = rms(compressed, start) / 0.5f;
    const float reduction = processor.reductionDb.load();

    processor.prepareToPlay(sampleRate, block);
    neutralChain(processor);
    juce::AudioBuffer<float> silence(2, samples);
    silence.clear();
    processAll(processor, silence, block);
    const float noise = rms(silence, start);

    setParam(processor, "limiterOn", 0.0f);
    processor.prepareToPlay(sampleRate, block);
    neutralChain(processor);
    const int transientLatency = processor.getLatencySamples();
    juce::AudioBuffer<float> transient(2, 2048);
    transient.clear();
    transient.setSample(0, 64, 0.8f);
    transient.setSample(1, 64, 0.8f);
    processAll(processor, transient, 64);
    float peak = 0.0f;
    int peakIndex = 0;
    for (int i = 0; i < transient.getNumSamples(); ++i)
    {
        const float magnitude = std::abs(transient.getSample(0, i));
        if (magnitude > peak)
        {
            peak = magnitude;
            peakIndex = i;
        }
    }

    juce::MemoryBlock state;
    processor.getStateInformation(state);
    setParam(processor, "compThreshold", -30.0f);
    processor.setStateInformation(state.getData(), (int) state.getSize());
    const float restoredThreshold = processor.parameters.getRawParameterValue("compThreshold")->load();
    const bool idsStable = processor.parameters.getParameter("gateOn") != nullptr
        && processor.parameters.getParameter("deEssFreq") != nullptr
        && processor.parameters.getParameter("compKnee") != nullptr
        && processor.parameters.getParameter("chainMix") != nullptr
        && processor.parameters.getParameter("satType") != nullptr
        && processor.parameters.getParameter("gateLookahead") != nullptr
        && processor.parameters.getParameter("compTransient") != nullptr
        && processor.parameters.getParameter("deEssWide") != nullptr
        && processor.parameters.getParameter("delayOn") != nullptr
        && processor.parameters.getParameter("reverbOn") != nullptr
        && processor.parameters.getParameter("imageWidth") != nullptr;

    processor.prepareToPlay(sampleRate, block);
    neutralChain(processor);
    setParam(processor, "inputGain", 6.0f);
    juce::AudioBuffer<float> automated(2, samples);
    fillSine(automated, sampleRate, 440.0f, 0.1f);
    processAll(processor, automated, block);
    juce::AudioBuffer<float> dryGain(2, samples);
    fillSine(dryGain, sampleRate, 440.0f, 0.1f);
    const float automatedRatio = rms(automated, start) / juce::jmax(1.0e-6f, rms(dryGain, start));

    processor.prepareToPlay(sampleRate, block);
    neutralChain(processor);
    juce::AudioBuffer<float> cpuBuffer(2, block);
    fillSine(cpuBuffer, sampleRate, 440.0f, 0.2f);
    juce::MidiBuffer midi;
    const auto cpuStart = juce::Time::getMillisecondCounterHiRes();
    constexpr int cpuBlocks = 2000;
    for (int i = 0; i < cpuBlocks; ++i)
        processor.processBlock(cpuBuffer, midi);
    const double cpuMs = juce::Time::getMillisecondCounterHiRes() - cpuStart;
    const double audioMs = 1000.0 * (double) cpuBlocks * (double) block / sampleRate;
    const double cpuPercent = 100.0 * cpuMs / audioMs;

    juce::AudioBuffer<float> big(2, 9000);
    fillSine(big, sampleRate, 330.0f, 0.1f);
    bool bigFinite = true;
    processor.processBlock(big, midi);
    for (int i = 0; i < big.getNumSamples(); ++i)
        bigFinite = bigFinite && std::isfinite(big.getSample(0, i));

    setParam(processor, "eq3Freq", 1733.0f);
    setParam(processor, "deEssFreq", 8750.0f);
    setParam(processor, "gateScFreq", 175.0f);
    setParam(processor, "compScFreq", 135.0f);
    setParam(processor, "satType", 6.0f);
    setParam(processor, "monitorMode", 2.0f);
    setParam(processor, "ditherMode", 3.0f);
    const bool saved = processor.saveUserPreset("Probe Preset");
    setParam(processor, "outputLevel", -6.0f);
    setParam(processor, "eq3Freq", 300.0f);
    setParam(processor, "deEssFreq", 2500.0f);
    setParam(processor, "gateScFreq", 20.0f);
    setParam(processor, "compScFreq", 20.0f);
    setParam(processor, "satType", 0.0f);
    setParam(processor, "monitorMode", 0.0f);
    setParam(processor, "ditherMode", 0.0f);
    const bool loaded = processor.loadUserPreset("Probe Preset");
    const float loadedOutput = processor.parameters.getRawParameterValue("outputLevel")->load();
    const bool presetRangesOk =
        std::abs(processor.parameters.getRawParameterValue("eq3Freq")->load() - 1733.0f) < 2.0f
        && std::abs(processor.parameters.getRawParameterValue("deEssFreq")->load() - 8750.0f) < 2.0f
        && std::abs(processor.parameters.getRawParameterValue("gateScFreq")->load() - 175.0f) < 2.0f
        && std::abs(processor.parameters.getRawParameterValue("compScFreq")->load() - 135.0f) < 2.0f
        && std::abs(processor.parameters.getRawParameterValue("satType")->load() - 6.0f) < 0.01f
        && std::abs(processor.parameters.getRawParameterValue("monitorMode")->load() - 2.0f) < 0.01f
        && std::abs(processor.parameters.getRawParameterValue("ditherMode")->load() - 3.0f) < 0.01f;
    const bool deleted = processor.deleteUserPreset("Probe Preset");

    std::cout << "latency samples " << latency << "\n";
    std::cout << "neutral thd " << thd << " level ratio " << levelRatio << "\n";
    std::cout << "soft clip alias ratio " << aliasRatio << "\n";
    std::cout << "compressor ratio " << compressedRatio << " reduction db " << reduction << "\n";
    std::cout << "silence rms " << noise << "\n";
    std::cout << "transient peak " << peak << " at " << peakIndex << " expected " << (64 + transientLatency) << "\n";
    std::cout << "restored threshold " << restoredThreshold << "\n";
    std::cout << "input gain ratio " << automatedRatio << "\n";
    std::cout << "cpu percent " << cpuPercent << "\n";
    std::cout << "large block finite " << (bigFinite ? 1 : 0) << "\n";
    std::cout << "preset save/load/delete " << saved << loaded << deleted << " output " << loadedOutput
              << " ranges " << (presetRangesOk ? 1 : 0) << "\n";

    const bool thdOk = thd < 0.02f && levelRatio > 0.85f && levelRatio < 1.15f;
    const bool aliasOk = aliasRatio < 0.08f;
    const bool dynamicsOk = reduction > 1.0f && compressedRatio < 0.95f;
    const bool noiseOk = noise < 1.0e-4f;
    const bool transientOk = peak > 0.2f && std::abs(peakIndex - (64 + transientLatency)) < 8;
    const bool stateOk = std::abs(restoredThreshold) < 0.05f && idsStable;
    const bool automationOk = automatedRatio > 1.7f && automatedRatio < 2.3f;
    const bool cpuOk = cpuPercent < 40.0;
    const bool blockOk = bigFinite;
    const bool presetOk = saved && loaded && deleted && presetRangesOk && std::abs(loadedOutput) < 0.05f;

    bool ratesOk = true;
    for (double rate : { 44100.0, 96000.0, 192000.0 })
    {
        processor.prepareToPlay(rate, 256);
        neutralChain(processor);
        juce::AudioBuffer<float> rateTone(2, 4096);
        fillSine(rateTone, rate, 1000.0f, 0.2f);
        processAll(processor, rateTone, 256);
        bool finite = processor.getLatencySamples() > 0;
        for (int i = 0; i < rateTone.getNumSamples(); ++i)
            finite = finite && std::isfinite(rateTone.getSample(0, i));
        ratesOk = ratesOk && finite;
        std::cout << "rate " << rate << " latency " << processor.getLatencySamples()
                  << " finite " << (finite ? 1 : 0) << "\n";
    }

    processor.prepareToPlay(sampleRate, block);
    neutralChain(processor);
    setParam(processor, "limiterOn", 1.0f);
    setParam(processor, "limiterCeiling", -6.0f);
    setParam(processor, "clipOn", 0.0f);
    juce::AudioBuffer<float> limited(2, samples);
    fillSine(limited, sampleRate, 1000.0f, 0.9f);
    processAll(processor, limited, block);
    float limitedPeak = 0.0f;
    for (int i = start; i < samples; ++i)
        limitedPeak = juce::jmax(limitedPeak, std::abs(limited.getSample(0, i)));
    const float ceilingLin = juce::Decibels::decibelsToGain(-6.0f);

    processor.prepareToPlay(sampleRate, block);
    neutralChain(processor);
    setParam(processor, "delayOn", 1.0f);
    setParam(processor, "delayMix", 100.0f);
    setParam(processor, "delayTime", 20.0f);
    setParam(processor, "delayFeedback", 0.0f);
    setParam(processor, "delayDuck", 0.0f);
    std::cout << "delay params "
              << "on=" << processor.parameters.getRawParameterValue("delayOn")->load()
              << " mix=" << processor.parameters.getRawParameterValue("delayMix")->load()
              << " time=" << processor.parameters.getRawParameterValue("delayTime")->load()
              << " feedback=" << processor.parameters.getRawParameterValue("delayFeedback")->load()
              << " duck=" << processor.parameters.getRawParameterValue("delayDuck")->load()
              << "\n";
    juce::AudioBuffer<float> delayed(2, 4096);
    delayed.clear();
    delayed.setSample(0, 64, 0.7f);
    delayed.setSample(1, 64, 0.7f);
    processAll(processor, delayed, 64);
    float delayPeak = 0.0f;
    int delayIndex = 0;
    float globalDelayPeak = 0.0f;
    int globalDelayIndex = 0;
    for (int i = 0; i < delayed.getNumSamples(); ++i)
    {
        const float magnitude = std::abs(delayed.getSample(0, i));
        if (magnitude > globalDelayPeak)
        {
            globalDelayPeak = magnitude;
            globalDelayIndex = i;
        }
    }
    std::cout << "delay global peak " << globalDelayPeak
              << " at " << globalDelayIndex << "\n";    const int delayLatency = processor.getLatencySamples();
    const int delaySearch = 64 + delayLatency + (int) std::lround(0.020 * sampleRate);
    for (int i = juce::jmax(0, delaySearch - 32); i < juce::jmin(delayed.getNumSamples(), delaySearch + 64); ++i)
    {
        const float magnitude = std::abs(delayed.getSample(0, i));
        if (magnitude > delayPeak)
        {
            delayPeak = magnitude;
            delayIndex = i;
        }
    }

    processor.prepareToPlay(sampleRate, block);
    neutralChain(processor);
    setParam(processor, "reverbOn", 1.0f);
    setParam(processor, "reverbMix", 100.0f);
    setParam(processor, "reverbDecay", 1.2f);
    juce::AudioBuffer<float> reverbed(2, 24000);
    reverbed.clear();
    reverbed.setSample(0, 64, 0.7f);
    reverbed.setSample(1, 64, 0.7f);
    processAll(processor, reverbed, 64);
    const float reverbTail = rms(reverbed, 64 + latency + 2000);

    bool satModesFinite = true;
    float satModeThd[8] {};
    for (int mode = 0; mode < 8; ++mode)
    {
        processor.prepareToPlay(sampleRate, block);
        neutralChain(processor);
        setParam(processor, "satMix", 100.0f);
        setParam(processor, "satDrive", 8.0f);
        setParam(processor, "satType", (float) mode);
        juce::AudioBuffer<float> satTone(2, samples);
        fillSine(satTone, sampleRate, 1000.0f, 0.35f);
        processAll(processor, satTone, block);
        const float fund = goertzel(satTone, start, sampleRate, 1000.0);
        float harm = 0.0f;
        for (int harmonic = 2; harmonic <= 8; ++harmonic)
        {
            const float magnitude = goertzel(satTone, start, sampleRate, 1000.0 * harmonic);
            harm += magnitude * magnitude;
        }
        satModeThd[mode] = fund > 1.0e-6f ? std::sqrt(harm) / fund : 1.0f;
        for (int i = 0; i < samples; ++i)
            satModesFinite = satModesFinite && std::isfinite(satTone.getSample(0, i));
    }

    processor.prepareToPlay(sampleRate, block);
    neutralChain(processor);
    setParam(processor, "delayOn", 0.0f);
    setParam(processor, "reverbOn", 0.0f);
    setParam(processor, "eq3Freq", 1000.0f);
    setParam(processor, "eq3Gain", 6.0f);
    setParam(processor, "eq3Q", 1.0f);
    setParam(processor, "eq3Type", 0.0f);
    juce::AudioBuffer<float> eqTone(2, samples);
    fillSine(eqTone, sampleRate, 1000.0f, 0.2f);
    processAll(processor, eqTone, block);
    const float eqOut = rms(eqTone, start);
    const float eqRatio = eqOut / 0.2f * std::sqrt(2.0f);
    const auto eqBell = EqResponse::makePeak(sampleRate, 1000.0, 1.0, 6.0);
    const float eqExpected = (float) std::pow(10.0, EqResponse::magnitudeDb(eqBell, 1000.0, sampleRate) / 20.0);
    auto predictedDb = [&](float hz)
    {
        double db = 0.0;
        const float freqs[6] { 60.0f, 250.0f, 1000.0f, 3500.0f, 8000.0f, 12000.0f };
        for (int band = 0; band < 6; ++band)
        {
            const float gain = band == 2 ? 6.0f : 0.0f;
            const float q = band == 2 ? 1.0f : 0.70f;
            db += EqResponse::magnitudeDb(EqResponse::makeBand(0, sampleRate, freqs[band], q, gain), hz, sampleRate);
        }
        return (float) db;
    };
    auto measuredDb = [&](float hz)
    {
        processor.prepareToPlay(sampleRate, block);
        neutralChain(processor);
        setParam(processor, "delayOn", 0.0f);
        setParam(processor, "reverbOn", 0.0f);
        setParam(processor, "eq3Freq", 1000.0f);
        setParam(processor, "eq3Gain", 6.0f);
        setParam(processor, "eq3Q", 1.0f);
        setParam(processor, "eq3Type", 0.0f);
        juce::AudioBuffer<float> toneAt(2, samples);
        fillSine(toneAt, sampleRate, hz, 0.2f);
        processAll(processor, toneAt, block);
        const float ratio = rms(toneAt, start) / (0.2f / std::sqrt(2.0f));
        return 20.0f * std::log10(juce::jmax(1.0e-6f, ratio));
    };
    const float eqDb500 = measuredDb(500.0f);
    const float eqDb1000 = measuredDb(1000.0f);
    const float eqDb2000 = measuredDb(2000.0f);
    const float eqErr500 = std::abs(eqDb500 - predictedDb(500.0f));
    const float eqErr1000 = std::abs(eqDb1000 - predictedDb(1000.0f));
    const float eqErr2000 = std::abs(eqDb2000 - predictedDb(2000.0f));

    processor.editorOpen.store(true, std::memory_order_relaxed);
    processor.prepareToPlay(sampleRate, block);
    neutralChain(processor);
    setParam(processor, "delayOn", 0.0f);
    setParam(processor, "reverbOn", 0.0f);
    processor.setAnalyzerWindow(4096);
    juce::AudioBuffer<float> fftTone(2, samples);
    fillSine(fftTone, sampleRate, 1000.0f, 0.4f);
    processAll(processor, fftTone, block);
    int fftPeakBand = 0;
    float fftPeakDb = -120.0f;
    for (int band = 0; band < M4NUVOK4LZAudioProcessor::spectrumBandCount; ++band)
    {
        const float db = processor.spectrumDb[(size_t) band].load(std::memory_order_relaxed);
        if (db > fftPeakDb)
        {
            fftPeakDb = db;
            fftPeakBand = band;
        }
    }
    const float fftHz = 20.0f * std::pow(1000.0f, ((float) fftPeakBand + 0.5f) / (float) M4NUVOK4LZAudioProcessor::spectrumBandCount);
    processor.setAnalyzerWindow(8192);
    processor.prepareToPlay(sampleRate, block);
    neutralChain(processor);
    setParam(processor, "delayOn", 0.0f);
    setParam(processor, "reverbOn", 0.0f);
    juce::AudioBuffer<float> fftTone8k(2, samples);
    fillSine(fftTone8k, sampleRate, 1000.0f, 0.4f);
    processAll(processor, fftTone8k, block);
    int fftPeakBand8k = 0;
    float fftPeakDb8k = -120.0f;
    for (int band = 0; band < M4NUVOK4LZAudioProcessor::spectrumBandCount; ++band)
    {
        const float db = processor.spectrumDb[(size_t) band].load(std::memory_order_relaxed);
        if (db > fftPeakDb8k)
        {
            fftPeakDb8k = db;
            fftPeakBand8k = band;
        }
    }
    const float fftHz8k = 20.0f * std::pow(1000.0f, ((float) fftPeakBand8k + 0.5f) / (float) M4NUVOK4LZAudioProcessor::spectrumBandCount);
    processor.editorOpen.store(false, std::memory_order_relaxed);

    processor.prepareToPlay(sampleRate, block);
    const int latencyBefore = processor.getLatencySamples();
    setParam(processor, "limiterAttack", 8.0f);
    juce::AudioBuffer<float> latencyBlock(2, block);
    fillSine(latencyBlock, sampleRate, 440.0f, 0.1f);
    processor.processBlock(latencyBlock, midi);
   #if JUCE_WINDOWS
    const auto pumpUntil = juce::Time::getMillisecondCounter() + 120;
    while (juce::Time::getMillisecondCounter() < pumpUntil)
    {
        MSG message {};
        while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessage(&message);
        }
        juce::Thread::sleep(5);
    }
   #endif
    const int latencyAfter = processor.getLatencySamples();
    const bool latencyOk = latencyAfter > latencyBefore;
    const bool limiterOk = limitedPeak <= ceilingLin * 1.02f && limitedPeak > ceilingLin * 0.5f;
    const bool delayOk = delayPeak > 0.05f && std::abs(delayIndex - delaySearch) < 48;
    const bool reverbOk = reverbTail > 1.0e-4f;
    const bool eqCurveOk = std::abs(eqRatio - eqExpected) < 0.12f
        && eqErr500 < 0.35f && eqErr1000 < 0.35f && eqErr2000 < 0.35f;
    const bool fftOk = fftPeakDb > -24.0f && fftHz > 850.0f && fftHz < 1200.0f
        && fftPeakDb8k > -24.0f && fftHz8k > 850.0f && fftHz8k < 1200.0f;
    bool satOk = satModesFinite;
    for (int mode = 0; mode < 8; ++mode)
        satOk = satOk && satModeThd[mode] > thd * 4.0f && satModeThd[mode] < 0.8f;
    std::cout << "latency change " << latencyBefore << " -> " << latencyAfter << "\n";
    std::cout << "limiter peak " << limitedPeak << " ceiling " << ceilingLin << "\n";
    std::cout << "delay peak " << delayPeak << " at " << delayIndex << " expected near " << delaySearch << "\n";
    std::cout << "reverb tail rms " << reverbTail << "\n";
    std::cout << "eq curve ratio " << eqRatio << " expected " << eqExpected << "\n";
    std::cout << "eq dsp 500 " << eqDb500 << " pred " << predictedDb(500.0f) << " err " << eqErr500 << "\n";
    std::cout << "eq dsp 1000 " << eqDb1000 << " pred " << predictedDb(1000.0f) << " err " << eqErr1000 << "\n";
    std::cout << "eq dsp 2000 " << eqDb2000 << " pred " << predictedDb(2000.0f) << " err " << eqErr2000 << "\n";
    std::cout << "fft peak band " << fftPeakBand << " hz " << fftHz << " db " << fftPeakDb << "\n";
    std::cout << "fft 8k peak band " << fftPeakBand8k << " hz " << fftHz8k << " db " << fftPeakDb8k << "\n";
    for (int mode = 0; mode < 8; ++mode)
        std::cout << "sat mode " << mode << " thd " << satModeThd[mode] << "\n";

    std::cout << (thdOk ? "THD PASS" : "THD FAIL") << "\n";
    std::cout << (aliasOk ? "ALIAS PASS" : "ALIAS FAIL") << "\n";
    std::cout << (dynamicsOk ? "DYNAMICS PASS" : "DYNAMICS FAIL") << "\n";
    std::cout << (noiseOk ? "NOISE PASS" : "NOISE FAIL") << "\n";
    std::cout << (transientOk ? "TRANSIENT PASS" : "TRANSIENT FAIL") << "\n";
    std::cout << (stateOk ? "STATE PASS" : "STATE FAIL") << "\n";
    std::cout << (automationOk ? "AUTOMATION PASS" : "AUTOMATION FAIL") << "\n";
    std::cout << (cpuOk ? "CPU PASS" : "CPU FAIL") << "\n";
    std::cout << (blockOk ? "BLOCK PASS" : "BLOCK FAIL") << "\n";
    std::cout << (presetOk ? "PRESET PASS" : "PRESET FAIL") << "\n";
    std::cout << (ratesOk ? "RATES PASS" : "RATES FAIL") << "\n";
    std::cout << (latencyOk ? "LATENCY PASS" : "LATENCY FAIL") << "\n";
    std::cout << (limiterOk ? "LIMITER PASS" : "LIMITER FAIL") << "\n";
    std::cout << (delayOk ? "DELAY PASS" : "DELAY FAIL") << "\n";
    std::cout << (reverbOk ? "REVERB PASS" : "REVERB FAIL") << "\n";
    std::cout << (satOk ? "SAT PASS" : "SAT FAIL") << "\n";
    std::cout << (eqCurveOk ? "EQCURVE PASS" : "EQCURVE FAIL") << "\n";
    std::cout << (fftOk ? "FFT PASS" : "FFT FAIL") << "\n";

    const bool ok = thdOk && aliasOk && dynamicsOk && noiseOk && transientOk && stateOk && automationOk && cpuOk && blockOk && presetOk && ratesOk && latencyOk && limiterOk && delayOk && reverbOk && satOk && eqCurveOk && fftOk;
    return ok ? 0 : 1;
}


