#include "MainComponent.h"
#include "engine/RecordedInstruments.h"
#include "engine/StudioLibrary.h"
#include "../CrashNote.h"
#include "../Manual.h"
#include "../ProjectPackage.h"
#include "HistoryPanel.h"
#include "LyricsPanel.h"
#include "PocketPanel.h"
#include "RecordPanel.h"
#include "../engine/Loudness.h"
#include "engine/NoteTools.h"
#include "engine/LoopInfo.h"

namespace
{
juce::File getDefaultFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("M4NU DAW");
}

juce::String formatTime (double seconds)
{
    const auto ms = (juce::int64) std::abs (seconds * 1000.0);
    return juce::String (seconds < 0.0 ? "-" : " ")
         + juce::String::formatted ("%02d:%02d.%03d", (int) (ms / 60000), (int) (ms / 1000 % 60), (int) (ms % 1000));
}

juce::String formatBars (double seconds, const Song& song)
{
    const double beat = std::floor (song.toBeats (seconds) + 1.0e-6);
    const auto bar = song.getBar (beat);
    return juce::String (bar.number + 1) + "." + juce::String (juce::roundToInt (beat - bar.start) + 1);
}

juce::String withComma (double value, int decimals)
{
    return juce::String (value, decimals).replaceCharacter ('.', ',');
}

/** The choice of the device. */
struct DeviceSettings final : public juce::Component
{
    explicit DeviceSettings (juce::AudioDeviceManager& devices) : selector (devices, 0, 32, 1, 2, false, false, false, false)
    {
        label.setText (utf8 ("Latenz messen und korrigieren: Aufnahme-Menü, Pegel, Latenz und Raum."), juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, Colours::dim);
        addAndMakeVisible (selector);
        addAndMakeVisible (label);
        setSize (560, 500);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);
        label.setBounds (area.removeFromBottom (24));
        selector.setBounds (area);
    }

    juce::AudioDeviceSelectorComponent selector;
    juce::Label label;
};

juce::File getDataFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("M4NU");
}

/** How long starting took, in Startzeiten.txt next to the settings. The file only knows the last start. */
void logStart (const juce::String& step)
{
    static const auto begin = juce::Time::getMillisecondCounterHiRes();
    static juce::String lines;
    lines << juce::String (juce::Time::getMillisecondCounterHiRes() - begin, 0).paddedLeft (' ', 6) << " ms  " << step << juce::newLine;
    getDataFolder().getChildFile ("Startzeiten.txt").replaceWithText (lines);
}

/** Has plugins of its own, so the ones that are playing are left in peace. */
struct ExportJob final : public juce::ThreadWithProgressWindow
{
    ExportJob (Song s, const PluginHost& running, PluginHost::Factory factory, const juce::File& f, ExportPanel::Choice c, juce::Component* parent, std::function<void (const ExportReport&)> d)
        : ThreadWithProgressWindow ("Exportieren", true, true, 10000, "Abbrechen", parent),
          song (std::move (s)), file (f), stems (c.what != ExportPanel::What::mix), onlyMeasure (c.onlyMeasure), settings (c.settings), done (std::move (d))
    {
        running.storeStates (song);

        if (stems)
            song = makeStemSong (song, c.what == ExportPanel::What::rawStems);

        plugins = std::make_unique<PluginHost> (std::move (factory));
        plugins->prepare (settings.sampleRate, true);
        plugins->update (song);
        song.forEachChannel ([this] (const Track& track)
        {
            if (track.isFrozen())
                return;

            for (const auto& insert : track.inserts)
                if (const auto slot = plugins->find (insert.id); ! insert.bypass && (slot == nullptr || slot->getProcessor() == nullptr))
                    missingPlugins.addIfNotAlreadyThere (insert.name);
        });
        setStatusMessage (onlyMeasure ? utf8 ("Lautheit wird gemessen") : file.getFileName());
    }

    void run() override
    {
        const auto keepGoing = [this] (double fraction)
        {
            setProgress (fraction);
            return ! threadShouldExit();
        };
        report = onlyMeasure ? measureSong (song, settings, *plugins, keepGoing) : (stems ? exportStems : exportSong) (song, file, settings, *plugins, keepGoing);
    }

    void threadComplete (bool cancelled) override
    {
        plugins.reset();

        if (! cancelled)
            done (report);
    }

    Song song;
    std::unique_ptr<PluginHost> plugins;
    juce::StringArray missingPlugins;
    const juce::File file;
    const bool stems, onlyMeasure;
    const ExportSettings settings;
    const std::function<void (const ExportReport&)> done;
    ExportReport report;
};

juce::String describeLoudness (const ExportReport& report, const ExportSettings& settings, bool onlyMeasured)
{
    if (report.loudness <= Loudness::nothing)
        return utf8 ("Lautheit nicht messbar: Signal zu kurz oder zu leise.");

    juce::String text;
    text << "Lautheit: " << withComma (report.loudness, 1) << " LUFS\nSpitzen: " << withComma (report.truePeak, 1) << " dBTP";

    if (settings.levelled && ! onlyMeasured)
        text << (std::abs (report.gain) < 0.05 ? juce::String ("\n\nKeine Pegelanpassung erforderlich.")
                                                : utf8 ("\n\nPegel um ") + withComma (std::abs (report.gain), 1) + (report.gain > 0.0 ? " dB angehoben." : " dB abgesenkt."));

    if (const double over = report.loudness - Loudness::streaming; over > 0.5)
        text << utf8 ("\n\nSpotify reduziert die Wiedergabelautstärke um ") << withComma (over, 1) << utf8 (" dB (Lautheitsnormalisierung). Die Klangqualität bleibt erhalten.");
    else if (over < -0.5)
        text << "\n\nAbstand zum Spotify-Zielwert von " << withComma (Loudness::streaming, 0) << " LUFS: " << withComma (-over, 1)
             << utf8 (settings.levelled && ! onlyMeasured ? " dB, begrenzt durch Pegelspitzen. Empfehlung: Limiter als letztes Plugin auf dem Master."
                                                          : " dB.");

    if (! settings.levelled && settings.bits != 32 && report.peak <= 1.0f && report.truePeak > -1.0)
        text << utf8 ("\n\nTrue Peak für Streaming zu hoch, bei der Kodierung können Verzerrungen entstehen. Empfehlung: Pegel \"Streaming\".");

    return text;
}

/** Writes tracks into files, one after the other. */
struct FreezeJob final : public juce::ThreadWithProgressWindow
{
    using Files = std::map<juce::int64, juce::File>;

    FreezeJob (Song s, const PluginHost& running, PluginHost::Factory factory, Files f, double sampleRate, juce::Component* parent, std::function<void (const Files&, const juce::Result&)> d)
        : ThreadWithProgressWindow ("Einfrieren", true, true, 10000, "Abbrechen", parent),
          song (std::move (s)), files (std::move (f)), rate (sampleRate), done (std::move (d))
    {
        running.storeStates (song);
        auto needed = song;
        needed.master = Song().master;
        std::set<juce::int64> used;

        for (const auto& [id, file] : files)
        {
            used.insert (id);
            used.merge (song.getSources (id));
        }

        std::erase_if (needed.tracks, [&] (const auto& t) { return used.count (t.id) == 0; });
        plugins = std::make_unique<PluginHost> (std::move (factory));
        plugins->prepare (rate, true);
        plugins->update (needed);

        for (const auto& track : needed.tracks)
            for (const auto& insert : track.inserts)
                if (const auto slot = plugins->find (insert.id); ! insert.bypass && (slot == nullptr || slot->getProcessor() == nullptr))
                    missing.addIfNotAlreadyThere (insert.name + " (" + track.name + ")");
    }

    void run() override
    {
        double finished = 0.0;

        for (const auto& [id, file] : files)
        {
            setStatusMessage (song.findTrack (id)->name);
            const auto report = exportTrack (song, id, file, rate, *plugins, [&] (double fraction)
            {
                setProgress ((finished + fraction) / (double) files.size());
                return ! threadShouldExit();
            });
            result = report.result;

            if (result.wasOk() && ! report.missingFiles.isEmpty())
                result = juce::Result::fail (utf8 ("Folgende Dateien fehlen und können nicht eingefroren werden:\n") + report.missingFiles.joinIntoString ("\n"));

            if (result.failed())
                return;

            finished += 1.0;
        }
    }

    void threadComplete (bool cancelled) override
    {
        plugins.reset();

        // These were made a moment ago and nothing uses them.
        if (cancelled || result.failed())
            for (const auto& [id, file] : files)
                file.deleteFile();

        if (! cancelled)
            done (files, result);
    }

    Song song;
    const Files files;
    const double rate;
    const std::function<void (const Files&, const juce::Result&)> done;
    std::unique_ptr<PluginHost> plugins;
    juce::StringArray missing;
    juce::Result result = juce::Result::ok();
};
}

