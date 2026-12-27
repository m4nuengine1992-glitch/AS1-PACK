#include "PlaybackStream.h"

PlaybackStream::PlaybackStream (std::unique_ptr<juce::AudioFormatReader> r, double outputRate,
                                double startSeconds, juce::int64 streamID)
    : reader (std::move (r)),
      rate (outputRate),
      id (streamID),
      resampler (reader->sampleRate, outputRate),
      length (resampler.toOutputLength (reader->lengthInSamples)),
      writePosition (juce::jlimit ((juce::int64) 0, length, (juce::int64) std::llround (startSeconds * outputRate))),
      playPosition (writePosition),
      fifo (juce::jmax (chunkSize * 4, (int) (outputRate * 2.0))),
      ring (2, fifo.getTotalSize()),
      chunk (2, chunkSize)
{
    ring.clear();

    if (! resampler.isPassThrough())
        source.setSize (2, (int) std::ceil (chunkSize * resampler.toSourcePosition (1)) + 2 * resampler.getHalfWidth() + 4);

    fullyDecoded = writePosition >= length;
}

void PlaybackStream::decode (juce::int64 outputStart, int numFrames)
{
    // JUCE clears whatever lies before the start or after the end of the file, and copies
    // a mono file to both channels.
    if (resampler.isPassThrough())
    {
        reader->read (&chunk, 0, numFrames, outputStart, true, true);
        return;
    }

    const int half = resampler.getHalfWidth();
    const auto sourceStart = (juce::int64) std::floor (resampler.toSourcePosition (outputStart)) - half;
    const auto sourceEnd   = (juce::int64) std::floor (resampler.toSourcePosition (outputStart + numFrames - 1)) + half + 1;
    jassert (sourceEnd - sourceStart <= source.getNumSamples());

    reader->read (&source, 0, (int) (sourceEnd - sourceStart), sourceStart, true, true);

    for (int channel = 0; channel < 2; ++channel)
    {
        const float* in = source.getReadPointer (channel);
        float* out = chunk.getWritePointer (channel);

        for (int i = 0; i < numFrames; ++i)
            out[i] = resampler.interpolate (in, sourceStart, resampler.toSourcePosition (outputStart + i));
    }
}

bool PlaybackStream::fillNextChunk()
{
    if (fullyDecoded.load (std::memory_order_relaxed))
        return false;

    const int numFrames = (int) juce::jmin ((juce::int64) chunkSize, length - writePosition);

    if (fifo.getFreeSpace() < numFrames)
        return false;

    decode (writePosition, numFrames);

    {
        const auto scope = fifo.write (numFrames);

        for (int channel = 0; channel < 2; ++channel)
        {
            ring.copyFrom (channel, scope.startIndex1, chunk, channel, 0, scope.blockSize1);

            if (scope.blockSize2 > 0)
                ring.copyFrom (channel, scope.startIndex2, chunk, channel, scope.blockSize1, scope.blockSize2);
        }
    }

    writePosition += numFrames;
    fullyDecoded = writePosition >= length;
    return true;
}

bool PlaybackStream::isPrimed() const noexcept
{
    return fullyDecoded.load() || fifo.getNumReady() >= juce::jmin (fifo.getTotalSize() / 2, (int) (rate * 0.25));
}

int PlaybackStream::addTo (float* left, float* right, int numFrames, float startGain, float endGain) noexcept
{
    const auto scope = fifo.read (juce::jmin (numFrames, fifo.getNumReady()));
    const int delivered = scope.blockSize1 + scope.blockSize2;
    const bool ramping = ! juce::exactlyEqual (startGain, endGain);
    const float gainStep = numFrames > 0 ? (endGain - startGain) / (float) numFrames : 0.0f;

    float* outputs[] { left, right };

    for (int channel = 0; channel < 2; ++channel)
    {
        const float* in = ring.getReadPointer (channel);
        float* out = outputs[channel];

        for (int i = 0; i < delivered; ++i)
        {
            const int index = i < scope.blockSize1 ? scope.startIndex1 + i : scope.startIndex2 + i - scope.blockSize1;
            out[i] += in[index] * (ramping ? startGain + gainStep * (float) i : startGain);
        }
    }

    playPosition.fetch_add (delivered, std::memory_order_relaxed);
    return delivered;
}

bool PlaybackStream::hasFinished() const noexcept
{
    return playPosition.load (std::memory_order_relaxed) >= length;
}
