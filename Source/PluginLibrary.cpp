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

juce::int64 getTime (const juce::String& path)      { return juce::File (path).getLastModificationTime().toMilliseconds(); }
}

PluginLibrary::PluginLibrary (juce::File file)  : Thread ("Plugin search"), listFile (std::move (file))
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
        entries.push_back ({ plugin.name, {}, plugin.group, plugin.description, "m4nu:" + plugin.key, plugin.isInstrument });

    const juce::ScopedLock guard (lock);
    const auto firstExternal = (std::ptrdiff_t) entries.size();

    for (const auto& [path, scanned] : files)
        for (const auto& description : scanned.plugins)
            entries.push_back ({ description.name, description.manufacturerName.isEmpty() ? juce::String ("Andere") : description.manufacturerName, {}, {},
                                 description.createXml()->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()), description.isInstrument });

    std::sort (entries.begin() + firstExternal, entries.end(), [] (const auto& a, const auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    return entries;
}

juce::StringArray PluginLibrary::getFailedFiles() const
{
    const juce::ScopedLock guard (lock);
    juce::StringArray result;

    for (const auto& [path, scanned] : files)
        if (scanned.failed)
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

void PluginLibrary::search()
{
    if (! isThreadRunning())
        startThread (Priority::low);
}

void PluginLibrary::run()
{
    juce::VST3PluginFormat format;
    const auto paths = format.searchPathsForPlugins (format.getDefaultLocationsToSearch(), true, false);
    std::map<juce::String, Scanned> result;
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
        searched = true;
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

    searched = true;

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
