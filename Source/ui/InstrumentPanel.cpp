#include "InstrumentPanel.h"
#include "engine/RecordedInstruments.h"

#include <algorithm>

namespace
{
juce::String format (double value, int decimals, const char* unit)
{
    return juce::String (value, decimals).replaceCharacter ('.', ',') + " " + unit;
}

const char* const glideTip = "Gleitender Tonhöhenübergang bei überlappenden Noten (Legato). Aktiviert den Mono-Modus";

juce::String toDecibels (double v)     { return v <= -59.9 ? juce::String ("aus") : format (v, 1, "dB"); }
juce::String toSemitones (double v)    { return format (v, 1, "HT"); }
juce::String toSeconds (double v)      { return v < 1.0 ? format (v * 1000.0, 0, "ms") : format (v, 2, "s"); }
juce::String toGlide (double v)        { return v < 0.001 ? juce::String ("aus") : toSeconds (v); }
juce::String toPercent (double v)      { return format (v * 100.0, 0, "%"); }

/** The unit follows from the name of the setting. */
juce::String describe (const juce::String& key, double v)
{
    static const char* waves[] { "Sinus", "Dreieck", "Säge", "Rechteck" };

    if (key.startsWith ("wave"))                                        return utf8 (waves[juce::jlimit (0, 3, juce::roundToInt (v))]);
    static const char* turns[] { "frei", "1 Takt", "1/2", "1/4", "1/8", "1/8 Triole", "1/16", "1/16 Triole", "1/32" };

    if (key == "lfoSync")                                               return turns[juce::jlimit (0, 8, juce::roundToInt (v))];
    if (key == "lfoRate")                                               return format (v, 2, "Hz");
    if (key == "lfoPitch")                                              return v < 0.005 ? juce::String ("aus") : format (v, 2, "HT");
    if (key == "lfoFilter")                                             return v < 0.05 ? juce::String ("aus") : format (v, 1, "Okt.");
    if (key == "lfoVolume")                                             return v < 0.005 ? juce::String ("aus") : toPercent (v);
    if (key == "unison")                                                return v < 1.5 ? juce::String ("aus") : format (v, 0, "Stimmen");
    if (key == "polyphony")                                             return format (v, 0, v < 1.5 ? "Stimme" : "Stimmen");
    if (key == "glide")                                                 return toGlide (v);
    if (key == "mono")                                                  return v >= 0.5 ? "an" : "aus";
    if (key == "volume")                                                return toDecibels (v);
    if (key == "cutoff")                                                return format (v, 0, "Hz");
    if (key == "tune2" || key == "pitchEnv")                            return format (v, juce::approximatelyEqual (v, std::round (v)) ? 0 : 1, "HT");
    if (key == "spread" || key == "detune")                                                return format (v, 0, "Cent");
    if (key == "filterEnv" || key == "filterVelocity")                                             return format (v, 1, "Okt.");
    if (key == "fm")                                                    return format (v, 2, "");
    if (key == "attack" || key == "release" || key.containsIgnoreCase ("decay")) return toSeconds (v);

    return toPercent (v);
}
}

InstrumentPanel::InstrumentPanel (Session& s, PlaybackEngine& e, juce::File initialFolder)
    : session (s), engine (e), folder (std::move (initialFolder))
{
    setWantsKeyboardFocus (true); // otherwise a click hands the keys to the next best slider
    title.setColour (juce::Label::textColourId, Colours::text);
    soundButton.onClick = [this] { showSoundMenu(); };
    padButton.onClick = [this] { showPadMenu(); };
    loadButton.onClick = [this] { chooseSample(); };
    loadButton.setTooltip (utf8 ("Sample laden, auch per Drag-and-drop"));
    autoRootButton.onClick = [this] { detectRootNow(); };
    autoRootButton.setTooltip (utf8 ("Grundton (Root Note) des geladenen Samples automatisch erkennen"));
    oneShot.setTooltip (utf8 ("One-Shot: Sample unabhängig von der Notenlänge vollständig abspielen"));
    mono.setTooltip (utf8 ("Mono: eine neue Note beendet die vorherige"));
    reverse.setTooltip (utf8 ("Sample rückwärts abspielen"));
    loop.setTooltip (utf8 ("Sample während gehaltener Note schleifen (Loop)"));
    oneShot.onClick = [this] { edit ([this] (Instrument& i) { i.sampler.oneShot = oneShot.getToggleState(); }); };
    mono.onClick = [this] { edit ([this] (Instrument& i) { i.sampler.mono = mono.getToggleState(); }); };
    reverse.onClick = [this] { edit ([this] (Instrument& i) { i.sampler.reverse = reverse.getToggleState(); }); };
    loop.onClick = [this] { edit ([this] (Instrument& i) { i.sampler.loop = loop.getToggleState(); }); };

    for (auto* component : std::initializer_list<juce::Component*> { &title, &soundButton, &padButton, &loadButton, &autoRootButton, &oneShot, &mono, &reverse, &loop })
    {
        component->setWantsKeyboardFocus (false);
        addAndMakeVisible (component);
    }
}

