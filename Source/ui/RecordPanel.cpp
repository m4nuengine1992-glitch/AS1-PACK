#include "RecordPanel.h"
#include "Shortcuts.h"
#include "../engine/AudioRepair.h"

namespace
{
constexpr double roomLead = 0.4, roomLength = 3.0;      // the click of the mouse is not part of the room
constexpr float lowest = -60.0f, targetFrom = -18.0f, targetTo = -6.0f;

double getNow()                                         { return juce::Time::getMillisecondCounterHiRes() * 0.001; }

juce::String withComma (double value, int decimals)
{
    return (decimals > 0 ? juce::String (value, decimals) : juce::String (juce::roundToInt (value))).replaceCharacter ('.', ',').replaceCharacter ('-', juce::juce_wchar (0x2212));
}
}

RecordPanel::RecordPanel (Session& s, PlaybackEngine& e, DeviceIO& d, juce::AudioDeviceManager& m, juce::File roomFile)
    : session (s), engine (e), output (d), devices (m), room (std::move (roomFile))
{
    for (auto* title : { &latencyTitle, &roomTitle, &keepTitle })
        title->setFont (juce::FontOptions (15.0f, juce::Font::bold));

    input.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    latencyTitle.setText ("Latenz", juce::dontSendNotification);
    roomTitle.setText ("Raum", juce::dontSendNotification);
    keepTitle.setText (utf8 ("Rückwirkende Aufnahme"), juce::dontSendNotification);

    for (auto* label : { &latencyInfo, &roomInfo, &keepInfo, &space })
        label->setColour (juce::Label::textColourId, Colours::dim);

    for (auto* label : { &latencyInfo, &roomInfo, &keepInfo })
        label->setJustificationType (juce::Justification::topLeft);

    for (auto* label : { &input, &level, &cutTitle, &latencyTitle, &delay, &latency, &latencyInfo, &roomTitle, &roomInfo, &keepTitle, &keepInfo, &space })
    {
        label->setMinimumHorizontalScale (1.0f);
        label->setBorderSize ({ 0, 0, 0, 0 });
        addAndMakeVisible (label);
    }

    deviceButton.onClick = [this] { if (onDevice) onDevice(); };
    latencyButton.onClick = [this] { start (Test::latency); };
    roomButton.onClick = [this] { start (Test::room); };
    keepButton.onClick = [this] { if (onKeep) onKeep(); };
    monitoring.onClick = [this] { if (onMonitoring) onMonitoring(); };
    monitoring.setClickingTogglesState (false);
    direct.onClick = [this] { if (onDirect) onDirect (direct.getToggleState()); };
    direct.setTooltip (utf8 ("Führt den Eingang direkt zum Ausgang. Die Latenz der Plugins entfällt, aufgenommen und abgemischt wird unverändert"));
    cutTitle.setText ("Low Cut", juce::dontSendNotification);
    lowCut.addItem ("Aus", 1);

    for (const int hertz : { 60, 80, 100, 120 })
        lowCut.addItem (juce::String (hertz) + " Hz", hertz);

    lowCut.setTooltip (utf8 ("Entfernt tiefe Störungen wie Trittschall und Rumpeln am Eingang. Gilt für Pegel, Monitoring und Aufnahme"));
    lowCut.onChange = [this]
    {
        output.getInputFilter().setLowCut (lowCut.getSelectedId() > 1 ? lowCut.getSelectedId() : 0);
        changeFilter();
    };
    hum.setTooltip (utf8 ("Entfernt 50 Hz samt Obertönen am Eingang, nach Raum aufnehmen auch 60 Hz. Gilt für Pegel, Monitoring und Aufnahme"));
    hum.onClick = [this]
    {
        output.getInputFilter().setHum (hum.getToggleState() ? mains : 0.0);
        changeFilter();
    };
    showFilter();
    tuneButton.onClick = [this] { chooseMode(); };
    tuneButton.setTooltip (utf8 ("Sucht für das aktive Mikrofon und den aktiven Ausgang den kleinsten Puffer ohne Aussetzer"));
    Shortcuts::get().setTip (monitoring, utf8 ("Eingang der aufnahmebereiten Spuren durch deren Plugins abhören"), Action::monitor);
    Shortcuts::get().setTip (keepButton, utf8 ("Übernimmt den zuletzt empfangenen Eingang als Take auf die aufnahmebereiten Spuren"), Action::keepInput);
    latencyButton.setTooltip (utf8 ("Spielt drei kurze Testsignale über die Kopfhörer und misst ihren Weg durch das Mikrofon"));
    roomButton.setTooltip (utf8 ("Nimmt drei Sekunden Stille auf und misst das Grundrauschen"));

    correction.setRange (-200.0, 500.0, 0.1);
    correction.setTextValueSuffix (" ms");
    correction.setDoubleClickReturnValue (true, 0.0);
    correction.setTextBoxStyle (juce::Slider::TextBoxRight, false, 84, 24);
    correction.setTooltip (utf8 ("Korrektur zusätzlich zur Latenz des Treibers. Höhere Werte legen Aufnahmen früher."));
    correction.onValueChange = [this] { if (onCorrection) onCorrection ({ correction.getValue(), false }); };

    for (auto* component : std::initializer_list<juce::Component*> { &deviceButton, &latencyButton, &tuneButton, &direct, &hum, &lowCut, &roomButton, &keepButton, &monitoring, &correction })
    {
        component->setWantsKeyboardFocus (false);
        addAndMakeVisible (component);
    }

    setWantsKeyboardFocus (true);
    showRoom();
    setSize (520, 556);
}

