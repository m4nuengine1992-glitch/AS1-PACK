#include "Layout.h"

#include <algorithm>
#include <cmath>

namespace
{
using Area = juce::Rectangle<double>;

const Area whole01 { 0.0, 0.0, 1.0, 1.0 };

/** Where a window opens the first time. */
Area getUsualArea (const juce::String& id)
{
    if (id == "tracks")     return { 0.0, 0.0, 1.0, 0.5 };
    if (id == "channels")   return { 0.0, 0.62, 0.26, 0.38 };
    if (id == "pads")       return { 0.0, 0.5, 0.26, 0.5 };
    if (id == "roll")       return { 0.26, 0.5, 0.58, 0.5 };
    if (id == "slots")      return { 0.84, 0.5, 0.16, 0.5 };
    if (id == "browser")    return { 0.8, 0.0, 0.2, 0.5 };
    if (id == "overview")   return { 0.0, 0.82, 1.0, 0.18 };

    return { 0.2, 0.4, 0.6, 0.6 };
}

Area placeOf (const Layout::Window& window)     { return window.filled ? whole01 : window.area; }
double sizeOf (Area area)                       { return area.getWidth() * area.getHeight(); }

/** Splits as version 0.50 kept them. */
void readSplits (const juce::XmlElement* xml, Area area, juce::StringArray& left, std::vector<Layout::Window>& result, int depth)
{
    if (xml == nullptr || depth > 12)
        return;

    if (xml->hasTagName ("PANEL"))
    {
        if (const auto id = xml->getStringAttribute ("id"); left.contains (id))
        {
            left.removeString (id);
            result.push_back ({ id, area });
        }

        return;
    }

    if (! xml->hasTagName ("SPLIT"))
        return;

    const double wanted = xml->getDoubleAttribute ("share", 0.5), share = std::isfinite (wanted) ? juce::jlimit (0.02, 0.98, wanted) : 0.5;
    auto rest = area;
    const auto first = xml->getBoolAttribute ("sideBySide") ? rest.removeFromLeft (area.getWidth() * share) : rest.removeFromTop (area.getHeight() * share);
    readSplits (xml->getChildElement (0), first, left, result, depth + 1);
    readSplits (xml->getChildElement (1), rest, left, result, depth + 1);
}

/** How far to go to the nearest of the lines, 0 if none is near. */
int findStep (std::initializer_list<int> edges, const std::vector<int>& lines)
{
    int best = Layout::snapDistance + 1;

    for (const int edge : edges)
        for (const int line : lines)
            if (std::abs (line - edge) < std::abs (best))
                best = line - edge;

    return std::abs (best) <= Layout::snapDistance ? best : 0;
}

/** Only what is next to the area: an edge far away would pull the window off the mouse for no visible reason. */
std::pair<std::vector<int>, std::vector<int>> getLines (juce::Rectangle<int> area, const std::vector<juce::Rectangle<int>>& others)
{
    std::vector<int> upright, level;

    for (const auto& other : others)
    {
        if (! other.expanded (Layout::snapDistance + 1).intersects (area))
            continue;

        upright.insert (upright.end(), { other.getX(), other.getRight() });
        level.insert (level.end(), { other.getY(), other.getBottom() });
    }

    return { upright, level };
}
}

Layout::Window* Layout::find (const juce::String& id)
{
    const auto it = std::find_if (windows.begin(), windows.end(), [&] (const auto& w) { return w.id == id; });
    return it != windows.end() ? &*it : nullptr;
}

bool Layout::shows (const juce::String& id) const
{
    const auto* window = find (id);
    return window != nullptr && window->open;
}

bool Layout::isFilled (const juce::String& id) const
{
    const auto* window = find (id);
    return window != nullptr && window->filled;
}

bool Layout::isCovered (const juce::String& id) const
{
    const auto it = std::find_if (windows.begin(), windows.end(), [&] (const auto& w) { return w.id == id; });

    if (it == windows.end() || ! it->open)
        return false;

    const auto area = placeOf (*it);
    return std::any_of (it + 1, windows.end(), [&] (const auto& w) { return w.open && sizeOf (placeOf (w).getIntersection (area)) > 0.4 * sizeOf (area); });
}