const Instrument* InstrumentPanel::getInstrument() const
{
    const auto* track = session.getSong().findTrack (trackID);
    return track != nullptr && track->isInstrument() ? &track->instrument : nullptr;
}

void InstrumentPanel::edit (const std::function<void (Instrument&)>& change, const juce::String& mergeKey)
{
    session.edit ([&] (Song& song)
                  {
                      if (auto* track = song.findTrack (trackID))
                      {
                          change (track->instrument);
                          song.syncInstanceFromTrack (trackID);
                      }
                  },
                  mergeKey.isEmpty() ? juce::String() : "sound" + mergeKey + juce::String (trackID));
}

//==============================================================================
void InstrumentPanel::addRow (const juce::String& name, double low, double high, double middle, double step, double normal,
                              std::function<double (const Instrument&)> get, std::function<void (Instrument&, double)> set,
                              std::function<juce::String (double)> toText)
{
    auto& row = *rows.emplace_back (std::make_unique<Row>());
    const auto key = juce::String ((int) rows.size());
    row.get = std::move (get);
    row.set = std::move (set);
    row.label.setText (name, juce::dontSendNotification);
    row.label.setFont (juce::FontOptions (12.0f));
    row.label.setColour (juce::Label::textColourId, Colours::dim);
    row.slider.setRange (low, high, step);

    if (middle > low && middle < high)
        row.slider.setSkewFactorFromMidPoint (middle);

    row.slider.setColour (juce::Slider::trackColourId, Colours::clip);
    row.slider.textFromValueFunction = std::move (toText);
    row.slider.setDoubleClickReturnValue (true, normal);
    row.slider.setTextBoxIsEditable (false);
    row.slider.setScrollWheelEnabled (false);
    row.slider.setWantsKeyboardFocus (false);
    row.slider.onDragStart = row.slider.onDragEnd = [this] { session.finishGesture(); };
    row.slider.onValueChange = [this, &row, key] { edit ([&row] (Instrument& i) { row.set (i, row.slider.getValue()); }, key + "/" + juce::String (pad)); };
    row.slider.updateText();
    addAndMakeVisible (row.label);
    addAndMakeVisible (row.slider);
}

