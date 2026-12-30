#pragma once

#include "Browser.h"
#include "Stage.h"
#include "TrackHeader.h"
#include "engine/NoteTools.h"

/** What the letter keys play, from A upwards. Follows a German keyboard. */
inline const juce::String noteKeys { "awsedftgzhujkolp" };

/** The same for drums: four rows of four, exactly like the pads on screen. */
inline const juce::String padKeys { "1234qwerasdfyxcv" };

/** Each row of four pads has its colour, from wine red to plum. The same on the pads and in the step sequencer. */
juce::Colour getPadColour (int slot);

juce::String getNoteName (int pitch);

inline constexpr int maxPatternBars = 64;

/** Makes a pattern so many bars long. What is in it is repeated to fill it, or the new bars stay empty. */
void setPatternLength (Session&, juce::int64 clipID, int bars, bool repeat = true);

/** What the step sequencer and the piano roll have in common: one pattern on one track. */
class NoteGrid : public juce::Component
{
public:
    NoteGrid (Session& s, PlaybackEngine& e) : session (s), engine (e)  { setWantsKeyboardFocus (true); }

    std::function<juce::int64()> createClip;    // makes a pattern at the playhead
    std::function<void (int pitch)> onPitchTouched;
    std::function<void (juce::int64 trackID)> onSound;  // right before one of its notes is played

    void setTarget (juce::int64 newTrack, juce::int64 newClip);

    /** Call regularly: moves the playhead. */
    void update();

protected:
    const Track* getTrack() const;
    const NoteClip* getClip() const;
    double getPatternLength() const;    // beats, also when there is no pattern yet
    void editClip (const std::function<void (Song&, NoteClip&)>&);
    void playNote (int pitch, float velocity)   { playNotes ({ pitch }, velocity); }
    void playNotes (const std::vector<int>& pitches, float velocity);  // 0: off
    virtual int getPlayheadX (double beat) const = 0;
    virtual void targetChanged() {}
    virtual void playheadMoved (double /*beat*/) {}     // in the pattern. Only while it plays
    void mouseUp (const juce::MouseEvent&) override;

    /** Velocity, roll and chance of what begins on a 16th. */
    void showStepMenu (int pitch, int step);

    Session& session;
    PlaybackEngine& engine;
    juce::int64 trackID = 0, clipID = 0;
    int playhead = -1, soundingPitch = -1;      // of a chord the lowest
    std::vector<int> soundingPitches;
};

/** 16 pads, one column per 16th. */
class StepGrid final : public NoteGrid
{
public:
    using NoteGrid::NoteGrid;

    void selectPad (int newPad)     { pad = newPad; repaint(); }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    static constexpr int nameWidth = 156, headerHeight = 16, groupGap = 6, buttonWidth = 20;

    // Rows are in the order of the pads on screen, see Instrument::getPadOrder().
    int getNumSteps() const;
    juce::Rectangle<int> getCell (int row, int step) const;
    int getRowAt (int y) const;
    int getPad (int row) const;
    juce::Rectangle<int> getButton (int row, bool isSolo) const;     // next to the name
    void applyAt (juce::Point<int>);
    int getPlayheadX (double beat) const override;

    enum class Paint { none, add, erase };
    Paint painting = Paint::none;
    int lastRow = -1, lastStep = -1, pad = 0;
};

