#include "Browser.h"
#include "engine/OneShots.h"
#include "engine/RecordedInstruments.h"
#include "engine/StudioLibrary.h"

#include <algorithm>
#include <array>
#include <set>

namespace
{
constexpr std::array<int, 5> tempoLimits { 90, 110, 130, 150, 170 };
constexpr int starWidth = 26, rowHeight = 28, maxResults = 1000;

constexpr const char* sampleCategories[]
{
    "Kicks", "Snares", "Claps", "HiHats", "Percussion", "808s", "Bass", "FX", "Vocals", "One Shots", "Loops"
};

constexpr const char* midiCategories[]
{
    "Melodies", "Chords", "Basslines", "Drum Patterns", "Arpeggios", "User MIDI"
};

constexpr const char* instrumentCategories[]
{
    "Keyboards", "Synthesizers", "Bass", "Guitars", "Strings", "Brass",
    "Woodwinds", "Mallets", "Orchestral", "World", "Vocal", "Sampler", "Drum Instruments"
};

constexpr const char* presetCategories[]
{
    "Instrument Presets", "Synth Presets", "Drum Presets", "User Presets"
};

const char* const userFoldersGroup = "Eigene Ordner";

juce::String classifySampleCategory (const juce::String& name, const LoopInfo& info, bool isBuiltInOneShot)
{
    const auto lower = name.toLowerCase();

    if (lower.contains ("kick") || info.pad == 0)                                                           return "Kicks";
    if (lower.contains ("snare") || lower.contains ("rim") || info.pad == 1 || info.pad == 2 || info.pad == 4) return "Snares";
    if (lower.contains ("clap") || info.pad == 3)                                                           return "Claps";
    if (lower.contains ("hat") || lower.contains ("hh") || info.pad == 6 || info.pad == 8 || info.pad == 10) return "HiHats";
    if (lower.contains ("808") || info.category == LoopInfo::Category::bass808 || info.pad == 12)           return "808s";
    if (lower.contains ("perc") || lower.contains ("tom") || lower.contains ("shaker") || lower.contains ("crash")
        || lower.contains ("cymbal") || lower.contains ("bell") || info.pad == 5 || info.pad == 7 || info.pad == 9 || info.pad == 11 || info.pad == 13)
        return "Percussion";
    if (lower.contains ("vocal") || lower.contains ("vox") || info.category == LoopInfo::Category::vocals)  return "Vocals";
    if (lower.contains ("fx") || lower.contains ("riser") || lower.contains ("impact") || lower.contains ("noise")
        || info.category == LoopInfo::Category::effects || info.pad == 14 || info.pad == 15)                return "FX";
    if (lower.contains ("bass") || info.category == LoopInfo::Category::bass)                               return "Bass";
    if (lower.contains ("loop") || info.bpm > 0.0)                                                          return "Loops";

    return isBuiltInOneShot ? "One Shots" : "Loops";
}

juce::String classifyMidiCategory (const juce::String& name, const LoopInfo& info, bool isUserFile)
{
    const auto lower = name.toLowerCase();

    if (lower.contains ("arp") || lower.contains ("arpegg"))                                                return "Arpeggios";
    if (info.pad >= 0 || info.category == LoopInfo::Category::drums || lower.contains ("drum")
        || lower.contains ("hat") || lower.contains ("kick") || lower.contains ("snare") || lower.contains ("beat"))
        return "Drum Patterns";
    if (info.category == LoopInfo::Category::bass || info.category == LoopInfo::Category::bass808
        || lower.contains ("bass") || lower.contains ("808"))
        return "Basslines";
    if (info.category == LoopInfo::Category::chords || lower.contains ("chord") || lower.contains ("akkord")
        || lower.contains ("prog"))
        return "Chords";
    if (info.category == LoopInfo::Category::melody || info.category == LoopInfo::Category::keys
        || info.category == LoopInfo::Category::synth || info.category == LoopInfo::Category::guitar
        || lower.contains ("melod") || lower.contains ("lead"))
        return "Melodies";

    return isUserFile ? "User MIDI" : "Melodies";
}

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
    explicit List (juce::ListBoxModel* m) : ListBox ({}, m) {}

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
        : ThreadPoolJob ("preview"), browser (&b), file (item.file), sound (item.sound), midi (item.midi), info (item.info),
          usualBpm (b.session.getSong().bpm), rate (r), latest (b.latestPreview), number (n) {}

