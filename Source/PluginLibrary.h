#pragma once

#include "engine/PluginHost.h"

#include <juce_audio_processors/juce_audio_processors.h>

/** Knows which plugins there are and makes them. VST3 files are looked at in a separate process,
    so a broken one cannot take the program down. */
class PluginLibrary  : public juce::ChangeBroadcaster,
                       private juce::Thread
{
public:
    /** listFile keeps the result of the last search. What lies in ownFolder belongs to the DAW and always shows. */
    PluginLibrary (juce::File listFile, juce::File ownFolder);
    ~PluginLibrary() override;

    struct Entry
    {
        juce::String name;
        juce::String maker;         // empty for the ones on board
        juce::String description;
        juce::String plugin;        // for Insert::plugin
        bool isInstrument = false;
        bool isOwn = false;         // a VST3 file from the folder of the DAW
        juce::String prefix {};     // stands before the name in the menu

        juce::String getMenuText() const    { return prefix + name + (description.isEmpty() ? juce::String() : " (" + description + ")"); }
    };

    /** The ones on board come first. */
    std::vector<Entry> getEntries() const;

    /** Files that crashed, hung or are no plugins for this version of the program. */
    juce::StringArray getFailedFiles (bool onlyOwn = false) const;

    /** Looks for new and changed VST3 files in the background. Sends change messages on the way.
        Without everywhere only the folder of the DAW is looked at, which is quick. */
    void search (bool everywhere = true);
    const juce::File& getOwnFolder() const noexcept     { return ownFolder; }
    bool isSearching() const                    { return isThreadRunning(); }
    juce::String getSearchStatus() const;
    bool wasSearched() const;

    /** False: only the plugins on board are made. For projects that crash with theirs. */
    void setExternalAllowed (bool allowed)      { externalAllowed = allowed; }
    bool isExternalAllowed() const noexcept     { return externalAllowed; }

    /** Leaves out one VST3 file until allow() is called, because it took the program down. Takes any path inside it. */
    void block (const juce::String& path)       { blocked = path; }
    bool isBlocked (const juce::String& insertedPlugin) const;
    void allow()                                { blocked.clear(); }

    /** The factory for a PluginHost. Message thread. */
    std::unique_ptr<juce::AudioProcessor> create (const Insert&, double rate, int blockSize, juce::String& error);

    /** The other end of a search: looks into one file and writes what is there. Returns false if the command line is not about that. */
    static bool handleCommandLine (const juce::StringArray& arguments);

private:
    struct Scanned
    {
        juce::int64 time = 0;
        bool failed = false;
        std::vector<juce::PluginDescription> plugins;
    };

    void run() override;
    Scanned scan (const juce::String& path);
    void load();
    void save() const;

    bool isOwn (const juce::String& path) const { return juce::File (path).isAChildOf (ownFolder); }

    const juce::File listFile, ownFolder;
    juce::AudioPluginFormatManager formats;
    mutable juce::CriticalSection lock;
    std::map<juce::String, Scanned> files;
    juce::String status, blocked;
    bool searched = false, externalAllowed = true;
    std::atomic<bool> everywhere { true };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginLibrary)
};
