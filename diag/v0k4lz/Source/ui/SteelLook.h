#pragma once

#include <JuceHeader.h>
#include "BinaryData.h"
#include <cmath>

// Colours, type and drawing of the steel faceplate.
namespace Steel
{
inline const juce::Colour ink { 0xffd5d9db };
inline const juce::Colour amber { 0xfff47a45 };
inline const juce::Colour amberBright { 0xffff9e72 };
inline const juce::Colour white { 0xffd5d9db }; // Text in displays. amber is for controls and scales.
inline const juce::Colour glass { 0xff0f1213 };
inline const juce::Colour grid { 0xff23282a };
inline const juce::Colour glassText { 0xff8b9296 };
inline const juce::Colour glassDim { 0xff70777b };
inline const juce::Colour bone { 0xffd9e0e3 };
inline const juce::Colour ember { 0xffe0673f };
inline const juce::Colour muted { 0xff5b6469 };

struct Faces
{
    juce::Typeface::Ptr medium { juce::Typeface::createSystemTypefaceFor(BinaryData::SairaSemiCondensedMedium_ttf, BinaryData::SairaSemiCondensedMedium_ttfSize) };
    juce::Typeface::Ptr semiBold { juce::Typeface::createSystemTypefaceFor(BinaryData::SairaSemiCondensedSemiBold_ttf, BinaryData::SairaSemiCondensedSemiBold_ttfSize) };
    juce::Typeface::Ptr bold { juce::Typeface::createSystemTypefaceFor(BinaryData::SairaSemiCondensedBold_ttf, BinaryData::SairaSemiCondensedBold_ttfSize) };
};

inline juce::Font font(float size, int weight = 500)
{
    const juce::SharedResourcePointer<Faces> faces;
    return juce::Font(juce::FontOptions(weight >= 700 ? faces->bold : weight >= 600 ? faces->semiBold : faces->medium)
        .withPointHeight(size));
}

// Dark text cut into the plate: a light edge sits below the letters.
inline void drawEngraved(juce::Graphics& g, const juce::String& label, juce::Rectangle<float> area,
    juce::Justification justification, juce::Colour colour = ink)
{
    if (colour.getPerceivedBrightness() >= 0.5f)
    {
        g.setColour(juce::Colours::black.withAlpha(0.60f));
        g.drawText(label, area.translated(0.0f, 1.0f), justification, false);
    }
    g.setColour(colour);
    g.drawText(label, area, justification, false);
}

// Recess for a value or a name.
inline void drawSlot(juce::Graphics& g, juce::Rectangle<float> area, float radius)
{
    g.setColour(juce::Colours::white.withAlpha(0.12f));
    g.fillRoundedRectangle(area.translated(0.0f, 1.0f), radius);
    g.setColour(glass);
    g.fillRoundedRectangle(area, radius);
    juce::ColourGradient shade(juce::Colours::black.withAlpha(0.75f), 0.0f, area.getY(),
        juce::Colours::transparentBlack, 0.0f, area.getY() + juce::jmin(8.0f, area.getHeight() * 0.4f), false);
    g.setGradientFill(shade);
    g.fillRoundedRectangle(area, radius);
}

// Frame and glass of a screen. area is the visible glass.
inline void drawScreenBase(juce::Graphics& g, juce::Rectangle<float> area)
{
    g.setColour(juce::Colours::white.withAlpha(0.14f));
    g.fillRoundedRectangle(area.expanded(5.0f).translated(0.0f, 1.2f), 12.0f);
    g.setColour(juce::Colour(0xff2c3033));
    g.fillRoundedRectangle(area.expanded(5.0f), 12.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff202326), 0.0f, area.getY() - 4.0f,
        juce::Colour(0xff474d52), 0.0f, area.getBottom() + 4.0f, false));
    g.fillRoundedRectangle(area.expanded(4.0f), 11.0f);
    g.setColour(glass);
    g.fillRoundedRectangle(area, 8.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.85f), 0.0f, area.getY(),
        juce::Colours::transparentBlack, 0.0f, area.getY() + 14.0f, false));
    g.fillRoundedRectangle(area, 8.0f);
}

