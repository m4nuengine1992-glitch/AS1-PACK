#pragma once

#include <juce_core/juce_core.h>

#include <array>

/** The highest place of a sound around a sample, also between the samples: four times oversampled, one channel. */
class TruePeak
{
public:
    static constexpr int taps = 24, phases = 4, delay = taps / 2; // samples until something is seen

    float process (float sample) noexcept
    {
        // Kept twice, so that the last ones always lie in one piece
        history[(size_t) position] = history[(size_t) (position + taps)] = sample;
        position = (position + 1) % taps;
        const float* const start = history.data() + position;
        float peak = 0.0f;

        for (const auto& row : getRows())
        {
            float value = 0.0f;

            for (int tap = 0; tap < taps; ++tap)
                value += start[tap] * row[(size_t) tap];

            peak = juce::jmax (peak, std::abs (value));
        }

        return peak;
    }

    void reset() noexcept
    {
        history = {};
        position = 0;
    }

    using Rows = std::array<std::array<float, taps>, phases>;

    static const Rows& getRows()
    {
        static const Rows rows = []
        {
            Rows made;

            for (int phase = 0; phase < phases; ++phase)
            {
                double sum = 0.0;
                std::array<double, taps> values;

                for (int tap = 0; tap < taps; ++tap)
                {
                    const double x = tap - (taps / 2 - 1) - (double) phase / phases, angle = juce::MathConstants<double>::pi * x;
                    const double window = std::pow (std::cos (angle / (taps + 1)), 2.0);
                    values[(size_t) tap] = (std::abs (x) < 1.0e-9 ? 1.0 : std::sin (angle) / angle) * window;
                    sum += values[(size_t) tap];
                }

                for (int tap = 0; tap < taps; ++tap)
                    made[(size_t) phase][(size_t) tap] = (float) (values[(size_t) tap] / sum);
            }

            return made;
        }();
        return rows;
    }

private:
    std::array<float, taps * 2> history {};
    int position = 0;
};
