#include "SoundLibrary.h"
#include "OneShots.h"
#include "RecordedInstruments.h"
#include "SongStream.h"

#include <algorithm>
#include <cmath>

juce::String NamedSound::getKey() const
{
    return file != juce::File() ? "own:" + file.getFileName() : juce::String (getKind()) + ":" + name;
}

const char* NamedSound::getKind() const
{
    switch (instrument.type)
    {
        case Instrument::Type::drums:   return "Kit";
        case Instrument::Type::sampler: return RecordedInstrument::find (instrument.sampler.builtIn) != nullptr ? "Instrument" : OneShot::find (instrument.sampler.builtIn) != nullptr ? "One-Shot" : instrument.sampler.builtIn >= 0 ? "Drum" : "Sampler";
        case Instrument::Type::synth:   return "Synth";
        case Instrument::Type::none:
        case Instrument::Type::plugin:
        case Instrument::Type::empty:   break;
    }

    return "";
}

namespace
{
const char* const ownFolder = "Eigene Sounds";
const char* const unsortedFolder = "Unsortiert";

/** By the pad of a kit. */
juce::String getDrumFolder (int pad)
{
    static constexpr const char* folders[] { "Kicks", "Snares", "Snares", "Claps", "Snares", "Toms", "Hi-Hats/Closed Hats", "Toms",
                                             "Hi-Hats/Closed Hats", "Toms", "Hi-Hats/Open Hats", "Percussion", "808", "Cymbals", "FX", "FX" };
    static_assert (std::size (folders) == Instrument::numPads);
    return folders[juce::jlimit (0, Instrument::numPads - 1, pad)];
}
}

juce::String NamedSound::getFolder() const
{
    if (file != juce::File())
        return ownFolder;

    if (instrument.type == Instrument::Type::drums)
        return "Drum-Kits";

    if (instrument.type == Instrument::Type::synth)
        return name.startsWith ("808") ? "808" : "Synths";

    const int builtIn = instrument.sampler.builtIn;

    if (RecordedInstrument::find (builtIn) != nullptr)
        return "Instrumente";

    if (const auto* sound = OneShot::find (builtIn))
        return juce::String (sound->group) != "Hi-Hats" ? sound->group : name.startsWith ("Open") ? "Hi-Hats/Open Hats" : "Hi-Hats/Closed Hats";

    return builtIn >= 0 ? getDrumFolder (builtIn % Instrument::numPads) : juce::String (ownFolder);
}

juce::String SoundLibrary::getMidiFolder (const LoopInfo& info)
{
    if (info.pad >= 0)
        return getDrumFolder (info.pad);

    return info.category == LoopInfo::Category::unknown ? juce::String (unsortedFolder) : juce::String::fromUTF8 (LoopInfo::getCategoryName (info.category));
}

int SoundLibrary::compareFolders (const juce::String& a, const juce::String& b)
{
    const auto rank = [] (const juce::String& folder) { return folder == ownFolder ? 0 : folder == unsortedFolder ? 2 : 1; };
    return rank (a) != rank (b) ? rank (a) - rank (b) : a.compareNatural (b);
}

Pad SoundLibrary::makePad (int builtIn)
{
    if (OneShot::find (builtIn) != nullptr)
        return OneShot::makePad (builtIn - Instrument::firstOneShot);

    for (int kit = 0; kit < Instrument::numKits; ++kit)
        for (const auto& pad : Instrument::makeDrums (kit).pads)
            if (pad.builtIn == builtIn)
                return pad;

    jassertfalse;
    return {};
}

