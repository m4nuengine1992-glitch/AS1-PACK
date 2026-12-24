#include "Song.h"

#include <algorithm>
#include <cmath>

// Moving whole parts of the song around. Everything on the timeline goes along: audio, takes, patterns
// and automation. The mixer stays as it is.

namespace
{
constexpr double tolerance = 1.0e-3;                    // closer than this is the same place
constexpr double cutFadeIn = 0.001, cutFadeOut = 0.003; // short enough to leave the kick on the one alone

void cutAt (std::vector<Clip>& clips, double time, juce::int64& nextID)
{
    std::vector<Clip> rest;

    for (auto& clip : clips)
    {
        if (time < clip.start + tolerance || time > clip.end - tolerance)
            continue;

        auto right = clip;
        right.id = nextID++;
        right.start = time;
        right.setFadeIn (cutFadeIn);
        right.constrain();
        rest.push_back (right);
        clip.end = time;
        clip.setFadeOut (cutFadeOut);
        clip.constrain();
    }

    clips.insert (clips.end(), rest.begin(), rest.end());
}

/** Heals cuts where both sides ended up next to each other again. */
void join (std::vector<Clip>& clips)
{
    for (size_t i = 0; i < clips.size(); ++i)
        for (size_t k = 0; k < clips.size();)
        {
            auto& a = clips[i];
            const auto& b = clips[k];

            if (k == i || ! b.soundsLike (a) || a.muted != b.muted || std::abs (b.start - a.end) > 1.0e-6
                 || ! juce::approximatelyEqual (a.fadeOut, cutFadeOut) || ! juce::approximatelyEqual (b.fadeIn, cutFadeIn))
            {
                ++k;
                continue;
            }

            a.end = b.end;
            a.fadeOut = b.fadeOut;
            a.fadeOutCurve = b.fadeOutCurve;
            a.autoFadeOut = b.autoFadeOut;
            a.constrain();
            clips.erase (clips.begin() + (std::ptrdiff_t) k);

            if (k < i)
                --i;

            k = 0;
        }
}

void cutAt (std::vector<NoteClip>& clips, double beat, juce::int64& nextID)
{
    std::vector<NoteClip> rest;

    for (auto& clip : clips)
    {
        if (beat < clip.start + tolerance || beat > clip.end - tolerance)
            continue;

        auto right = clip;
        right.id = nextID++;
        right.start = beat;

        for (auto& note : right.notes)
            note.id = nextID++;

        rest.push_back (std::move (right));
        clip.end = beat;
    }

    clips.insert (clips.end(), std::make_move_iterator (rest.begin()), std::make_move_iterator (rest.end()));
}

template <typename AnyClip>
bool isInside (const AnyClip& clip, double from, double to) noexcept
{
    return clip.start > from - tolerance && clip.end < to + tolerance;
}

template <typename AnyClip>
std::vector<AnyClip> copyRange (const std::vector<AnyClip>& clips, double from, double to)
{
    std::vector<AnyClip> result;

    for (auto clip : clips)
        if (isInside (clip, from, to))
        {
            clip.moveBy (-from);
            result.push_back (std::move (clip));
        }

    return result;
}

template <typename AnyClip>
void moveFrom (std::vector<AnyClip>& clips, double from, double distance)
{
    for (auto& clip : clips)
        if (clip.start > from - tolerance)
            clip.moveBy (distance);
}

/** Drops points that change nothing. */
void tidy (Curve& curve)
{
    auto& p = curve.points;
    const auto same = [] (float a, float b) { return std::abs (a - b) < 1.0e-5f; };

    for (size_t i = 1; i + 1 < p.size();)
        if (same (p[i - 1].value, p[i].value) && same (p[i].value, p[i + 1].value))
            p.erase (p.begin() + (std::ptrdiff_t) i);
        else
            ++i;
}

/** The value a moment before and right at a time. They differ where the line jumps. */
std::pair<float, float> getEdge (const Curve& curve, double time)
{
    return { curve.getValue (time - 1.0e-6, 0.0f), curve.getValue (time, 0.0f) };
}

Curve copyRange (const Curve& curve, double from, double to)
{
    Curve result;

    if (curve.isEmpty())
        return result;

    result.points.push_back ({ 0.0, getEdge (curve, from).second });

    for (const auto& point : curve.points)
        if (point.time > from + 1.0e-6 && point.time < to - 1.0e-6)
            result.points.push_back ({ point.time - from, point.value });

    result.points.push_back ({ to - from, getEdge (curve, to).first });
    return result;
}

void insertTime (Curve& curve, double at, double length)
{
    if (curve.isEmpty())
        return;

    const auto [before, after] = getEdge (curve, at);
    std::vector<Curve::Point> points;

    for (const auto& point : curve.points)
        if (point.time < at - 1.0e-6)
            points.push_back (point);

    points.push_back ({ at, before });
    points.push_back ({ at + length, before });
    points.push_back ({ at + length, after });

    for (const auto& point : curve.points)
        if (point.time > at + 1.0e-6)
            points.push_back ({ point.time + length, point.value });

    curve.points = std::move (points);
    tidy (curve);
}

void removeTime (Curve& curve, double from, double to)
{
    if (curve.isEmpty())
        return;

    const auto before = getEdge (curve, from).first, after = getEdge (curve, to).second;
    std::vector<Curve::Point> points;

    for (const auto& point : curve.points)
        if (point.time < from - 1.0e-6)
            points.push_back (point);

    points.push_back ({ from, before });
    points.push_back ({ from, after });

    for (const auto& point : curve.points)
        if (point.time > to + 1.0e-6)
            points.push_back ({ point.time - (to - from), point.value });

    curve.points = std::move (points);
    tidy (curve);
}

/** Into a gap made by insertTime(). */
void paste (Curve& curve, const Curve& piece, double at)
{
    if (curve.isEmpty() || piece.isEmpty())
        return;

    const double to = at + piece.points.back().time;
    const auto before = getEdge (curve, at).first, after = getEdge (curve, to).second;
    std::vector<Curve::Point> points;

    for (const auto& point : curve.points)
        if (point.time < at - 1.0e-6)
            points.push_back (point);

    points.push_back ({ at, before });

    for (const auto& point : piece.points)
        points.push_back ({ point.time + at, point.value });

    points.push_back ({ to, after });

    for (const auto& point : curve.points)
        if (point.time > to + 1.0e-6)
            points.push_back (point);

    curve.points = std::move (points);
    tidy (curve);
}

void forEachCurve (Track& track, const std::function<void (Curve&)>& visit)
{
    visit (track.volumeCurve);
    visit (track.panCurve);

    for (auto& send : track.sends)
        visit (send.automation);

    for (auto& insert : track.inserts)
        for (auto& parameter : insert.automation)
            visit (parameter.curve);
}
}