RecordPanel::~RecordPanel()
{
    if (test != Test::none)
        output.endTest();
}

void RecordPanel::chooseMode()
{
    if (tuner.isRunning())
    {
        tuner.cancel(); // the same button
        latencyInfo.setText (utf8 ("Abgebrochen, vorherige Einstellung wiederhergestellt."), juce::dontSendNotification);

        if (onSwitched)
            onSwitched();

        return;
    }

    juce::PopupMenu menu;

    if (getInputNames && ! getInputNames().isEmpty()) // without a microphone it would keep a stand-in
        for (const auto& mode : tuner.getModes())
            menu.addItem ((mode.type.contains ("Low Latency") ? juce::String ("Geteilter Modus (Low Latency)") : mode.isExclusive ? utf8 ("Exklusiver Modus, andere Programme bleiben stumm") : mode.type)
                            + (mode.isCurrent ? ", aktiv: kleinsten Puffer suchen" : ""), [this, type = mode.type]
            {
                if (session.isRecording() || test != Test::none)
                    return;

                engine.stop();
                latencyInfo.setText (utf8 ("Puffergrößen werden geprüft..."), juce::dontSendNotification);
                tuner.start (type, getNow());
            });

    if (menu.getNumItems() == 0)
    {
        latencyInfo.setText (utf8 ("Für dieses Audiogerät ist kein schnellerer Modus verfügbar."), juce::dontSendNotification);
        return;
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (tuneButton).withDeletionCheck (*this));
}

void RecordPanel::showTuned (const LatencyTuner::Result& result)
{
    using State = LatencyTuner::Result::State;
    juce::String text;

    switch (result.state)
    {
        case State::faster:     text = "Treiberlatenz von " + withComma (1000.0 * result.before, 1) + " auf " + withComma (1000.0 * result.after, 1) + " ms verringert, Puffer "
                                         + juce::String (result.buffer) + utf8 (" Samples. Latenz jetzt neu messen. Bei Aussetzern den Puffer unter Audiogerät erhöhen."); break;
        case State::notFaster:  text = utf8 ("Dieser Modus ist nicht schneller. Vorherige Einstellung wiederhergestellt."); break;
        case State::unsteady:   text = utf8 ("Keine Puffergröße ohne Aussetzer gefunden. Vorherige Einstellung wiederhergestellt."); break;
        case State::failed:     text = utf8 ("Das Audiogerät unterstützt diesen Modus nicht oder wird von einem anderen Programm verwendet. Vorherige Einstellung wiederhergestellt."); break;
        case State::lost:       text = utf8 ("Audiogerät nicht mehr erreichbar. Bitte unter Audiogerät neu auswählen."); break;
    }

    latencyInfo.setText (text, juce::dontSendNotification);

    if (onSwitched && result.state != State::lost)
        onSwitched();
}

