// The windows on the work area of the MainComponent and the bars around it.

#include "MainComponent.h"

MainComponent::Divider::Divider()   { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }

void MainComponent::Divider::paint (juce::Graphics& g)
{
    g.setColour (isMouseOverOrDragging() ? Colours::text : Colours::outline);
    g.fillRoundedRectangle (getLocalBounds().withSizeKeepingCentre (60, 3).toFloat(), 1.5f);
}

void MainComponent::setUpWorkspace()
{
    addChildComponent (workspace);
    workspace.add ("tracks", "Spuren", { &clipTools, &arrange, &flow }, { 420, 174 }, [this] (juce::Rectangle<int> area)
    {
        if (flow.isVisible())
        {
            flow.setBounds (area.removeFromBottom (76));
            area.removeFromBottom (8);
        }

        clipTools.setBounds (area.removeFromTop (ClipToolbar::height));
        arrange.setBounds (area);
    });
    workspace.add ("roll", "Piano Roll", { &patternEditor }, { 340, 240 });
    workspace.add ("pads", "Instrument", { &instrumentPanel }, { 260, 250 });
    workspace.add ("channels", "Mixer", { &mixStage, &mixer }, { 200, 230 }, [this] (juce::Rectangle<int> area)
    {
        mixStage.setBounds (area.removeFromTop (mixStage.getIdealHeight()));
        area.removeFromTop (6);
        mixer.setBounds (area);
    });
    workspace.add ("slots", "Plugins und Sends", { &mixer.getSlots() }, { 180, 160 });
    workspace.add ("browser", "Browser", { &browser }, { 220, 180 });
    workspace.add ("spectrum", "Audio-Editor", { &audioEditor }, { 622, 260 });
    workspace.add ("overview", utf8 ("Songübersicht"), { &overview }, { 220, 70 });

    auto layout = Layout::fromString (settings.getValue ("windows"), workspace.getWindows());
    workspace.setLayout (layout.isEmpty() ? Layout::getUsual() : std::move (layout));
    workspace.onChange = [this]
    {
        settings.setValue ("windows", workspace.getLayout().toString());
        updateStage();

        if (! hasKeyboardFocus (true))
            grabKeyboardFocus(); // the keys still work after a window was closed
    };
    workspace.onArranged = [this]
    {
        settings.setValue ("windows", workspace.getLayout().toString());
        updateStage();
    };

    for (size_t i = 0; i < elements.size(); ++i)
    {
        const auto& [id, name, action, tip] = elements[i];
        auto& button = elementButtons[i];
        Stage::setUp (button, name, {}, [this, window = juce::String (id)] { workspace.toggle (window); });
        Shortcuts::get().setTip (button, utf8 (tip), action);
        addChildComponent (button);
    }

    Stage::setUp (layoutButton, "Ansicht", utf8 ("Weitere Fenster, Fenster anordnen, Ansichten speichern und laden"), [this]
    {
        makeLayoutMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (layoutButton).withDeletionCheck (*this));
    });
    Stage::setUp (optionsButton, "Optionen", utf8 ("Raster, Tastatur als MIDI, Groove, Lyrics, MIDI-Controller"), [this] { showOptions(); });
    addChildComponent (layoutButton);
    addChildComponent (optionsButton);
}

void MainComponent::showPanel (const juce::String& id, bool shouldShow)
{
    if (! classic && (! shouldShow || ! workspace.shows (id) || workspace.getLayout().isCovered (id)))
        workspace.show (id, shouldShow);
}

void MainComponent::openFromSong (juce::int64 trackID, juce::int64 clipID)
{
    const auto* track = session.getSong().findTrack (trackID);

    if (track == nullptr)
        return;

    const bool instrument = track->isInstrument(), bus = track->isBus();
    arrange.select (trackID, clipID);

    if (classic)
        return;

    showPanel (instrument ? "roll" : bus ? "channels" : "spectrum", true);
}

void MainComponent::setClassic (bool shouldBeClassic)
{
    if (std::exchange (classic, shouldBeClassic) == shouldBeClassic)
        return;

    if (classic)
        workspace.release (*this);
    else
        workspace.takeBack();

    updateStage();
    updateDock();
    resized();
}

void MainComponent::startClassic()
{
    openInstruments.clear();
    setClassic (true);
    updateDock();
}

