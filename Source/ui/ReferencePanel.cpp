#include "ReferencePanel.h"

#include <cmath>

namespace
{
constexpr double maxSeconds = 480.0;        // it lies in memory as a whole
constexpr int numColumns = 1200;

juce::String toText (const juce::String& name, double loudness)
{
    return name + " " + (loudness <= Loudness::nothing ? juce::String ("-") : juce::String (loudness, 1).replaceCharacter ('.', ',')) + " LUFS";
}
}

ReferencePanel::ReferencePanel (Session& s, PlaybackEngine& e)  : session (s), engine (e)
{
    Stage::setUp (toggle, "Referenz", utf8 ("Bei der Wiedergabe zwischen Mix und Referenztrack umschalten"), [this] { listen (! engine.isReferenceWanted()); });
    Stage::setUp (choice, "Referenztrack laden", utf8 ("Fertigen Song zum Vergleich laden. Er wird nicht exportiert"), [this] { choose(); });
    Stage::setUp (remove, "Entfernen", "Referenztrack aus dem Projekt entfernen", [this]
    {
        session.edit ([] (Song& song)
        {
            song.reference = juce::File();
            song.referenceStart = 0.0;
        });
    });
    Stage::setUp (matched, "Pegelausgleich", utf8 ("Referenztrack auf die Lautheit des Mix einstellen. Gemessen wird seit dem Start der Wiedergabe"), [this]
    {
        session.edit ([] (Song& song) { song.referenceMatched = ! song.referenceMatched; });
    });

    for (auto* button : { &toggle, &matched })
    {
        button->setColour (juce::TextButton::buttonOnColourId, Colours::accent);
        button->setColour (juce::TextButton::textColourOnId, Colours::onAccent);
    }

    for (auto* button : { &toggle, &choice, &remove, &matched })
        addAndMakeVisible (button);

    session.addChangeListener (this);
    refresh();
}

ReferencePanel::~ReferencePanel()
{
    session.removeChangeListener (this);
    engine.listenToReference (false);
}

double ReferencePanel::getLength() const    { return loaded.sample != nullptr && rate > 0.0 ? loaded.sample->getNumSamples() / rate : 0.0; }

void ReferencePanel::choose()
{
    const auto folder = file != juce::File() ? file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Referenztrack laden", folder, "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a;*.wma");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c)
    {
        if (const auto chosen = c.getResult(); chosen != juce::File())
            session.edit ([&] (Song& song)
            {
                song.reference = chosen;
                song.referenceStart = 0.0;
            });
    });
}

void ReferencePanel::listen (bool shouldListen)
{
    shouldListen = shouldListen && loaded.sample != nullptr;

    if (shouldListen)
        setGain(); // stays as it is until the next time, a level that moves would be no comparison

    engine.listenToReference (shouldListen);
    toggle.setToggleState (shouldListen, juce::dontSendNotification);
}

void ReferencePanel::setGain()
{
    double gain = 0.0;

    if (session.getSong().referenceMatched && loaded.loudness > Loudness::nothing)
    {
        gain = (mixLoudness > Loudness::nothing ? mixLoudness : Loudness::streaming) - loaded.loudness;
        gain = juce::jlimit (-40.0, 24.0, gain > 0.0 ? juce::jmax (0.0, juce::jmin (gain, -loaded.truePeak)) : gain); // without clipping
    }

    engine.setReferenceGain ((float) gain);
}

void ReferencePanel::load()
{
    file = session.getSong().reference;
    rate = engine.getSampleRate();
    loaded = {};
    listen (false);
    engine.setReference (nullptr);
    loading = file.existsAsFile();
    const int number = ++latest;

    if (! loading)
        return;

    juce::Thread::launch ([number, source = file, wantedRate = rate, panel = juce::Component::SafePointer<ReferencePanel> (this)]
    {
        Loaded result;
        result.sample = SampleStore::read (source, wantedRate, maxSeconds);

        if (result.sample != nullptr && result.sample->getNumChannels() >= 2 && result.sample->getNumSamples() > 0)
        {
            const auto& audio = *result.sample;
            Loudness meter (wantedRate);
            meter.add (audio, audio.getNumSamples());
            result.loudness = meter.getIntegrated();
            result.truePeak = juce::Decibels::gainToDecibels ((double) meter.getTruePeak(), Loudness::nothing);

            for (int column = 0; column < numColumns; ++column)
            {
                const auto from = (int) ((juce::int64) audio.getNumSamples() * column / numColumns), to = (int) ((juce::int64) audio.getNumSamples() * (column + 1) / numColumns);
                result.shape.push_back (to > from ? audio.getMagnitude (from, to - from) : 0.0f);
            }
        }
        else
        {
            result.sample = nullptr;
        }

        juce::MessageManager::callAsync ([number, panel, result]
        {
            if (panel == nullptr || panel->latest != number)
                return;

            panel->loading = false;
            panel->loaded = result;
            panel->engine.setReference (result.sample);
            panel->refresh();
        });
    });
}

