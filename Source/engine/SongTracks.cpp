#include "Song.h"

#include <functional>
#include <map>

// The order of the tracks, and copies of whole ones.

namespace
{
/** The group a track lies in, or the drum track of a pad channel. 0: none. */
juce::int64 getFolder (const Track& track) noexcept      { return track.role == Track::Role::track || track.role == Track::Role::pads ? track.output : 0; }
}

bool Song::isFolded (const Track& track) const noexcept
{
    const auto folder = getFolder (track);
    const auto* group = folder != 0 ? findTrack (folder) : nullptr;
    return group != nullptr && (group->folded || (track.role == Track::Role::pads && isFolded (*group)));
}

bool Song::liesIn (const Track& track, juce::int64 folderID) const noexcept
{
    const auto folder = getFolder (track);

    if (folder == 0 || folder == folderID)
        return folder != 0;

    const auto* drums = track.role == Track::Role::pads ? findTrack (folder) : nullptr;
    return drums != nullptr && folderID != 0 && getFolder (*drums) == folderID;
}

void Song::toggleArmed (juce::int64 trackID, bool several)
{
    const auto* track = findTrack (trackID);

    if (track == nullptr || track->isBus())
        return;

    const bool on = ! track->armed;

    for (auto& t : tracks)
        t.armed = t.id == trackID ? on : t.armed && (several || ! on);
}

void Song::gatherGroups()
{
    // A track whose group is gone must not get lost here: it goes to the master.
    for (auto& track : tracks)
        if (const auto folder = getFolder (track); folder != 0 && track.role == Track::Role::track)
            if (const auto* group = findTrack (folder); group == nullptr || group->role != Track::Role::group)
                track.output = 0;

    std::vector<Track> ordered;
    ordered.reserve (tracks.size());

    // By place, because what has been moved away must not be looked at again.
    std::vector<juce::int64> ids, folders;

    for (const auto& track : tracks)
    {
        ids.push_back (track.id);
        folders.push_back (getFolder (track));
    }

    const std::function<void (juce::int64)> gather = [&] (juce::int64 folder)
    {
        for (size_t i = 0; i < ids.size(); ++i)
            if (folders[i] == folder)
            {
                ordered.push_back (std::move (tracks[i]));
                gather (ids[i]);
            }
    };
    gather (0);

    jassert (ordered.size() == tracks.size());
    tracks = std::move (ordered);
}

void Song::moveTrack (juce::int64 trackID, juce::int64 beforeID, juce::int64 groupID)
{
    const auto* track = findTrack (trackID);

    if (track == nullptr || beforeID == trackID)
        return;

    const auto* group = findTrack (groupID);
    const auto belongs = [&] (const Track& t) { return t.id == trackID || liesIn (t, trackID); };
    std::vector<Track> block, rest;
    const auto folder = getFolder (*track);

    if (const auto* before = findTrack (beforeID); before != nullptr && belongs (*before))
        return;

    for (auto& t : tracks)
        (belongs (t) ? block : rest).push_back (t);

    if (const auto* before = findTrack (beforeID); track->role == Track::Role::pads && before != nullptr && getFolder (*before) != folder)
        return; // they stay with their drums

    if (block.front().role == Track::Role::track)
        block.front().output = group != nullptr && group->role == Track::Role::group ? groupID : 0;

    const auto place = std::find_if (rest.begin(), rest.end(), [=] (const auto& t) { return t.id == beforeID; });
    rest.insert (place, std::make_move_iterator (block.begin()), std::make_move_iterator (block.end()));
    tracks = std::move (rest);
    gatherGroups();
}