//==============================================================================
std::vector<NamedSound> SoundLibrary::getSounds() const
{
    std::vector<NamedSound> sounds;

    if (folder != juce::File())
        for (const auto& file : folder.findChildFiles (juce::File::findFiles, false, juce::String ("*") + extension))
            if (NamedSound sound; load (file, sound).wasOk())
                sounds.push_back (std::move (sound));

    for (int kit = 0; kit < Instrument::numKits; ++kit)
        sounds.push_back ({ Instrument::getKitName (kit), Instrument::makeDrums (kit), {} });

    for (int i = 0; i < (int) RecordedInstrument::getAll().size(); ++i)
        sounds.push_back ({ RecordedInstrument::getAll()[(size_t) i].name, RecordedInstrument::make (i), {} });

    for (int i = 0; i < Instrument::numOneShots; ++i)
    {
        const auto sound = OneShot::makePad (i);
        sounds.push_back ({ sound.name, Instrument::makeSampler (sound), {} });
    }

    for (const auto& [name, patch] : SynthPatch::getPresets())
    {
        Instrument instrument;
        instrument.type = Instrument::Type::synth;
        instrument.synth = patch;
        sounds.push_back ({ juce::String::fromUTF8 (name), instrument, {} });
    }

    for (int kit = 0; kit < Instrument::numKits; ++kit)
        for (const auto& sound : Instrument::makeDrums (kit).pads)
            sounds.push_back ({ sound.name + " " + Instrument::getKitName (kit), Instrument::makeSampler (sound), {} });

    std::stable_sort (sounds.begin(), sounds.end(), [] (const auto& a, const auto& b)
    {
        const int folders = compareFolders (a.getFolder(), b.getFolder());
        return folders != 0 ? folders < 0 : a.name.compareNatural (b.name) < 0;
    });

    return sounds;
}

juce::Result SoundLibrary::save (const juce::String& name, const Instrument& instrument, NamedSound& saved) const
{
    const auto fileName = juce::File::createLegalFileName (name.trim());

    if (fileName.isEmpty())
        return juce::Result::fail (juce::String::fromUTF8 ("Bitte einen Namen eingeben."));

    if (const auto made = folder.createDirectory(); made.failed())
        return made;

    saved = { name.trim(), instrument, folder.getChildFile (fileName + extension).getNonexistentSibling() };

    if (saved.file.getFileNameWithoutExtension() != fileName)
        saved.name = saved.file.getFileNameWithoutExtension();

    juce::XmlElement xml ("M4NUSOUND");
    xml.setAttribute ("version", 1);
    xml.setAttribute ("name", saved.name);
    writeInstrument (xml, instrument, {});
    return xml.writeTo (saved.file) ? juce::Result::ok() : juce::Result::fail ("Speichern fehlgeschlagen: " + saved.file.getFullPathName());
}

juce::Result SoundLibrary::load (const juce::File& file, NamedSound& sound)
{
    const auto xml = juce::parseXML (file);

    if (xml == nullptr || ! xml->hasTagName ("M4NUSOUND"))
        return juce::Result::fail (juce::String::fromUTF8 ("Ungültige Sound-Datei: ") + file.getFileName());

    sound = { xml->getStringAttribute ("name", file.getFileNameWithoutExtension()), readInstrument (*xml, {}), file };
    return *sound.getKind() != 0 ? juce::Result::ok() : juce::Result::fail (juce::String::fromUTF8 ("Ungültige Sound-Datei: ") + file.getFileName());
}

namespace
{
/** Through the same code as in a song, so it sounds the same. */
void addTrack (juce::AudioBuffer<float>& buffer, const Track& track, const BeatMap& beats, double bpm, double rate)
{
    const PlayableInstrument playable (track.instrument, rate, bpm);
    NotePlayer player (playable, collectNotes (track, beats, rate));
    player.seek (0);
    player.render (0, buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples());
}

void finish (juce::AudioBuffer<float>& buffer)
{
    const int numFrames = buffer.getNumSamples();

    if (const float peak = buffer.getMagnitude (0, numFrames); peak > 0.9f)
        buffer.applyGain (0.9f / peak); // no mixer behind it to turn it down

    const int fade = juce::jmin (numFrames / 10, 20000);

    for (int c = 0; c < 2; ++c)
        buffer.applyGainRamp (c, numFrames - fade, fade, 1.0f, 0.0f);
}
}

