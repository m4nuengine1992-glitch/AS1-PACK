#include "MainComponent.h"
#include "engine/RecordedInstruments.h"
#include "../CrashNote.h"
#include "../Manual.h"
#include "../ProjectPackage.h"
#include "HistoryPanel.h"
#include "LyricsPanel.h"
#include "PocketPanel.h"
#include "RecordPanel.h"
#include "../engine/Loudness.h"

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
      windowManager (s),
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
             { juce::TextButton::buttonColourId, Colours::key },             { juce::TextButton::buttonOnColourId, Colours::clipSelected },
             { juce::TextButton::textColourOffId, Colours::text },           { juce::TextButton::textColourOnId, juce::Colours::white },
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
    setUp (recordButton, "Aufnahme", "", [this] { toggleRecord(); });
    setUp (pocketButton, "Groove", "", [this] { showPocket(); });
    setUp (lyricsButton, "Lyrics", "", [this] { showLyrics(); });
    arrange.onLyrics = [this] (int bar) { showLyrics (bar); };
    setUp (recordMenuButton, "", "Aufnahme-Menü: Vorzähler, Punch, Monitoring, Retake, Pre-Roll, Pegel, Latenz und Raum, Audiogerät", [this] { showRecordMenu(); });
    recordMenuButton.setTitle (utf8 ("Aufnahme-Menü"));
    recordButton.onMenu = [this] { showRecordMenu(); };
    setUp (undoButton, "Undo", "", [this] { session.undo(); });
    setUp (redoButton, "Redo", "", [this] { session.redo(); });
    undoButton.onMenu = redoButton.onMenu = [this] { showHistory(); };
    setUp (addTrackButton, "+ Spur", "Neue Spur: Audio, Instrument, Drumpad, Gruppe oder Effekt. Sounds und MIDI aus dem Browser (F8) auf die Spur ziehen", [this] { showTrackMenu(); });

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
    addAndMakeVisible (clipTools);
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

    // Workspace navigation: PRODUKTION / AUFNAHME / MIX share one persistent workspace.
    for (auto* button : { &prodWorkspaceButton, &recWorkspaceButton, &mixWorkspaceButton })
    {
        button->setClickingTogglesState (true);
        button->setRadioGroupId (77);
        button->setWantsKeyboardFocus (false);
        button->setColour (juce::TextButton::buttonOnColourId, Colours::accent);
        button->setColour (juce::TextButton::textColourOnId, Colours::onAccent);
        addAndMakeVisible (button);
    }

    prodWorkspaceButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    recWorkspaceButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    mixWorkspaceButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    prodWorkspaceButton.onClick = [this] { if (prodWorkspaceButton.getToggleState()) setWorkspace (WindowManager::Workspace::production); };
    recWorkspaceButton.onClick = [this] { if (recWorkspaceButton.getToggleState()) setWorkspace (WindowManager::Workspace::recording); };
    mixWorkspaceButton.onClick = [this] { if (mixWorkspaceButton.getToggleState()) setWorkspace (WindowManager::Workspace::mix); };

    // Inline recording controls shown inside the shared workspace header when AUFNAHME is active.
    for (auto* button : { &recStripMonitor, &recStripCountIn, &recStripPunch, &recStripRetake, &recStripKeep, &recStripPanel })
    {
        button->setWantsKeyboardFocus (false);
        addChildComponent (button);
    }

    recStripMonitor.onClick = [this] { monitorButton.triggerClick(); };
    recStripCountIn.onClick = [this] { countInButton.triggerClick(); };
    recStripPunch.onClick = [this] { punchButton.triggerClick(); };
    recStripRetake.onClick = [this] { punchAgain(); };
    recStripKeep.onClick = [this] { keepLastInput(); };
    recStripPanel.onClick = [this] { showRecordPanel(); };
    recStripMonitor.setColour (juce::TextButton::buttonOnColourId, Colours::red);
    recStripMonitor.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    recStripPunch.setColour (juce::TextButton::buttonOnColourId, Colours::red);
    recStripPunch.setColour (juce::TextButton::textColourOnId, juce::Colours::white);

    // Editor / Piano Roll starts CLOSED on a fresh install and only opens on explicit user action.
    setUp (dockButton, "Editor", "Step-Sequencer, Piano Roll und Klangeditor", [this]
    {
        const bool on = dockButton.getToggleState();
        windowManager.setEditorOpen (on);

        if (on && workspace == WindowManager::Workspace::mix)
            setWorkspace (WindowManager::Workspace::production);
        else
            updateDock();
    });
    dockButton.setClickingTogglesState (true);
    dockButton.setToggleState (windowManager.isEditorOpen(), juce::dontSendNotification);

    setUp (mixerButton, "Mixer", "Mixer anzeigen", [this]
    {
        setWorkspace (mixerButton.getToggleState() ? WindowManager::Workspace::mix : WindowManager::Workspace::production);
    });
    mixerButton.setClickingTogglesState (true);

    workspace = windowManager.getWorkspace();
    (workspace == WindowManager::Workspace::recording ? recWorkspaceButton
     : workspace == WindowManager::Workspace::mix ? mixWorkspaceButton
     : prodWorkspaceButton).setToggleState (true, juce::dontSendNotification);
    mixerButton.setToggleState (workspace == WindowManager::Workspace::mix, juce::dontSendNotification);

    // Instrument browser: left dockable panel, persistent across all workspaces.
    browserWidth = windowManager.getBrowserWidth();
    const bool browserInitiallyOpen = windowManager.isBrowserOpen();
    setUp (browserButton, "Browser", "Instrumente, Synths, Drums, One Shots, Samples, MIDI und Presets (F8)", [this]
    {
        setBrowserOpen (browserButton.getToggleState());
    });
    browserButton.setClickingTogglesState (true);
    browserButton.setToggleState (browserInitiallyOpen, juce::dontSendNotification);
    browser.setVisible (browserInitiallyOpen);
    browser.onCollapse = [this] { setBrowserOpen (false); };
    browserDivider.onStart = [this] { browserWidthBefore = browserWidth; };
    browserDivider.onMove = [this] (int distance)
    {
        browserWidth = juce::jlimit (WindowManager::minBrowserWidth, WindowManager::maxBrowserWidth, browserWidthBefore + distance);
        windowManager.setBrowserWidth (browserWidth);
        resized();
    };
    browserDivider.onReset = [this]
    {
        browserWidth = WindowManager::defaultBrowserWidth;
        windowManager.setBrowserWidth (browserWidth);
        resized();
    };
    addChildComponent (browserDivider);
    setUp (loopButton, "Loop", "Bereich wiederholen. Bereich mit rechter Maustaste im Lineal festlegen, sonst gilt der ausgewählte Clip", [this] { toggleLoop(); });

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

    for (auto* component : std::initializer_list<juce::Component*> { &tempo, &tempoLabel, &metre, &volume, &volumeLabel, &timeLabel, &statusLabel, &clipLabel, &arrange, &instrumentPanel, &patternEditor })
        addAndMakeVisible (component);

    addChildComponent (mixer);
    addChildComponent (mixStage);
    addChildComponent (audioEditor);
    addChildComponent (flow);
    addChildComponent (browser);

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
    instrumentPanel.onSoundDropped = [this] (const NamedSound& sound) { useSound (sound, instrumentPanel.getTrackID()); };
    instrumentPanel.onSound = patternEditor.onSound = [this] (juce::int64 trackID) { playOn (trackID); };
    browser.onUseFile = [this] (const juce::File& file) { useFile (file, arrange.getSelectedTrack(), engine.getPositionSeconds()); };
    browser.onUseSound = [this] (const NamedSound& sound) { useSound (sound, arrange.getSelectedTrack()); };
    browser.onUseMidi = [this] (const auto& content, const auto& info, const auto&) { insertMidi (content, info, arrange.getSelectedTrack(), engine.getPositionSeconds()); };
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
    patternEditor.onInstrument = [this] (juce::Component& button) { showSoundMenu (patternEditor.getTrackID(), button); };
    patternEditor.onFileDropped = [this] (const juce::File& file) { loadIntoRoll (getRollTrack(), file); };
    patternEditor.onSoundDropped = [this] (const NamedSound& sound) { loadIntoRoll (getRollTrack(), sound); };
    patternEditor.onMidiDropped = [this] (const FactoryMidi& midi) { loadIntoRoll (getRollTrack(), midi.content, midi.info); };
    patternEditor.onPitchTouched = [this] (int pitch) { instrumentPanel.selectPad (pitch); };
    instrumentPanel.onPadSelected = [this] (int pad) { patternEditor.selectPad (pad); };
    instrumentPanel.onProblem = rack.onProblem = [this] (const juce::String& message) { showProblem (message); };
    instrumentPanel.onOpenPlugin = [this] (juce::int64 insertID) { rack.open (insertID); };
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

    dockHeight = windowManager.getDockHeight();
    dockDivider.onStart = [this] { heightBefore = patternEditor.getHeight(); };
    dockDivider.onMove = [this] (int distance)
    {
        dockHeight = juce::jmax (210, heightBefore - distance);
        windowManager.setDockHeight (dockHeight);
        resized();
    };
    dockDivider.onReset = [this]
    {
        dockHeight = 0;
        windowManager.setDockHeight (0);
        resized();
    };
    addChildComponent (dockDivider);
    mixer.onSelect = [this] (juce::int64 trackID) { arrange.select (trackID, 0); };
    mixer.onAutomation = [this] (juce::int64 trackID, juce::Component& button) { arrange.chooseAutomation (trackID, button); };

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
        session.validateRouting (getInputNames().size());
        tell (name + " wieder verbunden.");
    };

    // The key is new because version 0.1 stored a device without inputs.
    keeper.open (settings.getXmlValue ("audioDeviceWithInput").get());
    devices.addAudioCallback (&output);

    deviceWasOpened = true;
    session.validateRouting (getInputNames().size());
}

