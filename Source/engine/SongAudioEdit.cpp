// Work on a marked range of an audio track, and the markers that stick to recordings.

#include "Song.h"

namespace
{
constexpr double touching = 0.01;       // so close, two clips belong together
constexpr double endless = 1.0e9;

/** Everything that begins at a time without a pause in between. Growing by length, it takes along whatever would be in the way. */
std::set<juce::int64> findChain (const Track& track, double time, double length)
{
    std::vector<const Clip*> later;

    for (const auto& clip : track.clips)
        if (clip.start >= time - 1.0e-9)
            later.push_back (&clip);

    std::sort (later.begin(), later.end(), [] (const auto* a, const auto* b) { return a->start < b->start; });
    std::set<juce::int64> chain;
    double end = time;

    for (const auto* clip : later)
    {
        if (clip->start > end + juce::jmax (touching, length - 1.0e-9))
            break;

        chain.insert (clip->id);
        end = juce::jmax (end, clip->end);
    }

    return chain;
}

/** Cuts all clips at a time, with short fades. */
void cutClipsAt (Track& track, double time, juce::int64& nextID)
{
    std::vector<Clip> made;

    for (auto& clip : track.clips)
    {
        if (time <= clip.start || time >= clip.end)
            continue;

        auto& right = made.emplace_back (clip);
        right.id = nextID++;
        right.start = time;
        right.setFadeIn (Song::shortFade);
        right.constrain();
        clip.end = time;
        clip.setFadeOut (Song::shortFade);
        clip.constrain();
    }

    track.clips.insert (track.clips.end(), made.begin(), made.end());
}

/** Puts pieces together again that only a cut had parted. */
void healCut (Track& track, double time)
{
    const auto isCut = [&] (double edge) { return std::abs (edge - time) < 1.0e-6; };

    for (size_t i = 0; i < track.clips.size(); ++i)
        for (size_t k = 0; k < track.clips.size(); ++k)
        {
            auto& left = track.clips[i];
            const auto& right = track.clips[k];

            if (i == k || ! isCut (left.end) || ! isCut (right.start) || ! left.soundsLike (right) || left.muted != right.muted || left.followsTempo != right.followsTempo
                 || left.fadeOut > Song::shortFade + 1.0e-9 || right.fadeIn > Song::shortFade + 1.0e-9)
                continue;

            left.end = right.end;
            left.fadeOut = right.fadeOut;
            left.fadeOutCurve = right.fadeOutCurve;
            left.autoFadeOut = right.autoFadeOut;
            left.constrain();
            track.clips.erase (track.clips.begin() + (std::ptrdiff_t) k);
            return;
        }
}
}

//==============================================================================
void Clip::changeGain (double from, double to, float decibels, double longest)
{
    from = juce::jmax (from, start);
    to = juce::jmin (to, end);

    if (to <= from)
        return;

    // Steep ends, inside the range. At the end of a clip they go where nobody hears them.
    const double slope = juce::jmin (longest, (to - from) * 0.25);
    const double first = from <= start + 1.0e-9 ? from - slope : from, last = to >= end - 1.0e-9 ? to + slope : to;
    const auto edges = std::minmax ({ toFileTime (first), toFileTime (last) }), tops = std::minmax ({ toFileTime (first + slope), toFileTime (last - slope) });
    const auto raised = [&] (double time) { return juce::jlimit (lowestLineGain, highestLineGain, gainCurve.getValue (time, 0.0f) + decibels); };
    const Curve::Point a { edges.first, gainCurve.getValue (edges.first, 0.0f) }, b { tops.first, raised (tops.first) },
                       c { tops.second, raised (tops.second) }, d { edges.second, gainCurve.getValue (edges.second, 0.0f) };

    std::erase_if (gainCurve.points, [&] (const auto& p) { return p.time >= a.time && p.time <= d.time && (p.time <= b.time || p.time >= c.time); });

    for (auto& point : gainCurve.points)
        if (point.time > b.time && point.time < c.time)
            point.value = juce::jlimit (lowestLineGain, highestLineGain, point.value + decibels);

    for (const auto& point : { a, b, c, d })
        gainCurve.add (point);
}

//==============================================================================
void Song::closeRange (juce::int64 trackID, double from, double to)
{
    auto* track = findTrack (trackID);

    if (track == nullptr || to <= from)
        return;

    track->eraseRange (from, to, nextID);
    const auto chain = findChain (*track, to, 0.0);
    Clip* left = nullptr;
    Clip* right = nullptr;

    for (auto& clip : track->clips)
    {
        if (chain.count (clip.id) > 0)
        {
            if (std::abs (clip.start - to) < 1.0e-6)
                right = &clip;

            clip.moveBy (from - to);
        }
        else if (std::abs (clip.end - from) < 1.0e-6)
        {
            left = &clip;
        }
    }

    if (left == nullptr || right == nullptr)
        return;

    // Two fades to silence would be heard as a hole. What follows on the left goes on for a moment instead.
    left->end += shortFade;
    left->constrain();

    if (const double overlap = left->end - right->start; overlap > 1.0e-4 && right->getLength() > overlap * 2.0)
    {
        left->fadeOut = right->fadeIn = overlap;
        left->fadeOutCurve = right->fadeInCurve = Clip::equalPower;
        left->autoFadeOut = right->autoFadeIn = true;
    }
}

