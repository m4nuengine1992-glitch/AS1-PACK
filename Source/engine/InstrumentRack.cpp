#include "Song.h"

#include <algorithm>

InstrumentInstance& Song::addInstrumentInstance (const juce::String& name, Instrument instrument,
                                                 const juce::String& presetName, const juce::String& pluginKey)
{
    auto& inst = instrumentRack.emplace_back();
    inst.id = nextID++;
    inst.name = name.isNotEmpty() ? name : (instrument.getSoundName().isNotEmpty() ? instrument.getSoundName() : juce::String ("Instrument"));
    inst.type = InstrumentInstance::typeFromInstrument (instrument, pluginKey);
    inst.presetName = presetName.isNotEmpty() ? presetName : instrument.getSoundName();
    inst.pluginKey = pluginKey;
    inst.instrument = std::move (instrument);
    return inst;
}

InstrumentInstance* Song::findInstrumentInstance (juce::int64 instanceId) noexcept
{
    if (instanceId == 0)
        return nullptr;

    const auto it = std::find_if (instrumentRack.begin(), instrumentRack.end(),
                                  [instanceId] (const auto& inst) { return inst.id == instanceId; });
    return it != instrumentRack.end() ? &*it : nullptr;
}

const InstrumentInstance* Song::findInstrumentInstance (juce::int64 instanceId) const noexcept
{
    return const_cast<Song*> (this)->findInstrumentInstance (instanceId);
}

juce::int64 Song::duplicateInstrumentInstance (juce::int64 instanceId)
{
    const auto* source = findInstrumentInstance (instanceId);
    if (source == nullptr)
        return 0;

    auto copy = *source;
    copy.id = nextID++;
    copy.name = source->name + " Kopie";
    instrumentRack.push_back (std::move (copy));
    return instrumentRack.back().id;
}

void Song::removeInstrumentInstance (juce::int64 instanceId)
{
    if (findInstrumentInstance (instanceId) == nullptr)
        return;

    for (auto& track : tracks)
    {
        if (track.instrumentInstanceId != instanceId)
            continue;

        unassignInstrumentFromTrack (track.id);
    }

    std::erase_if (instrumentRack, [instanceId] (const auto& inst) { return inst.id == instanceId; });
}

void Song::unassignInstrumentFromTrack (juce::int64 trackID)
{
    auto* track = findTrack (trackID);
    if (track == nullptr || ! track->isInstrument())
        return;

    if (track->playsPlugin() && ! track->inserts.empty())
        track->inserts.erase (track->inserts.begin());

    track->instrument = {};
    track->instrument.type = Instrument::Type::empty;
    track->instrumentInstanceId = 0;
}

bool Song::assignInstrumentToTrack (juce::int64 trackID, juce::int64 instanceId)
{
    auto* track = findTrack (trackID);
    const auto* instance = findInstrumentInstance (instanceId);

    if (track == nullptr || instance == nullptr || track->role != Track::Role::track)
        return false;

    // Audio tracks with audio clips/takes must never be silently converted into MIDI/instrument tracks.
    if (track->isAudioTrack() && (! track->clips.empty() || ! track->takes.empty()))
        return false;

    if (track->isAudioTrack())
    {
        track->kind = instance->isDrumInstrument() ? Track::Kind::drum : Track::Kind::instrument;
        track->instrument.type = Instrument::Type::empty;
    }

    // Preserve MIDI track identity if explicitly created as MIDI track; otherwise align drum/instrument kind.
    if (track->kind != Track::Kind::midi)
        track->kind = instance->isDrumInstrument() ? Track::Kind::drum : Track::Kind::instrument;

    Insert pluginInsert;
    const Insert* pluginPtr = nullptr;

    if (instance->type == InstrumentInstance::Type::plugin || instance->instrument.type == Instrument::Type::plugin)
    {
        pluginInsert.id = nextID++;
        pluginInsert.plugin = instance->pluginKey;
        pluginInsert.name = instance->name;
        pluginInsert.state = instance->parameterState;
        pluginPtr = &pluginInsert;
    }

    // Replace sound generator while keeping 100% of noteClips, variants, and wheel automation intact.
    replaceInstrument (trackID, instance->instrument, instance->name, pluginPtr);

    if (auto* updated = findTrack (trackID))
    {
        updated->instrumentInstanceId = instanceId;
        if (instance->audioOutput != 0 && findTrack (instance->audioOutput) != nullptr)
            updated->output = instance->audioOutput;
        if (instance->midiInputChannel > 0)
            updated->midiChannel = instance->midiInputChannel;
    }

    return true;
}

