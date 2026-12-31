#include "Mixer.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <utility>

namespace
{
constexpr int gainRampFrames = 512;

/** A curve with its times in frames. */
struct FrameCurve
{
    FrameCurve() = default;

    FrameCurve (const Curve& curve, double rate)  : frames (curve)
    {
        for (auto& point : frames.points)
            point.time *= rate;
    }

    bool isEmpty() const noexcept                                       { return frames.isEmpty(); }
    float getValue (juce::int64 frame) const noexcept                   { return frames.getValue ((double) frame, 0.0f); }

    Curve frames;
};

float toGain (float dB) noexcept    { return juce::Decibels::decibelsToGain (dB, Song::silentDb); }
}

//==============================================================================
ChannelStrip::ChannelStrip()
{
    midi.ensureSize (16384); // more than any block will ever need
    noteEnds.fill (silent);
}

void ChannelStrip::Ramp::moveTo (float newTarget, int frames) noexcept
{
    const int oldFramesLeft = framesLeft.load(std::memory_order_relaxed);
    if (oldFramesLeft < 0)
    {
        value.store(newTarget, std::memory_order_release);
        target.store(newTarget, std::memory_order_release);
        framesLeft.store(0, std::memory_order_release);
    }
    else
    {
        const float oldTarget = target.load(std::memory_order_relaxed);
        if (! juce::exactlyEqual (newTarget, oldTarget))
        {
            const float oldValue = value.load(std::memory_order_relaxed);
            target.store(newTarget, std::memory_order_release);
            framesLeft.store(frames, std::memory_order_release);
            step.store((newTarget - oldValue) / (float) frames, std::memory_order_release);
        }
    }
}

void ChannelStrip::startNote (int pitch, float velocity, int offset, juce::int64 start, juce::int64 end) noexcept
{
    // Whatever ends by now goes first, and the same key has to come up before it goes down again.
    for (size_t i = 0; i < noteEnds.size(); ++i)
        if (noteEnds[i] <= start || ((int) i == pitch && noteEnds[i] != silent))
        {
            midi.addEvent (juce::MidiMessage::noteOff (1, (int) i), juce::jlimit (0, offset, offset - (int) juce::jmin ((juce::int64) offset, start - noteEnds[i])));
            noteEnds[i] = silent;
        }

    midi.addEvent (juce::MidiMessage::noteOn (1, pitch, juce::jmax (0.01f, velocity)), offset);
    noteEnds[(size_t) pitch] = end;
}

void ChannelStrip::endNotes (int offset, int numFrames, juce::int64 position) noexcept
{
    for (size_t pitch = 0; pitch < noteEnds.size(); ++pitch)
        if (noteEnds[pitch] < position + numFrames)
        {
            midi.addEvent (juce::MidiMessage::noteOff (1, (int) pitch), offset + (int) juce::jmax ((juce::int64) 0, noteEnds[pitch] - position));
            noteEnds[pitch] = silent;
        }
}

void ChannelStrip::releaseNotes() noexcept
{
    for (size_t pitch = 0; pitch < noteEnds.size(); ++pitch)
        if (std::exchange (noteEnds[pitch], silent) != silent)
            midi.addEvent (juce::MidiMessage::noteOff (1, (int) pitch), 0);

    for (int wheel = 0; wheel < numWheels; ++wheel)
        if (std::exchange (movedBySong[(size_t) wheel], false))
            setWheel (wheel, 0.0f, 0, false);
}

void ChannelStrip::setWheel (int wheel, float value, int offset, bool fromSong) noexcept
{
    // The middle of the bend wheel is 0 here.
    const int position = wheel == bendWheel ? juce::jlimit (-8192, 8191, juce::roundToInt (value * (value < 0.0f ? 8192.0f : 8191.0f)))
                                            : juce::jlimit (0, 127, juce::roundToInt (value * 127.0f));
    movedBySong[(size_t) wheel] = fromSong || movedBySong[(size_t) wheel];

    if (std::exchange (wheelPositions[(size_t) wheel], position) == position)
        return;

    midi.addEvent (wheel == bendWheel         ? juce::MidiMessage::pitchWheel (1, position + 8192)
                 : wheel == modulationWheel   ? juce::MidiMessage::controllerEvent (1, 1, position)
                                              : juce::MidiMessage::channelPressureChange (1, position), offset);
}

