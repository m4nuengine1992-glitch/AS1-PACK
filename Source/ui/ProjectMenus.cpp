// Versions of a project, templates and track presets: the part of MainComponent with their menus.

#include "MainComponent.h"
#include "../ProjectPackage.h"

namespace
{
juce::File getStoreFolder (const char* name)
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("M4NU DAW").getChildFile (name);
}

juce::File getTemplateFolder()      { return getStoreFolder ("Vorlagen"); }
juce::File getLayoutFolder()        { return getStoreFolder ("Ansichten"); }
const char* const layoutExtension = ".as1view";
juce::File getPresetFolder()        { return getStoreFolder ("Spur-Presets"); }

juce::Array<juce::File> findStored (const juce::File& folder, const juce::String& extension)
{
    auto files = folder.findChildFiles (juce::File::findFiles, false, "*" + extension);
    std::sort (files.begin(), files.end(), [] (const auto& a, const auto& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    return files;
}

/** Copies files with a bar to watch and a way to stop. */
struct PackageJob final : public juce::ThreadWithProgressWindow
{
    using Work = std::function<juce::Result (const ProjectPackage::Progress&)>;

    PackageJob (const juce::String& title, juce::Component* parent, Work w, std::function<void (const juce::Result&)> d)
        : ThreadWithProgressWindow (title, true, true, 10000, "Abbrechen", parent), work (std::move (w)), done (std::move (d)) {}

    void run() override
    {
        result = work ([this] (double fraction)
        {
            setProgress (fraction);
            return ! threadShouldExit();
        });
    }

    void threadComplete (bool cancelled) override
    {
        if (! cancelled)
            done (result);
    }

    const Work work;
    const std::function<void (const juce::Result&)> done;
    juce::Result result = juce::Result::ok();
};
}

void MainComponent::packProject()
{
    if (session.isRecording())
        return;

    const auto name = session.getFile() == juce::File() ? juce::String ("Projekt") : session.getFile().getFileNameWithoutExtension();
    chooser = std::make_unique<juce::FileChooser> ("Als eine Datei speichern", getFolder ("packageFolder").getChildFile (name + ProjectPackage::getExtension()), "*" + ProjectPackage::getExtension());
    launchChooser (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& c)
    {
        if (c.getResult() == juce::File() || session.isRecording())
            return;

        const auto target = c.getResult().withFileExtension (ProjectPackage::getExtension());
        settings.setValue ("packageFolder", target.getParentDirectory().getFullPathName());
        auto missing = std::make_shared<juce::StringArray>();
        exporter = std::make_unique<PackageJob> ("Als eine Datei speichern", this,
            [song = session.getSongWithPlugins(), target, missing] (const auto& progress) { return ProjectPackage::write (song, target, progress, *missing); },
            [this, target, missing] (const juce::Result& result)
            {
                if (result.failed())
                    showProblem (result.getErrorMessage());
                else if (! missing->isEmpty())
                    showProblem (utf8 ("Gespeichert. Folgende Dateien fehlen und sind nicht enthalten:\n") + missing->joinIntoString ("\n"));
                else
                    tell ("Gespeichert: " + target.getFileName() + ", " + juce::File::descriptionOfSizeInBytes (target.getSize()));
            });
        exporter->launchThread();
    });
}

void MainComponent::unpackProject (const juce::File& package)
{
    // Not right beside it without asking, since that may be a folder for downloads or attachments.
    chooser = std::make_unique<juce::FileChooser> (utf8 ("Zielordner auswählen, darin wird der Ordner \"") + package.getFileNameWithoutExtension() + "\" angelegt", getFolder ("unpackFolder"));
    launchChooser (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this, package] (const juce::FileChooser& c)
    {
        const auto folder = c.getResult();

        if (folder == juce::File())
            return;

        settings.setValue ("unpackFolder", folder.getFullPathName());
        auto project = std::make_shared<juce::File>();
        exporter = std::make_unique<PackageJob> ("Projekt entpacken", this,
            [package, folder, project] (const auto& progress) { return ProjectPackage::unpack (package, folder, progress, *project); },
            [this, project] (const juce::Result& result)
            {
                if (result.failed())
                    showProblem (result.getErrorMessage());
                else
                    openProject (*project);
            });
        exporter->launchThread();
    });
}

