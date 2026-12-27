#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include <functional>

/** Stays with the audio device that was chosen. While it is not there, sound comes from the default output and no other
    microphone opens by itself. As soon as it is plugged in again, it is back. For the message thread. */
class DeviceKeeper final  : private juce::ChangeListener
{
public:
    explicit DeviceKeeper (juce::AudioDeviceManager&);
    ~DeviceKeeper() override;

    /** At the start. saved: from getChosen(), null opens the default device. */
    void open (const juce::XmlElement* saved);

    /** What to open the next time, never a stand-in. Null if nothing was chosen yet. */
    const juce::XmlElement* getChosen();

    /** The name of the chosen device, empty if it is there. */
    const juce::String& getMissing() const noexcept     { return missing; }

    /** Call regularly, but not while something else tries out devices. now: seconds, from any clock.
        A lost device is dealt with at once, but it does not come back in the middle of a recording. */
    void update (double now, bool isRecording);

    /** After the stand-in was opened, or the device again. Both close the MIDI inputs of the manager. */
    std::function<void (const juce::String& name)> onLost, onBack;

    static constexpr double settling = 0.5, betweenTries = 1.0;     // seconds
    static constexpr int numTries = 5;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override     { changed = true; }
    juce::AudioIODeviceType* getChosenType() const;
    juce::String find (bool isInput) const;     // how the chosen one is called now, empty: it is not there
    bool isThere (bool isInput) const;
    bool isOpen() const;
    juce::String findMissing() const;
    juce::StringArray getList() const;          // of the chosen type
    void takeChoice();
    void openStandIn();
    bool openChosen();

    juce::AudioDeviceManager& devices;
    std::unique_ptr<juce::XmlElement> chosen, standIn;      // standIn: as the manager describes it. Null if none is in use
    juce::String missing;
    juce::StringArray triedList;                // the devices there were at the last try
    bool changed = false;
    int triesLeft = 0;
    double nextTry = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeviceKeeper)
};
