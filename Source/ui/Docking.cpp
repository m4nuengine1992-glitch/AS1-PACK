#include "Docking.h"
#include "WindowLook.h"

namespace
{
constexpr int edge = 6;
constexpr int snap = 16;
constexpr int minW = 160;
constexpr int minH = 120;
constexpr int closeSize = 18;
constexpr int topBand = 22;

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

bool overlap1D (int a0, int a1, int b0, int b1)
{
    return a0 < b1 && b0 < a1;
}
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
    close.onClose = [this]
    {
        if (onClose)
            onClose (id);
    };
    addAndMakeVisible (close);
    setWantsKeyboardFocus (false);
    setOpaque (true);
}

juce::Rectangle<int> DockFrame::closeArea() const
{
    return { getWidth() - closeSize - 4, 4, closeSize, closeSize };
}

DockFrame::Hit DockFrame::hitTestEdge (juce::Point<int> p) const
{
    const bool left = p.x <= edge;
    const bool right = p.x >= getWidth() - edge;
    const bool top = p.y <= edge;
    const bool bottom = p.y >= getHeight() - edge;

    if (top && left)     return Hit::TopLeft;
    if (top && right)    return Hit::TopRight;
    if (bottom && left)  return Hit::BottomLeft;
    if (bottom && right) return Hit::BottomRight;
    if (left)            return Hit::Left;
    if (right)           return Hit::Right;
    if (top)             return Hit::Top;
    if (bottom)          return Hit::Bottom;
    return Hit::None;
}

void DockFrame::paint (juce::Graphics& g)
{
    g.fillAll (Colours::panel);
}

void DockFrame::paintOverChildren (juce::Graphics& g)
{
    g.setColour (Colours::line);
    g.drawRect (getLocalBounds(), 1);
}

void DockFrame::resized()
{
    if (content != nullptr)
    {
        content->setBounds (getLocalBounds().reduced (edge).withTrimmedTop (topBand - edge));
        content->toBack();
    }

    close.setBounds (closeArea());
    close.toFront (false);
}

void DockFrame::mouseDown (const juce::MouseEvent& e)
{
    dragging = false;
    active = Hit::None;

    if (onRaise)
        onRaise (*this);

    if (closeArea().contains (e.getPosition()))
        return;

    active = hitTestEdge (e.getPosition());

    if (active != Hit::None && active != Hit::Move)
    {
        if (onResizeStart)
            onResizeStart (*this, e);
        return;
    }

    active = Hit::Move;
}

void DockFrame::mouseDrag (const juce::MouseEvent& e)
{
    if (active == Hit::None)
        return;

    if (active != Hit::Move)
    {
        if (onResize)
            onResize (*this, e);
        return;
    }

    if (e.getDistanceFromDragStart() < 4 && ! dragging)
        return;

    if (! dragging && onDragStart)
        onDragStart (*this, e);

    dragging = true;

    if (onDrag)
        onDrag (*this, e);
}

void DockFrame::mouseUp (const juce::MouseEvent& e)
{
    if (closeArea().contains (e.getPosition()) && e.getDistanceFromDragStart() < 4)
    {
        if (onClose)
            onClose (id);

        active = Hit::None;
        dragging = false;
        return;
    }

    if (dragging && onDragEnd)
        onDragEnd (*this, e);
    else if (active != Hit::None && active != Hit::Move && onResizeEnd)
        onResizeEnd (*this, e);

    dragging = false;
    active = Hit::None;
}

void DockFrame::mouseMove (const juce::MouseEvent& e)
{
    const bool hot = closeArea().contains (e.getPosition());

    if (hot != closeHot)
    {
        closeHot = hot;
        repaint (closeArea());
    }

    hover = hot ? Hit::None : hitTestEdge (e.getPosition());
    setMouseCursor (getMouseCursor());
}

