#include "Layout.h"

namespace
{
using Node = Layout::Node;
using Owner = std::unique_ptr<Node>;

Owner makePanel (const juce::String& panel)
{
    auto node = std::make_unique<Node>();
    node->panel = panel;
    return node;
}

Owner copy (const Owner& node)
{
    if (node == nullptr)
        return {};

    auto made = std::make_unique<Node>();
    made->panel = node->panel;
    made->sideBySide = node->sideBySide;
    made->share = node->share;
    made->first = copy (node->first);
    made->second = copy (node->second);
    return made;
}

/** Where a panel hangs. nullptr: nowhere. */
Owner* find (Owner& node, const juce::String& panel)
{
    if (node == nullptr)
        return nullptr;

    if (node->first == nullptr)
        return node->panel == panel ? &node : nullptr;

    auto* found = find (node->first, panel);
    return found != nullptr ? found : find (node->second, panel);
}

bool take (Owner& node, const juce::String& panel)
{
    if (node == nullptr || node->first == nullptr)
        return false;

    for (auto [one, other] : { std::pair { &node->first, &node->second }, std::pair { &node->second, &node->first } })
        if ((*one)->first == nullptr && (*one)->panel == panel)
        {
            auto rest = std::move (*other);
            node = std::move (rest);
            return true;
        }

    return take (node->first, panel) || take (node->second, panel);
}

void collect (const Owner& node, juce::StringArray& panels)
{
    if (node == nullptr)
        return;

    if (node->first == nullptr)
        panels.add (node->panel);

    collect (node->first, panels);
    collect (node->second, panels);
}

juce::Point<int> getMinimum (const Node& node, int gap, const Layout::GetMinimum& get)
{
    if (node.first == nullptr)
        return get (node.panel);

    const auto a = getMinimum (*node.first, gap, get), b = getMinimum (*node.second, gap, get);
    return node.sideBySide ? juce::Point<int> (a.x + gap + b.x, juce::jmax (a.y, b.y)) : juce::Point<int> (juce::jmax (a.x, b.x), a.y + gap + b.y);
}

void place (Node& node, juce::Rectangle<int> area, int gap, const Layout::GetMinimum& get, Layout::Arrangement& result)
{
    if (node.first == nullptr)
    {
        result.places.push_back ({ node.panel, area });
        return;
    }

    const auto a = getMinimum (*node.first, gap, get), b = getMinimum (*node.second, gap, get);
    const int least = node.sideBySide ? a.x : a.y, other = node.sideBySide ? b.x : b.y;
    const int room = juce::jmax (0, (node.sideBySide ? area.getWidth() : area.getHeight()) - gap);

    // Too small for both: each gets less in the same proportion.
    const int size = room >= least + other ? juce::jlimit (least, room - other, juce::roundToInt (room * node.share))
                                           : juce::roundToInt (room * (double) least / juce::jmax (1, least + other));
    const auto whole = area;
    const auto one = node.sideBySide ? area.removeFromLeft (size) : area.removeFromTop (size);
    result.lines.push_back ({ &node, node.sideBySide ? area.removeFromLeft (gap) : area.removeFromTop (gap), whole });
    place (*node.first, one, gap, get, result);
    place (*node.second, area, gap, get, result);
}

std::unique_ptr<juce::XmlElement> toXml (const Node& node)
{
    if (node.first == nullptr)
    {
        auto xml = std::make_unique<juce::XmlElement> ("PANEL");
        xml->setAttribute ("id", node.panel);
        return xml;
    }

    auto xml = std::make_unique<juce::XmlElement> ("SPLIT");
    xml->setAttribute ("sideBySide", node.sideBySide ? 1 : 0);
    xml->setAttribute ("share", juce::String (node.share, 4));
    xml->addChildElement (toXml (*node.first).release());
    xml->addChildElement (toXml (*node.second).release());
    return xml;
}

Owner fromXml (const juce::XmlElement* xml, juce::StringArray& left, int depth)
{
    if (xml == nullptr || depth > 20)
        return {};

    if (xml->hasTagName ("PANEL"))
    {
        const auto panel = xml->getStringAttribute ("id");

        if (! left.contains (panel))
            return {};

        left.removeString (panel);
        return makePanel (panel);
    }

    if (! xml->hasTagName ("SPLIT"))
        return {};

    auto first = fromXml (xml->getChildElement (0), left, depth + 1), second = fromXml (xml->getChildElement (1), left, depth + 1);

    if (first == nullptr || second == nullptr)
        return first != nullptr ? std::move (first) : std::move (second);

    auto node = std::make_unique<Node>();
    const double share = xml->getDoubleAttribute ("share", 0.5);
    node->sideBySide = xml->getBoolAttribute ("sideBySide");
    node->share = std::isfinite (share) ? juce::jlimit (0.02, 0.98, share) : 0.5;
    node->first = std::move (first);
    node->second = std::move (second);
    return node;
}
}

Layout::Layout (const juce::String& panel)  : root (makePanel (panel)) {}
Layout::Layout (const Layout& other)        : root (copy (other.root)) {}

Layout& Layout::operator= (const Layout& other)
{
    root = copy (other.root);
    return *this;
}

juce::StringArray Layout::getPanels() const
{
    juce::StringArray panels;
    collect (root, panels);
    return panels;
}

bool Layout::contains (const juce::String& panel) const     { return getPanels().contains (panel); }

void Layout::dock (const juce::String& panel, const juce::String& target, Side side, double share)
{
    if (panel == target || (target.isNotEmpty() && ! contains (target)))
        return;

    if (root == nullptr)
    {
        root = makePanel (panel);
        return;
    }

    if (contains (panel) && ! remove (panel))
        return; // the only one

    auto& place = target.isEmpty() ? root : *find (root, target);
    const bool before = side == Side::left || side == Side::top;
    auto split = std::make_unique<Node>();
    split->sideBySide = side == Side::left || side == Side::right;
    split->share = juce::jlimit (0.02, 0.98, before ? share : 1.0 - share);
    split->first = before ? makePanel (panel) : std::move (place);
    split->second = before ? std::move (place) : makePanel (panel);
    place = std::move (split);
}

bool Layout::remove (const juce::String& panel)     { return take (root, panel); }

void Layout::swap (const juce::String& a, const juce::String& b)
{
    if (auto *one = find (root, a), *other = find (root, b); one != nullptr && other != nullptr)
        std::swap ((*one)->panel, (*other)->panel);
}

void Layout::replace (const juce::String& panel, const juce::String& by)
{
    if (contains (by))
        return;

    if (auto* place = find (root, panel))
        (*place)->panel = by;
}

Layout::Arrangement Layout::arrange (juce::Rectangle<int> area, int gap, const GetMinimum& get)
{
    Arrangement result;

    if (root != nullptr)
        place (*root, area, gap, get, result);

    return result;
}

juce::String Layout::toString() const
{
    return root != nullptr ? toXml (*root)->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()) : juce::String();
}

Layout Layout::fromString (const juce::String& text, const juce::StringArray& known)
{
    Layout layout;
    auto left = known;
    const auto xml = juce::parseXML (text);
    layout.root = fromXml (xml.get(), left, 0);
    return layout;
}
