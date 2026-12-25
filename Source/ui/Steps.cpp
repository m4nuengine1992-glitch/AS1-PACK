// The steps of the work in the MainComponent: Song, Beat, Vocals and Mix, and what each of them shows.

#include "MainComponent.h"

void MainComponent::StepButton::paintButton (juce::Graphics& g, bool isOver, bool)
{
    const bool on = getToggleState();
    g.setColour (on ? juce::Colours::white : isOver ? Colours::text : Colours::dim);
    g.setFont (juce::FontOptions (21.0f, juce::Font::bold));
    g.drawText (getButtonText(), getLocalBounds().withTrimmedBottom (4), juce::Justification::centred, false);

    if (on || isOver)
    {
        g.setColour (on ? Colours::text : Colours::outline);
        g.fillRect (getLocalBounds().removeFromBottom (3).reduced (10, 0));
    }
}

MainComponent::Divider::Divider()   { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }

void MainComponent::Divider::paint (juce::Graphics& g)
{
    g.setColour (isMouseOverOrDragging() ? Colours::text : Colours::outline);
    g.fillRoundedRectangle (getLocalBounds().withSizeKeepingCentre (60, 3).toFloat(), 1.5f);
}

juce::int64 MainComponent::findTrackFor (Step wanted) const
{
    const auto& song = session.getSong();
    const auto fits = [&] (const Track& track)
    {
        return wanted == Step::beat ? track.isInstrument() : wanted == Step::vocals ? ! track.isBus() && ! track.isInstrument() : true;
    };

    const auto* last = song.findTrack (lastTracks[(size_t) wanted]);
    const bool known = last != nullptr && fits (*last);

    // The beat is an audio track as well: nobody sings on it only because it is the one selected at the start.
    if (const auto* track = song.findTrack (arrange.getSelectedTrack()); track != nullptr && fits (*track) && (wanted != Step::vocals || known || track->armed))
        return track->id;

    if (known)
        return last->id;

    // For vocals rather the one that is ready to record than the beat above it
    const Track* first = nullptr;

    for (const auto& track : song.tracks)
        if (fits (track) && (first == nullptr || (wanted == Step::vocals && track.armed && ! first->armed)))
            first = &track;

    return first != nullptr ? first->id : 0;
}

void MainComponent::goTo (Step wanted)
{
    if (classic)
        setClassic (false);

    session.finishGesture();
    step = wanted;
    settings.setValue ("step", (int) step);
    workspace.setLayout (layouts[(size_t) step]);

    if (const auto track = findTrackFor (step); track != 0 && track != arrange.getSelectedTrack())
        arrange.select (track, 0); // comes back through updateDock()
    else
        updateStage();
}

void MainComponent::openFromSong (juce::int64 trackID, juce::int64 clipID)
{
    const auto* track = session.getSong().findTrack (trackID);

    if (track == nullptr)
        return;

    const auto wanted = track->isBus() ? Step::mix : track->isInstrument() ? Step::beat : Step::vocals;
    lastTracks[(size_t) wanted] = trackID;
    arrange.select (trackID, clipID);
    goTo (wanted);
}

void MainComponent::setClassic (bool shouldBeClassic)
{
    if (std::exchange (classic, shouldBeClassic) == shouldBeClassic)
        return;

    settings.setValue ("classicLayout", classic);
    updateStage();
    updateDock();
    resized();
}

void MainComponent::retakeFrom (juce::int64 trackID, double seconds)
{
    if (! hasMicrophone())
        return;

    // Only this track, from the line on
    if (! session.isRecording())
    {
        if (const auto* track = session.getSong().findTrack (trackID); track != nullptr && ! track->armed)
            session.edit ([trackID] (Song& song)
            {
                for (auto& t : song.tracks)
                    t.armed = t.id == trackID;
            });

        engine.stop();
        engine.seek (seconds);
    }

    punchAgain();
}

