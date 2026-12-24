#include "TrackHeader.h"

void LevelMeter::update (float left, float right) noexcept
{
    levels[0] = juce::jmax (left, levels[0] * 0.85f);
    levels[1] = juce::jmax (right, levels[1] * 0.85f);
}

void LevelMeter::paint (juce::Graphics& g, juce::Rectangle<int> area) const
{
    const int barHeight = juce::jmax (1, (area.getHeight() - 1) / 2);

    for (const auto level : levels)
    {
        const auto bar = area.removeFromTop (barHeight);
        area.removeFromTop (1);
        g.setColour (juce::Colour (0xff101214));
        g.fillRect (bar);

        const float dB = juce::Decibels::gainToDecibels (level, -60.0f);
        g.setColour (dB >= 0.0f ? Colours::red : dB > -6.0f ? Colours::accent : Colours::wave);
        g.fillRect (bar.withWidth (juce::roundToInt ((float) bar.getWidth() * juce::jlimit (0.0f, 1.0f, (dB + 60.0f) / 60.0f))));
    }
}

//==============================================================================
TrackHeader::TrackHeader (Session& s, PlaybackEngine& e, juce::int64 id)  : session (s), engine (e), trackID (id)
{
    name.setEditable (false, id != Song::masterID);
    name.setColour (juce::Label::textColourId, Colours::text);
    name.addMouseListener (this, false);
    name.onTextChange = [this] { editTrack ([this] (Track& t) { t.name = name.getText().trim(); }, {}); };

    mute.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
    mute.setColour (juce::TextButton::textColourOnId, Colours::onAccent);
    solo.setColour (juce::TextButton::buttonOnColourId, Colours::wave);
    solo.setColour (juce::TextButton::textColourOnId, Colours::onAccent);
    arm.setColour (juce::TextButton::buttonOnColourId, Colours::red);
    arm.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    mute.setTooltip ("Stumm");
    solo.setTooltip ("Nur diese Spur");
    arm.setTooltip (utf8 ("Auf diese Spur aufnehmen (Strg: mehrere)"));
    mute.onClick  = [this] { editTrack ([] (Track& t) { t.mute = ! t.mute; }, "mute"); session.finishGesture(); };
    solo.onClick  = [this] { editTrack ([] (Track& t) { t.solo = ! t.solo; }, "solo"); session.finishGesture(); };
    arm.onClick   = [this]
    {
        const bool several = juce::ModifierKeys::currentModifiers.isCtrlDown();
        session.edit ([&] (Song& song)
        {
            const auto* track = song.findTrack (trackID);
            const bool on = track != nullptr && ! track->armed;

            for (auto& t : song.tracks)
                t.armed = t.id == trackID ? on : t.armed && (several || ! on);
        });

        if (onSelect)
            onSelect();
    };
    input.onClick = [this] { showInputMenu(); };
    automation.setTooltip ("Automation zeigen und zeichnen");
    automation.setColour (juce::TextButton::buttonOnColourId, Colours::clipSelected);
    automation.onClick = [this] { if (onAutomation) onAutomation (automation); };
    input.setTooltip ("Eingang dieser Spur");
    takes.setTooltip ("Takes zeigen: alle Aufnahmen dieser Spur, zum Aussuchen und Zusammensetzen");
    takes.setColour (juce::TextButton::buttonOnColourId, Colours::clipSelected);
    takes.onClick = [this] { if (onTakes) onTakes(); };
    takeName.setColour (juce::Label::textColourId, Colours::text);
    takeName.onEditorHide = [this]
    {
        takeName.setVisible (false);
        const auto text = takeName.getText().trim();

        if (const int index = std::exchange (renamedTake, -1); index >= 0 && text.isNotEmpty())
            editTakes ([&] (Track& t, Song&)
            {
                if (index < (int) t.takes.size())
                    t.takes[(size_t) index].name = text;
            });
    };
    addChildComponent (takeName);

    volume.setRange (-60.0, 6.0, 0.1);
    volume.setSkewFactorFromMidPoint (-12.0);
    volume.setDoubleClickReturnValue (true, 0.0);
    volume.textFromValueFunction = [] (double v) { return v <= -60.0 ? juce::String ("aus") : juce::String (v, 1).replaceCharacter ('.', ',') + " dB"; };
    volume.onValueChange = [this] { editTrack ([this] (Track& t) { t.volume = (float) volume.getValue(); }, "volume"); };

    pan.setRange (-1.0, 1.0, 0.01);
    pan.setDoubleClickReturnValue (true, 0.0);
    pan.textFromValueFunction = [] (double v)
    {
        const int percent = juce::roundToInt (std::abs (v) * 100.0);
        return percent == 0 ? juce::String ("Mitte") : (v < 0.0 ? "L " : "R ") + juce::String (percent);
    };
    pan.setTooltip ("Pan (Doppelklick: Mitte)");
    volume.setTooltip (utf8 ("Lautstärke (Doppelklick: 0 dB)"));
    pan.onValueChange = [this] { editTrack ([this] (Track& t) { t.pan = (float) pan.getValue(); }, "pan"); };

    for (auto* slider : { &volume, &pan })
    {
        slider->onDragStart = [this] { session.finishGesture(); };
        slider->onDragEnd = [this] { session.finishGesture(); };
        slider->setScrollWheelEnabled (false); // the wheel scrolls the arrangement
        slider->setPopupDisplayEnabled (true, true, nullptr);
    }

    for (auto* component : std::initializer_list<juce::Component*> { &name, &mute, &solo, &arm, &automation, &takes, &input, &volume, &pan })
    {
        component->setWantsKeyboardFocus (false);
        addAndMakeVisible (component);
    }
}