//==============================================================================
void Song::cutAt (double beat)
{
    const double time = toSeconds (beat);

    for (auto& track : tracks)
    {
        ::cutAt (track.clips, time, nextID);
        ::cutAt (track.noteClips, beat, nextID);

        for (auto& take : track.takes)
            ::cutAt (take.clips, time, nextID);
    }
}

void Song::healCuts()
{
    for (auto& track : tracks)
    {
        join (track.clips);

        for (auto& take : track.takes)
            join (take.clips);
    }
}

Song::Part Song::copyPart (double fromBeat, double toBeat) const
{
    auto cut = *this;
    cut.cutAt (fromBeat);
    cut.cutAt (toBeat);
    const double from = toSeconds (fromBeat), to = toSeconds (toBeat);
    Part part;
    part.length = toBeat - fromBeat;
    part.tempos = copyTempos (fromBeat, toBeat);
    part.metres = copyMetres (fromBeat, toBeat);

    cut.forEachChannel ([&] (Track& track)
    {
        auto& channel = part.channels.emplace_back();
        channel.clips = copyRange (track.clips, from, to);
        channel.noteClips = copyRange (track.noteClips, fromBeat, toBeat);

        for (const auto& take : track.takes)
            channel.takes.push_back (copyRange (take.clips, from, to));

        forEachCurve (track, [&] (Curve& curve) { channel.curves.push_back (copyRange (curve, from, to)); });
    });

    return part;
}

void Song::insertTime (double atBeat, double beats, std::vector<Tempo> newTempos, std::vector<Metre> newMetres)
{
    cutAt (atBeat);
    const double at = toSeconds (atBeat);
    const bool even = tempos.empty() && newTempos.size() < 2 && (newTempos.empty() || juce::exactlyEqual (newTempos.front().bpm, bpm));
    insert (atBeat, beats, std::move (newTempos), std::move (newMetres));
    const double length = even ? beats * (60.0 / bpm) : toSeconds (atBeat + beats) - at;

    forEachChannel ([&] (Track& track)
    {
        moveFrom (track.clips, at, length);
        moveFrom (track.noteClips, atBeat, beats);

        for (auto& take : track.takes)
            moveFrom (take.clips, at, length);

        forEachCurve (track, [&] (Curve& curve) { ::insertTime (curve, at, length); });
    });

    for (auto& section : sections)
    {
        if (section.start > atBeat - tolerance)
            section.start += beats;

        if (section.end > atBeat + tolerance)
            section.end += beats;
    }
}