Song::TrackPlace Song::getPlaceAt (juce::int64 trackID, juce::int64 overID, bool lowerHalf) const
{
    const auto *track = findTrack (trackID), *over = findTrack (overID);

    if (track == nullptr || trackID == masterID || (over == nullptr && overID != 0) || (over != nullptr && (over == track || liesIn (*over, trackID))))
        return {};

    const bool isPads = track->role == Track::Role::pads;

    // Those stay with their drums.
    if (isPads && (over == nullptr || (over->id == track->output ? ! lowerHalf : getFolder (*over) != track->output)))
        return {};

    // Only what matters for the order, since this runs on every move of the mouse.
    Song outline;

    for (const auto& t : tracks)
    {
        auto& copy = outline.tracks.emplace_back();
        copy.id = t.id;
        copy.role = t.role;
        copy.output = t.output;
    }

    outline.gatherGroups();

    const auto getPlace = [&] (bool below)
    {
        TrackPlace place;

        if (over != nullptr)
        {
            auto next = std::find_if (tracks.begin(), tracks.end(), [&] (const auto& t) { return t.id == overID; });

            if (below)
                next = std::find_if (next + 1, tracks.end(), [this] (const auto& t) { return ! isFolded (t); });

            if (next != tracks.end() && (! isPads || getFolder (*next) == track->output))
                place.before = next->id;

            if (track->role == Track::Role::track)
            {
                const auto* drums = over->role == Track::Role::pads ? findTrack (over->output) : nullptr;
                place.group = over->role == Track::Role::group ? (below && ! over->folded ? overID : 0) : getFolder (drums != nullptr ? *drums : *over);
            }
        }

        // In front of itself means where it is, but maybe in another group.
        if (place.before == trackID)
        {
            const auto next = std::find_if (tracks.begin(), tracks.end(), [&] (const auto& t) { return t.id != trackID && ! liesIn (t, trackID) && &t > track; });
            place.before = next != tracks.end() && (! isPads || getFolder (*next) == track->output) ? next->id : 0;
        }

        auto moved = outline;
        moved.moveTrack (trackID, place.before, place.group);
        place.moves = ! std::equal (moved.tracks.begin(), moved.tracks.end(), outline.tracks.begin(), outline.tracks.end(),
                                    [] (const auto& a, const auto& b) { return a.id == b.id && a.output == b.output; });

        for (const auto& t : moved.tracks)
        {
            if (t.id == trackID)
                break;

            if (! isFolded (*findTrack (t.id)))
                place.above = t.id;
        }

        return place;
    };

    const auto place = getPlace (lowerHalf);
    return place.moves || over == nullptr ? place : getPlace (! lowerHalf);
}

void Song::stepTrack (juce::int64 trackID, int direction)
{
    gatherGroups();
    const auto* track = findTrack (trackID);

    if (track == nullptr)
        return;

    const auto folder = getFolder (*track);
    std::vector<juce::int64> siblings;

    for (const auto& t : tracks)
        if (getFolder (t) == folder)
            siblings.push_back (t.id);

    const auto here = std::find (siblings.begin(), siblings.end(), trackID) - siblings.begin();
    const auto next = here + (direction < 0 ? -1 : 2);

    if (next < 0 || (direction > 0 && here + 1 >= (std::ptrdiff_t) siblings.size()))
        return;

    moveTrack (trackID, next < (std::ptrdiff_t) siblings.size() ? siblings[(size_t) next] : 0, folder);
}

//==============================================================================
namespace
{
/** True if some of the sound of one track gets into the other one. Side chains count only if they are in the list. */
bool leadsTo (const Song& song, const std::vector<Song::Sidechain>& sidechains, juce::int64 from, juce::int64 to)
{
    std::set<juce::int64> seen { from };
    std::vector<juce::int64> open { from };

    while (! open.empty())
    {
        const auto* track = song.findTrack (open.back());
        open.pop_back();

        if (track == nullptr)
            continue;

        if (track->id == to)
            return true;

        const auto visit = [&] (juce::int64 next) { if (next != 0 && seen.insert (next).second) open.push_back (next); };
        visit (getFolder (*track) != 0 ? track->output : track->role == Track::Role::master ? 0 : Song::masterID);

        for (const auto& send : track->sends)
            visit (send.target);

        for (const auto& sidechain : sidechains)
            if (sidechain.source == track->id)
                visit (sidechain.target);
    }

    return false;
}
}

