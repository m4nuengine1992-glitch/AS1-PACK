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

void LevelMeter::paintLamps (juce::Graphics& g, juce::Rectangle<int> area) const
{
    g.setColour (juce::Colour (0xff0a0c0d));
    g.fillRoundedRectangle (area.expanded (3, 2).toFloat(), 2.5f);
    g.setColour (Colours::text.withAlpha (0.14f)); // the lower edge catches the light
    g.drawHorizontalLine (area.getBottom() + 2, (float) area.getX() - 1.0f, (float) area.getRight() + 1.0f);

    const int barHeight = juce::jmax (1, (area.getHeight() - 1) / 2), step = 5, count = area.getWidth() / step;

    for (const auto level : levels)
    {
        const auto bar = area.removeFromTop (barHeight);
        area.removeFromTop (1);
        const float dB = juce::Decibels::gainToDecibels (level, -60.0f);

        for (int i = 0; i < count; ++i)
        {
            const float at = -60.0f + 60.0f * (float) i / (float) count;
            const auto colour = i >= count - 1 ? Colours::red : at >= -6.0f ? Colours::text : Colours::wave.withMultipliedBrightness (0.85f);
            g.setColour (colour.withMultipliedAlpha (dB > at && level > 0.0f ? 1.0f : 0.11f));
            g.fillRect (bar.getX() + i * step, bar.getY(), step - 1, barHeight);
        }
    }
}

SwitchLook::SwitchLook()
{
    setColour (juce::TextButton::textColourOffId, Colours::text);
    setColour (juce::TextButton::textColourOnId, Colours::text);

    // Everything else as it is elsewhere
    const auto& usual = juce::Desktop::getInstance().getDefaultLookAndFeel();

    for (const int id : { (int) juce::Slider::textBoxTextColourId, (int) juce::Slider::textBoxBackgroundColourId, (int) juce::Slider::textBoxOutlineColourId, (int) juce::Slider::textBoxHighlightColourId,
                          (int) juce::BubbleComponent::backgroundColourId, (int) juce::BubbleComponent::outlineColourId, (int) juce::TooltipWindow::textColourId,
                          (int) juce::TextEditor::backgroundColourId, (int) juce::TextEditor::textColourId, (int) juce::TextEditor::highlightColourId, (int) juce::TextEditor::highlightedTextColourId, (int) juce::TextEditor::focusedOutlineColourId })
        setColour (id, usual.findColour (id));
}

int SwitchLook::getSliderThumbRadius (juce::Slider& slider)
{
    // Half a cap, so that none is cut off at the end of its way
    return juce::jmin (slider.getWidth(), slider.getHeight()) < 26 ? 8 : 17;
}

