#include "SongStream.h"
#include "NoteTools.h"

#include <algorithm>
#include <limits>
#include <tuple>

std::shared_ptr<SourceCache::Source> SourceCache::get (const juce::File& file)
{
    auto& entry = open[file.getFullPathName()];

    if (auto existing = entry.lock())
        return existing;

    auto source = std::make_shared<Source>();
    source->reader.reset (formats.createReaderFor (file));

    if (source->reader == nullptr || source->reader->sampleRate <= 0.0 || source->reader->numChannels == 0)
        source.reset();

    entry = source;
    return source;
}

//==============================================================================
std::vector<NoteEvent> collectNotes (const Track& track, const BeatMap& beats, double rate)
{
    std::vector<PlayedBeat> played;

    for (const auto& clip : track.noteClips)
        addPlayedBeats (clip, played);

    // Swing pushes a note into the one before. That is not meant as a slide, so it does not count.
    std::sort (played.begin(), played.end(), [] (const auto& a, const auto& b) { return std::tie (a.start, a.pitch, b.velocity) < std::tie (b.start, b.pitch, a.velocity); });
    double heldUntil = -1.0, last = -1.0;

    std::vector<NoteEvent> events;
    events.reserve (played.size());
    const auto toFrame = [&] (double beat) { return (juce::int64) std::llround (beats.toSeconds (beat) * rate); };

    for (const auto& note : played)
    {
        NoteEvent event { toFrame (note.start), juce::jmax (toFrame (note.start) + 1, toFrame (note.end)), note.pitch, note.velocity };
        const double written = note.start - note.late;
        event.slide = ! events.empty() && written < heldUntil - 0.01 && written > last + 0.01;
        event.runStart = event.slide ? events.back().runStart : event.start;
        event.runLowest = event.slide ? juce::jmin (events.back().runLowest, event.pitch) : event.pitch;
        heldUntil = juce::jmax (event.slide ? heldUntil : 0.0, note.end - note.late);
        last = written;
        event.written = event.start;
        events.push_back (event);
    }

    bool moved = false;

    for (auto& event : events)
        if (const auto distance = (juce::int64) std::llround (track.getPocket (event.pitch) * rate); distance != 0)
        {
            event.start += distance;
            event.end += distance;
            event.runStart += distance;
            moved = true;
        }

    if (moved)
        std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });

    return events;
}

//==============================================================================
namespace
{
bool hasAny (const WheelCurves& wheels)     { return std::any_of (wheels.begin(), wheels.end(), [] (const auto& w) { return ! w.isEmpty(); }); }
}

NotePlayer::NotePlayer (const PlayableInstrument& i, std::vector<NoteEvent> e, const WheelCurves& w, double seconds)
    : instrument (i), events (std::move (e)), wheels (w), late (seconds), usesWheels (hasAny (w))
{
    for (const auto& event : events)
        if (! event.elsewhere)
            end = juce::jmax (end, getEnd (event));
}

juce::int64 NotePlayer::getEnd (const NoteEvent& event) const noexcept
{
    const auto length = instrument.getDuration (event.runLowest, event.end - event.start);

    // A sample that is bent down takes longer.
    return event.start + (usesWheels ? (juce::int64) std::ceil ((double) length * std::pow (2.0, Voice::lowest / 12.0)) : length);
}

void NotePlayer::setNextEvent (juce::int64 frame)
{
    nextEvent = (size_t) (std::lower_bound (events.begin(), events.end(), frame, [] (const auto& e, auto f) { return e.start < f; }) - events.begin());
}

void NotePlayer::startSeek (juce::int64 frame)
{
    auto from = frame;

    looped = false;

    for (const auto& event : events)
        if (! event.elsewhere && ! event.notFirst && event.start < frame && getEnd (event) > frame)
            from = juce::jmin (from, instrument.glides() ? event.runStart : event.start);

    voices.clear();
    setNextEvent (from);
    seekPosition = from;
    seekTarget = frame;
}

bool NotePlayer::continueSeek()
{
    if (seekPosition < seekTarget)
    {
        std::array<float, 2048> nowhere {};
        const int numFrames = (int) juce::jmin ((juce::int64) nowhere.size(), seekTarget - seekPosition);
        render (seekPosition, nowhere.data(), nowhere.data(), numFrames);
        seekPosition += numFrames;
    }

    return seekPosition >= seekTarget;
}

void NotePlayer::loopTo (juce::int64 frame)
{
    for (auto& active : voices)
    {
        active.voice.release();
        active.keys.clear();
    }

    setNextEvent (frame);
    looped = true;
}

