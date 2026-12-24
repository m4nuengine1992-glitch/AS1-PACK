#include "Stretcher.h"

#include <algorithm>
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
    int inputLead = 0, outputLead = 0;                             // how far each side of it is ahead
};

Stretcher::Stretcher (double sampleRate, std::vector<Anchor> a, double pitch)
    : engine (std::make_unique<Engine>()), anchors (std::move (a))
{
    engine->stretch.presetDefault (2, (float) sampleRate);
    engine->stretch.setTransposeSemitones ((float) pitch, (float) (8000.0 / sampleRate));
    engine->inputLead = engine->stretch.inputLatency();
    engine->outputLead = engine->stretch.outputLatency();
    jassert (anchors.size() >= 2);
}

Stretcher::~Stretcher() = default;

juce::int64 Stretcher::toInput (juce::int64 frame) const noexcept
{
    const auto b = std::upper_bound (anchors.begin() + 1, anchors.end() - 1, (double) frame, [] (double f, const auto& anchor) { return f < anchor.output; });
    const auto& a = *(b - 1);
    return (juce::int64) std::llround (a.input + ((double) frame - a.output) * (b->input - a.input) / (b->output - a.output));
}

void Stretcher::render (juce::int64 frame, float* const* output, int numFrames, const Read& read)
{
    if (frame != next)
    {
        const auto from = toInput (frame);
        const int count = (int) (toInput (frame + engine->outputLead) - from) + engine->inputLead;
        input.setSize (2, count, false, false, true);
        read (input.getArrayOfWritePointers(), from, count);
        engine->stretch.outputSeek (input.getArrayOfReadPointers(), count);
        used = blockSize;
    }

    next = frame + numFrames;

    for (int done = 0; done < numFrames;)
    {
        if (used == blockSize)
        {
            const auto from = toInput (frame + done + engine->outputLead);
            const int count = (int) (toInput (frame + done + engine->outputLead + blockSize) - from);
            input.setSize (2, juce::jmax (1, count), false, false, true);

            if (count > 0)
                read (input.getArrayOfWritePointers(), from + engine->inputLead, count);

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
