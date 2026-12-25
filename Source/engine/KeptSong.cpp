#include "KeptSong.h"

#include <algorithm>

namespace
{
template <typename Type>
std::shared_ptr<const Type> share (Type&& value, const std::shared_ptr<const Type>* same)
{
    return same != nullptr && **same == value ? *same : std::make_shared<const Type> (std::move (value));
}
}

KeptSong::KeptTrack KeptSong::keep (Track&& track, const KeptTrack* neighbour)
{
    KeptTrack kept;
    kept.clips     = share (std::exchange (track.clips, {}),     neighbour != nullptr ? &neighbour->clips : nullptr);
    kept.takes     = share (std::exchange (track.takes, {}),     neighbour != nullptr ? &neighbour->takes : nullptr);
    kept.noteClips = share (std::exchange (track.noteClips, {}), neighbour != nullptr ? &neighbour->noteClips : nullptr);
    kept.variants  = share (std::exchange (track.variants, {}),  neighbour != nullptr ? &neighbour->variants : nullptr);
    kept.inserts   = share (std::exchange (track.inserts, {}),   neighbour != nullptr ? &neighbour->inserts : nullptr);
    kept.rest      = share (std::move (track),                   neighbour != nullptr ? &neighbour->rest : nullptr);
    return kept;
}

Track KeptSong::build (const KeptTrack& kept)
{
    auto track = *kept.rest;
    track.clips = *kept.clips;
    track.takes = *kept.takes;
    track.noteClips = *kept.noteClips;
    track.variants = *kept.variants;
    track.inserts = *kept.inserts;
    return track;
}

KeptSong::KeptSong (Song song, const KeptSong* neighbour)
{
    tracks.reserve (song.tracks.size());

    for (size_t i = 0; i < song.tracks.size(); ++i)
    {
        const KeptTrack* same = nullptr;

        if (neighbour != nullptr)
        {
            // Usually it is still in its place.
            const auto isIt = [&] (const KeptTrack& t) { return t.rest->id == song.tracks[i].id; };
            const auto& others = neighbour->tracks;

            if (i < others.size() && isIt (others[i]))
                same = &others[i];
            else if (const auto found = std::find_if (others.begin(), others.end(), isIt); found != others.end())
                same = &*found;
        }

        tracks.push_back (keep (std::move (song.tracks[i]), same));
    }

    master = keep (std::move (song.master), neighbour != nullptr ? &neighbour->master : nullptr);
    song.tracks.clear();
    song.master = {};
    rest = std::move (song);
}

Song KeptSong::get() const
{
    auto song = rest;
    song.tracks.reserve (tracks.size());

    for (const auto& track : tracks)
        song.tracks.push_back (build (track));

    song.master = build (master);
    return song;
}