void NotePlayer::render (juce::int64 songFrame, float* left, float* right, int numFrames)
{
    for (int done = 0; done < numFrames;)
    {
        const auto now = songFrame + done;

        for (; nextEvent < events.size() && events[nextEvent].start <= now; ++nextEvent)
        {
            const auto& event = events[nextEvent];

            if (looped ? event.onlyFirst : event.notFirst && event.start < seekTarget)
                continue;

            const int group = instrument.getGroup (event.pitch);

            if (event.slide && instrument.glides())
            {
                const auto held = std::find_if (voices.begin(), voices.end(), [&] (const auto& v) { return v.voice.canSlideTo (event.pitch); });

                if (held != voices.end())
                {
                    held->voice.slideTo (event.pitch);
                    held->keys.emplace_back (event.end, event.pitch);
                    continue;
                }
            }

            for (auto& active : voices)
                if (group != 0 && active.voice.getGroup() == group)
                    active.voice.choke();

            if (event.elsewhere)
                continue;

            // Voice stealing: respect instrument.maxVoices (prefer oldest released, else oldest active)
            if (instrument.maxVoices > 0)
            {
                int liveCount = 0;
                ActiveVoice* bestReleased = nullptr;
                ActiveVoice* bestActive = nullptr;
                for (auto& v : voices)
                {
                    if (! v.voice.isActive() || v.voice.isChoking())
                        continue;
                    ++liveCount;
                    if (v.voice.isReleased())
                    {
                        if (bestReleased == nullptr || v.voice.getAge() > bestReleased->voice.getAge())
                            bestReleased = &v;
                    }
                    else if (bestActive == nullptr || v.voice.getAge() > bestActive->voice.getAge())
                    {
                        bestActive = &v;
                    }
                }
                if (liveCount >= instrument.maxVoices)
                {
                    if (auto* victim = bestReleased != nullptr ? bestReleased : bestActive)
                        victim->voice.choke();
                }
            }

            auto& active = voices.emplace_back();
            active.voice.start (instrument, event.pitch, event.velocity);

            if (usesWheels)
                active.voice.follow (&wheels, (double) now / instrument.rate - late);

            active.keys.emplace_back (event.end, event.pitch);
        }

        // Up to the next note-on or note-off
        auto until = songFrame + numFrames;

        if (nextEvent < events.size())
            until = juce::jmin (until, events[nextEvent].start);

        for (auto& active : voices)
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

        for (auto& active : voices)
            active.voice.render (left + done, right + done, count);

        std::erase_if (voices, [] (const auto& active) { return ! active.voice.isActive(); });
        done += count;
    }
}

//==============================================================================
/** What one track plays, decoded ahead into a ring. Several streams can read from it, each at its own position. */
struct SongStream::TrackStream
{
    TrackStream (juce::int64 track, juce::int64 channelID, int ringSize, juce::int64 startFrame, juce::int64 endFrame)
        : owner (track), channel (channelID), start (startFrame), end (endFrame), writeFrame (startFrame), ring (2, ringSize)
    {
        ring.clear();
    }

    const juce::int64 owner, channel;   // ids: the track it belongs to, and the one it is heard on. Different for pads with a channel of their own
    const juce::int64 start, end;       // positions, there is silence from end on
    std::vector<ClipSource> clips;

    // Instrument tracks
    std::shared_ptr<const PlayableInstrument> instrument;
    std::unique_ptr<NotePlayer> notes;

    // Frame n is at n % size. The disk thread writes only over what every reader has behind it.
    std::atomic<juce::int64> writeFrame;
    juce::AudioBuffer<float> ring;
    std::vector<const SongStream*> readers;     // disk thread

    int getSize() const noexcept                { return ring.getNumSamples(); }
    int toIndex (juce::int64 frame) const noexcept  { const int rest = (int) (frame % getSize()); return rest < 0 ? rest + getSize() : rest; } // a count-in is negative
    bool isComplete() const noexcept            { return writeFrame.load (std::memory_order_acquire) >= end; }

    /** Frames that are ready from there on. */
    juce::int64 getReserve (juce::int64 position) const noexcept    { return writeFrame.load (std::memory_order_acquire) - position; }

    /** True if everything from there on that was decoded is still in the ring. */
    bool stillHas (juce::int64 position) const noexcept
    {
        return position >= start && position >= writeFrame.load (std::memory_order_relaxed) - getSize();
    }

    bool hasRoom (int numFrames) const noexcept
    {
        const auto written = writeFrame.load (std::memory_order_relaxed);
        return std::all_of (readers.begin(), readers.end(), [&] (const auto* reader)
        {
            return written + numFrames - reader->position.load (std::memory_order_acquire) <= getSize();
        });
    }