void MainComponent::updateStage()
{
    const auto selected = arrange.getSelectedTrack(), clip = arrange.getSelectedClip();
    const auto shows = [this] (const char* window) { return ! classic && workspace.shows (window); };

    if (const auto* track = session.getSong().findTrack (selected); track != nullptr && track->isInstrument())
        notesTrack = selected;

    for (const auto& [component, visible] : std::initializer_list<std::pair<juce::Component*, bool>> {
             { &workspace, ! classic },         { &layoutButton, ! classic },       { &optionsButton, ! classic },
             { &overview, shows ("overview") }, { &mixStage, shows ("channels") },  { &mixer.getSlots(), shows ("slots") },
             { &arrange, classic || shows ("tracks") }, { &clipTools, classic || shows ("tracks") },
             { &dockButton, classic },          { &mixerButton, classic },          { &browserButton, classic },        { &typingButton, classic },
             { &snapButton, false },            { &pocketButton, classic },         { &lyricsButton, classic },         { &monitorButton, false },
             { &punchButton, false },           { &countInButton, false } }) // in the menu for recording
        component->setVisible (visible);

    for (size_t i = 0; i < elements.size(); ++i)
    {
        elementButtons[i].setVisible (! classic);
        elementButtons[i].setToggleState (shows (elements[i].id), juce::dontSendNotification);

        // The channels of the mixer have the plugins, so this window does not show them a second time.
        if (juce::String (elements[i].id) == "slots")
            elementButtons[i].setButtonText (shows ("channels") ? "Sends" : elements[i].name);
    }

    // The mixer has the fader of each track and of the master, so they are not shown twice.
    hideDoubles (shows ("channels") || (classic && mixerButton.getToggleState()));

    audioEditor.setClosable (classic);

    if (classic)
    {
        browser.setVisible (browserButton.getToggleState());
        return;
    }

    dockDivider.setVisible (false);
    browserButton.setToggleState (shows ("browser"), juce::dontSendNotification);
    browser.setVisible (shows ("browser"));
    overview.setSelectedTrack (selected);

    // The last clip that was picked stays until there is another one.
    const auto& tracks = session.getSong().tracks;

    if (std::any_of (tracks.begin(), tracks.end(), [clip] (const auto& t) { return std::any_of (t.clips.begin(), t.clips.end(), [clip] (const auto& c) { return c.id == clip; }); }))
        audioEditor.setTarget (clip);

    audioEditor.setVisible (shows ("spectrum"));
    mixer.setDesk (true);
    mixer.setSlotsShowPlugins (! shows ("channels"));
    workspace.setTitle ("slots", shows ("channels") ? "Sends und Ausgang" : "Plugins und Sends");
    mixer.setVisible (shows ("channels"));
    updateNotes();
    resized();
}

juce::int64 MainComponent::findPatternOf (juce::int64 trackID) const
{
    const bool selected = trackID == arrange.getSelectedTrack();

    if (classic)
        return arrange.getCurrentPattern();

    const auto& song = session.getSong();
    const auto* track = song.findTrack (trackID);

    if (track == nullptr)
        return 0;

    const double beat = song.toBeats (juce::jmax (0.0, engine.getPositionSeconds()));
    const auto open = patternEditor.getClipID(), here = selected ? arrange.getCurrentPattern() : Stage::findPattern (*track, 0, beat);
    const auto& clips = track->noteClips;
    const bool exists = std::any_of (clips.begin(), clips.end(), [open] (const auto& clip) { return clip.id == open; });

    // What is open stays open while another track is selected. Only playing goes on to the next pattern.
    if (exists && ! selected && ! engine.isPlaying())
        return open;

    if (here != 0 || session.isRecording() || clips.empty())
        return here;

    // Nothing at the playhead: the last one stays, or the nearest. A double click in the lane makes a new one elsewhere.
    const auto distance = [beat] (const NoteClip& clip) { return beat < clip.start ? clip.start - beat : beat - clip.end; };
    return exists ? open : std::min_element (clips.begin(), clips.end(), [&] (const auto& a, const auto& b) { return distance (a) < distance (b); })->id;
}

void MainComponent::playOn (juce::int64 trackID)
{
    // Pads and piano roll stay with their track while a voice is selected.
    if (! session.isRecording())
        engine.setLiveTrack (trackID);
}

void MainComponent::hideDoubles (bool showsMixer)
{
    arrange.setPlainHeaders (showsMixer);
    volumeLabel.setVisible (! showsMixer);
    volume.setVisible (! showsMixer);
}

void MainComponent::updateNotes()
{
    // The last instrument that was selected, otherwise the first there is
    const auto& song = session.getSong();
    const auto* track = song.findTrack (notesTrack);

    if (track == nullptr || ! track->isInstrument())
    {
        const auto first = std::find_if (song.tracks.begin(), song.tracks.end(), [] (const Track& t) { return t.isInstrument(); });
        track = first != song.tracks.end() ? &*first : nullptr;
        notesTrack = track != nullptr ? track->id : 0;
    }

    const bool roll = workspace.shows ("roll"), pads = workspace.shows ("pads");
    patternEditor.setVisible (roll);
    instrumentPanel.setVisible (pads);
    const auto name = track != nullptr ? "  -  " + track->name : juce::String();
    workspace.setTitle ("roll", "Piano Roll" + name);
    const auto kind = track == nullptr ? juce::String ("Instrument") : getKindName (track->instrument.type);
    workspace.setTitle ("pads", track != nullptr && track->name == kind ? kind : kind + name);

    if (roll)
        patternEditor.setTarget (notesTrack, findPatternOf (notesTrack));

    if (pads)
        instrumentPanel.setTrack (notesTrack);

    arrange.setOpenInstrument (pads ? notesTrack : 0);
}

void MainComponent::openInstrument (juce::int64 trackID)
{
    if (! classic)
    {
        arrange.select (trackID, 0);
        workspace.show ("pads", true);
        return;
    }

    if (instrumentPanel.isVisible() && instrumentPanel.getTrackID() == trackID)
        openInstruments.erase (trackID);
    else
        openInstruments.insert (trackID);

    openNotes (trackID);
}

