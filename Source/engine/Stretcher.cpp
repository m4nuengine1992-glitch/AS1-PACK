#include "Stretcher.h"

#include <cmath>

// The sound comes from Signalsmith Stretch (MIT licence, see plugins/signalsmith/LICENSE.txt).
#if JUCE_MSVC
 #pragma warning (push, 0)
#elif JUCE_GCC || JUCE_CLANG
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wall"
 #pragma GCC diagnostic ignored "-Wextra"
 #pragma GCC diagnostic ignored "-Wshadow"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wfloat-equal"
#endif
#include "signalsmith/signalsmith-stretch.h"
#if JUCE_MSVC
 #pragma warning (pop)
#elif JUCE_GCC || JUCE_CLANG
 #pragma GCC diagnostic pop
#endif

struct Stretcher::Engine
{
    signalsmith::stretch::SignalsmithStretch<float> stretch { 1 }; // the same every time
    int lead = 0;                                                  // how far the input is ahead of the output
};

Stretcher::Stretcher (double sampleRate, double s, double pitch)
    : engine (std::make_unique<Engine>()), stretch (s)
{
    engine->stretch.presetDefault (2, (float) sampleRate);
    engine->stretch.setTransposeSemitones ((float) pitch, (float) (8000.0 / sampleRate));
    engine->lead = engine->stretch.outputSeekLength ((float) (1.0 / stretch));
}

Stretcher::~Stretcher() = default;

juce::int64 Stretcher::toInput (juce::int64 frame) const noexcept
{
    return (juce::int64) std::llround ((double) frame / stretch);
}

void Stretcher::render (juce::int64 frame, float* const* output, int numFrames, const Read& read)
{
    if (frame != next)
    {
        input.setSize (2, engine->lead, false, false, true);
        read (input.getArrayOfWritePointers(), toInput (frame), engine->lead);
        engine->stretch.outputSeek (input.getArrayOfReadPointers(), engine->lead);
        used = blockSize;
    }

    next = frame + numFrames;

    for (int done = 0; done < numFrames;)
    {
        if (used == blockSize)
        {
            const auto from = toInput (frame + done);
            const int count = (int) (toInput (frame + done + blockSize) - from);
            input.setSize (2, juce::jmax (1, count), false, false, true);

            if (count > 0)
                read (input.getArrayOfWritePointers(), from + engine->lead, count);

            engine->stretch.process (input.getArrayOfReadPointers(), count, block.getArrayOfWritePointers(), blockSize);
            used = 0;
        }

        const int count = juce::jmin (numFrames - done, blockSize - used);

        for (int channel = 0; channel < 2; ++channel)
            juce::FloatVectorOperations::copy (output[channel] + done, block.getReadPointer (channel, used), count);

        used += count;
        done += count;
    }
}
