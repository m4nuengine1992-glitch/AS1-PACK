#include "InspectorPanel.h"
#include "engine/LoopInfo.h"

namespace
{
juce::String comma (double value, int digits)
{
    return juce::String (value, digits).replaceCharacter ('.', ',');
}

juce::String barsAndBeats (double seconds, const Song& song)
{
    const double beat = std::floor (song.toBeats (seconds) + 1.0e-6);
    const auto bar = song.getBar (beat);
    return juce::String (bar.number + 1) + "." + juce::String (juce::roundToInt (beat - bar.start) + 1);
}

void styleSlider (juce::Slider& slider, double from, double to, double step)
{
    slider.setRange (from, to, step);
    slider.setScrollWheelEnabled (false);
    slider.setWantsKeyboardFocus (false);
    slider.setColour (juce::Slider::textBoxTextColourId, Colours::text);
    slider.setColour (juce::Slider::textBoxBackgroundColourId, Colours::background);
    slider.setColour (juce::Slider::textBoxOutlineColourId, Colours::line);
}
}

InspectorPanel::InspectorPanel (Session& s, ArrangeView& a)  : session (s), arrange (a)
{
    title.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    subtitle.setColour (juce::Label::textColourId, Colours::dim);
    kind.setColour (juce::Label::textColourId, Colours::dim);
    kind.setFont (juce::FontOptions (11.0f, juce::Font::bold));

    for (auto* label : { &startLabel, &lengthLabel, &fileLabel, &rasterLabel, &scaleLabel })
        label->setColour (juce::Label::textColourId, Colours::dim);

    styleSlider (gain, Clip::minGain, Clip::maxGain, 0.1);
    gain.setTextValueSuffix (" dB");
    gain.setDoubleClickReturnValue (true, 0.0);
    gain.onValueChange = [this] { applyGain(); };
    gain.onDragEnd = [this] { session.finishGesture(); };

    styleSlider (pitch, -24.0, 24.0, 1.0);
    pitch.setTextValueSuffix (" HT");
    pitch.setDoubleClickReturnValue (true, 0.0);
    pitch.onValueChange = [this] { applyPitch(); };
    pitch.onDragEnd = [this] { session.finishGesture(); };

    styleSlider (volume, Song::silentDb, 6.0, 0.1);
    volume.setTextValueSuffix (" dB");
    volume.setDoubleClickReturnValue (true, 0.0);
    volume.onValueChange = [this] { applyTrackVolume(); };
    volume.onDragEnd = [this] { session.finishGesture(); };

    styleSlider (pan, -1.0, 1.0, 0.01);
    pan.setDoubleClickReturnValue (true, 0.0);
    pan.textFromValueFunction = [] (double value)
    {
        const int percent = juce::roundToInt (std::abs (value) * 100.0);
        return percent == 0 ? juce::String ("Mitte") : (value < 0.0 ? "L " : "R ") + juce::String (percent);
    };
    pan.onValueChange = [this] { applyTrackPan(); };
    pan.onDragEnd = [this] { session.finishGesture(); };

    const auto bind = [this] (juce::TextButton& button, std::function<void()>& action)
    {
        button.setWantsKeyboardFocus (false);
        button.onClick = [&action] { if (action) action(); };
        addAndMakeVisible (button);
    };

    bind (normalise, onNormalise);
    bind (reverse, onReverse);
    bind (mute, onMute);
    bind (audioEditor, onAudioEditor);
    bind (pianoRoll, onPianoRoll);
    bind (quantise, onQuantise);
    bind (monitoring, onMonitoring);
    bind (countIn, onCountIn);
    bind (punch, onPunch);
    bind (retake, onRetake);
    bind (recordPanel, onRecordPanel);
    monitoring.setClickingTogglesState (true);
    countIn.setClickingTogglesState (true);
    punch.setClickingTogglesState (true);

    for (auto* component : std::initializer_list<juce::Component*> { &title, &subtitle, &kind, &startLabel, &lengthLabel, &fileLabel, &rasterLabel, &scaleLabel,
                                                                    &gain, &pitch, &volume, &pan })
        addAndMakeVisible (component);

    refresh();
}

void InspectorPanel::setWorkspace (int next)
{
    workspace = next;
    refresh();
}

void InspectorPanel::applyGain()
{
    if (arrange.getSelectedAudio() != nullptr)
        arrange.setSelectedGain ((float) gain.getValue());
}

