#include "Session.h"

namespace
{
constexpr double openEnd = 1.0e6; // seconds
constexpr size_t maxUndoSteps = 500;

juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }
}

Session::Session (PlaybackEngine& e, const juce::File& scratch)  : engine (e), scratchFolder (scratch)
{
    formats.registerBasicFormats();
    newProject();
}

//==============================================================================
void Session::edit (const std::function<void (Song&)>& change, const juce::String& mergeKey)
{
    if (engine.isRecording() && mergeKey.isEmpty())
        return; // the take in progress relies on the arrangement staying as it is

    auto before = song;
    change (song);

    // While recording only the mixer may move. Keep the engine's own version of the clips.
    if (engine.isRecording())
    {
        for (auto& track : song.tracks)
            if (const auto* old = before.findTrack (track.id))
                track.clips = old->clips;

        auto playing = song;

        for (auto& track : playing.tracks)
            if (track.armed)
                track.eraseRange (recordFrom, recordTo, playing.nextID);

        engine.setSong (playing);
    }
    else
    {
        engine.setSong (song);
    }

    if (mergeKey.isEmpty() || mergeKey != lastMergeKey)
    {
        past.push_back (std::move (before));

        if (past.size() > maxUndoSteps)
            past.erase (past.begin());
    }

    lastMergeKey = mergeKey;
    future.clear();
    dirty = true;
    sendChangeMessage();
}

void Session::undo()
{
    if (past.empty() || engine.isRecording())
        return;

    future.push_back (std::move (song));
    auto previous = std::move (past.back());
    past.pop_back();
    replaceSong (std::move (previous), false);
}

void Session::redo()
{
    if (future.empty() || engine.isRecording())
        return;

    past.push_back (std::move (song));
    auto next = std::move (future.back());
    future.pop_back();
    replaceSong (std::move (next), false);
}

void Session::replaceSong (Song next, bool resetHistory)
{
    song = std::move (next);
    lastMergeKey.clear();
    dirty = ! resetHistory;

    if (resetHistory)
    {
        past.clear();
        future.clear();
    }

    engine.setSong (song);
    sendChangeMessage();
}

//==============================================================================
juce::File Session::getAudioFolderFor (const juce::File& projectFile) const
{
    return projectFile.getSiblingFile (projectFile.getFileNameWithoutExtension() + " Audio");
}

juce::File Session::getAudioFolder() const
{
    return file == juce::File() ? scratchFolder : getAudioFolderFor (file);
}

juce::Result Session::importAudio (const juce::File& source, juce::int64 trackID, double startSeconds)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source));

    if (reader == nullptr)
        return juce::Result::fail ("Diese Datei kann ich nicht lesen: " + source.getFileName());

    if (reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0 || reader->numChannels == 0)
        return juce::Result::fail ("In dieser Datei ist kein Ton: " + source.getFileName());

    auto audio = source;

    // MP3 and the like cannot be entered at an exact sample, so they become a WAV first.
    if (! source.hasFileExtension ("wav;aif;aiff;flac"))
    {
        const auto folder = getAudioFolder();

        if (const auto created = folder.createDirectory(); created.failed())
            return created;

        audio = folder.getNonexistentChildFile (source.getFileNameWithoutExtension(), ".wav", true);
        std::unique_ptr<juce::OutputStream> stream = audio.createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> writer;

        if (stream != nullptr)
            writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                                         .withSampleRate (reader->sampleRate)
                                                                         .withNumChannels (juce::jmin (2, (int) reader->numChannels))
                                                                         .withBitsPerSample (32)
                                                                         .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));

        const bool written = writer != nullptr && writer->writeFromAudioReader (*reader, 0, reader->lengthInSamples);
        writer.reset();

        if (! written)
        {
            audio.deleteFile();
            return juce::Result::fail ("Umwandeln in WAV hat nicht geklappt: " + source.getFileName());
        }

        reader.reset (formats.createReaderFor (audio));

        if (reader == nullptr)
            return juce::Result::fail ("Umwandeln in WAV hat nicht geklappt: " + source.getFileName());
    }

    const double length = (double) reader->lengthInSamples / reader->sampleRate;

    edit ([&] (Song& s)
    {
        auto* track = s.findTrack (trackID);

        if (track == nullptr)
            track = &s.addTrack (source.getFileNameWithoutExtension());

        Clip clip;
        clip.id = s.nextID++;
        clip.file = audio;
        clip.fileStart = clip.start = juce::jmax (0.0, startSeconds);
        clip.fileLength = length;
        clip.end = clip.start + length;
        track->clips.push_back (clip);
    });

    return juce::Result::ok();
}

