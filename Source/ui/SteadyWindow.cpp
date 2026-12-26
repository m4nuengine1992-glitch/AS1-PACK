#include "SteadyWindow.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

bool SteadyWindow::setAttribute (juce::Component& window, unsigned long attribute, const void* value, unsigned long size)
{
   #if JUCE_WINDOWS
    auto* const peer = window.getPeer();
    static const auto library = LoadLibraryExW (L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); // stays loaded, Windows uses it anyway
    using Set = HRESULT (WINAPI*) (HWND, DWORD, LPCVOID, DWORD);
    const auto set = library != nullptr ? reinterpret_cast<Set> (reinterpret_cast<void*> (GetProcAddress (library, "DwmSetWindowAttribute"))) : nullptr;
    return peer != nullptr && set != nullptr && SUCCEEDED (set (static_cast<HWND> (peer->getNativeHandle()), attribute, value, size));
   #else
    juce::ignoreUnused (window, attribute, value, size);
    return false;
   #endif
}

namespace
{
bool setFlag (juce::Component& window, unsigned long attribute, bool on)
{
    const int value = on ? 1 : 0; // a BOOL
    return SteadyWindow::setAttribute (window, attribute, &value, sizeof (value));
}

constexpr unsigned long noTransitions = 3, cloak = 13; // DWMWA_TRANSITIONS_FORCEDISABLED, DWMWA_CLOAK
}

void SteadyWindow::show (juce::TopLevelWindow& window)
{
    setFlag (window, noTransitions, true);
    const bool isCloaked = setFlag (window, cloak, true); // open and drawn, but not yet on the screen
    window.setVisible (true);
    window.toFront (true);

    if (isCloaked)
        juce::Timer::callAfterDelay (50, [safe = juce::Component::SafePointer<juce::TopLevelWindow> (&window)]
        {
            if (safe != nullptr)
                setFlag (*safe, cloak, false);
        });
}

void SteadyWindow::hide (juce::TopLevelWindow& window)
{
    setFlag (window, noTransitions, true);
    window.setVisible (false);
}
