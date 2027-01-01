#pragma once

#include "Browser.h"
#include "PluginRack.h"
#include "TrackHeader.h"

/** Central Instrument Rack panel: manages all sound-generator instances (Synths, Samplers, Drum Machines, Plugins)
    and assigns them to one or more DAW tracks independently of the Piano Roll. */
class InstrumentRackPanel final : public juce::Component,
                                  public juce::DragAndDropTarget,
                                  public juce::FileDragAndDropTarget,
                                  private juce::ListBoxModel
{
public:
    InstrumentRackPanel (Session&, PlaybackEngine&, PluginRack&);
    ~InstrumentRackPanel() override;

    /** Called when user clicks "+ Instrument" to add a new sound generator to the Rack. */
    std::function<void (juce::Component& button)> onAddInstrument;

    /** Called when user wants to open/edit a Rack instance (plugin window or InstrumentPanel). */
    std::function<void (juce::int64 instanceId)> onOpenEditor;

    /** Called when user assigns an instance to a new track from the Rack. */
    std::function<void (juce::int64 instanceId)> onCreateTrackForInstance;

    /** Called when a plugin instrument is dropped from the Browser onto the Rack. */
    std::function<void (const PluginLibrary::Entry&)> onPluginDropped;

    /** Called when an audio sample is dropped onto the Rack (targetInstanceId == 0 -> create new Sampler). */
    std::function<void (const juce::File&, juce::int64 targetInstanceId)> onSampleDropped;

    /** Called when a NamedSound (Instrument or Preset) is dropped onto the Rack. */
    std::function<void (const NamedSound&, bool asPreset, juce::int64 targetInstanceId)> onSoundDropped;

    /** Returns the currently selected track ID in the arrangement. */
    std::function<juce::int64()> getSelectedTrack;

    /** Returns user presets (.m4nusound) from the shared SoundLibrary. */
    std::function<std::vector<NamedSound>()> getUserPresets;

    /** Highlights a specific instance (e.g. when user clicks active instrument badge in Piano Roll). */
    void selectInstance (juce::int64 instanceId);
    juce::int64 getSelectedInstance() const noexcept    { return selectedId; }

    void refresh();

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    static constexpr int cardHeight = 86;

    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void selectedRowsChanged (int row) override;

    struct CardRects
    {
        juce::Rectangle<int> card;
        juce::Rectangle<int> editBtn, dupBtn, delBtn;
        juce::Rectangle<int> presetBtn, trackBtn, midiBtn, outBtn;
    };

    static CardRects layoutCard (int width, int height);
    static juce::Colour typeAccent (InstrumentInstance::Type);

    void showPresetMenu (const InstrumentInstance&, juce::Point<int> screenPos);
    void showTrackAssignMenu (const InstrumentInstance&, juce::Point<int> screenPos);
    void showMidiChannelMenu (const InstrumentInstance&, juce::Point<int> screenPos);
    void showAudioOutputMenu (const InstrumentInstance&, juce::Point<int> screenPos);
    void showContextMenu (const InstrumentInstance&, juce::Point<int> screenPos);
    void renameInstance (juce::int64 instanceId);

    juce::int64 getInstanceAtY (int localY) const;

    Session& session;
    PlaybackEngine& engine;
    PluginRack& pluginRack;

    juce::Label headerLabel;
    juce::TextButton addButton { "+ Instrument" };
    juce::ListBox list { "InstrumentRack", this };

    juce::int64 selectedId = 0;
    bool dropping = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InstrumentRackPanel)
};

