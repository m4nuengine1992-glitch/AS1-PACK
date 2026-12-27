#include "NoteTools.h"
#include "RecordedInstruments.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace
{
constexpr double tiny = 1.0e-9;

/** Same note, same place in the song: same result. So playback, loops and exports agree, and it survives saving. */
bool isPlayedByChance (const Note& note, double origin) noexcept
{
    if (note.chance >= 1.0f)
        return true;

    auto h = (juce::uint64) std::llround ((origin + note.start) * 960.0) * 0x9e3779b97f4a7c15ULL + (juce::uint64) note.pitch;
    h = (h ^ (h >> 30)) * 0xbf58476d1ce4e5b9ULL;
    h = (h ^ (h >> 27)) * 0x94d049bb133111ebULL;
    h ^= h >> 31;
    return (float) (h >> 40) / (float) (1 << 24) < note.chance;
}

bool isMeant (const NoteTools::IDs& ids, const Note& note)
{
    return ids.empty() || std::find (ids.begin(), ids.end(), note.id) != ids.end();
}
}

void addPlayedBeats (const NoteClip& clip, std::vector<PlayedBeat>& result)
{
    if (clip.muted || clip.patternLength <= 0.0)
        return;

    for (auto pass = std::floor ((clip.start - clip.contentStart) / clip.patternLength + tiny);; pass += 1.0)
    {
        const double origin = clip.contentStart + pass * clip.patternLength;

        if (origin >= clip.end - tiny)
            break;

        for (const auto& note : clip.notes)
        {
            double start = note.start, late = 0.0;

            if (start >= clip.patternLength - tiny || ! isPlayedByChance (note, origin))
                continue;

            // Every second 16th comes late.
            const double sixteenth = std::floor (start * 4.0 + 0.01);

            if (clip.swing > 0.0f && std::fmod (sixteenth, 2.0) > 0.5)
                late = (double) clip.swing * 0.25;

            start += origin + late;
            const int hits = juce::jmax (1, note.rolls);
            const double length = note.length / hits;

            for (int hit = 0; hit < hits; ++hit)
                if (const double from = start + hit * length; from >= clip.start - tiny && from < clip.end - tiny)
                    result.push_back ({ from, juce::jmin (from + length, clip.end), note.pitch, note.velocity, late });
        }
    }
}