void MainComponent::updateStage()
{
    const auto selected = arrange.getSelectedTrack(), clip = arrange.getSelectedClip();
    const auto* track = session.getSong().findTrack (selected);
    const bool inSong = ! classic && step == Step::song, inBeat = ! classic && step == Step::beat, inVocals = ! classic && step == Step::vocals, inMix = ! classic && step == Step::mix;
    const auto shows = [this] (const char* panel) { return ! classic && workspace.shows (panel); };

    if (track != nullptr && ! classic && (! inBeat || track->isInstrument()) && (! inVocals || (! track->isBus() && ! track->isInstrument())))
        lastTracks[(size_t) step] = selected;

    // Buttons the step has no use for are out of the way.
    for (const auto& [component, visible] : std::initializer_list<std::pair<juce::Component*, bool>> {
             { &workspace, ! classic },                     { &layoutButton, ! classic },
             { &overview, shows ("overview") },             { &beatStage, shows ("beat") },     { &vocalStage, shows ("vocals") },
             { &mixStage, shows ("channels") },             { &mixer.getSlots(), shows ("slots") },
             { &arrange, classic || shows ("tracks") },
             { &detailButton, inBeat },                     { &dockButton, classic },       { &mixerButton, classic },
             { &addTrackButton, ! inVocals },               { &typingButton, classic || shows ("beat") || shows ("roll") || shows ("pads") },
             { &snapButton, classic || shows ("tracks") },
             { &pocketButton, ! inVocals && ! inMix },      { &lyricsButton, classic || inSong },   { &monitorButton, ! inBeat && ! inMix },
             { &againButton, ! inBeat && ! inMix },         { &punchButton, classic || inSong || inVocals },
             { &countInButton, ! inMix } })
        component->setVisible (visible);

    for (size_t i = 0; i < stepButtons.size(); ++i)
    {
        stepButtons[i].setVisible (! classic);
        stepButtons[i].setToggleState (i == (size_t) step, juce::dontSendNotification);
    }

    // The mixer has the fader of each track and of the master, so they are not shown twice.
    hideDoubles (shows ("channels") || (classic && mixerButton.getToggleState()));

    if (classic)
    {
        browser.setVisible (browserButton.getToggleState());
        return;
    }

    dockDivider.setVisible (false);
    browserButton.setToggleState (shows ("browser"), juce::dontSendNotification);
    detailButton.setToggleState (shows ("roll"), juce::dontSendNotification);
    mixStage.rollButton.setToggleState (shows ("roll"), juce::dontSendNotification);
    mixStage.padsButton.setToggleState (shows ("pads"), juce::dontSendNotification);
    browser.setVisible (shows ("browser"));
    overview.setSelectedTrack (selected);

    // The spectrum belongs to the clips.
    const auto& tracks = session.getSong().tracks;
    const auto isAudio = [&] (juce::int64 id) { return std::any_of (tracks.begin(), tracks.end(), [id] (const auto& t) { return std::any_of (t.clips.begin(), t.clips.end(), [id] (const auto& c) { return c.id == id; }); }); };
    const auto pickedClip = isAudio (clip) ? clip : spectrum.getClipID();
    const bool showPicture = inSong && shows ("tracks") && showsSpectrum && isAudio (pickedClip);

    if (showPicture)
        spectrum.setTarget (pickedClip);

    spectrum.setVisible (showPicture);
    mixer.setDesk (true);
    mixer.setVisible (shows ("channels"));
    updateNotes();

    if (beatStage.isVisible())
        beatStage.setSelected (selected, clip);

    if (vocalStage.isVisible())
        vocalStage.setSelected (track != nullptr && ! track->isBus() && ! track->isInstrument() ? selected : findTrackFor (Step::vocals));

    resized();
}

juce::int64 MainComponent::findPatternOf (juce::int64 trackID) const
{
    if (classic || trackID == arrange.getSelectedTrack())
        return arrange.getCurrentPattern();

    const auto& song = session.getSong();
    const auto* track = song.findTrack (trackID);

    if (track == nullptr)
        return 0;

    // What is open stays open while another track is selected. Only playing goes on to the next pattern.
    const auto open = patternEditor.getClipID(), playing = Stage::findPattern (*track, 0, song.toBeats (juce::jmax (0.0, engine.getPositionSeconds())));
    const bool exists = std::any_of (track->noteClips.begin(), track->noteClips.end(), [open] (const auto& clip) { return clip.id == open; });
    return exists && (playing == 0 || ! engine.isPlaying()) ? open : playing;
}

void MainComponent::playOn (juce::int64 trackID)
{
    // Pads and piano roll can show two tracks at once.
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
    const auto& song = session.getSong();
    const auto isDrums = [] (const Track& track) { return track.isInstrument() && track.instrument.type == Instrument::Type::drums; };
    const auto isInstrument = [] (const Track& track) { return track.isInstrument(); };

    // The selected track if it fits, otherwise what is open already, otherwise the first one that fits
    const auto choose = [&] (juce::int64 open, const auto& fits) -> juce::int64
    {
        for (const auto id : { arrange.getSelectedTrack(), open, lastTracks[(size_t) Step::beat] })
            if (const auto* track = song.findTrack (id); track != nullptr && fits (*track))
                return id;

        const auto first = std::find_if (song.tracks.begin(), song.tracks.end(), fits);
        return first != song.tracks.end() ? first->id : 0;
    };

    rollTrack = choose (rollTrack, isInstrument);
    padsTrack = choose (padsTrack, isDrums);

    const bool roll = workspace.shows ("roll"), pads = workspace.shows ("pads");
    patternEditor.setVisible (roll);
    instrumentPanel.setVisible (pads);

    if (roll)
        patternEditor.setTarget (rollTrack, findPatternOf (rollTrack));

    // In the beat step the sound that is worked on, elsewhere the drums to play
    if (pads)
        instrumentPanel.setTrack (step == Step::beat || padsTrack == 0 ? rollTrack : padsTrack);
}

