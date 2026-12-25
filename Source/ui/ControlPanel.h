#pragma once

#include "ControlSurface.h"
#include "TrackHeader.h"

#include <set>

/** The name on screen, with that of the function for actions. */
juce::String describeTarget (const ControlSurface&, const juce::String& target);

/** Lies over the window while linking. Everything a controller can turn has a frame, a click picks it. */
class ControlOverlay final : public juce::Component
{
public:
    explicit ControlOverlay (ControlSurface&);

    std::function<void()> onPick;

    void paint (juce::Graphics&) override;
    bool hitTest (int x, int y) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::String getTarget (const juce::Component&) const;
    juce::String findTarget (juce::Point<int>);
    void collect (juce::Component&, std::vector<std::pair<juce::Rectangle<int>, juce::String>>&);

    ControlSurface& surface;
    bool looksThrough = false;
};

/** What is connected, what it sends, and what it turns. */
class ControlPanel final : public juce::Component,
                           private juce::Timer
{
public:
    explicit ControlPanel (ControlSurface&);
    ~ControlPanel() override;

    std::function<void (bool)> onLearn;             // the overlay comes and goes with it
    std::function<void (bool)> onPickup;
    std::function<bool (const juce::KeyPress&)> onKey;

    void setDevices (const juce::StringArray& open, const juce::StringArray& failed);
    void setPickup (bool);
    void hear (const ControlMove&);
    void refresh();
    void setLearning (bool);

    void resized() override;
    void paint (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    struct Row;

    void timerCallback() override;
    void showTargets();
    void updateHint();

    ControlSurface& surface;
    juce::Label devices, received, hint;
    juce::TextButton learnButton { "Zuweisen" }, targetButton { "Funktion..." }, mackieButton { "Mackie Control" }, clearButton { utf8 ("Alle löschen") };
    juce::ToggleButton pickup { utf8 ("Sprünge vermeiden") };
    juce::Viewport viewport;
    juce::Component list;
    std::vector<std::unique_ptr<Row>> rows;
    std::vector<ControlLink> shown;
    juce::String shownNames;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ControlPanel)
};
