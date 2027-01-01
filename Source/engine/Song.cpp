#include "Song.h"
#include "NoteTools.h"
#include "RecordedInstruments.h"

#include <algorithm>
#include <cmath>

void Clip::constrain() noexcept
{
    start = juce::jmax (start, fileStart);
    end = juce::jmin (end, fileStart + fileLength);
    end = juce::jmax (end, start);
    fadeIn = juce::jlimit (0.0, getLength(), fadeIn);
    fadeOut = juce::jlimit (0.0, getLength() - fadeIn, fadeOut);
}

void Clip::reverse() noexcept
{
    fileStart = start + end - fileStart - fileLength;
    reversed = ! reversed;
    std::swap (fadeIn, fadeOut);
    std::swap (fadeInCurve, fadeOutCurve);
    std::swap (autoFadeIn, autoFadeOut);
}

float Clip::getGainAt (double time) const noexcept
{
    const float line = gainCurve.getValue (toFileTime (time), 0.0f);
    return line <= lowestLineGain ? 0.0f : juce::Decibels::decibelsToGain (gain + line, -200.0f);
}

size_t Clip::addGainStep (double from, double to)
{
    // The ends are as loud as before, the piece between them starts at what it had in the middle.
    const double slope = juce::jmin (0.01, (to - from) * 0.25);
    const float before = gainCurve.getValue (from, 0.0f), after = gainCurve.getValue (to, 0.0f), middle = gainCurve.getValue ((from + to) * 0.5, 0.0f);
    std::erase_if (gainCurve.points, [&] (const auto& p) { return p.time >= from && p.time <= to; });
    gainCurve.add ({ from, before });
    const auto first = gainCurve.add ({ from + slope, middle });
    gainCurve.add ({ to - slope, middle });
    gainCurve.add ({ to, after });
    return first;
}

float Clip::getFadeGain (float proportion, float curve) noexcept
{
    proportion = juce::jlimit (0.0f, 1.0f, proportion);

    if (juce::exactlyEqual (curve, 0.0f))
        return proportion;

    return juce::exactlyEqual (curve, equalPower) ? std::sqrt (proportion) : std::pow (proportion, std::exp2 (-2.0f * curve));
}

void Clip::stretchBy (double factor, double fixedTime) noexcept
{
    factor = juce::jlimit (minStretch / stretch, maxStretch / stretch, factor);
    stretch *= factor;

    for (auto* time : { &fileStart, &start, &end })
        *time = fixedTime + (*time - fixedTime) * factor;

    for (auto* length : { &fileLength, &fadeIn, &fadeOut })
        *length *= factor;
}

namespace
{
/** Goes from one side of the points to the other, on straight lines. */
double followWarp (const Clip& clip, double value, double Clip::WarpPoint::* from, double Clip::WarpPoint::* to) noexcept
{
    const double length = clip.getFileLength();

    if (clip.warp.empty() || value <= 0.0 || value >= length)
        return value;

    const auto next = std::upper_bound (clip.warp.begin(), clip.warp.end(), value, [from] (double v, const auto& p) { return v < p.*from; });
    const auto a = next == clip.warp.begin() ? Clip::WarpPoint() : *(next - 1);
    const auto b = next == clip.warp.end() ? Clip::WarpPoint { length, length, false } : *next;
    return b.*from > a.*from ? a.*to + (b.*to - a.*to) * (value - a.*from) / (b.*from - a.*from) : a.*to;
}
}

double Clip::getPlace (double fileTime) const noexcept      { return followWarp (*this, fileTime, &WarpPoint::file, &WarpPoint::place); }
double Clip::fromPlace (double place) const noexcept        { return followWarp (*this, place, &WarpPoint::place, &WarpPoint::file); }

size_t Clip::setWarpPoint (double fileTime, double place)
{
    constexpr double same = 0.001;
    std::erase_if (warp, [&] (const auto& p) { return std::abs (p.file - fileTime) < same; });
    const double length = getFileLength();
    fileTime = juce::jlimit (juce::jmin (same, length * 0.5), juce::jmax (length * 0.5, length - same), fileTime);
    const auto next = std::upper_bound (warp.begin(), warp.end(), fileTime, [] (double t, const auto& p) { return t < p.file; });
    const auto a = next == warp.begin() ? WarpPoint() : *(next - 1);
    const auto b = next == warp.end() ? WarpPoint { length, length, false } : *next;
    const double before = fileTime - a.file, after = b.file - fileTime;
    const double low = juce::jmax (a.place + before * minWarp, b.place - after * maxWarp), high = juce::jmin (a.place + before * maxWarp, b.place - after * minWarp);
    const auto index = (size_t) (next - warp.begin());
    warp.insert (next, { fileTime, juce::jlimit (low, juce::jmax (low, high), place), false });
    return index;
}

bool Clip::soundsLike (const Clip& other) const noexcept
{
    return hasSameSource (other) && juce::exactlyEqual (pitch, other.pitch) && juce::exactlyEqual (gain, other.gain) && gainCurve == other.gainCurve && inverted == other.inverted;
}

bool Clip::hasSameSource (const Clip& other) const noexcept
{
    return file == other.file && reversed == other.reversed && std::abs (fileStart - other.fileStart) < 1.0e-9 && std::abs (stretch - other.stretch) < 1.0e-9 && warp == other.warp;
}

void Track::eraseRange (double from, double to, juce::int64& nextID)
{
    std::vector<Clip> kept;

    for (const auto& clip : clips)
    {
        if (clip.end <= from || clip.start >= to)
        {
            kept.push_back (clip);
            continue;
        }

        if (clip.start < from)
        {
            auto left = clip;
            left.end = from;
            left.setFadeOut (Song::shortFade);
            left.constrain();
            kept.push_back (left);
        }

        if (clip.end > to)
        {
            auto right = clip;

            if (clip.start < from)
                right.id = nextID++;

            right.start = to;
            right.setFadeIn (Song::shortFade);
            right.constrain();
            kept.push_back (right);
        }
    }

    clips = std::move (kept);
}

const Clip* Take::findSource (const Clip& played) const noexcept
{
    for (const auto& clip : clips)
        if (clip.hasSameSource (played) && played.end > clip.start && played.start < clip.end)
            return &clip;

    return nullptr;
}

bool Take::isPlayedBy (const std::vector<Clip>& played) const noexcept
{
    return std::any_of (played.begin(), played.end(), [this] (const auto& clip) { return findSource (clip) != nullptr; });
}

size_t Track::addTake (Clip clip, juce::int64& nextID)
{
    clip.id = nextID++;
    size_t index = takes.size();

    while (index > 0 && std::none_of (takes[index - 1].clips.begin(), takes[index - 1].clips.end(), [&] (const auto& c) { return c.end > clip.start && c.start < clip.end; }))
        --index;

    if (index < takes.size())
    {
        takes[index].clips.push_back (clip);
        return index;
    }

    juce::String title;

    for (int number = (int) takes.size() + 1; title.isEmpty(); ++number)
        if (const auto wanted = "Take " + juce::String (number); std::none_of (takes.begin(), takes.end(), [&] (const auto& t) { return t.name == wanted; }))
            title = wanted;

    takes.push_back ({ title, { clip } });
    return index;
}

void Track::useTake (size_t index, double from, double to, juce::int64& nextID)
{
    // Where two takes meet, the first one goes on for a moment and both blend. While pieces are put in, there are plain cuts.
    constexpr double seamLength = 0.01;
    std::set<double> seams;

    for (auto& a : clips)
        for (auto& b : clips)
            if (a.autoFadeOut && b.autoFadeIn && a.fadeOut < seamLength + 1.0e-6 && a.start < b.start && std::abs (a.end - a.fadeOut - b.start) < 1.0e-6)
            {
                a.end = b.start;
                a.setFadeOut (Song::shortFade);
                b.setFadeIn (Song::shortFade);
                a.constrain();
                b.constrain();
                seams.insert (b.start);
            }

    for (const auto& source : takes[index].clips)
    {
        auto piece = source;
        piece.id = nextID++;
        piece.start = juce::jmax (from, source.start);
        piece.end = juce::jmin (to, source.end);
        piece.setFadeIn (Song::shortFade);
        piece.setFadeOut (Song::shortFade);

        if (piece.getLength() < 0.01)
            continue;

        eraseRange (piece.start, piece.end, nextID);

        // Next to the same take there is no cut to hear, so there should be none.
        std::erase_if (clips, [&] (const auto& clip)
        {
            if (! clip.soundsLike (source) || clip.muted)
                return false;

            if (std::abs (clip.end - piece.start) < 1.0e-6)
            {
                piece.start = clip.start;
                piece.fadeIn = clip.fadeIn;
                piece.fadeInCurve = clip.fadeInCurve;
                piece.autoFadeIn = clip.autoFadeIn;
                return true;
            }

            if (std::abs (clip.start - piece.end) < 1.0e-6)
            {
                piece.end = clip.end;
                piece.fadeOut = clip.fadeOut;
                piece.fadeOutCurve = clip.fadeOutCurve;
                piece.autoFadeOut = clip.autoFadeOut;
                return true;
            }

            return false;
        });

        piece.constrain();
        clips.push_back (piece);

        seams.insert ({ piece.start, piece.end });
    }

    std::set<juce::int64> blended;

    for (auto& a : clips)
        for (const auto& b : clips)
            if (std::abs (a.end - b.start) < 1.0e-6 && std::any_of (seams.begin(), seams.end(), [&] (double time) { return std::abs (time - b.start) < 1.0e-6; }))
            {
                a.end += juce::jmin (seamLength, b.getLength() * 0.5, a.fileStart + a.fileLength - a.end);
                a.constrain();
                blended.insert (a.id);
                break;
            }

    updateCrossfades (blended);
}