void SwitchLook::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&, bool isOver, bool isDown)
{
    const auto area = button.getLocalBounds().toFloat().reduced (0.5f).withTrimmedBottom (1.0f);
    const bool on = button.getToggleState(), pressed = on || isDown;
    const auto steel = juce::Colour (0xff616b72).brighter (isOver ? 0.12f : 0.0f).withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.5f);
    const auto top = on ? button.findColour (juce::TextButton::buttonOnColourId).darker (0.15f) : steel.brighter (0.18f), bottom = on ? button.findColour (juce::TextButton::buttonOnColourId).brighter (0.12f) : steel.darker (0.55f);

    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillRoundedRectangle (area.translated (0.0f, 1.0f), 3.5f);
    g.setGradientFill (juce::ColourGradient::vertical (pressed && ! on ? bottom : top, area.getY(), pressed && ! on ? top : bottom, area.getBottom()));
    g.fillRoundedRectangle (area, 3.5f);
    g.setColour (juce::Colour (0xff0b0d0e));
    g.drawRoundedRectangle (area, 3.5f, 1.0f);

    if (! pressed)
    {
        g.setColour (juce::Colours::white.withAlpha (0.16f));
        g.drawHorizontalLine ((int) area.getY() + 1, area.getX() + 3.0f, area.getRight() - 3.0f);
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
    const auto inputBefore = input.getButtonText();
    input.setButtonText (track->isFrozen() ? juce::String ("Eingefroren")
                       : track->role == Track::Role::group ? juce::String ("Gruppe")
                       : track->role == Track::Role::pads ? juce::String ("Pads")
                       : track->role == Track::Role::effect ? juce::String ("Effekt")
                       : track->role == Track::Role::master ? juce::String ("Master")
                       : track->isInstrument() ? getKindName (track->instrument.type)
                       : track->inputRight >= 0 ? "Ein " + juce::String (track->inputLeft + 1) + "/" + juce::String (track->inputRight + 1)
                                                : "Ein " + juce::String (track->inputLeft + 1));

    if (input.getButtonText() != inputBefore)
        resized(); // as wide as its text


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
    return track.height > 0 ? juce::jlimit (smallest, highest, track.height)
         : track.role == Track::Role::track && ! track.isInstrument() ? (withChannel ? channelHeight : audioHeight) : usualHeight;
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

    if (isWide())
    {
        // A plate of brushed steel, lit from above
        static const auto brushed = []
        {
            juce::Image image (juce::Image::ARGB, 512, 128, true);
            juce::Random random (7);

            for (int y = 0; y < image.getHeight(); ++y)
                for (int x = 0; x < image.getWidth();)
                {
                    const int end = juce::jmin (image.getWidth(), x + 40 + random.nextInt (260));
                    const float shade = random.nextFloat() * 0.035f;
                    const auto line = (random.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (shade);

                    while (x < end)
                        image.setPixelAt (x++, y, line);
                }

            return image;
        }();
        const int height = getMainHeight();
        const auto plate = juce::Rectangle<int> (getWidth(), height - 1);
        const auto steel = selected ? juce::Colour (0xff56616a) : juce::Colour (0xff414b51);
        g.setGradientFill (juce::ColourGradient::vertical (steel.brighter (0.10f), 0.0f, steel.darker (0.28f), (float) height));
        g.fillRect (plate);
        g.setTiledImageFill (brushed, 0, 0, 1.0f);
        g.fillRect (plate);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.fillRect (plate.withHeight (1));
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillRect (plate.withTop (height - 3));
    }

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

    if (isWide())
        meter.paintLamps (g, meterArea);
    else
        meter.paint (g, plain ? juce::Rectangle<int>() : meterArea);

    if (isWide() && ! pan.getBounds().isEmpty())
    {
        g.setFont (juce::FontOptions (10.0f));
        g.setColour (Colours::dim);

        for (const int dB : { 6, 0, -6, -12, -24, -60 })
            g.drawText (dB == -60 ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")) : juce::String (std::abs (dB)),
                        volume.getX() + (int) volume.getPositionOfValue (dB) - 12, volume.getBottom(), 24, 11, juce::Justification::centred, false);
    }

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

void MetalFader::paint (juce::Graphics& g)
{
    if (! metal)
    {
        Slider::paint (g);
        return;
    }

    // Drawn lying. An upright one is the same turned to the left.
    const juce::Graphics::ScopedSaveState state (g);
    const bool upright = isVertical();
    const int depth = upright ? getWidth() : getHeight(), middle = depth / 2;
    const bool small = depth < 26;

    if (upright)
        g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi).translated (0.0f, (float) getHeight()));

    const auto positionOf = [&] (double value) { const auto p = (float) getPositionOfValue (value); return upright ? (float) getHeight() - p : p; };

    // The slot is cut into the panel: dark, with light on its lower edge.
    const auto slot = juce::Rectangle<float>::leftTopRightBottom (positionOf (getMinimum()) - (small ? 6.0f : 13.0f), (float) middle - 3.0f, positionOf (getMaximum()) + (small ? 6.0f : 13.0f), (float) middle + 3.0f);
    g.setColour (juce::Colours::white.withAlpha (0.13f));
    g.fillRoundedRectangle (slot.translated (0.0f, 1.0f), 3.0f);
    g.setGradientFill (juce::ColourGradient::vertical (juce::Colour (0xff030404), slot.getY(), juce::Colour (0xff15181a), slot.getBottom()));
    g.fillRoundedRectangle (slot, 3.0f);

    if (! small)
        for (const int dB : { 6, 3, 0, -3, -6, -9, -12, -18, -24, -36, -60 })
        {
            g.setColour (Colours::text.withAlpha (dB == 0 ? 0.9f : 0.32f));
            g.fillRect (juce::roundToInt (positionOf (dB)), middle + 9, 1, dB % 6 == 0 ? 7 : 4);
            g.fillRect (juce::roundToInt (positionOf (dB)), middle - 9 - (dB % 6 == 0 ? 7 : 4), 1, dB % 6 == 0 ? 7 : 4);
        }

    const auto cap = juce::Rectangle<float> (small ? 13.0f : 30.0f, small ? (float) juce::jmin (18, depth - 2) : (float) juce::jmin (36, depth - 4)).withCentre ({ positionOf (getValue()), (float) middle });
    const auto steel = Colours::accent.withMultipliedBrightness (isEnabled() ? (isMouseOverOrDragging() ? 1.12f : 1.0f) : 0.55f);

    // Its shadow on the panel
    for (int i = 4; i > 0; --i)
    {
        g.setColour (juce::Colours::black.withAlpha (0.13f));
        g.fillRoundedRectangle (cap.translated (1.5f, 2.0f).expanded ((float) i * 0.8f), 4.0f);
    }

    // Two flanks and a hollow for the finger in between
    juce::ColourGradient body (steel.brighter (0.55f), cap.getX(), 0.0f, steel.darker (1.3f), cap.getRight(), 0.0f, false);
    body.addColour (0.10, steel.brighter (0.15f));
    body.addColour (0.30, steel.darker (0.25f));
    body.addColour (0.34, steel.darker (1.1f));
    body.addColour (0.50, steel.darker (0.45f));
    body.addColour (0.66, steel.brighter (0.35f));
    body.addColour (0.70, steel.brighter (0.05f));
    body.addColour (0.90, steel.darker (0.6f));
    g.setGradientFill (body);
    g.fillRoundedRectangle (cap, 2.5f);
    g.setColour (juce::Colours::white.withAlpha (0.28f));
    g.fillRect (cap.reduced (2.5f, 0.0f).withHeight (1.0f).translated (0.0f, 1.0f));
    g.setColour (juce::Colour (0xff08090a));
    g.drawRoundedRectangle (cap, 2.5f, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (isEnabled() ? 0.95f : 0.4f));
    g.fillRect (cap.withSizeKeepingCentre (small ? 1.5f : 2.0f, cap.getHeight() - 3.0f));
}