//==============================================================================
MainComponent::MainComponent (juce::PropertiesFile& s)
    : settings (s), library (getDataFolder().getChildFile (sizeof (void*) == 8 ? "Plugins 64 Bit.xml" : "Plugins 32 Bit.xml"),
                                getDefaultFolder().getChildFile ("Plugins").getChildFile (sizeof (void*) == 8 ? "64 Bit" : "32 Bit")),
      engine ([this] (const Insert& insert, double rate, int blockSize, juce::String& error) { return library.create (insert, rate, blockSize, error); }),
      session (engine, getDefaultFolder().getChildFile ("Aufnahmen"), Session::Start::empty),
      instrumentPanel (session, engine, getFolder ("audioFolder")),
      browser (session, engine, settings, getDefaultFolder().getChildFile ("Sounds")),
      backups (session, getDataFolder().getChildFile ("Sicherungen"))
{
    // Left out until somebody wants it back, so that no project can crash with it right away.
    getDataFolder().createDirectory();
    CrashNote::watch (getDataFolder());
    crashedPlugin = CrashNote::take();
    library.block (crashedPlugin);

    Shortcuts::get().fromXml (settings.getXmlValue ("shortcuts").get());
    logStart (juce::String ("Version ") + JUCE_APPLICATION_VERSION_STRING + (sizeof (void*) == 8 ? ", 64 Bit" : ", 32 Bit"));
    typedNotes.fill (-1);
    auto& look = getLookAndFeel();

    for (const auto& [id, colour] : std::initializer_list<std::pair<int, juce::Colour>> {
             { juce::ResizableWindow::backgroundColourId, Colours::background },
             { juce::TextButton::buttonColourId, Colours::raised },          { juce::TextButton::buttonOnColourId, Colours::raised },
             { juce::TextButton::textColourOffId, Colours::text },           { juce::TextButton::textColourOnId, Colours::accent },
             { juce::ComboBox::backgroundColourId, Colours::key },           { juce::ComboBox::outlineColourId, Colours::outline },
             { juce::ComboBox::textColourId, Colours::text },                { juce::ComboBox::arrowColourId, Colours::dim },
             { juce::Slider::backgroundColourId, Colours::clip },            { juce::Slider::trackColourId, Colours::clip },
             { juce::Slider::thumbColourId, Colours::accent },                { juce::Slider::textBoxTextColourId, Colours::text },
             { juce::Slider::textBoxBackgroundColourId, Colours::lane },     { juce::Slider::textBoxOutlineColourId, Colours::outline },
             { juce::ScrollBar::thumbColourId, Colours::clip },              { juce::Label::textColourId, Colours::text },
             { juce::ToggleButton::textColourId, Colours::text },            { juce::ToggleButton::tickColourId, Colours::accent },
             { juce::ToggleButton::tickDisabledColourId, Colours::dim },
             { juce::PopupMenu::backgroundColourId, Colours::lane },         { juce::PopupMenu::textColourId, Colours::text },
             { juce::PopupMenu::highlightedBackgroundColourId, Colours::accent }, { juce::PopupMenu::highlightedTextColourId, Colours::onAccent },
             { juce::TextEditor::backgroundColourId, Colours::lane },        { juce::TextEditor::textColourId, Colours::text },
             { juce::TextEditor::outlineColourId, Colours::outline },        { juce::TextEditor::focusedOutlineColourId, Colours::accent },
             { juce::TextEditor::highlightColourId, Colours::accent.withAlpha (0.35f) }, { juce::TextEditor::highlightedTextColourId, juce::Colours::white },
             { juce::CaretComponent::caretColourId, Colours::accent },
             { juce::ListBox::backgroundColourId, Colours::lane },           { juce::ListBox::textColourId, Colours::text },
             { juce::AlertWindow::backgroundColourId, Colours::panel },      { juce::AlertWindow::textColourId, Colours::text },
             { juce::AlertWindow::outlineColourId, Colours::outline },
             { juce::TooltipWindow::backgroundColourId, Colours::lane },     { juce::TooltipWindow::textColourId, Colours::text },
             { juce::TooltipWindow::outlineColourId, Colours::outline } })
        look.setColour (id, colour);

    const auto setUp = [this] (juce::TextButton& button, const char* text, const char* tooltip, std::function<void()> action)
    {
        button.setButtonText (utf8 (text));
        button.setTooltip (utf8 (tooltip));
        button.onClick = std::move (action);
        button.setWantsKeyboardFocus (false); // the space bar belongs to play/stop
        addAndMakeVisible (button);
    };

    setUp (fileButton, "Datei", "", [this] { showFileMenu(); });
    setUp (startButton, "|<", "", [this] { seekToStart(); });
    setUp (playButton, "Play", "", [this] { togglePlay(); });
    setUp (stopButton, "Stopp", "Wiedergabe anhalten", [this] { stopPlayback(); });
    setUp (recordButton, "Aufnahme", "", [this] { toggleRecord(); });
    setUp (pocketButton, "Groove", "", [this] { showPocket(); });
    setUp (lyricsButton, "Lyrics", "", [this] { showLyrics(); });
    setUp (mixerChannelsButton, "Kanäle", "Ausgeblendete Mixer-Kanäle wieder einblenden", [this] { mixer.showChannelsMenu (mixerChannelsButton); });
    setUp (mixerWidthButton, "Normal", "Kanalbreite umschalten (Schmal / Normal / Breit)", [this] { mixerWidthButton.setButtonText (mixer.cycleWidth()); });
    arrange.onLyrics = [this] (int bar) { showLyrics (bar); };
    setUp (recordMenuButton, "", "Aufnahme-Menü: Vorzähler, Punch, Monitoring, Retake, Pre-Roll, Pegel, Latenz und Raum, Audiogerät", [this] { showRecordMenu(); });
    recordMenuButton.setTitle (utf8 ("Aufnahme-Menü"));
    recordButton.onMenu = [this] { showRecordMenu(); };
    setUp (undoButton, "Undo", "", [this] { session.undo(); });
    setUp (redoButton, "Redo", "", [this] { session.redo(); });
    undoButton.onMenu = redoButton.onMenu = [this] { showHistory(); };
    setUp (addTrackButton, "+ Spur", "Neue Spur: Audio-, Instrument-, MIDI- oder Drum-Spur anlegen", [this] { showTrackMenu(); });

    setUp (updateButton, "", "Neue Version von AS1 PAC verfügbar", [this] { showUpdate(); });
    updateButton.setColour (juce::TextButton::buttonColourId, Colours::accent);
    updateButton.setColour (juce::TextButton::textColourOffId, Colours::onAccent);
    updateButton.setVisible (false);

    const auto setUpToggle = [&] (juce::TextButton& button, const char* text, const char* tooltip, const char* key, bool initially, std::function<void (bool)> apply)
    {
        setUp (button, text, tooltip, [this, &button, key, apply]
        {
            settings.setValue (key, button.getToggleState());
            apply (button.getToggleState());
        });
        button.setClickingTogglesState (true);
        button.setToggleState (settings.getBoolValue (key, initially), juce::dontSendNotification);
        apply (button.getToggleState());
    };

    setUpToggle (metronomeButton, "Metronom", "Metronom bei Wiedergabe und Aufnahme", "metronome", false, [this] (bool on) { engine.setMetronome (on); });
    setUpToggle (countInButton, "Vorzähler", "Einen Takt vorzählen", "countIn", true, [] (bool) {});
    setUpToggle (snapButton, "Raster", "Am Raster ausrichten (Alt: vorübergehend deaktivieren)", "snap", true, [this] (bool on)
    {
        arrange.setSnapping (on);
        clipTools.setGrid (on, arrange.getFixedGrid());
    });
    arrange.setFixedGrid (settings.getDoubleValue ("clipGrid"));
    clipTools.setGrid (snapButton.getToggleState(), arrange.getFixedGrid());
    clipTools.onGrid = [this] (bool on, double grid)
    {
        settings.setValue ("clipGrid", grid);
        settings.setValue ("snap", on);
        arrange.setFixedGrid (grid);
        arrange.setSnapping (on);
        snapButton.setToggleState (on, juce::dontSendNotification);
    };
    clipTools.onCopied = [this] { notesCopied = false; };
    arrange.onHint = [this] (const juce::String& text) { tell (text); };

    setUpToggle (typingButton, "Tastatur als MIDI", "Noten mit der Computertastatur spielen. Synth und Sampler: A bis L weiße Tasten, W E T Z U O P schwarze Tasten, Komma und Punkt wechseln die Oktave. Drums: 1234, QWER, ASDF und YXCV entsprechen den Pads",
                 "typing", true, [this] (bool) { releaseTypedNotes(); });
    dockButton.setClickingTogglesState (true);
    dockButton.setToggleState (settings.getBoolValue ("dock", false), juce::dontSendNotification);
    mixerButton.setClickingTogglesState (true);
    mixerButton.setToggleState (settings.getBoolValue ("mixer", true), juce::dontSendNotification);
    browserButton.setClickingTogglesState (true);
    browserButton.setToggleState (settings.getBoolValue ("browserOpen", true), juce::dontSendNotification);
    inspectorButton.setClickingTogglesState (true);
    inspectorButton.setToggleState (settings.getBoolValue ("inspectorOpen", true), juce::dontSendNotification);
    dockButton.setVisible (false);
    mixerButton.setVisible (false);
    browserButton.setVisible (false);
    inspectorButton.setVisible (false);

    setUp (openButton, "Öffnen", "Entfernte Bedienelemente wieder öffnen", [this] { showOpenMenu(); });
    setUp (rackButton, "Rack", "Instrument Rack öffnen oder schließen (Klangerzeuger & Spurzuweisung)", [this]
    {
        setPanelOpen (DockId::Rack, ! dockHost.isPanelWanted (DockId::Rack));
    });
    rackButton.setClickingTogglesState (true);
    rackButton.setToggleState (settings.getBoolValue ("rackOpen", false), juce::dontSendNotification);

    const char* workspaceNames[] { "Produktion", "Aufnahme", "Mix" };

    for (int i = 0; i < 3; ++i)
    {
        setUp (workspaceButtons[(size_t) i], workspaceNames[i], "", [this, i] { setWorkspace (i); });
        workspaceButtons[(size_t) i].setClickingTogglesState (false);
        workspaceButtons[(size_t) i].setRadioGroupId (0x0B51D1A);
        workspaceButtons[(size_t) i].setVisible (false);
    }

    setWorkspace (settings.getIntValue ("workspace", 0));
    setUp (loopButton, "Loop", "Bereich wiederholen. Bereich mit rechter Maustaste im Lineal festlegen, sonst gilt der ausgewählte Clip", [this] { toggleLoop(); });
    loopButton.setClickingTogglesState (true);
    mixerWanted = mixerButton.getToggleState();

    // Never remembered: through loudspeakers it would howl right at startup.
    setUp (monitorButton, "Monitoring", "Eingangssignal aufnahmebereiter Spuren ausgeben. Zur Vermeidung von Rückkopplungen Kopfhörer verwenden", [this] { engine.setMonitoring (monitorButton.getToggleState()); });
    monitorButton.setClickingTogglesState (true);
    engine.setMonitoringDirect (settings.getBoolValue ("directMonitoring"));
    output.getInputFilter().setLowCut (juce::jlimit (0.0, 120.0, settings.getDoubleValue ("inputLowCut")));
    output.getInputFilter().setHum (juce::jlimit (0.0, 60.0, settings.getDoubleValue ("inputHum")));

    setUp (punchButton, "Punch", "Nur im markierten Bereich aufnehmen. Bereich mit rechter Maustaste im Lineal festlegen", [this]
    {
        if (session.getSong().punchOut <= session.getSong().punchIn)
            showProblem (utf8 ("Kein Bereich festgelegt. Bereich mit rechter Maustaste im Lineal aufziehen."));
        else
            session.edit ([] (Song& song) { song.punch = ! song.punch; song.loop = false; });
    });

    // With the key they have at the moment
    for (const auto& [button, action, text] : std::initializer_list<std::tuple<juce::TextButton*, Action, const char*>> {
             { &startButton, Action::toStart, "Zum Anfang" },    { &playButton, Action::play, "Play / Stopp" },
             { &recordButton, Action::record, "Aufnahme auf allen aufnahmebereiten Spuren. Rechtsklick: Aufnahme-Menü" },
             { &pocketButton, Action::pocket, "Zeitversatz je Spur und Drum-Gruppe" },
             { &lyricsButton, Action::lyrics, "Lyrics taktweise bearbeiten und bei Wiedergabe und Aufnahme anzeigen" },
             { &undoButton, Action::undo, "Rückgängig. Rechtsklick: Verlauf" },        { &redoButton, Action::redo, "Wiederholen. Rechtsklick: Verlauf" } })
        Shortcuts::get().setTip (*button, utf8 (text), action);

    for (const auto& [button, action] : std::initializer_list<std::pair<juce::TextButton*, Action>> {
             { &mixerButton, Action::mixer }, { &browserButton, Action::browser }, { &loopButton, Action::loop }, { &punchButton, Action::punch }, { &metronomeButton, Action::metronome },
             { &countInButton, Action::countIn }, { &snapButton, Action::snap }, { &monitorButton, Action::monitor }, { &dockButton, Action::editor } })
        Shortcuts::get().setTip (*button, button->getTooltip(), action);

    Shortcuts::get().onChange = [this] { settings.setValue ("shortcuts", Shortcuts::get().toXml().get()); };

    for (auto* button : std::initializer_list<juce::TextButton*> { &recordMenuButton, &recordButton })
    {
        button->setColour (juce::TextButton::buttonOnColourId, Colours::red);
        button->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    }

    playButton.setColour (juce::TextButton::buttonColourId, Colours::raised);
    playButton.setColour (juce::TextButton::textColourOffId, Colours::accent);
    playButton.setClickingTogglesState (true);
    recordButton.setColour (juce::TextButton::textColourOffId, Colours::red);
    brandName.setText ("AS1 PAC", juce::dontSendNotification);
    brandName.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    brandSub.setText ("OBSIDIAN STUDIO", juce::dontSendNotification);
    brandSub.setFont (juce::FontOptions (11.0f));
    brandSub.setColour (juce::Label::textColourId, Colours::dim);
    projectLabel.setColour (juce::Label::textColourId, Colours::dim);
    cpuLabel.setColour (juce::Label::textColourId, Colours::dim);
    latencyLabel.setColour (juce::Label::textColourId, Colours::dim);
    rasterLabel.setColour (juce::Label::textColourId, Colours::dim);
    songLabel.setColour (juce::Label::textColourId, Colours::dim);
    saveLabel.setColour (juce::Label::textColourId, Colours::dim);
    saveLabel.setJustificationType (juce::Justification::centredRight);


    tempo.setRange (20.0, 400.0, 0.01);
    tempo.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 60, 26);
    tempo.setIncDecButtonsMode (juce::Slider::incDecButtonsNotDraggable);
    tempo.textFromValueFunction = [] (double v) { return withComma (v, juce::approximatelyEqual (v, std::round (v)) ? 0 : 2); };
    tempo.valueFromTextFunction = [] (const juce::String& t) { return t.replaceCharacter (',', '.').getDoubleValue(); };
    tempo.onValueChange = [this]
    {
        session.edit ([this] (Song& song)
        {
            if (song.tempos.empty())
            {
                song.setTempo (tempo.getValue());
                return;
            }

            // Only the stretch the playhead is in
            BeatMap map = song;
            const double beat = song.toBeats (juce::jmax (0.0, engine.getPositionSeconds()));
            double from = 0.0;

            for (const auto& change : song.tempos)
                if (change.beat <= beat + 1.0e-6)
                    from = change.beat;

            map.setTempoAt (from, tempo.getValue());
            song.setBeats (map);
        }, "tempo");
    };
    tempo.setScrollWheelEnabled (false);
    tempoLabel.setText ("BPM", juce::dontSendNotification);

    for (int beats = 2; beats <= 7; ++beats)
        metre.addItem (juce::String (beats) + "/4", beats);

    metre.setTooltip ("Taktart");
    metre.onChange = [this] { session.edit ([this] (Song& song)
    {
        const double beat = song.toBeats (juce::jmax (0.0, engine.getPositionSeconds()));
        double from = 0.0;

        for (const auto& change : song.metres)
            if (change.beat <= beat + 1.0e-6)
                from = change.beat;

        song.setMetreAt (from, metre.getSelectedId());
    }); };

    volume.setRange (-60.0, 6.0, 0.1);
    volume.setSkewFactorFromMidPoint (-12.0);
    volume.setDoubleClickReturnValue (true, 0.0);
    volume.setTextValueSuffix (" dB");
    volume.setTextBoxStyle (juce::Slider::TextBoxRight, false, 76, 24);
    volume.onDragStart = volume.onDragEnd = [this] { session.finishGesture(); };
    volume.onValueChange = [this] { session.edit ([this] (Song& song) { song.master.volume = (float) volume.getValue(); }, "master"); };
    volumeLabel.setText ("Master", juce::dontSendNotification);
    clipLabel.setJustificationType (juce::Justification::centredRight);
    timeLabel.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 22.0f, juce::Font::plain));

    for (auto* component : std::initializer_list<juce::Component*> { &tempo, &tempoLabel, &metre, &volume, &volumeLabel, &timeLabel, &statusLabel, &clipLabel,
                                                                    &brandName, &brandSub, &projectLabel, &cpuLabel, &latencyLabel, &rasterLabel, &songLabel, &saveLabel })
        addAndMakeVisible (component);

    addAndMakeVisible (dockHost);
    dockHost.setPanel (DockId::Browser, browser);
    dockHost.setPanel (DockId::Arrange, arrangePane);
    dockHost.setPanel (DockId::Mixer, mixerPane);
    dockHost.setPanel (DockId::Inspector, inspector);
    dockHost.setPanel (DockId::Editor, editorPane);
    dockHost.setPanel (DockId::Rack, instrumentRackPanel);
    dockHost.onKey = [this] (const juce::KeyPress& key) { return handleAppKey (key); };
    dockHost.onPanelClosed = [this] (DockId id)
    {
        auto* button = id == DockId::Browser ? &browserButton
                     : id == DockId::Mixer ? &mixerButton
                     : id == DockId::Inspector ? &inspectorButton
                     : id == DockId::Rack ? &rackButton
                     : id == DockId::Editor ? &dockButton : nullptr;

        if (button != nullptr)
        {
            button->setToggleState (false, juce::dontSendNotification);
            settings.setValue (id == DockId::Browser ? "browserOpen"
                             : id == DockId::Mixer ? "mixer"
                             : id == DockId::Inspector ? "inspectorOpen"
                             : id == DockId::Rack ? "rackOpen"
                                                  : "dock", false);
        }

        if (id == DockId::Mixer)
            mixerWanted = false;

        updateDock();
    };
    dockHost.onPanelOpened = [this] (DockId id) { setPanelOpen (id, true); };
    dockHost.onLayoutChanged = [this]
    {
        settings.setValue ("dockLayout", dockHost.save());
        browserButton.setToggleState (dockHost.isPanelWanted (DockId::Browser), juce::dontSendNotification);
        mixerButton.setToggleState (dockHost.isPanelWanted (DockId::Mixer), juce::dontSendNotification);
        inspectorButton.setToggleState (dockHost.isPanelWanted (DockId::Inspector), juce::dontSendNotification);
        rackButton.setToggleState (dockHost.isPanelWanted (DockId::Rack), juce::dontSendNotification);
        dockButton.setToggleState (dockHost.isPanelWanted (DockId::Editor), juce::dontSendNotification);
    };
    dockHost.load (settings.getValue ("dockLayout"));
    mixer.loadLayout (settings.getValue ("mixerLayout"));
    mixerWidthButton.setButtonText (mixer.currentWidthLabel());
    mixer.onLayoutChanged = [this] { settings.setValue ("mixerLayout", mixer.saveLayout()); };
    dockHost.setPanelWanted (DockId::Browser, browserButton.getToggleState());
    dockHost.setPanelWanted (DockId::Mixer, mixerButton.getToggleState());
    dockHost.setPanelWanted (DockId::Inspector, inspectorButton.getToggleState());
    dockHost.setPanelWanted (DockId::Rack, rackButton.getToggleState());
    dockButton.setToggleState (false, juce::dontSendNotification);
    dockHost.setPanelWanted (DockId::Editor, false);
    dockHost.setPanelWanted (DockId::Arrange, true);

    for (auto* component : std::initializer_list<juce::Component*> { &metre, &volume, &tempo })
        component->setWantsKeyboardFocus (false);

    arrange.getInputNames = [this] { return getInputNames(); };
    arrange.onFilesDropped = [this] (const juce::StringArray& files, juce::int64 trackID, double seconds)
    {
        if (files.size() == 1 && (files[0].endsWithIgnoreCase (Session::getExtension()) || files[0].endsWithIgnoreCase (ProjectPackage::getExtension())))
            openFile (juce::File (files[0]));
        else
            importFiles (files, trackID, seconds);
    };

    arrange.onSelectionChanged = [this]
    {
        patternEditor.clearNoteSelection(); // Del and Ctrl+C now mean the clips
        updateDock();
        refreshInspector();
    };
    arrange.addPresetsTo = rack.addPresetsTo = [this] (juce::PopupMenu& menu, juce::int64 trackID) { addPresetsTo (menu, trackID); };
    arrange.onFreeze = [this] (const auto& ids) { freezeTracks (ids); };
    session.onThawed = [this] (const juce::String& names)
    {
        tell (names + utf8 (" geändert, Einfrieren aufgehoben."));
    };
    session.onUnlinked = [this] (const juce::String& names)
    {
        tell (names + utf8 (": abweichende Länge, Verknüpfung aufgehoben."));
    };
    arrange.onSpectrum = [this] { showSpectrum (! audioEditor.isVisible()); };
    audioEditor.roomFile = getDataFolder().getChildFile ("Raumprofil.wav");
    audioEditor.onRoom = [this] { if (recordWindow == nullptr || ! recordWindow->isVisible()) showRecordPanel(); };
    audioEditor.onClose = [this] { showSpectrum (false); };
    arrange.onFlow = flow.onClose = [this] { showFlow (! flow.isVisible()); };
    flow.onTapping = [this] (bool taps) { engine.setMetronome (! taps && metronomeButton.getToggleState()); };
    audioEditor.getThumbnail = [this] (const juce::File& file) -> juce::AudioThumbnail& { return arrange.getThumbnail (file); };
    audioEditor.onProblem = [this] (const juce::String& message) { showProblem (message); };
    arrange.onQuestion = [this] (const auto& options, auto answered) { ask (options, std::move (answered)); };
    arrange.onProblem = [this] (const juce::String& message) { showProblem (message); };
    arrange.onSoundDropped = [this] (const NamedSound& sound, juce::int64 trackID) { useSound (sound, trackID); };
    arrange.onPluginDropped = [this] (const PluginLibrary::Entry& entry, juce::int64 trackID) { usePluginInstrument (entry, trackID); };
    instrumentPanel.onSoundDropped = [this] (const NamedSound& sound) { useSound (sound, instrumentPanel.getTrackID()); };
    instrumentPanel.onSound = patternEditor.onSound = [this] (juce::int64 trackID) { playOn (trackID); };
    browser.onUseFile = [this] (const juce::File& file) { useFile (file, arrange.getSelectedTrack(), engine.getPositionSeconds()); };
    browser.onUseSound = [this] (const NamedSound& sound) { useSound (sound, arrange.getSelectedTrack()); };
    browser.onUsePreset = [this] (const NamedSound& preset) { usePreset (preset, arrange.getSelectedTrack()); };
    browser.onUsePlugin = [this] (const PluginLibrary::Entry& entry) { usePluginInstrument (entry, arrange.getSelectedTrack()); };
    browser.onUseMidi = [this] (const auto& content, const auto& info, const auto&) { insertMidi (content, info, arrange.getSelectedTrack(), engine.getPositionSeconds()); };
    browser.getPluginInstruments = [this]
    {
        std::vector<PluginLibrary::Entry> result;
        const bool showInstalled = settings.getBoolValue ("showInstalledPlugins");
        for (const auto& entry : library.getEntries())
            if (entry.isInstrument && (entry.maker.isEmpty() || entry.isOwn || showInstalled))
                result.push_back (entry);
        return result;
    };
    arrange.onMidiDropped = [this] (const FactoryMidi& midi, juce::int64 trackID, double seconds) { insertMidi (midi.content, midi.info, trackID, seconds); };
    browser.onProblem = [this] (const juce::String& message) { showProblem (message); };
    browser.getCurrentSound = [this]() -> const Instrument*
    {
        const auto* track = session.getSong().findTrack (arrange.getSelectedTrack());
        return track != nullptr && track->isInstrument() && ! track->playsPlugin() ? &track->instrument : nullptr;
    };
    patternEditor.onClipCreated = [this] (juce::int64 clipID) { arrange.select (patternEditor.getTrackID(), clipID); };
    patternEditor.onLoadMidi = [this] { chooseImport (true); };
    patternEditor.onSaveMidi = [this] (bool wholeSong) { chooseMidiTarget (wholeSong ? 0 : patternEditor.getClipID()); };
    patternEditor.onInstrumentButton = [this] (juce::int64 trackID, juce::Component& btn)
    {
        auto target = trackID != 0 ? trackID : getRollTrack();
        showTrackInstrumentMenu (target, btn);
    };
    patternEditor.onFileDropped = [this] (const juce::File& file) { loadIntoRoll (getRollTrack(), file); };
    patternEditor.onMidiDropped = [this] (const FactoryMidi& midi) { loadIntoRoll (getRollTrack(), midi.content, midi.info); };
    patternEditor.onPitchTouched = [this] (int pitch) { instrumentPanel.selectPad (pitch); };

    instrumentRackPanel.getSelectedTrack = [this] { return arrange.getSelectedTrack(); };
    instrumentRackPanel.getUserPresets = [this] { return browser.getSoundLibrary().getSounds(); };
    instrumentRackPanel.onAddInstrument = [this] (juce::Component& btn) { showAddRackInstrumentMenu (btn); };
    instrumentRackPanel.onOpenEditor = [this] (juce::int64 instanceId) { openRackEditor (instanceId); };
    instrumentRackPanel.onCreateTrackForInstance = [this] (juce::int64 instanceId) { createTrackForInstance (instanceId); };
    instrumentRackPanel.onPluginDropped = [this] (const PluginLibrary::Entry& entry) { usePluginInstrument (entry, 0); };
    instrumentRackPanel.onSampleDropped = [this] (const juce::File& file, juce::int64 targetId)
    {
        if (session.isRecording() || ! instrumentPanel.canLoad (file))
            return;

        const double rate = engine.getSampleRate() > 0.0 ? engine.getSampleRate() : 48000.0;
        int detectedRoot = 60;
        if (const auto loaded = SampleStore::get().load (file, rate))
            detectedRoot = SamplerSettings::detectRootNote (*loaded, rate);

        session.finishGesture();
        if (targetId != 0)
        {
            if (const auto* existing = session.getSong().findInstrumentInstance (targetId); existing != nullptr && existing->type == InstrumentInstance::Type::sampler)
            {
                session.edit ([&] (Song& song)
                {
                    if (auto* inst = song.findInstrumentInstance (targetId))
                    {
                        inst->instrument.type = Instrument::Type::sampler;
                        inst->instrument.sampler.builtIn = -1;
                        inst->instrument.sampler.file = file;
                        inst->instrument.sampler.root = detectedRoot;
                        inst->instrument.sampler.start = inst->instrument.sampler.end = 0.0;
                        inst->presetName = file.getFileNameWithoutExtension();
                        for (const auto trackId : song.getTracksForInstance (targetId))
                            if (auto* t = song.findTrack (trackId))
                                t->instrument = inst->instrument;
                    }
                });
                return;
            }
        }

        Pad pad;
        pad.file = file;
        auto sampler = Instrument::makeSampler (pad);
        sampler.sampler.root = detectedRoot;
        juce::int64 madeId = 0;
        session.edit ([&] (Song& song)
        {
            madeId = song.addInstrumentInstance (file.getFileNameWithoutExtension(), sampler, file.getFileNameWithoutExtension()).id;
        });
        instrumentRackPanel.selectInstance (madeId);
    };
    instrumentRackPanel.onSoundDropped = [this] (const NamedSound& sound, bool asPreset, juce::int64 targetId)
    {
        if (session.isRecording())
            return;

        session.finishGesture();
        if (asPreset)
        {
            const auto resolvedId = targetId != 0 ? targetId : instrumentRackPanel.getSelectedInstance();
            const auto* target = session.getSong().findInstrumentInstance (resolvedId);

            if (target == nullptr)
            {
                tell (utf8 ("Bitte zuerst ") + InstrumentInstance::getParentInstrumentName (sound.instrument)
                      + utf8 (" im Instrument Rack laden oder auswählen, um das Preset \"") + sound.name + "\" zu laden.");
                return;
            }

            if (! target->isPresetCompatible (sound.instrument))
            {
                tell (utf8 ("Preset \"") + sound.name + utf8 ("\" passt zu ")
                      + InstrumentInstance::getParentInstrumentName (sound.instrument)
                      + utf8 (" (nicht zu ") + target->name + ").");
                return;
            }

            session.edit ([&] (Song& song) { song.applyPresetToInstance (resolvedId, sound.instrument, sound.name); });
            return;
        }

        juce::int64 madeId = 0;
        const auto selectedTrack = arrange.getSelectedTrack();
        session.edit ([&] (Song& song)
        {
            madeId = song.addInstrumentInstance (sound.name, sound.instrument, sound.name).id;
            if (const auto* t = song.findTrack (selectedTrack); t != nullptr && (t->isEmptyInstrument() || t->isMidiTrack()))
                song.assignInstrumentToTrack (selectedTrack, madeId);
        });
        instrumentRackPanel.selectInstance (madeId);
    };
    instrumentPanel.onPadSelected = [this] (int pad) { patternEditor.selectPad (pad); };
    instrumentPanel.onProblem = rack.onProblem = [this] (const juce::String& message) { showProblem (message); };
    instrumentPanel.onOpenPlugin = [this] (juce::int64 insertID) { rack.open (insertID); };
    rack.setHost (this, &dockHost);
    rack.setShowsInstalled (settings.getBoolValue ("showInstalledPlugins"));
    rack.onBusy = [this] (const juce::String& text)
    {
        busyNotice.setText (text, juce::dontSendNotification);
        busyNotice.setVisible (text.isNotEmpty());
        busyNotice.setBounds (getLocalBounds().withSizeKeepingCentre (560, 90));
        busyNotice.toFront (false);
    };
    busyNotice.setJustificationType (juce::Justification::centred);
    busyNotice.setColour (juce::Label::backgroundColourId, Colours::panel);
    busyNotice.setColour (juce::Label::outlineColourId, Colours::outline);
    addChildComponent (busyNotice);
    rack.onKey = [this] (const juce::KeyPress& key) { return keyPressed (key); };
    rack.onKeyState = [this] { updateTypedNotes(); };
    arrange.onOpenEmpty = [this] (juce::int64 trackID)
    {
        openEmpty = trackID;
        openNotes (trackID);
    };
    arrange.onOpenClip = [this] (juce::int64 trackID, juce::int64 clipID) { openClip (trackID, clipID); };
    arrange.onInstrument = [this] (juce::int64 trackID) { openInstrument (trackID); };
    arrange.addInstrumentsTo = [this] (juce::PopupMenu& menu, juce::int64 trackID) { addInstrumentItems (menu, trackID); };
    arrange.onTrackDeleted = [this] (const juce::String& name) { tell ("\"" + name + utf8 ("\" gelöscht. Undo holt die Spur zurück.")); };
    instrumentPanel.onChoose = [this] (juce::Component& button) { showInstrumentMenu (button); };
    mixStage.onHeight = [this] { resized(); };

    // In the menu for recording and above the tracks
    for (auto* button : { &countInButton, &punchButton, &monitorButton, &snapButton })
        button->setVisible (false);

    dockHeight = settings.getIntValue ("dockHeight");
    dockDivider.onStart = [this]
    {
        heightBefore = mixer.isVisible() ? mixer.getHeight() : patternEditor.isVisible() ? patternEditor.getHeight() : audioEditor.getHeight();
    };
    dockDivider.onMove = [this] (int distance)
    {
        dockHeight = juce::jmax (210, heightBefore - distance);
        settings.setValue ("dockHeight", dockHeight);
        resized();
    };
    dockDivider.onReset = [this]
    {
        dockHeight = 0;
        settings.setValue ("dockHeight", 0);
        resized();
    };
    addChildComponent (dockDivider);
    dockDivider.setVisible (false);
    mixer.onSelect = [this] (juce::int64 trackID) { arrange.select (trackID, 0); };
    mixer.onAutomation = [this] (juce::int64 trackID, juce::Component& button) { arrange.chooseAutomation (trackID, button); };

    inspector.onNormalise = [this] { arrange.normaliseSelection(); };
    inspector.onReverse = [this] { arrange.reverseSelection(); };
    inspector.onMute = [this] { arrange.muteSelection(); };
    inspector.onAudioEditor = [this] { showSpectrum (true); };
    inspector.onPianoRoll = [this] { setPanelOpen (DockId::Editor, true); };
    inspector.onQuantise = [this]
    {
        setPanelOpen (DockId::Editor, true);
        patternEditor.quantise();
    };
    inspector.onMonitoring = [this] { monitorButton.triggerClick(); };
    inspector.onCountIn = [this] { countInButton.triggerClick(); };
    inspector.onPunch = [this] { punchButton.triggerClick(); };
    inspector.onRetake = [this] { punchAgain(); };
    inspector.onRecordPanel = [this] { showRecordPanel(); };
    inspector.isMonitoring = [this] { return monitorButton.getToggleState(); };
    inspector.isCountIn = [this] { return countInButton.getToggleState(); };
    inspector.isPunch = [this] { return punchButton.getToggleState(); };

    browserWidth = settings.getIntValue ("browserWidth", 268);
    inspectorWidth = settings.getIntValue ("inspectorWidth", 292);
    browserDivider.onStart = [this] { widthBefore = browser.getWidth(); };
    browserDivider.onMove = [this] (int distance)
    {
        browserWidth = juce::jlimit (180, 420, widthBefore + distance);
        settings.setValue ("browserWidth", browserWidth);
        resized();
    };
    browserDivider.onReset = [this] { browserWidth = 268; settings.setValue ("browserWidth", browserWidth); resized(); };
    inspectorDivider.onStart = [this] { widthBefore = inspector.getWidth(); };
    inspectorDivider.onMove = [this] (int distance)
    {
        inspectorWidth = juce::jlimit (200, 420, widthBefore - distance);
        settings.setValue ("inspectorWidth", inspectorWidth);
        resized();
    };
    inspectorDivider.onReset = [this] { inspectorWidth = 292; settings.setValue ("inspectorWidth", inspectorWidth); resized(); };
    addChildComponent (browserDivider);
    addChildComponent (inspectorDivider);
    browserDivider.setVisible (false);
    inspectorDivider.setVisible (false);

    setUpControllers();
    setWantsKeyboardFocus (true);
    latencies.fromXml (settings.getXmlValue ("latencies").get());
    engine.setExtraLatency (settings.getDoubleValue ("extraLatencyMs") / 1000.0);

    session.addChangeListener (this);
    changeListenerCallback (nullptr);
    const auto screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    setSize (screen != nullptr ? juce::jlimit (1280, 1600, juce::roundToInt (screen->userBounds.getWidth()) - 60) : 1280,
             screen != nullptr ? juce::jlimit (560, 1000, juce::roundToInt (screen->userBounds.getHeight()) - 60) : 700);
    startTimerHz (30);
    logStart (utf8 ("Oberfläche gebaut"));

    // Windows takes its time to look for devices. The window does not have to wait for that.
    juce::Timer::callAfterDelay (60, [safe = juce::Component::SafePointer (this)]
    {
        if (safe == nullptr)
            return;

        logStart ("Fenster ist da");
        safe->openAudioDevice();
        logStart (utf8 ("Audiogerät offen"));
        safe->openMidiInputs();
        safe->midiConnection = juce::MidiDeviceListConnection::make ([safe] { if (safe != nullptr) safe->openMidiInputs(); });
        logStart ("MIDI bereit");
        safe->library.search (false);
    });
}

