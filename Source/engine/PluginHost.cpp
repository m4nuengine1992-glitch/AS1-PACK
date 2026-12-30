#include "PluginHost.h"

#include <algorithm>
#include <cmath>

DelayLine::DelayLine (int longestDelay)  : ring (2, juce::nextPowerOfTwo (longestDelay + maxBlock))
{
    ring.clear();
}

void DelayLine::process (const float* const* in, float* const* out, int numFrames, int delay) noexcept
{
    const int mask = ring.getNumSamples() - 1;

    for (int channel = 0; channel < 2; ++channel)
    {
        float* memory = ring.getWritePointer (channel);

        for (int i = 0; i < numFrames; ++i)
        {
            memory[(writeIndex + i) & mask] = in[channel][i];
            out[channel][i] = memory[(writeIndex + i - delay) & mask];
        }
    }

    writeIndex = (writeIndex + numFrames) & mask;
}

//==============================================================================
namespace
{
/** Only plugins of our own: with nothing coming in, nothing new comes out, whatever the song or their settings do.
    Others may play by themselves, and nobody would notice that they want to start. */
bool onlyAnswers (const juce::String& plugin)
{
    static const juce::StringArray keys { "vok4lz", "eq", "as1eq", "smooth", "fet", "compressor", "limiter", "preamp", "irig", "hall", "delay", "demon", "aw-GrindAmp", "aw-Galactic3" };
    return plugin.startsWith ("m4nu:") && keys.contains (plugin.fromFirstOccurrenceOf (":", false, false));
}

/** Below -140 dB */
bool isSilent (const float* samples, int numFrames) noexcept
{
    const auto range = juce::FloatVectorOperations::findMinAndMax (samples, numFrames);
    return range.getStart() > -1.0e-7f && range.getEnd() < 1.0e-7f;
}
}

PluginHost::Slot::Slot (const Insert& insert, std::unique_ptr<juce::AudioProcessor> p, const juce::String& e)
    : id (insert.id), listens (insert.sidechain != 0), mayRest (onlyAnswers (insert.plugin)), error (e), processor (std::move (p))
{
    bypass = insert.bypass;
    wet = insert.bypass ? 0.0f : 1.0f;

    if (processor == nullptr)
        return;

    if (! run ([&] { setUp (insert); }))
        prepared = false;
}

void PluginHost::Slot::setUp (const Insert& insert)
{
    // Stereo in and out if the plugin can, and nothing on extra buses, except for a side chain that is used.
    processor->disableNonMainBuses();
    auto layout = processor->getBusesLayout();

    if (! layout.inputBuses.isEmpty())
        layout.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();

    if (! layout.outputBuses.isEmpty())
        layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();

    processor->setBusesLayout (layout);

    if (listens && layout.inputBuses.size() > 1)
        for (const auto& channels : { juce::AudioChannelSet::stereo(), juce::AudioChannelSet::mono() })
        {
            layout.inputBuses.getReference (1) = channels;

            if (processor->setBusesLayout (layout))
                break;
        }

    if (! insert.state.isEmpty())
    {
        lastState = insert.state;
        processor->setStateInformation (insert.state.getData(), (int) insert.state.getSize());
    }
}

juce::String PluginHost::Slot::getError() const
{
    return hasCrashed() ? juce::String::fromUTF8 ("Das Plugin ist abgestürzt und wurde abgeschaltet. Ein Neustart von AS1 PAC lädt es wieder.") : error;
}

bool PluginHost::Slot::getState (juce::MemoryBlock& state)
{
    juce::MemoryBlock now;

    if (! run ([&] { processor->getStateInformation (now); }))
    {
        if (processor == nullptr || lastState.isEmpty())
            return false;

        state = lastState; // better than nothing
        return true;
    }

    lastState = now;
    state = std::move (now);
    return true;
}

PluginHost::Slot::~Slot()
{
    if (processor == nullptr)
        return;

    processor->removeListener (this);
    processor->setPlayHead (nullptr);

    if (prepared)
        run ([this] { processor->releaseResources(); });

    // Nobody knows what is left of a crashed one, so it stays where it is until the program ends.
    if (! run ([this] { processor.reset(); }))
        processor.release();
}

void PluginHost::Slot::prepare (double rate, bool offline)
{
    run ([&] { prepareUnguarded (rate, offline); });
}