void TrackHeader::editTrack (const std::function<void (Track&)>& change, const juce::String& mergeKey)
{
    session.edit ([&] (Song& song)
                  {
                      if (auto* track = song.findTrack (trackID))
                          change (*track);
                  },
                  mergeKey.isEmpty() ? juce::String() : mergeKey + juce::String (trackID));
}

void TrackHeader::refresh (bool isSelected)
{
    const auto* track = session.getSong().findTrack (trackID);

    if (track == nullptr)
        return;

    selected = isSelected;

    if (! name.isBeingEdited())
        name.setText (track->name, juce::dontSendNotification);

    mute.setToggleState (track->mute, juce::dontSendNotification);
    solo.setToggleState (track->solo, juce::dontSendNotification);
    arm.setToggleState (track->armed, juce::dontSendNotification);
    automatedVolume = ! track->volumeCurve.isEmpty();
    automatedPan = ! track->panCurve.isEmpty();
    volume.setEnabled (! automatedVolume);
    pan.setEnabled (! automatedPan);

    if (! automatedVolume)
        volume.setValue (track->volume, juce::dontSendNotification);

    if (! automatedPan)
        pan.setValue (track->pan, juce::dontSendNotification);

    arm.setVisible (! track->isBus());
    takes.setButtonText ("T" + juce::String (track->takes.size()));

    if (const bool visible = ! track->takes.empty(); visible != takes.isVisible())
    {
        takes.setVisible (visible);
        resized();
    }

    solo.setVisible (track->role != Track::Role::master);
    arm.setEnabled (! session.isRecording());
    input.setEnabled (! session.isRecording() && ! track->isInstrument() && ! track->isBus());
    input.setButtonText (track->role == Track::Role::group ? juce::String ("Gruppe")
                       : track->role == Track::Role::effect ? juce::String ("Effekt")
                       : track->role == Track::Role::master ? juce::String ("Master")
                       : track->playsPlugin() ? juce::String ("Plugin")
                       : track->instrument.type == Instrument::Type::drums ? juce::String ("Drums")
                       : track->instrument.type == Instrument::Type::sampler ? juce::String ("Sampler")
                       : track->instrument.type == Instrument::Type::synth ? juce::String ("Synth")
                       : track->inputRight >= 0 ? "Ein " + juce::String (track->inputLeft + 1) + "/" + juce::String (track->inputRight + 1)
                                                : "Ein " + juce::String (track->inputLeft + 1));
    repaint();
}