MainComponent::~MainComponent()
{
    stopTimer();

    if (pocketWindow != nullptr)  windowManager.savePanel ("pocket", *pocketWindow, pocketWindow->isVisible());
    if (historyWindow != nullptr) windowManager.savePanel ("history", *historyWindow, historyWindow->isVisible());
    if (lyricsWindow != nullptr)  windowManager.savePanel ("lyrics", *lyricsWindow, lyricsWindow->isVisible());
    if (controlWindow != nullptr) windowManager.savePanel ("controls", *controlWindow, controlWindow->isVisible());
    if (recordWindow != nullptr)  windowManager.savePanel ("record", *recordWindow, recordWindow->isVisible());

    windowManager.setWorkspace (workspace);
    windowManager.setBrowserOpen (browserButton.getToggleState());
    windowManager.setBrowserWidth (browserWidth);
    windowManager.setEditorOpen (dockButton.getToggleState());
    windowManager.setDockHeight (dockHeight);
    windowManager.save();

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

    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
        window->setName ((session.getFile() == juce::File() ? juce::String ("Unbenannt") : session.getFile().getFileNameWithoutExtension())
                         + (session.hasUnsavedChanges() ? "*" : "") + " - AS1 PAC " + (sizeof (void*) == 8 ? "(64 Bit)" : "(32 Bit)"));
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
    session.validateRouting (deviceWasOpened ? getInputNames().size() : -1);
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
        windowManager.savePanel ("pocket", *pocketWindow, false);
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
    windowManager.restorePanel ("pocket", *pocketWindow, getScreenBounds(), pocketWindow->getWidth(), pocketWindow->getHeight(), 0, false);
    pocketWindow->setAlwaysOnTop (true);
    pocketWindow->setVisible (true);
    windowManager.savePanel ("pocket", *pocketWindow, true);
    pocketWindow->getContentComponent()->grabKeyboardFocus();
}

