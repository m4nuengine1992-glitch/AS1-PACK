// Versions of a project, templates and track presets: the part of MainComponent with their menus.

#include "MainComponent.h"

namespace
{
juce::File getStoreFolder (const char* name)
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("M4NU DAW").getChildFile (name);
}

juce::File getTemplateFolder()      { return getStoreFolder ("Vorlagen"); }
juce::File getPresetFolder()        { return getStoreFolder ("Spur-Presets"); }

juce::Array<juce::File> findStored (const juce::File& folder, const juce::String& extension)
{
    auto files = folder.findChildFiles (juce::File::findFiles, false, "*" + extension);
    std::sort (files.begin(), files.end(), [] (const auto& a, const auto& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    return files;
}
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

    window->addButton ("Sichern", 1, juce::KeyPress (juce::KeyPress::returnKey));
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
            safe->showProblem ("Da fehlt ein Name.");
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
        .withTitle ("Gibt es schon")
        .withMessage (utf8 ("\"") + target.getFileNameWithoutExtension() + "\" gibt es schon. Ersetzen?")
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
        .withMessage ("\"" + name + "\" in den Papierkorb legen?")
        .withButton (utf8 ("Löschen"), 1)
        .withButton ("Abbrechen", 0)
        .withAssociatedComponent (this),
        [this, stored] (int result)
        {
            if (result == 1 && ! session.removeStored (stored))
                showProblem (utf8 ("Lässt sich nicht löschen: ") + stored.getFullPathName());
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

    askForName ("Stand festhalten", utf8 ("Wie soll er heißen? Das Projekt läuft normal weiter."), "Stand " + juce::String (session.getVersions().size() + 1), {},
                [this] (const juce::String& name, int)
    {
        if (const auto result = session.keepVersion (name); result.failed())
            showProblem (result.getErrorMessage());
        else
            tell ("Stand \"" + name + "\" festgehalten.");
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

    arrange.zoomToFit();
    tell (asNewProject ? "\"" + version.name + utf8 ("\" als neues Projekt geöffnet.")
                       : utf8 ("Zurück zu \"") + version.name + utf8 ("\". Was eben offen war, liegt auch unter Projektstände."));

    if (const auto missing = session.getMissingFiles(); ! missing.isEmpty())
        showProblem ("Diese Dateien fehlen und bleiben still:\n\n" + missing.joinIntoString ("\n"));
}

juce::PopupMenu MainComponent::makeVersionMenu()
{
    juce::PopupMenu menu;
    menu.addItem (Shortcuts::get().label ("Stand festhalten...", Action::keepVersion), [this] { keepVersion(); });
    const auto versions = session.getVersions();

    if (! versions.empty())
        menu.addSeparator();

    for (const auto& version : versions)
    {
        juce::PopupMenu one;
        one.addItem (utf8 ("Zurück zu diesem Stand"), [this, version] { openVersion (version, false); });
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
}

juce::PopupMenu MainComponent::makeTemplateMenu()
{
    juce::PopupMenu menu;
    menu.addItem ("Dieses Projekt als Vorlage sichern...", [this]
    {
        askForName ("Vorlage sichern", utf8 ("Wie soll sie heißen?"), "Meine Vorlage", { "Nur Spuren, Sounds, Plugins und Mixer", "Alles, auch Clips, Noten und Automation" },
                    [this] (const juce::String& name, int choice)
        {
            const auto target = getTemplateFolder().getChildFile (name + Session::getTemplateExtension());
            whenFree (target, [this, target, name, choice]
            {
                if (const auto result = session.saveTemplate (target, choice == 1); result.failed())
                    showProblem (result.getErrorMessage());
                else
                    tell ("Vorlage \"" + name + "\" gesichert. Sie liegt unter Datei, Vorlagen.");
            });
        });
    });
    menu.addSeparator();
    menu.addItem ("Vocals zuerst", [this] { whenSafeToLeave ([this] { startWithVocals(); }); });

    const auto standard = settings.getValue ("newProjectTemplate");

    for (const auto& file : findStored (getTemplateFolder(), Session::getTemplateExtension()))
    {
        const auto name = file.getFileNameWithoutExtension();
        juce::PopupMenu one;
        one.addItem ("Neues Projekt daraus", [this, file] { whenSafeToLeave ([this, file] { startFrom (file); }); });
        one.addItem ("Bei \"Neues Projekt\" immer nehmen", true, name == standard, [this, name, standard] { settings.setValue ("newProjectTemplate", name == standard ? juce::String() : name); });
        one.addSeparator();
        one.addItem (utf8 ("Löschen..."), [this, file, name] { askToDelete (file, name); });
        menu.addSubMenu (name, one);
    }

    return menu;
}

//==============================================================================
void MainComponent::savePreset (juce::int64 trackID)
{
    const auto* track = session.getSong().findTrack (trackID);

    if (track == nullptr)
        return;

    askForName ("Spur-Preset sichern", "Instrument, Plugins und ihre Einstellungen. " + utf8 ("Wie soll es heißen?"),
                trackID == Song::masterID ? juce::String ("Master") : track->name, {}, [this, trackID] (const juce::String& name, int)
    {
        const auto target = getPresetFolder().getChildFile (name + Session::getPresetExtension());
        whenFree (target, [this, target, trackID, name]
        {
            if (const auto result = session.savePreset (target, trackID); result.failed())
                showProblem (result.getErrorMessage());
            else
                tell ("Spur-Preset \"" + name + "\" gesichert.");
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
        presets.addItem ("Als Preset sichern...", [this, trackID] { savePreset (trackID); });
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

    menu.addSubMenu (trackID != 0 ? "Eigene Presets (Instrument und Plugins)" : "Aus eigenem Preset", presets, trackID != 0 || ! files.isEmpty());
}
