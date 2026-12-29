#include "Browser.h"

#include <algorithm>
#include <array>

namespace
{
constexpr std::array<int, 5> tempoLimits { 90, 110, 130, 150, 170 };
constexpr int starWidth = 26, rowHeight = 22, maxResults = 1000;

juce::Path getStar (juce::Rectangle<float> area)
{
    juce::Path star;
    star.addStar (area.getCentre(), 5, area.getWidth() * 0.22f, area.getWidth() * 0.5f);
    return star;
}

/** One level of folders, and those below it. True if something in it is ticked. */
bool addFolderTo (juce::PopupMenu& menu, const std::vector<NamedSound>& sounds, size_t& next, const juce::String& path,
                  const std::function<bool (const NamedSound&)>& isTicked, const std::function<void (const NamedSound&)>& onPick)
{
    bool any = false;

    while (next < sounds.size())
    {
        const auto& sound = sounds[next];
        const auto folder = sound.getFolder() + "/";

        if (! folder.startsWith (path))
            break;

        if (folder == path)
        {
            const bool ticked = isTicked != nullptr && isTicked (sound);
            any = any || ticked;
            menu.addItem (sound.name, true, ticked, [onPick, sound] { onPick (sound); });
            ++next;
            continue;
        }

        juce::PopupMenu below;
        const auto name = folder.substring (path.length()).upToFirstOccurrenceOf ("/", false, false);
        const bool ticked = addFolderTo (below, sounds, next, path + name + "/", isTicked, onPick);
        any = any || ticked;
        menu.addSubMenu (name, below, true, nullptr, ticked);
    }

    return any;
}
}

