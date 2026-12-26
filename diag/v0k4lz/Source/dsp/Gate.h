#pragma once

#include <JuceHeader.h>
#include <cmath>

// Stereo noise gate with a peak/RMS detector, hysteresis, hold, range and click-free gain ramps.
// Optional sidechain high-pass, soft knee, lookahead and transient opening stay off or neutral
// until their parameters leave the compatibility defaults.
class Gate
{
public:
    static constexpr int delayCapacity = 4096;

    void prepare(double sampleRate) noexcept
    {
        sr = sampleRate > 1.0 ? sampleRate : 44100.0;
        detectorAttack = coefficient(0.35f);
        detectorRelease = coefficient(18.0f);
        rmsCoef = coefficient(8.0f);
        floorCoef = coefficient(120.0f);
        paramsPrimed = false;
        reset();
    }

    void reset() noexcept
    {
        paramsPrimed = false;
        for (int channel = 0; channel < 2; ++channel)
        {
            detector[(size_t) channel] = 0.0f;
            rmsPower[(size_t) channel] = 0.0f;
            gain[(size_t) channel] = 1.0f;
            holdLeft[(size_t) channel] = 0;
            open[(size_t) channel] = true;
            previousMagnitude[(size_t) channel] = 0.0f;
            noiseFloor[(size_t) channel] = 0.0f;
            sidechainZ1[(size_t) channel] = 0.0f;
            sidechainZ2[(size_t) channel] = 0.0f;
            delayWrite[(size_t) channel] = 0;
            for (int i = 0; i < delayCapacity; ++i)
                delay[(size_t) channel][(size_t) i] = 0.0f;
        }
        publishedGain = 1.0f;
        delayCurrentSamples = (float) lookaheadSamples;
    }

    void setParameters(bool enabled, float thresholdDb, float attackMs, float holdMs,
        float releaseMs, float rangeDb, float hysteresisDb, bool linked,
        float sidechainHz = 20.0f, float lookaheadMs = 0.0f, float kneeDb = 0.0f,
        bool adaptive = false, bool transientDetect = true) noexcept
    {
        const int nextLookahead = juce::jlimit(0, delayCapacity - 1,
            (int) std::lround(juce::jmax(0.0f, lookaheadMs) * 0.001 * sr));
        if (paramsPrimed
            && on == enabled
            && stereoLink == linked
            && adaptiveThreshold == adaptive
            && useTransient == transientDetect
            && lookaheadSamples == nextLookahead
            && std::abs(cachedThresholdDb - thresholdDb) < 1.0e-4f
            && std::abs(cachedAttackMs - attackMs) < 1.0e-4f
            && std::abs(cachedHoldMs - holdMs) < 1.0e-4f
            && std::abs(cachedReleaseMs - releaseMs) < 1.0e-4f
            && std::abs(cachedRangeDb - rangeDb) < 1.0e-4f
            && std::abs(cachedHysteresisDb - hysteresisDb) < 1.0e-4f
            && std::abs(cachedSidechainHz - sidechainHz) < 1.0e-3f
            && std::abs(cachedKneeDb - kneeDb) < 1.0e-4f)
            return;

        const bool firstParameterSet = ! paramsPrimed;
        paramsPrimed = true;
        cachedThresholdDb = thresholdDb;
        cachedAttackMs = attackMs;
        cachedHoldMs = holdMs;
        cachedReleaseMs = releaseMs;
        cachedRangeDb = rangeDb;
        cachedHysteresisDb = hysteresisDb;
        cachedSidechainHz = sidechainHz;
        cachedKneeDb = kneeDb;
        on = enabled;
        openThreshold = juce::Decibels::decibelsToGain(thresholdDb);
        closeThreshold = juce::Decibels::decibelsToGain(thresholdDb - juce::jmax(0.0f, hysteresisDb));
        attackCoef = coefficient(juce::jmax(0.1f, attackMs));
        fastAttackCoef = coefficient(juce::jmax(0.1f, attackMs * 0.35f));
        releaseCoef = coefficient(juce::jmax(5.0f, releaseMs));
        holdSamples = juce::jmax(0, (int) std::lround(juce::jmax(0.0f, holdMs) * 0.001 * sr));
        closedGain = juce::Decibels::decibelsToGain(juce::jmin(0.0f, rangeDb));
        stereoLink = linked;
        adaptiveThreshold = adaptive;
        useTransient = transientDetect;
        knee = juce::jlimit(0.0f, 18.0f, kneeDb);
        if (firstParameterSet)
            delayCurrentSamples = (float) nextLookahead;
        lookaheadSamples = nextLookahead;
        sidechainActive = sidechainHz > 20.5f;
        if (sidechainActive)
            updateSidechain(sidechainHz);
    }