std::vector<Song::Sidechain> Song::getSidechains() const
{
    std::vector<Sidechain> result;
    forEachChannel ([&] (const Track& track)
    {
        for (const auto& insert : track.inserts)
            if (insert.sidechain != 0 && findTrack (insert.sidechain) != nullptr && ! leadsTo (*this, result, track.id, insert.sidechain))
                result.push_back ({ insert.id, insert.sidechain, track.id });
    });
    return result;
}

bool Song::canListen (juce::int64 target, juce::int64 source) const
{
    return source != masterID && ! leadsTo (*this, getSidechains(), target, source);
}

std::set<juce::int64> Song::getSources (juce::int64 trackID) const
{
    const auto sidechains = getSidechains();
    std::set<juce::int64> result;
    std::vector<juce::int64> open { trackID };

    while (! open.empty())
    {
        const auto target = open.back();
        open.pop_back();

        for (const auto& track : tracks)
            if (track.id != trackID && result.count (track.id) == 0
                 && (track.output == target || std::any_of (track.sends.begin(), track.sends.end(), [=] (const auto& s) { return s.target == target; })
                      || std::any_of (sidechains.begin(), sidechains.end(), [&] (const auto& s) { return s.source == track.id && s.target == target; })))
            {
                result.insert (track.id);
                open.push_back (track.id);
            }
    }

    return result;
}

bool Song::playsLike (const Song& other, juce::int64 trackID) const
{
    const auto *a = findTrack (trackID), *b = other.findTrack (trackID);

    if (a == nullptr || b == nullptr || ! a->soundsLike (*b) || isHeardInKit (*a) != other.isHeardInKit (*b) || ((a->isInstrument() || ! a->inserts.empty()) && static_cast<const BeatMap&> (*this) != other))
        return false;

    const auto sources = getSources (trackID);

    return sources == other.getSources (trackID) && std::all_of (sources.begin(), sources.end(), [&] (juce::int64 id)
    {
        const auto &x = *findTrack (id), &y = *other.findTrack (id);

        if (! x.soundsLike (y) || x.output != y.output || x.sends != y.sends)
            return false;

        // A side chain listens before the fader. Behind it, it only matters on the way into another source.
        const bool goesOn = x.output == trackID || sources.count (x.output) > 0 || std::any_of (x.sends.begin(), x.sends.end(), [&] (const auto& s) { return sources.count (s.target) > 0; });
        return ! goesOn || (juce::exactlyEqual (x.volume, y.volume) && juce::exactlyEqual (x.pan, y.pan) && (x.role == Track::Role::pads ? isHeardInKit (x) == other.isHeardInKit (y) : isAudible (x) == other.isAudible (y))
                             && x.volumeCurve == y.volumeCurve && x.panCurve == y.panCurve);
    });
}

//==============================================================================
juce::int64 Song::duplicateTrack (juce::int64 trackID)
{
    const auto* original = findTrack (trackID);

    if (original == nullptr || original->role == Track::Role::pads)
        return 0;

    std::vector<Track> copies;
    juce::int64 last = trackID;

    for (const auto& track : tracks)
        if (track.id == trackID || liesIn (track, trackID))
        {
            copies.push_back (track);
            last = track.id;
        }

    std::stable_partition (copies.begin(), copies.end(), [=] (const auto& t) { return t.id == trackID; });
    const auto madeID = nextID++;
    std::map<juce::int64, juce::int64> newIDs;

    for (auto& copy : copies)
    {
        const bool isMain = copy.id == trackID;
        const auto oldID = copy.id;
        copy.id = isMain ? madeID : nextID++;
        newIDs[oldID] = copy.id;
        copy.armed = false; // the microphone would go to both

        if (isMain)
            copy.name << " Kopie";

        for (auto& clip : copy.clips)
            clip.id = nextID++;

        for (auto& take : copy.takes)
            for (auto& clip : take.clips)
                clip.id = nextID++;

        for (auto& clip : copy.noteClips)
        {
            clip.id = nextID++;

            for (auto& note : clip.notes)
                note.id = nextID++;
        }

        for (auto& insert : copy.inserts)
        {
            insert.id = nextID++;
            insert.controls.clear(); // one knob would turn both
        }
    }

    // Inside a copied group the copies belong together and listen to each other.
    for (auto& copy : copies)
    {
        if (const auto made = newIDs.find (copy.output); made != newIDs.end())
            copy.output = made->second;

        for (auto& insert : copy.inserts)
            if (const auto made = newIDs.find (insert.sidechain); made != newIDs.end())
                insert.sidechain = made->second;
    }

    const auto place = std::find_if (tracks.begin(), tracks.end(), [=] (const auto& t) { return t.id == last; });
    tracks.insert (place + 1, copies.begin(), copies.end());
    return madeID;
}