void InstrumentPanel::buildRows()
{
    rows.clear();

    if (shownType == Type::drums)
    {
        const auto padValue = [this] (float Pad::* member)
        {
            return std::pair { std::function<double (const Instrument&)> ([this, member] (const Instrument& i) { return pad < (int) i.pads.size() ? (double) (i.pads[(size_t) pad].*member) : 0.0; }),
                               std::function<void (Instrument&, double)> ([this, member] (Instrument& i, double v) { if (pad < (int) i.pads.size()) i.pads[(size_t) pad].*member = (float) v; }) };
        };
        const auto [getVolume, setVolume] = padValue (&Pad::volume);
        const auto [getTune, setTune] = padValue (&Pad::tune);
        const auto [getPan, setPan] = padValue (&Pad::pan);
        addRow (utf8 ("Lautstärke"), -60.0, 12.0, -6.0, 0.1, 0.0, getVolume, setVolume, toDecibels);
        addRow (utf8 ("Tonhöhe"), -24.0, 24.0, 0.0, 0.1, 0.0, getTune, setTune, toSemitones);
        addRow ("Pan", -1.0, 1.0, 0.0, 0.01, 0.0, getPan, setPan, [] (double v)
        {
            const int percent = juce::roundToInt (std::abs (v) * 100.0);
            return percent == 0 ? juce::String ("Mitte") : (v < 0.0 ? "L " : "R ") + juce::String (percent);
        });
    }
    else if (shownType == Type::sampler)
    {
        addRow ("Grundton", 0, 127, 0, 1, 60, [] (const Instrument& i) { return i.sampler.root; }, [] (Instrument& i, double v) { i.sampler.root = juce::roundToInt (v); },
                [] (double v) { return getNoteName (juce::roundToInt (v)); });
        addRow (utf8 ("Lautstärke"), -60.0, 12.0, -6.0, 0.1, 0.0, [] (const Instrument& i) { return i.sampler.volume; }, [] (Instrument& i, double v) { i.sampler.volume = (float) v; }, toDecibels);
        addRow (utf8 ("Tonhöhe"), -24.0, 24.0, 0.0, 0.1, 0.0, [] (const Instrument& i) { return i.sampler.tune; }, [] (Instrument& i, double v) { i.sampler.tune = (float) v; }, toSemitones);
        addRow ("Attack", 0.001, 5.0, 0.2, 0.0, 0.001, [] (const Instrument& i) { return i.sampler.attack; }, [] (Instrument& i, double v) { i.sampler.attack = (float) v; }, toSeconds);
        addRow ("Decay", 0.01, 5.0, 0.4, 0.0, 0.4, [] (const Instrument& i) { return i.sampler.decay; }, [] (Instrument& i, double v) { i.sampler.decay = (float) v; }, toSeconds);
        addRow ("Sustain", 0.0, 1.0, 0.5, 0.01, 1.0, [] (const Instrument& i) { return i.sampler.sustain; }, [] (Instrument& i, double v) { i.sampler.sustain = (float) v; }, toPercent);
        addRow ("Release", 0.005, 5.0, 0.3, 0.0, 0.1, [] (const Instrument& i) { return i.sampler.release; }, [] (Instrument& i, double v) { i.sampler.release = (float) v; }, toSeconds);
        addRow ("Glide", 0.0, 1.0, 0.15, 0.0, 0.0, [] (const Instrument& i) { return i.sampler.glide; }, [] (Instrument& i, double v) { i.sampler.glide = (float) v; }, toGlide);
        rows.back()->slider.setTooltip (utf8 (glideTip));
        addRow ("Polyphonie", 1.0, 48.0, 16.0, 1.0, 16.0, [] (const Instrument& i) { return i.sampler.polyphony; }, [] (Instrument& i, double v) { i.sampler.polyphony = juce::roundToInt (v); },
                [] (double v) { return format (v, 0, v < 1.5 ? "Stimme" : "Stimmen"); });
        rows.back()->slider.setTooltip (utf8 ("Maximale gleichzeitige Stimmen (Voice Stealing bei Überschreitung)"));

        for (size_t i = 0; const auto* key : { "volume", "tune", "attack", "decay", "sustain", "release", "glide", "polyphony" })
            setControlTarget (rows[++i]->slider, "instrument/sampler-" + juce::String (key));
    }
    else if (shownType == Type::synth)
    {
        const SynthPatch normal;

        for (const auto& p : SynthPatch::getParameters())
            addRow (utf8 (p.label), p.low, p.high, p.middle, p.step, normal.*p.value,
                    [member = p.value] (const Instrument& i) { return i.synth.*member; },
                    [member = p.value] (Instrument& i, double v) { i.synth.*member = (float) v; },
                    [key = juce::String (p.key)] (double v) { return describe (key, v); });

        for (size_t i = 0; i < rows.size(); ++i)
        {
            const juce::String key (SynthPatch::getParameters()[i].key);
            setControlTarget (rows[i]->slider, "instrument/" + key);
            rows[i]->slider.setTooltip (utf8 (key == "glide"     ? glideTip
                                            : key == "unison"    ? "Anzahl der Unison-Stimmen. Für Bass-Sounds wird eine Stimme empfohlen"
                                            : key == "detune"    ? "Verstimmung der Unison-Stimmen"
                                            : key == "sub"       ? "Sinus eine Oktave tiefer, immer in der Mitte"
                                            : key == "filterVelocity" ? "Leise gespielte Noten klingen dumpfer"
                                            : key == "lfoSync"   ? "LFO zum Songtempo synchronisieren. Bei \"frei\" gilt LFO-Rate"
                                            : key == "lfoPitch"  ? "Vibrato"
                                            : key == "lfoFilter" ? "Wobble"
                                            : key == "lfoVolume" ? "Tremolo" : ""));
        }
    }

    const bool isSampler = shownType == Type::sampler;
    loadButton.setVisible (shownType == Type::drums || isSampler);
    autoRootButton.setVisible (isSampler);
    soundButton.setVisible (! isSampler);
    padButton.setVisible (shownType == Type::drums);
    oneShot.setVisible (isSampler);
    mono.setVisible (isSampler);
    reverse.setVisible (isSampler);
    loop.setVisible (isSampler);
    resized();
}

