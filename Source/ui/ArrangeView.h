#pragma once

#include "Automation.h"
#include "Browser.h"
#include "../engine/AudioAnalysis.h"

/** Track headers on the left, ruler and clips on the right. */
class ArrangeView final : public juce::Component,
                          public juce::FileDragAndDropTarget,
                          public juce::DragAndDropTarget,
                          private juce::ChangeListener,
                          private juce::ScrollBar::Listener
{
public:
    ArrangeView (Session&, PlaybackEngine&);
    ~ArrangeView() override;

    std::function<juce::StringArray()> getInputNames;
    std::function<void (const juce::StringArray& files, juce::int64 trackID, double seconds)> onFilesDropped;
    std::function<void (const NamedSound&, juce::int64 trackID)> onSoundDropped;
    std::function<void (const PluginLibrary::Entry&, juce::int64 trackID)> onPluginDropped;
    std::function<void (const FactoryMidi&, juce::int64 trackID, double seconds)> onMidiDropped;

    std::function<void (const juce::String&)> onProblem;
    std::function<void (juce::PopupMenu&, juce::int64 trackID)> addPresetsTo;
    std::function<void()> onSpectrum, onFlow;
    std::function<void (const std::set<juce::int64>&)> onFreeze;
    std::function<void (juce::int64 trackID)> onInstrument;                     // to be shown
    std::function<void (juce::PopupMenu&, juce::int64 trackID)> addInstrumentsTo;
    std::function<void (const juce::String& name)> onTrackDeleted;
    std::function<void (const juce::MessageBoxOptions&, std::function<void (int)> answered)> onQuestion;

    /** Another track or clip is selected. */
    std::function<void()> onSelectionChanged;

    /** Call regularly: moves the playhead, the meters and the recording display. */
    void update();

    /** What a click on a clip does. */
    enum class Tool { select, draw, split, erase, glue, mute, slip, stretch, fade };

    void setTool (Tool);
    Tool getTool() const noexcept                   { return tool; }
    static juce::Path getToolIcon (Tool);           // lines in a square of 20 by 20

    /** Something the user should know, not worth a window. */
    std::function<void (const juce::String&)> onHint;

    /** 0: as the zoom has it. In beats. */
    static constexpr double barGrid = -1.0;
    void setSnapping (bool shouldSnap) noexcept     { snapping = shouldSnap; }
    void setFixedGrid (double beats)                { fixedGrid = beats; repaint(); }
    double getFixedGrid() const noexcept            { return fixedGrid; }

    bool hasSelection() const;
    bool canPaste() const noexcept                  { return ! clipboard.isEmpty(); }

    /** The first of the selected audio clips, or null. */
    const Clip* getSelectedAudio() const;
    void setSelectedGain (float decibels);
    void setSelectedPitch (float semitones);

    juce::int64 getSelectedTrack() const noexcept   { return selectedTrack; }
    juce::int64 getSelectedClip() const noexcept    { return selectedClip; }
    void select (juce::int64 trackID, juce::int64 clipID);

    /** The selected pattern, or the one at the playhead on the selected track. 0: none. */
    juce::int64 getCurrentPattern() const;

    /** Without pan, fader, mute and solo in the headers: they are on the channels of a mixer next to it. */
    void setPlainHeaders (bool);
    void setOpenInstrument (juce::int64 trackID);       // whose instrument is in sight, 0: none

    /** Time range of the selected clip, empty if there is none. */
    juce::Range<double> getSelectedRange() const;

    /** Lets the user choose a line, then shows it in the track's lane. */
    void chooseAutomation (juce::int64 trackID, juce::Component& button);

    /** These return false if there is nothing to do. */
    bool copySelection();
    bool cutSelection();
    bool paste();
    void selectAllClips();

    void splitAtPlayhead();
    void deleteSelection();                        // the clips, or the track if its header was clicked last
    void deleteTrack (juce::int64 trackID);
    void duplicateSelection();
    void muteSelection();
    void nudge (double milliseconds);
    void normaliseSelection();
    void reverseSelection();

    /** For vocals. Each says in a hint what it has done. */
    juce::PopupMenu getPauseMenu();
    juce::PopupMenu getBreathMenu();
    void alignDoubles (juce::Component& button);    // to the lead. Asks at the button if there are several
    void selectNeighbour (int direction);

    /** The selected track, one place up (-1) or down (1). */
    void moveSelectedTrack (int direction);           // the track above (-1) or below (1)
    void zoomAtPlayhead (double factor);

    /** The volume line inside audio clips, to be bent with the mouse. */
    void showGainLines (bool);
    bool showsGainLines() const noexcept            { return gainLines; }

    /** Where words and hits begin inside audio clips, to be moved with the mouse. */
    void showTiming (bool);
    bool showsTiming() const noexcept               { return timing; }

    /** The lane with the changes of the tempo. */
    void showTempo (bool);
    bool showsTempo() const noexcept                { return tempoShown; }

    /** A double click on the lane with the lyrics. */
    std::function<void (int bar)> onLyrics;

    /** Where the selected clips are, to the sample. */
    juce::String describeSelection() const;
    void glueSelection();
    void zoom (double factor, int aroundX);
    void zoomToFit();

    /** Shared with the other views. */
    juce::AudioThumbnail& getThumbnail (const juce::File&);
    const std::vector<AudioAnalysis::Onset>* findOnsets (const juce::File&);     // null: not known yet

    /** A double click on a clip. */
    std::function<void (juce::int64 trackID, juce::int64 clipID)> onOpenClip;
    std::function<void (juce::int64 trackID)> onOpenEmpty;      // double click on a track with nothing on it
    int getPlayheadX() const                        { return toX (engine.getPositionSeconds()); }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override     { return ! session.isRecording(); }
    void filesDropped (const juce::StringArray&, int x, int y) override;
    bool isInterestedInDragSource (const SourceDetails& details) override   { return ! session.isRecording() && Browser::getDragged (details) != nullptr; }
    void itemDropped (const SourceDetails&) override;

private:
    enum class Drag { none, seek, zoomRuler, range, move, trimStart, trimEnd, fadeIn, fadeOut, slip, point, gain, warp, take, marquee, tempo, beatLine, sectionNew, sectionMove, sectionStart, sectionEnd };
    enum class Sweep { none, erase, mute, unmute };

    struct Hit
    {
        juce::int64 clipID = 0;
        Drag action = Drag::none;
    };

    static constexpr int fullHeader = 280, plainHeader = 184, sectionHeight = 22, rulerEnd = sectionHeight + 30, tempoHeight = 62, lyricsHeight = 22, // the ruler is below the sections, then the tempo, then the lyrics
                          takeHeight = TrackHeader::takeHeight, barSize = 0;

    int rulerHeight = rulerEnd;                              // with all lanes that are there
    bool tempoShown = false;
    void updateLanes();
    juce::Rectangle<int> getLyricsLane() const;
    void paintLyrics (juce::Graphics&);

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void scrollBarMoved (juce::ScrollBar*, double) override;
    void rebuild();
    void updateScrollBars();

    int headerWidth = fullHeader;
    bool plainHeaders = false;
    juce::int64 openInstrument = 0;
    double toTime (int x) const                 { return scrollSeconds + (x - headerWidth) / pixelsPerSecond; }
    int toX (double seconds) const              { return headerWidth + juce::roundToInt (juce::jlimit (-2.0e4, 4.0e4, (seconds - scrollSeconds) * pixelsPerSecond)); } // far outside is far enough, drawing cannot handle millions of pixels
    int trackAt (int y) const;
    int getRowY (int row) const                 { return rulerHeight + rowTops[juce::jmin ((size_t) row, rowTops.size() - 1)] - scrollY; } // a new track may not have its row yet
    int getMainHeight (int row) const;          // without the takes
    void zoomTracks (double factor);            // kept so Alt-wheel still reaches this; track heights stay equal
    int getRowHeight (int row) const            { return getRowY (row + 1) - getRowY (row); }

    /** The take under the mouse, as its number in the track's list. -1: none. */
    int takeAt (juce::Point<int>) const;
    const Clip* findPiece (int row, int take, double time) const;

    // The parts of the song, in the strip at the top
    Hit hitTestSection (int x) const;
    double snapToBar (double seconds, const juce::ModifierKeys&) const;
    double findSectionTarget (int x) const;
    void startSection (const juce::MouseEvent&);
    void dragSection (const juce::MouseEvent&);
    void dropSection (Drag, const juce::MouseEvent&);
    void showSectionMenu (juce::int64 sectionID);
    void renameSection (juce::int64 sectionID);
    void nameSection (juce::int64 sectionID, const juce::String&);
    void editSections (const std::function<void (Song&)>&);
    void paintSections (juce::Graphics&);

    // The tempo, in its lane or at the lines of the ruler
    juce::Rectangle<int> getTempoLane() const;
    juce::Range<double> getTempoRange() const;
    int toTempoY (double bpm) const;
    int findTempo (juce::Point<int>) const;                  // 0: the start, then the changes. -1: none
    double findTempoBeat (int x, const juce::ModifierKeys&) const;
    void startTempo (const juce::MouseEvent&);
    bool startBeatLine();
    void dragTempo (const juce::MouseEvent&);
    void typeTempo (double beat);
    void editTempo (const std::function<void (BeatMap&)>&, const juce::String& mergeKey = {});
    void paintTempo (juce::Graphics&);

    juce::Rectangle<int> getLanes() const;
    juce::Rectangle<int> getClipBounds (double start, double end, int trackIndex) const;
    double getGrid() const;                                  // in beats, as it is drawn
    double getSnapGrid() const;
    bool useTool (const juce::MouseEvent&, Hit);             // false: a click like any other
    void sweep (juce::Point<int>);
    void dragNewPattern (const juce::MouseEvent&);
    void updateSplitLine (const juce::MouseEvent&);
    double getPixelsPerBeat() const;                         // around the middle of the view
    double snap (double seconds, const juce::ModifierKeys&) const;
    double getDropTime (int x) const;
    Hit hitTestClip (juce::Point<int>) const;

    void paintRuler (juce::Graphics&);
    void paintClip (juce::Graphics&, const Clip&, juce::Rectangle<int>, juce::Colour tint);
    bool paintSamples (juce::Graphics&, const Clip&, juce::Rectangle<int> area, double from, double to); // false: not close enough
    void addFade (juce::Path&, const Clip&, bool atStart, juce::Rectangle<int> area) const;     // the line, as far as it can be seen

    // The volume line in the clips
    struct GainHit
    {
        bool isOnLine = false;
        int point = -1;
    };

    GainHit hitTestGainLine (const Clip&, juce::Rectangle<int> bounds, juce::Point<int>) const;
    void startGain (const juce::MouseEvent&, const Clip&, GainHit);
    void dragGain (const juce::MouseEvent&);
    void editGain (const std::function<void (Clip&)>&, const juce::String& mergeKey);
    void paintGainLine (juce::Graphics&, const Clip&, juce::Rectangle<int> bounds);

    // Timing inside the clips
    struct TimingHit
    {
        bool found = false;
        double file = 0.0;                                   // seconds in the file
        int point = -1;                                      // of the clip's warp, or just an onset
    };

    const std::vector<AudioAnalysis::Onset>& getOnsets (const juce::File&);      // waits for them
    TimingHit hitTestTiming (const Clip&, juce::Rectangle<int> bounds, juce::Point<int>) const;
    void startTiming (const juce::MouseEvent&, const Clip&, TimingHit);
    void dragTiming (const juce::MouseEvent&);
    void paintTiming (juce::Graphics&, const Clip&, juce::Rectangle<int> bounds);
    void addTimingItems (juce::PopupMenu&, const Song::Clips& chosen);
    void quantiseSelection (double grid, double amount);
    void alignSelection (juce::int64 leadTrackID);
    void checkPhase (juce::int64 otherTrackID);
    void paintCrossfade (juce::Graphics&, const Clip& left, const Clip& right, int row);
    void paintWave (juce::Graphics&, const Clip&, juce::Rectangle<int> area, juce::Rectangle<int> visible);
    void paintGroup (juce::Graphics&, const Track&, int row);
    void dragTrackTo (juce::int64 trackID, juce::Point<int>);
    void dropTrack();
    void endTrackDrag();
    void paintTakes (juce::Graphics&, const Track&, int row);
    void paintPattern (juce::Graphics&, const Track&, const NoteClip&, juce::Rectangle<int>);
    void dragPattern (const juce::MouseEvent&);
    void dragSelection (const juce::MouseEvent&);
    void dragMarquee (const juce::MouseEvent&);
    void selectClips (std::set<juce::int64> ids);
    bool isSelected (juce::int64 clipID) const noexcept     { return selection.count (clipID) > 0; }
    CurveID getShownCurve (int row) const;
    juce::Rectangle<int> getCurveArea (int row) const;
    int findPoint (int row, juce::Point<int>) const;
    void startPoint (int row, const juce::MouseEvent&);
    void dragPoint (const juce::MouseEvent&);
    void removePoint (int row, int index);
    void editCurve (int row, const std::function<void (Curve&)>&, const juce::String& mergeKey);
    void paintCurve (juce::Graphics&, int row);
    void showClipMenu();
    void showPasteMenu();
    void editSelectedAudio (const std::function<void (Clip&)>&);
    void repeatSelection (int times);
    void addSamplerFromSelection (bool ontoPads);

    Session& session;
    PlaybackEngine& engine;

    juce::Component headerArea;
    std::vector<std::unique_ptr<TrackHeader>> headers;      // like the tracks. The master comes last if its automation is shown
    std::map<juce::int64, CurveID> shownCurves;              // by track
    std::set<juce::int64> shownTakes;
    std::map<juce::int64, size_t> takeCounts;                // at the last look
    std::vector<int> rowTops { 0 };                          // and where the last one ends
    juce::ScrollBar horizontal { false }, vertical { true };

    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache thumbnailCache { 200 };
    std::map<juce::String, std::unique_ptr<juce::AudioThumbnail>> thumbnails;

    double pixelsPerSecond = 40.0, scrollSeconds = 0.0;
    int zoomDragAnchorX = 0, zoomDragStartY = 0, zoomDragLastY = 0;
    int scrollY = 0, playheadX = 0;
    bool snapping = true;
    double fixedGrid = 0.0;
    Tool tool = Tool::select;
    std::map<Tool, juce::MouseCursor> toolCursors;
    Sweep sweeping = Sweep::none;                            // goes on while the mouse is down
    bool stretching = false;
    juce::int64 drawnTrack = 0, drawnClip = 0;
    juce::Rectangle<int> splitLine;                          // where a click would cut
    juce::int64 selectedTrack = 0, selectedClip = 0;         // the one that was clicked last
    std::set<juce::int64> selection;                         // with selectedClip. May hold clips that are gone
    Song::Clips clipboard, dragClips;
    juce::int64 draggedTrack = 0;                            // while a header is dragged
    Song::TrackPlace dropPlace;
    juce::Image draggedHeader;
    int draggedY = 0, draggedOffset = 0;                     // of the picture, and where in it the mouse is

    struct
    {
        juce::String path;
        double from = 0.0, to = 0.0, rate = 0.0;            // seconds in the file
        juce::int64 first = 0;
        juce::AudioBuffer<float> samples;
    } closeUp;                                               // what the waveform looks like at the last place zoomed into

    juce::Rectangle<int> marquee;                            // on screen
    std::pair<double, int> marqueeStart;                     // time and height in the whole song
    std::set<juce::int64> marqueeKept;                       // was selected before
    bool clickedInSelection = false, headerPicked = false;

    Drag drag = Drag::none;
    Clip dragOriginal;
    NoteClip dragPatternOriginal;
    bool draggingPattern = false;
    double dragTime = 0.0;
    int dragTrack = 0, dragIndex = -1, lastDragIndex = -1;    // the second one for a syllable on the volume line
    juce::Range<double> swiped;                              // over a take

    Section draggedSection;                                  // as it would be now
    double sectionTarget = 0.0;                              // where it would go, in beats
    bool copiesSection = false, linksSection = false;
    juce::Label sectionName;                                 // only there while it is being edited
    juce::int64 renamedSection = 0;
    std::unique_ptr<Song> dragSong;                          // before the tempo was touched
    double dragBeat = 0.0, typedTempo = 0.0;
    juce::Range<double> dragBeats, dragTempoRange;
    juce::Label tempoInput;                                  // like sectionName
    juce::TextButton tempoButton { "Tempospur" }, flowButton { "Tempo aus Vocals" };
    bool pointIsNew = false, gainLines = false, timing = false;
    double draggedMoment = 0.0, draggedFrom = 0.0;           // of the file, and where it was on the timeline
    std::map<juce::String, std::vector<AudioAnalysis::Onset>> onsets;    // by file
    std::set<juce::String> listening;                        // files that are being looked at
    Curve dragCurve;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArrangeView)
};
