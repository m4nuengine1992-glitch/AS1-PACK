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
    std::function<void()> onKeyState;

    /** Adds everything there is to a menu, sorted by maker, and the search for new ones. */
    void addToMenu (juce::PopupMenu&, bool instruments, std::function<void (const PluginLibrary::Entry&)> chosen);

    /** The search for VST3 files alone, with what could not be loaded. */
    void addSearchToMenu (juce::PopupMenu&);

    /** Puts a plugin at the end of a track and opens it. */
    void add (juce::int64 trackID, const PluginLibrary::Entry&);

    /** A new track that a plugin plays. Returns its id, or 0 if the plugin did not load. */
    juce::int64 addInstrumentTrack (const PluginLibrary::Entry&);

    /** An effect track with a plugin from on board, or none. Returns its id. */
    juce::int64 addEffectTrack (const juce::String& plugin, const juce::String& name);

    void open (juce::int64 insertID);
    void close (juce::int64 insertID);

    /** Call regularly. */
    void update();

    /** Makes room for a dialog of the system. */
    void setDialogOpen (bool isOpen)            { dialogOpen = isOpen; update(); }

    PluginLibrary& getLibrary() noexcept        { return library; }

private:
    struct Window;

    static Insert makeInsert (const PluginLibrary::Entry&, Song&);

    /** Undoes adding a plugin that turns out not to load, and says why. */
    bool takeBackIfBroken (juce::int64 insertID, const juce::String& name);

    Session& session;
    PlaybackEngine& engine;
    PluginLibrary& library;
    bool dialogOpen = false;
    std::map<juce::int64, std::unique_ptr<Window>> windows;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginRack)
};