//==============================================================================
struct Mixer::Graph
{
    struct Parameter
    {
        juce::AudioProcessorParameter* parameter = nullptr;
        FrameCurve curve;
        float last = -1.0f;
    };

    struct Plugin
    {
        std::shared_ptr<PluginHost::Slot> slot;
        std::shared_ptr<DelayLine> dry;
        int latency = 0;
        std::vector<Parameter> automation;

        // Listening to another track, which may be later than this one or earlier
        std::shared_ptr<ChannelStrip> source;
        std::shared_ptr<DelayLine> hold, sourceLine;
        int holdDelay = 0, sourceDelay = 0;
    };

    struct Route
    {
        std::shared_ptr<ChannelStrip> target;
        std::shared_ptr<SendLevel> level;       // null: the main way, at full level
        FrameCurve automation;
        std::shared_ptr<DelayLine> line;
        int delay = 0;
    };

    struct Node
    {
        juce::int64 id = 0;
        std::shared_ptr<ChannelStrip> strip;
        std::vector<Plugin> plugins;
        std::vector<Route> routes;
        FrameCurve volume, pan;
        std::shared_ptr<DelayLine> own;         // drum tracks: what they play themselves waits for the pads with plugins
        int arrival = 0, departure = 0;         // frames late at the input and after the plugins
        bool tapped = false;                    // somebody needs the sound before the fader
        bool leaving = false;                   // its track is gone, it only fades out
    };

    using LineKey = std::pair<juce::int64, juce::int64>;

    std::vector<Node> nodes;                    // sources before what they feed, the master last
    std::map<LineKey, std::shared_ptr<DelayLine>> lines;
    double rate = 44100.0;
};

Mixer::Mixer() = default;

Mixer::~Mixer()
{
    graph = nullptr;
}

//==============================================================================
Mixer::Strips Mixer::getStrips (const Song& song)
{
    Strips result;

    song.forEachChannel ([&] (const Track& track)
    {
        auto& strip = strips[track.id];

        if (strip == nullptr)
            strip = std::make_shared<ChannelStrip>();

        if (track.role != Track::Role::master)
            result.push_back (strip);

        for (const auto& send : track.sends)
            if (auto& level = sendLevels[{ track.id, send.target }]; level == nullptr)
                level = std::make_shared<SendLevel>();
    });

    return result;
}

std::shared_ptr<ChannelStrip> Mixer::findStrip (juce::int64 trackID) const
{
    const auto it = strips.find (trackID);
    return it != strips.end() ? it->second : nullptr;
}

void Mixer::updateStrips (const Song& song, bool monitoring)
{
    getStrips (song);
    std::erase_if (strips, [&] (const auto& entry) { return song.findTrack (entry.first) == nullptr; });

    song.forEachChannel ([&] (const Track& track)
    {
        auto& strip = *strips[track.id];
        strip.gain.store (toGain (track.volume), std::memory_order_release);
        strip.pan.store (track.pan, std::memory_order_release);
        strip.audible.store (song.isAudible (track), std::memory_order_release);
        strip.direct = track.role == Track::Role::pads || song.isHeardInKit (track);
        strip.inputRight.store (track.armed ? track.inputRight : -1, std::memory_order_release);
        strip.inputLeft.store (track.armed && ! track.isInstrument() && ! track.isBus() ? track.inputLeft : -1, std::memory_order_release);
        strip.monitor.store (monitoring && track.armed, std::memory_order_release);

        for (const auto& send : track.sends)
        {
            auto& level = *sendLevels[{ track.id, send.target }];
            level.gain = toGain (send.level);
            level.preFader = send.preFader;
        }
    });
}

