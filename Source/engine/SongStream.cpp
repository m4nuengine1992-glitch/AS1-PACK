#include "SongStream.h"
#include "NoteTools.h"

#include <algorithm>
#include <limits>
#include <tuple>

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
std::vector<NoteEvent> collectNotes (const Track& track, double bpm, double rate)
{
    std::vector<PlayedBeat> played;

    for (const auto& clip : track.noteClips)
        addPlayedBeats (clip, played);

    // Swing pushes a note into the one before. That is not meant as a slide, so it does not count.
    std::sort (played.begin(), played.end(), [] (const auto& a, const auto& b) { return std::tie (a.start, a.pitch, b.velocity) < std::tie (b.start, b.pitch, a.velocity); });
    double heldUntil = -1.0, last = -1.0;

    std::vector<NoteEvent> events;
    events.reserve (played.size());
    const auto toFrame = [=] (double beats) { return (juce::int64) std::llround (beats * 60.0 / bpm * rate); };

    for (const auto& note : played)
    {
        NoteEvent event { toFrame (note.start), juce::jmax (toFrame (note.start) + 1, toFrame (note.end)), note.pitch, note.velocity };
        const double written = note.start - note.late;
        event.slide = ! events.empty() && written < heldUntil - 0.01 && written > last + 0.01;
        event.runStart = event.slide ? events.back().runStart : event.start;
        event.runLowest = event.slide ? juce::jmin (events.back().runLowest, event.pitch) : event.pitch;
        heldUntil = juce::jmax (event.slide ? heldUntil : 0.0, note.end - note.late);
        last = written;
        events.push_back (event);
    }

    return events;
}

//==============================================================================
struct SongStream::TrackStream
{
    TrackStream (int ringSize) : fifo (ringSize), ring (2, ringSize)    { ring.clear(); }

    std::shared_ptr<ChannelStrip> strip;
    std::vector<ClipSource> clips;
    juce::int64 end = 0;                // silence from here on

    // Instrument tracks
    std::shared_ptr<const PlayableInstrument> instrument;
    std::vector<NoteEvent> events;
    size_t nextEvent = 0;

    struct ActiveVoice
    {
        Voice voice;
        std::vector<std::pair<juce::int64, int>> keys; // held: song frame of the note-off, pitch
    };

    std::vector<ActiveVoice> voices;

    juce::int64 writeFrame = 0;         // disk thread
    std::atomic<bool> complete { false };

