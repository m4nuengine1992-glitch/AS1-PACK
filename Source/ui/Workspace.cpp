#include "Workspace.h"

class Workspace::Frame final : public juce::Component
{
public:
    Frame (Workspace& w, juce::String i, juce::String n, std::vector<juce::Component*> c, juce::Point<int> s, Place p)
        : id (std::move (i)), name (std::move (n)), title (name), contents (std::move (c)),
          smallest (s.x + 2 * border, s.y + Layout::titleHeight + border), workspace (w), place (std::move (p))
    {
        setOpaque (true);
        takeContents();
        addMouseListener (&workspace, true);
    }

    ~Frame() override                           { removeMouseListener (&workspace); }

    void takeContents()
    {
        for (auto* component : contents)
            addChildComponent (component);
    }

    bool isFilled() const                       { return workspace.layout.isFilled (id); }

    void paint (juce::Graphics& g) override
    {
        const bool front = isFront;
        g.fillAll (Colours::background);
        auto bar = getLocalBounds().removeFromTop (Layout::titleHeight);
        g.setColour (front ? Colours::key : Colours::panel);
        g.fillRect (bar);
        g.setColour (front ? Colours::text : Colours::dim);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (title, bar.withTrimmedLeft (10).withTrimmedRight (2 * buttonWidth), juce::Justification::centredLeft);

        const auto paintBack = [&] (int index)
        {
            const auto area = getButton (index);

            if (hovered == index)
            {
                g.setColour (Colours::outline);
                g.fillRect (area.reduced (0, 2));
            }

            g.setColour (hovered == index ? Colours::text : Colours::dim);
            return area.withSizeKeepingCentre (9, 9).toFloat();
        };
        const auto box = paintBack (1);

        if (isFilled())
        {
            g.drawRect (box.withTrimmedRight (2.0f).withTrimmedTop (2.0f), 1.0f);
            g.drawRect (box.withTrimmedLeft (2.0f).withTrimmedBottom (2.0f), 1.0f);
        }
        else
            g.drawRect (box, 1.0f);

        const auto cross = paintBack (0);
        g.drawLine ({ cross.getTopLeft(), cross.getBottomRight() }, 1.4f);
        g.drawLine ({ cross.getBottomLeft(), cross.getTopRight() }, 1.4f);

        g.setColour (front ? Colours::outline.brighter (0.15f) : Colours::outline.withAlpha (0.7f));
        g.drawRect (getLocalBounds(), 1);
    }

    void resized() override
    {
        const auto inside = getLocalBounds().withTrimmedTop (Layout::titleHeight + 2).withTrimmedBottom (border).reduced (border, 0);

        if (place)
            place (inside);
        else
            contents.front()->setBounds (inside);
    }

    void setFront (bool shouldBeFront)
    {
        if (std::exchange (isFront, shouldBeFront) != shouldBeFront)
            repaint();
    }

