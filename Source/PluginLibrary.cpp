#include "PluginLibrary.h"
#include "BuiltInPlugins.h"

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace
{
juce::String utf8 (const char* text)        { return juce::String::fromUTF8 (text); }

const juce::String scanArgument { "--scan-plugin" };

/** Why a VST3 file cannot be used, as far as the system knows. */
juce::String getReason (const juce::String& path)
{
   #if JUCE_WINDOWS
    juce::File library (path);

    if (library.isDirectory())
        library = library.getChildFile (sizeof (void*) == 8 ? "Contents/x86_64-win" : "Contents/x86-win").getChildFile (library.getFileName());

    if (! library.existsAsFile())
        return utf8 ("Für ") + (sizeof (void*) == 8 ? "64" : "32") + utf8 (" Bit nicht verfügbar: ") + library.getFullPathName();

    if (auto* module = LoadLibraryExW (library.getFullPathName().toWideCharPointer(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH))
    {
        FreeLibrary (module);
        return utf8 ("Das Plugin konnte nicht initialisiert werden. Mögliche Ursache: fehlende Lizenzaktivierung, z. B. iLok oder Herstellerkonto.");
    }

    const auto code = GetLastError();
    wchar_t text[512] {};
    FormatMessageW (FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, text, 511, nullptr);
    return "Windows-Meldung: " + juce::String (text).trim() + " (" + juce::String ((int) code) + ")\n" + library.getFullPathName();
   #else
    return utf8 ("Initialisierung des Plugins fehlgeschlagen: ") + path;
   #endif
}

constexpr int longestScanMs = 60000;

/** Of the newest file inside, because a folder keeps its time when a new build goes into it. */
juce::int64 getTime (const juce::String& path)
{
    const juce::File plugin (path);
    auto time = plugin.getLastModificationTime().toMilliseconds();

    if (plugin.isDirectory())
        for (const auto& entry : juce::RangedDirectoryIterator (plugin.getChildFile ("Contents"), true, "*", juce::File::findFiles))
            time = juce::jmax (time, entry.getModificationTime().toMilliseconds());

    return time;
}
}

PluginLibrary::PluginLibrary (juce::File file, juce::File folder)
    : Thread ("Plugin search"), listFile (std::move (file)), ownFolder (std::move (folder))
{
    formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
    load();
}

PluginLibrary::~PluginLibrary()
{
    stopThread (longestScanMs);
}

//==============================================================================
std::vector<PluginLibrary::Entry> PluginLibrary::getEntries() const
{
    std::vector<Entry> entries;

    for (const auto& plugin : getBuiltInPlugins())
        if (plugin.isListed)
            entries.push_back ({ plugin.name, {}, plugin.description, "m4nu:" + plugin.key, plugin.isInstrument, false,
                                 plugin.isOurs ? "FINSTA - " : "" });

    const juce::ScopedLock guard (lock);
    const auto firstExternal = (std::ptrdiff_t) entries.size();

    for (const auto& [path, scanned] : files)
        for (const auto& description : scanned.plugins)
        {
            if (description.manufacturerName.containsIgnoreCase ("M4NN4M")
                || description.name.containsIgnoreCase ("M4NN4M"))
                continue;

            entries.push_back ({ description.name, description.manufacturerName.isEmpty() ? juce::String ("Andere") : description.manufacturerName, {},
                                 description.createXml()->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()), description.isInstrument, isOwn (path) });
        }

    std::sort (entries.begin() + firstExternal, entries.end(), [] (const auto& a, const auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    return entries;
}

juce::StringArray PluginLibrary::getFailedFiles (bool onlyOwn) const
{
    const juce::ScopedLock guard (lock);
    juce::StringArray result;

    for (const auto& [path, scanned] : files)
        if (scanned.failed && (! onlyOwn || isOwn (path)))
            result.add (juce::File (path).getFileName());

    return result;
}

juce::String PluginLibrary::getSearchStatus() const
{
    const juce::ScopedLock guard (lock);
    return status;
}

bool PluginLibrary::wasSearched() const
{
    const juce::ScopedLock guard (lock);
    return searched;
}

void PluginLibrary::search (bool all)
{
    if (isThreadRunning())
        return;

    everywhere = all;
    startThread (Priority::low);
}

void PluginLibrary::run()
{
    juce::VST3PluginFormat format;
    const bool all = everywhere;
    auto paths = format.searchPathsForPlugins (juce::FileSearchPath (ownFolder.getFullPathName()), true, false);
    std::map<juce::String, Scanned> result;

    if (all)
    {
        paths.addArray (format.searchPathsForPlugins (format.getDefaultLocationsToSearch(), true, false));
        paths.removeDuplicates (true);
    }
    else
    {
        const juce::ScopedLock guard (lock);

        for (const auto& [path, scanned] : files)
            if (! isOwn (path))
                result[path] = scanned;
    }

    int done = 0;

    for (const auto& path : paths)
    {
        if (threadShouldExit())
            return;

        Scanned known;
        {
            const juce::ScopedLock guard (lock);
            status = juce::String (++done) + " von " + juce::String (paths.size()) + ": " + juce::File (path).getFileNameWithoutExtension();

            if (const auto it = files.find (path); it != files.end())
                known = it->second;
        }
        sendChangeMessage();

        // What failed before gets another chance, the rest only if it is new.
        result[path] = known.time == getTime (path) && ! known.failed ? known : scan (path);
    }

    {
        const juce::ScopedLock guard (lock);
        files = std::move (result);
        searched = searched || all;
        status.clear();
        save();
    }
    sendChangeMessage();
}

PluginLibrary::Scanned PluginLibrary::scan (const juce::String& path)
{
    Scanned result;
    result.time = getTime (path);
    result.failed = true;
    const juce::TemporaryFile output (".xml");
    juce::ChildProcess process;

    if (! process.start (juce::StringArray { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(),
                                             scanArgument, path, output.getFile().getFullPathName() }, 0))
        return result;

    for (int waited = 0; process.isRunning(); waited += 20)
    {
        if (waited > longestScanMs || threadShouldExit())
        {
            process.kill();
            return result;
        }

        wait (20);
    }

    if (const auto xml = juce::parseXML (output.getFile()))
    {
        for (const auto* child : xml->getChildIterator())
            if (juce::PluginDescription description; description.loadFromXml (*child))
                result.plugins.push_back (description);

        result.failed = result.plugins.empty();
    }

    return result;
}

bool PluginLibrary::handleCommandLine (const juce::StringArray& arguments)
{
    if (arguments.size() < 3 || arguments[0] != scanArgument)
        return false;

   #if JUCE_WINDOWS
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX); // die quietly
   #endif

    juce::XmlElement xml ("PLUGINS");
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, arguments[1]);

    for (const auto* description : found)
        xml.addChildElement (description->createXml().release());

    xml.writeTo (juce::File (arguments[2]));
    return true;
}

