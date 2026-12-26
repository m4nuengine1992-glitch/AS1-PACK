#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M VOK4LZ"
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <cmath>
#include <functional>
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
                      "outputGainRight", "ditherMode", "gateOn", "deEssOn", "delayOn", "reverbOn", "delaySync" })
        setParam(processor, id, 0.0f);
    setParam(processor, "eqModuleOn", 1.0f);
    setParam(processor, "chainMix", 100.0f);
    setParam(processor, "limiterCeiling", -1.0f);
    setParam(processor, "limiterAttack", 1.0f);
    setParam(processor, "limiterAutoRelease", 1.0f);
    for (int band = 1; band <= 6; ++band)
    {
        setParam(processor, "eq" + juce::String(band) + "Gain", 0.0f);
        setParam(processor, "eq" + juce::String(band) + "Type", 0.0f);
        setParam(processor, "eq" + juce::String(band) + "Mode", 0.0f);
        setParam(processor, "eq" + juce::String(band) + "On", 1.0f);
    }
}

void report(bool ok, const juce::String& text)
{
    if (! ok)
        ++failures;
    std::cout << (ok ? "PASS " : "FAIL ") << text << "\n";
}

struct Stereo
{
    std::vector<float> left, right;
};

// Runs the processor; atSample lets a test change parameters at block boundaries.
Stereo run(M4NUVOK4LZAudioProcessor& processor, const Stereo& input, int blockSize,
    const std::function<void(size_t)>& atBlock = {})
{
    Stereo output { std::vector<float>(input.left.size()), std::vector<float>(input.left.size()) };
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    for (size_t start = 0; start < input.left.size(); start += (size_t) blockSize)
    {
        if (atBlock)
            atBlock(start);
        const int count = (int) juce::jmin((size_t) blockSize, input.left.size() - start);
        buffer.setSize(2, count, false, false, true);
        for (int i = 0; i < count; ++i)
        {
            buffer.setSample(0, i, input.left[start + (size_t) i]);
            buffer.setSample(1, i, input.right[start + (size_t) i]);
        }
        processor.processBlock(buffer, midi);
        for (int i = 0; i < count; ++i)
        {
            output.left[start + (size_t) i] = buffer.getSample(0, i);
            output.right[start + (size_t) i] = buffer.getSample(1, i);
        }
    }
    return output;
}

float maxStep(const std::vector<float>& x, size_t from, size_t to)
{
    float worst = 0.0f;
    for (size_t i = juce::jmax<size_t>(1, from); i < juce::jmin(to, x.size()); ++i)
        worst = juce::jmax(worst, std::abs(x[i] - x[i - 1]));
    return worst;
}

double toneMagnitude(const std::vector<float>& x, double hz, double rate)
{
    double re = 0.0, im = 0.0;
    const size_t from = x.size() / 2;
    for (size_t i = from; i < x.size(); ++i)
    {
        const double w = juce::MathConstants<double>::twoPi * hz * (double) i / rate;
        re += x[i] * std::cos(w);
        im += x[i] * std::sin(w);
    }
    return std::sqrt(re * re + im * im) / (double) (x.size() - from);
}

double peakPosition(const std::vector<float>& x, size_t from, size_t to)
{
    size_t best = from;
    for (size_t i = from; i < to; ++i)
        if (std::abs(x[i]) > std::abs(x[best]))
            best = i;
    if (best == 0 || best + 1 >= x.size())
        return (double) best;
    const double a = std::abs(x[best - 1]), b = std::abs(x[best]), c = std::abs(x[best + 1]);
    const double denom = a - 2.0 * b + c;
    return (double) best + (std::abs(denom) > 1.0e-12 ? 0.5 * (a - c) / denom : 0.0);
}

Stereo sineInput(double rate, size_t samples)
{
    Stereo in { std::vector<float>(samples), std::vector<float>(samples) };
    for (size_t i = 0; i < samples; ++i)
    {
        const double t = (double) i / rate;
        in.left[i] = 0.5f * (float) std::sin(juce::MathConstants<double>::twoPi * 200.0 * t);
        in.right[i] = 0.3f * (float) std::sin(juce::MathConstants<double>::twoPi * 330.0 * t);
    }
    return in;
}

