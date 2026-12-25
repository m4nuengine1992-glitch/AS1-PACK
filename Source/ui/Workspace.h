#pragma once

#include "Layout.h"
#include "TrackHeader.h"

/** Places panels as a Layout says. Each one can be dragged somewhere else by its title, and the lines between them change their sizes.
    The panels are children of the parent, like this component, which lies behind them. */
class Workspace final : public juce::Component
{
public:
    Workspace();
    ~Workspace() override;

    using Place = std::function<void (juce::Rectangle<int>)>;

    /** place: for a panel that is more than one component. */
    void add (const juce::String& id, const juce::String& name, juce::Component&, juce::Point<int> smallest, Place place = {});

    juce::StringArray getPanels() const;        // all there are
    juce::String getName (const juce::String& id) const;

    std::function<void()> onChange;             // moved, closed or resized by the user

    void setLayout (Layout);
    Layout& getLayout() noexcept                { return layout; }
    bool shows (const juce::String& id) const   { return layout.contains (id); }

    void setTitlesShown (bool);
    bool showsTitles() const noexcept           { return titlesShown; }

    /** Places everything in this area of the parent. */
    void place (juce::Rectangle<int>);

private:
    class Title;
    class Line;
    struct Preview;

    struct Panel
    {
        juce::String id, name;
        juce::Component* component;
        juce::Point<int> smallest;
        Place place;
        std::unique_ptr<Title> title;
        juce::Rectangle<int> area;              // in here, with its title
    };

    struct Target
    {
        juce::String panel;                     // empty: everything
        bool swaps = false;
        Layout::Side side = Layout::Side::left;
        juce::Rectangle<int> area;
    };

    static constexpr int gap = 8, titleHeight = 18;
    static constexpr double newShare = 0.4;

    Panel* find (const juce::String& id);
    std::optional<Target> findTarget (const juce::String& dragged, juce::Point<int>);
    void showTarget (const std::optional<Target>&);
    void drop (const juce::String& dragged, juce::Point<int>);
    void changed();

    Layout layout;
    bool titlesShown = true;
    std::vector<std::unique_ptr<Panel>> panels;
    std::vector<std::unique_ptr<Line>> lines;
    std::unique_ptr<Preview> preview;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Workspace)
};