void MainComponent::showHistory()
{
    if (historyWindow != nullptr && historyWindow->isVisible())
    {
        windowManager.savePanel ("history", *historyWindow, false);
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
    windowManager.restorePanel ("history", *historyWindow, getScreenBounds(), historyWindow->getWidth(), historyWindow->getHeight(), 1, true);
    historyWindow->setAlwaysOnTop (true);
    historyWindow->setVisible (true);
    windowManager.savePanel ("history", *historyWindow, true);
    historyWindow->getContentComponent()->grabKeyboardFocus();
}

void MainComponent::showLyrics (int bar)
{
    if (bar < 0 && lyricsWindow != nullptr && lyricsWindow->isVisible())
    {
        windowManager.savePanel ("lyrics", *lyricsWindow, false);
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
        windowManager.restorePanel ("lyrics", *lyricsWindow, getScreenBounds(), lyricsWindow->getWidth(), lyricsWindow->getHeight(), 2, true);
        lyricsWindow->setAlwaysOnTop (true);
    }

    lyricsWindow->setVisible (true);
    windowManager.savePanel ("lyrics", *lyricsWindow, true);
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
    juce::Desktop::getInstance().setGlobalScaleFactor (after);

    if (auto* document = dynamic_cast<juce::DocumentWindow*> (window); document == nullptr || ! document->isFullScreen())
        window->setBounds (WindowManager::clampToDisplays (bounds, 1240, 400));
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
        windowManager.savePanel ("record", *recordWindow, false);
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
            session.validateRouting (getInputNames().size());
        };
        juce::DialogWindow::LaunchOptions options;
        options.dialogTitle = "Aufnahme";
        options.dialogBackgroundColour = Colours::background;
        options.content.setOwned (panel.release());
        options.componentToCentreAround = this;
        options.useNativeTitleBar = true;
        options.resizable = false;
        recordWindow.reset (options.create());
        windowManager.restorePanel ("record", *recordWindow, getScreenBounds(), recordWindow->getWidth(), recordWindow->getHeight(), 3, false);
        recordWindow->setAlwaysOnTop (true);
    }

    recordWindow->setVisible (true);
    windowManager.savePanel ("record", *recordWindow, true);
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

    const auto playText = juce::String (engine.isPlaying() ? "Stopp" : "Play");
    if (playButton.getButtonText() != playText)
        playButton.setButtonText (playText);

    showTempo();

    const auto timeText = formatTime (position) + "  " + formatBars (position, session.getSong());
    if (timeLabel.getText() != timeText)
        timeLabel.setText (timeText, juce::dontSendNotification);

    const auto clipText = arrange.describeSelection();
    if (clipLabel.getText() != clipText)
        clipLabel.setText (clipText, juce::dontSendNotification);

    const auto statusText = juce::Time::getMillisecondCounterHiRes() < noticeEnd ? notice
                          : library.isSearching() ? "Plugin-Suche: " + library.getSearchStatus()
                          : describeDevice();
    if (statusLabel.getText() != statusText)
        statusLabel.setText (statusText, juce::dontSendNotification);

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
    recStripMonitor.setToggleState (monitorButton.getToggleState(), juce::dontSendNotification);
    recStripCountIn.setToggleState (countInButton.getToggleState(), juce::dontSendNotification);
    recStripPunch.setToggleState (punchButton.getToggleState(), juce::dontSendNotification);

    const float prevL = meter.levels[0], prevR = meter.levels[1];
    const float left = engine.readPeak (0), right = engine.readPeak (1);
    meter.update (left, right);

    if (! meterArea.isEmpty() && (prevL > 1.0e-3f || prevR > 1.0e-3f || meter.levels[0] > 1.0e-3f || meter.levels[1] > 1.0e-3f))
        repaint (meterArea);
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
    meter.paint (g, meterArea);
}

