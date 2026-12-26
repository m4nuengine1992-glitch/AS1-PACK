#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>

// Coefficient math shared by the processor and the curve, so the drawn
// response is the response the six bands actually apply.
namespace EqResponse
{
struct Coeffs
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
};

constexpr int bandCount = 6;

inline juce::String bandParameterId(int band, const char* suffix)
{
    return "eq" + juce::String(band + 1) + suffix;
}

// Analog prototype with its corner at 1 rad/s: (n2 s^2 + n1 s + n0) / (d2 s^2 + d1 s + d0).
struct Prototype
{
    double n2, n1, n0, d2, d1, d0;

    // Squared magnitude at a frequency given relative to the corner.
    double power(double relative) const
    {
        const double w2 = relative * relative;
        const double nr = n0 - n2 * w2, dr = d0 - d2 * w2;
        return (nr * nr + n1 * n1 * w2) / (dr * dr + d1 * d1 * w2);
    }
};

inline Prototype makePrototype(int type, double q, double gainDb)
{
    const double a = std::pow(10.0, gainDb / 40.0);
    const double shelf = std::sqrt(2.0 * a);
    switch (type)
    {
        case 1: return { a, a * shelf, a * a, a, shelf, 1.0 };
        case 2: return { a * a, a * shelf, a, 1.0, shelf, a };
        case 3: return { 1.0, 0.0, 0.0, 1.0, 1.0 / q, 1.0 };
        case 4: return { 0.0, 0.0, 1.0, 1.0, 1.0 / q, 1.0 };
        default: return { 1.0, a / q, 1.0, 1.0, 1.0 / (a * q), 1.0 };
    }
}

// Squared magnitude of p0 + p1/z + p2/z^2 with x = sin^2(w/2).
inline double polynomialPower(double p0, double p1, double p2, double x)
{
    const double dc = p0 + p1 + p2, nyquist = p0 - p1 + p2;
    return juce::jmax(1.0e-30, dc * dc * (1.0 - x) + nyquist * nyquist * x - 16.0 * p0 * p2 * x * (1.0 - x));
}

inline double power(const Coeffs& c, double x)
{
    return polynomialPower(c.b0, c.b1, c.b2, x) / polynomialPower(1.0, c.a1, c.a2, x);
}

inline Coeffs inverse(const Coeffs& c)
{
    return { 1.0 / c.b0, c.a1 / c.b0, c.a2 / c.b0, c.b1 / c.b0, c.b2 / c.b0 };
}

// First draft: analog poles mapped with z = e^s, zeros set so the magnitude is right at DC, at one
// frequency around the corner and at Nyquist. Good everywhere except close to Nyquist.
inline Coeffs draftBand(int type, double sampleRate, double frequency, double q, double gainDb)
{
    const auto prototype = makePrototype(type, q, gainDb);
    const double w = juce::MathConstants<double>::twoPi * frequency / sampleRate;
    const double b = 0.5 * prototype.d1 / prototype.d2, c = prototype.d0 / prototype.d2;
    const double root = b * b - c;
    Coeffs r;
    r.a2 = std::exp(-2.0 * b * w);
    r.a1 = root < 0.0 ? -2.0 * std::exp(-b * w) * std::cos(std::sqrt(-root) * w)
        : -(std::exp((std::sqrt(root) - b) * w) + std::exp((-std::sqrt(root) - b) * w));

    const double matchHz = juce::jmin(frequency, type == 0 || type == 4 ? 0.45 * sampleRate : 0.25 * sampleRate);
    const double sine = std::sin(juce::MathConstants<double>::pi * matchHz / sampleRate);
    const double x = sine * sine;
    const double wanted = prototype.power(matchHz / frequency) * polynomialPower(1.0, r.a1, r.a2, x);
    if (type == 3)
    {
        // The double zero at DC stays exact, so the slope never flattens out.
        r.b0 = std::sqrt(wanted) / (4.0 * x);
        r.b1 = -2.0 * r.b0;
        r.b2 = r.b0;
        return r;
    }
    const double dc = juce::square(1.0 + r.a1 + r.a2) * prototype.power(0.0);
    const double nyquist = juce::square(1.0 - r.a1 + r.a2) * prototype.power(0.5 * sampleRate / frequency);
    const double middle = (wanted - dc * (1.0 - x) - nyquist * x) / (4.0 * x * (1.0 - x));
    const double half = 0.5 * (std::sqrt(dc) + std::sqrt(nyquist));
    r.b0 = 0.5 * (half + std::sqrt(juce::jmax(0.0, half * half + middle)));
    r.b1 = 0.5 * (std::sqrt(dc) - std::sqrt(nyquist));
    r.b2 = -middle / (4.0 * r.b0);
    return r;
}

