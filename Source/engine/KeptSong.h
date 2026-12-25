#pragma once

#include "Song.h"

#include <memory>

/** A state of the song in the history. Whatever is the same as in its neighbour exists only once, so hundreds of steps of
    a big project take little more memory than one. */
class KeptSong
{
public:
    /** neighbour: a state that is likely to have most things in common, or null. */
    KeptSong (Song, const KeptSong* neighbour);

    Song get() const;

private:
    struct KeptTrack
    {
        std::shared_ptr<const Track> rest;      // without what is listed below
        std::shared_ptr<const std::vector<Clip>> clips;
        std::shared_ptr<const std::vector<Take>> takes;
        std::shared_ptr<const std::vector<NoteClip>> noteClips;
        std::shared_ptr<const std::array<Variant, Track::numVariants>> variants;
        std::shared_ptr<const std::vector<Insert>> inserts;     // a plugin's settings can be megabytes
    };

    static KeptTrack keep (Track&&, const KeptTrack* neighbour);
    static Track build (const KeptTrack&);

    Song rest;                                  // without tracks and master
    std::vector<KeptTrack> tracks;
    KeptTrack master;
};