//==============================================================================
void PluginLibrary::load()
{
    const auto xml = juce::parseXML (listFile);

    if (xml == nullptr)
        return;

    searched = xml->getBoolAttribute ("everywhere", true);

    for (const auto* file : xml->getChildWithTagNameIterator ("FILE"))
    {
        auto& scanned = files[file->getStringAttribute ("path")];
        scanned.time = file->getStringAttribute ("time").getLargeIntValue();
        scanned.failed = file->getBoolAttribute ("failed");

        for (const auto* child : file->getChildIterator())
            if (juce::PluginDescription description; description.loadFromXml (*child))
                scanned.plugins.push_back (description);
    }
}

void PluginLibrary::save() const
{
    juce::XmlElement xml ("PLUGINS");
    xml.setAttribute ("everywhere", searched ? 1 : 0);

    for (const auto& [path, scanned] : files)
    {
        auto* file = xml.createNewChildElement ("FILE");
        file->setAttribute ("path", path);
        file->setAttribute ("time", juce::String (scanned.time));
        file->setAttribute ("failed", scanned.failed ? 1 : 0);

        for (const auto& description : scanned.plugins)
            file->addChildElement (description.createXml().release());
    }

    listFile.getParentDirectory().createDirectory();
    xml.writeTo (listFile);
}

/** A VST3 can be a folder with the real file somewhere in it. */
static bool isInside (const juce::String& path, const juce::String& plugin)
{
    const juce::File inner (path), outer (plugin);
    return path.isNotEmpty() && plugin.isNotEmpty() && (inner == outer || inner.isAChildOf (outer));
}

bool PluginLibrary::isBlocked (const juce::String& insertedPlugin) const
{
    juce::PluginDescription description;
    const auto xml = blocked.isNotEmpty() ? juce::parseXML (insertedPlugin) : nullptr;
    return xml != nullptr && description.loadFromXml (*xml) && isInside (blocked, description.fileOrIdentifier);
}

//==============================================================================
std::unique_ptr<juce::AudioProcessor> PluginLibrary::create (const Insert& insert, double rate, int blockSize, juce::String& error)
{
    if (insert.plugin.startsWith ("m4nu:"))
    {
        auto plugin = createBuiltInPlugin (insert.plugin.fromFirstOccurrenceOf (":", false, false));

        if (plugin == nullptr)
            error = juce::String::fromUTF8 ("Dieses Plugin wird von der installierten Version nicht unterstützt.");

        return plugin;
    }

    juce::PluginDescription wanted;

    if (const auto xml = juce::parseXML (insert.plugin); xml == nullptr || ! wanted.loadFromXml (*xml))
    {
        error = juce::String::fromUTF8 ("Der Eintrag im Projekt ist beschädigt.");
        return nullptr;
    }

    if (! externalAllowed)
    {
        error = juce::String::fromUTF8 ("Nicht geladen, da das Projekt ohne VST3-Plugins geöffnet wurde.");
        return nullptr;
    }

    // The project may come from another computer, where the same plugin lies somewhere else.
    if (! juce::File (wanted.fileOrIdentifier).exists())
    {
        const juce::ScopedLock guard (lock);

        for (const auto& [path, scanned] : files)
            for (const auto& description : scanned.plugins)
                if (description.uniqueId == wanted.uniqueId && description.name == wanted.name)
                    wanted = description;
    }

    if (isBlocked (insert.plugin) || isInside (blocked, wanted.fileOrIdentifier))
    {
        error = juce::String::fromUTF8 ("Nach einem Absturz nicht geladen.");
        return nullptr;
    }

    if (! juce::File (wanted.fileOrIdentifier).exists())
    {
        error = "Nicht installiert: " + wanted.fileOrIdentifier;
        return nullptr;
    }

    auto plugin = formats.createPluginInstance (wanted, rate, blockSize, error);

    if (plugin == nullptr) // JUCE only says that it did not work
        error = getReason (wanted.fileOrIdentifier);

    return plugin;
}
