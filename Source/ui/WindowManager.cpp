#include "WindowManager.h"

namespace
{
juce::Rectangle<int> getPrimaryArea()
{
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        return display->userBounds.toNearestInt();

    return { 0, 0, 1280, 720 };
}
}

WindowManager::WindowManager (juce::PropertiesFile& s)
    : settings (s)
{
    load();
}

void WindowManager::load()
{
    if (auto xml = settings.getXmlValue (settingsKey); xml != nullptr && xml->hasTagName ("WORKSPACE_LAYOUT"))
        state = std::move (xml);
    else
        state = std::make_unique<juce::XmlElement> ("WORKSPACE_LAYOUT");
}

void WindowManager::save()
{
    settings.setValue (settingsKey, state.get());
    settings.saveIfNeeded();
}

void WindowManager::resetToDefaults()
{
    state = std::make_unique<juce::XmlElement> ("WORKSPACE_LAYOUT");
    save();
}

//==============================================================================
juce::Rectangle<int> WindowManager::getTargetDisplayArea (const juce::Rectangle<int>& bounds)
{
    const auto& displays = juce::Desktop::getInstance().getDisplays().displays;

    if (displays.isEmpty())
        return { 0, 0, 1280, 720 };

    int bestArea = 0;
    juce::Rectangle<int> best = getPrimaryArea();

    for (const auto& display : displays)
    {
        const auto area = display.userBounds.toNearestInt();
        const auto intersection = area.getIntersection (bounds);

        if (intersection.getWidth() >= 60 && intersection.getHeight() >= 40)
        {
            const int pixels = intersection.getWidth() * intersection.getHeight();

            if (pixels > bestArea)
            {
                bestArea = pixels;
                best = area;
            }
        }
    }

    return best;
}

juce::Rectangle<int> WindowManager::clampToDisplays (juce::Rectangle<int> bounds, int minWidth, int minHeight)
{
    const auto area = getTargetDisplayArea (bounds);
    const int maxW = juce::jmax (100, area.getWidth());
    const int maxH = juce::jmax (100, area.getHeight());
    const int w = juce::jlimit (juce::jmin (minWidth, maxW), maxW, bounds.getWidth());
    const int h = juce::jlimit (juce::jmin (minHeight, maxH), maxH, bounds.getHeight());
    const int x = juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - w), bounds.getX());
    const int y = juce::jlimit (area.getY(), juce::jmax (area.getY(), area.getBottom() - h), bounds.getY());
    return { x, y, w, h };
}

juce::Rectangle<int> WindowManager::getDefaultMainBounds (int preferredWidth, int preferredHeight)
{
    const auto area = getPrimaryArea();
    const int w = juce::jlimit (juce::jmin (1240, area.getWidth()), area.getWidth(), preferredWidth);
    const int h = juce::jlimit (juce::jmin (560, area.getHeight()), area.getHeight(), preferredHeight);
    return clampToDisplays (area.withSizeKeepingCentre (w, h), juce::jmin (1240, area.getWidth()), juce::jmin (400, area.getHeight()));
}

juce::Rectangle<int> WindowManager::getDefaultPanelBounds (const juce::Rectangle<int>& ownerBounds, int width, int height, int cascadeIndex)
{
    const auto area = ownerBounds.isEmpty() ? getPrimaryArea() : getTargetDisplayArea (ownerBounds);
    const auto base = ownerBounds.isEmpty() ? area : ownerBounds;
    const int step = (cascadeIndex % 6) * 28;
    const auto proposed = base.withSizeKeepingCentre (width, height).translated (step, step);
    return clampToDisplays (proposed, juce::jmin (width, 200), juce::jmin (height, 120));
}

//==============================================================================
juce::XmlElement& WindowManager::getOrCreateSection (const juce::String& tag)
{
    if (auto* existing = state->getChildByName (tag))
        return *existing;

    return *state->createNewChildElement (tag);
}

const juce::XmlElement* WindowManager::findSection (const juce::String& tag) const
{
    return state->getChildByName (tag);
}

juce::XmlElement& WindowManager::getOrCreateChild (const juce::String& sectionTag, const juce::String& id)
{
    auto& section = getOrCreateSection (sectionTag);

    for (auto* child : section.getChildIterator())
        if (child->getStringAttribute ("id") == id)
            return *child;

    auto* created = section.createNewChildElement ("ITEM");
    created->setAttribute ("id", id);
    return *created;
}

const juce::XmlElement* WindowManager::findChild (const juce::String& sectionTag, const juce::String& id) const
{
    if (const auto* section = findSection (sectionTag))
        for (const auto* child : section->getChildIterator())
            if (child->getStringAttribute ("id") == id)
                return child;

    return nullptr;
}

//==============================================================================
void WindowManager::restoreMainWindow (juce::DocumentWindow& window, int minWidth, int minHeight, int defaultWidth, int defaultHeight)
{
    if (const auto* main = findSection ("MAIN"); main != nullptr && main->hasAttribute ("x") && main->hasAttribute ("w"))
    {
        const juce::Rectangle<int> saved (main->getIntAttribute ("x"),
                                          main->getIntAttribute ("y"),
                                          main->getIntAttribute ("w", defaultWidth),
                                          main->getIntAttribute ("h", defaultHeight));
        const auto clamped = clampToDisplays (saved, minWidth, minHeight);
        window.setBounds (clamped);

        if (main->getBoolAttribute ("maximized", false))
            window.setFullScreen (false), window.maximiseButtonPressed();
    }
    else
    {
        window.setBounds (getDefaultMainBounds (defaultWidth, defaultHeight));
    }
}