void RecordPanel::start (Test wanted)
{
    if (test != Test::none)
    {
        output.endTest(); // the same button cancels it
        return;
    }

    const auto names = getInputNames ? getInputNames() : juce::StringArray();
    auto& info = wanted == Test::latency ? latencyInfo : roomInfo;

    if (names.isEmpty() || session.isRecording())
    {
        info.setText (names.isEmpty() ? utf8 ("Kein Eingang aktiv. Bitte ein Mikrofon auswählen.") : utf8 ("Während der Aufnahme nicht möglich."), juce::dontSendNotification);
        return;
    }

    engine.stop();
    const double rate = engine.getSampleRate();
    auto signal = wanted == Test::latency ? LatencyTest::makeSignal (rate) : std::vector<float> ((size_t) ((roomLead + roomLength) * rate), 0.0f);
    testEnd = getNow() + (double) signal.size() / rate + 2.0;
    output.startTest (std::make_unique<InputTest> (std::move (signal), getInput ? getInput() : 0, rate));
    test = wanted;
}

void RecordPanel::finishLatency (const InputTest& done)
{
    const auto result = LatencyTest::evaluate (done.getRecorded(), done.rate);
    juce::String text;

    switch (result.state)
    {
        case LatencyTest::Result::State::silent:
            text = utf8 ("Kein Eingangssignal. Mikrofon und Stummschaltung prüfen. Die Korrektur bleibt unverändert.");
            break;

        case LatencyTest::Result::State::notFound:
            text = utf8 ("Testsignal nicht erkannt. Kopfhörer lauter stellen und direkt an das Mikrofon halten. Die Korrektur bleibt unverändert.");
            break;

        case LatencyTest::Result::State::unsteady:
            text = utf8 ("Die Messungen weichen um ") + withComma (1000.0 * result.spread, 1) + utf8 (" ms voneinander ab. Die Korrektur bleibt unverändert.");
            break;

        case LatencyTest::Result::State::good:
        {
            const double ms = 1000.0 * (result.seconds - engine.getDeviceLatency());

            if (onCorrection)
                onCorrection ({ juce::jlimit (-200.0, 500.0, ms), true });

            text = "Gemessen: " + withComma (1000.0 * result.seconds, 1) + utf8 (" ms gesamt. Die Korrektur ist für dieses Audiogerät und diese Puffergröße gespeichert.");
            break;
        }
    }

    latencyInfo.setText (text, juce::dontSendNotification);
}

