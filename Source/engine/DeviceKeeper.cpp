#include "DeviceKeeper.h"

namespace
{
const char* const inputKey = "audioInputDeviceName";
const char* const outputKey = "audioOutputDeviceName";

juce::String getName (const juce::XmlElement& xml, bool isInput)
{
    return xml.getStringAttribute (isInput ? inputKey : outputKey, xml.getStringAttribute ("audioDeviceName"));
}

/** The manager also writes MIDI inputs into its description, and they come and go on their own. */
bool isSameDevice (const juce::XmlElement& a, const juce::XmlElement& b)
{
    return a.getStringAttribute ("deviceType") == b.getStringAttribute ("deviceType")
        && getName (a, true) == getName (b, true) && getName (a, false) == getName (b, false);
}

/** At another USB port, Windows calls "Mikrofon (iRig)" for example "Mikrofon (2- iRig)". */
juce::String withoutPort (const juce::String& name)
{
    const int bracket = name.indexOfChar ('(');
    const auto rest = name.substring (bracket + 1);
    const auto number = rest.initialSectionContainingOnly ("0123456789");
    return bracket >= 0 && number.isNotEmpty() && rest.substring (number.length()).startsWith ("- ")
             ? name.substring (0, bracket + 1) + rest.substring (number.length() + 2) : name;
}
}

DeviceKeeper::DeviceKeeper (juce::AudioDeviceManager& d)  : devices (d)     { devices.addChangeListener (this); }
DeviceKeeper::~DeviceKeeper()                                               { devices.removeChangeListener (this); }

void DeviceKeeper::open (const juce::XmlElement* saved)
{
    chosen = saved != nullptr ? std::make_unique<juce::XmlElement> (*saved) : nullptr;
    const auto error = devices.initialise (32, 2, saved, saved == nullptr);

    if (error.isEmpty() && devices.getCurrentAudioDevice() != nullptr)
        return;

    juce::Logger::writeToLog ("Audio device: " + error);

    if (chosen != nullptr)
    {
        missing = findMissing();
        triedList = getList();

        // It is there but does not open, maybe because another program has it.
        if (missing.isEmpty())
            missing = getName (*chosen, getName (*chosen, true).isNotEmpty());
    }

    openStandIn();
}

juce::AudioIODeviceType* DeviceKeeper::getChosenType() const
{
    for (auto* type : devices.getAvailableDeviceTypes())
        if (type->getTypeName() == chosen->getStringAttribute ("deviceType"))
            return type;

    return nullptr;
}

juce::String DeviceKeeper::find (bool isInput) const
{
    const auto name = getName (*chosen, isInput);
    auto* type = getChosenType();

    if (type == nullptr || name.isEmpty())
        return {};

    const auto names = type->getDeviceNames (isInput);

    if (names.contains (name))
        return name;

    for (const auto& other : names)
        if (withoutPort (other) == withoutPort (name))
            return other;

    return {};
}

juce::StringArray DeviceKeeper::getList() const
{
    juce::StringArray names;

    if (auto* type = getChosenType())
        for (const bool isInput : { true, false })
            names.addArray (type->getDeviceNames (isInput));

    return names;
}

bool DeviceKeeper::isThere (bool isInput) const     { return getName (*chosen, isInput).isEmpty() || find (isInput).isNotEmpty(); }

juce::String DeviceKeeper::findMissing() const
{
    return ! isThere (true) ? getName (*chosen, true) : ! isThere (false) ? getName (*chosen, false) : juce::String();
}

bool DeviceKeeper::isOpen() const
{
    auto* device = devices.getCurrentAudioDevice();
    const auto setup = devices.getAudioDeviceSetup();
    return device != nullptr && device->isOpen() && device->getTypeName() == chosen->getStringAttribute ("deviceType")
        && setup.inputDeviceName == getName (*chosen, true) && setup.outputDeviceName == getName (*chosen, false)
        && find (true) == setup.inputDeviceName && find (false) == setup.outputDeviceName; // under another name it was plugged in anew
}

const juce::XmlElement* DeviceKeeper::getChosen()
{
    takeChoice();
    return chosen.get();
}

void DeviceKeeper::takeChoice()
{
    const auto now = devices.createStateXml();

    if (now == nullptr)
        return;

    if (standIn != nullptr)
    {
        // Still the stand-in, or the manager has not been told of it. Anything else was picked by hand.
        if (isSameDevice (*now, *standIn) || (chosen != nullptr && isSameDevice (*now, *chosen) && ! isOpen()))
            return;

        standIn.reset();
        missing.clear();
        triesLeft = 0;
    }

    chosen = std::make_unique<juce::XmlElement> (*now);
}

void DeviceKeeper::openStandIn()
{
    devices.closeAudioDevice();
    devices.initialise (0, 2, nullptr, true);

    if (devices.getCurrentAudioDevice() != nullptr)
    {
        // Again with inputs allowed, so that one can be chosen later.
        juce::XmlElement setup ("DEVICESETUP");
        setup.setAttribute ("deviceType", devices.getCurrentAudioDeviceType());
        setup.setAttribute (outputKey, devices.getAudioDeviceSetup().outputDeviceName);
        devices.initialise (32, 2, &setup, false);
    }

    if (chosen != nullptr)
    {
        standIn = devices.createStateXml();

        if (standIn == nullptr)
            standIn = std::make_unique<juce::XmlElement> ("DEVICESETUP");
    }
}

bool DeviceKeeper::openChosen()
{
    auto setup = *chosen;

    for (const bool isInput : { true, false })
        if (const auto name = find (isInput); name.isNotEmpty())
            setup.setAttribute (isInput ? inputKey : outputKey, name);

    setup.removeAttribute ("audioDeviceName");
    devices.closeAudioDevice(); // the manager only compares names, so it might keep one that is dead

    if (devices.initialise (32, 2, &setup, false).isNotEmpty() || devices.getCurrentAudioDevice() == nullptr)
        return false;

    chosen = std::make_unique<juce::XmlElement> (setup);
    standIn.reset();
    return true;
}

void DeviceKeeper::update (double now, bool isRecording)
{
    if (std::exchange (changed, false))
    {
        takeChoice();

        if (chosen == nullptr || (getName (*chosen, true).isEmpty() && getName (*chosen, false).isEmpty()))
            return;

        const auto gone = findMissing();

        if (gone.isNotEmpty())
        {
            triesLeft = 0;
            triedList = getList();

            if (standIn == nullptr)
            {
                missing = gone;
                openStandIn();

                if (onLost != nullptr)
                    onLost (missing);
            }
        }
        else if (standIn != nullptr || ! isOpen())
        {
            // A device that has just been plugged in needs a moment. One that refuses gets another chance with the next change of the list.
            if (triesLeft == 0 && (standIn == nullptr || getList() != triedList))
            {
                nextTry = now + settling;
                triesLeft = numTries;
                triedList = getList();
            }
        }
    }

    if (triesLeft == 0 || now < nextTry || isRecording)
        return;

    if (openChosen())
    {
        triesLeft = 0;
        const auto name = std::exchange (missing, {});

        if (onBack != nullptr)
            onBack (name.isNotEmpty() ? name : getName (*chosen, getName (*chosen, true).isNotEmpty()));

        return;
    }

    nextTry = now + betweenTries;
    --triesLeft;

    // Sound in the meantime
    if (missing.isEmpty())
        missing = getName (*chosen, getName (*chosen, true).isNotEmpty());

    openStandIn();
}