//==============================================================================
namespace NoteTools
{
const std::vector<Scale>& getScales()
{
    static const std::vector<Scale> scales {
        { "", "Chromatisch", { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
        { "minor", "Moll", { 0, 2, 3, 5, 7, 8, 10 } },
        { "harmonicMinor", "Harmonisch Moll", { 0, 2, 3, 5, 7, 8, 11 } },
        { "phrygian", "Phrygisch", { 0, 1, 3, 5, 7, 8, 10 } },
        { "phrygianDominant", "Phrygisch Dur", { 0, 1, 4, 5, 7, 8, 10 } },
        { "locrian", "Lokrisch", { 0, 1, 3, 5, 6, 8, 10 } },
        { "dorian", "Dorisch", { 0, 2, 3, 5, 7, 9, 10 } },
        { "minorPentatonic", "Moll-Pentatonik", { 0, 3, 5, 7, 10 } },
        { "blues", "Blues", { 0, 3, 5, 6, 7, 10 } },
        { "major", "Dur", { 0, 2, 4, 5, 7, 9, 11 } },
        { "mixolydian", "Mixolydisch", { 0, 2, 4, 5, 7, 9, 10 } },
        { "majorPentatonic", "Dur-Pentatonik", { 0, 2, 4, 7, 9 } },
    };
    return scales;
}

const std::vector<Chord>& getChords()
{
    static const std::vector<Chord> chords {
        { "Einzelne Noten", { 0 } },
        { "Passend zur Tonart", {} },
        { "Moll", { 0, 3, 7 } },
        { "Dur", { 0, 4, 7 } },
        { "Moll 7", { 0, 3, 7, 10 } },
        { "Dur 7", { 0, 4, 7, 11 } },
        { "Vermindert", { 0, 3, 6 } },
        { "\xc3\x9c" "berm\xc3\xa4\xc3\x9fig", { 0, 4, 8 } },
        { "Sus 2", { 0, 2, 7 } },
        { "Sus 4", { 0, 5, 7 } },
        { "Power", { 0, 7, 12 } },
    };
    return chords;
}

bool isInScale (int pitch, int root, int scale) noexcept
{
    const auto& steps = getScales()[(size_t) scale].steps;
    return std::find (steps.begin(), steps.end(), ((pitch - root) % 12 + 12) % 12) != steps.end();
}

int toScale (int pitch, int root, int scale) noexcept
{
    for (int distance = 0; distance < 12; ++distance)
    {
        if (pitch - distance >= 0 && isInScale (pitch - distance, root, scale))
            return pitch - distance;

        if (pitch + distance <= 127 && isInScale (pitch + distance, root, scale))
            return pitch + distance;
    }

    return pitch;
}

int moveInScale (int pitch, int steps, int root, int scale) noexcept
{
    const int direction = steps < 0 ? -1 : 1;

    for (int left = std::abs (steps); left > 0; --left)
    {
        int next = pitch + direction;

        while (juce::isPositiveAndBelow (next, 128) && ! isInScale (next, root, scale))
            next += direction;

        if (! juce::isPositiveAndBelow (next, 128))
            break;

        pitch = next;
    }

    return pitch;
}

std::vector<int> getChordPitches (int pitch, int chord, int root, int scale)
{
    std::vector<int> result;
    const auto& steps = getChords()[(size_t) chord].steps;

    if (steps.empty() && scale > 0)
    {
        for (const int step : { 0, 2, 4 })
            if (const int next = moveInScale (pitch, step, root, scale); result.empty() || next != result.back())
                result.push_back (next);

        return result;
    }

    for (const int step : steps.empty() ? std::vector<int> { 0, 3, 7 } : steps) // without a scale: minor, what else
        if (pitch + step < 128)
            result.push_back (pitch + step);

    return result;
}

void pullIntoScale (NoteClip& clip, const IDs& ids, int root, int scale)
{
    for (auto& note : clip.notes)
        if (isMeant (ids, note))
            note.pitch = toScale (note.pitch, root, scale);

    // Two neighbours may have landed on the same key.
    std::vector<Note> kept;

    for (const auto& note : clip.notes)
        if (! isMeant (ids, note) || std::none_of (kept.begin(), kept.end(), [&] (const Note& n) { return n.pitch == note.pitch && std::abs (n.start - note.start) < 1.0e-6; }))
            kept.push_back (note);

    clip.notes = std::move (kept);
}

IDs arpeggiate (NoteClip& clip, const IDs& ids, Arpeggio pattern, double grid, juce::int64& nextID, juce::Random& random)
{
    std::vector<Note> source;
    IDs made;

    for (const auto& note : clip.notes)
        if (isMeant (ids, note) && note.start < clip.patternLength - tiny)
            source.push_back (note);

    if (source.empty() || grid <= 0.0)
        return made;

    std::erase_if (clip.notes, [&] (const Note& n) { return isMeant (ids, n) && n.start < clip.patternLength - tiny; });
    std::sort (source.begin(), source.end(), [] (const Note& a, const Note& b) { return a.start < b.start || (! (b.start < a.start) && a.pitch < b.pitch); });

    for (size_t first = 0; first < source.size();)
    {
        // A chord: everything that starts at about the same time. It ends where the next one starts.
        size_t last = first;
        double end = 0.0;

        while (last < source.size() && source[last].start < source[first].start + juce::jmin (grid, 0.25) * 0.5)
            end = juce::jmax (end, source[last].start + source[last].length), ++last;

        if (last < source.size())
            end = juce::jmin (end, source[last].start);

        end = juce::jmin (end, clip.patternLength);
        std::vector<Note> chord (source.begin() + (std::ptrdiff_t) first, source.begin() + (std::ptrdiff_t) last);
        std::sort (chord.begin(), chord.end(), [] (const Note& a, const Note& b) { return a.pitch < b.pitch; });

        auto order = chord;

        if (pattern == Arpeggio::down)
            std::reverse (order.begin(), order.end());
        else if (pattern == Arpeggio::upAndDown)
            for (size_t i = chord.size(); i-- > 2;)
                order.push_back (chord[i - 1]);

        const double start = chord.front().start;
        int previous = -1;

        for (int i = 0; start + i * grid < end - 0.01; ++i)
        {
            auto index = (size_t) i % order.size();

            if (pattern == Arpeggio::random)
            {
                index = (size_t) random.nextInt ((int) order.size());

                if ((int) index == previous) // not the same one twice
                    index = (index + 1) % order.size();

                previous = (int) index;
            }

            auto note = order[index];
            note.id = nextID++;
            note.start = start + i * grid;
            note.length = juce::jmin (grid, end - note.start);
            clip.notes.push_back (note);
            made.push_back (note.id);
        }

        first = last;
    }

    return made;
}

void humanise (NoteClip& clip, const IDs& ids, double beats, float velocity, juce::Random& random)
{
    const auto before = clip.notes;

    for (auto& note : clip.notes)
    {
        if (! isMeant (ids, note) || note.start >= clip.patternLength - tiny)
            continue;

        note.start = juce::jlimit (0.0, juce::jmax (0.0, clip.patternLength - 0.01), note.start + (random.nextDouble() * 2.0 - 1.0) * beats);
        note.velocity = juce::jlimit (0.05f, 1.0f, note.velocity + (random.nextFloat() * 2.0f - 1.0f) * velocity);
    }

    // Notes that touched still touch, or a glide would take the overlap for a slide.
    for (size_t i = 0; i < before.size(); ++i)
    {
        const double end = before[i].start + before[i].length;
        double next = std::numeric_limits<double>::max();

        for (size_t j = 0; j < before.size(); ++j)
            if (j != i && std::abs (before[j].start - end) < 1.0e-6)
                next = juce::jmin (next, clip.notes[j].start);

        if (next < 1.0e9)
            clip.notes[i].length = juce::jmax (0.02, next - clip.notes[i].start);
    }
}
}

//==============================================================================
namespace MidiFiles
{
namespace
{
constexpr int ticksPerBeat = 960;

void addNotes (juce::MidiMessageSequence& sequence, const std::vector<PlayedBeat>& played, int channel)
{
    for (const auto& note : played)
    {
        sequence.addEvent (juce::MidiMessage::noteOn (channel, note.pitch, juce::jlimit (1.0f / 127.0f, 1.0f, note.velocity)), std::round (note.start * ticksPerBeat));
        sequence.addEvent (juce::MidiMessage::noteOff (channel, note.pitch), juce::jmax (std::round (note.start * ticksPerBeat) + 1.0, std::round (note.end * ticksPerBeat)));
    }

    // At the same tick the old note has to end before the new one starts.
    std::vector<juce::MidiMessage> messages;

    for (const auto* event : sequence)
        messages.push_back (event->message);

    std::stable_sort (messages.begin(), messages.end(), [] (const auto& a, const auto& b)
    {
        const auto rank = [] (const juce::MidiMessage& m) { return m.isNoteOff() ? 1 : m.isNoteOn() ? 2 : 0; };
        return a.getTimeStamp() < b.getTimeStamp() || (! (b.getTimeStamp() < a.getTimeStamp()) && rank (a) < rank (b));
    });

    sequence.clear();

    for (const auto& message : messages)
        sequence.addEvent (message);
}

juce::Result write (const juce::File& target, const juce::MidiFile& file)
{
    juce::TemporaryFile temporary (target);

    {
        juce::FileOutputStream stream (temporary.getFile());

        if (! stream.openedOk() || ! file.writeTo (stream, 1))
            return juce::Result::fail ("MIDI-Datei konnte nicht geschrieben werden: " + target.getFullPathName());

        stream.flush();

        if (stream.getStatus().failed())
            return juce::Result::fail ("MIDI-Datei konnte nicht geschrieben werden: " + stream.getStatus().getErrorMessage());
    }

    return temporary.overwriteTargetFileWithTemporary() ? juce::Result::ok()
                                                        : juce::Result::fail ("MIDI-Datei konnte nicht geschrieben werden: " + target.getFullPathName());
}

juce::MidiFile makeFile (const Song& song)
{
    juce::MidiFile file;
    file.setTicksPerQuarterNote (ticksPerBeat);
    juce::MidiMessageSequence tempo;
    tempo.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60.0e6 / song.bpm)));
    tempo.addEvent (juce::MidiMessage::timeSignatureMetaEvent (song.beatsPerBar, 4));

    for (const auto& change : song.tempos)
        tempo.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60.0e6 / change.bpm)), change.beat * ticksPerBeat);

    for (const auto& change : song.metres)
        tempo.addEvent (juce::MidiMessage::timeSignatureMetaEvent (change.beatsPerBar, 4), change.beat * ticksPerBeat);

    file.addTrack (tempo);
    return file;
}