void MainComponent::resized()
{
    controlOverlay.setBounds (getLocalBounds());
    repaint (meterArea); // where it was

    auto area = getLocalBounds().reduced (10);
    auto top = area.removeFromTop (30);

    const auto place = [&top] (juce::Component& component, int width, int gap = 5)
    {
        component.setBounds (top.removeFromLeft (width));
        top.removeFromLeft (gap);
    };

    place (fileButton, 58, 12);
    place (startButton, 34);
    place (playButton, 62);
    place (recordButton, 84, 1);
    place (recordMenuButton, 24, 8);
    place (timeLabel, 212, 2);
    place (tempo, 112, 0);
    place (tempoLabel, 42, 4);
    place (metre, 64, 12);
    place (metronomeButton, 80);
    place (loopButton, 52);
    place (undoButton, 53);
    place (redoButton, 53);
    updateButton.setBounds (top.removeFromRight (juce::jmin (150, top.getWidth())));

    area.removeFromTop (6);

    // Shared workspace navigation bar (PRODUKTION / AUFNAHME / MIX) + inline recording controls.
    auto nav = area.removeFromTop (24);
    prodWorkspaceButton.setBounds (nav.removeFromLeft (98));
    recWorkspaceButton.setBounds (nav.removeFromLeft (90));
    mixWorkspaceButton.setBounds (nav.removeFromLeft (56));
    nav.removeFromLeft (12);

    const bool showRecStrip = workspace == WindowManager::Workspace::recording;

    for (auto* button : { &recStripMonitor, &recStripCountIn, &recStripPunch, &recStripRetake, &recStripKeep, &recStripPanel })
        button->setVisible (showRecStrip);

    if (showRecStrip)
    {
        const auto placeRec = [&nav] (juce::Component& c, int w)
        {
            c.setBounds (nav.removeFromLeft (w));
            nav.removeFromLeft (4);
        };
        placeRec (recStripMonitor, 86);
        placeRec (recStripCountIn, 78);
        placeRec (recStripPunch, 58);
        placeRec (recStripRetake, 62);
        placeRec (recStripKeep, 88);
        placeRec (recStripPanel, 102);
    }

    area.removeFromTop (6);
    auto info = area.removeFromBottom (22);
    clipLabel.setBounds (info.removeFromRight (juce::jmin (470, info.getWidth() / 2)));
    statusLabel.setBounds (info);
    area.removeFromBottom (4);

    auto bottom = area.removeFromBottom (28);
    addTrackButton.setBounds (bottom.removeFromLeft (70));
    bottom.removeFromLeft (8);
    typingButton.setBounds (bottom.removeFromLeft (132));
    bottom.removeFromLeft (5);
    dockButton.setBounds (bottom.removeFromLeft (60));
    bottom.removeFromLeft (5);
    mixerButton.setBounds (bottom.removeFromLeft (60));
    bottom.removeFromLeft (5);
    browserButton.setBounds (bottom.removeFromLeft (70));
    bottom.removeFromLeft (5);
    pocketButton.setBounds (bottom.removeFromLeft (66));
    bottom.removeFromLeft (5);
    lyricsButton.setBounds (bottom.removeFromLeft (50));
    bottom.removeFromLeft (16);
    volumeLabel.setBounds (bottom.removeFromLeft (60));
    volume.setBounds (bottom.removeFromLeft (230));
    bottom.removeFromLeft (16);
    meterArea = mixerButton.getToggleState() ? juce::Rectangle<int>() : bottom.withSizeKeepingCentre (bottom.getWidth(), 16);

    area.removeFromBottom (8);

    // Instrument Browser is permanently dockable on the LEFT across all workspaces (PRODUKTION / AUFNAHME / MIX).
    browserDivider.setVisible (browser.isVisible());

    if (browser.isVisible())
    {
        const int maxWidth = juce::jmax (WindowManager::minBrowserWidth, juce::jmin (WindowManager::maxBrowserWidth, area.getWidth() / 3));
        const int w = juce::jlimit (WindowManager::minBrowserWidth, maxWidth, browserWidth);
        browser.setBounds (area.removeFromLeft (w));
        browserDivider.setBounds (area.removeFromLeft (6));
    }

    dockDivider.setVisible (patternEditor.isVisible());

    if (patternEditor.isVisible())
    {
        auto dock = area.removeFromBottom (dockHeight > 0 ? juce::jlimit (210, juce::jmax (210, area.getHeight() - 130), dockHeight) : juce::jlimit (210, 380, area.getHeight() * 55 / 100));
        dockDivider.setBounds (area.removeFromBottom (8));

        if (instrumentPanel.isVisible())
        {
            instrumentPanel.setBounds (dock.removeFromLeft (400));
            dock.removeFromLeft (8);
        }

        patternEditor.setBounds (dock);
    }

    if (audioEditor.isVisible())
    {
        audioEditor.setBounds (area.removeFromBottom (juce::jlimit (260, 460, area.getHeight() * 55 / 100)));
        area.removeFromBottom (8);
    }

    if (flow.isVisible())
    {
        flow.setBounds (area.removeFromBottom (76));
        area.removeFromBottom (8);
    }

    if (mixer.isVisible())
    {
        mixer.setBounds (area.removeFromBottom (juce::jlimit (210, 340, area.getHeight() * 50 / 100)));
        area.removeFromBottom (6);
        mixStage.setBounds (area.removeFromBottom (mixStage.getIdealHeight()));
        area.removeFromBottom (8);
    }

    clipTools.setBounds (area.removeFromTop (ClipToolbar::height));
    arrange.setBounds (area);
}