void clickTests(M4NUVOK4LZAudioProcessor& processor)
{
    struct Case
    {
        const char* name;
        std::function<void()> setup;
        std::function<void()> flip;
    };
    std::vector<Case> cases {
        { "COMP on", [&] { setParam(processor, "compThreshold", -24.0f); setParam(processor, "compRatio", 4.0f);
                           setParam(processor, "compMakeup", 8.0f); },
                     [&] { setParam(processor, "compOn", 1.0f); } },
        { "COMP off", [&] { setParam(processor, "compOn", 1.0f); setParam(processor, "compThreshold", -24.0f);
                            setParam(processor, "compRatio", 4.0f); setParam(processor, "compMakeup", 8.0f); },
                      [&] { setParam(processor, "compOn", 0.0f); } },
        { "IMAGE on", [&] { setParam(processor, "imageWidth", 200.0f); setParam(processor, "imageBalance", 4.0f); },
                      [&] { setParam(processor, "imageOn", 1.0f); } },
        { "IMAGE off", [&] { setParam(processor, "imageOn", 1.0f); setParam(processor, "imageWidth", 200.0f);
                             setParam(processor, "imageBalance", 4.0f); },
                       [&] { setParam(processor, "imageOn", 0.0f); } },
        { "EQ band off", [&] { setParam(processor, "eq3Gain", 12.0f); setParam(processor, "eq3Freq", 250.0f); },
                         [&] { setParam(processor, "eq3On", 0.0f); } },
        { "EQ band on", [&] { setParam(processor, "eq3Gain", 12.0f); setParam(processor, "eq3Freq", 250.0f);
                              setParam(processor, "eq3On", 0.0f); },
                        [&] { setParam(processor, "eq3On", 1.0f); } },
        { "EQ mode side", [&] { setParam(processor, "eq3Gain", 12.0f); setParam(processor, "eq3Freq", 250.0f); },
                          [&] { setParam(processor, "eq3Mode", 2.0f); } },
        { "EQ type shelf", [&] { setParam(processor, "eq1Gain", 12.0f); setParam(processor, "eq1Freq", 300.0f); },
                           [&] { setParam(processor, "eq1Type", 1.0f); } },
        { "DELAY on", [&] { setParam(processor, "delayMix", 60.0f); setParam(processor, "delayTime", 120.0f); },
                      [&] { setParam(processor, "delayOn", 1.0f); } },
        { "DELAY off", [&] { setParam(processor, "delayOn", 1.0f); setParam(processor, "delayMix", 60.0f);
                             setParam(processor, "delayTime", 120.0f); },
                       [&] { setParam(processor, "delayOn", 0.0f); } },
        { "DELAY time jump", [&] { setParam(processor, "delayOn", 1.0f); setParam(processor, "delayMix", 60.0f);
                                   setParam(processor, "delayTime", 120.0f); },
                             [&] { setParam(processor, "delayTime", 600.0f); } },
        { "REVERB on", [&] { setParam(processor, "reverbMix", 60.0f); },
                       [&] { setParam(processor, "reverbOn", 1.0f); } },
        { "REVERB off", [&] { setParam(processor, "reverbOn", 1.0f); setParam(processor, "reverbMix", 60.0f); },
                        [&] { setParam(processor, "reverbOn", 0.0f); } },
    };

    for (double rate : { 44100.0, 96000.0 })
    {
        const size_t total = (size_t) (rate * 3.0);
        const size_t switchAt = (size_t) (rate * 1.5) / 256 * 256;
        const auto input = sineInput(rate, total);
        for (auto& c : cases)
        {
            flatten(processor);
            c.setup();
            processor.prepareToPlay(rate, 256);
            const auto out = run(processor, input, 256, [&](size_t start) { if (start == switchAt) c.flip(); });
            const size_t window = (size_t) (0.4 * rate);
            float natural = 0.0f, around = 0.0f;
            for (auto* channel : { &out.left, &out.right })
            {
                natural = juce::jmax(natural, maxStep(*channel, switchAt - window, switchAt - 256),
                    maxStep(*channel, total - window, total));
                around = juce::jmax(around, maxStep(*channel, switchAt - 256, switchAt + (size_t) (0.05 * rate)));
            }
            const bool ok = around <= natural * 1.05f + 1.0e-4f;
            report(ok, juce::String(c.name) + " at " + juce::String(rate) + " natural " + juce::String(natural, 5)
                + " at switch " + juce::String(around, 5));
        }
    }
}