void InstrumentPanel::setTrack (juce::int64 id)
{
    if (std::exchange (trackID, id) != id)
        pad = 0;

    refresh();
}

void InstrumentPanel::selectPad (int pitch)
{
    if (shownType == Type::drums && juce::isPositiveAndBelow (pitch - Instrument::firstPadNote, Instrument::numPads))
    {
        pad = pitch - Instrument::firstPadNote;
        refresh();
    }
}

void InstrumentPanel::refresh()
{
    const auto* instrument = getInstrument();

    if (const auto type = instrument != nullptr ? instrument->type : Type::none; std::exchange (shownType, type) != type || rows.empty())
        buildRows();

    if (instrument == nullptr || shownType == Type::empty)
    {
        title.setText ({}, juce::dontSendNotification);
        soundButton.setButtonText (utf8 ("Instrument / Sound wählen"));
        soundButton.setVisible (true);
        loadButton.setVisible (false);
        autoRootButton.setVisible (false);
        padButton.setVisible (false);
        oneShot.setVisible (false);
        mono.setVisible (false);
        reverse.setVisible (false);
        loop.setVisible (false);
        repaint();
        return;
    }

    for (auto& row : rows)
        row->slider.setValue (row->get (*instrument), juce::dontSendNotification);

    if (shownType == Type::drums)
    {
        const int kit = instrument->getKit();
        title.setText (pad < (int) instrument->pads.size() ? instrument->pads[(size_t) pad].name : juce::String(), juce::dontSendNotification);
        title.setColour (juce::Label::textColourId, Colours::text);
        soundButton.setButtonText ("Kit: " + juce::String (kit >= 0 ? Instrument::getKitName (kit) : "Benutzerdefiniert"));

        if (onPadSelected)
            onPadSelected (pad);
    }
    else if (shownType == Type::sampler)
    {
        title.setColour (juce::Label::textColourId, Colours::text);
        title.setText (instrument->sampler.file == juce::File() && instrument->sampler.builtIn < 0 ? juce::String ("Kein Sample geladen") : instrument->getSoundName(), juce::dontSendNotification);
        oneShot.setToggleState (instrument->sampler.oneShot, juce::dontSendNotification);
        mono.setToggleState (instrument->sampler.mono, juce::dontSendNotification);
        reverse.setToggleState (instrument->sampler.reverse, juce::dontSendNotification);
        loop.setToggleState (instrument->sampler.loop, juce::dontSendNotification);
        updateWave();
    }
    else if (shownType == Type::plugin)
    {
        const auto& inserts = session.getSong().findTrack (trackID)->inserts;
        title.setText (inserts.empty() ? juce::String ("Kein Plugin") : inserts.front().name, juce::dontSendNotification);
        soundButton.setButtonText (utf8 ("Plugin-Fenster öffnen"));
    }
    else
    {
        juce::String name = "Benutzerdefiniert";

        for (const auto& [presetName, patch] : SynthPatch::getPresets())
            if (patch == instrument->synth)
                name = utf8 (presetName);

        title.setColour (juce::Label::textColourId, Colours::text);
        title.setText ("Synth", juce::dontSendNotification);
        soundButton.setButtonText (name);
    }

    repaint();
}

void InstrumentPanel::showSoundMenu()
{
    if (shownType == Type::none || shownType == Type::empty)
    {
        if (onChoose)
            onChoose (soundButton);
        return;
    }

    if (shownType == Type::plugin)
    {
        const auto& inserts = session.getSong().findTrack (trackID)->inserts;

        if (onOpenPlugin && ! inserts.empty())
            onOpenPlugin (inserts.front().id);

        return;
    }

    juce::PopupMenu menu;

    if (shownType == Type::synth)
    {
        for (const auto& preset : SynthPatch::getPresets())
            menu.addItem (utf8 (preset.first), [this, patch = preset.second] { edit ([&] (Instrument& i) { i.synth = patch; }); });
    }
    else if (shownType == Type::sampler)
    {
        for (int idx = 0; idx < (int) RecordedInstrument::getAll().size(); ++idx)
        {
            const auto label = juce::String (RecordedInstrument::getAll()[(size_t) idx].name);
            menu.addItem (label, [this, idx] { edit ([idx] (Instrument& i) { i = RecordedInstrument::make (idx); }); });
        }
    }
    else
    {
        for (int kit = 0; kit < Instrument::numKits; ++kit)
            menu.addItem (Instrument::getKitName (kit), [this, kit] { edit ([kit] (Instrument& i) { i = Instrument::makeDrums (kit); }); });
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (soundButton).withDeletionCheck (*this));
}