//==============================================================================
void MainComponent::addInstrumentItems (juce::PopupMenu& menu, juce::int64 trackID)
{
    const auto put = [this, trackID] (const juce::String& name, Instrument instrument) { addInstrumentTrack (name, std::move (instrument), trackID); };

    // Only the kinds of tracks. The sounds come from the browser.
    menu.addItem ("Instrument", [put]
    {
        // Something to play right away, until another sound is dropped on it
        const auto& first = RecordedInstrument::getAll().front();
        put (first.name, RecordedInstrument::make (0));
    });
    menu.addItem ("Drumpad", [put] { put ("Drumpad", Instrument::makeDrums (0)); });

    if (trackID != 0)
        return;

    juce::PopupMenu plugins;
    rack.addToMenu (plugins, true, [this] (const auto& entry)
    {
        rack.addInstrumentTrack (entry, [this] (juce::int64 made) { arrange.select (made, 0); });
    });

    if (plugins.getNumItems() > 0)
        menu.addSubMenu ("Weitere Instrumente", plugins);
}

void MainComponent::showInstrumentMenu (juce::Component& target)
{
    juce::PopupMenu menu;
    addInstrumentItems (menu, openEmpty);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target).withDeletionCheck (*this));
}

void MainComponent::replaceInstrument (juce::int64 trackID, const juce::String& name, Instrument instrument)
{
    if (session.isRecording())
        return;

    const int root = instrument.type == Instrument::Type::sampler ? instrument.sampler.root : 60;
    const bool isDrums = instrument.type == Instrument::Type::drums;
    session.finishGesture();
    session.edit ([&] (Song& song) { song.replaceInstrument (trackID, std::move (instrument), name); });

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
    if (session.getSong().canTakeInstrument (trackID))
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

    // A kit does not play melodies, and the other way round.
    if (track != nullptr && track->isInstrument() && track->instrument.type != Instrument::Type::drums && sound.instrument.type != Instrument::Type::drums)
        replaceInstrument (trackID, sound.name, sound.instrument);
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

        addSoundsTo (menu, sounds, isNow, [this, trackID] (const NamedSound& sound) { replaceInstrument (trackID, sound.name, sound.instrument); });
        rack.addToMenu (plugins, true, [this, trackID] (const auto& entry) { rack.replaceInstrument (trackID, entry); });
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

        if (plugins.getNumItems() > 0)
            menu.addSubMenu ("Weitere Instrumente", plugins);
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
    juce::PopupMenu menu, effects;
    menu.addItem ("Audio", [this] { addAudioTrack(); });
    menu.addSeparator();
    addInstrumentItems (menu);
    addPresetsTo (menu, 0);
    menu.addSeparator();
    menu.addItem ("Gruppe", [this]
    {
        juce::int64 made = 0;
        session.edit ([&] (Song& song) { made = song.addTrack ("Gruppe", Track::Role::group).id; });
        showBusTrack (made);
    });
    effects.addItem ("Mit Hall", [this] { showBusTrack (rack.addEffectTrack ("m4nu:hall", "Hall")); });
    effects.addItem ("Mit Delay", [this] { showBusTrack (rack.addEffectTrack ("m4nu:delay", "Delay")); });
    effects.addItem ("Leer", [this] { showBusTrack (rack.addEffectTrack ({}, "Effekt")); });
    menu.addSubMenu (utf8 ("Effektspur"), effects);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addTrackButton).withDeletionCheck (*this));
}

