// Runs the effects on board without a window: sound, settings, latency and load.

#include "BuiltInPlugins.h"

#include <cmath>
#include <iostream>

namespace
{
constexpr int blockSize = 256;
int failures = 0;

void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl;
    failures += ok ? 0 : 1;
}

/** Drums and noise with gaps, loud enough to wake up every compressor. */
void fill (juce::AudioBuffer<float>& block, juce::int64 position, double rate, juce::Random& random)
{
    for (int i = 0; i < block.getNumSamples(); ++i)
    {
        const double t = (double) (position + i) / rate, inBeat = std::fmod (t, 0.5);
        const double hit = std::exp (-inBeat * 9.0) * std::sin (juce::MathConstants<double>::twoPi * 60.0 * inBeat);
        const float noise = inBeat < 0.2 ? (random.nextFloat() - 0.5f) * 0.3f : 0.0f;
        block.setSample (0, i, (float) hit * 0.7f + noise);
        block.setSample (1, i, (float) hit * 0.7f - noise * 0.5f);
    }
}

struct Result
{
    float peak = 0.0f;
    bool valid = true;
    double load = 0.0;
};

Result run (juce::AudioProcessor& plugin, double rate, double seconds)
{
    juce::Random random (1);
    juce::AudioBuffer<float> block (juce::jmax (2, plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels()), blockSize);
    juce::MidiBuffer midi;
    Result result;
    double busy = 0.0;

    for (juce::int64 position = 0; position < (juce::int64) (seconds * rate); position += blockSize)
    {
        block.clear();

        if (plugin.getMainBusNumInputChannels() > 0)
            fill (block, position, rate, random);

        const auto before = juce::Time::getHighResolutionTicks();
        midi.clear();

        if (plugin.acceptsMidi() && position == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 100), 0);

        plugin.processBlock (block, midi);
        busy += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - before);

        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < blockSize; ++i)
            {
                const float value = block.getSample (c, i);
                result.valid = result.valid && std::isfinite (value);
                result.peak = juce::jmax (result.peak, std::abs (value));
            }
    }

    result.load = busy / seconds;
    return result;
}
}

