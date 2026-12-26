// Pass/fail checks for the DSP faults fixed on 23.12.2026 (docs/DSP-FIXES-2026-12-23.md).
#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>

namespace
{
using Processor = M4NUMasterChannelAudioProcessor;
using Buffer = juce::AudioBuffer<float>;
constexpr double rate = 48000.0;
bool allPassed = true;

void check(const char* name, double value, double low, double high)
{
    const bool ok = std::isfinite(value) && value >= low && value <= high;
    std::printf("%-58s %10.4f  [%g .. %g]  %s\n", name, value, low, high, ok ? "PASS" : "FAIL");
    allPassed = allPassed && ok;
}

void set(Processor& p, const char* id, float value)
{
    auto* parameter = p.parameters.getParameter(id);
    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

// Only the named module is active, so each check isolates one stage.
std::unique_ptr<Processor> make(std::initializer_list<std::pair<const char*, float>> values, double sampleRate = rate)
{
    auto p = std::make_unique<Processor>();
    for (auto id : { "compOn", "eqModuleOn", "satOn", "imageOn", "clipOn", "limiterOn" })
        set(*p, id, 0.0f);
    for (const auto& [id, value] : values)
        set(*p, id, value);
    p->prepareToPlay(sampleRate, 512);
    return p;
}

Buffer run(Processor& p, const Buffer& input, const std::function<void(int)>& beforeBlock = {})
{
    Buffer output;
    output.makeCopyOf(input);
    juce::MidiBuffer midi;
    for (int start = 0; start < input.getNumSamples(); start += 512)
    {
        if (beforeBlock)
            beforeBlock(start);
        const int count = juce::jmin(512, input.getNumSamples() - start);
        float* channels[] { output.getWritePointer(0) + start, output.getWritePointer(1) + start };
        Buffer block(channels, 2, count);
        p.processBlock(block, midi);
    }
    return output;
}

Buffer make(int samples, const std::function<float(int, int)>& source)
{
    Buffer b(2, samples);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < samples; ++i)
            b.setSample(c, i, source(c, i));
    return b;
}

float sine(double hz, int i, double sampleRate = rate)
{
    return (float) std::sin(juce::MathConstants<double>::twoPi * hz * i / sampleRate);
}

Buffer noise(int samples, float level)
{
    juce::Random random(3);
    return make(samples, [&](int, int) { return level * (random.nextFloat() * 2.0f - 1.0f); });
}

double decibels(double value) { return 20.0 * std::log10(juce::jmax(1.0e-9, value)); }
double rms(const Buffer& b, int channel, int from) { return b.getRMSLevel(channel, from, b.getNumSamples() - from); }

double largestStep(const Buffer& b, int from)
{
    double step = 0.0;
    for (int i = juce::jmax(1, from); i < b.getNumSamples(); ++i)
        step = juce::jmax(step, (double) std::abs(b.getSample(0, i) - b.getSample(0, i - 1)));
    return step;
}

// Everything that is not the fundamental, relative to it.
double residualDb(const Buffer& b, double hz, int from)
{
    const int n = b.getNumSamples() - from;
    double re = 0.0, im = 0.0, residual = 0.0;
    const double w = juce::MathConstants<double>::twoPi * hz / rate;
    for (int i = 0; i < n; ++i) { re += b.getSample(0, from + i) * std::cos(w * i); im += b.getSample(0, from + i) * std::sin(w * i); }
    re *= 2.0 / n; im *= 2.0 / n;
    for (int i = 0; i < n; ++i)
        residual += std::pow(b.getSample(0, from + i) - re * std::cos(w * i) - im * std::sin(w * i), 2.0);
    return 10.0 * std::log10(juce::jmax(1.0e-20, residual / n) / (0.5 * (re * re + im * im)));
}

void imageChecks()
{
    // Left-only input must stay left, with the splits idle and with them in use.
    double worstNeutral = -200.0, worstSplit = -200.0, worstLevel = 0.0;
    for (double sampleRate : { 48000.0, 192000.0 })
        for (double hz : { 60.0, 300.0, 1000.0, 2500.0, 5000.0 })
        {
            const int length = (int) sampleRate;
            const auto input = make(length, [&](int c, int i) { return c == 0 ? 0.25f * sine(hz, i, sampleRate) : 0.0f; });
            auto neutral = make({ { "imageOn", 1.0f } }, sampleRate);
            auto output = run(*neutral, input);
            worstNeutral = juce::jmax(worstNeutral, decibels(rms(output, 1, length / 2) / rms(output, 0, length / 2)));
            // 0.2 % is enough to engage the splits while leaving separation above 55 dB.
            auto split = make({ { "imageOn", 1.0f }, { "imageHighWidth", 100.2f } }, sampleRate);
            output = run(*split, input);
            worstSplit = juce::jmax(worstSplit, decibels(rms(output, 1, length / 2) / rms(output, 0, length / 2)));
            worstLevel = juce::jmax(worstLevel, std::abs(decibels(rms(output, 0, length / 2) / rms(input, 0, length / 2))));
        }
    check("image neutral: left leaking right (dB)", worstNeutral, -300.0, -80.0);
    check("image splits in use: left leaking right (dB)", worstSplit, -300.0, -50.0);
    check("image splits in use: level error (dB)", worstLevel, 0.0, 0.1);

    auto engage = make({ { "imageOn", 1.0f } });
    const auto tone = make(48000, [](int c, int i) { return c == 0 ? 0.3f * sine(200.0, i) : 0.0f; });
    const auto output = run(*engage, tone, [&](int start) { if (start == 24064) set(*engage, "imageBass", 100.0f); });
    check("image engaging bass mono: largest step", largestStep(output, 4000), 0.0, 0.012);
}

void clipperChecks()
{
    // Drive is real gain into the clipper, so every result is taken relative to it.
    const auto kick = make(48000, [](int, int i) { const int n = i % 24000; return (float) std::exp(-n / 5760.0) * sine(50.0, n); });
    for (float drive : { 0.0f, 6.0f })
    {
        auto p = make({ { "clipOn", 1.0f }, { "clipDrive", drive } });
        const auto output = run(*p, kick);
        check(drive > 0.0f ? "clipper 50 Hz kick, drive 6 dB: largest step" : "clipper 50 Hz kick: largest step",
            largestStep(output, 1) / juce::Decibels::decibelsToGain(drive), 0.0, 0.012);
        check("clipper still reduces the peak (dB)", decibels(output.getMagnitude(0, output.getNumSamples()) / kick.getMagnitude(0, 48000)) - drive, -4.0, -0.2);
    }
    // Gliding must not make the clipper late: the very first peak of a burst has to be caught.
    const auto bursts = make(48000, [](int, int i) { const int n = i % 12000; return n < 960 ? sine(1000.0, n) : 0.0f; });
    for (float drive : { 0.0f, 12.0f })
    {
        auto p = make({ { "clipOn", 1.0f }, { "clipDrive", drive } });
        const auto output = run(*p, bursts);
        check(drive > 0.0f ? "clipper catches first burst peak, drive 12 dB (dB)" : "clipper catches first burst peak (dB)",
            decibels(output.getMagnitude(0, 48000)) - drive, -14.0, -0.4);
    }
}

void saturationChecks()
{
    const char* names[] { "saturation tube -40 dBFS: residual (dB)", "saturation tape -40 dBFS: residual (dB)", "saturation transistor -40 dBFS: residual (dB)" };
    const double limits[] { -52.0, -80.0, -50.0 };
    for (int mode = 0; mode < 3; ++mode)
    {
        auto p = make({ { "satOn", 1.0f }, { "satMix", 100.0f }, { "satType", (float) mode } });
        const auto output = run(*p, make(96000, [](int, int i) { return 0.01f * sine(100.0, i); }));
        check(names[mode], residualDb(output, 100.0, 48000), -200.0, limits[mode]);
    }
}

void compareChecks()
{
    const auto input = noise(48000 * 5, 0.1f);
    auto match = make({ { "inputGain", 6.0f } });
    run(*match, input);
    check("match follows +6 dB input gain (dB)", match->matchGainDb.load(), 5.8, 6.2);
    auto unlinked = make({ { "inputLink", 0.0f }, { "inputGain", -6.0f }, { "inputGainRight", -6.0f }, { "outputLevel", 3.0f } });
    run(*unlinked, input);
    check("match follows -6 dB in, +3 dB out (dB)", unlinked->matchGainDb.load(), -3.2, -2.8);

    // Leaving bypass must not pull Match towards the bypassed level.
    double lowest = 100.0;
    run(*match, input, [&](int start)
    {
        if (start == 0) set(*match, "globalBypass", 1.0f);
        if (start == 512 * 200) set(*match, "globalBypass", 0.0f);
        lowest = juce::jmin(lowest, (double) match->matchGainDb.load());
    });
    check("match stays put after leaving bypass (dB)", lowest, 5.8, 6.2);

    auto delta = make({ { "compareDelta", 1.0f }, { "inputGain", 6.0f }, { "outputLevel", -2.0f } });
    const auto tone = make(48000, [](int, int i) { return 0.25f * sine(500.0, i); });
    check("delta of pure gain is silent (dB)", decibels(rms(run(*delta, tone), 0, 24000) / rms(tone, 0, 24000)), -200.0, -30.0);
}

void limiterChecks()
{
    // Loud bursts over a steady tone; the ceiling must hold while the attack is automated.
    auto burst = noise(96000, 0.9f);
    for (int i = 0; i < 96000; ++i)
        if ((i / 2400) % 2 == 0)
            for (int c = 0; c < 2; ++c)
                burst.setSample(c, i, burst.getSample(c, i) * 0.05f);
    auto hot = make({ { "limiterOn", 1.0f }, { "outputLevel", 12.0f } });
    float truePeak = -100.0f;
    const auto limited = run(*hot, burst, [&](int start)
    {
        truePeak = juce::jmax(truePeak, hot->outputTruePeakDb.load());
        set(*hot, "limiterAttack", 1.0f + 19.0f * (float) ((start / 512) % 20) / 19.0f);
    });
    // White noise reaches its true peak between the samples, so the sample peak may sit well below the ceiling.
    check("limiter sample peak, attack moving (dBFS)", decibels(limited.getMagnitude(0, 96000)), -4.0, -0.999);
    check("limiter true peak, attack moving (dBTP)", truePeak, -3.0, -0.9);

    auto quiet = make({ { "limiterOn", 1.0f } });
    const int latency = quiet->getLatencySamples();
    const auto tone = make(48000, [](int, int i) { return 0.3f * sine(200.0, i); });
    const auto output = run(*quiet, tone, [&](int start) { if (start == 24064) set(*quiet, "limiterAttack", 5.0f); });
    check("moving limiter attack: largest step", largestStep(output, 4000), 0.0, 0.012);
    double error = 0.0;
    for (int i = 40000; i < 48000; ++i)
        error = juce::jmax(error, (double) std::abs(output.getSample(0, i) - tone.getSample(0, i - latency)));
    check("latency unchanged after moving attack: error", error, 0.0, 0.01);
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    imageChecks();
    clipperChecks();
    saturationChecks();
    compareChecks();
    limiterChecks();
    std::printf("DSP_REGRESSION=%s\n", allPassed ? "PASS" : "FAIL");
    return allPassed ? 0 : 1;
}
