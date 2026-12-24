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
    {
        std::erase_if (track.clips, [=] (const auto& c) { return c.id == clipID; });
        std::erase_if (track.noteClips, [=] (const auto& c) { return c.id == clipID; });
    }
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

void Song::setTempo (double newBpm)
{
    punchIn *= bpm / newBpm;
    punchOut *= bpm / newBpm;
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
    for (auto& track : tracks)
    {
        for (auto& clip : track.clips)
            visit (clip.file);

        for (auto& pad : track.instrument.pads)
            if (pad.file != juce::File())
                visit (pad.file);

        if (track.instrument.sampler.file != juce::File())
            visit (track.instrument.sampler.file);
    }
}

double Song::getLength() const noexcept
{
    double length = 0.0;

    for (const auto& track : tracks)
        for (const auto& clip : track.clips)
            length = juce::jmax (length, clip.end);

    for (const auto& track : tracks)
        for (const auto& clip : track.noteClips)
            length = juce::jmax (length, clip.end * getBeatLength());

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
    const auto usesBeats = [] (const auto& t) { return ! t.noteClips.empty(); };

    if (! juce::exactlyEqual (bpm, other.bpm) && std::any_of (tracks.begin(), tracks.end(), usesBeats))
        return false;

    if (hasLoop() != other.hasLoop()
         || (hasLoop() && ! (juce::exactlyEqual (punchIn, other.punchIn) && juce::exactlyEqual (punchOut, other.punchOut))))
        return false;

    return std::equal (tracks.begin(), tracks.end(), other.tracks.begin(), other.tracks.end(),
                       [] (const auto& a, const auto& b) { return a.id == b.id && a.clips == b.clips && a.instrument == b.instrument && a.noteClips == b.noteClips; });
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
    return file.isAChildOf (projectFolder) ? file.getRelativePathFrom (projectFolder).replaceCharacter ('\\', '/') : file.getFullPathName();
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
        }
    }
    else if (instrument.type == Type::sampler)
    {
        const auto& s = instrument.sampler;
        auto* xml = parent.createNewChildElement ("SAMPLER");

        if (s.file != juce::File())
            xml->setAttribute ("file", toPath (s.file, folder));

        xml->setAttribute ("start", exact (s.start));
        xml->setAttribute ("end", exact (s.end));
        xml->setAttribute ("root", s.root);
        xml->setAttribute ("volume", exact (s.volume));
        xml->setAttribute ("tune", exact (s.tune));
        xml->setAttribute ("attack", exact (s.attack));
        xml->setAttribute ("release", exact (s.release));
        xml->setAttribute ("oneShot", s.oneShot ? 1 : 0);
        xml->setAttribute ("mono", s.mono ? 1 : 0);
    }
    else if (instrument.type == Type::synth)
    {
        auto* xml = parent.createNewChildElement ("SYNTH");

        for (const auto& parameter : SynthPatch::getParameters())
            xml->setAttribute (parameter.key, exact (instrument.synth.*parameter.value));
    }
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
            pad.builtIn = juce::jlimit (-1, Instrument::numKits * Instrument::numPads - 1, p->getIntAttribute ("builtIn", -1));
            pad.file = fromPath (p->getStringAttribute ("file"), folder);
            pad.start = number (*p, "start", 0.0, 0.0, longest);
            pad.end = number (*p, "end", 0.0, 0.0, longest);
            pad.volume = (float) number (*p, "volume", 0.0, Song::silentDb, 12.0);
            pad.pan = (float) number (*p, "pan", 0.0, -1.0, 1.0);
            pad.tune = (float) number (*p, "tune", 0.0, -24.0, 24.0);
            pad.chokeGroup = juce::jlimit (0, 8, p->getIntAttribute ("chokeGroup"));
        }

        instrument.pads.resize ((size_t) Instrument::numPads);
    }
    else if (const auto* sampler = parent.getChildByName ("SAMPLER"))
    {
        instrument.type = Instrument::Type::sampler;
        auto& s = instrument.sampler;
        s.file = fromPath (sampler->getStringAttribute ("file"), folder);
        s.start = number (*sampler, "start", 0.0, 0.0, longest);
        s.end = number (*sampler, "end", 0.0, 0.0, longest);
        s.root = juce::jlimit (0, 127, sampler->getIntAttribute ("root", 60));
        s.volume = (float) number (*sampler, "volume", 0.0, Song::silentDb, 12.0);
        s.tune = (float) number (*sampler, "tune", 0.0, -24.0, 24.0);
        s.attack = (float) number (*sampler, "attack", 0.001, 0.001, 5.0);
        s.release = (float) number (*sampler, "release", 0.1, 0.005, 5.0);
        s.oneShot = sampler->getBoolAttribute ("oneShot");
        s.mono = sampler->getBoolAttribute ("mono");
    }
    else if (const auto* synth = parent.getChildByName ("SYNTH"))
    {
        instrument.type = Instrument::Type::synth;

        for (const auto& parameter : SynthPatch::getParameters())
            instrument.synth.*parameter.value = (float) number (*synth, parameter.key, instrument.synth.*parameter.value, parameter.low, parameter.high);
    }

    return instrument;
}
}