void Song::syncInstanceFromTrack (juce::int64 trackID)
{
    const auto* track = findTrack (trackID);
    if (track == nullptr || track->instrumentInstanceId == 0)
        return;

    auto* instance = findInstrumentInstance (track->instrumentInstanceId);
    if (instance == nullptr)
        return;

    instance->instrument = track->instrument;
    juce::String pluginKey;

    if (track->playsPlugin() && ! track->inserts.empty())
    {
        pluginKey = track->inserts.front().plugin;
        instance->pluginKey = pluginKey;
        instance->parameterState = track->inserts.front().state;
    }

    instance->type = InstrumentInstance::typeFromInstrument (track->instrument, pluginKey);

    const auto soundName = track->playsPlugin() && ! track->inserts.empty()
                               ? track->inserts.front().name
                               : track->instrument.getSoundName();
    if (soundName.isNotEmpty())
        instance->presetName = soundName;

    // Keep other tracks referencing the same InstrumentInstance synchronized.
    for (auto& other : tracks)
    {
        if (other.id == trackID || other.instrumentInstanceId != instance->id)
            continue;

        other.instrument = instance->instrument;

        if (other.playsPlugin() && ! other.inserts.empty() && ! instance->parameterState.isEmpty())
            other.inserts.front().state = instance->parameterState;
    }
}

void Song::syncInstrumentRack()
{
    for (auto& track : tracks)
    {
        if (track.role != Track::Role::track || ! track.isInstrument() || track.isEmptyInstrument())
            continue;

        if (track.instrumentInstanceId != 0 && findInstrumentInstance (track.instrumentInstanceId) != nullptr)
            continue;

        juce::String pluginKey;
        juce::MemoryBlock state;
        juce::String instName = track.name;
        juce::String presetName = track.instrument.getSoundName();

        if (track.playsPlugin() && ! track.inserts.empty())
        {
            pluginKey = track.inserts.front().plugin;
            state = track.inserts.front().state;
            instName = track.inserts.front().name;
            presetName = instName;
        }

        auto& created = addInstrumentInstance (instName, track.instrument, presetName, pluginKey);
        created.audioOutput = track.output;
        created.midiInputChannel = track.midiChannel;
        created.parameterState = state;
        track.instrumentInstanceId = created.id;
    }
}

std::vector<juce::int64> Song::getTracksForInstance (juce::int64 instanceId) const
{
    std::vector<juce::int64> result;
    if (instanceId == 0)
        return result;

    for (const auto& track : tracks)
        if (track.instrumentInstanceId == instanceId)
            result.push_back (track.id);

    return result;
}

bool Song::applyPresetToInstance (juce::int64 instanceId, const Instrument& preset, const juce::String& presetName)
{
    auto* inst = findInstrumentInstance (instanceId);
    if (inst == nullptr || ! inst->isPresetCompatible (preset))
        return false;

    inst->instrument = preset;
    const auto resolvedName = presetName.isNotEmpty() ? presetName : preset.getSoundName();
    if (resolvedName.isNotEmpty())
        inst->presetName = resolvedName;

    for (auto& track : tracks)
        if (track.instrumentInstanceId == instanceId)
            track.instrument = inst->instrument;

    return true;
}

juce::int64 Song::replaceTrackInstrumentInRack (juce::int64 trackID, const juce::String& name, Instrument instrument,
                                                const juce::String& presetName, const Insert* plugin)
{
    auto* track = findTrack (trackID);
    if (track == nullptr || ! track->isInstrument())
        return 0;

    const auto oldId = track->instrumentInstanceId;
    const auto oldTrackOutput = track->output;
    const auto oldTrackMidiChannel = track->midiChannel;
    const auto newPluginKey = plugin != nullptr ? plugin->plugin : juce::String();
    const auto newType = InstrumentInstance::typeFromInstrument (instrument, newPluginKey);
    const auto newPreset = presetName.isNotEmpty() ? presetName
                         : plugin != nullptr       ? plugin->name
                                                   : instrument.getSoundName();
    const auto newState = plugin != nullptr ? plugin->state : juce::MemoryBlock();

    replaceInstrument (trackID, instrument, name, plugin);

    track = findTrack (trackID);
    if (track == nullptr)
        return 0;

    if (track->kind != Track::Kind::midi)
        track->kind = (instrument.type == Instrument::Type::drums || newPluginKey == "m4nu:drumpad")
                          ? Track::Kind::drum
                          : Track::Kind::instrument;

    const bool canReuse = oldId != 0 && findInstrumentInstance (oldId) != nullptr && getTracksForInstance (oldId).size() == 1;

    if (canReuse)
    {
        auto* inst = findInstrumentInstance (oldId);
        inst->name = name.isNotEmpty() ? name : (newPreset.isNotEmpty() ? newPreset : juce::String ("Instrument"));
        inst->type = newType;
        inst->presetName = newPreset;
        inst->pluginKey = newPluginKey;
        inst->instrument = std::move (instrument);
        inst->parameterState = newState;
        inst->audioOutput = oldTrackOutput;
        inst->midiInputChannel = oldTrackMidiChannel;
        track->instrumentInstanceId = oldId;
        return oldId;
    }

    auto& created = addInstrumentInstance (name, std::move (instrument), newPreset, newPluginKey);
    created.audioOutput = oldTrackOutput;
    created.midiInputChannel = oldTrackMidiChannel;
    created.parameterState = newState;

    if (auto* updated = findTrack (trackID))
        updated->instrumentInstanceId = created.id;

    return created.id;
}