juce::MouseCursor DockFrame::getMouseCursor()
{
    switch (hover)
    {
        case Hit::Left:
        case Hit::Right:        return juce::MouseCursor::LeftRightResizeCursor;
        case Hit::Top:
        case Hit::Bottom:       return juce::MouseCursor::UpDownResizeCursor;
        case Hit::TopLeft:
        case Hit::BottomRight:  return juce::MouseCursor::TopLeftCornerResizeCursor;
        case Hit::TopRight:
        case Hit::BottomLeft:   return juce::MouseCursor::TopRightCornerResizeCursor;
        default:                return juce::MouseCursor::NormalCursor;
    }
}

//==============================================================================
DockHost::DockHost()
{
    setOpaque (true);
    slots[indexOf (DockId::Editor)].open = false;
    slots[indexOf (DockId::Browser)].open = true;
    slots[indexOf (DockId::Arrange)].open = true;
    slots[indexOf (DockId::Mixer)].open = true;
    slots[indexOf (DockId::Inspector)].open = true;
}

DockHost::~DockHost() = default;

bool DockHost::wanted (DockId id) const
{
    return id != DockId::Count && slots[indexOf (id)].open;
}

DockFrame* DockHost::frame (DockId id)
{
    return id == DockId::Count ? nullptr : frames[indexOf (id)].get();
}

bool DockHost::isPanelWanted (DockId id) const     { return wanted (id); }
bool DockHost::isPanelFloating (DockId id) const    { return wanted (id); }

juce::Rectangle<int> DockHost::defaultBounds (DockId id) const
{
    const auto area = getLocalBounds();
    const int w = juce::jmax (1, area.getWidth());
    const int h = juce::jmax (1, area.getHeight());
    const int browserW = juce::jlimit (200, 320, w / 5);
    const int inspectorW = juce::jlimit (220, 340, w / 5);
    const int centerW = juce::jmax (minW, w - browserW - inspectorW);
    const bool mixerOpen = wanted (DockId::Mixer);
    const bool editorOpen = wanted (DockId::Editor);
    const int mixerH = mixerOpen ? juce::jlimit (minH, 260, editorOpen ? h / 3 : h / 3) : 0;
    const int editorH = editorOpen ? juce::jlimit (minH, 240, (h - mixerH) / 2) : 0;
    const int arrangeH = juce::jmax (minH, h - mixerH - editorH);

    switch (id)
    {
        case DockId::Browser:   return { 0, 0, browserW, h };
        case DockId::Inspector: return { w - inspectorW, 0, inspectorW, h };
        case DockId::Mixer:     return { browserW, h - mixerH, centerW, mixerH };
        case DockId::Editor:    return { browserW, h - mixerH - editorH, centerW, editorH };
        case DockId::Arrange:
        default:                return { browserW, 0, centerW, arrangeH };
    }
}

void DockHost::placeDefaults()
{
    if (getWidth() < 400 || getHeight() < 240)
        return;

    for (int i = 0; i < dockPanelCount; ++i)
    {
        auto& slot = slots[(size_t) i];

        if (! slot.placed || slot.bounds.getWidth() < minW || slot.bounds.getHeight() < minH)
        {
            slot.bounds = defaultBounds ((DockId) i);
            slot.placed = true;
        }
    }

    laidOut = true;
}

void DockHost::clampSlot (Slot& slot)
{
    auto area = getLocalBounds();

    if (area.isEmpty())
        return;

    slot.bounds.setWidth (juce::jlimit (minW, juce::jmax (minW, area.getWidth()), slot.bounds.getWidth()));
    slot.bounds.setHeight (juce::jlimit (minH, juce::jmax (minH, area.getHeight()), slot.bounds.getHeight()));
    slot.bounds.setX (juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - slot.bounds.getWidth()), slot.bounds.getX()));
    slot.bounds.setY (juce::jlimit (area.getY(), juce::jmax (area.getY(), area.getBottom() - slot.bounds.getHeight()), slot.bounds.getY()));
}