void WindowManager::saveMainWindow (const juce::DocumentWindow& window)
{
    auto& main = getOrCreateSection ("MAIN");
    const bool maximized = window.isFullScreen() || (window.getPeer() != nullptr && window.getPeer()->isFullScreen());
    main.setAttribute ("maximized", maximized);

    if (! maximized)
    {
        const auto b = window.getBounds();
        main.setAttribute ("x", b.getX());
        main.setAttribute ("y", b.getY());
        main.setAttribute ("w", b.getWidth());
        main.setAttribute ("h", b.getHeight());
    }
}

void WindowManager::restorePanel (const juce::String& id, juce::TopLevelWindow& window, const juce::Rectangle<int>& ownerBounds,
                                  int defaultWidth, int defaultHeight, int cascadeIndex, bool restoreSize)
{
    const int w = window.getWidth() > 0 ? window.getWidth() : defaultWidth;
    const int h = window.getHeight() > 0 ? window.getHeight() : defaultHeight;

    if (const auto* saved = findChild ("PANELS", id); saved != nullptr && saved->hasAttribute ("x") && saved->hasAttribute ("y"))
    {
        const int useW = restoreSize ? saved->getIntAttribute ("w", w) : w;
        const int useH = restoreSize ? saved->getIntAttribute ("h", h) : h;
        const auto clamped = clampToDisplays ({ saved->getIntAttribute ("x"), saved->getIntAttribute ("y"), useW, useH },
                                              juce::jmin (useW, 200), juce::jmin (useH, 120));
        window.setBounds (clamped);
    }
    else
    {
        window.setBounds (getDefaultPanelBounds (ownerBounds, w, h, cascadeIndex));
    }
}

void WindowManager::savePanel (const juce::String& id, const juce::TopLevelWindow& window, bool visible)
{
    auto& child = getOrCreateChild ("PANELS", id);
    const auto b = window.getBounds();
    child.setAttribute ("x", b.getX());
    child.setAttribute ("y", b.getY());
    child.setAttribute ("w", b.getWidth());
    child.setAttribute ("h", b.getHeight());
    child.setAttribute ("visible", visible);
}

bool WindowManager::wasPanelVisible (const juce::String& id) const
{
    if (const auto* saved = findChild ("PANELS", id))
        return saved->getBoolAttribute ("visible", false);

    return false;
}

void WindowManager::setPanelVisible (const juce::String& id, bool visible)
{
    getOrCreateChild ("PANELS", id).setAttribute ("visible", visible);
}

juce::Rectangle<int> WindowManager::getPluginWindowBounds (const juce::String& key, int width, int height, int cascadeIndex) const
{
    if (key.isNotEmpty())
        if (const auto* saved = findChild ("PLUGINS", key); saved != nullptr && saved->hasAttribute ("x") && saved->hasAttribute ("y"))
            return clampToDisplays ({ saved->getIntAttribute ("x"), saved->getIntAttribute ("y"), width, height },
                                    juce::jmin (width, 160), juce::jmin (height, 100));

    return getDefaultPanelBounds (getPrimaryArea(), width, height, cascadeIndex);
}

void WindowManager::savePluginWindowBounds (const juce::String& key, const juce::Rectangle<int>& bounds)
{
    if (key.isEmpty())
        return;

    auto& child = getOrCreateChild ("PLUGINS", key);
    child.setAttribute ("x", bounds.getX());
    child.setAttribute ("y", bounds.getY());
    child.setAttribute ("w", bounds.getWidth());
    child.setAttribute ("h", bounds.getHeight());
}

//==============================================================================
WindowManager::Workspace WindowManager::getWorkspace() const
{
    if (const auto* ws = findSection ("STATE"))
        return (Workspace) juce::jlimit (0, 2, ws->getIntAttribute ("workspace", (int) Workspace::production));

    return Workspace::production;
}

void WindowManager::setWorkspace (Workspace workspace)
{
    getOrCreateSection ("STATE").setAttribute ("workspace", (int) workspace);
}

bool WindowManager::isBrowserOpen() const
{
    if (const auto* ws = findSection ("STATE"))
        return ws->getBoolAttribute ("browserOpen", true);

    return settings.getBoolValue ("browserOpen", true);
}

void WindowManager::setBrowserOpen (bool open)
{
    getOrCreateSection ("STATE").setAttribute ("browserOpen", open);
    settings.setValue ("browserOpen", open);
}

int WindowManager::getBrowserWidth() const
{
    if (const auto* ws = findSection ("STATE"))
        return juce::jlimit (minBrowserWidth, maxBrowserWidth, ws->getIntAttribute ("browserWidth", defaultBrowserWidth));

    return defaultBrowserWidth;
}

void WindowManager::setBrowserWidth (int width)
{
    getOrCreateSection ("STATE").setAttribute ("browserWidth", juce::jlimit (minBrowserWidth, maxBrowserWidth, width));
}

bool WindowManager::isEditorOpen() const
{
    // On a fresh install the Piano Roll / Editor must start closed and only open on explicit user action.
    if (const auto* ws = findSection ("STATE"))
        return ws->getBoolAttribute ("editorOpen", false);

    return false;
}

void WindowManager::setEditorOpen (bool open)
{
    getOrCreateSection ("STATE").setAttribute ("editorOpen", open);
    settings.setValue ("dock", open);
}

int WindowManager::getDockHeight() const
{
    if (const auto* ws = findSection ("STATE"))
        return juce::jmax (0, ws->getIntAttribute ("dockHeight", 0));

    return settings.getIntValue ("dockHeight", 0);
}

void WindowManager::setDockHeight (int height)
{
    getOrCreateSection ("STATE").setAttribute ("dockHeight", juce::jmax (0, height));
    settings.setValue ("dockHeight", juce::jmax (0, height));
}

