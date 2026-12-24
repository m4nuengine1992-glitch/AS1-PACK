#pragma once

#include "engine/PluginHost.h"

#include <juce_audio_processors/juce_audio_processors.h>

/** Knows which plugins there are and makes them. VST3 files are looked at in a separate process,
    so a broken one cannot take the program down. */
class PluginLibrary  : public juce::ChangeBroadcaster,
                       private juce::Thread
{
public:
    /** listFile keeps the result of the last search. */
    explicit PluginLibrary (juce::File listFile);
    ~PluginLibrary() override;

    struct Entry
    {
        juce::String name;
        juce::String maker;         // empty for the ones on board
        juce::String group, description;
        juce::String plugin;        // for Insert::plugin
        bool isInstrument = false;
    };

    /** The ones on board come first. */
    std::vector<Entry> getEntries() const;

    /** Files that crashed, hung or are no plugins for this version of the program. */
    juce::StringArray getFailedFiles() const;

    /** Looks for new and changed VST3 files in the background. Sends change messages on the way. */
    void search();
    bool isSearching() const                    { return isThreadRunning(); }
    juce::String getSearchStatus() const;
    bool wasSearched() const;

    /** False: only the plugins on board are made. For projects that crash with theirs. */
    void setExternalAllowed (bool allowed)      { externalAllowed = allowed; }
    bool isExternalAllowed() const noexcept     { return externalAllowed; }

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

    const juce::File listFile;
    juce::AudioPluginFormatManager formats;
    mutable juce::CriticalSection lock;
    std::map<juce::String, Scanned> files;
    juce::String status;
    bool searched = false, externalAllowed = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginLibrary)
};