    juce::int64 readFrame = 0;          // audio thread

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
                        juce::int64 startSongFrame, juce::int64 firstPosition, juce::int64 streamID, bool continuesPrevious)
    : rate (outputRate), id (streamID), continues (continuesPrevious), strips (channelStrips),
      startSong (startSongFrame), startPosition (firstPosition), position (firstPosition),
      chunk (2, chunkSize), clipChunk (2, chunkSize)
{
    jassert (strips.size() == song.tracks.size());
    const auto toFrame = [this] (double seconds) { return (juce::int64) std::llround (seconds * rate); };

    loopStart = toFrame (song.punchIn);
    loopEnd = toFrame (song.punchOut);
    looping = song.hasLoop() && startSong < loopEnd; // behind the loop, the song just carries on
    const auto forever = std::numeric_limits<juce::int64>::max() / 4;
    const auto toPosition = [this] (juce::int64 songFrame) { return songFrame - startSong + startPosition; };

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

            if (c.end <= startSong && ! looping)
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

        std::shared_ptr<const PlayableInstrument> instrument;
        std::vector<NoteEvent> events;

        if (song.tracks[i].playsPlugin())
        {
            midiTracks.push_back ({ strips[i], collectNotes (song.tracks[i], song.bpm, rate) });

            for (const auto& clip : song.tracks[i].noteClips)
                end = juce::jmax (end, toFrame (clip.end * song.getBeatLength()));
        }
        else if (! song.tracks[i].noteClips.empty())
        {
            instrument = std::make_shared<const PlayableInstrument> (song.tracks[i].instrument, rate, song.bpm);
            events = collectNotes (song.tracks[i], song.bpm, rate);

            for (const auto& clip : song.tracks[i].noteClips)
                end = juce::jmax (end, toFrame (clip.end * song.getBeatLength()));

            for (const auto& event : events)
                trackEnd = juce::jmax (trackEnd, event.start + instrument->getDuration (event.runLowest, event.end - event.start));

            end = juce::jmax (end, trackEnd);
        }

        if (clips.empty() && (events.empty() || (trackEnd <= startSong && ! looping)))
            continue;

        auto track = std::make_unique<TrackStream> (juce::jmax (chunkSize * 4, (int) (rate * 2.0)));
        track->strip = strips[i];
        track->clips = std::move (clips);
        track->end = looping ? forever : toPosition (trackEnd);
        track->writeFrame = track->readFrame = startPosition;
        track->instrument = std::move (instrument);
        track->events = std::move (events);
        tracks.push_back (std::move (track));
    }

    if (sourceSize > 0)
        source.setSize (2, sourceSize);

    end = looping ? forever : toPosition (end);

    // Notes that are already sounding at the start: play them silently up to here, together
    // with everything after them, so the result is the same as having played through.
    for (auto& track : tracks)
    {
        auto from = startSong;

        for (const auto& event : track->events)
            if (event.start < startSong && event.start + track->instrument->getDuration (event.runLowest, event.end - event.start) > startSong)
                from = juce::jmin (from, track->instrument->glides() ? event.runStart : event.start);

        const auto& events = track->events;
        track->nextEvent = (size_t) (std::lower_bound (events.begin(), events.end(), from, [] (const auto& e, auto frame) { return e.start < frame; }) - events.begin());

        while (from < startSong)
        {
            const int numFrames = (int) juce::jmin ((juce::int64) chunkSize, startSong - from);
            chunk.clear();
            renderNotes (*track, from, 0, numFrames);
            from += numFrames;
        }
    }
}

juce::int64 SongStream::toSongFrame (juce::int64 framePosition) const noexcept
{
    const auto frame = startSong + framePosition - startPosition;
    return looping && frame >= loopEnd ? loopStart + (frame - loopEnd) % (loopEnd - loopStart) : frame;
}

juce::int64 SongStream::getFramesToLoopEnd (juce::int64 framePosition) const noexcept
{
    return looping ? loopEnd - toSongFrame (framePosition) : std::numeric_limits<juce::int64>::max() / 4;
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

    float* left = clipChunk.getWritePointer (0);
    float* right = clipChunk.getWritePointer (1);

    for (int i = 0; i < numFrames; ++i)
        std::tie (left[i], right[i]) = resampler.interpolate (source.getReadPointer (0), source.getReadPointer (1), sourceStart,
                                                              resampler.toSourcePosition (fileFrame + i));
}

void SongStream::render (TrackStream& track, juce::int64 from, int numFrames)
{
    chunk.clear (0, numFrames);

    for (int done = 0; done < numFrames;)
    {
        const auto songFrame = toSongFrame (from + done);
        const int count = (int) juce::jmin ((juce::int64) (numFrames - done), getFramesToLoopEnd (from + done));

        // Back at the start of the loop. What still sounds may ring out.
        if (looping && songFrame == loopStart && from + done != startPosition)
        {
            for (auto& active : track.voices)
            {
                active.voice.release();
                active.keys.clear();
            }

            const auto& events = track.events;
            track.nextEvent = (size_t) (std::lower_bound (events.begin(), events.end(), loopStart, [] (const auto& e, auto frame) { return e.start < frame; }) - events.begin());
        }

        renderClips (track, songFrame, done, count);
        renderNotes (track, songFrame, done, count);
        done += count;
    }
}

