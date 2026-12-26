#pragma once

#include <JuceHeader.h>
#include <cmath>

// De-esser built as a high shelf that moves. The band above the frequency is only listened to; the voice itself
// passes a minimum-phase shelf whose gain follows the sibilance. Without reduction the shelf is the identity,
// so the voice leaves untouched, sample for sample, instead of being split and glued back together.
class DeEsser
{
public:
    void prepare(double sampleRate) noexcept
    {
        sr = sampleRate > 1.0 ? sampleRate : 44100.0;
        detectorAttack = coefficient(0.6f);
        detectorRelease = coefficient(40.0f);
        gainAttack = coefficient(1.2f);
        gainRelease = coefficient(60.0f);
        frequencyHz = -1.0f;
        paramsPrimed = false;
        reset();
        updateFilters(6500.0f);
    }

    void reset() noexcept
    {
        for (int channel = 0; channel < 2; ++channel)
        {
            shelf[(size_t) channel][0] = shelf[(size_t) channel][1] = {};
            highA[(size_t) channel].reset();
            highB[(size_t) channel].reset();
        }
        envelope = 0.0f;
        fullEnvelope = 0.0f;
        gain = 1.0f;
        publishedReductionDb = 0.0f;
        for (int channel = 0; channel < 2; ++channel)
            detectHigh[(size_t) channel].reset();
    }

    void setParameters(bool enabled, float frequency, float thresholdDb, float rangeDb,
        float amountPercent, bool listenMode, float attackMs = 1.2f, float releaseMs = 60.0f,
        bool wideBand = false, bool adaptive = false, float detectHighHz = 12000.0f) noexcept
    {
        if (paramsPrimed
            && on == enabled
            && listen == listenMode
            && wide == wideBand
            && adaptiveDetect == adaptive
            && std::abs(cachedFrequency - frequency) < 1.0e-3f
            && std::abs(cachedThreshold - thresholdDb) < 1.0e-4f
            && std::abs(cachedRange - rangeDb) < 1.0e-4f
            && std::abs(cachedAmount - amountPercent) < 1.0e-4f
            && std::abs(cachedAttack - attackMs) < 1.0e-4f
            && std::abs(cachedRelease - releaseMs) < 1.0e-4f
            && std::abs(cachedDetectHigh - detectHighHz) < 1.0e-3f)
            return;

        paramsPrimed = true;
        cachedFrequency = frequency;
        cachedThreshold = thresholdDb;
        cachedRange = rangeDb;
        cachedAmount = amountPercent;
        cachedAttack = attackMs;
        cachedRelease = releaseMs;
        cachedDetectHigh = detectHighHz;
        on = enabled;
        listen = listenMode;
        wide = wideBand;
        adaptiveDetect = adaptive;
        threshold = thresholdDb;
        range = juce::jlimit(0.0f, 24.0f, rangeDb);
        amount = juce::jlimit(0.0f, 1.0f, amountPercent * 0.01f);
        gainAttack = coefficient(juce::jmax(0.1f, attackMs));
        gainRelease = coefficient(juce::jmax(5.0f, releaseMs));
        detectorAttack = coefficient(juce::jmax(0.2f, attackMs * 0.45f));
        detectorRelease = coefficient(juce::jmax(8.0f, releaseMs * 0.65f));
        updateFilters(frequency);
        updateDetectHigh(detectHighHz);
    }

