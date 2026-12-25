#include "ControlSurface.h"

#include <algorithm>
#include <cmath>

namespace
{
juce::String utf8 (const char* text)       { return juce::String::fromUTF8 (text); }

const juce::NormalisableRange<float>& getLevelRange()
{
    static const auto range = []
    {
        juce::NormalisableRange<float> r (Song::silentDb, 6.0f);
        r.setSkewForCentre (-12.0f); // like the faders on screen
        return r;
    }();
    return range;
}

/** What a knob can turn on an instrument. */
struct InstrumentValue
{
    juce::String key, name;
    Instrument::Type type;
    juce::NormalisableRange<float> range;
    std::function<float& (Instrument&)> get;
};

const std::vector<InstrumentValue>& getInstrumentValues()
{
    static const auto values = []
    {
        std::vector<InstrumentValue> result;
        const auto add = [&] (const juce::String& key, const juce::String& name, Instrument::Type type, float low, float high, float middle, float step, std::function<float& (Instrument&)> get)
        {
            juce::NormalisableRange<float> range (low, high, step);

            if (middle > low && middle < high)
                range.setSkewForCentre (middle);

            result.push_back ({ key, name, type, range, std::move (get) });
        };

        for (const auto& p : SynthPatch::getParameters())
            add (p.key, "Synth: " + utf8 (p.label), Instrument::Type::synth, p.low, p.high, p.middle, p.step, [member = p.value] (Instrument& i) -> float& { return i.synth.*member; });

        const auto sampler = [&] (const char* key, const char* name, float low, float high, float middle, float SamplerSettings::* member)
        {
            add ("sampler-" + juce::String (key), "Sampler: " + utf8 (name), Instrument::Type::sampler, low, high, middle, 0.0f, [member] (Instrument& i) -> float& { return i.sampler.*member; });
        };
        sampler ("volume", "Lautstärke", -60.0f, 12.0f, -6.0f, &SamplerSettings::volume);
        sampler ("tune", "Tonhöhe", -24.0f, 24.0f, 0.0f, &SamplerSettings::tune);
        sampler ("attack", "Einblenden", 0.001f, 5.0f, 0.2f, &SamplerSettings::attack);
        sampler ("release", "Ausklang", 0.005f, 5.0f, 0.3f, &SamplerSettings::release);
        sampler ("glide", "Glide", 0.0f, 1.0f, 0.15f, &SamplerSettings::glide);
        return result;
    }();
    return values;
}

const InstrumentValue* findInstrumentValue (const juce::String& target)
{
    const auto key = target.fromFirstOccurrenceOf ("/", false, false);
    const auto& values = getInstrumentValues();
    const auto it = std::find_if (values.begin(), values.end(), [&] (const auto& v) { return v.key == key; });
    return it != values.end() ? &*it : nullptr;
}

/** What comes behind the channel: volume, pan, send/1 ... */
juce::String getPart (const juce::String& target)
{
    const auto rest = target.fromFirstOccurrenceOf ("/", false, false);
    return target.startsWith ("channel/") ? rest.fromFirstOccurrenceOf ("/", false, false) : rest;
}

int getSendIndex (const juce::String& part)
{
    return part.startsWith ("send/") ? part.substring (5).getIntValue() - 1 : -1;
}
}

ControlSurface::ControlSurface (Session& s, PlaybackEngine& e)  : session (s), engine (e) {}
ControlSurface::~ControlSurface()   { cancelPendingUpdate(); }

bool ControlSurface::take (const juce::MidiMessage& message)
{
    bool hasNews = false;
    const bool taken = input.take (message, hasNews);

    if (hasNews)
        triggerAsyncUpdate();

    return taken;
}

//==============================================================================
void ControlSurface::refreshSources()
{
    std::vector<ControlSource> sources;

    for (const auto& link : getLinks())
        sources.push_back (link.source);

    input.setLinkedSources (std::move (sources));
    seenChange = session.getChangeCount();
}

void ControlSurface::setLinks (std::vector<ControlLink> next)
{
    links = std::move (next);
    refreshSources();
}

std::vector<ControlLink> ControlSurface::getLinks() const
{
    auto all = links;
    session.getSong().forEachChannel ([&] (const Track& track)
    {
        for (const auto& insert : track.inserts)
            for (const auto& control : insert.controls)
                all.push_back ({ control.source, control.mode, makePluginTarget (insert.id, control.key) });
    });
    return all;
}

juce::String ControlSurface::makePluginTarget (juce::int64 insertID, const juce::String& key)
{
    return "plugin/" + juce::String (insertID) + "/" + key;
}

