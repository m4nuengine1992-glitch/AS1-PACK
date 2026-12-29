#pragma once

#include <JuceHeader.h>
#include <cmath>
#include <vector>

// Stereo ping-pong delay. Time, feedback, tone, mix and ducking glide per sample; switching off closes
// only the input so the echoes ring out, and the line goes idle once everything in it has decayed.
class StereoDelay
{
public:
    static constexpr double maxSeconds = 3.0;

    void prepare(double sampleRate)
    {
        sr = sampleRate > 1.0 ? sampleRate : 44100.0;
        length = juce::jmax(16, (int) std::ceil(maxSeconds * sr) + 8);
        lineL.assign((size_t) length, 0.0f);
        lineR.assign((size_t) length, 0.0f);
        timeCoef = coefFor(0.060);
        paramCoef = coefFor(0.020);
        gateCoef = coefFor(0.005);
        duckAttack = coefFor(0.005);
        duckRelease = coefFor(0.250);
        dcCoef = (float) (1.0 - std::exp(-juce::MathConstants<double>::twoPi * 18.0 / sr));
        modDepth = (float) (0.22e-3 * sr);
        fadeStep = (float) (1.0 / (0.050 * sr));
        primed = false;
        reset();
    }

    void reset() noexcept
    {
        std::fill(lineL.begin(), lineL.end(), 0.0f);
        std::fill(lineR.begin(), lineR.end(), 0.0f);
        write = 0;
        toneL = toneR = 0.0f;
        dcL = dcR = 0.0f;
        duckEnvelope = 0.0f;
        inputGate = 0.0f;
        modPhase = 0.0;
        quietSamples = length;
        fadePosition = 1.0f;
        primed = false;
    }

    bool idle() const noexcept { return inputGate <= 0.0f && quietSamples >= length; }