    void process(float& left, float& right, int channels) noexcept
    {
        float highBand[2] {};
        float detector = 0.0f;
        float full = 0.0f;
        for (int channel = 0; channel < channels; ++channel)
        {
            const float input = channel == 0 ? left : right;
            highBand[channel] = highB[(size_t) channel].process(highA[(size_t) channel].process(input, channel), channel);
            const float band = detectHighActive
                ? detectHigh[(size_t) channel].process(highBand[channel], channel)
                : highBand[channel];
            detector = juce::jmax(detector, std::abs(band));
            full = juce::jmax(full, std::abs(input));
        }

        if (! on)
        {
            gain += (1.0f - gain) * (1.0f - gainRelease);
            if (gain > 0.9995f)
                gain = 1.0f;
            publishedReductionDb = 0.0f;
            envelope = 0.0f;
            apply(left, right, channels);
            return;
        }

        const float detectorCoef = detector > envelope ? detectorAttack : detectorRelease;
        envelope = detectorCoef * envelope + (1.0f - detectorCoef) * detector;
        const float fullCoef = full > fullEnvelope ? detectorAttack : detectorRelease;
        fullEnvelope = fullCoef * fullEnvelope + (1.0f - fullCoef) * full;
        const float detectorDb = juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, envelope));
        const float fullDb = juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, fullEnvelope));
        const float relativeDb = detectorDb - fullDb;
        float reduction = 0.0f;
        if (adaptiveDetect)
        {
            const float adaptiveThreshold = juce::jmax(threshold, fullDb - 10.0f);
            if (detectorDb > adaptiveThreshold && relativeDb > -14.0f)
                reduction = juce::jmin(range, (detectorDb - adaptiveThreshold) * amount
                    * juce::jlimit(0.0f, 1.0f, (relativeDb + 14.0f) / 10.0f));
        }
        else if (detectorDb > threshold)
        {
            reduction = juce::jmin(range, (detectorDb - threshold) * amount);
        }

        const float targetGain = juce::Decibels::decibelsToGain(-reduction);
        const float coef = targetGain < gain ? gainAttack : gainRelease;
        gain = coef * gain + (1.0f - coef) * targetGain;
        publishedReductionDb = gain < 0.999f ? -juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, gain)) : 0.0f;

        if (listen)
        {
            // The shelf keeps running, so leaving Listen does not click.
            float shelfLeft = left, shelfRight = right;
            apply(shelfLeft, shelfRight, channels);
            left = highBand[0];
            if (channels > 1)
                right = highBand[1];
            return;
        }

        apply(left, right, channels);
    }

    float currentReductionDb() const noexcept { return publishedReductionDb; }

