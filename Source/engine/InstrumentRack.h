#pragma once

#include "Notes.h"

#include <juce_core/juce_core.h>

/** A managed sound-generator instance in the central Instrument Rack.
    Can be assigned to one or multiple DAW tracks (Instrument, MIDI, or Drum tracks). */
struct InstrumentInstance
{
    enum class Type { sampler, synth, drumMachine, plugin };

    juce::int64 id = 0;
    juce::String name;
    Type type = Type::synth;
    juce::String presetName;
    juce::String pluginKey;             // "m4nu:..." or VST3 PluginDescription XML when type == plugin
    juce::String instrumentId;          // StudioLibrary ID (e.g. "studio:grand-piano"), if loaded from Studio Library
    juce::int64 audioOutput = 0;        // 0: Master, otherwise group track ID
    int midiInputChannel = 0;           // 0: All channels (Omni), 1..16: specific MIDI channel
    Instrument instrument;              // Internal state for sampler / synth / drumMachine
    juce::MemoryBlock parameterState;   // Serialized plugin or custom parameter state

    static Type typeFromInstrument (const Instrument& inst, const juce::String& pluginId = {}) noexcept
    {
        if (inst.type == Instrument::Type::drums || pluginId == "m4nu:drumpad")
            return Type::drumMachine;
        if (inst.type == Instrument::Type::sampler)
            return Type::sampler;
        if (inst.type == Instrument::Type::plugin)
            return Type::plugin;
        return Type::synth;
    }

    static const char* getTypeName (Type t) noexcept
    {
        switch (t)
        {
            case Type::sampler:     return "Sampler";
            case Type::synth:       return "Synthesizer";
            case Type::drumMachine: return "Drum Machine";
            case Type::plugin:      return "Plugin";
        }

        return "Instrument";
    }

    juce::String getTypeName() const noexcept   { return getTypeName (type); }

    bool isDrumInstrument() const noexcept      { return type == Type::drumMachine || pluginKey == "m4nu:drumpad" || instrument.type == Instrument::Type::drums; }

    bool isPresetCompatible (const Instrument& preset) const noexcept
    {
        if (type == Type::plugin)
            return false; // internal synth/sampler/drum presets never overwrite VST3/FINSTA plugins

        return type == typeFromInstrument (preset);
    }

    static const char* getParentInstrumentName (const Instrument& preset) noexcept
    {
        switch (preset.type)
        {
            case Instrument::Type::synth:   return "AS1 Synthesizer";
            case Instrument::Type::sampler: return "AS1 Sampler";
            case Instrument::Type::drums:   return "AS1 Drum Machine";
            case Instrument::Type::plugin:  return "Plugin";
            case Instrument::Type::none:
            case Instrument::Type::empty:   break;
        }

        return "Instrument";
    }

    bool operator== (const InstrumentInstance&) const = default;
};

