#pragma once

#include "Layout.h"
#include "TrackHeader.h"

/** The windows on the work area. They are dragged by the title and resized at any edge. A click brings one to the front,
    except in one that fills the area: that is the background until its title is clicked. */
class Workspace final : public juce::Component
{
public:
    Workspace();
    ~Workspace() override;

    using Place = std::function<void (juce::Rectangle<int>)>;

    /** place: needed for a window with more than one component. */
    void add (const juce::String& id, const juce::String& name, std::vector<juce::Component*>, juce::Point<int> smallest, Place place = {});

    juce::StringArray getWindows() const;       // all there are
    juce::String getName (const juce::String& id) const;
    void setTitle (const juce::String& id, const juce::String&);

    std::function<void()> onChange;             // opened or closed
    std::function<void()> onArranged;           // moved, resized or brought to the front

    void setLayout (Layout);
    const Layout& getLayout() const noexcept    { return layout; }
    bool shows (const juce::String& id) const   { return layout.shows (id); }
    void show (const juce::String& id, bool);

    /** Opens it, brings it to the front if others hide it, or closes it. */
    void toggle (const juce::String& id);
    void tidy();

    /** Puts everything in its place, after a change inside a window too. */
    void refresh();

    /** The components belong to another parent for a while. */
    void release (juce::Component& to);
    void takeBack();

    void paint (juce::Graphics&) override;
    void resized() override                     { refresh(); }
    void mouseDown (const juce::MouseEvent&) override;

private:
    class Frame;

    Frame* find (const juce::String& id) const;
    std::vector<juce::Rectangle<int>> getOthers (const Frame&) const;
    void changed();
    void arranged();

    Layout layout;
    std::vector<std::unique_ptr<Frame>> frames;
    bool released = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Workspace)
};
