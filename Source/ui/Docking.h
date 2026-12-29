#pragma once

#include "TrackHeader.h"

#include <array>
#include <functional>
#include <memory>
#include <vector>

/** The five main areas that move on their own. Transport stays fixed. */
enum class DockId { Browser, Arrange, Mixer, Inspector, Editor, Count };

inline constexpr int dockPanelCount = (int) DockId::Count;

juce::String dockTitle (DockId);

/** One dockable panel: a header to drag, and the existing view underneath. */
class DockFrame final : public juce::Component
{
public:
    DockFrame (DockId, juce::Component& content);

    DockId getId() const noexcept                       { return id; }
    juce::Component& getContent() noexcept              { return *content; }

    std::function<void (DockFrame&, const juce::MouseEvent&)> onDragStart, onDrag, onDragEnd;
    std::function<void (int tab)> onTab;

    void setTabs (const juce::StringArray& names, int active);
    void setFloating (bool);
    bool isFloating() const noexcept                    { return floating; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    DockId id;
    juce::Component* content = nullptr;
    juce::StringArray tabs;
    int activeTab = 0;
    bool floating = false;
    bool dragging = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DockFrame)
};

/** Docks, floats, splits and tabs for the main panels. */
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

    /** The browser sits in a side drawer unless it is a floating window. */
    void setBrowserDrawerOpen (bool);
    bool isBrowserDrawerOpen() const noexcept           { return drawerOpen; }
    bool isBrowserInDrawer() const noexcept             { return browserDrawer; }

    void load (const juce::String& xml);
    juce::String save() const;
    void closeFloats();
    void dismissFloat (DockId);
    void floatMoved (DockId);

    std::function<void()> onLayoutChanged;
    std::function<void (DockId)> onPanelClosed;
    std::function<bool (const juce::KeyPress&)> onKey;

    void paint (juce::Graphics&) override;
    void resized() override;

    void beginDrag (DockFrame&, const juce::MouseEvent&);
    void dragTo (const juce::MouseEvent&);
    void endDrag (const juce::MouseEvent&);
    void selectTab (DockId group, int tab);

private:
    struct Node
    {
        enum Kind { Split, Tabs, Leaf } kind = Leaf;
        bool vertical = false;
        float ratio = 0.5f;
        DockId panel = DockId::Browser;
        std::vector<DockId> tabs;
        int active = 0;
        std::unique_ptr<Node> first, second;
    };

    struct FloatSlot
    {
        std::unique_ptr<juce::DocumentWindow> window;
        juce::Rectangle<int> bounds;
        bool open = false;
    };

    class Overlay;

    static std::unique_ptr<Node> makeLeaf (DockId);
    static std::unique_ptr<Node> makeDefault();
    static std::unique_ptr<Node> clone (const Node&);
    static bool contains (const Node&, DockId);
    static DockId firstPanel (const Node&);
    std::unique_ptr<Node> pruned (const Node&) const;
    void removeFrom (std::unique_ptr<Node>&, DockId);
    void insertBeside (std::unique_ptr<Node>&, DockId moving, DockId target, int side);
    void insertTab (std::unique_ptr<Node>&, DockId moving, DockId target);
    void restoreDefaultSlot (DockId);
    bool wanted (DockId) const;
    bool floating (DockId) const;
    DockFrame* frame (DockId);
    void rebuild();
    void relayout();
    bool nodeShown (const Node&) const;
    juce::Rectangle<int> workArea() const;
    void layoutDrawer (juce::Rectangle<int>&);
    void layoutNode (Node&, juce::Rectangle<int>);
    void collectSplitters (Node&, juce::Rectangle<int>);
    void placeSplitters (Node&, juce::Rectangle<int>, int& index);
    Node* hitNode (Node&, juce::Point<int>, juce::Rectangle<int>, juce::Rectangle<int>& area) const;
    void showFloat (DockId, juce::Rectangle<int>);
    void hideFloat (DockId, bool keepBounds);
    void keepBrowserInDrawer (bool open);
    void rememberFloat (DockId);
    void changed();
    juce::XmlElement* writeNode (const Node&) const;
    std::unique_ptr<Node> readNode (const juce::XmlElement&) const;

    std::array<std::unique_ptr<DockFrame>, dockPanelCount> frames;
    std::array<bool, dockPanelCount> want {};
    std::array<FloatSlot, dockPanelCount> floats;
    std::unique_ptr<Node> root;
    std::unique_ptr<Overlay> overlay;
    std::unique_ptr<juce::Component> drawerHandle;
    std::unique_ptr<juce::Component> drawerSplit;
    std::vector<std::unique_ptr<juce::Component>> splitters;

    bool browserDrawer = true;
    bool drawerOpen = false;
    int drawerWidth = 268;
    int drawerWidthBefore = 268;
    Node* dragSplit = nullptr;
    float dragRatio = 0.5f;

    DockId dragging = DockId::Count;
    juce::Point<int> dragOffset;
    int hoverSide = -1;          // 0 left, 1 right, 2 top, 3 bottom, 4 tab
    DockId hoverTarget = DockId::Count;
    juce::Rectangle<int> hoverArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DockHost)
};
