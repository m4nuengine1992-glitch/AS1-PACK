#include "InputHistory.h"

InputHistory::InputHistory (std::vector<int> inputChannels, double sampleRate)
    : channels (std::move (inputChannels)), rate (sampleRate), size (juce::roundToInt (seconds * sampleRate)), ring ((int) channels.size(), size)
{
    ring.clear(); // also touches the memory, so that the audio thread does not have to wait for it
}

int InputHistory::find (int inputChannel) const
{
    const auto it = std::find (channels.begin(), channels.end(), inputChannel);
    return it != channels.end() ? (int) (it - channels.begin()) : -1;
}

bool InputHistory::covers (const std::vector<int>& wanted, double sampleRate) const
{
    return juce::exactlyEqual (sampleRate, rate) && std::all_of (wanted.begin(), wanted.end(), [this] (int c) { return find (c) >= 0; });
}

void InputHistory::add (const float* const* inputs, int numInputs, int offset, int numFrames, bool plays, juce::int64 songFrame) noexcept
{
    const auto now = total.load();
    const auto& last = marks[(size_t) (juce::jmax ((juce::int64) 0, numMarks - 1) % (juce::int64) marks.size())];

    if (numMarks == 0 || last.plays != plays || (plays && last.songFrame + now - last.frame != songFrame))
        marks[(size_t) (numMarks++ % (juce::int64) marks.size())] = { now, songFrame, plays };

    for (int done = 0; done < numFrames;)
    {
        const int at = (int) ((now + done) % size), count = juce::jmin (numFrames - done, size - at);

        for (size_t i = 0; i < channels.size(); ++i)
        {
            float* out = ring.getWritePointer ((int) i, at);

            if (const int input = channels[i]; input >= 0 && input < numInputs && inputs[input] != nullptr)
                juce::FloatVectorOperations::copy (out, inputs[input] + offset + done, count);
            else
                juce::FloatVectorOperations::clear (out, count);
        }

        done += count;
    }

    total = now + numFrames;
}

std::vector<InputHistory::Run> InputHistory::getRuns() const
{
    std::vector<Run> runs;
    const auto oldest = getOldest();
    const auto numKept = (juce::int64) marks.size();

    for (auto i = juce::jmax ((juce::int64) 0, numMarks - numKept); i < numMarks; ++i)
    {
        const auto& mark = marks[(size_t) (i % numKept)];
        const auto end = i + 1 < numMarks ? marks[(size_t) ((i + 1) % numKept)].frame : total.load();
        const auto start = juce::jmax (mark.frame, oldest);

        if (end > start)
            runs.push_back ({ start - oldest, end - start, mark.songFrame + start - mark.frame, mark.plays });
    }

    return runs;
}

bool InputHistory::write (const juce::File& file, int left, int right) const
{
    const int first = find (left), second = find (right);

    if (first < 0 || file.getParentDirectory().createDirectory().failed())
        return false;

    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

    if (stream == nullptr)
        return false;

    juce::WavAudioFormat format;
    const int numChannels = second >= 0 ? 2 : 1;
    const auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                            .withSampleRate (rate)
                                                            .withNumChannels (numChannels)
                                                            .withBitsPerSample (32)
                                                            .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));

    if (writer == nullptr)
        return false;

    const auto end = total.load();

    for (auto frame = getOldest(); frame < end;)
    {
        const int at = (int) (frame % size), count = (int) juce::jmin (end - frame, (juce::int64) (size - at));
        const float* data[] { ring.getReadPointer (first, at), second >= 0 ? ring.getReadPointer (second, at) : nullptr };

        if (! writer->writeFromFloatArrays (data, numChannels, count))
            return false;

        frame += count;
    }

    return writer->flush();
}
