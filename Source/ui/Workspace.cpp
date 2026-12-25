#include "Workspace.h"

/** Shows where a dragged panel would go. */
struct Workspace::Preview final : public juce::Component
{
    Preview()   { setInterceptsMouseClicks (false, false); }

    void paint (juce::Graphics& g) override
    {
        g.setColour (Colours::accent.withAlpha (0.25f));
        g.fillRect (getLocalBounds());
        g.setColour (Colours::accent);
        g.drawRect (getLocalBounds(), 2);
    }
};

class Workspace::Title final : public juce::Component,
                               public juce::SettableTooltipClient
{
public:
    Title (Workspace& w, juce::String i, juce::String n)  : workspace (w), id (std::move (i)), name (std::move (n))
    {
        setTooltip (utf8 ("Ziehen verschiebt das Element: an einen Rand andocken oder in der Mitte tauschen"));
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (isMouseOver() ? Colours::key : Colours::panel);
        g.setColour (isMouseOver() ? Colours::text : Colours::dim);

        for (int column = 0; column < 2; ++column)
            for (int row = 0; row < 3; ++row)
                g.fillRect (6 + column * 4, getHeight() / 2 - 5 + row * 4, 2, 2);

        g.setFont (juce::FontOptions (11.5f));
        g.drawText (name, getLocalBounds().withTrimmedLeft (19).withTrimmedRight (closeWidth), juce::Justification::centredLeft);

        const auto cross = getLocalBounds().removeFromRight (closeWidth).withSizeKeepingCentre (7, 7).toFloat();
        g.drawLine ({ cross.getTopLeft(), cross.getBottomRight() }, 1.3f);
        g.drawLine ({ cross.getBottomLeft(), cross.getTopRight() }, 1.3f);
    }

    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.mouseWasDraggedSinceMouseDown() && ! isOnClose (e.getMouseDownPosition()))
            workspace.showTarget (workspace.findTarget (id, e.getEventRelativeTo (&workspace).getPosition()));
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        workspace.showTarget ({});

        // Both may hide this title, but do not delete it.
        if (isOnClose (e.getMouseDownPosition()))
        {
            if (isOnClose (e.getPosition()) && workspace.layout.remove (id))
                workspace.changed();
        }
        else if (e.mouseWasDraggedSinceMouseDown())
            workspace.drop (id, e.getEventRelativeTo (&workspace).getPosition());
    }

private:
    static constexpr int closeWidth = 22;
    bool isOnClose (juce::Point<int> p) const   { return getLocalBounds().contains (p) && p.x >= getWidth() - closeWidth; }

    Workspace& workspace;
    const juce::String id, name;
};

class Workspace::Line final : public juce::Component
{
public:
    explicit Line (Workspace& w)  : workspace (w) {}

    void set (const Layout::Line& newLine)
    {
        line = newLine;
        setMouseCursor (line.node->sideBySide ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
        setBounds (line.area);
    }

    void paint (juce::Graphics& g) override
    {
        const bool upright = line.node->sideBySide, active = isMouseOverOrDragging();
        g.setColour (active ? Colours::text : Colours::outline);
        g.fillRoundedRectangle (getLocalBounds().withSizeKeepingCentre (upright ? 3 : active ? getWidth() : 60, upright ? (active ? getHeight() : 60) : 3).toFloat(), 1.5f);
    }

    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }
    void mouseDown (const juce::MouseEvent& e) override { grabbed = line.node->sideBySide ? e.x : e.y; }
    void mouseUp (const juce::MouseEvent&) override     { repaint(); }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto point = e.getEventRelativeTo (&workspace).getPosition();
        const bool upright = line.node->sideBySide;
        const int room = (upright ? line.whole.getWidth() : line.whole.getHeight()) - gap, position = upright ? point.x - line.whole.getX() : point.y - line.whole.getY();
        setShare ((position - grabbed) / (double) juce::jmax (1, room));
    }

    void mouseDoubleClick (const juce::MouseEvent&) override    { setShare (0.5); }

private:
    void setShare (double share)
    {
        line.node->share = juce::jlimit (0.02, 0.98, share);
        workspace.changed();
    }

    Workspace& workspace;
    Layout::Line line {};
    int grabbed = 0;
};

//==============================================================================
Workspace::Workspace()      { setInterceptsMouseClicks (false, true); }
Workspace::~Workspace() = default;

void Workspace::add (const juce::String& id, const juce::String& name, juce::Component& component, juce::Point<int> smallest, Place place)
{
    auto& panel = *panels.emplace_back (std::make_unique<Panel>());
    panel.id = id;
    panel.name = name;
    panel.component = &component;
    panel.smallest = smallest;
    panel.place = std::move (place);
    panel.title = std::make_unique<Title> (*this, id, name);
    addChildComponent (*panel.title);
}

