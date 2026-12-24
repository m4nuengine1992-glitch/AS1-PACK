#include "Song.h"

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
            left.fadeOut = Song::shortFade;
            left.constrain();
            kept.push_back (left);
        }

        if (clip.end > to)
        {
            auto right = clip;

            if (clip.start < from)
                right.id = nextID++;

            right.start = to;
            right.fadeIn = Song::shortFade;
            right.constrain();
            kept.push_back (right);
        }
    }

    clips = std::move (kept);
}

//==============================================================================
Track& Song::addTrack (const juce::String& name)
{
    auto& track = tracks.emplace_back();
    track.id = nextID++;
    track.name = name;
    return track;
}

Track* Song::findTrack (juce::int64 trackID) noexcept
{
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

juce::int64 Song::splitClip (juce::int64 clipID, double time)
{
    Track* track = nullptr;
    auto* clip = findClip (clipID, &track);

    if (clip == nullptr || time <= clip->start || time >= clip->end)
        return 0;

    auto right = *clip;
    right.id = nextID++;
    right.start = time;
    right.fadeIn = 0.0;
    right.constrain();
    clip->end = time;
    clip->fadeOut = 0.0;
    clip->constrain();
    track->clips.push_back (right);
    return right.id;
}

void Song::removeClip (juce::int64 clipID)
{
    for (auto& track : tracks)
        std::erase_if (track.clips, [=] (const auto& c) { return c.id == clipID; });
}

double Song::getLength() const noexcept
{
    double length = 0.0;

    for (const auto& track : tracks)
        for (const auto& clip : track.clips)
            length = juce::jmax (length, clip.end);

    return length;
}

std::pair<float, float> Song::getTrackGains (const Track& track) const noexcept
{
    const bool anySolo = std::any_of (tracks.begin(), tracks.end(), [] (const auto& t) { return t.solo; });

    if (track.mute || (anySolo && ! track.solo))
        return { 0.0f, 0.0f };

    // Balance: the centre leaves the material untouched, and no side ever gets louder.
    const float gain = juce::Decibels::decibelsToGain (track.volume, silentDb);
    return { gain * juce::jmin (1.0f, 1.0f - track.pan), gain * juce::jmin (1.0f, 1.0f + track.pan) };
}

bool Song::hasSameClips (const Song& other) const noexcept
{
    return std::equal (tracks.begin(), tracks.end(), other.tracks.begin(), other.tracks.end(),
                       [] (const auto& a, const auto& b) { return a.id == b.id && a.clips == b.clips; });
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
}

std::unique_ptr<juce::XmlElement> Song::toXml (const juce::File& projectFolder) const
{
    auto xml = std::make_unique<juce::XmlElement> ("M4NUDAW");
    xml->setAttribute ("version", 1);
    xml->setAttribute ("bpm", exact (bpm));
    xml->setAttribute ("beatsPerBar", beatsPerBar);
    xml->setAttribute ("masterVolume", exact (masterVolume));
    xml->setAttribute ("punch", punch ? 1 : 0);
    xml->setAttribute ("punchIn", exact (punchIn));
    xml->setAttribute ("punchOut", exact (punchOut));

    for (const auto& track : tracks)
    {
        auto* t = xml->createNewChildElement ("TRACK");
        t->setAttribute ("name", track.name);
        t->setAttribute ("volume", exact (track.volume));
        t->setAttribute ("pan", exact (track.pan));
        t->setAttribute ("mute", track.mute ? 1 : 0);
        t->setAttribute ("solo", track.solo ? 1 : 0);
        t->setAttribute ("armed", track.armed ? 1 : 0);
        t->setAttribute ("inputLeft", track.inputLeft);
        t->setAttribute ("inputRight", track.inputRight);

        for (const auto& clip : track.clips)
        {
            auto* c = t->createNewChildElement ("CLIP");
            const bool inside = clip.file.isAChildOf (projectFolder);
            c->setAttribute ("file", inside ? clip.file.getRelativePathFrom (projectFolder).replaceCharacter ('\\', '/')
                                            : clip.file.getFullPathName());
            c->setAttribute ("fileStart", exact (clip.fileStart));
            c->setAttribute ("fileLength", exact (clip.fileLength));
            c->setAttribute ("start", exact (clip.start));
            c->setAttribute ("end", exact (clip.end));
            c->setAttribute ("fadeIn", exact (clip.fadeIn));
            c->setAttribute ("fadeOut", exact (clip.fadeOut));
        }
    }

    return xml;
}

juce::Result Song::fromXml (const juce::XmlElement& xml, const juce::File& projectFolder, Song& result)
{
    if (! xml.hasTagName ("M4NUDAW"))
        return juce::Result::fail ("Das ist kein M4NU-DAW-Projekt.");

    if (xml.getIntAttribute ("version") > 1)
        return juce::Result::fail ("Dieses Projekt stammt aus einer neueren Version der DAW.");

    // A damaged file must not put NaN or infinity into the audio.
    const auto number = [] (const juce::XmlElement& e, const char* name, double fallback, double low, double high)
    {
        const double value = e.getDoubleAttribute (name, fallback);
        return std::isfinite (value) ? juce::jlimit (low, high, value) : fallback;
    };

    const double longest = 1.0e6; // seconds
    Song song;
    song.bpm = number (xml, "bpm", 120.0, 20.0, 400.0);
    song.beatsPerBar = juce::jlimit (1, 16, xml.getIntAttribute ("beatsPerBar", 4));
    song.masterVolume = (float) number (xml, "masterVolume", 0.0, silentDb, 6.0);
    song.punch = xml.getBoolAttribute ("punch");
    song.punchIn = number (xml, "punchIn", 0.0, 0.0, longest);
    song.punchOut = number (xml, "punchOut", 0.0, 0.0, longest);

    for (const auto* t : xml.getChildWithTagNameIterator ("TRACK"))
    {
        auto& track = song.addTrack (t->getStringAttribute ("name"));
        track.volume = (float) number (*t, "volume", 0.0, silentDb, 6.0);
        track.pan = (float) number (*t, "pan", 0.0, -1.0, 1.0);
        track.mute = t->getBoolAttribute ("mute");
        track.solo = t->getBoolAttribute ("solo");
        track.armed = t->getBoolAttribute ("armed");
        track.inputLeft = juce::jmax (0, t->getIntAttribute ("inputLeft"));
        track.inputRight = juce::jmax (-1, t->getIntAttribute ("inputRight", -1));

        for (const auto* c : t->getChildWithTagNameIterator ("CLIP"))
        {
            const auto path = c->getStringAttribute ("file");

            if (path.isEmpty())
                continue;

            Clip clip;
            clip.id = song.nextID++;
            clip.file = juce::File::isAbsolutePath (path) ? juce::File (path) : projectFolder.getChildFile (path);
            clip.fileStart = number (*c, "fileStart", 0.0, -longest, longest);
            clip.fileLength = number (*c, "fileLength", 0.0, 0.0, longest);
            clip.start = number (*c, "start", 0.0, 0.0, longest);
            clip.end = number (*c, "end", 0.0, 0.0, longest);
            clip.fadeIn = number (*c, "fadeIn", 0.0, 0.0, longest);
            clip.fadeOut = number (*c, "fadeOut", 0.0, 0.0, longest);
            clip.constrain();

            if (clip.getLength() > 0.0)
                track.clips.push_back (clip);
        }
    }

    result = std::move (song);
    return juce::Result::ok();
}