void Song::removeTime (double fromBeat, double toBeat)
{
    cutAt (fromBeat);
    cutAt (toBeat);
    const double from = toSeconds (fromBeat), to = toSeconds (toBeat);
    remove (fromBeat, toBeat);

    forEachChannel ([&] (Track& track)
    {
        const auto cutOut = [] (auto& clips, double start, double end)
        {
            std::erase_if (clips, [=] (const auto& clip) { return isInside (clip, start, end); });
            moveFrom (clips, end, start - end);
        };
        cutOut (track.clips, from, to);
        cutOut (track.noteClips, fromBeat, toBeat);

        for (auto& take : track.takes)
            cutOut (take.clips, from, to);

        std::erase_if (track.takes, [] (const auto& take) { return take.clips.empty(); });
        forEachCurve (track, [&] (Curve& curve) { ::removeTime (curve, from, to); });
    });

    const auto shifted = [=] (double beat) { return beat <= fromBeat ? beat : juce::jmax (fromBeat, beat - (toBeat - fromBeat)); };

    for (auto& section : sections)
    {
        section.start = shifted (section.start);
        section.end = shifted (section.end);
    }

    std::erase_if (sections, [] (const auto& section) { return section.end - section.start < tolerance; });
    healCuts();
}

void Song::insertPart (const Part& part, double atBeat)
{
    insertTime (atBeat, part.length, part.tempos, part.metres);
    const double at = toSeconds (atBeat);
    size_t index = 0;

    forEachChannel ([&] (Track& track)
    {
        const auto& channel = part.channels[index++];
        const auto add = [this] (auto& clips, const auto& pieces, double distance)
        {
            for (auto clip : pieces)
            {
                clip.id = nextID++;
                clip.moveBy (distance);

                if constexpr (requires { clip.notes; })
                    for (auto& note : clip.notes)
                        note.id = nextID++;

                clips.push_back (std::move (clip));
            }
        };
        add (track.clips, channel.clips, at);
        add (track.noteClips, channel.noteClips, atBeat);

        for (size_t i = 0; i < juce::jmin (track.takes.size(), channel.takes.size()); ++i)
            add (track.takes[i].clips, channel.takes[i], at);

        size_t next = 0;
        forEachCurve (track, [&] (Curve& curve) { paste (curve, channel.curves[next++], at); });
    });

    healCuts();
}

//==============================================================================
Section* Song::findSection (juce::int64 sectionID) noexcept
{
    const auto it = std::find_if (sections.begin(), sections.end(), [=] (const auto& s) { return s.id == sectionID; });
    return it != sections.end() ? &*it : nullptr;
}

