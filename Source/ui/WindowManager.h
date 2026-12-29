#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** Central management for the main window, auxiliary panel windows, plugin windows,
    and persistent docked workspace state. Ensures no window ever opens outside the
    visible workspace across monitor changes, scaling, or restarts. */
class WindowManager final
{
public:
    enum class Workspace { production = 0, recording = 1, mix = 2 };

    explicit WindowManager (juce::PropertiesFile&);

    //==============================================================================
    /** Returns the visible user bounds of the display containing most of bounds,
        or the primary display if none intersects meaningfully. */
    static juce::Rectangle<int> getTargetDisplayArea (const juce::Rectangle<int>& bounds);

    /** Clamps bounds strictly inside a visible display user area so title bar and
        content remain reachable. */
    static juce::Rectangle<int> clampToDisplays (juce::Rectangle<int> bounds, int minWidth = 200, int minHeight = 120);

    static juce::Rectangle<int> getDefaultMainBounds (int preferredWidth, int preferredHeight);
    static juce::Rectangle<int> getDefaultPanelBounds (const juce::Rectangle<int>& ownerBounds, int width, int height, int cascadeIndex = 0);

    //==============================================================================
    void restoreMainWindow (juce::DocumentWindow&, int minWidth, int minHeight, int defaultWidth, int defaultHeight);
    void saveMainWindow (const juce::DocumentWindow&);

    void restorePanel (const juce::String& id, juce::TopLevelWindow&, const juce::Rectangle<int>& ownerBounds,
                       int defaultWidth, int defaultHeight, int cascadeIndex = 0, bool restoreSize = true);
    void savePanel (const juce::String& id, const juce::TopLevelWindow&, bool visible);
    bool wasPanelVisible (const juce::String& id) const;
    void setPanelVisible (const juce::String& id, bool visible);

    juce::Rectangle<int> getPluginWindowBounds (const juce::String& key, int width, int height, int cascadeIndex) const;
    void savePluginWindowBounds (const juce::String& key, const juce::Rectangle<int>& bounds);

    //==============================================================================
    Workspace getWorkspace() const;
    void setWorkspace (Workspace);

    bool isBrowserOpen() const;
    void setBrowserOpen (bool);

    int getBrowserWidth() const;
    void setBrowserWidth (int);

    bool isEditorOpen() const;
    void setEditorOpen (bool);

    int getDockHeight() const;
    void setDockHeight (int);

    void save();
    void resetToDefaults();

    static constexpr int defaultBrowserWidth = 280;
    static constexpr int minBrowserWidth = 200;
    static constexpr int maxBrowserWidth = 520;
    static constexpr const char* settingsKey = "workspaceLayout";

private:
    juce::XmlElement& getOrCreateSection (const juce::String& tag);
    const juce::XmlElement* findSection (const juce::String& tag) const;
    juce::XmlElement& getOrCreateChild (const juce::String& sectionTag, const juce::String& id);
    const juce::XmlElement* findChild (const juce::String& sectionTag, const juce::String& id) const;
    void load();

    juce::PropertiesFile& settings;
    std::unique_ptr<juce::XmlElement> state;
};