void addSoundsTo (juce::PopupMenu& menu, const std::vector<NamedSound>& sounds, const std::function<bool (const NamedSound&)>& isTicked,
                  const std::function<void (const NamedSound&)>& onPick)
{
    size_t next = 0;
    addFolderTo (menu, sounds, next, {}, isTicked, onPick);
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
        : ThreadPoolJob ("preview"), browser (&b), file (item.file), sound (item.sound), midi (item.midi), info (item.info), usualBpm (b.session.getSong().bpm), rate (r), latest (b.latestPreview), number (n) {}

    JobStatus runJob() override
    {
        if (latest->load() != number)
            return jobHasFinished;

        auto sample = sound.has_value()                              ? SoundLibrary::makePreview (sound->instrument, rate)
                    : midi != nullptr || SampleIndex::isMidi (file) ? playMidi()
                                                                    : SampleStore::read (file, rate, 30.0);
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
    Sample playMidi() const
    {
        if (midi != nullptr)
            return SoundLibrary::makePreview (midi->content, rate, usualBpm);

        MidiFiles::Content content;

        if (MidiFiles::read (file, content).failed())
            return {};

        MidiFiles::chooseSounds (content, info);

        if (info.bpm > 0.0)
            content.bpm = info.bpm; // many files just say 120

        return SoundLibrary::makePreview (content, rate, usualBpm);
    }

    const juce::WeakReference<Browser> browser;
    const juce::File file;
    const std::optional<NamedSound> sound;
    const FactoryMidi* const midi;
    const LoopInfo info;
    const double usualBpm;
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
                {
                // "Kit:Hart", but not files and own sounds
                const auto key = child->getStringAttribute ("key");
                const auto kind = key.upToFirstOccurrenceOf (":", true, false);
                favourites.addIfNotAlreadyThere (kind == "file:" || kind == "own:" ? key : kind + Instrument::getCurrentName (key.substring (kind.length())));
            }
        }
    }

    for (auto* button : { &instrumentsButton, &synthsButton, &drumsButton, &oneShotsButton, &filesButton, &midiButton, &presetsButton })
    {
        button->setClickingTogglesState (true);
        button->setRadioGroupId (1);
        button->onClick = [this, button]
        {
            if (button->getToggleState())
            {
                openSounds.clear();
                settings.setValue ("browserPage", (int) getPage());
                resized();
                refresh();
            }
        };
    }

    const auto page = (Page) juce::jlimit (0, 6, settings.getIntValue ("browserPage", (int) Page::instruments));
    auto* activeButton = page == Page::instruments ? &instrumentsButton
                       : page == Page::synthesizers ? &synthsButton
                       : page == Page::drums ? &drumsButton
                       : page == Page::oneShots ? &oneShotsButton
                       : page == Page::samples ? &filesButton
                       : page == Page::midi ? &midiButton
                       : &presetsButton;
    activeButton->setToggleState (true, juce::dontSendNotification);

    collapseButton.setTooltip ("Browser einklappen (F8)");
    collapseButton.onClick = [this] { if (onCollapse) onCollapse(); };

    categoryBox.addItem ("Art", 1);

    for (int i = 1; i < LoopInfo::numCategories; ++i)
        categoryBox.addItem (LoopInfo::getCategoryName ((LoopInfo::Category) i), i + 1);

    keyBox.addItem ("Tonart", 1);
    keyBox.addItem ("Passend zum Song", 2);

    for (const bool minor : { true, false })
    {
        keyBox.addSeparator();

        for (int root = 0; root < 12; ++root)
            keyBox.addItem (juce::String (LoopInfo::getNoteName (root)) + (minor ? "-Moll" : "-Dur") + (root == 11 ? minor ? " (Bm)" : " (B)" : ""), 3 + root + (minor ? 0 : 12));
    }

    tempoBox.addItem ("Tempo", 1);
    tempoBox.addItem ("Passend zum Song", 2);
    tempoBox.addSeparator();

    for (int i = 0; i < (int) tempoLimits.size(); ++i)
        tempoBox.addItem (i == 0 ? utf8 ("unter ") + juce::String (tempoLimits[0]) + " BPM"
                              : juce::String (tempoLimits[(size_t) i - 1]) + " bis " + juce::String (tempoLimits[(size_t) i] - 1) + " BPM", 3 + i);

    tempoBox.addItem ("ab " + juce::String (tempoLimits.back()) + " BPM", 3 + (int) tempoLimits.size());
    categoryBox.setTooltip ("Nach Art filtern");
    keyBox.setTooltip (utf8 ("Nach Tonart filtern. Passend zum Song: Tonart des Songs und ihre Paralleltonart, Drums passen immer"));
    tempoBox.setTooltip (utf8 ("Nach Tempo filtern. Passend zum Song: bis 5 % Abweichung, auch halbes und doppeltes Tempo"));

    for (auto* box : { &categoryBox, &keyBox, &tempoBox })
    {
        box->setSelectedId (1, juce::dontSendNotification);
        box->onChange = [this]
        {
            refresh();
            list->scrollToEnsureRowIsOnscreen (0);
        };
    }

    starButton.setButtonText ("Favoriten");
    starButton.setTooltip ("Nur Favoriten anzeigen");
    starButton.setClickingTogglesState (true);
    starButton.onClick = [this] { refresh(); };
    folderButton.setTooltip (utf8 ("Ordner mit Samples oder MIDI-Dateien hinzufügen. Dateien werden nicht verschoben"));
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

    for (auto* component : std::initializer_list<juce::Component*> { &instrumentsButton, &synthsButton, &drumsButton, &oneShotsButton, &filesButton, &midiButton, &presetsButton, &categoryBox, &keyBox, &tempoBox, &starButton, &collapseButton, &folderButton, &saveButton, &listenButton, &volume })
        component->setWantsKeyboardFocus (false);

    for (auto* component : std::initializer_list<juce::Component*> { &instrumentsButton, &synthsButton, &drumsButton, &oneShotsButton, &filesButton, &midiButton, &presetsButton, &categoryBox, &keyBox, &tempoBox, &starButton, &collapseButton, &folderButton, &saveButton, &listenButton, &volume, &search, list.get() })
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
    groups.clear();

    const auto& song = session.getSong();
    shownSong = { song.scaleRoot, song.scale, song.bpm };

    switch (getPage())
    {
        case Page::samples:      addFiles(); break;
        case Page::midi:         addMidi(); break;
        case Page::instruments:
        case Page::synthesizers:
        case Page::drums:
        case Page::oneShots:
        case Page::presets:      addSounds (getPage()); break;
    }

    const juce::ScopedValueSetter<bool> quiet (muted, true);
    list->updateContent();
    list->deselectAllRows();

    for (int row = 0; row < (int) items.size(); ++row)
        if (selected.isNotEmpty() && keyOf (row) == selected)
            list->selectRow (row);

    list->repaint();
    repaint();
}

