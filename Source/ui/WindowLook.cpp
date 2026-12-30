#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

#include "MasterData.h"
#include "SteadyWindow.h"
#include "WindowLook.h"

WindowLook::WindowLook()
{
    interRegular = juce::Typeface::createSystemTypefaceFor (MasterData::InterRegular_ttf, MasterData::InterRegular_ttfSize);
    interMedium = juce::Typeface::createSystemTypefaceFor (MasterData::InterMedium_ttf, MasterData::InterMedium_ttfSize);
    setDefaultSansSerifTypefaceName ("Inter");
}

juce::Typeface::Ptr WindowLook::getTypefaceForFont (const juce::Font& font)
{
    // Preserve monospace fonts (e.g. time display).
    if (font.getTypefaceName() == juce::Font::getDefaultMonospacedFontName())
        return LookAndFeel_V4::getTypefaceForFont (font);

    if (font.isBold() && interMedium != nullptr)
        return interMedium;

    if (interRegular != nullptr)
        return interRegular;

    return LookAndFeel_V4::getTypefaceForFont (font);
}

void WindowLook::darkenTitleBar (juce::Component& window)
{
   #if JUCE_WINDOWS
    const BOOL dark = TRUE;

    if (! SteadyWindow::setAttribute (window, 20, &dark, sizeof (dark))) // DWMWA_USE_IMMERSIVE_DARK_MODE
        SteadyWindow::setAttribute (window, 19, &dark, sizeof (dark));     // its number before Windows 10 20H1

    // Windows 11 takes the colours themselves, older ones refuse this.
    const auto colour = [] (juce::Colour c) { return RGB (c.getRed(), c.getGreen(), c.getBlue()); };
    const COLORREF border = colour (Colours::outline), caption = colour (Colours::panel), text = colour (Colours::text);
    SteadyWindow::setAttribute (window, 34, &border, sizeof (border));
    SteadyWindow::setAttribute (window, 35, &caption, sizeof (caption));
    SteadyWindow::setAttribute (window, 36, &text, sizeof (text));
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

void WindowLook::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    auto bounds = button.getLocalBounds().toFloat().reduced (0.5f, 0.5f);
    StudioControls::drawStudioButton (g, bounds, backgroundColour, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown,
                                      button.isEnabled(),
                                      button.isConnectedOnLeft(), button.isConnectedOnRight(),
                                      button.isConnectedOnTop(), button.isConnectedOnBottom());
}

void WindowLook::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                   float sliderPosProportional, float, float, juce::Slider& slider)
{
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    StudioControls::drawRotaryKnob (g, juce::Rectangle<int> (x, y, width, height).toFloat(),
                                    sliderPosProportional, slider.isMouseOver(), slider.isMouseButtonDown(),
                                    slider.isEnabled(), bipolar);
}

void WindowLook::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto corner = juce::jmin (Colours::cornerRadius, (float) height * 0.4f);
    const auto bounds = juce::Rectangle<float> (0.5f, 0.5f, (float) width - 1.0f, (float) height - 1.0f);

    g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle (bounds, corner);
    g.setColour (box.findColour (juce::ComboBox::outlineColourId).withAlpha (box.isEnabled() ? 0.75f : 0.35f));
    g.drawRoundedRectangle (bounds, corner, 1.0f);

    const auto arrowZone = juce::Rectangle<float> ((float) width - 22.0f, 0.0f, 16.0f, (float) height);
    juce::Path path;
    path.startNewSubPath (arrowZone.getX() + 3.0f, arrowZone.getCentreY() - 2.0f);
    path.lineTo (arrowZone.getCentreX(), arrowZone.getCentreY() + 2.5f);
    path.lineTo (arrowZone.getRight() - 3.0f, arrowZone.getCentreY() - 2.0f);

    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withAlpha (box.isEnabled() ? 0.9f : 0.25f));
    g.strokePath (path, juce::PathStrokeType (1.6f));
}

void WindowLook::drawPopupMenuBackgroundWithOptions (juce::Graphics& g, int w, int h, const juce::PopupMenu::Options&)
{
    const auto area = juce::Rectangle<float> (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f);
    g.setColour (findColour (juce::PopupMenu::backgroundColourId));
    g.fillRoundedRectangle (area, Colours::panelRadius);
    g.setColour (Colours::outline);
    g.drawRoundedRectangle (area, Colours::panelRadius, 1.0f);
}