void DockHost::applyBounds()
{
    if (getWidth() <= 0 || getHeight() <= 0)
        return;

    if (! laidOut)
        placeDefaults();

    // Never let the Piano Roll (Editor) cover the Mixer.
    auto& mixerSlot = slots[indexOf (DockId::Mixer)];
    auto& editorSlot = slots[indexOf (DockId::Editor)];

    if (mixerSlot.open && editorSlot.open)
    {
        clampSlot (mixerSlot);
        clampSlot (editorSlot);
        const auto hit = editorSlot.bounds.getIntersection (mixerSlot.bounds);

        if (! hit.isEmpty())
        {
            const int availableTop = juce::jmax (minH, mixerSlot.bounds.getY());
            if (availableTop >= minH)
            {
                const int newH = juce::jlimit (minH, availableTop, editorSlot.bounds.getHeight());
                editorSlot.bounds.setHeight (newH);
                editorSlot.bounds.setBottom (availableTop);
                if (editorSlot.bounds.getY() < 0)
                    editorSlot.bounds.setY (0);
            }
            else
            {
                mixerSlot.bounds = defaultBounds (DockId::Mixer);
                editorSlot.bounds = defaultBounds (DockId::Editor);
            }
        }
    }

    static constexpr DockId zOrder[dockPanelCount] {
        DockId::Arrange, DockId::Editor, DockId::Mixer, DockId::Browser, DockId::Inspector
    };

    for (const auto id : zOrder)
    {
        auto* panel = frames[indexOf (id)].get();

        if (panel == nullptr)
            continue;

        auto& slot = slots[indexOf (id)];
        clampSlot (slot);
        panel->setVisible (slot.open);
        panel->setBounds (slot.bounds);

        if (slot.open)
            panel->toFront (false);
    }
}

void DockHost::setPanel (DockId id, juce::Component& content)
{
    auto& slot = frames[indexOf (id)];
    slot = std::make_unique<DockFrame> (id, content);
    slot->onRaise = [this] (DockFrame& f) { raisePanel (f.getId()); };
    slot->onClose = [this] (DockId which) { closePanel (which); };
    slot->onDragStart = [this] (DockFrame& f, const juce::MouseEvent& e) { beginDrag (f, e); };
    slot->onDrag = [this] (DockFrame&, const juce::MouseEvent& e) { dragTo (e); };
    slot->onDragEnd = [this] (DockFrame&, const juce::MouseEvent& e) { endDrag (e); };
    slot->onResizeStart = [this] (DockFrame& f, const juce::MouseEvent& e) { beginResize (f, e); };
    slot->onResize = [this] (DockFrame&, const juce::MouseEvent& e) { resizeTo (e); };
    slot->onResizeEnd = [this] (DockFrame&, const juce::MouseEvent& e) { endResize (e); };
    addChildComponent (*slot);
}

void DockHost::setPanelWanted (DockId id, bool should)
{
    if (id == DockId::Count)
        return;

    auto& slot = slots[indexOf (id)];
    slot.open = should;

    if (should)
    {
        if (getWidth() >= 400 && getHeight() >= 240
            && (! slot.placed || slot.bounds.getWidth() < minW))
        {
            slot.bounds = defaultBounds (id);
            slot.placed = true;
        }

        clampSlot (slot);
        raisePanel (id);
    }

    applyBounds();
    changed();
}

void DockHost::dockPanel (DockId id)
{
    setPanelWanted (id, true);
}

void DockHost::setBrowserDrawerOpen (bool open)
{
    setPanelWanted (DockId::Browser, open);
}

void DockHost::closePanel (DockId id)
{
    if (id == DockId::Count)
        return;

    slots[indexOf (id)].open = false;
    applyBounds();
    changed();

    if (onPanelClosed)
        onPanelClosed (id);
}

void DockHost::raisePanel (DockId id)
{
    if (auto* panel = frame (id))
        panel->toFront (false);
}