void InspectorPanel::applyPitch()
{
    if (arrange.getSelectedAudio() != nullptr)
        arrange.setSelectedPitch ((float) pitch.getValue());
}

void InspectorPanel::applyTrackVolume()
{
    const auto id = arrange.getSelectedTrack();

    if (id == 0)
        return;

    session.edit ([id, value = (float) volume.getValue()] (Song& song)
    {
        if (auto* track = song.findTrack (id))
            track->volume = value;
    }, "volume");
}

void InspectorPanel::applyTrackPan()
{
    const auto id = arrange.getSelectedTrack();

    if (id == 0)
        return;

    session.edit ([id, value = (float) pan.getValue()] (Song& song)
    {
        if (auto* track = song.findTrack (id))
            track->pan = value;
    }, "pan");
}

void InspectorPanel::refresh()
{
    const auto& song = session.getSong();
    const auto* track = song.findTrack (arrange.getSelectedTrack());
    const auto clipID = arrange.getSelectedClip();
    const Track* owner = track;
    const Clip* audio = nullptr;
    const NoteClip* notes = nullptr;

    const auto look = [&] (const Track& row)
    {
        for (const auto& clip : row.clips)
            if (clip.id == clipID)
            {
                audio = &clip;
                owner = &row;
            }

        for (const auto& clip : row.noteClips)
            if (clip.id == clipID)
            {
                notes = &clip;
                owner = &row;
            }
    };

    if (track != nullptr)
        look (*track);

    if (audio == nullptr && notes == nullptr)
        for (const auto& row : song.tracks)
            look (row);

    shownTrack = track != nullptr ? track->id : 0;
    shownClip = clipID;

    const auto& scales = NoteTools::getScales();
    const int scale = juce::jlimit (0, (int) scales.size() - 1, song.scale);
    const juce::String keyName = juce::String (LoopInfo::getNoteName (song.scaleRoot)) + (song.scale == 1 ? "-Moll" : song.scale == 9 ? "-Dur" : juce::String (" ") + scales[(size_t) scale].name);

    if (workspace == 1)
    {
        kind.setText ("AUFNAHME", juce::dontSendNotification);
        title.setText (track != nullptr ? track->name : utf8 ("Keine Spur"), juce::dontSendNotification);
        subtitle.setText (session.isRecording() ? utf8 ("Aufnahme läuft") : utf8 ("Takes bleiben auf der Spur"), juce::dontSendNotification);
    }
    else if (audio != nullptr)
    {
        kind.setText ("AUDIOCLIP", juce::dontSendNotification);
        title.setText (audio->file.getFileNameWithoutExtension(), juce::dontSendNotification);
        subtitle.setText ((owner != nullptr ? owner->name : juce::String()) + utf8 (" · Audio"), juce::dontSendNotification);
    }
    else if (notes != nullptr)
    {
        kind.setText ("MIDI-CLIP", juce::dontSendNotification);
        title.setText (owner != nullptr ? owner->name : juce::String ("Pattern"), juce::dontSendNotification);
        subtitle.setText ((owner != nullptr ? owner->name : juce::String()) + utf8 (" · MIDI"), juce::dontSendNotification);
    }
    else if (track != nullptr)
    {
        kind.setText ("SPUR", juce::dontSendNotification);
        title.setText (track->name, juce::dontSendNotification);
        subtitle.setText (getKindName (track->instrument.type), juce::dontSendNotification);
    }
    else
    {
        kind.setText ("PROJEKT", juce::dontSendNotification);
        title.setText (session.getFile() == juce::File() ? juce::String ("Unbenannt") : session.getFile().getFileNameWithoutExtension(), juce::dontSendNotification);
        subtitle.setText (keyName, juce::dontSendNotification);
    }

    const auto range = arrange.getSelectedRange();
    startLabel.setText (range.isEmpty() ? juce::String() : "Start  " + barsAndBeats (range.getStart(), song), juce::dontSendNotification);
    lengthLabel.setText (range.isEmpty() ? juce::String() : utf8 ("Länge  ") + comma (range.getLength(), 2) + " s", juce::dontSendNotification);
    fileLabel.setText (audio != nullptr ? "Datei  " + audio->file.getFileName() : notes != nullptr ? juce::String ((int) notes->notes.size()) + " Noten" : juce::String(), juce::dontSendNotification);
    rasterLabel.setText (utf8 ("Raster  ") + (juce::exactlyEqual (arrange.getFixedGrid(), 0.0) ? juce::String ("Auto") : juce::exactlyEqual (arrange.getFixedGrid(), ArrangeView::barGrid) ? juce::String ("Takt") : comma (arrange.getFixedGrid(), 3)), juce::dontSendNotification);
    scaleLabel.setText ("Tonart  " + keyName, juce::dontSendNotification);

    const bool audioClip = audio != nullptr;
    const bool midiClip = notes != nullptr || (track != nullptr && track->isInstrument());
    gain.setEnabled (audioClip);
    pitch.setEnabled (audioClip);

    if (audioClip && ! gain.isMouseButtonDown())
        gain.setValue (audio->gain, juce::dontSendNotification);

    if (audioClip && ! pitch.isMouseButtonDown())
        pitch.setValue (audio->pitch, juce::dontSendNotification);

    const bool hasTrack = track != nullptr;
    volume.setEnabled (hasTrack && track->volumeCurve.isEmpty());
    pan.setEnabled (hasTrack && track->panCurve.isEmpty());

    if (hasTrack && ! volume.isMouseButtonDown())
        volume.setValue (track->volume, juce::dontSendNotification);

    if (hasTrack && ! pan.isMouseButtonDown())
        pan.setValue (track->pan, juce::dontSendNotification);

    mute.setToggleState (audioClip && audio->muted, juce::dontSendNotification);
    const bool recordingUi = workspace == 1;
    normalise.setVisible (audioClip && ! recordingUi);
    reverse.setVisible (audioClip && ! recordingUi);
    mute.setVisible (audioClip && ! recordingUi);
    audioEditor.setVisible (audioClip && ! recordingUi);
    pianoRoll.setVisible (midiClip && ! recordingUi);
    quantise.setVisible (midiClip && ! recordingUi);
    gain.setVisible (audioClip && ! recordingUi);
    pitch.setVisible (audioClip && ! recordingUi);
    monitoring.setVisible (recordingUi);
    countIn.setVisible (recordingUi);
    punch.setVisible (recordingUi);
    retake.setVisible (recordingUi);
    recordPanel.setVisible (recordingUi);

    if (recordingUi)
    {
        if (isMonitoring) monitoring.setToggleState (isMonitoring(), juce::dontSendNotification);
        if (isCountIn) countIn.setToggleState (isCountIn(), juce::dontSendNotification);
        if (isPunch) punch.setToggleState (isPunch(), juce::dontSendNotification);
    }

    resized();
}

