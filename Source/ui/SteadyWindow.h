#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

/** Opens and closes a window without the empty grey frame that Windows shows and animates before anything is
    drawn in it. Elsewhere it only shows and hides. */
namespace SteadyWindow
{
    void show (juce::TopLevelWindow&);

    /** To be called before the content is taken apart, or Windows fades out an empty window. */
    void hide (juce::TopLevelWindow&);

    /** Sets one of the DWMWA_ attributes. False if there is no window or this Windows does not know it. */
    bool setAttribute (juce::Component&, unsigned long attribute, const void* value, unsigned long size);
}