void DockHost::dismissFloat (DockId id)
{
    closePanel (id);
}

void DockHost::floatMoved (DockId) {}

void DockHost::closeFloats()
{
    applyBounds();
}

juce::StringArray DockHost::closedTitles() const
{
    juce::StringArray names;

    for (int i = 0; i < dockPanelCount; ++i)
        if (! slots[(size_t) i].open)
            names.add (dockTitle ((DockId) i));

    return names;
}

void DockHost::showClosedMenu (juce::Component& target)
{
    juce::PopupMenu menu;
    int added = 0;

    for (int i = 0; i < dockPanelCount; ++i)
    {
        if (slots[(size_t) i].open)
            continue;

        const auto id = (DockId) i;
        menu.addItem (dockTitle (id), [this, id]
        {
            if (onPanelOpened)
                onPanelOpened (id);
            else
                setPanelWanted (id, true);
        });
        ++added;
    }

    if (added == 0)
        menu.addItem (utf8 ("Keine entfernten Elemente"), false, false, nullptr);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target).withDeletionCheck (target));
}

void DockHost::beginDrag (DockFrame& panel, const juce::MouseEvent& e)
{
    dragging = panel.getId();
    dragOffset = e.getEventRelativeTo (&panel).getPosition();
    raisePanel (dragging);
}

void DockHost::dragTo (const juce::MouseEvent& e)
{
    if (dragging == DockId::Count)
        return;

    const auto local = e.getEventRelativeTo (this).getPosition();
    auto& slot = slots[indexOf (dragging)];
    slot.bounds.setPosition (local.x - dragOffset.x, local.y - dragOffset.y);
    keepOnSurface (dragging);

    if (auto* panel = frame (dragging))
        panel->setBounds (slot.bounds);
}

void DockHost::endDrag (const juce::MouseEvent&)
{
    if (dragging == DockId::Count)
        return;

    const auto id = dragging;
    dragging = DockId::Count;
    snapPanel (id);
    applyBounds();
    raisePanel (id);
    changed();
}

void DockHost::beginResize (DockFrame& panel, const juce::MouseEvent& e)
{
    resizing = panel.getId();
    resizeStart = slots[indexOf (resizing)].bounds;
    resizeOrigin = e.getEventRelativeTo (this).getPosition();
    const auto hit = panel.getLocalPoint (this, resizeOrigin);
    resizeHit = hit.x <= edge ? 1 : 0;
    if (hit.x >= panel.getWidth() - edge) resizeHit |= 2;
    if (hit.y <= edge) resizeHit |= 4;
    if (hit.y >= panel.getHeight() - edge) resizeHit |= 8;
    raisePanel (resizing);
}