int toChannel (const Track& track, int index)
{
    if (track.instrument.type == Instrument::Type::drums)
        return 10;

    index %= 15;
    return index < 9 ? index + 1 : index + 2;
}
}

juce::Result writePattern (const juce::File& target, const Song& song, const Track& track, const NoteClip& clip)
{
    auto once = clip;
    once.start = once.contentStart = 0.0;
    once.end = clip.patternLength;
    std::vector<PlayedBeat> played;
    addPlayedBeats (once, played);

    if (played.empty())
        return juce::Result::fail (juce::String::fromUTF8 ("Das Pattern enthält keine Noten."));

    juce::MidiMessageSequence sequence;
    sequence.addEvent (juce::MidiMessage::textMetaEvent (3, track.name));
    addNotes (sequence, played, toChannel (track, 0));
    auto file = makeFile (song);
    file.addTrack (sequence);
    return write (target, file);
}

juce::Result writeSong (const juce::File& target, const Song& song)
{
    auto file = makeFile (song);
    int index = 0;

    for (const auto& track : song.tracks)
    {
        std::vector<PlayedBeat> played;

        for (const auto& clip : track.noteClips)
            addPlayedBeats (clip, played);

        if (played.empty())
            continue;

        juce::MidiMessageSequence sequence;
        sequence.addEvent (juce::MidiMessage::textMetaEvent (3, track.name));
        addNotes (sequence, played, toChannel (track, index++));
        file.addTrack (sequence);
    }

    return index == 0 && file.getNumTracks() < 2 ? juce::Result::fail (juce::String::fromUTF8 ("Das Projekt enthält keine Noten.")) : write (target, file);
}

