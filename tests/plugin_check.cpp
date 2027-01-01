// Runs the effects on board without a window: sound, settings, latency and load.

#include "BuiltInPlugins.h"
#include "ui/PluginEditors.h"
#include "as1eq/Source/EqAdvice.h"
#include "PluginMeasurement.h"
#include "engine/TruePeak.h"
#include "space/Reverb.h"
#include "irighd2shine/Source/PreampDSP.h"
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

        check (listed.joinIntoString (" ") == "vok4lz master as1eq fet irig hall delay abyss drumpad", "Plugin-Auswahl: " + listed.joinIntoString (", "));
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

    // Opened, closed and opened again, a plugin shows its own window each time, and all of them about as large.
    for (const auto& entry : getBuiltInPlugins())
    {
        const auto plugin = createBuiltInPlugin (entry.key);
        plugin->setRateAndBufferSizeDetails (44100.0, blockSize);
        plugin->prepareToPlay (44100.0, blockSize);
        juce::StringArray sizes;
        bool isOwn = true, isFree = true;

        for (int i = 0; i < 3; ++i)
        {
            auto* editor = PluginEditors::make (*plugin);
            isOwn = isOwn && dynamic_cast<juce::GenericAudioProcessorEditor*> (editor) == nullptr;
            const std::unique_ptr<juce::Component> content (PluginEditors::fit (editor));
            sizes.addIfNotAlreadyThere (juce::String (content->getWidth()) + " x " + juce::String (content->getHeight()));

            if (i == 0 && pictures != juce::File())
            {
                const auto file = pictures.getChildFile (entry.key + "-start.png");
                file.deleteFile();
                juce::FileOutputStream stream (file);
                juce::PNGImageFormat().writeImageToStream (content->createComponentSnapshot (content->getLocalBounds()), stream);
            }

            PluginEditors::tellClosing (*editor);
            isFree = isFree && plugin->getActiveEditor() == nullptr;
        }

        const int width = sizes[0].getIntValue(), height = sizes[0].fromFirstOccurrenceOf ("x ", false, false).getIntValue();
        check (isOwn && isFree, entry.name + ": eigenes Fenster auch beim erneuten Oeffnen");
        check (sizes.size() == 1 && width <= PluginEditors::startWidth + 2 && height <= PluginEditors::startHeight + 2
                   && (width >= PluginEditors::startWidth - 2 || height >= PluginEditors::startHeight - 2),
               entry.name + ": gemeinsame Startgroesse (" + sizes.joinIntoString (", ") + ")");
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

    // Bummble-G: out of the box it takes more away than the smooth one, make-up is plain gain behind it, and the attack says its unit.
    {
        constexpr double rate = 48000.0;
        const auto find = [] (juce::AudioProcessor& plugin, const char* id)
        {
            for (auto* p : plugin.getParameters())
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->paramID == id)
                    return ranged;

            return (juce::RangedAudioParameter*) nullptr;
        };
        // Bursts of 100 ms, four a second, mean level of the last two seconds
        const auto play = [&] (const char* key, float peak, float makeupDb)
        {
            const auto plugin = createBuiltInPlugin (key);

            if (auto* output = find (*plugin, "output"))
                output->setValueNotifyingHost (output->convertTo0to1 (makeupDb));

            plugin->setRateAndBufferSizeDetails (rate, blockSize);
            plugin->prepareToPlay (rate, blockSize);
            juce::AudioBuffer<float> block (2, blockSize);
            juce::MidiBuffer midi;
            double sum = 0.0;

            for (int position = 0; position < (int) (4.0 * rate); position += blockSize)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double t = (position + i) / rate, inBeat = std::fmod (t, 0.25);
                    const float sample = peak * (float) (std::exp (-juce::jmax (0.0, inBeat - 0.1) * 20.0) * std::sin (juce::MathConstants<double>::twoPi * 220.0 * t));
                    block.setSample (0, i, sample);
                    block.setSample (1, i, sample);
                }

                plugin->processBlock (block, midi);

                if (position >= (int) (2.0 * rate))
                    sum += juce::square ((double) block.getRMSLevel (0, 0, blockSize));
            }

            return 10.0 * std::log10 (sum);
        };

        for (const float peakDb : { -18.0f, -12.0f, -6.0f })
        {
            const float peak = juce::Decibels::decibelsToGain (peakDb);
            const double fet = play ("fet", peak, 0.0f), smooth = play ("smooth", peak, 0.0f);
            check (fet < smooth - 0.5, "Bummble-G: Startwerte bei " + juce::String (peakDb, 0) + " dB Spitze " + juce::String (smooth - fet, 1) + " dB mehr Reduktion als Smooth Comp");
        }

        const double raised = play ("fet", 0.25f, 6.0f) - play ("fet", 0.25f, 0.0f);
        check (std::abs (raised - 6.0) < 0.2, "Bummble-G: Make-up +6 dB hebt um " + juce::String (raised, 2) + " dB");

        const auto plugin = createBuiltInPlugin ("fet");
        auto* const attack = find (*plugin, "attack");
        const auto read = [&] (const char* text) { return attack->convertFrom0to1 (attack->getValueForText (juce::String::fromUTF8 (text))); };
        check (attack->getText (0.0f, 32) == juce::String::fromUTF8 ("20 \xc2\xb5s") && attack->getText (1.0f, 32) == juce::String::fromUTF8 ("800 \xc2\xb5s")
                && std::abs (read ("50 \xc2\xb5s") - 0.05f) < 0.0011f && std::abs (read ("50") - 0.05f) < 0.0011f
                && std::abs (read ("0,3 ms") - 0.3f) < 0.0011f && std::abs (read ("0.3") - 0.3f) < 0.0011f,
               "Bummble-G: Attack von " + attack->getText (0.0f, 32) + " bis " + attack->getText (1.0f, 32));
        check (find (*plugin, "output")->getParameterIndex() == 5 && plugin->getParameters().size() == 9, "Bummble-G: Regler behalten ihren Platz fuer alte Automation");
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

    // Four bands: untouched nothing changes, what is heard is what the filter says, and the strength scales it.
    for (const double rate : { 44100.0, 96000.0 })
    {
        const auto plugin = createBuiltInPlugin ("as1eq");
        plugin->setRateAndBufferSizeDetails (rate, blockSize);
        const auto set = [&] (const juce::String& id, float v)
        {
            for (auto* parameter : plugin->getParameters())
                if (auto* p = dynamic_cast<juce::AudioParameterFloat*> (parameter); p != nullptr && p->paramID == id)
                    p->setValueNotifyingHost (p->convertTo0to1 (v));
        };
        const auto measure = [&] (double hz, bool prepare = true)
        {
            if (prepare)
                plugin->prepareToPlay (rate, blockSize);

            juce::AudioBuffer<float> block (2, blockSize);
            juce::MidiBuffer midi;
            double in = 0.0, out = 0.0;

            for (int position = 0; position < (int) rate; position += blockSize)
            {
                for (int i = 0; i < blockSize; ++i)
                    for (int c = 0; c < 2; ++c)
                        block.setSample (c, i, 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (position + i) / rate));

                const double before = std::pow (block.getRMSLevel (0, 0, blockSize), 2.0);
                plugin->processBlock (block, midi);

                if (position >= (int) rate / 2)
                {
                    in += before;
                    out += std::pow (block.getRMSLevel (0, 0, blockSize), 2.0);
                }
            }

            return 10.0 * std::log10 (juce::jmax (1.0e-20, out / in));
        };
        const auto text = " bei " + juce::String (rate / 1000.0, 1) + " kHz";
        check (juce::exactlyEqual (measure (1000.0), 0.0) && juce::exactlyEqual (measure (60.0), 0.0), "Auto EQ: unberuehrt aendert er nichts" + text);
        set ("freq2", 1000.0f); set ("gain2", 8.0f); set ("q2", 2.0f);
        check (std::abs (measure (1000.0) - 8.0) < 0.1 && std::abs (measure (60.0)) < 0.1, "Auto EQ: Glocke" + text);
        set ("amount", 50.0f);
        check (std::abs (measure (1000.0, false) - 4.0) < 0.1, "Auto EQ: halbe Staerke, im Lauf verstellt" + text);
        set ("on2", 0.0f);
        check (juce::exactlyEqual (measure (1000.0, false), 0.0), "Auto EQ: Band aus" + text);
        set ("amount", 100.0f); set ("type1", 3.0f); set ("freq1", 100.0f);
        check (std::abs (measure (100.0) + 3.0) < 0.15 && measure (50.0) < -11.5 && std::abs (measure (2000.0)) < 0.1, "Auto EQ: Low Cut" + text);
    }

    // The analysis: it finds what sticks out, leaves alone what fits, and with its settings less sticks out.
    {
        using namespace EqAdvice;
        const auto bump = [] (float hz, float centre, float dB, float octaves) { return dB * std::exp (-0.5f * std::pow (std::log2 (hz / centre) / octaves, 2.0f)); };
        const auto describe = [] (const Suggestion& s)
        {
            juce::String text;

            for (const auto& b : s.bands)
                text << juce::roundToInt (b.frequency) << " Hz " << juce::String (b.gain, 1) << " dB Q " << juce::String (b.q, 1) << "  ";

            return text;
        };
        const auto rests = [] (const Suggestion& s) { return std::all_of (s.bands.begin(), s.bands.end(), [] (const Band& b) { return juce::exactlyEqual (b.gain, 0.0f); }); };

        for (const auto profile : { neutral, vocal, mix })
        {
            Levels fitting {}, honky {};

            for (int i = 0; i < numPoints; ++i)
            {
                const float hz = getFrequency (i);
                fitting[(size_t) i] = -30.0f + (profile == neutral ? -4.0f * std::log2 (hz / 1000.0f) : getTarget (profile, hz));
                honky[(size_t) i] = fitting[(size_t) i] + bump (hz, 400.0f, 9.0f, 0.3f);
            }

            const auto calm = suggest (fitting, profile), found = suggest (honky, profile);
            check (rests (calm), "Analyse: was passt, bleibt (Profil " + juce::String ((int) profile) + ") " + (rests (calm) ? juce::String() : describe (calm)));
            check (found.bands[1].gain < -2.0f && found.bands[1].frequency > 330.0f && found.bands[1].frequency < 480.0f, "Analyse: 9 dB zu viel bei 400 Hz gefunden: " + describe (found));
        }

        // Too dull and far too much around 250 Hz: more top, and the limits hold.
        Levels dull {};

        for (int i = 0; i < numPoints; ++i)
            dull[(size_t) i] = -30.0f + getTarget (vocal, getFrequency (i)) - juce::jmax (0.0f, 5.0f * std::log2 (getFrequency (i) / 1500.0f)) + bump (getFrequency (i), 250.0f, 25.0f, 0.5f);

        const auto bright = suggest (dull, vocal);
        check (bright.bands[2].gain + bright.bands[3].gain > 1.0f && std::all_of (bright.bands.begin(), bright.bands.end(), [] (const Band& b) { return b.gain <= 4.0f && b.gain >= -8.0f; }), "Analyse: dumpfe Stimme bekommt Hoehen, Grenzen gelten: " + describe (bright));
        Levels silent;
        silent.fill (-200.0f);
        check (rests (suggest (silent, vocal)), "Analyse: Stille aendert nichts");

        // With sound: pink noise through a resonance, the same answer at every rate, and silence does not count.
        for (const double rate : { 44100.0, 48000.0, 96000.0 })
        {
            const auto plugin = createBuiltInPlugin ("as1eq"); // still flat, changes nothing
            plugin->setRateAndBufferSizeDetails (rate, 1024);
            plugin->prepareToPlay (rate, 1024);
            juce::MidiBuffer midi;
            Listener listener (rate), again (rate);
            juce::Random random (5);
            std::array<std::array<double, 7>, 2> pink {};
            juce::dsp::IIR::Filter<float> peaks[2];

            for (auto& p : peaks)
                p.coefficients = juce::dsp::IIR::Coefficients<float>::makePeakFilter (rate, 700.0f, 2.0f, 2.8f);

            juce::AudioBuffer<float> block (2, 1024);
            block.clear();

            for (int i = 0; i < 50; ++i)
                listener.add (block.getReadPointer (0), block.getReadPointer (1), 1024);

            check (juce::exactlyEqual (listener.getProgress(), 0.0f) && ! listener.isHearing(), "Analyse: Stille zaehlt nicht mit");
            int blocks = 0;

            const auto play = [&]
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < 1024; ++i)
                    {
                        auto& b = pink[(size_t) c];
                        const double white = random.nextDouble() * 2.0 - 1.0; // the filter by Paul Kellet
                        b[0] = 0.99886 * b[0] + white * 0.0555179; b[1] = 0.99332 * b[1] + white * 0.0750759; b[2] = 0.96900 * b[2] + white * 0.1538520;
                        b[3] = 0.86650 * b[3] + white * 0.3104856; b[4] = 0.55000 * b[4] + white * 0.5329522; b[5] = -0.7616 * b[5] - white * 0.0168980;
                        const double sum = b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + white * 0.5362;
                        b[6] = white * 0.115926;
                        block.setSample (c, i, peaks[c].processSample ((float) sum * 0.05f));
                    }

                plugin->processBlock (block, midi);
            };

            for (; listener.getProgress() < 1.0f && blocks < 2000; ++blocks)
            {
                play();
                listener.add (block.getReadPointer (0), block.getReadPointer (1), 1024);
            }

            const auto found = suggest (listener.getLevels(), neutral);
            const double seconds = blocks * 1024.0 / rate;
            check (seconds > 6.0 && seconds < 10.0 && found.bands[1].gain < -2.0f && std::abs (std::log2 (found.bands[1].frequency / 700.0f)) < 0.2f,
                   "Analyse: Resonanz bei 700 Hz in Rauschen, " + juce::String (rate / 1000.0, 1) + " kHz, " + juce::String (seconds, 1) + " s: " + describe (found));

            for (auto* parameter : plugin->getParameters())
                if (auto* p = dynamic_cast<juce::AudioParameterFloat*> (parameter))
                    for (int b = 0; b < numBands; ++b)
                        for (const auto& [id, value] : { std::pair { "type", (float) found.bands[(size_t) b].type }, std::pair { "freq", found.bands[(size_t) b].frequency }, std::pair { "gain", found.bands[(size_t) b].gain }, std::pair { "q", found.bands[(size_t) b].q } })
                            if (p->paramID == id + juce::String (b + 1))
                                *p = value;

            while (again.getProgress() < 1.0f)
            {
                play();
                again.add (block.getReadPointer (0), block.getReadPointer (1), 1024);
            }

            const auto deviation = [] (const Suggestion& s) { float sum = 0.0f; for (const float w : s.wish) sum += w * w; return std::sqrt (sum / (float) numPoints); };
            const float before = deviation (found), after = deviation (suggest (again.getLevels(), neutral));
            check (after < 0.75f * before, // it goes 60 % of the way, and eight seconds of noise are never quite even
                   "Analyse: danach weicht weniger ab (" + juce::String (before, 2) + " auf " + juce::String (after, 2) + " dB)");
        }
    }

    // The whole way: the button in the window listens to what plays and sets the bands, and the other one goes back.
    {
        const auto plugin = createBuiltInPlugin ("as1eq");
        plugin->setRateAndBufferSizeDetails (44100.0, blockSize);
        plugin->prepareToPlay (44100.0, blockSize);
        const std::unique_ptr<juce::AudioProcessorEditor> window (plugin->createEditorAndMakeActive());
        const auto press = [&] (const juce::String& text)
        {
            for (auto* child : window->getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getButtonText() == text && button->isEnabled())
                {
                    button->onClick();
                    return true;
                }

            return false;
        };
        const auto getGains = [&]
        {
            float sum = 0.0f;

            for (auto* parameter : plugin->getParameters())
                if (auto* p = dynamic_cast<juce::AudioParameterFloat*> (parameter); p->paramID.startsWith ("gain"))
                    sum += std::abs (p->get());

            return sum;
        };
        check (! press ("Vorher") && press ("Analyse"), "Auto EQ: Analyse startet");
        juce::AudioBuffer<float> block (2, blockSize);
        juce::MidiBuffer midi;
        juce::Random random (9);
        juce::int64 position = 0;

        for (int i = 0; i < 400 && juce::exactlyEqual (getGains(), 0.0f); ++i)
        {
            for (int n = 0; n < 40; ++n, position += blockSize) // faster than real time, within what the window can take
            {
                fill (block, position, 44100.0, random);
                plugin->processBlock (block, midi);
            }

            juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
        }

        const float after = getGains();
        check (after > 1.0f, "Auto EQ: Analyse im Fenster setzt die Baender (Summe " + juce::String (after, 1) + " dB)");

        if (pictures != juce::File())
        {
            const auto file = pictures.getChildFile ("as1eq-analyse.png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            juce::PNGImageFormat().writeImageToStream (window->createComponentSnapshot (window->getLocalBounds(), true, 2.0f), stream);
        }

        check (press ("Vorher") && juce::exactlyEqual (getGains(), 0.0f) && press ("Nachher") && std::abs (getGains() - after) < 0.01f, "Auto EQ: Vorher und nachher");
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

    // FINSTA PREAMP ("irig") – USB-Mic Studio Channel DSP, AUTO SET & Plugin Wrapper
    {
        constexpr double sr = 48000.0;
        const auto makeDsp = [] (double rate)
        {
            auto dsp = std::make_unique<PreampDSP>();
            dsp->prepare ({ rate, 512, 2 });
            return dsp;
        };
        const auto neutralParams = [] ()
        {
            PreampParams p;
            p.micType = 3; // Flat
            p.preampModel = 0; // Clean
            p.inputGainDb = 0.0f;
            p.hpfFreqHz = 20.0f;
            p.plosivePct = 0.0f;
            p.deNoisePct = 0.0f;
            p.gateThreshDb = -80.0f;
            p.bodyDb = 0.0f;
            p.boxCutDb = 0.0f;
            p.presenceDb = 0.0f;
            p.compPct = 0.0f;
            p.deEssPct = 0.0f;
            p.warmthPct = 0.0f;
            p.shineDb = 0.0f;
            p.outputGainDb = 0.0f;
            p.limiterOn = true;
            p.monoSum = true;
            p.phaseInvert = false;
            p.bypass = false;
            return p;
        };
        const auto runBuf = [] (PreampDSP& dsp, juce::AudioBuffer<float>& buf, const PreampParams& p)
        {
            for (int pos = 0; pos < buf.getNumSamples(); pos += 256)
            {
                const int n = juce::jmin (256, buf.getNumSamples() - pos);
                juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), buf.getNumChannels(), pos, n);
                dsp.process (view, p);
            }
        };

        // 1) Smart Mono Sum: L-only USB mic stays full level (no -6 dB drop) on both L & R
        {
            auto dsp = makeDsp (sr);
            auto p = neutralParams();
            juce::AudioBuffer<float> buf (2, 4800);
            buf.clear();
            for (int i = 0; i < buf.getNumSamples(); ++i)
                buf.setSample (0, i, 0.3f * std::sin (juce::MathConstants<float>::twoPi * 440.0f * (float) i / (float) sr));
            runBuf (*dsp, buf, p);
            const float rmsL = buf.getRMSLevel (0, 2400, 2000);
            const float rmsR = buf.getRMSLevel (1, 2400, 2000);
            const float expected = 0.3f / std::sqrt (2.0f);
            check (std::abs (rmsL - expected) < 0.02f && std::abs (rmsR - expected) < 0.02f,
                   "Preamp: Smart Mono Sum haelt L-only USB-Signal ohne -6 dB Verlust");
        }

        // 2) DC Blocker removes +0.3f DC offset
        {
            auto dsp = makeDsp (sr);
            auto p = neutralParams();
            juce::AudioBuffer<float> buf (2, 48000);
            for (int i = 0; i < buf.getNumSamples(); ++i)
                for (int c = 0; c < 2; ++c)
                    buf.setSample (c, i, 0.3f);
            runBuf (*dsp, buf, p);
            double sum = 0.0;
            for (int i = 36000; i < 48000; ++i)
                sum += buf.getSample (0, i);
            const float mean = std::abs ((float) (sum / 12000.0));
            check (mean < 0.005f, "Preamp: DC-Blocker entfernt Gleichspannungs-Offset");
        }

        // 3) 24 dB/oct HPF attenuates 30 Hz rumble > 20 dB while passing 500 Hz
        {
            auto dspLow = makeDsp (sr), dspMid = makeDsp (sr);
            auto p = neutralParams();
            p.hpfFreqHz = 100.0f;
            juce::AudioBuffer<float> bLow (2, 16000), bMid (2, 16000);
            for (int i = 0; i < 16000; ++i)
            {
                const float lo = 0.4f * std::sin (juce::MathConstants<float>::twoPi * 30.0f * (float) i / (float) sr);
                const float mi = 0.4f * std::sin (juce::MathConstants<float>::twoPi * 500.0f * (float) i / (float) sr);
                bLow.setSample (0, i, lo); bLow.setSample (1, i, lo);
                bMid.setSample (0, i, mi); bMid.setSample (1, i, mi);
            }
            runBuf (*dspLow, bLow, p);
            runBuf (*dspMid, bMid, p);
            const float rLow = bLow.getRMSLevel (0, 8000, 7000);
            const float rMid = bMid.getRMSLevel (0, 8000, 7000);
            const float attDb = juce::Decibels::gainToDecibels (rMid / juce::jmax (1.0e-6f, rLow));
            check (attDb > 20.0f && rMid > 0.25f, "Preamp: 24 dB/Okt HPF senkt 30 Hz Rumpeln > 20 dB");
        }

        // 4) Dynamic Plosive Tamer (De-Pop) reduces 60 Hz burst energy
        {
            auto dspOff = makeDsp (sr), dspOn = makeDsp (sr);
            auto pOff = neutralParams(), pOn = neutralParams();
            pOff.plosivePct = 0.0f;
            pOn.plosivePct  = 100.0f;
            juce::AudioBuffer<float> bOff (2, 12000), bOn (2, 12000);
            for (int i = 0; i < 12000; ++i)
            {
                const float v = 0.5f * std::sin (juce::MathConstants<float>::twoPi * 60.0f * (float) i / (float) sr);
                bOff.setSample (0, i, v); bOff.setSample (1, i, v);
                bOn.setSample  (0, i, v); bOn.setSample  (1, i, v);
            }
            runBuf (*dspOff, bOff, pOff);
            runBuf (*dspOn,  bOn,  pOn);
            const float rOff = bOff.getRMSLevel (0, 4000, 6000);
            const float rOn  = bOn.getRMSLevel  (0, 4000, 6000);
            check (rOn < rOff * 0.7f, "Preamp: De-Pop (Plosive Tamer) daempft 60 Hz Pop-Laute");
        }

        // 5) Adaptive De-Noise + Gate reduces -55 dBFS noise without crushing -12 dBFS speech
        {
            auto dsp = makeDsp (sr);
            auto p = neutralParams();
            p.deNoisePct = 80.0f;
            p.gateThreshDb = -40.0f;
            juce::Random rng (42);
            const float noiseAmp = juce::Decibels::decibelsToGain (-55.0f);
            juce::AudioBuffer<float> buf (2, 48000);
            for (int i = 0; i < 48000; ++i)
            {
                const float n = (rng.nextFloat() * 2.0f - 1.0f) * noiseAmp;
                const float v = (i >= 28000 && i < 38000)
                                    ? 0.25f * std::sin (juce::MathConstants<float>::twoPi * 440.0f * (float) i / (float) sr)
                                    : 0.0f;
                buf.setSample (0, i, n + v);
                buf.setSample (1, i, n + v);
            }
            runBuf (*dsp, buf, p);
            const float postNoise = buf.getRMSLevel (0, 14000, 10000);
            const float speech    = buf.getRMSLevel (0, 31000, 5000);
            check (postNoise < noiseAmp * 0.35f && speech > 0.12f,
                   "Preamp: De-Noise + Expander senkt Grundrauschen ohne Sprache zu kappen");
        }

        // 6) Dual-stage Vocal Comp generates > 2.0 dB GR on loud vocals
        {
            auto dsp = makeDsp (sr);
            auto p = neutralParams();
            p.compPct = 70.0f;
            juce::AudioBuffer<float> buf (2, 16000);
            float maxGr = 0.0f;
            for (int pos = 0; pos < 16000; pos += 256)
            {
                const int n = juce::jmin (256, 16000 - pos);
                for (int i = 0; i < n; ++i)
                {
                    const float v = 0.55f * std::sin (juce::MathConstants<float>::twoPi * 300.0f * (float) (pos + i) / (float) sr);
                    buf.setSample (0, pos + i, v);
                    buf.setSample (1, pos + i, v);
                }
                juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), 2, pos, n);
                dsp->process (view, p);
                maxGr = juce::jmax (maxGr, dsp->getCompReductionDb());
            }
            check (maxGr > 2.0f, "Preamp: Dual-Stage Vocal Comp liefert > 2 dB GR");
        }

        // 7) Split-Band De-Esser cuts 7 kHz sibilance without cutting 400 Hz vowel
        {
            auto dspSib = makeDsp (sr), dspVow = makeDsp (sr);
            auto p = neutralParams();
            p.deEssPct = 85.0f;
            juce::AudioBuffer<float> bSib (2, 12000), bVow (2, 12000);
            float sibGr = 0.0f, vowGr = 0.0f;
            for (int pos = 0; pos < 12000; pos += 256)
            {
                const int n = juce::jmin (256, 12000 - pos);
                for (int i = 0; i < n; ++i)
                {
                    const float t = (float) (pos + i) / (float) sr;
                    const float s = 0.35f * std::sin (juce::MathConstants<float>::twoPi * 6600.0f * t);
                    const float v = 0.35f * std::sin (juce::MathConstants<float>::twoPi * 400.0f * t);
                    bSib.setSample (0, pos + i, s); bSib.setSample (1, pos + i, s);
                    bVow.setSample (0, pos + i, v); bVow.setSample (1, pos + i, v);
                }
                juce::AudioBuffer<float> vs (bSib.getArrayOfWritePointers(), 2, pos, n);
                juce::AudioBuffer<float> vv (bVow.getArrayOfWritePointers(), 2, pos, n);
                dspSib->process (vs, p);
                dspVow->process (vv, p);
                sibGr = juce::jmax (sibGr, dspSib->getDeEssReductionDb());
                vowGr = juce::jmax (vowGr, dspVow->getDeEssReductionDb());
            }
            check (sibGr > 2.0f && vowGr < 0.5f,
                   "Preamp: Split-Band De-Esser reduziert Zischlaute ohne Vokale zu daempfen");
        }

        // 8) 2x-Oversampled Warmth across all 4 preamp models: finite & DC-free
        {
            bool modelsOk = true;
            for (int m = 0; m < 4; ++m)
            {
                auto dsp = makeDsp (sr);
                auto p = neutralParams();
                p.preampModel = m;
                p.warmthPct = 70.0f;
                juce::AudioBuffer<float> buf (2, 16000);
                for (int i = 0; i < 16000; ++i)
                {
                    const float v = 0.45f * std::sin (juce::MathConstants<float>::twoPi * 440.0f * (float) i / (float) sr);
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, v);
                }
                runBuf (*dsp, buf, p);
                double sum = 0.0;
                for (int i = 4000; i < 16000; ++i)
                {
                    const float s = buf.getSample (0, i);
                    if (! std::isfinite (s))
                        modelsOk = false;
                    sum += s;
                }
                if (std::abs (sum / 12000.0) > 0.01)
                    modelsOk = false;
            }
            check (modelsOk, "Preamp: alle 4 2x-Oversampled Preamp-Modelle stabil und DC-frei");
        }

        // 9) True-Peak Lookahead Limiter caps +6 dBFS transients <= 0.99f
        {
            auto dsp = makeDsp (sr);
            auto p = neutralParams();
            p.limiterOn = true;
            juce::AudioBuffer<float> buf (2, 8000);
            for (int i = 0; i < 8000; ++i)
            {
                const float v = 2.0f * std::sin (juce::MathConstants<float>::twoPi * 1000.0f * (float) i / (float) sr);
                buf.setSample (0, i, v);
                buf.setSample (1, i, v);
            }
            runBuf (*dsp, buf, p);
            const float peak = juce::jmax (buf.getMagnitude (0, 0, 8000), buf.getMagnitude (1, 0, 8000));
            check (dsp->getLatencySamples() > 0 && peak <= 0.99f && peak > 0.5f,
                   "Preamp: True-Peak Lookahead Limiter begrenzt +6 dBFS Transienten");
        }

        // 10) AUTO SET calibration completes after 2.5 s and recommends valid settings
        {
            auto dsp = makeDsp (sr);
            auto p = neutralParams();
            dsp->startCalibration();
            juce::Random rng (7);
            const int total = (int) (2.6 * sr);
            juce::AudioBuffer<float> buf (2, 512);
            for (int pos = 0; pos < total; pos += 512)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const int idx = pos + i;
                    const float n = (rng.nextFloat() * 2.0f - 1.0f) * 0.0005f;
                    const float v = ((idx / 24000) % 2 == 1)
                                        ? 0.08f * std::sin (juce::MathConstants<float>::twoPi * 350.0f * (float) idx / (float) sr)
                                        : 0.0f;
                    buf.setSample (0, i, n + v);
                    buf.setSample (1, i, n + v);
                }
                dsp->process (buf, p);
            }
            PreampCalibrationResult res;
            const bool got = dsp->consumeCalibrationResult (res);
            check (got && res.valid && ! dsp->isCalibrating()
                   && res.inputGainDb >= -6.0f && res.inputGainDb <= 30.0f
                   && res.gateThreshDb >= -72.0f && res.gateThreshDb <= -32.0f,
                   "Preamp: AUTO SET Kalibrierung liefert gueltige Werte nach 2,5 s");
        }

        // 11) Plugin wrapper ("irig"): state roundtrip, 44.1/48/96 kHz, latency & editor lifecycle
        {
            auto plugin = createBuiltInPlugin ("irig");
            check (plugin != nullptr && plugin->getParameters().size() == 19,
                   "Preamp: Plugin-Wrapper registriert alle 19 Parameter");
            if (plugin != nullptr)
            {
                bool ratesOk = true;
                for (const double rate : { 44100.0, 48000.0, 96000.0 })
                {
                    plugin->prepareToPlay (rate, blockSize);
                    const auto res = run (*plugin, rate, 0.5);
                    if (! res.valid || res.peak > 1.0f || res.load >= 0.4 || plugin->getLatencySamples() <= 0)
                        ratesOk = false;
                }
                check (ratesOk, "Preamp: stabil und sparsam bei 44,1 / 48 / 96 kHz inkl. Latenzmeldung");

                // Save/load roundtrip across all 19 parameters (discrete choices/bools use valid values)
                plugin->prepareToPlay (48000.0, blockSize);
                const auto& ps = plugin->getParameters();
                for (int i = 0; i < ps.size(); ++i)
                {
                    const float target = (i == 0) ? (2.0f / 3.0f)
                                       : (i == 1) ? (1.0f / 3.0f)
                                       : (i >= 15) ? ((i % 2 == 0) ? 1.0f : 0.0f)
                                                   : (0.15f + 0.03f * (float) (i % 15));
                    ps[i]->setValueNotifyingHost (target);
                }
                juce::MemoryBlock state;
                plugin->getStateInformation (state);

                auto other = createBuiltInPlugin ("irig");
                other->prepareToPlay (48000.0, blockSize);
                other->setStateInformation (state.getData(), (int) state.getSize());
                bool stateSame = true;
                for (int i = 0; i < ps.size(); ++i)
                {
                    const float a = ps[i]->getValue();
                    const float b = other->getParameters()[i]->getValue();
                    if (std::abs (a - b) > 0.015f)
                    {
                        std::cout << "  state diff param " << i << " (" << ps[i]->getName (32) << "): " << a << " vs " << b << std::endl;
                        stateSame = false;
                    }
                }
                check (stateSame, "Preamp: State-Speichern und Laden bewahrt alle 19 Parameter");

                // Editor open / paint / close without crash
                auto* ed = plugin->createEditorAndMakeActive();
                if (ed != nullptr)
                {
                    juce::Image img (juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
                    juce::Graphics g (img);
                    ed->paintEntireComponent (g, true);
                    plugin->editorBeingDeleted (ed);
                    delete ed;
                }
                check (ed != nullptr, "Preamp: Editor oeffnet, zeichnet und schliesst fehlerfrei");
            }
        }
    }

    std::cout << (failures == 0 ? "ALLES OK" : juce::String (failures) + " FEHLER") << std::endl;
    return failures == 0 ? 0 : 1;
}