    void process(float* left, float* right, int samples, bool on, float delayMs, float feedback, float mix,
        float toneHz, float duck) noexcept
    {
        if (lineL.empty())
            return;
        const float targetTime = juce::jlimit(3.0f + modDepth, (float) length - 4.0f - modDepth, delayMs * 0.001f * (float) sr);
        const float targetFeedback = juce::jlimit(0.0f, 0.92f, feedback);
        const float targetMix = juce::jlimit(0.0f, 1.0f, mix);
        const float targetTone = juce::jlimit(200.0f, 12000.0f, toneHz);
        const float targetDuck = juce::jlimit(0.0f, 1.0f, duck);
        if (! primed)
        {
            timeSamples = targetTime;
            fadingTime = targetTime;
            fadePosition = 1.0f;
            feedbackGain = targetFeedback;
            wetGain = targetMix;
            toneFrequency = targetTone;
            duckAmount = targetDuck;
            inputGate = on ? 1.0f : 0.0f;
            primed = true;
        }
        if (! on && idle())
        {
            timeSamples = targetTime;
            fadePosition = 1.0f;
            feedbackGain = targetFeedback;
            wetGain = targetMix;
            toneFrequency = targetTone;
            duckAmount = targetDuck;
            return;
        }

        if (fadePosition >= 1.0f && std::abs(targetTime - timeSamples) > 0.02f * timeSamples)
        {
            fadingTime = timeSamples;
            timeSamples = targetTime;
            fadePosition = 0.0f;
        }

        const float gateTarget = on ? 1.0f : 0.0f;
        const double modStep = 0.35 / sr;
        for (int i = 0; i < samples; ++i)
        {
            timeSamples += (targetTime - timeSamples) * timeCoef;
            feedbackGain += (targetFeedback - feedbackGain) * paramCoef;
            wetGain += (targetMix - wetGain) * paramCoef;
            toneFrequency += (targetTone - toneFrequency) * paramCoef;
            duckAmount += (targetDuck - duckAmount) * paramCoef;
            inputGate += (gateTarget - inputGate) * gateCoef;
            if (! on && inputGate < 1.0e-5f)
                inputGate = 0.0f;
            else if (on && inputGate > 0.99999f)
                inputGate = 1.0f;
            if ((i & 15) == 0)
                toneCoef = std::exp(-juce::MathConstants<float>::twoPi * toneFrequency / (float) sr);

            const float inL = left[i];
            const float inR = right != nullptr ? right[i] : inL;
            const float dryPeak = juce::jmax(std::abs(inL), std::abs(inR));
            duckEnvelope += (dryPeak - duckEnvelope) * (dryPeak > duckEnvelope ? duckAttack : duckRelease);
            const float duckGain = 1.0f - duckAmount * juce::jlimit(0.0f, 0.85f, duckEnvelope * 1.6f);

            modPhase += modStep;
            if (modPhase >= 1.0)
                modPhase -= 1.0;
            const float mod = modDepth * (float) std::sin(juce::MathConstants<double>::twoPi * modPhase);
            float delayedL = readHermite(lineL, timeSamples + mod);
            float delayedR = readHermite(lineR, timeSamples - mod);
            if (fadePosition < 1.0f)
            {
                fadePosition = juce::jmin(1.0f, fadePosition + fadeStep);
                const float newGain = 0.5f - 0.5f * std::cos(fadePosition * juce::MathConstants<float>::pi);
                const float oldGain = 1.0f - newGain;
                delayedL = delayedL * newGain + readHermite(lineL, fadingTime + mod) * oldGain;
                delayedR = delayedR * newGain + readHermite(lineR, fadingTime - mod) * oldGain;
            }
            toneL = toneCoef * toneL + (1.0f - toneCoef) * delayedL;
            toneR = toneCoef * toneR + (1.0f - toneCoef) * delayedR;
            // Subtle DC blocker in the feedback path keeps long tails clean.
            dcL += dcCoef * (toneL - dcL);
            dcR += dcCoef * (toneR - dcR);
            const float filteredL = toneL - dcL;
            const float filteredR = toneR - dcR;

            // True stereo ping-pong: mono-summed input enters the left tap so echoes bounce L -> R -> L.
            const float monoIn = 0.5f * (inL + inR) * inputGate;
            const float writeL = monoIn + std::tanh(filteredR * feedbackGain);
            const float writeR = std::tanh(filteredL * feedbackGain);
            lineL[(size_t) write] = writeL;
            lineR[(size_t) write] = writeR;
            write = write + 1 < length ? write + 1 : 0;
            if (std::abs(writeL) > 1.0e-6f || std::abs(writeR) > 1.0e-6f)
                quietSamples = 0;
            else if (quietSamples < length)
                ++quietSamples;

            // Output the tone-shaped echoes so the tone knob affects even the first repeat.
            const float wet = wetGain * duckGain;
            left[i] = inL + filteredL * wet;
            if (right != nullptr)
                right[i] = inR + filteredR * wet;
        }
        if (! on && quietSamples >= length)
        {
            toneL = toneR = 0.0f;
            dcL = dcR = 0.0f;
        }
    }

private:
    float coefFor(double seconds) const noexcept { return (float) (1.0 - std::exp(-1.0 / (seconds * sr))); }

    float readHermite(const std::vector<float>& line, float delaySamples) const noexcept
    {
        float position = (float) write - delaySamples;
        while (position < 0.0f)
            position += (float) length;
        const int index = (int) position;
        const float t = position - (float) index;
        auto at = [&](int offset)
        {
            int n = index + offset;
            if (n < 0) n += length;
            else if (n >= length) n -= length;
            return line[(size_t) n];
        };
        const float xm1 = at(-1), x0 = at(0), x1 = at(1), x2 = at(2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    double sr = 44100.0;
    int length = 0, write = 0, quietSamples = 0;
    std::vector<float> lineL, lineR;
    float timeSamples = 1.0f, feedbackGain = 0.0f, wetGain = 0.0f, toneFrequency = 4500.0f, duckAmount = 0.0f;
    float toneCoef = 0.0f, toneL = 0.0f, toneR = 0.0f, dcCoef = 0.002f, dcL = 0.0f, dcR = 0.0f;
    float timeCoef = 1.0f, paramCoef = 1.0f, gateCoef = 1.0f, duckAttack = 1.0f, duckRelease = 1.0f;
    float duckEnvelope = 0.0f, inputGate = 0.0f, modDepth = 0.0f;
    float fadingTime = 1.0f, fadePosition = 1.0f, fadeStep = 1.0f;
    double modPhase = 0.0;
    bool primed = false;
};
