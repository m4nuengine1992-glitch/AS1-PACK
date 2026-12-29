#include "Docking.h"
#include "WindowLook.h"

namespace
{
constexpr int headerH = 28;
constexpr int splitW = 6;
constexpr int minPanel = 120;

int indexOf (DockId id)     { return (int) id; }

juce::String idName (DockId id)
{
    switch (id)
    {
        case DockId::Browser:   return "browser";
        case DockId::Arrange:   return "arrange";
        case DockId::Mixer:     return "mixer";
        case DockId::Inspector: return "inspector";
        case DockId::Editor:    return "editor";
        case DockId::Count:     break;
    }

    return {};
}

DockId idFrom (const juce::String& name)
{
    if (name == "arrange")    return DockId::Arrange;
    if (name == "mixer")      return DockId::Mixer;
    if (name == "inspector")  return DockId::Inspector;
    if (name == "editor")     return DockId::Editor;
    return DockId::Browser;
}

class SplitBar final : public juce::Component
{
public:
    SplitBar (bool uprightIn, std::function<void()> start, std::function<void (int)> move)
        : upright (uprightIn), onStart (std::move (start)), onMove (std::move (move))
    {
        setMouseCursor (upright ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (isMouseOverOrDragging() ? Colours::accent : Colours::outline);
        g.fillRoundedRectangle ((upright ? getLocalBounds().withSizeKeepingCentre (3, 36)
                                         : getLocalBounds().withSizeKeepingCentre (36, 3)).toFloat(), 1.5f);
    }

    void mouseDown (const juce::MouseEvent&) override    { if (onStart) onStart(); }
    void mouseDrag (const juce::MouseEvent& e) override  { if (onMove) onMove (upright ? e.getDistanceFromDragStartX() : e.getDistanceFromDragStartY()); }

private:
    bool upright = false;
    std::function<void()> onStart;
    std::function<void (int)> onMove;
};
}

juce::String dockTitle (DockId id)
{
    switch (id)
    {
        case DockId::Browser:   return "Browser";
        case DockId::Arrange:   return "Arrangement";
        case DockId::Mixer:     return "Mixer";
        case DockId::Inspector: return "Inspector";
        case DockId::Editor:    return "Piano Roll";
        case DockId::Count:     break;
    }

    return {};
}

//==============================================================================
DockFrame::DockFrame (DockId which, juce::Component& view)  : id (which), content (&view)
{
    addAndMakeVisible (*content);
    setWantsKeyboardFocus (false);
}

void DockFrame::setTabs (const juce::StringArray& names, int active)
{
    tabs = names;
    activeTab = juce::jlimit (0, juce::jmax (0, names.size() - 1), active);
    resized();
    repaint();
}

void DockFrame::setFloating (bool now)
{
    floating = now;
    repaint();
}

void DockFrame::paint (juce::Graphics& g)
{
    g.setColour (Colours::raised);
    g.fillRect (0, 0, getWidth(), headerH);
    g.setColour (Colours::line);
    g.drawHorizontalLine (headerH - 1, 0.0f, (float) getWidth());

    g.setColour (Colours::dim);
    for (int i = 0; i < 3; ++i)
        g.fillRoundedRectangle (8.0f, 8.0f + (float) i * 5.0f, 10.0f, 2.0f, 1.0f);

    if (tabs.size() > 1)
    {
        int x = 26;

        for (int i = 0; i < tabs.size(); ++i)
        {
            const int w = juce::jmax (72, tabs[i].length() * 8 + 16);
            auto tab = juce::Rectangle<int> (x, 3, w, headerH - 6);
            g.setColour (i == activeTab ? Colours::accent.withAlpha (0.22f) : Colours::panel);
            g.fillRoundedRectangle (tab.toFloat(), 6.0f);
            g.setColour (i == activeTab ? Colours::accent : Colours::text);
            g.setFont (juce::FontOptions (12.0f, i == activeTab ? juce::Font::bold : juce::Font::plain));
            g.drawText (tabs[i], tab, juce::Justification::centred);
            x += w + 4;
        }
    }
    else
    {
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (dockTitle (id), 26, 0, getWidth() - 34, headerH, juce::Justification::centredLeft);
    }
}

void DockFrame::resized()
{
    if (content != nullptr)
        content->setBounds (getLocalBounds().withTrimmedTop (headerH));
}

void DockFrame::mouseDown (const juce::MouseEvent& e)
{
    dragging = false;

    if (e.y >= headerH || onDragStart == nullptr)
        return;

    if (tabs.size() > 1)
    {
        int x = 26;

        for (int i = 0; i < tabs.size(); ++i)
        {
            const int w = juce::jmax (72, tabs[i].length() * 8 + 16);

            if (e.x >= x && e.x < x + w)
            {
                if (onTab)
                    onTab (i);

                return;
            }

            x += w + 4;
        }
    }
}

void DockFrame::mouseDrag (const juce::MouseEvent& e)
{
    if (e.getDistanceFromDragStart() < 6 && ! dragging)
        return;

    if (! dragging && onDragStart)
        onDragStart (*this, e);

    dragging = true;

    if (onDrag)
        onDrag (*this, e);
}

void DockFrame::mouseUp (const juce::MouseEvent& e)
{
    if (dragging && onDragEnd)
        onDragEnd (*this, e);

    dragging = false;
}

//==============================================================================
class DockHost::Overlay final : public juce::Component
{
public:
    Overlay()     { setInterceptsMouseClicks (false, false); }

