#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>

namespace SvfEq
{
struct Coeffs
{
    double a1 = 1.0, a2 = 0.0, a3 = 0.0, m0 = 1.0, m1 = 0.0, m2 = 0.0;
};

inline Coeffs design(int type, double sampleRate, double frequency, double q, double gainDb) noexcept
{
    Coeffs c;
    if (sampleRate < 1.0)
        return c;
    const double f = juce::jlimit(20.0, sampleRate * 0.45, frequency);
    const double t = std::tan(juce::MathConstants<double>::pi * f / sampleRate);
    const double a = std::pow(10.0, gainDb / 40.0);
    double g = t, k = 1.0;
    switch (type)
    {
        case 1:
            k = 1.0 / juce::jlimit(0.2, 4.0, q);
            g = t / std::sqrt(a);
            c.m0 = 1.0; c.m1 = k * (a - 1.0); c.m2 = a * a - 1.0;
            break;
        case 2:
            k = 1.0 / juce::jlimit(0.2, 4.0, q);
            g = t * std::sqrt(a);
            c.m0 = a * a; c.m1 = k * (1.0 - a) * a; c.m2 = 1.0 - a * a;
            break;
        case 3:
            k = 1.0 / juce::jmax(0.2, q);
            c.m0 = 1.0; c.m1 = -k; c.m2 = -1.0;
            break;
        case 4:
            k = 1.0 / juce::jmax(0.2, q);
            c.m0 = 0.0; c.m1 = 0.0; c.m2 = 1.0;
            break;
        default:
            k = 1.0 / (juce::jmax(0.2, q) * a);
            c.m0 = 1.0; c.m1 = k * (a * a - 1.0); c.m2 = 0.0;
            break;
    }
    c.a1 = 1.0 / (1.0 + g * (g + k));
    c.a2 = g * c.a1;
    c.a3 = g * c.a2;
    return c;
}

struct State
{
    double ic1 = 0.0, ic2 = 0.0;
};

inline float tick(const Coeffs& c, State& s, float input) noexcept
{
    const double v0 = input;
    const double v3 = v0 - s.ic2;
    const double v1 = c.a1 * s.ic1 + c.a2 * v3;
    const double v2 = s.ic2 + c.a2 * s.ic1 + c.a3 * v3;
    s.ic1 = 2.0 * v1 - s.ic1;
    s.ic2 = 2.0 * v2 - s.ic2;
    return (float) (c.m0 * v0 + c.m1 * v1 + c.m2 * v2);
}

class Band
{
public:
    void prepare(double rate) noexcept
    {
        sampleRate = rate > 1.0 ? rate : 44100.0;
        paramCoef = 1.0 - std::exp(-1.0 / (0.015 * sampleRate));
        fadeStep = (float) (1.0 / (0.010 * sampleRate));
        mixCoef = (float) (1.0 - std::exp(-1.0 / (0.008 * sampleRate)));
        primed = false;
    }

    void reset() noexcept
    {
        for (auto& voice : voices)
            voice.state = {};
        primed = false;
    }

    void setTargets(int type, int mode, bool enabled, float frequency, float q, float gainDb) noexcept
    {
        targetType = type;
        targetMode = mode;
        targetEnabled = enabled;
        targetLogFrequency = std::log(juce::jmax(1.0, (double) frequency));
        targetQ = q;
        targetGain = gainDb;
        if (! primed)
        {
            logFrequency = targetLogFrequency;
            currentQ = targetQ;
            currentGain = targetGain;
            active = 0;
            fade = 1.0f;
            mix = enabled ? 1.0f : 0.0f;
            voices[0].type = type;
            voices[0].mode = mode;
            voices[0].state = {};
            redesign(voices[0]);
            primed = true;
        }
    }

    void process(float& left, float& right) noexcept
    {
        advanceParameters();
        if (fade >= 1.0f && (targetType != voices[(size_t) active].type || targetMode != voices[(size_t) active].mode))
        {
            auto& next = voices[(size_t) (1 - active)];
            next.type = targetType;
            next.mode = targetMode;
            next.state = {};
            redesign(next);
            active = 1 - active;
            fade = 0.0f;
        }

        const float targetMix = targetEnabled ? 1.0f : 0.0f;
        mix += (targetMix - mix) * mixCoef;
        if (! targetEnabled && mix < 1.0e-4f)
        {
            if (mix != 0.0f)
                for (auto& voice : voices)
                    voice.state = {};
            mix = 0.0f;
            fade = 1.0f;
            auto& resting = voices[(size_t) active];
            if (resting.type != targetType || resting.mode != targetMode)
            {
                resting.type = targetType;
                resting.mode = targetMode;
                redesign(resting);
            }
            return;
        }
        if (targetEnabled && mix > 0.9999f)
            mix = 1.0f;

        float newLeft = left, newRight = right;
        run(voices[(size_t) active], newLeft, newRight);
        if (fade < 1.0f)
        {
            float oldLeft = left, oldRight = right;
            run(voices[(size_t) (1 - active)], oldLeft, oldRight);
            newLeft = oldLeft + (newLeft - oldLeft) * fade;
            newRight = oldRight + (newRight - oldRight) * fade;
            fade = juce::jmin(1.0f, fade + fadeStep);
        }
        left += (newLeft - left) * mix;
        right += (newRight - right) * mix;
    }

private:
    struct Voice
    {
        Coeffs coeffs;
        int type = 0, mode = 0;
        std::array<State, 2> state {};
    };

    void redesign(Voice& voice) noexcept
    {
        voice.coeffs = design(voice.type, sampleRate, std::exp(logFrequency), currentQ, currentGain);
    }

    void advanceParameters() noexcept
    {
        const double dF = targetLogFrequency - logFrequency;
        const double dQ = targetQ - currentQ;
        const double dG = targetGain - currentGain;
        if (std::abs(dF) < 1.0e-5 && std::abs(dQ) < 1.0e-5 && std::abs(dG) < 1.0e-4)
        {
            if (dF == 0.0 && dQ == 0.0 && dG == 0.0)
                return;
            logFrequency = targetLogFrequency;
            currentQ = targetQ;
            currentGain = targetGain;
        }
        else
        {
            logFrequency += dF * paramCoef;
            currentQ += dQ * paramCoef;
            currentGain += dG * paramCoef;
        }
        redesign(voices[(size_t) active]);
        if (fade < 1.0f)
            redesign(voices[(size_t) (1 - active)]);
    }

    static void run(Voice& voice, float& left, float& right) noexcept
    {
        if (voice.mode == 0)
        {
            left = tick(voice.coeffs, voice.state[0], left);
            right = tick(voice.coeffs, voice.state[1], right);
            return;
        }
        float mid = 0.5f * (left + right);
        float side = 0.5f * (left - right);
        if (voice.mode == 1)
            mid = tick(voice.coeffs, voice.state[0], mid);
        else
            side = tick(voice.coeffs, voice.state[1], side);
        left = mid + side;
        right = mid - side;
    }

    std::array<Voice, 2> voices {};
    double sampleRate = 44100.0, paramCoef = 1.0;
    double logFrequency = 0.0, currentQ = 0.7071, currentGain = 0.0;
    double targetLogFrequency = 0.0, targetQ = 0.7071, targetGain = 0.0;
    int targetType = 0, targetMode = 0, active = 0;
    bool targetEnabled = false, primed = false;
    float fade = 1.0f, fadeStep = 1.0f, mix = 0.0f, mixCoef = 1.0f;
};
}