void RecordPanel::finishRoom (const InputTest& done)
{
    const auto& sound = done.getRecorded();
    const int first = juce::jmin ((int) sound.size() - 1, juce::roundToInt (roomLead * done.rate)), length = (int) sound.size() - first;
    juce::AudioBuffer<float> silence (1, length);
    silence.copyFrom (0, 0, sound.data() + first, length);
    const float loudness = silence.getRMSLevel (0, 0, length), peak = silence.getMagnitude (0, length);

    if (peak < 1.0e-5f)
        roomInfo.setText (utf8 ("Kein Eingangssignal. Mikrofon und Stummschaltung prüfen."), juce::dontSendNotification);
    else if (peak > 10.0f * loudness)
        roomInfo.setText (utf8 ("Einzelnes Geräusch in der Aufnahme, nicht gespeichert. Bitte wiederholen."), juce::dontSendNotification);
    else
    {
        // The profile has to sound like the recordings, what to do about the room depends on the bare microphone.
        const auto rumble = describeRumble (silence, done.rate);
        const auto& used = output.getInputFilter();
        InputFilter filter;
        filter.setLowCut (used.getLowCut());
        filter.setHum (used.getHum());
        filter.prepare (done.rate, 1);

        if (filter.update())
        {
            const juce::AudioBuffer<float> bare (silence);
            filter.process (0, bare.getReadPointer (0), silence.getWritePointer (0), length);
        }

        const juce::TemporaryFile temporary (room);
        bool written = room.getParentDirectory().createDirectory().wasOk();

        if (std::unique_ptr<juce::OutputStream> stream = temporary.getFile().createOutputStream(); written && stream != nullptr)
        {
            juce::WavAudioFormat format;
            const auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (done.rate).withNumChannels (1).withBitsPerSample (32)
                                                                    .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
            written = writer != nullptr && writer->writeFromAudioSampleBuffer (silence, 0, length) && writer->flush();
        }
        else
            written = false;

        if (written && temporary.overwriteTargetFileWithTemporary())
        {
            showRoom();

            if (rumble.isNotEmpty())
                roomInfo.setText (roomInfo.getText() + " " + rumble, juce::dontSendNotification);
        }
        else
            roomInfo.setText (utf8 ("Speichern fehlgeschlagen: ") + room.getFullPathName(), juce::dontSendNotification);
    }
}

juce::String RecordPanel::describeRumble (const juce::AudioBuffer<float>& bare, double rate)
{
    const auto found = AudioRepair::findHum ([&] (auto& piece, juce::int64 start) { piece.copyFrom (0, 0, bare, 0, (int) start, piece.getNumSamples()); }, 1, bare.getNumSamples(), rate);

    if (! found.empty())
    {
        // All of them are overtones of the mains.
        double off50 = 0.0, off60 = 0.0;

        for (const double frequency : found)
        {
            off50 += std::abs (frequency / 50.0 - std::round (frequency / 50.0));
            off60 += std::abs (frequency / 60.0 - std::round (frequency / 60.0));
        }

        mains = off60 < off50 ? 60.0 : 50.0;

        if (hum.getToggleState())
            output.getInputFilter().setHum (mains);

        return "Netzbrummen bei " + juce::String (juce::roundToInt (mains)) + " Hz erkannt" + (hum.getToggleState() ? ", wird gefiltert." : utf8 (": Netzbrummen filtern einschalten."));
    }

    // How much of it is below the voice
    InputFilter filter;
    filter.setLowCut (80.0);
    filter.prepare (rate, 1);
    filter.update();
    juce::AudioBuffer<float> rest (1, bare.getNumSamples());
    filter.process (0, bare.getReadPointer (0), rest.getWritePointer (0), rest.getNumSamples());
    const int from = rest.getNumSamples() / 4, count = rest.getNumSamples() - from;
    const float all = bare.getRMSLevel (0, from, count);

    if (all > 0.001f && rest.getRMSLevel (0, from, count) < 0.5f * all)
        return output.getInputFilter().getLowCut() > 0.0 ? utf8 ("Tiefe Störungen erkannt, Low Cut ist aktiv.") : utf8 ("Tiefe Störungen erkannt: Low Cut auf 80 Hz stellen.");

    return {};
}

void RecordPanel::changeFilter()
{
    if (room.existsAsFile())
        roomInfo.setText (utf8 ("Filter geändert. Raum für das Rauschprofil erneut aufnehmen."), juce::dontSendNotification);

    if (onFilter)
        onFilter();
}

void RecordPanel::showFilter()
{
    const auto& filter = output.getInputFilter();
    const int hertz = juce::roundToInt (filter.getLowCut());
    lowCut.setSelectedId (hertz > 1 ? hertz : 1, juce::dontSendNotification);
    hum.setToggleState (filter.getHum() > 0.0, juce::dontSendNotification);

    if (filter.getHum() > 0.0)
        mains = filter.getHum();
}

