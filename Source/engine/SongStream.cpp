#include "SongStream.h"

std::shared_ptr<juce::AudioFormatReader> SourceCache::get (const juce::File& file)
{
    auto& entry = readers[file.getFullPathName()];

    if (auto existing = entry.lock())
        return existing;

    std::shared_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader != nullptr && (reader->sampleRate <= 0.0 || reader->numChannels == 0))
        reader.reset();

    entry = reader;
    return reader;
}

//==============================================================================
struct SongStream::TrackStream
{
    TrackStream (int ringSize) : fifo (ringSize), ring (2, ringSize)    { ring.clear(); }

    std::shared_ptr<ChannelStrip> strip;
    std::vector<ClipSource> clips;
    juce::int64 end = 0;                // silence from here on

    juce::int64 writeFrame = 0;         // disk thread
    std::atomic<bool> complete { false };

    juce::int64 readFrame = 0;          // audio thread
    float left = 0.0f, right = 0.0f, leftStep = 0.0f, rightStep = 0.0f, leftTarget = 0.0f, rightTarget = 0.0f;
    int rampLeft = 0;

    juce::AbstractFifo fifo;
    juce::AudioBuffer<float> ring;

    /** Drops frames that are already in the past. */
    void catchUp (juce::int64 frame) noexcept
    {
        if (const auto late = juce::jmin (frame - readFrame, (juce::int64) fifo.getNumReady()); late > 0)
        {
            fifo.finishedRead ((int) late);
            readFrame += late;
        }
    }

    bool canDeliver (juce::int64 frame, int numFrames) const noexcept
    {
        const auto needed = juce::jmin (frame + numFrames, end) - readFrame;
        return needed <= fifo.getNumReady();
    }
};

//==============================================================================
SongStream::SongStream (const Song& song, const Strips& channelStrips, SourceCache& cache, double outputRate,
                        juce::int64 startFrame, juce::int64 streamID, bool continuesPrevious)
    : rate (outputRate), id (streamID), continues (continuesPrevious), strips (channelStrips), position (startFrame),
      chunk (2, chunkSize), clipChunk (2, chunkSize)
{
    jassert (strips.size() == song.tracks.size());
    const auto toFrame = [this] (double seconds) { return (juce::int64) std::llround (seconds * rate); };

    std::map<double, std::shared_ptr<const Resampler>> resamplers;
    int sourceSize = 0;

    for (size_t i = 0; i < song.tracks.size(); ++i)
    {
        std::vector<ClipSource> clips;
        juce::int64 trackEnd = 0;

        for (const auto& clip : song.tracks[i].clips)
        {
            ClipSource c { nullptr, nullptr, toFrame (clip.fileStart), toFrame (clip.start), toFrame (clip.end),
                           toFrame (clip.fadeIn), toFrame (clip.fadeOut) };
            end = juce::jmax (end, c.end);

            if (c.end <= startFrame)
                continue;

            c.reader = cache.get (clip.file);

            if (c.reader == nullptr)
                continue;

            auto& resampler = resamplers[c.reader->sampleRate];

            if (resampler == nullptr)
                resampler = std::make_shared<const Resampler> (c.reader->sampleRate, rate);

            c.resampler = resampler;

            if (! resampler->isPassThrough())
                sourceSize = juce::jmax (sourceSize, (int) std::ceil (chunkSize * resampler->toSourcePosition (1)) + 2 * resampler->getHalfWidth() + 4);

            trackEnd = juce::jmax (trackEnd, c.end);
            clips.push_back (std::move (c));
        }

        if (clips.empty())
            continue;

        auto track = std::make_unique<TrackStream> (juce::jmax (chunkSize * 4, (int) (rate * 2.0)));
        track->strip = strips[i];
        track->clips = std::move (clips);
        track->end = trackEnd;
        track->writeFrame = track->readFrame = startFrame;
        track->left = track->leftTarget = track->strip->left.load();
        track->right = track->rightTarget = track->strip->right.load();
        tracks.push_back (std::move (track));
    }

    if (sourceSize > 0)
        source.setSize (2, sourceSize);
}

SongStream::~SongStream() = default;

//==============================================================================
void SongStream::decode (const ClipSource& clip, juce::int64 fileFrame, int numFrames)
{
    // JUCE clears whatever lies before the start or after the end of the file, and copies
    // a mono file to both channels.
    const auto& resampler = *clip.resampler;

    if (resampler.isPassThrough())
    {
        clip.reader->read (&clipChunk, 0, numFrames, fileFrame, true, true);
        return;
    }

    const int half = resampler.getHalfWidth();
    const auto sourceStart = (juce::int64) std::floor (resampler.toSourcePosition (fileFrame)) - half;
    const auto sourceEnd   = (juce::int64) std::floor (resampler.toSourcePosition (fileFrame + numFrames - 1)) + half + 1;
    jassert (sourceEnd - sourceStart <= source.getNumSamples());

    clip.reader->read (&source, 0, (int) (sourceEnd - sourceStart), sourceStart, true, true);

    for (int channel = 0; channel < 2; ++channel)
    {
        const float* in = source.getReadPointer (channel);
        float* out = clipChunk.getWritePointer (channel);

        for (int i = 0; i < numFrames; ++i)
            out[i] = resampler.interpolate (in, sourceStart, resampler.toSourcePosition (fileFrame + i));
    }
}

