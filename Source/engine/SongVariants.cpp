#include "Song.h"

#include <algorithm>
#include <cmath>

// Up to four patterns that belong to a track. Every clip that plays one of them holds a copy of its own,
// so the rest of the engine does not have to know about them. followVariants() keeps the copies the same.

namespace
{
bool isSame (const std::vector<Note>& a, const std::vector<Note>& b)
{
    return std::equal (a.begin(), a.end(), b.begin(), b.end(), [] (Note x, const Note& y)
    {
        x.id = y.id;
        return x == y;
    });
}

template <typename A, typename B>
bool isSame (const A& a, const B& b)
{
    return juce::exactlyEqual (a.patternLength, b.patternLength) && juce::exactlyEqual (a.swing, b.swing) && isSame (a.notes, b.notes);
}

void put (NoteClip& clip, const Variant& variant, juce::int64& nextID)
{
    clip.patternLength = variant.patternLength;
    clip.swing = variant.swing;
    clip.notes = variant.notes;

    for (auto& note : clip.notes)
        note.id = nextID++;
}

Variant take (const NoteClip& clip)     { return { true, clip.patternLength, clip.swing, clip.notes }; }
}

void Song::followVariants (const Song& before)
{
    for (auto& track : tracks)
    {
        const auto* oldTrack = before.findTrack (track.id);

        if (oldTrack == nullptr || std::none_of (track.noteClips.begin(), track.noteClips.end(), [] (const auto& c) { return c.variant != 0; }))
            continue;

        for (int number = 1; number <= Track::numVariants; ++number)
        {
            auto& variant = track.variants[(size_t) number - 1];
            const NoteClip* source = nullptr;

            for (auto& clip : track.noteClips)
            {
                if (clip.variant != number || (variant.used && isSame (clip, variant)))
                    continue;

                const auto old = std::find_if (oldTrack->noteClips.begin(), oldTrack->noteClips.end(), [&] (const auto& c) { return c.id == clip.id; });

                // Pasted from another track or from an earlier time: it is something of its own.
                if (! variant.used || old == oldTrack->noteClips.end() || old->variant != number)
                    clip.variant = 0;
                else if (source == nullptr && ! isSame (clip, *old))
                    source = &clip;
            }

            if (source != nullptr)
                variant = take (*source);

            if (variant.used)
                for (auto& clip : track.noteClips)
                    if (clip.variant == number && ! isSame (clip, variant))
                        put (clip, variant, nextID);
        }
    }
}

void Song::useVariant (const std::set<juce::int64>& clipIDs, int number)
{
    if (number < 1 || number > Track::numVariants)
        return;

    for (auto& track : tracks)
        for (size_t i = 0; i < track.noteClips.size(); ++i)
        {
            auto& clip = track.noteClips[i];
            auto& wanted = track.variants[(size_t) number - 1];

            if (clipIDs.count (clip.id) == 0 || clip.variant == number)
                continue;

            // What plays now is not lost: it becomes the first free one, everywhere on the track.
            if (clip.variant == 0 && ! clip.notes.empty())
            {
                size_t index = 0;

                while (index < track.variants.size() && track.variants[index].used && ! isSame (clip, track.variants[index]))
                    ++index;

                if (index < track.variants.size())
                {
                    track.variants[index] = take (clip);

                    for (auto& other : track.noteClips)
                        if (other.variant == 0 && isSame (other, track.variants[index]))
                            other.variant = (int) index + 1;
                }
            }

            if (clip.variant == number)
                continue;

            // A new one begins as a copy.
            if (! wanted.used)
                wanted = take (clip);

            put (clip, wanted, nextID);
            clip.variant = number;
        }
}

void Song::copyVariant (juce::int64 trackID, int from, int to)
{
    auto* track = findTrack (trackID);

    if (track == nullptr || from == to || juce::jmin (from, to) < 1 || juce::jmax (from, to) > Track::numVariants || ! track->variants[(size_t) from - 1].used)
        return;

    const auto& variant = track->variants[(size_t) to - 1] = track->variants[(size_t) from - 1];

    for (auto& clip : track->noteClips)
        if (clip.variant == to)
            put (clip, variant, nextID);
}

void Song::clearVariant (juce::int64 trackID, int number)
{
    auto* track = findTrack (trackID);

    if (track == nullptr || number < 1 || number > Track::numVariants || ! track->variants[(size_t) number - 1].used)
        return;

    track->variants[(size_t) number - 1].notes.clear();

    for (auto& clip : track->noteClips)
        if (clip.variant == number)
            clip.notes.clear();
}

void Song::freeVariant (const std::set<juce::int64>& clipIDs)
{
    for (auto& track : tracks)
        for (auto& clip : track.noteClips)
            if (clipIDs.count (clip.id) > 0)
                clip.variant = 0;
}

void Song::removeVariant (juce::int64 trackID, int number)
{
    auto* track = findTrack (trackID);

    if (track == nullptr || number < 1 || number > Track::numVariants)
        return;

    track->variants[(size_t) number - 1] = {};

    for (auto& clip : track->noteClips)
        if (clip.variant == number)
            clip.variant = 0;
}
