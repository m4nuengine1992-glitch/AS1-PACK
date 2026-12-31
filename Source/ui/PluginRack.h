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
    std::function<void (const juce::String&)> onBusy;       // before something slow, and empty after it
    std::function<bool (const juce::KeyPress&)> onKey;      // keys a plugin has no use for
    std::function<void()> onKeyState;
    std::function<void (juce::PopupMenu&, juce::int64 trackID)> addPresetsTo;

    /** Adds the short selection to a menu: the main plugins on board and the VST3 files in the folder of the DAW. If wanted, also a submenu with the VST3 files of this computer. */
    void addToMenu (juce::PopupMenu&, bool instruments, std::function<void (const PluginLibrary::Entry&)> chosen);

    /** The search for VST3 files alone, with what could not be loaded. */
    void addSearchToMenu (juce::PopupMenu&);
    void addFailedToMenu (juce::PopupMenu&, bool onlyOwn);

    /** Off at first: the DAW only offers its own plugins. Projects with others still open. */
    void setShowsInstalled (bool shows)         { showsInstalled = shows; }

    /** Puts a plugin at the end of a track and opens it. */
    void add (juce::int64 trackID, const PluginLibrary::Entry&);

    /** A new track that a plugin plays. Hands over its id, if the plugin loads. */
    void addInstrumentTrack (const PluginLibrary::Entry&, std::function<void (juce::int64)> done);

    /** Plays the notes of a track from now on, instead of what did before. */
    void replaceInstrument (juce::int64 trackID, const PluginLibrary::Entry&);

    /** An effect track with a plugin from on board, or none. Returns its id. */
    juce::int64 addEffectTrack (const juce::String& plugin, const juce::String& name);

    void open (juce::int64 insertID);
    void close (juce::int64 insertID);

    /** Call regularly. */
    void update();

    /** Says so if a plugin has crashed. Call regularly. */
    void tellCrashed();

    /** Makes room for a dialog of the system. */
    void setDialogOpen (bool isOpen)            { dialogOpen = isOpen; update(); }

    /** Hosts plugin windows inside the main application window instead of separate OS windows. */
    void setHost (juce::Component* hostComponent, juce::Component* areaComponent = nullptr);
    void clampToHost();

    PluginLibrary& getLibrary() noexcept        { return library; }

private:
    juce::String getTitle (juce::int64 insertID) const;
    struct Window;

    void whenShown (const PluginLibrary::Entry&, std::function<void()> load);
    void addNow (juce::int64 trackID, const PluginLibrary::Entry&);
    juce::int64 addInstrumentTrackNow (const PluginLibrary::Entry&);
    void replaceInstrumentNow (juce::int64 trackID, const PluginLibrary::Entry&);
    static Insert makeInsert (const PluginLibrary::Entry&, Song&);

    /** Undoes adding a plugin that turns out not to load, and says why. */
    bool takeBackIfBroken (juce::int64 insertID, const juce::String& name);

    Session& session;
    PlaybackEngine& engine;
    PluginLibrary& library;
    juce::Component* host = nullptr;
    juce::Component* areaSource = nullptr;
    bool dialogOpen = false, showsInstalled = false;
    std::shared_ptr<int> lifetime = std::make_shared<int> (0);
    std::map<juce::int64, std::unique_ptr<Window>> windows;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginRack)
};
