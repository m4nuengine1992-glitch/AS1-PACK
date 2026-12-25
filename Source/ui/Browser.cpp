#include "Browser.h"

#include <algorithm>

namespace
{
constexpr int starWidth = 26, rowHeight = 22, maxResults = 1000;

juce::Path getStar (juce::Rectangle<float> area)
{
    juce::Path star;
    star.addStar (area.getCentre(), 5, area.getWidth() * 0.22f, area.getWidth() * 0.5f);
    return star;
}
}

/** Up, down and Enter belong to the list, everything else goes on: space stays play. */
class Browser::List final : public juce::ListBox
{
public:
    explicit List (juce::ListBoxModel* m) : ListBox ({}, m)     {}

    bool keyPressed (const juce::KeyPress& key) override
    {
        const auto code = key.getKeyCode();
        return (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey || code == juce::KeyPress::returnKey
                || code == juce::KeyPress::pageUpKey || code == juce::KeyPress::pageDownKey) && ListBox::keyPressed (key);
    }
};

/** Loads or renders one preview. The last click wins. */
class Browser::PreviewJob final : public juce::ThreadPoolJob
{
public:
    PreviewJob (Browser& b, const Item& item, double r, int n)
        : ThreadPoolJob ("preview"), browser (&b), file (item.file), sound (item.sound), rate (r), latest (b.latestPreview), number (n) {}

    JobStatus runJob() override
    {
        if (latest->load() != number)
            return jobHasFinished;

        auto sample = sound.has_value() ? SoundLibrary::makePreview (sound->instrument, rate) : SampleStore::read (file, rate, 30.0);
        juce::MessageManager::callAsync ([target = browser, l = latest, n = number, sample, name = file.getFileName()]
        {
            if (target == nullptr || l->load() != n)
                return;

            if (sample != nullptr)
                target->engine.playPreview (sample, (float) target->volume.getValue());
            else if (target->onProblem)
                target->onProblem ("Datei konnte nicht gelesen werden: " + name);
        });
        return jobHasFinished;
    }

private:
    const juce::WeakReference<Browser> browser;
    const juce::File file;
    const std::optional<NamedSound> sound;
    const double rate;
    const std::shared_ptr<std::atomic<int>> latest;
    const int number;
};

//==============================================================================
const Browser::Dragged* Browser::getDragged (const juce::DragAndDropTarget::SourceDetails& details)
{
    return dynamic_cast<const Dragged*> (details.description.getObject());
}