void Browser::songChanged()
{
    const auto& song = session.getSong();

    if ((keyBox.getSelectedId() == 2 || tempoBox.getSelectedId() == 2) && ! isSoundPage() && shownSong != std::tuple (song.scaleRoot, song.scale, song.bpm))
        refresh();
}

Browser::Page Browser::getPage() const
{
    if (instrumentsButton.getToggleState()) return Page::instruments;
    if (synthsButton.getToggleState())      return Page::synthesizers;
    if (drumsButton.getToggleState())       return Page::drums;
    if (oneShotsButton.getToggleState())    return Page::oneShots;
    if (midiButton.getToggleState())        return Page::midi;
    if (presetsButton.getToggleState())     return Page::presets;
    return Page::samples;
}

bool Browser::isSoundPage() const noexcept
{
    const auto p = getPage();
    return p != Page::samples && p != Page::midi;
}

std::optional<std::pair<int, bool>> Browser::getSongKey() const
{
    const auto& song = session.getSong();

    if (song.scale <= 0)
        return {};

    // The third tells
    return std::pair (song.scaleRoot, ! NoteTools::isInScale (song.scaleRoot + 4, song.scaleRoot, song.scale));
}

LoopFilter Browser::getFilter() const
{
    LoopFilter filter;

    if (const int id = categoryBox.getSelectedId(); id > 1)
        filter.category = (LoopInfo::Category) (id - 1);

    if (const int id = keyBox.getSelectedId(); id > 2)
    {
        filter.root = (id - 3) % 12;
        filter.minor = id < 15;
    }
    else if (const auto songKey = getSongKey(); id == 2 && songKey.has_value())
    {
        std::tie (filter.root, filter.minor) = *songKey;
        filter.relatives = true;
    }

    if (const int id = tempoBox.getSelectedId(); id > 2)
    {
        const auto i = (size_t) id - 3;
        filter.lowestBpm = i == 0 ? 1.0 : tempoLimits[i - 1] - 0.5;
        filter.highestBpm = i < tempoLimits.size() ? tempoLimits[i] - 0.5 : 1000.0;
    }
    else if (id == 2)
    {
        filter.lowestBpm = session.getSong().bpm * 0.95;
        filter.highestBpm = session.getSong().bpm * 1.05;
        filter.halfAndDouble = true;
    }

    return filter;
}

juce::String Browser::getPathInFolders (const juce::File& file) const
{
    const juce::File* root = nullptr; // the outermost one, like the index

    for (const auto& folder : folders)
        if (file.isAChildOf (folder) && (root == nullptr || root->isAChildOf (folder)))
            root = &folder;

    return root != nullptr ? file.getRelativePathFrom (*root) : file.getFileName();
}

void Browser::startScan()
{
    // Folders are only read once somebody searches: that can take a while.
    if (! std::exchange (scanned, true))
        index.scan (folders);

    if (index.isScanning())
        startTimer (400);
}

bool Browser::isFlat() const
{
    return starButton.getToggleState() || search.getText().trim().isNotEmpty() || (! isSoundPage() && getFilter().isActive());
}

bool Browser::isInOpenFolder (const juce::String& folder)
{
    const auto& open = getPage() == Page::midi ? openMidi : openSounds;

    if (folder == open)
        return true;

    if (open.isEmpty() || folder.startsWith (open + "/"))
        ++groups[(open.isEmpty() ? folder : folder.substring (open.length() + 1)).upToFirstOccurrenceOf ("/", false, false)];

    return false;
}

