#pragma once

#include "ArrangeView.h"
#include "engine/DeviceIO.h"
#include "engine/Exporter.h"

class MainComponent final : public juce::Component,
                            private juce::ChangeListener,
                            private juce::Timer
{
public:
    explicit MainComponent (juce::PropertiesFile&);
    ~MainComponent() override;

    /** A project or an audio file. */
    void openFile (const juce::File&);

    /** Asks about unsaved changes first, then calls the function unless the user cancels. */
    void whenSafeToLeave (std::function<void()>);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void showFileMenu();
    void openProject (const juce::File&);
    void chooseProject();
    void chooseAudio();
    void importFiles (const juce::StringArray&, juce::int64 trackID, double seconds);
    void save (bool askForName, std::function<void()> afterwards = {});
    void chooseExport (ExportSettings);

    void togglePlay();
    void toggleRecord();
    void stopRecording();
    void seekToStart();

    void showDeviceSettings();
    void saveDeviceSettings();
    juce::StringArray getInputNames() const;
    juce::String describeDevice() const;
    void showProblem (const juce::String&);
    juce::File getFolder (const char* key) const;

    juce::PropertiesFile& settings;
    juce::AudioDeviceManager devices;
    PlaybackEngine engine;
    DeviceIO output { engine };
    Session session;

    juce::TextButton fileButton, startButton, playButton, recordButton, undoButton, redoButton,
                     metronomeButton, countInButton, punchButton, snapButton, monitorButton, addTrackButton, deviceButton;
    juce::Slider tempo { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::ComboBox metre;
    juce::Label timeLabel, tempoLabel, volumeLabel, statusLabel;
    ArrangeView arrange { session, engine };
    LevelMeter meter;
    juce::Rectangle<int> meterArea;
    juce::TooltipWindow tooltips { this };

    double recordingRate = 0.0;
    int lastDeviceXRuns = 0, deviceXRuns = 0;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::ThreadWithProgressWindow> exporter;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
