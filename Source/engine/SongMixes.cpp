// Several mixes of the same song: faders, sends and plugins switch, everything else stays.

#include "Song.h"

#include <algorithm>

namespace
{
Mix capture (const Song& song)
{
    Mix mix;
    mix.used = true;
    song.forEachChannel ([&] (const Track& track)
    {
        auto& channel = mix.channels.emplace_back();
        channel.trackID = track.id;
        channel.volume = track.volume;
        channel.pan = track.pan;
        channel.mute = track.mute;

        for (const auto& send : track.sends)
            channel.sends.push_back ({ send.target, send.level, send.preFader });

        for (const auto& insert : track.inserts)
            channel.inserts.push_back ({ insert.id, insert.bypass, {} });
    });
    return mix;
}

void apply (Song& song, const Mix& mix)
{
    song.forEachChannel ([&] (Track& track)
    {
        const auto channel = std::find_if (mix.channels.begin(), mix.channels.end(), [&] (const auto& c) { return c.trackID == track.id; });

        if (channel == mix.channels.end())
            return; // a track that came later sounds the same in all of them

        track.volume = channel->volume;
        track.pan = channel->pan;
        track.mute = channel->mute;

        // What was added in another mix is not heard in this one, but stays in place.
        for (auto& send : track.sends)
        {
            const auto known = std::find_if (channel->sends.begin(), channel->sends.end(), [&] (const auto& s) { return s.target == send.target; });
            send.level = known != channel->sends.end() ? known->level : Song::silentDb;

            if (known != channel->sends.end())
                send.preFader = known->preFader;
        }

        for (size_t i = 0; i < track.inserts.size(); ++i)
        {
            auto& insert = track.inserts[i];
            const auto known = std::find_if (channel->inserts.begin(), channel->inserts.end(), [&] (const auto& s) { return s.insertID == insert.id; });

            if (known != channel->inserts.end())
                insert.bypass = known->bypass;
            else if (i > 0 || ! track.playsPlugin())
                insert.bypass = true;
        }
    });
}
}

void Song::useMix (int index)
{
    if (index == mix || ! juce::isPositiveAndBelow (index, numMixes))
        return;

    auto& from = mixes[(size_t) mix];
    auto& to = mixes[(size_t) index];
    const auto id = from.id;
    from = capture (*this);
    from.id = id;

    if (to.used)
        apply (*this, to);
    else
        to.id = nextID++;

    // What counts for the one in use is on the tracks.
    to.used = true;
    to.channels.clear();
    mix = index;
}

void Song::copyMixTo (int index)
{
    if (index == mix || ! juce::isPositiveAndBelow (index, numMixes))
        return;

    auto& to = mixes[(size_t) index];
    to = capture (*this);
    to.id = nextID++;
    mixes[(size_t) mix].used = true;
}

void Song::clearMix (int index)
{
    if (index != mix && juce::isPositiveAndBelow (index, numMixes))
        mixes[(size_t) index] = {};
}
