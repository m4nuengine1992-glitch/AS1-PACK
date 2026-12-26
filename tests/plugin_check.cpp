// Runs the effects on board without a window: sound, settings, latency and load.

#include "../Source/ui/Layout.h"
#include "BuiltInPlugins.h"
#include "PluginMeasurement.h"
#include "engine/TruePeak.h"
#include "space/Reverb.h"
#include "ui/Shortcuts.h"

#include <map>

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

int main (int numArguments, char** arguments)
{
    const juce::ScopedJuceInitialiser_GUI juce;
    const juce::ScopedNoDenormals noDenormals;

    // Just below zero, adding the length rounds up to the length itself: one sample past the end.
    {
        bool inside = true;

        for (const int length : { 882, 4410, 9600, 19200 })
        {
            std::vector<float> line ((size_t) length, 0.25f);
            line.front() = 0.75f;

            for (const float delay : { 1.0e-9f, 1.0e-6f, 1.0e-5f, 2.0e-5f })
                inside = inside && std::abs (FdnReverb::readLinear (line, 0, delay) - 0.75f) < 0.01f;
        }

        check (inside, "Hall: Pre-Delay liest nicht hinter dem Pufferende");
    }

    {
        juce::StringArray listed;

        for (const auto& entry : getBuiltInPlugins())
            if (entry.isListed)
                listed.add (entry.key);

        check (listed.joinIntoString (" ") == "vok4lz master eq smooth fet limiter hall delay demon aw-Galactic3 aw-GrindAmp aw-Pockey2", "Plugin-Auswahl: " + listed.joinIntoString (", "));
    }

    // The ones that left the menu are checked too: older projects still need them.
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

    // Every window opens, shows its measurement and closes again. With a folder as argument, pictures are saved there.
    const auto pictures = numArguments > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (arguments[1])) : juce::File();

    for (const auto& entry : getBuiltInPlugins())
    {
        const auto plugin = createBuiltInPlugin (entry.key);
        plugin->setRateAndBufferSizeDetails (44100.0, blockSize);
        plugin->prepareToPlay (44100.0, blockSize);
        const std::unique_ptr<juce::AudioProcessorEditor> window (plugin->createEditorAndMakeActive());

        if (window == nullptr)
        {
            check (false, entry.name + ": Fenster geht auf");
            continue;
        }

        juce::Component* display = nullptr;

        for (auto* child : window->getChildren())
            if (child->getComponentID() == "measurement")
                display = child;

        // The measurement has a low priority. On a busy PC it may take a while.
        for (int i = 0; i < 1200 && display != nullptr && ! display->getProperties().contains ("ready"); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);

        check (! window->getBounds().isEmpty() && (display == nullptr || display->getProperties().contains ("ready")),
               entry.name + ": Fenster geht auf (" + juce::String (window->getWidth()) + " x " + juce::String (window->getHeight()) + (display != nullptr ? ", mit Messung)" : ")"));

        if (pictures != juce::File())
        {
            pictures.createDirectory();
            const auto file = pictures.getChildFile (entry.key + ".png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            juce::PNGImageFormat().writeImageToStream (window->createComponentSnapshot (window->getLocalBounds(), true, 2.0f), stream);
        }
    }

    // The displays tell the truth: 24 dB over at 4 to 1 leaves 6, and a clean effect changes no frequency.
    {
        const auto compressor = createBuiltInPlugin ("compressor"), equaliser = createBuiltInPlugin ("eq");
        const auto curve = PluginMeasurement::measure (*compressor, PluginMeasurement::Kind::dynamics, 1000.0, [] { return false; });
        check (std::abs (curve.out.back() + 18.0f) < 0.7f && std::abs (curve.out.front() + 60.0f) < 0.5f, "Anzeige: Kennlinie des Kompressors (0 dB werden " + juce::String (curve.out.back(), 2) + ")");
        const auto flat = PluginMeasurement::measure (*equaliser, PluginMeasurement::Kind::response, 1000.0, [] { return false; });
        const auto range = std::minmax_element (flat.out.begin(), flat.out.end());
        check (*range.first > -0.5f && *range.second < 0.5f, "Anzeige: gerader Frequenzgang (" + juce::String (*range.first, 2) + " bis " + juce::String (*range.second, 2) + " dB)");
        check (PluginMeasurement::measure (*compressor, PluginMeasurement::Kind::dynamics, 1000.0, [] { return true; }).out.empty(), "Anzeige: Messung bricht ab");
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

    // The smooth one: the same ratio far above the threshold, less distortion of a low note, and two speeds back.
    {
        constexpr double rate = 44100.0;
        const auto start = [&] (const char* key, float attackMs, float releaseMs)
        {
            auto plugin = createBuiltInPlugin (key);
            const auto set = [&] (int i, float v) { auto* p = dynamic_cast<juce::RangedAudioParameter*> (plugin->getParameters()[i]); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
            set (1, 4.0f);
            set (2, attackMs);
            set (3, releaseMs);
            plugin->setRateAndBufferSizeDetails (rate, blockSize);
            plugin->prepareToPlay (rate, blockSize);
            return plugin;
        };
        const auto distortion = [&] (const char* key) // of a 50 Hz sine, everything but the fundamental, in per cent
        {
            const auto plugin = start (key, 5.0f, 60.0f);
            std::vector<double> late;
            juce::AudioBuffer<float> block (2, blockSize);
            juce::MidiBuffer midi;

            for (int position = 0; position < 4 * 44100; position += blockSize)
            {
                for (int i = 0; i < blockSize; ++i)
                    for (int c = 0; c < 2; ++c)
                        block.setSample (c, i, 0.35f * (float) std::sin (juce::MathConstants<double>::twoPi * 50.0 * (position + i) / rate));

                plugin->processBlock (block, midi);

                for (int i = 0; i < blockSize && position > 2 * 44100; ++i)
                    if (late.size() < 44100)
                        late.push_back (block.getSample (0, i));
            }

            double re = 0.0, im = 0.0, all = 0.0;

            for (size_t i = 0; i < late.size(); ++i)
            {
                const double turn = juce::MathConstants<double>::twoPi * 50.0 * (double) i / rate;
                re += late[i] * std::cos (turn);
                im += late[i] * std::sin (turn);
                all += late[i] * late[i];
            }

            const double wanted = 2.0 * (re * re + im * im) / (double) late.size();
            return 100.0 * std::sqrt (juce::jmax (0.0, all - wanted) / wanted);
        };
        const double plain = distortion ("compressor"), smooth = distortion ("smooth");
        check (smooth < 0.6 * plain, "Smooth Comp: Verzerrung bei 50 Hz " + juce::String (smooth, 2) + " %, Kompressor " + juce::String (plain, 2) + " %");

        // How much is still held down 200 ms after a loud part of this length, compared with its end
        const auto held = [&] (double loudSeconds)
        {
            const auto plugin = start ("smooth", 5.0f, 60.0f);
            juce::AudioBuffer<float> block (2, blockSize);
            juce::MidiBuffer midi;
            const auto play = [&] (float amplitude, double seconds)
            {
                for (int position = 0; position < (int) (seconds * rate); position += blockSize)
                {
                    for (int i = 0; i < blockSize; ++i)
                        for (int c = 0; c < 2; ++c)
                            block.setSample (c, i, amplitude);

                    plugin->processBlock (block, midi);
                }

                return -juce::Decibels::gainToDecibels (block.getSample (0, blockSize - 1) / amplitude);
            };
            const float down = play (0.5f, loudSeconds), later = play (0.001f, 0.2);
            return std::pair { down, later };
        };
        const auto brief = held (0.06), lengthy = held (3.0);
        check (brief.first > 6.0f && brief.second < 0.3f * brief.first && lengthy.second > 0.4f * lengthy.first,
               "Smooth Comp: Release nach 60 ms " + juce::String (brief.first, 1) + " auf " + juce::String (brief.second, 1) + " dB, nach 3 s " + juce::String (lengthy.first, 1) + " auf " + juce::String (lengthy.second, 1) + " dB");
    }

    // The limiter: never above the ceiling, not between the samples either, and what fits stays as it was.
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
    {
        const auto plugin = createBuiltInPlugin ("limiter");
        plugin->setRateAndBufferSizeDetails (rate, blockSize);
        const auto play = [&] (float louder, float ceiling, float level)
        {
            auto* const* parameters = plugin->getParameters().begin();
            const auto set = [&] (int i, float v) { auto* p = dynamic_cast<juce::RangedAudioParameter*> (parameters[i]); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
            set (0, louder);
            set (1, ceiling);
            plugin->prepareToPlay (rate, blockSize);
            juce::Random random (3);
            juce::AudioBuffer<float> block (2, blockSize);
            juce::MidiBuffer midi;
            std::array<TruePeak, 2> peaks;
            std::vector<float> in, out;
            float highest = 0.0f;

            for (int position = 0; position < (int) (3.0 * rate); position += blockSize)
            {
                fill (block, position, rate, random);

                for (int i = 0; i < blockSize; ++i) // and something nasty close to the top of what can be heard
                    for (int c = 0; c < 2; ++c)
                        block.setSample (c, i, level * (block.getSample (c, i) + (position / 20000 % 2 == 1 ? 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 0.24 * (position + i)) : 0.0f)));

                in.insert (in.end(), block.getReadPointer (0), block.getReadPointer (0) + blockSize);
                plugin->processBlock (block, midi);
                out.insert (out.end(), block.getReadPointer (0), block.getReadPointer (0) + blockSize);

                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < blockSize; ++i)
                        highest = juce::jmax (highest, peaks[(size_t) c].process (block.getSample (c, i)));
            }

            float difference = 0.0f;
            const auto late = (size_t) plugin->getLatencySamples();

            for (size_t i = late; i < out.size(); ++i)
                difference = juce::jmax (difference, std::abs (out[i] - in[i - late]));

            return std::pair { juce::Decibels::gainToDecibels (highest), difference };
        };
        const auto text = " bei " + juce::String (rate / 1000.0, 1) + " kHz";
        const float hard = play (18.0f, -1.0f, 0.8f).first;
        check (hard <= -0.95f && hard > -1.6f, "Limiter: 18 dB lauter, Spitze bleibt unter -1 dB" + text + " (" + juce::String (hard, 2) + ")");
        check (play (0.0f, -1.0f, 0.3f).second < 1.0e-6f, "Limiter: was passt, bleibt unveraendert, die Latenz stimmt" + text);
    }

    // The equaliser: untouched it changes nothing, and what is heard is what the curve says.
    {
        const auto plugin = createBuiltInPlugin ("eq");
        plugin->setRateAndBufferSizeDetails (48000.0, blockSize);
        const auto set = [&] (const juce::String& id, float v)
        {
            for (auto* parameter : plugin->getParameters())
                if (auto* p = dynamic_cast<juce::AudioParameterFloat*> (parameter); p != nullptr && p->paramID == id)
                    p->setValueNotifyingHost (p->convertTo0to1 (v));
        };
        const auto measure = [&] (double hz)
        {
            plugin->prepareToPlay (48000.0, blockSize);
            juce::AudioBuffer<float> block (2, blockSize);
            juce::MidiBuffer midi;
            double in = 0.0, out = 0.0;

            for (int position = 0; position < 96000; position += blockSize)
            {
                for (int i = 0; i < blockSize; ++i)
                    for (int c = 0; c < 2; ++c)
                        block.setSample (c, i, 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (position + i) / 48000.0));

                const double before = std::pow (block.getRMSLevel (0, 0, blockSize), 2.0);
                plugin->processBlock (block, midi);

                if (position >= 48000)
                {
                    in += before;
                    out += std::pow (block.getRMSLevel (0, 0, blockSize), 2.0);
                }
            }

            return 10.0 * std::log10 (juce::jmax (1.0e-20, out / in));
        };
        check (juce::exactlyEqual (measure (1000.0), 0.0) && juce::exactlyEqual (measure (60.0), 0.0), "EQ: unberuehrt aendert er nichts");
        set ("f3", 1000.0f); set ("g3", 9.0f); set ("q3", 2.0f);
        check (std::abs (measure (1000.0) - 9.0) < 0.05 && std::abs (measure (100.0)) < 0.1, "EQ: Glocke hebt genau dort an");
        set ("g3", 0.0f); set ("f1", 200.0f); set ("g1", -6.0f);
        check (std::abs (measure (30.0) + 6.0) < 0.2 && std::abs (measure (200.0) + 3.0) < 0.1 && std::abs (measure (5000.0)) < 0.05, "EQ: Baesse absenken");
        set ("g1", 0.0f); set ("f5", 4000.0f); set ("g5", 4.0f);
        check (std::abs (measure (16000.0) - 4.0) < 0.2 && std::abs (measure (4000.0) - 2.0) < 0.1 && std::abs (measure (200.0)) < 0.05, "EQ: Hoehen anheben");
        set ("g5", 0.0f); set ("f0", 100.0f);
        check (std::abs (measure (100.0) + 3.0) < 0.1 && std::abs (measure (50.0) + 24.1) < 0.3 && std::abs (measure (1000.0)) < 0.02, "EQ: Tiefen weg mit 24 dB je Oktave");
        set ("f0", 20.0f); set ("f6", 8000.0f);
        check (std::abs (measure (8000.0) + 3.0) < 0.1 && measure (16000.0) < -24.0 && std::abs (measure (500.0)) < 0.02, "EQ: Hoehen weg");

        const std::unique_ptr<juce::AudioProcessorEditor> editor (plugin->createEditorAndMakeActive());
        juce::Image picture (juce::Image::ARGB, editor->getWidth(), editor->getHeight(), true);
        juce::Graphics g (picture);
        editor->paintEntireComponent (g, true);
        check (editor->getWidth() > 0, "EQ: Fenster geht auf");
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

    // Keys
    {
        using Key = juce::KeyPress;
        constexpr int ctrl = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;
        Shortcuts keys;
        std::set<juce::String> ids, used;
        bool unique = true;

        for (const auto& e : keys.getEntries())
        {
            unique = unique && ids.insert (e.id).second;

            for (const auto& key : e.keys)
                unique = unique && used.insert (Shortcuts::describe (key)).second;
        }

        const auto actionOf = [&] (const Key& key) { const auto* e = keys.find (key); return e != nullptr ? juce::String (e->id) : juce::String ("-"); };
        check (unique, "Tasten: jede nur einmal vergeben");
        check (actionOf (Key ('s', 0, 's')) == "split" && actionOf (Key ('S', shift, 'S')) == "-" && actionOf (Key ('s', ctrl, 19)) == "save" && actionOf (Key ('S', ctrl | shift, 19)) == "keepVersion"
                && actionOf (Key ('r')) == "record" && actionOf (Key ('r', ctrl, 0)) == "record" && actionOf (Key (Key::spaceKey, 0, ' ')) == "play", "Tasten: gross, klein, mit und ohne Strg");
        check (keys.label ("Speichern", Action::save) == "Speichern (Strg+S)" && keys.label ("Punch", Action::punch) == "Punch" && Shortcuts::describe (Key (Key::deleteKey, ctrl | shift, 0)) == "Strg+Umschalt+Entf" && Shortcuts::describe (Key ('z', ctrl, 0)) == "Strg+Z", "Tasten: deutsch beschriftet");
        check (! keys.add (Action::punch, Key ('h', 0, 'h')) && actionOf (Key ('H')) == "punch", "Tasten: neue Taste");
        const auto before = keys.add (Action::punch, Key ('s', ctrl, 0));
        check (before && *before == Action::save && actionOf (Key ('s', ctrl, 0)) == "punch" && keys.getEntry (Action::save).keys.empty(), "Tasten: eine vergebene wechselt den Besitzer");
        keys.clear (Action::loop);
        const auto xml = keys.toXml();
        Shortcuts other;
        other.fromXml (xml.get());
        bool same = true;

        for (const auto& e : keys.getEntries())
            same = same && e.keys == other.getEntry (e.action).keys;

        check (same && xml->getNumChildElements() == 3, "Tasten: gesichert wird, was anders ist, und es kommt so wieder");
        const auto foreign = juce::parseXML ("<KEYS><ACTION id=\"punch\" keys=\"70:0 quatsch 32:0\"/><ACTION id=\"gibtsnicht\" keys=\"65:0\"/></KEYS>");
        other.fromXml (foreign.get());
        check (other.getEntry (Action::punch).keys.size() == 2 && other.getEntry (Action::zoomToFit).keys.empty() && other.getEntry (Action::play).keys.empty() && other.find (Key ('A')) == nullptr, "Tasten: eigene Wahl geht vor, Unsinn faellt weg");
        keys.reset (Action::save);
        check (actionOf (Key ('s', ctrl, 0)) == "save" && actionOf (Key ('h')) == "punch" && ! keys.isChanged (Action::save), "Tasten: eine zuruecksetzen");
        keys.resetAll();
        check (actionOf (Key ('h')) == "-" && keys.toXml()->getNumChildElements() == 0, "Tasten: alle zuruecksetzen");
    }

    {
        const juce::StringArray known { "tracks", "roll", "pads", "channels", "slots", "browser", "spectrum", "overview" };
        const juce::Rectangle<int> whole (0, 0, 1600, 900);
        const juce::Point<int> least (200, 160);
        const auto areaOf = [&] (const Layout& l, const juce::String& id) { return l.getArea (id, whole, least); };

        auto layout = Layout::getUsual();
        check (layout.shows ("tracks") && ! layout.shows ("roll") && areaOf (layout, "tracks") == whole, "Fenster: am Anfang nur die Spuren");
        layout.open ("roll");
        layout.open ("pads");
        check (! areaOf (layout, "roll").intersects (areaOf (layout, "pads")) && layout.isFilled ("tracks") && ! layout.isCovered ("roll"), "Fenster: neue gehen nebeneinander auf");

        // None moves another
        const auto rollBefore = areaOf (layout, "roll"), tracksBefore = areaOf (layout, "tracks");
        layout.setArea ("pads", rollBefore.translated (30, 20), whole);
        check (areaOf (layout, "pads") == rollBefore.translated (30, 20) && areaOf (layout, "roll") == rollBefore && areaOf (layout, "tracks") == tracksBefore && layout.isCovered ("roll"), "Fenster: ueberlappen, ohne etwas zu verschieben");
        check (layout.toFront ("roll") && ! layout.toFront ("roll") && ! layout.isCovered ("roll") && layout.isCovered ("pads"), "Fenster: nach vorn holen");
        layout.close ("roll");
        check (! layout.shows ("roll") && ! layout.isCovered ("pads") && ! layout.toFront ("pads"), "Fenster: schliessen");
        layout.open ("roll");
        check (areaOf (layout, "roll") == rollBefore, "Fenster: geht am alten Platz wieder auf");
        layout.setArea ("roll", { 5000, -300, 20, 20 }, whole);
        check (areaOf (layout, "roll") == juce::Rectangle<int> (1520, 0, 200, 160), "Fenster: Titelleiste bleibt erreichbar, kleinste Groesse gilt");
        layout.setArea ("roll", { 400, 300, 800, 450 }, whole);
        check (layout.getArea ("roll", { 0, 0, 800, 450 }, least) == juce::Rectangle<int> (200, 150, 400, 225), "Fenster: passt sich einem anderen Bildschirm an");

        using Area = juce::Rectangle<int>;
        const std::vector<Area> others { whole, { 600, 300, 400, 300 } };
        check (Layout::snapMoved ({ 395, 295, 200, 200 }, others) == Area (400, 300, 200, 200) && Layout::snapMoved ({ 380, 280, 200, 100 }, others) == Area (380, 280, 200, 100), "Fenster: rastet beim Ziehen an Kanten ein");
        check (Layout::snapMoved ({ 395, 50, 200, 100 }, others) == Area (395, 50, 200, 100), "Fenster: rastet nicht an weit entfernten ein");
        check (Layout::snapResized ({ 100, 100, 300, 200 }, { false, true, false, true }, { 195, 297 }, least, others) == Area (100, 100, 500, 500)
                && Layout::snapResized ({ 100, 100, 300, 200 }, { true, false, true, false }, { 250, 250 }, least, others) == Area (200, 140, 200, 160), "Fenster: Groesse an jeder Kante, die andere bleibt");

        for (const auto& id : known)
            layout.open (id);

        layout.tidy();
        const auto placeOf = [&] (const juce::String& id) { return layout.getArea (id, whole, { 100, 100 }); };
        bool apart = true;
        juce::int64 covered = 0;

        for (const auto& a : known)
        {
            covered += (juce::int64) placeOf (a).getWidth() * placeOf (a).getHeight();

            for (const auto& b : known)
                apart = apart && (a == b || ! placeOf (a).intersects (placeOf (b)));
        }

        check (apart && covered == (juce::int64) whole.getWidth() * whole.getHeight(), "Fenster: nebeneinander, ohne Luecke");
        layout.setFilled ("slots", true);
        layout.close ("browser");
        const auto back = Layout::fromString (layout.toString(), known);
        check (back.toString() == layout.toString() && areaOf (back, "roll") == areaOf (layout, "roll") && back.isFilled ("slots") && ! back.shows ("browser"), "Fenster: gespeichert und geladen");
        check (Layout::fromString ("kaputt <", known).isEmpty() && Layout::fromString ({}, known).isEmpty()
                && Layout::fromString ("<WINDOWS><WINDOW id=\"x\" width=\"1\" height=\"1\"/><WINDOW id=\"roll\" x=\"nan\" width=\"1\" height=\"1\"/><WINDOW id=\"roll\" x=\"0\" y=\"0\" width=\"9\" height=\"1\"/></WINDOWS>", known).isEmpty(), "Fenster: Unsinn wird abgelehnt");
        const auto old = Layout::fromString ("<SPLIT sideBySide=\"0\" share=\"0.4\"><PANEL id=\"tracks\"/><SPLIT sideBySide=\"1\" share=\"0.25\"><PANEL id=\"channels\"/><PANEL id=\"roll\"/></SPLIT></SPLIT>", known);
        check (areaOf (old, "tracks") == Area (0, 0, 1600, 360) && areaOf (old, "channels") == Area (0, 360, 400, 540) && areaOf (old, "roll") == Area (400, 360, 1200, 540), "Fenster: Vorlagen aus 0.50 gehen weiter");

        // Anything the mouse can do
        juce::Random random (51);
        bool fine = true;

        for (int i = 0; i < 3000; ++i)
        {
            const auto one = known[random.nextInt (known.size())];
            std::map<juce::String, Area> before;

            for (const auto& id : known)
                before[id] = areaOf (layout, id);

            const int what = random.nextInt (5);

            if (what == 0)          layout.close (one);
            else if (what == 1)     layout.open (one);
            else if (what == 2)     layout.toFront (one);
            else if (what == 3)     layout.setFilled (one, random.nextBool());
            else                    layout.setArea (one, { random.nextInt (4000) - 2000, random.nextInt (2000) - 1000, random.nextInt (1600) + 1, random.nextInt (900) + 1 }, whole);

            for (const auto& id : known)
            {
                const auto area = areaOf (layout, id);
                fine = fine && (id == one || area == before[id]) && area.getY() >= 0 && area.getY() <= whole.getBottom() - Layout::titleHeight && area.getRight() >= 80 && area.getX() <= whole.getRight() - 80;
            }

            fine = fine && layout.getWindows().size() == (size_t) known.size() && Layout::fromString (layout.toString(), known).getWindows().size() <= layout.getWindows().size();
        }

        check (fine, "Fenster: 3000 zufaellige Aenderungen, keine bewegt ein anderes");
    }

    std::cout << (failures == 0 ? "ALLES OK" : juce::String (failures) + " FEHLER") << std::endl;
    return failures == 0 ? 0 : 1;
}