void Track::updateCrossfades (const std::set<juce::int64>& ids)
{
    for (auto& clip : clips)
    {
        // The neighbour that reaches in furthest on each side. One inside the other is no crossfade, both just play.
        const Clip* before = nullptr;
        const Clip* after = nullptr;

        for (const auto& other : clips)
        {
            if (&other == &clip)
                continue;

            if (other.start < clip.start && other.end > clip.start && other.end < clip.end && (before == nullptr || other.end > before->end))
                before = &other;

            if (other.end > clip.end && other.start < clip.end && other.start > clip.start && (after == nullptr || other.start < after->start))
                after = &other;
        }

        const auto matters = [&] (const Clip* other) { return other != nullptr && (ids.count (clip.id) > 0 || ids.count (other->id) > 0); };
        const auto getCurve = [&] (const Clip& other) { return clip.hasSameSource (other) ? 0.0f : Clip::equalPower; }; // the same sound adds up by itself

        if (matters (before))
        {
            clip.fadeIn = before->end - clip.start;
            clip.fadeInCurve = getCurve (*before);
            clip.autoFadeIn = true;
        }
        else if (before == nullptr && clip.autoFadeIn)
            clip.setFadeIn (0.0);

        if (matters (after))
        {
            clip.fadeOut = clip.end - after->start;
            clip.fadeOutCurve = getCurve (*after);
            clip.autoFadeOut = true;
        }
        else if (after == nullptr && clip.autoFadeOut)
            clip.setFadeOut (0.0);

        clip.constrain();
    }
}

void Song::updateCrossfades (const std::set<juce::int64>& ids)
{
    if (autoCrossfade)
        for (auto& track : tracks)
            track.updateCrossfades (ids);
}

void Track::addRecording (const std::vector<Clip>& passes, size_t passToPlay, juce::int64& nextID)
{
    const auto& played = passes[passToPlay];

    for (const auto& clip : std::vector<Clip> (clips))
        if (clip.end > played.start && clip.start < played.end
             && std::none_of (takes.begin(), takes.end(), [&] (const auto& take) { return take.findSource (clip) != nullptr; }))
            addTake (clip, nextID);

    size_t index = 0;

    for (size_t i = 0; i < passes.size(); ++i)
        if (const auto added = addTake (passes[i], nextID); i == passToPlay)
            index = added;

    useTake (index, played.start, played.end, nextID);
}

Insert* Track::findInsert (juce::int64 insertID) noexcept
{
    const auto it = std::find_if (inserts.begin(), inserts.end(), [=] (const auto& i) { return i.id == insertID; });
    return it != inserts.end() ? &*it : nullptr;
}

bool Track::moveInsert (juce::int64 insertID, int place)
{
    const int first = playsPlugin() ? 1 : 0;
    const auto from = (int) (std::find_if (inserts.begin(), inserts.end(), [=] (const auto& i) { return i.id == insertID; }) - inserts.begin());

    if (from < first || from >= (int) inserts.size())
        return false;

    place = juce::jlimit (first, (int) inserts.size() - 1, place);

    if (place == from)
        return false;

    const auto begin = inserts.begin();

    if (place > from)
        std::rotate (begin + from, begin + from + 1, begin + place + 1);
    else
        std::rotate (begin + place, begin + from, begin + from + 1);

    return true;
}

Send* Track::findSend (juce::int64 target) noexcept
{
    const auto it = std::find_if (sends.begin(), sends.end(), [=] (const auto& s) { return s.target == target; });
    return it != sends.end() ? &*it : nullptr;
}

const Curve* Track::findCurve (const CurveID& curveID) const noexcept
{
    switch (curveID.kind)
    {
        case CurveID::Kind::volume:     return &volumeCurve;
        case CurveID::Kind::pan:        return &panCurve;
        case CurveID::Kind::send:
            for (const auto& send : sends)
                if (send.target == curveID.target)
                    return &send.automation;

            return nullptr;

        case CurveID::Kind::parameter:
            for (const auto& insert : inserts)
                if (insert.id == curveID.target)
                    for (const auto& p : insert.automation)
                        if (p.key == curveID.parameter)
                            return &p.curve;

            return nullptr;

        case CurveID::Kind::wheel:      return juce::isPositiveAndBelow (curveID.target, (juce::int64) numWheels) ? &wheels[(size_t) curveID.target] : nullptr;
        case CurveID::Kind::none:
        default:                        return nullptr;
    }
}

Curve* Track::getCurve (const CurveID& curveID, const juce::String& parameterName)
{
    if (const auto* found = findCurve (curveID))
        return const_cast<Curve*> (found);

    if (curveID.kind == CurveID::Kind::parameter)
        if (auto* insert = findInsert (curveID.target))
            return &insert->automation.emplace_back (Insert::Parameter { curveID.parameter, parameterName, {} }).curve;

    return nullptr;
}

//==============================================================================
float Curve::getValue (double time, float fallback) const noexcept
{
    if (points.empty())
        return fallback;

    const auto next = std::upper_bound (points.begin(), points.end(), time, [] (double t, const auto& p) { return t < p.time; });

    if (next == points.begin())
        return next->value;

    const auto& before = *(next - 1);

    if (next == points.end() || next->time <= before.time)
        return before.value;

    return before.value + (next->value - before.value) * (float) ((time - before.time) / (next->time - before.time));
}

size_t Curve::add (Point point)
{
    const auto at = std::upper_bound (points.begin(), points.end(), point, [] (const auto& a, const auto& b) { return a.time < b.time; });
    const auto index = (size_t) (at - points.begin()); // before the insertion, which may move everything
    points.insert (at, point);
    return index;
}

//==============================================================================
Song::Song()
{
    master.id = masterID;
    master.role = Track::Role::master;
    master.name = "Master";
}

Track& Song::addTrack (const juce::String& name, Track::Role role)
{
    auto& track = tracks.emplace_back();
    track.id = nextID++;
    track.name = name;
    track.role = role;
    return track;
}

void Song::removeTrack (juce::int64 trackID)
{
    removePadChannels (trackID);
    std::erase_if (tracks, [=] (const auto& t) { return t.id == trackID; });

    for (auto& track : tracks)
    {
        std::erase_if (track.sends, [=] (const auto& s) { return s.target == trackID; });

        if (track.output == trackID)
            track.output = 0;
    }

    forEachChannel ([=] (Track& track)
    {
        for (auto& insert : track.inserts)
            if (insert.sidechain == trackID)
                insert.sidechain = 0;
    });
}

void Song::forEachChannel (const std::function<void (Track&)>& visit)
{
    for (auto& track : tracks)
        visit (track);

    visit (master);
}

void Song::forEachChannel (const std::function<void (const Track&)>& visit) const
{
    for (const auto& track : tracks)
        visit (track);

    visit (master);
}

Track* Song::findTrack (juce::int64 trackID) noexcept
{
    if (trackID == masterID)
        return &master;

    const auto it = std::find_if (tracks.begin(), tracks.end(), [=] (const auto& t) { return t.id == trackID; });
    return it != tracks.end() ? &*it : nullptr;
}

const Track* Song::findTrack (juce::int64 trackID) const noexcept
{
    return const_cast<Song*> (this)->findTrack (trackID);
}

Clip* Song::findClip (juce::int64 clipID, Track** owner) noexcept
{
    for (auto& track : tracks)
        for (auto& clip : track.clips)
            if (clip.id == clipID)
            {
                if (owner != nullptr)
                    *owner = &track;

                return &clip;
            }

    return nullptr;
}

void Song::setFollowsTempo (juce::int64 clipID, bool follows)
{
    const auto* found = findClip (clipID);
    const auto chosen = found != nullptr ? *found : Clip();

    for (auto& track : tracks)
    {
        for (auto& clip : track.clips)
            if (found == nullptr || clip.id == clipID)
                clip.followsTempo = follows;

        for (auto& take : track.takes)
            for (auto& clip : take.clips)
                if (found == nullptr || clip.hasSameSource (chosen))
                    clip.followsTempo = follows;
    }
}

bool Song::allClipsFollowTempo() const noexcept
{
    bool any = false;

    for (const auto& track : tracks)
        for (const auto& clip : track.clips)
        {
            if (! clip.followsTempo)
                return false;

            any = true;
        }

    return any;
}

juce::int64 Song::splitClip (juce::int64 clipID, double time)
{
    Track* track = nullptr;
    auto* clip = findClip (clipID, &track);

    if (clip == nullptr || time <= clip->start || time >= clip->end)
        return 0;

    auto right = *clip;
    right.id = nextID++;
    right.start = time;
    right.setFadeIn (0.0);
    right.constrain();
    clip->end = time;
    clip->setFadeOut (0.0);
    clip->constrain();
    track->clips.push_back (right);
    return right.id;
}

void Song::removeClip (juce::int64 clipID)
{
    for (auto& track : tracks)
    {
        std::erase_if (track.clips, [=] (const auto& c) { return c.id == clipID; });
        std::erase_if (track.noteClips, [=] (const auto& c) { return c.id == clipID; });
    }
}

void Song::toggleMute (const std::set<juce::int64>& ids)
{
    bool allMuted = true;
    const auto visit = [&] (const auto& change)
    {
        for (auto& track : tracks)
        {
            for (auto& clip : track.clips)
                if (ids.count (clip.id) > 0)
                    change (clip.muted);

            for (auto& clip : track.noteClips)
                if (ids.count (clip.id) > 0)
                    change (clip.muted);
        }
    };
    visit ([&] (bool& muted) { allMuted = allMuted && muted; });
    visit ([&] (bool& muted) { muted = ! allMuted; });
}