    juce::Rectangle<int> area;
    int side = -1;

    void paint (juce::Graphics& g) override
    {
        if (area.isEmpty())
            return;

        g.setColour (Colours::accent.withAlpha (0.12f));
        g.fillRect (area);

        const auto mark = [&] (juce::Rectangle<int> r, bool on)
        {
            g.setColour (on ? Colours::accent.withAlpha (0.55f) : Colours::raised.withAlpha (0.92f));
            g.fillRoundedRectangle (r.toFloat(), 8.0f);
            g.setColour (on ? Colours::onAccent : Colours::text);
            g.drawRoundedRectangle (r.toFloat(), 8.0f, 1.2f);
        };

        const int s = 36;
        const auto c = area.getCentre();
        mark ({ area.getX() + 10, c.y - s / 2, s, s }, side == 0);
        mark ({ area.getRight() - 10 - s, c.y - s / 2, s, s }, side == 1);
        mark ({ c.x - s / 2, area.getY() + 10, s, s }, side == 2);
        mark ({ c.x - s / 2, area.getBottom() - 10 - s, s, s }, side == 3);
        mark ({ c.x - s / 2, c.y - s / 2, s, s }, side == 4);

        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.setColour (Colours::text);
        g.drawText (utf8 ("Links"), area.getX() + 10, c.y - s / 2, s, s, juce::Justification::centred);
        g.drawText (utf8 ("Rechts"), area.getRight() - 10 - s, c.y - s / 2, s, s, juce::Justification::centred);
        g.drawText (utf8 ("Oben"), c.x - s / 2, area.getY() + 10, s, s, juce::Justification::centred);
        g.drawText (utf8 ("Unten"), c.x - s / 2, area.getBottom() - 10 - s, s, s, juce::Justification::centred);
        g.drawText ("Tab", c.x - s / 2, c.y - s / 2, s, s, juce::Justification::centred);
    }
};

//==============================================================================
DockHost::DockHost()
{
    root = makeDefault();
    overlay = std::make_unique<Overlay>();
    addChildComponent (*overlay);

    struct Handle final : public juce::Component
    {
        explicit Handle (DockHost& hostIn) : host (hostIn)
        {
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (isMouseOver() ? Colours::raised : Colours::panel);
            g.fillRect (getLocalBounds());
            g.setColour (Colours::accent);
            g.fillRoundedRectangle (getLocalBounds().reduced (6, 18).toFloat(), 3.0f);
            g.setColour (Colours::text);
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.saveState();
            g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi,
                                                             (float) getWidth() * 0.5f, (float) getHeight() * 0.5f));
            g.drawText ("Browser", getLocalBounds().withSizeKeepingCentre (getHeight(), getWidth()), juce::Justification::centred);
            g.restoreState();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            host.setBrowserDrawerOpen (! host.isBrowserDrawerOpen());
        }

        DockHost& host;
    };

    drawerHandle = std::make_unique<Handle> (*this);
    addChildComponent (*drawerHandle);

    drawerSplit = std::make_unique<SplitBar> (true,
        [this] { drawerWidthBefore = drawerWidth; },
        [this] (int distance)
        {
            drawerWidth = juce::jlimit (180, 420, drawerWidthBefore + distance);
            relayout();
            changed();
        });
    addChildComponent (*drawerSplit);

    want.fill (true);
    want[indexOf (DockId::Editor)] = false;
    want[indexOf (DockId::Browser)] = true;
}

DockHost::~DockHost()
{
    closeFloats();
}

std::unique_ptr<DockHost::Node> DockHost::makeLeaf (DockId id)
{
    auto node = std::make_unique<Node>();
    node->kind = Node::Leaf;
    node->panel = id;
    return node;
}

std::unique_ptr<DockHost::Node> DockHost::makeDefault()
{
    auto centre = std::make_unique<Node>();
    centre->kind = Node::Split;
    centre->vertical = true;
    centre->ratio = 0.58f;
    centre->first = makeLeaf (DockId::Arrange);
    auto bottom = std::make_unique<Node>();
    bottom->kind = Node::Split;
    bottom->vertical = true;
    bottom->ratio = 0.46f;
    bottom->first = makeLeaf (DockId::Editor);
    bottom->second = makeLeaf (DockId::Mixer);
    centre->second = std::move (bottom);

    auto body = std::make_unique<Node>();
    body->kind = Node::Split;
    body->ratio = 0.78f;
    body->first = std::move (centre);
    body->second = makeLeaf (DockId::Inspector);

    auto all = std::make_unique<Node>();
    all->kind = Node::Split;
    all->ratio = 0.18f;
    all->first = makeLeaf (DockId::Browser);
    all->second = std::move (body);
    return all;
}

std::unique_ptr<DockHost::Node> DockHost::clone (const Node& node)
{
    auto copy = std::make_unique<Node>();
    copy->kind = node.kind;
    copy->vertical = node.vertical;
    copy->ratio = node.ratio;
    copy->panel = node.panel;
    copy->tabs = node.tabs;
    copy->active = node.active;

    if (node.first != nullptr)
        copy->first = clone (*node.first);

    if (node.second != nullptr)
        copy->second = clone (*node.second);

    return copy;
}

