#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <juce_graphics/juce_graphics.h>

/** How panels share an area without gaps: it is split in two again and again, each part with its share. */
class Layout
{
public:
    enum class Side { left, right, top, bottom };

    struct Node
    {
        juce::String panel;                     // empty: split in two
        bool sideBySide = false;                // otherwise one above the other
        double share = 0.5;                     // of the first one
        std::unique_ptr<Node> first, second;
    };

    Layout() = default;
    explicit Layout (const juce::String& panel);
    Layout (const Layout&);
    Layout& operator= (const Layout&);
    Layout (Layout&&) = default;
    Layout& operator= (Layout&&) = default;

    bool contains (const juce::String& panel) const;
    juce::StringArray getPanels() const;

    /** Next to another panel, or next to everything if the target is empty. share is the part of the new one.
        A panel that is there already moves. */
    void dock (const juce::String& panel, const juce::String& target, Side, double share);

    /** The last one stays. */
    bool remove (const juce::String& panel);
    void swap (const juce::String&, const juce::String&);

    /** Another panel in the same place. */
    void replace (const juce::String& panel, const juce::String& by);

    using GetMinimum = std::function<juce::Point<int> (const juce::String& panel)>;

    struct Place { juce::String panel; juce::Rectangle<int> area; };

    /** A line between two areas. Dragging it changes the share. */
    struct Line { Node* node; juce::Rectangle<int> area, whole; };

    struct Arrangement
    {
        std::vector<Place> places;
        std::vector<Line> lines;                // valid until the layout is changed
    };

    Arrangement arrange (juce::Rectangle<int> area, int gap, const GetMinimum&);

    juce::String toString() const;

    /** Unknown panels and those that come twice are left out. Without any panel left the result is empty. */
    static Layout fromString (const juce::String&, const juce::StringArray& known);

    bool isEmpty() const                        { return root == nullptr; }

private:
    std::unique_ptr<Node> root;
};
