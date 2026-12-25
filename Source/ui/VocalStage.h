#pragma once

#include "SongOverview.h"
#include "engine/VocalWords.h"

/** Recordings line by line: one bar in each row with its words on the sound, and the takes next to it. */
class VocalStage final : public juce::Component,
                         private juce::ChangeListener
{
public:
    VocalStage (Session&, PlaybackEngine&);
    ~VocalStage() override;

    std::function<juce::AudioThumbnail& (const juce::File&)> getThumbnail;
    std::function<const std::vector<AudioAnalysis::Onset>* (const juce::File&)> findOnsets;     // null: not known yet, calls soundsFound() later
    std::function<void (juce::int64 trackID)> onSelect;
    std::function<void (int)> onLineHeight;
    void setLineHeight (int);
    std::function<void()> onAddTrack, onLyrics;
    std::function<void (juce::int64 trackID, double seconds)> onRetake;

    void setSelected (juce::int64 trackID);
    void update();

    /** A waveform or the onsets of a file have come in. */
    void soundsFound();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    /** What a bar looks like. Worked out when the song changes, not while painting. */
    struct Line
    {
        int bar = 0;
        double start = 0.0, end = 0.0;                      // seconds
        juce::String text, section;
        std::vector<VocalWords::Word> words;
        std::vector<int> takes;                             // that have something here
        int playing = -1;                                   // the take that is heard, -1: none of them
    };

    struct Picked
    {
        juce::int64 clipID = 0;
        double from = 0.0, to = 0.0;

        bool matches (const VocalWords::Word& w) const noexcept     { return w.clipID == clipID && std::abs (w.from - from) < 0.002; }
    };

    struct Sheet;                                           // all lines, inside the viewport
    static constexpr int numberWidth = 44, takeWidth = 150;
    int lineHeight = 100;

    void changeListenerCallback (juce::ChangeBroadcaster*) override     { refresh(); }
    void refresh();
    void refreshLines();
    void refreshControls();
    const Track* getTrack() const;
    const VocalWords::Word* findPicked (const VocalWords::Word** before = nullptr, const VocalWords::Word** after = nullptr) const;
    void editWord (const std::function<void (Clip&, const VocalWords::Word& word, const VocalWords::Word* before, const VocalWords::Word* after)>&, const juce::String& mergeKey);
    void useTake (const Line&, int take);
    double findSeam (double seconds) const;
    int findLineAt (double seconds) const;

    Session& session;
    PlaybackEngine& engine;
    juce::int64 trackID = 0;
    std::vector<Line> lines;
    std::unique_ptr<Sheet> sheet;
    MouseViewport viewport;
    Picked picked;
    int currentLine = -1;

    std::vector<std::unique_ptr<juce::TextButton>> voices;
    std::vector<juce::int64> voiceIDs;
    juce::TextButton addTrack, arm, lyrics, retake;
    juce::Label wordName, shiftLabel, gainLabel;
    juce::Slider shift { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight }, gain { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalStage)
};
