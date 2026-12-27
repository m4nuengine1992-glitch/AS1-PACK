#pragma once

#include "TrackHeader.h"
#include "../engine/FlowGrid.h"

/** Lays the beat under a voice: finds it or lets it be tapped, then bends the bars to it. */
class FlowPanel final : public juce::Component
{
public:
    FlowPanel (Session&, PlaybackEngine&);

    std::function<void()> onClose;

    /** The metronome would lead astray while tapping. */
    std::function<void (bool isTapping)> onTapping;

    /** The selected track. If there is no recording on it, the first one with something on it counts. */
    void setTrack (juce::int64 trackID);

    /** Call regularly. */
    void update();

    bool isTapping() const noexcept             { return tapping; }

    /** False if the key means something else. Holding it is only one tap. */
    bool handleKey (const juce::KeyPress&);
    void keysChanged();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    const Track* getVoice() const;
    const std::vector<AudioAnalysis::Onset>& getOnsets (const juce::File&);
    std::vector<FlowGrid::Accent> findAccents();
    void suggest();
    void startTapping();
    void finishTapping();
    void tap();
    void change (const std::function<void()>&);              // the beats, once they are known
    void apply (const juce::String& mergeKey);
    void showInfo (const juce::String&);

    Session& session;
    PlaybackEngine& engine;
    juce::AudioFormatManager formats;
    std::map<juce::String, std::vector<AudioAnalysis::Onset>> onsets;   // by file

    juce::int64 trackID = 0;
    FlowGrid::Beats beats;
    BeatMap applied;                                        // the last one made here
    bool tapping = false;
    std::vector<double> taps;
    int heldKey = 0;
    double lastTap = 0.0;                                   // to let the light go out

    juce::TextButton suggestButton { "Takt vorschlagen" }, tapButton { "Mittippen" }, halfButton { utf8 ("½ Tempo") }, twiceButton { utf8 ("2x Tempo") },
                     earlierButton { utf8 ("Eins früher") }, laterButton { utf8 ("Eins später") }, close { "X" };
    juce::Slider follow { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Label title, straightLabel, followLabel, info;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FlowPanel)
};