void reverbDecayTests(M4NUVOK4LZAudioProcessor& processor)
{
    for (double rate : { 44100.0, 96000.0 })
        for (float decay : { 0.5f, 1.4f, 4.0f })
        {
            flatten(processor);
            setParam(processor, "reverbOn", 1.0f);
            setParam(processor, "reverbMix", 100.0f);
            setParam(processor, "reverbDamp", 0.0f);
            setParam(processor, "reverbPredelay", 0.0f);
            setParam(processor, "reverbDecay", decay);
            processor.prepareToPlay(rate, 512);
            const size_t total = (size_t) (rate * (decay * 1.2 + 0.5));
            Stereo input { std::vector<float>(total), std::vector<float>(total) };
            input.left[256] = input.right[256] = 0.5f;
            const auto out = run(processor, input, 512);
            const size_t from = 256 + (size_t) processor.getLatencySamples() + (size_t) (0.003 * rate);
            std::vector<double> energy(total, 0.0);
            double running = 0.0;
            for (size_t i = total; i-- > from;)
            {
                running += (double) out.left[i] * out.left[i] + (double) out.right[i] * out.right[i];
                energy[i] = running;
            }
            const double start = energy[from];
            size_t at5 = 0, at35 = 0;
            for (size_t i = from; i < total; ++i)
            {
                const double db = 10.0 * std::log10(juce::jmax(1.0e-30, energy[i] / start));
                if (at5 == 0 && db <= -5.0) at5 = i;
                if (at35 == 0 && db <= -35.0) { at35 = i; break; }
            }
            const double rt60 = at35 > at5 ? 2.0 * (double) (at35 - at5) / rate : 0.0;
            const double error = std::abs(rt60 - decay) / decay;
            report(error < 0.10, "reverb RT60 at " + juce::String(rate) + " set " + juce::String(decay, 2)
                + " s measured " + juce::String(rt60, 3) + " s (" + juce::String(error * 100.0, 1) + " %)");
        }
}

void delaySyncTests(M4NUVOK4LZAudioProcessor& processor)
{
    static constexpr double beats[9] { 1.0, 1.5, 2.0 / 3.0, 0.5, 0.75, 1.0 / 3.0, 0.25, 0.375, 1.0 / 6.0 };
    for (double rate : { 44100.0, 96000.0 })
    {
        double worst = 0.0;
        for (int note = 0; note < 9; ++note)
        {
            flatten(processor);
            setParam(processor, "delayOn", 1.0f);
            setParam(processor, "delaySync", 1.0f);
            setParam(processor, "delayNote", (float) note);
            setParam(processor, "delayMix", 100.0f);
            setParam(processor, "delayFeedback", 0.0f);
            setParam(processor, "delayDuck", 0.0f);
            setParam(processor, "delayTone", 12000.0f);
            processor.prepareToPlay(rate, 512);
            const double expected = 60.0 / 120.0 * beats[note] * rate;
            const size_t total = (size_t) (expected + rate * 0.3);
            Stereo input { std::vector<float>(total), std::vector<float>(total) };
            input.left[1000] = input.right[1000] = 0.5f;
            const auto out = run(processor, input, 512);
            const size_t dryEnd = 1000 + (size_t) processor.getLatencySamples() + 40;
            const double dryL = peakPosition(out.left, 1000, dryEnd);
            const double echoL = peakPosition(out.left, dryEnd + 20, total - 2);
            const double echoR = peakPosition(out.right, dryEnd + 20, total - 2);
            const double measured = 0.5 * (echoL + echoR) - dryL;
            worst = juce::jmax(worst, std::abs(measured - expected));
        }
        report(worst <= 1.0, "delay sync note values at 120 BPM, " + juce::String(rate) + " Hz, worst error "
            + juce::String(worst, 3) + " samples");
    }
}