//==============================================================================
const Track* Song::findPadChannel (juce::int64 drumID, int pad) const noexcept
{
    if (! juce::isPositiveAndBelow (pad, Instrument::numPads))
        return nullptr;

    const auto found = std::find_if (tracks.begin(), tracks.end(), [=] (const auto& t) { return t.role == Track::Role::pads && t.output == drumID && (t.pads >> pad & 1) != 0; });
    return found != tracks.end() ? &*found : nullptr;
}

juce::int64 Song::addPadChannel (juce::int64 drumID, int pads, const juce::String& name)
{
    auto* drums = findTrack (drumID);

    if (drums == nullptr || drums->role != Track::Role::track || drums->instrument.type != Instrument::Type::drums || pads == 0)
        return 0;

    // The arrangement stays as tidy as it was, the mixer shows them.
    if (std::none_of (tracks.begin(), tracks.end(), [=] (const auto& t) { return t.role == Track::Role::pads && t.output == drumID; }))
        drums->folded = true;

    auto& channel = addTrack (name, Track::Role::pads);
    const auto id = channel.id;
    channel.output = drumID;

    for (int pad = 0; pad < Instrument::numPads; ++pad)
        if ((pads >> pad & 1) != 0)
            routePad (drumID, pad, id);

    gatherGroups();
    return id;
}

void Song::routePad (juce::int64 drumID, int pad, juce::int64 channelID)
{
    std::vector<juce::int64> empty;

    for (auto& track : tracks)
    {
        if (track.role != Track::Role::pads || track.output != drumID)
            continue;

        track.pads = track.id == channelID ? track.pads | 1 << pad : track.pads & ~(1 << pad);

        if (track.pads == 0)
            empty.push_back (track.id);
    }

    for (const auto id : empty)
        removeTrack (id);
}

void Song::removePadChannels (juce::int64 drumID)
{
    std::vector<juce::int64> channels;

    for (const auto& track : tracks)
        if (track.role == Track::Role::pads && track.output == drumID)
            channels.push_back (track.id);

    for (const auto id : channels)
        removeTrack (id);

    if (auto* drums = findTrack (drumID); drums != nullptr && ! channels.empty())
        drums->folded = false;
}

void Song::removeLostChannels()
{
    std::vector<juce::int64> lost;

    for (const auto& track : tracks)
        if (track.role == Track::Role::pads)
            if (const auto* drums = findTrack (track.output); drums == nullptr || drums->role != Track::Role::track || drums->instrument.type != Instrument::Type::drums)
                lost.push_back (track.id);

    for (const auto id : lost)
        removeTrack (id);
}