    void process(float& left, float& right, int channels) noexcept
    {
        const float dryLeft = left;
        const float dryRight = channels > 1 ? right : left;
        const float delayCoef = 1.0f - std::exp(-1.0f / juce::jmax(1.0f, (float) (0.005 * sr)));
        delayCurrentSamples += ((float) lookaheadSamples - delayCurrentSamples) * delayCoef;
        if (std::abs(delayCurrentSamples - (float) lookaheadSamples) < 0.01f)
            delayCurrentSamples = (float) lookaheadSamples;
        const float delayedLeft = pushDelay(0, dryLeft, delayCurrentSamples);
        const float delayedRight = channels > 1 ? pushDelay(1, dryRight, delayCurrentSamples) : delayedLeft;

        if (! on)
        {
            const float applied = rampTowardUnity();
            left = delayedLeft * applied;
            if (channels > 1)
                right = delayedRight * applied;
            publishedGain = applied;
            return;
        }

        const float detectLeft = sidechainActive ? processSidechain(dryLeft, 0) : dryLeft;
        const float detectRight = channels > 1
            ? (sidechainActive ? processSidechain(dryRight, 1) : dryRight)
            : detectLeft;
        const float magnitudeL = std::abs(detectLeft);
        const float magnitudeR = std::abs(detectRight);
        if (stereoLink || channels < 2)
        {
            const float linked = juce::jmax(magnitudeL, magnitudeR);
            const float applied = advance(0, linked);
            gain[1] = applied;
            left = delayedLeft * applied;
            if (channels > 1)
                right = delayedRight * applied;
            publishedGain = applied;
            return;
        }

        const float gainL = advance(0, magnitudeL);
        const float gainR = advance(1, magnitudeR);
        left = delayedLeft * gainL;
        right = delayedRight * gainR;
        publishedGain = juce::jmin(gainL, gainR);
    }

    float currentGain() const noexcept { return publishedGain; }
    bool isOpen() const noexcept { return publishedGain > 0.98f; }
    int latencySamples() const noexcept { return lookaheadSamples; }

private:
    float coefficient(float milliseconds) const noexcept
    {
        const float samples = juce::jmax(1.0f, milliseconds * 0.001f * (float) sr);
        return std::exp(-1.0f / samples);
    }

    float pushDelay(int channel, float sample, float delaySamples) noexcept
    {
        auto& write = delayWrite[(size_t) channel];
        delay[(size_t) channel][(size_t) write] = sample;
        if (delaySamples <= 0.0001f)
        {
            write = (write + 1) % delayCapacity;
            return sample;
        }
        const float whole = std::floor(delaySamples);
        const int integerDelay = juce::jlimit(1, delayCapacity - 2, (int) whole);
        const float fraction = delaySamples - whole;
        const int readA = (write + delayCapacity - integerDelay) % delayCapacity;
        const int readB = (readA + delayCapacity - 1) % delayCapacity;
        const float a = delay[(size_t) channel][(size_t) readA];
        const float b = delay[(size_t) channel][(size_t) readB];
        const float delayed = a + (b - a) * fraction;
        write = (write + 1) % delayCapacity;
        return delayed;
    }

    void updateSidechain(float frequencyHz) noexcept
    {
        const float hz = juce::jlimit(20.0f, 400.0f, frequencyHz);
        const float w = juce::MathConstants<float>::twoPi * hz / (float) sr;
        const float cosine = std::cos(w);
        const float sine = std::sin(w);
        const float alpha = sine / (2.0f * 0.70710678f);
        const float a0 = 1.0f + alpha;
        sidechainB0 = ((1.0f + cosine) * 0.5f) / a0;
        sidechainB1 = (-(1.0f + cosine)) / a0;
        sidechainB2 = sidechainB0;
        sidechainA1 = (-2.0f * cosine) / a0;
        sidechainA2 = (1.0f - alpha) / a0;
    }

    float processSidechain(float input, int channel) noexcept
    {
        const float output = sidechainB0 * input + sidechainZ1[(size_t) channel];
        sidechainZ1[(size_t) channel] = sidechainB1 * input - sidechainA1 * output + sidechainZ2[(size_t) channel];
        sidechainZ2[(size_t) channel] = sidechainB2 * input - sidechainA2 * output;
        return output;
    }

    float rampTowardUnity() noexcept
    {
        float applied = 1.0f;
        for (int channel = 0; channel < 2; ++channel)
        {
            auto& current = gain[(size_t) channel];
            current += (1.0f - current) * (1.0f - attackCoef);
            if (current > 0.9995f)
                current = 1.0f;
            detector[(size_t) channel] = 0.0f;
            rmsPower[(size_t) channel] = 0.0f;
            holdLeft[(size_t) channel] = 0;
            open[(size_t) channel] = true;
            previousMagnitude[(size_t) channel] = 0.0f;
            applied = juce::jmin(applied, current);
        }
        return applied;
    }