void MainComponent::openAudioDevice()
{
    keeper.onLost = [this] (const juce::String& name)
    {
        openMidiInputs(); // the manager closes them along with the device

        if (engine.isRecording())
        {
            stopRecording();
            showProblem (name + utf8 (" wurde während der Aufnahme getrennt. Das bis dahin aufgenommene Material wurde gespeichert. Nach dem Anstecken verbindet sich das Gerät von selbst."));
        }
        else
            tell (name + utf8 (" getrennt. Nach dem Anstecken verbindet sich das Gerät von selbst."));
    };
    keeper.onBack = [this] (const juce::String& name)
    {
        openMidiInputs();
        updateLatency();
        tell (name + " wieder verbunden.");
    };

    // The key is new because version 0.1 stored a device without inputs.
    keeper.open (settings.getXmlValue ("audioDeviceWithInput").get());
    devices.addAudioCallback (&output);

    deviceWasOpened = true;
}

MainComponent::~MainComponent()
{
    stopTimer();
    dockHost.closeFloats();
    Shortcuts::get().onChange = nullptr;
    midiConnection.reset();
    devices.removeMidiInputDeviceCallback ({}, this);
    controlWindow.reset();
    recordWindow.reset();
    exporter.reset();
    session.removeChangeListener (this);
    saveDeviceSettings();
    devices.removeAudioCallback (&output);
    devices.closeAudioDevice();
    engine.stopRecording();
}

//==============================================================================
void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    const auto& song = session.getSong();
    const bool recording = session.isRecording();
    showTempo();
    browser.songChanged();
    volume.setEnabled (song.master.volumeCurve.isEmpty());

    if (volume.isEnabled())
        volume.setValue (song.master.volume, juce::dontSendNotification);

    loopButton.setToggleState (song.loop, juce::dontSendNotification);
    punchButton.setToggleState (song.punch, juce::dontSendNotification);
    recordButton.setToggleState (recording, juce::dontSendNotification);
    undoButton.setEnabled (session.canUndo() && ! recording);
    redoButton.setEnabled (session.canRedo() && ! recording);

    for (auto* component : std::initializer_list<juce::Component*> { &fileButton, &punchButton, &loopButton, &tempo, &metre, &addTrackButton })
        component->setEnabled (! recording);

    updateDock();
    instrumentRackPanel.refresh();

    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
        window->setName ((session.getFile() == juce::File() ? juce::String ("Unbenannt") : session.getFile().getFileNameWithoutExtension())
                         + (session.hasUnsavedChanges() ? "*" : "") + " - AS1 PAC " + (sizeof (void*) == 8 ? "(64 Bit)" : "(32 Bit)"));

    refreshInspector();
}

juce::File MainComponent::getFolder (const char* key) const
{
    return juce::File (settings.getValue (key, getDefaultFolder().getFullPathName()));
}

void MainComponent::ask (const juce::MessageBoxOptions& options, std::function<void (int)> answered)
{
    // A plugin window in front of the question would leave everything blocked with no button to press.
    rack.setDialogOpen (true);
    juce::AlertWindow::showAsync (options, [safe = juce::Component::SafePointer<MainComponent> (this), answered] (int result)
    {
        if (safe == nullptr)
            return;

        safe->rack.setDialogOpen (false);
        answered (result);
    });
}

void MainComponent::showProblem (const juce::String& message)
{
    ask (juce::MessageBoxOptions()
        .withIconType (juce::MessageBoxIconType::NoIcon)
        .withTitle ("AS1 PAC")
        .withMessage (message)
        .withButton ("OK", 1)
        .withAssociatedComponent (this),
        [] (int) {});
}

void MainComponent::launchChooser (int chooserFlags, std::function<void (const juce::FileChooser&)> chosen)
{
    rack.setDialogOpen (true);
    chooser->launchAsync (chooserFlags, [this, chosen] (const juce::FileChooser& c)
    {
        rack.setDialogOpen (false);
        chosen (c);
    });
}

void MainComponent::showFileMenu()
{
    const auto& keys = Shortcuts::get();
    juce::PopupMenu menu;
    menu.addItem (keys.label ("Neues Projekt", Action::newProject), [this] { whenSafeToLeave ([this] { startNewProject(); }); });
    menu.addSubMenu ("Neues Projekt aus Vorlage", makeTemplateMenu());
    menu.addItem (keys.label (utf8 ("Projekt öffnen..."), Action::open), [this] { chooseProject(); });

    if (const auto recent = getRecentProjects(); ! recent.isEmpty())
    {
        juce::PopupMenu projects;

        for (const auto& file : recent)
            projects.addItem (file.getFileNameWithoutExtension(), [this, file] { openFile (file); });

        menu.addSubMenu ("Zuletzt verwendet", projects);
    }

    if (! session.getMissingFiles().isEmpty())
        menu.addItem ("Fehlende Dateien suchen...", [this] { chooseMissingFiles(); });

    menu.addSeparator();
    menu.addItem (keys.label ("Speichern", Action::save), [this] { save (false); });
    menu.addItem (keys.label ("Speichern unter...", Action::saveAs), [this] { save (true); });
    menu.addItem (utf8 ("Als eine Datei speichern..."), [this] { packProject(); });
    menu.addSubMenu (utf8 ("Projektstände"), makeVersionMenu());
    menu.addSeparator();
    menu.addItem (keys.label ("Verlauf...", Action::history), [this] { showHistory(); });
    menu.addItem (keys.label ("Audio oder MIDI importieren...", Action::import), [this] { chooseImport (false); });
    menu.addItem (keys.label ("Exportieren...", Action::exportAudio), [this] { showExport(); });
    menu.addItem ("Noten als MIDI speichern...", [this] { chooseMidiTarget (0); });
    menu.addSeparator();
    const bool shows = settings.getBoolValue ("showInstalledPlugins");
    juce::PopupMenu plugins;
    plugins.addItem (utf8 ("Plugin-Ordner öffnen"), [this] { openPluginFolder(); });
    plugins.addItem ("Plugin-Ordner neu einlesen", ! library.isSearching(), false, [this] { library.search (false); });
    rack.addFailedToMenu (plugins, true);
    plugins.addSeparator();
    plugins.addItem ("Installierte VST3-Plugins anzeigen", true, shows, [this, shows]
    {
        settings.setValue ("showInstalledPlugins", ! shows);
        rack.setShowsInstalled (! shows);
    });
    menu.addSubMenu ("Plugins", plugins);
    juce::PopupMenu sizes;

    for (const int percent : { 70, 80, 90, 100, 110, 125 })
        sizes.addItem (juce::String (percent) + " %", true, percent == juce::roundToInt (getViewScale (settings) * 100.0f), [this, percent] { setViewScale (percent); });

    menu.addSubMenu (utf8 ("Ansichtsgröße"), sizes);
    juce::PopupMenu view;
    view.addItem (keys.label ("Editor", Action::editor), true, dockHost.isPanelWanted (DockId::Editor), [this] { setPanelOpen (DockId::Editor, ! dockHost.isPanelWanted (DockId::Editor)); });
    view.addItem ("Instrument Rack", true, dockHost.isPanelWanted (DockId::Rack), [this] { setPanelOpen (DockId::Rack, ! dockHost.isPanelWanted (DockId::Rack)); });
    view.addItem (keys.label ("Mixer", Action::mixer), true, dockHost.isPanelWanted (DockId::Mixer), [this] { setPanelOpen (DockId::Mixer, ! dockHost.isPanelWanted (DockId::Mixer)); });
    view.addItem (keys.label ("Browser", Action::browser), true, dockHost.isPanelWanted (DockId::Browser), [this] { setPanelOpen (DockId::Browser, ! dockHost.isPanelWanted (DockId::Browser)); });
    view.addSeparator();
    view.addItem (keys.label ("Tastatur als MIDI", Action::typing), true, typingButton.getToggleState(), [this] { typingButton.triggerClick(); });
    view.addItem (keys.label ("Groove", Action::pocket), [this] { pocketButton.triggerClick(); });
    view.addItem (keys.label ("Lyrics", Action::lyrics), [this] { lyricsButton.triggerClick(); });
    menu.addSubMenu ("Ansicht", view);
    menu.addItem (keys.label (utf8 ("Tastenkürzel..."), Action::shortcuts), [this] { showShortcuts(); });
    menu.addItem (keys.label ("MIDI-Controller...", Action::controllers), [this] { showControllers(); });
    juce::PopupMenu help;
    const auto tell = [this] (const juce::Result& result) { if (result.failed()) showProblem (result.getErrorMessage()); };
    help.addItem ("Anleitung", [tell] { tell (Manual::open (getDataFolder())); });
    help.addItem ("Lizenzen", [tell] { tell (Manual::openLicences (getDataFolder())); });
    help.addSeparator();

    if (UpdateCheck::isNeeded())
    {
        const bool looks = settings.getBoolValue ("lookForUpdates", true);
        help.addItem ("Beim Start nach Updates suchen", true, looks, [this, looks] { settings.setValue ("lookForUpdates", ! looks); });
    }

    help.addItem (juce::String ("AS1 PAC ") + JUCE_APPLICATION_VERSION_STRING + (sizeof (void*) == 8 ? ", 64 Bit" : ", 32 Bit"), false, false, [] {});
    menu.addSubMenu ("Hilfe", help);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (fileButton).withDeletionCheck (*this));
}

void MainComponent::openPluginFolder()
{
    const auto& folder = library.getOwnFolder();

    if (const auto made = folder.createDirectory(); made.failed())
        showProblem (utf8 ("Der Plugin-Ordner konnte nicht angelegt werden:\n") + folder.getFullPathName());
    else
        folder.startAsProcess();
}

void MainComponent::whenSafeToLeave (std::function<void()> action)
{
    if (session.isRecording())
        stopRecording();

    if (! session.hasUnsavedChanges())
    {
        action();
        return;
    }

    ask (juce::MessageBoxOptions()
        .withIconType (juce::MessageBoxIconType::NoIcon)
        .withTitle ("Nicht gespeichert")
        .withMessage (utf8 ("Das Projekt enthält nicht gespeicherte Änderungen."))
        .withButton ("Speichern", 1)
        .withButton ("Verwerfen", 2)
        .withButton ("Abbrechen", 0)
        .withAssociatedComponent (this),
        [safe = juce::Component::SafePointer<MainComponent> (this), action] (int result)
        {
            if (safe == nullptr)
                return;

            if (result == 1)
                safe->save (false, action);
            else if (result == 2)
                action();
        });
}

void MainComponent::openFile (const juce::File& file)
{
    if (file.hasFileExtension (Session::getExtension()))
        whenSafeToLeave ([this, file] { openProject (file); });
    else if (file.hasFileExtension (ProjectPackage::getExtension()))
        whenSafeToLeave ([this, file] { unpackProject (file); });
    else
        importFiles ({ file.getFullPathName() }, 0, 0.0);
}

void MainComponent::openProject (const juce::File& file)
{
    engine.stop();

    if (const auto result = session.open (file); result.failed())
    {
        showProblem (result.getErrorMessage());
        return;
    }

    settings.setValue ("projectFolder", file.getParentDirectory().getFullPathName());
    rememberProject (file);
    closeInstruments();
    arrange.zoomToFit();

    showMissingFiles();
}

void MainComponent::showMissingFiles()
{
    auto missing = session.getMissingFiles();

    if (missing.isEmpty())
        return;

    const int count = missing.size();
    missing.removeRange (8, count);
    ask (juce::MessageBoxOptions()
        .withIconType (juce::MessageBoxIconType::NoIcon)
        .withTitle (count == 1 ? "Eine Datei fehlt" : juce::String (count) + " Dateien fehlen")
        .withMessage (utf8 ("Die Dateien wurden verschoben, umbenannt oder gelöscht. Ein Suchordner kann angegeben werden, Unterordner werden einbezogen.\n\n")
                          + missing.joinIntoString ("\n") + (count > 8 ? "\n..." : ""))
        .withButton ("Suchen...", 1)
        .withButton (utf8 ("Später"), 0)
        .withAssociatedComponent (this),
        [safe = juce::Component::SafePointer<MainComponent> (this)] (int button)
        {
            if (safe != nullptr && button == 1)
                safe->chooseMissingFiles();
        });
}

void MainComponent::chooseMissingFiles()
{
    chooser = std::make_unique<juce::FileChooser> (utf8 ("Suchordner auswählen"), getFolder ("projectFolder"));
    launchChooser (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& c)
    {
        if (c.getResult() == juce::File())
            return;

        const int before = session.getMissingFiles().size();
        juce::MouseCursor::showWaitCursor();
        const int found = session.findMissingFiles (c.getResult());
        juce::MouseCursor::hideWaitCursor();

        if (found == before)
            tell (utf8 ("Alle Dateien gefunden. Beim Speichern werden sie in das Projekt übernommen."));
        else if (found > 0)
            tell (juce::String (found) + " von " + juce::String (before) + utf8 (" gefunden. Weitere Ordner über Datei, Fehlende Dateien suchen."));
        else
            tell (utf8 ("Keine Dateien gefunden. Weitere Ordner über Datei, Fehlende Dateien suchen."));
    });
}

void MainComponent::chooseProject()
{
    chooser = std::make_unique<juce::FileChooser> (utf8 ("Projekt öffnen"), getFolder ("projectFolder"), "*" + Session::getExtension() + ";*" + ProjectPackage::getExtension());
    launchChooser (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& c)
                          {
                              if (const auto file = c.getResult(); file != juce::File())
                                  openFile (file);
                          });
}

void MainComponent::chooseImport (bool onlyMidi)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    chooser = std::make_unique<juce::FileChooser> (onlyMidi ? "MIDI-Datei importieren" : "Audio oder MIDI importieren", getFolder (onlyMidi ? "midiFolder" : "audioFolder"),
                                                   onlyMidi ? juce::String ("*.mid;*.midi") : formats.getWildcardForAllFormats() + ";*.mid;*.midi");
    launchChooser (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& c)
                          {
                              juce::StringArray files;

                              for (const auto& file : c.getResults())
                                  files.add (file.getFullPathName());

                              // An empty selected track is used, otherwise a new one appears.
                              const auto* track = session.getSong().findTrack (arrange.getSelectedTrack());
                              importFiles (files, track != nullptr && (track->isInstrument() || track->clips.empty()) && files.size() == 1 ? track->id : 0,
                                           engine.getPositionSeconds());
                          });
}

void MainComponent::importMidi (const juce::File& file, juce::int64 trackID, double seconds)
{
    MidiFiles::Content content;
    LoopInfo info;

    if (readMidi (file, content, info))
        insertMidi (content, info, trackID, seconds);
}

bool MainComponent::readMidi (const juce::File& file, MidiFiles::Content& content, LoopInfo& info)
{
    if (const auto result = MidiFiles::read (file, content); result.failed())
    {
        showProblem (result.getErrorMessage());
        return false;
    }

    settings.setValue ("midiFolder", file.getParentDirectory().getFullPathName());
    info = LoopInfo::fromPath (file.getParentDirectory().getFileName() + "/" + file.getFileName());
    MidiFiles::chooseSounds (content, info);

    if (info.bpm > 0.0 && content.tempos.empty())
        content.bpm = info.bpm; // many files just say 120

    return true;
}

