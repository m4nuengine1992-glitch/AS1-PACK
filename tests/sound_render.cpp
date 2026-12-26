// Not a test: writes every built-in sound as a wave file, to listen to and to measure.
//   daw_sound_render <folder> [sample rate] [plugins]
//   daw_sound_render <folder> [sample rate] midi       the built-in MIDI patterns instead, as files and as they sound
//   daw_sound_render <folder> [sample rate] play <text>    a draft, one file per part. "bpm 82", "part <name> kit|shots|shot|recorded|synth|plugin <number or id>",
//                                                          then a line per note: start and length in beats, pitch, velocity
#include <juce_events/juce_events.h>
#include "engine/FactoryMidi.h"
#include "engine/OneShots.h"
#include "engine/RecordedInstruments.h"
#include "engine/SoundLibrary.h"
#include "engine/SongStream.h"
#include "BuiltInPlugins.h"

#include <cstdio>

static bool write (const juce::File& file, const juce::AudioBuffer<float>& sound, double rate)
{
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
    juce::WavAudioFormat format;
    auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2)
                                                      .withBitsPerSample (32).withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    return writer != nullptr && writer->writeFromAudioSampleBuffer (sound, 0, sound.getNumSamples());
}

static juce::AudioBuffer<float> playNote (const Instrument& instrument, int pitch, double held, double seconds, double rate)
{
    const PlayableInstrument playable (instrument, rate, 140.0);
    juce::AudioBuffer<float> out (2, (int) (seconds * rate));
    out.clear();
    Voice voice;
    voice.start (playable, pitch, 0.8f);
    const int split = juce::jmin (out.getNumSamples(), (int) (held * rate));
    voice.render (out.getWritePointer (0), out.getWritePointer (1), split);
    voice.release();
    voice.render (out.getWritePointer (0, split), out.getWritePointer (1, split), out.getNumSamples() - split);
    return out;
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI init;

    if (argc < 2)
        return 1;

    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
    const double rate = argc > 2 ? juce::String (argv[2]).getDoubleValue() : 44100.0;
    folder.createDirectory();
    bool good = true;
    const auto save = [&] (const juce::String& name, const juce::AudioBuffer<float>& sound)
    {
        good = write (folder.getChildFile (juce::File::createLegalFileName (name) + ".wav"), sound, rate) && good;
    };

    if (argc > 3 && juce::String (argv[3]) == "midi")
    {
        for (const auto& midi : FactoryMidi::getAll())
        {
            Song song;
            song.setTempo (midi.info.bpm);
            MidiFiles::insert (song, midi.content, 0.0, 0);
            good = MidiFiles::writeSong (folder.getChildFile (midi.name + ".mid"), song).wasOk() && good;

            if (midi.info.category == LoopInfo::Category::sets)
                save (midi.name, *SoundLibrary::makePreview (midi.content, rate, 120.0));
        }

        std::printf (good ? "fertig\n" : "Schreiben fehlgeschlagen\n");
        return good ? 0 : 1;
    }

    if (argc > 4 && juce::String (argv[3]) == "play")
    {
        struct Draft { juce::String name, kind, sound; std::vector<Note> notes; double length = 0.0; };
        std::vector<Draft> drafts;
        double bpm = 120.0;

        for (const auto& line : juce::StringArray::fromLines (juce::File::getCurrentWorkingDirectory().getChildFile (argv[4]).loadFileAsString()))
        {
            const auto words = juce::StringArray::fromTokens (line, " ", "");

            if (words[0] == "bpm")
                bpm = words[1].getDoubleValue();
            else if (words[0] == "part")
                drafts.push_back ({ words[1], words[2], words[3], {}, 0.0 });
            else if (words.size() == 4 && ! drafts.empty())
            {
                Note note;
                note.start = words[0].getDoubleValue();
                note.length = words[1].getDoubleValue();
                note.pitch = words[2].getIntValue();
                note.velocity = words[3].getFloatValue();
                drafts.back().notes.push_back (note);
                drafts.back().length = juce::jmax (drafts.back().length, note.start + note.length);
            }
        }

        for (const auto& draft : drafts)
        {
            if (draft.kind != "plugin")
            {
                MidiFiles::Content content;
                content.bpm = bpm;
                auto& part = content.parts.emplace_back();
                part.name = draft.name;
                part.notes = draft.notes;
                part.length = draft.length + 4.0;
                part.drums = draft.kind == "kit";

                if (draft.kind == "shots")          // a kit out of one-shots: "0=1,6=11"
                {
                    part.drums = true;
                    part.instrument = Instrument::makeDrums (0);

                    for (const auto& pad : juce::StringArray::fromTokens (draft.sound, ",", ""))
                        part.instrument->pads[(size_t) pad.getIntValue()] = OneShot::makePad (pad.fromFirstOccurrenceOf ("=", false, false).getIntValue());
                }
                else if (draft.kind == "shot")      // one of them on the keyboard, with a glide if wanted: "19,0.08"
                {
                    part.instrument = Instrument::makeSampler (OneShot::makePad (draft.sound.getIntValue()));
                    part.instrument->sampler.glide = draft.sound.fromFirstOccurrenceOf (",", false, false).getFloatValue();
                }
                else if (draft.kind == "recorded")
                    part.instrument = RecordedInstrument::make (draft.sound.getIntValue());
                else if (part.drums)
                    part.instrument = Instrument::makeDrums (draft.sound.getIntValue());
                else
                {
                    part.instrument.emplace().type = Instrument::Type::synth;
                    const auto values = juce::StringArray::fromTokens (draft.sound, ",", "");
                    part.instrument->synth = SynthPatch::getPresets()[(size_t) (values.size() > 1 ? 0 : draft.sound.getIntValue())].second;

                    // A patch that is no preset yet: "wave1=2,cutoff=700"
                    for (const auto& value : values)
                        for (const auto& parameter : SynthPatch::getParameters())
                            if (value.upToFirstOccurrenceOf ("=", false, false) == parameter.key)
                                part.instrument->synth.*parameter.value = value.fromFirstOccurrenceOf ("=", false, false).getFloatValue();
                }

                save (draft.name, *SoundLibrary::makePreview (content, rate, bpm, 600.0));
                continue;
            }

            for (const auto& plugin : getBuiltInPlugins())
            {
                if (plugin.key != draft.sound)
                    continue;

                const auto processor = plugin.create();
                constexpr int block = 64;
                processor->setPlayConfigDetails (0, 2, rate, block);
                processor->prepareToPlay (rate, block);
                std::vector<std::pair<int, juce::MidiMessage>> events;

                for (const auto& note : draft.notes)
                {
                    events.emplace_back (juce::roundToInt (note.start * 60.0 / bpm * rate), juce::MidiMessage::noteOn (1, note.pitch, note.velocity));
                    events.emplace_back (juce::roundToInt ((note.start + note.length) * 60.0 / bpm * rate), juce::MidiMessage::noteOff (1, note.pitch));
                }

                std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b)
                                  { return a.first != b.first ? a.first < b.first : a.second.isNoteOff() && ! b.second.isNoteOff(); });
                juce::AudioBuffer<float> out (2, (int) ((draft.length + 4.0) * 60.0 / bpm * rate) / block * block);
                out.clear();

                for (size_t at = 0, next = 0; (int) at < out.getNumSamples(); at += block)
                {
                    juce::MidiBuffer midi;

                    for (; next < events.size() && events[next].first < (int) at + block; ++next)
                        midi.addEvent (events[next].second, events[next].first - (int) at);

                    juce::AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, (int) at, block);
                    processor->processBlock (view, midi);
                }

                save (draft.name, out);
            }
        }

        std::printf (good ? "fertig\n" : "Schreiben fehlgeschlagen\n");
        return good ? 0 : 1;
    }

    for (const auto& [name, patch] : SynthPatch::getPresets())
    {
        Instrument instrument;
        instrument.type = Instrument::Type::synth;
        instrument.synth = patch;

        for (const int pitch : { 36, 48, 60, 72, 84 })
            save ("synth-" + juce::String::fromUTF8 (name) + "-" + juce::String (pitch), playNote (instrument, pitch, 1.5, 3.0, rate));

        save ("demo-" + juce::String::fromUTF8 (name), *SoundLibrary::makePreview (instrument, rate));
    }

    for (int kit = 0; kit < Instrument::numKits + Instrument::numOldKits; ++kit)
    {
        const auto drums = Instrument::makeDrums (kit);

        for (int pad = 0; pad < Instrument::numPads; ++pad)
            save ("drum-" + juce::String (Instrument::getKitName (kit)) + "-" + drums.pads[(size_t) pad].name, *SampleStore::get().getBuiltIn (drums.pads[(size_t) pad].builtIn, rate));

        save ("demo-Kit " + juce::String (Instrument::getKitName (kit)), *SoundLibrary::makePreview (drums, rate));
    }

    for (const auto& plugin : getBuiltInPlugins())
    {
        if (! plugin.isInstrument || argc < 4)
            continue;

        const auto processor = plugin.create();

        for (int program = 0; program < processor->getNumPrograms(); ++program)
            for (const int pitch : { 36, 48, 60, 72, 84 })
            {
                processor->setPlayConfigDetails (0, 2, rate, 512);
                processor->setCurrentProgram (program);
                processor->prepareToPlay (rate, 512);
                juce::AudioBuffer<float> out (2, (int) (3.0 * rate));
                out.clear();
                bool on = false, off = false;

                for (int at = 0; at + 512 <= out.getNumSamples(); at += 512)
                {
                    juce::MidiBuffer midi;

                    if (! std::exchange (on, true))
                        midi.addEvent (juce::MidiMessage::noteOn (1, pitch, 0.8f), 0);

                    if (at > 1.5 * rate && ! std::exchange (off, true))
                        midi.addEvent (juce::MidiMessage::noteOff (1, pitch), 0);

                    juce::AudioBuffer<float> block (out.getArrayOfWritePointers(), 2, at, 512);
                    processor->processBlock (block, midi);
                }

                save ("plugin-" + plugin.name + "-" + juce::String (program).paddedLeft ('0', 2) + " " + processor->getProgramName (program).trim() + "-" + juce::String (pitch), out);
                processor->releaseResources();
            }
    }

    std::printf (good ? "fertig\n" : "Schreiben fehlgeschlagen\n");
    return good ? 0 : 1;
}
