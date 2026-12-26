#pragma once
#include "TrackHeader.h"

/** What the windows and menus around the DAW look like: steel instead of the system's white. */
struct WindowLook final : public juce::LookAndFeel_V4
{
    void drawDocumentWindowTitleBar (juce::DocumentWindow&, juce::Graphics&, int w, int h, int titleX, int titleW, const juce::Image*, bool) override;
    juce::Button* createDocumentWindowButton (int type) override;
    void positionDocumentWindowButtons (juce::DocumentWindow&, int x, int y, int w, int h, juce::Button* minimise, juce::Button* maximise, juce::Button* close, bool) override;
    void drawResizableFrame (juce::Graphics&, int w, int h, const juce::BorderSize<int>&) override;
    void drawResizableWindowBorder (juce::Graphics&, int w, int h, const juce::BorderSize<int>&, juce::ResizableWindow&) override;
    void drawPopupMenuBackgroundWithOptions (juce::Graphics&, int w, int h, const juce::PopupMenu::Options&) override;

    /** Asks Windows for a dark title bar. Before Windows 10 1809 there is none, then nothing changes. */
    static void darkenTitleBar (juce::Component& window);
};