Area Layout::findRoom (const juce::String& id) const
{
    const auto usual = getUsualArea (id);
    auto best = usual;
    double least = 1.0e9;

    // The usual place, or the nearest one with less in the way. What fills everything is the background.
    for (const double y : { usual.getY(), 1.0 - usual.getHeight(), 0.0 })
        for (int i = 0; i <= 50; ++i)
        {
            const auto area = usual.withPosition ((1.0 - usual.getWidth()) * i / 50.0, y);
            double cost = 0.02 * std::abs (area.getX() - usual.getX()) + (juce::approximatelyEqual (y, usual.getY()) ? 0.0 : 0.05);

            // The heads of the tracks stay in sight if there is another place.
            if (isFilled ("tracks") && shows ("tracks"))
                cost += 0.25 * sizeOf (area.getIntersection ({ 0.0, 0.0, 0.13, 0.5 })) / sizeOf (area);

            for (const auto& window : windows)
                if (window.open && ! window.filled && window.id != id)
                    cost += sizeOf (window.area.getIntersection (area)) / sizeOf (area);

            if (cost < least - 1.0e-9)
            {
                least = cost;
                best = area;
            }
        }

    return least < 0.3 ? best : usual;
}

void Layout::open (const juce::String& id)
{
    if (auto* window = find (id))
        window->open = true;
    else
        windows.push_back ({ id, findRoom (id) });

    toFront (id);
}

void Layout::close (const juce::String& id)
{
    if (auto* window = find (id))
        window->open = false;
}

bool Layout::toFront (const juce::String& id)
{
    const auto it = std::find_if (windows.begin(), windows.end(), [&] (const auto& w) { return w.id == id; });

    if (it == windows.end() || std::none_of (it + 1, windows.end(), [] (const auto& w) { return w.open; }))
        return false;

    std::rotate (it, it + 1, windows.end());
    return true;
}

void Layout::setFilled (const juce::String& id, bool shouldFill)
{
    if (auto* window = find (id))
        window->filled = shouldFill;
}

void Layout::setArea (const juce::String& id, juce::Rectangle<int> area, juce::Rectangle<int> whole)
{
    if (auto* window = find (id); window != nullptr && ! whole.isEmpty())
    {
        const double width = whole.getWidth(), height = whole.getHeight();
        window->area = { (area.getX() - whole.getX()) / width, (area.getY() - whole.getY()) / height, area.getWidth() / width, area.getHeight() / height };
    }
}

juce::Rectangle<int> Layout::getArea (const juce::String& id, juce::Rectangle<int> whole, juce::Point<int> smallest) const
{
    const auto* window = find (id);

    if (window == nullptr)
        return {};

    if (window->filled)
        return whole;

    // Edges are rounded, not sizes: what touches goes on touching.
    const auto toX = [&] (double x) { return whole.getX() + juce::roundToInt (x * whole.getWidth()); };
    const auto toY = [&] (double y) { return whole.getY() + juce::roundToInt (y * whole.getHeight()); };
    const auto& area = window->area;
    const int width = juce::jmin (whole.getWidth(), juce::jmax (smallest.x, toX (area.getRight()) - toX (area.getX())));
    const int height = juce::jmin (whole.getHeight(), juce::jmax (smallest.y, toY (area.getBottom()) - toY (area.getY())));
    constexpr int reach = 80;
    return { juce::jlimit (juce::jmin (whole.getX(), whole.getX() - width + reach), juce::jmax (whole.getX(), whole.getRight() - reach), toX (area.getX())),
             juce::jlimit (whole.getY(), juce::jmax (whole.getY(), whole.getBottom() - titleHeight), toY (area.getY())), width, height };
}

void Layout::tidy()
{
    auto rest = whole01;

    if (shows ("browser"))
        find ("browser")->area = rest.removeFromRight (0.18);

    if (shows ("overview"))
        find ("overview")->area = rest.removeFromBottom (0.16);

    std::vector<std::pair<Window*, double>> row;
    double sum = 0.0;

    for (const auto& [id, share] : std::initializer_list<std::pair<const char*, double>> { { "channels", 0.24 }, { "pads", 0.24 }, { "roll", 0.42 }, { "spectrum", 0.42 }, { "slots", 0.17 } })
        if (shows (id))
        {
            row.push_back ({ find (id), share });
            sum += share;
        }

    if (shows ("tracks"))
        find ("tracks")->area = row.empty() ? rest : rest.removeFromTop (rest.getHeight() * 0.48);

    const double width = rest.getWidth();

    for (auto& [window, share] : row)
        window->area = rest.removeFromLeft (width * share / sum);

    for (auto& window : windows)
        if (window.open)
            window.filled = false;
}