    /** Calls copy (index in the ring, index in the block, count) for one or two pieces. */
    template <typename Copy>
    void forEachPiece (juce::int64 frame, int numFrames, Copy&& copy) const
    {
        const int index = toIndex (frame), first = juce::jmin (numFrames, getSize() - index);
        copy (index, 0, first);

        if (first < numFrames)
            copy (0, first, numFrames - first);
    }

    bool canDeliver (juce::int64 position, int numFrames) const noexcept
    {
        return getReserve (position) >= juce::jmin ((juce::int64) numFrames, end - position);
    }
};

//==============================================================================
SongStream::SongStream (std::shared_ptr<const Song> newSong, const Strips& channelStrips, SourceCache& cache, double outputRate,
                        juce::int64 startSongFrame, juce::int64 firstPosition, juce::int64 streamID, bool continuesPrevious,
                        const std::vector<std::unique_ptr<SongStream>>& older)
    : wholeSong (std::move (newSong)), beats (*wholeSong), rate (outputRate), id (streamID), continues (continuesPrevious), strips (channelStrips),
      startSong (startSongFrame), startPosition (firstPosition), position (firstPosition)
{
    const auto& song = *wholeSong;
    jassert (strips.size() == song.tracks.size());
    const auto toFrame = [this] (double seconds) { return (juce::int64) std::llround (seconds * rate); };

    loopStart = toFrame (song.punchIn);
    loopEnd = toFrame (song.punchOut);
    looping = song.hasLoop() && startSong < loopEnd; // behind the loop, the song just carries on
    const auto forever = std::numeric_limits<juce::int64>::max() / 4;
    const auto toPosition = [this] (juce::int64 songFrame) { return songFrame - startSong + startPosition; };

    std::map<double, std::shared_ptr<const Resampler>> resamplers;
    const auto similar = std::find_if (older.rbegin(), older.rend(), [this] (const auto& other) { return runsLike (*other); });
    const int ringSize = juce::jmax (chunkSize * 4, (int) (rate * 2.0));

    for (size_t i = 0; i < song.tracks.size(); ++i)
    {
        if (similar != older.rend() && shareTrack (i, **similar))
            continue;

        auto& songEnd = trackEnds[song.tracks[i].id];
        std::vector<ClipSource> clips;
        std::vector<std::pair<const Clip*, std::shared_ptr<Stretcher>>> stretched;
        juce::int64 trackEnd = 0;
        std::vector<Clip> frozen;

        if (song.tracks[i].isFrozen())
        {
            auto& whole = frozen.emplace_back();
            whole.file = song.tracks[i].frozen;
            whole.fileLength = whole.end = song.tracks[i].frozenLength;
        }

        std::vector<Clip> moved;

        if (const double pocket = song.tracks[i].pocket / 1000.0; ! song.tracks[i].isFrozen() && std::abs (pocket) > 1.0e-6)
            for (auto clip : song.tracks[i].clips)
            {
                clip.moveBy (pocket);
                moved.push_back (std::move (clip));
            }

        const auto& trackClips = song.tracks[i].isFrozen() ? frozen : moved.empty() ? song.tracks[i].clips : moved;

        for (const auto& clip : trackClips)
        {
            ClipSource c { nullptr, nullptr, nullptr, toFrame (clip.fileStart), toFrame (clip.start), toFrame (clip.end),
                           toFrame (clip.fadeIn), toFrame (clip.fadeOut), clip.fadeInCurve, clip.fadeOutCurve,
                           juce::Decibels::decibelsToGain (clip.gain, -100.0f) * (clip.inverted ? -1.0f : 1.0f), clip.reversed ? toFrame (clip.fileLength / clip.stretch) : 0 };
            songEnd = juce::jmax (songEnd, c.end);

            for (const auto& point : clip.gainCurve.points)
                c.gainCurve.points.push_back ({ (clip.toTime (point.time) - clip.fileStart) * rate, point.value });

            if (clip.reversed)
                std::reverse (c.gainCurve.points.begin(), c.gainCurve.points.end());

            // Where a clip was cut, the wave may stand anywhere. A tiny fade keeps that from clicking, unless the sound goes on
            // in the next clip. The start and the end of a file are left as they are.
            const auto goesOn = [&] (bool atStart)
            {
                return std::any_of (trackClips.begin(), trackClips.end(), [&] (const auto& other)
                {
                    return ! other.muted && other.soundsLike (clip)
                            && std::abs (atStart ? other.end - clip.start : other.start - clip.end) < 1.0e-6
                            && juce::exactlyEqual (atStart ? other.fadeOut : other.fadeIn, 0.0);
                });
            };

            if (c.fadeIn == 0 && c.start > c.fileStart && ! goesOn (true))
                c.fadeIn = juce::jmin (toFrame (0.001), (c.end - c.start) / 4);

            if (c.fadeOut == 0 && clip.end < clip.fileStart + clip.fileLength - 1.0e-6 && ! goesOn (false))
                c.fadeOut = juce::jmin (toFrame (0.003), (c.end - c.start) / 4);

            if (clip.muted || (c.end <= startSong && ! looping))
                continue;

            c.source = cache.get (clip.file);

            if (c.source == nullptr)
            {
                incomplete.insert (song.tracks[i].id);
                continue;
            }

            const double fileRate = c.source->reader->sampleRate;
            auto& resampler = resamplers[fileRate];

            if (resampler == nullptr)
                resampler = std::make_shared<const Resampler> (fileRate, rate);

            c.resampler = resampler;

            if (! juce::exactlyEqual (clip.stretch, 1.0) || ! juce::exactlyEqual (clip.pitch, 0.0f) || ! clip.warp.empty())
            {
                const auto same = std::find_if (stretched.begin(), stretched.end(), [&] (const auto& other)
                {
                    return other.first->hasSameSource (clip) && juce::exactlyEqual (other.first->pitch, clip.pitch);
                });

                // Which frame of the clip is which one of the file, in the direction it plays
                std::vector<Stretcher::Anchor> anchors { { 0.0, 0.0 } };
                const double fileFrames = clip.getFileLength() * rate;

                for (size_t k = 0; k < clip.warp.size(); ++k)
                {
                    const auto& p = clip.warp[clip.reversed ? clip.warp.size() - 1 - k : k];
                    const auto turn = [&] (double seconds) { return clip.reversed ? fileFrames - seconds * rate : seconds * rate; };
                    anchors.push_back ({ turn (p.place) * clip.stretch, turn (p.file) });
                }

                anchors.push_back ({ fileFrames * clip.stretch, fileFrames });

                for (size_t k = 1; k < anchors.size() && juce::exactlyEqual (clip.pitch, 0.0f); ++k)
                {
                    const auto &a = anchors[k - 1], &b = anchors[k];

                    if (std::abs ((b.output - a.output) - (b.input - a.input)) > 0.01)
                        continue;

                    const ClipSource::Untouched part { (juce::int64) std::llround (a.output), (juce::int64) std::llround (b.output), (juce::int64) std::llround (a.input - a.output) };

                    if (! c.untouched.empty() && c.untouched.back().end == part.start && c.untouched.back().shift == part.shift)
                        c.untouched.back().end = part.end;
                    else
                        c.untouched.push_back (part);
                }

                std::erase_if (c.untouched, [&] (const auto& part) { return part.end - part.start < toFrame (0.03); }); // not worth the change

                c.stretcher = same != stretched.end() ? same->second : std::make_shared<Stretcher> (rate, std::move (anchors), clip.pitch);

                if (same == stretched.end())
                    stretched.emplace_back (&clip, c.stretcher);
            }

            trackEnd = juce::jmax (trackEnd, c.end);
            clips.push_back (std::move (c));
        }

        std::shared_ptr<const PlayableInstrument> instrument;
        std::unique_ptr<NotePlayer> notes;

        if (song.tracks[i].isFrozen())
        {
            // Its notes are in the file already.
        }
        else if (song.tracks[i].playsPlugin())
        {
            midiTracks.push_back ({ strips[i], keepEarlyNotes (collectNotes (song.tracks[i], song, rate)), song.tracks[i].wheels, song.tracks[i].pocket / 1000.0 });

            for (const auto& clip : song.tracks[i].noteClips)
                songEnd = juce::jmax (songEnd, toFrame (song.toSeconds (clip.end)));
        }
        else if (! song.tracks[i].noteClips.empty())
        {
            instrument = std::make_shared<const PlayableInstrument> (song.tracks[i].instrument, rate, song.bpm);
            auto own = keepEarlyNotes (collectNotes (song.tracks[i], song, rate));

            for (auto& event : own)
                event.elsewhere = song.tracks[i].instrument.type == Instrument::Type::drums && song.findPadChannel (song.tracks[i].id, event.pitch - Instrument::firstPadNote) != nullptr;

            notes = std::make_unique<NotePlayer> (*instrument, std::move (own), song.tracks[i].wheels, song.tracks[i].pocket / 1000.0);

            for (const auto& clip : song.tracks[i].noteClips)
                songEnd = juce::jmax (songEnd, toFrame (song.toSeconds (clip.end)));

            trackEnd = juce::jmax (trackEnd, notes->getEnd());
            songEnd = juce::jmax (songEnd, trackEnd);
        }

        std::vector<NoteEvent> events;

        // Pads with a channel of their own are played apart, everything else by the track itself.
        if (const auto& track = song.tracks[i]; track.instrument.type == Instrument::Type::drums && ! track.noteClips.empty())
            for (size_t k = 0; k < song.tracks.size(); ++k)
            {
                const auto& channel = song.tracks[k];

                if (channel.role != Track::Role::pads || channel.output != track.id)
                    continue;

                if (events.empty())
                    events = keepEarlyNotes (collectNotes (track, song, rate));

                auto own = events;

                for (auto& event : own)
                    event.elsewhere = song.findPadChannel (track.id, event.pitch - Instrument::firstPadNote) != &channel;

                if (std::all_of (own.begin(), own.end(), [] (const auto& e) { return e.elsewhere; }))
                    continue;

                if (instrument == nullptr) // frozen
                    instrument = std::make_shared<const PlayableInstrument> (track.instrument, rate, song.bpm);

                auto player = std::make_unique<NotePlayer> (*instrument, std::move (own));
                const auto partEnd = player->getEnd();
                songEnd = juce::jmax (songEnd, partEnd);

                if (partEnd <= startSong && ! looping)
                    continue;

                auto part = std::make_shared<TrackStream> (track.id, channel.id, ringSize, startPosition, looping ? forever : toPosition (partEnd));
                part->instrument = instrument;
                part->notes = std::move (player);
                part->notes->startSeek (startSong);
                addReader (std::move (part), strips[k]);
            }

        if (clips.empty() && (notes == nullptr || (trackEnd <= startSong && ! looping)))
            continue;

        const auto trackID = song.tracks[i].id;
        auto track = std::make_shared<TrackStream> (trackID, trackID, ringSize, startPosition, looping ? forever : toPosition (trackEnd));
        track->clips = std::move (clips);
        track->instrument = std::move (instrument);
        track->notes = std::move (notes);

        if (track->notes != nullptr)
            track->notes->startSeek (startSong);

        addReader (std::move (track), strips[i]);
    }

    for (const auto& [track, last] : trackEnds)
        end = juce::jmax (end, last);

    end = looping ? forever : toPosition (end);
}