void eqMatchTests(M4NUVOK4LZAudioProcessor& processor)
{
    struct Shape { int band; int type; float freq; float q; float gain; };
    const Shape shapes[] { { 3, 0, 1000.0f, 0.9f, 6.0f }, { 3, 0, 4000.0f, 4.0f, -9.0f }, { 1, 1, 200.0f, 0.7f, 5.0f },
                           { 1, 3, 120.0f, 0.71f, 0.0f }, { 6, 2, 6000.0f, 0.7f, -4.0f }, { 6, 4, 9000.0f, 0.71f, 0.0f } };
    for (double rate : { 44100.0, 96000.0 })
    {
        double worst = 0.0, largest = 0.0;
        for (double hz : { 60.0, 150.0, 400.0, 1000.0, 2500.0, 6000.0, 12000.0 })
        {
            flatten(processor);
            processor.prepareToPlay(rate, 512);
            Stereo input { std::vector<float>((size_t) rate), std::vector<float>((size_t) rate) };
            for (size_t i = 0; i < input.left.size(); ++i)
                input.left[i] = input.right[i] = 0.1f * (float) std::sin(juce::MathConstants<double>::twoPi * hz * (double) i / rate);
            const double flat = toneMagnitude(run(processor, input, 512).left, hz, rate);
            for (const auto& s : shapes)
            {
                flatten(processor);
                const juce::String prefix = "eq" + juce::String(s.band);
                setParam(processor, prefix + "Type", (float) s.type);
                setParam(processor, prefix + "Freq", s.freq);
                setParam(processor, prefix + "Q", s.q);
                setParam(processor, prefix + "Gain", s.gain);
                processor.prepareToPlay(rate, 512);
                const double shaped = toneMagnitude(run(processor, input, 512).left, hz, rate);
                const double measured = 20.0 * std::log10(shaped / flat);
                const double drawn = EqResponse::magnitudeDb(EqResponse::makeBand(s.type, rate, s.freq, s.q, s.gain), hz, rate);
                worst = juce::jmax(worst, std::abs(measured - drawn));
                largest = juce::jmax(largest, std::abs(measured));
            }
        }
        report(worst < 0.05, "EQ audio matches drawn curve at " + juce::String(rate) + " (worst "
            + juce::String(worst, 4) + " dB, largest measured boost/cut " + juce::String(largest, 2) + " dB)");
    }

    flatten(processor);
    processor.prepareToPlay(48000.0, 32);
    juce::Random random(3);
    juce::AudioBuffer<float> buffer(2, 32);
    juce::MidiBuffer midi;
    float peak = 0.0f;
    bool finite = true;
    for (int block = 0; block < 6000; ++block)
    {
        setParam(processor, "eq3Freq", 20.0f + random.nextFloat() * 19980.0f);
        setParam(processor, "eq3Gain", random.nextFloat() * 36.0f - 18.0f);
        setParam(processor, "eq3Q", 0.2f + random.nextFloat() * 9.8f);
        setParam(processor, "eq1Type", (float) (random.nextInt(3) == 0 ? 3 : random.nextInt(2)));
        setParam(processor, "eq3Mode", (float) random.nextInt(3));
        for (int i = 0; i < 32; ++i)
        {
            buffer.setSample(0, i, 0.2f * (random.nextFloat() * 2.0f - 1.0f));
            buffer.setSample(1, i, 0.2f * (random.nextFloat() * 2.0f - 1.0f));
        }
        processor.processBlock(buffer, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 32; ++i)
            {
                finite = finite && std::isfinite(buffer.getSample(c, i));
                peak = juce::jmax(peak, std::abs(buffer.getSample(c, i)));
            }
    }
    report(finite && peak < 4.0f, "EQ stays stable under random automation every 32 samples (peak "
        + juce::String(peak, 3) + ")");
}

