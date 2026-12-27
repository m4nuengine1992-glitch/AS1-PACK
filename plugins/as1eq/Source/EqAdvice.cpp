// What the four-band equaliser suggests, see EqAdvice.h.

#include "EqAdvice.h"

#include <JuceHeader.h>
#include <cmath>
#include <utility>

namespace
{
#include "EqResponse.h"

struct Point { float frequency, dB; };

// Rounded by hand: speech as in long-term averages, with the brighter top of a close microphone, and a mix with strong
// lows that falls faster towards the top. Starting points, not measurements of finished songs.
constexpr std::array<Point, 13> vocalCurve { { { 40, -40 }, { 80, -18 }, { 100, -9 }, { 160, -3.5f }, { 250, 0 }, { 500, 0 }, { 800, -3.5f }, { 1250, -7 },
                                               { 2000, -9 }, { 4000, -10.5f }, { 8000, -12 }, { 12500, -15 }, { 16000, -20 } } };
constexpr std::array<Point, 10> mixCurve { { { 40, -4 }, { 60, 0 }, { 100, 0 }, { 200, -3 }, { 500, -6 }, { 1000, -8.5f }, { 2000, -11 }, { 4000, -14 }, { 8000, -18 }, { 16000, -27 } } };

template <size_t n>
float readCurve (const std::array<Point, n>& curve, float frequency)
{
    for (size_t i = 1; i < n; ++i)
        if (frequency <= curve[i].frequency)
        {
            const float place = std::log (juce::jmax (frequency, curve[i - 1].frequency) / curve[i - 1].frequency) / std::log (curve[i].frequency / curve[i - 1].frequency);
            return curve[i - 1].dB + place * (curve[i].dB - curve[i - 1].dB);
        }

    return curve.back().dB;
}

using Levels = EqAdvice::Levels;
constexpr int numPoints = EqAdvice::numPoints;

/** A straight line through the neighbours at every point, so an even slope is no deviation, at the ends neither. */
Levels smoothen (const Levels& levels, const Levels& weights, float octaves)
{
    Levels result {};

    for (int i = 0; i < numPoints; ++i)
    {
        double s0 = 1.0e-9, s1 = 0.0, s2 = 1.0e-9, t0 = 0.0, t1 = 0.0;

        for (int j = 0; j < numPoints; ++j)
        {
            const double x = (j - i) / 6.0, w = weights[(size_t) j] * std::exp (-0.5 * x * x / (octaves * octaves));
            s0 += w;
            s1 += w * x;
            s2 += w * x * x;
            t0 += w * levels[(size_t) j];
            t1 += w * x * levels[(size_t) j];
        }

        const double determinant = s0 * s2 - s1 * s1;
        result[(size_t) i] = (float) (determinant > 1.0e-6 ? (t0 * s2 - t1 * s1) / determinant : t0 / s0);
    }

    return result;
}

void centre (Levels& values, const Levels& weights)
{
    float sum = 0.0f, all = 1.0e-9f;

    for (size_t i = 0; i < values.size(); ++i)
    {
        sum += weights[i] * values[i];
        all += weights[i];
    }

    for (auto& v : values)
        v -= sum / all;
}

struct Candidate { float frequency, q; Levels shape; };
}

float EqAdvice::getTarget (Profile profile, float frequency)
{
    return profile == vocal ? readCurve (vocalCurve, frequency) : profile == mix ? readCurve (mixCurve, frequency) : 0.0f;
}