bool DockHost::contains (const Node& node, DockId id)
{
    if (node.kind == Node::Leaf)
        return node.panel == id;

    if (node.kind == Node::Tabs)
        return std::find (node.tabs.begin(), node.tabs.end(), id) != node.tabs.end();

    return (node.first != nullptr && contains (*node.first, id))
        || (node.second != nullptr && contains (*node.second, id));
}

DockId DockHost::firstPanel (const Node& node)
{
    if (node.kind == Node::Leaf)
        return node.panel;

    if (node.kind == Node::Tabs && ! node.tabs.empty())
        return node.tabs.front();

    if (node.first != nullptr)
        return firstPanel (*node.first);

    if (node.second != nullptr)
        return firstPanel (*node.second);

    return DockId::Arrange;
}

bool DockHost::wanted (DockId id) const
{
    return id != DockId::Count && want[indexOf (id)];
}

bool DockHost::floating (DockId id) const
{
    return id != DockId::Count && floats[indexOf (id)].open;
}

DockFrame* DockHost::frame (DockId id)
{
    return id == DockId::Count ? nullptr : frames[indexOf (id)].get();
}

bool DockHost::isPanelWanted (DockId id) const     { return wanted (id); }
bool DockHost::isPanelFloating (DockId id) const    { return floating (id); }

std::unique_ptr<DockHost::Node> DockHost::pruned (const Node& node) const
{
    if (node.kind == Node::Leaf)
        return wanted (node.panel) && ! floating (node.panel) ? makeLeaf (node.panel) : nullptr;

    if (node.kind == Node::Tabs)
    {
        auto copy = std::make_unique<Node>();
        copy->kind = Node::Tabs;

        for (auto id : node.tabs)
            if (wanted (id) && ! floating (id))
                copy->tabs.push_back (id);

        if (copy->tabs.empty())
            return nullptr;

        if (copy->tabs.size() == 1)
            return makeLeaf (copy->tabs.front());

        copy->active = juce::jlimit (0, (int) copy->tabs.size() - 1, node.active);
        copy->panel = copy->tabs[(size_t) copy->active];
        return copy;
    }

    auto left = node.first != nullptr ? pruned (*node.first) : nullptr;
    auto right = node.second != nullptr ? pruned (*node.second) : nullptr;

    if (left == nullptr)
        return right;

    if (right == nullptr)
        return left;

    auto copy = std::make_unique<Node>();
    copy->kind = Node::Split;
    copy->vertical = node.vertical;
    copy->ratio = node.ratio;
    copy->first = std::move (left);
    copy->second = std::move (right);
    return copy;
}

void DockHost::removeFrom (std::unique_ptr<Node>& node, DockId id)
{
    if (node == nullptr)
        return;

    if (node->kind == Node::Leaf)
    {
        if (node->panel == id)
            node.reset();

        return;
    }

    if (node->kind == Node::Tabs)
    {
        node->tabs.erase (std::remove (node->tabs.begin(), node->tabs.end(), id), node->tabs.end());

        if (node->tabs.empty())
            node.reset();
        else if (node->tabs.size() == 1)
            node = makeLeaf (node->tabs.front());
        else
            node->active = juce::jlimit (0, (int) node->tabs.size() - 1, node->active);

        return;
    }

    removeFrom (node->first, id);
    removeFrom (node->second, id);

    if (node->first == nullptr)
        node = std::move (node->second);
    else if (node->second == nullptr)
        node = std::move (node->first);
}

void DockHost::insertBeside (std::unique_ptr<Node>& node, DockId moving, DockId target, int side)
{
    if (node == nullptr)
    {
        node = makeLeaf (moving);
        return;
    }

    if ((node->kind == Node::Leaf && node->panel == target)
        || (node->kind == Node::Tabs && std::find (node->tabs.begin(), node->tabs.end(), target) != node->tabs.end()))
    {
        auto existing = std::move (node);
        auto split = std::make_unique<Node>();
        split->kind = Node::Split;
        split->vertical = side >= 2;
        const bool movingFirst = side == 0 || side == 2;
        split->ratio = movingFirst ? 0.28f : 0.72f;
        split->first = movingFirst ? makeLeaf (moving) : std::move (existing);
        split->second = movingFirst ? std::move (existing) : makeLeaf (moving);
        node = std::move (split);
        return;
    }

    if (node->kind == Node::Split)
    {
        if (node->first != nullptr && contains (*node->first, target))
            insertBeside (node->first, moving, target, side);
        else
            insertBeside (node->second, moving, target, side);
    }
}