std::pair<juce::int64, juce::String> ControlSurface::splitPluginTarget (const juce::String& target)
{
    if (! target.startsWith ("plugin/"))
        return {};

    const auto rest = target.substring (7);
    return { rest.upToFirstOccurrenceOf ("/", false, false).getLargeIntValue(), rest.fromFirstOccurrenceOf ("/", false, false) };
}

void ControlSurface::link (const ControlLink& next)
{
    const auto [insertID, key] = splitPluginTarget (next.target);
    const auto isOld = [&] (const auto& l) { return l.source == next.source || l.target == next.target; };
    std::erase_if (links, isOld);

    if (insertID == 0)
        links.push_back (next);

    const auto all = getLinks();

    // No undo step for nothing
    if (insertID != 0 || std::any_of (all.begin(), all.end(), [&] (const auto& l) { return l.target != next.target && l.source == next.source; }))
        session.edit ([&, id = insertID, parameter = key] (Song& song)
        {
            song.forEachChannel ([&] (Track& track)
            {
                for (auto& insert : track.inserts)
                {
                    std::erase_if (insert.controls, [&] (const auto& c) { return c.source == next.source || (insert.id == id && c.key == parameter); });

                    if (insert.id == id)
                        insert.controls.push_back ({ parameter, next.source, next.mode });
                }
            });
        });

    lastValues.erase (next.source.toString());
    refreshSources();

    if (onLinksChanged)
        onLinksChanged();
}

void ControlSurface::unlink (const juce::String& target)
{
    if (const auto split = splitPluginTarget (target); split.first != 0)
        session.edit ([&] (Song& song)
        {
            song.forEachChannel ([&] (Track& track)
            {
                if (auto* insert = track.findInsert (split.first))
                    std::erase_if (insert->controls, [&] (const auto& c) { return c.key == split.second; });
            });
        });
    else
        std::erase_if (links, [&] (const auto& l) { return l.target == target; });

    refreshSources();

    if (onLinksChanged)
        onLinksChanged();
}

void ControlSurface::unlinkAll()
{
    const bool hasPlugins = getLinks().size() > links.size();
    links.clear();

    if (hasPlugins)
        session.edit ([] (Song& song)
        {
            song.forEachChannel ([] (Track& track)
            {
                for (auto& insert : track.inserts)
                    insert.controls.clear();
            });
        });

    refreshSources();

    if (onLinksChanged)
        onLinksChanged();
}

void ControlSurface::setMode (const juce::String& target, ControlMode mode)
{
    for (auto knob : getLinks())
        if (knob.target == target)
        {
            knob.mode = mode;
            link (knob);
            return;
        }
}

//==============================================================================
void ControlSurface::setWatching (bool shouldWatch)     { input.setWatching (shouldWatch); }

void ControlSurface::setLearning (bool shouldLearn)
{
    // Whoever holds a key now lets go of it unheard.
    if (shouldLearn && ! learning)
        engine.handleMidi (juce::MidiMessage::allNotesOff (1));

    learning = shouldLearn;
    waiting.clear();
    input.setLearning (shouldLearn);
}

void ControlSurface::waitFor (const juce::String& target)
{
    if (waiting == target)
        return;

    waiting = target;
    learner.start (isButton (target));
}

void ControlSurface::update()
{
    if (seenChange != session.getChangeCount())
        refreshSources();

    handleMoves();

    // One movement is one step back, however many knobs take part.
    if (turning && juce::Time::getMillisecondCounter() - lastTurn > 800)
    {
        turning = false;
        session.finishGesture();
    }

    if (learning && waiting.isNotEmpty())
        if (auto found = learner.find (juce::Time::getMillisecondCounterHiRes() * 0.001))
        {
            found->target = std::exchange (waiting, {});
            link (*found);
        }
}

void ControlSurface::handleMoves()
{
    const auto moves = input.read();

    if (moves.empty())
        return;

    const auto all = getLinks();

    for (size_t i = 0; i < moves.size(); ++i)
    {
        const auto& move = moves[i];

        if (onHeard)
            onHeard (move);

        if (learning)
        {
            if (waiting.isNotEmpty())
                learner.add (move, juce::Time::getMillisecondCounterHiRes() * 0.001);

            continue;
        }

        if (move.transport != ControlTransport::none)
        {
            if (onTransport)
                onTransport (move.transport);

            continue;
        }

        const auto found = std::find_if (all.begin(), all.end(), [&] (const auto& l) { return l.source == move.source; });

        if (found == all.end())
            continue;

        if (isButton (found->target))
        {
            const int last = std::exchange (lastValues[move.source.toString()], move.value);

            // Down counts, up does not. Some buttons never say that they were let go.
            if (move.source.type == ControlSource::Type::note ? move.value > 0 : move.value >= 64 && (last < 64 || move.value == move.source.getRange()))
                press (found->target);

            continue;
        }

        // Only where a fader is by now matters, not every step on the way.
        if (found->mode == ControlMode::absolute && i + 1 < moves.size() && moves[i + 1].source == move.source)
        {
            lastValues.emplace (move.source.toString(), move.value);
            continue;
        }

        turn (*found, move.value);
    }
}