/** The way back and the folders, in front of what is in the open one. */
void Browser::addGroups()
{
    const auto& open = getPage() == Page::midi ? openMidi : openSounds;
    std::vector<Item> found;

    for (const auto& [name, number] : groups)
    {
        Item item;
        item.kind = Item::Kind::folder;
        item.name = name;
        item.detail = juce::String (number);
        item.folder = open.isEmpty() ? name : open + "/" + name;
        found.push_back (std::move (item));
    }

    std::sort (found.begin(), found.end(), [] (const auto& a, const auto& b) { return SoundLibrary::compareFolders (a.name, b.name) < 0; });

    if (open.isNotEmpty())
    {
        Item up;
        up.kind = Item::Kind::up;
        up.name = open.fromLastOccurrenceOf ("/", false, false);
        up.folder = open.contains ("/") ? open.upToLastOccurrenceOf ("/", false, false) : juce::String();
        found.insert (found.begin(), std::move (up));
    }

    std::stable_sort (items.begin(), items.end(), [] (const auto& a, const auto& b) { return a.name.compareNatural (b.name) < 0; });
    items.insert (items.begin(), std::make_move_iterator (found.begin()), std::make_move_iterator (found.end()));
}

void Browser::addMidi()
{
    startScan();
    const auto filter = getFilter();
    const bool onlyFavourites = starButton.getToggleState(), flat = isFlat();
    auto words = juce::StringArray::fromTokens (search.getText(), " ", "");
    words.removeEmptyStrings();

    for (const auto& match : index.search (search.getText(), filter, true, onlyFavourites || ! flat ? SampleIndex::maxFiles : maxResults))
    {
        if (! flat && ! isInOpenFolder (SoundLibrary::getMidiFolder (match.info)))
            continue;

        Item item;
        item.file = match.file;
        item.key = "file:" + match.file.getFullPathName();

        if (onlyFavourites && ! favourites.contains (item.key))
            continue;

        item.name = match.file.getFileNameWithoutExtension();
        item.info = match.info;
        item.detail = match.info.getText();
        items.push_back (std::move (item));
    }

    for (const auto& midi : FactoryMidi::getAll())
    {
        if (! filter.matches (midi.info) || (onlyFavourites && ! favourites.contains (midi.getKey()))
             || std::any_of (words.begin(), words.end(), [&] (const auto& word) { return ! midi.name.containsIgnoreCase (word); })
             || (! flat && ! isInOpenFolder (SoundLibrary::getMidiFolder (midi.info))))
            continue;

        Item item;
        item.kind = Item::Kind::midi;
        item.name = midi.name;
        item.key = midi.getKey();
        item.midi = &midi;
        item.info = midi.info;
        item.detail = midi.info.getText();
        items.push_back (std::move (item));
    }

    if (! flat && ! folders.empty())
        addGroups();
}

void Browser::addSounds (Page page)
{
    auto words = juce::StringArray::fromTokens (search.getText(), " ", "");
    words.removeEmptyStrings();
    const bool flat = isFlat() || page == Page::instruments || page == Page::synthesizers || page == Page::presets;

    for (auto& sound : library.getSounds())
    {
        const juce::String kind (sound.getKind());
        const bool isUserPreset = sound.file != juce::File();

        const bool matchesPage = page == Page::instruments ? (! isUserPreset && kind == "Instrument")
                               : page == Page::synthesizers ? (! isUserPreset && kind == "Synth")
                               : page == Page::drums ? (! isUserPreset && (kind == "Kit" || kind == "Drum"))
                               : page == Page::oneShots ? (! isUserPreset && kind == "One-Shot")
                               : page == Page::presets ? isUserPreset
                               : false;

        if (! matchesPage)
            continue;

        const auto folder = sound.getFolder();

        if (! flat && ! isInOpenFolder (folder))
            continue;

        Item item;
        item.kind = Item::Kind::sound;
        item.name = sound.name;
        item.detail = flat ? folder.fromLastOccurrenceOf ("/", false, false) : kind == "Drum" ? juce::String ("One-Shot") : kind;
        item.key = sound.getKey();
        item.file = sound.file;
        const auto text = item.name + " " + folder + " " + kind;

        if ((starButton.getToggleState() && ! favourites.contains (item.key))
             || std::any_of (words.begin(), words.end(), [&] (const auto& word) { return ! text.containsIgnoreCase (word); }))
            continue;

        item.sound = std::move (sound);
        items.push_back (std::move (item));
    }

    if (! flat)
        addGroups();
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

        if (kind == Item::Kind::file)
        {
            item.info = LoopInfo::fromPath (getPathInFolders (file));

            if (const auto known = item.info.getText(); known.isNotEmpty())
                item.detail = known;
        }

        items.push_back (std::move (item));
    };
    const auto text = search.getText().trim();
    const auto filter = getFilter();

    if (starButton.getToggleState())
    {
        auto words = juce::StringArray::fromTokens (text, " ", "");
        words.removeEmptyStrings();

        for (const auto& key : favourites)
        {
            if (! key.startsWith ("file:"))
                continue;

            const juce::File file (key.fromFirstOccurrenceOf (":", false, false));

            if (file.exists() && ! SampleIndex::isMidi (file) && (! filter.isActive() || (! file.isDirectory() && filter.matches (LoopInfo::fromPath (getPathInFolders (file)))))
                 && std::all_of (words.begin(), words.end(), [&] (const auto& word) { return file.getFullPathName().containsIgnoreCase (word); }))
                add (file.isDirectory() ? Item::Kind::folder : Item::Kind::file, file, file.getFileName(), file.getParentDirectory().getFileName());
        }

        std::stable_sort (items.begin(), items.end(), [] (const auto& a, const auto& b) { return a.name.compareNatural (b.name) < 0; });
        return;
    }

    if (text.isNotEmpty() || filter.isActive())
    {
        startScan();

        for (const auto& match : index.search (text, filter, false, maxResults))
            add (Item::Kind::file, match.file, match.file.getFileName(), match.file.getParentDirectory().getFileName());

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
            if (wantsFolders || SampleIndex::isSample (file))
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

    if (item.key.isNotEmpty())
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
    else if (e.x >= list->getVisibleRowWidth() - starWidth && items[(size_t) row].key.isNotEmpty())
        toggleFavourite (row);
    else if (kind == Item::Kind::folder || kind == Item::Kind::up)
        open (row);
    else if (e.getNumberOfClicks() == 1)
        preview (row); // clicking the same one again plays it again
}