void Song::validateRouting (int availableHardwareInputs)
{
    master.id = masterID;
    master.role = Track::Role::master;
    master.inputLeft = -1;
    master.inputRight = -1;
    master.output = 0;
    master.sends.clear();

    for (auto& track : tracks)
    {
        const bool isAudioTrack = track.role == Track::Role::track && ! track.isInstrument();

        if (! isAudioTrack)
        {
            // Instruments, MIDI channels, groups, effects and pad buses never use hardware inputs.
            track.inputLeft = -1;
            track.inputRight = -1;
        }
        else if (availableHardwareInputs >= 0)
        {
            if (availableHardwareInputs == 0)
            {
                track.inputLeft = -1;
                track.inputRight = -1;
            }
            else
            {
                if (track.inputLeft < 0 || track.inputLeft >= availableHardwareInputs)
                    track.inputLeft = 0;

                if (track.inputRight >= availableHardwareInputs || track.inputRight == track.inputLeft)
                    track.inputRight = -1;
            }
        }

        if (track.role == Track::Role::group || track.role == Track::Role::effect)
            track.output = 0;
        else if (track.role == Track::Role::track && track.output != 0)
        {
            const auto* target = findTrack (track.output);

            if (target == nullptr || target->role != Track::Role::group)
                track.output = 0;
        }

        if (track.role == Track::Role::effect)
        {
            track.sends.clear();
        }
        else
        {
            std::erase_if (track.sends, [this] (const Send& s)
            {
                const auto* target = findTrack (s.target);
                return target == nullptr || target->role != Track::Role::effect;
            });
        }
    }
}

bool Song::isHeardInKit (const Track& track) const noexcept
{
    const bool isChannel = track.role == Track::Role::pads;
    const auto drumID = isChannel ? track.output : track.id;
    return ! (isChannel && track.mute) && ((isChannel && track.solo)
            || std::none_of (tracks.begin(), tracks.end(), [=] (const auto& t) { return t.role == Track::Role::pads && t.output == drumID && t.solo; }));
}

//==============================================================================
namespace
{
/** What only makes sense in the song it was made for */
void forgetTimeline (Track& track)
{
    track.clips.clear();
    track.takes.clear();
    track.noteClips.clear();
    track.variants = {};
    track.volumeCurve = track.panCurve = {};
    track.wheels = {};
    track.thaw();

    for (auto& send : track.sends)
        send.automation = {};

    for (auto& insert : track.inserts)
        insert.automation.clear();
}
}

void Song::removeContent()
{
    forEachChannel ([] (Track& track) { forgetTimeline (track); });
    lyrics.clear();
    markers.clear();
    reference = juce::File();
    referenceStart = 0.0;
    punch = loop = false;
    punchIn = punchOut = 0.0;
}

Song Song::makePreset (juce::int64 trackID) const
{
    Song preset;

    if (const auto* original = findTrack (trackID))
    {
        auto& track = preset.tracks.emplace_back (*original);
        forgetTimeline (track);
        track.id = preset.nextID++;
        track.role = track.role == Track::Role::master || track.role == Track::Role::pads ? Track::Role::track : track.role;
        track.pads = 0;
        track.output = 0;
        track.sends.clear();
        track.mute = track.solo = track.armed = track.folded = false;

        for (auto& pad : track.instrument.pads)
            pad.mute = pad.solo = false;

        for (auto& insert : track.inserts)
        {
            insert.id = preset.nextID++;
            insert.sidechain = 0;
        }
    }

    return preset;
}

bool Song::canTakePreset (juce::int64 trackID, const Song& preset) const noexcept
{
    const auto* track = findTrack (trackID);
    return track != nullptr && ! preset.tracks.empty()
        && (! preset.tracks.front().isInstrument() || track->isInstrument() || (! track->isBus() && track->clips.empty() && track->takes.empty()));
}

void Song::applyPreset (juce::int64 trackID, const Song& preset)
{
    if (! canTakePreset (trackID, preset))
        return;

    auto& track = *findTrack (trackID);
    const auto& from = preset.tracks.front();
    const bool keepsInstrument = track.isInstrument() && ! from.isInstrument();

    if (! keepsInstrument)
        track.instrument = from.instrument;

    track.inserts.resize (keepsInstrument && track.playsPlugin() ? std::min<size_t> (1, track.inserts.size()) : 0);

    for (auto insert : from.inserts)
    {
        insert.id = nextID++;
        track.inserts.push_back (std::move (insert));
    }
}