void DockHost::resizeTo (const juce::MouseEvent& e)
{
    if (resizing == DockId::Count)
        return;

    const auto local = e.getEventRelativeTo (this).getPosition();
    const int dx = local.x - resizeOrigin.x;
    const int dy = local.y - resizeOrigin.y;
    auto next = resizeStart;

    if ((resizeHit & 1) != 0)
    {
        const int right = next.getRight();
        next.setX (juce::jmin (right - minW, next.getX() + dx));
        next.setWidth (right - next.getX());
    }

    if ((resizeHit & 2) != 0)
        next.setWidth (juce::jmax (minW, resizeStart.getWidth() + dx));

    if ((resizeHit & 4) != 0)
    {
        const int bottom = next.getBottom();
        next.setY (juce::jmin (bottom - minH, next.getY() + dy));
        next.setHeight (bottom - next.getY());
    }

    if ((resizeHit & 8) != 0)
        next.setHeight (juce::jmax (minH, resizeStart.getHeight() + dy));

    auto& cur = slots[indexOf (resizing)];
    const auto prev = cur.bounds;
    cur.bounds = next;
    clampSlot (cur);
    next = cur.bounds;

    if (auto* panel = frame (resizing))
        panel->setBounds (next);

    // Couple vertically adjacent panels (e.g. Arrange & Piano Roll/Editor) when dragging their shared edge.
    const auto overlapsX = [] (const juce::Rectangle<int>& a, const juce::Rectangle<int>& b)
    {
        return juce::jmin (a.getRight(), b.getRight()) - juce::jmax (a.getX(), b.getX()) > 40;
    };
    if ((resizeHit & 4) != 0) // dragging top edge
    {
        const int delta = next.getY() - prev.getY();
        if (delta != 0)
            for (int i = 0; i < dockPanelCount; ++i)
            {
                if (i == indexOf (resizing) || ! slots[(size_t) i].open)
                    continue;
                auto& other = slots[(size_t) i];
                if (std::abs (other.bounds.getBottom() - prev.getY()) <= 12 && overlapsX (other.bounds, prev))
                {
                    const int newH = juce::jmax (minH, other.bounds.getHeight() + delta);
                    other.bounds.setHeight (newH);
                    clampSlot (other);
                    if (auto* f = frame ((DockId) i))
                        f->setBounds (other.bounds);
                }
            }
    }
    if ((resizeHit & 8) != 0) // dragging bottom edge
    {
        const int delta = next.getBottom() - prev.getBottom();
        if (delta != 0)
            for (int i = 0; i < dockPanelCount; ++i)
            {
                if (i == indexOf (resizing) || ! slots[(size_t) i].open)
                    continue;
                auto& other = slots[(size_t) i];
                if (std::abs (other.bounds.getY() - prev.getBottom()) <= 12 && overlapsX (other.bounds, prev))
                {
                    const int bottom = other.bounds.getBottom();
                    const int newY = juce::jmin (bottom - minH, other.bounds.getY() + delta);
                    other.bounds.setY (newY);
                    other.bounds.setHeight (bottom - newY);
                    clampSlot (other);
                    if (auto* f = frame ((DockId) i))
                        f->setBounds (other.bounds);
                }
            }
    }
}

void DockHost::endResize (const juce::MouseEvent&)
{
    if (resizing == DockId::Count)
        return;

    const auto id = resizing;
    resizing = DockId::Count;
    snapPanel (id);
    separateFromOthers (id);
    applyBounds();
    raisePanel (id);
    changed();
}

void DockHost::keepOnSurface (DockId id)
{
    clampSlot (slots[indexOf (id)]);
}

void DockHost::snapPanel (DockId id)
{
    auto& moving = slots[indexOf (id)].bounds;
    const auto host = getLocalBounds();

    const auto snapEdge = [&] (int& value, int target)
    {
        if (std::abs (value - target) <= snap)
            value = target;
    };

    int x = moving.getX(), y = moving.getY(), r = moving.getRight(), b = moving.getBottom();
    snapEdge (x, host.getX());
    snapEdge (y, host.getY());
    snapEdge (r, host.getRight());
    snapEdge (b, host.getBottom());
    moving.setBounds (x, y, juce::jmax (minW, r - x), juce::jmax (minH, b - y));

    for (int i = 0; i < dockPanelCount; ++i)
    {
        if ((DockId) i == id || ! slots[(size_t) i].open)
            continue;

        const auto other = slots[(size_t) i].bounds;
        x = moving.getX();
        y = moving.getY();
        r = moving.getRight();
        b = moving.getBottom();

        if (overlap1D (y, b, other.getY(), other.getBottom()))
        {
            if (std::abs (x - other.getRight()) <= snap)
                x = other.getRight();
            else if (std::abs (r - other.getX()) <= snap)
                r = other.getX();
            else if (std::abs (x - other.getX()) <= snap)
                x = other.getX();
            else if (std::abs (r - other.getRight()) <= snap)
                r = other.getRight();
        }

        if (overlap1D (x, r, other.getX(), other.getRight()) || overlap1D (moving.getX(), moving.getRight(), other.getX(), other.getRight()))
        {
            if (std::abs (y - other.getBottom()) <= snap)
                y = other.getBottom();
            else if (std::abs (b - other.getY()) <= snap)
                b = other.getY();
            else if (std::abs (y - other.getY()) <= snap)
                y = other.getY();
            else if (std::abs (b - other.getBottom()) <= snap)
                b = other.getBottom();
        }

        moving.setBounds (x, y, juce::jmax (minW, r - x), juce::jmax (minH, b - y));
    }

    clampSlot (slots[indexOf (id)]);
}