Sample SoundLibrary::makePreview (const Instrument& instrument, double rate)
{
    struct Hit { double start, end; int pitch; float velocity; };
    std::vector<Hit> hits;
    constexpr double step = 60.0 / 140.0 / 2.0; // an eighth at 140 BPM
    double length = 9.0 * step;

    if (instrument.type == Instrument::Type::drums)
    {
        const auto order = instrument.getPadOrder();
        const auto pad = [&] (int slot) { return Instrument::firstPadNote + order[(size_t) slot]; };

        for (int i = 0; i < 8; ++i)
            hits.push_back ({ i * step, i * step + 0.1, pad (8), i % 2 == 0 ? 0.7f : 0.45f });

        for (const int i : { 0, 3, 5 })
            hits.push_back ({ i * step, i * step + 0.1, pad (0), 0.9f });

        hits.push_back ({ 4 * step, 4 * step + 0.1, pad (4), 0.9f });
        hits.push_back ({ 0.0, 0.1, pad (1), 0.6f });
    }
    else if (instrument.type == Instrument::Type::sampler)
    {
        const auto* recorded = RecordedInstrument::find (instrument.sampler.builtIn);
        const int root = instrument.sampler.root + (recorded != nullptr ? recorded->middle - 60 : 0);
        hits = { { 0.0, 2.5 * step, root, 0.8f }, { 3 * step, 5 * step, root + 3, 0.8f }, { 6 * step, 9 * step, root - 2, 0.8f } };
        length += 0.5;
    }
    else if (instrument.synth.mono >= 0.5f || instrument.synth.glide > 0.0f)
    {
        // Overlapping, so a glide can be heard
        const int root = instrument.synth.sustain <= 0.0f || instrument.synth.cutoff < 1000.0f ? 33 : 57;
        hits = { { 0.0, 4.5 * step, root, 0.8f }, { 4 * step, 6.5 * step, root + 12, 0.8f }, { 6 * step, 9 * step, root + 3, 0.8f } };
        length += 0.4;
    }
    else
    {
        hits = { { 0.0, 7 * step, 45, 0.7f }, { step, 7 * step, 57, 0.7f }, { 2 * step, 7 * step, 60, 0.7f }, { 3 * step, 7 * step, 64, 0.7f }, { 4 * step, 7 * step, 68, 0.7f } };
        length += 0.6;
    }

    Track track;
    track.instrument = instrument;
    NoteClip clip;
    clip.end = clip.patternLength = length;

    for (const auto& hit : hits)
    {
        Note note;
        note.start = hit.start;
        note.length = hit.end - hit.start;
        note.pitch = hit.pitch;
        note.velocity = hit.velocity;
        clip.notes.push_back (note);
    }

    track.noteClips.push_back (clip);
    auto buffer = std::make_shared<juce::AudioBuffer<float>> (2, juce::jmax (1, (int) (length * rate)));
    buffer->clear();
    BeatMap beats;
    beats.bpm = 60.0; // a beat is a second
    addTrack (*buffer, track, beats, 140.0, rate);
    finish (*buffer);
    return buffer;
}

Sample SoundLibrary::makePreview (const MidiFiles::Content& content, double rate, double usualBpm, double longest)
{
    BeatMap beats;
    beats.bpm = content.bpm > 0.0 ? content.bpm : usualBpm;
    double length = 0.0;

    for (const auto& part : content.parts)
        length = juce::jmax (length, part.length);

    const double seconds = juce::jlimit (0.5, longest, beats.toSeconds (length) + 0.4);
    auto buffer = std::make_shared<juce::AudioBuffer<float>> (2, (int) (seconds * rate));
    buffer->clear();

    // On tracks of its own, as in an empty song
    Song song;
    MidiFiles::insert (song, content, 0.0, 0);

    for (const auto& track : song.tracks)
        addTrack (*buffer, track, beats, beats.bpm, rate);

    buffer->applyGain (0.5f); // the tracks are at -6 dB
    finish (*buffer);
    return buffer;
}

