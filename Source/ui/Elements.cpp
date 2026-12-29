// What the MainComponent opens below the tracks, and the menu for recording.

#include "MainComponent.h"

MainComponent::Divider::Divider (bool horizontal) : isHorizontal (horizontal)
{
    setMouseCursor (horizontal ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::LeftRightResizeCursor);
}

void MainComponent::Divider::paint (juce::Graphics& g)
{
    g.setColour (isMouseOverOrDragging() ? Colours::text : Colours::outline);
    const auto grip = isHorizontal ? getLocalBounds().withSizeKeepingCentre (60, 3)
                                   : getLocalBounds().withSizeKeepingCentre (3, 60);
    g.fillRoundedRectangle (grip.toFloat(), 1.5f);
}

void MainComponent::openClip (juce::int64 trackID, juce::int64 clipID)
{
    const auto* track = session.getSong().findTrack (trackID);

    if (track == nullptr)
        return;

    const bool instrument = track->isInstrument();
    arrange.select (trackID, clipID);

    if (instrument)
        openNotes (trackID);
    else
        showSpectrum (true);
}

void MainComponent::closeInstruments()
{
    openInstruments.clear();
    updateDock();
}

void MainComponent::playOn (juce::int64 trackID)
{
    if (! session.isRecording())
        engine.setLiveTrack (trackID);
}

void MainComponent::openInstrument (juce::int64 trackID)
{
    if (instrumentPanel.isVisible() && instrumentPanel.getTrackID() == trackID)
        openInstruments.erase (trackID);
    else
        openInstruments.insert (trackID);

    openNotes (trackID);
}

void MainComponent::openNotes (juce::int64 trackID)
{
    // The pattern that is open stays open if it is the same track.
    if (arrange.getSelectedTrack() != trackID)
        arrange.select (trackID, 0);

    if (dockButton.getToggleState())
        updateDock();
    else
        dockButton.triggerClick();
}

void MainComponent::showRecordMenu()
{
    juce::PopupMenu menu, preRoll;
    const auto& keys = Shortcuts::get();
    const auto add = [&] (const char* name, Action action, juce::TextButton& button)
    {
        menu.addItem (keys.label (utf8 (name), action), button.isEnabled(), button.getToggleState(), [&button] { button.triggerClick(); });
    };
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