EqAdvice::Suggestion EqAdvice::suggest (const Levels& levels, Profile profile)
{
    // It corrects part of the way only and boosts less than it cuts: a voice may keep its character.
    constexpr float share = 0.6f, mostBoost = 4.0f, mostCut = -8.0f, reference = 6.0f, thrift = 0.6f;

    struct Range { int type; float low, high; };
    static constexpr std::array<Range, numBands> ranges { { { 1, 60.0f, 250.0f }, { 0, 150.0f, 1200.0f }, { 0, 1200.0f, 6500.0f }, { 2, 5000.0f, 12000.0f } } };
    static constexpr std::array<Band, numBands> resting { { { 1, 100.0f, 0.0f, 0.71f }, { 0, 350.0f, 0.0f, 1.0f }, { 0, 2500.0f, 0.0f, 1.0f }, { 2, 9000.0f, 0.0f, 0.71f } } };

    Suggestion result;
    result.bands = resting;
    const float loudest = *std::max_element (levels.begin(), levels.end());

    if (! std::isfinite (loudest) || loudest < -100.0f)
        return result;

    // Where next to nothing plays there is nothing to judge.
    Levels weights {};

    for (size_t i = 0; i < weights.size(); ++i)
        weights[i] = juce::jlimit (0.0f, 1.0f, (levels[i] - loudest + 45.0f) / 10.0f);

    auto& wish = result.wish;

    if (profile == neutral)
    {
        const auto wide = smoothen (levels, weights, 1.2f), fine = smoothen (levels, weights, 0.12f);

        for (size_t i = 0; i < wish.size(); ++i)
            wish[i] = wide[i] - fine[i];
    }
    else
    {
        const auto fine = smoothen (levels, weights, 0.25f);

        for (int i = 0; i < numPoints; ++i)
        {
            const float target = getTarget (profile, getFrequency (i));
            wish[(size_t) i] = target - fine[(size_t) i];
            weights[(size_t) i] *= juce::jlimit (0.0f, 1.0f, (target + 30.0f) / 10.0f); // a voice has no bass to judge
        }
    }

    centre (wish, weights);

    for (size_t i = 0; i < wish.size(); ++i)
        wish[i] = weights[i] > 0.0f ? juce::jlimit (-15.0f, 15.0f, share * wish[i]) : 0.0f;

    // Every place a band could have, as dB per dB
    std::array<std::vector<Candidate>, numBands> candidates;

    for (size_t b = 0; b < ranges.size(); ++b)
        for (float f = ranges[b].low; f <= ranges[b].high * 1.001f; f *= std::pow (2.0f, 1.0f / 6.0f))
            for (const float q : { 0.7f, 1.0f, 1.4f, 2.0f, 3.0f })
            {
                if (ranges[b].type != 0 && q > 0.8f)
                    break;

                const auto prototype = EqResponse::makePrototype (ranges[b].type, q, reference);
                Candidate c { f, ranges[b].type == 0 ? q : 0.71f, {} };

                for (int i = 0; i < numPoints; ++i)
                    c.shape[(size_t) i] = (float) (10.0 * std::log10 (prototype.power (getFrequency (i) / f))) / reference;

                centre (c.shape, weights); // the level as a whole is not up to the bands
                candidates[b].push_back (c);
            }

    // One band after the other gets the place where it helps most, until nothing moves any more.
    std::array<const Candidate*, numBands> chosen {};
    std::array<float, numBands> gains {};
    auto rest = wish;
    centre (rest, weights);

    for (int round = 0; round < 40; ++round)
    {
        float moved = 0.0f;

        for (size_t b = 0; b < ranges.size(); ++b)
        {
            if (chosen[b] != nullptr)
                for (size_t i = 0; i < rest.size(); ++i)
                    rest[i] += gains[b] * chosen[b]->shape[i];

            const float before = gains[b];
            const auto* const old = chosen[b];
            float best = 0.0f;
            gains[b] = 0.0f;
            chosen[b] = nullptr;

            for (const auto& c : candidates[b])
            {
                float match = 0.0f, own = thrift;

                for (size_t i = 0; i < rest.size(); ++i)
                {
                    match += weights[i] * rest[i] * c.shape[i];
                    own += weights[i] * c.shape[i] * c.shape[i];
                }

                const float gain = juce::jlimit (mostCut, mostBoost, match / own), use = gain * (2.0f * match - gain * own);

                if (use > best)
                {
                    best = use;
                    gains[b] = gain;
                    chosen[b] = &c;
                }
            }

            if (chosen[b] != nullptr)
                for (size_t i = 0; i < rest.size(); ++i)
                    rest[i] -= gains[b] * chosen[b]->shape[i];

            moved = juce::jmax (moved, old == chosen[b] ? std::abs (gains[b] - before) : 1.0f);
        }

        if (moved < 0.01f)
            break;
    }

    for (size_t b = 0; b < ranges.size(); ++b)
        if (chosen[b] != nullptr && std::abs (gains[b]) >= 0.5f) // less is not worth a filter
            result.bands[b] = { ranges[b].type, chosen[b]->frequency, gains[b], chosen[b]->q };

    return result;
}

//==============================================================================
EqAdvice::Listener::Listener (double sampleRate, double seconds)
    : rate (juce::jmax (8000.0, sampleRate)), order (rate <= 50000.0 ? 13 : rate <= 100000.0 ? 14 : 15), size (1 << order),
      numWanted (juce::jmax (1, juce::roundToInt (seconds * rate / (size / 2)))), fft (order),
      recent ((size_t) size), work ((size_t) size), bins ((size_t) size), window ((size_t) size), power ((size_t) size / 2, 0.0)
{
    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * (float) std::cos (juce::MathConstants<double>::twoPi * i / size);
}

void EqAdvice::Listener::add (const float* left, const float* right, int count)
{
    for (int i = 0; i < count; ++i)
    {
        recent[(size_t) filled++] = { left[i], right[i] };

        if (filled == size)
        {
            analyse();
            std::copy (recent.begin() + size / 2, recent.end(), recent.begin());
            filled = size / 2;
        }
    }
}

void EqAdvice::Listener::analyse()
{
    double energy = 0.0;

    for (const auto& s : recent)
        energy += std::norm (s);

    hearing = energy / (2.0 * size) > 3.0e-6; // -55 dB

    if (! hearing || numHeard >= numWanted)
        return;

    for (size_t i = 0; i < work.size(); ++i)
        work[i] = recent[i] * window[i];

    // Left is the real part and right the imaginary one: a bin and its mirror image together hold the power of both.
    fft.perform (work.data(), bins.data(), false);

    for (size_t i = 1; i < power.size(); ++i)
        power[i] += (double) std::norm (bins[i]) + (double) std::norm (bins[bins.size() - i]);

    ++numHeard;
}

EqAdvice::Levels EqAdvice::Listener::getLevels() const
{
    Levels levels {};

    for (int p = 0; p < numPoints; ++p)
    {
        const double middle = getFrequency (p) * size / rate, reach = std::pow (2.0, 1.0 / 6.0);
        const double from = juce::jmin (middle / reach, (double) power.size() - 1.5), to = juce::jmin (middle * reach, (double) power.size() - 0.5);
        double sum = 0.0;

        for (int i = juce::jmax (1, (int) from); i <= juce::jmin ((int) power.size() - 1, (int) to + 1); ++i)
            sum += power[(size_t) i] * juce::jmax (0.0, juce::jmin (to, i + 0.5) - juce::jmax (from, i - 0.5));

        levels[(size_t) p] = (float) (10.0 * std::log10 (juce::jmax (1.0e-20, sum / juce::jmax (1, numHeard) / ((double) size * size))));
    }

    return levels;
}