void DockHost::insertTab (std::unique_ptr<Node>& node, DockId moving, DockId target)
{
    if (node == nullptr)
    {
        node = makeLeaf (moving);
        return;
    }

    if (node->kind == Node::Leaf && node->panel == target)
    {
        auto tabs = std::make_unique<Node>();
        tabs->kind = Node::Tabs;
        tabs->tabs = { target, moving };
        tabs->active = 1;
        tabs->panel = moving;
        node = std::move (tabs);
        return;
    }

    if (node->kind == Node::Tabs && std::find (node->tabs.begin(), node->tabs.end(), target) != node->tabs.end())
    {
        if (std::find (node->tabs.begin(), node->tabs.end(), moving) == node->tabs.end())
            node->tabs.push_back (moving);

        node->active = (int) node->tabs.size() - 1;
        node->panel = moving;
        return;
    }

    if (node->kind == Node::Split)
    {
        if (node->first != nullptr && contains (*node->first, target))
            insertTab (node->first, moving, target);
        else
            insertTab (node->second, moving, target);
    }
}

void DockHost::restoreDefaultSlot (DockId id)
{
    if (root != nullptr && contains (*root, id))
        return;

    auto fallback = makeDefault();

    if (root == nullptr)
    {
        root = std::move (fallback);
        return;
    }

    // Put it back where the production layout expects it.
    const DockId neighbour = id == DockId::Browser ? DockId::Arrange
                           : id == DockId::Inspector ? DockId::Arrange
                           : id == DockId::Mixer ? DockId::Arrange
                           : id == DockId::Editor ? DockId::Arrange
                           : DockId::Browser;
    const int side = id == DockId::Browser ? 0 : id == DockId::Inspector ? 1 : 3;
    insertBeside (root, id, contains (*root, neighbour) ? neighbour : firstPanel (*root), side);
}

void DockHost::setPanel (DockId id, juce::Component& content)
{
    auto& slot = frames[indexOf (id)];
    slot = std::make_unique<DockFrame> (id, content);
    slot->onDragStart = [this] (DockFrame& f, const juce::MouseEvent& e) { beginDrag (f, e); };
    slot->onDrag = [this] (DockFrame&, const juce::MouseEvent& e) { dragTo (e); };
    slot->onDragEnd = [this] (DockFrame&, const juce::MouseEvent& e) { endDrag (e); };
    slot->onTab = [this, id] (int tab) { selectTab (id, tab); };
    addChildComponent (*slot);
}

void DockHost::keepBrowserInDrawer (bool open)
{
    browserDrawer = true;
    drawerOpen = open;
    want[indexOf (DockId::Browser)] = true;
    hideFloat (DockId::Browser, true);
    floats[indexOf (DockId::Browser)].bounds = {};
}

void DockHost::setPanelWanted (DockId id, bool should)
{
    if (id == DockId::Browser)
    {
        if (should && floating (id) && floats[indexOf (id)].bounds.getWidth() > 40)
        {
            want[indexOf (id)] = true;
            showFloat (id, floats[indexOf (id)].bounds);
            rebuild();
            changed();
            return;
        }

        keepBrowserInDrawer (should);
        rebuild();
        changed();
        return;
    }

    want[indexOf (id)] = should;

    if (! should)
        hideFloat (id, true);
    else if (floating (id) || floats[indexOf (id)].open)
        showFloat (id, floats[indexOf (id)].bounds.getWidth() > 40 ? floats[indexOf (id)].bounds
                                                                   : juce::Rectangle<int> (80, 80, 420, 320));
    else if (floats[indexOf (id)].bounds.getWidth() > 40 && floats[indexOf (id)].open)
        showFloat (id, floats[indexOf (id)].bounds);
    else if (root == nullptr || ! contains (*root, id))
        restoreDefaultSlot (id);

    rebuild();
    changed();
}

void DockHost::dockPanel (DockId id)
{
    if (id == DockId::Browser)
    {
        keepBrowserInDrawer (true);
        rebuild();
        changed();
        return;
    }

    hideFloat (id, true);
    floats[indexOf (id)].bounds = {};
    want[indexOf (id)] = true;

    if (root == nullptr || ! contains (*root, id))
        restoreDefaultSlot (id);

    rebuild();
    changed();
}

void DockHost::setBrowserDrawerOpen (bool open)
{
    keepBrowserInDrawer (open);
    rebuild();
    changed();
}

void DockHost::showFloat (DockId id, juce::Rectangle<int> bounds)
{
    auto* panel = frame (id);

    if (panel == nullptr)
        return;

    auto& slot = floats[indexOf (id)];
    slot.bounds = bounds;
    slot.open = true;

    if (slot.window == nullptr)
    {
        struct FloatWindow final : public juce::DocumentWindow
        {
            FloatWindow (DockHost& hostIn, DockId which)
                : DocumentWindow (dockTitle (which), Colours::background, allButtons), host (hostIn), id (which)
            {
                setUsingNativeTitleBar (true);
                setResizable (true, false);
                setResizeLimits (240, 160, 4000, 3000);
            }

            void closeButtonPressed() override
            {
                host.dismissFloat (id);
            }

            bool keyPressed (const juce::KeyPress& key) override
            {
                return host.onKey != nullptr && host.onKey (key);
            }

            void moved() override
            {
                DocumentWindow::moved();
                host.floatMoved (id);
            }

            void resized() override
            {
                DocumentWindow::resized();
                host.floatMoved (id);
            }

            DockHost& host;
            DockId id;
        };

        slot.window = std::make_unique<FloatWindow> (*this, id);
        WindowLook::darkenTitleBar (*slot.window);
        slot.window->setAlwaysOnTop (true);
    }

    panel->setFloating (true);
    panel->setTabs ({}, 0);
    slot.window->setContentNonOwned (panel, true);
    slot.window->setBounds (bounds);
    slot.window->setVisible (true);
    slot.window->setAlwaysOnTop (true);
    slot.window->toFront (true);
}

