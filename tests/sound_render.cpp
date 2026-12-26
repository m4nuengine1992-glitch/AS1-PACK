// Not a test: writes every built-in sound as a wave file, to listen to and to measure.
//   daw_sound_render <folder> [sample rate] [plugins]
//   daw_sound_render <folder> [sample rate] midi       the built-in MIDI patterns instead, as files and as they sound
#include <juce_events/juce_events.h>
#include "engine/FactoryMidi.h"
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
