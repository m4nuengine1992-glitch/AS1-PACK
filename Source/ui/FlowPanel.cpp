#include "FlowPanel.h"
#include "Shortcuts.h"

FlowPanel::FlowPanel (Session& s, PlaybackEngine& e) : session (s), engine (e)
{
    formats.registerBasicFormats();

    const auto setUp = [this] (juce::Button& button, const char* tooltip, std::function<void()> action)
    {
        button.setTooltip (utf8 (tooltip));
        button.onClick = std::move (action);
        button.setWantsKeyboardFocus (false);
        addAndMakeVisible (button);
    };

    setUp (suggestButton, "Tempo und Taktraster aus den Betonungen der Vocals ermitteln. Ein zuvor getapptes Tempo dient als Ausgangswert", [this] { suggest(); });
    setUp (tapButton, "Vocals abspielen und die Viertel mit einer Buchstabentaste oder per Klick auf dieses Feld vorgeben. Beginn auf Zählzeit 1", [this] { tapping ? finishTapping() : startTapping(); });
    setUp (halfButton, "Tempo halbieren", [this] { change ([this] { beats = FlowGrid::half (beats, session.getSong().beatsPerBar); }); });
    setUp (twiceButton, "Tempo verdoppeln", [this] { change ([this] { beats = FlowGrid::twice (beats, session.getSong().beatsPerBar); }); });
    setUp (earlierButton, "Taktanfang um einen Schlag nach vorn verschieben", [this] { change ([this] { beats.first = (beats.first + 1) % session.getSong().beatsPerBar; }); });
    setUp (laterButton, "Taktanfang um einen Schlag nach hinten verschieben", [this] { change ([this] { const int size = session.getSong().beatsPerBar; beats.first = (beats.first + size - 1) % size; }); });
    setUp (close, "", [this] { if (onClose) onClose(); });
    Shortcuts::get().setTip (close, utf8 ("Schließen"), Action::flow);

    follow.setRange (0.0, 1.0, 0.01);
    follow.setValue (0.8, juce::dontSendNotification);
    follow.setDoubleClickReturnValue (true, 0.8);
    follow.setTooltip (utf8 ("Legt fest, wie genau das Raster den Vocals folgt: links festes Tempo, rechts jeder Schlag exakt auf der Aufnahme. Die Aufnahme bleibt unverändert"));
    follow.setWantsKeyboardFocus (false);
    follow.setScrollWheelEnabled (false);
    follow.onDragStart = follow.onDragEnd = [this] { session.finishGesture(); };
    follow.onValueChange = [this]
    {
        if (applied == session.getSong() && ! beats.times.empty() && ! tapping)
            apply ("flow");
    };
    addAndMakeVisible (follow);

    title.setText ("Tempo aus Vocals", juce::dontSendNotification);
    title.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    straightLabel.setText ("Fest", juce::dontSendNotification);
    straightLabel.setJustificationType (juce::Justification::centredRight);
    followLabel.setText ("Variabel", juce::dontSendNotification);
    info.setColour (juce::Label::textColourId, Colours::text);

    for (auto* label : { &title, &straightLabel, &followLabel, &info })
    {
        label->setInterceptsMouseClicks (false, false);
        addAndMakeVisible (label);
    }
}

void FlowPanel::setTrack (juce::int64 newTrackID)
{
    if (! tapping)
        trackID = newTrackID;

    const auto* voice = getVoice();

    for (auto* button : { &suggestButton, &tapButton, &halfButton, &twiceButton, &earlierButton, &laterButton })
        button->setEnabled (voice != nullptr);

    if (voice == nullptr)
        showInfo (utf8 ("Keine Aufnahme vorhanden. Zuerst Vocals aufnehmen, ein Metronom ist nicht nötig."));
    else if (info.getText().isEmpty() || info.getText().startsWith ("Keine"))
        showInfo ("Spur " + voice->name + utf8 (": Tempo automatisch erkennen oder manuell vorgeben. Die Aufnahme bleibt unverändert."));
}