void MainComponent::insertMidi (const MidiFiles::Content& content, const LoopInfo& info, juce::int64 trackID, double seconds)
{
    if (session.isRecording())
        return;

    const bool wasEmpty = juce::approximatelyEqual (session.getSong().getLength(), 0.0);
    juce::int64 made = 0, track = 0;
    session.finishGesture();
    session.edit ([&] (Song& song)
    {
        double beat = 0.0;

        if (wasEmpty) // the first one sets the pace
        {
            if (content.bpm > 0.0)
                song.setTempo (std::round (content.bpm * 100.0) / 100.0);

            if (content.beatsPerBar > 0)
                song.beatsPerBar = content.beatsPerBar;

            if (info.root >= 0)
            {
                song.scaleRoot = info.root;
                song.scale = info.minor ? 1 : 9; // natural minor, major
            }

            BeatMap map = song;
            map.setTempos (content.tempos);
            map.setMetres (content.metres);
            song.setBeats (map);
        }
        else
        {
            beat = song.getBar (song.toBeats (juce::jmax (0.0, seconds))).start;
        }

        made = MidiFiles::insert (song, content, beat, trackID);

        for (const auto& t : song.tracks)
            for (const auto& clip : t.noteClips)
                if (clip.id == made)
                    track = t.id;
    });

    if (wasEmpty)
        arrange.zoomToFit();

    arrange.select (track, made);
}

void MainComponent::chooseMidiTarget (juce::int64 clipID)
{
    const auto name = session.getFile() == juce::File() ? juce::String ("Mein Song") : session.getFile().getFileNameWithoutExtension();
    chooser = std::make_unique<juce::FileChooser> ("Als MIDI speichern", getFolder ("midiFolder").getChildFile (name + (clipID != 0 ? " Pattern" : "") + ".mid"), "*.mid");
    launchChooser (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, clipID] (const juce::FileChooser& c)
    {
        if (c.getResult() == juce::File())
            return;

        const auto file = c.getResult().withFileExtension ("mid");
        auto song = session.getSong();
        Track* track = nullptr;
        const auto* clip = clipID != 0 ? song.findNoteClip (clipID, &track) : nullptr;

        if (clipID != 0 && clip == nullptr)
            return;

        if (const auto result = clip != nullptr ? MidiFiles::writePattern (file, song, *track, *clip) : MidiFiles::writeSong (file, song); result.failed())
            showProblem (result.getErrorMessage());
        else
            settings.setValue ("midiFolder", file.getParentDirectory().getFullPathName());
    });
}

void MainComponent::importFiles (const juce::StringArray& files, juce::int64 trackID, double seconds)
{
    if (session.isRecording() || files.isEmpty())
        return;

    juce::StringArray audio;

    for (const auto& path : files)
    {
        if (juce::File (path).hasFileExtension ("mid;midi"))
            importMidi (juce::File (path), files.size() == 1 ? trackID : 0, seconds);
        else
            audio.add (path);
    }

    if (audio.isEmpty())
        return;

    if (const auto* track = session.getSong().findTrack (trackID); track != nullptr && track->isInstrument())
        trackID = 0;

    const bool wasEmpty = juce::approximatelyEqual (session.getSong().getLength(), 0.0);
    juce::StringArray problems;

    if (wasEmpty && trackID == 0 && ! session.getSong().tracks.empty())
        trackID = session.getSong().tracks.front().id; // the first beat belongs on the first track

    juce::MouseCursor::showWaitCursor();

    for (const auto& path : audio)
    {
        const juce::File file (path);

        if (const auto result = session.importAudio (file, audio.size() == 1 ? trackID : 0, seconds); result.failed())
            problems.add (result.getErrorMessage());
        else
            settings.setValue ("audioFolder", file.getParentDirectory().getFullPathName());
    }

    double found = 0.0;

    if (wasEmpty && trackID == 0 && ! session.getSong().tracks.empty())
        trackID = session.getSong().tracks.back().id; // made for it

    // The first beat sets the pace, unless somebody has already done so.
    if (const auto& song = session.getSong(); wasEmpty && audio.size() == 1 && trackID != 0 && problems.isEmpty() && song.tempos.empty() && juce::exactlyEqual (song.bpm, 120.0))
        found = session.takeTempoFrom (trackID);

    juce::MouseCursor::hideWaitCursor();

    if (found > 0.0)
        tell ("Tempo erkannt: " + withComma (found, std::abs (found - std::round (found)) < 0.001 ? 0 : 2) + utf8 (" BPM. Beat am Raster ausgerichtet. Mit Rückgängig verwerfen."));

    if (wasEmpty)
        arrange.zoomToFit();

    if (! problems.isEmpty())
        showProblem (problems.joinIntoString ("\n"));
}

void MainComponent::save (bool askForName, std::function<void()> afterwards)
{
    const auto write = [this, afterwards] (const juce::File& file)
    {
        if (const auto result = session.save (file); result.failed())
        {
            showProblem (result.getErrorMessage());
            return;
        }

        settings.setValue ("projectFolder", file.getParentDirectory().getFullPathName());
        rememberProject (file);

        if (afterwards)
            afterwards();
    };

    if (session.isRecording())
        return;

    if (! askForName && session.getFile() != juce::File())
    {
        write (session.getFile());
        return;
    }

    getDefaultFolder().createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Projekt speichern", getFolder ("projectFolder").getChildFile ("Mein Song" + Session::getExtension()),
                                                   "*" + Session::getExtension());
    launchChooser (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [write] (const juce::FileChooser& c)
                          {
                              if (const auto file = c.getResult(); file != juce::File())
                                  write (file.withFileExtension (Session::getExtension()));
                          });
}

void MainComponent::showExport()
{
    if (session.isRecording())
        return;

    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = "Exportieren";
    options.dialogBackgroundColour = Colours::background;
    options.content.setOwned (new ExportPanel (session.getSong(), settings, [this] (const ExportPanel::Choice& choice) { chooseExport (choice); }));
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}

void MainComponent::showPocket()
{
    if (pocketWindow != nullptr && pocketWindow->isVisible())
    {
        pocketWindow->setVisible (false);
        return;
    }

    auto panel = std::make_unique<PocketPanel> (session);
    panel->onKey = [this] (const juce::KeyPress& key) { return keyPressed (key); };
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = "Groove";
    options.dialogBackgroundColour = Colours::background;
    options.content.setOwned (panel.release());
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = false;
    pocketWindow.reset (options.create()); // the song has to go on playing under it, so it blocks nothing
    pocketWindow->setAlwaysOnTop (true);
    pocketWindow->setVisible (true);
    pocketWindow->getContentComponent()->grabKeyboardFocus();
}

void MainComponent::showHistory()
{
    if (historyWindow != nullptr && historyWindow->isVisible())
    {
        historyWindow->setVisible (false);
        return;
    }

    auto panel = std::make_unique<HistoryPanel> (session);
    panel->onKey = [this] (const juce::KeyPress& key) { return keyPressed (key); };
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = "Verlauf";
    options.dialogBackgroundColour = Colours::background;
    options.content.setOwned (panel.release());
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = true;
    historyWindow.reset (options.create()); // the song has to go on playing under it, so it blocks nothing
    historyWindow->setAlwaysOnTop (true);
    historyWindow->setVisible (true);
    historyWindow->getContentComponent()->grabKeyboardFocus();
}

void MainComponent::showLyrics (int bar)
{
    if (bar < 0 && lyricsWindow != nullptr && lyricsWindow->isVisible())
    {
        lyricsWindow->setVisible (false);
        return;
    }

    if (lyricsWindow == nullptr)
    {
        auto panel = std::make_unique<LyricsPanel> (session, engine);
        panel->onKey = [this] (const juce::KeyPress& key) { return keyPressed (key); };
        juce::DialogWindow::LaunchOptions options;
        options.dialogTitle = "Lyrics";
        options.dialogBackgroundColour = Colours::background;
        options.content.setOwned (panel.release());
        options.componentToCentreAround = this;
        options.useNativeTitleBar = true;
        options.resizable = true;
        lyricsWindow.reset (options.create());
        lyricsWindow->setAlwaysOnTop (true);
    }

    lyricsWindow->setVisible (true);
    auto& panel = *static_cast<LyricsPanel*> (lyricsWindow->getContentComponent());
    panel.grabKeyboardFocus();

    if (bar >= 0)
        panel.edit (bar);
}

void MainComponent::rememberProject (const juce::File& file)
{
    auto paths = juce::StringArray::fromLines (settings.getValue ("recentProjects"));
    paths.removeString (file.getFullPathName(), true);
    paths.insert (0, file.getFullPathName());
    paths.removeEmptyStrings();
    paths.removeRange (8, paths.size());
    settings.setValue ("recentProjects", paths.joinIntoString ("\n"));
}

juce::Array<juce::File> MainComponent::getRecentProjects() const
{
    juce::Array<juce::File> files;

    for (const auto& path : juce::StringArray::fromLines (settings.getValue ("recentProjects")))
        if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile())
            files.add (juce::File (path));

    return files;
}

void MainComponent::showShortcuts()
{
    if (shortcutWindow != nullptr)
    {
        shortcutWindow->toFront (true);
        return;
    }

    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = utf8 ("Tastenkürzel");
    options.dialogBackgroundColour = Colours::background;
    options.content.setOwned (new ShortcutPanel());
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = false;
    shortcutWindow = options.launchAsync();
}

void MainComponent::lookForUpdate()
{
    if (! settings.getBoolValue ("lookForUpdates", true) || ! UpdateCheck::isNeeded())
    {
        updateButton.setVisible (false);
        return;
    }

    updates.start(); // only the first time

    // Nothing appears while somebody is recording or listening.
    if (updateButton.isVisible() || session.isRecording() || engine.isPlaying())
        return;

    const auto version = updates.getAnswer();

    if (UpdateCheck::isNewer (version, JUCE_APPLICATION_VERSION_STRING) && version != settings.getValue ("skippedUpdate"))
    {
        updateButton.setButtonText ("Update " + version);
        updateButton.setVisible (true);
    }
}

void MainComponent::showUpdate()
{
    const auto version = updates.getAnswer();
    ask (juce::MessageBoxOptions()
        .withIconType (juce::MessageBoxIconType::NoIcon)
        .withTitle ("Update")
        .withMessage ("AS1 PAC " + version + utf8 (" ist verfügbar, installiert ist ") + JUCE_APPLICATION_VERSION_STRING
                          + utf8 (".\n\n\"Herunterladen\" öffnet die Download-Seite im Browser. Projekte und Einstellungen bleiben bei der Installation erhalten."))
        .withButton ("Herunterladen", 1)
        .withButton (utf8 ("Später"), 2)
        .withButton (utf8 ("Version überspringen"), 3)
        .withAssociatedComponent (this),
        [this, version] (int result)
        {
            if (result == 1 && ! UpdateCheck::getDownloadPage().launchInDefaultBrowser())
                showProblem (utf8 ("Der Browser konnte nicht geöffnet werden. Download-Seite: ") + UpdateCheck::getDownloadPage().toString (false));

            if (result == 3)
            {
                settings.setValue ("skippedUpdate", version);
                updateButton.setVisible (false);
            }
        });
}

void MainComponent::chooseExport (const ExportPanel::Choice& choice)
{
    if (choice.onlyMeasure)
    {
        startExport (choice, {});
        return;
    }

    const bool stems = choice.what != ExportPanel::What::mix;
    const juce::String extension (choice.settings.getExtension());
    const auto name = session.getFile() == juce::File() ? juce::String ("Mein Song") : session.getFile().getFileNameWithoutExtension();

    if (stems)
    {
        chooser = std::make_unique<juce::FileChooser> (utf8 ("Zielordner für Stems auswählen"), getFolder ("exportFolder"));
        launchChooser (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this, choice, name] (const juce::FileChooser& c)
        {
            if (c.getResult() == juce::File())
                return;

            settings.setValue ("exportFolder", c.getResult().getFullPathName());
            startExport (choice, c.getResult().getChildFile (name + (choice.what == ExportPanel::What::stems ? " Stems" : " Stems ohne Effekte")).getNonexistentSibling());
        });
        return;
    }

    chooser = std::make_unique<juce::FileChooser> ("Song exportieren", getFolder ("exportFolder").getChildFile (name + "." + extension), "*." + extension);
    launchChooser (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, choice, extension] (const juce::FileChooser& c)
    {
        if (c.getResult() == juce::File())
            return;

        // A name may have dots in it. Whatever is added here was not part of the question about overwriting.
        auto file = c.getResult();

        if (! file.hasFileExtension (extension))
            file = file.getSiblingFile (file.getFileName() + "." + extension).getNonexistentSibling();

        bool used = false;
        auto song = session.getSong();
        song.forEachFile ([&] (juce::File& f) { used = used || f == file; });

        if (used)
        {
            showProblem (utf8 ("Diese Datei wird im Projekt verwendet. Bitte einen anderen Namen wählen."));
            return;
        }

        settings.setValue ("exportFolder", file.getParentDirectory().getFullPathName());
        startExport (choice, file);
    });
}

void MainComponent::startExport (const ExportPanel::Choice& choice, const juce::File& file)
{
    const bool stems = choice.what != ExportPanel::What::mix;
    const auto exportSettings = choice.settings;
    exporter = std::make_unique<ExportJob> (session.getSong(), engine.getPlugins(), [this] (const Insert& insert, double rate, int blockSize, juce::String& error) { return library.create (insert, rate, blockSize, error); },
                                            file, choice, this, [this, file, exportSettings, stems, onlyMeasure = choice.onlyMeasure] (const ExportReport& report)
    {
        if (report.result.failed())
        {
            showProblem (report.result.getErrorMessage());
            return;
        }

        const float peak = juce::Decibels::gainToDecibels (report.peak, -100.0f);
        juce::String message;

        if (! onlyMeasure)
            message << "Export abgeschlossen: " << file.getFullPathName() << "\n\n";

        if (stems)
            message << "Spitzenpegel: " << withComma (peak, 1) << " dBFS";
        else
            message << describeLoudness (report, exportSettings, onlyMeasure);

        if (peak > 0.0f && exportSettings.bits != 32 && stems)
            message << utf8 ("\n\nMindestens ein Stem übersteuert. Empfehlung: WAV mit 32 Bit Float.");
        else if (peak > 0.0f && exportSettings.bits != 32)
            message << utf8 ("\n\nÜbersteuerung. Master-Pegel um mindestens ") << withComma (std::ceil (peak * 10.0f) / 10.0f, 1) << (onlyMeasure ? " dB reduzieren." : " dB reduzieren und erneut exportieren.");

        if (! report.missingFiles.isEmpty())
            message << utf8 ("\n\nFolgende Dateien fehlen und wurden nicht exportiert:\n") << report.missingFiles.joinIntoString ("\n");

        if (const auto& missing = static_cast<const ExportJob&> (*exporter).missingPlugins; ! missing.isEmpty())
            message << utf8 ("\n\nFolgende Plugins waren nicht geladen und fehlen im Mix:\n") << missing.joinIntoString ("\n");

        showProblem (message);
    });
    exporter->launchThread();
}

//==============================================================================
void MainComponent::freezeTracks (const std::set<juce::int64>& trackIDs)
{
    FreezeJob::Files files;

    for (const auto id : trackIDs)
        if (const auto* track = session.getSong().findTrack (id))
        {
            juce::File file;

            if (const auto made = session.makeFreezeFile (*track, file); made.failed())
            {
                showProblem (made.getErrorMessage());
                return;
            }

            // Tracks of the same name must not share a file.
            for (int number = 2; std::any_of (files.begin(), files.end(), [&] (const auto& other) { return other.second == file; }); ++number)
                file = file.getSiblingFile (file.getFileNameWithoutExtension() + " " + juce::String (number) + ".wav").getNonexistentSibling();

            files[id] = file;
        }

    if (files.empty())
        return;

    const double rate = engine.getSampleRate() > 0.0 ? engine.getSampleRate() : 44100.0;
    auto job = std::make_unique<FreezeJob> (session.getSong(), engine.getPlugins(), [this] (const Insert& insert, double r, int blockSize, juce::String& error) { return library.create (insert, r, blockSize, error); },
                                            files, rate, this, [this] (const auto& made, const juce::Result& result)
    {
        const auto frozen = result.wasOk() ? session.freeze (made) : result;

        if (frozen.failed())
            showProblem (frozen.getErrorMessage());
    });

    if (! job->missing.isEmpty())
    {
        showProblem (utf8 ("Folgende Plugins sind nicht geladen und können nicht eingefroren werden:\n") + job->missing.joinIntoString ("\n"));
        return;
    }

    exporter = std::move (job);
    exporter->launchThread();
}

//==============================================================================
void MainComponent::seekToStart()
{
    engine.seek (0.0);
}

void MainComponent::togglePlay()
{
    if (session.isRecording())
        stopRecording();
    else if (engine.isPlaying())
        engine.stop();
    else
    {
        output.endTest();
        engine.play();
    }
}

void MainComponent::stopPlayback()
{
    if (session.isRecording())
        stopRecording();
    else
        engine.stop();
}

void MainComponent::setWorkspace (int next)
{
    workspace = juce::jlimit (0, 2, next);
    settings.setValue ("workspace", workspace);

    for (int i = 0; i < 3; ++i)
    {
        auto& button = workspaceButtons[(size_t) i];
        button.setToggleState (i == workspace, juce::dontSendNotification);
        button.setColour (juce::TextButton::buttonOnColourId, Colours::raised);
        button.setColour (juce::TextButton::textColourOnId, i == 1 ? Colours::red : i == 2 ? Colours::secondary : Colours::accent);
    }

    inspector.setWorkspace (workspace);
    updateDock();
    resized();
}

void MainComponent::showOpenMenu()
{
    dockHost.showClosedMenu (openButton);
}

void MainComponent::setPanelOpen (DockId id, bool open)
{
    if (open && id == DockId::Editor)
    {
        const auto* track = session.getSong().findTrack (arrange.getSelectedTrack());
        const bool instrument = track != nullptr && track->isInstrument();
        const bool empty = track != nullptr && track->id == openEmpty && session.getSong().canTakeInstrument (openEmpty);

        if (! instrument && ! empty)
            tell (utf8 ("Keine Instrumentenspur ausgewählt. Wähle eine Instrumentenspur, um Noten in der Piano Roll zu bearbeiten."));
    }

    dockHost.setPanelWanted (id, open);

    if (id == DockId::Browser)
    {
        browserButton.setToggleState (open, juce::dontSendNotification);
        settings.setValue ("browserOpen", open);
    }
    else if (id == DockId::Mixer)
    {
        mixerWanted = open;
        mixerButton.setToggleState (open, juce::dontSendNotification);
        settings.setValue ("mixer", open);
    }
    else if (id == DockId::Inspector)
    {
        inspectorButton.setToggleState (open, juce::dontSendNotification);
        settings.setValue ("inspectorOpen", open);
    }
    else if (id == DockId::Rack)
    {
        rackButton.setToggleState (open, juce::dontSendNotification);
        settings.setValue ("rackOpen", open);
        if (open)
            instrumentRackPanel.refresh();
    }
    else if (id == DockId::Editor)
    {
        dockButton.setToggleState (open, juce::dontSendNotification);
        settings.setValue ("dock", open);
    }

    updateDock();
}

void MainComponent::refreshInspector()
{
    if (inspector.isVisible())
        inspector.refresh();
}

void MainComponent::toggleRecord()
{
    if (session.isRecording())
    {
        stopRecording();
        return;
    }

    if (! hasMicrophone())
        return;

    output.endTest();

    // Straight from playback there is no time for a count-in.
    const bool countIn = countInButton.getToggleState() && ! engine.isPlaying();

    recordCheck.reset();
    recordPeak = 0.0f;
    backups.prepareForRecording();

    if (const auto result = session.startRecording (engine.getPositionSeconds(), countIn, arrange.getSelectedTrack()); result.failed())
        showProblem (result.getErrorMessage());
    else
        recordingRate = engine.getSampleRate();
}

bool MainComponent::hasMicrophone()
{
    const auto& tracks = session.getSong().tracks;

    if (std::none_of (tracks.begin(), tracks.end(), [] (const auto& t) { return t.armed && ! t.isInstrument(); }) || ! getInputNames().isEmpty())
        return true;

    tell (utf8 ("Kein Eingang aktiv. Bitte ein Mikrofon auswählen."));
    showDeviceSettings();
    return false;
}

void MainComponent::punchAgain()
{
    if (! hasMicrophone())
        return;

    output.endTest();
    recordCheck.reset();
    recordPeak = 0.0f;
    backups.prepareForRecording();
    const auto result = session.punchAgain (settings.getIntValue ("runUpBars", 2));

    if (session.isRecording())
        recordingRate = engine.getSampleRate();

    if (result.failed())
        showProblem (result.getErrorMessage());
}

