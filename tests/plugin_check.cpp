// Runs the effects on board without a window: sound, settings, latency and load.

#include "../Source/ui/Layout.h"
#include "BuiltInPlugins.h"
#include "engine/TruePeak.h"
#include "ui/Shortcuts.h"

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
        using Side = Layout::Side;
        const juce::StringArray known { "a", "b", "c", "d" };
        const auto smallest = [] (const juce::String&) { return juce::Point<int> (100, 80); };
        const juce::Rectangle<int> area (0, 0, 1008, 608);

        // Everything is covered, nothing twice
        const auto fits = [&] (Layout& l, juce::Rectangle<int> whole, int gap)
        {
            const auto result = l.arrange (whole, gap, smallest);
            juce::int64 covered = 0;
            bool apart = true;

            for (size_t i = 0; i < result.places.size(); ++i)
            {
                covered += (juce::int64) result.places[i].area.getWidth() * result.places[i].area.getHeight();
                apart = apart && whole.contains (result.places[i].area);

                for (size_t j = 0; j < i; ++j)
                    apart = apart && ! result.places[i].area.intersects (result.places[j].area);
            }

            for (const auto& line : result.lines)
                covered += (juce::int64) line.area.getWidth() * line.area.getHeight();

            return apart && covered == (juce::int64) whole.getWidth() * whole.getHeight();
        };
        const auto placeOf = [&] (Layout& l, const juce::String& id)
        {
            for (const auto& p : l.arrange (area, 8, smallest).places)
                if (p.panel == id)
                    return p.area;

            return juce::Rectangle<int>();
        };

        Layout layout ("a");
        check (! layout.remove ("a") && placeOf (layout, "a") == area, "Ansicht: das letzte Element bleibt");
        layout.dock ("b", {}, Side::right, 0.3);
        layout.dock ("c", "a", Side::bottom, 0.5);
        check (placeOf (layout, "a") == juce::Rectangle<int> (0, 0, 700, 300) && placeOf (layout, "c") == juce::Rectangle<int> (0, 308, 700, 300) && placeOf (layout, "b") == juce::Rectangle<int> (708, 0, 300, 608), "Ansicht: andocken rechts und darunter");
        layout.dock ("b", "c", Side::left, 0.5);
        check (layout.getPanels().size() == 3 && placeOf (layout, "b") == juce::Rectangle<int> (0, 308, 500, 300) && placeOf (layout, "a").getWidth() == 1008, "Ansicht: verschieben schliesst die Luecke");
        layout.swap ("a", "c");
        check (placeOf (layout, "c") == juce::Rectangle<int> (0, 0, 1008, 300), "Ansicht: tauschen");
        layout.replace ("c", "d");
        layout.replace ("a", "d");
        check (layout.contains ("d") && ! layout.contains ("c") && layout.contains ("a"), "Ansicht: ersetzen, aber nie doppelt");
        layout.arrange (area, 8, smallest).lines.front().node->share = 0.98;
        check (placeOf (layout, "a").getHeight() == 80 && fits (layout, area, 8), "Ansicht: kleinste Groesse bleibt");
        check (fits (layout, { 5, 5, 150, 90 }, 8) && fits (layout, {}, 8), "Ansicht: auch in zu wenig Platz ohne Ueberlappung");
        const auto text = layout.toString();
        auto back = Layout::fromString (text, known);
        check (text.isNotEmpty() && back.toString() == text && placeOf (back, "a") == placeOf (layout, "a"), "Ansicht: gespeichert und geladen");
        check (Layout::fromString ("kaputt <", known).isEmpty() && Layout::fromString ({}, known).isEmpty() && Layout::fromString ("<SPLIT share=\"nan\"><PANEL id=\"x\"/><SPLIT/></SPLIT>", known).isEmpty(), "Ansicht: Unsinn wird abgelehnt");
        check (Layout::fromString ("<SPLIT share=\"9\"><PANEL id=\"a\"/><SPLIT><PANEL id=\"a\"/><PANEL id=\"b\"/></SPLIT></SPLIT>", known).getPanels() == juce::StringArray { "a", "b" }, "Ansicht: doppelte Elemente fallen weg");

        // Anything the mouse can do
        juce::Random random (50);
        bool allFit = true;

        for (int i = 0; i < 3000; ++i)
        {
            const auto one = known[random.nextInt (4)], other = random.nextInt (5) == 0 ? juce::String() : known[random.nextInt (4)];

            switch (random.nextInt (5))
            {
                case 0:  layout.remove (one); break;
                case 1:  layout.swap (one, other); break;
                case 2:  layout.replace (one, known[random.nextInt (4)]); break;
                default: layout.dock (one, other, (Side) random.nextInt (4), random.nextDouble()); break;
            }

            auto panels = layout.getPanels();
            const int count = panels.size();
            panels.removeDuplicates (false);
            allFit = allFit && count > 0 && panels.size() == count && fits (layout, area, 8) && Layout::fromString (layout.toString(), known).getPanels() == layout.getPanels();
        }

        check (allFit, "Ansicht: 3000 zufaellige Aenderungen");
    }

    std::cout << (failures == 0 ? "ALLES OK" : juce::String (failures) + " FEHLER") << std::endl;
    return failures == 0 ? 0 : 1;
}
