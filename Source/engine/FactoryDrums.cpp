#include "FactoryDrums.h"

#include <array>
#include <cmath>
#include <vector>

namespace
{
constexpr double pi = juce::MathConstants<double>::pi;

/** State variable filter, 12 dB per octave. */
struct Filter
{
    enum class Kind { low, band, high };

    Filter (Kind k, double frequency, double resonance, double rate) : kind (k), sampleRate (rate), damping (1.0 / resonance)   { tune (frequency); }

    void tune (double frequency)
    {
        g = std::tan (pi * juce::jmin (frequency, sampleRate * 0.45) / sampleRate);
        scale = 1.0 / (1.0 + g * (g + damping));
    }

    double next (double x)
    {
        const double high = (x - (damping + g) * state1 - state2) * scale;
        const double band = g * high + state1, low = g * band + state2;
        state1 = g * high + band;
        state2 = g * band + low;
        return kind == Kind::low ? low : kind == Kind::band ? band * damping : high;
    }

    Kind kind;
    double sampleRate, damping, g = 0.0, scale = 1.0, state1 = 0.0, state2 = 0.0;
};

using Kind = Filter::Kind;

/** Rounds the edges of a square, otherwise it folds back and rings out of tune. */
double softSquare (double phase, double step)
{
    const auto edge = [step] (double p)
    {
        if (p < step)
        {
            const double t = p / step;
            return t + t - t * t - 1.0;
        }

        if (p > 1.0 - step)
        {
            const double t = (p - 1.0) / step;
            return t * t + t + t + 1.0;
        }

        return 0.0;
    };

    return (phase < 0.5 ? 1.0 : -1.0) + edge (phase) - edge (std::fmod (phase + 0.5, 1.0));
}

double fade (double t, double time)     { return t < 0.0 ? 0.0 : std::exp (-t / time); }

/** A sound while it is drawn. In the middle and dry: effects are up to whoever uses it. */
class Canvas
{
public:
    Canvas (int seed, double sampleRate, double seconds)
        : rate (sampleRate), random (seed), out ((size_t) (seconds * sampleRate))  {}

    /** A sine that falls from one pitch to another. */
    void drop (double from, double to, double fall, double time, double level, double hold = 0.0)
    {
        double phase = 0.0;

        for (size_t i = 0; i < out.size(); ++i)
        {
            const double t = (double) i / rate;
            out[i] += level * std::sin (phase) * (t < hold ? 1.0 : fade (t - hold, time)) * juce::jmin (1.0, t * 1500.0);
            phase += 2.0 * pi * (to + (from - to) * fade (t, fall)) / rate;
        }
    }

    /** Noise between two frequencies. */
    void noise (double lowCut, double highCut, double time, double level, double start = 0.0)
    {
        Filter high (Kind::high, lowCut, 0.71, rate), low (Kind::low, highCut, 0.71, rate);

        for (auto i = (size_t) (start * rate); i < out.size(); ++i)
        {
            const double t = (double) i / rate - start;
            out[i] += level * low.next (high.next (random.nextDouble() * 2.0 - 1.0)) * fade (t, time) * juce::jmin (1.0, t / 0.0002);
        }
    }