juce::Result read (const juce::File& source, Content& content)
{
    const auto unreadable = juce::Result::fail ("MIDI-Datei konnte nicht gelesen werden: " + source.getFileName());
    juce::FileInputStream stream (source);
    juce::MidiFile file;

    if (! stream.openedOk() || stream.getTotalLength() > 50 * 1024 * 1024 || ! file.readFrom (stream, true) || file.getTimeFormat() <= 0) // below 0: film time code
        return unreadable;

    const double ticks = file.getTimeFormat();
    content = {};

    juce::MidiMessageSequence tempos, metres;
    file.findAllTempoEvents (tempos);
    file.findAllTimeSigEvents (metres);

    if (tempos.getNumEvents() > 0)
    {
        const auto getBpm = [&] (int i) { return juce::jlimit (20.0, 400.0, 60.0 / juce::jmax (0.001, tempos.getEventPointer (i)->message.getTempoSecondsPerQuarterNote())); };
        content.bpm = getBpm (0);

        for (int i = 1; i < tempos.getNumEvents(); ++i)
            content.tempos.push_back ({ tempos.getEventTime (i) / ticks, getBpm (i) });
    }

    if (metres.getNumEvents() > 0)
    {
        int numerator = 4, denominator = 4;
        metres.getEventPointer (0)->message.getTimeSignatureInfo (numerator, denominator);

        if (denominator == 4 && numerator >= 1 && numerator <= 16)
            content.beatsPerBar = numerator;

        for (int i = 1; i < metres.getNumEvents(); ++i)
        {
            metres.getEventPointer (i)->message.getTimeSignatureInfo (numerator, denominator);

            if (denominator == 4 && numerator >= 1 && numerator <= 16)
                content.metres.push_back ({ metres.getEventTime (i) / ticks, numerator });
        }
    }

    for (int t = 0; t < file.getNumTracks(); ++t)
    {
        const auto& sequence = *file.getTrack (t);
        juce::String name;
        std::map<int, Part> channels;

        for (const auto* event : sequence)
        {
            const auto& message = event->message;

            if (message.isTrackNameEvent() && name.isEmpty())
                name = message.getTextFromTextMetaEvent().trim();

            if (! message.isNoteOn())
                continue;

            Note note;
            note.start = message.getTimeStamp() / ticks;
            note.length = event->noteOffObject != nullptr ? (event->noteOffObject->message.getTimeStamp() - message.getTimeStamp()) / ticks : 0.25;
            note.length = juce::jmax (0.02, note.length);
            note.pitch = message.getNoteNumber();
            note.velocity = message.getFloatVelocity();

            auto& part = channels[message.getChannel()];
            part.drums = message.getChannel() == 10;
            part.length = juce::jmax (part.length, note.start + note.length);
            part.notes.push_back (note);
        }

        for (auto& [channel, part] : channels)
        {
            part.name = name.isNotEmpty() ? name + (channels.size() > 1 ? " " + juce::String (channel) : juce::String())
                                          : part.drums ? juce::String ("Drums") : "MIDI " + juce::String (channel);
            content.parts.push_back (std::move (part));
        }
    }

    return content.parts.empty() ? juce::Result::fail (juce::String::fromUTF8 ("MIDI-Datei enthält keine Noten: ") + source.getFileName()) : juce::Result::ok();
}