void PluginHost::Slot::prepareUnguarded (double rate, bool offline)
{
    processor->removeListener (this);

    if (prepared)
        processor->releaseResources();

    processor->setNonRealtime (offline);
    processor->setRateAndBufferSizeDetails (rate, blockSize);
    processor->prepareToPlay (rate, blockSize);
    prepared = true;
    work.setSize (juce::jmax (2, processor->getTotalNumInputChannels(), processor->getTotalNumOutputChannels()), blockSize);
    work.clear();
    latency = juce::jlimit (0, 1 << 20, processor->getLatencySamples());
    latencyChanged = false;
    silentFrames = 0;
    resting = false;

    // An export takes no shortcuts. The time is long, so that slow release times are over, too.
    if (const double tail = processor->getTailLengthSeconds(); mayRest && ! offline && tail < 60.0)
        restAfter = (juce::int64) (rate * (10.0 + tail)) + latency;
    else
        restAfter = std::numeric_limits<juce::int64>::max();

    processor->addListener (this);
}

juce::String PluginHost::Slot::getKey (const juce::AudioProcessorParameter& parameter)
{
    if (const auto* hosted = dynamic_cast<const juce::HostedAudioProcessorParameter*> (&parameter))
        return hosted->getParameterID();

    return "#" + juce::String (parameter.getParameterIndex());
}

juce::AudioProcessorParameter* PluginHost::Slot::findParameter (const juce::String& key) const
{
    if (getProcessor() != nullptr)
        for (auto* parameter : processor->getParameters())
            if (getKey (*parameter) == key)
                return parameter;

    return nullptr;
}

bool PluginHost::Slot::canSkip (const float* left, const float* right, const float* const* side, int numFrames) noexcept
{
    if (restAfter == std::numeric_limits<juce::int64>::max())
        return false;

    if (! isSilent (left, numFrames) || ! isSilent (right, numFrames)
         || (side != nullptr && listens && (! isSilent (side[0], numFrames) || ! isSilent (side[1], numFrames))))
    {
        silentFrames = 0;
        resting.store (false, std::memory_order_relaxed);
        return false;
    }

    // What comes out is looked at after the plugin has run, see process().
    if (silentFrames < restAfter)
    {
        silentFrames += numFrames;
        return false;
    }

    resting.store (true, std::memory_order_relaxed);
    return true;
}

void PluginHost::Slot::process (float* left, float* right, int numFrames, juce::MidiBuffer& midi,
                                DelayLine* dry, int dryDelay, const float* const* side) noexcept
{
    jassert (numFrames <= blockSize && processor != nullptr);
    const float* const in[] { left, right };
    float* const dryOut[] { dryCopy[0].data(), dryCopy[1].data() };

    if (dry != nullptr)
    {
        dry->process (in, dryOut, numFrames, dryDelay);
    }
    else
    {
        juce::FloatVectorOperations::copy (dryOut[0], left, numFrames);
        juce::FloatVectorOperations::copy (dryOut[1], right, numFrames);
    }

    if (canSkip (left, right, side, numFrames))
    {
        for (size_t channel = 0; channel < 2; ++channel)
            juce::FloatVectorOperations::clear (channel == 0 ? left : right, numFrames);

        return;
    }

    const int inputs = processor->getMainBusNumInputChannels(), outputs = processor->getMainBusNumOutputChannels();

    for (int channel = 2; channel < work.getNumChannels(); ++channel)
        work.clear (channel, 0, numFrames);

    if (inputs == 1)
    {
        for (int i = 0; i < numFrames; ++i)
            work.setSample (0, i, 0.5f * (left[i] + right[i]));

        work.clear (1, 0, numFrames);
    }
    else
    {
        work.copyFrom (0, 0, left, numFrames);
        work.copyFrom (1, 0, right, numFrames);
    }

    if (side != nullptr && listens)
        if (const auto* bus = processor->getBus (true, 1); bus != nullptr && bus->isEnabled())
        {
            const int first = processor->getChannelIndexInProcessBlockBuffer (true, 1, 0);

            if (bus->getNumberOfChannels() == 1)
            {
                work.copyFrom (first, 0, side[0], numFrames, 0.5f);
                work.addFrom (first, 0, side[1], numFrames, 0.5f);
            }
            else
            {
                work.copyFrom (first, 0, side[0], numFrames);
                work.copyFrom (first + 1, 0, side[1], numFrames);
            }
        }

    bool working = false;

    {
        const juce::ScopedTryLock lock (processor->getCallbackLock());

        if (lock.isLocked() && ! processor->isSuspended())
        {
            juce::AudioBuffer<float> view (work.getArrayOfWritePointers(), work.getNumChannels(), numFrames);
            const auto start = juce::Time::getHighResolutionTicks();
            working = run ([&] { processor->processBlock (view, midi); }) && outputs > 0;
            busyTicks.store (busyTicks.load (std::memory_order_relaxed) + juce::Time::getHighResolutionTicks() - start, std::memory_order_relaxed);
        }
    }

    // One bad number would silence everything after it for good.
    const float* wetSignal[] { work.getReadPointer (0), work.getReadPointer (outputs == 1 ? 0 : 1) };
    float sum = 0.0f;

    for (int i = 0; i < numFrames; ++i)
        sum += wetSignal[0][i] * 0.0f + wetSignal[1][i] * 0.0f;

    if (! juce::exactlyEqual (sum, 0.0f))
        working = false;

    // It still rings.
    if (silentFrames > 0 && (! isSilent (wetSignal[0], numFrames) || ! isSilent (wetSignal[1], numFrames) || ! isSilent (dryOut[0], numFrames) || ! isSilent (dryOut[1], numFrames)))
        silentFrames = 0;

    const float target = working && ! bypass.load (std::memory_order_relaxed) ? 1.0f : 0.0f;
    float* const out[] { left, right };

    if (! working)
        wet = 0.0f; // nothing usable to fade out from

    if (juce::exactlyEqual (wet, target))
    {
        for (size_t channel = 0; channel < 2; ++channel)
            juce::FloatVectorOperations::copy (out[channel], target > 0.0f ? wetSignal[channel] : dryOut[channel], numFrames);

        return;
    }

    const float step = juce::jlimit (-1.0f / 256.0f, 1.0f / 256.0f, target - wet);

    for (int i = 0; i < numFrames; ++i)
    {
        wet = step > 0.0f ? juce::jmin (target, wet + step) : juce::jmax (target, wet + step);

        for (size_t channel = 0; channel < 2; ++channel)
            out[channel][i] = dryOut[channel][i] + wet * (wetSignal[channel][i] - dryOut[channel][i]);
    }
}

