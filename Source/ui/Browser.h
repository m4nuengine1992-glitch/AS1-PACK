#pragma once

#include "PluginLibrary.h"
#include "TrackHeader.h"
#include "engine/FactoryMidi.h"
#include "engine/SoundLibrary.h"

/** The sounds for a menu, with the folders of the browser as submenus. They have to be in the order of the library. */
void addSoundsTo (juce::PopupMenu&, const std::vector<NamedSound>&, const std::function<bool (const NamedSound&)>& isTicked,
                  const std::function<void (const NamedSound&)>& onPick);

/** Central resource library: SAMPLES, MIDI, INSTRUMENTS, and PRESETS.
    Supports filesystem scanning, category/tag filtering, search, favourites, audio/MIDI preview, and Drag & Drop. */
class Browser final : public juce::Component,
                      private juce::ListBoxModel,
                      private juce::Timer
{
public:
    /** What is being dragged. Ask the drag source description for it. */
    struct Dragged final : public juce::DynamicObject
    {
        juce::File file;                                // a sample or a MIDI file, or
        const FactoryMidi* midi = nullptr;              // a built-in MIDI pattern, or
        std::optional<NamedSound> sound;                // an instrument, one-shot sample, or preset, or
        std::optional<PluginLibrary::Entry> plugin;     // a built-in or VST3 instrument plugin (e.g. ABYSS, DRUMPAD)
        bool isPreset = false;                          // true when dragged from PRESETS tab
        bool isSample = false;                          // true when dragged from SAMPLES tab (incl. built-in one-shots)
    };

    static const Dragged* getDragged (const juce::DragAndDropTarget::SourceDetails&);

    Browser (Session&, PlaybackEngine&, juce::PropertiesFile&, juce::File soundFolder);
    ~Browser() override;

    /** The user wants to use it: double click or Enter. */
    std::function<void (const juce::File&)> onUseFile;
    std::function<void (const NamedSound&)> onUseSound;
    std::function<void (const NamedSound&)> onUsePreset;
    std::function<void (const PluginLibrary::Entry&)> onUsePlugin;
    /** Already moved to another key if the user asked for that. */
    std::function<void (const MidiFiles::Content&, const LoopInfo&, const juce::File&)> onUseMidi;
    std::function<void (const juce::String&)> onProblem;
    std::function<const Instrument*()> getCurrentSound;     // of the selected track, or null
    std::function<std::vector<PluginLibrary::Entry>()> getPluginInstruments;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

    /** Tempo or key of the song may be what the list goes by. */
    void songChanged();

    const SoundLibrary& getSoundLibrary() const noexcept    { return library; }

private:
    struct Item
    {
        enum class Kind { folder, up, file, sound, midi, plugin };

        Kind kind = Kind::file;
        juce::String name, detail, key, tags;   // key is what favourites remember; tags help search
        juce::File file;
        std::optional<NamedSound> sound;
        std::optional<PluginLibrary::Entry> plugin;
        const FactoryMidi* midi = nullptr;
        LoopInfo info;
        juce::String folder;                    // category/subfolder path
        juce::String studioId;                  // StudioLibrary entry ID if applicable
        juce::String license;                   // verified license string for tooltip
        bool installed = true;                  // false for missing offline disk sample packs
        bool isPreset = false;
        bool isSample = false;

        bool isMidi() const     { return midi != nullptr || (kind == Kind::file && SampleIndex::isMidi (file)); }
        bool isUsable() const   { return installed && (kind == Kind::file || kind == Kind::sound || kind == Kind::midi || kind == Kind::plugin); }
    };

    enum class Page { samples = 0, midi = 1, instruments = 2, presets = 3 };

    class List;
    class PreviewJob;

    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void selectedRowsChanged (int row) override;
    void returnKeyPressed (int row) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>&) override;
    juce::String getTooltipForRow (int row) override;
    void timerCallback() override;

    void rebuildCategoryBox();
    void refresh();
    void addSamples();
    void addMidi();
    void addInstruments();
    void addPresets();
    bool isFlat() const;                    // searching or filtering, not navigating folders
    juce::String& currentOpenFolder();
    const juce::String& currentOpenFolder() const;
    bool isInOpenFolder (const juce::String& folder);
    void addGroups();
    void startScan();
    Page getPage() const;
    LoopFilter getFilter() const;
    std::optional<std::pair<int, bool>> getSongKey() const; // root and whether it is minor
    juce::String getPathInFolders (const juce::File&) const;
    void useInSongKey (const Item&);
    void open (int row);
    void toggleFavourite (int row);
    void showMenu (int row);
    void addFolder();
    void removeFolder (const juce::File&);
    void setFolders (std::vector<juce::File>);
    void saveSound();
    void preview (int row);
    void stopPreview();
    void saveSettings();

    Session& session;
    PlaybackEngine& engine;
    juce::PropertiesFile& settings;
    SoundLibrary library;
    SampleIndex index;
    std::vector<juce::File> folders;
    juce::StringArray favourites;
    juce::File current;             // open filesystem folder inside "Eigene Ordner"
    juce::String openSamples, openMidi, openInstruments, openPresets;
    std::map<juce::String, int> groups;
    std::vector<Item> items;
    bool scanned = false, wasScanning = false, muted = false;

    juce::TextButton samplesButton { "Samples" }, midiButton { "MIDI" }, instrumentsButton { "Instruments" }, presetsButton { "Presets" };
    juce::TextButton starButton, folderButton { "+ Ordner" }, saveButton { "Preset speichern" }, listenButton { utf8 ("Vorhören") };
    juce::TextEditor search;
    juce::ComboBox categoryBox, keyBox, tempoBox;
    std::tuple<int, int, double> shownSong;
    std::unique_ptr<juce::ListBox> list;
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("M4NU preview").withNumberOfThreads (1) };
    std::shared_ptr<std::atomic<int>> latestPreview = std::make_shared<std::atomic<int>> (0);

    JUCE_DECLARE_WEAK_REFERENCEABLE (Browser)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Browser)
};
