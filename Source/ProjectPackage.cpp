#include "ProjectPackage.h"
#include "Session.h"

#include <array>
#include <map>

namespace
{
juce::String utf8 (const char* text)        { return juce::String::fromUTF8 (text); }
juce::Result stopped()                      { return juce::Result::fail ("Abgebrochen."); }

constexpr juce::int64 maxSize = 0x7fffffff; // what juce::ZipFile can still read
constexpr int blockSize = 1 << 18, maxEntries = 30000;

juce::uint32 addToChecksum (juce::uint32 crc, const juce::uint8* data, size_t size) noexcept
{
    static const auto table = []
    {
        std::array<juce::uint32, 256> t {};

        for (juce::uint32 i = 0; i < 256; ++i)
        {
            t[i] = i;

            for (int bit = 0; bit < 8; ++bit)
                t[i] = (t[i] & 1) != 0 ? 0xedb88320u ^ (t[i] >> 1) : t[i] >> 1;
        }

        return t;
    }();

    crc = ~crc;

    for (size_t i = 0; i < size; ++i)
        crc = table[(crc ^ data[i]) & 0xff] ^ (crc >> 8);

    return ~crc;
}

/** Audio hardly gets smaller, so everything goes in as it is. juce::ZipFile::Builder would hold whole recordings in memory. */
class Writer final
{
public:
    Writer (juce::FileOutputStream& s, std::function<bool (juce::int64)> bytesDone) : out (s), report (std::move (bytesDone)) {}

    juce::Result add (juce::InputStream& source, const juce::String& name, juce::Time time)
    {
        Entry entry;
        entry.name = name;
        entry.time = (juce::uint32) ((time.getSeconds() / 2) | (time.getMinutes() << 5) | (time.getHours() << 11));
        entry.date = (juce::uint32) (time.getDayOfMonth() | ((time.getMonth() + 1) << 5) | (juce::jlimit (0, 127, time.getYear() - 1980) << 9));
        entry.position = out.getPosition();
        writeHead (entry, false);
        const auto dataStart = out.getPosition();

        for (;;)
        {
            const int size = source.read (buffer, blockSize);

            if (size < 0)
                return juce::Result::fail ("Lesen fehlgeschlagen: " + name);

            if (size == 0)
                break;

            entry.checksum = addToChecksum (entry.checksum, buffer, (size_t) size);
            entry.size += size;

            if (dataStart + entry.size > maxSize)
                return juce::Result::fail (utf8 ("Das Projekt ist größer als 2 GB. Stattdessen den Projektordner kopieren."));

            if (! out.write (buffer, (size_t) size))
                return noSpace();

            if (! report (size))
                return stopped();
        }

        const auto end = out.getPosition();
        out.setPosition (entry.position);
        writeHead (entry, false);
        out.setPosition (end);
        entries.push_back (std::move (entry));
        return out.getStatus().wasOk() ? juce::Result::ok() : noSpace();
    }

    juce::Result finish()
    {
        const auto start = out.getPosition();

        for (const auto& entry : entries)
            writeHead (entry, true);

        const auto size = out.getPosition() - start;
        out.writeInt (0x06054b50);
        out.writeInt (0);
        out.writeShort ((short) entries.size());
        out.writeShort ((short) entries.size());
        out.writeInt ((int) size);
        out.writeInt ((int) start);
        out.writeShort (0);
        out.flush();
        return out.getStatus().wasOk() && out.getPosition() <= maxSize ? juce::Result::ok() : noSpace();
    }

    static juce::Result noSpace()       { return juce::Result::fail (utf8 ("Schreiben fehlgeschlagen, möglicherweise fehlt Speicherplatz.")); }

private:
    struct Entry
    {
        juce::String name;
        juce::uint32 time = 0, date = 0, checksum = 0;
        juce::int64 position = 0, size = 0;
    };

    /** In front of the data, or in the directory at the end. */
    void writeHead (const Entry& entry, bool inDirectory)
    {
        out.writeInt (inDirectory ? 0x02014b50 : 0x04034b50);

        if (inDirectory)
            out.writeShort (20);

        out.writeShort (20);
        out.writeShort (1 << 11); // names are UTF-8
        out.writeShort (0);
        out.writeShort ((short) entry.time);
        out.writeShort ((short) entry.date);
        out.writeInt ((int) entry.checksum);
        out.writeInt ((int) entry.size);
        out.writeInt ((int) entry.size);
        out.writeShort ((short) entry.name.getNumBytesAsUTF8());
        out.writeShort (0);

        if (inDirectory)
        {
            out.writeShort (0);
            out.writeShort (0);
            out.writeShort (0);
            out.writeInt (0);
            out.writeInt ((int) entry.position);
        }

        out.write (entry.name.toRawUTF8(), entry.name.getNumBytesAsUTF8());
    }

    juce::FileOutputStream& out;
    const std::function<bool (juce::int64)> report;
    std::vector<Entry> entries;
    juce::HeapBlock<juce::uint8> buffer { blockSize };
};
}