void InstrumentPanel::showPadMenu()
{
    juce::PopupMenu menu;
    const auto use = [this] (const Pad& sound)
    {
        edit ([&] (Instrument& i)
        {
            auto fresh = sound;
            fresh.volume = i.pads[(size_t) pad].volume;
            fresh.pan = i.pads[(size_t) pad].pan;
            fresh.mute = i.pads[(size_t) pad].mute;
            fresh.solo = i.pads[(size_t) pad].solo;
            i.pads[(size_t) pad] = fresh;
        });
        play (Instrument::firstPadNote + pad);
    };

    // The same folders as in the browser
    auto sounds = SoundLibrary (juce::File()).getSounds();
    std::erase_if (sounds, [] (const auto& sound)
    {
        return sound.instrument.type != Type::sampler || RecordedInstrument::find (sound.instrument.sampler.builtIn) != nullptr;
    });
    addSoundsTo (menu, sounds, [&] (const NamedSound& sound) { return sound.instrument.sampler.builtIn == getInstrument()->pads[(size_t) pad].builtIn; },
                 [use] (const NamedSound& sound) { use (SoundLibrary::makePad (sound.instrument.sampler.builtIn)); });

    // Which channel of the mixer it goes through
    const auto& song = session.getSong();
    const auto* current = song.findPadChannel (trackID, pad);
    juce::PopupMenu channels;
    const auto route = [this, chosen = pad, drums = trackID] (juce::int64 channel) { session.edit ([=] (Song& s) { s.routePad (drums, chosen, channel); }); };
    channels.addItem ("Spurausgang", true, current == nullptr, [route] { route (0); });

    for (const auto& track : song.tracks)
        if (track.role == Track::Role::pads && track.output == trackID)
            channels.addItem (track.name, true, current == &track, [route, id = track.id] { route (id); });

    channels.addSeparator();
    channels.addItem (utf8 ("Neuer Einzelkanal"), [this, chosen = pad, drums = trackID, name = getInstrument()->pads[(size_t) pad].name]
    {
        session.edit ([&] (Song& s) { s.addPadChannel (drums, 1 << chosen, name); });
    });
    menu.addSeparator();
    menu.addSubMenu ("Mixerkanal", channels, ! session.isRecording());

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (padButton).withDeletionCheck (*this));
}

void InstrumentPanel::chooseSample()
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    chooser = std::make_unique<juce::FileChooser> ("Sample laden", folder, formats.getWildcardForAllFormats());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c)
    {
        if (c.getResult() != juce::File())
            loadSample (c.getResult(), pad);
    });
}

bool InstrumentPanel::canLoad (const juce::File& file) const
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
    {
        if (onProblem)
            onProblem ("Datei konnte nicht gelesen werden: " + file.getFileName());

        return false;
    }

    if ((double) reader->lengthInSamples / reader->sampleRate > SampleStore::maxSeconds)
    {
        if (onProblem)
            onProblem (utf8 ("Sample überschreitet die maximale Länge von 5 Minuten. Datei auf einer Audiospur importieren und zuschneiden."));

        return false;
    }

    return true;
}

void InstrumentPanel::detectRootNow()
{
    const auto* instrument = getInstrument();
    if (instrument == nullptr || instrument->type != Type::sampler)
        return;

    const double rate = engine.getSampleRate() > 0.0 ? engine.getSampleRate() : 48000.0;
    Sample sample;
    if (instrument->sampler.builtIn >= 0)
        sample = SampleStore::get().getBuiltIn (instrument->sampler.builtIn, rate);
    else if (instrument->sampler.file != juce::File())
        sample = SampleStore::get().load (instrument->sampler.file, rate);

    if (sample == nullptr)
        return;

    const int detected = SamplerSettings::detectRootNote (*sample, rate);
    edit ([detected] (Instrument& i) { i.sampler.root = detected; });
}