void Mixer::rebuild (const Song& song, const PluginHost& plugins, double rate)
{
    jassert (old == nullptr);
    getStrips (song);
    auto next = std::make_unique<Graph>();
    next->rate = rate;

    const auto getLine = [&] (Graph::LineKey key, int delay) -> std::shared_ptr<DelayLine>
    {
        if (delay <= 0)
            return nullptr;

        auto& line = next->lines[key];

        // The one in use goes on, so what is in it does not get lost.
        if (newest != nullptr && juce::exactlyEqual (newest->rate, rate))
            if (const auto existing = newest->lines.find (key); existing != newest->lines.end() && existing->second->canHold (delay))
                line = existing->second;

        if (line == nullptr)
            line = std::make_shared<DelayLine> (delay);

        return line;
    };

    const auto addNode = [&] (const Track& track)
    {
        auto& node = next->nodes.emplace_back();
        node.id = track.id;
        node.strip = strips[track.id];
        node.volume = FrameCurve (track.volumeCurve, rate);
        node.pan = FrameCurve (track.panCurve, rate);
        for (const auto& insert : track.inserts)
        {
            const auto slot = plugins.find (insert.id);

            if (slot == nullptr || slot->getProcessor() == nullptr)
                continue;

            auto& plugin = node.plugins.emplace_back();
            plugin.slot = slot;
            plugin.latency = slot->getLatency();
            plugin.dry = getLine ({ insert.id, -2 }, plugin.latency);

            for (const auto& automation : insert.automation)
                if (! automation.curve.isEmpty())
                    if (auto* parameter = slot->findParameter (automation.key))
                        plugin.automation.push_back ({ parameter, FrameCurve (automation.curve, rate) });
        }

    };

    // Tracks that are gone fade out instead of clicking away.
    if (newest != nullptr)
        for (auto& node : newest->nodes)
        {
            if (song.findTrack (node.id) != nullptr && strips[node.id] == node.strip)
                continue;

            if (node.leaving)
            {
                node.strip->connected = false;
                continue;
            }

            node.strip->audible = false;
            auto& leaving = next->nodes.emplace_back();
            leaving.id = node.id;
            leaving.strip = node.strip;
            leaving.leaving = true;
            leaving.routes.push_back ({ strips[Song::masterID], nullptr, {}, nullptr, 0 });
        }

    // Whatever feeds a channel comes before it, and so does what its plugins listen to.
    const auto sidechains = song.getSidechains();
    std::set<juce::int64> added;
    const std::function<void (const Track&)> addWithSources = [&] (const Track& track)
    {
        if (! added.insert (track.id).second)
            return;

        for (const auto& other : song.tracks)
            if (other.output == track.id || std::any_of (other.sends.begin(), other.sends.end(), [&] (const auto& s) { return s.target == track.id; })
                 || std::any_of (sidechains.begin(), sidechains.end(), [&] (const auto& s) { return s.source == other.id && s.target == track.id; }))
                addWithSources (other);

        addNode (track);
    };

    for (const auto role : { Track::Role::track, Track::Role::group, Track::Role::effect })
        for (const auto& track : song.tracks)
            if (track.role == role)
                addWithSources (track);

    addNode (song.master);

    // Every bus waits for the latest of its sources.
    std::map<juce::int64, int> arrivals, departures;

    for (auto& node : next->nodes)
    {
        if (node.leaving)
            continue;

        node.arrival = arrivals[node.id];
        node.departure = node.arrival;
        node.tapped = node.id == tapped || std::any_of (sidechains.begin(), sidechains.end(), [&] (const auto& s) { return s.source == node.id; }) || ! song.findTrack (node.id)->sends.empty();

        for (auto& plugin : node.plugins)
        {
            const auto listening = std::find_if (sidechains.begin(), sidechains.end(), [&] (const auto& s) { return s.insert == plugin.slot->getID(); });

            if (listening != sidechains.end() && plugin.slot->acceptsSidechain())
            {
                // Both have to be equally late here.
                const int source = departures[listening->source];
                plugin.source = strips[listening->source];
                plugin.holdDelay = juce::jmax (0, source - node.departure);
                node.departure += plugin.holdDelay;
                plugin.sourceDelay = node.departure - source;
                plugin.hold = getLine ({ plugin.slot->getID(), -3 }, plugin.holdDelay);
                plugin.sourceLine = getLine ({ plugin.slot->getID(), -4 }, plugin.sourceDelay);
            }

            node.departure += plugin.latency;
        }

        departures[node.id] = node.departure;

        const auto feed = [&] (juce::int64 target) { arrivals[target] = juce::jmax (arrivals[target], node.departure); };
        const auto& track = *song.findTrack (node.id);

        const auto* drums = track.role == Track::Role::pads ? song.findTrack (track.output) : nullptr;

        if (track.role == Track::Role::track)
            node.own = getLine ({ node.id, -5 }, node.arrival);

        // A frozen drum track has its pads in the file already. Their sends still want them.
        if (track.role != Track::Role::master && (drums == nullptr || ! drums->isFrozen()))
            feed (track.output != 0 ? track.output : Song::masterID);

        for (const auto& send : track.sends)
            feed (send.target);
    }

    for (auto& node : next->nodes)
    {
        if (node.leaving)
            continue;

        const auto& track = *song.findTrack (node.id);
        const auto addRoute = [&] (juce::int64 target, std::shared_ptr<SendLevel> level, const Curve& curve)
        {
            if (strips.find (target) == strips.end())
                return;

            const int delay = arrivals[target] - node.departure;
            node.routes.push_back ({ strips[target], std::move (level), FrameCurve (curve, rate), getLine ({ node.id, level == nullptr ? target : target + (1LL << 40) }, delay), delay });
        };

        const auto* drums = track.role == Track::Role::pads ? song.findTrack (track.output) : nullptr;

        if (track.role != Track::Role::master && (drums == nullptr || ! drums->isFrozen()))
            addRoute (track.output != 0 ? track.output : Song::masterID, nullptr, {});

        for (const auto& send : track.sends)
            addRoute (send.target, sendLevels[{ track.id, send.target }], send.automation);

        node.strip->connected = true;
    }

    std::erase_if (sendLevels, [&] (const auto& entry)
    {
        const auto* track = song.findTrack (entry.first.first);
        return track == nullptr || std::none_of (track->sends.begin(), track->sends.end(), [&] (const auto& s) { return s.target == entry.first.second; });
    });

    latency = next->nodes.back().departure;
    old = std::move (newest);
    newest = std::move (next);
    graph = newest.get();
}