Layout Layout::getUsual()
{
    Layout layout;
    layout.open ("tracks");
    layout.setFilled ("tracks", true);
    return layout;
}

juce::Rectangle<int> Layout::snapMoved (juce::Rectangle<int> area, const std::vector<juce::Rectangle<int>>& others)
{
    const auto [upright, level] = getLines (area, others);
    return area.translated (findStep ({ area.getX(), area.getRight() }, upright), findStep ({ area.getY(), area.getBottom() }, level));
}

juce::Rectangle<int> Layout::snapResized (juce::Rectangle<int> before, Edges edges, juce::Point<int> distance, juce::Point<int> smallest, const std::vector<juce::Rectangle<int>>& others)
{
    const auto [upright, level] = getLines (juce::Rectangle<int>::leftTopRightBottom (before.getX() + (edges.left ? juce::jmin (0, distance.x) : 0), before.getY() + (edges.top ? juce::jmin (0, distance.y) : 0),
                                                                                      before.getRight() + (edges.right ? juce::jmax (0, distance.x) : 0), before.getBottom() + (edges.bottom ? juce::jmax (0, distance.y) : 0)), others);
    auto area = before;

    if (edges.left)
    {
        const int x = before.getX() + distance.x;
        area.setLeft (juce::jmin (before.getRight() - smallest.x, x + findStep ({ x }, upright)));
    }

    if (edges.right)
    {
        const int x = before.getRight() + distance.x;
        area.setRight (juce::jmax (before.getX() + smallest.x, x + findStep ({ x }, upright)));
    }

    if (edges.top)
    {
        const int y = before.getY() + distance.y;
        area.setTop (juce::jmin (before.getBottom() - smallest.y, y + findStep ({ y }, level)));
    }

    if (edges.bottom)
    {
        const int y = before.getBottom() + distance.y;
        area.setBottom (juce::jmax (before.getY() + smallest.y, y + findStep ({ y }, level)));
    }

    return area;
}

juce::String Layout::toString() const
{
    juce::XmlElement xml ("WINDOWS");

    for (const auto& window : windows)
    {
        auto* child = xml.createNewChildElement ("WINDOW");
        child->setAttribute ("id", window.id);
        child->setAttribute ("x", window.area.getX());
        child->setAttribute ("y", window.area.getY());
        child->setAttribute ("width", window.area.getWidth());
        child->setAttribute ("height", window.area.getHeight());
        child->setAttribute ("open", window.open);
        child->setAttribute ("filled", window.filled);
    }

    return xml.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader());
}

Layout Layout::fromString (const juce::String& text, const juce::StringArray& known)
{
    Layout layout;
    auto left = known;
    const auto xml = juce::parseXML (text);

    if (xml == nullptr)
        return layout;

    if (! xml->hasTagName ("WINDOWS"))
    {
        readSplits (xml.get(), whole01, left, layout.windows, 0);
        return layout;
    }

    for (const auto* child : xml->getChildWithTagNameIterator ("WINDOW"))
    {
        const auto id = child->getStringAttribute ("id");
        const Area area (child->getDoubleAttribute ("x"), child->getDoubleAttribute ("y"), child->getDoubleAttribute ("width"), child->getDoubleAttribute ("height"));
        const auto fits = [] (double value, double low, double high) { return std::isfinite (value) && value >= low && value <= high; };

        if (! left.contains (id) || ! fits (area.getX(), -1.0, 1.0) || ! fits (area.getY(), -1.0, 1.0) || ! fits (area.getWidth(), 0.001, 1.0) || ! fits (area.getHeight(), 0.001, 1.0))
            continue;

        left.removeString (id);
        layout.windows.push_back ({ id, area, child->getBoolAttribute ("open", true), child->getBoolAttribute ("filled") });
    }

    return layout;
}