const Track* FlowPanel::getVoice() const
{
    const auto& song = session.getSong();

    if (const auto* track = song.findTrack (trackID); track != nullptr && ! track->clips.empty())
        return track;

    // Armed ones are those that were just recorded.
    for (const bool onlyArmed : { true, false })
        for (const auto& track : song.tracks)
            if (! track.clips.empty() && (track.armed || ! onlyArmed))
                return &track;

    return nullptr;
}

const std::vector<AudioAnalysis::Onset>& FlowPanel::getOnsets (const juce::File& file)
{
    const auto [found, isNew] = onsets.try_emplace (file.getFullPathName());

    if (isNew)
        if (const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file)); reader != nullptr)
            found->second = AudioAnalysis::findOnsets (*reader);

    return found->second;
}

std::vector<FlowGrid::Accent> FlowPanel::findAccents()
{
    const auto* voice = getVoice();

    if (voice == nullptr)
        return {};

    juce::MouseCursor::showWaitCursor();
    auto accents = FlowGrid::findAccents (voice->clips, [this] (const juce::File& file) -> const auto& { return getOnsets (file); });
    juce::MouseCursor::hideWaitCursor();
    return accents;
}

void FlowPanel::suggest()
{
    if (session.isRecording())
        return;

    const auto accents = findAccents();
    double expected = 0.0;

    if (applied == session.getSong() && beats.times.size() > 3) // tapped or found before
        expected = 60.0 * (double) (beats.times.size() - 1) / (beats.times.back() - beats.times.front());

    auto found = FlowGrid::suggest (accents, session.getSong().beatsPerBar, expected);

    if (found.times.size() < 4)
    {
        showInfo (utf8 ("Zu wenige Betonungen für eine automatische Erkennung. Bitte Tap-Tempo verwenden."));
        return;
    }

    beats = std::move (found);
    session.finishGesture();
    apply ({});
}

void FlowPanel::startTapping()
{
    const auto* voice = getVoice();

    if (voice == nullptr || session.isRecording())
        return;

    double start = voice->clips.front().start;

    for (const auto& clip : voice->clips)
        start = juce::jmin (start, clip.start);

    if (session.getSong().loop)
        session.edit ([] (Song& song) { song.loop = false; });

    taps.clear();
    tapping = true;
    tapButton.setButtonText ("Fertig");
    tapButton.setToggleState (true, juce::dontSendNotification);
    onTapping (true);
    engine.seek (juce::jmax (0.0, start - 2.0));
    engine.play();
    showInfo (utf8 ("Tap-Tempo: Viertel mit einer Buchstabentaste oder per Klick vorgeben, Beginn auf Zählzeit 1. Leertaste beendet."));
    repaint();
}

void FlowPanel::finishTapping()
{
    if (! std::exchange (tapping, false))
        return;

    engine.stop();
    onTapping (false);
    tapButton.setButtonText ("Tap-Tempo");
    tapButton.setToggleState (false, juce::dontSendNotification);
    repaint();

    if (taps.size() < 4)
    {
        showInfo (utf8 ("Zu wenige Schläge. Mindestens ein vollständiger Takt ist erforderlich."));
        return;
    }

    beats = FlowGrid::fromTaps (taps, findAccents());
    session.finishGesture();
    apply ({});
}

void FlowPanel::tap()
{
    if (! engine.isPlaying())
        return;

    const double heard = engine.getHeardSeconds(), block = engine.getPositionSeconds();
    taps.push_back (std::abs (heard - block) < 1.0 ? heard : block);
    lastTap = juce::Time::getMillisecondCounterHiRes();
    showInfo (juce::String (taps.size()) + utf8 (" Schläge. Leertaste beendet."));
    repaint();
}

bool FlowPanel::handleKey (const juce::KeyPress& key)
{
    if (! tapping || key.getModifiers().isCommandDown() || key.getModifiers().isAltDown())
        return false;

    if (key == juce::KeyPress::spaceKey || key == juce::KeyPress::escapeKey)
    {
        finishTapping();
        return true;
    }

    if (std::exchange (heldKey, key.getKeyCode()) != key.getKeyCode())
        tap();

    return true;
}

