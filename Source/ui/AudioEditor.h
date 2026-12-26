#pragma once

#include "TrackHeader.h"
#include "Shortcuts.h"
#include "../engine/EditRenderer.h"

/** Shows a stretch of an audio track, as a wave and as a spectrogram, and works on what is marked in it. Cuts are ordinary
    cuts of the clips. Repairs go into new files, calculated in the background. */
class AudioEditor final : public juce::Component,
                          private juce::AsyncUpdater
{
public:
    AudioEditor (Session&, PlaybackEngine&);
    ~AudioEditor() override;

    std::function<void (const juce::String&)> onProblem;
    std::function<void()> onClose, onRoom;      // onRoom: the noise of the room has to be recorded first
    juce::File roomFile;                        // where it is kept

    /** Has to be set: the overview of a file. */
    std::function<juce::AudioThumbnail& (const juce::File&)> getThumbnail;

    void setTarget (juce::int64 newClipID);
    juce::int64 getClipID() const noexcept      { return clipID; }

    /** A button of its own, where no window brings one. */
    void setClosable (bool);

    /** Call regularly, even while it is hidden: moves the playhead and takes over finished repairs. */
    void update();

    /** True while keys are meant for the editor: it is where the mouse was used last. */
    bool isActive() const                       { return active && isShowing(); }

    /** Returns false for what it does not do itself. */
    bool perform (Action);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override       { showInfo ({}); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    static constexpr double lowest = 40.0, highest = 20000.0;
    class Picture;

    /** Watches where the mouse is pressed, anywhere in the program. */
    struct Watcher final : public juce::MouseListener
    {
        explicit Watcher (AudioEditor& e)  : editor (e)     { juce::Desktop::getInstance().addGlobalMouseListener (this); }
        ~Watcher() override                                 { juce::Desktop::getInstance().removeGlobalMouseListener (this); }
        void mouseDown (const juce::MouseEvent& e) override { editor.active = e.eventComponent == &editor || editor.isParentOf (e.eventComponent); }

        AudioEditor& editor;
    };

    /** What is marked, in seconds on the timeline and in Hz. */
    struct Selection
    {
        double from = 0.0, to = 0.0, low = 0.0, high = 1.0e6;

        bool isWholeBand() const noexcept       { return low <= 0.0 && high >= 1.0e6; }
        double getLength() const noexcept       { return to - from; }
    };

    /** Samples as they are in the file, for looking at them from close by. */
    struct Slice
    {
        juce::AudioBuffer<float> audio;
        juce::int64 first = 0;
        double rate = 0.0;
    };

    const Track* getTrack() const;
    const Clip* getClip() const;
    juce::Rectangle<int> getView() const            { return getLocalBounds().withTrimmedTop (62).withTrimmedBottom (28).withTrimmedLeft (34); }
    juce::Rectangle<int> getWaveArea() const;
    juce::Rectangle<int> getSpectrumArea() const;
    juce::Rectangle<int> getMarkerArea() const      { return getLocalBounds().withTrimmedLeft (34).withTop (30).withHeight (16); }
    double toTime (float x) const;
    float toX (double time) const;
    double toFrequency (float y) const;
    float toY (double frequency) const;
    double toCut (float x) const;               // on a whole sample, or on a marker close by
    void setView (double start, double length);
    void zoom (double factor, double fixedTime);
    double getEnd() const;

    void handleAsyncUpdate() override;
    void paintRuler (juce::Graphics&);
    void paintWave (juce::Graphics&, const Clip&, juce::Rectangle<int> lane, int channel);
    const Slice* getSlice (const Clip&);
    void updatePicture();
    void showInfo (const juce::String&);
    void describeSelection();
    void updateButtons();

    void select (std::optional<Selection>);
    bool edit (const std::function<void (Song&)>&);
    void remove (bool closesGap);
    bool copy();
    void paste (bool makeRoom);
    void split();
    void addMarker (double time);
    void renameMarker (size_t index);
    std::optional<size_t> findMarker (juce::Point<int>) const;

    void togglePlay();
    void startRange();

    juce::PopupMenu getSilenceMenu (double time);
    juce::PopupMenu getFadeMenu();
    juce::PopupMenu getGainMenu();
    juce::PopupMenu getRepairMenu();
    juce::PopupMenu getVocalMenu();
    void showMenu (double time);
    void showMarkerMenu (size_t index);

    void repair (EditRenderer::Kind, float decibels = 0.0f);
    void takeRepair();

    Session& session;
    PlaybackEngine& engine;
    Watcher watcher { *this };
    juce::AudioFormatManager formats;
    juce::int64 trackID = 0, clipID = 0;
    double viewStart = 0.0, viewEnd = 1.0;          // on the timeline
    std::optional<Selection> selection;
    Song::Clips clipboard;
    std::map<juce::String, Slice> slices;
    std::unique_ptr<Picture> picture;
    EditRenderer renderer;

    enum class Drag { none, time, box, view };
    Drag drag = Drag::none;
    double anchor = 0.0, anchorFrequency = 0.0;
    bool active = false, waitsForWave = false, playsRange = false, wasRendering = false;
    double rangeStart = 0.0;
    int playhead = -1;

    juce::TextButton erase, closeGap, silence { "Stille" }, trim { "Zuschneiden" }, fade { "Fade" }, gain { "Pegel" }, repairs { "Reparatur" }, vocals { "Vocals" }, marker { "Marker" }, close { "X" };
    juce::TextButton listen { "Auswahl abspielen" }, around { "Schleife" }, runUp { "Vorlauf" }, spectrum { "Spektrogramm" }, cancel { "Abbrechen" };
    juce::Label info;
    juce::TextEditor markerName;
    size_t renamedMarker = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEditor)
};