void TrackHeader::updateMeters()
{
    if (automatedVolume || automatedPan)
    {
        const auto [shownVolume, shownPan] = engine.getShownLevels (trackID);

        if (automatedVolume)
            volume.setValue (shownVolume, juce::dontSendNotification);

        if (automatedPan)
            pan.setValue (shownPan, juce::dontSendNotification);
    }

    const auto* track = session.getSong().findTrack (trackID);
    const float left = engine.getTrackPeak (trackID, 0), right = engine.getTrackPeak (trackID, 1);
    const float in = engine.readInputPeak (trackID);

    // An armed track shows what comes in, so the level can be set before recording.
    if (track != nullptr && track->armed && ! track->isInstrument())
        meter.update (in, in);
    else
        meter.update (left, right);

    repaint (meterArea);
}

void TrackHeader::showInputMenu()
{
    const auto names = getInputNames ? getInputNames() : juce::StringArray();
    juce::PopupMenu menu;

    if (names.isEmpty())
        menu.addItem (utf8 ("Kein Eingang aktiv. Wähl unter Audiogerät dein Mikrofon."), false, false, nullptr);

    for (int i = 0; i < names.size(); ++i)
        menu.addItem (juce::String (i + 1) + ": " + names[i] + " (Mono)",
                      [this, i] { editTrack ([i] (Track& t) { t.inputLeft = i; t.inputRight = -1; }, {}); });

    for (int i = 0; i + 1 < names.size(); i += 2)
        menu.addItem (juce::String (i + 1) + "/" + juce::String (i + 2) + ": Stereo",
                      [this, i] { editTrack ([i] (Track& t) { t.inputLeft = i; t.inputRight = i + 1; }, {}); });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (input).withDeletionCheck (*this));
}

//==============================================================================
void TrackHeader::editTakes (const std::function<void (Track&, Song&)>& change)
{
    session.edit ([&] (Song& song)
    {
        if (auto* track = song.findTrack (trackID))
            change (*track, song);
    });
}

void TrackHeader::useTake (int index, double from, double to)
{
    if (! session.isRecording())
        editTakes ([=] (Track& t, Song& s)
        {
            if (juce::isPositiveAndBelow (index, (int) t.takes.size()))
                t.useTake ((size_t) index, from, to, s.nextID);
        });
}