int main()
{
    const juce::ScopedJuceInitialiser_GUI juce;
    const juce::ScopedNoDenormals noDenormals;

    for (const auto& entry : getBuiltInPlugins())
    {
        const auto name = entry.name + ": ";

        for (const double rate : { 44100.0, 96000.0 })
        {
            const auto plugin = createBuiltInPlugin (entry.key);
            check (plugin != nullptr, name + "startet");

            if (plugin == nullptr)
                continue;

            plugin->setRateAndBufferSizeDetails (rate, blockSize);
            plugin->prepareToPlay (rate, blockSize);
            const auto result = run (*plugin, rate, 4.0);
            check (result.valid && result.peak > 0.001f && result.peak < 4.0f,
                   name + "Klang bei " + juce::String (rate / 1000.0, 1) + " kHz (Spitze " + juce::String (result.peak, 3) + ", Latenz "
                       + juce::String (plugin->getLatencySamples()) + " Samples, Last " + juce::String (result.load * 100.0, 2) + " %)");
            plugin->releaseResources();
        }

        // Settings survive saving and loading.
        const auto first = createBuiltInPlugin (entry.key), second = createBuiltInPlugin (entry.key);
        juce::Random random (7);
        int numParameters = 0;

        for (auto* parameter : first->getParameters())
        {
            parameter->setValueNotifyingHost (random.nextFloat());
            ++numParameters;
        }

        juce::MemoryBlock state;
        first->getStateInformation (state);
        second->setStateInformation (state.getData(), (int) state.getSize());
        juce::StringArray different;

        for (int i = 0; i < numParameters; ++i)
        {
            const float before = first->getParameters()[i]->getValue(), after = second->getParameters()[i]->getValue();

            if (std::abs (before - after) > 0.02f && first->getParameters()[i]->getCurrentValueAsText() != second->getParameters()[i]->getCurrentValueAsText())
                different.add (first->getParameters()[i]->getName (32));
        }

        check (different.isEmpty(), name + "Einstellungen gespeichert und geladen (" + juce::String (numParameters) + " Regler) " + different.joinIntoString (", "));

        // Wild settings must not break it either.
        first->setRateAndBufferSizeDetails (44100.0, blockSize);
        first->prepareToPlay (44100.0, blockSize);
        const auto wild = run (*first, 44100.0, 2.0);
        check (wild.valid, name + "wild verstellt ohne Aussetzer (Spitze " + juce::String (wild.peak, 2) + ")");
    }

    // The compressor: 12 dB over at 4 to 1 leaves 3. And its side chain decides alone.
    for (const bool sidechain : { false, true })
    {
        const auto plugin = createBuiltInPlugin ("compressor");

        if (sidechain)
        {
            auto layout = plugin->getBusesLayout();
            layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
            check (plugin->setBusesLayout (layout), "Kompressor: Sidechain geht auf");
        }

        plugin->setRateAndBufferSizeDetails (44100.0, blockSize);
        plugin->prepareToPlay (44100.0, blockSize);
        const float loud = juce::Decibels::decibelsToGain (-12.0f);
        const auto settle = [&] (float own, float other)
        {
            juce::AudioBuffer<float> block (sidechain ? 4 : 2, blockSize);
            juce::MidiBuffer midi;

            for (int position = 0; position < 2 * 44100; position += blockSize)
            {
                for (int c = 0; c < block.getNumChannels(); ++c)
                    juce::FloatVectorOperations::fill (block.getWritePointer (c), c < 2 ? own : other, blockSize);

                plugin->processBlock (block, midi);
            }

            return juce::Decibels::gainToDecibels (block.getSample (0, blockSize - 1) / own);
        };

        if (sidechain)
            check (std::abs (settle (loud, 0.0f)) < 0.05f && std::abs (settle (0.01f, loud) + 9.0f) < 0.1f, "Kompressor: nur die Sidechain drueckt");
        else
            check (std::abs (settle (loud, 0.0f) + 9.0f) < 0.1f && std::abs (settle (0.01f, 0.0f)) < 0.05f, "Kompressor: 12 dB drueber, 4 zu 1, 9 dB weg");
    }

    // The voice changer has to hit the pitch, and undo its delay for the original.
    {
        const auto plugin = createBuiltInPlugin ("demon");
        plugin->getParameters()[0]->setValueNotifyingHost (0.25f); // an octave down
        plugin->setRateAndBufferSizeDetails (44100.0, blockSize);
        plugin->prepareToPlay (44100.0, blockSize);
        juce::AudioBuffer<float> block (2, blockSize);
        juce::MidiBuffer midi;
        int crossings = 0;
        float last = 0.0f;

        for (int position = 0; position < 3 * 44100; position += blockSize)
        {
            for (int i = 0; i < blockSize; ++i)
                for (int c = 0; c < 2; ++c)
                    block.setSample (c, i, (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * (position + i) / 44100.0) * 0.5f);

            plugin->processBlock (block, midi);

            for (int i = 0; i < blockSize && position + i < 3 * 44100; ++i)
            {
                const float now = block.getSample (0, i);
                crossings += position + i >= 44100 && last < 0.0f && now >= 0.0f ? 1 : 0;
                last = now;
            }
        }

        check (std::abs (crossings / 2.0 - 220.0) < 3.0, juce::String::fromUTF8 ("Dämon: 440 Hz eine Oktave tiefer sind ") + juce::String (crossings / 2.0, 1) + " Hz");
    }

    std::cout << (failures == 0 ? "ALLES OK" : juce::String (failures) + " FEHLER") << std::endl;
    return failures == 0 ? 0 : 1;
}
