// Picking up clips, putting them down and moving them around, several at once and on several tracks.

#include "Song.h"

namespace
{
/** Audio goes on audio tracks. Drums stay with drums, melodies with melodies. */
bool fits (const Track& track, const Song::Clips::Row& row) noexcept
{
    const auto isDrums = [] (const Instrument& instrument) { return instrument.type == Instrument::Type::drums; };

    if (track.isBus())
        return false;

    return row.noteClips.empty() ? ! track.isInstrument() : track.isInstrument() && isDrums (track.instrument) == isDrums (row.instrument);
}
}

double Song::Clips::getEnd (int repeats) const noexcept
{
    const bool hasNotes = std::any_of (rows.begin(), rows.end(), [] (const auto& row) { return ! row.noteClips.empty(); });

    if (beats.tempos.empty() || ! hasNotes)
        return start + length * repeats;

    const double first = beats.toBeats (start);
    return beats.toSeconds (first + (beats.toBeats (start + length) - first) * repeats);
}

Clip Song::place (const Clips& clips, Clip clip, double time) const
{
    if (clips.beats.tempos.empty() && tempos.empty())
    {
        // Everything keeps its place in the bar. Only what follows the tempo gets longer or shorter.
        if (const double factor = clips.beats.bpm / bpm; ! juce::exactlyEqual (factor, 1.0))
        {
            const double before = clip.start;

            if (clip.followsTempo)
                clip.stretchBy (factor, before);

            clip.moveBy (before * factor - before);
        }

        clip.moveBy (time);
        return clip;
    }

    // Recordings alone keep their distances, or a verse would fall apart where the tempo sways.
    if (std::all_of (clips.rows.begin(), clips.rows.end(), [] (const auto& row) { return row.noteClips.empty() && std::none_of (row.clips.begin(), row.clips.end(), [] (const auto& c) { return c.followsTempo; }); }))
    {
        clip.moveBy (time);
        return clip;
    }

    const double shift = toBeats (time) - clips.beats.toBeats (clips.start);
    const auto move = [&] (double t) { return toSeconds (clips.beats.toBeats (t) + shift); };
    clip.moveBy (clips.start);

    if (! clip.followsTempo)
    {
        clip.moveBy (move (clip.start) - clip.start);
        return clip;
    }

    std::vector<double> breaks;

    for (const auto& tempo : clips.beats.tempos)
        breaks.push_back (clips.beats.toSeconds (tempo.beat));

    for (const auto& tempo : tempos)
        breaks.push_back (clips.beats.toSeconds (tempo.beat - shift));

    retime (clip, move, breaks);
    return clip;
}

Song::Clips Song::copyClips (const std::set<juce::int64>& ids) const
{
    Clips copy;
    copy.beats = *this;
    double from = 1.0e12, to = 0.0;

    for (size_t i = 0; i < tracks.size(); ++i)
    {
        const auto& track = tracks[i];
        Clips::Row row;

        for (const auto& clip : track.clips)
            if (ids.count (clip.id) > 0)
            {
                row.clips.push_back (clip);
                from = juce::jmin (from, clip.start);
                to = juce::jmax (to, clip.end);
            }

        for (const auto& clip : track.noteClips)
            if (ids.count (clip.id) > 0)
            {
                row.noteClips.push_back (clip);
                from = juce::jmin (from, toSeconds (clip.start));
                to = juce::jmax (to, toSeconds (clip.end));
            }

        if (row.clips.empty() && row.noteClips.empty())
            continue;

        row.trackID = track.id;
        row.trackName = track.name;
        row.instrument = track.instrument;
        row.index = (int) i;
        copy.rows.push_back (std::move (row));
    }

    for (auto& row : copy.rows)
    {
        for (auto& clip : row.clips)
            clip.moveBy (-from);

        for (auto& clip : row.noteClips)
            clip.moveBy (-toBeats (from));
    }

    copy.start = copy.isEmpty() ? 0.0 : from;
    copy.length = copy.isEmpty() ? 0.0 : to - from;
    return copy;
}

std::set<juce::int64> Song::pasteClips (Clips copy, double time, juce::int64 trackID)
{
    std::set<juce::int64> made, taken;

    if (copy.isEmpty())
        return made;

    const auto indexOf = [this] (juce::int64 id)
    {
        const auto found = std::find_if (tracks.begin(), tracks.end(), [id] (const auto& t) { return t.id == id; });
        return found != tracks.end() ? (int) (found - tracks.begin()) : -1;
    };

    const int top = trackID != 0 ? indexOf (trackID) : -1;

    for (const auto& row : copy.rows)
    {
        const auto isFree = [&] (int index)
        {
            return juce::isPositiveAndBelow (index, (int) tracks.size()) && taken.count (tracks[(size_t) index].id) == 0 && fits (tracks[(size_t) index], row);
        };

        // The same distance from the chosen track as before, or the next one below that fits.
        int target = -1;

        if (top >= 0)
            for (int i = top + row.index - copy.rows.front().index; i < (int) tracks.size() && target < 0; ++i)
                if (isFree (i))
                    target = i;

        if (target < 0 && isFree (indexOf (row.trackID)))
            target = indexOf (row.trackID);

        if (target < 0)
        {
            if (row.instrument.type == Instrument::Type::plugin) // it would be silent without its plugin
                continue;

            auto& track = addTrack (row.trackName);
            track.instrument = row.instrument;
            target = indexOf (track.id);
        }

        auto& track = tracks[(size_t) target];
        taken.insert (track.id);

        for (auto clip : row.clips)
        {
            clip = place (copy, clip, time);
            clip.id = nextID++;
            made.insert (clip.id);
            track.clips.push_back (clip);
        }

        for (auto clip : row.noteClips)
        {
            clip.id = nextID++;
            clip.moveBy (toBeats (time));
            made.insert (clip.id);

            for (auto& note : clip.notes)
                note.id = nextID++;

            track.noteClips.push_back (std::move (clip));
        }
    }

    return made;
}

void Song::moveClips (const Clips& original, double time, int rowsDown)
{
    // All of them change the track, or none.
    for (const auto& row : original.rows)
        if (const int index = row.index + rowsDown; ! juce::isPositiveAndBelow (index, (int) tracks.size()) || ! fits (tracks[(size_t) index], row))
            rowsDown = 0;

    for (const auto& row : original.rows)
    {
        if (! juce::isPositiveAndBelow (row.index + rowsDown, (int) tracks.size()))
            continue;

        auto& target = tracks[(size_t) (row.index + rowsDown)];

        for (auto clip : row.clips)
        {
            Track* owner = nullptr;
            auto* current = findClip (clip.id, &owner);
            clip = place (original, clip, time);

            if (current != nullptr && owner == &target)
                *current = clip;
            else if (current != nullptr)
            {
                removeClip (clip.id);
                target.clips.push_back (clip);
            }
        }

        for (auto clip : row.noteClips)
        {
            Track* owner = nullptr;
            auto* current = findNoteClip (clip.id, &owner);
            clip.moveBy (toBeats (time));

            if (current != nullptr && owner == &target)
                *current = clip;
            else if (current != nullptr)
            {
                removeClip (clip.id);
                target.noteClips.push_back (std::move (clip));
            }
        }
    }
}