void RecordPanel::showRoom()
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (room));

    if (reader == nullptr || reader->lengthInSamples <= 0)
    {
        roomInfo.setText (utf8 ("Drei Sekunden Stille mit eingeschaltetem Mikrofon als Rauschprofil aufnehmen."), juce::dontSendNotification);
        return;
    }

    juce::AudioBuffer<float> sound (1, (int) juce::jmin (reader->lengthInSamples, (juce::int64) 10 * 192000));
    reader->read (&sound, 0, sound.getNumSamples(), 0, true, false);
    const float dB = juce::Decibels::gainToDecibels (sound.getRMSLevel (0, 0, sound.getNumSamples()), -120.0f);
    roomInfo.setText ("Grundrauschen " + withComma (dB, 0) + " dB, aufgenommen am " + room.getLastModificationTime().formatted ("%d.%m.%Y, %H:%M") + " Uhr."
                        + (dB > -50.0f ? utf8 (" Hoher Wert: Störquellen abschalten oder Abstand zum Mikrofon verringern.") : juce::String()), juce::dontSendNotification);
}

juce::String RecordPanel::describeLevel (bool hasInput) const
{
    switch (check.getState (hasInput))
    {
        case InputCheck::State::noInput:    return utf8 ("Kein Eingang aktiv. Bitte ein Mikrofon auswählen.");
        case InputCheck::State::dead:       return utf8 ("Kein Eingangssignal. Mikrofon und Stummschaltung prüfen.");
        case InputCheck::State::waiting:    return utf8 ("Zum Einpegeln die lauteste Stelle des Parts einsingen.");
        case InputCheck::State::tooSoft:    return utf8 ("Pegel niedrig. Eingangsverstärkung erhöhen.");
        case InputCheck::State::good:       return "Pegel im Zielbereich.";
        case InputCheck::State::close:      return utf8 ("Kaum Reserve. Eingangsverstärkung etwas reduzieren.");
        case InputCheck::State::clipping:   return utf8 ("Übersteuert. Eingangsverstärkung am Mikrofon reduzieren.");
    }

    return {};
}

juce::String RecordPanel::describeSpace() const
{
    int channels = 0;

    for (const auto& track : session.getSong().tracks)
        if (track.armed && ! track.isInstrument())
            channels += track.inputRight >= 0 ? 2 : 1;

    if (channels == 0)
        return utf8 ("Keine Spur aufnahmebereit. Spur über R aktivieren.");

    auto folder = session.getAudioFolder();

    while (! folder.exists() && folder != folder.getParentDirectory())
        folder = folder.getParentDirectory();

    const auto bytes = folder.getBytesFreeOnVolume();

    if (bytes <= 0)
        return {};

    const auto minutes = (juce::int64) ((double) bytes / (4.0 * channels * engine.getSampleRate() * 60.0));
    return "Freie Aufnahmezeit: " + (minutes >= 6000 ? utf8 ("über 100 h") : minutes >= 60 ? juce::String (minutes / 60) + " h " + juce::String (minutes % 60) + " min" : juce::String (minutes) + " min");
}