    float advance(int channel, float magnitude) noexcept
    {
        auto& env = detector[(size_t) channel];
        const float detectorCoef = magnitude > env ? detectorAttack : detectorRelease;
        env = detectorCoef * env + (1.0f - detectorCoef) * magnitude;

        auto& power = rmsPower[(size_t) channel];
        power = rmsCoef * power + (1.0f - rmsCoef) * magnitude * magnitude;
        const float rms = std::sqrt(juce::jmax(0.0f, power));
        const float level = juce::jmax(env, rms * 1.15f);

        auto& floor = noiseFloor[(size_t) channel];
        if (level < floor || floor <= 1.0e-8f)
            floor = level;
        else
            floor = floorCoef * floor + (1.0f - floorCoef) * level;

        float openAt = openThreshold;
        float closeAt = closeThreshold;
        if (adaptiveThreshold)
        {
            const float floorOpen = juce::jmin(openThreshold, juce::jmax(floor * 2.2f, openThreshold * 0.35f));
            openAt = juce::jmax(openThreshold * 0.55f, floorOpen);
            closeAt = juce::Decibels::decibelsToGain(
                juce::Decibels::gainToDecibels(openAt) - juce::jmax(0.0f, cachedHysteresisDb));
        }

        const float previous = previousMagnitude[(size_t) channel];
        previousMagnitude[(size_t) channel] = magnitude;
        const bool transient = useTransient
            && magnitude > closeAt
            && magnitude > previous * 2.4f
            && magnitude > openAt * 0.45f;

        if (level >= openAt || transient)
        {
            open[(size_t) channel] = true;
            holdLeft[(size_t) channel] = holdSamples;
        }
        else if (open[(size_t) channel])
        {
            if (level >= closeAt)
                holdLeft[(size_t) channel] = holdSamples;
            else if (holdLeft[(size_t) channel] > 0)
                --holdLeft[(size_t) channel];
            else
                open[(size_t) channel] = false;
        }

        float target = open[(size_t) channel] ? 1.0f : closedGain;
        if (! open[(size_t) channel] && knee > 0.05f)
        {
            const float levelDb = juce::Decibels::gainToDecibels(juce::jmax(1.0e-8f, level));
            const float openDb = juce::Decibels::gainToDecibels(juce::jmax(1.0e-8f, openAt));
            const float kneeStart = openDb - knee;
            if (levelDb > kneeStart)
            {
                const float position = juce::jlimit(0.0f, 1.0f, (levelDb - kneeStart) / knee);
                const float closedDb = juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, closedGain));
                target = juce::Decibels::decibelsToGain(closedDb + (0.0f - closedDb) * position);
            }
        }

        auto& current = gain[(size_t) channel];
        const float opening = transient ? fastAttackCoef : attackCoef;
        const float coef = target > current ? opening : releaseCoef;
        current = coef * current + (1.0f - coef) * target;
        if (std::abs(current - target) < 1.0e-5f)
            current = target;
        if (std::abs(current) < 1.0e-15f)
            current = 0.0f;
        return current;
    }

    double sr = 44100.0;
    bool on = false;
    bool stereoLink = true;
    bool paramsPrimed = false;
    bool adaptiveThreshold = false;
    bool useTransient = true;
    bool sidechainActive = false;
    float cachedThresholdDb = 0.0f;
    float cachedAttackMs = 0.0f;
    float cachedHoldMs = 0.0f;
    float cachedReleaseMs = 0.0f;
    float cachedRangeDb = 0.0f;
    float cachedHysteresisDb = 0.0f;
    float cachedSidechainHz = 20.0f;
    float cachedKneeDb = 0.0f;
    float openThreshold = 0.004f;
    float closeThreshold = 0.0028f;
    float attackCoef = 0.0f;
    float fastAttackCoef = 0.0f;
    float releaseCoef = 0.0f;
    float detectorAttack = 0.0f;
    float detectorRelease = 0.0f;
    float rmsCoef = 0.0f;
    float floorCoef = 0.0f;
    float closedGain = 0.063f;
    float knee = 0.0f;
    int holdSamples = 0;
    int lookaheadSamples = 0;
    float delayCurrentSamples = 0.0f;
float detector[2] {};
    float rmsPower[2] {};
    float gain[2] { 1.0f, 1.0f };
    float previousMagnitude[2] {};
    float noiseFloor[2] {};
    int holdLeft[2] {};
    bool open[2] { true, true };
    float publishedGain = 1.0f;
    float delay[2][delayCapacity] {};
    int delayWrite[2] {};
    float sidechainB0 = 1.0f, sidechainB1 = 0.0f, sidechainB2 = 0.0f, sidechainA1 = 0.0f, sidechainA2 = 0.0f;
    float sidechainZ1[2] {}, sidechainZ2[2] {};
};