void DockHost::hideFloat (DockId id, bool keepBounds)
{
    auto& slot = floats[indexOf (id)];

    if (slot.window != nullptr)
    {
        if (keepBounds)
            slot.bounds = slot.window->getBounds();

        slot.window->clearContentComponent();
        slot.window->setVisible (false);
    }

    slot.open = false;

    if (auto* panel = frame (id))
    {
        panel->setFloating (false);
        addChildComponent (*panel);
    }
}

void DockHost::dismissFloat (DockId id)
{
    hideFloat (id, true);

    if (id == DockId::Browser)
        keepBrowserInDrawer (false);
    else
        want[indexOf (id)] = false;

    rebuild();
    changed();

    if (onPanelClosed)
        onPanelClosed (id);
}

void DockHost::floatMoved (DockId id)
{
    rememberFloat (id);
}

void DockHost::rememberFloat (DockId id)
{
    auto& slot = floats[indexOf (id)];

    if (slot.window != nullptr && slot.open)
    {
        slot.bounds = slot.window->getBounds();
        changed();
    }
}

void DockHost::closeFloats()
{
    for (int i = 0; i < dockPanelCount; ++i)
        hideFloat ((DockId) i, true);

    for (auto& slot : floats)
        slot.window.reset();
}

void DockHost::beginDrag (DockFrame& panel, const juce::MouseEvent& e)
{
    dragging = panel.getId();
    dragOffset = e.getEventRelativeTo (&panel).getPosition();

    if (! floating (dragging))
    {
        auto screen = panel.localPointToGlobal (juce::Point<int>());
        const int w = juce::jmax (280, panel.getWidth());
        const int h = juce::jmax (200, panel.getHeight());
        if (dragging == DockId::Browser)
            browserDrawer = false;

        removeFrom (root, dragging);
        showFloat (dragging, { screen.x, screen.y, w, h });
        rebuild();
    }

    overlay->setVisible (true);
    overlay->toFront (false);
}

void DockHost::dragTo (const juce::MouseEvent& e)
{
    if (dragging == DockId::Count)
        return;

    const auto screen = e.getScreenPosition();
    auto& slot = floats[indexOf (dragging)];

    if (slot.window != nullptr)
        slot.window->setTopLeftPosition (screen.x - dragOffset.x, screen.y - dragOffset.y);

    const auto local = getLocalPoint (nullptr, screen);
    hoverSide = -1;
    hoverTarget = DockId::Count;
    hoverArea = {};

    if (root != nullptr && getLocalBounds().contains (local))
    {
        juce::Rectangle<int> area;
        if (auto* node = hitNode (*root, local, workArea(), area))
        {
            hoverArea = area;
            hoverTarget = firstPanel (*node);
            const int s = 36;
            const auto c = area.getCentre();
            const juce::Rectangle<int> left { area.getX() + 10, c.y - s / 2, s, s };
            const juce::Rectangle<int> right { area.getRight() - 10 - s, c.y - s / 2, s, s };
            const juce::Rectangle<int> top { c.x - s / 2, area.getY() + 10, s, s };
            const juce::Rectangle<int> bottom { c.x - s / 2, area.getBottom() - 10 - s, s, s };
            const juce::Rectangle<int> tab { c.x - s / 2, c.y - s / 2, s, s };

            if (left.contains (local)) hoverSide = 0;
            else if (right.contains (local)) hoverSide = 1;
            else if (top.contains (local)) hoverSide = 2;
            else if (bottom.contains (local)) hoverSide = 3;
            else if (tab.contains (local) || area.contains (local)) hoverSide = tab.contains (local) ? 4 : -1;

            if (hoverSide < 0)
            {
                const int edge = 28;
                if (local.x < area.getX() + edge) hoverSide = 0;
                else if (local.x > area.getRight() - edge) hoverSide = 1;
                else if (local.y < area.getY() + edge) hoverSide = 2;
                else if (local.y > area.getBottom() - edge) hoverSide = 3;
            }
        }
    }

    overlay->area = hoverArea;
    overlay->side = hoverSide;
    overlay->repaint();
}

void DockHost::endDrag (const juce::MouseEvent&)
{
    overlay->setVisible (false);
    overlay->area = {};
    overlay->side = -1;

    if (dragging == DockId::Count)
        return;

    const auto id = dragging;
    dragging = DockId::Count;

    const auto local = getLocalPoint (nullptr, juce::Desktop::getMousePosition());

    if (id == DockId::Browser)
    {
        if (getLocalBounds().contains (local) && local.x < 48)
            keepBrowserInDrawer (true);
    }
    else if (hoverSide >= 0 && hoverTarget != DockId::Count && hoverTarget != id)
    {
        hideFloat (id, true);
        floats[indexOf (id)].bounds = {};

        if (root == nullptr)
            root = makeDefault();

        removeFrom (root, id);

        if (hoverSide == 4)
            insertTab (root, id, hoverTarget);
        else
            insertBeside (root, id, hoverTarget, hoverSide);
    }

    hoverSide = -1;
    hoverTarget = DockId::Count;
    rebuild();
    changed();
}