void RecordPanel::update (float inputPeak)
{
    if (test != Test::none)
    {
        const auto* running = output.getTest();
        const bool aborted = running == nullptr || ! isShowing() || getNow() > testEnd;

        if (aborted || running->isDone())
        {
            const auto done = output.endTest();
            const auto what = std::exchange (test, Test::none);

            if (! aborted && juce::exactlyEqual (done->rate, engine.getSampleRate()))
                what == Test::latency ? finishLatency (*done) : finishRoom (*done);
            else
                (what == Test::latency ? latencyInfo : roomInfo).setText ("Messung abgebrochen.", juce::dontSendNotification);
        }
        else
            (test == Test::latency ? latencyInfo : roomInfo).setText ((test == Test::latency ? juce::String ("Messung ") : juce::String ("Aufnahme "))
                                                                        + juce::String (juce::roundToInt (100.0 * running->getProgress())) + " %", juce::dontSendNotification);
    }

    if (tuner.isRunning())
        if (const auto result = tuner.update (getNow()))
            showTuned (*result);

    if (! isShowing())
        return;

    const auto names = getInputNames ? getInputNames() : juce::StringArray();
    const bool recording = session.isRecording(), testing = test != Test::none || tuner.isRunning();
    const double now = getNow();

    if (test != Test::latency) // the sweeps say nothing about a voice
        check.add (inputPeak, now);

    shown = juce::jmax (inputPeak, shown * 0.85f);

    if (inputPeak >= held || now > heldUntil)
    {
        held = inputPeak;
        heldUntil = now + 2.0;
    }

    const auto state = check.getState (! names.isEmpty());
    level.setText (describeLevel (! names.isEmpty()), juce::dontSendNotification);
    level.setColour (juce::Label::textColourId, state == InputCheck::State::clipping ? Colours::red : Colours::text);
    input.setText (names.isEmpty() ? juce::String ("Kein Eingang") : names[juce::jlimit (0, names.size() - 1, getInput ? getInput() : 0)], juce::dontSendNotification);
    monitoring.setToggleState (isMonitoring && isMonitoring(), juce::dontSendNotification);
    direct.setToggleState (isDirect && isDirect(), juce::dontSendNotification);

    const auto current = getCorrection ? getCorrection() : LatencyCorrections::Correction();
    latency.setText ("Treiber " + withComma (1000.0 * engine.getDeviceLatency(), 1) + " ms, Korrektur" + (current.measured ? " (gemessen):" : ":"), juce::dontSendNotification);

    // What the singer hears of themselves: in, through the program and out again
    const double plugins = direct.getToggleState() ? 0.0 : engine.getPluginLatency();
    delay.setText (utf8 ("Mithören: ") + withComma (juce::jmax (0.0, 1000.0 * (engine.getDeviceLatency() + plugins) + current.ms), 1) + " ms"
                     + (plugins > 0.0 ? ", davon Plugins " + withComma (1000.0 * plugins, 1) + " ms" : juce::String()) + (current.measured ? "" : ", nicht gemessen"), juce::dontSendNotification);

    if (! correction.isMouseButtonDown() && ! correction.hasKeyboardFocus (true))
        correction.setValue (current.ms, juce::dontSendNotification);

    const double kept = engine.getKeptInputSeconds();
    keepInfo.setText (recording ? utf8 ("Während der Aufnahme nicht aktiv.")
                                : utf8 ("Im Puffer: ") + juce::String ((int) kept) + utf8 (" s. War die Wiedergabe aktiv, liegt der Take an der gesungenen Stelle, sonst am Abspielkopf."), juce::dontSendNotification);

    lowCut.setEnabled (! recording && ! testing);
    hum.setEnabled (! recording && ! testing);
    deviceButton.setEnabled (! recording && ! testing);
    correction.setEnabled (! recording && ! testing);
    latencyButton.setEnabled (! recording && test != Test::room && ! tuner.isRunning());
    roomButton.setEnabled (! recording && test != Test::latency && ! tuner.isRunning());
    tuneButton.setEnabled (! recording && test == Test::none);
    tuneButton.setButtonText (tuner.isRunning() ? "Abbrechen" : "Latenz verringern");
    latencyButton.setButtonText (test == Test::latency ? "Abbrechen" : "Latenz messen");
    roomButton.setButtonText (test == Test::room ? "Abbrechen" : "Raum aufnehmen");
    keepButton.setEnabled (! recording && ! testing && kept >= 1.0);

    if (ticks++ % 30 == 0) // the disk does not have to be asked all the time
        space.setText (describeSpace(), juce::dontSendNotification);

    repaint (meterArea.expanded (0, 20));
}