    JobStatus runJob() override
    {
        if (latest->load() != number)
            return jobHasFinished;

        auto sample = sound.has_value()                              ? SoundLibrary::makePreview (sound->instrument, rate)
                    : midi != nullptr || SampleIndex::isMidi (file) ? playMidi()
                    : file != juce::File()                          ? SampleStore::read (file, rate, 30.0)
                                                                    : Sample();
        juce::MessageManager::callAsync ([target = browser, l = latest, n = number, sample, name = file.getFileName()]
        {
            if (target == nullptr || l->load() != n)
                return;

            if (sample != nullptr)
                target->engine.playPreview (sample, (float) target->volume.getValue());
            else if (name.isNotEmpty() && target->onProblem)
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
            content.bpm = info.bpm;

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
    : session (s), engine (e), settings (p), library (std::move (soundFolder)),
      list (std::make_unique<List> (static_cast<juce::ListBoxModel*> (this)))
{
    setWantsKeyboardFocus (true);

    if (const auto xml = settings.getXmlValue ("browser"))
    {
        for (const auto* child : xml->getChildIterator())
        {
            if (child->hasTagName ("FOLDER") && juce::File::isAbsolutePath (child->getStringAttribute ("path")))
                folders.push_back (juce::File (child->getStringAttribute ("path")));
            else if (child->hasTagName ("STAR"))
            {
                const auto key = child->getStringAttribute ("key");
                const auto kind = key.upToFirstOccurrenceOf (":", true, false);
                favourites.addIfNotAlreadyThere (kind == "file:" || kind == "own:" || kind == "plugin:"
                                                 ? key : kind + Instrument::getCurrentName (key.substring (kind.length())));
            }
        }
    }

    for (auto* button : { &samplesButton, &midiButton, &instrumentsButton, &presetsButton })
    {
        button->setClickingTogglesState (true);
        button->setRadioGroupId (1);
        button->onClick = [this, button]
        {
            if (button->getToggleState())
            {
                settings.setValue ("browserPage", (int) getPage());
                rebuildCategoryBox();
                resized();
                refresh();
            }
        };
    }

    samplesButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    midiButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    instrumentsButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    presetsButton.setConnectedEdges (juce::Button::ConnectedOnLeft);

    const auto savedPage = (Page) juce::jlimit (0, 3, settings.getIntValue ("browserPage", (int) Page::samples));
    (savedPage == Page::midi        ? midiButton
   : savedPage == Page::instruments ? instrumentsButton
   : savedPage == Page::presets     ? presetsButton
                                    : samplesButton).setToggleState (true, juce::dontSendNotification);

    rebuildCategoryBox();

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
    categoryBox.setTooltip ("Nach Kategorie filtern");
    keyBox.setTooltip (utf8 ("Nach Tonart filtern. Passend zum Song: Tonart des Songs und ihre Paralleltonart"));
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

    starButton.setButtonText (utf8 ("★"));
    starButton.setTooltip ("Nur Favoriten anzeigen");
    starButton.setClickingTogglesState (true);
    starButton.onClick = [this] { refresh(); };

    folderButton.setTooltip (utf8 ("Ordner mit Samples oder MIDI-Dateien hinzufügen. Dateien werden nicht verschoben"));
    folderButton.onClick = [this] { addFolder(); };
    saveButton.setTooltip (utf8 ("Instrument- oder Drum-Preset der ausgewählten Spur in der Bibliothek speichern"));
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

    search.setTextToShowWhenEmpty ("Suchen (Name, Kategorie, Tags)", Colours::dim);
    search.setFont (juce::FontOptions (14.0f));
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

    for (auto* component : std::initializer_list<juce::Component*> {
             &samplesButton, &midiButton, &instrumentsButton, &presetsButton,
             &categoryBox, &keyBox, &tempoBox, &starButton, &folderButton, &saveButton, &listenButton, &volume })
        component->setWantsKeyboardFocus (false);

    for (auto* component : std::initializer_list<juce::Component*> {
             &samplesButton, &midiButton, &instrumentsButton, &presetsButton,
             &categoryBox, &keyBox, &tempoBox, &starButton, &folderButton, &saveButton, &listenButton, &volume, &search, list.get() })
        addAndMakeVisible (component);
}

Browser::~Browser()
{
    ++*latestPreview;
    pool.removeAllJobs (true, 20000);
    list->setModel (nullptr);
}

void Browser::rebuildCategoryBox()
{
    categoryBox.clear (juce::dontSendNotification);
    categoryBox.addItem ("Alle Kategorien", 1);

    int id = 2;
    switch (getPage())
    {
        case Page::samples:
            for (const auto* c : sampleCategories)
                categoryBox.addItem (c, id++);
            break;
        case Page::midi:
            for (const auto* c : midiCategories)
                categoryBox.addItem (c, id++);
            break;
        case Page::instruments:
            for (const auto* c : instrumentCategories)
                categoryBox.addItem (c, id++);
            break;
        case Page::presets:
            for (const auto* c : presetCategories)
                categoryBox.addItem (c, id++);
            break;
    }

    categoryBox.setSelectedId (1, juce::dontSendNotification);
}

void Browser::visibilityChanged()
{
    if (isVisible())
    {
        startScan();
        refresh();
    }
    else
    {
        stopPreview();
    }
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
        case Page::samples:     addSamples(); break;
        case Page::midi:        addMidi(); break;
        case Page::instruments: addInstruments(); break;
        case Page::presets:     addPresets(); break;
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
    const bool usesKeyOrTempo = getPage() == Page::samples || getPage() == Page::midi;

    if (usesKeyOrTempo && (keyBox.getSelectedId() == 2 || tempoBox.getSelectedId() == 2)
        && shownSong != std::tuple (song.scaleRoot, song.scale, song.bpm))
        refresh();
}

Browser::Page Browser::getPage() const
{
    if (midiButton.getToggleState())        return Page::midi;
    if (instrumentsButton.getToggleState()) return Page::instruments;
    if (presetsButton.getToggleState())     return Page::presets;
    return Page::samples;
}

juce::String& Browser::currentOpenFolder()
{
    switch (getPage())
    {
        case Page::samples:     return openSamples;
        case Page::midi:        return openMidi;
        case Page::instruments: return openInstruments;
        case Page::presets:     return openPresets;
    }

    return openSamples;
}

const juce::String& Browser::currentOpenFolder() const
{
    return const_cast<Browser*> (this)->currentOpenFolder();
}

std::optional<std::pair<int, bool>> Browser::getSongKey() const
{
    const auto& song = session.getSong();

    if (song.scale <= 0)
        return {};

    return std::pair (song.scaleRoot, ! NoteTools::isInScale (song.scaleRoot + 4, song.scaleRoot, song.scale));
}

LoopFilter Browser::getFilter() const
{
    LoopFilter filter;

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
    const juce::File* root = nullptr;

    for (const auto& folder : folders)
        if (file.isAChildOf (folder) && (root == nullptr || root->isAChildOf (folder)))
            root = &folder;

    return root != nullptr ? file.getRelativePathFrom (*root) : file.getFileName();
}

void Browser::startScan()
{
    if (! std::exchange (scanned, true))
        index.scan (folders);

    if (index.isScanning())
        startTimer (400);
}

bool Browser::isFlat() const
{
    const bool catSelected = categoryBox.getSelectedId() > 1;
    const bool keyTempoActive = (getPage() == Page::samples || getPage() == Page::midi) && getFilter().isActive();
    return starButton.getToggleState() || search.getText().trim().isNotEmpty() || catSelected || keyTempoActive;
}

bool Browser::isInOpenFolder (const juce::String& folder)
{
    const auto& open = currentOpenFolder();

    if (folder == open)
        return true;

    if (open.isEmpty() || folder.startsWith (open + "/"))
        ++groups[(open.isEmpty() ? folder : folder.substring (open.length() + 1)).upToFirstOccurrenceOf ("/", false, false)];

    return false;
}

void Browser::addGroups()
{
    const auto& open = currentOpenFolder();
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

    // Preserve canonical category order where defined, with Eigene Ordner / User categories cleanly sorted
    const auto rankOf = [this] (const juce::String& name) -> int
    {
        if (name == userFoldersGroup)
            return 1000;

        auto findIn = [&name] (const auto& arr) -> int
        {
            for (int i = 0; i < (int) std::size (arr); ++i)
                if (name == arr[i])
                    return i;
            return 500;
        };

        switch (getPage())
        {
            case Page::samples:     return findIn (sampleCategories);
            case Page::midi:        return findIn (midiCategories);
            case Page::instruments: return findIn (instrumentCategories);
            case Page::presets:     return findIn (presetCategories);
        }

        return 500;
    };

    std::sort (found.begin(), found.end(), [&] (const auto& a, const auto& b)
    {
        const int ra = rankOf (a.name), rb = rankOf (b.name);
        return ra != rb ? ra < rb : a.name.compareNatural (b.name) < 0;
    });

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

//==============================================================================
void Browser::addSamples()
{
    startScan();
    const auto filter = getFilter();
    const bool onlyFavs = starButton.getToggleState();
    const bool flat = isFlat();
    const auto wantedCat = categoryBox.getSelectedId() > 1 ? categoryBox.getText() : juce::String();
    auto words = juce::StringArray::fromTokens (search.getText(), " ", "");
    words.removeEmptyStrings();

    const auto matchesSearch = [&words] (const juce::String& haystack)
    {
        return std::all_of (words.begin(), words.end(), [&] (const auto& w) { return haystack.containsIgnoreCase (w); });
    };

    // Direct filesystem folder navigation when inside "Eigene Ordner"
    if (! flat && openSamples == userFoldersGroup)
    {
        Item up;
        up.kind = Item::Kind::up;
        up.name = current != juce::File() ? current.getFileName() : juce::String (userFoldersGroup);
        up.file = current;
        up.folder = {};
        items.push_back (std::move (up));

        if (current == juce::File() || ! current.isDirectory())
        {
            current = juce::File();
            auto roots = folders;
            std::sort (roots.begin(), roots.end(), [] (const auto& a, const auto& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });

            for (const auto& folder : roots)
            {
                Item item;
                item.kind = Item::Kind::folder;
                item.file = folder;
                item.name = folder.getFileName().isEmpty() ? folder.getFullPathName() : folder.getFileName();
                item.detail = folder.isDirectory() ? "" : "fehlt";
                item.key = "file:" + folder.getFullPathName();
                items.push_back (std::move (item));
            }
            return;
        }

        for (const bool wantsDirs : { true, false })
        {
            auto found = current.findChildFiles ((wantsDirs ? juce::File::findDirectories : juce::File::findFiles) | juce::File::ignoreHiddenFiles, false);
            std::sort (found.begin(), found.end(), [] (const auto& a, const auto& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });

            for (const auto& f : found)
            {
                if (! wantsDirs && ! SampleIndex::isSample (f))
                    continue;

                Item item;
                item.kind = wantsDirs ? Item::Kind::folder : Item::Kind::file;
                item.file = f;
                item.name = f.getFileName();
                item.key = "file:" + f.getFullPathName();
                item.isSample = ! wantsDirs;

                if (! wantsDirs)
                {
                    item.info = LoopInfo::fromPath (getPathInFolders (f));
                    item.detail = item.info.getText();
                }

                items.push_back (std::move (item));
            }
        }
        return;
    }

    // 1) Built-in One-Shots & single kit drums (no recorded melodic instruments, no synths, no whole kits)
    if (! filter.isActive())
    {
        for (int i = 0; i < Instrument::numOneShots; ++i)
        {
            const auto pad = OneShot::makePad (i);
            const NamedSound ns { pad.name, Instrument::makeSampler (pad), {} };
            const auto cat = classifySampleCategory (ns.name, {}, true);

            if (wantedCat.isNotEmpty() && cat != wantedCat && wantedCat != "One Shots")
                continue;

            const auto key = ns.getKey();
            if (onlyFavs && ! favourites.contains (key))
                continue;

            if (! matchesSearch (ns.name + " " + cat + " One Shots"))
                continue;

            if (! flat && ! isInOpenFolder (cat))
                continue;

            Item item;
            item.kind = Item::Kind::sound;
            item.name = ns.name;
            item.detail = flat ? cat : juce::String ("One-Shot");
            item.key = key;
            item.folder = cat;
            item.sound = ns;
            item.isSample = true;
            items.push_back (std::move (item));
        }

        for (int kit = 0; kit < Instrument::numKits; ++kit)
        {
            const auto kitName = juce::String (Instrument::getKitName (kit));
            const auto drums = Instrument::makeDrums (kit);

            for (int p = 0; p < (int) drums.pads.size(); ++p)
            {
                const auto& pad = drums.pads[(size_t) p];
                const NamedSound ns { pad.name + " " + kitName, Instrument::makeSampler (pad), {} };
                LoopInfo padInfo;
                padInfo.pad = p;
                const auto cat = classifySampleCategory (ns.name, padInfo, true);

                if (wantedCat.isNotEmpty() && cat != wantedCat && wantedCat != "One Shots")
                    continue;

                const auto key = ns.getKey();
                if (onlyFavs && ! favourites.contains (key))
                    continue;

                if (! matchesSearch (ns.name + " " + cat + " One Shots"))
                    continue;

                if (! flat && ! isInOpenFolder (cat))
                    continue;

                Item item;
                item.kind = Item::Kind::sound;
                item.name = ns.name;
                item.detail = flat ? cat : juce::String ("One-Shot");
                item.key = key;
                item.folder = cat;
                item.sound = ns;
                item.isSample = true;
                items.push_back (std::move (item));
            }
        }
    }

    // 2) Scanned filesystem audio samples
    for (const auto& match : index.search (search.getText(), filter, false, onlyFavs || ! flat ? SampleIndex::maxFiles : maxResults))
    {
        const auto name = match.file.getFileNameWithoutExtension();
        const auto cat = classifySampleCategory (name + " " + match.file.getParentDirectory().getFileName(), match.info, false);

        if (wantedCat.isNotEmpty() && cat != wantedCat)
            continue;

        const auto key = "file:" + match.file.getFullPathName();
        if (onlyFavs && ! favourites.contains (key))
            continue;

        if (! flat && ! isInOpenFolder (cat))
            continue;

        Item item;
        item.kind = Item::Kind::file;
        item.file = match.file;
        item.name = match.file.getFileName();
        item.key = key;
        item.info = match.info;
        item.folder = cat;
        item.detail = match.info.getText().isNotEmpty() ? match.info.getText() : (flat ? cat : match.file.getParentDirectory().getFileName());
        item.isSample = true;
        items.push_back (std::move (item));
    }

    // Always expose custom folders group at top level of SAMPLES
    if (! flat && openSamples.isEmpty() && ! folders.empty())
        groups[userFoldersGroup] = (int) folders.size();

    if (! flat)
        addGroups();
    else
        std::stable_sort (items.begin(), items.end(), [] (const auto& a, const auto& b) { return a.name.compareNatural (b.name) < 0; });
}

//==============================================================================
void Browser::addMidi()
{
    startScan();
    const auto filter = getFilter();
    const bool onlyFavs = starButton.getToggleState();
    const bool flat = isFlat();
    const auto wantedCat = categoryBox.getSelectedId() > 1 ? categoryBox.getText() : juce::String();
    auto words = juce::StringArray::fromTokens (search.getText(), " ", "");
    words.removeEmptyStrings();

    for (const auto& match : index.search (search.getText(), filter, true, onlyFavs || ! flat ? SampleIndex::maxFiles : maxResults))
    {
        const auto name = match.file.getFileNameWithoutExtension();
        const auto cat = classifyMidiCategory (name + " " + match.file.getParentDirectory().getFileName(), match.info, true);

        if (wantedCat.isNotEmpty() && cat != wantedCat && wantedCat != "User MIDI")
            continue;

        const auto key = "file:" + match.file.getFullPathName();
        if (onlyFavs && ! favourites.contains (key))
            continue;

        const auto groupName = wantedCat == "User MIDI" ? juce::String ("User MIDI") : cat;
        if (! flat && ! isInOpenFolder (groupName))
            continue;

        Item item;
        item.kind = Item::Kind::file;
        item.file = match.file;
        item.key = key;
        item.name = name;
        item.info = match.info;
        item.folder = groupName;
        item.detail = match.info.getText().isNotEmpty() ? match.info.getText() : juce::String ("User MIDI");
        items.push_back (std::move (item));
    }

    for (const auto& midi : FactoryMidi::getAll())
    {
        const auto cat = classifyMidiCategory (midi.name, midi.info, false);

        if (wantedCat.isNotEmpty() && cat != wantedCat)
            continue;

        if (! filter.matches (midi.info) || (onlyFavs && ! favourites.contains (midi.getKey())))
            continue;

        const auto hay = midi.name + " " + cat + " " + midi.info.getText();
        if (std::any_of (words.begin(), words.end(), [&] (const auto& w) { return ! hay.containsIgnoreCase (w); }))
            continue;

        if (! flat && ! isInOpenFolder (cat))
            continue;

        Item item;
        item.kind = Item::Kind::midi;
        item.name = midi.name;
        item.key = midi.getKey();
        item.midi = &midi;
        item.info = midi.info;
        item.folder = cat;
        item.detail = midi.info.getText().isNotEmpty() ? midi.info.getText() : cat;
        items.push_back (std::move (item));
    }

    if (! flat)
        addGroups();
    else
        std::stable_sort (items.begin(), items.end(), [] (const auto& a, const auto& b) { return a.name.compareNatural (b.name) < 0; });
}

//==============================================================================
void Browser::addInstruments()
{
    const bool onlyFavs = starButton.getToggleState();
    const bool flat = isFlat();
    const auto wantedCat = categoryBox.getSelectedId() > 1 ? categoryBox.getText() : juce::String();
    auto words = juce::StringArray::fromTokens (search.getText(), " ", "");
    words.removeEmptyStrings();

    const auto pushInstrument = [&] (const juce::String& name, const juce::String& category, const juce::String& detail,
                                     const juce::String& key, std::optional<NamedSound> sound,
                                     std::optional<PluginLibrary::Entry> plugin,
                                     const juce::String& studioId = {}, const juce::String& license = {},
                                     const juce::String& extraTags = {}, bool installed = true)
    {
        if (wantedCat.isNotEmpty() && category != wantedCat)
            return;

        if (onlyFavs && ! favourites.contains (key))
            return;

        const auto hay = name + " " + category + " " + detail + " " + extraTags;
        if (std::any_of (words.begin(), words.end(), [&] (const auto& w) { return ! hay.containsIgnoreCase (w); }))
            return;

        if (! flat && ! isInOpenFolder (category))
            return;

        Item item;
        item.kind = plugin.has_value() ? Item::Kind::plugin : Item::Kind::sound;
        item.name = name;
        item.detail = ! installed ? juce::String ("Nicht installiert") : (flat ? category : detail);
        item.key = key;
        item.folder = category;
        item.studioId = studioId;
        item.license = license;
        item.installed = installed;
        item.sound = std::move (sound);
        item.plugin = std::move (plugin);
        items.push_back (std::move (item));
    };

    // Map available plugin entries by plugin key so StudioLibrary entries can link to them without duplicates.
    std::map<juce::String, PluginLibrary::Entry> availablePlugins;
    if (getPluginInstruments)
        for (const auto& entry : getPluginInstruments())
            availablePlugins[entry.plugin] = entry;

    std::set<juce::String> shownPluginKeys;
    auto& studio = StudioLibrary::get();

    // 1) Central Studio Instrument Library (all 13 categories, honest installed status)
    for (const auto& entry : studio.getAll())
    {
        const bool isInstalled = entry.isInstalled (studio);
        std::optional<NamedSound> soundOpt;
        std::optional<PluginLibrary::Entry> pluginOpt;
        juce::String detail;

        if (entry.backing == StudioLibrary::Backing::plugin)
        {
            const auto it = availablePlugins.find (entry.pluginKey);
            if (it != availablePlugins.end())
            {
                pluginOpt = it->second;
                shownPluginKeys.insert (entry.pluginKey);
                detail = entry.pluginKey.startsWith ("m4nu:mda-") ? juce::String ("MIT")
                       : entry.pluginKey.startsWith ("m4nu:")     ? juce::String ("FINSTA")
                                                                  : juce::String ("VST3");
            }
            else
            {
                detail = "Nicht installiert";
            }
        }
        else if (entry.backing == StudioLibrary::Backing::recordedSample)
        {
            soundOpt = NamedSound { entry.name, entry.makeDefaultInstrument(), {} };
            detail = "CC0 Studio";
        }
        else if (entry.backing == StudioLibrary::Backing::synthPatch)
        {
            soundOpt = NamedSound { entry.name, entry.makeDefaultInstrument(), {} };
            detail = "AS1 Synth";
        }
        else if (entry.backing == StudioLibrary::Backing::drumKit)
        {
            soundOpt = NamedSound { entry.name, entry.makeDefaultInstrument(), {} };
            detail = entry.drumKitIndex < 0 ? juce::String ("Sampler") : juce::String ("Drum Kit");
        }
        else if (entry.backing == StudioLibrary::Backing::diskSamplePack)
        {
            if (isInstalled)
                soundOpt = NamedSound { entry.name, entry.makeDefaultInstrument(), {} };
            detail = isInstalled ? juce::String ("Disk Pack") : juce::String ("Nicht installiert");
        }

        const bool finalInstalled = (entry.backing == StudioLibrary::Backing::plugin)
                                        ? pluginOpt.has_value()
                                        : isInstalled;
        pushInstrument (entry.name, entry.category, detail,
                        entry.id, std::move (soundOpt), std::move (pluginOpt),
                        entry.id, entry.license, entry.tags, finalInstalled);
    }

    // 2) Core AS1 Drum Machine launcher (preserved)
    pushInstrument ("AS1 Drum Machine", "Drum Instruments", "Drum Machine", "Instrument:AS1 Drum Machine",
                    NamedSound { "AS1 Drum Machine", Instrument::makeDrums (0), {} }, std::nullopt,
                    {}, "AS1 PAC Built-in", "drum machine step sequencer", true);

    // 3) Extra user VST3 / built-in instrument plugins not already listed in StudioLibrary
    for (const auto& [plugKey, entry] : availablePlugins)
    {
        if (shownPluginKeys.count (plugKey) > 0)
            continue;

        const bool isDrum = entry.plugin == "m4nu:drumpad" || entry.name.containsIgnoreCase ("drum");
        const auto cat = isDrum ? juce::String ("Drum Instruments") : juce::String ("Synthesizers");
        const auto detail = entry.plugin.startsWith ("m4nu:") ? juce::String ("FINSTA") : juce::String ("VST3");
        pushInstrument (entry.name, cat, detail, "plugin:" + entry.plugin, std::nullopt, entry,
                        {}, entry.plugin.startsWith ("m4nu:") ? "FINSTA AUDIOWORKS" : "VST3 Plugin", {}, true);
    }

    if (! flat)
        addGroups();
    else
        std::stable_sort (items.begin(), items.end(), [] (const auto& a, const auto& b) { return a.name.compareNatural (b.name) < 0; });
}

//==============================================================================
void Browser::addPresets()
{
    const bool onlyFavs = starButton.getToggleState();
    const bool flat = isFlat();
    const auto wantedCat = categoryBox.getSelectedId() > 1 ? categoryBox.getText() : juce::String();
    auto words = juce::StringArray::fromTokens (search.getText(), " ", "");
    words.removeEmptyStrings();

    const auto pushPreset = [&] (const NamedSound& ns, const juce::String& category, const juce::String& detail)
    {
        if (wantedCat.isNotEmpty() && category != wantedCat)
            return;

        const auto key = "preset:" + ns.getKey();
        if (onlyFavs && ! favourites.contains (key))
            return;

        const auto hay = ns.name + " " + category + " " + detail;
        if (std::any_of (words.begin(), words.end(), [&] (const auto& w) { return ! hay.containsIgnoreCase (w); }))
            return;

        if (! flat && ! isInOpenFolder (category))
            return;

        Item item;
        item.kind = Item::Kind::sound;
        item.name = ns.name;
        item.detail = flat ? category : detail;
        item.key = key;
        item.file = ns.file;
        item.folder = category;
        item.sound = ns;
        item.isPreset = true;
        items.push_back (std::move (item));
    };

    // 1) User Presets (.m4nusound)
    for (const auto& sound : library.getSounds())
        if (sound.file != juce::File())
        {
            const auto target = juce::String (InstrumentInstance::getTypeName (InstrumentInstance::typeFromInstrument (sound.instrument)));
            pushPreset (sound, "User Presets", "User (" + target + ")");
        }

    // 2) Synth Presets
    for (const auto& [rawName, patch] : SynthPatch::getPresets())
    {
        Instrument inst;
        inst.type = Instrument::Type::synth;
        inst.synth = patch;
        pushPreset ({ utf8 (rawName), inst, {} }, "Synth Presets", "AS1 Synth");
    }

    // 3) Drum Presets
    for (int kit = 0; kit < Instrument::numKits; ++kit)
        pushPreset ({ juce::String ("Kit ") + Instrument::getKitName (kit), Instrument::makeDrums (kit), {} }, "Drum Presets", "AS1 Drums");

    // 4) Curated Studio Library presets for installed instruments
    auto& studio = StudioLibrary::get();
    for (const auto& entry : studio.getAll())
    {
        if (! entry.isInstalled (studio) || entry.backing == StudioLibrary::Backing::plugin || entry.backing == StudioLibrary::Backing::drumKit)
            continue;

        const auto presetCat = entry.backing == StudioLibrary::Backing::synthPatch
                                   ? juce::String ("Synth Presets")
                                   : juce::String ("Instrument Presets");
        for (const auto& preset : entry.presets)
            pushPreset ({ entry.name + " - " + preset.name, preset.instrument, {} }, presetCat, entry.name);
    }

    if (! flat)
        addGroups();
    else
        std::stable_sort (items.begin(), items.end(), [] (const auto& a, const auto& b) { return a.name.compareNatural (b.name) < 0; });
}

void Browser::timerCallback()
{
    if (! index.isScanning())
        stopTimer();

    refresh();
}

//==============================================================================
int Browser::getNumRows() { return (int) items.size(); }

void Browser::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) items.size()))
        return;

    const auto& item = items[(size_t) row];
    auto area = juce::Rectangle<int> (width, height);

    if (selected)
    {
        g.setColour (Colours::raised);
        g.fillRoundedRectangle (area.toFloat().reduced (2.0f, 1.0f), 6.0f);
    }

    const auto starArea = area.removeFromRight (starWidth);
    const bool isFolder = item.kind == Item::Kind::folder;

    if (item.key.isNotEmpty())
    {
        const auto star = getStar (starArea.toFloat().withSizeKeepingCentre (13.0f, 13.0f));
        const bool marked = favourites.contains (item.key);
        g.setColour (marked ? Colours::warning : Colours::outline.withAlpha (0.6f));

        if (marked)
            g.fillPath (star);
        else
            g.strokePath (star, juce::PathStrokeType (1.0f));
    }

    auto icon = area.removeFromLeft (20).toFloat().withSizeKeepingCentre (9.0f, 8.0f);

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
    else if (item.kind == Item::Kind::plugin)
    {
        g.setColour (Colours::accent.withAlpha (0.85f));
        g.fillEllipse (icon.withSizeKeepingCentre (5.0f, 5.0f));
    }

    g.setFont (juce::FontOptions (11.5f));

    if (item.detail.isNotEmpty())
    {
        g.setColour (! item.installed ? Colours::warning.withAlpha (0.85f) : Colours::dim);
        const int needed = juce::jmin (116, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), item.detail) + 6);
        g.drawText (item.detail, area.removeFromRight (needed), juce::Justification::centredRight);
    }

    g.setColour (! item.installed ? Colours::dim : Colours::text);
    g.setFont (juce::FontOptions (13.5f, isFolder || item.kind == Item::Kind::up ? juce::Font::bold : juce::Font::plain));
    g.drawText (item.name, area, juce::Justification::centredLeft, true);
}