void DockHost::selectTab (DockId group, int tab)
{
    const auto walk = [&] (auto&& self, Node& node) -> bool
    {
        if (node.kind == Node::Tabs && std::find (node.tabs.begin(), node.tabs.end(), group) != node.tabs.end())
        {
            node.active = juce::jlimit (0, (int) node.tabs.size() - 1, tab);
            node.panel = node.tabs[(size_t) node.active];
            return true;
        }

        return (node.first != nullptr && self (self, *node.first))
            || (node.second != nullptr && self (self, *node.second));
    };

    if (root != nullptr)
        walk (walk, *root);

    rebuild();
    changed();
}

DockHost::Node* DockHost::hitNode (Node& node, juce::Point<int> point, juce::Rectangle<int> area, juce::Rectangle<int>& found) const
{
    if (! area.contains (point) || ! nodeShown (node))
        return nullptr;

    if (node.kind != Node::Split)
    {
        found = area;
        return &node;
    }

    const bool leftShown = node.first != nullptr && nodeShown (*node.first);
    const bool rightShown = node.second != nullptr && nodeShown (*node.second);

    if (leftShown && ! rightShown)
        return hitNode (*node.first, point, area, found);

    if (rightShown && ! leftShown)
        return hitNode (*node.second, point, area, found);

    auto first = area, second = area;

    if (node.vertical)
    {
        const int cut = juce::jlimit (minPanel, juce::jmax (minPanel, area.getHeight() - minPanel),
                                      juce::roundToInt ((float) area.getHeight() * node.ratio));
        first = area.removeFromTop (cut);
        area.removeFromTop (splitW);
        second = area;
    }
    else
    {
        const int cut = juce::jlimit (minPanel, juce::jmax (minPanel, area.getWidth() - minPanel),
                                      juce::roundToInt ((float) area.getWidth() * node.ratio));
        first = area.removeFromLeft (cut);
        area.removeFromLeft (splitW);
        second = area;
    }

    if (first.contains (point) && node.first != nullptr)
        return hitNode (*node.first, point, first, found);

    if (second.contains (point) && node.second != nullptr)
        return hitNode (*node.second, point, second, found);

    found = first;
    return node.first.get();
}

void DockHost::layoutNode (Node& node, juce::Rectangle<int> area)
{
    if (! nodeShown (node) || area.isEmpty())
        return;

    if (node.kind == Node::Leaf)
    {
        if (auto* panel = frame (node.panel))
        {
            panel->setTabs ({}, 0);
            panel->setVisible (true);
            panel->setBounds (area);
            panel->toFront (false);
        }

        return;
    }

    if (node.kind == Node::Tabs)
    {
        juce::StringArray names;

        for (auto id : node.tabs)
            names.add (dockTitle (id));

        for (int i = 0; i < (int) node.tabs.size(); ++i)
            if (auto* panel = frame (node.tabs[(size_t) i]))
            {
                const bool active = i == node.active;
                panel->setTabs (active ? names : juce::StringArray(), node.active);
                panel->setVisible (active);
                panel->setBounds (area);

                if (active)
                    panel->toFront (false);
            }

        return;
    }

    const bool leftShown = node.first != nullptr && nodeShown (*node.first);
    const bool rightShown = node.second != nullptr && nodeShown (*node.second);

    if (leftShown && ! rightShown)
    {
        layoutNode (*node.first, area);
        return;
    }

    if (rightShown && ! leftShown)
    {
        layoutNode (*node.second, area);
        return;
    }

    auto first = area, second = area;

    if (node.vertical)
    {
        const int cut = juce::jlimit (minPanel, juce::jmax (minPanel, area.getHeight() - minPanel),
                                      juce::roundToInt ((float) area.getHeight() * node.ratio));
        first = area.removeFromTop (cut);
        area.removeFromTop (splitW);
        second = area;
    }
    else
    {
        const int cut = juce::jlimit (minPanel, juce::jmax (minPanel, area.getWidth() - minPanel),
                                      juce::roundToInt ((float) area.getWidth() * node.ratio));
        first = area.removeFromLeft (cut);
        area.removeFromLeft (splitW);
        second = area;
    }

    if (node.first != nullptr)
        layoutNode (*node.first, first);

    if (node.second != nullptr)
        layoutNode (*node.second, second);
}