Browser::Browser (Session& s, PlaybackEngine& e, juce::PropertiesFile& p, juce::File soundFolder)
    : session (s), engine (e), settings (p), library (std::move (soundFolder)), list (std::make_unique<List> (static_cast<juce::ListBoxModel*> (this)))
{
    setWantsKeyboardFocus (true); // otherwise a click hands the keys to the search box
    if (const auto xml = settings.getXmlValue ("browser"))
    {
        for (const auto* child : xml->getChildIterator())
        {
            if (child->hasTagName ("FOLDER") && juce::File::isAbsolutePath (child->getStringAttribute ("path")))
                folders.push_back (juce::File (child->getStringAttribute ("path")));
            else if (child->hasTagName ("STAR"))
                favourites.addIfNotAlreadyThere (child->getStringAttribute ("key"));
        }
    }

    for (auto* button : { &filesButton, &soundsButton })
    {
        button->setClickingTogglesState (true);
        button->setRadioGroupId (1);
        button->onClick = [this, button]
        {
            if (button->getToggleState())
            {
                settings.setValue ("browserSounds", soundsButton.getToggleState());
                resized();
                refresh();
            }
        };
    }

    filesButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    soundsButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    (settings.getBoolValue ("browserSounds", true) ? soundsButton : filesButton).setToggleState (true, juce::dontSendNotification);

    starButton.setButtonText ("Favoriten");
    starButton.setTooltip ("Nur Favoriten anzeigen");
    starButton.setClickingTogglesState (true);
    starButton.onClick = [this] { refresh(); };
    folderButton.setTooltip (utf8 ("Sample-Ordner hinzufügen. Dateien werden nicht verschoben"));
    folderButton.onClick = [this] { addFolder(); };
    saveButton.setTooltip (utf8 ("Kit oder Sound der ausgewählten Spur in der Bibliothek speichern"));
    saveButton.onClick = [this] { saveSound(); };
    listenButton.setTooltip (utf8 ("Automatisch vorhören"));
    listenButton.setClickingTogglesState (true);
    listenButton.setToggleState (settings.getBoolValue ("browserListen", true), juce::dontSendNotification);
    listenButton.onClick = [this]
    {
        settings.setValue ("browserListen", listenButton.getToggleState());

        if (! listenButton.getToggleState())
            stopPreview();
    };

    volume.setRange (-40.0, 0.0, 0.1);
    volume.setSkewFactorFromMidPoint (-12.0);
    volume.setValue (settings.getDoubleValue ("browserVolume", -6.0), juce::dontSendNotification);
    volume.setDoubleClickReturnValue (true, -6.0);
    volume.setTooltip (utf8 ("Lautstärke beim Vorhören"));
    volume.onDragEnd = [this] { settings.setValue ("browserVolume", volume.getValue()); };
    volume.setScrollWheelEnabled (false);

    search.setTextToShowWhenEmpty ("Suchen", Colours::dim);
    search.setFont (juce::FontOptions (15.0f));
    search.setIndents (8, 5);
    search.setSelectAllWhenFocused (true);
    search.onTextChange = [this] { refresh(); };
    search.onEscapeKey = [this]
    {
        if (search.isEmpty())
            list->grabKeyboardFocus();

        search.clear();
        refresh();
    };
    search.onReturnKey = [this]
    {
        list->grabKeyboardFocus();
        list->selectRow (0);
    };

    list->setRowHeight (rowHeight);
    list->setOutlineThickness (0);

    for (auto* component : std::initializer_list<juce::Component*> { &filesButton, &soundsButton, &starButton, &folderButton, &saveButton, &listenButton, &volume })
        component->setWantsKeyboardFocus (false);

    for (auto* component : std::initializer_list<juce::Component*> { &filesButton, &soundsButton, &starButton, &folderButton, &saveButton, &listenButton, &volume, &search, list.get() })
        addAndMakeVisible (component);
}

Browser::~Browser()
{
    ++*latestPreview;
    pool.removeAllJobs (true, 20000);
    list->setModel (nullptr);
}

void Browser::visibilityChanged()
{
    if (isVisible())
        refresh();
    else
        stopPreview();
}

void Browser::saveSettings()
{
    juce::XmlElement xml ("BROWSER");

    for (const auto& folder : folders)
        xml.createNewChildElement ("FOLDER")->setAttribute ("path", folder.getFullPathName());

    for (const auto& key : favourites)
        xml.createNewChildElement ("STAR")->setAttribute ("key", key);

    settings.setValue ("browser", &xml);
    settings.saveIfNeeded();
}

//==============================================================================
void Browser::refresh()
{
    if (! isVisible())
        return;

    const auto keyOf = [this] (int row) { return juce::isPositiveAndBelow (row, (int) items.size()) ? items[(size_t) row].key : juce::String(); };
    const auto selected = keyOf (list->getSelectedRow());
    items.clear();

    if (soundsButton.getToggleState())
        addSounds();
    else
        addFiles();

    const juce::ScopedValueSetter<bool> quiet (muted, true);
    list->updateContent();
    list->deselectAllRows();

    for (int row = 0; row < (int) items.size(); ++row)
        if (selected.isNotEmpty() && keyOf (row) == selected)
            list->selectRow (row);

    list->repaint();
    repaint();
}

void Browser::addSounds()
{
    auto words = juce::StringArray::fromTokens (search.getText(), " ", "");
    words.removeEmptyStrings();

    for (auto& sound : library.getSounds())
    {
        Item item;
        item.kind = Item::Kind::sound;
        item.name = sound.name;
        item.detail = (sound.file != juce::File() ? "Eigen, " : "") + juce::String (sound.getKind());
        item.key = sound.getKey();
        item.file = sound.file;
        const auto text = item.name + " " + item.detail;

        if ((starButton.getToggleState() && ! favourites.contains (item.key))
             || std::any_of (words.begin(), words.end(), [&] (const auto& word) { return ! text.containsIgnoreCase (word); }))
            continue;

        item.sound = std::move (sound);
        items.push_back (std::move (item));
    }
}