juce::String Browser::getTooltipForRow (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) items.size()))
        return {};

    const auto& item = items[(size_t) row];
    if (! item.installed)
        return StudioLibrary::get().getInstallHint();

    if (item.file != juce::File())
        return item.file.getFullPathName();

    auto tip = item.folder.isNotEmpty() ? item.folder + " / " + item.name : item.name;
    if (item.license.isNotEmpty())
        tip += "\nLizenz: " + item.license;
    return tip;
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
        preview (row);
}

void Browser::listBoxItemDoubleClicked (int row, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (row, (int) items.size()) || e.x >= list->getVisibleRowWidth() - starWidth)
        return;

    const auto& item = items[(size_t) row];
    if (! item.installed)
    {
        if (onProblem)
            onProblem (StudioLibrary::get().getInstallHint());
        return;
    }

    if (item.isUsable())
        open (row);
}

void Browser::selectedRowsChanged (int row)
{
    if (! muted && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        preview (row);
}

void Browser::returnKeyPressed (int row) { open (row); }

juce::var Browser::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    if (rows.isEmpty() || ! juce::isPositiveAndBelow (rows[0], (int) items.size()) || session.isRecording())
        return {};

    const auto& item = items[(size_t) rows[0]];

    if (! item.isUsable())
        return {};

    auto* dragged = new Dragged();
    dragged->sound = item.sound;
    dragged->plugin = item.plugin;
    dragged->midi = item.midi;
    dragged->isPreset = item.isPreset;
    dragged->isSample = item.isSample;

    if (item.kind == Item::Kind::file)
    {
        dragged->file = item.file;
        dragged->setProperty ("filePath", item.file.getFullPathName());
    }

    return dragged;
}

