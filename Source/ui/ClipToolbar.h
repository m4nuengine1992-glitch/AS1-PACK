#pragma once

#include "ArrangeView.h"
#include "Shortcuts.h"

#include <optional>
#include <set>

/** The bar above the tracks: what the mouse does with clips, and what can be done with those that are selected. */
class ClipToolbar final : public juce::Component
{
public:
    ClipToolbar (Session&, ArrangeView&);
    ~ClipToolbar() override;

    static constexpr int height = 38;

    /** Clips are on the clipboard now, and not notes. */
    std::function<void()> onCopied;

    /** The grid was chosen: its size in beats (0: as the zoom has it, one bar: barGrid), or off. */
    std::function<void (bool isOn, double grid)> onGrid;
    void setGrid (bool isOn, double grid);

    /** Call regularly. */
    void update();

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    struct IconButton;
    struct Group
    {
        std::vector<juce::Component*> parts;
        int width = 0;          // of each part
        int rank = 0;           // the highest goes first if there is no room
    };

    IconButton& add (Group&, juce::Path icon, const char* text, std::optional<Action>, std::function<void()>);

    Session& session;
    ArrangeView& arrange;
    std::vector<std::unique_ptr<IconButton>> buttons;
    std::vector<std::pair<ArrangeView::Tool, IconButton*>> tools;
    std::vector<IconButton*> forClips, forAudio;
    IconButton* pasteButton = nullptr;
    IconButton* gainButton = nullptr;
    IconButton* timingButton = nullptr;
    juce::Slider gain { juce::Slider::LinearBar, juce::Slider::NoTextBox }, pitch { juce::Slider::LinearBar, juce::Slider::NoTextBox };
    juce::TextButton pauses { "Pausen" }, breaths { "Atmer" }, doubles { "Doubles" };
    juce::ComboBox grid;
    std::vector<Group> groups;
    std::vector<int> lines;     // between the groups

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClipToolbar)
};