void ReferencePanel::refresh()
{
    const auto& song = session.getSong();

    if (song.reference != file || (file != juce::File() && ! juce::exactlyEqual (rate, engine.getSampleRate())))
        load();

    engine.setReferenceStart (song.referenceStart);
    const bool exists = song.reference != juce::File();

    for (auto* component : std::initializer_list<juce::Component*> { &toggle, &remove, &matched })
        component->setVisible (exists);

    toggle.setEnabled (loaded.sample != nullptr && ! session.isRecording());
    choice.setButtonText (exists ? "Ersetzen" : "Referenztrack laden");

    if (std::exchange (wasMatched, song.referenceMatched) != song.referenceMatched)
        setGain();

    matched.setToggleState (song.referenceMatched, juce::dontSendNotification);
    resized();
    repaint();
}

void ReferencePanel::update()
{
    const double now = engine.getSampleRate();

    if (file != juce::File() && ! juce::exactlyEqual (rate, now))
        refresh();

    const int frames = engine.readMix (heard);

    if (loaded.sample == nullptr)
        return;

    const bool plays = engine.isPlaying();

    // From the start of each playback on, so that it is about what was just heard.
    if (mix == nullptr || ! juce::exactlyEqual (std::exchange (mixRate, now), now) || (plays && ! wasPlaying))
        mix = std::make_unique<Loudness> (now);

    wasPlaying = plays;
    mix->add (heard, frames);

    if (const auto time = juce::Time::getMillisecondCounter(); frames > 0 && time - lastMeasured > 400)
    {
        lastMeasured = time;
        mixLoudness = mix->getIntegrated();
        repaint (text);
    }

    if (const double at = engine.getReferenceSeconds(); ! juce::exactlyEqual (std::exchange (shownAt, at), at))
        repaint (wave);
}

void ReferencePanel::mouseDown (const juce::MouseEvent& e)
{
    if (loaded.sample == nullptr || ! wave.contains (e.getMouseDownPosition()) || session.isRecording())
        return;

    const double start = juce::jlimit (0.0, 1.0, (e.x - wave.getX()) / (double) juce::jmax (1, wave.getWidth())) * getLength();
    session.edit ([start] (Song& song) { song.referenceStart = start; }, "reference");
}

void ReferencePanel::paint (juce::Graphics& g)
{
    if (session.getSong().reference == juce::File())
        return;

    g.setColour (Colours::panel);
    g.fillRoundedRectangle (wave.toFloat(), 3.0f);
    g.setFont (juce::FontOptions (13.0f));

    if (loaded.sample == nullptr)
    {
        g.setColour (Colours::dim);
        g.drawText (loading ? "Referenztrack wird gelesen" : file.existsAsFile() ? utf8 ("Datei nicht lesbar: ") + file.getFileName() : "Datei nicht gefunden: " + file.getFileName(),
                    wave.reduced (8, 0), juce::Justification::centredLeft, true);
        return;
    }

    const double length = juce::jmax (1.0e-6, getLength()), start = juce::jmin (session.getSong().referenceStart, length);
    const int startX = wave.getX() + juce::roundToInt (start / length * wave.getWidth());

    for (int x = 0; x < wave.getWidth(); x += 3)
    {
        const auto level = loaded.shape[(size_t) juce::jlimit (0, numColumns - 1, x * numColumns / wave.getWidth())];
        const float size = juce::jmax (1.0f, juce::jmin (1.0f, level) * (float) (wave.getHeight() - 6));
        g.setColour (Colours::wave.withAlpha (wave.getX() + x < startX ? 0.3f : 0.8f));
        g.fillRect (juce::Rectangle<float> (2.0f, size).withCentre ({ (float) (wave.getX() + x) + 1.0f, (float) wave.getCentreY() }));
    }

    g.setColour (Colours::accent);
    g.fillRect (startX, wave.getY(), 2, wave.getHeight());

    if (const double at = engine.getReferenceSeconds(); at >= 0.0)
    {
        g.setColour (juce::Colours::white);
        g.fillRect (wave.getX() + juce::roundToInt (at / length * wave.getWidth()), wave.getY(), 2, wave.getHeight());
    }

    g.setColour (Colours::text);
    auto row = text;
    g.drawText (toText ("Mix", mixLoudness), row.removeFromLeft (112), juce::Justification::centredLeft, false);
    g.drawText (toText ("Referenz", loaded.loudness), row.removeFromLeft (150), juce::Justification::centredLeft, false);
    g.setColour (Colours::dim);
    g.drawText (file.getFileNameWithoutExtension(), row, juce::Justification::centredLeft, true);
}

void ReferencePanel::resized()
{
    auto area = getLocalBounds();
    auto buttons = area.removeFromTop (27);

    if (toggle.isVisible())
    {
        toggle.setBounds (buttons.removeFromLeft (92));
        buttons.removeFromLeft (6);
        matched.setBounds (buttons.removeFromLeft (124));
        buttons.removeFromLeft (10);
        remove.setBounds (buttons.removeFromRight (86));
        buttons.removeFromRight (5);
        choice.setBounds (buttons.removeFromRight (80));
        buttons.removeFromRight (8);
    }
    else
    {
        choice.setBounds (buttons.removeFromLeft (170));
    }

    text = buttons;
    area.removeFromTop (5);
    wave = area;
}