void DockHost::collectSplitters (Node& node, juce::Rectangle<int> area)
{
    if (node.kind != Node::Split || ! nodeShown (node))
        return;

    const bool leftShown = node.first != nullptr && nodeShown (*node.first);
    const bool rightShown = node.second != nullptr && nodeShown (*node.second);

    if (! leftShown || ! rightShown)
    {
        if (leftShown)
            collectSplitters (*node.first, area);
        else if (rightShown)
            collectSplitters (*node.second, area);

        return;
    }

    auto first = area, second = area;
    juce::Rectangle<int> bar;

    if (node.vertical)
    {
        const int cut = juce::jlimit (minPanel, juce::jmax (minPanel, area.getHeight() - minPanel),
                                      juce::roundToInt ((float) area.getHeight() * node.ratio));
        first = area.removeFromTop (cut);
        bar = area.removeFromTop (splitW);
        second = area;
    }
    else
    {
        const int cut = juce::jlimit (minPanel, juce::jmax (minPanel, area.getWidth() - minPanel),
                                      juce::roundToInt ((float) area.getWidth() * node.ratio));
        first = area.removeFromLeft (cut);
        bar = area.removeFromLeft (splitW);
        second = area;
    }

    Node* split = &node;
    const int span = node.vertical ? first.getHeight() + splitW + second.getHeight()
                                   : first.getWidth() + splitW + second.getWidth();
    auto divider = std::make_unique<SplitBar> (! node.vertical,
        [this, split]
        {
            dragSplit = split;
            dragRatio = split->ratio;
        },
        [this, split, span] (int distance)
        {
            const float delta = span > 0 ? (float) distance / (float) span : 0.0f;
            split->ratio = juce::jlimit (0.12f, 0.88f, dragRatio + delta);
            relayout();
            changed();
        });
    divider->setBounds (bar);
    addAndMakeVisible (*divider);
    splitters.push_back (std::move (divider));

    collectSplitters (*node.first, first);
    collectSplitters (*node.second, second);
}

void DockHost::placeSplitters (Node& node, juce::Rectangle<int> area, int& index)
{
    if (node.kind != Node::Split || ! nodeShown (node))
        return;

    const bool leftShown = node.first != nullptr && nodeShown (*node.first);
    const bool rightShown = node.second != nullptr && nodeShown (*node.second);

    if (! leftShown || ! rightShown)
    {
        if (leftShown)
            placeSplitters (*node.first, area, index);
        else if (rightShown)
            placeSplitters (*node.second, area, index);

        return;
    }

    auto first = area, second = area;
    juce::Rectangle<int> bar;

    if (node.vertical)
    {
        const int cut = juce::jlimit (minPanel, juce::jmax (minPanel, area.getHeight() - minPanel),
                                      juce::roundToInt ((float) area.getHeight() * node.ratio));
        first = area.removeFromTop (cut);
        bar = area.removeFromTop (splitW);
        second = area;
    }
    else
    {
        const int cut = juce::jlimit (minPanel, juce::jmax (minPanel, area.getWidth() - minPanel),
                                      juce::roundToInt ((float) area.getWidth() * node.ratio));
        first = area.removeFromLeft (cut);
        bar = area.removeFromLeft (splitW);
        second = area;
    }

    if (index < (int) splitters.size())
        splitters[(size_t) index++]->setBounds (bar);

    placeSplitters (*node.first, first, index);
    placeSplitters (*node.second, second, index);
}

bool DockHost::nodeShown (const Node& node) const
{
    if (node.kind == Node::Leaf)
    {
        if (node.panel == DockId::Browser && ! floating (DockId::Browser))
            return false;

        return wanted (node.panel) && ! floating (node.panel);
    }

    if (node.kind == Node::Tabs)
    {
        for (auto id : node.tabs)
            if (id != DockId::Browser && wanted (id) && ! floating (id))
                return true;

        return false;
    }

    return (node.first != nullptr && nodeShown (*node.first))
        || (node.second != nullptr && nodeShown (*node.second));
}

juce::Rectangle<int> DockHost::workArea() const
{
    auto area = getLocalBounds();

    if (! floating (DockId::Browser))
        area.removeFromLeft (drawerOpen ? drawerWidth + splitW : 18);

    return area;
}

void DockHost::layoutDrawer (juce::Rectangle<int>& area)
{
    const bool showDrawer = ! floating (DockId::Browser);
    auto* panel = frame (DockId::Browser);

    if (drawerHandle != nullptr)
        drawerHandle->setVisible (showDrawer && ! drawerOpen);

    if (drawerSplit != nullptr)
        drawerSplit->setVisible (showDrawer && drawerOpen);

    if (! showDrawer)
    {
        if (panel != nullptr && ! floating (DockId::Browser))
            panel->setVisible (false);

        return;
    }

    if (! drawerOpen)
    {
        if (drawerHandle != nullptr)
            drawerHandle->setBounds (area.removeFromLeft (18));

        if (panel != nullptr)
            panel->setVisible (false);

        return;
    }

    if (panel != nullptr)
    {
        panel->setTabs ({}, 0);
        panel->setVisible (true);
        panel->setBounds (area.removeFromLeft (drawerWidth));
        panel->toFront (false);
    }

    if (drawerSplit != nullptr)
        drawerSplit->setBounds (area.removeFromLeft (splitW));
}

void DockHost::rebuild()
{
    splitters.clear();

    for (auto& panel : frames)
        if (panel != nullptr && ! floating (panel->getId()))
            panel->setVisible (false);

    auto area = getLocalBounds();
    layoutDrawer (area);

    if (root != nullptr)
        layoutNode (*root, area);

    if (root != nullptr)
        collectSplitters (*root, area);

    overlay->setBounds (getLocalBounds());
    overlay->toFront (false);

    if (drawerHandle != nullptr)
        drawerHandle->toFront (false);
}