void DockHost::separateFromOthers (DockId id)
{
    auto& moving = slots[indexOf (id)].bounds;

    for (int i = 0; i < dockPanelCount; ++i)
    {
        if ((DockId) i == id || ! slots[(size_t) i].open)
            continue;

        const auto other = slots[(size_t) i].bounds;
        const auto hit = moving.getIntersection (other);

        if (hit.isEmpty())
            continue;

        if (hit.getWidth() <= hit.getHeight())
        {
            if (moving.getCentreX() < other.getCentreX())
                moving.setRight (other.getX());
            else
                moving.setX (other.getRight());
        }
        else if (moving.getCentreY() < other.getCentreY())
            moving.setBottom (other.getY());
        else
            moving.setY (other.getBottom());

        if (moving.getWidth() < minW)
            moving.setWidth (minW);

        if (moving.getHeight() < minH)
            moving.setHeight (minH);
    }

    clampSlot (slots[indexOf (id)]);
}

void DockHost::resized()
{
    if (laidOut && lastHostSize.x > 0 && lastHostSize.y > 0
        && (getWidth() != lastHostSize.x || getHeight() != lastHostSize.y))
    {
        const float sx = (float) getWidth() / (float) lastHostSize.x;
        const float sy = (float) getHeight() / (float) lastHostSize.y;

        for (auto& slot : slots)
        {
            if (! slot.placed)
                continue;

            slot.bounds = juce::Rectangle<float> ((float) slot.bounds.getX() * sx,
                                                  (float) slot.bounds.getY() * sy,
                                                  (float) slot.bounds.getWidth() * sx,
                                                  (float) slot.bounds.getHeight() * sy).toNearestInt();
        }
    }

    lastHostSize = { getWidth(), getHeight() };
    applyBounds();
}

void DockHost::paint (juce::Graphics& g)
{
    paintTrackSurface (g, getLocalBounds());
}

void DockHost::changed()
{
    if (onLayoutChanged && laidOut)
        onLayoutChanged();
}

void DockHost::load (const juce::String& text)
{
    if (text.isEmpty())
        return;

    auto xml = juce::parseXML (text);

    if (xml == nullptr || ! xml->hasTagName ("windows"))
        return;

    for (auto* item : xml->getChildWithTagNameIterator ("panel"))
    {
        const auto id = idFrom (item->getStringAttribute ("id"));
        auto& slot = slots[indexOf (id)];
        slot.open = item->getBoolAttribute ("open", slot.open);
        const int w = item->getIntAttribute ("w", 0);
        const int h = item->getIntAttribute ("h", 0);
        slot.bounds = { item->getIntAttribute ("x"), item->getIntAttribute ("y"), w, h };
        slot.placed = w >= minW && h >= minH;
    }

    laidOut = false;
    applyBounds();
}

juce::String DockHost::save() const
{
    juce::XmlElement xml ("windows");

    for (int i = 0; i < dockPanelCount; ++i)
    {
        const auto& slot = slots[(size_t) i];
        auto* item = xml.createNewChildElement ("panel");
        item->setAttribute ("id", idName ((DockId) i));
        item->setAttribute ("open", slot.open);
        item->setAttribute ("x", slot.bounds.getX());
        item->setAttribute ("y", slot.bounds.getY());
        item->setAttribute ("w", slot.bounds.getWidth());
        item->setAttribute ("h", slot.bounds.getHeight());
    }

    return xml.toString();
}