void Song::insertSilence (juce::int64 trackID, double time, double length)
{
    auto* track = findTrack (trackID);

    if (track == nullptr || length <= 0.0)
        return;

    cutClipsAt (*track, time, nextID);

    for (const auto chain = findChain (*track, time, length); auto& clip : track->clips)
        if (chain.count (clip.id) > 0)
            clip.moveBy (length);
}

void Song::muteRange (juce::int64 trackID, double from, double to)
{
    auto* track = findTrack (trackID);

    if (track == nullptr || to <= from)
        return;

    cutClipsAt (*track, from, nextID);
    cutClipsAt (*track, to, nextID);
    std::set<juce::int64> inside;

    for (const auto& clip : track->clips)
        if (clip.start >= from - 1.0e-9 && clip.end <= to + 1.0e-9)
            inside.insert (clip.id);

    toggleMute (inside);
    healCut (*track, from);
    healCut (*track, to);
}

void Song::trimToRange (juce::int64 trackID, double from, double to)
{
    auto* track = findTrack (trackID);

    if (track == nullptr || to <= from)
        return;

    for (auto& clip : track->clips)
    {
        if (clip.end <= from || clip.start >= to)
            continue;

        if (clip.start < from)
        {
            clip.start = from;
            clip.setFadeIn (shortFade);
        }

        if (clip.end > to)
        {
            clip.end = to;
            clip.setFadeOut (shortFade);
        }

        clip.constrain();
    }
}

void Song::fadeRange (juce::int64 trackID, double from, double to, bool fadesIn)
{
    auto* track = findTrack (trackID);

    if (track == nullptr || to <= from)
        return;

    cutClipsAt (*track, fadesIn ? from : to, nextID);
    Clip* found = nullptr;

    for (auto& clip : track->clips)
        if (clip.start < to - 1.0e-9 && clip.end > from + 1.0e-9 && (found == nullptr || (fadesIn ? clip.start < found->start : clip.end > found->end)))
            found = &clip;

    if (found == nullptr)
        return;

    if (fadesIn)
        found->setFadeIn (juce::jmin (to, found->end) - found->start);
    else
        found->setFadeOut (found->end - juce::jmax (from, found->start));

    found->constrain();
}

void Song::changeGain (juce::int64 trackID, double from, double to, float decibels)
{
    if (auto* track = findTrack (trackID))
        for (auto& clip : track->clips)
            clip.changeGain (from, to, decibels);
}

//==============================================================================
Song::Clips Song::copyClipRange (juce::int64 trackID, double from, double to) const
{
    const auto* track = findTrack (trackID);

    if (track == nullptr || to <= from)
        return {};

    Song part;
    static_cast<BeatMap&> (part) = *this;
    part.tracks = { *track };
    part.tracks[0].noteClips.clear();
    part.tracks[0].eraseRange (-endless, from, part.nextID);
    part.tracks[0].eraseRange (to, endless, part.nextID);
    std::set<juce::int64> ids;

    for (auto& clip : part.tracks[0].clips)
        ids.insert (clip.id);

    auto copy = part.copyClips (ids);

    if (copy.isEmpty())
        return copy;

    // The silence around it belongs to it.
    for (auto& clip : copy.rows[0].clips)
        clip.moveBy (copy.start - from);

    copy.start = from;
    copy.length = to - from;
    return copy;
}

void Song::pasteClipRange (const Clips& clips, double time, juce::int64 trackID, bool makeRoom)
{
    auto* track = findTrack (trackID);

    if (track == nullptr || track->isInstrument() || track->isBus() || clips.isEmpty())
        return;

    if (makeRoom)
        insertSilence (trackID, time, clips.length);
    else
        track->eraseRange (time, time + clips.length, nextID);

    pasteClips (clips, time, trackID);
}

//==============================================================================
void Song::addMarker (const Marker& marker)
{
    const auto isBefore = [] (const Marker& a, const Marker& b) { return a.file == b.file ? a.time < b.time : a.file.getFullPathName() < b.file.getFullPathName(); };
    markers.insert (std::upper_bound (markers.begin(), markers.end(), marker, isBefore), marker);
}

std::vector<std::pair<double, size_t>> Song::findMarkers (const Track& track) const
{
    std::vector<std::pair<double, size_t>> found;

    for (size_t i = 0; i < markers.size(); ++i)
        for (const auto& clip : track.clips)
            if (clip.file == markers[i].file)
                if (const double time = clip.toTime (markers[i].time); time >= clip.start - 1.0e-9 && time <= clip.end + 1.0e-9)
                    found.emplace_back (time, i);

    std::sort (found.begin(), found.end());

    // Right at a cut both sides play it.
    found.erase (std::unique (found.begin(), found.end(), [] (const auto& a, const auto& b) { return a.second == b.second && b.first - a.first < 1.0e-6; }), found.end());
    return found;
}

int Song::splitAtMarkers (juce::int64 trackID, double from, double to)
{
    const auto* track = findTrack (trackID);
    int count = 0;

    if (track == nullptr)
        return 0;

    for (const auto& [time, index] : findMarkers (*track))
    {
        if (time < from || time > to)
            continue;

        std::vector<juce::int64> ids;

        for (const auto& clip : track->clips)
            if (clip.start < time - 1.0e-6 && clip.end > time + 1.0e-6)
                ids.push_back (clip.id);

        for (const auto id : ids)
            count += splitClip (id, time) != 0 ? 1 : 0;
    }

    return count;
}
