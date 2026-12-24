#include "Resampler.h"

#include <cmath>

namespace
{
double besselI0 (double x)
{
    double sum = 1.0, term = 1.0;

    for (int k = 1; k < 64; ++k)
    {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;

        if (term < 1.0e-14 * sum)
            break;
    }

    return sum;
}
}

Resampler::Resampler (double sourceRate, double targetRate)
    : step (sourceRate / targetRate),
      passThrough (std::abs (sourceRate - targetRate) < 1.0e-6)
{
    if (passThrough)
    {
        step = 1.0;
        return;
    }

    // Going down in rate, everything above the new Nyquist has to go. The small margin
    // puts the filter's transition band below the limit rather than across it.
    cutoff = juce::jmin (1.0, targetRate / sourceRate) * 0.96;
    halfWidth = (int) std::ceil (zeroCrossings / cutoff) + 1;

    const double beta = 9.0, norm = besselI0 (beta);
    kernel.resize ((size_t) (zeroCrossings * tableResolution + 2), 0.0f);

    for (int i = 0; i <= zeroCrossings * tableResolution; ++i)
    {
        const double x = (double) i / tableResolution;
        const double edge = x / zeroCrossings;
        const double window = besselI0 (beta * std::sqrt (juce::jmax (0.0, 1.0 - edge * edge))) / norm;
        const double px = juce::MathConstants<double>::pi * x;
        kernel[(size_t) i] = (float) ((i == 0 ? 1.0 : std::sin (px) / px) * window * cutoff);
    }
}

juce::int64 Resampler::toOutputLength (juce::int64 sourceFrames) const noexcept
{
    return passThrough ? sourceFrames : (juce::int64) std::ceil ((double) sourceFrames / step);
}

float Resampler::interpolate (const float* source, juce::int64 sourceStart, double sourcePosition) const noexcept
{
    const auto first = (juce::int64) std::floor (sourcePosition) - halfWidth + 1;
    const float* in = source + (first - sourceStart);
    double sum = 0.0;

    for (int i = 0; i < 2 * halfWidth; ++i)
    {
        const double x = std::abs ((double) (first + i) - sourcePosition) * cutoff * tableResolution;
        const int index = (int) x;

        if (index < zeroCrossings * tableResolution)
        {
            const float a = kernel[(size_t) index], b = kernel[(size_t) index + 1];
            sum += (double) in[i] * (a + (b - a) * (float) (x - index));
        }
    }

    return (float) sum;
}