SongStream::~SongStream()
{
    for (auto& reader : tracks)
        std::erase (reader.track->readers, this);
}

void SongStream::addReader (std::shared_ptr<TrackStream> track, std::shared_ptr<ChannelStrip> strip)
{
    track->readers.push_back (this);
    tracks.push_back ({ std::move (track), std::move (strip) });
}

bool SongStream::runsLike (const SongStream& other) const
{
    return juce::exactlyEqual (rate, other.rate) && looping == other.looping && (! looping || (loopStart == other.loopStart && loopEnd == other.loopEnd))
            && startPosition >= other.startPosition && other.toSongFrame (startPosition) == startSong && beats == other.beats
            && (continues || (! other.continues && startPosition == other.startPosition)); // a jump begins with notes that would come too early
}

bool SongStream::shareTrack (size_t index, const SongStream& other)
{
    const auto& track = wholeSong->tracks[index];
    const auto* before = other.wholeSong->findTrack (track.id);

    if (before == nullptr || ! track.isPlayedLike (*before) || other.incomplete.count (track.id) > 0)
        return false;

    // Which pads go through a channel of their own
    const auto getPadChannels = [&track] (const Song& s)
    {
        std::vector<std::pair<juce::int64, int>> channels;

        for (const auto& t : s.tracks)
            if (t.role == Track::Role::pads && t.output == track.id)
                channels.emplace_back (t.id, t.pads);

        return channels;
    };

    if (track.playsPlugin() || getPadChannels (*wholeSong) != getPadChannels (*other.wholeSong))
        return false;

    std::vector<const Reader*> parts;

    for (const auto& reader : other.tracks)
        if (reader.track->owner == track.id)
        {
            if (! reader.track->stillHas (startPosition))
                return false;

            parts.push_back (&reader);
        }

    for (const auto* part : parts)
        for (size_t i = 0; i < wholeSong->tracks.size(); ++i)
            if (wholeSong->tracks[i].id == part->track->channel)
                addReader (part->track, strips[i]);

    trackEnds[track.id] = other.trackEnds.at (track.id);
    return true;
}

