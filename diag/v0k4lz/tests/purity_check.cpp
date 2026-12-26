// The clean signal path: an idle chain must hand the voice back sample for sample, the de-esser must not touch
// it before it works, and clipping must not tear the waveform.
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <cmath>
#include <iostream>
#include <memory>
#include <utility>
#include <vector>

using Settings = std::vector<std::pair<const char*, float>>;

struct Render { std::vector<float> in, left, right; int latency = 0; float clipDb = 0.0f; };

// A voice-like test signal: a gliding harmonic tone with hard syllable starts, optionally with bright noise.
static Render render(double rate, float level, bool bright, const Settings& settings)
{
    auto p = std::make_unique<M4NUVOK4LZAudioProcessor>();
    for (auto id : { "gateOn", "compOn", "deEssOn", "satOn", "clipOn", "limiterOn" })
        p->parameters.getParameter(id)->setValueNotifyingHost(0.0f);
    for (const auto& entry : settings)
    {
        auto* q = p->parameters.getParameter(entry.first);
        q->setValueNotifyingHost(q->convertTo0to1(entry.second));
    }
    p->prepareToPlay(rate, 512);
    Render r;
    r.latency = p->getLatencySamples();
    juce::Random random(5);
    juce::dsp::IIR::Filter<double> hissLimit[6];
    for (auto& f : hissLimit)
        f.coefficients = juce::dsp::IIR::Coefficients<double>::makeLowPass(rate, 0.33 * rate);
    juce::AudioBuffer<float> b(2, 512);
    juce::MidiBuffer midi;
    double phase = 0.0;
    for (int n = 0; n < (int) rate * 2;)
    {
        for (int i = 0; i < 512; ++i, ++n)
        {
            const double t = n / rate;
            const double beat = std::fmod(t, 0.25);
            phase += juce::MathConstants<double>::twoPi * (110.0 + 25.0 * std::sin(3.0 * t)) / rate;
            const double body = std::sin(phase) + 0.6 * std::sin(2.0 * phase) + 0.4 * std::sin(3.0 * phase + 0.7);
            const double ramp = juce::jmin(1.0, beat / 0.005, (0.25 - beat) / 0.03);
            const double shape = 0.5 * (1.0 - std::cos(juce::MathConstants<double>::pi * ramp)) * (0.25 + std::exp(-40.0 * beat));
            // Noise stays below 0.4 of the rate: the oversampling filters are allowed to roll off right at Nyquist.
            double hiss = random.nextDouble() - 0.5;
            for (auto& f : hissLimit)
                hiss = f.processSample(hiss);
            const float s = level * (float) (body * shape * 0.8) + (bright ? level * 0.05f * (float) hiss : 0.0f);
            r.in.push_back(s);
            b.setSample(0, i, s);
            b.setSample(1, i, s);
        }
        p->processBlock(b, midi);
        r.clipDb = juce::jmin(r.clipDb, p->clipReductionDb.load());
        for (int i = 0; i < 512; ++i)
        {
            r.left.push_back(b.getSample(0, i));
            r.right.push_back(b.getSample(1, i));
        }
    }
    return r;
}

static double decibels(double power, double reference) { return 10.0 * std::log10(juce::jmax(1.0e-20, power / reference)); }

// How far the output is from the delayed input, in dB below the input.
static double residual(const Render& r)
{
    double error = 0.0, total = 0.0;
    for (size_t i = 4096; i < r.in.size(); ++i)
    {
        const double x = r.in[i - (size_t) r.latency];
        error += std::pow(r.left[i] - x, 2.0);
        total += x * x;
    }
    return decibels(error, total);
}

// Energy above 6 kHz. The dull test signal has none, so all of it was made by the chain.
static double highs(const Render& r, double rate)
{
    juce::dsp::IIR::Filter<double> stages[4];
    for (auto& f : stages)
        f.coefficients = juce::dsp::IIR::Coefficients<double>::makeHighPass(rate, 6000.0);
    double high = 0.0, total = 0.0;
    for (size_t i = 0; i < r.left.size(); ++i)
    {
        double y = r.left[i];
        for (auto& f : stages)
            y = f.processSample(y);
        if (i > 4096)
        {
            high += y * y;
            total += (double) r.left[i] * r.left[i];
        }
    }
    return decibels(high, total);
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    int failures = 0;
    auto report = [&](bool ok, const juce::String& text)
    {
        std::cout << (ok ? "PASS " : "FAIL ") << text << "\n";
        failures += ok ? 0 : 1;
    };

    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        const auto at = " at " + juce::String(rate / 1000.0, 1) + " kHz";
        const double idle = residual(render(rate, 0.3f, true, {}));
        report(idle < -55.0, "idle chain differs from the input by " + juce::String(idle, 1) + " dB" + at);
        const double essIdle = residual(render(rate, 0.3f, true, { { "deEssOn", 1.0f }, { "deEssThreshold", 0.0f } }));
        report(essIdle < -55.0, "waiting de-esser differs by " + juce::String(essIdle, 1) + " dB" + at);
        const double half = residual(render(rate, 0.3f, true, { { "chainMix", 50.0f }, { "limiterAttack", 2.37f } }));
        report(half < -55.0, "50 % mix differs by " + juce::String(half, 1) + " dB" + at);
    }

    const auto clipped = render(48000.0, 1.0f, false, { { "clipOn", 1.0f }, { "clipMaxReduction", 2.0f }, { "limiterCeiling", -3.0f } });
    const double tear = highs(clipped, 48000.0);
    report(clipped.clipDb < -1.0f && tear < -60.0, "clipper takes " + juce::String(clipped.clipDb, 1) + " dB and leaves " + juce::String(tear, 1) + " dB above 6 kHz");

    // A deep steady note through 6 dB of limiting: everything beside the note itself is distortion.
    {
        auto p = std::make_unique<M4NUVOK4LZAudioProcessor>();
        for (auto id : { "gateOn", "compOn", "deEssOn", "satOn", "clipOn" })
            p->parameters.getParameter(id)->setValueNotifyingHost(0.0f);
        auto* ceiling = p->parameters.getParameter("limiterCeiling");
        ceiling->setValueNotifyingHost(ceiling->convertTo0to1(-9.0f));
        p->prepareToPlay(48000.0, 480);
        juce::AudioBuffer<float> b(2, 480);
        juce::MidiBuffer midi;
        double s = 0.0, c = 0.0, total = 0.0;
        for (int n = 0; n < 48000 * 4;)
        {
            for (int i = 0; i < 480; ++i)
                for (int channel = 0; channel < 2; ++channel)
                    b.setSample(channel, i, 0.708f * (float) std::sin(juce::MathConstants<double>::twoPi * 90.0 * (n + i) / 48000.0));
            p->processBlock(b, midi);
            for (int i = 0; i < 480; ++i, ++n)
                if (n >= 48000 * 3)
                {
                    const double w = juce::MathConstants<double>::twoPi * 90.0 * n / 48000.0, y = b.getSample(0, i);
                    s += y * std::sin(w);
                    c += y * std::cos(w);
                    total += y * y;
                }
        }
        const double note = 2.0 * (s * s + c * c) / 48000.0;
        const double distortion = decibels(total - note, note);
        report(distortion < -55.0, "limiter bends a 90 Hz note by " + juce::String(distortion, 1) + " dB at 6 dB reduction");
    }

    std::cout << "failures " << failures << "\n";
    return failures == 0 ? 0 : 1;
}