void Browser::open (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) items.size()))
        return;

    const auto item = items[(size_t) row];

    if (item.kind == Item::Kind::folder || item.kind == Item::Kind::up)
    {
        if (getPage() == Page::samples && openSamples == userFoldersGroup)
        {
            if (item.kind == Item::Kind::up)
            {
                if (current == juce::File())
                    openSamples.clear();
                else
                {
                    const bool isRoot = std::find (folders.begin(), folders.end(), current) != folders.end();
                    current = isRoot ? juce::File() : current.getParentDirectory();
                }
            }
            else if (item.file != juce::File())
            {
                current = item.file;
            }
        }
        else
        {
            currentOpenFolder() = item.folder;
            if (getPage() == Page::samples && openSamples == userFoldersGroup)
                current = juce::File();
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

    if (! item.installed)
    {
        if (onProblem)
            onProblem (StudioLibrary::get().getInstallHint());
        return;
    }

    stopPreview();

    if (item.kind == Item::Kind::plugin && item.plugin.has_value() && onUsePlugin)
        onUsePlugin (*item.plugin);
    else if (item.kind == Item::Kind::sound && item.isPreset && onUsePreset)
        onUsePreset (*item.sound);
    else if (item.kind == Item::Kind::sound && onUseSound)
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
    {
        if (! item.installed)
            menu.addItem (utf8 ("Offline-Pack nicht installiert (Info)"), [this]
            {
                if (onProblem)
                    onProblem (StudioLibrary::get().getInstallHint());
            });
        else
            menu.addItem (item.isPreset ? utf8 ("Preset auf aktives Instrument laden")
                        : getPage() == Page::instruments ? utf8 ("Instrument laden & zuweisen")
                        : item.kind == Item::Kind::plugin ? utf8 ("Ins Instrument Rack laden")
                                                          : utf8 ("In Song einfügen"),
                          [this, row] { open (row); });
    }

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

    const int up = (LoopInfo::getFamily (songKey->first, songKey->second) - LoopInfo::getFamily (item.info.root, item.info.minor) + 12) % 12;
    MidiFiles::transpose (content, up >= 6 ? up - 12 : up);
    auto info = item.info;
    info.root = songKey->first;
    info.minor = songKey->second;
    if (! item.installed)
    {
        if (onProblem)
            onProblem (StudioLibrary::get().getInstallHint());
        return;
    }

    stopPreview();
    onUseMidi (content, info, item.file);
}

//==============================================================================
void Browser::addFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Ordner mit Samples oder MIDI-Dateien",
                                                   current != juce::File() ? current : juce::File::getSpecialLocation (juce::File::userMusicDirectory));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& c)
    {
        const auto folder = c.getResult();

        if (folder == juce::File() || ! folder.isDirectory() || std::find (folders.begin(), folders.end(), folder) != folders.end())
            return;

        auto changed = folders;
        changed.push_back (folder);
        current = folder;
        openSamples = userFoldersGroup;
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
    scanned = true;
    index.scan (folders);
    if (index.isScanning())
        startTimer (400);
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

    auto* window = new juce::AlertWindow ("Preset speichern", utf8 ("Name:"), juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", "Mein Preset");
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
        safe->openPresets = "User Presets";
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

    if (! item.isUsable() || item.kind == Item::Kind::plugin)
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

    const char* text = starButton.getToggleState() ? "Keine Favoriten in dieser Kategorie. Einträge über das Sternsymbol markieren."
                     : index.isScanning()          ? "Ordner werden eingelesen ..."
                                                   : "Keine Treffer.";
    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (12.5f));
    g.drawFittedText (utf8 (text), list->getBounds().reduced (16).withHeight (60), juce::Justification::centredTop, 3);
}

