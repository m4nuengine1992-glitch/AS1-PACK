#pragma once

#include <juce_core/juce_core.h>
#include <vector>

/** Stateless windowed-sinc resampler.

    Every output frame is computed from its absolute position in the source, so a
    seek lands on exactly the same samples as playing through from the start.
*/
class Resampler
{
public:
    Resampler (double sourceRate, double targetRate);

    bool isPassThrough() const noexcept     { return passThrough; }

    /** Source frames needed on each side of a position. */
    int getHalfWidth() const noexcept       { return halfWidth; }

    /** Source position belonging to an output frame. */
    double toSourcePosition (juce::int64 outputFrame) const noexcept    { return (double) outputFrame * step; }

    juce::int64 toOutputLength (juce::int64 sourceFrames) const noexcept;

    /** Both channels at sourcePosition. left[0] and right[0] are the source frame sourceStart,
        and the range position +/- halfWidth must be inside the buffers. */
    std::pair<float, float> interpolate (const float* left, const float* right, juce::int64 sourceStart, double sourcePosition) const noexcept;

private:
    static constexpr int zeroCrossings = 32, numPhases = 512;

    double step = 1.0;
    bool passThrough = true;
    int halfWidth = 0;
    std::vector<float> kernel; // one row of 2 * halfWidth weights per position between two source frames
};
