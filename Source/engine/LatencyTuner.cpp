#include "LatencyTuner.h"

#include <cmath>

void LatencyTuner::Watch::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs, int numFrames, const juce::AudioIODeviceCallbackContext&)
{
    for (int channel = 0; channel < numOutputs; ++channel)
        if (outputs[channel] != nullptr)
            juce::FloatVectorOperations::clear (outputs[channel], numFrames);

    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;

    if (last > 0.0 && now - last > longest.load())
        longest = now - last;

    last = now;
    frames += numFrames;
}

LatencyTuner::LatencyTuner (juce::AudioDeviceManager& d)  : devices (d) {}
LatencyTuner::~LatencyTuner()       { cancel(); }

std::vector<LatencyTuner::Mode> LatencyTuner::getModes() const
{
    std::vector<Mode> modes;
    auto* device = devices.getCurrentAudioDevice();

    if (device == nullptr)
        return modes;

    const auto setup = devices.getAudioDeviceSetup();

    for (auto* type : const_cast<juce::AudioDeviceManager&> (devices).getAvailableDeviceTypes())
    {
        const auto name = type->getTypeName();
        const bool isCurrent = name == device->getTypeName();

        // Without a mode of its own, Windows decides: around 10 ms a block. DirectSound goes on top of that.
        if (name == "Windows Audio" || name == "DirectSound")
            continue;

        if (! isCurrent && ((setup.inputDeviceName.isNotEmpty() && ! type->getDeviceNames (true).contains (setup.inputDeviceName))
                             || (setup.outputDeviceName.isNotEmpty() && ! type->getDeviceNames (false).contains (setup.outputDeviceName))))
            continue;

        modes.push_back ({ name, name.contains ("Exclusive"), isCurrent });
    }

    return modes;
}

double LatencyTuner::getLatency() const
{
    auto* device = devices.getCurrentAudioDevice();
    return device != nullptr && device->getCurrentSampleRate() > 0.0 ? (device->getInputLatencyInSamples() + device->getOutputLatencyInSamples()) / device->getCurrentSampleRate() : 0.0;
}

std::unique_ptr<juce::XmlElement> LatencyTuner::getState() const
{
    const auto setup = devices.getAudioDeviceSetup();
    auto xml = std::make_unique<juce::XmlElement> ("DEVICESETUP");
    xml->setAttribute ("deviceType", devices.getCurrentAudioDeviceType());
    xml->setAttribute ("audioOutputDeviceName", setup.outputDeviceName);
    xml->setAttribute ("audioInputDeviceName", setup.inputDeviceName);
    xml->setAttribute ("audioDeviceRate", setup.sampleRate);
    xml->setAttribute ("audioDeviceBufferSize", setup.bufferSize);

    if (! setup.useDefaultInputChannels)
        xml->setAttribute ("audioDeviceInChans", setup.inputChannels.toString (2));

    if (! setup.useDefaultOutputChannels)
        xml->setAttribute ("audioDeviceOutChans", setup.outputChannels.toString (2));

    return xml;
}

juce::String LatencyTuner::open (const juce::String& type, int buffer)
{
    auto xml = *old;

    if (type.isNotEmpty())
    {
        xml.setAttribute ("deviceType", type);
        xml.setAttribute ("audioDeviceBufferSize", buffer);
    }

    // The manager compares only the names, so it has to be closed for another mode.
    devices.closeAudioDevice();
    const auto error = devices.initialise (32, 2, &xml, false);
    auto* device = devices.getCurrentAudioDevice();
    return error.isNotEmpty() ? error : device == nullptr || ! device->isOpen() ? juce::String ("Not open") : juce::String();
}

void LatencyTuner::start (const juce::String& type, double now)
{
    cancel();
    old = getState();
    result = {};
    result.before = getLatency();
    result.type = type;
    devices.addAudioCallback (&watch);

    auto* device = devices.getCurrentAudioDevice();
    const double rate = device != nullptr ? device->getCurrentSampleRate() : 48000.0;

    if (open (type, juce::roundToInt (std::ceil (smallestBuffer * rate))).isEmpty())
        listen (now);
    else
        giveUp (Result::State::failed, now);
}

void LatencyTuner::listen (double now)
{
    step = Step::listening;
    since = now;
    firstFrames = -1;
}

bool LatencyTuner::isSteady (double now) const
{
    auto* device = devices.getCurrentAudioDevice();

    if (device == nullptr || ! device->isPlaying())
        return false;

    const double rate = device->getCurrentSampleRate(), block = device->getCurrentBufferSizeSamples() / rate;
    const double missing = (now - firstTime) - (double) (watch.frames.load() - firstFrames) / rate;
    return devices.getXRunCount() <= firstXRuns && watch.longest.load() < 4.0 * block + 0.01 && missing < 4.0 * block + 0.03;
}

std::optional<LatencyTuner::Result> LatencyTuner::giveUp (Result::State state, double now)
{
    result.state = state;
    step = Step::returning;
    triesLeft = 5;
    nextTry = now;
    return {};
}

std::optional<LatencyTuner::Result> LatencyTuner::update (double now)
{
    if (step == Step::returning && now >= nextTry)
    {
        // A driver may take a moment until it lets go of a device.
        const bool isBack = open ({}, 0).isEmpty();

        if (! isBack && --triesLeft > 0)
        {
            nextTry = now + 0.5;
            return {};
        }

        if (! isBack)
            result.state = Result::State::lost;

        step = Step::idle;
        devices.removeAudioCallback (&watch);
        return result;
    }

    if (step != Step::listening || now < since + settling)
        return {};

    if (firstFrames < 0)
    {
        firstFrames = watch.frames.load();
        firstTime = now;
        firstXRuns = devices.getXRunCount();
        watch.longest = 0.0;
        return {};
    }

    if (now < firstTime + listening)
        return {};

    auto* device = devices.getCurrentAudioDevice();

    if (device == nullptr)
        return giveUp (Result::State::failed, now);

    result.after = getLatency();
    result.buffer = device->getCurrentBufferSizeSamples();

    if (result.after > result.before - 0.0005)
        return giveUp (Result::State::notFaster, now);

    if (isSteady (now))
    {
        result.state = Result::State::faster;
        step = Step::idle;
        devices.removeAudioCallback (&watch);
        return result;
    }

    // The next one that makes a difference
    int next = 0;

    for (const int size : device->getAvailableBufferSizes())
        if (size >= result.buffer * 1.4 && (next == 0 || size < next))
            next = size;

    if (next == 0)
        return giveUp (Result::State::unsteady, now);

    if (open (result.type, next).isNotEmpty())
        return giveUp (Result::State::failed, now);

    listen (now);
    return {};
}

void LatencyTuner::cancel()
{
    if (step == Step::idle)
        return;

    open ({}, 0);
    step = Step::idle;
    devices.removeAudioCallback (&watch);
}