void Browser::resized()
{
    auto area = getLocalBounds().reduced (8, 6);

    // 4 primary resource tabs: SAMPLES | MIDI | INSTRUMENTS | PRESETS
    auto top = area.removeFromTop (24);
    const int tabW = top.getWidth() / 4;
    samplesButton.setBounds (top.removeFromLeft (tabW));
    midiButton.setBounds (top.removeFromLeft (tabW));
    instrumentsButton.setBounds (top.removeFromLeft (tabW));
    presetsButton.setBounds (top);

    area.removeFromTop (6);
    auto searchRow = area.removeFromTop (28);
    starButton.setBounds (searchRow.removeFromRight (30));
    searchRow.removeFromRight (4);
    search.setBounds (searchRow);

    area.removeFromTop (6);
    auto filterRow = area.removeFromTop (24);
    const bool showKeyTempo = getPage() == Page::samples || getPage() == Page::midi;
    keyBox.setVisible (showKeyTempo);
    tempoBox.setVisible (showKeyTempo);

    if (showKeyTempo)
    {
        const int w = (filterRow.getWidth() - 8) / 3;
        categoryBox.setBounds (filterRow.removeFromLeft (w));
        filterRow.removeFromLeft (4);
        keyBox.setBounds (filterRow.removeFromLeft (w));
        filterRow.removeFromLeft (4);
        tempoBox.setBounds (filterRow);
    }
    else
    {
        categoryBox.setBounds (filterRow);
    }

    area.removeFromTop (6);

    auto bottom = area.removeFromBottom (24);
    const bool isPresets = getPage() == Page::presets;
    folderButton.setVisible (! isPresets);
    saveButton.setVisible (isPresets);
    (isPresets ? saveButton : folderButton).setBounds (bottom.removeFromLeft (106));
    bottom.removeFromLeft (6);
    listenButton.setBounds (bottom.removeFromLeft (74));
    bottom.removeFromLeft (4);
    volume.setBounds (bottom);
    area.removeFromBottom (6);
    list->setBounds (area);
}