/** Has more room than the pattern needs: the end can be dragged there, and a click behind it makes the pattern longer. */
class PianoGrid final : public NoteGrid,
                        public juce::TooltipClient,
                        private juce::ScrollBar::Listener
{
public:
    PianoGrid (Session&, PlaybackEngine&);

    void setGrid (double beats) noexcept        { grid = beats; repaint(); }
    const std::vector<juce::int64>& getSelection() const noexcept   { return selection; }
    void setSelection (std::vector<juce::int64> ids)                { selection = std::move (ids); repaint(); }
    void setChord (int newChord) noexcept       { chord = newChord; }
    bool deleteSelection();
    bool selectAll();

    /** Copied notes come back at the playhead. */
    bool copySelection();
    bool paste();
    bool duplicateSelection();
    bool transposeSelection (int semitones);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    /** factor above 1: closer. x stays where it is. */
    void zoom (double factor, int x);
    void showAll();
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    juce::String getTooltip() override;

private:
    static constexpr int keyWidth = 58, rowHeight = 13, velocityHeight = 44, barSize = 12, rulerHeight = 18;
    enum class Drag { none, move, resize, erase, select, velocity, keys, length, seek };

    juce::Rectangle<int> getVelocityArea() const;
    juce::Rectangle<int> getRuler() const;
    void paintRuler (juce::Graphics&);
    bool gripHovered = false;
    double getShownLength() const;              // of the pattern, or what it is being dragged to
    bool isOnGrip (juce::Point<int>) const;
    void setView (double start, double length);
    void scrollAtEdge (int x);
    void seekTo (int x);
    void finishLength (bool repeat);
    void playheadMoved (double beat) override;

    juce::Rectangle<int> getNoteArea() const;
    int toX (double beat) const;
    double toBeat (int x) const;
    int toY (int pitch) const;
    int toPitch (int y) const;
    juce::Rectangle<int> getBounds (const Note&) const;
    const Note* findNoteAt (juce::Point<int>) const;
    bool isSelected (juce::int64 noteID) const;
    int getScale() const;                       // 0 if it does not apply here
    void eraseAt (juce::Point<int>);
    void addNotes (std::vector<Note>, double start, bool makeRoom);
    void setVelocityAt (juce::Point<int>);
    void scrollBarMoved (juce::ScrollBar*, double) override;
    int getPlayheadX (double beat) const override;
    void targetChanged() override;

    struct SavedView
    {
        double viewStart = 0.0, viewLength = 0.0;
        int scrollY = 0;
        std::vector<juce::int64> selection;
    };

    std::map<juce::int64, SavedView> savedViews;
    juce::ScrollBar scrollBar { true }, timeBar { false };
    double viewStart = 0.0, viewLength = 0.0;   // beats
    double newLength = 0.0, dragStartBeat = 0.0, lastBeat = 0.0;
    int scrollY = 0, middlePitch = -1, chord = 0;
    double grid = 0.25, lastLength = 0.25;
    std::vector<juce::int64> selection;
    Drag drag = Drag::none;
    juce::Point<int> dragStart;
    std::vector<Note> dragOriginals;
    std::vector<Note> clipboard;                // the first one starts at 0
    double clipboardLength = 0.0;
    juce::int64 dragNote = 0, scrolledTrack = 0;
    juce::Rectangle<int> marquee;
};

/** Step sequencer or piano roll with the settings of the pattern above. */
class PatternEditor final : public juce::Component,
                            public juce::FileDragAndDropTarget,
                            public juce::DragAndDropTarget
{
public:
    PatternEditor (Session&, PlaybackEngine&);

    std::function<void (juce::int64 clipID)> onClipCreated;
    std::function<void (int pitch)> onPitchTouched;
    std::function<void (juce::int64 trackID)> onSound;
    std::function<void()> onLoadMidi;
    std::function<void (bool wholeSong)> onSaveMidi;
    std::function<void (juce::Component& button)> onInstrument;     // a menu with the sounds for this track
    std::function<void (const juce::File&)> onFileDropped;
    std::function<void (const NamedSound&)> onSoundDropped;
    std::function<void (const FactoryMidi&)> onMidiDropped;

    /** clipID 0: nothing selected yet, the first click makes a pattern. */
    void setTarget (juce::int64 trackID, juce::int64 clipID);
    juce::int64 getClipID() const noexcept      { return clipID; }
    juce::int64 getTrackID() const noexcept     { return trackID; }
    void selectPad (int pad)                    { steps.selectPad (pad); }
    void refresh();
    void update();

    /** Keys that belong to the notes while some are selected. */
    bool handleKey (const juce::KeyPress&);
    bool deleteNotes();
    bool selectAllNotes();
    bool duplicateNotes();
    void clearNoteSelection()       { roll.setSelection ({}); }

    /** For the notes. False if the keys are meant for something else. */
    bool copyNotes (bool andDelete);
    bool pasteNotes();

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override    { showDrop (true); }
    void fileDragExit (const juce::StringArray&) override               { showDrop (false); }
    void filesDropped (const juce::StringArray&, int x, int y) override;
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override                  { showDrop (true); }
    void itemDragExit (const SourceDetails&) override                   { showDrop (false); }
    void itemDropped (const SourceDetails&) override;

private:
    void showDrop (bool shows)                                          { dropping = shows; repaint(); }
    juce::int64 createClip();
    void setPatternBars (int bars);
    void showGrid (bool steps);
    double getGrid() const;
    void editClip (const std::function<void (Song&, NoteClip&)>&);
    void editSelected (const std::function<void (Note&)>&);
    void refreshNoteControls();
    void showArpeggioMenu();
    void showHumaniseMenu();
    void showMidiMenu();
    void showVariantMenu (int number);

    Session& session;
    PlaybackEngine& engine;
    juce::int64 trackID = 0, clipID = 0;
    bool stepsForDrums = true, dropping = false;

    juce::TextButton instrumentButton, stepsButton { "Steps" }, rollButton { "Piano Roll" }, quantiseButton { "Quantisieren" }, recordGridButton;
    juce::ComboBox length, grid;
    std::array<Stage::MenuButton, Track::numVariants> variants;     // A to D
    juce::TextButton fitButton { "Anpassen" }, arpeggioButton { "Arpeggio" }, humaniseButton { "Humanize" }, midiButton { "MIDI" };
    juce::ComboBox scaleRoot, scale, chord, rolls, chance;
    juce::Label title, swingLabel, stepHint;
    juce::Slider swing { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    StepGrid steps;
    PianoGrid roll;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PatternEditor)
};
