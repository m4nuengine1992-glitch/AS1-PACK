#pragma once

#include "TrackHeader.h"

/** All steps of the undo history, the oldest on top. A click goes back or forth to the state after a step. */
class HistoryPanel final : public juce::Component,
                           private juce::ListBoxModel,
                           private juce::ChangeListener
{
public:
    explicit HistoryPanel (Session&);
    ~HistoryPanel() override;

    void resized() override;
    void paint (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;

    /** Everything this window has no use for, like the space bar. */
    std::function<bool (const juce::KeyPress&)> onKey;

private:
    int getNumRows() override                                           { return (int) steps.size() + 1; }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override     { update(); }
    void visibilityChanged() override                                   { update(); }
    void update();

    Session& session;
    std::vector<Session::HistoryStep> steps;
    juce::Label hint;
    juce::ListBox list;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HistoryPanel)
};
