#pragma once

#include "WaveformView.h"
#include "engine/DeviceOutput.h"

class MainComponent final : public juce::Component,
                            public juce::FileDragAndDropTarget,
                            private juce::Timer
{
public:
    explicit MainComponent (juce::PropertiesFile&);
    ~MainComponent() override;

    void openFile (const juce::File&);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    void timerCallback() override;
    void chooseFile();
    void togglePlay();
    void showDeviceSettings();
    void saveDeviceSettings();
    juce::String describeDevice() const;

    juce::PropertiesFile& settings;
    juce::AudioDeviceManager devices;
    PlaybackEngine engine;
    DeviceOutput output { engine };

    juce::TextButton openButton, playButton, startButton, deviceButton;
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Label fileLabel, timeLabel, volumeLabel, statusLabel;
    WaveformView waveform { engine };
    juce::Rectangle<int> meterArea;
    std::array<float, 2> meterLevels {};
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