void ControlSurface::turn (const ControlLink& knob, int value)
{
    const auto now = getValue (knob.target);

    if (! now)
        return;

    float next = (float) value / (float) knob.source.getRange();

    if (knob.mode != ControlMode::absolute)
    {
        next = juce::jlimit (0.0f, 1.0f, *now + (float) getControlSteps (knob.mode, value) / 128.0f);
    }
    else
    {
        const auto [before, isFirst] = lastValues.emplace (knob.source.toString(), value);
        const float last = (float) std::exchange (before->second, value) / (float) knob.source.getRange();
        constexpr float tolerance = 0.02f;
        const bool isThere = std::abs (next - *now) <= tolerance;
        const bool cameFromThere = ! isFirst && (std::abs (last - *now) <= tolerance || (last < *now) != (next < *now));

        // Until it has come past the value on screen, it would jump.
        if (pickup && ! isThere && ! cameFromThere)
        {
            if (onMessage)
                onMessage (describe (knob.target) + utf8 (next < *now ? ": Regler weiter aufdrehen" : ": Regler weiter zurückdrehen"));

            return;
        }
    }

    setValue (knob.target, next);
}

//==============================================================================
bool ControlSurface::isButton (const juce::String& target)
{
    if (target.startsWith ("channel/") || target.startsWith ("master/"))
    {
        const auto part = getPart (target);
        return part != "volume" && part != "pan" && getSendIndex (part) < 0;
    }

    return ! target.startsWith ("instrument/") && ! target.startsWith ("plugin/");
}

const Track* ControlSurface::findChannel (const juce::String& target) const
{
    const auto& song = session.getSong();

    if (target.startsWith ("master/"))
        return &song.master;

    if (target.startsWith ("instrument/"))
        return song.findTrack (getInstrumentTrack ? getInstrumentTrack() : 0);

    if (! target.startsWith ("channel/"))
        return nullptr;

    const int index = target.substring (8).getIntValue() - 1 + bank;
    return juce::isPositiveAndBelow (index, (int) song.tracks.size()) ? &song.tracks[(size_t) index] : nullptr;
}

juce::String ControlSurface::describe (const juce::String& target) const
{
    if (target == "transport/play")     return "Play";
    if (target == "transport/stop")     return "Stopp";
    if (target == "bank/next")          return utf8 ("Nächste 8 Kanäle");
    if (target == "bank/previous")      return utf8 ("Vorherige 8 Kanäle");

    if (const auto split = splitPluginTarget (target); split.first != 0)
    {
        juce::String name = "Plugin";
        session.getSong().forEachChannel ([&] (const Track& track)
        {
            for (const auto& insert : track.inserts)
                if (insert.id == split.first)
                    name = insert.name;
        });

        if (const auto slot = engine.getPlugins().find (split.first); slot != nullptr && slot->getProcessor() != nullptr)
            if (const auto* parameter = slot->findParameter (split.second))
                return name + ": " + parameter->getName (64);

        return name;
    }

    if (target.startsWith ("instrument/"))
    {
        const auto* value = findInstrumentValue (target);
        return value != nullptr ? value->name : juce::String();
    }

    if (! target.startsWith ("channel/") && ! target.startsWith ("master/"))
        return {};

    const auto part = getPart (target);
    const int number = target.substring (8).getIntValue() + bank, send = getSendIndex (part);
    const auto* track = findChannel (target);
    return (target.startsWith ("master/") ? juce::String ("Master") : "Kanal " + juce::String (number) + (track != nullptr ? " (" + track->name + ")" : juce::String())) + ": "
         + (part == "volume" ? utf8 ("Lautstärke") : part == "pan" ? juce::String ("Pan") : part == "mute" ? juce::String ("Stumm") : part == "solo" ? juce::String ("Solo")
            : part == "arm" ? juce::String ("Aufnahmebereit") : part == "select" ? utf8 ("Auswählen") : "Send " + juce::String (send + 1));
}

