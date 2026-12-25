#pragma once

#include "engine/Song.h"

/** A project with all its audio in one file, to keep or to pass on. It is a plain zip, so any computer can look inside
    even without AS1 PACK. Safe on any thread, as long as the song is a copy. */
namespace ProjectPackage
{
inline juce::String getExtension()      { return ".as1"; }

/** Gets how far it is (0 to 1) and returns false to stop. */
using Progress = std::function<bool (double)>;

/** The reference track is left out. Files that are gone are listed in missing. Replaces the target only once everything is written. */
juce::Result write (Song, const juce::File& target, const Progress&, juce::StringArray& missing);

/** Makes a new folder named like the package inside of another one, never touches one that is there. project becomes the
    file to open. After a failure or a stop nothing is left. */
juce::Result unpack (const juce::File& package, const juce::File& parentFolder, const Progress&, juce::File& project);
}