juce::StringArray Workspace::getPanels() const
{
    juce::StringArray ids;

    for (const auto& panel : panels)
        ids.add (panel->id);

    return ids;
}

juce::String Workspace::getName (const juce::String& id) const
{
    for (const auto& panel : panels)
        if (panel->id == id)
            return panel->name;

    return {};
}

Workspace::Panel* Workspace::find (const juce::String& id)
{
    for (auto& panel : panels)
        if (panel->id == id)
            return panel.get();

    return nullptr;
}

void Workspace::setLayout (Layout newLayout)
{
    lines.clear();      // they point into the old one
    layout = std::move (newLayout);
}

void Workspace::setTitlesShown (bool shouldShow)
{
    titlesShown = shouldShow;
    changed();
}

void Workspace::changed()
{
    if (onChange)
        onChange();
}

void Workspace::place (juce::Rectangle<int> area)
{
    setBounds (area);

    for (auto& panel : panels)
        panel->title->setVisible (false);

    auto arrangement = layout.arrange (getLocalBounds(), gap, [this] (const juce::String& id) { return find (id)->smallest; });
    const bool titles = titlesShown && arrangement.places.size() > 1;

    for (const auto& [id, whole] : arrangement.places)
    {
        auto& panel = *find (id);
        auto inside = whole;
        panel.area = whole;

        if (titles)
        {
            panel.title->setBounds (inside.removeFromTop (titleHeight));
            panel.title->setVisible (true);
            inside.removeFromTop (2);
        }

        inside += getPosition();

        if (panel.place)
            panel.place (inside);
        else
            panel.component->setBounds (inside);
    }

    // The one under the mouse stays, so it can be dragged on.
    while (lines.size() > arrangement.lines.size())
        lines.pop_back();

    while (lines.size() < arrangement.lines.size())
        addAndMakeVisible (*lines.emplace_back (std::make_unique<Line> (*this)));

    for (size_t i = 0; i < lines.size(); ++i)
        lines[i]->set (arrangement.lines[i]);
}

std::optional<Workspace::Target> Workspace::findTarget (const juce::String& dragged, juce::Point<int> point)
{
    using Side = Layout::Side;
    const auto all = getLocalBounds();

    if (! all.contains (point))
        return {};

    const auto cut = [] (juce::Rectangle<int> area, Side side, double share)
    {
        const int width = juce::roundToInt (area.getWidth() * share), height = juce::roundToInt (area.getHeight() * share);
        return side == Side::left ? area.removeFromLeft (width) : side == Side::right ? area.removeFromRight (width)
             : side == Side::top ? area.removeFromTop (height) : area.removeFromBottom (height);
    };

    // At the very edge: next to everything
    constexpr int edge = 14;

    for (const auto& [side, distance] : std::initializer_list<std::pair<Side, int>> { { Side::left, point.x }, { Side::right, all.getRight() - point.x }, { Side::top, point.y }, { Side::bottom, all.getBottom() - point.y } })
        if (distance < edge)
            return Target { {}, false, side, cut (all, side, newShare) };

    for (const auto& id : layout.getPanels())
    {
        const auto area = find (id)->area;

        if (! area.contains (point))
            continue;

        if (id == dragged)
            return {};

        const double x = (point.x - area.getX()) / (double) area.getWidth(), y = (point.y - area.getY()) / (double) area.getHeight();
        const double nearest = juce::jmin (x, 1.0 - x, y, 1.0 - y);

        if (nearest > 0.3)
            return Target { id, true, Side::left, area };

        const auto side = nearest == x ? Side::left : nearest == 1.0 - x ? Side::right : nearest == y ? Side::top : Side::bottom;
        return Target { id, false, side, cut (area, side, 0.5) };
    }

    return {};
}

void Workspace::showTarget (const std::optional<Target>& target)
{
    if (! target)
    {
        preview = nullptr;
        return;
    }

    if (preview == nullptr)
    {
        preview = std::make_unique<Preview>();
        getParentComponent()->addAndMakeVisible (*preview);
        preview->toFront (false);
    }

    preview->setBounds (target->area + getPosition());
}

void Workspace::drop (const juce::String& dragged, juce::Point<int> point)
{
    const auto target = findTarget (dragged, point);

    if (! target)
        return;

    if (target->swaps)
        layout.swap (dragged, target->panel);
    else
        layout.dock (dragged, target->panel, target->side, target->panel.isEmpty() ? newShare : 0.5);

    changed();
}
