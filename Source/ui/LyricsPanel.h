#pragma once

#include "TrackHeader.h"

/** The lyrics, one line for each bar. While the song plays, the current one stands large at the top. */
class LyricsPanel final : public juce::Component,
                          private juce::ChangeListener
{
public:
    LyricsPanel (Session&, PlaybackEngine&);
    ~LyricsPanel() override;

    /** Call regularly. */
    void update();

    /** Shows a bar, ready to write. */
    void edit (int bar);

    void resized() override;
    void paint (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;

    /** Everything this window has no use for. */
    std::function<bool (const juce::KeyPress&)> onKey;

private:
    struct Row;

    void changeListenerCallback (juce::ChangeBroadcaster*) override    { refresh(); }
    void refresh();
    void show (int bar);

    Session& session;
    PlaybackEngine& engine;
    juce::Viewport viewport;
    juce::Component list;
    std::vector<std::unique_ptr<Row>> rows;
    int current = -1;       // bar

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LyricsPanel)
};
