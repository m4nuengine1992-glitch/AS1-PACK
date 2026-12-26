#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
// Runs an impulse through the whole plugin and compares every EQ band type with its analog
// model up to 20 kHz. Also checks the drawn curve and that knob rides do not click.
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "EqResponse.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>

namespace
{
int failures = 0;
using Processor = M4NUMasterChannelAudioProcessor;

void set(Processor& p, const juce::String& id, float value)
{
    auto* parameter = p.parameters.getParameter(id);
    if (parameter == nullptr) { std::cout << "missing parameter " << id << "\n"; ++failures; return; }
    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

void setBand(Processor& p, int band, int type, float hz, float gain, float q)
{
    const auto id = [band](const char* suffix) { return EqResponse::bandParameterId(band, suffix); };
    set(p, id("Type"), (float) type);
    set(p, id("Freq"), hz);
    set(p, id("Gain"), gain);
    set(p, id("Q"), q);
}

std::unique_ptr<Processor> make(double sampleRate)
{
    auto p = std::make_unique<Processor>();
    for (const char* id : { "compOn", "satOn", "imageOn", "clipOn", "limiterOn" })
        set(*p, id, 0.0f);
    p->setRateAndBufferSizeDetails(sampleRate, 256);
    p->prepareToPlay(sampleRate, 256);
    return p;
}

constexpr int order = 15, size = 1 << order;

std::vector<float> impulseMagnitude(double sampleRate, int band, int type, float hz, float gain, float q)
{
    auto p = make(sampleRate);
    setBand(*p, band, type, hz, gain, q);
    juce::AudioBuffer<float> buffer(2, 256);
    juce::MidiBuffer midi;
    std::vector<float> data((size_t) size * 2, 0.0f);
    for (int start = -4096; start < size; start += 256)
    {
        buffer.clear();
        if (start == 0)
            for (int c = 0; c < 2; ++c)
                buffer.setSample(c, 0, 0.05f);
        p->processBlock(buffer, midi);
        if (start >= 0)
            std::copy_n(buffer.getReadPointer(0), 256, data.begin() + start);
    }
    juce::dsp::FFT(order).performFrequencyOnlyForwardTransform(data.data(), true);
    return data;
}

void checkResponses(double sampleRate)
{
    struct Case { int band, type; float hz, gain, q; };
    const std::vector<Case> cases {
        { 0, 0, 60.0f, 6.0f, 0.7f }, { 2, 0, 8000.0f, 6.0f, 0.7f }, { 5, 0, 12000.0f, 6.0f, 0.7f }, { 4, 0, 12000.0f, -12.0f, 2.0f },
        { 3, 0, 16000.0f, 9.0f, 0.4f }, { 1, 1, 200.0f, -6.0f, 0.7f }, { 5, 2, 10000.0f, 6.0f, 0.7f }, { 3, 2, 15000.0f, -6.0f, 0.7f },
        { 0, 3, 30.0f, 0.0f, 0.7f }, { 2, 3, 120.0f, 0.0f, 1.0f }, { 5, 4, 16000.0f, 0.0f, 0.7f }, { 4, 4, 8000.0f, 0.0f, 1.4f } };
    const auto flat = impulseMagnitude(sampleRate, 0, 0, 1000.0f, 0.0f, 0.7f);
    double worst = 0.0, worstCurve = 0.0;
    for (const auto& c : cases)
    {
        const auto measured = impulseMagnitude(sampleRate, c.band, c.type, c.hz, c.gain, c.q);
        const auto analog = EqResponse::makePrototype(c.type, c.q, c.gain);
        const auto coeffs = EqResponse::makeBand(c.type, sampleRate, c.hz, c.q, c.gain);
        double error = 0.0;
        for (int step = 0; step <= 200; ++step)
        {
            const int bin = (int) std::lround(20.0 * std::pow(1000.0, step / 200.0) * size / sampleRate);
            const double hz = bin * sampleRate / size;
            const double wanted = 10.0 * std::log10(std::max(1.0e-30, analog.power(hz / c.hz)));
            if (bin < 14 || hz > 20000.0 || wanted < -24.0)
                continue;
            const double got = 20.0 * std::log10(measured[(size_t) bin] / flat[(size_t) bin]);
            error = std::max(error, std::abs(got - wanted));
            worstCurve = std::max(worstCurve, std::abs(got - EqResponse::magnitudeDb(coeffs, hz, sampleRate)));
        }
        worst = std::max(worst, error);
        if (error > 0.3)
            std::cout << "  band " << c.band + 1 << " type " << c.type << " " << c.hz << " Hz off by " << error << " dB\n";
    }
    const bool ok = worst < 0.3 && worstCurve < 0.1;
    failures += ok ? 0 : 1;
    std::cout << sampleRate << " Hz: analog model within " << worst << " dB, drawn curve within " << worstCurve << " dB  " << (ok ? "PASS" : "FAIL") << "\n";
}

// Every design in the parameter range has to be stable and minimum phase.
void checkStability()
{
    int count = 0, bad = 0;
    juce::Random random(7);
    for (; count < 40000; ++count)
    {
        const double rate = std::array<double, 5> { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 }[(size_t) random.nextInt(5)];
        const int type = random.nextInt(EqResponse::typeCount);
        const double hz = 20.0 * std::pow(1000.0, random.nextDouble());
        const auto c = EqResponse::makeBand(type, rate, hz, 0.2 * std::pow(50.0, random.nextDouble()), random.nextDouble() * 36.0 - 18.0);
        const bool stable = std::abs(c.a2) < 1.0 && std::abs(c.a1) < 1.0 + c.a2;
        const bool finite = std::isfinite(c.b0) && std::isfinite(c.b1) && std::isfinite(c.b2);
        bad += stable && finite ? 0 : 1;
    }
    failures += bad == 0 ? 0 : 1;
    std::cout << count << " random bands, " << bad << " unstable  " << (bad == 0 ? "PASS" : "FAIL") << "\n";
}

// A 200 Hz tone while a high band is moved: whatever appears above 1 kHz is a click.
void checkRides()
{
    auto ride = [](const char* name, auto&& move)
    {
        auto p = make(48000.0);
        juce::AudioBuffer<float> buffer(2, 256);
        juce::MidiBuffer midi;
        double peak = 0.0;
        std::array<double, 4> x1 {}, x2 {};
        const auto highpass = EqResponse::makeCut(48000.0, 1500.0, 0.7071, true);
        for (int block = 0; block < 400; ++block)
        {
            move(*p, block / 399.0f);
            for (int i = 0; i < 256; ++i)
                for (int c = 0; c < 2; ++c)
                    buffer.setSample(c, i, 0.25f * (float) std::sin(juce::MathConstants<double>::twoPi * 200.0 * (block * 256 + i) / 48000.0));
            p->processBlock(buffer, midi);
            for (int i = 0; i < 256; ++i)
            {
                double v = buffer.getSample(0, i);
                for (size_t stage = 0; stage < 4; ++stage)
                {
                    const double out = highpass.b0 * v + x1[stage];
                    x1[stage] = highpass.b1 * v - highpass.a1 * out + x2[stage];
                    x2[stage] = highpass.b2 * v - highpass.a2 * out;
                    v = out;
                }
                if (block > 30)
                    peak = std::max(peak, std::abs(v));
            }
        }
        const double db = 20.0 * std::log10(std::max(1.0e-9, peak / 0.25));
        const bool ok = db < -60.0;
        failures += ok ? 0 : 1;
        std::cout << name << ": clicks at " << db << " dB relative to the tone  " << (ok ? "PASS" : "FAIL") << "\n";
    };
    ride("gain ride at 9 kHz", [](Processor& p, float t) { setBand(p, 4, 0, 9000.0f, -18.0f + 36.0f * t, 0.7f); });
    ride("frequency ride 2 to 20 kHz", [](Processor& p, float t) { setBand(p, 4, 0, 2000.0f * std::pow(10.0f, t), 9.0f, 0.7f); });
    ride("Q ride at 12 kHz", [](Processor& p, float t) { setBand(p, 4, 0, 12000.0f, 9.0f, 0.2f * std::pow(50.0f, t)); });
    ride("high shelf frequency ride", [](Processor& p, float t) { setBand(p, 4, 2, 4000.0f * std::pow(5.0f, t), 9.0f, 0.7f); });
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    checkStability();
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
        checkResponses(rate);
    checkRides();
    std::cout << (failures == 0 ? "all passed\n" : "FAILED\n");
    return failures == 0 ? 0 : 1;
}
