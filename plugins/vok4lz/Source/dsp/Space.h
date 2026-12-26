#pragma once

#include <JuceHeader.h>
#include "Delay.h"
#include "Reverb.h"

// Stereo delay into the reverb, both summed onto the dry signal. Each stays silent until its mix is raised
// and rings out instead of cutting off when switched off.
class Space
{
public:
    void prepare(double sampleRate)
    {
        delay.prepare(sampleRate);
        reverb.prepare(sampleRate);
    }

    void reset() noexcept
    {
        delay.reset();
        reverb.reset();
    }

    void process(juce::AudioBuffer<float>& buffer, int channels, int samples,
        bool delayOn, float delayMs, float feedback, float delayMix, float delayToneHz, float duckAmount,
        bool reverbOn, float decaySeconds, float reverbMix, float dampAmount, float predelayMs,
        float width, float diffusion) noexcept
    {
        if (samples <= 0 || channels <= 0)
            return;
        auto* left = buffer.getWritePointer(0);
        auto* right = channels > 1 ? buffer.getWritePointer(1) : nullptr;
        delay.process(left, right, samples, delayOn && delayMix > 0.0001f, delayMs, feedback, delayMix,
            delayToneHz, duckAmount);
        reverb.process(left, right, samples, reverbOn && reverbMix > 0.0001f, decaySeconds, reverbMix,
            dampAmount, predelayMs, width, diffusion);
    }

private:
    StereoDelay delay;
    FdnReverb reverb;
};