void InstrumentPanel::loadSample (const juce::File& file, int targetPad)
{
    if (! canLoad (file))
        return;

    folder = file.getParentDirectory();
    int detectedRoot = 60;

    if (shownType == Type::sampler)
    {
        const double rate = engine.getSampleRate() > 0.0 ? engine.getSampleRate() : 48000.0;
        if (const auto loaded = SampleStore::get().load (file, rate))
            detectedRoot = SamplerSettings::detectRootNote (*loaded, rate);
    }

    edit ([&] (Instrument& i)
    {
        if (i.type == Type::drums)
        {
            auto& target = i.pads[(size_t) targetPad];
            target.name = file.getFileNameWithoutExtension();
            target.file = file;
            target.builtIn = -1;
            target.start = target.end = 0.0;
            target.tune = 0.0f;
        }
        else if (i.type == Type::sampler)
        {
            i.sampler.builtIn = -1;
            i.sampler.root = detectedRoot;
            i.sampler.file = file;
            i.sampler.start = i.sampler.end = 0.0;
        }
    });
    play (shownType == Type::drums ? Instrument::firstPadNote + targetPad : getInstrument()->sampler.root);
    engine.handleMidi (juce::MidiMessage::noteOff (1, shownType == Type::drums ? Instrument::firstPadNote + targetPad : getInstrument()->sampler.root));
}

bool InstrumentPanel::isInterestedInFileDrag (const juce::StringArray&)     { return shownType == Type::drums || shownType == Type::sampler; }

bool InstrumentPanel::isInterestedInDragSource (const SourceDetails& details)
{
    const auto* dragged = Browser::getDragged (details);
    return dragged != nullptr && (dragged->sound.has_value() || (SampleIndex::isSample (dragged->file) && isInterestedInFileDrag ({})));
}

void InstrumentPanel::itemDropped (const SourceDetails& details)
{
    const auto* dragged = Browser::getDragged (details);
    if (dragged == nullptr)
        return;

    if (dragged->sound.has_value() && dragged->isSample && shownType == Type::drums && dragged->sound->instrument.type == Type::sampler)
    {
        const int target = juce::jmax (0, getPadAt (details.localPosition));
        const int builtIn = dragged->sound->instrument.sampler.builtIn;
        if (builtIn >= 0)
        {
            const auto freshPad = SoundLibrary::makePad (builtIn);
            edit ([&] (Instrument& i)
            {
                if (target < (int) i.pads.size())
                    i.pads[(size_t) target] = freshPad;
            });
            play (Instrument::firstPadNote + target);
            return;
        }
    }

    if (! dragged->sound.has_value())
        filesDropped ({ dragged->file.getFullPathName() }, details.localPosition.x, details.localPosition.y);
    else if (onSoundDropped)
        onSoundDropped (*dragged->sound);
}

void InstrumentPanel::filesDropped (const juce::StringArray& files, int x, int y)
{
    // Several files at once fill the pads from the one under the mouse.
    const bool drums = shownType == Type::drums;
    int target = drums ? juce::jmax (0, getSlot (juce::jmax (0, getPadAt ({ x, y })))) : 0;
    const auto order = getInstrument()->getPadOrder();

    for (const auto& path : files)
    {
        if (target >= Instrument::numPads || (shownType == Type::sampler && target > 0))
            break;

        loadSample (juce::File (path), drums ? order[(size_t) target] : 0);
        ++target;
    }
}

//==============================================================================
void InstrumentPanel::updateWave()
{
    const auto& sampler = getInstrument()->sampler;

    const bool sameSound = std::exchange (waveSound, sampler.builtIn) == sampler.builtIn;

    if (std::exchange (waveFile, sampler.file) == sampler.file && sameSound && ! wave.empty())
        return;

    wave.clear();
    waveLength = 0.0;
    constexpr int columns = 400;

    if (sampler.builtIn >= 0)
    {
        constexpr double rate = 48000.0;
        const auto sound = SampleStore::get().getBuiltIn (sampler.builtIn, rate);
        const int length = sound->getNumSamples();
        waveLength = length / rate;

        for (int i = 0; i < columns; ++i)
            wave.push_back (sound->getMagnitude (0, length * i / columns, juce::jmax (1, length * (i + 1) / columns - length * i / columns)));

        return;
    }

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (waveFile));

    if (reader == nullptr || reader->lengthInSamples <= 0)
        return;

    waveLength = (double) reader->lengthInSamples / reader->sampleRate;

    for (int i = 0; i < columns; ++i)
    {
        const auto from = reader->lengthInSamples * i / columns, to = reader->lengthInSamples * (i + 1) / columns;
        juce::Range<float> range[2];
        reader->readMaxLevels (from, juce::jmax ((juce::int64) 1, to - from), range, juce::jmin (2, (int) reader->numChannels));
        wave.push_back (juce::jmax (-range[0].getStart(), range[0].getEnd()));
    }
}