float MainComponent::getViewScale (juce::PropertiesFile& settings)
{
    return (float) juce::jlimit (70, 125, settings.getIntValue ("viewScale", 80)) * 0.01f;
}

void MainComponent::setViewScale (int percent)
{
    const float before = getViewScale (settings);
    settings.setValue ("viewScale", percent);
    const float after = getViewScale (settings);

    // The window keeps its place and size on the screen, only what is in it gets smaller.
    auto* window = getTopLevelComponent();
    const auto bounds = (window->getBounds().toFloat() * (before / after)).toNearestInt();

    if (auto* document = dynamic_cast<juce::DocumentWindow*> (window); document == nullptr || ! document->isFullScreen())
        window->setBounds (bounds);

    applyWindowScale();
}

void MainComponent::applyWindowScale()
{
    if (applyingScale || ! isShowing())
        return;

    applyingScale = true;
    const float view = getViewScale (settings);
    const float current = juce::jmax (0.1f, juce::Desktop::getInstance().getGlobalScaleFactor());

    if (! juce::approximatelyEqual (current, view))
        juce::Desktop::getInstance().setGlobalScaleFactor (view);

    applyingScale = false;
}

void MainComponent::stopRecording()
{
    if (const auto result = session.stopRecording(); result.failed())
        showProblem (result.getErrorMessage());
    else if (recordPeak > 0.99f)
        tell (utf8 ("Take übersteuert. Eingangsverstärkung reduzieren und Aufnahme wiederholen."));

    recordPeak = 0.0f;
}

void MainComponent::keepLastInput()
{
    if (const auto result = session.keepLastInput(); result.failed())
        tell (result.getErrorMessage());
    else
        tell (utf8 ("Eingang als Take gesichert."));
}

void MainComponent::showRecordPanel()
{
    if (recordWindow != nullptr && recordWindow->isVisible())
    {
        recordWindow->setVisible (false);
        return;
    }

    if (recordWindow == nullptr)
    {
        auto panel = std::make_unique<RecordPanel> (session, engine, output, devices, getDataFolder().getChildFile ("Raumprofil.wav"));
        panel->onKey = [this] (const juce::KeyPress& key) { return keyPressed (key); };
        panel->getInputNames = [this] { return getInputNames(); };
        panel->getInput = [this]
        {
            const auto& tracks = session.getSong().tracks;
            const auto armed = std::find_if (tracks.begin(), tracks.end(), [] (const auto& t) { return t.armed && ! t.isInstrument(); });
            return armed != tracks.end() ? armed->inputLeft : 0;
        };
        panel->getCorrection = [this] { return latencies.get (deviceKey).value_or (LatencyCorrections::Correction { settings.getDoubleValue ("extraLatencyMs"), false }); };
        panel->onCorrection = [this] (LatencyCorrections::Correction correction)
        {
            latencies.set (deviceKey, correction);
            settings.setValue ("latencies", latencies.toXml().get());
            updateLatency (true);
        };
        panel->onDevice = [this] { showDeviceSettings(); };
        panel->onKeep = [this] { keepLastInput(); };
        panel->onMonitoring = [this] { monitorButton.triggerClick(); };
        panel->isMonitoring = [this] { return monitorButton.getToggleState(); };
        panel->onDirect = [this] (bool isDirect)
        {
            settings.setValue ("directMonitoring", isDirect);
            engine.setMonitoringDirect (isDirect);
        };
        panel->isDirect = [this] { return settings.getBoolValue ("directMonitoring"); };
        panel->onFilter = [this]
        {
            settings.setValue ("inputLowCut", output.getInputFilter().getLowCut());
            settings.setValue ("inputHum", output.getInputFilter().getHum());
        };
        panel->onSwitched = [this]
        {
            openMidiInputs(); // the manager closes them along with the device
            saveDeviceSettings();
            updateLatency();
        };
        juce::DialogWindow::LaunchOptions options;
        options.dialogTitle = "Aufnahme";
        options.dialogBackgroundColour = Colours::background;
        options.content.setOwned (panel.release());
        options.componentToCentreAround = this;
        options.useNativeTitleBar = true;
        options.resizable = false;
        recordWindow.reset (options.create());
        recordWindow->setAlwaysOnTop (true);
    }

    recordWindow->setVisible (true);
    recordWindow->getContentComponent()->grabKeyboardFocus();
}

juce::String MainComponent::getDeviceKey() const
{
    if (auto* device = devices.getCurrentAudioDevice())
    {
        const auto setup = devices.getAudioDeviceSetup();
        return LatencyCorrections::getKey (device->getTypeName(), setup.inputDeviceName, setup.outputDeviceName, device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples());
    }

    return {};
}

void MainComponent::updateLatency (bool force)
{
    const auto key = getDeviceKey();

    if (std::exchange (deviceKey, key) == key && ! force)
        return;

    // Before 0.58 there was one value for everything. It counts until this device gets its own.
    const auto correction = latencies.get (key);
    engine.setExtraLatency ((correction ? correction->ms : settings.getDoubleValue ("extraLatencyMs")) / 1000.0);
}

void MainComponent::showDeviceSettings()
{
    engine.stop();
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = utf8 ("Audiogerät");
    options.dialogBackgroundColour = Colours::background;
    options.content.setOwned (new DeviceSettings (devices));
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = false;
    deviceWindow = options.launchAsync();
}

void MainComponent::saveDeviceSettings()
{
    if (! deviceWasOpened)
        return;

    if (const auto* chosen = keeper.getChosen())
        settings.setValue ("audioDeviceWithInput", chosen);
}

juce::StringArray MainComponent::getInputNames() const
{
    juce::StringArray active;

    if (auto* device = devices.getCurrentAudioDevice())
    {
        // The driver only delivers the channels that are switched on, packed together.
        const auto all = device->getInputChannelNames();
        const auto enabled = device->getActiveInputChannels();

        for (int i = 0; i < all.size(); ++i)
            if (enabled[i])
                active.add (all[i]);
    }

    return active;
}

juce::String MainComponent::describeDevice() const
{
    if (auto* device = devices.getCurrentAudioDevice())
    {
        const auto setup = devices.getAudioDeviceSetup();
        const auto rate = device->getCurrentSampleRate();
        const auto latency = 1000.0 * (device->getInputLatencyInSamples() + device->getOutputLatencyInSamples()) / rate;
        return "Ausgang: " + device->getName() + "  |  Eingang: " + (! getInputNames().isEmpty() ? setup.inputDeviceName : "kein Mikrofon" + (keeper.getMissing().isEmpty() ? juce::String() : ", " + keeper.getMissing() + " fehlt"))
             + "  |  " + withComma (rate / 1000.0, 1) + " kHz  |  Latenz " + withComma (latency, 1) + " ms"
             + (engine.getPluginLatency() > 0.0 ? " + Plugins " + withComma (1000.0 * engine.getPluginLatency(), 1) + " ms" : juce::String())
             + "  |  " + shownLoad + "Aussetzer: " + juce::String (engine.getUnderrunCount() + deviceXRuns);
    }

    if (! deviceWasOpened)
        return utf8 ("Audiogerät wird geöffnet...");

    return utf8 ("Kein Audiogerät aktiv. Auswahl im Aufnahme-Menü unter Audiogerät.");
}

void MainComponent::updateLoad()
{
    if (const double now = juce::Time::getMillisecondCounterHiRes(); now >= nextLoadTime)
        nextLoadTime = now + 1000.0;
    else
        return;

    const auto loads = engine.getPlugins().readLoads();
    const auto toPercent = [] (double share) { return juce::String (juce::roundToInt (100.0 * share)) + " %"; };
    const auto describe = [&] (const std::pair<juce::int64, double>& load)
    {
        juce::String text;
        session.getSong().forEachChannel ([&] (const Track& track)
        {
            for (const auto& insert : track.inserts)
                if (insert.id == load.first)
                    text = insert.name + " (" + (track.role == Track::Role::master ? juce::String ("Master") : track.name) + ") " + toPercent (load.second);
        });
        return text;
    };

    const double total = devices.getCpuUsage();
    shownLoad = "Auslastung " + toPercent (total);

    if (total >= 0.7 && ! loads.empty() && loads.front().second >= 0.05)
        shownLoad << utf8 (", höchster Anteil: ") << describe (loads.front());

    shownLoad << "  |  ";
    auto tip = utf8 ("Auslastung: Anteil der verfügbaren Zeit, den die Audioberechnung benötigt. Ab etwa 80 % drohen Aussetzer.");
    int numListed = 0;

    for (const auto& load : loads)
        if (load.second >= 0.005 && numListed < 5)
            tip << (numListed++ == 0 ? utf8 ("\n\nPlugins mit dem höchsten Anteil:\n") : juce::String ("\n")) << describe (load);

    statusLabel.setTooltip (tip);
}

void MainComponent::timerCallback()
{
    const double position = engine.getPositionSeconds();

    session.updateRecording();
    engine.collectLiveSounds();
    engine.updatePlugins();
    updateLoad();
    lookForUpdate();
    rack.update();
    rack.tellCrashed();

    controls.update();

    if (engine.getPlugins().wasTouched())
    {
        session.markAsChanged();

        if (const auto [insertID, key] = engine.getPlugins().getLastTouched(); controls.isLearning() && key.isNotEmpty())
            controls.waitFor (ControlSurface::makePluginTarget (insertID, key));
    }

    if (controlOverlay.isVisible())
        controlOverlay.repaint();

    if (! isMouseButtonDownAnywhere())
    {
        session.updateLinks();
        backups.update();
    }

    // A key that is let go while another window has the focus never reports it.
    if (! juce::Process::isForegroundProcess())
        releaseTypedNotes();

    const float inputPeak = output.readInputPeak();

    if (! session.isRecording())
        updateLatency();

    session.updateInputHistory();

    if (recordWindow != nullptr)
        static_cast<RecordPanel*> (recordWindow->getContentComponent())->update (inputPeak);

    // Not while somebody is choosing a device or the panel is trying some out
    if (deviceWasOpened && deviceWindow == nullptr && (recordWindow == nullptr || ! static_cast<RecordPanel*> (recordWindow->getContentComponent())->isTrying()))
        keeper.update (juce::Time::getMillisecondCounterHiRes() * 0.001, session.isRecording());

    if (engine.isRecording())
    {
        recordCheck.add (inputPeak, juce::Time::getMillisecondCounterHiRes() * 0.001);
        recordPeak = juce::jmax (recordPeak, inputPeak);

        if (recordCheck.getState (true) == InputCheck::State::dead)
            tell (utf8 ("Kein Eingangssignal. Mikrofon und Stummschaltung prüfen."));

        auto* device = devices.getCurrentAudioDevice();

        // Punched out (with some time for the last sound to arrive), or the device went away.
        if (position > session.getRecordEnd() + 0.5 || engine.isDiskFull())
            stopRecording();
        else if (device == nullptr || ! device->isPlaying() || ! juce::exactlyEqual (engine.getSampleRate(), recordingRate))
        {
            stopRecording();
            showProblem (utf8 ("Verbindung zum Audiogerät während der Aufnahme unterbrochen. Das bis dahin aufgenommene Material wurde gespeichert."));
        }
    }

    // Drivers often count a dropout while starting up. Only those during playback matter.
    const int xRuns = devices.getXRunCount();

    if (engine.isPlaying() && xRuns > lastDeviceXRuns)
        deviceXRuns += xRuns - lastDeviceXRuns;

    lastDeviceXRuns = xRuns;

    playButton.setButtonText ("Play");
    playButton.setToggleState (engine.isPlaying(), juce::dontSendNotification);
    showTempo();
    timeLabel.setText (formatBars (position, session.getSong()) + "   " + formatTime (position).trim(), juce::dontSendNotification);
    clipLabel.setText (arrange.describeSelection(), juce::dontSendNotification);
    statusLabel.setText (juce::Time::getMillisecondCounterHiRes() < noticeEnd ? notice : library.isSearching() ? "Plugin-Suche: " + library.getSearchStatus() : describeDevice(), juce::dontSendNotification);
    cpuLabel.setText ("CPU " + juce::String (juce::roundToInt (100.0 * devices.getCpuUsage())) + " %", juce::dontSendNotification);

    if (auto* device = devices.getCurrentAudioDevice())
    {
        const auto rate = device->getCurrentSampleRate();
        const auto latency = rate > 0.0 ? 1000.0 * (device->getInputLatencyInSamples() + device->getOutputLatencyInSamples()) / rate : 0.0;
        latencyLabel.setText ("Latenz " + withComma (latency, 1) + " ms", juce::dontSendNotification);
    }
    else
        latencyLabel.setText (utf8 ("Latenz —"), juce::dontSendNotification);

    const auto& song = session.getSong();
    const auto& scales = NoteTools::getScales();
    const int scale = juce::jlimit (0, (int) scales.size() - 1, song.scale);
    projectLabel.setText ((session.getFile() == juce::File() ? juce::String ("Unbenannt") : session.getFile().getFileName())
                          + " · " + LoopInfo::getNoteName (song.scaleRoot) + (song.scale == 1 ? "-Moll" : song.scale == 9 ? "-Dur" : juce::String (" ") + scales[(size_t) scale].name),
                          juce::dontSendNotification);
    rasterLabel.setText (utf8 ("Raster ") + (juce::exactlyEqual (arrange.getFixedGrid(), 0.0) ? juce::String ("Auto") : juce::exactlyEqual (arrange.getFixedGrid(), ArrangeView::barGrid) ? juce::String ("Takt") : juce::String (arrange.getFixedGrid(), 3).replaceCharacter ('.', ',')), juce::dontSendNotification);
    const int bars = juce::jmax (1, song.getBar (song.toBeats (song.getLength()) + 1.0e-6).number + 1);
    songLabel.setText ("Song " + juce::String (bars) + " Takte", juce::dontSendNotification);
    saveLabel.setText (session.hasUnsavedChanges() ? "Nicht gespeichert" : "Gespeichert", juce::dontSendNotification);
    refreshInspector();
    engine.collectTrackPeaks();
    arrange.update();

    if (clipTools.isVisible())
        clipTools.update();

    if (lyricsWindow != nullptr && lyricsWindow->isVisible())
        static_cast<LyricsPanel*> (lyricsWindow->getContentComponent())->update();

    if (mixer.isVisible())
        mixer.update();

    if (! volume.isEnabled())
        volume.setValue (engine.getShownLevels (Song::masterID).first, juce::dontSendNotification);

    if (patternEditor.isVisible())
    {
        // Without a selection the pattern at the playhead is shown, so it changes while playing.
        if (arrange.getCurrentPattern() != patternEditor.getClipID() && ! isMouseButtonDownAnywhere())
            updateDock();

        patternEditor.update();
    }

    audioEditor.update();

    if (mixStage.isVisible())
        mixStage.update();

    flow.update();

    recordMenuButton.setToggleState (monitorButton.getToggleState() || punchButton.getToggleState(), juce::dontSendNotification);

    if (! meterArea.isEmpty())
    {
        const float left = engine.readPeak (0), right = engine.readPeak (1);
        meter.update (left, right);
        repaint (meterArea);
    }
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Colours::lane);
    g.setColour (Colours::panel);
    g.fillRect (0, 0, getWidth(), 40);
    g.fillRect (0, 40, getWidth(), 56);
    g.fillRect (0, getHeight() - 58, getWidth(), 58);
    g.setColour (Colours::line);
    g.drawHorizontalLine (39, 0.0f, (float) getWidth());
    g.drawHorizontalLine (95, 0.0f, (float) getWidth());
    g.drawHorizontalLine (getHeight() - 58, 0.0f, (float) getWidth());
    g.drawHorizontalLine (getHeight() - 28, 0.0f, (float) getWidth());
    g.setColour (Colours::raised);
    g.fillRect (10, 9, 22, 22);
    g.setColour (Colours::accent);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("A1", 10, 9, 22, 22, juce::Justification::centred);
    meter.paint (g, meterArea);
}

void MainComponent::resized()
{
    applyWindowScale();
    controlOverlay.setBounds (getLocalBounds());
    repaint();

    auto bounds = getLocalBounds();
    auto title = bounds.removeFromTop (40).reduced (10, 4);
    brandName.setBounds (title.removeFromLeft (78).removeFromTop (16).translated (28, 0));
    brandSub.setBounds (brandName.getX(), brandName.getBottom() - 2, 110, 14);
    title.removeFromLeft (40);
    fileButton.setBounds (title.removeFromLeft (58).withSizeKeepingCentre (58, 28));
    title.removeFromLeft (6);
    openButton.setBounds (title.removeFromLeft (72).withSizeKeepingCentre (72, 28));
    title.removeFromLeft (6);
    rackButton.setBounds (title.removeFromLeft (58).withSizeKeepingCentre (58, 28));
    title.removeFromLeft (10);
    const int projectW = juce::jlimit (40, 220, title.getWidth() - 140);
    projectLabel.setBounds (title.removeFromLeft (juce::jmax (0, projectW)));

    updateButton.setBounds (title.removeFromRight (updateButton.isVisible() ? juce::jmin (120, title.getWidth()) : 0));

    auto transport = bounds.removeFromTop (56).reduced (10, 8);
    const int rowH = transport.getHeight();
    const bool tight = getWidth() < 1500;
    const int gap = tight ? 4 : 6;
    const auto place = [&transport, rowH] (juce::Component& component, int width, int after = 6)
    {
        component.setBounds (transport.removeFromLeft (juce::jmax (1, width)).withHeight (rowH));
        transport.removeFromLeft (after);
    };

    place (startButton, 36, gap);
    place (playButton, tight ? 56 : 64, gap);
    place (stopButton, tight ? 56 : 64, gap);
    place (recordButton, tight ? 80 : 88, 2);
    place (recordMenuButton, 24, tight ? 6 : 10);
    place (timeLabel, tight ? 128 : 168, tight ? 6 : 8);
    tempoLabel.setBounds (transport.removeFromLeft (36).withHeight (rowH));
    place (tempo, tight ? 88 : 108, tight ? 6 : 8);
    place (metre, 64, tight ? 6 : 8);
    place (metronomeButton, tight ? 76 : 84, gap);
    place (loopButton, 52, gap);
    place (undoButton, 56, gap);
    place (redoButton, 56, gap);

    const int spaceGap = 4;
    int spaceW[] { 96, 88, 52 };
    const int spaceNeed = spaceW[0] + spaceW[1] + spaceW[2] + spaceGap * 2;
    int latW = tight ? 96 : 110, cpuW = tight ? 68 : 80;

    if (transport.getWidth() < spaceNeed + latW + cpuW)
    {
        latW = juce::jlimit (0, latW, transport.getWidth() - spaceNeed - cpuW);
        cpuW = juce::jlimit (0, cpuW, transport.getWidth() - spaceNeed - latW);
    }

    latencyLabel.setBounds (transport.removeFromRight (juce::jmax (0, latW)).withHeight (rowH));
    cpuLabel.setBounds (transport.removeFromRight (juce::jmax (0, cpuW)).withHeight (rowH));

    if (spaceNeed > transport.getWidth() && transport.getWidth() > 0)
    {
        const int fit = juce::jmax (40, (transport.getWidth() - spaceGap * 2) / 3);
        spaceW[0] = juce::jmin (spaceW[0], juce::jmax (fit, 72));
        spaceW[1] = juce::jmin (spaceW[1], juce::jmax (fit, 68));
        spaceW[2] = juce::jmin (spaceW[2], juce::jmax (fit, 40));
    }

    for (int i = 0; i < 3; ++i)
    {
        place (workspaceButtons[(size_t) i], spaceW[i], i == 2 ? 0 : spaceGap);
        workspaceButtons[(size_t) i].toFront (false);
    }

    auto status = bounds.removeFromBottom (28).reduced (10, 2);
    saveLabel.setBounds (status.removeFromRight (140));
    rasterLabel.setBounds (status.removeFromLeft (110));
    clipLabel.setBounds (status.removeFromLeft (juce::jmin (280, status.getWidth() / 2)));
    songLabel.setBounds (status.removeFromLeft (110));
    statusLabel.setBounds (status);

    auto tools = bounds.removeFromBottom (30).reduced (8, 2);
    const int toolGap = 6;
    const int totalFixed = 70 + 132 + 66 + 54 + 66 + 66 + toolGap * 5;
    const float scale = tools.getWidth() < totalFixed ? (float) juce::jmax (120, tools.getWidth()) / (float) totalFixed : 1.0f;
    const auto takeBtn = [&] (juce::Component& btn, int w)
    {
        btn.setBounds (tools.removeFromLeft (juce::jmax (36, juce::roundToInt ((float) w * scale))));
        tools.removeFromLeft (toolGap);
    };
    takeBtn (addTrackButton, 70);
    takeBtn (typingButton, 132);
    takeBtn (pocketButton, 66);
    takeBtn (lyricsButton, 54);
    takeBtn (mixerChannelsButton, 66);
    mixerWidthButton.setBounds (tools.removeFromLeft (juce::jmax (36, juce::roundToInt (66.0f * scale))));
    tools.removeFromLeft (12);
    volumeLabel.setBounds (tools.removeFromLeft (56));
    volume.setBounds (tools.removeFromLeft (juce::jmin (220, tools.getWidth())));
    meterArea = mixer.isVisible() ? juce::Rectangle<int>() : tools.withSizeKeepingCentre (juce::jmax (0, tools.getWidth()), 16);

    browserDivider.setVisible (false);
    inspectorDivider.setVisible (false);
    dockDivider.setVisible (false);
    dockHost.setBounds (bounds);
    arrangePane.resized();
    editorPane.resized();
    mixerPane.resized();
    rack.clampToHost();
}