int Mixer::getDeparture (juce::int64 trackID) const
{
    if (newest != nullptr)
        for (const auto& node : newest->nodes)
            if (node.id == trackID && ! node.leaving)
                return node.departure;

    return 0;
}

void Mixer::releaseOldGraph()
{
    old.reset();
}

//==============================================================================
size_t Mixer::getNumNodes (const Graph& g) noexcept                     { return g.nodes.size(); }
int Mixer::getArrival (const Graph& g, size_t node) noexcept            { return g.nodes[node].arrival; }
int Mixer::getDeparture (const Graph& g, size_t node) noexcept          { return g.nodes[node].departure; }

void Mixer::addInputs (const float* const* inputs, int numInputs, int inputOffset, int numFrames) noexcept
{
    auto* current = graph.load();

    if (current == nullptr)
        return;

    for (auto& node : current->nodes)
    {
        auto& strip = *node.strip;
        const auto channel = [&] (int index) -> const float*
        {
            return index >= 0 && index < numInputs && inputs[index] != nullptr ? inputs[index] + inputOffset : nullptr;
        };

        const float* left = channel (strip.inputLeft.load());
        const float* right = channel (strip.inputRight.load());

        if (left == nullptr)
            continue;

        if (right == nullptr)
            right = left;

        for (const float* in : { left, right })
        {
            const auto range = juce::FloatVectorOperations::findMinAndMax (in, numFrames);
            ChannelStrip::raise (strip.inputPeak, juce::jmax (-range.getStart(), range.getEnd()));
        }

        if (! strip.monitor.load())
        {
            strip.directGain = {};
        }
        else if (monitorsDirectly.load())
        {
            const float gain = strip.audible.load() ? strip.gain.load() : 0.0f, pan = strip.pan.load();
            const float targets[] { gain * juce::jmin (1.0f, 1.0f - pan), gain * juce::jmin (1.0f, 1.0f + pan) };
            const float* const sources[] { left, right };
            hasDirect = true;

            for (size_t side = 0; side < 2; ++side)
            {
                float& value = strip.directGain[side];
                const float step = (targets[side] - value) / (float) numFrames;

                for (int i = 0; i < numFrames; ++i)
                    direct[side][(size_t) i] += sources[side][i] * (value += step);

                value = targets[side];
            }
        }
        else
        {
            strip.directGain = {};
            juce::FloatVectorOperations::add (strip.input[0].data(), left, numFrames);
            juce::FloatVectorOperations::add (strip.input[1].data(), right, numFrames);
        }
    }
}

