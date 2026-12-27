#pragma once

#include <JuceHeader.h>
#include <cmath>

// Coefficient math shared by the processor and the curve, so the drawn
// response is the response the six bands actually apply.
namespace EqResponse
{
struct Coeffs
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
};

inline Coeffs makePeak(double sampleRate, double frequency, double q, double gainDb)
{
    Coeffs c;
    if (sampleRate < 1.0)
        return c;
    const double a = std::pow(10.0, gainDb / 40.0);
    const double w = juce::MathConstants<double>::twoPi * juce::jlimit(20.0, sampleRate * 0.45, frequency) / sampleRate;
    const double alpha = std::sin(w) / (2.0 * juce::jmax(0.2, q));
    const double a0 = 1.0 + alpha / a;
    c.b0 = (1.0 + alpha * a) / a0;
    c.b1 = (-2.0 * std::cos(w)) / a0;
    c.b2 = (1.0 - alpha * a) / a0;
    c.a1 = (-2.0 * std::cos(w)) / a0;
    c.a2 = (1.0 - alpha / a) / a0;
    return c;
}

inline Coeffs makeShelf(double sampleRate, double frequency, double gainDb, bool high, double q = 0.7071067811865476)
{
    if (sampleRate < 1.0)
        return {};
    const double a = std::pow(10.0, gainDb / 40.0);
    const double w = juce::MathConstants<double>::twoPi * juce::jlimit(20.0, sampleRate * 0.45, frequency) / sampleRate;
    const double cosine = std::cos(w);
    const double sine = std::sin(w);
    const double alpha = sine / (2.0 * juce::jlimit(0.2, 4.0, q));
    const double root = 2.0 * std::sqrt(a) * alpha;
    double nb0, nb1, nb2, da0, da1, da2;
    if (!high)
    {
        nb0 = a * ((a + 1.0) - (a - 1.0) * cosine + root);
        nb1 = 2.0 * a * ((a - 1.0) - (a + 1.0) * cosine);
        nb2 = a * ((a + 1.0) - (a - 1.0) * cosine - root);
        da0 = (a + 1.0) + (a - 1.0) * cosine + root;
        da1 = -2.0 * ((a - 1.0) + (a + 1.0) * cosine);
        da2 = (a + 1.0) + (a - 1.0) * cosine - root;
    }
    else
    {
        nb0 = a * ((a + 1.0) + (a - 1.0) * cosine + root);
        nb1 = -2.0 * a * ((a - 1.0) + (a + 1.0) * cosine);
        nb2 = a * ((a + 1.0) + (a - 1.0) * cosine - root);
        da0 = (a + 1.0) - (a - 1.0) * cosine + root;
        da1 = 2.0 * ((a - 1.0) - (a + 1.0) * cosine);
        da2 = (a + 1.0) - (a - 1.0) * cosine - root;
    }
    Coeffs c;
    c.b0 = nb0 / da0;
    c.b1 = nb1 / da0;
    c.b2 = nb2 / da0;
    c.a1 = da1 / da0;
    c.a2 = da2 / da0;
    return c;
}

inline Coeffs makeCut(double sampleRate, double frequency, double q, bool high)
{
    Coeffs c;
    if (sampleRate < 1.0)
        return c;
    const double w = juce::MathConstants<double>::twoPi * juce::jlimit(20.0, sampleRate * 0.45, frequency) / sampleRate;
    const double cosine = std::cos(w);
    const double sine = std::sin(w);
    const double alpha = sine / (2.0 * juce::jmax(0.2, q));
    const double a0 = 1.0 + alpha;
    if (high)
    {
        c.b0 = ((1.0 + cosine) * 0.5) / a0;
        c.b1 = (-(1.0 + cosine)) / a0;
        c.b2 = c.b0;
    }
    else
    {
        c.b0 = ((1.0 - cosine) * 0.5) / a0;
        c.b1 = (1.0 - cosine) / a0;
        c.b2 = c.b0;
    }
    c.a1 = (-2.0 * cosine) / a0;
    c.a2 = (1.0 - alpha) / a0;
    return c;
}

inline int allowedType(int band, int type)
{
    const int clamped = juce::jlimit(0, 4, type);

    // Band 1 can cut the lows and band 6 the highs; the inner bands stay bell or shelf.
    if (band == 0)
        return clamped == 1 || clamped == 3 ? clamped : 0;
    if (band == 5)
        return clamped == 2 || clamped == 4 ? clamped : 0;

    return (clamped == 1 || clamped == 2) ? clamped : 0;
}

inline int nextType(int band, int type)
{
    const int current = allowedType(band, type);

    if (band == 0)
        return current == 0 ? 1 : current == 1 ? 3 : 0; // Bell, Low Shelf, Low Cut

    if (band == 5)
        return current == 0 ? 2 : current == 2 ? 4 : 0; // Bell, High Shelf, High Cut

    if (current == 0) return 1;
    if (current == 1) return 2;
    return 0;
}

inline Coeffs makeBand(int type, double sampleRate, double frequency, double q, double gainDb)
{
    if (type == 1) return makeShelf(sampleRate, frequency, gainDb, false, q);
    if (type == 2) return makeShelf(sampleRate, frequency, gainDb, true, q);
    if (type == 3) return makeCut(sampleRate, frequency, q, true);
    if (type == 4) return makeCut(sampleRate, frequency, q, false);
    return makePeak(sampleRate, frequency, q, gainDb);
}

inline double magnitudeDb(const Coeffs& c, double frequency, double sampleRate)
{
    if (sampleRate < 1.0)
        return 0.0;
    const double w = juce::MathConstants<double>::twoPi * frequency / sampleRate;
    const double cos1 = std::cos(w);
    const double sin1 = std::sin(w);
    const double cos2 = std::cos(2.0 * w);
    const double sin2 = std::sin(2.0 * w);
    const double realNum = c.b0 + c.b1 * cos1 + c.b2 * cos2;
    const double imagNum = -(c.b1 * sin1 + c.b2 * sin2);
    const double realDen = 1.0 + c.a1 * cos1 + c.a2 * cos2;
    const double imagDen = -(c.a1 * sin1 + c.a2 * sin2);
    const double mag = std::sqrt((realNum * realNum + imagNum * imagNum)
        / juce::jmax(1.0e-20, realDen * realDen + imagDen * imagDen));
    return 20.0 * std::log10(juce::jmax(1.0e-9, mag));
}
}