    /** Six squares that do not fit together, as in the cymbals of the old drum machines. The top closes as it fades. */
    void metal (double pitch, double lowCut, double top, double end, double time, double level)
    {
        static constexpr std::array<double, 6> tones { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
        Filter high (Kind::high, lowCut, 0.8, rate), steeper (Kind::high, lowCut, 0.71, rate), low (Kind::low, top, 0.71, rate);
        std::array<double, 6> phases { 0.0, 0.31, 0.57, 0.83, 0.12, 0.44 };

        for (size_t i = 0; i < out.size(); ++i)
        {
            const double t = (double) i / rate;
            double sum = 0.0;

            for (size_t n = 0; n < tones.size(); ++n)
            {
                const double step = tones[n] * pitch / rate;
                sum += softSquare (phases[n], step);
                phases[n] = std::fmod (phases[n] + step, 1.0);
            }

            if (i % 32 == 0)
                low.tune (end + (top - end) * fade (t, time));

            out[i] += level * low.next (steeper.next (high.next (sum / 6.0))) * fade (t, time);
        }
    }

    /** Brings the peak to a level and makes sure that the end is silent. */
    juce::AudioBuffer<float> finish (double target) const
    {
        juce::AudioBuffer<float> result (2, (int) out.size());
        const double tail = 0.012 * rate;
        double peak = 0.001;

        for (const double x : out)
            peak = juce::jmax (peak, std::abs (x));

        for (size_t i = 0; i < out.size(); ++i)
            for (int side = 0; side < 2; ++side)
                result.setSample (side, (int) i, (float) (out[i] * target / peak * juce::jmin (1.0, (double) (out.size() - i) / tail)));

        return result;
    }

    const double rate;
    juce::Random random;
    std::vector<double> out;
};
}

juce::AudioBuffer<float> makeFactoryDrum (DrumStyle style, int pad, double rate)
{
    const auto by = [style] (double h, double d, double s) { return style == DrumStyle::hard ? h : style == DrumStyle::dirty ? d : s; };
    static constexpr std::array<double, 16> lengths { 1.0, 0.25, 0.7, 0.7, 0.9, 1.0, 0.3, 0.9, 0.16, 0.8, 1.1, 3.0, 3.0, 3.2, 3.5, 2.4 };
    Canvas c (4000 + (int) style * 16 + pad, rate, juce::isPositiveAndBelow (pad, 16) ? lengths[(size_t) pad] : 0.1);
    double target = 0.85;

    switch (pad)
    {
        case 0:     // kick
            c.drop (by (210, 190, 130), by (51, 49, 46), by (0.028, 0.03, 0.035), by (0.17, 0.2, 0.32), 1.0, by (0.05, 0.05, 0.02));
            c.drop (by (900, 700, 420), 90, 0.006, 0.01, by (0.18, 0.18, 0.12));
            c.noise (700, 5000, 0.006, by (0.5, 0.7, 0.25));
            break;

        case 1:     // rim
            c.drop (520, 480, 0.01, 0.022, 0.8);
            c.drop (1750, 1660, 0.01, 0.012, 0.45);
            c.noise (900, 5500, 0.008, 0.5);
            break;

        case 2:     // snare
            c.drop (by (270, 250, 230), by (188, 176, 180), 0.018, by (0.09, 0.1, 0.11), 0.8);
            c.drop (by (430, 400, 390), by (330, 310, 320), 0.012, 0.07, 0.5);
            c.noise (420, 1700, by (0.1, 0.12, 0.09), 1.5);
            c.noise (1500, by (9500, 7500, 8500), by (0.14, 0.17, 0.12), by (1.1, 1.15, 0.85));
            break;

        case 3:     // clap
            for (const double at : { 0.0, 0.0105, 0.021 })
                c.noise (650, 3200, 0.0045, 1.2, at);

            c.noise (650, 2600, by (0.09, 0.1, 0.12), 1.1, 0.031);
            c.noise (2200, 8500, 0.06, 0.45, 0.031);
            break;

        case 4:     // a deeper snare
            c.drop (215, 142, 0.025, 0.13, 0.9);
            c.drop (340, 252, 0.015, 0.08, 0.5);
            c.noise (300, 1500, 0.15, 1.4);
            c.noise (1100, by (7000, 5600, 6200), 0.2, 0.95);
            break;

        case 5: case 7: case 9:     // toms
        {
            const double pitch = pad == 5 ? 74.0 : pad == 7 ? 108.0 : 156.0;
            c.drop (pitch * 1.7, pitch, 0.045, pad == 5 ? 0.24 : pad == 7 ? 0.2 : 0.16, 1.0);
            c.drop (pitch * 2.6, pitch * 1.59, 0.03, 0.09, 0.35);
            c.noise (300, 2500, 0.02, 0.9);
            break;
        }

        case 6: case 8:     // closed hats
            c.metal (by (1.0, 0.94, 1.06), by (6400, 5000, 7000), 13000, 9000, pad == 6 ? 0.045 : 0.02, 1.6);
            c.noise (by (6000, 4500, 6500), 11500, pad == 6 ? 0.03 : 0.013, 0.7);
            c.noise (2000, 5000, 0.003, 0.2);
            target = 0.42;
            break;

        case 10:    // open hat
            c.metal (by (1.0, 0.94, 1.06), by (6000, 4800, 6600), 12500, 8000, by (0.26, 0.24, 0.3), 1.6);
            c.noise (by (5500, 4200, 6000), 11000, by (0.2, 0.2, 0.24), 0.6);
            target = 0.42;
            break;

        case 11:    // bell: the partials of a church bell, with the deep hum below
            for (const auto& [partial, level, time] : { std::array { 0.5, 0.45, 1.1 }, { 1.0, 0.8, 0.8 }, { 1.2, 0.35, 0.55 }, { 1.5, 0.22, 0.4 }, { 2.0, 0.4, 0.35 }, { 2.67, 0.12, 0.18 } })
                c.drop (207.65 * partial, 207.65 * partial, 1.0, time, level * 0.6);

            c.noise (500, 2500, 0.008, 0.25);
            break;

        case 12:    // 808
            c.drop (by (130, 150, 105), 43.65, 0.028, by (0.85, 0.9, 1.0), 1.0, 0.05);
            c.drop (by (260, 300, 210), 87.3, 0.028, by (0.5, 0.6, 0.4), by (0.1, 0.18, 0.04));
            c.noise (600, 2500, 0.005, by (0.25, 0.35, 0.1));
            break;

        case 13:    // crash
            c.metal (by (1.31, 1.2, 1.4), 3400, 13000, 6000, 0.7, 0.9);
            c.noise (3000, 10500, 0.6, 0.6);
            c.noise (900, 3500, 0.12, 0.35);
            target = 0.5;
            break;

        case 14:    // impact
            c.drop (95, 31, 0.12, 0.9, 1.0);
            c.drop (190, 62, 0.1, 0.35, 0.4);
            c.noise (60, 420, 0.7, 1.3);
            c.noise (300, 3000, 0.25, 0.9);
            break;

        case 15:    // vinyl and hum
            c.noise (180, 5500, 0.8, 0.6);

            for (size_t i = 0; i < c.out.size(); ++i)
                if (c.random.nextDouble() < 14.0 / rate)
                {
                    const double click = (c.random.nextDouble() - 0.5) * 0.8;

                    for (size_t k = 0; k < 24 && i + k < c.out.size(); ++k)
                        c.out[i + k] += click * std::exp (-(double) k / 5.0);
                }

            target = 0.45;
            break;

        default:
            break;
    }

    return c.finish (target);
}