//==============================================================================
void MainComponent::addInstrumentItems (juce::PopupMenu& menu, juce::int64 trackID)
{
    const auto& rackList = session.getSong().instrumentRack;
    if (! rackList.empty())
    {
        menu.addSectionHeader ("Aus Instrument Rack zuweisen");
        for (const auto& inst : rackList)
        {
            menu.addItem (inst.name + " [" + inst.getTypeName() + "]", [this, trackID, instId = inst.id]
            {
                if (trackID != 0)
                {
                    session.finishGesture();
                    session.edit ([trackID, instId] (Song& s) { s.assignInstrumentToTrack (trackID, instId); });
                    playOn (trackID);
                }
                else
                {
                    createTrackForInstance (instId);
                }
            });
        }
        menu.addSeparator();
    }

    menu.addSectionHeader ("Interne Instrumente");
    menu.addItem ("AS1 Sampler", [this, trackID]
    {
        Instrument s;
        s.type = Instrument::Type::sampler;
        addInstrumentTrack ("AS1 Sampler", std::move (s), trackID);
    });
    menu.addItem ("AS1 Synthesizer", [this, trackID]
    {
        Instrument s;
        s.type = Instrument::Type::synth;
        addInstrumentTrack ("AS1 Synthesizer", std::move (s), trackID);
    });
    menu.addItem ("AS1 Drum Machine", [this, trackID]
    {
        addInstrumentTrack ("AS1 Drum Machine", Instrument::makeDrums (0), trackID);
    });

    juce::PopupMenu studioMenu;
    for (int i = 0; i < (int) RecordedInstrument::getAll().size(); ++i)
    {
        const auto name = juce::String (RecordedInstrument::getAll()[(size_t) i].name);
        studioMenu.addItem (name, [this, trackID, i, name]
        {
            addInstrumentTrack ("AS1 Sampler", RecordedInstrument::make (i), trackID);
        });
    }
    menu.addSubMenu ("Studio-Instrumente", studioMenu);

    menu.addSeparator();
    rack.addToMenu (menu, true, [this, trackID] (const auto& entry)
    {
        if (trackID != 0)
            rack.replaceInstrument (trackID, entry);
        else
            rack.addInstrumentTrack (entry, [this] (juce::int64 made) { arrange.select (made, 0); });
    });
}

void MainComponent::showInstrumentMenu (juce::Component& target)
{
    juce::int64 targetTrack = openEmpty;

    if (targetTrack == 0)
    {
        const auto sel = arrange.getSelectedTrack();
        if (const auto* t = session.getSong().findTrack (sel); t != nullptr && (t->isEmptyInstrument() || t->isInstrument()))
            targetTrack = sel;
    }

    showTrackInstrumentMenu (targetTrack, target);
}

void MainComponent::showTrackInstrumentMenu (juce::int64 trackID, juce::Component& target)
{
    if (session.isRecording())
        return;

    const auto& song = session.getSong();
    const auto* track = song.findTrack (trackID);
    const bool hasLoaded = track != nullptr && track->isInstrument() && ! track->isEmptyInstrument();

    const auto assignExisting = [this, trackID] (juce::int64 instId)
    {
        if (trackID != 0)
        {
            session.finishGesture();
            session.edit ([trackID, instId] (Song& s) { s.assignInstrumentToTrack (trackID, instId); });
            playOn (trackID);
        }
        else
        {
            createTrackForInstance (instId);
        }
    };

    const auto loadFromLibrary = [this, trackID] (const juce::String& name, Instrument inst, const juce::String& preset, const juce::String& studioId = {})
    {
        const int root = inst.type == Instrument::Type::sampler ? inst.sampler.root : 60;
        const bool isDrums = inst.type == Instrument::Type::drums;

        if (trackID != 0)
        {
            session.finishGesture();
            session.edit ([&] (Song& s)
            {
                if (auto* t = s.findTrack (trackID); t != nullptr && s.canTakeInstrument (trackID))
                {
                    s.giveInstrument (trackID, inst, name);
                    const auto instId = s.replaceTrackInstrumentInRack (trackID, name, inst, preset);
                    if (auto* r = s.findInstrumentInstance (instId); r != nullptr && studioId.isNotEmpty())
                        r->instrumentId = studioId;
                }
                else
                {
                    const auto instId = s.replaceTrackInstrumentInRack (trackID, name, inst, preset);
                    if (auto* r = s.findInstrumentInstance (instId); r != nullptr && studioId.isNotEmpty())
                        r->instrumentId = studioId;
                }
            });
            playOn (trackID);
            if (! engine.isPlaying() && ! isDrums && arrange.getSelectedTrack() == trackID)
            {
                engine.handleMidi (juce::MidiMessage::noteOn (1, root, 0.8f));
                juce::Timer::callAfterDelay (350, [safe = juce::Component::SafePointer<MainComponent> (this), root]
                {
                    if (safe != nullptr)
                        safe->engine.handleMidi (juce::MidiMessage::noteOff (1, root));
                });
            }
        }
        else
        {
            addInstrumentTrack (name, std::move (inst));
            if (studioId.isNotEmpty())
                session.edit ([&] (Song& s)
                {
                    if (! s.instrumentRack.empty())
                        s.instrumentRack.back().instrumentId = studioId;
                });
        }
    };

    const auto fillLibraryMenu = [this, trackID, loadFromLibrary] (juce::PopupMenu& menu)
    {
        menu.addItem ("AS1 Sampler", [loadFromLibrary]
        {
            Instrument s;
            s.type = Instrument::Type::sampler;
            loadFromLibrary ("AS1 Sampler", std::move (s), "Init", "studio:as1-sampler");
        });
        menu.addItem ("AS1 Synthesizer", [loadFromLibrary]
        {
            Instrument s;
            s.type = Instrument::Type::synth;
            loadFromLibrary ("AS1 Synthesizer", std::move (s), "Init", "studio:as1-synth");
        });
        menu.addItem ("AS1 Drum Machine", [loadFromLibrary]
        {
            loadFromLibrary ("AS1 Drum Machine", Instrument::makeDrums (0), "Kit Punch", "studio:kit-punch");
        });

        juce::PopupMenu studioMenu;
        auto& studio = StudioLibrary::get();
        for (const auto& cat : StudioLibrary::getCategories())
        {
            if (cat == "Sampler" || cat == "Drum Instruments")
                continue;

            juce::PopupMenu catMenu;
            for (const auto& entry : studio.getAll())
            {
                if (entry.category != cat || entry.backing == StudioLibrary::Backing::plugin || ! entry.isInstalled (studio))
                    continue;

                const auto defaultPreset = entry.presets.empty() ? entry.name : entry.presets.front().name;
                catMenu.addItem (entry.name, [loadFromLibrary, entry, defaultPreset]
                {
                    loadFromLibrary (entry.name, entry.makeDefaultInstrument(), defaultPreset, entry.id);
                });
            }
            if (catMenu.getNumItems() > 0)
                studioMenu.addSubMenu (cat, catMenu);
        }
        menu.addSubMenu ("Studio-Instrumente", studioMenu);

        menu.addSeparator();
        rack.addToMenu (menu, true, [this, trackID] (const PluginLibrary::Entry& entry)
        {
            usePluginInstrument (entry, trackID);
        });
    };

    juce::PopupMenu menu;

    if (! hasLoaded)
    {
        if (! song.instrumentRack.empty())
        {
            menu.addSectionHeader ("Aus Instrument Rack zuweisen");
            for (const auto& inst : song.instrumentRack)
            {
                menu.addItem (inst.name + " [" + inst.getTypeName() + "]",
                              [assignExisting, id = inst.id] { assignExisting (id); });
            }
            menu.addSeparator();
        }

        menu.addSectionHeader (utf8 ("Instrument laden (Bibliothek → Rack)"));
        fillLibraryMenu (menu);
    }
    else
    {
        const auto applyPreset = [this, trackID] (const Instrument& presetInst, const juce::String& label)
        {
            session.finishGesture();
            session.edit ([&] (Song& s)
            {
                auto* t = s.findTrack (trackID);
                if (t == nullptr)
                    return;

                if (t->instrumentInstanceId == 0)
                    s.syncInstrumentRack();

                if (t->instrumentInstanceId != 0)
                    s.applyPresetToInstance (t->instrumentInstanceId, presetInst, label);
                else
                    s.replaceTrackInstrumentInRack (trackID, t->name, presetInst, label);
            });
            playOn (trackID);
        };

        menu.addSectionHeader ("Preset wechseln (MIDI bleibt erhalten)");

        if (const auto* rackInst = song.findInstrumentInstance (track->instrumentInstanceId);
            rackInst != nullptr && rackInst->instrumentId.isNotEmpty())
        {
            if (const auto* entry = StudioLibrary::get().find (rackInst->instrumentId); entry != nullptr && ! entry->presets.empty())
            {
                juce::PopupMenu instPresets;
                for (const auto& preset : entry->presets)
                    instPresets.addItem (preset.name, true, rackInst->presetName == preset.name,
                                         [applyPreset, preset] { applyPreset (preset.instrument, preset.name); });
                menu.addSubMenu (entry->name + " Presets", instPresets);
            }
        }

        if (track->playsPlugin())
        {
            const auto insertID = track->inserts.empty() ? 0 : track->inserts.front().id;
            menu.addItem (utf8 ("Plugin-Fenster öffnen"), insertID != 0, false, [this, insertID] { rack.open (insertID); });
        }
        else if (track->instrument.type == Instrument::Type::synth)
        {
            juce::PopupMenu presetsMenu;
            for (const auto& [rawName, patch] : SynthPatch::getPresets())
            {
                const auto label = utf8 (rawName);
                Instrument presetInst;
                presetInst.type = Instrument::Type::synth;
                presetInst.synth = patch;
                presetsMenu.addItem (label, true, track->instrument.synth == patch, [applyPreset, presetInst, label] { applyPreset (presetInst, label); });
            }
            menu.addSubMenu ("Synth Presets", presetsMenu);
        }
        else if (track->instrument.type == Instrument::Type::sampler)
        {
            juce::PopupMenu studioPresets;
            for (int i = 0; i < (int) RecordedInstrument::getAll().size(); ++i)
            {
                const auto label = juce::String (RecordedInstrument::getAll()[(size_t) i].name);
                const auto presetInst = RecordedInstrument::make (i);
                studioPresets.addItem (label, true, track->instrument.sampler.builtIn == Instrument::firstRecorded + i,
                                       [applyPreset, presetInst, label] { applyPreset (presetInst, label); });
            }
            menu.addSubMenu ("Instrument Presets", studioPresets);
            menu.addItem ("Sample laden...", [this, trackID]
            {
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                chooser = std::make_unique<juce::FileChooser> ("Sample laden", getFolder ("sampleFolder"), formats.getWildcardForAllFormats());
                launchChooser (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, trackID] (const juce::FileChooser& c)
                {
                    if (c.getResult() == juce::File())
                        return;

                    settings.setValue ("sampleFolder", c.getResult().getParentDirectory().getFullPathName());
                    instrumentPanel.setTrack (trackID);
                    instrumentPanel.loadSample (c.getResult());
                });
            });
        }
        else if (track->instrument.type == Instrument::Type::drums)
        {
            for (int kit = 0; kit < Instrument::numKits; ++kit)
            {
                const auto label = juce::String ("Kit ") + Instrument::getKitName (kit);
                const auto presetInst = Instrument::makeDrums (kit);
                menu.addItem (label, true, track->instrument.getKit() == kit, [applyPreset, presetInst, label] { applyPreset (presetInst, label); });
            }
        }

        // Compatible User Presets (.m4nusound)
        if (! track->playsPlugin())
        {
            const auto trackType = InstrumentInstance::typeFromInstrument (track->instrument);
            juce::PopupMenu userMenu;
            for (const auto& sound : browser.getSoundLibrary().getSounds())
                if (sound.file != juce::File() && InstrumentInstance::typeFromInstrument (sound.instrument) == trackType)
                    userMenu.addItem (sound.name, [applyPreset, sound] { applyPreset (sound.instrument, sound.name); });

            if (userMenu.getNumItems() > 0)
                menu.addSubMenu ("User Presets", userMenu);
        }

        if (! song.instrumentRack.empty())
        {
            juce::PopupMenu rackMenu;
            for (const auto& inst : song.instrumentRack)
                rackMenu.addItem (inst.name + " [" + inst.getTypeName() + "]", true,
                                  track->instrumentInstanceId == inst.id,
                                  [assignExisting, id = inst.id] { assignExisting (id); });
            menu.addSeparator();
            menu.addSubMenu ("Instrument Rack zuweisen", rackMenu);
        }

        juce::PopupMenu switchMenu;
        fillLibraryMenu (switchMenu);
        menu.addSubMenu ("Anderes Instrument laden", switchMenu);
    }

    menu.addSeparator();
    menu.addItem (utf8 ("Instrument Rack öffnen"), [this, trackID] { openRackForTrack (trackID); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target).withDeletionCheck (*this));
}

void MainComponent::replaceInstrument (juce::int64 trackID, const juce::String& name, Instrument instrument)
{
    if (session.isRecording())
        return;

    const int root = instrument.type == Instrument::Type::sampler ? instrument.sampler.root : 60;
    const bool isDrums = instrument.type == Instrument::Type::drums;
    session.finishGesture();
    session.edit ([&] (Song& song)
    {
        song.replaceTrackInstrumentInRack (trackID, name, std::move (instrument), name);
    });

    // One note to hear what it is
    if (! engine.isPlaying() && ! isDrums && arrange.getSelectedTrack() == trackID)
    {
        engine.handleMidi (juce::MidiMessage::noteOn (1, root, 0.8f));
        juce::Timer::callAfterDelay (350, [safe = juce::Component::SafePointer (this), root]
        {
            if (safe != nullptr)
                safe->engine.handleMidi (juce::MidiMessage::noteOff (1, root));
        });
    }
}

void MainComponent::loadIntoRoll (juce::int64 trackID, const juce::File& file)
{
    if (SampleIndex::isMidi (file))
    {
        MidiFiles::Content content;
        LoopInfo info;

        if (readMidi (file, content, info))
            loadIntoRoll (trackID, content, info);

        return;
    }

    const auto* track = session.getSong().findTrack (trackID);

    // In the piano roll a sample is there to be played.
    if (session.getSong().canTakeInstrument (trackID) || (track != nullptr && track->isEmptyInstrument()))
    {
        Pad sound;
        sound.file = file;

        if (! session.isRecording() && instrumentPanel.canLoad (file))
            addInstrumentTrack (file.getFileNameWithoutExtension(), Instrument::makeSampler (sound), trackID);

        return;
    }

    if (track == nullptr || ! track->isInstrument() || track->instrument.type == Instrument::Type::drums)
    {
        useFile (file, trackID, engine.getPositionSeconds());
        return;
    }

    if (session.isRecording() || ! instrumentPanel.canLoad (file))
        return;

    Pad sound;
    sound.file = file;
    replaceInstrument (trackID, file.getFileNameWithoutExtension(), Instrument::makeSampler (sound));
}

juce::int64 MainComponent::getRollTrack() const
{
    return patternEditor.getTrackID() != 0 ? patternEditor.getTrackID() : openEmpty;
}

void MainComponent::loadIntoRoll (juce::int64 trackID, const MidiFiles::Content& content, const LoopInfo& info)
{
    if (session.isRecording())
        return;

    // Into the open pattern. Without one, a new pattern at the playhead.
    bool filled = false;
    const auto clipID = patternEditor.getClipID();
    session.finishGesture();

    if (clipID != 0)
        session.edit ([&] (Song& song) { filled = MidiFiles::fillPattern (song, content, clipID); });

    if (! filled)
        insertMidi (content, info, trackID, engine.getPositionSeconds());
}

void MainComponent::loadIntoRoll (juce::int64 trackID, const NamedSound& sound)
{
    const auto* track = session.getSong().findTrack (trackID);

    // A kit does not play melodies, and the other way round. An empty instrument takes either.
    if (track != nullptr && track->isInstrument()
         && (track->isEmptyInstrument() || (track->instrument.type != Instrument::Type::drums && sound.instrument.type != Instrument::Type::drums)))
        replaceInstrument (trackID, sound.instrument.type == Instrument::Type::drums ? juce::String ("Drumpad") : sound.name, sound.instrument);
    else
        useSound (sound, trackID);
}

void MainComponent::showSoundMenu (juce::int64 trackID, juce::Component& target)
{
    const auto* track = session.getSong().findTrack (trackID);

    if (track == nullptr && ! session.isRecording())
        showInstrumentMenu (target);

    if (track == nullptr || ! track->isInstrument() || session.isRecording())
        return;

    juce::PopupMenu menu;
    const auto& now = track->instrument;

    if (now.type == Instrument::Type::drums)
    {
        for (int kit = 0; kit < Instrument::numKits; ++kit)
            menu.addItem (juce::String ("Kit ") + Instrument::getKitName (kit), true, now.getKit() == kit, [this, trackID, kit] { replaceInstrument (trackID, "Drumpad", Instrument::makeDrums (kit)); });

        // A pad plays one pitch. For a melody its sound gets a track of its own.
        juce::PopupMenu single;
        const auto order = now.getPadOrder();

        for (int slot = 0; slot < Instrument::numPads && now.pads.size() == (size_t) Instrument::numPads; ++slot)
        {
            const auto& pad = now.pads[(size_t) order[(size_t) slot]];

            if (slot > 0 && slot % 4 == 0)
                single.addSeparator();

            if (pad.builtIn >= 0 || pad.file != juce::File())
                single.addItem (pad.name, [this, pad] { addInstrumentTrack (pad.name, Instrument::makeSampler (pad)); });
        }

        menu.addSeparator();
        menu.addSubMenu ("Sound als eigene Spur in die Piano Roll", single);
        juce::PopupMenu others;
        addInstrumentItems (others);
        menu.addSubMenu ("Neue Instrumentenspur", others);
    }
    else
    {
        juce::PopupMenu plugins;
        auto sounds = browser.getSoundLibrary().getSounds();
        std::erase_if (sounds, [] (const auto& sound) { return sound.instrument.type == Instrument::Type::drums; }); // a kit does not play melodies
        const auto isNow = [&now] (const NamedSound& sound)
        {
            const auto& other = sound.instrument;
            return other.type == now.type && (now.type == Instrument::Type::synth ? other.synth == now.synth
                                            : now.sampler.builtIn >= 0            ? other.sampler.builtIn == now.sampler.builtIn
                                                                                  : other.sampler == now.sampler);
        };

        rack.addToMenu (menu, true, [this, trackID] (const auto& entry) { rack.replaceInstrument (trackID, entry); });
        menu.addSeparator();
        addSoundsTo (menu, sounds, isNow, [this, trackID] (const NamedSound& sound) { replaceInstrument (trackID, sound.name, sound.instrument); });
        menu.addSeparator();
        menu.addItem ("Sample laden...", [this, trackID]
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            chooser = std::make_unique<juce::FileChooser> ("Sample laden", getFolder ("sampleFolder"), formats.getWildcardForAllFormats());
            launchChooser (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, trackID] (const juce::FileChooser& c)
            {
                if (c.getResult() == juce::File())
                    return;

                settings.setValue ("sampleFolder", c.getResult().getParentDirectory().getFullPathName());
                loadIntoRoll (trackID, c.getResult());
            });
        });
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target).withDeletionCheck (*this));
}