void MainComponent::addInstrumentTrack (const juce::String& name, Instrument instrument, juce::int64 emptyTrack)
{
    if (session.isRecording())
        return;

    juce::int64 made = 0;
    session.finishGesture();
    session.edit ([&] (Song& song)
    {
        if (song.giveInstrument (emptyTrack, instrument, name))
        {
            made = emptyTrack;
            return;
        }

        for (auto& track : song.tracks)
            track.armed = false;

        auto& track = song.addTrack (name);
        track.instrument = std::move (instrument);
        track.inputLeft = -1;
        track.inputRight = -1;
        track.armed = true; // ready to play and record MIDI right away
        track.volume = -6.0f; // room for the other tracks, so the master does not clip
        made = track.id;
    });
    // Never auto-open the Piano Roll when adding an instrument or channel.
    arrange.select (made, 0);
}

void MainComponent::useSound (const NamedSound& sound, juce::int64 trackID)
{
    if (session.isRecording())
        return;

    // On a track a drum has its plain name, the kit is only for telling them apart in the browser.
    const bool isDrum = sound.file == juce::File() && sound.instrument.type == Instrument::Type::sampler;
    const auto name = sound.instrument.type == Instrument::Type::drums ? juce::String ("Drumpad") : isDrum ? sound.instrument.getSoundName() : sound.name;

    const auto isMelodic = [] (const Instrument& i) { return i.type == Instrument::Type::synth || i.type == Instrument::Type::sampler; };

    // The same kind of track gets the new sound and keeps its notes. Everything else gets a track of its own.
    if (const auto* track = session.getSong().findTrack (trackID); track != nullptr && track->isInstrument()
         && (track->instrument.type == sound.instrument.type || (isMelodic (track->instrument) && isMelodic (sound.instrument))))
    {
        replaceInstrument (trackID, name, sound.instrument);
        arrange.select (trackID, 0);
        return;
    }

    addInstrumentTrack (name, sound.instrument, trackID);
}