void Browser::addFiles()
{
    const auto add = [this] (Item::Kind kind, const juce::File& file, const juce::String& name, const juce::String& detail = {})
    {
        Item item;
        item.kind = kind;
        item.file = file;
        item.name = name;
        item.detail = detail;
        item.key = kind == Item::Kind::up ? juce::String() : "file:" + file.getFullPathName();
        items.push_back (std::move (item));
    };
    const auto text = search.getText().trim();

    if (starButton.getToggleState())
    {
        auto words = juce::StringArray::fromTokens (text, " ", "");
        words.removeEmptyStrings();

        for (const auto& key : favourites)
        {
            if (! key.startsWith ("file:"))
                continue;

            const juce::File file (key.fromFirstOccurrenceOf (":", false, false));

            if (file.exists() && std::all_of (words.begin(), words.end(), [&] (const auto& word) { return file.getFullPathName().containsIgnoreCase (word); }))
                add (file.isDirectory() ? Item::Kind::folder : Item::Kind::file, file, file.getFileName(), file.getParentDirectory().getFileName());
        }

        std::stable_sort (items.begin(), items.end(), [] (const auto& a, const auto& b) { return a.name.compareNatural (b.name) < 0; });
        return;
    }

    if (text.isNotEmpty())
    {
        // Folders are only read once somebody searches: that can take a while.
        if (! std::exchange (scanned, true))
            index.scan (folders);

        for (const auto& file : index.find (text, maxResults))
            add (Item::Kind::file, file, file.getFileName(), file.getParentDirectory().getFileName());

        if (index.isScanning())
            startTimer (400);

        return;
    }

    if (current == juce::File() || ! current.isDirectory())
    {
        current = juce::File();

        for (const auto& folder : folders)
            add (Item::Kind::folder, folder, folder.getFileName().isEmpty() ? folder.getFullPathName() : folder.getFileName(), folder.isDirectory() ? "" : "fehlt");

        return;
    }

    add (Item::Kind::up, current, current.getFileName());

    for (const bool wantsFolders : { true, false })
    {
        auto found = current.findChildFiles ((wantsFolders ? juce::File::findDirectories : juce::File::findFiles) | juce::File::ignoreHiddenFiles, false);
        std::sort (found.begin(), found.end(), [] (const auto& a, const auto& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });

        for (const auto& file : found)
            if (wantsFolders || SampleIndex::isSample (file) || SampleIndex::isMidi (file))
                add (wantsFolders ? Item::Kind::folder : Item::Kind::file, file, file.getFileName());
    }
}

void Browser::timerCallback()
{
    if (! index.isScanning())
        stopTimer();

    refresh();
}

//==============================================================================
int Browser::getNumRows()   { return (int) items.size(); }

void Browser::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) items.size()))
        return;

    const auto& item = items[(size_t) row];
    auto area = juce::Rectangle<int> (width, height);

    if (selected)
    {
        g.setColour (Colours::clip);
        g.fillRect (area);
    }

    const auto starArea = area.removeFromRight (starWidth);
    const bool isFolder = item.kind == Item::Kind::folder;

    if (item.kind != Item::Kind::up)
    {
        const auto star = getStar (starArea.toFloat().withSizeKeepingCentre (13.0f, 13.0f));
        const bool marked = favourites.contains (item.key);
        g.setColour (marked ? Colours::text : Colours::outline.withAlpha (0.6f));

        if (marked)
            g.fillPath (star);
        else
            g.strokePath (star, juce::PathStrokeType (1.0f));
    }

    auto icon = area.removeFromLeft (22).toFloat().withSizeKeepingCentre (10.0f, 8.0f);

    if (isFolder || item.kind == Item::Kind::up)
    {
        juce::Path arrow;

        if (isFolder)
            arrow.addTriangle (icon.getX() + 2, icon.getY(), icon.getX() + 2, icon.getBottom(), icon.getX() + 7, icon.getCentreY());
        else
            arrow.addTriangle (icon.getX() + 7, icon.getY(), icon.getX() + 7, icon.getBottom(), icon.getX() + 2, icon.getCentreY());

        g.setColour (Colours::dim);
        g.fillPath (arrow);
    }

    g.setFont (juce::FontOptions (12.0f));

    if (item.detail.isNotEmpty())
    {
        g.setColour (Colours::dim);
        const int needed = juce::jmin (90, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), item.detail) + 6);
        g.drawText (item.detail, area.removeFromRight (needed), juce::Justification::centredRight);
    }

    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (14.0f, isFolder || item.kind == Item::Kind::up ? juce::Font::bold : juce::Font::plain));
    g.drawText (item.name, area, juce::Justification::centredLeft);
}