void PluginHost::Slot::audioProcessorParameterChanged (juce::AudioProcessor* p, int index, float)
{
    // Automation comes from the audio thread, and plugins also move parameters while loading.
    if (juce::MessageManager::existsAndIsCurrentThread() && p->getActiveEditor() != nullptr
         && juce::isPositiveAndBelow (index, p->getParameters().size()) && p->getParameters()[index]->isAutomatable())
    {
        lastParameter = index;
        touched = true;
    }
}

void PluginHost::Slot::audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int index)
{
    lastParameter = index;
    touched = true;
}

void PluginHost::Slot::audioProcessorChanged (juce::AudioProcessor* p, const ChangeDetails& details)
{
    if (details.latencyChanged)
        latencyChanged = true;

    if (details.programChanged && juce::MessageManager::existsAndIsCurrentThread() && p->getActiveEditor() != nullptr)
        touched = true;
}

//==============================================================================
PluginHost::PluginHost (Factory f)  : factory (std::move (f)) {}

PluginHost::~PluginHost()
{
    if (onRelease)
        for (const auto& [id, slot] : slots)
            onRelease (id);
}

std::shared_ptr<PluginHost::Slot> PluginHost::load (const Insert& insert)
{
    juce::String error = "Unbekanntes Plugin";
    auto copy = insert;

    if (const auto kept = keptStates.find (insert.id); kept != keptStates.end())
        copy.state = kept->second;

    std::unique_ptr<juce::AudioProcessor> processor;

    if (factory && ! PluginGuard::run ([&] { processor = factory (copy, rate, blockSize, error); }))
        error = juce::String::fromUTF8 ("Das Plugin ist beim Laden abgestürzt.");

    auto slot = std::make_shared<Slot> (copy, std::move (processor), error);

    if (slot->processor != nullptr)
        slot->processor->setPlayHead (&playHead);

    slot->prepare (rate, offline);
    return slot;
}

bool PluginHost::update (const Song& song)
{
    std::map<juce::int64, std::shared_ptr<Slot>> next;
    bool changed = false;

    song.forEachChannel ([&] (const Track& track)
    {
        if (track.isFrozen())
            return;

        for (const auto& insert : track.inserts)
        {
            const auto existing = slots.find (insert.id);

            // The second input only opens while a plugin does not run, so it gets loaded anew, with its settings.
            if (existing != slots.end() && existing->second->acceptsSidechain() && existing->second->listens != (insert.sidechain != 0))
            {
                auto& state = keptStates[insert.id];
                existing->second->getState (state);
                next[insert.id] = load (insert);
                changed = true;
            }
            else if (existing != slots.end())
            {
                next[insert.id] = existing->second;
                existing->second->bypass = insert.bypass;
                slots.erase (existing);
            }
            else
            {
                next[insert.id] = load (insert);
                changed = true;
            }
        }
    });

    for (auto& [id, slot] : slots)
    {
        unused.push_back (slot);
        changed = true;
    }

    slots = std::move (next);
    return changed;
}