void SongStream::render (TrackStream& track, juce::int64 from, int numFrames)
{
    chunk.clear (0, numFrames);

    for (const auto& clip : track.clips)
    {
        const auto first = juce::jmax (from, clip.start);
        const int count = (int) (juce::jmin (from + numFrames, clip.end) - first);

        if (count <= 0)
            continue;

        decode (clip, first - clip.fileStart, count);
        const bool fading = first < clip.start + clip.fadeIn || first + count > clip.end - clip.fadeOut;

        for (int channel = 0; channel < 2; ++channel)
        {
            float* samples = clipChunk.getWritePointer (channel);

            if (fading)
            {
                for (int i = 0; i < count; ++i)
                {
                    const auto frame = first + i;

                    if (frame < clip.start + clip.fadeIn)
                        samples[i] *= ((float) (frame - clip.start) + 0.5f) / (float) clip.fadeIn;

                    if (frame >= clip.end - clip.fadeOut)
                        samples[i] *= ((float) (clip.end - frame) - 0.5f) / (float) clip.fadeOut;
                }
            }

            chunk.addFrom (channel, (int) (first - from), samples, count);
        }
    }
}

bool SongStream::fillNextChunk()
{
    bool busy = false;

    for (auto& track : tracks)
    {
        if (track->complete.load (std::memory_order_relaxed))
            continue;

        const int numFrames = (int) juce::jmin ((juce::int64) chunkSize, track->end - track->writeFrame);

        if (track->fifo.getFreeSpace() < numFrames)
            continue;

        render (*track, track->writeFrame, numFrames);

        {
            const auto scope = track->fifo.write (numFrames);

            for (int channel = 0; channel < 2; ++channel)
            {
                track->ring.copyFrom (channel, scope.startIndex1, chunk, channel, 0, scope.blockSize1);

                if (scope.blockSize2 > 0)
                    track->ring.copyFrom (channel, scope.startIndex2, chunk, channel, scope.blockSize1, scope.blockSize2);
            }
        }

        track->writeFrame += numFrames;
        track->complete = track->writeFrame >= track->end;
        busy = true;
    }

    return busy;
}

bool SongStream::isPrimed() const noexcept
{
    for (const auto& track : tracks)
        if (! track->complete.load() && track->fifo.getNumReady() < juce::jmin (track->fifo.getTotalSize() / 2, (int) (rate * 0.25)))
            return false;

    return true;
}

//==============================================================================
void SongStream::skipTo (juce::int64 frame) noexcept
{
    position = juce::jmax (position, frame);

    for (auto& track : tracks)
        track->catchUp (position);
}

bool SongStream::canDeliver (int numFrames) const noexcept
{
    for (const auto& track : tracks)
        if (! track->canDeliver (position, numFrames))
            return false;

    return true;
}

bool SongStream::addTo (float* left, float* right, int numFrames, float startGain, float endGain) noexcept
{
    const float fadeStep = numFrames > 0 ? (endGain - startGain) / (float) numFrames : 0.0f;
    bool complete = true;

    for (auto& trackPointer : tracks)
    {
        auto& track = *trackPointer;
        track.catchUp (position);

        if (position >= track.end)
            continue;

        complete = track.canDeliver (position, numFrames) && complete;

        if (track.readFrame != position)
            continue;

        const auto& strip = *track.strip;
        const float newLeft = strip.left.load (std::memory_order_relaxed), newRight = strip.right.load (std::memory_order_relaxed);

        if (! juce::exactlyEqual (newLeft, track.leftTarget) || ! juce::exactlyEqual (newRight, track.rightTarget))
        {
            track.leftTarget = newLeft;
            track.rightTarget = newRight;
            track.rampLeft = gainRampFrames;
            track.leftStep = (newLeft - track.left) / (float) gainRampFrames;
            track.rightStep = (newRight - track.right) / (float) gainRampFrames;
        }

        const auto scope = track.fifo.read (juce::jmin (numFrames, track.fifo.getNumReady()));
        const int delivered = scope.blockSize1 + scope.blockSize2;
        const float* inLeft = track.ring.getReadPointer (0);
        const float* inRight = track.ring.getReadPointer (1);
        float peakLeft = 0.0f, peakRight = 0.0f;

        for (int i = 0; i < delivered; ++i)
        {
            if (track.rampLeft > 0)
            {
                --track.rampLeft;
                track.left  = track.rampLeft == 0 ? track.leftTarget  : track.left + track.leftStep;
                track.right = track.rampLeft == 0 ? track.rightTarget : track.right + track.rightStep;
            }

            const int index = i < scope.blockSize1 ? scope.startIndex1 + i : scope.startIndex2 + i - scope.blockSize1;
            const float fade = startGain + fadeStep * (float) i;
            const float l = inLeft[index] * track.left * fade, r = inRight[index] * track.right * fade;
            left[i] += l;
            right[i] += r;
            peakLeft = juce::jmax (peakLeft, std::abs (l));
            peakRight = juce::jmax (peakRight, std::abs (r));
        }

        track.readFrame += delivered;
        ChannelStrip::raise (track.strip->peaks[0], peakLeft);
        ChannelStrip::raise (track.strip->peaks[1], peakRight);
    }

    position += numFrames;
    return complete;
}