juce::String Browser::getTooltipForRow (int row)
{
    return juce::isPositiveAndBelow (row, (int) items.size()) ? items[(size_t) row].file.getFullPathName() : juce::String();
}

void Browser::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (row, (int) items.size()))
        return;

    const auto kind = items[(size_t) row].kind;

    if (e.mods.isPopupMenu())
        showMenu (row);
    else if (e.x >= list->getVisibleRowWidth() - starWidth && kind != Item::Kind::up)
        toggleFavourite (row);
    else if (kind == Item::Kind::folder || kind == Item::Kind::up)
        open (row);
    else if (e.getNumberOfClicks() == 1)
        preview (row); // clicking the same one again plays it again
}

void Browser::listBoxItemDoubleClicked (int row, const juce::MouseEvent& e)
{
    if (juce::isPositiveAndBelow (row, (int) items.size()) && e.x < list->getVisibleRowWidth() - starWidth
         && (items[(size_t) row].kind == Item::Kind::file || items[(size_t) row].kind == Item::Kind::sound))
        open (row);
}

void Browser::selectedRowsChanged (int row)
{
    // With the mouse, the click plays it.
    if (! muted && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        preview (row);
}

void Browser::returnKeyPressed (int row)    { open (row); }

juce::var Browser::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    if (rows.isEmpty() || ! juce::isPositiveAndBelow (rows[0], (int) items.size()) || session.isRecording())
        return {};

    const auto& item = items[(size_t) rows[0]];

    if (item.kind != Item::Kind::file && item.kind != Item::Kind::sound)
        return {};

    auto* dragged = new Dragged();
    dragged->sound = item.sound;

    if (! item.sound.has_value())
        dragged->file = item.file;

    return dragged;
}

void Browser::open (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) items.size()))
        return;

    const auto item = items[(size_t) row]; // the list may change underneath

    if (item.kind == Item::Kind::folder || item.kind == Item::Kind::up)
    {
        const bool isRoot = std::find (folders.begin(), folders.end(), item.file) != folders.end();
        current = item.kind == Item::Kind::folder ? item.file : isRoot ? juce::File() : item.file.getParentDirectory();
        search.setText ({}, false);
        starButton.setToggleState (false, juce::dontSendNotification);

        {
            const juce::ScopedValueSetter<bool> quiet (muted, true);
            list->deselectAllRows();
        }

        refresh();
        list->scrollToEnsureRowIsOnscreen (0);
        return;
    }

    stopPreview();

    if (item.kind == Item::Kind::sound && onUseSound)
        onUseSound (*item.sound);
    else if (item.kind == Item::Kind::file && onUseFile)
        onUseFile (item.file);
}

void Browser::toggleFavourite (int row)
{
    const auto key = items[(size_t) row].key;

    if (favourites.contains (key))
        favourites.removeString (key);
    else
        favourites.add (key);

    saveSettings();
    refresh();
}

void Browser::showMenu (int row)
{
    const auto item = items[(size_t) row];
    juce::PopupMenu menu;

    if (item.kind == Item::Kind::up)
        return;

    if (item.kind != Item::Kind::folder)
        menu.addItem (utf8 ("In Song einfügen"), [this, row] { open (row); });

    menu.addItem (utf8 (favourites.contains (item.key) ? "Aus Favoriten entfernen" : "Zu Favoriten hinzufügen"), [this, row, key = item.key]
    {
        if (juce::isPositiveAndBelow (row, (int) items.size()) && items[(size_t) row].key == key)
            toggleFavourite (row);
    });

    if (item.kind == Item::Kind::folder && std::find (folders.begin(), folders.end(), item.file) != folders.end())
        menu.addItem ("Aus Bibliothek entfernen (Dateien bleiben erhalten)", [this, file = item.file] { removeFolder (file); });

    if (item.file != juce::File())
        menu.addItem ("Im Explorer anzeigen", [file = item.file] { file.revealToUser(); });

    if (item.kind == Item::Kind::sound && item.file != juce::File())
        menu.addItem ("In den Papierkorb verschieben", [this, file = item.file]
        {
            if (! file.moveToTrash() && onProblem)
                onProblem (utf8 ("Vorgang fehlgeschlagen: ") + file.getFullPathName());

            refresh();
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
}

//==============================================================================
void Browser::addFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Sample-Ordner", current != juce::File() ? current : juce::File::getSpecialLocation (juce::File::userMusicDirectory));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& c)
    {
        const auto folder = c.getResult();

        if (folder == juce::File() || ! folder.isDirectory() || std::find (folders.begin(), folders.end(), folder) != folders.end())
            return;

        auto changed = folders;
        changed.push_back (folder);
        current = folder;
        setFolders (std::move (changed));
    });
}