int InstrumentPanel::getSlot (int index) const
{
    const auto order = getInstrument()->getPadOrder();
    return (int) (std::find (order.begin(), order.end(), index) - order.begin());
}

juce::Rectangle<int> InstrumentPanel::getPadBounds (int index) const
{
    index = getSlot (index);
    const int width = padArea.getWidth() / 4, height = padArea.getHeight() / 4;
    return juce::Rectangle<int> (padArea.getX() + index % 4 * width, padArea.getY() + index / 4 * height, width, height).reduced (2);
}

int InstrumentPanel::getPadAt (juce::Point<int> point) const
{
    if (shownType == Type::drums)
        for (int i = 0; i < Instrument::numPads; ++i)
            if (getPadBounds (i).contains (point))
                return i;

    return -1;
}

void InstrumentPanel::play (int pitch)
{
    if (onSound)
        onSound (trackID);

    engine.handleMidi (juce::MidiMessage::noteOn (1, pitch, 0.8f));
}

void InstrumentPanel::mouseDown (const juce::MouseEvent& e)
{
    session.finishGesture();

    if (const int hit = getPadAt (e.getPosition()); hit >= 0)
    {
        pad = soundingPad = hit;
        play (Instrument::firstPadNote + hit);
        refresh();

        if (e.mods.isPopupMenu())
            showPadMenu();

        return;
    }

    waveDrag = 0;

    if (shownType == Type::sampler && waveArea.contains (e.getPosition()) && waveLength > 0.0)
    {
        const auto& s = getInstrument()->sampler;
        const double time = (e.x - waveArea.getX()) * waveLength / waveArea.getWidth(), end = s.end > 0.0 ? s.end : waveLength;
        waveDrag = std::abs (time - s.start) <= std::abs (time - end) ? 1 : 2;
        mouseDrag (e);
    }
}

void InstrumentPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (waveDrag == 0)
        return;

    const double time = juce::jlimit (0.0, waveLength, (e.x - waveArea.getX()) * waveLength / waveArea.getWidth());
    edit ([&] (Instrument& i)
    {
        auto& s = i.sampler;
        const double end = s.end > 0.0 ? s.end : waveLength;

        if (waveDrag == 1)
            s.start = juce::jlimit (0.0, juce::jmax (0.0, end - 0.005), time);
        else
            s.end = juce::jmax (s.start + 0.005, time);
    }, "region");
}

void InstrumentPanel::mouseUp (const juce::MouseEvent&)
{
    if (soundingPad >= 0)
        engine.handleMidi (juce::MidiMessage::noteOff (1, Instrument::firstPadNote + std::exchange (soundingPad, -1)));

    waveDrag = 0;
    session.finishGesture();
    repaint();
}