void MainComponent::addAudioTrack()
{
    juce::int64 made = 0;
    session.edit ([&] (Song& song)
    {
        for (auto& track : song.tracks)
            track.armed = false;

        auto& track = song.addTrack ("Spur " + juce::String ((int) song.tracks.size() + 1));
        track.armed = true; // ready to record right away
        made = track.id;
    });
    arrange.select (made, 0);
}

void MainComponent::showTrackMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader (utf8 ("Neue Spur erstellen"));
    menu.addItem ("Audio-Spur",      [this] { addAudioTrack(); });
    menu.addItem ("Instrument-Spur", [this] { addEmptyInstrumentTrack(); });
    menu.addItem ("MIDI-Spur",       [this] { addMidiTrack(); });
    menu.addItem ("Drum-Spur",       [this] { addDrumTrack(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addTrackButton).withDeletionCheck (*this));
}

void MainComponent::addMidiTrack()
{
    if (session.isRecording())
        return;

    juce::int64 made = 0;
    session.finishGesture();
    session.edit ([&] (Song& song)
    {
        for (auto& track : song.tracks)
            track.armed = false;

        auto& track = song.addTrack ("MIDI " + juce::String ((int) song.tracks.size() + 1));
        track.kind = Track::Kind::midi;
        track.instrument.type = Instrument::Type::empty;
        track.armed = true;
        track.volume = -6.0f;
        made = track.id;
    });
    openNotes (made);
}

void MainComponent::addDrumTrack()
{
    if (session.isRecording())
        return;

    juce::int64 made = 0;
    session.finishGesture();
    session.edit ([&] (Song& song)
    {
        for (auto& track : song.tracks)
            track.armed = false;

        auto drums = Instrument::makeDrums (0);
        auto& inst = song.addInstrumentInstance ("Drum Machine", drums, "Kit Punch");
        auto& track = song.addTrack ("Drums");
        track.kind = Track::Kind::drum;
        track.instrument = std::move (drums);
        track.instrumentInstanceId = inst.id;
        track.armed = true;
        track.volume = -6.0f;
        made = track.id;
    });
    openNotes (made);
}

void MainComponent::openRackForTrack (juce::int64 trackID)
{
    setPanelOpen (DockId::Rack, true);
    dockHost.raisePanel (DockId::Rack);

    if (const auto* track = session.getSong().findTrack (trackID); track != nullptr && track->instrumentInstanceId != 0)
        instrumentRackPanel.selectInstance (track->instrumentInstanceId);
}

void MainComponent::showAddRackInstrumentMenu (juce::Component& target)
{
    if (session.isRecording())
        return;

    const auto addInternal = [this] (const juce::String& name, Instrument inst, const juce::String& preset)
    {
        juce::int64 madeId = 0;
        const auto selected = arrange.getSelectedTrack();
        session.finishGesture();
        session.edit ([&] (Song& song)
        {
            madeId = song.addInstrumentInstance (name, std::move (inst), preset).id;
            if (const auto* t = song.findTrack (selected); t != nullptr && (t->isEmptyInstrument() || t->isMidiTrack()))
                song.assignInstrumentToTrack (selected, madeId);
        });
        instrumentRackPanel.selectInstance (madeId);
    };

    juce::PopupMenu menu;
    menu.addSectionHeader ("Interne Klangerzeuger");
    menu.addItem ("AS1 Sampler", [addInternal]
    {
        Instrument s;
        s.type = Instrument::Type::sampler;
        addInternal ("AS1 Sampler", std::move (s), "Init");
    });
    menu.addItem ("AS1 Synthesizer", [addInternal]
    {
        Instrument s;
        s.type = Instrument::Type::synth;
        addInternal ("AS1 Synthesizer", std::move (s), "Init");
    });
    menu.addItem ("AS1 Drum Machine", [addInternal]
    {
        addInternal ("AS1 Drum Machine", Instrument::makeDrums (0), "Kit Punch");
    });

    juce::PopupMenu realInst;
    for (int i = 0; i < (int) RecordedInstrument::getAll().size(); ++i)
    {
        const auto name = juce::String (RecordedInstrument::getAll()[(size_t) i].name);
        realInst.addItem (name, [addInternal, i, name]
        {
            addInternal (name, RecordedInstrument::make (i), name);
        });
    }
    menu.addSubMenu ("Studio-Instrumente", realInst);

    menu.addSeparator();
    rack.addToMenu (menu, true, [this] (const PluginLibrary::Entry& entry)
    {
        usePluginInstrument (entry, 0);
    });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target).withDeletionCheck (*this));
}

void MainComponent::openRackEditor (juce::int64 instanceId)
{
    const auto& song = session.getSong();
    const auto* inst = song.findInstrumentInstance (instanceId);
    if (inst == nullptr)
        return;

    auto tracks = song.getTracksForInstance (instanceId);

    if (tracks.empty())
    {
        createTrackForInstance (instanceId);
        tracks = session.getSong().getTracksForInstance (instanceId);
    }

    if (tracks.empty())
        return;

    const auto trackID = tracks.front();
    const auto* track = session.getSong().findTrack (trackID);
    if (track == nullptr)
        return;

    if (track->playsPlugin() && ! track->inserts.empty())
    {
        rack.open (track->inserts.front().id);
        return;
    }

    arrange.select (trackID, 0);
    openInstruments.insert (trackID);
    setPanelOpen (DockId::Editor, true);
    updateDock();
}

void MainComponent::createTrackForInstance (juce::int64 instanceId)
{
    if (session.isRecording())
        return;

    const auto* inst = session.getSong().findInstrumentInstance (instanceId);
    if (inst == nullptr)
        return;

    juce::int64 madeTrack = 0;
    session.finishGesture();
    session.edit ([&] (Song& song)
    {
        for (auto& t : song.tracks)
            t.armed = false;

        const auto* current = song.findInstrumentInstance (instanceId);
        if (current == nullptr)
            return;

        auto& track = song.addTrack (current->name);
        track.kind = current->isDrumInstrument() ? Track::Kind::drum : Track::Kind::instrument;
        track.instrument.type = Instrument::Type::empty;
        track.armed = true;
        track.volume = -6.0f;
        madeTrack = track.id;
        song.assignInstrumentToTrack (madeTrack, instanceId);
    });

    if (madeTrack != 0)
        openNotes (madeTrack);
}

void MainComponent::usePreset (const NamedSound& preset, juce::int64 trackID)
{
    if (session.isRecording())
        return;

    const auto& currentSong = session.getSong();
    const auto* track = currentSong.findTrack (trackID);

    juce::int64 targetInstId = 0;
    if (track != nullptr && track->instrumentInstanceId != 0)
        targetInstId = track->instrumentInstanceId;
    else if (track != nullptr && track->isInstrument() && ! track->isEmptyInstrument() && ! track->playsPlugin())
    {
        session.edit ([] (Song& song) { song.syncInstrumentRack(); });
        if (const auto* refreshed = session.getSong().findTrack (trackID))
            targetInstId = refreshed->instrumentInstanceId;
    }
    else if (instrumentRackPanel.getSelectedInstance() != 0)
    {
        targetInstId = instrumentRackPanel.getSelectedInstance();
    }

    if (const auto* target = session.getSong().findInstrumentInstance (targetInstId))
    {
        if (! target->isPresetCompatible (preset.instrument))
        {
            tell (utf8 ("Preset \"") + preset.name + utf8 ("\" passt zu ")
                  + InstrumentInstance::getParentInstrumentName (preset.instrument)
                  + utf8 (" (nicht zu ") + target->name + ").");
            return;
        }

        session.finishGesture();
        session.edit ([&] (Song& song) { song.applyPresetToInstance (targetInstId, preset.instrument, preset.name); });
        if (trackID != 0 && track != nullptr && track->instrumentInstanceId == targetInstId)
            arrange.select (trackID, 0);
        return;
    }

    // Empty Instrument or MIDI track: load the matching parent instrument with this preset into the Rack.
    if (track != nullptr && (track->isEmptyInstrument() || track->isMidiTrack()))
    {
        const auto parentName = juce::String (InstrumentInstance::getParentInstrumentName (preset.instrument));
        session.finishGesture();
        session.edit ([&] (Song& song)
        {
            song.replaceTrackInstrumentInRack (trackID, parentName, preset.instrument, preset.name);
        });
        arrange.select (trackID, 0);
        return;
    }

    tell (utf8 ("Bitte zuerst ") + InstrumentInstance::getParentInstrumentName (preset.instrument)
          + utf8 (" im Instrument Rack laden oder auswählen, um das Preset \"") + preset.name + "\" zu laden.");
}

void MainComponent::usePluginInstrument (const PluginLibrary::Entry& entry, juce::int64 trackID)
{
    if (session.isRecording())
        return;

    const auto* track = session.getSong().findTrack (trackID);
    if (track != nullptr && track->isInstrument())
        rack.replaceInstrument (trackID, entry);
    else
        rack.addInstrumentTrack (entry, [this] (juce::int64 made) { arrange.select (made, 0); });
}

void MainComponent::addEmptyInstrumentTrack (juce::int64 emptyTrack)
{
    Instrument empty;
    empty.type = Instrument::Type::empty;
    juce::String name = "Spur " + juce::String ((int) session.getSong().tracks.size() + 1);

    if (const auto* track = session.getSong().findTrack (emptyTrack))
        name = track->name;

    addInstrumentTrack (name, empty, emptyTrack);
}

void MainComponent::addInstrumentTrack (const juce::String& name, Instrument instrument, juce::int64 emptyTrack)
{
    if (session.isRecording())
        return;

    juce::int64 made = 0;
    session.finishGesture();
    session.edit ([&] (Song& song)
    {
        if (auto* waiting = song.findTrack (emptyTrack); waiting != nullptr && waiting->isEmptyInstrument())
        {
            for (auto& other : song.tracks)
                other.armed = other.id == emptyTrack;

            song.replaceInstrument (emptyTrack, instrument, name);
            if (waiting->kind != Track::Kind::midi)
                waiting->kind = instrument.type == Instrument::Type::drums ? Track::Kind::drum : Track::Kind::instrument;
            waiting->armed = true;
            made = emptyTrack;
            song.syncInstrumentRack();
            return;
        }

        if (song.giveInstrument (emptyTrack, instrument, name))
        {
            if (auto* t = song.findTrack (emptyTrack))
                t->kind = instrument.type == Instrument::Type::drums ? Track::Kind::drum : Track::Kind::instrument;
            made = emptyTrack;
            song.syncInstrumentRack();
            return;
        }

        for (auto& track : song.tracks)
            track.armed = false;

        auto& track = song.addTrack (name);
        track.kind = instrument.type == Instrument::Type::drums ? Track::Kind::drum : Track::Kind::instrument;
        track.instrument = std::move (instrument);
        track.armed = true; // ready to play and record right away
        track.volume = -6.0f; // room for the other tracks, so the master does not clip
        made = track.id;
        song.syncInstrumentRack();
    });
    openNotes (made);
}

void MainComponent::useSound (const NamedSound& sound, juce::int64 trackID)
{
    if (session.isRecording())
        return;

    const auto* studioEntry = StudioLibrary::get().findByName (sound.name);
    const auto assignStudioId = [this, studioEntry] (juce::int64 id)
    {
        if (studioEntry == nullptr || id == 0)
            return;

        session.edit ([id, studioId = studioEntry->id] (Song& song)
        {
            if (const auto* t = song.findTrack (id); t != nullptr && t->instrumentInstanceId != 0)
                if (auto* inst = song.findInstrumentInstance (t->instrumentInstanceId))
                    inst->instrumentId = studioId;
        });
    };

    // On a track a drum has its plain name, the kit is only for telling them apart in the browser.
    const bool isDrum = sound.file == juce::File() && sound.instrument.type == Instrument::Type::sampler && studioEntry == nullptr;
    const auto name = studioEntry != nullptr                         ? sound.name
                    : sound.instrument.type == Instrument::Type::drums ? juce::String ("Drumpad")
                    : isDrum                                           ? sound.instrument.getSoundName()
                                                                       : sound.name;

    const auto isMelodic = [] (const Instrument& i) { return i.type == Instrument::Type::synth || i.type == Instrument::Type::sampler; };

    // The same kind of track gets the new sound and keeps its notes. Everything else gets a track of its own.
    if (const auto* track = session.getSong().findTrack (trackID); track != nullptr && track->isInstrument()
         && (track->isEmptyInstrument() || track->instrument.type == sound.instrument.type || (isMelodic (track->instrument) && isMelodic (sound.instrument))))
    {
        replaceInstrument (trackID, name, sound.instrument);
        assignStudioId (trackID);
        arrange.select (trackID, 0);
        return;
    }

    addInstrumentTrack (name, sound.instrument, trackID);
    assignStudioId (arrange.getSelectedTrack());
}

void MainComponent::useFile (const juce::File& file, juce::int64 trackID, double seconds)
{
    const auto* track = session.getSong().findTrack (trackID);

    if (track != nullptr && SampleIndex::isSample (file) && (track->instrument.type == Instrument::Type::drums || track->instrument.type == Instrument::Type::sampler))
    {
        instrumentPanel.setTrack (trackID);

        // It goes on the chosen pad, so that has to be in sight.
        if (track->instrument.type == Instrument::Type::drums)
        {
            openInstruments.insert (trackID);
            openNotes (trackID);
        }

        instrumentPanel.loadSample (file);
        return;
    }

    importFiles ({ file.getFullPathName() }, trackID, juce::jmax (0.0, seconds));
}

void MainComponent::showBusTrack (juce::int64 trackID)
{
    // It is of no use without the mixer.
    arrange.select (trackID, 0);

    if (! dockHost.isPanelWanted (DockId::Mixer))
        setPanelOpen (DockId::Mixer, true);
}

bool MainComponent::offerBackup()
{
    const auto file = backups.getLeftOver();
    const auto culprit = std::exchange (crashedPlugin, {});
    const auto name = juce::File (culprit).getFileNameWithoutExtension();

    if (file == juce::File())
    {
        // Nothing to bring back, but the next project may have the same plugin in it.
        if (culprit.isEmpty())
            return false;

        showProblem (utf8 ("AS1 PAC wurde durch einen Absturz des Plugins ") + name + utf8 (" beendet.\n\nDas Plugin wird vorerst nicht geladen. Ein Klick auf den Plugin-Eintrag in der Spur lädt es wieder."));
        return true;
    }

    ask (juce::MessageBoxOptions()
        .withIconType (juce::MessageBoxIconType::NoIcon)
        .withTitle ("Sicherung gefunden")
        .withMessage ((culprit.isEmpty() ? utf8 ("AS1 PAC wurde nicht ordnungsgemäß beendet.") : utf8 ("AS1 PAC wurde durch einen Absturz des Plugins ") + name + " beendet.") + utf8 (" Verfügbare Sicherung: ")
                          + file.getLastModificationTime().formatted ("%d.%m.%Y, %H:%M") + " Uhr.\n\n"
                          + (culprit.isEmpty() ? utf8 ("Bei erneuten Problemen \"Ohne VST3\" wählen. Plugins können anschließend einzeln geladen werden.")
                                               : utf8 ("\"Ohne Plugin\" stellt das Projekt ohne ") + name + utf8 (" her. Ein Klick auf den Plugin-Eintrag in der Spur lädt es wieder.")))
        .withButton ("Wiederherstellen", 1)
        .withButton (culprit.isEmpty() ? "Ohne VST3" : "Ohne Plugin", 2)
        .withButton ("Verwerfen", 3)
        .withAssociatedComponent (this),
        [safe = juce::Component::SafePointer<MainComponent> (this), file, culprit] (int result)
        {
            if (safe == nullptr)
                return;

            if (result == 3)
            {
                safe->backups.discardLeftOver();
                return;
            }

            if (result != 1 && result != 2)
                return; // asked again next time

            safe->engine.stop();
            safe->library.setExternalAllowed (result == 1 || culprit.isNotEmpty());

            if (result == 1)
                safe->library.allow();

            if (const auto opened = safe->session.openBackup (file); opened.failed())
            {
                safe->showProblem (opened.getErrorMessage());
                return;
            }

            const int numTakes = safe->session.addTakes (safe->backups.getLeftOverTakes());
            safe->backups.keepLeftOverUntilNextWrite();
            safe->arrange.zoomToFit();

            if (numTakes > 0)
                safe->tell (numTakes == 1 ? utf8 ("Unterbrochene Aufnahme wiederhergestellt.") : juce::String (numTakes) + " Aufnahmen wiederhergestellt.");
        });
    return true;
}

void MainComponent::toggleLoop()
{
    const auto range = arrange.getSelectedRange();
    const bool turnOn = ! session.getSong().loop;
    loopButton.setToggleState (turnOn, juce::dontSendNotification);
    session.edit ([&] (Song& song)
    {
        song.loop = turnOn;

        if (! song.loop)
            return;

        song.punch = false;

        if (! range.isEmpty())
        {
            song.punchIn = range.getStart();
            song.punchOut = range.getEnd();
        }
        else if (song.punchOut - song.punchIn < 0.05)
        {
            song.punchIn = song.toSeconds (song.getBar (song.toBeats (juce::jmax (0.0, engine.getPositionSeconds()))).start);
            song.punchOut = song.punchIn + song.getBarsLength (song.punchIn, 4);
        }
    });
}

void MainComponent::showFlow (bool shouldShow)
{
    flow.setVisible (shouldShow);

    if (shouldShow)
    {
        flow.setTrack (arrange.getSelectedTrack());
        arrange.showTempo (true);
    }

    resized();
}

void MainComponent::startWithVocals()
{
    engine.stop();
    session.newProject (Session::Start::vocals);
    closeInstruments();

    // Nothing that gives a tempo while recording
    for (auto* button : { &metronomeButton, &countInButton })
        if (button->getToggleState())
            button->triggerClick();

    showFlow (true);
    arrange.select (session.getSong().tracks.front().id, 0);
}

void MainComponent::showTempo()
{
    const auto& song = session.getSong();
    const double beat = song.toBeats (juce::jmax (0.0, engine.getPositionSeconds())), bpm = song.getTempoAt (beat);

    if (! juce::exactlyEqual (tempo.getValue(), bpm) && ! tempo.hasKeyboardFocus (true))
        tempo.setValue (bpm, juce::dontSendNotification);

    if (const int beats = song.getBar (beat).length; metre.getSelectedId() != beats && ! metre.isPopupActive())
        metre.setSelectedId (beats, juce::dontSendNotification);
}

void MainComponent::showSpectrum (bool shouldShow)
{
    showsSpectrum = shouldShow;

    updateDock();
}

void MainComponent::updateDock()
{
    // The last clip that was picked stays until there is another one.
    const auto& tracks = session.getSong().tracks;
    const auto isAudio = [&] (juce::int64 id) { return std::any_of (tracks.begin(), tracks.end(), [id] (const auto& t) { return std::any_of (t.clips.begin(), t.clips.end(), [id] (const auto& c) { return c.id == id; }); }); };
    const auto picked = isAudio (arrange.getSelectedClip()) ? arrange.getSelectedClip() : audioEditor.getClipID();
    const auto* track = session.getSong().findTrack (arrange.getSelectedTrack());
    const bool instrument = track != nullptr && track->isInstrument(), empty = track != nullptr && track->id == openEmpty && session.getSong().canTakeInstrument (openEmpty), show = dockHost.isPanelWanted (DockId::Editor), showInstrument = (instrument || empty) && show && openInstruments.count (track->id) > 0, showPicture = showsSpectrum && ! show && isAudio (picked);

    if (! empty)
        openEmpty = 0;

    mixer.setSelectedTrack (arrange.getSelectedTrack());
    flow.setTrack (arrange.getSelectedTrack());

    if (! session.isRecording())
        engine.setLiveTrack (instrument ? track->id : 0);

    if (showInstrument)
        instrumentPanel.setTrack (track->id);

    arrange.setOpenInstrument (showInstrument ? track->id : 0);

    if (show && (instrument || empty))
        patternEditor.setTarget (empty ? 0 : track->id, empty ? 0 : arrange.getCurrentPattern());

    if (showPicture)
        audioEditor.setTarget (picked);

    const bool mixerNow = dockHost.isPanelWanted (DockId::Mixer);
    const bool editorNow = show;
    const bool pictureNow = showPicture;
    const bool arrangeNow = dockHost.isPanelWanted (DockId::Arrange);

    // Track channels stay complete while the mixer is open.
    arrange.setPlainHeaders (false);
    volumeLabel.setVisible (! mixerNow);
    volume.setVisible (! mixerNow);

    mixer.setVisible (mixerNow);
    mixStage.setVisible (false);
    audioEditor.setVisible (pictureNow);
    instrumentPanel.setVisible (showInstrument);
    patternEditor.setVisible (editorNow);
    clipTools.setVisible (arrangeNow);
    arrange.setVisible (arrangeNow);
    arrangePane.resized();
    editorPane.resized();
    mixerPane.resized();

    resized();
    refreshInspector();
}

