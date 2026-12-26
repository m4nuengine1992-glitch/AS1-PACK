#include "PluginMeasurement.h"

#include <juce_dsp/juce_dsp.h>

#include <cmath>

namespace PluginMeasurement
{
namespace
{
constexpr int blockSize = 256;
constexpr double twoPi = juce::MathConstants<double>::twoPi;

using Source = std::function<float (int)>;

/** The left channel of what comes out, empty if stopped. */
std::vector<float> play (juce::AudioProcessor& plugin, const Source& source, int length, const std::function<bool()>& shouldStop, int noteOff = -1)
{
    plugin.setRateAndBufferSizeDetails (rate, blockSize);
    plugin.prepareToPlay (rate, blockSize);
    juce::AudioBuffer<float> block (juce::jmax (2, plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels()), blockSize);
    juce::MidiBuffer midi;
    std::vector<float> result;
    result.reserve ((size_t) (length + blockSize));

    for (int position = 0; position < length; position += blockSize)
    {
        if (shouldStop())
            return {};

        block.clear();
        midi.clear();

        if (source != nullptr)
            for (int i = 0; i < blockSize; ++i)
            {
                const float value = source (position + i);
                block.setSample (0, i, value);
                block.setSample (1, i, value);
            }

        if (noteOff >= 0 && position == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 100), 0);
        else if (noteOff >= position && noteOff < position + blockSize)
            midi.addEvent (juce::MidiMessage::noteOff (1, 48), noteOff - position);

        plugin.processBlock (block, midi);

        for (int i = 0; i < blockSize; ++i)
        {
            const float value = block.getSample (0, i);
            result.push_back (std::isfinite (value) ? value : 0.0f);
        }
    }

    result.resize ((size_t) length);
    return result;
}

float toDecibels (double gain)      { return juce::Decibels::gainToDecibels ((float) gain, -120.0f); }

/** Levels of the frequencies from low to high in equal musical steps. */
std::vector<float> transform (const std::vector<float>& samples, bool windowed, int points)
{
    constexpr int order = 14, size = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> data ((size_t) size * 2, 0.0f);
    const int length = juce::jmin (size, (int) samples.size());

    for (int i = 0; i < length; ++i)
        data[(size_t) i] = samples[samples.size() - (size_t) length + (size_t) i] * (windowed ? 0.5f - 0.5f * (float) std::cos (twoPi * i / length) : 1.0f);

    fft.performFrequencyOnlyForwardTransform (data.data());
    std::vector<float> result;

    for (int p = 0; p < points; ++p)
    {
        const auto toBin = [&] (double at) { return lowestFrequency * std::pow ((double) highestFrequency / lowestFrequency, at / (points - 1)) * size / rate; };
        const int from = juce::roundToInt (toBin (p - 0.5)), to = juce::jmax (from, juce::roundToInt (toBin (p + 0.5)) - 1);
        float most = 0.0f;

        for (int bin = from; bin <= juce::jmin (to, size / 2); ++bin)
            most = juce::jmax (most, data[(size_t) bin]);

        result.push_back (toDecibels (windowed ? most * 4.0 / length : most));
    }

    return result;
}
}

