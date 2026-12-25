#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <juce_graphics/juce_graphics.h>

/** Where the windows on the work area are. Each has a place of its own and may lie over others, none ever moves another.
    Places are kept as parts of the area, so that they suit any screen. */
class Layout
{
public:
    struct Window
    {
        juce::String id;
        juce::Rectangle<double> area;
        bool open = true, filled = false;       // filled: over the whole area. The place is kept for later
    };

    /** From the back to the front, with those that are closed. */
    const std::vector<Window>& getWindows() const noexcept      { return windows; }
    bool isEmpty() const noexcept               { return windows.empty(); }

    bool shows (const juce::String& id) const;
    bool isFilled (const juce::String& id) const;

    /** True if others hide a good part of it. */
    bool isCovered (const juce::String& id) const;

    /** Brings it to the front, where it was the last time or where there is room. */
    void open (const juce::String& id);
    void close (const juce::String& id);
    bool toFront (const juce::String& id);      // false: it was there already
    void setFilled (const juce::String& id, bool);

    void setArea (const juce::String& id, juce::Rectangle<int> area, juce::Rectangle<int> whole);

    /** In pixels. Its title can always be reached. */
    juce::Rectangle<int> getArea (const juce::String& id, juce::Rectangle<int> whole, juce::Point<int> smallest) const;

    /** All open ones side by side. */
    void tidy();

    /** The tracks over the whole area, everything else closed. */
    static Layout getUsual();

    /** Edges that are near to those of the others or of the area snap to them. */
    static juce::Rectangle<int> snapMoved (juce::Rectangle<int> area, const std::vector<juce::Rectangle<int>>& others);

    struct Edges { bool left = false, right = false, top = false, bottom = false; };

    static juce::Rectangle<int> snapResized (juce::Rectangle<int> before, Edges, juce::Point<int> distance, juce::Point<int> smallest,
                                             const std::vector<juce::Rectangle<int>>& others);

    juce::String toString() const;

    /** Unknown windows and those that come twice are left out. Also reads what 0.50 has written. */
    static Layout fromString (const juce::String&, const juce::StringArray& known);

    static constexpr int titleHeight = 24, snapDistance = 8;

private:
    Window* find (const juce::String& id);
    const Window* find (const juce::String& id) const   { return const_cast<Layout*> (this)->find (id); }
    juce::Rectangle<double> findRoom (const juce::String& id) const;

    std::vector<Window> windows;
};
