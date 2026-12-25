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

MainComponent::Divider::Divider (bool isUpright)  : upright (isUpright)
{
    setMouseCursor (upright ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
}

void MainComponent::Divider::paint (juce::Graphics& g)
{
    g.setColour (isMouseOverOrDragging() ? Colours::text : Colours::outline);
    g.fillRoundedRectangle (getLocalBounds().withSizeKeepingCentre (upright ? 3 : 60, upright ? 60 : 3).toFloat(), 1.5f);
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
    const bool details = inBeat && detailButton.getToggleState() && track != nullptr && track->isInstrument();

    if (track != nullptr && ! classic && (! inBeat || track->isInstrument()) && (! inVocals || (! track->isBus() && ! track->isInstrument())))
        lastTracks[(size_t) step] = selected;

    // Everything has its place, and what the step has no use for is out of the way.
    for (const auto& [component, visible] : std::initializer_list<std::pair<juce::Component*, bool>> {
             { &overview, inBeat || inVocals },             { &overviewDivider, inBeat || inVocals },
             { &mixDivider, inMix },

                    { &beatStage, inBeat && ! details },    { &vocalStage, inVocals },      { &mixStage, inMix },
             { &arrange, classic || inSong || inMix },
             { &detailButton, inBeat },                     { &dockButton, classic },       { &mixerButton, classic },
             { &addTrackButton, ! inVocals },               { &typingButton, ! inSong && ! inVocals },   { &snapButton, classic || inSong || inMix },
             { &pocketButton, ! inVocals && ! inMix },      { &lyricsButton, classic || inSong },   { &monitorButton, ! inBeat && ! inMix },
             { &againButton, ! inBeat && ! inMix },         { &punchButton, classic || inSong || inVocals },
             { &countInButton, ! inMix },                   { &browserButton, ! inVocals && ! inMix } })
        component->setVisible (visible);

    for (size_t i = 0; i < stepButtons.size(); ++i)
    {
        stepButtons[i].setVisible (! classic);
        stepButtons[i].setToggleState (i == (size_t) step, juce::dontSendNotification);
    }

    // The mixer has the fader of each track and of the master, so they are not shown twice.
    hideDoubles (inMix || (classic && mixerButton.getToggleState()));

    if (classic)
        return;

    dockDivider.setVisible (false);
    browser.setVisible (browserButton.getToggleState() && (inSong || inBeat));
    overview.setSelectedTrack (selected);

    // The spectrum belongs to the clips.
    const auto& tracks = session.getSong().tracks;
    const auto isAudio = [&] (juce::int64 id) { return std::any_of (tracks.begin(), tracks.end(), [id] (const auto& t) { return std::any_of (t.clips.begin(), t.clips.end(), [id] (const auto& c) { return c.id == id; }); }); };
    const auto pickedClip = isAudio (clip) ? clip : spectrum.getClipID();
    const bool showPicture = inSong && showsSpectrum && isAudio (pickedClip);

    if (showPicture)
        spectrum.setTarget (pickedClip);

    spectrum.setVisible (showPicture);
    mixer.setVisible (inMix);
    instrumentPanel.setVisible (details);
    patternEditor.setVisible (details);
    padsDivider.setVisible (false);

    if (inMix)
        updateMiddle();

    if (details)
    {
        instrumentPanel.setTrack (selected);
        patternEditor.setTarget (selected, arrange.getCurrentPattern());
    }

    if (beatStage.isVisible())
        beatStage.setSelected (selected, clip);

    if (vocalStage.isVisible())
        vocalStage.setSelected (selected);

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

void MainComponent::updateMiddle()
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

    middleTrack = choose (middleTrack, isInstrument);
    padsTrack = choose (padsTrack, isDrums);

    const bool roll = mixStage.rollButton.getToggleState() && middleTrack != 0, pads = mixStage.padsButton.getToggleState() && padsTrack != 0;
    mixStage.rollButton.setEnabled (middleTrack != 0);
    mixStage.padsButton.setEnabled (padsTrack != 0);
    mixer.setDesk (true, roll || pads);

    if (roll)
        patternEditor.setTarget (middleTrack, findPatternOf (middleTrack));

    if (pads)
        instrumentPanel.setTrack (padsTrack);

    patternEditor.setVisible (roll);
    instrumentPanel.setVisible (pads);
    padsDivider.setVisible (roll && pads);

    mixer.toFront (false);

    for (auto* component : std::initializer_list<juce::Component*> { &patternEditor, &instrumentPanel, &padsDivider })
        component->toFront (false);
}

void MainComponent::placeMix (juce::Rectangle<int> area)
{
    mixer.setBounds (area);
    auto field = mixer.getMiddle() + mixer.getPosition();

    if (instrumentPanel.isVisible() && patternEditor.isVisible())
    {
        instrumentPanel.setBounds (field.removeFromLeft (juce::jlimit (juce::jmin (250, field.getWidth() / 2), juce::jmax (field.getWidth() / 2, field.getWidth() - 360), juce::roundToInt (field.getWidth() * padsShare))));
        padsDivider.setBounds (field.removeFromLeft (10));
        patternEditor.setBounds (field);
    }
    else if (instrumentPanel.isVisible())
        instrumentPanel.setBounds (field);
    else if (patternEditor.isVisible())
        patternEditor.setBounds (field);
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

    for (const auto& [button, size] : std::initializer_list<std::pair<juce::Component*, int>> { { &addTrackButton, 70 }, { &detailButton, 62 }, { &browserButton, 70 }, { &typingButton, 132 },
                                                                                                { &snapButton, 60 }, { &pocketButton, 66 }, { &lyricsButton, 54 }, { &monitorButton, 84 }, { &countInButton, 80 },
                                                                                                { &punchButton, 58 }, { &againButton, 68 } })
        place (bottom, *button, size);

    bottom.removeFromLeft (10);
    volumeLabel.setBounds (bottom.removeFromLeft (58));
    volume.setBounds (bottom.removeFromLeft (juce::jlimit (120, 230, bottom.getWidth() / 2)));
    bottom.removeFromLeft (14);
    meterArea = step == Step::mix ? juce::Rectangle<int>() : bottom.withSizeKeepingCentre (juce::jmax (0, bottom.getWidth()), 14);
    area.removeFromBottom (8);

    // It keeps a size while it is hidden: a project that is opened meanwhile gets a zoom that fits.
    if (! arrange.isVisible())
        arrange.setBounds (area);

    if (overview.isVisible())
    {
        overview.setBounds (area.removeFromBottom (overviewHeight > 0 ? juce::jlimit (52, juce::jmax (52, area.getHeight() / 2), overviewHeight)
                                                                      : juce::jlimit (70, juce::jmax (70, area.getHeight() * 34 / 100), overview.getIdealHeight())));
        overviewDivider.setBounds (area.removeFromBottom (12));
    }

    if (browser.isVisible())
    {
        browser.setBounds (area.removeFromRight (290));
        area.removeFromRight (10);
    }

    if (step == Step::mix)
    {
        // The tracks above, their channels below
        const int height = mixHeight > 0 ? mixHeight : area.getHeight() * 62 / 100;
        auto below = area.removeFromBottom (juce::jlimit (250, juce::jmax (250, area.getHeight() - 130), height));
        mixDivider.setBounds (area.removeFromBottom (12));
        mixStage.setBounds (below);
        placeMix (mixStage.getMiddle() + below.getPosition());
    }

    if (step == Step::song || step == Step::mix)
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
    }

    if (step != Step::mix && instrumentPanel.isVisible())
    {
        instrumentPanel.setBounds (area.removeFromLeft (400));
        area.removeFromLeft (8);
        patternEditor.setBounds (area);
    }

    beatStage.setBounds (area);
    vocalStage.setBounds (area);
}
