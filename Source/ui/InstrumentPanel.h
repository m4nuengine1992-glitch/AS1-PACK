#pragma once

#include "Browser.h"
#include "PatternEditor.h"

/** The sound side of an instrument track: kit and pads, the sample, or the synth. */
class InstrumentPanel final : public juce::Component,
                              public juce::FileDragAndDropTarget,
                              public juce::DragAndDropTarget
{
public:
    InstrumentPanel (Session&, PlaybackEngine&, juce::File initialFolder);

    std::function<void (const juce::String&)> onProblem;
    std::function<void (int pad)> onPadSelected;
    std::function<void (juce::int64 insertID)> onOpenPlugin;
    std::function<void (const NamedSound&)> onSoundDropped;
    std::function<void (juce::Component& button)> onChoose;    // there is no instrument yet
    std::function<void (juce::int64 trackID)> onSound;      // right before one of its notes is played

    void setTrack (juce::int64 trackID);
    juce::int64 getTrackID() const noexcept     { return trackID; }
    void selectPad (int pitch);

    /** Onto the selected pad or into the sampler. */
    void loadSample (const juce::File& file)    { loadSample (file, pad); }
    void loadSample (const juce::File&, int pad);
    bool canLoad (const juce::File&) const;     // says so if not
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    /** One value of the instrument with its slider. */
    struct Row
    {
        juce::Label label;
        juce::Slider slider { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
        std::function<double (const Instrument&)> get;
        std::function<void (Instrument&, double)> set;
    };

    using Type = Instrument::Type;

    const Instrument* getInstrument() const;
    void play (int pitch);
    void edit (const std::function<void (Instrument&)>&, const juce::String& mergeKey = {});
    void buildRows();
    void addRow (const juce::String& name, double low, double high, double middle, double step, double normal,
                 std::function<double (const Instrument&)> get, std::function<void (Instrument&, double)> set,
                 std::function<juce::String (double)> toText);
    void showSoundMenu();   // a whole kit or a synth preset
    void showPadMenu();     // one sound for the selected pad
    void chooseSample();
    void detectRootNow();
    int getSlot (int pad) const;
    juce::Rectangle<int> getPadBounds (int pad) const;
    int getPadAt (juce::Point<int>) const;
    void updateWave();

    Session& session;
    PlaybackEngine& engine;
    juce::File folder;
    juce::int64 trackID = 0;
    Type shownType = Type::none;
    int pad = 0, soundingPad = -1, waveDrag = 0;

    juce::Label title;
    juce::TextButton soundButton, padButton { "Sound wechseln" }, loadButton { "Sample laden" }, autoRootButton { "Auto-Root" };
    juce::ToggleButton oneShot { utf8 ("One-Shot") }, mono { "Mono" }, reverse { "Reverse" }, loop { "Loop" };
    std::vector<std::unique_ptr<Row>> rows;
    juce::Rectangle<int> padArea, padBox, waveArea;

    juce::File waveFile;
    int waveSound = -1;         // or a factory sound
    double waveLength = 0.0;
    std::vector<float> wave;    // one peak per column

    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InstrumentPanel)
};
