#include "Recording.h"

struct Recording::Take
{
    Take (const Input& i, double rate)
        : input (i), channels (i.right >= 0 ? 2 : 1), flushInterval ((juce::int64) (rate * 3.0)),
          fifo ((int) (rate * 10.0)), ring (channels, fifo.getTotalSize())
    {
        input.file.getParentDirectory().createDirectory();
        std::unique_ptr<juce::OutputStream> stream = input.file.createOutputStream();

        if (stream == nullptr)
            return;

        juce::WavAudioFormat format;
        writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                     .withSampleRate (rate)
                                                     .withNumChannels (channels)
                                                     .withBitsPerSample (32)
                                                     .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    }

    /** source may be null for silence. */
    void push (const float* const* source, int numFrames) noexcept
    {
        const auto scope = fifo.write (numFrames);

        for (int channel = 0; channel < channels; ++channel)
        {
            float* out = ring.getWritePointer (channel);

            if (source == nullptr || source[channel] == nullptr)
            {
                juce::FloatVectorOperations::clear (out + scope.startIndex1, scope.blockSize1);
                juce::FloatVectorOperations::clear (out + scope.startIndex2, scope.blockSize2);
            }
            else
            {
                juce::FloatVectorOperations::copy (out + scope.startIndex1, source[channel], scope.blockSize1);
                juce::FloatVectorOperations::copy (out + scope.startIndex2, source[channel] + scope.blockSize1, scope.blockSize2);
            }
        }
    }

    bool drain()
    {
        const int ready = fifo.getNumReady();

        if (ready == 0)
            return false;

        const auto scope = fifo.read (juce::jmin (ready, 65536));
        write (scope.startIndex1, scope.blockSize1);
        write (scope.startIndex2, scope.blockSize2);

        // Rewrites the header, so the take survives a crash up to this point.
        if (written - lastFlush >= flushInterval && writer != nullptr)
        {
            writer->flush();
            lastFlush = written;
        }

        return true;
    }

    void write (int start, int count)
    {
        if (count == 0 || writeFailed)
            return;

        const float* data[] { ring.getReadPointer (0, start), channels > 1 ? ring.getReadPointer (1, start) : nullptr };

        if (writer->writeFromFloatArrays (data, channels, count))
            written += count;
        else
            writeFailed = true;
    }

    Input input;
    const int channels;
    const juce::int64 flushInterval;
    juce::AbstractFifo fifo;
    juce::AudioBuffer<float> ring;
    std::unique_ptr<juce::AudioFormatWriter> writer;

    juce::int64 owed = 0, lost = 0;             // audio thread
    juce::int64 written = 0, lastFlush = 0;     // disk thread
    bool writeFailed = false;
};

//==============================================================================
Recording::Recording (const std::vector<Input>& inputs, double sampleRate, int latencyFrames, juce::int64 streamID)
    : rate (sampleRate), latency (latencyFrames), firstStreamID (streamID)
{
    for (const auto& input : inputs)
    {
        takes.push_back (std::make_unique<Take> (input, rate));
        openedAll = openedAll && takes.back()->writer != nullptr;
    }
}

Recording::~Recording() = default;

void Recording::capture (const float* const* inputs, int numInputs, int offset, int numFrames, juce::int64 position) noexcept
{
    if (! started.load (std::memory_order_relaxed))
    {
        startFrame = position;
        started = true;
    }

    // The timeline jumped (for example because the device changed). Better a short take than a shifted one.
    if (position != startFrame + captured)
        return;

    captured += numFrames;

    for (auto& take : takes)
    {
        const auto channel = [&] (int index) -> const float*
        {
            return index >= 0 && index < numInputs && inputs[index] != nullptr ? inputs[index] + offset : nullptr;
        };

        // If the ring is full, the hole is filled with silence later: the take must stay in time.
        if (take->fifo.getFreeSpace() < take->owed + numFrames)
        {
            take->owed += numFrames;
            take->lost += numFrames;
            continue;
        }

        if (take->owed > 0)
        {
            take->push (nullptr, (int) take->owed);
            take->owed = 0;
        }

        const float* source[] { channel (take->input.left), channel (take->input.right) };
        take->push (source, numFrames);
    }
}

bool Recording::drain()
{
    bool busy = false;

    for (auto& take : takes)
    {
        busy = take->drain() || busy;

        if (take->writeFailed)
            diskFull = true;
    }

    return busy;
}

std::vector<RecordedTake> Recording::getRunning() const
{
    std::vector<RecordedTake> result;

    if (started.load())
        for (const auto& take : takes)
            result.push_back ({ take->input.trackID, take->input.file, (double) (startFrame - latency) / rate });

    return result;
}

std::vector<RecordedTake> Recording::finish()
{
    while (drain()) {}

    std::vector<RecordedTake> result;

    for (auto& take : takes)
    {
        take->writer.reset(); // writes the final header

        // What arrives now was sung to what left the speakers one round trip ago.
        result.push_back ({ take->input.trackID, take->input.file, (double) (startFrame - latency) / rate,
                            (double) take->written / rate, take->lost, take->writeFailed });
    }

    return result;
}