//==============================================================================
Layout MainComponent::getUsualLayout (Step wanted)
{
    using Side = Layout::Side;

    if (wanted == Step::song)
        return Layout ("tracks");

    Layout layout (wanted == Step::beat ? "beat" : wanted == Step::vocals ? "vocals" : "tracks");

    if (wanted != Step::mix)
    {
        layout.dock ("overview", {}, Side::bottom, 0.2);
        return layout;
    }

    // The tracks above, their channels below. Between those and the plugins the notes
    layout.dock ("channels", {}, Side::bottom, 0.62);
    layout.dock ("roll", "channels", Side::right, 0.77);
    layout.dock ("slots", "roll", Side::right, 0.16);
    return layout;
}

void MainComponent::setUpWorkspace()
{
    addChildComponent (workspace);
    workspace.toBack();
    addChildComponent (mixer.getSlots());
    workspace.add ("tracks", "Spuren", arrange, { 420, 130 }, [this] (juce::Rectangle<int> area)
    {
        if (spectrum.isVisible())
        {
            spectrum.setBounds (area.removeFromBottom (juce::jlimit (210, 420, area.getHeight() * 55 / 100)));
            area.removeFromBottom (8);
        }

        if (flow.isVisible())
        {
            flow.setBounds (area.removeFromBottom (76));
            area.removeFromBottom (8);
        }

        arrange.setBounds (area);
    });
    workspace.add ("channels", utf8 ("Mixerkanäle"), mixer, { 184, 190 });
    workspace.add ("slots", "Plugins und Sends", mixer.getSlots(), { 170, 150 });
    workspace.add ("roll", "Piano Roll und Steps", patternEditor, { 340, 240 });
    workspace.add ("pads", "Drumpad und Klang", instrumentPanel, { 250, 230 });
    workspace.add ("beat", "Beat-Raster", beatStage, { 560, 240 });
    workspace.add ("vocals", "Vocals", vocalStage, { 480, 200 });
    workspace.add ("overview", utf8 ("Songübersicht"), overview, { 220, 70 });
    workspace.add ("browser", "Browser", browser, { 220, 180 });

    for (size_t i = 0; i < layouts.size(); ++i)
    {
        layouts[i] = Layout::fromString (settings.getValue ("layout" + juce::String (i)), workspace.getPanels());

        if (layouts[i].isEmpty())
            layouts[i] = getUsualLayout ((Step) i);
    }

    step = (Step) juce::jlimit (0, 3, settings.getIntValue ("step"));
    workspace.setLayout (layouts[(size_t) step]);
    workspace.setTitlesShown (settings.getBoolValue ("panelTitles", true));
    workspace.onChange = [this] { layoutChanged(); };

    Stage::setUp (layoutButton, "Ansicht", utf8 ("Elemente ein- und ausblenden, Anordnung als Vorlage speichern und laden"), [this]
    {
        makeLayoutMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (layoutButton).withDeletionCheck (*this));
    });
    addChildComponent (layoutButton);
    mixStage.rollButton.setTooltip (utf8 ("Piano Roll oder Step-Sequencer ein- und ausblenden"));
    mixStage.padsButton.setTooltip (utf8 ("Drumpads ein- und ausblenden"));
    mixStage.rollButton.onClick = [this] { showPanel ("roll", mixStage.rollButton.getToggleState()); };
    mixStage.padsButton.onClick = [this] { showPanel ("pads", mixStage.padsButton.getToggleState()); };
}

void MainComponent::layoutChanged()
{
    layouts[(size_t) step] = workspace.getLayout();
    settings.setValue ("layout" + juce::String ((int) step), workspace.getLayout().toString());
    updateStage();
}

void MainComponent::showPanel (const juce::String& id, bool shouldShow)
{
    using Side = Layout::Side;
    auto& layout = workspace.getLayout();

    if (! shouldShow)
        layout.remove (id);
    else if (! layout.contains (id))
    {
        // Next to what it is used with, otherwise at the edge
        const bool roll = layout.contains ("roll"), pads = layout.contains ("pads"), channels = layout.contains ("channels");

        if (id == "pads" && roll)               layout.dock (id, "roll", Side::left, 0.4);
        else if (id == "roll" && pads)          layout.dock (id, "pads", Side::right, 0.6);
        else if ((id == "roll" || id == "pads") && channels)    layout.dock (id, "channels", Side::right, 0.7);
        else if (id == "channels" && (roll || pads))            layout.dock (id, pads ? "pads" : "roll", Side::left, 0.25);
        else if (id == "browser")               layout.dock (id, {}, Side::right, 0.2);
        else if (id == "slots")                 layout.dock (id, roll ? "roll" : channels ? "channels" : juce::String(), Side::right, 0.18);
        else if (id == "overview")              layout.dock (id, {}, Side::bottom, 0.2);
        else if (id == "tracks")                layout.dock (id, {}, Side::top, 0.4);
        else                                    layout.dock (id, {}, Side::bottom, 0.5);
    }

    layoutChanged();
}

