#include "Docking.h"
#include "WindowLook.h"

namespace
{
// Fix: Reduced from 6 to 4 to better match visual border (1px drawRect at edge).
// The hit test area for resize should be close to the visual border.
constexpr int edge = 4;
constexpr int snap = 16;
constexpr int minW = 160;
constexpr int minH = 120;
constexpr int closeSize = 18;
constexpr int topBand = 22;

bool isBaseZone (DockId id) noexcept
{
    return id == DockId::Arrange || id == DockId::Mixer;
}

juce::String idName (DockId id)
{
    switch (id)
    {
        case DockId::Browser:   return "browser";
        case DockId::Arrange:   return "arrange";
        case DockId::Mixer:     return "mixer";
        case DockId::Inspector: return "inspector";
        case DockId::Editor:    return "editor";
        case DockId::Rack:      return "rack";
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
    if (name == "rack")       return DockId::Rack;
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
        case DockId::Rack:      return "Instrument Rack";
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
    if (isBaseZone (id))
        return Hit::None;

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
    if (isBaseZone (id))
    {
        paintTrackSurface (g, getLocalBounds());
        return;
    }

    g.fillAll (Colours::panel);
    auto header = getLocalBounds().withHeight (topBand);
    g.setColour (Colours::raised);
    g.fillRect (header);
    g.setColour (Colours::line);
    g.fillRect (header.getX(), header.getBottom() - 1, header.getWidth(), 1);
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
    g.drawText (dockTitle (id), header.withTrimmedLeft (8).withTrimmedRight (closeSize + 10), juce::Justification::centredLeft, true);
}

void DockFrame::paintOverChildren (juce::Graphics& g)
{
    if (isBaseZone (id))
        return;

    g.setColour (Colours::line);
    g.drawRect (getLocalBounds(), 1);
}

void DockFrame::resized()
{
    if (content != nullptr)
    {
        const int topTrim = (id == DockId::Arrange || id == DockId::Mixer) ? 0 : (topBand - edge);
        content->setBounds (getLocalBounds().reduced (edge).withTrimmedTop (topTrim));
        content->toBack();
    }

    close.setVisible (id != DockId::Arrange && id != DockId::Mixer);
    close.setBounds (closeArea());
    close.toFront (false);
}

void DockFrame::mouseDown (const juce::MouseEvent& e)
{
    dragging = false;
    active = Hit::None;

    if (isBaseZone (id))
        return;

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
    if (isBaseZone (id))
        return;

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
    slots[indexOf (DockId::Rack)].open = false;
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
    const int browserW = juce::jlimit (220, 320, w / 5);
    const int inspectorW = juce::jlimit (240, 340, w / 5);
    const bool mixerOpen = wanted (DockId::Mixer);
    const int mixerH = mixerOpen ? juce::jlimit (juce::jmin (h / 2, 320), 540, h * 46 / 100) : 0;
    const int workH = juce::jmax (minH, h - mixerH);
    const int floatW = juce::jlimit (minW, juce::jmax (minW, w - 48), 660);
    const int floatH = juce::jlimit (minH, juce::jmax (minH, workH - 32), 360);

    switch (id)
    {
        case DockId::Browser:   return { 16, 16, browserW, juce::jmax (minH, workH - 32) };
        case DockId::Inspector: return { juce::jmax (16, w - inspectorW - 16), 16, inspectorW, juce::jmax (minH, workH - 32) };
        case DockId::Mixer:     return { 0, h - mixerH, w, mixerH };
        case DockId::Editor:    return { juce::jmax (16, (w - floatW) / 2), juce::jmax (16, (workH - floatH) / 2), floatW, floatH };
        case DockId::Rack:      return { juce::jlimit (16, juce::jmax (16, w - 360), browserW + 24), 16, juce::jlimit (290, 380, w / 4), juce::jmax (minH, workH - 32) };
        case DockId::Arrange:
        default:                return { 0, 0, w, workH };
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

    // Fix: Ensure min <= max for jlimit. When slot.bounds.getWidth() > area.getWidth()
    // (e.g., from previous layout), the old min=minW could exceed max=area.getWidth().
    // Use juce::jmin(minW, area.getWidth()) as upper bound for min, ensuring min <= max.
    const int maxW = juce::jmax (1, area.getWidth());
    const int maxH = juce::jmax (1, area.getHeight());
    const int minWClamped = juce::jmin (minW, maxW);
    const int minHClamped = juce::jmin (minH, maxH);

    slot.bounds.setWidth (juce::jlimit (minWClamped, maxW, slot.bounds.getWidth()));
    slot.bounds.setHeight (juce::jlimit (minHClamped, maxH, slot.bounds.getHeight()));
    slot.bounds.setX (juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - slot.bounds.getWidth()), slot.bounds.getX()));
    slot.bounds.setY (juce::jlimit (area.getY(), juce::jmax (area.getY(), area.getBottom() - slot.bounds.getHeight()), slot.bounds.getY()));
}

void DockHost::applyBounds()
{
    if (getWidth() <= 0 || getHeight() <= 0)
        return;

    if (! laidOut)
        placeDefaults();

    // Base workspace: Arrange on top, Mixer statically across the bottom, zero overlap.
    auto& arrangeSlot = slots[indexOf (DockId::Arrange)];
    auto& mixerSlot = slots[indexOf (DockId::Mixer)];
    const int hostW = getWidth(), hostH = getHeight();
    const int targetMixerH = juce::jlimit (juce::jmin (hostH / 2, 320), 540, hostH * 46 / 100);
    const int mixerH = mixerSlot.open ? targetMixerH : 0;

    if (mixerSlot.open)
        mixerSlot.bounds = { 0, hostH - mixerH, hostW, mixerH };

    arrangeSlot.bounds = { 0, 0, hostW, juce::jmax (minH, hostH - mixerH) };

    // Apply base zones first (background layer), then freely positioned floating modules on top.
    for (const auto id : { DockId::Arrange, DockId::Mixer })
    {
        auto* panel = frames[indexOf (id)].get();
        if (panel == nullptr)
            continue;

        const auto& slot = slots[indexOf (id)];
        panel->setVisible (slot.open);
        panel->setBounds (slot.bounds);
        panel->toBack();
    }

    for (const auto id : { DockId::Browser, DockId::Inspector, DockId::Editor, DockId::Rack })
    {
        auto* panel = frames[indexOf (id)].get();
        if (panel == nullptr)
            continue;

        auto& slot = slots[indexOf (id)];
        if (slot.open && (! slot.placed || slot.bounds.getWidth() < minW || slot.bounds.getHeight() < minH))
        {
            slot.bounds = defaultBounds (id);
            slot.placed = true;
        }

        clampSlot (slot);
        panel->setVisible (slot.open);
        panel->setBounds (slot.bounds);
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

    menu.addSeparator();
    menu.addItem (utf8 ("Fenster-Layout zurücksetzen"), [this]
    {
        for (int i = 0; i < dockPanelCount; ++i)
        {
            const auto id = (DockId) i;
            if (! isBaseZone (id))
            {
                slots[(size_t) i].bounds = defaultBounds (id);
                slots[(size_t) i].placed = true;
            }
        }
        applyBounds();
        changed();
    });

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

    // Fix: Clamp Y position to prevent dragging floating panels (Browser, Inspector, Editor)
    // into the top toolbar/header area where they get clipped or lost.
    // The main window has a header area of ~96px (title bar + transport) before the dockHost.
    // We use a reasonable minimum Y based on the ruler height in ArrangeView (sectionHeight + 30 = 52px)
    // plus some margin. The actual header area varies but ~96px is a safe minimum.
    constexpr int headerReserve = 96; // title bar (40) + transport (56) in MainComponent
    const int clampedY = juce::jmax (headerReserve, local.y - dragOffset.y);

    slot.bounds.setPosition (local.x - dragOffset.x, clampedY);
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
    // Fix: After snapping, ensure panels don't overlap by separating them
    separateFromOthers (id);
    clampSlot (slots[indexOf (id)]);
    slots[indexOf (id)].placed = true;
    if (auto* panel = frame (id))
        panel->setBounds (slots[indexOf (id)].bounds);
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

    slots[indexOf (resizing)].bounds = next;
    clampSlot (slots[indexOf (resizing)]);

    if (auto* panel = frame (resizing))
        panel->setBounds (slots[indexOf (resizing)].bounds);
}

void DockHost::endResize (const juce::MouseEvent&)
{
    if (resizing == DockId::Count)
        return;

    const auto id = resizing;
    resizing = DockId::Count;
    snapPanel (id);
    clampSlot (slots[indexOf (id)]);
    slots[indexOf (id)].placed = true;
    if (auto* panel = frame (id))
        panel->setBounds (slots[indexOf (id)].bounds);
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

        for (int i = 0; i < dockPanelCount; ++i)
        {
            auto& slot = slots[(size_t) i];
            if (! slot.placed || isBaseZone ((DockId) i))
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

        if (! isBaseZone (id))
        {
            const int w = item->getIntAttribute ("w", 0);
            const int h = item->getIntAttribute ("h", 0);
            slot.bounds = { item->getIntAttribute ("x"), item->getIntAttribute ("y"), w, h };
            slot.placed = w >= minW && h >= minH;
        }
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