// Fits the digital band to the analog curve in dB up to 20 kHz (Levenberg-Marquardt).
// Poles and zeros are described by reflection coefficients behind tanh, so no step can
// leave the stable, minimum-phase range. A draft that is already within 0.05 dB is kept.
inline Coeffs refineBand(Coeffs draft, int type, double sampleRate, double frequency, double q, double gainDb)
{
    constexpr int points = 35, maximumSize = 5;
    using Parameters = std::array<double, maximumSize>;
    using Errors = std::array<double, points>;
    const bool lowCut = type == 3;
    const int size = lowCut ? 3 : maximumSize;

    const auto prototype = makePrototype(type, q, gainDb);
    const double top = juce::jmin(20000.0, 0.4999 * sampleRate);
    const double lowest = juce::jmin(20.0, 0.5 * top), start = juce::jmin(0.3 * frequency, 0.2 * top);
    constexpr std::array<double, 7> around { -2.0, -1.0, -0.5, 0.0, 0.5, 1.0, 2.0 };
    Errors xs {}, wanted {}, weight {};
    for (int i = 0; i < points; ++i)
    {
        const double hz = i < 14 ? lowest * std::pow(top / lowest, (double) i / 13.0)
            : (i < 28 ? start + (top - start) * (double) (i - 14) / 13.0
                : juce::jlimit(lowest, top, frequency * std::exp2(around[(size_t) (i - 28)] * 0.72 / juce::jmax(0.7, q))));
        const double sine = std::sin(juce::MathConstants<double>::pi * hz / sampleRate);
        xs[(size_t) i] = sine * sine;
        wanted[(size_t) i] = 10.0 * std::log10(juce::jmax(1.0e-30, prototype.power(hz / frequency)));
        weight[(size_t) i] = wanted[(size_t) i] < -30.0 ? 0.05 : 1.0;
    }

    auto evaluate = [&](const Coeffs& c, Errors& errors)
    {
        double sum = 0.0;
        for (size_t i = 0; i < (size_t) points; ++i)
        {
            errors[i] = (10.0 * std::log10(power(c, xs[i])) - wanted[i]) * weight[i];
            sum += errors[i] * errors[i];
        }
        return sum;
    };
    auto largest = [](const Errors& errors)
    {
        double peak = 0.0;
        for (const double e : errors)
            peak = juce::jmax(peak, std::abs(e));
        return peak;
    };

    Errors errors {};
    double sum = evaluate(draft, errors);
    if (largest(errors) < 0.05)
        return draft;

    auto bounded = [](double v) { return std::atanh(juce::jlimit(-1.0 + 1.0e-9, 1.0 - 1.0e-9, v)); };
    auto toCoeffs = [&](const Parameters& p)
    {
        Coeffs c;
        c.a2 = std::tanh(p[1]);
        c.a1 = std::tanh(p[2]) * (1.0 + c.a2);
        c.b0 = std::exp(p[0]);
        const double zero = lowCut ? 1.0 : std::tanh(p[3]);
        c.b1 = c.b0 * (lowCut ? -2.0 : std::tanh(p[4]) * (1.0 + zero));
        c.b2 = c.b0 * zero;
        return c;
    };
    Parameters p { std::log(draft.b0), bounded(draft.a2), bounded(draft.a1 / (1.0 + draft.a2)),
        bounded(draft.b2 / draft.b0), bounded(draft.b1 / (draft.b0 + draft.b2)) };
    if (lowCut)
        p[3] = p[4] = 0.0;
    auto best = toCoeffs(p);
    sum = evaluate(best, errors);

    double damping = 0.01;
    for (int iteration = 0; iteration < 12; ++iteration)
    {
        std::array<Errors, maximumSize> slope {};
        for (int n = 0; n < size; ++n)
        {
            constexpr double step = 1.0e-5;
            auto moved = p;
            moved[(size_t) n] += step;
            evaluate(toCoeffs(moved), slope[(size_t) n]);
            for (size_t i = 0; i < (size_t) points; ++i)
                slope[(size_t) n][i] = (slope[(size_t) n][i] - errors[i]) / step;
        }
        std::array<Parameters, maximumSize> normal {};
        Parameters gradient {};
        for (size_t r = 0; r < (size_t) size; ++r)
        {
            for (size_t c = 0; c < (size_t) size; ++c)
                for (size_t i = 0; i < (size_t) points; ++i)
                    normal[r][c] += slope[r][i] * slope[c][i];
            for (size_t i = 0; i < (size_t) points; ++i)
                gradient[r] += slope[r][i] * errors[i];
        }

        bool improved = false, converged = false;
        for (; damping < 1.0e8 && ! improved; )
        {
            auto matrix = normal;
            auto change = gradient;
            for (size_t n = 0; n < (size_t) size; ++n)
                matrix[n][n] += damping * (normal[n][n] + 1.0e-9);
            // Damped normal equations are positive definite, so elimination needs no pivoting.
            for (size_t n = 0; n < (size_t) size; ++n)
                for (size_t r = n + 1; r < (size_t) size; ++r)
                {
                    const double factor = matrix[r][n] / matrix[n][n];
                    for (size_t c = n; c < (size_t) size; ++c)
                        matrix[r][c] -= factor * matrix[n][c];
                    change[r] -= factor * change[n];
                }
            for (size_t n = (size_t) size; n-- > 0; )
            {
                for (size_t c = n + 1; c < (size_t) size; ++c)
                    change[n] -= matrix[n][c] * change[c];
                change[n] /= matrix[n][n];
            }
            auto candidate = p;
            for (size_t n = 0; n < (size_t) size; ++n)
                candidate[n] -= change[n];
            const auto coeffs = toCoeffs(candidate);
            Errors next {};
            const double nextSum = evaluate(coeffs, next);
            if (std::isfinite(nextSum) && nextSum < sum)
            {
                converged = sum - nextSum < 1.0e-4 * sum;
                p = candidate;
                best = coeffs;
                errors = next;
                sum = nextSum;
                damping *= 0.2;
                improved = true;
            }
            else
                damping *= 6.0;
        }
        if (! improved || converged || largest(errors) < 0.03)
            break;
    }
    return best;
}