void MainComponent::openNotes (juce::int64 trackID)
{
    if (! classic)
    {
        openInstrument (trackID);
        return;
    }

    // The pattern that is open stays open if it is the same track.
    if (arrange.getSelectedTrack() != trackID)
        arrange.select (trackID, 0);

    if (dockButton.getToggleState())
        updateDock();
    else
        dockButton.triggerClick();
}

static void addToggle (juce::PopupMenu& menu, const char* name, Action action, juce::TextButton& button)
{
    menu.addItem (Shortcuts::get().label (utf8 (name), action), button.isEnabled(), button.getToggleState(), [&button] { button.triggerClick(); });
}

void MainComponent::showRecordMenu()
{
    juce::PopupMenu menu, preRoll;
    const auto& keys = Shortcuts::get();
    const auto add = [&] (const char* name, Action action, juce::TextButton& button) { addToggle (menu, name, action, button); };
    add ("Vorzähler", Action::countIn, countInButton);
    add ("Punch", Action::punch, punchButton);
    add ("Monitoring", Action::monitor, monitorButton);
    menu.addItem (keys.label ("Retake", Action::again), [this] { punchAgain(); });
    menu.addItem (keys.label ("Letzte 30 s sichern", Action::keepInput), ! session.isRecording(), false, [this] { keepLastInput(); });

    for (const int bars : { 1, 2, 4 })
        preRoll.addItem (juce::String (bars) + (bars == 1 ? " Takt" : " Takte"), true, settings.getIntValue ("runUpBars", 2) == bars, [this, bars] { settings.setValue ("runUpBars", bars); });

    menu.addSubMenu (utf8 ("Pre-Roll für Retake"), preRoll);
    menu.addItem (keys.label ("Pegel, Latenz und Raum...", Action::recordPanel), [this] { showRecordPanel(); });
    menu.addSeparator();
    menu.addItem (utf8 ("Audiogerät..."), ! session.isRecording(), false, [this] { showDeviceSettings(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (recordMenuButton).withDeletionCheck (*this));
}

void MainComponent::showOptions()
{
    juce::PopupMenu menu;
    const auto& keys = Shortcuts::get();
    addToggle (menu, "Raster", Action::snap, snapButton);
    addToggle (menu, "Tastatur als MIDI", Action::typing, typingButton);
    menu.addItem (keys.label ("Groove...", Action::pocket), [this] { showPocket(); });
    menu.addItem (keys.label ("Lyrics...", Action::lyrics), [this] { showLyrics(); });
    menu.addSeparator();
    menu.addItem (keys.label ("MIDI-Controller...", Action::controllers), [this] { showControllers(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (optionsButton).withDeletionCheck (*this));
}

void MainComponent::placeStage (juce::Rectangle<int> area)
{
    auto top = area.removeFromTop (30);
    const auto place = [] (juce::Rectangle<int>& row, juce::Component& component, int width, int gap = 5)
    {
        component.setBounds (row.removeFromLeft (width));
        row.removeFromLeft (gap);
    };

    // Above what belongs to the project and to playing it, below what is on the work area
    place (top, fileButton, 62, 16);
    place (top, startButton, 34);
    place (top, playButton, 66);
    place (top, recordButton, 88, 1);
    place (top, recordMenuButton, 24, 12);
    place (top, timeLabel, 212, 8);
    place (top, tempo, 108, 0);
    place (top, tempoLabel, 42, 4);
    place (top, metre, 64, 16);
    place (top, metronomeButton, 80);
    place (top, loopButton, 56);
    place (top, optionsButton, 80);
    redoButton.setBounds (top.removeFromRight (54));
    top.removeFromRight (5);
    undoButton.setBounds (top.removeFromRight (54));

    area.removeFromTop (8);
    auto info = area.removeFromBottom (20);
    clipLabel.setBounds (info.removeFromRight (juce::jmin (470, info.getWidth() / 2)));
    statusLabel.setBounds (info);
    area.removeFromBottom (3);

    auto bottom = area.removeFromBottom (28);
    place (bottom, addTrackButton, 74, 16);

    for (auto& button : elementButtons)
        place (bottom, button, 86, 4);

    bottom.removeFromLeft (12);
    place (bottom, layoutButton, 74, 24);

    if (volume.isVisible())
    {
        auto master = bottom.removeFromRight (juce::jmin (500, bottom.getWidth()));
        volumeLabel.setBounds (master.removeFromLeft (60));
        volume.setBounds (master.removeFromLeft (230));
        master.removeFromLeft (12);
        meterArea = master.withSizeKeepingCentre (master.getWidth(), 14);
    }
    else
        meterArea = {};

    area.removeFromBottom (8);

    // It keeps a size while it is hidden: a project that is opened meanwhile gets a zoom that fits.
    if (! arrange.isVisible())
        arrange.setBounds (area.withPosition (0, 0));

    if (workspace.getBounds() == area)
        workspace.refresh();
    else
        workspace.setBounds (area);
}