void SongStream::renderNotes (TrackStream& track, juce::int64 songFrame, int offset, int numFrames)
{
    if (track.instrument == nullptr)
        return;

    for (int done = 0; done < numFrames;)
    {
        const auto now = songFrame + done;

        for (; track.nextEvent < track.events.size() && track.events[track.nextEvent].start <= now; ++track.nextEvent)
        {
            const auto& event = track.events[track.nextEvent];
            const int group = track.instrument->getGroup (event.pitch);

            if (event.slide && track.instrument->glides())
            {
                const auto held = std::find_if (track.voices.begin(), track.voices.end(), [&] (const auto& v) { return v.voice.canSlideTo (event.pitch); });

                if (held != track.voices.end())
                {
                    held->voice.slideTo (event.pitch);
                    held->keys.emplace_back (event.end, event.pitch);
                    continue;
                }
            }

            for (auto& active : track.voices)
                if (group != 0 && active.voice.getGroup() == group)
                    active.voice.choke();

            auto& active = track.voices.emplace_back();
            active.voice.start (*track.instrument, event.pitch, event.velocity);
            active.keys.emplace_back (event.end, event.pitch);
        }

        // Up to the next note-on or note-off
        auto until = songFrame + numFrames;

        if (track.nextEvent < track.events.size())
            until = juce::jmin (until, track.events[track.nextEvent].start);

        for (auto& active : track.voices)
        {
            std::erase_if (active.keys, [&] (const auto& key)
            {
                if (key.first > now)
                    return false;

                active.voice.letGo (key.second);
                return true;
            });

            for (const auto& key : active.keys)
                until = juce::jmin (until, key.first);
        }

        const int count = (int) (until - now);

        for (auto& active : track.voices)
            active.voice.render (chunk.getWritePointer (0, offset + done), chunk.getWritePointer (1, offset + done), count);

        std::erase_if (track.voices, [] (const auto& active) { return ! active.voice.isActive(); });
        done += count;
    }
}

void SongStream::renderClips (TrackStream& track, juce::int64 from, int offset, int numFrames)
{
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

            chunk.addFrom (channel, offset + (int) (first - from), samples, count);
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

bool SongStream::addTo (int offset, int numFrames, float startGain, float endGain, bool withMidi) noexcept
{
    jassert (offset + numFrames <= ChannelStrip::blockSize);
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

        const auto scope = track.fifo.read (juce::jmin (numFrames, track.fifo.getNumReady()));
        track.readFrame += scope.blockSize1 + scope.blockSize2;

        if (! track.strip->connected.load (std::memory_order_relaxed))
            continue;

        for (size_t channel = 0; channel < 2; ++channel)
        {
            const float* in = track.ring.getReadPointer ((int) channel);
            float* out = track.strip->input[channel].data() + offset;
            int i = 0;

            scope.forEach ([&] (int index)
            {
                out[i] += in[index] * (startGain + fadeStep * (float) i);
                ++i;
            });
        }
    }

    if (withMidi)
        for (const auto& track : midiTracks)
            addMidi (track, offset, numFrames);

    position += numFrames;
    return complete;
}

void SongStream::addMidi (const MidiStream& track, int offset, int numFrames) noexcept
{
    auto& strip = *track.strip;

    if (! strip.connected.load (std::memory_order_relaxed))
        return;

    for (int done = 0; done < numFrames;)
    {
        const auto now = position + done;
        const auto songFrame = toSongFrame (now), untilLoop = getFramesToLoopEnd (now);
        const int count = (int) juce::jmin ((juce::int64) (numFrames - done), untilLoop);

        auto event = std::lower_bound (track.events.begin(), track.events.end(), songFrame, [] (const auto& e, auto frame) { return e.start < frame; });

        for (; event != track.events.end() && event->start < songFrame + count; ++event)
        {
            const auto start = event->start - songFrame;
            strip.startNote (event->pitch, event->velocity, offset + done + (int) start, now + start,
                             now + juce::jmin (event->end - songFrame, untilLoop)); // nothing hangs over the end of a loop
        }

        done += count;
    }

    strip.endNotes (offset, numFrames, position);
}
