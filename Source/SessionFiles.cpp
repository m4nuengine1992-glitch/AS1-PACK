#include "Session.h"

namespace
{
juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }

constexpr auto versionTime = "%Y-%m-%d %H.%M.%S";
constexpr int versionTimeLength = 19;
}

juce::String Session::toFileName (const juce::String& name)
{
    return juce::File::createLegalFileName (name.trim()).substring (0, 80).trimCharactersAtEnd (". "); // Windows drops these at the end
}

juce::File Session::getAudioFolderFor (const juce::File& projectFile)
{
    return projectFile.getSiblingFile (projectFile.getFileNameWithoutExtension() + " Audio");
}

juce::Result Session::collectAudio (Song& target, const juce::File& folder)
{
    std::map<juce::String, juce::File> moved;
    auto result = juce::Result::ok();

    target.forEachFile ([&] (juce::File& used)
    {
        if (result.failed() || used.isAChildOf (folder) || ! used.existsAsFile())
            return;

        auto& copy = moved[used.getFullPathName()];

        if (copy == juce::File())
        {
            if (result = folder.createDirectory(); result.failed())
                return;

            copy = folder.getChildFile (used.getFileName());

            // The same file from an earlier save is reused, another one of that name is not touched.
            if (copy.existsAsFile() && ! copy.hasIdenticalContentTo (used))
                copy = copy.getNonexistentSibling();

            if (! copy.existsAsFile() && ! used.copyFileTo (copy))
            {
                copy.deleteFile();
                result = juce::Result::fail (utf8 ("Kopieren fehlgeschlagen, möglicherweise fehlt Speicherplatz: ") + used.getFullPathName());
                return;
            }
        }

        used = copy;
    });

    return result;
}

Song Session::getSongWithPlugins() const
{
    auto copy = song;
    engine.getPlugins().storeStates (copy);

    for (const auto& track : copy.tracks)
        if (track.playsPlugin() && ! track.inserts.empty() && track.instrumentInstanceId != 0)
            if (auto* inst = copy.findInstrumentInstance (track.instrumentInstanceId))
            {
                inst->pluginKey = track.inserts.front().plugin;
                inst->parameterState = track.inserts.front().state;
            }

    for (auto& mix : copy.mixes)
        if (const auto states = mixStates.find (mix.id); states != mixStates.end())
            for (auto& channel : mix.channels)
                for (auto& insert : channel.inserts)
                    if (const auto state = states->second.find (insert.insertID); state != states->second.end())
                        insert.state = state->second;

    return copy;
}

//==============================================================================
juce::File Session::getVersionFolder() const
{
    return file.getSiblingFile (file.getFileNameWithoutExtension() + utf8 (" Stände"));
}

std::vector<Session::Version> Session::getVersions() const
{
    std::vector<Version> versions;

    if (file == juce::File())
        return versions;

    for (const auto& f : getVersionFolder().findChildFiles (juce::File::findFiles, false, "*" + getVersionExtension()))
    {
        const auto title = f.getFileNameWithoutExtension();
        const auto n = [&title] (int from, int length) { return title.substring (from, from + length).getIntValue(); };
        Version version { f, title, f.getLastModificationTime() };

        if (title.length() > versionTimeLength && title.substring (0, versionTimeLength).retainCharacters ("0123456789").length() == 14)
        {
            version.name = title.substring (versionTimeLength).trim();
            version.time = juce::Time (n (0, 4), juce::jlimit (1, 12, n (5, 2)) - 1, n (8, 2), n (11, 2), n (14, 2), n (17, 2));
        }

        versions.push_back (std::move (version));
    }

    std::sort (versions.begin(), versions.end(), [] (const auto& a, const auto& b)
    {
        return a.time != b.time ? a.time > b.time : a.file.getFileName() > b.file.getFileName();
    });
    return versions;
}

juce::Result Session::keepVersion (const juce::String& name)
{
    juce::File kept;
    return writeVersion (name, kept);
}

juce::Result Session::writeVersion (const juce::String& name, juce::File& kept)
{
    if (file == juce::File())
        return juce::Result::fail ("Bitte zuerst das Projekt speichern.");

    if (isRecording())
        return juce::Result::fail (utf8 ("Während der Aufnahme nicht verfügbar."));

    auto copy = getSongWithPlugins();

    if (const auto result = collectAudio (copy, getAudioFolderFor (file)); result.failed())
        return result;

    const auto folder = getVersionFolder(), project = file.getParentDirectory();

    if (const auto made = folder.createDirectory(); made.failed())
        return made;

    kept = folder.getNonexistentChildFile (juce::Time::getCurrentTime().formatted (versionTime) + " " + toFileName (name), getVersionExtension(), true);

    // The paths count from the project, so both can be moved together.
    if (! copy.toXml (project)->writeTo (kept))
        return juce::Result::fail ("Speichern fehlgeschlagen: " + kept.getFullPathName());

    return juce::Result::ok();
}

