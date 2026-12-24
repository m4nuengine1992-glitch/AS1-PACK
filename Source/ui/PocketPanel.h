#pragma once

#include "TrackHeader.h"

/** Sets how far each voice of the beat and each track lies before or behind the beat. Stays open while the song plays. */
class PocketPanel final : public juce::Component,
                          private juce::ChangeListener
{
public:
    explicit PocketPanel (Session&);
    ~PocketPanel() override;

    void resized() override;
    void paint (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;

    /** Everything this window has no use for, like the space bar. */
    std::function<bool (const juce::KeyPress&)> onKey;

private:
    struct Row final : juce::Component
    {
        Row (PocketPanel&, juce::int64 trackID, int drumGroup, const juce::String& name);
        void resized() override;

        const juce::int64 trackID;
        const int drumGroup;            // -1: the whole track
        juce::Label label;
        juce::Slider slider;
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override    { update(); }
    void update();
    static float& getValue (Track&, int drumGroup);

    Session& session;
    juce::Viewport viewport;
    juce::Component list;
    std::vector<std::unique_ptr<Row>> rows;
    juce::TextButton straight;
    juce::Label hint;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PocketPanel)
};