Curve measure (juce::AudioProcessor& plugin, Kind kind, double testFrequency, const std::function<bool()>& shouldStop)
{
    const juce::ScopedNoDenormals noDenormals;
    Curve curve;

    if (kind == Kind::response)
    {
        constexpr int start = 4096; // time to settle
        constexpr float level = 0.25f;
        auto out = play (plugin, [] (int i) { return i == start ? level : 0.0f; }, start + 16384, shouldStop);

        if (out.empty())
            return {};

        out.erase (out.begin(), out.begin() + start);
        curve.out = transform (out, false, 400);

        for (auto& value : curve.out)
            value -= toDecibels (level);
    }
    else if (kind == Kind::waveform)
    {
        constexpr int period = 400;
        const Source sine = [] (int i) { return wavePeak * (float) std::sin (twoPi * (i % period) / period); };
        const auto out = play (plugin, sine, period * 110, shouldStop);

        if (out.empty())
            return {};

        curve.out.assign (out.end() - period * 2, out.end());

        for (int i = 0; i < period * 2; ++i)
            curve.in.push_back (sine (i));

        // Ten whole periods: every overtone falls on its own line.
        for (int k = 1; k <= 24; ++k)
        {
            double re = 0.0, im = 0.0;

            for (int i = 0; i < period * 10; ++i)
            {
                const double value = out[out.size() - (size_t) (period * 10) + (size_t) i], angle = twoPi * k * i / period;
                re += value * std::cos (angle);
                im += value * std::sin (angle);
            }

            curve.harmonics.push_back (toDecibels (std::hypot (re, im) / (period * 5)));
        }

        const float loudest = *std::max_element (curve.harmonics.begin(), curve.harmonics.end());

        for (auto& value : curve.harmonics)
            value -= loudest;
    }
    else if (kind == Kind::dynamics)
    {
        constexpr int steps = 21, each = 15360, tail = 4096;
        const auto levelOf = [] (int step) { return lowestLevel - lowestLevel * (float) step / (steps - 1); };
        const auto out = play (plugin, [&] (int i)
        {
            return juce::Decibels::decibelsToGain (levelOf (juce::jmin (steps - 1, i / each))) * (float) std::sin (twoPi * testFrequency * i / rate);
        }, steps * each, shouldStop);

        if (out.empty())
            return {};

        for (int step = 0; step < steps; ++step)
        {
            double sum = 0.0;

            for (int i = (step + 1) * each - tail; i < (step + 1) * each; ++i)
                sum += juce::square ((double) out[(size_t) i]);

            curve.in.push_back (levelOf (step));
            curve.out.push_back (toDecibels (std::sqrt (2.0 * sum / tail)));
        }
    }
    else if (kind == Kind::decay)
    {
        juce::Random random (1);
        const int burst = 882, points = 400, step = (int) (rate * decaySeconds) / points;
        const auto out = play (plugin, [&] (int i) { return i < burst ? random.nextFloat() - 0.5f : 0.0f; }, step * points, shouldStop);

        if (out.empty())
            return {};

        for (int p = 0; p < points; ++p)
        {
            double sum = 0.0;

            for (int i = p * step; i < (p + 1) * step; ++i)
                sum += juce::square ((double) out[(size_t) i]);

            curve.out.push_back (toDecibels (std::sqrt (sum / step)));
        }

        const float loudest = *std::max_element (curve.out.begin(), curve.out.end());

        for (auto& value : curve.out)
            value -= loudest;
    }
    else if (kind == Kind::note)
    {
        const int points = 800, step = (int) (rate * noteSeconds) / points;
        const auto out = play (plugin, nullptr, step * points, shouldStop, (int) (rate * 1.5));

        if (out.empty())
            return {};

        // The lowest and highest value of each piece
        for (int p = 0; p < points; ++p)
        {
            const auto range = std::minmax_element (out.begin() + p * step, out.begin() + (p + 1) * step);
            curve.in.push_back (*range.first);
            curve.out.push_back (*range.second);
        }
    }
    else if (kind == Kind::pitch)
    {
        const double frequency = 1000.0;
        const int settle = (int) rate / 2, length = (int) (rate * pitchSeconds), points = 200;
        const auto out = play (plugin, [&] (int i) { return 0.25f * (float) std::sin (twoPi * frequency * i / rate); }, settle + length, shouldStop);

        if (out.empty())
            return {};

        std::vector<double> crossings;

        for (size_t i = (size_t) settle; i < out.size(); ++i)
            if (out[i - 1] < 0.0f && out[i] >= 0.0f)
                crossings.push_back ((double) i - out[i] / (out[i] - out[i - 1]));

        size_t from = 0;

        for (int p = 0; p < points; ++p)
        {
            const double start = settle + (double) length * p / points;

            while (from < crossings.size() && crossings[from] < start)
                ++from;

            // Over eight waves, otherwise the noise of the measurement shows.
            const float cents = from + 8 < crossings.size() ? (float) (1200.0 * std::log2 (8.0 * rate / (crossings[from + 8] - crossings[from]) / frequency))
                                                            : (curve.out.empty() ? 0.0f : curve.out.back());
            curve.out.push_back (std::isfinite (cents) ? juce::jlimit (-2400.0f, 2400.0f, cents) : 0.0f);
        }
    }
    else if (kind == Kind::spectrum)
    {
        // A sawtooth without anything above the audible: whatever is new comes from the plugin.
        std::vector<float> wave ((size_t) 400, 0.0f);

        for (int k = 1; k * rate / 400.0 < 16000.0; ++k)
            for (int i = 0; i < 400; ++i)
                wave[(size_t) i] += (float) (0.2 / k * std::sin (twoPi * k * i / 400.0));

        const Source source = [&] (int i) { return wave[(size_t) (i % 400)]; };
        const auto out = play (plugin, source, (int) (rate * 1.2), shouldStop);

        if (out.empty())
            return {};

        std::vector<float> in;

        for (int i = 0; i < 16384; ++i)
            in.push_back (source (i));

        curve.in = transform (in, true, 400);
        curve.out = transform (out, true, 400);
    }

    curve.kind = kind;
    return curve;
}
}
