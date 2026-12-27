#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

#include "Manual.h"
#include "TextData.h"

namespace
{
juce::String utf8 (const char* text)       { return juce::String::fromUTF8 (text); }

juce::String escape (const juce::String& text)
{
    return text.replace ("&", "&amp;").replace ("<", "&lt;").replace (">", "&gt;");
}

/** Every second part of the text goes into the tag. */
juce::String wrap (const juce::String& text, const juce::String& mark, const juce::String& tag)
{
    juce::String out;
    auto rest = text;

    for (;;)
    {
        const int begin = rest.indexOf (mark);
        const int end = begin < 0 ? -1 : rest.indexOf (begin + mark.length(), mark);

        if (end < 0)
            return out + rest;

        out << rest.substring (0, begin) << "<" << tag << ">" << rest.substring (begin + mark.length(), end) << "</" << tag << ">";
        rest = rest.substring (end + mark.length());
    }
}

juce::String inLine (const juce::String& text)
{
    return wrap (wrap (escape (text.trim()), "**", "strong"), "`", "code");
}

juce::String makeFrame (const juce::String& title, const juce::String& body)
{
    return utf8 (R"(<!DOCTYPE html>
<html lang="de">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>)") + title + utf8 (R"(</title>
<style>
body { margin: 0 auto; padding: 32px 24px 80px; max-width: 820px; background: #16191b; color: #d5dadd; font: 16px/1.6 "Segoe UI", sans-serif; }
h1 { margin: 0 0 8px; font-size: 28px; }
h2 { margin: 44px 0 12px; padding-top: 12px; border-top: 1px solid #3a4146; font-size: 21px; }
nav { display: flex; flex-wrap: wrap; gap: 6px 18px; margin: 20px 0; }
a { color: #9fb4c2; }
code { padding: 1px 5px; border-radius: 3px; background: #262b2f; font: 14px Consolas, monospace; }
table { width: 100%; border-collapse: collapse; }
th, td { padding: 6px 10px; border-bottom: 1px solid #2c3236; text-align: left; vertical-align: top; }
li { margin: 7px 0; }
pre { white-space: pre-wrap; font: 13px/1.5 Consolas, monospace; }
@media print { body { background: #fff; color: #000; } a { color: #000; } code { background: #eee; } nav { display: none; } }
</style>
</head>
<body>
)") + body + "</body>\n</html>\n";
}

/** Where a file really lies. Installed from the Microsoft Store, Windows moves new files in AppData to a folder of
    the package, and only AS1 PAC itself finds them under their old path. The browser needs the real one. */
juce::File getRealFile (const juce::File& file)
{
   #if JUCE_WINDOWS
    const auto handle = CreateFileW (file.getFullPathName().toWideCharPointer(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                     nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    if (handle == INVALID_HANDLE_VALUE)
        return file;

    wchar_t path[2048] {};
    const auto length = GetFinalPathNameByHandleW (handle, path, (DWORD) std::size (path), FILE_NAME_NORMALIZED);
    CloseHandle (handle);

    if (length == 0 || length >= std::size (path))
        return file;

    const juce::String real (path);

    if (real.startsWith ("\\\\?\\UNC\\"))
        return juce::File ("\\\\" + real.substring (8));

    return juce::File (real.startsWith ("\\\\?\\") ? real.substring (4) : real);
   #else
    return file;
   #endif
}

juce::Result show (const juce::File& file, const juce::String& page)
{
    if (const auto made = file.getParentDirectory().createDirectory(); made.failed())
        return made;

    if (! file.replaceWithText (page))
        return juce::Result::fail (utf8 ("Die Datei konnte nicht geschrieben werden: ") + file.getFullPathName());

    return getRealFile (file).startAsProcess() ? juce::Result::ok()
                                               : juce::Result::fail (utf8 ("Die Datei konnte nicht geöffnet werden: ") + file.getFullPathName());
}

juce::String getText (const char* data, int size)      { return juce::String::fromUTF8 (data, size); }
}

juce::String Manual::makePage (const juce::String& readme)
{
    juce::String body, contents, list;
    bool isInside = false, isTable = false;

    const auto closeList = [&]
    {
        if (list.isNotEmpty())
            body << "</" << list << ">\n";

        if (isTable)
            body << "</table>\n";

        list.clear();
        isTable = false;
    };

    const auto addHeading = [&] (const juce::String& title)
    {
        const auto id = "a" + juce::String (juce::StringArray::fromLines (contents).size());
        contents << "<a href=\"#" << id << "\">" << inLine (title) << "</a>\n";
        body << "<h2 id=\"" << id << "\">" << inLine (title) << "</h2>\n";
    };

    for (const auto& line : juce::StringArray::fromLines (readme))
    {
        if (line.startsWith ("## "))
        {
            closeList();
            isInside = line == "## Bedienung" || line == "## Dateien";

            if (isInside)
                addHeading (line == "## Bedienung" ? utf8 ("Tastenkürzel") : line.substring (3));

            continue;
        }

        if (! isInside)
            continue;

        const int dot = line.indexOf (". ");
        const bool isNumber = dot > 0 && line.substring (0, dot).containsOnly ("0123456789");

        if (line.startsWith ("### "))
        {
            closeList();
            addHeading (line.substring (4));
        }
        else if (line.startsWith ("|"))
        {
            if (line.startsWith ("| ---"))
                continue;

            const juce::String cell = isTable ? "td" : "th";

            if (! isTable)
                body << "<table>\n";

            isTable = true;
            body << "<tr>";

            for (const auto& text : juce::StringArray::fromTokens (line.trim().trimCharactersAtStart ("|").trimCharactersAtEnd ("|"), "|", ""))
                body << "<" << cell << ">" << inLine (text) << "</" << cell << ">";

            body << "</tr>\n";
        }
        else if (line.startsWith ("- ") || isNumber)
        {
            const juce::String kind = isNumber ? "ol" : "ul";

            if (list != kind)
            {
                closeList();
                list = kind;
                body << "<" << list << ">\n";
            }

            body << "<li>" << inLine (line.substring (isNumber ? dot + 2 : 2)) << "</li>\n";
        }
        else
        {
            closeList();

            if (line.trim().isNotEmpty())
                body << "<p>" << inLine (line) << "</p>\n";
        }
    }

    closeList();
    return makeFrame ("AS1 PAC - Anleitung", "<h1>AS1 PAC</h1>\n<p>Anleitung, Version " + juce::String (JUCE_APPLICATION_VERSION_STRING) + "</p>\n<nav>\n" + contents + "</nav>\n" + body);
}

juce::String Manual::makeLicencePage (const juce::String& licences)
{
    return makeFrame ("AS1 PAC - Lizenzen", "<h1>AS1 PAC: Lizenzen</h1>\n<pre>" + escape (licences) + "</pre>\n");
}

juce::Result Manual::open (const juce::File& folder)
{
    return show (folder.getChildFile ("Anleitung.html"), makePage (getText (TextData::README_md, TextData::README_mdSize)));
}

juce::Result Manual::openLicences (const juce::File& folder)
{
    return show (folder.getChildFile ("Lizenzen.html"), makeLicencePage (getText (TextData::Lizenzen_txt, TextData::Lizenzen_txtSize)));
}
