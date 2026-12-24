#pragma once

#include "TrackHeader.h"

/** Track headers on the left, ruler and clips on the right. */
class ArrangeView final : public juce::Component,
                          public juce::FileDragAndDropTarget,
                          private juce::ChangeListener,
                          private juce::ScrollBar::Listener
{
public:
    ArrangeView (Session&, PlaybackEngine&);
    ~ArrangeView() override;

    std::function<juce::StringArray()> getInputNames;
    std::function<void (const juce::StringArray& files, juce::int64 trackID, double seconds)> onFilesDropped;

    /** Call regularly: moves the playhead, the meters and the recording display. */
    void update();

    void setSnapping (bool shouldSnap) noexcept     { snapping = shouldSnap; }
    juce::int64 getSelectedTrack() const noexcept   { return selectedTrack; }

    void splitAtPlayhead();
    void deleteSelection();
    void duplicateSelection();
    void zoom (double factor, int aroundX);
    void zoomToFit();
    int getPlayheadX() const                        { return toX (engine.getPositionSeconds()); }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override     { return ! engine.isRecording(); }
    void filesDropped (const juce::StringArray&, int x, int y) override;

private:
    enum class Drag { none, seek, punch, move, trimStart, trimEnd, fadeIn, fadeOut };

    struct Hit
    {
        juce::int64 clipID = 0;
        Drag action = Drag::none;
    };

    static constexpr int headerWidth = 250, rulerHeight = 30, trackHeight = 78, barSize = 12;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void scrollBarMoved (juce::ScrollBar*, double) override;
    void rebuild();
    void updateScrollBars();

    double toTime (int x) const                 { return scrollSeconds + (x - headerWidth) / pixelsPerSecond; }
    int toX (double seconds) const              { return headerWidth + juce::roundToInt (juce::jlimit (-1.0e8, 1.0e8, (seconds - scrollSeconds) * pixelsPerSecond)); }
    int trackAt (int y) const                   { return y < rulerHeight ? -1 : (y - rulerHeight + scrollY) / trackHeight; }
    juce::Rectangle<int> getLanes() const;
    juce::Rectangle<int> getClipBounds (const Clip&, int trackIndex) const;
    double getGrid() const;
    double snap (double seconds, const juce::ModifierKeys&) const;
    Hit hitTestClip (juce::Point<int>) const;

    void paintRuler (juce::Graphics&);
    void paintClip (juce::Graphics&, const Clip&, juce::Rectangle<int>);
    juce::AudioThumbnail& getThumbnail (const juce::File&);

    Session& session;
    PlaybackEngine& engine;

    juce::Component headerArea;
    std::vector<std::unique_ptr<TrackHeader>> headers;
    juce::ScrollBar horizontal { false }, vertical { true };

    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache thumbnailCache { 200 };
    std::map<juce::String, std::unique_ptr<juce::AudioThumbnail>> thumbnails;

    double pixelsPerSecond = 40.0, scrollSeconds = 0.0;
    int scrollY = 0, playheadX = 0;
    bool snapping = true;
    juce::int64 selectedTrack = 0, selectedClip = 0;

    Drag drag = Drag::none;
    Clip dragOriginal;
    double dragTime = 0.0;
    int dragTrack = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArrangeView)
};