void MainComponent::tell (const juce::String& text)
{
    notice = text;
    noticeEnd = juce::Time::getMillisecondCounterHiRes() + 6000.0;
}

void MainComponent::askForName (const juce::String& title, const juce::String& text, const juce::String& proposal, const juce::StringArray& choices,
                                std::function<void (const juce::String& name, int choice)> answered)
{
    rack.setDialogOpen (true);
    auto* window = new juce::AlertWindow (title, text, juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", proposal);

    if (! choices.isEmpty())
        window->addComboBox ("choice", choices);

    window->addButton ("Speichern", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Abbrechen", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<MainComponent> (this), window, answered] (int result)
    {
        if (safe == nullptr)
            return;

        safe->rack.setDialogOpen (false);

        if (result == 0)
            return;

        const auto* choice = window->getComboBoxComponent ("choice");

        if (const auto name = Session::toFileName (window->getTextEditorContents ("name")); name.isNotEmpty())
            answered (name, choice != nullptr ? choice->getSelectedItemIndex() : 0);
        else
            safe->showProblem ("Bitte einen Namen eingeben.");
    }), true);

    if (auto* editor = window->getTextEditor ("name"))
    {
        editor->grabKeyboardFocus();
        editor->selectAll();
    }
}

/** Asks first if there is something of that name. */
void MainComponent::whenFree (const juce::File& target, std::function<void()> write)
{
    if (! target.existsAsFile())
    {
        write();
        return;
    }

    ask (juce::MessageBoxOptions()
        .withIconType (juce::MessageBoxIconType::NoIcon)
        .withTitle ("Bereits vorhanden")
        .withMessage (utf8 ("\"") + target.getFileNameWithoutExtension() + "\" ist bereits vorhanden. Ersetzen?")
        .withButton ("Ersetzen", 1)
        .withButton ("Abbrechen", 0)
        .withAssociatedComponent (this),
        [write] (int result)
        {
            if (result == 1)
                write();
        });
}

void MainComponent::askToDelete (const juce::File& stored, const juce::String& name)
{
    ask (juce::MessageBoxOptions()
        .withIconType (juce::MessageBoxIconType::NoIcon)
        .withTitle (utf8 ("Löschen"))
        .withMessage ("\"" + name + "\" in den Papierkorb verschieben?")
        .withButton (utf8 ("Löschen"), 1)
        .withButton ("Abbrechen", 0)
        .withAssociatedComponent (this),
        [this, stored] (int result)
        {
            if (result == 1 && ! session.removeStored (stored))
                showProblem (utf8 ("Löschen fehlgeschlagen: ") + stored.getFullPathName());
        });
}

//==============================================================================
void MainComponent::keepVersion()
{
    if (session.isRecording())
        return;

    if (session.getFile() == juce::File())
    {
        save (false, [this] { keepVersion(); }); // it has to lie somewhere
        return;
    }

    askForName ("Projektstand speichern", utf8 ("Name des Projektstands. Das aktuelle Projekt bleibt geöffnet."), "Stand " + juce::String (session.getVersions().size() + 1), {},
                [this] (const juce::String& name, int)
    {
        if (const auto result = session.keepVersion (name); result.failed())
            showProblem (result.getErrorMessage());
        else
            tell ("Projektstand \"" + name + "\" gespeichert.");
    });
}

void MainComponent::openVersion (const Session::Version& version, bool asNewProject)
{
    engine.stop();

    if (const auto result = session.openVersion (version.file, asNewProject); result.failed())
    {
        showProblem (result.getErrorMessage());
        return;
    }

    if (asNewProject)
        startClassic();

    arrange.zoomToFit();
    tell (asNewProject ? "\"" + version.name + utf8 ("\" als neues Projekt geöffnet.")
                       : utf8 ("Wiederhergestellt: \"") + version.name + utf8 ("\". Der vorherige Stand wurde unter Projektstände gespeichert."));

    showMissingFiles();
}