std::optional<float> ControlSurface::getValue (const juce::String& target) const
{
    if (const auto split = splitPluginTarget (target); split.first != 0)
    {
        bool automated = false;
        session.getSong().forEachChannel ([&] (const Track& track)
        {
            if (const auto* curve = track.findCurve ({ CurveID::Kind::parameter, split.first, split.second }))
                automated = automated || ! curve->isEmpty();
        });

        const auto slot = engine.getPlugins().find (split.first);

        if (automated || slot == nullptr || slot->getProcessor() == nullptr)
            return {};

        const auto* parameter = slot->findParameter (split.second);
        return parameter != nullptr ? std::optional<float> (parameter->getValue()) : std::nullopt;
    }

    const auto* track = findChannel (target);

    if (track == nullptr)
        return {};

    if (target.startsWith ("instrument/"))
    {
        const auto* value = findInstrumentValue (target);

        if (value == nullptr || value->type != track->instrument.type)
            return {};

        auto copy = track->instrument;
        return value->range.convertTo0to1 (juce::jlimit (value->range.start, value->range.end, value->get (copy)));
    }

    // Automation has the last word, as on screen.
    const auto part = getPart (target);

    if (part == "volume")
        return track->volumeCurve.isEmpty() ? std::optional<float> (getLevelRange().convertTo0to1 (juce::jlimit (Song::silentDb, 6.0f, track->volume))) : std::nullopt;

    if (part == "pan")
        return track->panCurve.isEmpty() ? std::optional<float> ((track->pan + 1.0f) * 0.5f) : std::nullopt;

    if (const int send = getSendIndex (part); juce::isPositiveAndBelow (send, (int) track->sends.size()))
        if (const auto& s = track->sends[(size_t) send]; s.automation.isEmpty())
            return getLevelRange().convertTo0to1 (juce::jlimit (Song::silentDb, 6.0f, s.level));

    return {};
}

void ControlSurface::setValue (const juce::String& target, float value)
{
    value = juce::jlimit (0.0f, 1.0f, value);

    if (const auto split = splitPluginTarget (target); split.first != 0)
    {
        if (const auto slot = engine.getPlugins().find (split.first); slot != nullptr && slot->getProcessor() != nullptr)
            if (auto* parameter = slot->findParameter (split.second))
            {
                slot->run ([&] { parameter->setValueNotifyingHost (value); });
                session.markAsChanged();
            }

        return;
    }

    const auto* channel = findChannel (target);

    if (channel == nullptr)
        return;

    const auto part = getPart (target);
    const float level = std::round (getLevelRange().convertFrom0to1 (value) * 10.0f) * 0.1f;

    if (! std::exchange (turning, true))
        session.finishGesture();

    lastTurn = juce::Time::getMillisecondCounter();
    session.edit ([&, id = channel->id] (Song& song)
    {
        auto* track = song.findTrack (id);

        if (track == nullptr)
            return;

        if (target.startsWith ("instrument/"))
        {
            if (const auto* v = findInstrumentValue (target); v != nullptr && v->type == track->instrument.type)
                v->get (track->instrument) = v->range.snapToLegalValue (v->range.convertFrom0to1 (value));
        }
        else if (part == "volume")
            track->volume = level;
        else if (part == "pan")
            track->pan = std::abs (value - 0.5f) < 0.006f ? 0.0f : value * 2.0f - 1.0f; // 64 of 127 is the middle
        else if (const int send = getSendIndex (part); juce::isPositiveAndBelow (send, (int) track->sends.size()))
            track->sends[(size_t) send].level = level;
    }, "controller");
}

void ControlSurface::press (const juce::String& target)
{
    if (target.startsWith ("transport/"))
    {
        if (onTransport)
            onTransport (target.endsWith ("play") ? ControlTransport::play : ControlTransport::stop);
    }
    else if (target.startsWith ("bank/"))
    {
        const int last = juce::jmax (0, ((int) session.getSong().tracks.size() - 1) / 8 * 8);
        bank = juce::jlimit (0, last, bank + (target.endsWith ("next") ? 8 : -8));
        lastValues.clear();

        if (onMessage)
            onMessage (utf8 ("Controller: Kanäle ") + juce::String (bank + 1) + " bis " + juce::String (bank + 8));
    }
    else if (target.startsWith ("action/"))
    {
        if (onAction)
            onAction (target.substring (7));
    }
    else if (const auto* channel = findChannel (target))
    {
        const auto id = channel->id;
        const auto part = getPart (target);

        if (part == "select")
        {
            if (onSelect)
                onSelect (id);

            return;
        }

        if (part == "arm" && (session.isRecording() || channel->isBus()))
            return;

        turning = false;
        session.finishGesture();
        session.edit ([&] (Song& song)
        {
            auto* track = song.findTrack (id);

            if (part == "mute")
                track->mute = ! track->mute;
            else if (part == "solo" && track->role != Track::Role::master)
                track->solo = ! track->solo;
            else if (part == "arm")
                track->armed = ! track->armed;
        });
    }
}