void Browser::removeFolder (const juce::File& folder)
{
    auto changed = folders;
    std::erase (changed, folder);
    current = juce::File();
    setFolders (std::move (changed));
}

void Browser::setFolders (std::vector<juce::File> changed)
{
    folders = std::move (changed);
    saveSettings();

    if (scanned)
        index.scan (folders);

    refresh();
}

void Browser::saveSound()
{
    const auto* sound = getCurrentSound ? getCurrentSound() : nullptr;

    if (sound == nullptr)
    {
        if (onProblem)
            onProblem (utf8 ("Bitte zuerst eine Drum-, Synth- oder Sampler-Spur auswählen."));

        return;
    }

    auto* window = new juce::AlertWindow ("Sound speichern", utf8 ("Name:"), juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", "Mein Sound");
    window->addButton ("Speichern", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Abbrechen", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::WeakReference<Browser> (this), window, instrument = *sound] (int result)
    {
        if (result == 0 || safe == nullptr)
            return;

        NamedSound saved;

        if (const auto done = safe->library.save (window->getTextEditorContents ("name"), instrument, saved); done.failed())
        {
            if (safe->onProblem)
                safe->onProblem (done.getErrorMessage());

            return;
        }

        safe->soundsButton.setToggleState (true, juce::dontSendNotification);
        safe->starButton.setToggleState (false, juce::dontSendNotification);
        safe->search.setText ({}, false);
        safe->resized();
        safe->refresh();
    }), true);
}

//==============================================================================
void Browser::preview (int row)
{
    stopPreview();

    if (! listenButton.getToggleState() || session.isRecording() || ! juce::isPositiveAndBelow (row, (int) items.size()))
        return;

    const auto& item = items[(size_t) row];

    if ((item.kind != Item::Kind::file && item.kind != Item::Kind::sound) || SampleIndex::isMidi (item.file))
        return;

    pool.addJob (new PreviewJob (*this, item, engine.getSampleRate(), latestPreview->load()), true);
}

void Browser::stopPreview()
{
    ++*latestPreview;
    engine.playPreview (nullptr);
}

//==============================================================================
void Browser::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);

    if (! items.empty())
        return;

    const bool sounds = soundsButton.getToggleState();
    const char* text = starButton.getToggleState() ? "Keine Favoriten vorhanden. Einträge über das Sternsymbol hinzufügen."
                     : ! sounds && folders.empty() ? "Keine Samples vorhanden. Über + Ordner einen Sample-Ordner hinzufügen."
                     : index.isScanning()          ? "Ordner werden eingelesen ..."
                                                   : "Keine Treffer.";
    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (13.0f));
    g.drawFittedText (utf8 (text), list->getBounds().reduced (16).withHeight (60), juce::Justification::centredTop, 3);
}

void Browser::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    auto top = area.removeFromTop (24);
    starButton.setBounds (top.removeFromRight (82));
    top.removeFromRight (6);
    filesButton.setBounds (top.removeFromLeft (top.getWidth() / 2));
    soundsButton.setBounds (top);
    area.removeFromTop (6);
    search.setBounds (area.removeFromTop (26));
    area.removeFromTop (6);

    auto bottom = area.removeFromBottom (24);
    const bool sounds = soundsButton.getToggleState();
    folderButton.setVisible (! sounds);
    saveButton.setVisible (sounds);
    (sounds ? saveButton : folderButton).setBounds (bottom.removeFromLeft (104));
    bottom.removeFromLeft (6);
    listenButton.setBounds (bottom.removeFromLeft (78));
    bottom.removeFromLeft (2);
    volume.setBounds (bottom);
    area.removeFromBottom (6);
    list->setBounds (area);
}