void FlowPanel::keysChanged()
{
    if (heldKey != 0 && ! juce::KeyPress::isKeyCurrentlyDown (heldKey))
        heldKey = 0;
}

void FlowPanel::mouseDown (const juce::MouseEvent&)
{
    if (tapping)
        tap();
}

void FlowPanel::update()
{
    if (tapping && (! engine.isPlaying() || session.isRecording()))
        finishTapping();

    if (lastTap > 0.0 && juce::Time::getMillisecondCounterHiRes() - lastTap > 90.0)
    {
        lastTap = 0.0;
        repaint();
    }
}

void FlowPanel::change (const std::function<void()>& action)
{
    const auto& song = session.getSong();
    const auto* voice = getVoice();

    if (voice == nullptr || session.isRecording() || tapping)
        return;

    // Somebody else has moved the bars, or the project is from yesterday.
    if (beats.times.empty() || applied != song)
    {
        double from = voice->clips.front().start, to = 0.0;

        for (const auto& clip : voice->clips)
        {
            from = juce::jmin (from, clip.start);
            to = juce::jmax (to, clip.end);
        }

        beats = FlowGrid::fromMap (song, from, to);
    }

    action();
    session.finishGesture();
    apply ({});
}

void FlowPanel::apply (const juce::String& mergeKey)
{
    if (beats.times.size() < 2)
    {
        showInfo (utf8 ("Zu wenige Schläge. Bitte das Audiogerät prüfen."));
        return;
    }

    applied = FlowGrid::makeMap (beats, findAccents(), follow.getValue(), session.getSong().beatsPerBar);

    session.edit ([this] (Song& song) { song.setBeats (applied); }, mergeKey);
    double low = BeatMap::maxBpm, high = BeatMap::minBpm;

    for (size_t i = 0; i + 1 < beats.times.size(); ++i)
    {
        const double bpm = applied.getTempoAt (std::round (applied.toBeats (beats.times[i])));
        low = juce::jmin (low, bpm);
        high = juce::jmax (high, bpm);
    }

    const auto text = [] (double bpm) { return juce::String (juce::roundToInt (bpm)); };
    showInfo (juce::String (beats.times.size()) + utf8 (" Schläge, ") + (text (low) == text (high) ? text (low) : text (low) + " bis " + text (high))
              + utf8 (" BPM. Kontrolle mit Metronom. Taktlinien einzeln anpassen: Strg+Ziehen im Lineal."));
}

void FlowPanel::showInfo (const juce::String& text)     { info.setText (text, juce::dontSendNotification); }

void FlowPanel::paint (juce::Graphics& g)
{
    g.fillAll (tapping && lastTap > 0.0 ? Colours::clipSelected : tapping ? Colours::laneSelected : Colours::panel);
}

void FlowPanel::resized()
{
    auto area = getLocalBounds().reduced (10, 8);
    auto top = area.removeFromTop (28), bottom = area.removeFromBottom (24);
    close.setBounds (top.removeFromRight (28));
    title.setBounds (top.removeFromLeft (150));

    for (const auto& [button, width] : std::initializer_list<std::pair<juce::Button*, int>> { { &suggestButton, 130 }, { &tapButton, 90 }, { &halfButton, 80 }, { &twiceButton, 80 }, { &earlierButton, 96 }, { &laterButton, 96 } })
    {
        button->setBounds (top.removeFromLeft (width));
        top.removeFromLeft (button == &tapButton || button == &twiceButton ? 16 : 6);
    }

    straightLabel.setBounds (top.removeFromLeft (60));
    followLabel.setBounds (top.removeFromRight (74));
    follow.setBounds (top.withWidth (juce::jmin (220, top.getWidth())));
    followLabel.setBounds (follow.getRight() + 2, follow.getY(), 74, 28);
    info.setBounds (bottom);
}
