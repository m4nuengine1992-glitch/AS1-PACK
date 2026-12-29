#include "DesignSystem.h"

#include <cmath>

namespace
{
juce::Colour meterColourForDb (float dB) noexcept
{
    if (dB >= -1.0f) return DesignTokens::signalRed;
    if (dB >= -9.0f) return DesignTokens::signalWarn;
    return DesignTokens::signalGreen;
}
}

void StudioControls::drawVerticalFader (juce::Graphics& g, juce::Slider& slider, juce::Rectangle<int> area)
{
    if (area.getWidth() < 12 || area.getHeight() < 32)
        return;

    const int cx = area.getCentreX();
    const int slotTop = area.getY() + 10;
    const int slotBottom = area.getBottom() - 10;
    const int slotH = juce::jmax (1, slotBottom - slotTop);

    // Recessed matte track slot
    const juce::Rectangle<float> slot ((float) cx - 2.0f, (float) slotTop, 4.0f, (float) slotH);
    g.setColour (DesignTokens::background);
    g.fillRoundedRectangle (slot, 1.5f);
    g.setColour (DesignTokens::border);
    g.drawRoundedRectangle (slot, 1.5f, 0.75f);

    // Precision dB scale markings
    for (const int dB : { 6, 3, 0, -3, -6, -12, -18, -24, -36, -60 })
    {
        const int y = juce::jlimit (slotTop, slotBottom, (int) slider.getPositionOfValue (dB));
        const bool major = (dB == 0 || dB == -6 || dB == -12 || dB == -24 || dB == 6);
        const int tickW = major ? 7 : 4;
        g.setColour (dB == 0 ? DesignTokens::amber : major ? DesignTokens::borderStrong : DesignTokens::border);
        g.fillRect (cx - 6 - tickW, y, tickW, 1);
        g.fillRect (cx + 6, y, tickW, 1);
    }

    // Brushed-metal fader cap with subtle vertical sheen & center index groove
    const int capW = juce::jlimit (18, 28, area.getWidth() - 6);
    const int capH = 26;
    const int y = juce::jlimit (slotTop, slotBottom, (int) slider.getPositionOfValue (slider.getValue()));
    const auto cap = juce::Rectangle<float> ((float) capW, (float) capH).withCentre ({ (float) cx, (float) y });

    // Subtle drop shadow
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillRoundedRectangle (cap.translated (0.0f, 1.5f), DesignTokens::capRadius);

    const bool active = slider.isEnabled();
    const bool hot = slider.isMouseOverOrDragging();
    const auto topCol = active ? (hot ? juce::Colour (0xff5c6573) : juce::Colour (0xff4e5663)) : DesignTokens::control;
    const auto midCol = active ? (hot ? juce::Colour (0xff3c434d) : juce::Colour (0xff343a44)) : DesignTokens::panel;
    const auto botCol = active ? juce::Colour (0xff23272e) : DesignTokens::background;

    juce::ColourGradient grad (topCol, cap.getX(), cap.getY(), botCol, cap.getX(), cap.getBottom(), false);
    grad.addColour (0.45, midCol);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (cap, DesignTokens::capRadius);

    // Outer metallic rim
    g.setColour (active ? DesignTokens::borderStrong : DesignTokens::border);
    g.drawRoundedRectangle (cap, DesignTokens::capRadius, 0.9f);

    // Crisp horizontal grip grooves
    g.setColour (DesignTokens::background.withAlpha (0.65f));
    g.fillRect (cap.withSizeKeepingCentre (cap.getWidth() - 4.0f, 1.0f).translated (0.0f, -4.0f));
    g.fillRect (cap.withSizeKeepingCentre (cap.getWidth() - 4.0f, 1.0f).translated (0.0f, 4.0f));

    // Centre indicator line (amber when active/dragging)
    g.setColour (active ? (hot ? DesignTokens::amber : DesignTokens::textPrimary) : DesignTokens::textMuted);
    g.fillRect (cap.withSizeKeepingCentre (cap.getWidth() - 2.0f, 1.6f));
}