    void setTitle (const juce::String& newTitle)
    {
        if (std::exchange (title, newTitle) != newTitle)
            repaint (0, 0, getWidth(), Layout::titleHeight);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setHovered (findButton (e.getPosition()));
        const auto edges = findEdges (e.getPosition());
        setMouseCursor (hovered >= 0 ? juce::MouseCursor::NormalCursor
                      : (edges.left && edges.top) || (edges.right && edges.bottom) ? juce::MouseCursor::TopLeftCornerResizeCursor
                      : (edges.right && edges.top) || (edges.left && edges.bottom) ? juce::MouseCursor::TopRightCornerResizeCursor
                      : edges.left || edges.right ? juce::MouseCursor::LeftRightResizeCursor
                      : edges.top || edges.bottom ? juce::MouseCursor::UpDownResizeCursor
                      : e.y < Layout::titleHeight ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseExit (const juce::MouseEvent&) override   { setHovered (-1); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        pressed = findButton (e.getPosition());
        dragged = findEdges (e.getPosition());
        before = getBounds();
        grabbed = e.y < Layout::titleHeight;
        moved = false;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (pressed >= 0 || ! e.mods.isLeftButtonDown() || (! moved && ! e.mouseWasDraggedSinceMouseDown()))
            return;

        const auto distance = e.getEventRelativeTo (&workspace).getPosition() - e.getEventRelativeTo (&workspace).getMouseDownPosition();
        const auto others = workspace.getOthers (*this);

        if (dragged.left || dragged.right || dragged.top || dragged.bottom)
        {
            moved = true;
            setArea (Layout::snapResized (before, dragged, distance, smallest, others));
            return;
        }

        // Decided when the button went down: getMouseDownY() moves along with the window.
        if (! grabbed)
            return;

        if (! moved && isFilled())
        {
            // Out of the full size it hangs at the mouse.
            workspace.layout.setFilled (id, false);
            const auto size = workspace.layout.getArea (id, workspace.getLocalBounds(), smallest);
            const auto mouse = e.getEventRelativeTo (&workspace).getMouseDownPosition();
            before = size.withPosition (mouse.x - size.getWidth() * mouse.x / juce::jmax (1, workspace.getWidth()), 0);
        }

        moved = true;
        setArea (Layout::snapMoved (before + distance, others));
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const int button = findButton (e.getPosition());

        if (pressed >= 0 && button == pressed)
        {
            if (std::exchange (pressed, -1) == 0)
                workspace.show (id, false);
            else
                fill();
        }
        else if (std::exchange (moved, false))
            workspace.arranged();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.y < Layout::titleHeight && findButton (e.getPosition()) < 0)
            fill();
    }

    const juce::String id, name;
    juce::String title;
    const std::vector<juce::Component*> contents;
    const juce::Point<int> smallest;            // with title and border

private:
    static constexpr int border = 5, buttonWidth = 28;

    void fill()
    {
        workspace.layout.setFilled (id, ! isFilled());
        workspace.arranged();
    }

    void setArea (juce::Rectangle<int> area)
    {
        workspace.layout.setArea (id, area, workspace.getLocalBounds());
        setBounds (workspace.layout.getArea (id, workspace.getLocalBounds(), smallest));
    }

    juce::Rectangle<int> getButton (int index) const    { return { getWidth() - (index + 1) * buttonWidth, 0, buttonWidth, Layout::titleHeight }; }

    int findButton (juce::Point<int> point) const       // 0: close, 1: full size, -1: none
    {
        if (point.y < 3 || point.x > getWidth() - 3)
            return -1;

        return getButton (0).contains (point) ? 0 : getButton (1).contains (point) ? 1 : -1;
    }

    Layout::Edges findEdges (juce::Point<int> point) const
    {
        if (isFilled() || findButton (point) >= 0)
            return {};

        // At a corner both of its edges
        constexpr int corner = 16;
        const auto near = [] (int distance, bool other) { return distance < (other ? corner : border + 1); };
        const bool top = point.y < 4, bottom = getHeight() - point.y <= border, left = point.x <= border, right = getWidth() - point.x <= border;
        return { near (point.x, top || bottom), near (getWidth() - point.x, top || bottom), left || right ? point.y < corner : top, near (getHeight() - point.y, left || right) };
    }

    void setHovered (int button)
    {
        if (std::exchange (hovered, button) != button)
            repaint (0, 0, getWidth(), Layout::titleHeight);
    }

    Workspace& workspace;
    const Place place;
    Layout::Edges dragged;
    juce::Rectangle<int> before;
    int hovered = -1, pressed = -1;
    bool grabbed = false, moved = false, isFront = false;
};

//==============================================================================
Workspace::Workspace()      { setOpaque (true); }
Workspace::~Workspace() = default;

void Workspace::add (const juce::String& id, const juce::String& name, std::vector<juce::Component*> contents, juce::Point<int> smallest, Place place)
{
    addChildComponent (*frames.emplace_back (std::make_unique<Frame> (*this, id, name, std::move (contents), smallest, std::move (place))));
}

juce::StringArray Workspace::getWindows() const
{
    juce::StringArray ids;

    for (const auto& frame : frames)
        ids.add (frame->id);

    return ids;
}

Workspace::Frame* Workspace::find (const juce::String& id) const
{
    for (const auto& frame : frames)
        if (frame->id == id)
            return frame.get();

    return nullptr;
}

juce::String Workspace::getName (const juce::String& id) const
{
    const auto* frame = find (id);
    return frame != nullptr ? frame->name : juce::String();
}

void Workspace::setTitle (const juce::String& id, const juce::String& title)
{
    if (auto* frame = find (id))
        frame->setTitle (title);
}

void Workspace::setLayout (Layout newLayout)
{
    layout = std::move (newLayout);
    changed();
}

void Workspace::show (const juce::String& id, bool shouldShow)
{
    if (find (id) == nullptr)
        return;

    if (shouldShow)
        layout.open (id);
    else
        layout.close (id);

    changed();
}

void Workspace::toggle (const juce::String& id)     { show (id, ! layout.shows (id) || layout.isCovered (id)); }

void Workspace::tidy()
{
    layout.tidy();
    arranged();
}

void Workspace::changed()
{
    refresh();

    if (onChange)
        onChange();
}

void Workspace::arranged()
{
    refresh();

    if (onArranged)
        onArranged();
}

void Workspace::refresh()
{
    if (released)
        return;

    Frame* front = nullptr;
    std::vector<Frame*> order;

    for (const auto& window : layout.getWindows())
        if (auto* frame = find (window.id); frame != nullptr && window.open)
        {
            order.push_back (frame);
            front = frame;
        }

    for (const auto& frame : frames)
    {
        const bool open = std::find (order.begin(), order.end(), frame.get()) != order.end();

        if (open)
        {
            frame->setBounds (layout.getArea (frame->id, getLocalBounds(), frame->smallest));
            frame->resized(); // something inside may have come or gone
        }

        frame->setVisible (open);
        frame->setFront (frame.get() == front);
    }

    std::vector<Frame*> shown;

    for (auto* child : getChildren())
        if (child->isVisible())
            shown.push_back (static_cast<Frame*> (child));

    if (shown != order)
        for (auto* frame : order)
            frame->toFront (false);

    repaint();
}

std::vector<juce::Rectangle<int>> Workspace::getOthers (const Frame& frame) const
{
    std::vector<juce::Rectangle<int>> others { getLocalBounds() };

    for (const auto& other : frames)
        if (other.get() != &frame && other->isVisible())
            others.push_back (other->getBounds());

    return others;
}

void Workspace::mouseDown (const juce::MouseEvent& e)
{
    for (const auto& frame : frames)
        if (frame.get() == e.eventComponent || frame->isParentOf (e.eventComponent))
        {
            if ((frame.get() == e.eventComponent || ! layout.isFilled (frame->id)) && layout.toFront (frame->id))
                arranged();

            return;
        }
}

void Workspace::paint (juce::Graphics& g)
{
    g.fillAll (Colours::lane);

    if (std::any_of (frames.begin(), frames.end(), [] (const auto& frame) { return frame->isVisible(); }))
        return;

    g.setColour (Colours::dim);
    g.setFont (juce::FontOptions (15.0f));
    g.drawText (utf8 ("Kein Fenster geöffnet. Die Schaltflächen in der unteren Leiste öffnen Spuren, Piano Roll, Instrument, Mixer, Plugins und Browser."), getLocalBounds(), juce::Justification::centred);
}

void Workspace::release (juce::Component& to)
{
    released = true;

    for (const auto& frame : frames)
        for (auto* component : frame->contents)
            to.addChildComponent (component);
}

void Workspace::takeBack()
{
    if (! std::exchange (released, false))
        return;

    for (const auto& frame : frames)
        frame->takeContents();

    refresh();
}
