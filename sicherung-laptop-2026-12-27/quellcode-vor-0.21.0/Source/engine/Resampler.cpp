#include "Resampler.h"

#include <cmath>
#include <emmintrin.h>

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
    const double cutoff = juce::jmin (1.0, targetRate / sourceRate) * 0.96;
    halfWidth = (int) std::ceil (zeroCrossings / cutoff) + 1;
    halfWidth += halfWidth % 2; // rows of four weights at a time

    const double beta = 9.0, norm = besselI0 (beta);
    kernel.reserve ((size_t) ((numPhases + 1) * 2 * halfWidth));

    for (int phase = 0; phase <= numPhases; ++phase)
    {
        for (int i = 0; i < 2 * halfWidth; ++i)
        {
            const double x = std::abs (i - halfWidth + 1 - (double) phase / numPhases) * cutoff;
            const double edge = x / zeroCrossings, px = juce::MathConstants<double>::pi * x;
            const double window = edge < 1.0 ? besselI0 (beta * std::sqrt (1.0 - edge * edge)) / norm : 0.0;
            kernel.push_back ((float) ((x < 1.0e-9 ? 1.0 : std::sin (px) / px) * window * cutoff));
        }
    }
}

juce::int64 Resampler::toOutputLength (juce::int64 sourceFrames) const noexcept
{
    return passThrough ? sourceFrames : (juce::int64) std::ceil ((double) sourceFrames / step);
}

std::pair<float, float> Resampler::interpolate (const float* left, const float* right, juce::int64 sourceStart, double sourcePosition) const noexcept
{
    const double whole = std::floor (sourcePosition), place = (sourcePosition - whole) * numPhases;
    const int phase = juce::jmin ((int) place, numPhases - 1), width = 2 * halfWidth;
    const auto offset = (std::ptrdiff_t) ((juce::int64) whole - halfWidth + 1 - sourceStart);
    const float* a = kernel.data() + phase * width;
    const float* b = a + width;
    left += offset;
    right += offset;

    const auto between = _mm_set1_ps ((float) (place - phase));
    auto sumLeft = _mm_setzero_ps(), sumRight = _mm_setzero_ps();

    for (int i = 0; i < width; i += 4)
    {
        const auto low = _mm_loadu_ps (a + i);
        const auto weights = _mm_add_ps (low, _mm_mul_ps (between, _mm_sub_ps (_mm_loadu_ps (b + i), low)));
        sumLeft = _mm_add_ps (sumLeft, _mm_mul_ps (weights, _mm_loadu_ps (left + i)));
        sumRight = _mm_add_ps (sumRight, _mm_mul_ps (weights, _mm_loadu_ps (right + i)));
    }

    alignas (16) float l[4], r[4];
    _mm_store_ps (l, sumLeft);
    _mm_store_ps (r, sumRight);
    return { (l[0] + l[1]) + (l[2] + l[3]), (r[0] + r[1]) + (r[2] + r[3]) };
}
