#pragma once

#include "PatternEditor.h"
#include "SongOverview.h"

/** One bar of drums: a row for each pad, a column for each 16th. */
class DrumRows final : public NoteGrid
{
public:
    DrumRows (Session& s, PlaybackEngine& e);

    void setBar (int newBar);
    void selectPad (int pad);
    int getSelectedPad() const                              { return pad; }
    void update();

    std::function<void()> onTouched;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    /** step -1: on the name, or one of the two buttons next to it */
    struct Place
    {
        int row = -1, step = -1;

        bool operator== (const Place&) const = default;
    };

    static constexpr int nameWidth = 156, groupGap = 6, muteStep = -2, soloStep = -3, numRows = Instrument::numPads;

    // Rows are in the order of the pads on screen, see Instrument::getPadOrder().
    int getNumSteps() const                                 { return session.getSong().beatsPerBar * 4; }
    int getPad (int row) const;
    int toX (int step) const;
    juce::Rectangle<int> getRowArea (int row) const;
    juce::Rectangle<int> getCell (Place) const;
    juce::Rectangle<int> getButton (int row, int step) const;       // muteStep or soloStep
    Place getPlaceAt (juce::Point<int>) const;
    const Note* findNote (int pitch, int step) const;       // step in the whole pattern
    void add (Place);
    int getPlayheadX (double) const override                { return 0; }

    int bar = 0, pad = 0, now = -1, lastStep = 0;           // now: the step that plays, -1: not here
    Place hovered, pressed;
    bool adding = false, changing = false;
    float velocityBefore = 0.0f;
};

/** One bar of notes, only those of the scale. What is already there from outside the scale gets a row too. */
class ScaleGrid final : public NoteGrid
{
public:
    ScaleGrid (Session& s, PlaybackEngine& e) : NoteGrid (s, e) {}

    void setBar (int newBar);
    void moveOctave (int direction);
    void update();

    std::function<void()> onTouched;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    static constexpr int nameWidth = 46, wantedRow = 30;
    enum class Drag { none, add, move, resize };

    std::vector<int> getAllPitches() const;                 // from low to high
    std::vector<int> getRows() const;                       // those in sight, from the top down
    int getNumSteps() const                                 { return session.getSong().beatsPerBar * 4; }
    int toX (double step) const;
    double toStep (int x) const;
    juce::Rectangle<int> getRowArea (int row, int count) const;
    juce::Rectangle<int> getBounds (const Note&, const std::vector<int>& rows) const;
    const Note* findNoteAt (juce::Point<int>) const;
    int getPlayheadX (double) const override                { return 0; }
    void targetChanged() override;
    void changeDragged (const std::function<void (Note&)>&);

    int bar = 0, lowest = 48;                               // the pitch at the bottom
    juce::int64 placedTrack = 0, dragNote = 0;
    double hand = -1.0, lastLength = 0.25, dragStart = 0.0;
    Drag drag = Drag::none;
    Note dragOriginal;
    bool moved = false;
};

/** Making a beat: drums on the left, melodies on the right. */
class BeatStage final : public juce::Component,
                        private juce::ChangeListener
{
public:
    BeatStage (Session&, PlaybackEngine&);
    ~BeatStage() override;

    /** A click on something of this track, or a new pattern on it. */
    std::function<void (juce::int64 trackID, juce::int64 clipID)> onSelect;
    std::function<void (juce::Component& button)> onAddDrums, onAddMelody;
    std::function<void()> onEditor;                         // the sound and all details of the selected track
    std::function<void (int pad)> onPadTouched;

    void setSelected (juce::int64 trackID, juce::int64 clipID);
    void selectPad (int pad)            { steps.selectPad (pad); refreshPad(); }
    void update();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    /** One of the two halves. */
    struct Side
    {
        juce::int64 trackID = 0, clipID = 0;
        int bar = 0, numBars = 1;
        juce::ComboBox length;
        std::vector<std::unique_ptr<juce::TextButton>> bars;
        juce::Rectangle<int> barArea;
        std::array<Stage::MenuButton, Track::numVariants> variants;
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override     { refresh(); }
    void refresh();
    void refreshSide (Side&, NoteGrid&, bool drums);
    void refreshPad();
    void setUpPadValue (juce::Slider&, const juce::String& name, const char* unit, float Pad::*, double low, double high);
    void setUpSide (Side&, NoteGrid&);
    void showBar (Side&, int bar);
    void useVariant (Side&, int number);
    void showVariantMenu (Side&, int number);
    void layOutBars (Side&, juce::Rectangle<int>);
    bool belongs (const Track&, bool drums) const;

    Session& session;
    PlaybackEngine& engine;
    juce::int64 selectedTrack = 0, selectedClip = 0;
    Side drums, melody;
    DrumRows steps;
    ScaleGrid notes;
    juce::Slider padVolume, padTune;                        // of the selected pad
    juce::ComboBox scaleRoot, scale;
    juce::TextButton lower, higher, addDrums, addMelody, editDrums, editMelody;
    std::vector<std::unique_ptr<juce::TextButton>> voices;  // drum tracks first, then the others
    std::vector<juce::int64> voiceIDs;
    size_t numDrumTracks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BeatStage)
};