void MainComponent::useFile (const juce::File& file, juce::int64 trackID, double seconds)
{
    const auto* track = session.getSong().findTrack (trackID);

    if (track != nullptr && SampleIndex::isSample (file) && (track->instrument.type == Instrument::Type::drums || track->instrument.type == Instrument::Type::sampler))
    {
        instrumentPanel.setTrack (trackID);

        // Keep the instrument panel target updated without auto-opening the Piano Roll.
        if (track->instrument.type == Instrument::Type::drums)
            openInstruments.insert (trackID);

        instrumentPanel.loadSample (file);
        arrange.select (trackID, 0);
        return;
    }

    importFiles ({ file.getFullPathName() }, trackID, juce::jmax (0.0, seconds));
}

void MainComponent::showBusTrack (juce::int64 trackID)
{
    arrange.select (trackID, 0);
    setWorkspace (WindowManager::Workspace::mix);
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
    session.edit ([&] (Song& song)
    {
        song.loop = ! song.loop;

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

void MainComponent::setWorkspace (WindowManager::Workspace next)
{
    workspace = next;
    windowManager.setWorkspace (next);

    prodWorkspaceButton.setToggleState (next == WindowManager::Workspace::production, juce::dontSendNotification);
    recWorkspaceButton.setToggleState (next == WindowManager::Workspace::recording, juce::dontSendNotification);
    mixWorkspaceButton.setToggleState (next == WindowManager::Workspace::mix, juce::dontSendNotification);
    mixerButton.setToggleState (next == WindowManager::Workspace::mix, juce::dontSendNotification);

    // Switching workspaces NEVER resets tracks, selections, browser visibility, or open windows.
    updateDock();
    resized();
}

void MainComponent::setBrowserOpen (bool open)
{
    browserButton.setToggleState (open, juce::dontSendNotification);
    browser.setVisible (open);
    browserDivider.setVisible (open);
    windowManager.setBrowserOpen (open);
    resized();
}

void MainComponent::showSpectrum (bool shouldShow)
{
    showsSpectrum = shouldShow;

    if (shouldShow && workspace == WindowManager::Workspace::mix)
        setWorkspace (WindowManager::Workspace::production);
    else
        updateDock();
}

void MainComponent::updateDock()
{
    // The last clip that was picked stays until there is another one.
    const auto& tracks = session.getSong().tracks;
    const auto isAudio = [&] (juce::int64 id) { return std::any_of (tracks.begin(), tracks.end(), [id] (const auto& t) { return std::any_of (t.clips.begin(), t.clips.end(), [id] (const auto& c) { return c.id == id; }); }); };
    const auto picked = isAudio (arrange.getSelectedClip()) ? arrange.getSelectedClip() : audioEditor.getClipID();
    const auto* track = session.getSong().findTrack (arrange.getSelectedTrack());
    const bool showMixer = workspace == WindowManager::Workspace::mix;
    const bool instrument = track != nullptr && track->isInstrument();
    const bool empty = track != nullptr && track->id == openEmpty && session.getSong().canTakeInstrument (openEmpty);
    const bool show = ! showMixer && (instrument || empty) && dockButton.getToggleState();
    const bool showInstrument = show && openInstruments.count (track->id) > 0;
    const bool showPicture = showsSpectrum && ! show && ! showMixer && isAudio (picked);

    if (! empty)
        openEmpty = 0;

    // Keep the inline recording strip toggles synchronized with actual state.
    recStripMonitor.setToggleState (monitorButton.getToggleState(), juce::dontSendNotification);
    recStripCountIn.setToggleState (countInButton.getToggleState(), juce::dontSendNotification);
    recStripPunch.setToggleState (punchButton.getToggleState(), juce::dontSendNotification);

    mixer.setSelectedTrack (arrange.getSelectedTrack());
    flow.setTrack (arrange.getSelectedTrack());

    if (! session.isRecording())
        engine.setLiveTrack (instrument ? track->id : 0);

    // The mixer has the fader of each track and of the master, so they are not shown twice.
    arrange.setPlainHeaders (showMixer);
    volumeLabel.setVisible (! showMixer);
    volume.setVisible (! showMixer);

    if (showInstrument)
        instrumentPanel.setTrack (track->id);

    arrange.setOpenInstrument (showInstrument ? track->id : 0);

    if (show)
        patternEditor.setTarget (empty ? 0 : track->id, empty ? 0 : arrange.getCurrentPattern());

    if (showPicture)
        audioEditor.setTarget (picked);

    if (showPicture != audioEditor.isVisible() || show != patternEditor.isVisible() || showInstrument != instrumentPanel.isVisible() || showMixer != mixer.isVisible())
    {
        mixer.setVisible (showMixer);
        mixStage.setVisible (showMixer);
        audioEditor.setVisible (showPicture);
        instrumentPanel.setVisible (showInstrument);
        patternEditor.setVisible (show);
        resized();
    }
}

//==============================================================================
void MainComponent::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    if (! controls.take (message))
        engine.handleMidi (message);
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
    windowManager.restorePanel ("controls", *controlWindow, getScreenBounds(), controlWindow->getWidth(), controlWindow->getHeight(), 4, true);
    controlWindow->setAlwaysOnTop (true);
    controlWindow->setVisible (true);
    windowManager.savePanel ("controls", *controlWindow, true);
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
        case Action::mixer:
        case Action::browser:
            click (action == Action::editor ? dockButton : action == Action::mixer ? mixerButton : browserButton);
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

        // 1. Drums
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

        // 2. Bass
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

        // 3. Keys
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

        // 4. Vocals
        auto& vocals = song.addTrack ("Vocals");
        vocals.colour = 4;
        vocals.volume = 0.0f;
        vocals.inputLeft = 0;
        vocals.inputRight = 0;
        addInsert (vocals, "irig", "iRig HD2 Shine");
        addInsert (vocals, "vok4lz", "V0K4LZ");

        // 5. Double
        auto& dbl = song.addTrack ("Double");
        dbl.colour = 5;
        dbl.volume = -6.0f;
        dbl.pan = -0.35f;
        dbl.inputLeft = 0;
        dbl.inputRight = 0;
        addInsert (dbl, "fet", "Bummble-G");

        // 6. Adlibs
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

    setBrowserOpen (true);
    setWorkspace (WindowManager::Workspace::mix);
    arrange.zoomToFit();
    resized();
    arrange.repaint();
    mixer.repaint();
    repaint();
}