// Horizontal brushing, one image for the whole plate.
inline juce::Image makeBrushing(int width, int height)
{
    juce::Image image(juce::Image::ARGB, width, height, true);
    juce::Image::BitmapData data(image, juce::Image::BitmapData::writeOnly);
    juce::Random random(9);
    std::vector<float> nodes;
    std::vector<float> line((size_t) width);
    for (int y = 0; y < height; ++y)
    {
        std::fill(line.begin(), line.end(), 0.0f);
        float weight = 0.55f;
        for (int step : { 300, 140, 60 })
        {
            nodes.resize((size_t) (width / step + 3));
            for (auto& node : nodes)
                node = random.nextFloat() * 2.0f - 1.0f;
            const float offset = random.nextFloat();
            for (int x = 0; x < width; ++x)
            {
                const float position = (float) x / (float) step + offset;
                const int left = (int) position;
                const float t = position - (float) left;
                const float smooth = t * t * (3.0f - 2.0f * t);
                line[(size_t) x] += weight * (nodes[(size_t) left] + (nodes[(size_t) left + 1] - nodes[(size_t) left]) * smooth);
            }
            weight *= 0.55f;
        }
        for (int x = 0; x < width; ++x)
        {
            const float value = juce::jlimit(-1.0f, 1.0f, line[(size_t) x]);
            const auto alpha = (juce::uint8) juce::roundToInt(std::abs(value) * (value > 0.0f ? 22.0f : 34.0f));
            data.setPixelColour(x, y, (value > 0.0f ? juce::Colours::white : juce::Colours::black).withAlpha(alpha));
        }
    }
    return image;
}

inline void drawPlate(juce::Graphics& g, juce::Rectangle<float> area, const juce::Image& brushing)
{
    juce::ColourGradient body(juce::Colour(0xff4a5056), area.getX(), area.getY(),
        juce::Colour(0xff26292d), area.getX() + area.getWidth() * 0.03f, area.getBottom(), false);
    body.addColour(0.45, juce::Colour(0xff363b40));
    g.setGradientFill(body);
    g.fillRect(area);
    g.drawImage(brushing, area);
}

inline juce::Point<float> onCircle(juce::Point<float> centre, float degrees, float radius)
{
    const float a = juce::degreesToRadians(degrees);
    return { centre.x + radius * std::sin(a), centre.y - radius * std::cos(a) };
}

// Knurled black knob with printed ticks. size is the outer width including the ticks.
inline void drawKnob(juce::Graphics& g, juce::Point<float> centre, float size, float proportion, bool active, bool hover, bool onDark)
{
    const float r = size * 0.5f;
    const float body = r * 0.72f;
    const float sweep = 135.0f;
    g.setColour(juce::Colour(0xfff47a45));
    for (int i = 0; i <= 10; ++i)
    {
        const bool major = i % 5 == 0;
        const float angle = -sweep + 27.0f * (float) i;
        g.drawLine({ onCircle(centre, angle, r - 1.0f), onCircle(centre, angle, r - (major ? 8.0f : 5.0f)) }, major ? 2.0f : 1.2f);
    }
    for (int i = 6; i > 0; --i)
    {
        const float spread = size * 0.014f * (float) i;
        g.setColour(juce::Colours::black.withAlpha(0.105f));
        g.fillEllipse(juce::Rectangle<float>(body * 2.0f, body * 2.0f).withCentre(centre.translated(size * 0.015f, size * 0.075f)).expanded(spread));
    }
    g.setColour(juce::Colour(0xff1b1e20));
    g.fillEllipse(juce::Rectangle<float>(body * 2.0f, body * 2.0f).withCentre(centre));
    for (int i = 0; i < 48; ++i)
    {
        const float angle = (float) i * 7.5f;
        const float light = juce::jmax(0.0f, std::cos(juce::degreesToRadians(angle + 40.0f)));
        g.setColour(juce::Colour::fromFloatRGBA((40.0f + light * 110.0f) / 255.0f, (44.0f + light * 112.0f) / 255.0f,
            (48.0f + light * 112.0f) / 255.0f, 1.0f));
        g.drawLine({ onCircle(centre, angle, body), onCircle(centre, angle, body * 0.86f) }, size * 0.016f);
    }
    auto disc = [&](float radius, juce::uint32 top, juce::uint32 middle, juce::uint32 bottom)
    {
        const auto area = juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre);
        juce::ColourGradient fill(juce::Colour(top), area.getX() + radius * 0.4f, area.getY(),
            juce::Colour(bottom), area.getRight() - radius * 0.4f, area.getBottom(), false);
        fill.addColour(0.5, juce::Colour(middle));
        g.setGradientFill(fill);
        g.fillEllipse(area);
    };
    disc(body * 0.86f, 0xff5a6066, 0xff2a2e31, 0xff17191b);
    if (hover)
        disc(body * 0.70f, 0xff25292c, 0xff393e42, 0xff4f555a);
    else
        disc(body * 0.70f, 0xff1c1f21, 0xff2f3336, 0xff43484c);
    const float angle = -sweep + 2.0f * sweep * juce::jlimit(0.0f, 1.0f, proportion);
    juce::Path pointer;
    pointer.startNewSubPath(onCircle(centre, angle, body * 0.30f));
    pointer.lineTo(onCircle(centre, angle, body * 0.80f));
    g.setColour(active ? juce::Colour(0xfff47a45) : juce::Colour(0xff9a7a6c));
    g.strokePath(pointer, { juce::jmax(2.6f, size * 0.04f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
}

inline void drawLamp(juce::Graphics& g, juce::Point<float> centre, bool on)
{
    const auto dot = juce::Rectangle<float>(11.0f, 11.0f).withCentre(centre);
    if (on)
    {
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff47a45).withAlpha(0.75f), centre.x, centre.y,
            juce::Colour(0x00f47a45), centre.x + 13.0f, centre.y, true));
        g.fillEllipse(dot.expanded(8.0f));
    }
    g.setColour(juce::Colour(0xff2b2f32));
    g.fillEllipse(dot.expanded(2.0f));
    if (on)
    {
        juce::ColourGradient fill(juce::Colour(0xffffc9b0), centre.x - 1.5f, centre.y - 2.0f,
            juce::Colour(0xffa33c0c), centre.x + 5.0f, centre.y + 5.0f, true);
        fill.addColour(0.45, juce::Colour(0xfff47a45));
        g.setGradientFill(fill);
    }
    else
        g.setColour(juce::Colour(0xff452f2a));
    g.fillEllipse(dot);
}

