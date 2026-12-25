#pragma once

#include "TrackHeader.h"
#include "engine/SoundLibrary.h"

/** Samples and sounds to listen to and to drag into the song. */
class Browser final : public juce::Component,
                      private juce::ListBoxModel,
                      private juce::Timer
{
public:
    /** What is being dragged. Ask the drag source description for it. */
    struct Dragged final : public juce::ReferenceCountedObject
    {
        juce::File file;                    // a sample, or
        std::optional<NamedSound> sound;    // a kit or a synth
    };

    static const Dragged* getDragged (const juce::DragAndDropTarget::SourceDetails&);

    Browser (Session&, PlaybackEngine&, juce::PropertiesFile&, juce::File soundFolder);
    ~Browser() override;

    /** The user wants to have it in the song: double click or Enter. */
    std::function<void (const juce::File&)> onUseFile;
    std::function<void (const NamedSound&)> onUseSound;
    std::function<void (const juce::String&)> onProblem;
    std::function<const Instrument*()> getCurrentSound;     // of the selected track, or null

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

    const SoundLibrary& getSoundLibrary() const noexcept    { return library; }

private:
    struct Item
    {
        enum class Kind { folder, up, file, sound };

        Kind kind = Kind::file;
        juce::String name, detail, key;     // the key is what favourites remember
        juce::File file;
        std::optional<NamedSound> sound;
    };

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
    void addSounds();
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
    std::vector<Item> items;
    bool scanned = false, wasScanning = false, muted = false;

    juce::TextButton filesButton { "Samples" }, soundsButton { "Sounds" }, starButton, folderButton { "+ Ordner" }, saveButton { "Sound speichern" }, listenButton { utf8 ("Vorhören") };
    juce::TextEditor search;
    std::unique_ptr<juce::ListBox> list;
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("M4NU preview").withNumberOfThreads (1) };
    std::shared_ptr<std::atomic<int>> latestPreview = std::make_shared<std::atomic<int>> (0);

    JUCE_DECLARE_WEAK_REFERENCEABLE (Browser)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Browser)
};
