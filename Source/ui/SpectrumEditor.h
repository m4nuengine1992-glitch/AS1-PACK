#pragma once

#include "TrackHeader.h"
#include "../engine/AudioRepair.h"

/** Shows which pitches sound when in an audio clip, and repairs the recording. */
class SpectrumEditor final : public juce::Component
{
public:
    SpectrumEditor (Session&, PlaybackEngine&);

    std::function<void (const juce::String&)> onProblem;
    std::function<void()> onClose;

    void setTarget (juce::int64 newClipID);
    juce::int64 getClipID() const noexcept      { return clipID; }

    /** Call regularly: moves the playhead. */
    void update();

    /** Takes the marked region out. False if there is none. */
    bool eraseSelection();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override       { showInfo ({}); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    static constexpr double lowest = 40.0, highest = 20000.0;

    const Clip* getClip() const;
    juce::Rectangle<int> getView() const            { return getLocalBounds().withTrimmedTop (32).withTrimmedLeft (34); }
    double toTime (float x) const;
    float toX (double time) const;
    double toFrequency (float y) const;
    float toY (double frequency) const;
    void showInfo (const juce::String&);
    void updateButtons();
    void render();

    using Change = std::function<juce::String (juce::AudioBuffer<float>&, double rate)>;     // says what it did, or nothing if it changed nothing
    void repair (const Change&, const juce::String& nothingFound);

    /** The marked part in the file, or all that the clip plays. */
    juce::Range<double> getRange() const;

    Session& session;
    PlaybackEngine& engine;
    juce::AudioFormatManager formats;
    juce::int64 clipID = 0;
    double viewStart = 0.0, viewEnd = 1.0;          // on the timeline
    juce::Image image;
    Clip shown;                                     // what the picture was made of
    double shownStart = 0.0, shownEnd = 0.0;
    AudioRepair::Region region;                     // in the file
    bool hasRegion = false, dragging = false;
    juce::Point<float> dragStart;
    int playhead = -1;
    juce::TextButton clicks { "De-Click" }, smacks { "Mouth De-Click" }, hum { "De-Hum" }, healing { "Reparieren" }, softer { "-6 dB" }, erase, close { "X" };
    juce::Label info;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectrumEditor)
};
