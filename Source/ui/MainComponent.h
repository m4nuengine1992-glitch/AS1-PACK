#pragma once

#include "ArrangeView.h"
#include "BackupKeeper.h"
#include "ClipToolbar.h"
#include "ControlPanel.h"
#include "MixStage.h"
#include "Browser.h"
#include "InspectorPanel.h"
#include "InstrumentPanel.h"
#include "InstrumentRackPanel.h"
#include "MixerView.h"
#include "AudioEditor.h"
#include "ExportPanel.h"
#include "FlowPanel.h"
#include "Docking.h"
#include "Shortcuts.h"
#include "UpdateCheck.h"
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
    void applyWindowScale();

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
    bool handleAppKey (const juce::KeyPress& key)            { return keyPressed (key); }
    void populatePreviewDemo();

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
    void addEmptyInstrumentTrack (juce::int64 emptyTrack = 0);
    void addMidiTrack();
    void addDrumTrack();
    void openRackForTrack (juce::int64 trackID);
    void showAddRackInstrumentMenu (juce::Component& target);
    void openRackEditor (juce::int64 instanceId);
    void createTrackForInstance (juce::int64 instanceId);
    void usePreset (const NamedSound&, juce::int64 trackID);
    void usePluginInstrument (const PluginLibrary::Entry&, juce::int64 trackID);
    void showBusTrack (juce::int64 trackID);
    void useFile (const juce::File&, juce::int64 trackID, double seconds);
    void useSound (const NamedSound&, juce::int64 trackID);
    void toggleLoop();
    void updateDock();
    void showSpectrum (bool);

    void openClip (juce::int64 trackID, juce::int64 clipID);
    void closeInstruments();        // for a project that was just opened or made
    void openInstrument (juce::int64 trackID);          // from its track, beside the piano roll. The same button closes it
    void openNotes (juce::int64 trackID);               // of a track that is new
    void showRecordMenu();
    void playOn (juce::int64 trackID);          // the next notes sound on this track
    void showInstrumentMenu (juce::Component& target);
    void showTrackInstrumentMenu (juce::int64 trackID, juce::Component& target); // unified Library + Rack + Preset selector
    void showSoundMenu (juce::int64 trackID, juce::Component& target);      // another instrument for the notes of a track
    void replaceInstrument (juce::int64 trackID, const juce::String& name, Instrument);
    void loadIntoRoll (juce::int64 trackID, const juce::File&);
    void loadIntoRoll (juce::int64 trackID, const NamedSound&);
    void loadIntoRoll (juce::int64 trackID, const MidiFiles::Content&, const LoopInfo&);
    bool readMidi (const juce::File&, MidiFiles::Content&, LoopInfo&);
    juce::int64 getRollTrack() const;       // also an empty one that is open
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
    void lookForUpdate();       // shows the button once there is something new
    void showUpdate();
    bool perform (Action);
    void chooseExport (const ExportPanel::Choice&);
    void startExport (const ExportPanel::Choice&, const juce::File&);

    void togglePlay();
    void stopPlayback();
    void toggleRecord();
    void setWorkspace (int);
    void refreshInspector();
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
    juce::TextButton fileButton, startButton, playButton, stopButton,
                     metronomeButton, countInButton, loopButton, punchButton, typingButton, dockButton, mixerButton, pocketButton, lyricsButton, mixerChannelsButton, mixerWidthButton, browserButton, inspectorButton, rackButton, snapButton, monitorButton, addTrackButton, openButton;
    std::array<juce::TextButton, 3> workspaceButtons;
    juce::Label brandName, brandSub, projectLabel, cpuLabel, latencyLabel, rasterLabel, songLabel, saveLabel;
    Stage::ArrowButton recordMenuButton;            // everything about recording, beside the button that starts it
    juce::TextButton updateButton;                  // only there when the website has a newer version
    UpdateCheck updates;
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
    InspectorPanel inspector { session, arrange };
    MixStage mixStage { session, engine };
    Browser browser;
    InstrumentRackPanel instrumentRackPanel { session, engine, rack };

    struct ArrangePane final : public juce::Component
    {
        ArrangePane (ClipToolbar& t, ArrangeView& a, FlowPanel& f) : tools (t), arrange (a), flow (f)
        {
            addAndMakeVisible (tools);
            addAndMakeVisible (arrange);
            addChildComponent (flow);
        }

        void resized() override
        {
            auto area = getLocalBounds();

            if (flow.isVisible())
                flow.setBounds (area.removeFromBottom (76));

            if (tools.isVisible())
                tools.setBounds (area.removeFromTop (ClipToolbar::height));

            arrange.setBounds (area);
        }

        ClipToolbar& tools;
        ArrangeView& arrange;
        FlowPanel& flow;
    };

    struct EditorPane final : public juce::Component
    {
        EditorPane (PatternEditor& p, InstrumentPanel& i, AudioEditor& a) : pattern (p), instrument (i), audio (a)
        {
            addChildComponent (pattern);
            addChildComponent (instrument);
            addChildComponent (audio);
        }

        void resized() override
        {
            auto area = getLocalBounds();

            if (pattern.isVisible())
            {
                if (instrument.isVisible())
                {
                    instrument.setBounds (area.removeFromLeft (juce::jmin (400, area.getWidth() / 2)));
                    area.removeFromLeft (6);
                }

                pattern.setBounds (area);
            }
            else if (audio.isVisible())
                audio.setBounds (area);
        }

        PatternEditor& pattern;
        InstrumentPanel& instrument;
        AudioEditor& audio;
    };

    struct MixerPane final : public juce::Component
    {
        MixerPane (MixerView& m, MixStage& s) : mixer (m), stage (s)
        {
            addAndMakeVisible (mixer);
            addChildComponent (stage);
        }

        void resized() override
        {
            auto area = getLocalBounds();

            if (stage.isVisible())
                stage.setBounds (area.removeFromTop (stage.getIdealHeight()));

            mixer.setBounds (area);
        }

        MixerView& mixer;
        MixStage& stage;
    };

    ArrangePane arrangePane { clipTools, arrange, flow };
    EditorPane editorPane { patternEditor, instrumentPanel, audioEditor };
    MixerPane mixerPane { mixer, mixStage };
    DockHost dockHost;

    /** Between two areas: dragging it changes their sizes. */
    struct Divider final : public juce::Component
    {
        explicit Divider (bool upright = false);
        std::function<void()> onStart, onReset;
        std::function<void (int distance)> onMove;
        void paint (juce::Graphics&) override;
        void mouseEnter (const juce::MouseEvent&) override          { repaint(); }
        void mouseExit (const juce::MouseEvent&) override           { repaint(); }
        void mouseDown (const juce::MouseEvent&) override           { onStart(); }
        void mouseDrag (const juce::MouseEvent& e) override         { onMove (upright ? e.getScreenX() - e.getMouseDownScreenX() : e.getScreenY() - e.getMouseDownScreenY()); }
        void mouseDoubleClick (const juce::MouseEvent&) override    { onReset(); }
        bool upright = false;
    };

    Divider dockDivider, browserDivider { true }, inspectorDivider { true };
    int dockHeight = 0, heightBefore = 0;           // of the editor below the song. 0: as it fits
    int browserWidth = 268, inspectorWidth = 292, widthBefore = 0;
    int workspace = 0;                              // 0 Produktion, 1 Aufnahme, 2 Mix
    bool mixerWanted = true;
    bool applyingScale = false;
    void showOpenMenu();
    void setPanelOpen (DockId, bool);

    juce::int64 openEmpty = 0;                      // the empty track the piano roll is open for
    std::set<juce::int64> openInstruments;          // tracks that have it beside the piano roll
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