void StudioControls::drawRotaryKnob (juce::Graphics& g, juce::Rectangle<float> bounds, float value01,
                                     bool isHighlighted, bool isDown, bool isEnabled, bool isBipolar)
{
    const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
    if (size < 10.0f)
        return;

    const auto centre = bounds.getCentre();
    const float radius = size * 0.5f - 2.0f;
    const float startAngle = juce::MathConstants<float>::pi * 1.25f;
    const float endAngle = juce::MathConstants<float>::pi * 2.75f;
    const float angle = startAngle + juce::jlimit (0.0f, 1.0f, value01) * (endAngle - startAngle);

    // Background arc track
    juce::Path bgArc;
    bgArc.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, startAngle, endAngle, true);
    g.setColour (DesignTokens::background);
    g.strokePath (bgArc, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Active indicator arc
    if (isEnabled)
    {
        const float arcStart = isBipolar ? (startAngle + endAngle) * 0.5f : startAngle;
        if (std::abs (angle - arcStart) > 0.01f)
        {
            juce::Path valArc;
            valArc.addCentredArc (centre.x, centre.y, radius, radius, 0.0f,
                                  juce::jmin (arcStart, angle), juce::jmax (arcStart, angle), true);
            g.setColour (isDown || isHighlighted ? DesignTokens::amber.brighter (0.15f) : DesignTokens::amber);
            g.strokePath (valArc, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    // Matte metallic dial body
    const float knobR = radius - 3.0f;
    const auto knobBounds = juce::Rectangle<float> (knobR * 2.0f, knobR * 2.0f).withCentre (centre);
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.fillEllipse (knobBounds.translated (0.0f, 1.0f));

    juce::ColourGradient bodyGrad (isHighlighted || isDown ? DesignTokens::controlHover.brighter (0.12f) : DesignTokens::control.brighter (0.08f),
                                   centre.x, knobBounds.getY(),
                                   DesignTokens::background.brighter (0.05f),
                                   centre.x, knobBounds.getBottom(), false);
    g.setGradientFill (bodyGrad);
    g.fillEllipse (knobBounds);
    g.setColour (isEnabled ? DesignTokens::borderStrong : DesignTokens::border);
    g.drawEllipse (knobBounds, 0.9f);

    // Crisp indicator needle
    const float innerR = knobR * 0.25f;
    const float outerR = knobR - 1.5f;
    const float sinA = std::sin (angle), cosA = -std::cos (angle);
    g.setColour (isEnabled ? DesignTokens::textPrimary : DesignTokens::textMuted);
    g.drawLine (centre.x + sinA * innerR, centre.y + cosA * innerR,
                centre.x + sinA * outerR, centre.y + cosA * outerR, 1.6f);
}

void StudioControls::drawStereoMeter (juce::Graphics& g, juce::Rectangle<int> bounds,
                                      float leftGain, float rightGain, bool vertical)
{
    if (bounds.isEmpty())
        return;

    const float gains[2] { leftGain, rightGain };
    const int channelGap = 1;

    if (vertical)
    {
        const int barW = juce::jmax (2, (bounds.getWidth() - channelGap) / 2);
        auto rem = bounds;

        for (const float gain : gains)
        {
            const auto bar = rem.removeFromLeft (barW);
            rem.removeFromLeft (channelGap);

            g.setColour (DesignTokens::background);
            g.fillRect (bar);

            const float dB = juce::Decibels::gainToDecibels (gain, -60.0f);
            const float norm = juce::jlimit (0.0f, 1.0f, (dB + 60.0f) / 60.0f);
            const int litH = juce::roundToInt ((float) bar.getHeight() * norm);
            const int step = DesignTokens::meterSegmentPx + DesignTokens::meterGapPx;

            for (int y = bar.getBottom() - DesignTokens::meterSegmentPx; y >= bar.getY(); y -= step)
            {
                const int fromBottom = bar.getBottom() - y;
                if (fromBottom > litH)
                    break;

                const float segFrac = (float) fromBottom / (float) juce::jmax (1, bar.getHeight());
                const float segDb = -60.0f + segFrac * 60.0f;
                g.setColour (meterColourForDb (segDb));
                g.fillRect (bar.getX(), y, bar.getWidth(), DesignTokens::meterSegmentPx);
            }
        }
    }
    else
    {
        const int barH = juce::jmax (2, (bounds.getHeight() - channelGap) / 2);
        auto rem = bounds;

        for (const float gain : gains)
        {
            const auto bar = rem.removeFromTop (barH);
            rem.removeFromTop (channelGap);

            g.setColour (DesignTokens::background);
            g.fillRect (bar);

            const float dB = juce::Decibels::gainToDecibels (gain, -60.0f);
            const float norm = juce::jlimit (0.0f, 1.0f, (dB + 60.0f) / 60.0f);
            const int litW = juce::roundToInt ((float) bar.getWidth() * norm);
            const int step = DesignTokens::meterSegmentPx + DesignTokens::meterGapPx;

            for (int x = bar.getX(); x + DesignTokens::meterSegmentPx <= bar.getRight(); x += step)
            {
                const int fromLeft = x - bar.getX() + DesignTokens::meterSegmentPx;
                if (fromLeft > litW)
                    break;

                const float segFrac = (float) fromLeft / (float) juce::jmax (1, bar.getWidth());
                const float segDb = -60.0f + segFrac * 60.0f;
                g.setColour (meterColourForDb (segDb));
                g.fillRect (x, bar.getY(), DesignTokens::meterSegmentPx, bar.getHeight());
            }
        }
    }
}

void StudioControls::drawChannelFrame (juce::Graphics& g, juce::Rectangle<int> bounds, bool selected, juce::Colour accent)
{
    g.setColour (selected ? DesignTokens::surfaceActive : DesignTokens::panel);
    g.fillRect (bounds);

    // Subtle top accent bar (thin, technical — never saturates the whole channel)
    g.setColour (selected ? DesignTokens::amber : accent.withAlpha (0.8f));
    g.fillRect (bounds.withHeight (2));

    // Crisp right structural divider
    g.setColour (DesignTokens::border);
    g.drawVerticalLine (bounds.getRight() - 1, (float) bounds.getY(), (float) bounds.getBottom());
    g.drawHorizontalLine (bounds.getBottom() - 1, (float) bounds.getX(), (float) bounds.getRight());
}

void StudioControls::drawStudioButton (juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour baseColour,
                                       bool isHighlighted, bool isDown, bool isEnabled,
                                       bool flatLeft, bool flatRight, bool flatTop, bool flatBottom)
{
    const float r = juce::jmin (DesignTokens::controlRadius, juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.35f);
    auto fill = baseColour.withMultipliedAlpha (isEnabled ? 1.0f : 0.45f);

    if (isDown)
        fill = fill.darker (0.14f);
    else if (isHighlighted)
        fill = fill.brighter (0.09f);

    juce::Path path;
    path.addRoundedRectangle (bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight(), r, r,
                              ! (flatLeft || flatTop), ! (flatRight || flatTop),
                              ! (flatLeft || flatBottom), ! (flatRight || flatBottom));

    g.setColour (fill);
    g.fillPath (path);
    g.setColour (DesignTokens::borderStrong.withAlpha (isEnabled ? 0.65f : 0.3f));
    g.strokePath (path, juce::PathStrokeType (0.9f));
}

