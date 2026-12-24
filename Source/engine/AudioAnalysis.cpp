#include "AudioAnalysis.h"

#include <algorithm>
#include <cmath>

juce::Range<double> AudioAnalysis::findSound (juce::AudioFormatReader& reader, double time)
{
    constexpr double stepLength = 0.005, reach = 0.8;
    constexpr int numSteps = 2 * (int) (reach / stepLength);
    const int step = juce::jmax (1, (int) std::lround (reader.sampleRate * stepLength));
    const auto first = (juce::int64) std::llround (time * reader.sampleRate) - (juce::int64) step * numSteps / 2;
    juce::AudioBuffer<float> audio (2, step * numSteps);
    reader.read (&audio, 0, audio.getNumSamples(), first, true, true);
    std::vector<float> loud ((size_t) numSteps);

    for (int i = 0; i < numSteps; ++i)
        loud[(size_t) i] = juce::jmax (audio.getRMSLevel (0, i * step, step), audio.getRMSLevel (1, i * step, step));

    // The click may be a bit beside it, so the loudest place close by counts.
    const auto middle = loud.begin() + numSteps / 2;
    const auto top = std::max_element (middle - 6, middle + 7);

    if (*top < 0.0015f)
        return {};

    // Outwards until it is much softer, or until it gets louder again behind a dip. That is the next syllable.
    const auto findEnd = [&] (int direction)
    {
        float peak = *top, lowest = *top;
        auto at = top, lowestAt = top;

        while (at != loud.begin() && at != loud.end() - 1)
        {
            at += direction;
            peak = juce::jmax (peak, lowest > peak * 0.5f ? *at : 0.0f);

            if (*at < lowest)
            {
                lowest = *at;
                lowestAt = at;
            }

            if (lowest < peak * 0.12f || (lowest < peak * 0.5f && *at > lowest * 2.0f))
                break;
        }

        return (int) (lowestAt - loud.begin());
    };

    const int from = findEnd (-1), to = findEnd (1) + 1;
    return { juce::jmax (0.0, (double) (first + (juce::int64) from * step) / reader.sampleRate), (double) (first + (juce::int64) to * step) / reader.sampleRate };
}