inline void drawKey(juce::Graphics& g, juce::Rectangle<float> area, bool on, bool hover, bool down)
{
    g.setColour(juce::Colours::black.withAlpha(0.13f));
    for (int i = 3; i > 0; --i)
        g.fillRoundedRectangle(area.translated(0.0f, 1.0f).expanded(0.6f * (float) i, 0.5f * (float) i), 5.0f);
    auto top = juce::Colour(on ? 0xffff9e72 : 0xff3b4045);
    auto bottom = juce::Colour(on ? 0xffd9652f : 0xff25292c);
    if (hover)
    {
        top = top.brighter(on ? 0.10f : 0.12f);
        bottom = bottom.brighter(on ? 0.10f : 0.12f);
    }
    if (down)
        std::swap(top, bottom);
    g.setGradientFill(juce::ColourGradient(top, 0.0f, area.getY(), bottom, 0.0f, area.getBottom(), false));
    g.fillRoundedRectangle(area, 4.0f);
    g.setColour(juce::Colours::white.withAlpha(on ? 0.35f : 0.14f));
    g.drawLine(area.getX() + 3.0f, area.getY() + 0.7f, area.getRight() - 3.0f, area.getY() + 0.7f, 1.0f);
}

class Look final : public juce::LookAndFeel_V4
{
public:
    Look()
    {
        setColour(juce::PopupMenu::backgroundColourId, glass);
        setColour(juce::PopupMenu::textColourId, bone);
        setColour(juce::PopupMenu::headerTextColourId, glassDim);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, amber);
        setColour(juce::PopupMenu::highlightedTextColourId, juce::Colour(0xff231704));
        setColour(juce::AlertWindow::backgroundColourId, juce::Colour(0xff25292c));
        setColour(juce::AlertWindow::textColourId, bone);
        setColour(juce::AlertWindow::outlineColourId, juce::Colour(0xff54595e));
        setColour(juce::TextEditor::backgroundColourId, glass);
        setColour(juce::TextEditor::textColourId, amber);
        setColour(juce::TextEditor::highlightColourId, amber.withAlpha(0.35f));
        setColour(juce::TextEditor::highlightedTextColourId, amberBright);
        setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff54595e));
        setColour(juce::TextEditor::focusedOutlineColourId, amber);
        setColour(juce::CaretComponent::caretColourId, amberBright);
        setColour(juce::TooltipWindow::backgroundColourId, glass);
        setColour(juce::TooltipWindow::textColourId, bone);
        setColour(juce::TooltipWindow::outlineColourId, juce::Colour(0xff54595e));
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&, bool hover, bool down) override
    {
        if (button.getProperties().contains("plain"))
            return;
        drawKey(g, button.getLocalBounds().toFloat().reduced(3.0f), button.getToggleState(), hover && button.isEnabled(), down);
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool hover, bool) override
    {
        const bool plain = button.getProperties().contains("plain");
        const bool on = button.getToggleState();
        auto colour = plain ? (hover ? amberBright : ink) : on ? juce::Colour(0xff231704) : ink;
        g.setColour(colour.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.38f));
        g.setFont(font((float) button.getProperties().getWithDefault("size", 14.0f), 600));
        g.drawText(button.getButtonText(), button.getLocalBounds(), juce::Justification::centred, false);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool down, int, int, int, int, juce::ComboBox& box) override
    {
        const auto area = juce::Rectangle<float>(0.0f, 0.0f, (float) width, (float) height).reduced(3.0f);
        if (box.getProperties().contains("slot"))
        {
            drawSlot(g, area, 5.0f);
            if (box.getProperties()["edited"])
            {
                g.setFont(font(13.0f));
                g.setColour(white);
                g.drawText("edited", area.withTrimmedRight(44.0f), juce::Justification::centredRight, false);
            }
            return;
        }
        drawKey(g, area, false, box.isMouseOver(true), down);
        juce::Path arrow;
        arrow.addTriangle(area.getRight() - 15.0f, area.getCentreY() - 2.0f, area.getRight() - 7.0f, area.getCentreY() - 2.0f,
            area.getRight() - 11.0f, area.getCentreY() + 3.0f);
        g.setColour(glassText);
        g.fillPath(arrow);
    }

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override
    {
        const bool slot = box.getProperties().contains("slot");
        label.setBounds(slot ? box.getLocalBounds().reduced(44, 3) : box.getLocalBounds().reduced(3).withTrimmedRight(14));
        label.setFont(getComboBoxFont(box));
        label.setColour(juce::Label::textColourId, slot ? white : ink);
        label.setJustificationType(juce::Justification::centred);
        label.setMinimumHorizontalScale(0.8f);
    }

    void drawComboBoxTextWhenNothingSelected(juce::Graphics& g, juce::ComboBox& box, juce::Label&) override
    {
        g.setFont(getComboBoxFont(box));
        g.setColour(white);
        g.drawText(box.getTextWhenNothingSelected(), box.getLocalBounds(), juce::Justification::centred, false);
    }

    juce::Font getComboBoxFont(juce::ComboBox& box) override
    {
        return font(box.getProperties().contains("slot") ? 18.0f : 13.0f, 600);
    }

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override
    {
        g.fillAll(glass);
        g.setColour(juce::Colour(0xff54595e));
        g.drawRect(0, 0, width, height, 1);
    }

    void drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height) override
    {
        g.fillAll(glass);
        g.setColour(juce::Colour(0xff54595e));
        g.drawRect(0, 0, width, height, 1);
        tooltipLayout(text, (float) width - 20.0f).draw(g, { 10.0f, 6.0f, (float) width - 20.0f, (float) height - 12.0f });
    }

    juce::Rectangle<int> getTooltipBounds(const juce::String& text, juce::Point<int> position, juce::Rectangle<int> parent) override
    {
        const auto layout = tooltipLayout(text, 320.0f);
        const int width = juce::roundToInt(layout.getWidth()) + 24;
        const int height = juce::roundToInt(layout.getHeight()) + 14;
        return juce::Rectangle<int>(position.x > parent.getCentreX() ? position.x - (width + 12) : position.x + 24,
            position.y > parent.getCentreY() ? position.y - (height + 6) : position.y + 14, width, height).constrainedWithin(parent);
    }

    juce::Font getTextButtonFont(juce::TextButton&, int) override { return font(14.0f, 600); }
    juce::Font getPopupMenuFont() override { return font(15.0f); }
    juce::Font getAlertWindowTitleFont() override { return font(18.0f, 700); }
    juce::Font getAlertWindowMessageFont() override { return font(14.0f); }
    juce::Font getAlertWindowFont() override { return font(14.0f); }

private:
    static juce::TextLayout tooltipLayout(const juce::String& text, float width)
    {
        juce::AttributedString line;
        line.setJustification(juce::Justification::centredLeft);
        line.append(text, font(13.5f), bone);
        juce::TextLayout layout;
        layout.createLayout(line, width);
        return layout;
    }

    juce::SharedResourcePointer<Faces> faces;
};
}
