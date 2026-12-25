#pragma once

#include "ArrangeView.h"
#include "BackupKeeper.h"
#include "BeatStage.h"
#include "MixStage.h"
#include "VocalStage.h"
#include "Browser.h"
#include "InstrumentPanel.h"
#include "MixerView.h"
#include "SpectrumEditor.h"
#include "ExportPanel.h"
#include "FlowPanel.h"
#include "Shortcuts.h"
#include "engine/DeviceIO.h"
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
    void welcome();         // the start window, unless it was switched off

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void openMidiInputs();

    void showTrackMenu();
    void addInstrumentTrack (const juce::String& name, Instrument);
    void showBusTrack (juce::int64 trackID);
    void useFile (const juce::File&, juce::int64 trackID, double seconds);
    void useSound (const NamedSound&, juce::int64 trackID);
    void toggleLoop();
    void updateDock();
    void showSpectrum (bool);

    /** The steps of the work. Each one has the whole window, with the song on a strip below. */
    enum class Step { song, beat, vocals, mix };

    void goTo (Step);
    juce::int64 findTrackFor (Step) const;
    void openFromSong (juce::int64 trackID, juce::int64 clipID);
    void setClassic (bool);         // everything in one window, as before 0.38
    void updateStage();
    void hideDoubles (bool showsMixer);
    void updateMiddle();            // what is open between the channels of the mix step
    void placeMix (juce::Rectangle<int>);
    juce::int64 findPatternOf (juce::int64 trackID) const;     // the selected one or the one at the playhead
    void playOn (juce::int64 trackID);          // the next notes sound on this track
    void placeStage (juce::Rectangle<int>);
    void showDrumMenu (juce::Component& target);
    void showInstrumentMenu (juce::Component& target);
    void showSoundMenu (juce::int64 trackID, juce::Component& target);      // another instrument for the notes of a track
    void replaceInstrument (juce::int64 trackID, const juce::String& name, Instrument);
    void loadIntoRoll (juce::int64 trackID, const juce::File&);
    void loadIntoRoll (juce::int64 trackID, const NamedSound&);
    juce::PopupMenu makeDrumMenu();
    juce::PopupMenu makeSynthMenu();
    void addInstrumentItems (juce::PopupMenu&);
    void addAudioTrack();
    void retakeFrom (juce::int64 trackID, double seconds);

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
    void chooseMidiTarget (juce::int64 clipID);      // 0: the whole song
    void importFiles (const juce::StringArray&, juce::int64 trackID, double seconds);
    void save (bool askForName, std::function<void()> afterwards = {});
    void freezeTracks (const std::set<juce::int64>& trackIDs);
    void showExport();
    void showPocket();
    void showHistory();
    void showLyrics (int bar = -1);                          // -1: opens or closes the window
    void showStart();
    void showMissingFiles();
    void chooseMissingFiles();
    void startWith (int way);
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
    void showRunUpMenu();
    void setViewScale (int percent);
    void stopRecording();
    void seekToStart();

    void showDeviceSettings();
    void openAudioDevice();
    void saveDeviceSettings();
    juce::StringArray getInputNames() const;
    juce::String describeDevice() const;
    void ask (const juce::MessageBoxOptions&, std::function<void (int)> answered);
    void showProblem (const juce::String&);
    juce::File getFolder (const char* key) const;

    juce::PropertiesFile& settings;
    juce::AudioDeviceManager devices;
    std::unique_ptr<juce::XmlElement> standInDevice; // open because the chosen one is missing
    juce::String missingDevice;
    bool deviceWasOpened = false;
    bool notesCopied = false;               // and not clips
    PluginLibrary library;
    PlaybackEngine engine;
    DeviceIO output { engine };
    Session session;

    Stage::MenuButton againButton, undoButton, redoButton;
    juce::TextButton fileButton, startButton, playButton, recordButton,
                     metronomeButton, countInButton, loopButton, punchButton, typingButton, dockButton, mixerButton, pocketButton, lyricsButton, browserButton, snapButton, monitorButton, addTrackButton, deviceButton;
    juce::Slider tempo { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::ComboBox metre;
    juce::String notice;            // shown for a moment instead of the state of the device
    double noticeEnd = 0.0;
    juce::Label timeLabel, tempoLabel, volumeLabel, statusLabel, clipLabel;
    ArrangeView arrange { session, engine };
    InstrumentPanel instrumentPanel;
    PatternEditor patternEditor { session, engine };
    SpectrumEditor spectrum { session, engine };
    FlowPanel flow { session, engine };
    PluginRack rack { session, engine, library };
    juce::Label busyNotice;
    MixerView mixer { session, engine, rack };

    /** Between two areas: dragging it changes their sizes. */
    struct Divider final : public juce::Component
    {
        explicit Divider (bool isUpright = false);
        std::function<void()> onStart, onReset;
        std::function<void (int distance)> onMove;
        void paint (juce::Graphics&) override;
        void mouseEnter (const juce::MouseEvent&) override          { repaint(); }
        void mouseExit (const juce::MouseEvent&) override           { repaint(); }
        void mouseDown (const juce::MouseEvent&) override           { onStart(); }
        void mouseDrag (const juce::MouseEvent& e) override         { onMove (upright ? e.getScreenX() - e.getMouseDownScreenX() : e.getScreenY() - e.getMouseDownScreenY()); }
        void mouseDoubleClick (const juce::MouseEvent&) override    { onReset(); }
        const bool upright;
    };

    Divider dockDivider, overviewDivider, mixDivider;
    Divider padsDivider { true };                   // between drum pads and piano roll in the mix step
    double padsShare = 0.4;                         // of the free field
    juce::int64 middleTrack = 0, padsTrack = 0;     // that are open there
    int mixHeight = 0;                              // of the channels below the tracks. 0: about half
    int overviewHeight = 0;                         // of the song strip below the steps. 0: as it fits
    int dockHeight = 0, heightBefore = 0;           // of the editor below the song. 0: as it fits

    struct StepButton final : public juce::Button
    {
        StepButton() : Button ({}) {}
        void paintButton (juce::Graphics&, bool isOver, bool isDown) override;
    };

    std::array<StepButton, 4> stepButtons;
    juce::TextButton detailButton;                  // the full editor in the beat step
    Step step = Step::song;
    bool classic = false;
    std::array<juce::int64, 4> lastTracks {};       // that were worked on in each step
    SongOverview overview { session, engine };
    BeatStage beatStage { session, engine };
    VocalStage vocalStage { session, engine };
    MixStage mixStage { session, engine };
    Browser browser;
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
    std::unique_ptr<juce::DialogWindow> pocketWindow, historyWindow, lyricsWindow, startWindow;
    InputCheck recordCheck;         // while recording
    float recordPeak = 0.0f;
    double recordingRate = 0.0;
    int lastDeviceXRuns = 0, deviceXRuns = 0;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::ThreadWithProgressWindow> exporter;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
