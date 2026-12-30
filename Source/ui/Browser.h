#pragma once

#include "TrackHeader.h"
#include "engine/FactoryMidi.h"
#include "engine/SoundLibrary.h"

/** The sounds for a menu, with the folders of the browser as submenus. They have to be in the order of the library. */
void addSoundsTo (juce::PopupMenu&, const std::vector<NamedSound>&, const std::function<bool (const NamedSound&)>& isTicked,
                  const std::function<void (const NamedSound&)>& onPick);

/** Samples, MIDI and sounds to look for, to listen to and to drag into the song. */
class Browser final : public juce::Component,
                      private juce::ListBoxModel,
                      private juce::Timer
{
public:
    /** What is being dragged. Ask the drag source description for it. */
    struct Dragged final : public juce::ReferenceCountedObject
    {
        juce::File file;                    // a sample or a MIDI file, or
        const FactoryMidi* midi = nullptr;  // a built-in pattern, or
        std::optional<NamedSound> sound;    // a kit or a synth
    };

    static const Dragged* getDragged (const juce::DragAndDropTarget::SourceDetails&);

    Browser (Session&, PlaybackEngine&, juce::PropertiesFile&, juce::File soundFolder);
    ~Browser() override;

    /** The user wants to have it in the song: double click or Enter. */
    std::function<void (const juce::File&)> onUseFile;
    std::function<void (const NamedSound&)> onUseSound;
    /** Already moved to another key if the user asked for that. */
    std::function<void (const MidiFiles::Content&, const LoopInfo&, const juce::File&)> onUseMidi;
    std::function<void (const juce::String&)> onProblem;
    std::function<const Instrument*()> getCurrentSound;     // of the selected track, or null
    std::function<void()> onCollapse;                       // optional collapse button inside header

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

    /** Tempo or key of the song may be what the list goes by. */
    void songChanged();

    const SoundLibrary& getSoundLibrary() const noexcept    { return library; }

private:
    struct Item
    {
        enum class Kind { folder, up, file, sound, midi }; // midi: a built-in pattern

        Kind kind = Kind::file;
        juce::String name, detail, key;     // the key is what favourites remember
        juce::File file;
        std::optional<NamedSound> sound;
        const FactoryMidi* midi = nullptr;
        LoopInfo info;
        juce::String folder;                // of sounds and MIDI: "Hi-Hats/Closed Hats"

        bool isMidi() const     { return midi != nullptr || (kind == Kind::file && SampleIndex::isMidi (file)); }
        bool isUsable() const   { return kind == Kind::file || kind == Kind::sound || kind == Kind::midi; }
    };

    enum class Page { instruments, synthesizers, drums, oneShots, samples, midi, presets };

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

    void refresh();
    void addFiles();
    void addMidi();
    void addSounds (Page);
    bool isSoundPage() const noexcept;
    bool isFlat() const;                    // searching, not going through folders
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
    juce::File current;             // the open folder. None: the list of folders
    juce::String openMidi, openSounds;  // the same for the folders MIDI and sounds are sorted into
    std::map<juce::String, int> groups; // below the open one, with the number of entries
    std::vector<Item> items;
    bool scanned = false, wasScanning = false, muted = false;

    juce::TextButton instrumentsButton { "Instruments" }, synthsButton { "Synths" }, drumsButton { "Drums" }, oneShotsButton { "One Shots" },
                     filesButton { "Samples" }, midiButton { "MIDI" }, presetsButton { "Presets" },
                     starButton, collapseButton { "<" },
                     folderButton { "+ Ordner" }, saveButton { "Sound speichern" }, listenButton { utf8 ("Vorhören") };
    juce::TextEditor search;
    juce::ComboBox categoryBox, keyBox, tempoBox;
    std::tuple<int, int, double> shownSong; // key and tempo the list was made for
    std::unique_ptr<juce::ListBox> list;
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("M4NU preview").withNumberOfThreads (1) };
    std::shared_ptr<std::atomic<int>> latestPreview = std::make_shared<std::atomic<int>> (0);

    JUCE_DECLARE_WEAK_REFERENCEABLE (Browser)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Browser)
};
