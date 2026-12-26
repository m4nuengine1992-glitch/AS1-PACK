#pragma once

#include "UiSupport.h"

using namespace Ui;

// Component IDs that select a drawing style:
//   "module"  title with an on/off lamp       "band"  EQ band title, a click cycles its type
//   "lamp"    on/off lamp without a title     "more"  opens the second page of a module
// Every other button is plain text that turns gold while it is on.
class EditorLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    EditorLookAndFeel()
    {
        setColour(juce::Slider::textBoxTextColourId, text);
        setColour(juce::ComboBox::textColourId, text);
        setColour(juce::PopupMenu::backgroundColourId, panel);
        setColour(juce::PopupMenu::textColourId, text);
        setColour(juce::PopupMenu::headerTextColourId, faint);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha(0.16f));
        setColour(juce::PopupMenu::highlightedTextColourId, accentBright);
        setColour(juce::Label::textColourId, dim);
        setColour(juce::TextButton::textColourOffId, dim);
        setColour(juce::TextButton::textColourOnId, accentBright);
    }

    static void drawPanel(juce::Graphics& g, juce::Rectangle<float> area)
    {
        juce::Path shape;
        shape.addRoundedRectangle(area, 5.0f);
        g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::black.withAlpha(0.34f), area.getBottom() - 4.0f,
            juce::Colours::transparentBlack, area.getBottom() + 5.0f));
        g.fillRoundedRectangle(area.translated(0.0f, 4.0f).expanded(1.0f, 0.0f), 6.0f);
        g.setGradientFill(juce::ColourGradient::vertical(panelTop, area.getY(), panel, area.getBottom()));
        g.fillPath(shape);
        g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::white.withAlpha(0.10f), area.getY(),
            juce::Colours::white.withAlpha(0.025f), area.getY() + 24.0f));
        g.drawRoundedRectangle(area.reduced(0.4f), 5.0f, 0.8f);
    }

    static void drawWell(juce::Graphics& g, juce::Rectangle<float> area, float corner)
    {
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        g.drawRoundedRectangle(area.translated(0.0f, 0.6f), corner, 0.8f);
        g.setGradientFill(juce::ColourGradient::vertical(inset, area.getY(), juce::Colour(0xff0f1315), area.getBottom()));
        g.fillRoundedRectangle(area, corner);
        g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::black.withAlpha(0.55f), area.getY(),
            juce::Colours::transparentBlack, area.getY() + 6.0f));
        g.fillRoundedRectangle(area.withHeight(juce::jmin(6.0f, area.getHeight())), corner);
    }

    static void drawLamp(juce::Graphics& g, juce::Point<float> centre, bool on)
    {
        if (on)
        {
            g.setGradientFill(juce::ColourGradient(accent.withAlpha(0.42f), centre, accent.withAlpha(0.0f),
                centre.translated(7.0f, 0.0f), true));
            g.fillEllipse(juce::Rectangle<float>(14.0f, 14.0f).withCentre(centre));
        }
        g.setColour(on ? accent : juce::Colour(0xff3b4246));
        g.fillEllipse(juce::Rectangle<float>(6.0f, 6.0f).withCentre(centre));
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position,
        float startAngle, float endAngle, juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat();
        if (slider.getProperties()["textOnly"])
        {
            const bool live = ! (bool) slider.getProperties()["off"];
            const bool hot = slider.isMouseOverOrDragging();
            const bool selected = slider.getProperties()["selected"];
            g.setColour(! live ? faint.withAlpha(0.6f) : (hot || selected ? accentBright : juce::Colour(0xffc3c9cc)));
            g.setFont(font(10.5f));
            drawReading(g, slider.getTextFromValue(slider.getValue()), bounds, juce::Justification::centredRight);
            g.setColour(live ? dim : faint.withAlpha(0.6f));
            g.setFont(font(9.5f));
            g.drawText(slider.getProperties()["caption"].toString(), bounds, juce::Justification::centredLeft, false);
            return;
        }

        // Proportions of the 64-unit dial in the design draft.
        const float unit = juce::jmin(bounds.getWidth(), bounds.getHeight()) / 60.0f;
        const auto centre = bounds.getCentre();
        const float angle = startAngle + position * (endAngle - startAngle);
        const bool hot = slider.isMouseOverOrDragging();
        auto at = [&](float radius, float a) { return centre.getPointOnCircumference(radius * unit, a); };

        g.setColour(juce::Colours::white.withAlpha(0.22f));
        for (int tick = 0; tick <= 10; ++tick)
        {
            const float a = startAngle + (float) tick * 0.1f * (endAngle - startAngle);
            g.drawLine({ at(26.5f, a), at(29.0f, a) }, 0.7f);
        }
        juce::Path arc;
        arc.addCentredArc(centre.x, centre.y, 24.0f * unit, 24.0f * unit, 0.0f, startAngle, endAngle, true);
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.strokePath(arc, juce::PathStrokeType(1.1f));
        if (position > 0.004f)
        {
            arc.clear();
            arc.addCentredArc(centre.x, centre.y, 24.0f * unit, 24.0f * unit, 0.0f, startAngle, angle, true);
            g.setColour(hot ? accentBright : accentDeep);
            g.strokePath(arc, juce::PathStrokeType(1.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        auto disc = [&](float radius) { return juce::Rectangle<float>(radius * 2.0f * unit, radius * 2.0f * unit).withCentre(centre); };
        const auto shadowCentre = centre.translated(0.0f, 3.0f * unit);
        juce::ColourGradient shadow(juce::Colours::black.withAlpha(0.6f), shadowCentre, juce::Colours::transparentBlack,
            shadowCentre.translated(24.5f * unit, 0.0f), true);
        shadow.addColour(0.72, juce::Colours::black.withAlpha(0.5f));
        g.setGradientFill(shadow);
        g.fillEllipse(disc(24.5f).translated(0.0f, 3.0f * unit));

        const auto rim = disc(20.5f);
        juce::ColourGradient rimFill(juce::Colour(0xff5b6468), rim.getX(), rim.getY(), juce::Colour(0xff0c0e0f), rim.getX(), rim.getBottom(), false);
        rimFill.addColour(0.5, juce::Colour(0xff272c2f));
        g.setGradientFill(rimFill);
        g.fillEllipse(rim);

        const auto cap = disc(18.6f);
        const juce::Point<float> light(cap.getX() + cap.getWidth() * 0.42f, cap.getY() + cap.getHeight() * 0.22f);
        juce::ColourGradient capFill(juce::Colour(hot ? 0xff4d5458 : 0xff43494d), light, juce::Colour(0xff16191b),
            light.translated(cap.getWidth() * 0.95f, 0.0f), true);
        capFill.addColour(0.45, juce::Colour(0xff282d30));
        g.setGradientFill(capFill);
        g.fillEllipse(cap);
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        g.drawEllipse(cap, 0.7f);

        juce::Path pointer;
        pointer.startNewSubPath(at(9.0f, angle));
        pointer.lineTo(at(17.5f, angle));
        g.setColour(juce::Colour(0xffeceeef));
        g.strokePath(pointer, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
        float sliderPos, float, float, juce::Slider::SliderStyle, juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat();
        const auto track = bounds.withSizeKeepingCentre(bounds.getWidth(), 2.0f);
        const float zero = slider.getPositionOfValue(0.0);
        const bool hot = slider.isMouseOverOrDragging();
        g.setColour(juce::Colour(0xff07090a));
        g.fillRoundedRectangle(track, 1.0f);
        g.setColour(juce::Colours::white.withAlpha(0.22f));
        g.fillRect(juce::Rectangle<float>(0.7f, 7.0f).withCentre({ zero, track.getCentreY() }));
        g.setColour(hot ? accentBright : accentDeep);
        g.fillRect(juce::Rectangle<float>::leftTopRightBottom(juce::jmin(zero, sliderPos), track.getY(), juce::jmax(zero, sliderPos), track.getBottom()));

        const auto cap = juce::Rectangle<float>(8.0f, 14.0f).withCentre({ sliderPos, track.getCentreY() });
        g.setColour(juce::Colours::black.withAlpha(0.5f));
        g.fillRoundedRectangle(cap.translated(0.0f, 1.5f), 2.0f);
        juce::ColourGradient capFill(juce::Colour(0xff5b6468), cap.getX(), cap.getY(), juce::Colour(0xff16191b), cap.getX(), cap.getBottom(), false);
        capFill.addColour(0.4, juce::Colour(0xff343a3e));
        g.setGradientFill(capFill);
        g.fillRoundedRectangle(cap, 2.0f);
        g.setColour(juce::Colour(0xffeceeef));
        g.fillRect(cap.withSizeKeepingCentre(0.9f, 8.0f));
    }

    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override {}

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool highlighted, bool) override
    {
        const auto id = button.getComponentID();
        const bool on = button.getToggleState();
        auto bounds = button.getLocalBounds().toFloat();
        const auto hoverText = juce::Colours::white;
        if (id == "module" || id == "lamp")
        {
            drawLamp(g, { bounds.getX() + 7.0f, bounds.getCentreY() }, on);
            if (id == "module")
            {
                g.setColour(highlighted ? hoverText : (on ? juce::Colour(0xffeceeef) : faint));
                g.setFont(font(11.0f, Weight::medium));
                g.drawText(button.getButtonText(), bounds.withTrimmedLeft(17.0f), juce::Justification::centredLeft, false);
            }
            return;
        }
        if (id == "more")
        {
            g.setColour(on ? accent : (highlighted ? hoverText : dim));
            for (int dot = -1; dot <= 1; ++dot)
                g.fillEllipse(juce::Rectangle<float>(2.2f, 2.2f).withCentre(bounds.getCentre().translated((float) dot * 4.5f, 0.0f)));
            return;
        }
        const bool band = id == "band";
        const bool selected = button.getProperties()["selected"];
        g.setColour(! button.isEnabled() ? faint.withAlpha(0.45f)
            : (highlighted ? hoverText : (on || selected ? accent : (band ? faint : dim))));
        g.setFont(font(band ? 10.5f : 11.0f));
        g.drawText(button.getButtonText(), bounds, band ? juce::Justification::centredLeft : juce::Justification::centred, false);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) override
    {
        drawWell(g, juce::Rectangle<int>(width, height).toFloat().reduced(0.8f), 4.0f);
        juce::Path arrow;
        const juce::Point<float> tip((float) width - 13.0f, (float) height * 0.5f + 1.8f);
        arrow.startNewSubPath(tip.translated(-3.2f, -3.2f));
        arrow.lineTo(tip);
        arrow.lineTo(tip.translated(3.2f, -3.2f));
        g.setColour(box.isMouseOver(true) ? accentBright : faint);
        g.strokePath(arrow, juce::PathStrokeType(1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds(6, 1, box.getWidth() - 26, box.getHeight() - 2);
        label.setFont(getComboBoxFont(box));
    }

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override
    {
        g.fillAll(panel);
        g.setColour(juce::Colours::white.withAlpha(0.10f));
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

    juce::Font getComboBoxFont(juce::ComboBox& box) override { return font(box.getHeight() > 24 ? 11.0f : 10.0f); }
    juce::Font getTextButtonFont(juce::TextButton&, int) override { return font(11.0f); }
    juce::Font getLabelFont(juce::Label&) override { return font(10.0f); }
    juce::Font getPopupMenuFont() override { return font(12.0f); }
};