void chooseSounds (Content& content, const LoopInfo& info)
{
    using Category = LoopInfo::Category;

    for (auto& part : content.parts)
    {
        if (part.instrument.has_value() || part.notes.empty())
            continue;

        const auto [low, high] = std::minmax_element (part.notes.begin(), part.notes.end(), [] (const auto& a, const auto& b) { return a.pitch < b.pitch; });
        const int lowest = low->pitch, highest = high->pitch;

        if (info.category == Category::drums && ! part.drums)
        {
            if (info.pad >= 0)
            {
                // The key hit most often is the plain sound. Rolls going up and down stay as they are.
                std::map<int, int> hits;

                for (const auto& note : part.notes)
                    ++hits[note.pitch];

                part.pad = info.pad;
                part.instrument = Instrument::makeSampler (Instrument::makeDrums (0).pads[(size_t) info.pad]);
                part.instrument->sampler.root = std::max_element (hits.begin(), hits.end(), [] (const auto& a, const auto& b) { return a.second < b.second; })->first;
            }
            else if (lowest >= Instrument::firstPadNote && highest < Instrument::firstPadNote + Instrument::numPads)
            {
                part.drums = true;
            }
        }

        if (part.drums || part.pad >= 0)
            continue;

        const bool is808 = info.category == Category::bass808, isBass = is808 || info.category == Category::bass;

        if (isBass)
        {
            const int down = juce::jmax (0, (lowest - (is808 ? 29 : 32)) / 12) * 12; // F1 and G#1

            for (auto& note : part.notes)
                note.pitch -= down;
        }

        part.instrument.emplace();
        part.instrument->type = Instrument::Type::synth;
        part.instrument->synth = SynthPatch::getPresets()[is808 ? 0 : isBass ? 2 : info.category == Category::synth ? 7 : 5].second;
    }
}

void transpose (Content& content, int semitones)
{
    for (auto& part : content.parts)
        if (! part.drums && part.pad < 0)
            for (auto& note : part.notes)
                note.pitch = juce::jlimit (0, 127, note.pitch + semitones);
}