void Song::setSection (const Section& changed)
{
    // Neighbours give way.
    std::vector<Section> result;

    for (const auto& other : sections)
    {
        if (other.id == changed.id)
            continue;

        if (other.end <= changed.start || other.start >= changed.end)
        {
            result.push_back (other);
            continue;
        }

        if (other.start < changed.start)
        {
            result.push_back (other);
            result.back().end = changed.start;
        }
        else if (other.end > changed.end)
        {
            result.push_back (other);
            result.back().start = changed.end;
        }
    }

    result.push_back (changed);
    std::sort (result.begin(), result.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
    sections = std::move (result);
}

juce::int64 Song::addSection (const juce::String& name, double fromBeat, double toBeat)
{
    const auto id = nextID++;
    setSection ({ id, name, fromBeat, toBeat });
    return id;
}

juce::int64 Song::copySection (juce::int64 sectionID, double toBeat, bool linked)
{
    auto* found = findSection (sectionID);

    if (found == nullptr)
        return 0;

    if (linked && found->link == 0)
    {
        int link = 1;

        for (const auto& other : sections)
            link = juce::jmax (link, other.link + 1);

        found->link = link;
    }

    const auto section = *found;
    insertPart (copyPart (section.start, section.end), toBeat);
    const auto made = addSection (section.name, toBeat, toBeat + section.end - section.start);

    if (linked)
        findSection (made)->link = section.link;

    return made;
}

void Song::moveSection (juce::int64 sectionID, double toBeat)
{
    const auto* found = findSection (sectionID);

    if (found == nullptr || (toBeat > found->start - tolerance && toBeat < found->end + tolerance))
        return;

    auto section = *found;
    const double length = section.end - section.start;

    // A take that is only in this part would go with it, so its place in the list has to stay.
    auto part = copyPart (section.start, section.end);
    std::vector<std::vector<Take>> lanes;

    for (const auto& track : tracks)
        lanes.push_back (track.takes);

    removeTime (section.start, section.end);

    for (size_t i = 0; i < tracks.size(); ++i)
        for (size_t lane = 0; lane < lanes[i].size(); ++lane)
            if (lane >= tracks[i].takes.size() || tracks[i].takes[lane].name != lanes[i][lane].name)
                tracks[i].takes.insert (tracks[i].takes.begin() + (std::ptrdiff_t) lane, { lanes[i][lane].name, {} });

    section.start = toBeat > section.start ? toBeat - length : toBeat;
    section.end = section.start + length;
    insertPart (part, section.start);

    for (auto& track : tracks)
        std::erase_if (track.takes, [] (const auto& take) { return take.clips.empty(); });

    setSection (section);
}

void Song::removeSection (juce::int64 sectionID, bool withContent)
{
    if (const auto* found = findSection (sectionID); found != nullptr && withContent)
        removeTime (found->start, juce::jmax (found->start, found->end)); // takes the mark along
    else
        std::erase_if (sections, [=] (const auto& s) { return s.id == sectionID; });
}

//==============================================================================
namespace
{
/** What lies on one track in a part, counted from its start. */
struct LinkedContent
{
    std::vector<Clip> clips;
    std::vector<std::vector<Clip>> takes;
    std::vector<NoteClip> noteClips;

    size_t getSize() const noexcept     { return clips.size() + noteClips.size(); }
};

LinkedContent getContent (const Track& track, const Song& song, const Section& section)
{
    juce::int64 ids = 1; // new ones are given when it is put down
    const double from = song.toSeconds (section.start), to = song.toSeconds (section.end);

    const auto getClips = [&] (const std::vector<Clip>& all)
    {
        std::vector<Clip> clips;

        for (const auto& clip : all)
            if (clip.end > from + tolerance && clip.start < to - tolerance)
                clips.push_back (clip);

        cutAt (clips, from, ids);
        cutAt (clips, to, ids);
        clips = copyRange (clips, from, to);

        // A blend with a clip outside is not part of this. Nor is the bit of it that reaches in.
        std::erase_if (clips, [&] (const auto& c) { return c.getLength() < 0.012 && (c.start < tolerance || c.end > to - from - tolerance); });

        for (auto& clip : clips)
        {
            if (clip.start < tolerance && clip.autoFadeIn)
                clip.setFadeIn (cutFadeIn);

            if (clip.end > to - from - tolerance && clip.autoFadeOut)
                clip.setFadeOut (cutFadeOut);
        }

        return clips;
    };

    LinkedContent content;
    content.clips = getClips (track.clips);

    for (const auto& take : track.takes)
        content.takes.push_back (getClips (take.clips));

    for (const auto& clip : track.noteClips)
        if (clip.end > section.start + tolerance && clip.start < section.end - tolerance)
            content.noteClips.push_back (clip);

    cutAt (content.noteClips, section.start, ids);
    cutAt (content.noteClips, section.end, ids);
    content.noteClips = copyRange (content.noteClips, section.start, section.end);
    return content;
}

bool isSame (double a, double b) noexcept   { return std::abs (a - b) < 1.0e-6; }

bool isSame (Clip a, Clip b)
{
    for (auto time : { &Clip::fileStart, &Clip::fileLength, &Clip::start, &Clip::end, &Clip::fadeIn, &Clip::fadeOut })
    {
        if (! isSame (a.*time, b.*time))
            return false;

        a.*time = b.*time;
    }

    a.id = b.id;
    return a == b;
}

bool isSame (NoteClip a, NoteClip b)
{
    for (auto beat : { &NoteClip::start, &NoteClip::end, &NoteClip::contentStart })
    {
        if (! isSame (a.*beat, b.*beat))
            return false;

        a.*beat = b.*beat;
    }

    a.id = b.id;

    for (auto* clip : { &a, &b })
        for (auto& note : clip->notes)
            note.id = 0;

    return a == b;
}

template <typename AnyClip>
bool isSame (const std::vector<AnyClip>& a, const std::vector<AnyClip>& b)
{
    // The order means nothing, and only changes when a clip is put down again.
    return a.size() == b.size() && std::all_of (a.begin(), a.end(), [&] (const auto& x)
    {
        return std::any_of (b.begin(), b.end(), [&] (const auto& y) { return isSame (x, y); });
    });
}

bool isSame (const LinkedContent& a, const LinkedContent& b)
{
    // Lanes that are empty here do not count, they belong to other parts of the song.
    const auto getLanes = [] (const LinkedContent& content)
    {
        std::vector<const std::vector<Clip>*> lanes;

        for (const auto& take : content.takes)
            if (! take.empty())
                lanes.push_back (&take);

        return lanes;
    };
    const auto x = getLanes (a), y = getLanes (b);
    return isSame (a.clips, b.clips) && isSame (a.noteClips, b.noteClips)
        && std::equal (x.begin(), x.end(), y.begin(), y.end(), [] (const auto* p, const auto* q) { return isSame (*p, *q); });
}
}

bool Song::hasLinks() const noexcept
{
    return std::any_of (sections.begin(), sections.end(), [] (const auto& s) { return s.link != 0; });
}

juce::StringArray Song::followLinks (const Song& before)
{
    juce::StringArray freed;
    const auto getLength = [] (const Section& s) { return s.end - s.start; };
    const auto findOld = [&] (const Section& section) -> const Section*
    {
        const auto it = std::find_if (before.sections.begin(), before.sections.end(), [&] (const auto& s) { return s.id == section.id && s.link == section.link; });
        return it != before.sections.end() ? &*it : nullptr;
    };

    for (size_t i = 0; i < sections.size(); ++i)
    {
        const auto* old = sections[i].link != 0 ? findOld (sections[i]) : nullptr;

        if (old != nullptr && ! isSame (getLength (*old), getLength (sections[i]))
             && std::any_of (sections.begin(), sections.end(), [&] (const auto& s) { return s.link == sections[i].link && ! isSame (getLength (s), getLength (sections[i])); }))
        {
            sections[i].link = 0;
            freed.add (sections[i].name);
        }
    }

    std::set<int> links;

    for (auto& section : sections)
    {
        if (section.link != 0 && std::count_if (sections.begin(), sections.end(), [&] (const auto& s) { return s.link == section.link; }) < 2)
            section.link = 0;

        if (section.link != 0)
            links.insert (section.link);
    }

    // With another tempo everything lies elsewhere, without anybody having changed a part.
    if (! juce::exactlyEqual (bpm, before.bpm) || tempos != before.tempos)
        return freed;

    for (const int link : links)
        for (auto& track : tracks)
        {
            const auto* oldTrack = before.findTrack (track.id);
            const Track empty;
            const Section* source = nullptr;
            LinkedContent content;

            for (const auto& section : sections)
                if (const auto* old = section.link == link ? findOld (section) : nullptr)
                {
                    auto now = getContent (track, *this, section);

                    // If more than one has changed, nothing may get lost: the fullest one counts.
                    if (! isSame (now, getContent (oldTrack != nullptr ? *oldTrack : empty, before, *old)) && (source == nullptr || now.getSize() > content.getSize()))
                    {
                        source = &section;
                        content = std::move (now);
                    }
                }

            if (source == nullptr)
                continue;

            const double seconds = toSeconds (source->end) - toSeconds (source->start);

            for (const auto& target : sections)
            {
                if (target.link != link || target.id == source->id || isSame (getContent (track, *this, target), content))
                    continue;

                const auto put = [this] (auto& clips, const auto& pieces, double from, double to)
                {
                    ::cutAt (clips, from, nextID);
                    ::cutAt (clips, to, nextID);
                    std::erase_if (clips, [=] (const auto& clip) { return isInside (clip, from, to); });

                    for (auto clip : pieces)
                    {
                        clip.id = nextID++;
                        clip.moveBy (from);

                        if constexpr (requires { clip.notes; })
                            for (auto& note : clip.notes)
                                note.id = nextID++;

                        clips.push_back (std::move (clip));
                    }
                };
                put (track.noteClips, content.noteClips, target.start, target.end);
                const double from = toSeconds (target.start), to = toSeconds (target.end);

                if (std::abs (to - from - seconds) > tolerance)
                    continue; // another tempo there, the sound would not fit

                put (track.clips, content.clips, from, to);
                join (track.clips);

                for (size_t i = 0; i < track.takes.size(); ++i)
                {
                    put (track.takes[i].clips, content.takes[i], from, to);
                    join (track.takes[i].clips);
                }
            }
        }

    return freed;
}