//==============================================================================
juce::Result Session::startRecording (double startSeconds, bool countIn)
{
    const bool punching = song.punch && song.punchOut > song.punchIn;
    startSeconds = juce::jmax (0.0, startSeconds);
    double playFrom = startSeconds, countInEnd = -openEnd;
    recordFrom = startSeconds;
    recordTo = openEnd;

    if (punching)
    {
        recordFrom = song.punchIn;
        recordTo = song.punchOut;

        // Always some run-up to get into it.
        if (startSeconds >= song.punchIn)
        {
            playFrom = song.punchIn - song.getBarLength();
            countInEnd = song.punchIn;
        }
    }
    else if (countIn)
    {
        playFrom = startSeconds - song.getBarLength();
        countInEnd = startSeconds;
    }

    std::vector<Recording::Input> inputs;
    auto playing = song;
    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");

    for (auto& track : playing.tracks)
    {
        if (! track.armed)
            continue;

        const auto name = juce::File::createLegalFileName (track.name).trim();
        inputs.push_back ({ track.id, track.inputLeft, track.inputRight,
                            getAudioFolder().getNonexistentChildFile ((name.isEmpty() ? "Spur" : name) + " " + stamp, ".wav", true) });

        // Two tracks of the same name would otherwise get the same file.
        for (size_t i = 0; i + 1 < inputs.size(); ++i)
            if (inputs[i].file == inputs.back().file)
                inputs.back().file = inputs.back().file.getSiblingFile (inputs.back().file.getFileNameWithoutExtension()
                                                                         + " " + juce::String ((int) inputs.size()) + ".wav");

        track.eraseRange (recordFrom, recordTo, playing.nextID);
    }

    if (inputs.empty())
        return juce::Result::fail (utf8 ("Keine Spur ist scharf. Klick bei der Spur, auf die du aufnehmen willst, auf R."));

    const auto result = engine.startRecording (playing, inputs, playFrom, countInEnd);
    sendChangeMessage();
    return result;
}

juce::Result Session::stopRecording()
{
    const auto takes = engine.stopRecording();
    juce::String warnings;
    std::vector<std::pair<juce::int64, Clip>> newClips;

    for (const auto& take : takes)
    {
        Clip clip;
        clip.file = take.file;
        clip.fileStart = take.fileStart;
        clip.fileLength = take.length;
        clip.start = juce::jmax (recordFrom, take.fileStart);
        clip.end = juce::jmin (recordTo, take.fileStart + take.length);
        clip.fadeIn = clip.fadeOut = Song::shortFade;

        if (take.writeFailed)
            warnings << utf8 ("Die Festplatte hat die Aufnahme nicht ganz angenommen (voll?): ") << take.file.getFullPathName() << "\n";
        else if (take.lostFrames > 0)
            warnings << utf8 ("Die Festplatte war zu langsam, in der Aufnahme fehlen ")
                     << juce::roundToInt (1000.0 * (double) take.lostFrames / engine.getSampleRate()) << " ms: " << take.file.getFileName() << "\n";

        if (clip.end - clip.start > 0.01)
            newClips.emplace_back (take.trackID, clip);
    }

    if (newClips.empty())
    {
        engine.setSong (song); // brings back what was muted for the recording
        sendChangeMessage();
    }
    else
    {
        edit ([&] (Song& s)
        {
            for (auto& [trackID, clip] : newClips)
            {
                if (auto* track = s.findTrack (trackID))
                {
                    track->eraseRange (clip.start, clip.end, s.nextID);
                    clip.id = s.nextID++;
                    clip.constrain();
                    track->clips.push_back (clip);
                }
            }
        });
    }

    return warnings.isEmpty() ? juce::Result::ok() : juce::Result::fail (warnings.trim());
}

//==============================================================================
void Session::newProject()
{
    Song empty;
    empty.addTrack ("Beat");
    auto& vocals = empty.addTrack ("Vocals");
    vocals.armed = true;
    file = juce::File();
    replaceSong (std::move (empty), true);
    engine.seek (0.0);
}

juce::Result Session::open (const juce::File& projectFile)
{
    const auto xml = juce::parseXML (projectFile);

    if (xml == nullptr)
        return juce::Result::fail ("Dieses Projekt kann ich nicht lesen: " + projectFile.getFileName());

    Song loaded;

    if (const auto result = Song::fromXml (*xml, projectFile.getParentDirectory(), loaded); result.failed())
        return result;

    file = projectFile;
    replaceSong (std::move (loaded), true);
    engine.seek (0.0);
    return juce::Result::ok();
}

juce::Result Session::save (const juce::File& projectFile)
{
    const auto folder = getAudioFolderFor (projectFile);
    std::map<juce::String, juce::File> moved;
    auto next = song;

    for (auto& track : next.tracks)
    {
        for (auto& clip : track.clips)
        {
            if (clip.file.isAChildOf (folder) || ! clip.file.existsAsFile())
                continue;

            auto& copy = moved[clip.file.getFullPathName()];

            if (copy == juce::File())
            {
                if (const auto created = folder.createDirectory(); created.failed())
                    return created;

                copy = folder.getChildFile (clip.file.getFileName());

                // The same file from an earlier save is reused, another one of that name is not touched.
                if (copy.existsAsFile() && ! copy.hasIdenticalContentTo (clip.file))
                    copy = copy.getNonexistentSibling();

                if (! copy.existsAsFile() && ! clip.file.copyFileTo (copy))
                {
                    copy.deleteFile();
                    return juce::Result::fail ("Kann nicht kopieren (Platte voll?): " + clip.file.getFullPathName());
                }
            }

            clip.file = copy;
        }
    }

    if (! next.toXml (projectFile.getParentDirectory())->writeTo (projectFile)) // replaces the old file in one step
        return juce::Result::fail ("Kann nicht speichern: " + projectFile.getFullPathName());

    file = projectFile;
    song = std::move (next);
    dirty = false;
    engine.setSong (song);
    sendChangeMessage();
    return juce::Result::ok();
}

juce::StringArray Session::getMissingFiles() const
{
    juce::StringArray missing;

    for (const auto& track : song.tracks)
        for (const auto& clip : track.clips)
            if (! clip.file.existsAsFile())
                missing.addIfNotAlreadyThere (clip.file.getFullPathName());

    return missing;
}