void limiterTests(M4NUVOK4LZAudioProcessor& processor)
{
    const double rate = 48000.0;
    flatten(processor);
    setParam(processor, "limiterOn", 1.0f);
    setParam(processor, "inputGain", 6.0f);
    processor.prepareToPlay(rate, 64);
    const size_t total = (size_t) (rate * 8.0);
    Stereo input { std::vector<float>(total), std::vector<float>(total) };
    juce::Random random(11);
    for (size_t i = 0; i < total; ++i)
    {
        const double t = (double) i / rate;
        const size_t phase = i % (size_t) (rate * 0.25);
        const float hit = phase < 1440 ? std::exp(-(float) phase / 300.0f) : 0.0f;
        const float body = 0.45f * (float) std::sin(juce::MathConstants<double>::twoPi * 70.0 * t)
            + 0.2f * (float) std::sin(juce::MathConstants<double>::twoPi * 440.0 * t);
        input.left[i] = input.right[i] = body + 0.9f * hit * (random.nextFloat() * 2.0f - 1.0f);
    }
    std::vector<float> reduction;
    float worstTruePeak = -100.0f;
    const auto out = run(processor, input, 64, [&](size_t start)
    {
        if (start > (size_t) rate * 2)
        {
            reduction.push_back(processor.limiterReductionDb[0].load());
            worstTruePeak = juce::jmax(worstTruePeak, processor.outputTruePeakDb.load());
        }
    });
    double mean = 0.0;
    for (float r : reduction)
        mean += r;
    mean /= (double) juce::jmax<size_t>(1, reduction.size());
    double variance = 0.0;
    for (float r : reduction)
        variance += (r - mean) * (r - mean);
    variance /= (double) juce::jmax<size_t>(1, reduction.size());
    float samplePeak = 0.0f;
    for (size_t i = (size_t) rate * 2; i < total; ++i)
        samplePeak = juce::jmax(samplePeak, std::abs(out.left[i]));
    std::cout << "limiter dense material: mean reduction " << mean << " dB, pump deviation " << std::sqrt(variance)
              << " dB, sample peak " << juce::Decibels::gainToDecibels(samplePeak) << " dB, true peak " << worstTruePeak << " dB\n";
    report(worstTruePeak <= -0.95f, "limiter true peak stays under the -1 dB ceiling");

    flatten(processor);
    setParam(processor, "limiterOn", 1.0f);
    processor.prepareToPlay(rate, 64);
    Stereo single { std::vector<float>((size_t) rate), std::vector<float>((size_t) rate) };
    for (size_t i = 0; i < single.left.size(); ++i)
    {
        const float tone = 0.3f * (float) std::sin(juce::MathConstants<double>::twoPi * 220.0 * (double) i / rate);
        const float spike = (i >= 12000 && i < 12096) ? 1.6f * (float) std::sin(0.4 * (double) i) : 0.0f;
        single.left[i] = single.right[i] = tone + spike;
    }
    size_t recoveredBlock = 0, blockIndex = 0;
    bool reduced = false;
    run(processor, single, 64, [&](size_t)
    {
        const float r = processor.limiterReductionDb[0].load();
        if (blockIndex * 64 < 11000)
        {
            ++blockIndex;
            return;
        }
        if (r < -1.0f)
            reduced = true;
        if (reduced && recoveredBlock == 0 && r > -0.5f)
            recoveredBlock = blockIndex;
        ++blockIndex;
    });
    const double recoveryMs = recoveredBlock > 0 ? (double) recoveredBlock * 64.0 / rate * 1000.0 - 250.0 : -1.0;
    std::cout << "limiter single peak: recovers to -0.5 dB about " << recoveryMs << " ms after the spike\n";
}
}

int main(int argc, char** argv)
{
    std::cout << std::unitbuf;
    juce::ScopedJuceInitialiser_GUI juce;
    auto owner = std::make_unique<M4NUVOK4LZAudioProcessor>();
    auto& processor = *owner;
    const juce::String only = argc > 1 ? juce::String(argv[1]) : juce::String();
    if (only.isEmpty() || only == "click") clickTests(processor);
    if (only.isEmpty() || only == "reverb") reverbDecayTests(processor);
    if (only.isEmpty() || only == "delay") delaySyncTests(processor);
    if (only.isEmpty() || only == "eq") eqMatchTests(processor);
    if (only.isEmpty() || only == "limiter") limiterTests(processor);
    std::cout << "failures " << failures << "\n";
    return failures == 0 ? 0 : 1;
}