void MainComponent::showEditor (bool shouldShow)
{
    auto& layout = workspace.getLayout();

    if (shouldShow && ! layout.contains ("roll"))
    {
        if (layout.contains ("beat"))
            layout.replace ("beat", "roll");
        else
            layout.dock ("roll", {}, Layout::Side::top, 0.7);

        if (! layout.contains ("pads"))
            layout.dock ("pads", "roll", Layout::Side::left, 0.28);
    }
    else if (! shouldShow && layout.contains ("roll"))
    {
        layout.remove ("pads");

        if (layout.contains ("beat"))
            layout.remove ("roll");
        else
            layout.replace ("roll", "beat");
    }

    layoutChanged();
}

void MainComponent::placeStage (juce::Rectangle<int> area)
{
    auto top = area.removeFromTop (38);
    auto left = top.withTrimmedTop (4).withTrimmedBottom (4);
    const auto place = [] (juce::Rectangle<int>& row, juce::Component& component, int width, int gap = 5)
    {
        if (! component.isVisible())
            return;

        component.setBounds (row.removeFromLeft (width));
        row.removeFromLeft (gap);
    };

    place (left, fileButton, 58, 10);
    place (left, startButton, 32);
    place (left, playButton, 62);
    place (left, recordButton, 84, 6);
    place (left, timeLabel, 206, 0);
    place (left, tempo, 104, 0);
    place (left, tempoLabel, 40, 2);
    place (left, metre, 62, 0);

    auto right = top.withTrimmedTop (4).withTrimmedBottom (4).withLeft (left.getX());
    const auto placeRight = [&right] (juce::Component& component, int width, int gap = 5)
    {
        component.setBounds (right.removeFromRight (width));
        right.removeFromRight (gap);
    };

    placeRight (redoButton, 48);
    placeRight (undoButton, 48, 12);
    placeRight (loopButton, 48);
    placeRight (metronomeButton, 76, 8);

    // In the middle of the window if there is room for that
    const int width = juce::jlimit (62, 108, right.getWidth() / 4);
    auto steps = juce::Rectangle<int> (width * 4, top.getHeight()).withCentre ({ getWidth() / 2, top.getCentreY() });
    steps.setX (juce::jlimit (right.getX(), juce::jmax (right.getX(), right.getRight() - steps.getWidth()), steps.getX()));

    for (auto& button : stepButtons)
        button.setBounds (steps.removeFromLeft (width));

    area.removeFromTop (8);
    auto info = area.removeFromBottom (20);
    clipLabel.setBounds (info.removeFromRight (juce::jmin (470, info.getWidth() / 2)));
    statusLabel.setBounds (info);
    area.removeFromBottom (3);

    auto bottom = area.removeFromBottom (28);
    deviceButton.setBounds (bottom.removeFromRight (90));
    bottom.removeFromRight (12);

    for (const auto& [button, size] : std::initializer_list<std::pair<juce::Component*, int>> { { &layoutButton, 70 }, { &addTrackButton, 70 }, { &detailButton, 62 }, { &browserButton, 70 }, { &typingButton, 132 },
                                                                                                { &snapButton, 60 }, { &pocketButton, 66 }, { &lyricsButton, 54 }, { &monitorButton, 84 }, { &countInButton, 80 },
                                                                                                { &punchButton, 58 }, { &againButton, 68 } })
        place (bottom, *button, size);

    bottom.removeFromLeft (10);
    volumeLabel.setBounds (bottom.removeFromLeft (58));
    volume.setBounds (bottom.removeFromLeft (juce::jlimit (120, 230, bottom.getWidth() / 2)));
    bottom.removeFromLeft (14);
    meterArea = mixer.isVisible() ? juce::Rectangle<int>() : bottom.withSizeKeepingCentre (juce::jmax (0, bottom.getWidth()), 14);
    area.removeFromBottom (8);

    // It keeps a size while it is hidden: a project that is opened meanwhile gets a zoom that fits.
    if (! arrange.isVisible())
        arrange.setBounds (area);

    if (mixStage.isVisible())
    {
        mixStage.setBounds (area.removeFromTop (mixStage.getIdealHeight()));
        area.removeFromTop (8);
    }

    workspace.place (area);
}