void InstrumentPanel::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
    const auto* instrument = getInstrument();

    if (instrument == nullptr)
        return;

    if (shownType == Type::drums)
    {
        for (int i = 0; i < (int) instrument->pads.size(); ++i)
        {
            const auto bounds = getPadBounds (i);
            const auto& p = instrument->pads[(size_t) i];
            const int slot = getSlot (i);
            const auto colour = getPadColour (slot);
            g.setColour (i == soundingPad ? Colours::clipBody (colour, true) : Colours::tinted (Colours::line, colour, i == pad ? 0.6f : 0.28f));
            g.fillRoundedRectangle (bounds.toFloat(), 4.0f);
            g.setColour (colour.withAlpha (0.8f));

            if (i == pad)
            {
                g.setColour (Colours::accent);
                g.drawRoundedRectangle (bounds.toFloat().reduced (0.5f), 4.0f, 1.0f);
                g.setColour (colour.withAlpha (0.8f));
            }

            g.fillRoundedRectangle (bounds.withWidth (3).toFloat(), 1.5f);

            g.setColour (Colours::text);
            g.setFont (juce::FontOptions (13.0f));
            g.drawFittedText (p.name, bounds.reduced (6, 1).withTrimmedTop (9), juce::Justification::centred, 1);
            g.setColour (Colours::text.withAlpha (0.6f));
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (padKeys.substring (slot, slot + 1).toUpperCase(), bounds.reduced (8, 3), juce::Justification::topLeft);
        }

        // Everything in this box belongs to the selected pad.
        g.setColour (Colours::background);
        g.fillRoundedRectangle (padBox.toFloat(), 4.0f);
        g.setColour (getPadColour (getSlot (pad)));
        g.fillRoundedRectangle (padBox.withWidth (4).toFloat(), 2.0f);
    }
    else if (shownType == Type::sampler)
    {
        g.setColour (Colours::lane);
        g.fillRect (waveArea);

        if (wave.empty())
        {
            g.setColour (Colours::dim);
            g.setFont (juce::FontOptions (13.0f));
            g.drawText ("Sample hier ablegen", waveArea, juce::Justification::centred);
            return;
        }

        g.setColour (Colours::wave);

        for (int x = 0; x < waveArea.getWidth(); ++x)
        {
            const float level = juce::jmin (1.0f, wave[(size_t) (x * (int) wave.size() / waveArea.getWidth())]);
            const int height = juce::jmax (1, juce::roundToInt (level * (float) (waveArea.getHeight() - 4)));
            g.fillRect (waveArea.getX() + x, waveArea.getCentreY() - height / 2, 1, height);
        }

        const auto& s = instrument->sampler;
        const auto toX = [this] (double time) { return waveArea.getX() + juce::roundToInt (time / waveLength * waveArea.getWidth()); };
        const int from = toX (s.start), to = toX (s.end > 0.0 ? s.end : waveLength);
        g.setColour (Colours::lane.withAlpha (0.7f));
        g.fillRect (juce::Rectangle<int>::leftTopRightBottom (waveArea.getX(), waveArea.getY(), from, waveArea.getBottom()));
        g.fillRect (juce::Rectangle<int>::leftTopRightBottom (to, waveArea.getY(), waveArea.getRight(), waveArea.getBottom()));
        g.setColour (Colours::accent);
        g.fillRect (from, waveArea.getY(), 2, waveArea.getHeight());
        g.fillRect (to - 2, waveArea.getY(), 2, waveArea.getHeight());
    }
}

void InstrumentPanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);

    if (shownType == Type::none || shownType == Type::empty)
    {
        soundButton.setBounds (area.withSizeKeepingCentre (220, 28));
        return;
    }

    if (shownType == Type::drums)
    {
        // The kit with its pads above, the selected pad below
        soundButton.setBounds (area.removeFromTop (24).reduced (2, 0));
        area.removeFromTop (4);
        padBox = area.removeFromBottom (24 + 3 * 22 + 16).reduced (2, 0);
        area.removeFromBottom (6);
        padArea = area;
        area = padBox.reduced (10, 6);
        auto top = area.removeFromTop (24);
        loadButton.setBounds (top.removeFromRight (100));
        top.removeFromRight (4);
        padButton.setBounds (top.removeFromRight (116));
        title.setBounds (top);
        area.removeFromTop (4);
    }
    else
    {
        auto top = area.removeFromTop (24);

        if (loadButton.isVisible())
        {
            loadButton.setBounds (top.removeFromRight (96));
            top.removeFromRight (4);
        }

        if (autoRootButton.isVisible())
        {
            autoRootButton.setBounds (top.removeFromRight (74));
            top.removeFromRight (4);
        }

        if (soundButton.isVisible())
            soundButton.setBounds (top.removeFromRight (170));

        title.setBounds (top);
        area.removeFromTop (6);
    }

    if (shownType == Type::sampler)
    {
        auto toggles = area.removeFromBottom (24);
        const int w = toggles.getWidth() / 4;
        oneShot.setBounds (toggles.removeFromLeft (w));
        mono.setBounds (toggles.removeFromLeft (w));
        reverse.setBounds (toggles.removeFromLeft (w));
        loop.setBounds (toggles);
        waveArea = area.removeFromTop (juce::jmax (34, area.getHeight() - 8 * 22 - 10));
        area.removeFromTop (6);
    }

    const int columns = shownType == Type::synth ? 2 : 1;
    const int perColumn = ((int) rows.size() + columns - 1) / columns;

    for (int i = 0; i < (int) rows.size(); ++i)
    {
        const int width = area.getWidth() / columns, height = juce::jmin (26, area.getHeight() / juce::jmax (1, perColumn));
        auto cell = juce::Rectangle<int> (area.getX() + i / perColumn * width, area.getY() + i % perColumn * height, width, height).reduced (1);
        rows[(size_t) i]->label.setBounds (cell.removeFromLeft (92));
        rows[(size_t) i]->slider.setBounds (cell);
    }
}