void InspectorPanel::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    g.setColour (Colours::line);
    g.drawHorizontalLine (39, 0.0f, (float) getWidth());
    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("INSPECTOR", 10, 0, getWidth() - 20, 40, juce::Justification::centredLeft);
}

void InspectorPanel::resized()
{
    auto area = getLocalBounds().reduced (12, 0);
    area.removeFromTop (48);
    kind.setBounds (area.removeFromTop (16));
    title.setBounds (area.removeFromTop (24));
    subtitle.setBounds (area.removeFromTop (18));
    area.removeFromTop (8);
    startLabel.setBounds (area.removeFromTop (18));
    lengthLabel.setBounds (area.removeFromTop (18));
    fileLabel.setBounds (area.removeFromTop (18));
    rasterLabel.setBounds (area.removeFromTop (18));
    scaleLabel.setBounds (area.removeFromTop (18));
    area.removeFromTop (8);

    const auto placeSlider = [&] (juce::Slider& slider)
    {
        if (slider.isVisible())
        {
            slider.setBounds (area.removeFromTop (28));
            area.removeFromTop (6);
        }
    };

    placeSlider (gain);
    placeSlider (pitch);
    placeSlider (volume);
    placeSlider (pan);
    area.removeFromTop (6);

    const auto placeButton = [&] (juce::TextButton& button)
    {
        if (button.isVisible())
        {
            button.setBounds (area.removeFromTop (32));
            area.removeFromTop (6);
        }
    };

    placeButton (normalise);
    placeButton (reverse);
    placeButton (mute);
    placeButton (audioEditor);
    placeButton (pianoRoll);
    placeButton (quantise);
    placeButton (monitoring);
    placeButton (countIn);
    placeButton (punch);
    placeButton (retake);
    placeButton (recordPanel);
}