private:
    struct Biquad
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float z1[2] {}, z2[2] {};

        float process(float input, int channel = 0) noexcept
        {
            const float output = b0 * input + z1[channel];
            z1[channel] = b1 * input - a1 * output + z2[channel];
            z2[channel] = b2 * input - a2 * output;
            return output;
        }

        void reset() noexcept
        {
            z1[0] = z1[1] = z2[0] = z2[1] = 0.0f;
        }
    };

    struct ShelfState { double ic1 = 0.0, ic2 = 0.0; };

    void apply(float& left, float& right, int channels) noexcept
    {
        if (wide)
        {
            left *= gain;
            if (channels > 1)
                right *= gain;
        }

        // Two shelves of SvfEq's kind, half the depth each, with fourth-order Butterworth Q: steep enough to leave
        // the presence below the sibilance alone. At unity gain m1 and m2 are zero and the input passes as is.
        const double target = wide ? 1.0 : std::sqrt((double) gain);
        const double a = std::sqrt(target);
        const double g = shelfTangent * std::sqrt(a);
        for (int stage = 0; stage < 2; ++stage)
        {
            const double k = stage == 0 ? 1.8477590650225735 : 0.7653668647301796;
            const double a1 = 1.0 / (1.0 + g * (g + k));
            const double a2 = g * a1;
            const double a3 = g * a2;
            const double m1 = k * (1.0 - a) * a;
            const double m2 = 1.0 - target;
            for (int channel = 0; channel < channels; ++channel)
            {
                float& sample = channel == 0 ? left : right;
                auto& state = shelf[(size_t) channel][(size_t) stage];
                const double v3 = (double) sample - state.ic2;
                const double v1 = a1 * state.ic1 + a2 * v3;
                const double v2 = state.ic2 + a2 * state.ic1 + a3 * v3;
                state.ic1 = 2.0 * v1 - state.ic1;
                state.ic2 = 2.0 * v2 - state.ic2;
                sample = (float) (target * (double) sample + m1 * v1 + m2 * v2);
            }
        }
    }

    float coefficient(float milliseconds) const noexcept
    {
        const float samples = juce::jmax(1.0f, milliseconds * 0.001f * (float) sr);
        return std::exp(-1.0f / samples);
    }

    void updateFilters(float frequency) noexcept
    {
        const float hz = juce::jlimit(2000.0f, 12000.0f, frequency);
        if (std::abs(hz - frequencyHz) < 0.5f)
            return;
        frequencyHz = hz;
        shelfTangent = std::tan(juce::MathConstants<double>::pi * juce::jmin((double) hz, 0.45 * sr) / sr);
        for (int channel = 0; channel < 2; ++channel)
        {
            setHighpass(highA[(size_t) channel], hz);
            setHighpass(highB[(size_t) channel], hz);
        }
    }

    void setLowpass(Biquad& filter, float frequency) noexcept
    {
        const float w = juce::MathConstants<float>::twoPi * juce::jlimit(20.0f, (float) sr * 0.45f, frequency) / (float) sr;
        const float cosine = std::cos(w);
        const float sine = std::sin(w);
        const float alpha = sine / (2.0f * 0.70710678f);
        const float a0 = 1.0f + alpha;
        filter.b0 = ((1.0f - cosine) * 0.5f) / a0;
        filter.b1 = (1.0f - cosine) / a0;
        filter.b2 = filter.b0;
        filter.a1 = (-2.0f * cosine) / a0;
        filter.a2 = (1.0f - alpha) / a0;
    }

    void updateDetectHigh(float frequency) noexcept
    {
        const float hz = juce::jlimit(4000.0f, 16000.0f, frequency);
        detectHighActive = hz < 11900.0f;
        if (! detectHighActive)
            return;
        for (int channel = 0; channel < 2; ++channel)
            setLowpass(detectHigh[(size_t) channel], hz);
    }

    void setHighpass(Biquad& filter, float frequency) noexcept
    {
        const float w = juce::MathConstants<float>::twoPi * juce::jlimit(20.0f, (float) sr * 0.45f, frequency) / (float) sr;
        const float cosine = std::cos(w);
        const float sine = std::sin(w);
        const float alpha = sine / (2.0f * 0.70710678f);
        const float a0 = 1.0f + alpha;
        filter.b0 = ((1.0f + cosine) * 0.5f) / a0;
        filter.b1 = (-(1.0f + cosine)) / a0;
        filter.b2 = filter.b0;
        filter.a1 = (-2.0f * cosine) / a0;
        filter.a2 = (1.0f - alpha) / a0;
    }

    double sr = 44100.0;
    bool on = false;
    bool listen = false;
    bool wide = false;
    bool adaptiveDetect = false;
    bool detectHighActive = false;
    bool paramsPrimed = false;
    float cachedFrequency = 0.0f;
    float cachedThreshold = 0.0f;
    float cachedRange = 0.0f;
    float cachedAmount = 0.0f;
    float cachedAttack = 0.0f;
    float cachedRelease = 0.0f;
    float cachedDetectHigh = 12000.0f;
    float threshold = -28.0f;
    float range = 8.0f;
    float amount = 0.5f;
    float frequencyHz = -1.0f;
    float detectorAttack = 0.0f;
    float detectorRelease = 0.0f;
    float gainAttack = 0.0f;
    float gainRelease = 0.0f;
    float envelope = 0.0f;
    float fullEnvelope = 0.0f;
    float gain = 1.0f;
    double shelfTangent = 0.4;
    float publishedReductionDb = 0.0f;
    ShelfState shelf[2][2];
    Biquad highA[2], highB[2], detectHigh[2];
};
