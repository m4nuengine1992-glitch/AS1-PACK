#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

#include "WindowLook.h"

void WindowLook::darkenTitleBar (juce::Component& window)
{
   #if JUCE_WINDOWS
    auto* const peer = window.getPeer();
    const auto library = LoadLibraryExW (L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); // stays loaded, Windows uses it anyway
    using Set = HRESULT (WINAPI*) (HWND, DWORD, LPCVOID, DWORD);
    const auto set = library != nullptr ? reinterpret_cast<Set> (reinterpret_cast<void*> (GetProcAddress (library, "DwmSetWindowAttribute"))) : nullptr;

    if (peer == nullptr || set == nullptr)
        return;

    const auto handle = static_cast<HWND> (peer->getNativeHandle());
    const BOOL dark = TRUE;

    if (FAILED (set (handle, 20, &dark, sizeof (dark)))) // DWMWA_USE_IMMERSIVE_DARK_MODE
        set (handle, 19, &dark, sizeof (dark));          // its number before Windows 10 20H1

    // Windows 11 takes the colours themselves, older ones refuse this.
    const auto colour = [] (juce::Colour c) { return RGB (c.getRed(), c.getGreen(), c.getBlue()); };
    const COLORREF border = colour (Colours::outline), caption = colour (Colours::panel), text = colour (Colours::text);
    set (handle, 34, &border, sizeof (border));
    set (handle, 35, &caption, sizeof (caption));
    set (handle, 36, &text, sizeof (text));
   #else
    juce::ignoreUnused (window);
   #endif
}

void WindowLook::drawDocumentWindowTitleBar (juce::DocumentWindow& window, juce::Graphics& g, int w, int h, int titleX, int titleW, const juce::Image*, bool)
{
    const bool active = window.isActiveWindow();
    g.fillAll (active ? Colours::key : Colours::panel);
    g.setColour (Colours::line);
    g.drawHorizontalLine (h - 1, 0.0f, (float) w);
    g.setColour (active ? Colours::text : Colours::dim);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText (window.getName(), juce::Rectangle<int> (titleX, 0, titleW, h).withTrimmedLeft (6), juce::Justification::centredLeft);
}

juce::Button* WindowLook::createDocumentWindowButton (int type)
{
    struct Cross final : public juce::Button
    {
        Cross() : Button (juce::String()) { setTooltip (utf8 ("Schließen")); }

        void paintButton (juce::Graphics& g, bool isOver, bool) override
        {
            if (isOver)
            {
                g.setColour (Colours::outline);
                g.fillRect (getLocalBounds().reduced (0, 2));
            }

            const auto cross = getLocalBounds().withSizeKeepingCentre (9, 9).toFloat();
            g.setColour (isOver ? Colours::text : Colours::dim);
            g.drawLine ({ cross.getTopLeft(), cross.getBottomRight() }, 1.4f);
            g.drawLine ({ cross.getBottomLeft(), cross.getTopRight() }, 1.4f);
        }
    };

    return type == juce::DocumentWindow::closeButton ? new Cross : LookAndFeel_V4::createDocumentWindowButton (type);
}

void WindowLook::positionDocumentWindowButtons (juce::DocumentWindow& window, int x, int y, int w, int h, juce::Button* minimise, juce::Button* maximise, juce::Button* close, bool left)
{
    if (minimise != nullptr || maximise != nullptr || close == nullptr)
        LookAndFeel_V4::positionDocumentWindowButtons (window, x, y, w, h, minimise, maximise, close, left);
    else
        close->setBounds (x + w - 30, y, 30, h);
}

void WindowLook::drawResizableFrame (juce::Graphics&, int, int, const juce::BorderSize<int>&) {}

void WindowLook::drawResizableWindowBorder (juce::Graphics& g, int w, int h, const juce::BorderSize<int>& border, juce::ResizableWindow& window)
{
    if (border.isEmpty())
        return;

    const juce::Rectangle<int> area (w, h);
    g.saveState();
    g.excludeClipRegion (border.subtractedFrom (area));
    g.fillAll (window.isActiveWindow() ? Colours::key : Colours::panel);
    g.setColour (Colours::outline);
    g.drawRect (area, 1);
    g.restoreState();
}

void WindowLook::drawPopupMenuBackgroundWithOptions (juce::Graphics& g, int w, int h, const juce::PopupMenu::Options&)
{
    g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
    g.setColour (Colours::outline);
    g.drawRect (0, 0, w, h);
}
