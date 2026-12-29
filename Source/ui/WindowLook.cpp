#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

#include "SteadyWindow.h"
#include "WindowLook.h"
#include "ObsidianData.h"
#include "MasterData.h"

namespace
{
constexpr float corner = 8.0f;

void applyStudioColours (juce::LookAndFeel& look)
{
    look.setColour (juce::ResizableWindow::backgroundColourId, Colours::background);
    look.setColour (juce::TextButton::buttonColourId, Colours::raised);
    look.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff1E3A38));
    look.setColour (juce::TextButton::textColourOffId, Colours::text);
    look.setColour (juce::TextButton::textColourOnId, Colours::accent);
    look.setColour (juce::ComboBox::backgroundColourId, Colours::background);
    look.setColour (juce::ComboBox::outlineColourId, Colours::line);
    look.setColour (juce::ComboBox::textColourId, Colours::text);
    look.setColour (juce::ComboBox::arrowColourId, Colours::dim);
    look.setColour (juce::Slider::backgroundColourId, Colours::lane);
    look.setColour (juce::Slider::trackColourId, Colours::accent);
    look.setColour (juce::Slider::thumbColourId, Colours::text);
    look.setColour (juce::Slider::textBoxTextColourId, Colours::text);
    look.setColour (juce::Slider::textBoxBackgroundColourId, Colours::background);
    look.setColour (juce::Slider::textBoxOutlineColourId, Colours::line);
    look.setColour (juce::ScrollBar::thumbColourId, juce::Colour (0xff3A4352));
    look.setColour (juce::Label::textColourId, Colours::text);
    look.setColour (juce::ToggleButton::textColourId, Colours::text);
    look.setColour (juce::ToggleButton::tickColourId, Colours::accent);
    look.setColour (juce::ToggleButton::tickDisabledColourId, Colours::dim);
    look.setColour (juce::PopupMenu::backgroundColourId, Colours::panel);
    look.setColour (juce::PopupMenu::textColourId, Colours::text);
    look.setColour (juce::PopupMenu::highlightedBackgroundColourId, Colours::accent);
    look.setColour (juce::PopupMenu::highlightedTextColourId, Colours::onAccent);
    look.setColour (juce::TextEditor::backgroundColourId, Colours::background);
    look.setColour (juce::TextEditor::textColourId, Colours::text);
    look.setColour (juce::TextEditor::outlineColourId, Colours::line);
    look.setColour (juce::TextEditor::focusedOutlineColourId, Colours::accent);
    look.setColour (juce::TextEditor::highlightColourId, Colours::accent.withAlpha (0.35f));
    look.setColour (juce::TextEditor::highlightedTextColourId, Colours::text);
    look.setColour (juce::CaretComponent::caretColourId, Colours::accent);
    look.setColour (juce::ListBox::backgroundColourId, Colours::panel);
    look.setColour (juce::ListBox::textColourId, Colours::text);
    look.setColour (juce::AlertWindow::backgroundColourId, Colours::panel);
    look.setColour (juce::AlertWindow::textColourId, Colours::text);
    look.setColour (juce::AlertWindow::outlineColourId, Colours::line);
    look.setColour (juce::TooltipWindow::backgroundColourId, Colours::raised);
    look.setColour (juce::TooltipWindow::textColourId, Colours::text);
    look.setColour (juce::TooltipWindow::outlineColourId, Colours::line);
}
}

WindowLook::WindowLook()
{
    uiTypeface = juce::Typeface::createSystemTypefaceFor (ObsidianData::InterVariable_ttf, (size_t) ObsidianData::InterVariable_ttfSize);

    if (uiTypeface == nullptr)
        uiTypeface = juce::Typeface::createSystemTypefaceFor (MasterData::InterRegular_ttf, (size_t) MasterData::InterRegular_ttfSize);

    applyStudioColours (*this);
}

juce::Typeface::Ptr WindowLook::getTypefaceForFont (const juce::Font& font)
{
    const auto name = font.getTypefaceName();

    if (uiTypeface != nullptr && name != juce::Font::getDefaultMonospacedFontName() && ! name.containsIgnoreCase ("mono"))
        return uiTypeface;

    return LookAndFeel_V4::getTypefaceForFont (font);
}