juce::PopupMenu MainComponent::makeVersionMenu()
{
    juce::PopupMenu menu;
    menu.addItem (Shortcuts::get().label ("Projektstand speichern...", Action::keepVersion), [this] { keepVersion(); });
    const auto versions = session.getVersions();

    if (! versions.empty())
        menu.addSeparator();

    for (const auto& version : versions)
    {
        juce::PopupMenu one;
        one.addItem (utf8 ("Diesen Stand wiederherstellen"), [this, version] { openVersion (version, false); });
        one.addItem (utf8 ("Als neues Projekt öffnen"), [this, version] { whenSafeToLeave ([this, version] { openVersion (version, true); }); });
        one.addSeparator();
        one.addItem (utf8 ("Löschen..."), [this, version] { askToDelete (version.file, version.name); });
        menu.addSubMenu (version.name + ", " + version.time.formatted ("%d.%m.%Y, %H:%M"), one);
    }

    return menu;
}

//==============================================================================
void MainComponent::startFrom (const juce::File& source)
{
    engine.stop();

    if (const auto result = session.newFromTemplate (source); result.failed())
    {
        showProblem (result.getErrorMessage());
        return;
    }

    startClassic();
    arrange.zoomToFit();

    if (const auto& tracks = session.getSong().tracks; ! tracks.empty())
        arrange.select (tracks.front().id, 0);
}

void MainComponent::startNewProject()
{
    if (const auto chosen = getTemplateFolder().getChildFile (settings.getValue ("newProjectTemplate") + Session::getTemplateExtension());
        settings.getValue ("newProjectTemplate").isNotEmpty() && chosen.existsAsFile())
    {
        startFrom (chosen);
        return;
    }

    engine.stop();
    session.newProject();
    startClassic();
}

juce::PopupMenu MainComponent::makeTemplateMenu()
{
    juce::PopupMenu menu;
    menu.addItem ("Projekt als Vorlage speichern...", [this]
    {
        askForName ("Vorlage speichern", utf8 ("Name der Vorlage:"), "Meine Vorlage", { "Spuren, Sounds, Plugins und Mixer", "Gesamtes Projekt mit Clips, Noten und Automation" },
                    [this] (const juce::String& name, int choice)
        {
            const auto target = getTemplateFolder().getChildFile (name + Session::getTemplateExtension());
            whenFree (target, [this, target, name, choice]
            {
                if (const auto result = session.saveTemplate (target, choice == 1); result.failed())
                    showProblem (result.getErrorMessage());
                else
                    tell ("Vorlage \"" + name + "\" gespeichert.");
            });
        });
    });
    menu.addSeparator();
    menu.addItem ("Vocals ohne Beat", [this] { whenSafeToLeave ([this] { startWithVocals(); }); });

    const auto standard = settings.getValue ("newProjectTemplate");

    for (const auto& file : findStored (getTemplateFolder(), Session::getTemplateExtension()))
    {
        const auto name = file.getFileNameWithoutExtension();
        juce::PopupMenu one;
        one.addItem ("Neues Projekt aus dieser Vorlage", [this, file] { whenSafeToLeave ([this, file] { startFrom (file); }); });
        one.addItem ("Als Standardvorlage verwenden", true, name == standard, [this, name, standard] { settings.setValue ("newProjectTemplate", name == standard ? juce::String() : name); });
        one.addSeparator();
        one.addItem (utf8 ("Löschen..."), [this, file, name] { askToDelete (file, name); });
        menu.addSubMenu (name, one);
    }

    return menu;
}