void Browser::listBoxItemDoubleClicked (int row, const juce::MouseEvent& e)
{
    if (juce::isPositiveAndBelow (row, (int) items.size()) && e.x < list->getVisibleRowWidth() - starWidth
         && items[(size_t) row].isUsable())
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

    if (! item.isUsable())
        return {};

    auto* dragged = new Dragged();
    dragged->sound = item.sound;
    dragged->midi = item.midi;

    if (item.kind == Item::Kind::file)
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
        if (getPage() == Page::samples)
        {
            const bool isRoot = std::find (folders.begin(), folders.end(), item.file) != folders.end();
            current = item.kind == Item::Kind::folder ? item.file : isRoot ? juce::File() : item.file.getParentDirectory();
        }
        else
        {
            (getPage() == Page::midi ? openMidi : openSounds) = item.folder;
        }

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
    else if (item.midi != nullptr && onUseMidi)
        onUseMidi (item.midi->content, item.info, {});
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

    if (item.key.isEmpty())
        return;

    if (item.kind != Item::Kind::folder)
        menu.addItem (utf8 ("In Song einfügen"), [this, row] { open (row); });

    if (item.isMidi() && item.info.root >= 0)
        menu.addItem (utf8 ("In Song-Tonart einfügen"), getSongKey().has_value(), false, [this, item] { useInSongKey (item); });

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

void Browser::useInSongKey (const Item& item)
{
    MidiFiles::Content content;

    if (item.midi != nullptr)
    {
        content = item.midi->content;
    }
    else if (const auto result = MidiFiles::read (item.file, content); result.failed())
    {
        if (onProblem)
            onProblem (result.getErrorMessage());

        return;
    }

    const auto songKey = getSongKey();

    if (! songKey.has_value() || ! onUseMidi)
        return;

    MidiFiles::chooseSounds (content, item.info);

    // The shorter way, a tritone goes down.
    const int up = (LoopInfo::getFamily (songKey->first, songKey->second) - LoopInfo::getFamily (item.info.root, item.info.minor) + 12) % 12;
    MidiFiles::transpose (content, up >= 6 ? up - 12 : up);
    auto info = item.info;
    info.root = songKey->first;
    info.minor = songKey->second;
    stopPreview();
    onUseMidi (content, info, item.file);
}

//==============================================================================
void Browser::addFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Ordner mit Samples oder MIDI-Dateien", current != juce::File() ? current : juce::File::getSpecialLocation (juce::File::userMusicDirectory));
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

        safe->presetsButton.setToggleState (true, juce::sendNotificationSync);
        safe->starButton.setToggleState (false, juce::dontSendNotification);
        safe->search.setText ({}, false);
        safe->openSounds.clear();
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

    if (! item.isUsable())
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
    g.fillAll (Colours::background);
    const auto panelArea = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (DesignTokens::panel);
    g.fillRoundedRectangle (panelArea, DesignTokens::panelRadius);
    g.setColour (DesignTokens::border);
    g.drawRoundedRectangle (panelArea, DesignTokens::panelRadius, 1.0f);

    if (! items.empty())
        return;

    const bool samples = getPage() == Page::samples;
    const char* text = starButton.getToggleState() ? "Keine Favoriten vorhanden. Einträge über das Sternsymbol hinzufügen."
                     : getPage() == Page::presets ? "Keine eigenen Presets vorhanden. Sound einer Spur über \"Sound speichern\" sichern."
                     : samples && folders.empty() ? "Keine Samples vorhanden. Über + Ordner einen Sample-Ordner hinzufügen."
                     : getPage() == Page::midi && folders.empty() ? "Keine MIDI-Dateien vorhanden. Über + Ordner einen Ordner hinzufügen."
                     : index.isScanning()          ? "Ordner werden eingelesen ..."
                                                   : "Keine Treffer.";
    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (13.0f));
    g.drawFittedText (utf8 (text), list->getBounds().reduced (16).withHeight (60), juce::Justification::centredTop, 3);
}

