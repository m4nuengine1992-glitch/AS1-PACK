#include "InputFilter.h"

void InputFilter::prepare (double sampleRate, int numChannels)
{
    rate = sampleRate;
    usedLowCut = usedHum = 0.0;
    numFilters = 0;
    channels.assign ((size_t) juce::jmax (0, numChannels), {});
}

bool InputFilter::update() noexcept
{
    const double wantedCut = lowCut.load(), wantedHum = hum.load();

    if (juce::exactlyEqual (wantedCut, usedLowCut) && juce::exactlyEqual (wantedHum, usedHum))
        return numFilters > 0;

    usedLowCut = wantedCut;
    usedHum = wantedHum;
    numFilters = 0;
    const auto getSlope = [this] (double hertz) { return 1.0 / std::tan (juce::MathConstants<double>::pi * hertz / rate); };

    // 24 dB per octave without a bump: two in a row
    if (wantedCut > 0.0 && wantedCut < rate * 0.4)
        for (const double q : { 0.541196100146197, 1.306562964876377 })
        {
            const double n = getSlope (wantedCut), scale = 1.0 / (1.0 + n / q + n * n);
            filters[(size_t) numFilters++] = { scale * n * n, -2.0 * scale * n * n, scale * n * n, 2.0 * scale * (1.0 - n * n), scale * (1.0 - n / q + n * n) };
        }

    // Notches 3 Hz wide, the mains never run at exactly the same speed
    for (int k = 1; wantedHum > 0.0 && k <= numOvertones && wantedHum * k < rate * 0.4; ++k)
    {
        const double n = getSlope (wantedHum * k), q = wantedHum * k / 3.0, scale = 1.0 / (1.0 + n / q + n * n);
        filters[(size_t) numFilters++] = { scale * (1.0 + n * n), 2.0 * scale * (1.0 - n * n), scale * (1.0 + n * n), 2.0 * scale * (1.0 - n * n), scale * (1.0 - n / q + n * n) };
    }

    for (auto& channel : channels)
        channel = {};

    return numFilters > 0;
}

void InputFilter::process (int index, const float* in, float* out, int numFrames) noexcept
{
    juce::FloatVectorOperations::copy (out, in, numFrames);

    if (index < 0 || index >= (int) channels.size())
        return;

    auto& channel = channels[(size_t) index];

    for (int f = 0; f < numFilters; ++f)
    {
        const auto& c = filters[(size_t) f];
        auto [z1, z2] = channel.memory[(size_t) f];

        for (int i = 0; i < numFrames; ++i)
        {
            const double x = out[i], y = c.b0 * x + z1;
            z1 = c.b1 * x - c.a1 * y + z2;
            z2 = c.b2 * x - c.a2 * y;
            out[i] = (float) y;
        }

        // A driver that delivers nonsense once must not silence the microphone for good. Nor should silence cost anything.
        const bool isFine = std::isfinite (z1) && std::isfinite (z2) && std::abs (z1) + std::abs (z2) > 1.0e-15;
        channel.memory[(size_t) f] = isFine ? Memory { z1, z2 } : Memory();
    }

    for (int i = 0; i < numFrames && channel.faded < fadeLength; ++i)
        out[i] *= (float) ++channel.faded / (float) fadeLength;
}