//==============================================================================
juce::PopupMenu MainComponent::makeLayoutMenu()
{
    juce::PopupMenu menu, stored;
    menu.addSectionHeader ("Weitere Fenster");

    for (const auto& [id, action] : std::initializer_list<std::pair<const char*, Action>> { { "pads", Action::instrument }, { "spectrum", Action::spectrum } })
        menu.addItem (Shortcuts::get().label (workspace.getName (id), action), true, workspace.shows (id), [this, window = juce::String (id)] { workspace.toggle (window); });

    menu.addItem (workspace.getName ("overview"), true, workspace.shows ("overview"), [this] { workspace.toggle ("overview"); });
    menu.addSectionHeader ("Anordnung");
    menu.addItem ("Fenster nebeneinander", [this] { workspace.tidy(); });
    menu.addItem (utf8 ("Zurücksetzen, nur Spuren"), [this] { workspace.setLayout (Layout::getUsual()); });
    menu.addSeparator();
    menu.addItem ("Ansicht speichern...", [this]
    {
        askForName ("Ansicht speichern", utf8 ("Speichert Auswahl, Position und Größe der Fenster. Name:"), "Meine Ansicht", {}, [this] (const juce::String& name, int)
        {
            const auto target = getLayoutFolder().getChildFile (name + layoutExtension);
            whenFree (target, [this, target, name]
            {
                if (target.getParentDirectory().createDirectory().failed() || ! target.replaceWithText (workspace.getLayout().toString()))
                    showProblem (utf8 ("Speichern fehlgeschlagen: ") + target.getFullPathName());
                else
                    tell ("Ansicht \"" + name + "\" gespeichert.");
            });
        });
    });

    const auto files = findStored (getLayoutFolder(), layoutExtension);

    for (const auto& file : files)
    {
        const auto name = file.getFileNameWithoutExtension();
        juce::PopupMenu one;
        one.addItem ("Laden", [this, file]
        {
            auto loaded = Layout::fromString (file.loadFileAsString(), workspace.getWindows());

            if (loaded.isEmpty())
            {
                showProblem (utf8 ("Diese Ansicht ist nicht lesbar: ") + file.getFullPathName());
                return;
            }

            workspace.setLayout (std::move (loaded));
        });
        one.addSeparator();
        one.addItem (utf8 ("Löschen..."), [this, file, name] { askToDelete (file, name); });
        stored.addSubMenu (name, one);
    }

    menu.addSubMenu ("Gespeicherte Ansichten", stored, ! files.isEmpty());
    return menu;
}

//==============================================================================
void MainComponent::savePreset (juce::int64 trackID)
{
    const auto* track = session.getSong().findTrack (trackID);

    if (track == nullptr)
        return;

    askForName ("Spur-Preset speichern", "Speichert Instrument, Plugins und Einstellungen. " + utf8 ("Name:"),
                trackID == Song::masterID ? juce::String ("Master") : track->name, {}, [this, trackID] (const juce::String& name, int)
    {
        const auto target = getPresetFolder().getChildFile (name + Session::getPresetExtension());
        whenFree (target, [this, target, trackID, name]
        {
            if (const auto result = session.savePreset (target, trackID); result.failed())
                showProblem (result.getErrorMessage());
            else
                tell ("Spur-Preset \"" + name + "\" gespeichert.");
        });
    });
}

void MainComponent::loadPreset (const juce::File& file, juce::int64 trackID)
{
    if (const auto result = session.loadPreset (file, trackID); result.failed())
        showProblem (result.getErrorMessage());
    else if (trackID != Song::masterID)
        arrange.select (trackID, 0);
}

void MainComponent::addPresetsTo (juce::PopupMenu& menu, juce::int64 trackID)
{
    const auto files = findStored (getPresetFolder(), Session::getPresetExtension());
    juce::PopupMenu presets, old;

    if (trackID != 0)
    {
        presets.addItem ("Als Preset speichern...", [this, trackID] { savePreset (trackID); });
        presets.addSeparator();
    }

    for (const auto& file : files)
    {
        const auto name = file.getFileNameWithoutExtension();
        presets.addItem (name, ! session.isRecording(), false, [this, file, trackID] { loadPreset (file, trackID); });
        old.addItem (name + "...", [this, file, name] { askToDelete (file, name); });
    }

    if (! files.isEmpty())
    {
        presets.addSeparator();
        presets.addSubMenu (utf8 ("Preset löschen"), old);
    }

    menu.addSubMenu (trackID != 0 ? "Benutzer-Presets" : "Aus Benutzer-Preset", presets, trackID != 0 || ! files.isEmpty());
}