void PluginHost::releaseUnused()
{
    for (auto& slot : unused)
    {
        if (onRelease)
            onRelease (slot->id);

        if (slot->processor != nullptr)
            slot->getState (keptStates[slot->id]);
    }

    unused.clear();
}

void PluginHost::retryFailed (const Song& song)
{
    song.forEachChannel ([&] (const Track& track)
    {
        if (track.isFrozen())
            return;

        for (const auto& insert : track.inserts)
            if (auto& slot = slots[insert.id]; slot == nullptr || (slot->getProcessor() == nullptr && ! slot->hasCrashed()))
                slot = load (insert);
    });
}

void PluginHost::prepare (double newRate, bool isOffline)
{
    rate = newRate;
    offline = isOffline;

    for (auto& [id, slot] : slots)
        slot->prepare (rate, offline);
}

std::shared_ptr<PluginHost::Slot> PluginHost::find (juce::int64 insertID) const
{
    const auto it = slots.find (insertID);
    return it != slots.end() ? it->second : nullptr;
}

void PluginHost::storeStates (Song& song) const
{
    song.forEachChannel ([this] (Track& track)
    {
        for (auto& insert : track.inserts)
            if (const auto slot = find (insert.id); slot != nullptr)
                slot->getState (insert.state);
    });
}

PluginHost::States PluginHost::getStates (const Song& song) const
{
    auto states = keptStates; // an undo may bring back what is gone at the moment
    song.forEachChannel ([&] (const Track& track)
    {
        for (const auto& insert : track.inserts)
        {
            juce::MemoryBlock state;

            if (const auto slot = find (insert.id); slot != nullptr && slot->getState (state))
                states[insert.id] = std::move (state);
            else
                states.try_emplace (insert.id, insert.state);
        }
    });
    return states;
}

void PluginHost::setStates (const States& states)
{
    for (const auto& [id, state] : states)
    {
        if (state.isEmpty())
            continue;

        if (const auto slot = find (id); slot != nullptr && slot->getProcessor() != nullptr)
        {
            juce::MemoryBlock now;

            if (! slot->getState (now) || now == state)
                continue;

            slot->run ([&] { slot->processor->setStateInformation (state.getData(), (int) state.getSize()); });
            slot->touched = false; // that was nobody turning a knob
        }
        else
        {
            keptStates[id] = state;
        }
    }
}

std::vector<juce::int64> PluginHost::takeCrashed()
{
    std::vector<juce::int64> result;

    for (auto& [id, slot] : slots)
        if (slot->hasCrashed() && ! std::exchange (slot->crashTold, true))
            result.push_back (id);

    return result;
}

std::vector<std::pair<juce::int64, double>> PluginHost::readLoads()
{
    const auto now = juce::Time::getHighResolutionTicks();
    const auto passed = (double) juce::jmax ((juce::int64) 1, now - std::exchange (lastLoadTicks, now));
    std::vector<std::pair<juce::int64, double>> result;

    for (auto& [id, slot] : slots)
    {
        const auto busy = slot->busyTicks.load (std::memory_order_relaxed);
        result.emplace_back (id, (double) (busy - std::exchange (slot->lastBusyTicks, busy)) / passed);
    }

    std::sort (result.begin(), result.end(), [] (const auto& a, const auto& b) { return a.second > b.second; });
    return result;
}

bool PluginHost::updateLatencies()
{
    bool changed = false;

    for (auto& [id, slot] : slots)
    {
        if (slot->getProcessor() == nullptr || ! slot->latencyChanged.exchange (false))
            continue;

        const int latest = juce::jlimit (0, 1 << 20, slot->processor->getLatencySamples());
        changed = std::exchange (slot->latency, latest) != latest || changed;
    }

    return changed;
}

bool PluginHost::wasTouched()
{
    bool any = false;

    for (auto& [id, slot] : slots)
    {
        if (! slot->touched.exchange (false) || slot->getProcessor() == nullptr)
            continue;

        any = true;
        const auto& parameters = slot->processor->getParameters();

        if (const int index = slot->lastParameter.exchange (-1); juce::isPositiveAndBelow (index, parameters.size()))
            lastTouched = { id, Slot::getKey (*parameters[index]) };
    }

    return any;
}