void TrackHeader::showTakeMenu (int index, juce::int64 pieceID)
{
    const auto* track = session.getSong().findTrack (trackID);

    if (track == nullptr || ! juce::isPositiveAndBelow (index, (int) track->takes.size()) || session.isRecording())
        return;

    juce::PopupMenu menu;
    menu.addSectionHeader (track->takes[(size_t) index].name);
    menu.addItem ("Ganz benutzen (Doppelklick)", [this, index] { useTake (index); });
    menu.addItem ("Umbenennen", [this, index]
    {
        const auto* t = session.getSong().findTrack (trackID);

        if (t == nullptr || index >= (int) t->takes.size())
            return;

        renamedTake = index;
        takeName.setText (t->takes[(size_t) index].name, juce::dontSendNotification);
        takeName.setBounds (getTakeArea (index).reduced (18, 3));
        takeName.setVisible (true);
        takeName.showEditor();
    });
    menu.addSeparator();

    if (pieceID != 0 && track->takes[(size_t) index].clips.size() > 1)
        menu.addItem (utf8 ("Nur diese Aufnahme löschen"), [this, index, pieceID]
        {
            editTakes ([=] (Track& t, Song&)
            {
                if (index < (int) t.takes.size())
                    std::erase_if (t.takes[(size_t) index].clips, [pieceID] (const auto& piece) { return piece.id == pieceID; });
            });
        });

    menu.addItem (utf8 ("Ganzen Take löschen"), [this, index]
    {
        editTakes ([index] (Track& t, Song&)
        {
            if (index < (int) t.takes.size())
                t.takes.erase (t.takes.begin() + index);
        });
    });
    menu.addItem (utf8 ("Alle unbenutzten Takes löschen"), [this]
    {
        editTakes ([] (Track& t, Song&)
        {
            std::erase_if (t.takes, [&t] (const auto& take) { return ! take.isPlayedBy (t.clips); });
        });
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
}

void TrackHeader::showTrackMenu()
{
    if (trackID == Song::masterID)
        return;

    const bool idle = ! session.isRecording();
    juce::PopupMenu menu;
    menu.addItem ("Umbenennen", [this] { name.showEditor(); });
    menu.addItem ("Nach oben", idle, false, [this]
    {
        session.edit ([this] (Song& s)
        {
            for (size_t i = 1; i < s.tracks.size(); ++i)
                if (s.tracks[i].id == trackID)
                {
                    std::swap (s.tracks[i], s.tracks[i - 1]);
                    break;
                }
        });
    });
    menu.addItem ("Nach unten", idle, false, [this]
    {
        session.edit ([this] (Song& s)
        {
            for (size_t i = 0; i + 1 < s.tracks.size(); ++i)
                if (s.tracks[i].id == trackID)
                {
                    std::swap (s.tracks[i], s.tracks[i + 1]);
                    break;
                }
        });
    });
    menu.addSeparator();
    menu.addItem (utf8 ("Spur löschen"), idle, false, [this]
    {
        const auto id = trackID; // the edit may delete this header
        session.edit ([id] (Song& s) { s.removeTrack (id); });
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
}

void TrackHeader::mouseDown (const juce::MouseEvent& e)
{
    if (onSelect)
        onSelect();

    if (const int take = e.eventComponent == this && e.y >= mainHeight ? (e.y - mainHeight) / takeHeight : -1; take >= 0)
    {
        if (e.mods.isPopupMenu())
            showTakeMenu (take);
        else if (e.getNumberOfClicks() == 2)
            useTake (take);
    }
    else if (e.mods.isPopupMenu())
    {
        showTrackMenu();
    }
}

void TrackHeader::paint (juce::Graphics& g)
{
    g.fillAll (selected ? Colours::panel.brighter (0.08f) : Colours::panel);

    if (selected)
    {
        g.setColour (Colours::accent);
        g.fillRect (0, 0, 3, getHeight());
    }

    g.setColour (Colours::line);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);
    meter.paint (g, meterArea);

    const auto* track = session.getSong().findTrack (trackID);

    if (track == nullptr || getHeight() <= mainHeight)
        return;

    g.setFont (juce::FontOptions (13.0f));

    for (int i = 0; i < (int) track->takes.size(); ++i)
    {
        const auto& take = track->takes[(size_t) i];
        const auto area = getTakeArea (i);
        const bool plays = take.isPlayedBy (track->clips);
        g.setColour (Colours::line);
        g.fillRect (area.withHeight (1));
        g.setColour (plays ? Colours::text : Colours::dim);

        if (plays)
            g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ 12.0f, (float) area.getCentreY() }));

        g.drawText (take.name, area.withTrimmedLeft (22).withTrimmedRight (8), juce::Justification::centredLeft);
    }
}

void TrackHeader::resized()
{
    auto area = getLocalBounds().withHeight (mainHeight).reduced (8, 5);
    area.removeFromBottom (1);

    auto top = area.removeFromTop (22);
    arm.setBounds (top.removeFromRight (26));
    top.removeFromRight (3);
    solo.setBounds (top.removeFromRight (26));
    top.removeFromRight (3);
    mute.setBounds (top.removeFromRight (26));
    top.removeFromRight (3);
    automation.setBounds (top.removeFromRight (26));

    if (takes.isVisible())
    {
        top.removeFromRight (3);
        takes.setBounds (top.removeFromRight (30));
    }

    name.setBounds (top);

    area.removeFromTop (3);
    meterArea = area.removeFromBottom (9);
    area.removeFromBottom (3);
    input.setBounds (area.removeFromRight (56).withSizeKeepingCentre (56, 20));
    pan.setBounds (area.removeFromRight (62));
    volume.setBounds (area);
}