//==============================================================================
bool SampleIndex::isSample (const juce::File& file)     { return file.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3;wma;m4a;aac"); }
bool SampleIndex::isMidi (const juce::File& file)       { return file.hasFileExtension ("mid;midi"); }

void SampleIndex::scan (const std::vector<juce::File>& folders)
{
    stopThread (10000);
    {
        const std::lock_guard guard (lock);
        entries.clear();
    }
    roots = folders;

    if (! roots.empty())
        startThread (Priority::background);
}

int SampleIndex::size() const
{
    const std::lock_guard guard (lock);
    return (int) entries.size();
}

void SampleIndex::run()
{
    std::vector<Entry> found;
    const auto hand = [&]
    {
        const std::lock_guard guard (lock);
        entries.insert (entries.end(), found.begin(), found.end());
        found.clear();
    };

    int count = 0;

    for (size_t i = 0; i < roots.size(); ++i)
    {
        // A folder inside another one was already looked through.
        if (std::any_of (roots.begin(), roots.end(), [&] (const auto& other) { return roots[i].isAChildOf (other); }))
            continue;

        const int rootEnd = roots[i].getFullPathName().length();

        for (const auto& item : juce::RangedDirectoryIterator (roots[i], true, "*", juce::File::findFiles, juce::File::FollowSymlinks::no))
        {
            if (threadShouldExit() || count >= maxFiles)
                break;

            const auto file = item.getFile();

            if (! (isSample (file) || isMidi (file)))
                continue;

            const auto path = file.getFullPathName();
            found.push_back ({ path, path.length() - file.getFileName().length(), rootEnd, LoopInfo::fromPath (path.substring (rootEnd)), isMidi (file) });

            if (++count % 500 == 0)
                hand();
        }
    }

    hand();
}

std::vector<juce::File> SampleIndex::find (const juce::String& text, int limit) const
{
    std::vector<juce::File> result;

    for (auto& match : collect (text, [] (const auto&) { return true; }, true, limit))
        result.push_back (std::move (match.file));

    return result;
}

std::vector<SampleIndex::Match> SampleIndex::search (const juce::String& text, const LoopFilter& filter, bool midi, int limit) const
{
    return collect (text, [&] (const auto& entry) { return entry.midi == midi && filter.matches (entry.info); }, false, limit);
}

std::vector<SampleIndex::Match> SampleIndex::collect (const juce::String& text, const std::function<bool (const Entry&)>& wanted, bool needsWords, int limit) const
{
    auto words = juce::StringArray::fromTokens (text, " ", "\"");
    words.removeEmptyStrings();
    std::vector<std::pair<int, const Entry*>> hits;
    const std::lock_guard guard (lock);

    for (const auto& entry : entries)
    {
        if (! wanted (entry))
            continue;

        int score = 0;
        bool all = true;
        const auto name = entry.path.substring (entry.nameStart);

        for (const auto& word : words)
        {
            // The name counts more than the folders around it.
            if (const int at = name.indexOfIgnoreCase (word); at >= 0)
                score += at == 0 ? 3 : 2;
            else if (entry.path.substring (entry.rootEnd).containsIgnoreCase (word))
                score += 1;
            else
                all = false;
        }

        if (all && ! (needsWords && words.isEmpty()))
            hits.push_back ({ score, &entry });
    }

    const auto better = [] (const auto& a, const auto& b)
    {
        return a.first != b.first ? a.first > b.first : a.second->path.substring (a.second->nameStart).compareNatural (b.second->path.substring (b.second->nameStart)) < 0;
    };
    const auto last = hits.begin() + juce::jmin ((int) hits.size(), limit);
    std::partial_sort (hits.begin(), last, hits.end(), better);
    std::vector<Match> result;

    for (auto it = hits.begin(); it != last; ++it)
        result.push_back ({ juce::File (it->second->path), it->second->info });

    return result;
}