//==============================================================================
void MainComponent::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    if (! controls.take (message))
    {
        const auto liveTrackId = arrange.getSelectedTrack();
        if (const auto* track = session.getSong().findTrack (liveTrackId))
            if (track->midiChannel > 0 && message.getChannel() > 0 && message.getChannel() != track->midiChannel)
                return;

        engine.handleMidi (message);
    }
}

void MainComponent::openMidiInputs()
{
    devices.removeMidiInputDeviceCallback ({}, this);
    const auto available = juce::MidiInput::getAvailableDevices();

    // What was pulled out counts as open until it is closed, and would stay silent after it is plugged in again.
    for (int i = openedInputs.size(); --i >= 0;)
        if (std::none_of (available.begin(), available.end(), [&] (const auto& input) { return input.identifier == openedInputs[i]; }))
        {
            devices.setMidiInputDeviceEnabled (openedInputs[i], false);
            openedInputs.remove (i);
            engine.handleMidi (juce::MidiMessage::allNotesOff (1)); // nobody lets go of its keys any more
        }

    for (const auto& input : available)
    {
        devices.setMidiInputDeviceEnabled (input.identifier, true);

        if (devices.isMidiInputDeviceEnabled (input.identifier))
            openedInputs.addIfNotAlreadyThere (input.identifier);
    }

    devices.addMidiInputDeviceCallback ({}, this);
    tellDevices();
}

void MainComponent::tellDevices()
{
    if (controlWindow == nullptr)
        return;

    juce::StringArray open, failed;

    for (const auto& input : juce::MidiInput::getAvailableDevices())
        (openedInputs.contains (input.identifier) ? open : failed).add (input.name);

    static_cast<ControlPanel*> (controlWindow->getContentComponent())->setDevices (open, failed);
}

void MainComponent::setUpControllers()
{
    addChildComponent (controlOverlay);

    // Mixer and track headers tell theirs themselves.
    setControlTarget (volume, "master/volume");
    setControlTarget (playButton, "transport/play");

    for (const auto& [button, action] : std::initializer_list<std::pair<juce::Component*, Action>> {
             { &startButton, Action::toStart }, { &recordButton, Action::record }, { &loopButton, Action::loop }, { &punchButton, Action::punch },
             { &metronomeButton, Action::metronome }, { &countInButton, Action::countIn }, { &monitorButton, Action::monitor }, { &undoButton, Action::undo }, { &redoButton, Action::redo },
             { &snapButton, Action::snap }, { &dockButton, Action::editor }, { &mixerButton, Action::mixer }, { &browserButton, Action::browser }, { &addTrackButton, Action::addTrack },
             { &lyricsButton, Action::lyrics }, { &pocketButton, Action::pocket } })
        setControlTarget (*button, "action/" + juce::String (Shortcuts::get().getEntry (action).id));

    controls.onAction = [this] (const juce::String& id)
    {
        for (const auto& entry : Shortcuts::get().getEntries())
            if (id == entry.id && (entry.whileRecording || ! session.isRecording()))
            {
                perform (entry.action);
                return;
            }
    };
    controls.onTransport = [this] (ControlTransport wanted)
    {
        const bool runs = engine.isPlaying() || session.isRecording();

        if (wanted == ControlTransport::record)
            toggleRecord();
        else if (wanted == ControlTransport::toStart && ! session.isRecording())
            seekToStart();
        else if ((wanted == ControlTransport::play && ! runs) || (wanted == ControlTransport::stop && runs))
            togglePlay();
    };
    controls.onSelect = [this] (juce::int64 trackID) { arrange.select (trackID, 0); };
    controls.getInstrumentTrack = [this] { return arrange.getSelectedTrack(); };
    controls.onMessage = [this] (const juce::String& text) { tell (text); };
    controls.onLinksChanged = [this] { settings.setValue ("midiControls", writeControls (controls.getOwnLinks()).get()); };
    controls.onHeard = [this] (const ControlMove& move)
    {
        if (controlWindow != nullptr)
            static_cast<ControlPanel*> (controlWindow->getContentComponent())->hear (move);
    };
    controls.setPickup (settings.getBoolValue ("midiPickup"));
    controls.setLinks (readControls (settings.getXmlValue ("midiControls").get()));
}

void MainComponent::showControllers()
{
    if (controlWindow != nullptr && controlWindow->isVisible())
    {
        controlWindow->toFront (true);
        return;
    }

    auto panel = std::make_unique<ControlPanel> (controls);
    panel->setPickup (settings.getBoolValue ("midiPickup"));
    panel->onPickup = [this] (bool on)
    {
        settings.setValue ("midiPickup", on);
        controls.setPickup (on);
    };
    panel->onLearn = [this] (bool on)
    {
        controlOverlay.setVisible (on);
        controlOverlay.setBounds (getLocalBounds());
        controlOverlay.toFront (false);
    };
    panel->onKey = [this] (const juce::KeyPress& key) { return keyPressed (key); };
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = "MIDI-Controller";
    options.dialogBackgroundColour = Colours::background;
    options.content.setOwned (panel.release());
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = true;
    controlWindow.reset (options.create()); // the song has to go on playing under it, so it blocks nothing
    controlWindow->setAlwaysOnTop (true);
    controlWindow->setVisible (true);
    tellDevices();
}

bool MainComponent::canTypeNotes() const
{
    const auto* track = session.getSong().findTrack (arrange.getSelectedTrack());
    return typingButton.getToggleState() && track != nullptr && track->isInstrument();
}

void MainComponent::releaseTypedNotes()
{
    for (auto& pitch : typedNotes)
        if (pitch >= 0)
            engine.handleMidi (juce::MidiMessage::noteOff (1, std::exchange (pitch, -1)));
}

void MainComponent::updateTypedNotes()
{
    const auto* track = session.getSong().findTrack (arrange.getSelectedTrack());
    const bool drums = track != nullptr && track->instrument.type == Instrument::Type::drums;

    const auto order = drums ? track->instrument.getPadOrder() : std::array<int, Instrument::numPads>();

    // Another kind of track has other keys. What still sounds would never end.
    if (std::exchange (typingDrums, drums) != drums)
        releaseTypedNotes();

    for (int i = 0; i < (int) typedNotes.size(); ++i)
    {
        auto& pitch = typedNotes[(size_t) i];
        const bool down = juce::KeyPress::isKeyCurrentlyDown ((drums ? padKeys : noteKeys)[i]);

        if (down && pitch < 0 && canTypeNotes() && ! juce::ModifierKeys::currentModifiers.isCommandDown())
        {
            playOn (track->id);
            engine.handleMidi (juce::MidiMessage::noteOn (1, pitch = drums ? Instrument::firstPadNote + order[(size_t) i] : typingBase + i, 0.8f));

            if (drums || instrumentPanel.getTrackID() == track->id)
                instrumentPanel.selectPad (pitch); // the pad last hit is the one to work on
        }
        else if (! down && pitch >= 0)
            engine.handleMidi (juce::MidiMessage::noteOff (1, std::exchange (pitch, -1)));
    }
}

bool MainComponent::keyStateChanged (bool)
{
    flow.keysChanged();
    updateTypedNotes();
    return false;
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    if (flow.handleKey (key))
        return true;

    if (canTypeNotes() && ! key.getModifiers().isCommandDown() && ! key.getModifiers().isAltDown())
    {
        const auto letter = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

        const bool drums = session.getSong().findTrack (arrange.getSelectedTrack())->instrument.type == Instrument::Type::drums;

        if (letter != 0 && (drums ? padKeys : noteKeys).containsChar (letter))
            return true; // played in keyStateChanged()

        if (letter == ',' || letter == '.')
        {
            typingBase = juce::jlimit (12, 96, typingBase + (letter == ',' ? -12 : 12));
            return true;
        }
    }

    if (key == juce::KeyPress::escapeKey && arrange.getTool() != ArrangeView::Tool::select)
    {
        arrange.setTool (ArrangeView::Tool::select);
        return true;
    }

    const auto* shortcut = Shortcuts::get().find (key);

    if (session.isRecording())
        return shortcut != nullptr && shortcut->whileRecording && perform (shortcut->action);

    // The arrows move notes, as long as some are selected.
    return (patternEditor.isVisible() && patternEditor.handleKey (key)) || (shortcut != nullptr && perform (shortcut->action));
}

/** Returns false if the key may mean something to somebody else. */
bool MainComponent::perform (Action action)
{
    const auto click = [] (juce::Button& button) { if (button.isEnabled()) button.triggerClick(); };
    const auto editTrack = [this] (const std::function<void (Track&)>& change)
    {
        session.edit ([&] (Song& song)
        {
            if (auto* track = song.findTrack (arrange.getSelectedTrack()))
                change (*track);
        });
    };

    if (audioEditor.isActive() && audioEditor.perform (action))
        return true;

    switch (action)
    {
        case Action::play:              togglePlay(); break;
        case Action::record:            toggleRecord(); break;
        case Action::again:             punchAgain(); break;
        case Action::keepInput:         keepLastInput(); break;
        case Action::recordPanel:       showRecordPanel(); break;
        case Action::toStart:           seekToStart(); break;
        case Action::loop:              toggleLoop(); break;
        case Action::punch:             click (punchButton); break;
        case Action::metronome:         click (metronomeButton); break;
        case Action::countIn:           click (countInButton); break;
        case Action::monitor:           click (monitorButton); break;

        case Action::undo:              session.undo(); break;
        case Action::redo:              session.redo(); break;
        case Action::copy:
        case Action::cut:
            if (patternEditor.copyNotes (action == Action::cut))
                notesCopied = true;
            else if (action == Action::cut ? arrange.cutSelection() : arrange.copySelection())
                notesCopied = false;
            break;
        case Action::paste:
            if (! notesCopied || ! patternEditor.pasteNotes())
                arrange.paste();
            break;
        case Action::selectAll:         if (! patternEditor.selectAllNotes()) arrange.selectAllClips(); break;
        case Action::duplicate:         if (! patternEditor.duplicateNotes()) arrange.duplicateSelection(); break;
        case Action::remove:
            if (! patternEditor.deleteNotes())
                arrange.deleteSelection();
            break;
        case Action::closeGap:          break; // only in the audio editor
        case Action::marker:            if (audioEditor.isShowing()) audioEditor.perform (action); break;
        case Action::split:             arrange.splitAtPlayhead(); break;
        case Action::mute:              arrange.muteSelection(); break;
        case Action::glue:              arrange.glueSelection(); break;
        case Action::normalise:         arrange.normaliseSelection(); break;
        case Action::reverse:           arrange.reverseSelection(); break;
        case Action::earlier:           arrange.nudge (-1.0); break;
        case Action::later:             arrange.nudge (1.0); break;
        case Action::muchEarlier:       arrange.nudge (-10.0); break;
        case Action::muchLater:         arrange.nudge (10.0); break;
        case Action::sampleEarlier:     arrange.nudge (-1000.0 / engine.getSampleRate()); break;
        case Action::sampleLater:       arrange.nudge (1000.0 / engine.getSampleRate()); break;

        case Action::trackUp:           arrange.selectNeighbour (-1); break;
        case Action::trackDown:         arrange.selectNeighbour (1); break;
        case Action::moveTrackUp:       arrange.moveSelectedTrack (-1); break;
        case Action::moveTrackDown:     arrange.moveSelectedTrack (1); break;
        case Action::addTrack:          showTrackMenu(); break;
        case Action::trackMute:         editTrack ([] (Track& t) { t.mute = ! t.mute; }); break;
        case Action::trackSolo:         editTrack ([] (Track& t) { t.solo = ! t.solo; }); break;
        case Action::trackArm:          editTrack ([] (Track& t) { t.armed = ! t.isBus() && ! t.armed; }); break;
        case Action::duplicateTrack:
            if (const auto made = session.duplicateTrack (arrange.getSelectedTrack()); made != 0)
                arrange.select (made, 0);
            break;
        case Action::freezeTrack:
            if (const auto* track = session.getSong().findTrack (arrange.getSelectedTrack()); track != nullptr && track->isFrozen())
                session.thaw ({ track->id });
            else if (track != nullptr && ! track->isBus() && ! (track->clips.empty() && track->noteClips.empty()))
                freezeTracks ({ track->id });
            break;

        case Action::zoomIn:            arrange.zoomAtPlayhead (1.5); break;
        case Action::zoomOut:           arrange.zoomAtPlayhead (1.0 / 1.5); break;
        case Action::zoomToFit:         arrange.zoomToFit(); break;
        case Action::snap:              click (snapButton); break;
        case Action::toolSelect:        arrange.setTool (ArrangeView::Tool::select); break;
        case Action::toolDraw:          arrange.setTool (ArrangeView::Tool::draw); break;
        case Action::toolSplit:         arrange.setTool (ArrangeView::Tool::split); break;
        case Action::toolErase:         arrange.setTool (ArrangeView::Tool::erase); break;
        case Action::toolGlue:          arrange.setTool (ArrangeView::Tool::glue); break;
        case Action::toolMute:          arrange.setTool (ArrangeView::Tool::mute); break;
        case Action::toolSlip:          arrange.setTool (ArrangeView::Tool::slip); break;
        case Action::toolStretch:       arrange.setTool (ArrangeView::Tool::stretch); break;
        case Action::toolFade:          arrange.setTool (ArrangeView::Tool::fade); break;
        case Action::gainLines:         arrange.showGainLines (! arrange.showsGainLines()); break;
        case Action::timing:            arrange.showTiming (! arrange.showsTiming()); break;
        case Action::spectrum:          showSpectrum (! audioEditor.isVisible()); break;
        case Action::tempo:             arrange.showTempo (! arrange.showsTempo()); break;
        case Action::flow:              showFlow (! flow.isVisible()); break;
        case Action::lyrics:            showLyrics(); break;
        case Action::history:           showHistory(); break;
        case Action::pocket:            showPocket(); break;
        case Action::editor:
            setPanelOpen (DockId::Editor, ! dockHost.isPanelWanted (DockId::Editor));
            break;
        case Action::mixer:
            setPanelOpen (DockId::Mixer, ! dockHost.isPanelWanted (DockId::Mixer));
            break;
        case Action::browser:
            setPanelOpen (DockId::Browser, ! dockHost.isPanelWanted (DockId::Browser));
            break;
        case Action::instrument:
            if (const auto* track = session.getSong().findTrack (arrange.getSelectedTrack()); track != nullptr && track->isInstrument())
                openInstrument (track->id);

            break;
        case Action::typing:            click (typingButton); break;

        case Action::newProject:        whenSafeToLeave ([this] { startNewProject(); }); break;
        case Action::open:              chooseProject(); break;
        case Action::save:              save (false); break;
        case Action::saveAs:            save (true); break;
        case Action::keepVersion:       keepVersion(); break;
        case Action::import:            chooseImport (false); break;
        case Action::exportAudio:       showExport(); break;
        case Action::shortcuts:         showShortcuts(); break;
        case Action::controllers:       showControllers(); break;
    }

    return true;
}

void MainComponent::populatePreviewDemo()
{
    session.edit ([&] (Song& song)
    {
        song.tracks.clear();
        song.sections.clear();
        song.bpm = 92.0;
        song.beatsPerBar = 4;

        song.sections.push_back ({ song.nextID++, "Intro", 0.0, 8.0, 0 });
        song.sections.push_back ({ song.nextID++, "Part",  8.0, 24.0, 0 });
        song.sections.push_back ({ song.nextID++, "Hook",  24.0, 40.0, 0 });

        auto addInsert = [&] (Track& t, const juce::String& key, const juce::String& label)
        {
            Insert ins;
            ins.id = song.nextID++;
            ins.plugin = "m4nu:" + key;
            ins.name = label;
            t.inserts.push_back (std::move (ins));
        };

        auto& drums = song.addTrack ("Drums");
        drums.colour = 1;
        drums.volume = -1.5f;
        drums.instrument.type = Instrument::Type::drums;
        addInsert (drums, "fet", "Bummble-G");
        {
            NoteClip clip;
            clip.id = song.nextID++;
            clip.start = 0.0;
            clip.end = 32.0;
            clip.patternLength = 8.0;
            for (int bar = 0; bar < 2; ++bar)
            {
                const double base = bar * 4.0;
                for (double b : { 0.0, 1.5, 2.5 })
                    clip.notes.push_back ({ song.nextID++, base + b, 0.25, 36, 0.92f });
                for (double b : { 1.0, 3.0 })
                    clip.notes.push_back ({ song.nextID++, base + b, 0.25, 38, 0.88f });
                for (int s = 0; s < 8; ++s)
                    clip.notes.push_back ({ song.nextID++, base + s * 0.5, 0.15, 42, s % 2 == 0 ? 0.72f : 0.45f });
            }
            drums.noteClips.push_back (std::move (clip));
        }

        auto& bass = song.addTrack ("Bass");
        bass.colour = 2;
        bass.volume = -2.5f;
        bass.instrument.type = Instrument::Type::synth;
        addInsert (bass, "eq", "EQ");
        {
            NoteClip clip;
            clip.id = song.nextID++;
            clip.start = 8.0;
            clip.end = 32.0;
            clip.patternLength = 8.0;
            const int pitches[] { 33, 33, 36, 38, 40, 38, 36, 31 };
            for (int i = 0; i < 8; ++i)
                clip.notes.push_back ({ song.nextID++, (double) i, 0.85, pitches[i], 0.84f });
            bass.noteClips.push_back (std::move (clip));
        }

        auto& keys = song.addTrack ("Keys");
        keys.colour = 3;
        keys.volume = -4.0f;
        keys.instrument.type = Instrument::Type::synth;
        addInsert (keys, "hall", "Hall");
        {
            NoteClip clip;
            clip.id = song.nextID++;
            clip.start = 0.0;
            clip.end = 32.0;
            clip.patternLength = 8.0;
            for (int p : { 57, 60, 64, 67 })
                clip.notes.push_back ({ song.nextID++, 0.0, 3.75, p, 0.72f });
            for (int p : { 53, 57, 60, 64 })
                clip.notes.push_back ({ song.nextID++, 4.0, 3.75, p, 0.68f });
            keys.noteClips.push_back (std::move (clip));
        }

        auto& vocals = song.addTrack ("Vocals");
        vocals.colour = 4;
        vocals.volume = 0.0f;
        vocals.inputLeft = 0;
        vocals.inputRight = 0;
        addInsert (vocals, "irig", "Preamp");
        addInsert (vocals, "vok4lz", "V0K4LZ");

        auto& dbl = song.addTrack ("Double");
        dbl.colour = 5;
        dbl.volume = -6.0f;
        dbl.pan = -0.35f;
        dbl.inputLeft = 0;
        dbl.inputRight = 0;
        addInsert (dbl, "fet", "Bummble-G");

        auto& adlibs = song.addTrack ("Adlibs");
        adlibs.colour = 6;
        adlibs.volume = -5.5f;
        adlibs.pan = 0.35f;
        adlibs.inputLeft = 0;
        adlibs.inputRight = 0;
        addInsert (adlibs, "delay", "Delay");

        song.master.inserts.clear();
        addInsert (song.master, "master", "Master Channel");
    }, "preview");

    setWorkspace (2);
    if (! browserButton.getToggleState())
        browserButton.setToggleState (true, juce::sendNotificationSync);
    arrange.zoomToFit();
    resized();
    arrange.repaint();
    mixer.repaint();
    repaint();
}