juce::Result ProjectPackage::write (Song song, const juce::File& target, const Progress& progress, juce::StringArray& missing)
{
    // As if the project had been saved in a folder of its own. That one never exists.
    const auto name = target.getFileNameWithoutExtension();
    const auto folder = target.getSiblingFile (name), audio = folder.getChildFile (name + " Audio");
    std::map<juce::String, juce::File> inside;          // by the path outside
    std::vector<std::pair<juce::File, juce::File>> files;
    juce::StringArray names;
    juce::int64 total = 0, done = 0;
    song.reference = juce::File();
    song.forEachFile ([&] (juce::File& used)
    {
        if (used == juce::File())
            return;

        auto& place = inside[used.getFullPathName()];

        if (place == juce::File())
        {
            const auto title = used.getFileNameWithoutExtension(), extension = used.getFileExtension();
            auto free = title + extension;

            for (int number = 2; names.contains (free, true); ++number)
                free = title + " (" + juce::String (number) + ")" + extension;

            names.add (free);
            place = audio.getChildFile (free);

            if (used.existsAsFile())
            {
                files.emplace_back (used, place);
                total += used.getSize();
            }
            else
            {
                missing.add (used.getFullPathName());
            }
        }

        used = place;
    });

    if (total > maxSize || (int) files.size() > maxEntries)
        return juce::Result::fail (utf8 ("Das Projekt ist größer als 2 GB. Stattdessen den Projektordner kopieren."));

    juce::TemporaryFile temporary (target, juce::TemporaryFile::useHiddenFile);

    {
        juce::FileOutputStream out (temporary.getFile(), 1 << 18);

        if (out.failedToOpen())
            return juce::Result::fail (utf8 ("Datei kann nicht angelegt werden: ") + target.getFullPathName());

        Writer writer (out, [&] (juce::int64 bytes) { done += bytes; return progress ((double) done / (double) juce::jmax ((juce::int64) 1, total)); });
        const auto text = song.toXml (folder)->toString().toStdString();
        juce::MemoryInputStream project (text.data(), text.size(), false);

        if (const auto result = writer.add (project, name + Session::getExtension(), juce::Time::getCurrentTime()); result.failed())
            return result;

        for (const auto& [from, to] : files)
        {
            juce::FileInputStream in (from);

            if (in.failedToOpen())
                return juce::Result::fail ("Lesen fehlgeschlagen: " + from.getFullPathName());

            if (const auto result = writer.add (in, audio.getFileName() + "/" + to.getFileName(), from.getLastModificationTime()); result.failed())
                return result;
        }

        if (const auto result = writer.finish(); result.failed())
            return result;
    }

    return temporary.overwriteTargetFileWithTemporary() ? juce::Result::ok() : juce::Result::fail ("Speichern fehlgeschlagen: " + target.getFullPathName());
}

juce::Result ProjectPackage::unpack (const juce::File& package, const juce::File& parentFolder, const Progress& progress, juce::File& project)
{
    juce::ZipFile zip (package);
    const auto broken = juce::Result::fail (utf8 ("Kein gültiges AS1-PACK-Paket oder unvollständig: ") + package.getFileName());
    juce::int64 total = 0, done = 0;
    juce::String projectName;

    // It may come from anywhere, so nothing in it may end up outside of the new folder.
    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        const auto& entry = *zip.getEntry (i);
        const auto path = entry.filename.replaceCharacter ('\\', '/');
        const auto parts = juce::StringArray::fromTokens (path, "/", {});

        if (entry.isSymbolicLink || path.startsWithChar ('/') || path.containsChar (':') || parts.contains ("..") || entry.uncompressedSize < 0)
            return broken;

        if (parts.size() == 1 && path.endsWithIgnoreCase (Session::getExtension()))
            projectName = path;

        total += entry.uncompressedSize;
    }

    if (projectName.isEmpty())
        return broken;

    if (const auto space = parentFolder.getBytesFreeOnVolume(); space > 0 && space < total + (1 << 20))
        return juce::Result::fail (utf8 ("Nicht genug Speicherplatz in ") + parentFolder.getFullPathName());

    const auto folder = parentFolder.getNonexistentChildFile (package.getFileNameWithoutExtension(), {}, true);

    if (const auto made = folder.createDirectory(); made.failed())
        return juce::Result::fail (utf8 ("Ordner kann nicht angelegt werden: ") + folder.getFullPathName());

    const auto copy = [&]
    {
        juce::HeapBlock<char> buffer (blockSize);

        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            const auto& entry = *zip.getEntry (i);
            const auto path = entry.filename.replaceCharacter ('\\', '/');

            if (path.endsWithChar ('/'))
                continue;

            const auto file = folder.getChildFile (path);
            const std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));

            if (in == nullptr || ! file.isAChildOf (folder) || file.exists())
                return broken;

            if (file.getParentDirectory().createDirectory().failed())
                return Writer::noSpace();

            juce::FileOutputStream out (file);
            juce::int64 size = 0;

            if (out.failedToOpen())
                return Writer::noSpace();

            for (;;)
            {
                const int read = in->read (buffer, blockSize);

                if (read <= 0)
                    break;

                if ((size += read) > entry.uncompressedSize)
                    return broken;

                if (! out.write (buffer, (size_t) read))
                    return Writer::noSpace();

                done += read;

                if (! progress ((double) done / (double) juce::jmax ((juce::int64) 1, total)))
                    return stopped();
            }

            out.flush();

            if (out.getStatus().failed())
                return Writer::noSpace();

            if (size != entry.uncompressedSize)
                return broken;
        }

        return juce::Result::ok();
    };

    if (const auto result = copy(); result.failed())
    {
        folder.deleteRecursively(); // it was made a moment ago
        return result;
    }

    project = folder.getChildFile (projectName);
    return juce::Result::ok();
}
