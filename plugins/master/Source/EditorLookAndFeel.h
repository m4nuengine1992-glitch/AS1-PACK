#pragma once

#include "UiSupport.h"

using namespace Ui;

class EditorLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    EditorLookAndFeel()
    {
        setColour(juce::Slider::textBoxTextColourId, text);
        setColour(juce::Slider::rotarySliderFillColourId, accent);
        setColour(juce::ComboBox::backgroundColourId, inset);
        setColour(juce::ComboBox::textColourId, text);
        setColour(juce::ComboBox::outlineColourId, stroke);
        setColour(juce::ComboBox::arrowColourId, accent);
        setColour(juce::PopupMenu::backgroundColourId, panel);
        setColour(juce::PopupMenu::textColourId, text);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha(0.22f));
        setColour(juce::Label::textColourId, dim);
        setColour(juce::TextButton::textColourOffId, dim);
        setColour(juce::TextButton::textColourOnId, text);
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position,
        float startAngle, float endAngle, juce::Slider& slider) override
    {
        juce::ignoreUnused(slider);
        auto bounds = juce::Rectangle<float>((float) x, (float) y, (float) width, (float) height);
        const float side = juce::jmin(bounds.getWidth(), bounds.getHeight());
        auto dial = bounds.withSizeKeepingCentre(side, side);
        const auto centre = dial.getCentre();
        const float radius = side * 0.5f - 1.5f;
        const float angle = startAngle + position * (endAngle - startAngle);

        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillEllipse(centre.x - radius + 0.6f, centre.y - radius + 1.6f, radius * 2.0f, radius * 2.0f);

        juce::ColourGradient rim(steel.brighter(0.18f), centre.x - radius * 0.45f, centre.y - radius * 0.8f,
            gunmetal.darker(0.35f), centre.x + radius * 0.4f, centre.y + radius * 0.85f, false);
        g.setGradientFill(rim);
        g.fillEllipse(centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);

        const int brushes = juce::jmax(8, juce::roundToInt(radius * 0.7f));
        for (int ring = 0; ring < brushes; ++ring)
        {
            const float r = radius * (0.78f + 0.20f * (float) ring / (float) brushes);
            g.setColour((ring % 2 == 0 ? silver : juce::Colours::black).withAlpha(0.07f));
            g.drawEllipse(centre.x - r, centre.y - r, r * 2.0f, r * 2.0f, 0.6f);
        }

        const float face = radius - juce::jmax(3.2f, radius * 0.18f);
        juce::ColourGradient metal(juce::Colour(0xff2a2f33), centre.x - face * 0.35f, centre.y - face * 0.7f,
            juce::Colour(0xff101214), centre.x + face * 0.25f, centre.y + face * 0.85f, true);
        metal.addColour(0.45, juce::Colour(0xff1c2124));
        g.setGradientFill(metal);
        g.fillEllipse(centre.x - face, centre.y - face, face * 2.0f, face * 2.0f);

        g.setColour(silver.withAlpha(0.18f));
        g.drawEllipse(centre.x - face + 0.8f, centre.y - face + 0.6f, face * 2.0f - 1.6f, face * 1.05f, 0.8f);
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.drawEllipse(centre.x - face, centre.y - face, face * 2.0f, face * 2.0f, 1.0f);

        const int ticks = side < 34.0f ? 9 : 11;
        for (int tick = 0; tick < ticks; ++tick)
        {
            const float t = (float) tick / (float) (ticks - 1);
            const float tickAngle = startAngle + t * (endAngle - startAngle);
            const float outer = radius - 0.4f;
            const float inner = outer - (tick == 0 || tick == ticks - 1 || tick == ticks / 2 ? 3.2f : 2.2f);
            const float sx = std::sin(tickAngle);
            const float cy = std::cos(tickAngle);
            g.setColour(silver.withAlpha(tick == ticks / 2 ? 0.7f : 0.38f));
            g.drawLine(centre.x + sx * inner, centre.y - cy * inner, centre.x + sx * outer, centre.y - cy * outer, 1.0f);
        }

        juce::Path pointer;
        pointer.addRoundedRectangle(-0.7f, -face + 2.4f, 1.4f, face * 0.46f, 0.5f);
        g.setColour(accentDeep);
        g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(centre.x + 0.3f, centre.y + 0.4f));
        g.setColour(accent);
        g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(centre.x, centre.y));
        g.setColour(accentBright);
        g.fillEllipse(centre.x - 1.4f, centre.y - 1.4f, 2.8f, 2.8f);
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
        float sliderPos, float, float, juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        auto bounds = juce::Rectangle<float>((float) x, (float) y, (float) width, (float) height);
        const bool vertical = style == juce::Slider::LinearVertical;
        if (!vertical)
            return;
        constexpr float capHalf = 6.0f;
        const float topLimit = bounds.getY() + capHalf;
        const float bottomLimit = bounds.getBottom() - capHalf;
        const float thumb = juce::jlimit(topLimit, bottomLimit, sliderPos);
        const float zero = juce::jlimit(topLimit, bottomLimit, slider.getPositionOfValue(0.0));
        auto track = bounds.withSizeKeepingCentre(5.0f, bounds.getHeight() - capHalf * 2.0f);
        g.setColour(inset);
        g.fillRoundedRectangle(track.expanded(3.0f, 0.0f), 2.0f);
        g.setColour(gunmetal);
        g.drawRoundedRectangle(track.expanded(3.0f, 0.0f), 2.0f, 1.0f);
        g.setColour(accent.withAlpha(0.55f));
        g.fillRoundedRectangle(track.getX(), zero - 0.5f, track.getWidth(), 1.0f, 0.5f);
        auto cap = juce::Rectangle<float>(18.0f, 12.0f).withCentre({ track.getCentreX(), thumb });
        g.setColour(juce::Colours::black.withAlpha(0.5f));
        g.fillRoundedRectangle(cap.translated(0.0f, 1.1f), 2.0f);
        juce::ColourGradient capFill(steel.brighter(0.25f), cap.getX(), cap.getY(),
            gunmetal.darker(0.2f), cap.getX(), cap.getBottom(), false);
        capFill.addColour(0.45, steel);
        g.setGradientFill(capFill);
        g.fillRoundedRectangle(cap, 2.0f);
        g.setColour(silver.withAlpha(0.35f));
        g.drawLine(cap.getX() + 2.0f, cap.getY() + 1.2f, cap.getRight() - 2.0f, cap.getY() + 1.2f, 1.0f);
        g.setColour(accent);
        g.fillRect(cap.getX() + 3.0f, cap.getCentreY() - 0.5f, cap.getWidth() - 6.0f, 1.0f);
        g.setColour(silver.withAlpha(0.35f));
        g.drawRoundedRectangle(cap, 2.0f, 1.0f);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
        bool highlighted, bool down) override
    {
        auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        const bool on = button.getToggleState();
        const bool clip = button.getComponentID() == "clipToggle";
        const auto onColour = clip ? meterAmber : accent;
        juce::ColourGradient buttonFace(on ? steel : panel, bounds.getX(), bounds.getY(),
            on ? juce::Colour(0xff14181b) : inset, bounds.getX(), bounds.getBottom(), false);
        g.setGradientFill(buttonFace);
        g.fillRoundedRectangle(bounds, 3.0f);
        g.setColour(on ? onColour : (highlighted || down ? silver.withAlpha(0.7f) : stroke));
        g.drawRoundedRectangle(bounds, 3.0f, 1.0f);
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool) override
    {
        g.setFont(font(11.0f, true));
        const bool clip = button.getComponentID() == "clipToggle";
        g.setColour(button.getToggleState() ? (clip ? meterAmber : accentBright) : dim);
        g.drawText(button.getButtonText(), button.getLocalBounds(), juce::Justification::centred, false);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto bounds = juce::Rectangle<float>(0.0f, 0.0f, (float) width, (float) height).reduced(0.5f);
        g.setColour(inset);
        g.fillRoundedRectangle(bounds, 4.0f);
        g.setColour(box.isMouseOver() ? accent : stroke);
        g.drawRoundedRectangle(bounds, 4.0f, 1.0f);
        juce::Path arrow;
        const float ax = (float) width - 14.0f;
        const float ay = (float) height * 0.5f;
        arrow.addTriangle(ax - 4.0f, ay - 2.0f, ax + 4.0f, ay - 2.0f, ax, ay + 3.0f);
        g.setColour(accent);
        g.fillPath(arrow);
    }

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override
    {
        g.setColour(panel);
        g.fillRect(0, 0, width, height);
        g.setColour(stroke);
        g.drawRect(0, 0, width, height);
    }

    juce::PopupMenu::Options getOptionsForComboBoxPopupMenu(juce::ComboBox& box, juce::Label& label) override
    {
        // No withItemThatMustBeVisible: it slides the whole list so the ticked item covers the box.
        // No withParentComponent: embedded in a scaled host window the menu can land off-screen.
        return juce::PopupMenu::Options().withTargetComponent(&box)
            .withInitiallySelectedItem(box.getSelectedId())
            .withMinimumWidth(box.getWidth())
            .withMaximumNumColumns(1)
            .withStandardItemHeight(label.getHeight())
            .withPreferredPopupDirection(juce::PopupMenu::Options::PopupDirection::downwards);
    }

    juce::Font getComboBoxFont(juce::ComboBox&) override { return font(12.0f); }
    juce::Font getTextButtonFont(juce::TextButton&, int) override { return font(11.0f, true); }
    juce::Font getLabelFont(juce::Label&) override { return font(11.0f); }
    juce::Font getPopupMenuFont() override { return font(13.0f); }
};