juce::int64 Song::glueNoteClips (juce::int64 trackID, const std::set<juce::int64>& ids)
{
    auto* track = findTrack (trackID);

    if (track == nullptr)
        return 0;

    std::vector<NoteClip> pieces;
    std::copy_if (track->noteClips.begin(), track->noteClips.end(), std::back_inserter (pieces), [&] (const auto& c) { return ids.count (c.id) > 0; });

    if (pieces.size() < 2)
        return 0;

    std::sort (pieces.begin(), pieces.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
    NoteClip whole;
    whole.id = nextID++;
    whole.start = whole.contentStart = pieces.front().start;
    whole.end = whole.start;
    whole.swing = pieces.front().swing;

    for (const auto& piece : pieces)
    {
        whole.end = juce::jmax (whole.end, piece.end);

        if (piece.muted || piece.patternLength <= 0.0)
            continue;

        for (auto pass = std::floor ((piece.start - piece.contentStart) / piece.patternLength + 1.0e-6); piece.contentStart + pass * piece.patternLength < piece.end - 1.0e-6; pass += 1.0)
            for (auto note : piece.notes)
            {
                const double start = piece.contentStart + pass * piece.patternLength + note.start;

                if (note.start >= piece.patternLength - 1.0e-6 || start < piece.start - 1.0e-6 || start >= piece.end - 1.0e-6)
                    continue;

                note.id = nextID++;
                note.start = juce::jmax (0.0, start - whole.start);
                note.length = juce::jmin (note.length, piece.end - start); // it stopped there before
                whole.notes.push_back (note);
            }
    }

    whole.patternLength = whole.getLength();
    std::erase_if (track->noteClips, [&] (const auto& c) { return ids.count (c.id) > 0; });
    track->noteClips.push_back (std::move (whole));
    return track->noteClips.back().id;
}

void Song::setPatternLength (juce::int64 clipID, double after, bool repeat)
{
    Track* track = nullptr;
    auto* clip = findNoteClip (clipID, &track);

    if (clip == nullptr || after <= 0.0)
        return;

    const double before = clip->patternLength;
    const bool onePass = clip->getLength() <= before + 1.0e-6;
    const auto original = clip->notes;

    // Something may still be there from before it was shortened. Then that comes back.
    if (repeat && after > before && std::none_of (original.begin(), original.end(), [&] (const auto& n) { return n.start >= before - 1.0e-6; }))
        for (double offset = before; offset < after - 1.0e-6; offset += before)
            for (auto note : original)
                if (note.start + offset < after - 1.0e-6)
                {
                    note.id = nextID++;
                    note.start += offset;
                    clip->notes.push_back (note);
                }

    clip->patternLength = after;

    if (onePass)
    {
        clip->end = clip->start + after;

        for (const auto& other : track->noteClips)
            if (other.id != clip->id && other.start >= clip->start + 1.0e-6)
                clip->end = juce::jmin (clip->end, other.start);
    }
}

void Song::replaceInstrument (juce::int64 trackID, Instrument instrument, const juce::String& name, const Insert* plugin)
{
    auto* track = findTrack (trackID);

    if (track == nullptr || ! track->isInstrument())
        return;

    const bool wasPlugin = track->playsPlugin() && ! track->inserts.empty();
    const auto before = wasPlugin ? track->inserts.front().name : track->instrument.getSoundName();
    const auto& presets = SynthPatch::getPresets();
    const bool unnamed = track->name.isEmpty() || (track->name.startsWith ("Spur ") && track->name.substring (5).containsOnly ("0123456789"));

    // Also if a preset was changed meanwhile
    if (unnamed || track->name == before || std::any_of (presets.begin(), presets.end(), [&] (const auto& p) { return track->name == juce::String::fromUTF8 (p.first); }))
        track->name = name;

    if (wasPlugin)
        track->inserts.erase (track->inserts.begin());

    track->instrument = std::move (instrument);

    if (plugin != nullptr)
        track->inserts.insert (track->inserts.begin(), *plugin);
}

bool Song::canTakeInstrument (juce::int64 trackID) const
{
    const auto* track = findTrack (trackID);
    return track != nullptr && trackID != masterID && track->role == Track::Role::track && ! track->isInstrument() && ! track->isFrozen()
        && track->clips.empty() && track->noteClips.empty() && track->takes.empty();
}

bool Song::giveInstrument (juce::int64 trackID, Instrument instrument, const juce::String& name)
{
    if (! canTakeInstrument (trackID))
        return false;

    for (auto& other : tracks)
        other.armed = other.id == trackID;

    auto& track = *findTrack (trackID);
    track.instrument = std::move (instrument);

    // A name somebody has chosen stays.
    if (track.name.isEmpty() || (track.name.startsWith ("Spur ") && track.name.substring (5).containsOnly ("0123456789")))
        track.name = name;

    return true;
}

NoteClip* Song::findNoteClip (juce::int64 clipID, Track** owner) noexcept
{
    for (auto& track : tracks)
        for (auto& clip : track.noteClips)
            if (clip.id == clipID)
            {
                if (owner != nullptr)
                    *owner = &track;

                return &clip;
            }

    return nullptr;
}

NoteClip& Song::addPattern (Track& track, double from, double to, double inside)
{
    for (const auto& other : track.noteClips)
    {
        if (other.end <= inside + 1.0e-6)
            from = juce::jmax (from, other.end);
        else if (other.start > inside)
            to = juce::jmin (to, other.start);
    }

    auto& clip = track.noteClips.emplace_back();
    clip.id = nextID++;
    clip.start = clip.contentStart = from;
    clip.end = to;
    clip.patternLength = to - from;
    return clip;
}

void retime (Clip& clip, const std::function<double (double)>& move, const std::vector<double>& breaks)
{
    const auto before = clip;
    const double from = before.fileStart, to = from + before.fileLength, start = move (from), factor = (move (to) - start) / juce::jmax (1.0e-9, before.fileLength);

    if (const double stretch = before.stretch * factor; stretch < Clip::minStretch || stretch > Clip::maxStretch)
    {
        clip.stretchBy (factor, before.start);
        clip.moveBy (move (before.start) - clip.start);
        return;
    }

    clip.stretch *= factor;
    clip.fileStart = start;
    clip.fileLength = before.fileLength * factor;
    clip.start = move (before.start);
    clip.end = move (before.end);
    const double shrunk = clip.getLength() / juce::jmax (1.0e-9, before.getLength());
    clip.fadeIn *= shrunk;
    clip.fadeOut *= shrunk;

    // The speed changes inside, so the file needs a hold there.
    std::vector<Clip::WarpPoint> points = before.warp;

    for (const double time : breaks)
        if (time > from + 0.001 && time < to - 0.001)
        {
            const double file = before.toFileTime (time);

            if (std::none_of (points.begin(), points.end(), [file] (const auto& p) { return std::abs (p.file - file) < 0.001; }))
                points.push_back ({ file, -1.0, false });
        }

    std::sort (points.begin(), points.end(), [] (const auto& a, const auto& b) { return a.file < b.file; });
    clip.warp.clear();

    for (auto& point : points)
        point.place = clip.toPlace (move (before.toTime (point.file)));

    for (size_t i = 0; i < points.size(); ++i)
    {
        const auto& point = points[i];
        const auto last = clip.warp.empty() ? Clip::WarpPoint() : clip.warp.back();
        const auto next = i + 1 < points.size() ? points[i + 1] : Clip::WarpPoint { clip.getFileLength(), clip.getFileLength(), false };
        const double straight = last.place + (next.place - last.place) * (point.file - last.file) / juce::jmax (1.0e-9, next.file - last.file);

        if (point.place > last.place && point.place < next.place && std::abs (point.place - straight) > 1.0e-7)
            clip.warp.push_back (point);
    }
}

void Song::setBeats (const BeatMap& next)
{
    const auto old = static_cast<const BeatMap&> (*this);

    if (old.tempos.empty() && next.tempos.empty())
    {
        setTempo (next.bpm);
        static_cast<BeatMap&> (*this) = next;
        return;
    }

    const auto move = [&] (double time) { return next.toSeconds (old.toBeats (time)); };
    std::vector<double> breaks;

    for (const auto* map : { &old, &next })
        for (const auto& tempo : map->tempos)
            breaks.push_back (old.toSeconds (tempo.beat));

    punchIn = move (punchIn);
    punchOut = move (punchOut);
    const auto bend = [&] (Curve& curve)
    {
        for (auto& point : curve.points)
            point.time = move (point.time);
    };

    for (auto& track : tracks)
    {
        const bool follows = ! track.clips.empty() && std::all_of (track.clips.begin(), track.clips.end(), [] (const auto& c) { return c.followsTempo; });
        const auto bendClips = [&] (std::vector<Clip>& clips)
        {
            for (auto& clip : clips)
                if (clip.followsTempo)
                    retime (clip, move, breaks);
        };
        bendClips (track.clips);

        for (auto& take : track.takes)
            bendClips (take.clips);

        if (! track.isInstrument() && ! follows)
            continue;

        bend (track.volumeCurve);
        bend (track.panCurve);

        for (auto& wheel : track.wheels)
            bend (wheel);

        for (auto& send : track.sends)
            bend (send.automation);

        for (auto& insert : track.inserts)
            for (auto& parameter : insert.automation)
                bend (parameter.curve);
    }

    static_cast<BeatMap&> (*this) = next;
}

void Song::fitToBeats (Clip& clip, int bars) const
{
    const double start = clip.start, from = toBeats (start), length = clip.getLength(), beats = toBeats (start + getBarsLength (start, bars)) - from;
    std::vector<double> breaks;

    for (const auto& tempo : tempos)
        breaks.push_back (start + (tempo.beat - from) / beats * length);

    retime (clip, [=, this] (double time) { return toSeconds (from + (time - start) / length * beats); }, breaks);
}

double Song::getBarsLength (double seconds, int bars) const noexcept
{
    const double beat = toBeats (seconds);
    const auto bar = getBar (beat);
    return toSeconds (getBarStart (bar.number + bars) + beat - bar.start) - seconds;
}

void Song::setTempo (double newBpm)
{
    if (! tempos.empty())
    {
        auto even = static_cast<const BeatMap&> (*this);
        even.bpm = newBpm;
        even.tempos.clear();
        setBeats (even);
        return;
    }

    punchIn *= bpm / newBpm;
    punchOut *= bpm / newBpm;

    // Automation on note tracks belongs to the notes.
    const auto stretch = [factor = bpm / newBpm] (Curve& curve)
    {
        for (auto& point : curve.points)
            point.time *= factor;
    };

    for (auto& track : tracks)
    {
        const bool follows = ! track.clips.empty() && std::all_of (track.clips.begin(), track.clips.end(), [] (const auto& c) { return c.followsTempo; });
        const auto stretchClips = [factor = bpm / newBpm] (std::vector<Clip>& clips)
        {
            for (auto& clip : clips)
            {
                if (! clip.followsTempo)
                    continue;

                const double start = clip.start * factor;
                clip.stretchBy (factor, 0.0);
                clip.moveBy (start - clip.start); // on its beat even where the limit was reached
            }
        };
        stretchClips (track.clips);

        for (auto& take : track.takes)
            stretchClips (take.clips);

        if (! track.isInstrument() && ! follows)
            continue;

        stretch (track.volumeCurve);
        stretch (track.panCurve);

        for (auto& wheel : track.wheels)
            stretch (wheel);

        for (auto& send : track.sends)
            stretch (send.automation);

        for (auto& insert : track.inserts)
            for (auto& parameter : insert.automation)
                stretch (parameter.curve);
    }

    bpm = newBpm;
}

juce::int64 Song::splitNoteClip (juce::int64 clipID, double beat)
{
    Track* track = nullptr;
    auto* clip = findNoteClip (clipID, &track);

    if (clip == nullptr || beat <= clip->start + 1.0e-6 || beat >= clip->end - 1.0e-6)
        return 0;

    auto right = *clip;
    right.id = nextID++;
    right.start = beat;

    for (auto& note : right.notes)
        note.id = nextID++;

    clip->end = beat;
    track->noteClips.push_back (right);
    return right.id;
}

void Song::quantise (NoteClip& clip, double grid, const std::vector<juce::int64>& noteIDs) const
{
    for (auto& note : clip.notes)
    {
        if (! noteIDs.empty() && std::find (noteIDs.begin(), noteIDs.end(), note.id) == noteIDs.end())
            continue;

        note.start = std::round (note.start / grid) * grid;

        // Played a little before the one: that is the first beat of the next pass.
        if (note.start >= clip.patternLength - 1.0e-6)
            note.start = 0.0;
    }
}

void Song::forEachFile (const std::function<void (juce::File&)>& visit)
{
    // Markers go along with their recording. They alone do not keep a file in use.
    std::map<juce::String, juce::File> moved;
    const auto visitClip = [&] (Clip& clip)
    {
        const auto before = clip.file;
        visit (clip.file);

        if (! markers.empty() && clip.file != before)
            moved[before.getFullPathName()] = clip.file;
    };

    for (auto& track : tracks)
    {
        for (auto& clip : track.clips)
            visitClip (clip);

        for (auto& take : track.takes)
            for (auto& clip : take.clips)
                visitClip (clip);

        for (auto& pad : track.instrument.pads)
            if (pad.file != juce::File())
                visit (pad.file);

        if (track.instrument.sampler.file != juce::File())
            visit (track.instrument.sampler.file);

        if (track.isFrozen())
            visit (track.frozen);
    }

    for (auto& inst : instrumentRack)
    {
        for (auto& pad : inst.instrument.pads)
            if (pad.file != juce::File())
                visit (pad.file);

        if (inst.instrument.sampler.file != juce::File())
            visit (inst.instrument.sampler.file);
    }

    for (auto& marker : markers)
        if (const auto place = moved.find (marker.file.getFullPathName()); place != moved.end())
            marker.file = place->second;
}

double Song::getLength() const noexcept
{
    double length = 0.0;

    for (const auto& track : tracks)
        for (const auto& clip : track.clips)
            length = juce::jmax (length, clip.end);

    for (const auto& track : tracks)
        for (const auto& clip : track.noteClips)
            length = juce::jmax (length, toSeconds (clip.end));

    return length;
}

bool Song::isAudible (const Track& track) const noexcept
{
    if (track.mute)
        return false;

    if (track.role == Track::Role::pads)
    {
        const auto* drums = findTrack (track.output);
        return drums != nullptr && isHeardInKit (track) && isAudible (*drums);
    }

    if (track.solo || track.role == Track::Role::effect || track.role == Track::Role::master
         || std::none_of (tracks.begin(), tracks.end(), [] (const auto& t) { return t.solo; }))
        return true;

    if (std::any_of (tracks.begin(), tracks.end(), [&] (const auto& t) { return t.solo && liesIn (t, track.id); }))
        return true;

    return track.output != 0 && std::any_of (tracks.begin(), tracks.end(), [&] (const auto& t) { return t.solo && t.id == track.output; });
}

double Track::getPocket (int pitch) const
{
    double ms = pocket;

    if (const int pad = pitch - Instrument::firstPadNote; instrument.type == Instrument::Type::drums && juce::isPositiveAndBelow (pad, Instrument::numPads) && ! instrument.isChopped())
    {
        const auto order = instrument.getPadOrder();
        ms += drumPocket[(size_t) (std::find (order.begin(), order.end(), pad) - order.begin()) / 4];
    }

    return ms / 1000.0;
}

bool Track::soundsLike (const Track& other) const noexcept
{
    return pads == other.pads && juce::exactlyEqual (pocket, other.pocket) && drumPocket == other.drumPocket && clips == other.clips && noteClips == other.noteClips && wheels == other.wheels && instrument == other.instrument
        && std::equal (inserts.begin(), inserts.end(), other.inserts.begin(), other.inserts.end(),
                       [] (const auto& a, const auto& b) { return a.id == b.id && a.plugin == b.plugin && a.bypass == b.bypass && a.sidechain == b.sidechain && a.automation == b.automation; });
}

bool Track::isPlayedLike (const Track& other) const noexcept
{
    return pads == other.pads && frozen == other.frozen && juce::exactlyEqual (frozenLength, other.frozenLength) && clips == other.clips && instrument == other.instrument && noteClips == other.noteClips && wheels == other.wheels
        && juce::exactlyEqual (pocket, other.pocket) && drumPocket == other.drumPocket;
}

bool Song::hasSameRouting (const Song& other) const noexcept
{
    const auto same = [] (const Track& a, const Track& b)
    {
        return a.id == b.id && a.role == b.role && a.output == b.output && a.frozen == b.frozen && a.volumeCurve == b.volumeCurve && a.panCurve == b.panCurve
            && std::equal (a.sends.begin(), a.sends.end(), b.sends.begin(), b.sends.end(),
                           [] (const auto& x, const auto& y) { return x.target == y.target && x.automation == y.automation; })
            && std::equal (a.inserts.begin(), a.inserts.end(), b.inserts.begin(), b.inserts.end(),
                           [] (const auto& x, const auto& y) { return x.id == y.id && x.sidechain == y.sidechain && x.automation == y.automation; });
    };

    return same (master, other.master) && std::equal (tracks.begin(), tracks.end(), other.tracks.begin(), other.tracks.end(), same);
}

bool Song::hasSameClips (const Song& other) const noexcept
{
    if (static_cast<const BeatMap&> (*this) != other) // the notes, and the metronome
        return false;

    if (hasLoop() != other.hasLoop()
         || (hasLoop() && ! (juce::exactlyEqual (punchIn, other.punchIn) && juce::exactlyEqual (punchOut, other.punchOut))))
        return false;

    return std::equal (tracks.begin(), tracks.end(), other.tracks.begin(), other.tracks.end(),
                       [] (const auto& a, const auto& b) { return a.id == b.id && a.isPlayedLike (b); });
}

//==============================================================================
namespace
{
// Written with every digit a double has, so a saved cut stays on its sample.
juce::String exact (double value)
{
    char text[40];
    std::snprintf (text, sizeof (text), "%.17g", value);
    return text;
}

juce::String toPath (const juce::File& file, const juce::File& projectFolder)
{
    return projectFolder != juce::File() && file.isAChildOf (projectFolder) ? file.getRelativePathFrom (projectFolder).replaceCharacter ('\\', '/') : file.getFullPathName();
}

juce::File fromPath (const juce::String& path, const juce::File& projectFolder)
{
    return path.isEmpty() ? juce::File() : juce::File::isAbsolutePath (path) ? juce::File (path) : projectFolder.getChildFile (path);
}

// A damaged file must not put NaN or infinity into the audio.
double number (const juce::XmlElement& e, const char* name, double fallback, double low, double high)
{
    const double value = e.getDoubleAttribute (name, fallback);
    return std::isfinite (value) ? juce::jlimit (low, high, value) : fallback;
}

constexpr double longest = 1.0e6; // seconds or beats

}

void writeInstrument (juce::XmlElement& parent, const Instrument& instrument, const juce::File& folder)
{
    using Type = Instrument::Type;

    if (instrument.type == Type::drums)
    {
        auto* xml = parent.createNewChildElement ("DRUMS");

        for (const auto& pad : instrument.pads)
        {
            auto* p = xml->createNewChildElement ("PAD");
            p->setAttribute ("name", pad.name);
            p->setAttribute ("builtIn", pad.builtIn);

            if (pad.file != juce::File())
                p->setAttribute ("file", toPath (pad.file, folder));

            p->setAttribute ("start", exact (pad.start));
            p->setAttribute ("end", exact (pad.end));
            p->setAttribute ("volume", exact (pad.volume));
            p->setAttribute ("pan", exact (pad.pan));
            p->setAttribute ("tune", exact (pad.tune));
            p->setAttribute ("chokeGroup", pad.chokeGroup);

            if (pad.mute)
                p->setAttribute ("mute", 1);

            if (pad.solo)
                p->setAttribute ("solo", 1);
        }
    }
    else if (instrument.type == Type::sampler)
    {
        const auto& s = instrument.sampler;
        auto* xml = parent.createNewChildElement ("SAMPLER");

        if (s.file != juce::File())
            xml->setAttribute ("file", toPath (s.file, folder));

        if (s.builtIn >= 0)
            xml->setAttribute ("builtIn", s.builtIn);

        xml->setAttribute ("start", exact (s.start));
        xml->setAttribute ("end", exact (s.end));
        xml->setAttribute ("root", s.root);
        xml->setAttribute ("volume", exact (s.volume));
        xml->setAttribute ("tune", exact (s.tune));
        xml->setAttribute ("attack", exact (s.attack));
        if (! juce::exactlyEqual (s.decay, 0.4f))
            xml->setAttribute ("decay", exact (s.decay));
        if (! juce::exactlyEqual (s.sustain, 1.0f))
            xml->setAttribute ("sustain", exact (s.sustain));
        xml->setAttribute ("release", exact (s.release));
        xml->setAttribute ("glide", exact (s.glide));
        xml->setAttribute ("oneShot", s.oneShot ? 1 : 0);
        xml->setAttribute ("mono", s.mono ? 1 : 0);
        if (s.reverse)
            xml->setAttribute ("reverse", 1);
        if (s.loop)
            xml->setAttribute ("loop", 1);
        if (s.loopStart > 0.0)
            xml->setAttribute ("loopStart", exact (s.loopStart));
        if (s.loopEnd > 0.0)
            xml->setAttribute ("loopEnd", exact (s.loopEnd));
        if (s.polyphony != 16)
            xml->setAttribute ("polyphony", s.polyphony);
        if (s.studioInstrument.isNotEmpty())
            xml->setAttribute ("studioInstrument", s.studioInstrument);
    }
    else if (instrument.type == Type::plugin)
    {
        parent.createNewChildElement ("PLUGIN");
    }
    else if (instrument.type == Type::synth)
    {
        auto* xml = parent.createNewChildElement ("SYNTH");

        for (const auto& parameter : SynthPatch::getParameters())
            xml->setAttribute (parameter.key, exact (instrument.synth.*parameter.value));
    }
    else if (instrument.type == Type::empty)
    {
        parent.createNewChildElement ("EMPTY");
    }
}

void writeNotes (juce::XmlElement& parent, const std::vector<Note>& notes)
{
    for (const auto& note : notes)
    {
        auto* n = parent.createNewChildElement ("NOTE");
        n->setAttribute ("start", exact (note.start));
        n->setAttribute ("length", exact (note.length));
        n->setAttribute ("pitch", note.pitch);
        n->setAttribute ("velocity", exact (note.velocity));

        if (note.rolls > 1)
            n->setAttribute ("rolls", note.rolls);

        if (note.chance < 1.0f)
            n->setAttribute ("chance", exact (note.chance));
    }
}

std::vector<Note> readNotes (const juce::XmlElement& parent, juce::int64& nextID)
{
    std::vector<Note> notes;

    for (const auto* n : parent.getChildWithTagNameIterator ("NOTE"))
    {
        auto& note = notes.emplace_back();
        note.id = nextID++;
        note.start = number (*n, "start", 0.0, 0.0, 4096.0);
        note.length = number (*n, "length", 0.25, 0.01, 4096.0);
        note.pitch = juce::jlimit (0, 127, n->getIntAttribute ("pitch", 60));
        note.velocity = (float) number (*n, "velocity", 0.8, 0.0, 1.0);
        note.rolls = juce::jlimit (1, Note::maxRolls, n->getIntAttribute ("rolls", 1));
        note.chance = (float) number (*n, "chance", 1.0, 0.0, 1.0);
    }

    return notes;
}

Instrument readInstrument (const juce::XmlElement& parent, const juce::File& folder)
{
    Instrument instrument;

    if (const auto* drums = parent.getChildByName ("DRUMS"))
    {
        instrument.type = Instrument::Type::drums;

        for (const auto* p : drums->getChildWithTagNameIterator ("PAD"))
        {
            if ((int) instrument.pads.size() == Instrument::numPads)
                break;

            auto& pad = instrument.pads.emplace_back();
            pad.name = p->getStringAttribute ("name");
            pad.builtIn = juce::jlimit (-1, Instrument::numBuiltIns - 1, p->getIntAttribute ("builtIn", -1));
            pad.file = fromPath (p->getStringAttribute ("file"), folder);

            if (pad.builtIn >= 0)
                pad.name = Instrument::getCurrentName (pad.name);

            pad.start = number (*p, "start", 0.0, 0.0, longest);
            pad.end = number (*p, "end", 0.0, 0.0, longest);
            pad.volume = (float) number (*p, "volume", 0.0, Song::silentDb, 12.0);
            pad.pan = (float) number (*p, "pan", 0.0, -1.0, 1.0);
            pad.tune = (float) number (*p, "tune", 0.0, -24.0, 24.0);
            pad.chokeGroup = juce::jlimit (0, 8, p->getIntAttribute ("chokeGroup"));
            pad.mute = p->getBoolAttribute ("mute");
            pad.solo = p->getBoolAttribute ("solo");
        }

        instrument.pads.resize ((size_t) Instrument::numPads);
    }
    else if (const auto* sampler = parent.getChildByName ("SAMPLER"))
    {
        instrument.type = Instrument::Type::sampler;
        auto& s = instrument.sampler;
        s.file = fromPath (sampler->getStringAttribute ("file"), folder);
        s.builtIn = sampler->getIntAttribute ("builtIn", -1);

        if (RecordedInstrument::find (s.builtIn) == nullptr)
            s.builtIn = juce::jlimit (-1, Instrument::numBuiltIns - 1, s.builtIn);

        s.start = number (*sampler, "start", 0.0, 0.0, longest);
        s.end = number (*sampler, "end", 0.0, 0.0, longest);
        s.root = juce::jlimit (0, 127, sampler->getIntAttribute ("root", 60));
        s.volume = (float) number (*sampler, "volume", 0.0, Song::silentDb, 12.0);
        s.tune = (float) number (*sampler, "tune", 0.0, -24.0, 24.0);
        s.attack = (float) number (*sampler, "attack", 0.001, 0.001, 5.0);
        s.decay = (float) number (*sampler, "decay", 0.4, 0.01, 5.0);
        s.sustain = (float) number (*sampler, "sustain", 1.0, 0.0, 1.0);
        s.release = (float) number (*sampler, "release", 0.1, 0.005, 5.0);
        s.glide = (float) number (*sampler, "glide", 0.0, 0.0, 1.0);
        s.oneShot = sampler->getBoolAttribute ("oneShot");
        s.mono = sampler->getBoolAttribute ("mono");
        s.reverse = sampler->getBoolAttribute ("reverse");
        s.loop = sampler->getBoolAttribute ("loop");
        s.loopStart = number (*sampler, "loopStart", 0.0, 0.0, longest);
        s.loopEnd = number (*sampler, "loopEnd", 0.0, 0.0, longest);
        s.polyphony = juce::jlimit (1, 48, sampler->getIntAttribute ("polyphony", 16));
        s.studioInstrument = sampler->getStringAttribute ("studioInstrument");
    }
    else if (const auto* synth = parent.getChildByName ("SYNTH"))
    {
        instrument.type = Instrument::Type::synth;

        for (const auto& parameter : SynthPatch::getParameters())
            instrument.synth.*parameter.value = (float) number (*synth, parameter.key, instrument.synth.*parameter.value, parameter.low, parameter.high);
    }

    if (parent.getChildByName ("PLUGIN") != nullptr)
        instrument.type = Instrument::Type::plugin;
    else if (parent.getChildByName ("EMPTY") != nullptr)
        instrument.type = Instrument::Type::empty;

    return instrument;
}

namespace
{
void writeCurve (juce::XmlElement& parent, const char* name, const Curve& curve)
{
    if (curve.isEmpty())
        return;

    auto* xml = parent.createNewChildElement (name);

    for (const auto& point : curve.points)
    {
        auto* p = xml->createNewChildElement ("POINT");
        p->setAttribute ("time", exact (point.time));
        p->setAttribute ("value", exact (point.value));
    }
}

Curve readCurve (const juce::XmlElement* xml, double low, double high)
{
    Curve curve;

    if (xml != nullptr)
        for (const auto* p : xml->getChildWithTagNameIterator ("POINT"))
            curve.add ({ number (*p, "time", 0.0, 0.0, longest), (float) number (*p, "value", 0.0, low, high) });

    return curve;
}

const char* const wheelNames[] { "BEND", "MODULATION", "PRESSURE" };
const char* const roleNames[] { "track", "group", "effect", "master", "pads" };

/** Everything the mixer needs. Other tracks are named by their place in the list, because ids are new after loading. */
void writeChannel (juce::XmlElement& t, const Track& track, const std::vector<Track>& tracks)
{
    const auto indexOf = [&] (juce::int64 trackID)
    {
        return (int) (std::find_if (tracks.begin(), tracks.end(), [=] (const auto& other) { return other.id == trackID; }) - tracks.begin());
    };

    t.setAttribute ("volume", exact (track.volume));
    t.setAttribute ("pan", exact (track.pan));
    t.setAttribute ("mute", track.mute ? 1 : 0);

    if (track.colour > 0)
        t.setAttribute ("colour", track.colour);

    if (! juce::exactlyEqual (track.pocket, 0.0f))
        t.setAttribute ("pocket", exact (track.pocket));

    for (size_t i = 0; i < track.drumPocket.size(); ++i)
        if (! juce::exactlyEqual (track.drumPocket[i], 0.0f))
            t.setAttribute ("pocket" + juce::String (i + 1), exact (track.drumPocket[i]));

    if (track.pads != 0)
        t.setAttribute ("pads", track.pads);

    if (track.folded)
        t.setAttribute ("folded", 1);

    if (track.height > 0)
        t.setAttribute ("height", track.height);

    if (track.isBus())
        t.setAttribute ("role", roleNames[(int) track.role]);

    if (track.output != 0)
        t.setAttribute ("output", indexOf (track.output));

    writeCurve (t, "VOLUME", track.volumeCurve);
    writeCurve (t, "PAN", track.panCurve);

    for (size_t i = 0; i < track.wheels.size(); ++i)
        writeCurve (t, wheelNames[i], track.wheels[i]);

    for (const auto& send : track.sends)
    {
        auto* s = t.createNewChildElement ("SEND");
        s->setAttribute ("target", indexOf (send.target));
        s->setAttribute ("level", exact (send.level));

        if (send.preFader)
            s->setAttribute ("preFader", 1);

        writeCurve (*s, "LEVEL", send.automation);
    }

    for (const auto& insert : track.inserts)
    {
        auto* i = t.createNewChildElement ("INSERT");
        i->setAttribute ("plugin", insert.plugin);
        i->setAttribute ("name", insert.name);
        i->setAttribute ("bypass", insert.bypass ? 1 : 0);

        if (insert.sidechain != 0)
            i->setAttribute ("sidechain", indexOf (insert.sidechain));

        if (! insert.state.isEmpty())
            i->createNewChildElement ("STATE")->addTextElement (insert.state.toBase64Encoding());

        for (const auto& parameter : insert.automation)
        {
            if (parameter.curve.isEmpty())
                continue;

            auto* p = i->createNewChildElement ("PARAMETER");
            p->setAttribute ("key", parameter.key);
            p->setAttribute ("name", parameter.name);
            writeCurve (*p, "VALUE", parameter.curve);
        }

        for (const auto& control : insert.controls)
        {
            auto* c = i->createNewChildElement ("CONTROL");
            c->setAttribute ("key", control.key);
            c->setAttribute ("source", control.source.toString());
            c->setAttribute ("mode", (int) control.mode);
        }
    }
}

/** Tracks and plugins go by their place here too, -1 is the master. */
void writeMix (juce::XmlElement& m, const Song& song, const Mix& mix)
{
    for (const auto& channel : mix.channels)
    {
        const auto* track = song.findTrack (channel.trackID);

        if (track == nullptr)
            continue;

        auto* c = m.createNewChildElement ("CHANNEL");
        const auto indexOf = [&] (juce::int64 id) { return (int) (std::find_if (song.tracks.begin(), song.tracks.end(), [=] (const auto& t) { return t.id == id; }) - song.tracks.begin()); };
        c->setAttribute ("track", channel.trackID == Song::masterID ? -1 : indexOf (channel.trackID));
        c->setAttribute ("volume", exact (channel.volume));
        c->setAttribute ("pan", exact (channel.pan));
        c->setAttribute ("mute", channel.mute ? 1 : 0);

        for (const auto& send : channel.sends)
            if (song.findTrack (send.target) != nullptr)
            {
                auto* s = c->createNewChildElement ("SEND");
                s->setAttribute ("target", indexOf (send.target));
                s->setAttribute ("level", exact (send.level));
                s->setAttribute ("preFader", send.preFader ? 1 : 0);
            }

        for (const auto& insert : channel.inserts)
            if (const auto place = std::find_if (track->inserts.begin(), track->inserts.end(), [&] (const auto& i) { return i.id == insert.insertID; }); place != track->inserts.end())
            {
                auto* i = c->createNewChildElement ("INSERT");
                i->setAttribute ("index", (int) (place - track->inserts.begin()));
                i->setAttribute ("bypass", insert.bypass ? 1 : 0);

                if (! insert.state.isEmpty())
                    i->createNewChildElement ("STATE")->addTextElement (insert.state.toBase64Encoding());
            }
    }
}

/** Every track has to be there already. */
void readMix (const juce::XmlElement& m, Song& song, Mix& mix)
{
    mix = {};
    mix.used = true;
    mix.id = song.nextID++;

    for (const auto* c : m.getChildWithTagNameIterator ("CHANNEL"))
    {
        const int index = c->getIntAttribute ("track", -2);

        if (index < -1 || index >= (int) song.tracks.size())
            continue;

        const auto& track = index < 0 ? song.master : song.tracks[(size_t) index];
        auto& channel = mix.channels.emplace_back();
        channel.trackID = index < 0 ? Song::masterID : track.id;
        channel.volume = (float) number (*c, "volume", 0.0, Song::silentDb, 6.0);
        channel.pan = (float) number (*c, "pan", 0.0, -1.0, 1.0);
        channel.mute = c->getBoolAttribute ("mute");

        for (const auto* s : c->getChildWithTagNameIterator ("SEND"))
            if (const int target = s->getIntAttribute ("target", -1); juce::isPositiveAndBelow (target, (int) song.tracks.size()))
                channel.sends.push_back ({ song.tracks[(size_t) target].id, (float) number (*s, "level", -12.0, Song::silentDb, 6.0), s->getBoolAttribute ("preFader") });

        for (const auto* i : c->getChildWithTagNameIterator ("INSERT"))
            if (const int place = i->getIntAttribute ("index", -1); juce::isPositiveAndBelow (place, (int) track.inserts.size()))
            {
                auto& insert = channel.inserts.emplace_back();
                insert.insertID = track.inserts[(size_t) place].id;
                insert.bypass = i->getBoolAttribute ("bypass");

                if (const auto* state = i->getChildByName ("STATE"))
                    insert.state.fromBase64Encoding (state->getAllSubText().trim());
            }
    }
}

void readChannel (const juce::XmlElement& t, Track& track, juce::int64& nextID)
{
    track.volume = (float) number (t, "volume", 0.0, Song::silentDb, 6.0);
    track.pan = (float) number (t, "pan", 0.0, -1.0, 1.0);
    track.mute = t.getBoolAttribute ("mute");
    track.pocket = (float) number (t, "pocket", 0.0, -Track::maxPocket, Track::maxPocket);

    for (size_t i = 0; i < track.drumPocket.size(); ++i)
        track.drumPocket[i] = (float) number (t, ("pocket" + juce::String (i + 1)).toRawUTF8(), 0.0, -Track::maxPocket, Track::maxPocket);

    track.volumeCurve = readCurve (t.getChildByName ("VOLUME"), Song::silentDb, 6.0);
    track.panCurve = readCurve (t.getChildByName ("PAN"), -1.0, 1.0);

    for (size_t i = 0; i < track.wheels.size(); ++i)
        track.wheels[i] = readCurve (t.getChildByName (wheelNames[i]), i == bendWheel ? -1.0 : 0.0, 1.0);

    for (const auto* i : t.getChildWithTagNameIterator ("INSERT"))
    {
        auto& insert = track.inserts.emplace_back();
        insert.id = nextID++;
        insert.plugin = i->getStringAttribute ("plugin");
        insert.name = i->getStringAttribute ("name");
        insert.bypass = i->getBoolAttribute ("bypass");

        if (const auto* state = i->getChildByName ("STATE"))
            insert.state.fromBase64Encoding (state->getAllSubText().trim());

        for (const auto* p : i->getChildWithTagNameIterator ("PARAMETER"))
            insert.automation.push_back ({ p->getStringAttribute ("key"), p->getStringAttribute ("name"), readCurve (p->getChildByName ("VALUE"), 0.0, 1.0) });

        for (const auto* c : i->getChildWithTagNameIterator ("CONTROL"))
            if (const auto source = ControlSource::fromString (c->getStringAttribute ("source")); source.isValid())
                insert.controls.push_back ({ c->getStringAttribute ("key"), source, toControlMode (c->getIntAttribute ("mode")) });
    }
}

void writeClip (juce::XmlElement& c, const Clip& clip, const juce::File& projectFolder)
{
    c.setAttribute ("file", toPath (clip.file, projectFolder));
    c.setAttribute ("fileStart", exact (clip.fileStart));
    c.setAttribute ("fileLength", exact (clip.fileLength));
    c.setAttribute ("start", exact (clip.start));
    c.setAttribute ("end", exact (clip.end));
    c.setAttribute ("fadeIn", exact (clip.fadeIn));
    c.setAttribute ("fadeOut", exact (clip.fadeOut));

    if (! juce::exactlyEqual (clip.fadeInCurve, 0.0f))
        c.setAttribute ("fadeInCurve", exact (clip.fadeInCurve));

    if (! juce::exactlyEqual (clip.fadeOutCurve, 0.0f))
        c.setAttribute ("fadeOutCurve", exact (clip.fadeOutCurve));

    if (clip.autoFadeIn)
        c.setAttribute ("autoFadeIn", 1);

    if (clip.autoFadeOut)
        c.setAttribute ("autoFadeOut", 1);

    if (! juce::exactlyEqual (clip.stretch, 1.0))
        c.setAttribute ("stretch", exact (clip.stretch));

    if (! juce::exactlyEqual (clip.pitch, 0.0f))
        c.setAttribute ("pitch", exact (clip.pitch));

    if (clip.followsTempo)
        c.setAttribute ("followsTempo", 1);

    if (! juce::exactlyEqual (clip.gain, 0.0f))
        c.setAttribute ("gain", exact (clip.gain));

    writeCurve (c, "GAIN", clip.gainCurve);

    if (clip.muted)
        c.setAttribute ("muted", 1);

    if (clip.reversed)
        c.setAttribute ("reversed", 1);

    if (clip.inverted)
        c.setAttribute ("inverted", 1);

    for (const auto& point : clip.warp)
    {
        auto* p = c.createNewChildElement ("WARP");
        p->setAttribute ("file", exact (point.file));
        p->setAttribute ("place", exact (point.place));

        if (point.isEnd)
            p->setAttribute ("end", 1);
    }
}

/** Without a file, the clip has no length. */
Clip readClip (const juce::XmlElement& c, const juce::File& projectFolder, juce::int64& nextID)
{
    Clip clip;
    const auto path = c.getStringAttribute ("file");

    if (path.isEmpty())
        return clip;

    clip.id = nextID++;
    clip.file = fromPath (path, projectFolder);
    clip.fileStart = number (c, "fileStart", 0.0, -longest, longest);
    clip.fileLength = number (c, "fileLength", 0.0, 0.0, longest);
    clip.start = number (c, "start", 0.0, 0.0, longest);
    clip.end = number (c, "end", 0.0, 0.0, longest);
    clip.fadeIn = number (c, "fadeIn", 0.0, 0.0, longest);
    clip.fadeOut = number (c, "fadeOut", 0.0, 0.0, longest);
    clip.fadeInCurve = (float) number (c, "fadeInCurve", 0.0, -1.0, 1.0);
    clip.fadeOutCurve = (float) number (c, "fadeOutCurve", 0.0, -1.0, 1.0);
    clip.autoFadeIn = c.getBoolAttribute ("autoFadeIn");
    clip.autoFadeOut = c.getBoolAttribute ("autoFadeOut");
    clip.stretch = number (c, "stretch", 1.0, Clip::minStretch, Clip::maxStretch);
    clip.pitch = (float) number (c, "pitch", 0.0, -24.0, 24.0);
    clip.followsTempo = c.getBoolAttribute ("followsTempo");
    clip.gain = (float) number (c, "gain", 0.0, Clip::minGain, Clip::maxGain);
    clip.gainCurve = readCurve (c.getChildByName ("GAIN"), Clip::lowestLineGain, Clip::highestLineGain);
    clip.muted = c.getBoolAttribute ("muted");
    clip.reversed = c.getBoolAttribute ("reversed");
    clip.inverted = c.getBoolAttribute ("inverted");

    for (const auto* p : c.getChildWithTagNameIterator ("WARP"))
    {
        const Clip::WarpPoint point { number (*p, "file", 0.0, 0.0, longest), number (*p, "place", 0.0, 0.0, longest), p->getBoolAttribute ("end") };
        const auto last = clip.warp.empty() ? Clip::WarpPoint() : clip.warp.back();
        const double length = clip.getFileLength();

        if (point.file > last.file && point.place > last.place && point.file < length && point.place < length) // otherwise time would run backwards
            clip.warp.push_back (point);
    }

    clip.constrain();
    return clip;
}
}

std::unique_ptr<juce::XmlElement> Song::toXml (const juce::File& projectFolder) const
{
    auto xml = std::make_unique<juce::XmlElement> ("M4NUDAW");
    xml->setAttribute ("version", 3);
    xml->setAttribute ("bpm", exact (bpm));
    xml->setAttribute ("beatsPerBar", beatsPerBar);

    for (const auto& tempo : tempos)
    {
        auto* t = xml->createNewChildElement ("TEMPO");
        t->setAttribute ("beat", exact (tempo.beat));
        t->setAttribute ("bpm", exact (tempo.bpm));
    }

    for (const auto& metre : metres)
    {
        auto* m = xml->createNewChildElement ("METRE");
        m->setAttribute ("beat", exact (metre.beat));
        m->setAttribute ("beatsPerBar", metre.beatsPerBar);
    }

    if (scale > 0)
    {
        xml->setAttribute ("scale", NoteTools::getScales()[(size_t) scale].key);
        xml->setAttribute ("scaleRoot", scaleRoot);
    }

    xml->setAttribute ("punch", punch ? 1 : 0);
    xml->setAttribute ("loop", loop ? 1 : 0);

    if (! autoCrossfade)
        xml->setAttribute ("autoCrossfade", 0);

    xml->setAttribute ("punchIn", exact (punchIn));
    xml->setAttribute ("punchOut", exact (punchOut));

    if (reference != juce::File())
    {
        auto* r = xml->createNewChildElement ("REFERENCE");
        r->setAttribute ("file", toPath (reference, projectFolder));
        r->setAttribute ("start", exact (referenceStart));
        r->setAttribute ("matched", referenceMatched ? 1 : 0);
    }

    for (const auto& section : sections)
    {
        auto* s = xml->createNewChildElement ("SECTION");
        s->setAttribute ("name", section.name);
        s->setAttribute ("start", exact (section.start));
        s->setAttribute ("end", exact (section.end));

        if (section.link != 0)
            s->setAttribute ("link", section.link);
    }

    for (const auto& line : lyrics)
    {
        auto* l = xml->createNewChildElement ("LYRIC");
        l->setAttribute ("beat", exact (line.beat));
        l->setAttribute ("text", line.text);
    }

    for (const auto& marker : markers)
    {
        const auto plays = [&] (const std::vector<Clip>& clips) { return std::any_of (clips.begin(), clips.end(), [&] (const auto& c) { return c.file == marker.file; }); };

        if (std::none_of (tracks.begin(), tracks.end(), [&] (const auto& t) { return plays (t.clips) || std::any_of (t.takes.begin(), t.takes.end(), [&] (const auto& take) { return plays (take.clips); }); }))
            continue; // its recording is gone

        auto* m = xml->createNewChildElement ("MARKER");
        m->setAttribute ("file", toPath (marker.file, projectFolder));
        m->setAttribute ("time", exact (marker.time));
        m->setAttribute ("name", marker.name);
    }

    writeChannel (*xml->createNewChildElement ("MASTER"), master, tracks);

    if (mix != 0)
        xml->setAttribute ("mix", mix);

    for (size_t i = 0; i < mixes.size(); ++i)
        if (mixes[i].used)
        {
            auto* m = xml->createNewChildElement ("MIX");
            m->setAttribute ("index", (int) i);
            writeMix (*m, *this, mixes[i]);
        }

    for (const auto& track : tracks)
    {
        auto* t = xml->createNewChildElement ("TRACK");
        t->setAttribute ("name", track.name);

        if (track.kind != Track::Kind::audio)
        {
            static constexpr const char* kindNames[] { "audio", "instrument", "midi", "drum" };
            t->setAttribute ("kind", kindNames[(int) track.kind]);
        }

        if (track.midiChannel > 0)
            t->setAttribute ("midiChannel", track.midiChannel);

        if (track.instrumentInstanceId != 0)
        {
            const auto it = std::find_if (instrumentRack.begin(), instrumentRack.end(),
                                          [id = track.instrumentInstanceId] (const auto& inst) { return inst.id == id; });
            if (it != instrumentRack.end())
                t->setAttribute ("instrumentInstance", (int) (it - instrumentRack.begin()));
        }

        writeChannel (*t, track, tracks);
        t->setAttribute ("solo", track.solo ? 1 : 0);
        t->setAttribute ("armed", track.armed ? 1 : 0);
        t->setAttribute ("inputLeft", track.inputLeft);
        t->setAttribute ("inputRight", track.inputRight);

        if (track.isFrozen())
        {
            t->setAttribute ("frozen", toPath (track.frozen, projectFolder));
            t->setAttribute ("frozenLength", exact (track.frozenLength));
        }

        for (const auto& clip : track.clips)
            writeClip (*t->createNewChildElement ("CLIP"), clip, projectFolder);

        for (const auto& take : track.takes)
        {
            auto* c = t->createNewChildElement ("TAKE");
            c->setAttribute ("name", take.name);

            for (const auto& clip : take.clips)
                writeClip (*c->createNewChildElement ("CLIP"), clip, projectFolder);
        }

        writeInstrument (*t, track.instrument, projectFolder);

        for (const auto& clip : track.noteClips)
        {
            auto* c = t->createNewChildElement ("PATTERN");
            c->setAttribute ("start", exact (clip.start));
            c->setAttribute ("end", exact (clip.end));
            c->setAttribute ("contentStart", exact (clip.contentStart));
            c->setAttribute ("patternLength", exact (clip.patternLength));

            if (clip.muted)
                c->setAttribute ("muted", 1);

            c->setAttribute ("swing", exact (clip.swing));

            if (clip.variant != 0)
                c->setAttribute ("variant", clip.variant);

            writeNotes (*c, clip.notes);
        }

        for (size_t i = 0; i < track.variants.size(); ++i)
        {
            const auto& variant = track.variants[i];

            if (! variant.used)
                continue;

            auto* v = t->createNewChildElement ("VARIANT");
            v->setAttribute ("number", (int) i + 1);
            v->setAttribute ("patternLength", exact (variant.patternLength));
            v->setAttribute ("swing", exact (variant.swing));
            writeNotes (*v, variant.notes);
        }
    }

    if (! instrumentRack.empty())
    {
        auto* rackEl = xml->createNewChildElement ("INSTRUMENT_RACK");
        static constexpr const char* instTypeNames[] { "sampler", "synth", "drumMachine", "plugin" };
        const auto trackIndexOf = [this] (juce::int64 id)
        {
            return (int) (std::find_if (tracks.begin(), tracks.end(), [=] (const auto& tr) { return tr.id == id; }) - tracks.begin());
        };

        for (const auto& inst : instrumentRack)
        {
            auto* el = rackEl->createNewChildElement ("INSTANCE");
            el->setAttribute ("name", inst.name);
            el->setAttribute ("type", instTypeNames[(int) inst.type]);
            if (inst.presetName.isNotEmpty())
                el->setAttribute ("preset", inst.presetName);
            if (inst.pluginKey.isNotEmpty())
                el->setAttribute ("plugin", inst.pluginKey);
            if (inst.instrumentId.isNotEmpty())
                el->setAttribute ("instrumentId", inst.instrumentId);
            if (inst.audioOutput != 0)
                el->setAttribute ("audioOutput", trackIndexOf (inst.audioOutput));
            if (inst.midiInputChannel > 0)
                el->setAttribute ("midiChannel", inst.midiInputChannel);
            writeInstrument (*el, inst.instrument, projectFolder);
            if (! inst.parameterState.isEmpty())
                el->createNewChildElement ("STATE")->addTextElement (inst.parameterState.toBase64Encoding());
        }
    }

    return xml;
}

juce::Result Song::fromXml (const juce::XmlElement& xml, const juce::File& projectFolder, Song& result)
{
    if (! xml.hasTagName ("M4NUDAW"))
        return juce::Result::fail ("Die Datei ist kein AS1-PAC-Projekt.");

    if (xml.getIntAttribute ("version") > 3)
        return juce::Result::fail ("Das Projekt wurde mit einer neueren Version von AS1 PAC erstellt.");

    Song song;
    song.bpm = number (xml, "bpm", 120.0, 20.0, 400.0);
    song.beatsPerBar = juce::jlimit (1, 16, xml.getIntAttribute ("beatsPerBar", 4));
    {
        std::vector<Tempo> readTempos;
        std::vector<Metre> readMetres;

        for (const auto* t : xml.getChildWithTagNameIterator ("TEMPO"))
            readTempos.push_back ({ number (*t, "beat", 0.0, 0.001, longest), number (*t, "bpm", 120.0, minBpm, maxBpm) });

        for (const auto* m : xml.getChildWithTagNameIterator ("METRE"))
            readMetres.push_back ({ number (*m, "beat", 0.0, 1.0, longest), m->getIntAttribute ("beatsPerBar", 4) });

        song.setTempos (std::move (readTempos), false);
        song.setMetres (std::move (readMetres));
    }
    song.scaleRoot = juce::jlimit (0, 11, xml.getIntAttribute ("scaleRoot"));

    if (const auto* r = xml.getChildByName ("REFERENCE"))
    {
        song.reference = fromPath (r->getStringAttribute ("file"), projectFolder);
        song.referenceStart = number (*r, "start", 0.0, 0.0, longest);
        song.referenceMatched = r->getBoolAttribute ("matched", true);
    }

    for (int i = 0; i < (int) NoteTools::getScales().size(); ++i)
        if (xml.getStringAttribute ("scale") == NoteTools::getScales()[(size_t) i].key)
            song.scale = i;

    if (const auto* m = xml.getChildByName ("MASTER"))
        readChannel (*m, song.master, song.nextID);
    else // up to version 2
        song.master.volume = (float) number (xml, "masterVolume", 0.0, silentDb, 6.0);

    song.punch = xml.getBoolAttribute ("punch");
    song.loop = xml.getBoolAttribute ("loop");
    song.autoCrossfade = xml.getBoolAttribute ("autoCrossfade", true);
    song.punchIn = number (xml, "punchIn", 0.0, 0.0, longest);
    song.punchOut = number (xml, "punchOut", 0.0, 0.0, longest);

    for (const auto* s : xml.getChildWithTagNameIterator ("SECTION"))
        if (const double from = number (*s, "start", 0.0, 0.0, longest), to = number (*s, "end", 0.0, 0.0, longest); to > from)
            song.findSection (song.addSection (s->getStringAttribute ("name"), from, to))->link = juce::jlimit (0, 1000000, s->getIntAttribute ("link"));

    for (const auto* l : xml.getChildWithTagNameIterator ("LYRIC"))
        if (const auto text = l->getStringAttribute ("text"); text.isNotEmpty())
            song.lyrics.push_back ({ number (*l, "beat", 0.0, 0.0, longest), text });

    for (const auto* m : xml.getChildWithTagNameIterator ("MARKER"))
        if (const auto path = m->getStringAttribute ("file"); path.isNotEmpty())
            song.addMarker ({ fromPath (path, projectFolder), number (*m, "time", 0.0, 0.0, longest), m->getStringAttribute ("name") });

    std::stable_sort (song.lyrics.begin(), song.lyrics.end(), [] (const auto& a, const auto& b) { return a.beat < b.beat; });

    for (const auto* t : xml.getChildWithTagNameIterator ("TRACK"))
    {
        auto& track = song.addTrack (t->getStringAttribute ("name"));
        track.role = t->getStringAttribute ("role") == "group" ? Track::Role::group
                   : t->getStringAttribute ("role") == "effect" ? Track::Role::effect
                   : t->getStringAttribute ("role") == "pads" ? Track::Role::pads : Track::Role::track;
        const auto kindStr = t->getStringAttribute ("kind");
        track.kind = kindStr == "instrument" ? Track::Kind::instrument
                   : kindStr == "midi"       ? Track::Kind::midi
                   : kindStr == "drum"       ? Track::Kind::drum
                                             : Track::Kind::audio;
        track.midiChannel = juce::jlimit (0, 16, t->getIntAttribute ("midiChannel"));
        track.pads = track.role == Track::Role::pads ? t->getIntAttribute ("pads") & ((1 << Instrument::numPads) - 1) : 0;
        readChannel (*t, track, song.nextID);
        track.solo = t->getBoolAttribute ("solo");
        track.colour = juce::jlimit (0, 8, t->getIntAttribute ("colour"));
        track.folded = t->getBoolAttribute ("folded");
        track.height = juce::jlimit (0, 2000, t->getIntAttribute ("height"));
        track.armed = t->getBoolAttribute ("armed");
        track.frozen = fromPath (t->getStringAttribute ("frozen"), projectFolder);
        track.frozenLength = t->getDoubleAttribute ("frozenLength");

        if (! track.frozen.existsAsFile() || ! std::isfinite (track.frozenLength) || track.frozenLength <= 0.0)
            track.thaw(); // everything it was made from is still there
        track.inputLeft = juce::jmax (0, t->getIntAttribute ("inputLeft"));
        track.inputRight = juce::jmax (-1, t->getIntAttribute ("inputRight", -1));

        for (const auto* c : t->getChildWithTagNameIterator ("CLIP"))
            if (const auto clip = readClip (*c, projectFolder, song.nextID); clip.getLength() > 0.0)
                track.clips.push_back (clip);

        for (const auto* c : t->getChildWithTagNameIterator ("TAKE"))
        {
            Take take { c->getStringAttribute ("name"), {} };

            if (const auto clip = readClip (*c, projectFolder, song.nextID); clip.getLength() > 0.0) // 0.8.0
                take.clips.push_back (clip);

            for (const auto* piece : c->getChildWithTagNameIterator ("CLIP"))
                if (const auto clip = readClip (*piece, projectFolder, song.nextID); clip.getLength() > 0.0)
                    take.clips.push_back (clip);

            if (! take.clips.empty())
                track.takes.push_back (std::move (take));
        }

        track.instrument = readInstrument (*t, projectFolder);

        // Named after its sound, not by somebody
        if (const auto now = Instrument::getCurrentName (track.name); now == track.instrument.getSoundName())
            track.name = now;

        for (const auto* c : t->getChildWithTagNameIterator ("PATTERN"))
        {
            NoteClip clip;
            clip.id = song.nextID++;
            clip.start = number (*c, "start", 0.0, 0.0, longest);
            clip.end = number (*c, "end", 4.0, 0.0, longest);
            clip.contentStart = number (*c, "contentStart", clip.start, -longest, longest);
            clip.patternLength = number (*c, "patternLength", 4.0, 0.25, 4096.0);
            clip.muted = c->getBoolAttribute ("muted");
            clip.swing = (float) number (*c, "swing", 0.0, 0.0, 0.5);

            clip.variant = juce::jlimit (0, Track::numVariants, c->getIntAttribute ("variant"));
            clip.notes = readNotes (*c, song.nextID);

            if (clip.getLength() > 0.0)
                track.noteClips.push_back (std::move (clip));
        }

        for (const auto* v : t->getChildWithTagNameIterator ("VARIANT"))
            if (const int index = v->getIntAttribute ("number"); index >= 1 && index <= Track::numVariants)
                track.variants[(size_t) index - 1] = { true, number (*v, "patternLength", 4.0, 0.25, 4096.0), (float) number (*v, "swing", 0.0, 0.0, 0.5), readNotes (*v, song.nextID) };

        for (auto& clip : track.noteClips)
            if (clip.variant != 0 && ! track.variants[(size_t) clip.variant - 1].used)
                clip.variant = 0;
    }

    const auto readSidechains = [&] (const juce::XmlElement& t, Track& track)
    {
        size_t place = 0;

        for (const auto* i : t.getChildWithTagNameIterator ("INSERT"))
            if (const int source = i->getIntAttribute ("sidechain", -1), number = (int) place++; juce::isPositiveAndBelow (source, (int) song.tracks.size()) && song.tracks[(size_t) source].id != track.id)
                track.inserts[(size_t) number].sidechain = song.tracks[(size_t) source].id;
    };

    if (const auto* m = xml.getChildByName ("MASTER"))
        readSidechains (*m, song.master);

    // Only now every track is there. A damaged file must not make circles or lead nowhere.
    size_t index = 0;

    for (const auto* t : xml.getChildWithTagNameIterator ("TRACK"))
    {
        auto& track = song.tracks[index++];
        readSidechains (*t, track);
        const auto find = [&] (int place, Track::Role role) -> juce::int64
        {
            return juce::isPositiveAndBelow (place, (int) song.tracks.size()) && song.tracks[(size_t) place].role == role ? song.tracks[(size_t) place].id : 0;
        };

        if (track.role == Track::Role::track)
            track.output = find (t->getIntAttribute ("output", -1), Track::Role::group);
        else if (track.role == Track::Role::pads)
            track.output = find (t->getIntAttribute ("output", -1), Track::Role::track);

        if (track.role == Track::Role::effect)
            continue;

        for (const auto* s : t->getChildWithTagNameIterator ("SEND"))
            if (const auto target = find (s->getIntAttribute ("target", -1), Track::Role::effect); target != 0 && track.findSend (target) == nullptr)
                track.sends.push_back ({ target, (float) number (*s, "level", -12.0, silentDb, 6.0), readCurve (s->getChildByName ("LEVEL"), silentDb, 6.0), s->getBoolAttribute ("preFader") });
    }

    song.mix = juce::jlimit (0, numMixes - 1, xml.getIntAttribute ("mix"));

    for (const auto* m : xml.getChildWithTagNameIterator ("MIX"))
        if (const int place = m->getIntAttribute ("index", -1); juce::isPositiveAndBelow (place, numMixes))
            readMix (*m, song, song.mixes[(size_t) place]);

    if (const auto* rackEl = xml.getChildByName ("INSTRUMENT_RACK"))
    {
        for (const auto* el : rackEl->getChildWithTagNameIterator ("INSTANCE"))
        {
            auto& inst = song.instrumentRack.emplace_back();
            inst.id = song.nextID++;
            inst.name = el->getStringAttribute ("name");
            const auto tStr = el->getStringAttribute ("type");
            inst.type = tStr == "sampler"     ? InstrumentInstance::Type::sampler
                      : tStr == "drumMachine" ? InstrumentInstance::Type::drumMachine
                      : tStr == "plugin"      ? InstrumentInstance::Type::plugin
                                              : InstrumentInstance::Type::synth;
            inst.presetName = el->getStringAttribute ("preset");
            inst.pluginKey = el->getStringAttribute ("plugin");
            inst.instrumentId = el->getStringAttribute ("instrumentId");
            inst.midiInputChannel = juce::jlimit (0, 16, el->getIntAttribute ("midiChannel"));
            if (const int outIdx = el->getIntAttribute ("audioOutput", -1);
                juce::isPositiveAndBelow (outIdx, (int) song.tracks.size()) && song.tracks[(size_t) outIdx].role == Track::Role::group)
                inst.audioOutput = song.tracks[(size_t) outIdx].id;
            inst.instrument = readInstrument (*el, projectFolder);
            if (const auto* stateEl = el->getChildByName ("STATE"))
                inst.parameterState.fromBase64Encoding (stateEl->getAllSubText().trim());
        }

        size_t trIdx = 0;
        for (const auto* t : xml.getChildWithTagNameIterator ("TRACK"))
        {
            if (trIdx >= song.tracks.size())
                break;

            if (const int instIdx = t->getIntAttribute ("instrumentInstance", -1);
                juce::isPositiveAndBelow (instIdx, (int) song.instrumentRack.size()))
                song.tracks[trIdx].instrumentInstanceId = song.instrumentRack[(size_t) instIdx].id;

            ++trIdx;
        }
    }

    song.removeLostChannels();
    result = std::move (song);
    return juce::Result::ok();
}