juce::Result Session::openVersion (const juce::File& version, bool asNewProject)
{
    if (isRecording())
        return juce::Result::fail (utf8 ("Während der Aufnahme nicht verfügbar."));

    Song loaded;

    if (const auto xml = juce::parseXML (version); xml == nullptr)
        return juce::Result::fail ("Projektstand konnte nicht gelesen werden: " + version.getFileName());
    else if (const auto result = Song::fromXml (*xml, version.getParentDirectory().getParentDirectory(), loaded); result.failed())
        return result;

    if (asNewProject)
    {
        file = juce::File();
    }
    else
    {
        // What is open now must not get lost, unless it has been kept already.
        juce::File kept;

        if (const auto result = writeVersion (utf8 ("Vor Wiederherstellung"), kept); result.failed())
            return result;

        for (const auto& other : getVersions())
            if (other.file != kept && other.file.hasIdenticalContentTo (kept))
            {
                kept.deleteFile();
                break;
            }
    }

    replaceSong (std::move (loaded), true);
    engine.seek (0.0);
    markAsChanged();
    return juce::Result::ok();
}

//==============================================================================
juce::Result Session::writeWithAudio (Song content, const juce::File& target)
{
    if (const auto made = target.getParentDirectory().createDirectory(); made.failed())
        return made;

    if (const auto result = collectAudio (content, getAudioFolderFor (target)); result.failed())
        return result;

    return content.toXml (target.getParentDirectory())->writeTo (target) ? juce::Result::ok()
                                                                         : juce::Result::fail ("Speichern fehlgeschlagen: " + target.getFullPathName());
}

juce::Result Session::saveTemplate (const juce::File& target, bool withContent) const
{
    auto content = getSongWithPlugins();

    if (! withContent)
        content.removeContent();

    return writeWithAudio (std::move (content), target);
}

juce::Result Session::newFromTemplate (const juce::File& source)
{
    const auto xml = juce::parseXML (source);

    if (xml == nullptr)
        return juce::Result::fail ("Vorlage konnte nicht gelesen werden: " + source.getFileNameWithoutExtension());

    Song loaded;

    if (const auto result = Song::fromXml (*xml, source.getParentDirectory(), loaded); result.failed())
        return result;

    file = juce::File();
    replaceSong (std::move (loaded), true);
    engine.seek (0.0);
    return juce::Result::ok();
}

juce::Result Session::savePreset (const juce::File& target, juce::int64 trackID) const
{
    auto preset = getSongWithPlugins().makePreset (trackID);
    return preset.tracks.empty() ? juce::Result::fail ("Die Spur ist nicht mehr vorhanden.") : writeWithAudio (std::move (preset), target);
}

juce::Result Session::loadPreset (const juce::File& source, juce::int64& trackID)
{
    const auto xml = juce::parseXML (source);
    Song preset;

    if (xml == nullptr || Song::fromXml (*xml, source.getParentDirectory(), preset).failed() || preset.tracks.empty())
        return juce::Result::fail ("Preset konnte nicht gelesen werden: " + source.getFileNameWithoutExtension());

    if (trackID != 0 && (song.findTrack (trackID) == nullptr || ! song.canTakePreset (trackID, preset)))
        return juce::Result::fail (utf8 ("Instrument-Presets können nicht auf Audiospuren geladen werden."));

    finishGesture();
    edit ([&] (Song& s)
    {
        if (trackID != 0)
        {
            s.applyPreset (trackID, preset);
            return;
        }

        auto& track = s.addTrack (source.getFileNameWithoutExtension(), preset.tracks.front().role);
        const auto made = track.id;
        const auto& from = preset.tracks.front();
        track.volume = from.volume;
        track.pan = from.pan;
        track.colour = from.colour;
        track.inputLeft = from.inputLeft;
        track.inputRight = from.inputRight;
        s.applyPreset (made, preset);
        trackID = made;
    });
    return juce::Result::ok();
}

bool Session::removeStored (const juce::File& stored) const
{
    const auto audio = getAudioFolderFor (stored);
    bool isUsed = false;
    auto copy = song;
    copy.forEachFile ([&] (juce::File& used) { isUsed = isUsed || used.isAChildOf (audio); });

    if (! stored.moveToTrash())
        return false;

    if (! isUsed && audio.isDirectory())
        audio.moveToTrash();

    return true;
}