void Mixer::releaseNotes() noexcept
{
    if (auto* current = graph.load())
        for (auto& node : current->nodes)
            node.strip->releaseNotes();
}

void Mixer::processNode (Graph& g, size_t index, juce::int64 arrivalFrame, juce::int64 departureFrame, SongPlayHead& playHead, int numFrames) noexcept
{
    auto& node = g.nodes[index];
    auto& strip = *node.strip;
    float* const channels[] { strip.input[0].data(), strip.input[1].data() };

    if (! node.plugins.empty())
    {
        playHead.moveTo (arrivalFrame, (double) arrivalFrame / g.rate);
    }

    for (auto& plugin : node.plugins)
    {
        for (auto& automation : plugin.automation)
        {
            if (plugin.slot->hasCrashed())
                break;

            const float value = juce::jlimit (0.0f, 1.0f, automation.curve.getValue (arrivalFrame));

            if (std::abs (value - automation.last) < 1.0e-5f)
                continue;

            automation.last = value;
            automation.parameter->setValue (value);
            automation.parameter->sendValueChangedMessageToListeners (value);
        }

        if (plugin.hold != nullptr)
            plugin.hold->process (channels, channels, numFrames, plugin.holdDelay);

        const float* side[] { nullptr, nullptr };

        if (plugin.source != nullptr)
        {
            float* const scratch[] { output[0].data(), output[1].data() };
            side[0] = plugin.source->tap[0].data();
            side[1] = plugin.source->tap[1].data();

            if (plugin.sourceLine != nullptr)
            {
                plugin.sourceLine->process (side, scratch, numFrames, plugin.sourceDelay);
                side[0] = scratch[0];
                side[1] = scratch[1];
            }
        }

        plugin.slot->process (channels[0], channels[1], numFrames, strip.midi, plugin.dry.get(), plugin.latency, plugin.source != nullptr ? side : nullptr);
    }

    if (node.tapped)
        for (size_t channel = 0; channel < 2; ++channel)
            juce::FloatVectorOperations::copy (strip.tap[channel].data(), channels[channel], numFrames);

    // Automation is worked out for the end of the block, the ramps lead there.
    departureFrame += numFrames;

    // Fader and balance. The centre leaves the material untouched, and no side ever gets louder.
    const float gain = node.volume.isEmpty() ? strip.gain.load (std::memory_order_relaxed) : toGain (node.volume.getValue (departureFrame));
    const float pan = node.pan.isEmpty() ? strip.pan.load (std::memory_order_relaxed) : juce::jlimit (-1.0f, 1.0f, node.pan.getValue (departureFrame));
    const float open = strip.audible.load (std::memory_order_relaxed) ? 1.0f : 0.0f;
    const float targets[] { open * gain * juce::jmin (1.0f, 1.0f - pan), open * gain * juce::jmin (1.0f, 1.0f + pan) };
    const int rampFrames = node.volume.isEmpty() && node.pan.isEmpty() ? gainRampFrames : numFrames;
    strip.shownVolume.store (juce::Decibels::gainToDecibels (gain, Song::silentDb), std::memory_order_relaxed);
    strip.shownPan.store (pan, std::memory_order_relaxed);

    for (size_t channel = 0; channel < 2; ++channel)
    {
        auto& ramp = strip.ramps[channel];
        ramp.moveTo (targets[channel], rampFrames);
        float* samples = channels[channel];

        if (ramp.framesLeft.load(std::memory_order_relaxed) > 0)
        {
            for (int i = 0; i < numFrames; ++i)
                samples[i] *= ramp.next();
        }
        else
        {
            const float v = ramp.value.load(std::memory_order_relaxed);
            if (! juce::exactlyEqual (v, 1.0f))
                juce::FloatVectorOperations::multiply (samples, v, numFrames);
        }

        const auto range = juce::FloatVectorOperations::findMinAndMax (samples, numFrames);
        ChannelStrip::raise (strip.peaks[channel], juce::jmax (-range.getStart(), range.getEnd()));
    }

    for (auto& route : node.routes)
    {
        const float* source[] { channels[0], channels[1] };
        float* const scratch[] { output[0].data(), output[1].data() };

        if (route.level != nullptr)
        {
            auto& level = *route.level;
            const bool isAutomated = ! route.automation.isEmpty(), isBefore = level.preFader.load (std::memory_order_relaxed);
            const float sendGain = isAutomated ? toGain (route.automation.getValue (departureFrame)) : level.gain.load (std::memory_order_relaxed);
            level.before.moveTo (isBefore ? sendGain * open : 0.0f, isAutomated ? numFrames : gainRampFrames);
            level.after.moveTo (isBefore ? 0.0f : sendGain, isAutomated ? numFrames : gainRampFrames);

            for (int i = 0; i < numFrames; ++i)
            {
                const float before = level.before.next(), after = level.after.next();
                scratch[0][i] = strip.tap[0][(size_t) i] * before + channels[0][i] * after;
                scratch[1][i] = strip.tap[1][(size_t) i] * before + channels[1][i] * after;
            }

            source[0] = scratch[0];
            source[1] = scratch[1];
        }

        if (route.line != nullptr)
        {
            route.line->process (source, scratch, numFrames, route.delay);
            source[0] = scratch[0];
            source[1] = scratch[1];
        }

        for (size_t channel = 0; channel < 2; ++channel)
            juce::FloatVectorOperations::add (route.target->input[channel].data(), source[channel], numFrames);
    }

    if (index + 1 == g.nodes.size())
    {
        juce::FloatVectorOperations::copy (output[0].data(), channels[0], numFrames);
        juce::FloatVectorOperations::copy (output[1].data(), channels[1], numFrames);
    }

    juce::FloatVectorOperations::clear (channels[0], ChannelStrip::blockSize);
    juce::FloatVectorOperations::clear (channels[1], ChannelStrip::blockSize);
    strip.midi.clear();
}

void Mixer::delayOwnSound (Graph& g, int numFrames) noexcept
{
    for (auto& node : g.nodes)
        if (node.own != nullptr)
        {
            float* const channels[] { node.strip->input[0].data(), node.strip->input[1].data() };
            node.own->process (channels, channels, numFrames, node.arrival);
        }
}

void Mixer::takeMaster (float* left, float* right, int numFrames) noexcept
{
    juce::FloatVectorOperations::copy (left, output[0].data(), numFrames);
    juce::FloatVectorOperations::copy (right, output[1].data(), numFrames);

    if (std::exchange (hasDirect, false))
    {
        juce::FloatVectorOperations::add (left, direct[0].data(), numFrames);
        juce::FloatVectorOperations::add (right, direct[1].data(), numFrames);
        direct = {};
    }
}