void TrackHeader::setStrip (std::unique_ptr<InsertStrip> newStrip)
{
    strip = std::move (newStrip);
    decibels.setFont (juce::FontOptions (11.5f));
    decibels.setColour (juce::Label::textColourId, Colours::dim);
    decibels.setBorderSize ({});
    decibels.setJustificationType (juce::Justification::centredLeft);
    decibels.setInterceptsMouseClicks (false, false);
    addChildComponent (decibels);

    if (strip != nullptr)
        addAndMakeVisible (*strip);

    resized();
}

/** A channel of the mixer that lies along its track: the buttons at the foot on the left, the pan upright next to them,
    and the fader with its meter over the rest. */
void TrackHeader::placeWide()
{
    const int height = getMainHeight();
    const bool low = height < usualHeight - 8;      // only one line
    const auto hidden = juce::Rectangle<int>();
    auto area = getLocalBounds().withHeight (height - 1).reduced (8, 5);
    area.removeFromLeft (level * (indent - 4));
    gripArea = area.removeFromLeft (grip);
    area = area.withSizeKeepingCentre (area.getWidth(), juce::jmin (area.getHeight(), channelHeight - 11)); // stays together on a high track

    auto left = area.removeFromLeft ((low ? 270 : 168) - level * (indent - 4));
    area.removeFromLeft (10);

    if (low)
    {
        auto line = left.removeFromRight (150).withSizeKeepingCentre (150, 22);

        for (auto* button : { &arm, &mute, &solo })
        {
            button->setBounds (line.removeFromLeft (24)); // without one to record its place stays empty
            line.removeFromLeft (3);
        }

        strip->setBounds (line);

        for (auto* component : std::initializer_list<juce::Component*> { &automation, &takes, &input, &pan, &decibels })
            component->setBounds (hidden);
    }
    else
    {
        pan.setBounds (left.removeFromRight (22));
        left.removeFromRight (4);

        // Two rows: R M and S A, next to them the input above the plugins
        const int rowHeight = 21;
        auto lower = left.removeFromBottom (rowHeight);
        left.removeFromBottom (2);
        auto upper = left.removeFromBottom (rowHeight);

        for (auto [row, first, second] : { std::tuple (&upper, &arm, &mute), std::tuple (&lower, &solo, &automation) })
        {
            first->setBounds (row->removeFromLeft (24));
            row->removeFromLeft (2);
            second->setBounds (row->removeFromLeft (24));
            row->removeFromLeft (4);
        }

        strip->setBounds (lower);

        if (takes.isVisible())
        {
            takes.setBounds (upper.removeFromRight (28));
            upper.removeFromRight (2);
        }

        const int needed = 16 + juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (12.6f)), input.getButtonText());
        input.setBounds (upper.withWidth (juce::jmin (needed, upper.getWidth())));
    }

    auto top = left.removeFromTop (low ? left.getHeight() : juce::jmin (22, left.getHeight()));
    remove.setBounds (top.removeFromRight (20).withSizeKeepingCentre (20, juce::jmin (22, top.getHeight())));

    if (fold.isVisible())
        fold.setBounds (top.removeFromLeft (18));

    name.setBounds (top);

    if (! low)
        decibels.setBounds (left.getHeight() >= 14 ? left.removeFromTop (16).withTrimmedLeft (5) : hidden);

    area = area.withSizeKeepingCentre (area.getWidth(), juce::jmin (area.getHeight(), 66));
    meterArea = area.removeFromBottom (low ? 7 : 11).withTrimmedLeft (4).withTrimmedRight (4);
    area.removeFromBottom (low ? 1 : 13); // for the scale
    volume.setBounds (area);
}

void TrackHeader::resized()
{
    if (strip != nullptr)
        strip->setVisible (isWide());

    decibels.setVisible (isWide());
    volume.metal = pan.metal = isWide();

    for (auto* component : std::initializer_list<juce::Component*> { &arm, &mute, &solo, &automation, &takes, &input, &volume, &pan, strip.get() })
        if (component != nullptr)
            component->setLookAndFeel (isWide() ? &*look : nullptr);

    pan.setSliderStyle (isWide() ? juce::Slider::LinearVertical : juce::Slider::LinearHorizontal);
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