void RecordPanel::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    g.setColour (Colours::line);

    for (const auto& line : lines)
        g.fillRect (line);

    const auto toX = [this] (float dB) { return (float) meterArea.getX() + (float) meterArea.getWidth() * juce::jlimit (0.0f, 1.0f, (dB - lowest) / -lowest); };
    const auto area = meterArea.toFloat();
    g.setColour (Colours::lane);
    g.fillRect (area);
    g.setColour (Colours::key);
    g.fillRect (area.withLeft (toX (targetFrom)).withRight (toX (targetTo)));

    const float dB = juce::Decibels::gainToDecibels (shown, lowest), peak = juce::Decibels::gainToDecibels (held, lowest);
    g.setColour (peak > -0.2f ? Colours::red : Colours::wave);
    g.fillRect (area.withRight (toX (dB)).reduced (0.0f, 5.0f));

    if (peak > lowest)
        g.fillRect (area.withX (toX (peak) - 1.0f).withWidth (2.0f));

    g.setFont (juce::FontOptions (12.0f));
    g.setColour (Colours::dim);

    for (const int mark : { -48, -36, -24, -18, -12, -6, 0 })
    {
        const auto x = juce::roundToInt (toX ((float) mark));
        g.drawText (withComma (mark, 0), juce::Rectangle<int> (x - 20, meterArea.getBottom() + 2, 40, 14).constrainedWithin (getLocalBounds().reduced (12, 0)),
                    mark == 0 ? juce::Justification::centredRight : juce::Justification::centred);
    }
}

void RecordPanel::resized()
{
    auto area = getLocalBounds().reduced (16, 14);
    lines.clear();
    const auto divide = [&]
    {
        area.removeFromTop (12);
        lines.push_back (area.removeFromTop (1));
        area.removeFromTop (12);
    };

    auto row = area.removeFromTop (26);
    deviceButton.setBounds (row.removeFromRight (120));
    input.setBounds (row.withTrimmedRight (10));
    area.removeFromTop (10);
    meterArea = area.removeFromTop (24);
    area.removeFromTop (20);
    level.setBounds (area.removeFromTop (22));
    area.removeFromTop (4);
    row = area.removeFromTop (24);
    monitoring.setBounds (row.removeFromLeft (130));
    direct.setBounds (row.removeFromLeft (240));
    area.removeFromTop (6);
    row = area.removeFromTop (26);
    cutTitle.setBounds (row.removeFromLeft (62));
    lowCut.setBounds (row.removeFromLeft (92));
    row.removeFromLeft (16);
    hum.setBounds (row.removeFromLeft (200));
    divide();

    row = area.removeFromTop (26);
    latencyButton.setBounds (row.removeFromRight (130));
    row.removeFromRight (6);
    tuneButton.setBounds (row.removeFromRight (140));
    latencyTitle.setBounds (row);
    area.removeFromTop (6);
    delay.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);
    row = area.removeFromTop (24);
    latency.setBounds (row.removeFromLeft (262));
    correction.setBounds (row);
    area.removeFromTop (4);
    latencyInfo.setBounds (area.removeFromTop (44));
    latencyInfo.setText (latencyInfo.getText().isEmpty() ? utf8 ("Zum Messen die Kopfhörer direkt an das Mikrofon halten, nicht aufsetzen.") : latencyInfo.getText(), juce::dontSendNotification);
    divide();

    row = area.removeFromTop (26);
    roomButton.setBounds (row.removeFromRight (130));
    roomTitle.setBounds (row);
    area.removeFromTop (4);
    roomInfo.setBounds (area.removeFromTop (54));
    divide();

    row = area.removeFromTop (26);
    keepButton.setBounds (row.removeFromRight (160));
    keepTitle.setBounds (row);
    area.removeFromTop (4);
    keepInfo.setBounds (area.removeFromTop (36));
    area.removeFromTop (6);
    space.setBounds (area.removeFromTop (20));
}
