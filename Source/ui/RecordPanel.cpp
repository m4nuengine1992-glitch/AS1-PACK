#include "RecordPanel.h"
#include "Shortcuts.h"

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

RecordPanel::RecordPanel (Session& s, PlaybackEngine& e, DeviceIO& d, juce::File roomFile)
    : session (s), engine (e), output (d), room (std::move (roomFile))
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

    for (auto* label : { &input, &level, &latencyTitle, &latency, &latencyInfo, &roomTitle, &roomInfo, &keepTitle, &keepInfo, &space })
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

    for (auto* component : std::initializer_list<juce::Component*> { &deviceButton, &latencyButton, &roomButton, &keepButton, &monitoring, &correction })
    {
        component->setWantsKeyboardFocus (false);
        addAndMakeVisible (component);
    }

    setWantsKeyboardFocus (true);
    showRoom();
    setSize (520, 466);
}

RecordPanel::~RecordPanel()
{
    if (test != Test::none)
        output.endTest();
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
            showRoom();
        else
            roomInfo.setText (utf8 ("Speichern fehlgeschlagen: ") + room.getFullPathName(), juce::dontSendNotification);
    }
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

    if (! isShowing())
        return;

    const auto names = getInputNames ? getInputNames() : juce::StringArray();
    const bool recording = session.isRecording(), testing = test != Test::none;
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

    const auto current = getCorrection ? getCorrection() : LatencyCorrections::Correction();
    latency.setText ("Treiber " + withComma (1000.0 * engine.getDeviceLatency(), 1) + " ms, Korrektur" + (current.measured ? " (gemessen):" : ":"), juce::dontSendNotification);

    if (! correction.isMouseButtonDown() && ! correction.hasKeyboardFocus (true))
        correction.setValue (current.ms, juce::dontSendNotification);

    const double kept = engine.getKeptInputSeconds();
    keepInfo.setText (recording ? utf8 ("Während der Aufnahme nicht aktiv.")
                                : utf8 ("Im Puffer: ") + juce::String ((int) kept) + utf8 (" s. War die Wiedergabe aktiv, liegt der Take an der gesungenen Stelle, sonst am Abspielkopf."), juce::dontSendNotification);

    deviceButton.setEnabled (! recording && ! testing);
    correction.setEnabled (! recording && ! testing);
    latencyButton.setEnabled (! recording && test != Test::room);
    roomButton.setEnabled (! recording && test != Test::latency);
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
    monitoring.setBounds (area.removeFromTop (24).withWidth (130));
    divide();

    row = area.removeFromTop (26);
    latencyButton.setBounds (row.removeFromRight (130));
    latencyTitle.setBounds (row);
    area.removeFromTop (6);
    row = area.removeFromTop (24);
    latency.setBounds (row.removeFromLeft (262));
    correction.setBounds (row);
    area.removeFromTop (4);
    latencyInfo.setBounds (area.removeFromTop (36));
    latencyInfo.setText (latencyInfo.getText().isEmpty() ? utf8 ("Zum Messen die Kopfhörer direkt an das Mikrofon halten, nicht aufsetzen.") : latencyInfo.getText(), juce::dontSendNotification);
    divide();

    row = area.removeFromTop (26);
    roomButton.setBounds (row.removeFromRight (130));
    roomTitle.setBounds (row);
    area.removeFromTop (4);
    roomInfo.setBounds (area.removeFromTop (36));
    divide();

    row = area.removeFromTop (26);
    keepButton.setBounds (row.removeFromRight (160));
    keepTitle.setBounds (row);
    area.removeFromTop (4);
    keepInfo.setBounds (area.removeFromTop (36));
    area.removeFromTop (6);
    space.setBounds (area.removeFromTop (20));
}
