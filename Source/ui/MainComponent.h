#pragma once

#include "ArrangeView.h"
#include "BackupKeeper.h"
#include "ClipToolbar.h"
#include "ControlPanel.h"
#include "MixStage.h"
#include "Workspace.h"
#include "Browser.h"
#include "InstrumentPanel.h"
#include "MixerView.h"
#include "AudioEditor.h"
#include "ExportPanel.h"
#include "FlowPanel.h"
#include "Shortcuts.h"
#include "engine/DeviceIO.h"
#include "engine/DeviceKeeper.h"
#include "engine/InputCheck.h"
#include "engine/Exporter.h"

class MainComponent final : public juce::Component,
                            public juce::DragAndDropContainer,
                            private juce::ChangeListener,
                            private juce::MidiInputCallback,
                            private juce::Timer
{
public:
    explicit MainComponent (juce::PropertiesFile&);
    ~MainComponent() override;

    /** How big everything is drawn, 1 is the size it was designed in. */
    static float getViewScale (juce::PropertiesFile&);

    /** A project or an audio file. */
    void openFile (const juce::File&);

    /** Asks about unsaved changes first, then calls the function unless the user cancels. */
    void whenSafeToLeave (std::function<void()>);
    void openPluginFolder();

    /** After a crash: asks what to do with the backup. */
    bool offerBackup();     // false: there is none

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void openMidiInputs();
    void setUpControllers();
    void showControllers();
    void tellDevices();

    void showTrackMenu();
    void addInstrumentTrack (const juce::String& name, Instrument, juce::int64 emptyTrack = 0);
    void showBusTrack (juce::int64 trackID);
    void useFile (const juce::File&, juce::int64 trackID, double seconds);
    void useSound (const NamedSound&, juce::int64 trackID);
    void toggleLoop();
    void updateDock();
    void showSpectrum (bool);

    void openFromSong (juce::int64 trackID, juce::int64 clipID);
    void setClassic (bool);         // everything in one window. Every project starts like that
    void startClassic();            // for a project that was just opened or made
    void updateStage();
    void hideDoubles (bool showsMixer);
    void updateNotes();             // which tracks piano roll and pads show

    void setUpWorkspace();
    void showPanel (const juce::String& id, bool);     // to the front if others hide it
    void openInstrument (juce::int64 trackID);          // from its track. In the classic layout the same button closes it
    void openNotes (juce::int64 trackID);               // of a track that is new
    void showOptions();
    void showRecordMenu();
    juce::PopupMenu makeLayoutMenu();
    juce::int64 findPatternOf (juce::int64 trackID) const;     // the selected one or the one at the playhead
    void playOn (juce::int64 trackID);          // the next notes sound on this track
    void placeStage (juce::Rectangle<int>);
    void showInstrumentMenu (juce::Component& target);
    void showSoundMenu (juce::int64 trackID, juce::Component& target);      // another instrument for the notes of a track
    void replaceInstrument (juce::int64 trackID, const juce::String& name, Instrument);
    void loadIntoRoll (juce::int64 trackID, const juce::File&);
    void loadIntoRoll (juce::int64 trackID, const NamedSound&);
    void addInstrumentItems (juce::PopupMenu&, juce::int64 trackID = 0);    // for a new track, or an empty one
    void addAudioTrack();

    /** Letter keys as a small keyboard, if the selected track has an instrument. */
    bool canTypeNotes() const;
    void updateTypedNotes();
    void releaseTypedNotes();

    void launchChooser (int flags, std::function<void (const juce::FileChooser&)>);
    void showFileMenu();
    void tell (const juce::String&);    // for a moment, at the bottom
    void askForName (const juce::String& title, const juce::String& text, const juce::String& proposal, const juce::StringArray& choices,
                     std::function<void (const juce::String& name, int choice)> answered);
    void whenFree (const juce::File& target, std::function<void()> write);
    void askToDelete (const juce::File&, const juce::String& name);
    void keepVersion();
    void openVersion (const Session::Version&, bool asNewProject);
    juce::PopupMenu makeVersionMenu();
    void startNewProject();
    void startFrom (const juce::File& projectTemplate);
    juce::PopupMenu makeTemplateMenu();
    void savePreset (juce::int64 trackID);
    void loadPreset (const juce::File&, juce::int64 trackID);
    void addPresetsTo (juce::PopupMenu&, juce::int64 trackID);  // 0: for a new track
    void openProject (const juce::File&);
    void chooseProject();
    void packProject();
    void unpackProject (const juce::File& package);
    void chooseImport (bool onlyMidi);
    void importMidi (const juce::File&, juce::int64 trackID, double seconds);
    void insertMidi (const MidiFiles::Content&, const LoopInfo&, juce::int64 trackID, double seconds);
    void chooseMidiTarget (juce::int64 clipID);      // 0: the whole song
    void importFiles (const juce::StringArray&, juce::int64 trackID, double seconds);
    void save (bool askForName, std::function<void()> afterwards = {});
    void freezeTracks (const std::set<juce::int64>& trackIDs);
    void showExport();
    void showPocket();
    void showHistory();
    void showLyrics (int bar = -1);                          // -1: opens or closes the window
    void showMissingFiles();
    void chooseMissingFiles();
    void rememberProject (const juce::File&);
    juce::Array<juce::File> getRecentProjects() const;
    void showShortcuts();
    bool perform (Action);
    void chooseExport (const ExportPanel::Choice&);
    void startExport (const ExportPanel::Choice&, const juce::File&);

    void togglePlay();
    void toggleRecord();
    bool hasMicrophone();       // says so if not
    void punchAgain();
    void keepLastInput();
    void showRecordPanel();     // opens or closes it
    void updateLatency (bool force = false);    // the correction for the device that is open
    juce::String getDeviceKey() const;
    void setViewScale (int percent);
    void stopRecording();
    void seekToStart();

    void showDeviceSettings();
    void openAudioDevice();
    void saveDeviceSettings();
    juce::StringArray getInputNames() const;
    juce::String describeDevice() const;
    void updateLoad();                          // about once a second
    void ask (const juce::MessageBoxOptions&, std::function<void (int)> answered);
    void showProblem (const juce::String&);
    juce::File getFolder (const char* key) const;

    juce::PropertiesFile& settings;
    juce::AudioDeviceManager devices;
    DeviceKeeper keeper { devices };
    juce::Component::SafePointer<juce::Component> deviceWindow;     // while a device is being chosen
    bool deviceWasOpened = false;
    bool notesCopied = false;               // and not clips
    PluginLibrary library;
    PlaybackEngine engine;
    DeviceIO output { engine };
    Session session;
    ControlSurface controls { session, engine };
    ControlOverlay controlOverlay { controls };
    juce::StringArray openedInputs;         // identifiers of MIDI devices

    Stage::MenuButton recordButton, undoButton, redoButton;
    juce::TextButton fileButton, startButton, playButton,
                     metronomeButton, countInButton, loopButton, punchButton, typingButton, dockButton, mixerButton, pocketButton, lyricsButton, browserButton, snapButton, monitorButton, addTrackButton;
    Stage::ArrowButton recordMenuButton;            // everything about recording, beside the button that starts it
    juce::Slider tempo { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::ComboBox metre;
    juce::String notice;            // shown for a moment instead of the state of the device
    double noticeEnd = 0.0;
    double nextLoadTime = 0.0;
    juce::String shownLoad;         // how busy the audio thread is, and with what if it gets tight
    juce::Label timeLabel, tempoLabel, volumeLabel, statusLabel, clipLabel;
    ArrangeView arrange { session, engine };
    ClipToolbar clipTools { session, arrange };
    InstrumentPanel instrumentPanel;
    PatternEditor patternEditor { session, engine };
    AudioEditor audioEditor { session, engine };
    FlowPanel flow { session, engine };
    PluginRack rack { session, engine, library };
    juce::Label busyNotice;
    MixerView mixer { session, engine, rack };

    /** Between two areas: dragging it changes their sizes. */
    struct Divider final : public juce::Component
    {
        Divider();
        std::function<void()> onStart, onReset;
        std::function<void (int distance)> onMove;
        void paint (juce::Graphics&) override;
        void mouseEnter (const juce::MouseEvent&) override          { repaint(); }
        void mouseExit (const juce::MouseEvent&) override           { repaint(); }
        void mouseDown (const juce::MouseEvent&) override           { onStart(); }
        void mouseDrag (const juce::MouseEvent& e) override         { onMove (e.getScreenY() - e.getMouseDownScreenY()); }
        void mouseDoubleClick (const juce::MouseEvent&) override    { onReset(); }
    };

    Divider dockDivider;
    juce::int64 notesTrack = 0;                     // that piano roll and instrument show
    int dockHeight = 0, heightBefore = 0;           // of the editor below the song. 0: as it fits

    /** The windows with a button in the bar below. An instrument opens from its track. */
    struct Element
    {
        const char* id;
        const char* name;
        Action action;
        const char* tip;
    };

    static constexpr std::array<Element, 5> elements { {
        { "tracks", "Spuren", Action::tracks, "Spuren und Clips" },
        { "roll", "Piano Roll", Action::editor, "Piano Roll und Step-Sequencer der ausgewählten Spur" },
        { "channels", "Mixer", Action::mixer, "Mixerkanäle, Mix A bis D und Referenztrack" },
        { "slots", "Plugins", Action::plugins, "Plugins, Sends und Ausgang der ausgewählten Spur" },
        { "browser", "Browser", Action::browser, "Samples, MIDI, Kits und Sounds durchsuchen" } } };

    std::array<juce::TextButton, elements.size()> elementButtons;
    juce::TextButton layoutButton, optionsButton;
    bool classic = true;
    std::set<juce::int64> openInstruments;          // tracks that have it beside the piano roll in the classic layout
    SongOverview overview { session, engine };
    MixStage mixStage { session, engine };
    Browser browser;
    Workspace workspace;
    BackupKeeper backups;
    juce::String crashedPlugin;         // took the last session down
    LevelMeter meter;
    juce::Rectangle<int> meterArea;
    std::array<int, 16> typedNotes;     // pitch each letter key is holding, -1: none
    void showFlow (bool);
    void startWithVocals();
    void showTempo();                                        // at the playhead
    bool showsSpectrum = false;
    int typingBase = 48;
    bool typingDrums = false;
    juce::MidiDeviceListConnection midiConnection;
    juce::TooltipWindow tooltips { this };

    juce::Component::SafePointer<juce::DialogWindow> shortcutWindow;
    std::unique_ptr<juce::DialogWindow> pocketWindow, historyWindow, lyricsWindow, controlWindow, recordWindow;
    LatencyCorrections latencies;
    juce::String deviceKey;         // that the correction in use belongs to
    InputCheck recordCheck;         // while recording
    float recordPeak = 0.0f;
    double recordingRate = 0.0;
    int lastDeviceXRuns = 0, deviceXRuns = 0;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::ThreadWithProgressWindow> exporter;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
