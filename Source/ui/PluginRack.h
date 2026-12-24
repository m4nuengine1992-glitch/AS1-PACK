#pragma once

#include "PluginLibrary.h"
#include "TrackHeader.h"

/** Adding plugins and their windows. */
class PluginRack final
{
public:
    PluginRack (Session&, PlaybackEngine&, PluginLibrary&);
    ~PluginRack();

    std::function<void (const juce::String&)> onProblem;
    std::function<bool (const juce::KeyPress&)> onKey;      // keys a plugin has no use for

    /** Adds everything there is to a menu, sorted by maker, and the search for new ones. */
    void addToMenu (juce::PopupMenu&, bool instruments, std::function<void (const PluginLibrary::Entry&)> chosen);

    /** The search for VST3 files alone, with what could not be loaded. */
    void addSearchToMenu (juce::PopupMenu&);

    /** Puts a plugin at the end of a track and opens it. */
    void add (juce::int64 trackID, const PluginLibrary::Entry&);

    /** A new track that a plugin plays. Returns its id. */
    juce::int64 addInstrumentTrack (const PluginLibrary::Entry&);

    /** An effect track with a plugin from on board, or none. Returns its id. */
    juce::int64 addEffectTrack (const juce::String& plugin, const juce::String& name);

    void open (juce::int64 insertID);
    void close (juce::int64 insertID)           { windows.erase (insertID); }
    bool isOpen (juce::int64 insertID) const    { return windows.find (insertID) != windows.end(); }

    /** Call regularly. */
    void update();

    PluginLibrary& getLibrary() noexcept        { return library; }

private:
    struct Window;

    static Insert makeInsert (const PluginLibrary::Entry&, Song&);

    Session& session;
    PlaybackEngine& engine;
    PluginLibrary& library;
    std::map<juce::int64, std::unique_ptr<Window>> windows;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginRack)
};