juce::Font WindowLook::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return juce::Font (juce::FontOptions (juce::jmin (14.0f, (float) buttonHeight * 0.48f)));
}

juce::Font WindowLook::getLabelFont (juce::Label& label)
{
    return label.getFont();
}

juce::Font WindowLook::getComboBoxFont (juce::ComboBox&)
{
    return juce::Font (juce::FontOptions (13.0f));
}

juce::Font WindowLook::getPopupMenuFont()
{
    return juce::Font (juce::FontOptions (14.0f));
}

void WindowLook::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour, bool isOver, bool isDown)
{
    auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
    auto colour = backgroundColour;

    if (! button.isEnabled())
        colour = colour.withMultipliedAlpha (0.45f);
    else if (isDown)
        colour = colour.brighter (0.08f);
    else if (isOver)
        colour = colour.brighter (0.05f);

    g.setColour (colour);
    g.fillRoundedRectangle (bounds, corner);

    if (button.getToggleState())
    {
        g.setColour (Colours::accent.withAlpha (0.55f));
        g.drawRoundedRectangle (bounds, corner, 1.0f);
    }
}

void WindowLook::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle (bounds, corner);
    g.setColour (box.findColour (juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle (bounds, corner, 1.0f);

    juce::Path arrow;
    const auto cx = (float) width - 12.0f, cy = (float) height * 0.5f;
    arrow.addTriangle (cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withAlpha (box.isEnabled() ? 1.0f : 0.4f));
    g.fillPath (arrow);
}

void WindowLook::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    g.setColour (editor.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height), corner);
}

void WindowLook::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    if (! editor.isEnabled())
        return;

    g.setColour (editor.hasKeyboardFocus (true) ? editor.findColour (juce::TextEditor::focusedOutlineColourId)
                                               : editor.findColour (juce::TextEditor::outlineColourId));
    g.drawRoundedRectangle (juce::Rectangle<float> (0.5f, 0.5f, (float) width - 1.0f, (float) height - 1.0f), corner, 1.0f);
}

void WindowLook::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos, float minSliderPos, float maxSliderPos,
                                   const juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style != juce::Slider::LinearHorizontal)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
        return;
    }

    const bool horizontal = slider.isHorizontal();
    const auto track = horizontal ? juce::Rectangle<float> ((float) x, (float) y + (float) height * 0.5f - 2.0f, (float) width, 4.0f)
                                  : juce::Rectangle<float> ((float) x + (float) width * 0.5f - 2.0f, (float) y, 4.0f, (float) height);
    g.setColour (Colours::lane);
    g.fillRoundedRectangle (track, 2.0f);
    g.setColour (slider.findColour (juce::Slider::trackColourId));

    if (horizontal)
        g.fillRoundedRectangle (track.withWidth (juce::jmax (4.0f, sliderPos - (float) x)), 2.0f);
    else
        g.fillRoundedRectangle (track.withTop (sliderPos), 2.0f);

    g.setColour (slider.findColour (juce::Slider::thumbColourId));
    g.fillRoundedRectangle (juce::Rectangle<float> (10.0f, 14.0f).withCentre (horizontal ? juce::Point<float> (sliderPos, (float) y + (float) height * 0.5f)
                                                                                         : juce::Point<float> ((float) x + (float) width * 0.5f, sliderPos)), 3.0f);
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
    g.fillAll (active ? Colours::raised : Colours::panel);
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
                g.setColour (Colours::raised);
                g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (4.0f, 6.0f), 6.0f);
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
    g.fillAll (window.isActiveWindow() ? Colours::raised : Colours::panel);
    g.setColour (Colours::outline);
    g.drawRect (area, 1);
    g.restoreState();
}

void WindowLook::drawPopupMenuBackgroundWithOptions (juce::Graphics& g, int w, int h, const juce::PopupMenu::Options&)
{
    g.setColour (findColour (juce::PopupMenu::backgroundColourId));
    g.fillRoundedRectangle (juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h), 8.0f);
    g.setColour (Colours::line);
    g.drawRoundedRectangle (juce::Rectangle<float> (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f), 8.0f, 1.0f);
}
