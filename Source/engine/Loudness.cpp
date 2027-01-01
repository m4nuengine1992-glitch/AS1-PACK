#include "Loudness.h"

#include <algorithm>
#include <cmath>

static double toLoudness (double meanSquare)    { return meanSquare > 1.0e-12 ? -0.691 + 10.0 * std::log10 (meanSquare) : Loudness::nothing; }

Loudness::Loudness (double sampleRate)  : stepLength (juce::jmax (1, juce::roundToInt (sampleRate * 0.1)))
{
    // The two filters of the standard, for any sample rate
    {
        const double k = std::tan (juce::MathConstants<double>::pi * 1681.974450955533 / sampleRate), q = 0.7071752369554196;
        const double high = std::pow (10.0, 3.999843853973347 / 20.0), middle = std::pow (high, 0.4996667741545416), a0 = 1.0 + k / q + k * k;
        shelf.b0 = (high + middle * k / q + k * k) / a0;
        shelf.b1 = 2.0 * (k * k - high) / a0;
        shelf.b2 = (high - middle * k / q + k * k) / a0;
        shelf.a1 = 2.0 * (k * k - 1.0) / a0;
        shelf.a2 = (1.0 - k / q + k * k) / a0;
    }
    {
        const double k = std::tan (juce::MathConstants<double>::pi * 38.13547087602444 / sampleRate), q = 0.5003270373238773, a0 = 1.0 + k / q + k * k;
        highPass.b1 = -2.0;
        highPass.b2 = 1.0;
        highPass.a1 = 2.0 * (k * k - 1.0) / a0;
        highPass.a2 = (1.0 - k / q + k * k) / a0;
    }
}

void Loudness::add (const juce::AudioBuffer<float>& audio, int numFrames)
{
    for (int i = 0; i < numFrames; ++i)
    {
        for (int channel = 0; channel < 2; ++channel)
        {
            const float sample = audio.getSample (juce::jmin (channel, audio.getNumChannels() - 1), i);
            const double heard = highPass.process ((size_t) channel, shelf.process ((size_t) channel, sample));
            energy += heard * heard;

            truePeak = juce::jmax (truePeak, std::abs (sample), peaks[(size_t) channel].process (sample));
        }

        if (++inStep == stepLength)
        {
            steps.push_back (energy / stepLength);
            energy = 0.0;
            inStep = 0;
        }
    }
}

double Loudness::getIntegrated() const
{
    std::vector<double> blocks; // 400 ms, each a quarter further

    for (size_t i = 3; i < steps.size(); ++i)
        if (const double mean = (steps[i - 3] + steps[i - 2] + steps[i - 1] + steps[i]) / 4.0; toLoudness (mean) > -70.0)
            blocks.push_back (mean);

    const auto average = [&]
    {
        double sum = 0.0;

        for (const double block : blocks)
            sum += block;

        return blocks.empty() ? 0.0 : sum / (double) blocks.size();
    };
    const double gate = toLoudness (average()) - 10.0;
    std::erase_if (blocks, [&] (double block) { return toLoudness (block) <= gate; });
    return toLoudness (average());
}

double Loudness::getStreamingGain (double integrated, double peak, double extraHeadroom) noexcept
{
    if (integrated <= nothing || peak <= nothing)
        return 0.0;

    const double reserve = juce::jmax (0.0, extraHeadroom);

    if (const double loud = juce::jmin (0.0, -2.0 - reserve - peak); integrated + loud > streaming)
        return loud;

    return juce::jmin (-1.0 - reserve - peak, streaming - integrated);
}
