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

juce::String getKindName (Instrument::Type type)
{
    return type == Instrument::Type::drums ? "Drumpad" : type == Instrument::Type::sampler ? "Sampler" : type == Instrument::Type::synth ? "Synth" : "Plugin";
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
    solo.setTooltip ("Solo");
    arm.setTooltip (utf8 ("Aufnahmebereit (Strg: mehrere Spuren)"));
    mute.onClick  = [this] { editTrack ([] (Track& t) { t.mute = ! t.mute; }, "mute"); session.finishGesture(); };
    solo.onClick  = [this] { editTrack ([] (Track& t) { t.solo = ! t.solo; }, "solo"); session.finishGesture(); };
    arm.onClick   = [this]
    {
        const bool several = juce::ModifierKeys::currentModifiers.isCtrlDown();
        session.edit ([&] (Song& song) { song.toggleArmed (trackID, several); });

        if (onSelect)
            onSelect();
    };
    input.onClick = [this]
    {
        if (const auto* track = session.getSong().findTrack (trackID); track != nullptr && track->isInstrument() && ! track->isFrozen())
        {
            if (const auto open = onInstrument)
                open();
        }
        else
            showInputMenu();
    };
    remove.onClick = [this] { if (onDelete) onDelete(); };
    remove.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    remove.setTitle (utf8 ("Spur löschen")); // the cross is painted: as a letter it is too small
    remove.setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    fold.setTooltip ("Gruppe ein- oder ausklappen");
    fold.onClick = [this]
    {
        const bool idle = ! session.isRecording(); // no other order while recording
        session.edit ([id = trackID, idle] (Song& song)
        {
            if (auto* group = song.findTrack (id))
                group->folded = ! group->folded;

            if (idle)
                song.gatherGroups();
        });
    };
    automation.setTooltip ("Automation anzeigen und bearbeiten");
    automation.setColour (juce::TextButton::buttonOnColourId, Colours::clipSelected);
    automation.onClick = [this] { if (onAutomation) onAutomation (automation); };
    input.setTooltip ("Eingang");
    takes.setTooltip ("Takes anzeigen und Comp erstellen");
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

    for (auto* slider : std::initializer_list<juce::Slider*> { &volume, &pan })
    {
        slider->onDragStart = [this] { session.finishGesture(); };
        slider->onDragEnd = [this] { session.finishGesture(); };
        slider->setScrollWheelEnabled (false); // the wheel scrolls the arrangement
        slider->setPopupDisplayEnabled (true, true, nullptr);
    }

    for (auto* component : std::initializer_list<juce::Component*> { &fold, &name, &mute, &solo, &arm, &automation, &takes, &input, &remove, &volume, &pan })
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

    const auto& others = session.getSong().tracks;
    const auto at = std::find_if (others.begin(), others.end(), [this] (const auto& t) { return t.id == trackID; });
    const auto channel = "channel/" + juce::String ((int) (at - others.begin()) + 1) + "/";
    setControlTarget (volume, channel + "volume");
    setControlTarget (pan, channel + "pan");
    setControlTarget (mute, channel + "mute");
    setControlTarget (solo, channel + "solo");
    setControlTarget (arm, track->isBus() ? juce::String() : channel + "arm");
    setControlTarget (name, channel + "select");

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

    if (strip != nullptr)
        strip->refresh();

    decibels.setText (automatedVolume ? juce::String ("Auto") : volume.textFromValueFunction (track->volume), juce::dontSendNotification);
    colour = track->colour;
    folded = track->folded;
    fold.setToggleState (folded, juce::dontSendNotification);
    const auto& all = session.getSong();
    const bool folds = track->role == Track::Role::group || std::any_of (all.tracks.begin(), all.tracks.end(), [this] (const auto& t) { return t.output == trackID; });
    const auto* drums = track->role == Track::Role::pads ? all.findTrack (track->output) : nullptr;
    const int depth = drums != nullptr ? (drums->output != 0 ? 2 : 1) : track->role == Track::Role::track && track->output != 0 ? 1 : 0;

    isGroup = track->role == Track::Role::group;

    if (folds != fold.isVisible() || depth != level)
    {
        fold.setVisible (folds);
        level = depth;
        resized();
    }

    arm.setVisible (! track->isBus() && ! plain);
    takes.setButtonText ("T" + juce::String (track->takes.size()));

    if (const bool visible = ! track->takes.empty(); visible != takes.isVisible())
    {
        takes.setVisible (visible);
        resized();
    }

    solo.setVisible (track->role != Track::Role::master && ! plain);
    arm.setEnabled (! session.isRecording());
    input.setEnabled (! session.isRecording() && (track->isFrozen() || ! track->isBus()));
    remove.setVisible (track->role != Track::Role::master);
    remove.setEnabled (! session.isRecording());
    remove.setTooltip (utf8 (isGroup ? "Gruppe auflösen, Spuren bleiben erhalten" : track->role == Track::Role::pads ? "Kanal auflösen, Pads bleiben erhalten" : "Spur löschen. Undo holt sie zurück"));
    input.setTooltip (utf8 (track->isFrozen() ? "Spur eingefroren, Plugins sind entladen. Klicken zum Reaktivieren"
                            : track->isInstrument() ? "Instrument öffnen" : "Eingang oder Instrument wählen"));
    input.setButtonText (track->isFrozen() ? juce::String ("Eingefroren")
                       : track->role == Track::Role::group ? juce::String ("Gruppe")
                       : track->role == Track::Role::pads ? juce::String ("Pads")
                       : track->role == Track::Role::effect ? juce::String ("Effekt")
                       : track->role == Track::Role::master ? juce::String ("Master")
                       : track->isInstrument() ? getKindName (track->instrument.type)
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

    if (plain) // the channel in the mixer shows them, and an input peak can only be read once
        return;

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
    if (const auto* track = session.getSong().findTrack (trackID); track != nullptr && track->isFrozen())
    {
        session.thaw ({ trackID });
        return;
    }

    const auto names = getInputNames ? getInputNames() : juce::StringArray();
    juce::PopupMenu menu;

    if (addInstrumentsTo && session.getSong().canTakeInstrument (trackID))
    {
        menu.addSectionHeader ("Instrument");
        addInstrumentsTo (menu);
        menu.addSectionHeader ("Audioeingang");
    }

    if (names.isEmpty())
        menu.addItem (utf8 ("Kein Eingang aktiv. Bitte unter Optionen, Audiogerät ein Mikrofon auswählen."), false, false, nullptr);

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
    menu.addItem (utf8 ("Vollständig verwenden (Doppelklick)"), [this, index] { useTake (index); });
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

juce::PopupMenu getPadChannelMenu (Session& session, juce::int64 drumID)
{
    const auto edit = [&session, drumID] (std::function<void (Song&, const Track& drums)> change)
    {
        return [&session, drumID, change]
        {
            session.edit ([&] (Song& s)
            {
                if (const auto* found = s.findTrack (drumID))
                {
                    const auto drums = *found;
                    s.removePadChannels (drumID);
                    change (s, drums);
                }
            });
        };
    };

    juce::PopupMenu menu;
    const auto& song = session.getSong();
    const auto* track = song.findTrack (drumID);

    if (track == nullptr)
        return menu;

    const bool exist = std::any_of (song.tracks.begin(), song.tracks.end(), [=] (const auto& t) { return t.output == drumID; });
    menu.addItem (utf8 ("Nach Gruppen: Kick, Snare, Hi-Hat, Percussion"), ! exist && ! track->instrument.isChopped(), false, edit ([] (Song& s, const Track& drums)
    {
        const auto order = drums.instrument.getPadOrder();
        const char* const names[] { "Kick, 808", "Snare, Clap", "Hi-Hat", "Toms, Percussion" };

        for (int group = 0; group < 4; ++group)
        {
            int pads = 0;

            for (int slot = 0; slot < 4; ++slot)
                pads |= 1 << order[(size_t) (group * 4 + slot)];

            s.addPadChannel (drums.id, pads, names[group]);
        }
    }));

    const auto used = [] (const Track& drums)
    {
        std::vector<int> pads;

        for (const int pad : drums.instrument.getPadOrder())
            if (std::any_of (drums.noteClips.begin(), drums.noteClips.end(), [=] (const auto& clip) { return std::any_of (clip.notes.begin(), clip.notes.end(), [=] (const auto& n) { return n.pitch == Instrument::firstPadNote + pad; }); }))
                pads.push_back (pad);

        return pads;
    };
    menu.addItem ("Je verwendetem Pad ein Kanal", ! exist && ! used (*track).empty(), false, edit ([used] (Song& s, const Track& drums)
    {
        for (const int pad : used (drums))
            s.addPadChannel (drums.id, 1 << pad, drums.instrument.pads[(size_t) pad].name);
    }));
    menu.addSeparator();
    menu.addItem (utf8 ("Alle Kanäle auflösen"), exist, false, edit ([] (Song&, const Track&) {}));
    return menu;
}

void TrackHeader::showTrackMenu()
{
    if (trackID == Song::masterID)
        return;

    const bool idle = ! session.isRecording(), isPads = session.getSong().findTrack (trackID)->role == Track::Role::pads;
    juce::PopupMenu menu;
    menu.addItem ("Umbenennen", [this] { name.showEditor(); });
    menu.addItem (isGroup ? "Mit allen Spuren duplizieren" : "Duplizieren", idle && ! isPads, false, [this]
    {
        const auto tell = onMade; // the edit may delete this header

        if (const auto made = session.duplicateTrack (trackID); made != 0 && tell)
            tell (made);
    });

    juce::PopupMenu colours, groups;
    colours.addItem ("Keine", true, colour == 0, [this] { editTrack ([] (Track& t) { t.colour = 0; }, {}); });

    for (int i = 1; i <= (int) Colours::tracks.size(); ++i)
    {
        auto swatch = std::make_unique<juce::DrawableRectangle>();
        swatch->setRectangle (juce::Rectangle<float> (14.0f, 14.0f));
        swatch->setFill (Colours::forTrack (i));
        juce::PopupMenu::Item item (Colours::tracks[(size_t) i - 1].first);
        item.isTicked = colour == i;
        item.image = std::move (swatch);
        item.action = [this, i]
        {
            // What lies in it gets it as well.
            session.edit ([&] (Song& s)
            {
                for (auto& t : s.tracks)
                    if (t.id == trackID || s.liesIn (t, trackID))
                        t.colour = i;
            });
        };
        colours.addItem (std::move (item));
    }

    menu.addSubMenu ("Farbe", colours);

    juce::PopupMenu heights;
    const auto addHeights = [this] (juce::PopupMenu& target, bool all)
    {
        const auto* track = session.getSong().findTrack (trackID);

        for (const auto& [text, height] : std::initializer_list<std::pair<const char*, int>> { { "Standard", 0 }, { "Klein", smallest }, { "Mittel", 100 }, { "Groß", 200 }, { "Sehr groß", 340 } })
            target.addItem (utf8 (text), true, ! all && track != nullptr && track->height == height, [this, all, h = height]
            {
                session.finishGesture();
                setTrackHeight (h, all);
                session.finishGesture();
            });
    };
    addHeights (heights, false);
    heights.addSeparator();
    juce::PopupMenu allHeights;
    addHeights (allHeights, true);
    heights.addSubMenu ("Alle Spuren dieser Art", allHeights);
    menu.addSubMenu (utf8 ("Spurhöhe"), heights);

    if (const auto* track = session.getSong().findTrack (trackID); track != nullptr && track->role == Track::Role::track)
    {
        const auto current = track->output;
        const auto route = [this] (juce::int64 group)
        {
            session.edit ([=, id = trackID] (Song& s)
            {
                if (auto* t = s.findTrack (id))
                    t->output = group;

                s.gatherGroups();
            });
        };
        groups.addItem ("Keine", idle, current == 0, [route] { route (0); });

        for (const auto& t : session.getSong().tracks)
            if (t.role == Track::Role::group)
                groups.addItem (t.name, idle, current == t.id, [route, group = t.id] { route (group); });

        groups.addSeparator();
        groups.addItem ("Neue Gruppe", idle, false, [this]
        {
            session.edit ([id = trackID] (Song& s)
            {
                const auto group = s.addTrack ("Gruppe", Track::Role::group).id;
                s.moveTrack (group, id, 0); // where the track was
                s.moveTrack (id, 0, group);
            });
        });
        menu.addSubMenu ("In Gruppe", groups);

        if (track->instrument.type == Instrument::Type::drums)
            menu.addSubMenu (utf8 ("Einzelausgänge für Pads"), getPadChannelMenu (session, trackID), idle);
    }

    if (addPresetsTo)
        addPresetsTo (menu);

    std::set<juce::int64> warm, frozen;

    for (const auto& t : session.getSong().tracks)
        if (t.id == trackID || (isGroup && t.output == trackID))
        {
            if (t.isFrozen())
                frozen.insert (t.id);
            else if (! t.isBus() && ! (t.clips.empty() && t.noteClips.empty()))
                warm.insert (t.id);
        }

    if (! isPads && (frozen.empty() || ! warm.empty()))
        menu.addItem (isGroup ? "Alle Spuren einfrieren" : "Einfrieren", idle && ! warm.empty(), false, [this, warm] { if (onFreeze) onFreeze (warm); });

    if (! frozen.empty())
        menu.addItem (utf8 (isGroup ? "Einfrieren für alle Spuren aufheben" : "Einfrieren aufheben"), idle, false, [this, frozen] { session.thaw (frozen); });

    menu.addItem ("Nach oben", idle, false, [this] { session.edit ([id = trackID] (Song& s) { s.stepTrack (id, -1); }); });
    menu.addItem ("Nach unten", idle, false, [this] { session.edit ([id = trackID] (Song& s) { s.stepTrack (id, 1); }); });
    menu.addSeparator();
    menu.addItem (utf8 (isGroup ? "Gruppe auflösen (Spuren bleiben erhalten)" : isPads ? "Kanal auflösen (Pads bleiben erhalten)" : "Spur löschen"), idle, false, [this]
    {
        const auto id = trackID; // the edit may delete this header
        session.edit ([id] (Song& s) { s.removeTrack (id); });
    });

    if (isGroup)
        menu.addItem (utf8 ("Gruppe mit allen Spuren löschen"), idle, false, [this]
        {
            session.edit ([id = trackID] (Song& s)
            {
                std::vector<juce::int64> members;

                for (const auto& t : s.tracks)
                    if (t.output == id)
                        members.push_back (t.id);

                for (const auto member : members)
                    s.removeTrack (member);

                s.removeTrack (id);
            });
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
}

int TrackHeader::getMainHeight (const Track& track, bool withChannel)
{
    if (track.height > 0)
        return juce::jlimit (smallest, highest, track.height);

    // A channel grows with its plugins.
    const int usual = track.role == Track::Role::track && ! track.isInstrument() ? audioHeight : usualHeight;
    return withChannel ? juce::jmax (usual, (int) track.inserts.size() * pluginHeight + plusHeight + faderHeight + 14) : usual;
}

int TrackHeader::getMainHeight() const
{
    const auto* track = session.getSong().findTrack (trackID);
    return track != nullptr ? getMainHeight (*track, isWide()) : usualHeight;
}

void TrackHeader::setTrackHeight (int height, bool all)
{
    session.edit ([=, id = trackID] (Song& song)
    {
        const auto* chosen = song.findTrack (id);

        if (chosen == nullptr)
            return;

        const bool audio = ! chosen->isInstrument();
        const auto role = chosen->role;

        for (auto& track : song.tracks)
            if (track.id == id || (all && track.role == role && track.isInstrument() != audio))
                track.height = height > 0 ? juce::jlimit (smallest, highest, height) : 0;
    }, "height" + juce::String (trackID));
}

bool TrackHeader::isOnEdge (const juce::MouseEvent& e) const
{
    return e.eventComponent == this && std::abs (e.getMouseDownY() - getMainHeight()) <= 6 && trackID != Song::masterID;
}

void TrackHeader::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (e.eventComponent == this && std::abs (e.y - getMainHeight()) <= 6 ? juce::MouseCursor::UpDownResizeCursor
                  : e.eventComponent == this && trackID != Song::masterID && e.y < getMainHeight() ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);

    if (const bool lit = trackID != Song::masterID && e.getEventRelativeTo (this).y < getMainHeight(); std::exchange (gripLit, lit) != lit)
        repaint (gripArea);
}

void TrackHeader::mouseExit (const juce::MouseEvent&)
{
    if (std::exchange (gripLit, false))
        repaint (gripArea);
}

juce::String TrackHeader::getTooltip()
{
    return gripArea.contains (getMouseXYRelative()) ? utf8 ("Ziehen, um die Spur zu verschieben") : juce::String();
}

void TrackHeader::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (isOnEdge (e))
    {
        session.finishGesture();
        setTrackHeight (0, e.mods.isShiftDown());
        session.finishGesture();
    }
}

void TrackHeader::mouseDown (const juce::MouseEvent& e)
{
    if (isOnEdge (e) && ! e.mods.isPopupMenu())
    {
        session.finishGesture();
        resizing = true;
        heightBefore = getMainHeight();
        return;
    }

    if (onSelect)
        onSelect();

    if (const int take = e.eventComponent == this && e.y >= getMainHeight() ? (e.y - getMainHeight()) / takeHeight : -1; take >= 0)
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

void TrackHeader::mouseDrag (const juce::MouseEvent& e)
{
    if (resizing)
    {
        if (std::abs (e.getDistanceFromDragStartY()) > 2)
            setTrackHeight (juce::jlimit (smallest, highest, heightBefore + e.getDistanceFromDragStartY()), e.mods.isShiftDown());

        return;
    }

    if (trackID == Song::masterID || session.isRecording() || e.mods.isPopupMenu() || (e.eventComponent == this && e.getMouseDownY() >= getMainHeight()) || name.isBeingEdited())
        return;

    if (! dragging && std::abs (e.getDistanceFromDragStartY()) > 5)
    {
        dragging = true;
        beginDragAutoRepeat (40); // scrolls on while the mouse rests at the edge
    }

    if (dragging && onDrag)
        onDrag (e);
}

void TrackHeader::mouseUp (const juce::MouseEvent&)
{
    if (std::exchange (resizing, false))
    {
        session.finishGesture();
        return;
    }

    if (std::exchange (dragging, false))
        if (const auto drop = onDrop) // may delete this header
            drop();
}

void TrackHeader::FoldButton::paintButton (juce::Graphics& g, bool isOver, bool)
{
    const auto area = getLocalBounds().toFloat().withSizeKeepingCentre (9.0f, 9.0f);
    juce::Path triangle;

    if (getToggleState()) // folded
        triangle.addTriangle (area.getX() + 1.0f, area.getY(), area.getRight(), area.getCentreY(), area.getX() + 1.0f, area.getBottom());
    else
        triangle.addTriangle (area.getX(), area.getY() + 1.0f, area.getRight(), area.getY() + 1.0f, area.getCentreX(), area.getBottom());

    g.setColour (isOver ? Colours::text : Colours::accent);
    g.fillPath (triangle);
}

void TrackHeader::paint (juce::Graphics& g)
{
    g.fillAll (selected ? Colours::panel.brighter (0.08f) : Colours::panel);

    const int left = level * (indent - 4);

    if (left > 0)
    {
        g.setColour (Colours::background);
        g.fillRect (0, 0, left, getHeight());
    }

    if (colour > 0)
    {
        g.setColour (Colours::forTrack (colour));
        g.fillRect (left, 0, 5, getHeight() - 1);
    }

    if (selected)
    {
        g.setColour (Colours::accent);
        g.fillRect (left + (colour > 0 ? 5 : 0), 0, colour > 0 ? 2 : 3, getHeight());
    }

    g.setColour (Colours::line);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    meter.paint (g, plain ? juce::Rectangle<int>() : meterArea);

    // Under the button, which has no colour of its own
    if (remove.isVisible())
    {
        const auto cross = remove.getBounds().toFloat().withSizeKeepingCentre (8.0f, 8.0f);
        g.setColour (Colours::text.withAlpha (0.75f));
        g.drawLine ({ cross.getTopLeft(), cross.getBottomRight() }, 1.4f);
        g.drawLine ({ cross.getBottomLeft(), cross.getTopRight() }, 1.4f);
    }

    g.setColour (gripArea.isEmpty() ? juce::Colours::transparentBlack : gripLit ? Colours::text : Colours::dim);
    const int gripRows = gripArea.getHeight() > 50 ? 6 : 3;

    for (int column = 0; column < 2; ++column)
        for (int row = 0; row < gripRows; ++row)
            g.fillRect (gripArea.getX() + 1 + column * 4, gripArea.getCentreY() - gripRows * 2 + 1 + row * 4, 2, 2);

    const auto* track = session.getSong().findTrack (trackID);

    if (track == nullptr || getHeight() <= getMainHeight())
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

void TrackHeader::setPlain (bool shouldBePlain)
{
    if (std::exchange (plain, shouldBePlain) == shouldBePlain)
        return;

    for (auto* component : std::initializer_list<juce::Component*> { &mute, &solo, &automation, &volume, &pan })
        component->setVisible (! plain);

    refresh (selected);
    resized();
}

void TrackHeader::Fader::paint (juce::Graphics& g)
{
    if (! hasCap)
    {
        Slider::paint (g);
        return;
    }

    const int middle = getHeight() / 2;
    g.setColour (Colours::lane);
    g.fillRoundedRectangle (juce::Rectangle<int> (4, middle - 2, getWidth() - 8, 4).toFloat(), 2.0f);

    const auto cap = juce::Rectangle<int> (20, juce::jmin (28, getHeight())).withCentre ({ (int) getPositionOfValue (getValue()), middle }).toFloat();
    const auto shade = isEnabled() ? Colours::accent : Colours::outline;
    g.setGradientFill (juce::ColourGradient::horizontal (shade.brighter (isMouseOverOrDragging() ? 0.35f : 0.15f), cap.getX(), shade.darker (0.45f), cap.getRight()));
    g.fillRoundedRectangle (cap, 3.0f);
    g.setColour (Colours::lane);
    g.drawRoundedRectangle (cap, 3.0f, 1.0f);
    g.fillRect (cap.withSizeKeepingCentre (2.0f, cap.getHeight() - 4.0f));
}

void TrackHeader::setStrip (std::unique_ptr<InsertStrip> newStrip)
{
    strip = std::move (newStrip);
    decibels.setFont (juce::FontOptions (11.5f));
    decibels.setColour (juce::Label::textColourId, Colours::dim);
    decibels.setBorderSize ({});
    decibels.setJustificationType (juce::Justification::centredRight);
    decibels.setInterceptsMouseClicks (false, false);
    addChildComponent (decibels);

    if (strip != nullptr)
        addAndMakeVisible (*strip);

    resized();
}

/** The channel of the mixer turned on its side: the plugins above, below them switches, level, fader with its meter, and pan. */
void TrackHeader::placeWide()
{
    const int height = getMainHeight();
    const bool low = height < lowest;
    auto area = getLocalBounds().withHeight (height).reduced (8, 5);
    area.removeFromBottom (1);
    area.removeFromLeft (level * (indent - 4));
    gripArea = area.removeFromLeft (grip);

    auto left = area.removeFromLeft (132 - level * (indent - 4));
    area.removeFromLeft (8);
    auto top = left.removeFromTop (22);
    remove.setBounds (top.removeFromRight (20));

    if (fold.isVisible())
        fold.setBounds (top.removeFromLeft (18));

    name.setBounds (top);
    left.removeFromTop (2);
    input.setBounds (left.getHeight() >= 20 ? left.removeFromTop (20) : juce::Rectangle<int>());
    left.removeFromTop (3);
    auto more = left.getHeight() >= 20 ? left.removeFromTop (20) : juce::Rectangle<int>();
    automation.setBounds (more.removeFromLeft (30));
    more.removeFromLeft (3);
    takes.setBounds (more.removeFromLeft (30));

    // A low one has room for one line only.
    if (low)
    {
        strip->setBounds (area.removeFromRight (120).withHeight (22));
        area.removeFromRight (6);
    }
    else
    {
        auto chain = area;
        area = chain.removeFromBottom (faderHeight);
        chain.removeFromBottom (3);
        strip->setBounds (chain);
    }

    auto buttons = area.removeFromLeft (84).withSizeKeepingCentre (84, 22);

    for (auto* button : { &arm, &mute, &solo })
    {
        button->setBounds (buttons.removeFromLeft (26)); // without one to record its place stays empty
        buttons.removeFromLeft (3);
    }

    decibels.setBounds (low ? juce::Rectangle<int>() : area.removeFromLeft (50));
    area.removeFromLeft (4);
    pan.setBounds (low ? juce::Rectangle<int>() : area.removeFromRight (50));
    area.removeFromRight (low ? 0 : 4);
    meterArea = area.removeFromBottom (low ? 7 : 10).withTrimmedLeft (6).withTrimmedRight (6);
    area.removeFromBottom (2);
    volume.setBounds (area);
}

void TrackHeader::resized()
{
    if (strip != nullptr)
        strip->setVisible (isWide());

    decibels.setVisible (isWide());
    volume.hasCap = isWide();
    name.setFont (juce::FontOptions (isWide() ? 13.5f : 15.0f, isWide() ? juce::Font::bold : juce::Font::plain));

    if (isWide())
    {
        placeWide();
        return;
    }

    const int height = getMainHeight();
    auto area = getLocalBounds().withHeight (juce::jmin (height, usualHeight)).reduced (8, 5);

    area.removeFromLeft (level * (indent - 4));

    area.removeFromBottom (1);

    gripArea = trackID != Song::masterID ? area.removeFromLeft (grip) : juce::Rectangle<int>();
    auto top = area.removeFromTop (22);
    remove.setBounds (top.removeFromRight (20));
    top.removeFromRight (2);

    if (! plain)
    {
        arm.setBounds (top.removeFromRight (26));

        for (auto* button : { &solo, &mute, &automation })
        {
            top.removeFromRight (3);
            button->setBounds (top.removeFromRight (26));
        }
    }

    if (takes.isVisible())
    {
        top.removeFromRight (3);
        takes.setBounds (top.removeFromRight (30));
    }

    if (fold.isVisible())
        fold.setBounds (top.removeFromLeft (18));

    name.setBounds (top);

    area.removeFromTop (3);
    meterArea = area.removeFromBottom (9);
    area.removeFromBottom (3);

    // A plain one has room for the input.
    if (plain)
    {
        input.setBounds (height < 72 ? juce::Rectangle<int>() : area.withSizeKeepingCentre (area.getWidth(), 20));
        return;
    }

    // A low one only has its name, the buttons and the meter.
    if (height < 72)
        area = {};

    input.setBounds (area.removeFromRight (64).withSizeKeepingCentre (juce::jmin (64, area.getWidth() + 64), area.isEmpty() ? 0 : 20));
    pan.setBounds (area.removeFromRight (62));
    volume.setBounds (area);
}