std::vector<NoteEvent> SongStream::keepEarlyNotes (std::vector<NoteEvent> events) const
{
    if (std::none_of (events.begin(), events.end(), [] (const auto& e) { return e.start < e.written; }))
        return events;

    std::vector<NoteEvent> added;

    // What belongs behind the loop is not heard in it.
    if (looping)
        std::erase_if (events, [this] (const auto& e) { return e.written >= loopEnd; });

    for (auto& event : events)
    {
        // After an edit while playing, it has been heard already.
        if (! continues && event.written >= startSong && event.start < startSong)
        {
            auto first = event;
            first.start = first.runStart = startSong;
            first.end = juce::jmax (first.end, startSong + 1);
            first.onlyFirst = true;
            event.notFirst = true;
            added.push_back (first);
        }

        if (looping && event.written >= loopStart && event.start < loopStart)
        {
            const auto length = loopEnd - loopStart;
            auto next = event;
            next.notFirst = false;
            next.start += length;
            next.end += length;
            next.runStart += length;
            added.push_back (next);
        }
    }

    events.insert (events.end(), added.begin(), added.end());
    std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
    return events;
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

//==============================================================================
void SongStream::decode (const ClipSource& clip, juce::int64 fileFrame, float* const* output, int numFrames, Scratch& use) const
{
    if (clip.reversedLength == 0)
    {
        decodeForwards (clip, fileFrame, output, numFrames, use);
        return;
    }

    decodeForwards (clip, clip.reversedLength - fileFrame - numFrames, output, numFrames, use);

    for (int channel = 0; channel < 2; ++channel)
        std::reverse (output[channel], output[channel] + numFrames);
}

void SongStream::decodeForwards (const ClipSource& clip, juce::int64 fileFrame, float* const* output, int numFrames, Scratch& use) const
{
    // JUCE clears whatever lies before the start or after the end of the file, and copies
    // a mono file to both channels.
    const auto& resampler = *clip.resampler;
    const auto read = [&clip] (juce::AudioBuffer<float>& target, int count, juce::int64 frame)
    {
        const std::lock_guard lock (clip.source->lock);
        clip.source->reader->read (&target, 0, count, frame, true, true);
    };

    for (int done = 0; done < numFrames;)
    {
        const auto frame = fileFrame + done;
        const int count = juce::jmin (chunkSize, numFrames - done);
        float* const out[] { output[0] + done, output[1] + done };
        done += count;

        if (resampler.isPassThrough())
        {
            juce::AudioBuffer<float> target (out, 2, count);
            read (target, count, frame);
            continue;
        }

        const int half = resampler.getHalfWidth();
        const auto sourceStart = (juce::int64) std::floor (resampler.toSourcePosition (frame)) - half;
        const auto sourceEnd   = (juce::int64) std::floor (resampler.toSourcePosition (frame + count - 1)) + half + 1;
        auto& source = use.source;
        source.setSize (2, juce::jmax (source.getNumSamples(), (int) (sourceEnd - sourceStart)), false, false, true);
        read (source, (int) (sourceEnd - sourceStart), sourceStart);

        for (int i = 0; i < count; ++i)
            std::tie (out[0][i], out[1][i]) = resampler.interpolate (source.getReadPointer (0), source.getReadPointer (1), sourceStart,
                                                                     resampler.toSourcePosition (frame + i));
    }
}

void SongStream::render (TrackStream& track, juce::int64 from, int numFrames, Scratch& use) const
{
    auto& chunk = use.chunk;
    chunk.clear (0, numFrames);

    for (int done = 0; done < numFrames;)
    {
        const auto songFrame = toSongFrame (from + done);
        const int count = (int) juce::jmin ((juce::int64) (numFrames - done), getFramesToLoopEnd (from + done));

        if (track.notes != nullptr && looping && songFrame == loopStart && from + done != track.start)
            track.notes->loopTo (loopStart);

        renderClips (track, songFrame, done, count, use);

        if (track.notes != nullptr)
            track.notes->render (songFrame, chunk.getWritePointer (0, done), chunk.getWritePointer (1, done), count);

        done += count;
    }
}

void SongStream::renderWarped (const ClipSource& clip, juce::int64 frame, float* const* output, int numFrames, Scratch& use) const
{
    auto& blendChunk = use.blend;
    using Untouched = ClipSource::Untouched;
    const Stretcher::Read read = [&] (float* const* out, juce::int64 from, int count) { decode (clip, from, out, count, use); };

    for (int done = 0; done < numFrames;)
    {
        const auto at = frame + done;
        float* const out[] { output[0] + done, output[1] + done };
        const auto next = std::upper_bound (clip.untouched.begin(), clip.untouched.end(), at, [] (juce::int64 f, const auto& part) { return f < part.end; });
        const Untouched* right = next == clip.untouched.end() ? nullptr : &*next;

        if (right != nullptr && right->start <= at)
        {
            const int count = (int) juce::jmin ((juce::int64) (numFrames - done), right->end - at);
            decode (clip, at + right->shift, out, count, use);
            done += count;
            continue;
        }

        const Untouched* left = next == clip.untouched.begin() ? nullptr : &*(next - 1);
        const int count = right == nullptr ? numFrames - done : (int) juce::jmin ((juce::int64) (numFrames - done), right->start - at);
        clip.stretcher->render (at, out, count, read);
        done += count;

        // The file itself goes on for a moment at both ends and blends with the stretched sound. At the start both are
        // still in step, at the end they may not be.
        const auto blend = [&] (const Untouched& part, juce::int64 from, juce::int64 to, bool goesOut)
        {
            const auto first = juce::jmax (at, from);
            const int frames = (int) (juce::jmin (at + count, to) - first);

            if (frames <= 0)
                return;

            decode (clip, first + part.shift, blendChunk.getArrayOfWritePointers(), frames, use);

            for (int i = 0; i < frames; ++i)
            {
                const float along = ((float) (first - from + i) + 0.5f) / (float) (to - from);
                const float direct = goesOut ? 1.0f - along : std::sqrt (along), other = goesOut ? along : std::sqrt (1.0f - along);

                for (int channel = 0; channel < 2; ++channel)
                {
                    float& sample = out[channel][first - at + i];
                    sample = sample * other + blendChunk.getSample (channel, i) * direct;
                }
            }
        };

        const auto length = (juce::int64) std::llround (rate * 0.01), room = left != nullptr && right != nullptr ? (right->start - left->end) / 2 : length;

        if (left != nullptr)
            blend (*left, left->end, left->end + juce::jmin (length, room), true);

        if (right != nullptr)
            blend (*right, right->start - juce::jmin (length, room), right->start, false);
    }
}

void SongStream::renderClips (TrackStream& track, juce::int64 from, int offset, int numFrames, Scratch& use) const
{
    auto &chunk = use.chunk, &clipChunk = use.clip;

    for (const auto& clip : track.clips)
    {
        const auto first = juce::jmax (from, clip.start);
        const int count = (int) (juce::jmin (from + numFrames, clip.end) - first);

        if (count <= 0)
            continue;

        if (clip.stretcher != nullptr)
            renderWarped (clip, first - clip.fileStart, clipChunk.getArrayOfWritePointers(), count, use);
        else
            decode (clip, first - clip.fileStart, clipChunk.getArrayOfWritePointers(), count, use);

        const bool fading = first < clip.start + clip.fadeIn || first + count > clip.end - clip.fadeOut;

        // The line in short straight pieces that always start at the same places, whatever is asked for
        for (int done = 0; done < count && ! clip.gainCurve.isEmpty();)
        {
            constexpr int step = 32;
            const auto frame = first + done - clip.fileStart, stepStart = frame - ((frame % step) + step) % step;
            const int frames = (int) juce::jmin ((juce::int64) (count - done), stepStart + step - frame);
            const auto getGain = [&] (juce::int64 at)
            {
                const float line = clip.gainCurve.getValue ((double) at, 0.0f);
                return line <= Clip::lowestLineGain ? 0.0f : juce::Decibels::decibelsToGain (line, -200.0f);
            };
            const float gain = getGain (stepStart), slope = (getGain (stepStart + step) - gain) / (float) step;

            for (int channel = 0; channel < 2; ++channel)
                for (int i = 0; i < frames; ++i)
                    clipChunk.getWritePointer (channel, done)[i] *= gain + slope * (float) (frame - stepStart + i);

            done += frames;
        }

        for (int channel = 0; channel < 2; ++channel)
        {
            float* samples = clipChunk.getWritePointer (channel);

            if (fading)
            {
                for (int i = 0; i < count; ++i)
                {
                    const auto frame = first + i;

                    if (frame < clip.start + clip.fadeIn)
                        samples[i] *= Clip::getFadeGain (((float) (frame - clip.start) + 0.5f) / (float) clip.fadeIn, clip.fadeInCurve);

                    if (frame >= clip.end - clip.fadeOut)
                        samples[i] *= Clip::getFadeGain (((float) (clip.end - frame) - 0.5f) / (float) clip.fadeOut, clip.fadeOutCurve);
                }
            }

            chunk.addFrom (channel, offset + (int) (first - from), samples, count, clip.gain);
        }
    }
}

bool SongStream::fillNextChunk (ParallelLoop& loop)
{
    std::vector<TrackStream*> due;

    for (auto& reader : tracks)
        if (auto& track = *reader.track; ! track.isComplete() && track.hasRoom (chunkSize))
            due.push_back (&track);

    scratch.resize (juce::jmax (scratch.size(), (size_t) loop.getNumWorkers()));

    loop.run ((int) due.size(), [&] (int index, int worker)
    {
        auto& track = *due[(size_t) index];

        if (track.notes != nullptr && ! track.notes->continueSeek())
            return;

        const auto from = track.writeFrame.load (std::memory_order_relaxed);
        const int numFrames = (int) juce::jmin ((juce::int64) chunkSize, track.end - from);
        auto& use = scratch[(size_t) worker];
        render (track, from, numFrames, use);

        track.forEachPiece (from, numFrames, [&] (int inRing, int inChunk, int count)
        {
            for (int channel = 0; channel < 2; ++channel)
                track.ring.copyFrom (channel, inRing, use.chunk, channel, inChunk, count);
        });

        track.writeFrame.store (from + numFrames, std::memory_order_release);
    });

    return ! due.empty();
}

bool SongStream::isPrimed() const noexcept     { return hasReserve (0.25); }

bool SongStream::hasReserve (double seconds) const noexcept
{
    const auto now = position.load (std::memory_order_acquire);

    for (const auto& [track, strip, open] : tracks)
        if (! track->isComplete() && track->getReserve (now) < juce::jmin (track->getSize() / 2, (int) (rate * seconds)))
            return false;

    return true;
}

//==============================================================================
void SongStream::skipTo (juce::int64 frame) noexcept
{
    position.store (juce::jmax (getPosition(), frame), std::memory_order_release);
}

bool SongStream::canDeliver (int numFrames) const noexcept
{
    for (const auto& reader : tracks)
        if (! reader.track->canDeliver (getPosition(), numFrames))
            return false;

    return true;
}

bool SongStream::addTo (int offset, int numFrames, float startGain, float endGain, bool withMidi) noexcept
{
    jassert (offset + numFrames <= ChannelStrip::blockSize);
    const float fadeStep = numFrames > 0 ? (endGain - startGain) / (float) numFrames : 0.0f;
    const auto now = getPosition();
    bool complete = true;

    for (auto& reader : tracks)
    {
        const auto& track = *reader.track;

        if (now >= track.end)
            continue;

        complete = track.canDeliver (now, numFrames) && complete;
        const int ready = (int) juce::jmin ((juce::int64) numFrames, track.getReserve (now));

        if (ready <= 0)
            continue;

        // Solo on a pad channel closes the rest of the drum track, softly.
        const float opened = reader.strip->direct.load (std::memory_order_relaxed) ? 1.0f : 0.0f, before = reader.open < 0.0f ? opened : reader.open;
        reader.open = opened;
        const float openStep = (opened - before) / (float) juce::jmax (1, numFrames);

        if (! reader.strip->connected.load (std::memory_order_relaxed))
            continue;

        track.forEachPiece (now, ready, [&] (int inRing, int inBlock, int count)
        {
            for (size_t channel = 0; channel < 2; ++channel)
            {
                const float* in = track.ring.getReadPointer ((int) channel, inRing);
                float* out = reader.strip->input[channel].data() + offset + inBlock;

                for (int i = 0; i < count; ++i)
                {
                    const auto along = (float) (inBlock + i);
                    out[i] += in[i] * (startGain + fadeStep * along) * (before + openStep * along);
                }
            }
        });
    }

    if (withMidi)
        for (const auto& track : midiTracks)
            addMidi (track, offset, numFrames);

    position.store (now + numFrames, std::memory_order_release);
    return complete;
}

void SongStream::addMidi (const MidiStream& track, int offset, int numFrames) noexcept
{
    auto& strip = *track.strip;

    if (! strip.connected.load (std::memory_order_relaxed))
        return;

    for (int done = 0; done < numFrames;)
    {
        const auto now = getPosition() + done;
        const auto songFrame = toSongFrame (now), untilLoop = getFramesToLoopEnd (now);
        const int count = (int) juce::jmin ((juce::int64) (numFrames - done), untilLoop);

        for (size_t wheel = 0; wheel < track.wheels.size(); ++wheel)
            if (const auto& curve = track.wheels[wheel]; ! curve.isEmpty())
                for (int i = 0; i < count; i += wheelInterval)
                    strip.setWheel ((int) wheel, curve.getValue ((double) (songFrame + i) / rate - track.late, 0.0f), offset + done + i, true);

        auto event = std::lower_bound (track.events.begin(), track.events.end(), songFrame, [] (const auto& e, auto frame) { return e.start < frame; });

        for (; event != track.events.end() && event->start < songFrame + count; ++event)
        {
            if (event->onlyFirst && now - startPosition >= loopEnd - startSong)
                continue;

            const auto start = event->start - songFrame;
            strip.startNote (event->pitch, event->velocity, offset + done + (int) start, now + start,
                             now + juce::jmin (event->end - songFrame, untilLoop)); // nothing hangs over the end of a loop
        }

        done += count;
    }

    strip.endNotes (offset, numFrames, getPosition());
}