void DockHost::relayout()
{
    for (auto& panel : frames)
        if (panel != nullptr && ! floating (panel->getId()))
            panel->setVisible (false);

    auto area = getLocalBounds();
    layoutDrawer (area);

    if (root != nullptr)
        layoutNode (*root, area);

    int index = 0;

    if (root != nullptr)
        placeSplitters (*root, area, index);

    overlay->setBounds (getLocalBounds());
    overlay->toFront (false);

    if (drawerHandle != nullptr)
        drawerHandle->toFront (false);
}

void DockHost::resized()
{
    rebuild();
}

void DockHost::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);
}

void DockHost::changed()
{
    if (onLayoutChanged)
        onLayoutChanged();
}

juce::XmlElement* DockHost::writeNode (const Node& node) const
{
    auto* xml = new juce::XmlElement (node.kind == Node::Split ? "split" : node.kind == Node::Tabs ? "tabs" : "panel");

    if (node.kind == Node::Leaf)
        xml->setAttribute ("id", idName (node.panel));
    else if (node.kind == Node::Tabs)
    {
        xml->setAttribute ("active", node.active);
        juce::StringArray names;

        for (auto id : node.tabs)
            names.add (idName (id));

        xml->setAttribute ("ids", names.joinIntoString (","));
    }
    else
    {
        xml->setAttribute ("vertical", node.vertical);
        xml->setAttribute ("ratio", node.ratio);

        if (node.first != nullptr)
            xml->addChildElement (writeNode (*node.first));

        if (node.second != nullptr)
            xml->addChildElement (writeNode (*node.second));
    }

    return xml;
}

std::unique_ptr<DockHost::Node> DockHost::readNode (const juce::XmlElement& xml) const
{
    if (xml.hasTagName ("panel"))
        return makeLeaf (idFrom (xml.getStringAttribute ("id")));

    if (xml.hasTagName ("tabs"))
    {
        auto node = std::make_unique<Node>();
        node->kind = Node::Tabs;

        for (const auto& name : juce::StringArray::fromTokens (xml.getStringAttribute ("ids"), ",", {}))
            node->tabs.push_back (idFrom (name));

        if (node->tabs.empty())
            return nullptr;

        node->active = juce::jlimit (0, (int) node->tabs.size() - 1, xml.getIntAttribute ("active"));
        node->panel = node->tabs[(size_t) node->active];
        return node;
    }

    if (! xml.hasTagName ("split") || xml.getNumChildElements() < 2)
        return nullptr;

    auto node = std::make_unique<Node>();
    node->kind = Node::Split;
    node->vertical = xml.getBoolAttribute ("vertical");
    node->ratio = (float) xml.getDoubleAttribute ("ratio", 0.5);
    node->first = readNode (*xml.getChildElement (0));
    node->second = readNode (*xml.getChildElement (1));

    if (node->first == nullptr || node->second == nullptr)
        return node->first != nullptr ? std::move (node->first) : std::move (node->second);

    return node;
}

void DockHost::load (const juce::String& text)
{
    if (text.isEmpty())
        return;

    if (auto xml = juce::parseXML (text))
    {
        browserDrawer = xml->getBoolAttribute ("browserDrawer", true);
        drawerOpen = xml->getBoolAttribute ("drawerOpen", false);
        drawerWidth = juce::jlimit (180, 420, xml->getIntAttribute ("drawerWidth", 268));
        want[indexOf (DockId::Browser)] = true;

        if (auto* layout = xml->getChildByName ("layout"))
            if (layout->getNumChildElements() > 0)
                if (auto parsed = readNode (*layout->getChildElement (0)))
                    root = std::move (parsed);

        for (auto* item : xml->getChildWithTagNameIterator ("float"))
        {
            const auto id = idFrom (item->getStringAttribute ("id"));
            floats[indexOf (id)].bounds = { item->getIntAttribute ("x"), item->getIntAttribute ("y"),
                                            item->getIntAttribute ("w", 420), item->getIntAttribute ("h", 320) };

            if (item->getBoolAttribute ("open") && wanted (id))
            {
                removeFrom (root, id);
                showFloat (id, floats[indexOf (id)].bounds);
            }
        }
    }

    if (! floating (DockId::Browser))
        keepBrowserInDrawer (drawerOpen);

    rebuild();
}

juce::String DockHost::save() const
{
    juce::XmlElement xml ("dock");
    xml.setAttribute ("browserDrawer", browserDrawer);
    xml.setAttribute ("drawerOpen", drawerOpen);
    xml.setAttribute ("drawerWidth", drawerWidth);

    if (root != nullptr)
    {
        auto* layout = xml.createNewChildElement ("layout");
        layout->addChildElement (writeNode (*root));
    }

    for (int i = 0; i < dockPanelCount; ++i)
    {
        const auto& slot = floats[(size_t) i];

        if (slot.bounds.isEmpty() && ! slot.open)
            continue;

        auto* item = xml.createNewChildElement ("float");
        item->setAttribute ("id", idName ((DockId) i));
        item->setAttribute ("open", slot.open);
        item->setAttribute ("x", slot.bounds.getX());
        item->setAttribute ("y", slot.bounds.getY());
        item->setAttribute ("w", slot.bounds.getWidth());
        item->setAttribute ("h", slot.bounds.getHeight());
    }

    return xml.toString();
}
