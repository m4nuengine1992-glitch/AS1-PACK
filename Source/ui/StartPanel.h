#pragma once

#include "TrackHeader.h"
#include "engine/InputCheck.h"

#include <juce_audio_devices/juce_audio_devices.h>

/** What to begin with, and whether the microphone is ready. */
class StartPanel final : public juce::Component,
                         private juce::ChangeListener
{
public:
    enum class Way { beat, voice, ownBeat, open };

    StartPanel (juce::AudioDeviceManager&, const juce::Array<juce::File>& recent, bool showsAtStart);
    ~StartPanel() override;

    std::function<void (Way)> onWay;
    std::function<void (const juce::File&)> onOpen;
    std::function<void()> onDevice;
    std::function<void (bool)> onShowsAtStart;

    /** Call regularly with the loudest peak of all inputs since the last time. */
    void update (float peak);

    static juce::String describe (InputCheck::State);

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override    { refresh(); }
    void refresh();
    void chooseInput();
    bool hasInput() const;

    juce::AudioDeviceManager& devices;
    std::array<juce::TextButton, 4> ways;
    std::vector<std::unique_ptr<juce::TextButton>> projects;
    juce::ComboBox input;
    juce::TextButton device;
    juce::ToggleButton always;
    juce::Label problem;
    juce::StringArray inputNames;
    LevelMeter meter;
    juce::Rectangle<int> meterArea, verdictArea, left, right;
    InputCheck check;
    InputCheck::State state = InputCheck::State::noInput;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StartPanel)
};