namespace
{
double getWholeBars (const Part& part, double bar)
{
    return juce::jmax (1.0, std::ceil (part.length / bar - 0.01)) * bar; // a tail of a few ticks is not worth a bar
}

/** Drums do not belong on a synth, and a melody not on a kit. */
bool suits (const Part& part, const Instrument& instrument)
{
    const bool isKit = instrument.type == Instrument::Type::drums;
    const bool isSample = instrument.type == Instrument::Type::sampler && RecordedInstrument::find (instrument.sampler.builtIn) == nullptr;

    if (part.pad >= 0)
        return isKit || isSample;

    return part.drums ? isKit : ! isKit || ! part.instrument.has_value();
}

Instrument getInstrumentFor (const Part& part)
{
    if (part.instrument.has_value())
        return *part.instrument;

    if (part.drums)
        return Instrument::makeDrums (0);

    Instrument keys;
    keys.type = Instrument::Type::synth;
    keys.synth = SynthPatch::getPresets()[5].second; // they can play chords
    return keys;
}

std::vector<Note> getNotesFor (Song& song, const Part& part, bool ontoPad)
{
    auto notes = part.notes;

    for (auto& note : notes)
    {
        note.id = song.nextID++;

        if (ontoPad)
            note.pitch = Instrument::firstPadNote + part.pad;
    }

    return notes;
}
}

bool fillPattern (Song& song, const Content& content, juce::int64 clipID)
{
    Track* track = nullptr;
    auto* clip = song.findNoteClip (clipID, &track);

    if (clip == nullptr || content.parts.size() != 1 || ! suits (content.parts.front(), track->instrument))
        return false;

    const auto& part = content.parts.front();
    const bool ontoPad = part.pad >= 0 && track->instrument.type == Instrument::Type::drums;
    auto notes = getNotesFor (song, part, ontoPad);

    if (ontoPad)
        std::copy_if (clip->notes.begin(), clip->notes.end(), std::back_inserter (notes), [&] (const auto& note) { return note.pitch != Instrument::firstPadNote + part.pad; });

    const bool keepsLength = ontoPad && notes.size() > part.notes.size(); // the other drums go on
    const double length = getWholeBars (part, song.beatsPerBar);
    clip->notes = std::move (notes);
    song.setPatternLength (clipID, keepsLength ? juce::jmax (clip->patternLength, length) : length, false);
    return true;
}

juce::int64 insert (Song& song, const Content& content, double atBeat, juce::int64 trackID)
{
    juce::int64 first = 0;
    bool wasEmpty = false;

    // An empty track, or one that has only got its first sound
    if (const auto* track = song.findTrack (trackID); track != nullptr && ! content.parts.empty())
    {
        const auto& part = content.parts.front();

        wasEmpty = track->clips.empty() && track->noteClips.empty();

        if (song.canTakeInstrument (trackID))
            song.giveInstrument (trackID, getInstrumentFor (part), part.name);
        else if (track->noteClips.empty() && ! track->isFrozen() && ! suits (part, track->instrument)
                  && (track->instrument.type == Instrument::Type::synth || track->instrument.type == Instrument::Type::sampler))
            song.replaceInstrument (trackID, getInstrumentFor (part), part.name);
    }

    for (const auto& part : content.parts)
    {
        const double length = getWholeBars (part, song.beatsPerBar);
        auto* track = content.parts.size() == 1 || (&part == &content.parts.front() && wasEmpty) ? song.findTrack (trackID) : nullptr;

        if (track != nullptr && (! track->isInstrument() || std::any_of (track->noteClips.begin(), track->noteClips.end(), [&] (const auto& c)
                                                                         { return c.start < atBeat + length - 1.0e-6 && c.end > atBeat + 1.0e-6; })))
            track = nullptr;

        if (track != nullptr && ! suits (part, track->instrument))
            track = nullptr;

        const bool ontoPad = part.pad >= 0 && track != nullptr && track->instrument.type == Instrument::Type::drums;

        if (track == nullptr)
        {
            track = &song.addTrack (part.name);
            track->volume = -6.0f; // room for the other tracks
            track->instrument = getInstrumentFor (part);
        }

        auto& clip = song.addPattern (*track, atBeat, atBeat + length, atBeat);
        clip.notes = getNotesFor (song, part, ontoPad);

        if (first == 0)
            first = clip.id;
    }

    return first;
}
}
