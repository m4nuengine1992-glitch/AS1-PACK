#pragma once

#include "TrackHeader.h"

#include <array>
#include <functional>
#include <memory>
#include <vector>

/** The main areas that move on their own. Transport stays fixed. */
enum class DockId { Browser, Arrange, Mixer, Inspector, Editor, Rack, Count };

inline constexpr int dockPanelCount = (int) DockId::Count;

juce::String dockTitle (DockId);

/** One movable panel. The close cross sits in the top-right of the panel itself. */
class DockFrame final : public juce::Component
{
public:
    DockFrame (DockId, juce::Component& content);

    DockId getId() const noexcept                       { return id; }
    juce::Component& getContent() noexcept              { return *content; }

    std::function<void (DockFrame&, const juce::MouseEvent&)> onDragStart, onDrag, onDragEnd;
    std::function<void (DockFrame&, const juce::MouseEvent&)> onResizeStart, onResize, onResizeEnd;
    std::function<void (DockId)> onClose;
    std::function<void (DockFrame&)> onRaise;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    juce::MouseCursor getMouseCursor() override;

private:
    enum class Hit { None, Move, Left, Right, Top, Bottom, TopLeft, TopRight, BottomLeft, BottomRight };

    Hit hitTestEdge (juce::Point<int>) const;
    juce::Rectangle<int> closeArea() const;

    struct CloseButton final : public juce::Component
    {
        std::function<void()> onClose;
        bool hot = false;

        void paint (juce::Graphics& g) override
        {
            g.setColour (hot ? Colours::text : Colours::dim);
            g.drawLine (4.0f, 4.0f, (float) getWidth() - 4.0f, (float) getHeight() - 4.0f, 1.6f);
            g.drawLine ((float) getWidth() - 4.0f, 4.0f, 4.0f, (float) getHeight() - 4.0f, 1.6f);
        }

        void mouseEnter (const juce::MouseEvent&) override { hot = true; repaint(); }
        void mouseExit (const juce::MouseEvent&) override  { hot = false; repaint(); }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (getLocalBounds().contains (e.getPosition()) && onClose)
                onClose();
        }
    };

    DockId id;
    juce::Component* content = nullptr;
    CloseButton close;
    Hit hover = Hit::None;
    Hit active = Hit::None;
    bool dragging = false;
    bool closeHot = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DockFrame)
};

/** Free windows on the track-lane surface. Nearby edges dock; a docked panel can be dragged free. */
class DockHost final : public juce::Component
{
public:
    DockHost();
    ~DockHost() override;

    void setPanel (DockId, juce::Component& content);
    void setPanelWanted (DockId, bool);
    bool isPanelWanted (DockId) const;
    bool isPanelFloating (DockId) const;
    void dockPanel (DockId);

    void setBrowserDrawerOpen (bool);
    bool isBrowserDrawerOpen() const noexcept           { return wanted (DockId::Browser); }
    bool isBrowserInDrawer() const noexcept             { return false; }

    void load (const juce::String& xml);
    juce::String save() const;
    void closeFloats();
    void dismissFloat (DockId);
    void floatMoved (DockId);

    juce::StringArray closedTitles() const;
    void showClosedMenu (juce::Component& target);

    std::function<void()> onLayoutChanged;
    std::function<void (DockId)> onPanelClosed;
    std::function<void (DockId)> onPanelOpened;
    std::function<bool (const juce::KeyPress&)> onKey;

    void paint (juce::Graphics&) override;
    void resized() override;

    void beginDrag (DockFrame&, const juce::MouseEvent&);
    void dragTo (const juce::MouseEvent&);
    void endDrag (const juce::MouseEvent&);
    void beginResize (DockFrame&, const juce::MouseEvent&);
    void resizeTo (const juce::MouseEvent&);
    void endResize (const juce::MouseEvent&);
    void closePanel (DockId);
    void raisePanel (DockId);

private:
    struct Slot
    {
        juce::Rectangle<int> bounds;
        bool open = false;
        bool placed = false;
    };

    static int indexOf (DockId id)                      { return (int) id; }
    bool wanted (DockId) const;
    DockFrame* frame (DockId);
    void placeDefaults();
    void applyBounds();
    void clampSlot (Slot&);
    void snapPanel (DockId);
    void keepOnSurface (DockId);
    void separateFromOthers (DockId);
    juce::Rectangle<int> defaultBounds (DockId) const;
    void changed();

    std::array<std::unique_ptr<DockFrame>, dockPanelCount> frames;
    std::array<Slot, dockPanelCount> slots {};
    bool laidOut = false;
    juce::Point<int> lastHostSize;

    DockId dragging = DockId::Count;
    DockId resizing = DockId::Count;
    juce::Point<int> dragOffset;
    juce::Rectangle<int> resizeStart;
    juce::Point<int> resizeOrigin;
    int resizeHit = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DockHost)
};