// Bilinear low and high pass for the module filters outside the EQ.
// high = true gives a high-pass (the "Low Cut" band type), false a low-pass.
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

// Band types: 0 bell, 1 low shelf, 2 high shelf, 3 low cut, 4 high cut. Every band offers all of them.
constexpr int typeCount = 5;

inline int allowedType(int type) { return juce::jlimit(0, typeCount - 1, type); }

inline Coeffs makeBand(int type, double sampleRate, double frequency, double q, double gainDb)
{
    if (sampleRate < 1.0)
        return {};
    const bool usesGain = type < 3;
    if (usesGain && std::abs(gainDb) < 1.0e-4)
        return {};
    frequency = juce::jlimit(20.0, juce::jmax(20.0, 0.499 * sampleRate), frequency);
    q = juce::jmax(0.2, q);
    // Boost and cut mirror each other exactly. Each pair is designed on the side whose poles
    // lie lower, because those map to the digital filter with less error.
    const double designedGain = type == 2 ? -std::abs(gainDb) : std::abs(gainDb);
    const auto coeffs = refineBand(draftBand(type, sampleRate, frequency, q, designedGain),
        type, sampleRate, frequency, q, designedGain);
    return usesGain && designedGain != gainDb ? inverse(coeffs) : coeffs;
}

// e^-jw and e^-2jw for one frequency, so many curves can share the trigonometry.
struct UnitPhase
{
    double cos1 = 1.0, sin1 = 0.0, cos2 = 1.0, sin2 = 0.0;

    static UnitPhase at(double frequency, double sampleRate)
    {
        const double w = juce::MathConstants<double>::twoPi * frequency / sampleRate;
        return { std::cos(w), std::sin(w), std::cos(2.0 * w), std::sin(2.0 * w) };
    }
};

inline double magnitudeDb(const Coeffs& c, const UnitPhase& p)
{
    const double realNum = c.b0 + c.b1 * p.cos1 + c.b2 * p.cos2;
    const double imagNum = -(c.b1 * p.sin1 + c.b2 * p.sin2);
    const double realDen = 1.0 + c.a1 * p.cos1 + c.a2 * p.cos2;
    const double imagDen = -(c.a1 * p.sin1 + c.a2 * p.sin2);
    const double mag = std::sqrt((realNum * realNum + imagNum * imagNum)
        / juce::jmax(1.0e-20, realDen * realDen + imagDen * imagDen));
    return 20.0 * std::log10(juce::jmax(1.0e-9, mag));
}

inline double magnitudeDb(const Coeffs& c, double frequency, double sampleRate)
{
    if (sampleRate < 1.0)
        return 0.0;
    return magnitudeDb(c, UnitPhase::at(frequency, sampleRate));
}
}