std::unique_ptr<juce::XmlElement> Song::toXml (const juce::File& projectFolder) const
{
    auto xml = std::make_unique<juce::XmlElement> ("M4NUDAW");
    xml->setAttribute ("version", 2);
    xml->setAttribute ("bpm", exact (bpm));
    xml->setAttribute ("beatsPerBar", beatsPerBar);
    xml->setAttribute ("masterVolume", exact (masterVolume));
    xml->setAttribute ("punch", punch ? 1 : 0);
    xml->setAttribute ("loop", loop ? 1 : 0);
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
            c->setAttribute ("file", toPath (clip.file, projectFolder));
            c->setAttribute ("fileStart", exact (clip.fileStart));
            c->setAttribute ("fileLength", exact (clip.fileLength));
            c->setAttribute ("start", exact (clip.start));
            c->setAttribute ("end", exact (clip.end));
            c->setAttribute ("fadeIn", exact (clip.fadeIn));
            c->setAttribute ("fadeOut", exact (clip.fadeOut));
        }

        writeInstrument (*t, track.instrument, projectFolder);

        for (const auto& clip : track.noteClips)
        {
            auto* c = t->createNewChildElement ("PATTERN");
            c->setAttribute ("start", exact (clip.start));
            c->setAttribute ("end", exact (clip.end));
            c->setAttribute ("contentStart", exact (clip.contentStart));
            c->setAttribute ("patternLength", exact (clip.patternLength));
            c->setAttribute ("swing", exact (clip.swing));

            for (const auto& note : clip.notes)
            {
                auto* n = c->createNewChildElement ("NOTE");
                n->setAttribute ("start", exact (note.start));
                n->setAttribute ("length", exact (note.length));
                n->setAttribute ("pitch", note.pitch);
                n->setAttribute ("velocity", exact (note.velocity));
            }
        }
    }

    return xml;
}

juce::Result Song::fromXml (const juce::XmlElement& xml, const juce::File& projectFolder, Song& result)
{
    if (! xml.hasTagName ("M4NUDAW"))
        return juce::Result::fail ("Das ist kein M4NU-DAW-Projekt.");

    if (xml.getIntAttribute ("version") > 2)
        return juce::Result::fail ("Dieses Projekt stammt aus einer neueren Version der DAW.");

    Song song;
    song.bpm = number (xml, "bpm", 120.0, 20.0, 400.0);
    song.beatsPerBar = juce::jlimit (1, 16, xml.getIntAttribute ("beatsPerBar", 4));
    song.masterVolume = (float) number (xml, "masterVolume", 0.0, silentDb, 6.0);
    song.punch = xml.getBoolAttribute ("punch");
    song.loop = xml.getBoolAttribute ("loop");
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
            clip.file = fromPath (path, projectFolder);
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

        track.instrument = readInstrument (*t, projectFolder);

        for (const auto* c : t->getChildWithTagNameIterator ("PATTERN"))
        {
            NoteClip clip;
            clip.id = song.nextID++;
            clip.start = number (*c, "start", 0.0, 0.0, longest);
            clip.end = number (*c, "end", 4.0, 0.0, longest);
            clip.contentStart = number (*c, "contentStart", clip.start, -longest, longest);
            clip.patternLength = number (*c, "patternLength", 4.0, 0.25, 4096.0);
            clip.swing = (float) number (*c, "swing", 0.0, 0.0, 0.5);

            for (const auto* n : c->getChildWithTagNameIterator ("NOTE"))
            {
                Note note;
                note.id = song.nextID++;
                note.start = number (*n, "start", 0.0, 0.0, 4096.0);
                note.length = number (*n, "length", 0.25, 0.01, 4096.0);
                note.pitch = juce::jlimit (0, 127, n->getIntAttribute ("pitch", 60));
                note.velocity = (float) number (*n, "velocity", 0.8, 0.0, 1.0);
                clip.notes.push_back (note);
            }

            if (clip.getLength() > 0.0)
                track.noteClips.push_back (std::move (clip));
        }
    }

    result = std::move (song);
    return juce::Result::ok();
}