void Browser::resized()
{
    auto area = getLocalBounds().reduced (6, 6);

    // Compact header with collapse button
    auto header = area.removeFromTop (22);
    collapseButton.setBounds (header.removeFromRight (24));
    area.removeFromTop (4);

    // Row 1: Instruments, Synthesizers, Drums, One Shots
    auto row1 = area.removeFromTop (24);
    const int w4 = (row1.getWidth() - 9) / 4;
    instrumentsButton.setBounds (row1.removeFromLeft (w4));
    row1.removeFromLeft (3);
    synthsButton.setBounds (row1.removeFromLeft (w4));
    row1.removeFromLeft (3);
    drumsButton.setBounds (row1.removeFromLeft (w4));
    row1.removeFromLeft (3);
    oneShotsButton.setBounds (row1);
    area.removeFromTop (3);

    // Row 2: Samples, MIDI, Presets, Favoriten
    auto row2 = area.removeFromTop (24);
    filesButton.setBounds (row2.removeFromLeft (w4));
    row2.removeFromLeft (3);
    midiButton.setBounds (row2.removeFromLeft (w4));
    row2.removeFromLeft (3);
    presetsButton.setBounds (row2.removeFromLeft (w4));
    row2.removeFromLeft (3);
    starButton.setBounds (row2);
    area.removeFromTop (6);

    search.setBounds (area.removeFromTop (26));

    const bool showFilters = ! isSoundPage();

    for (auto* box : { &categoryBox, &keyBox, &tempoBox })
        box->setVisible (showFilters);

    if (showFilters)
    {
        area.removeFromTop (6);
        auto row = area.removeFromTop (24);
        const int width = (row.getWidth() - 8) / 3;
        categoryBox.setBounds (row.removeFromLeft (width));
        row.removeFromLeft (4);
        keyBox.setBounds (row.removeFromLeft (width));
        row.removeFromLeft (4);
        tempoBox.setBounds (row);
    }

    area.removeFromTop (6);

    auto bottom = area.removeFromBottom (24);
    const bool sounds = isSoundPage();
    folderButton.setVisible (! sounds);
    saveButton.setVisible (sounds);
    (sounds ? saveButton : folderButton).setBounds (bottom.removeFromLeft (juce::jmin (104, bottom.getWidth() / 2)));
    bottom.removeFromLeft (6);
    listenButton.setBounds (bottom.removeFromLeft (juce::jmin (74, bottom.getWidth() * 2 / 3)));
    bottom.removeFromLeft (2);
    volume.setBounds (bottom);
    area.removeFromBottom (6);
    list->setBounds (area);
}
