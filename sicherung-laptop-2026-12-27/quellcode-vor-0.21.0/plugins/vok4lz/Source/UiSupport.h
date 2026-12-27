#pragma once

#include <JuceHeader.h>
#include "EqResponse.h"
#include <cmath>

namespace Ui
{
inline const juce::Colour bg { 0xff070809 };
inline const juce::Colour panel { 0xff141618 };
inline const juce::Colour inset { 0xff0c0d0f };
inline const juce::Colour steel { 0xffb7bec6 };
inline const juce::Colour stroke { 0xff2a2e33 };
inline const juce::Colour surface { 0xff1c1f23 };
inline const juce::Colour text { 0xffe8eaed };
inline const juce::Colour dim { 0xff8b929a };
inline const juce::Colour accent { 0xff6eb4c4 };
inline const juce::Colour accentBright { 0xff9fd0da };
inline const juce::Colour accentDeep { 0xff1a3338 };
inline const juce::Colour violet { 0xffb7bec6 };
inline const juce::Colour magenta { 0xffb7bec6 };
inline const juce::Colour signal { 0xffc4b48a };
inline const juce::Colour amber { 0xffb7bec6 };
inline const juce::Colour gold { 0xffc5ccd3 };
inline const juce::Colour metalHi { 0xff4a5058 };
inline const juce::Colour metalLo { 0xff101214 };
inline const juce::Colour meterGreen { 0xff5f9a78 };
inline const juce::Colour meterOrange { 0xffc4924e };
inline const juce::Colour meterRed { 0xffc45c52 };

inline juce::String signedDb(double value)
{
    if (value >= 0.05) return "+" + juce::String(value, 1) + " dB";
    if (value <= -0.05) return juce::String(value, 1) + " dB";
    return "0.0 dB";
}

inline juce::String plainDb(double value) { return juce::String(value, 1) + " dB"; }
inline juce::String ratioText(double value) { return juce::String(value, 1) + ":1"; }
inline juce::String milliseconds(double value) { return juce::String(value, value < 10.0 ? 1 : 0) + " ms"; }
inline juce::String percent(double value) { return juce::String(juce::roundToInt(value)) + "%"; }

inline juce::String hertz(double value)
{
    if (value >= 1000.0)
        return juce::String(value / 1000.0, value < 10000.0 ? 1 : 0) + " kHz";
    return juce::String(juce::roundToInt(value)) + " Hz";
}

inline juce::Font font(float height, bool bold = false)
{
    return juce::Font(juce::FontOptions(height, bold ? juce::Font::bold : juce::Font::plain).withName("Segoe UI"));
}

inline void drawTracked(juce::Graphics& g, const juce::String& label, juce::Rectangle<float> area, float tracking)
{
    const auto face = g.getCurrentFont();
    float x = area.getX();
    const float y = area.getY();
    for (auto character : label)
    {
        const auto glyph = juce::String::charToString(character);
        const float w = juce::GlyphArrangement::getStringWidth(face, glyph);
        g.drawText(glyph, juce::Rectangle<float>(x, y, w + 1.0f, area.getHeight()), juce::Justification::centredLeft, false);
        x += w + tracking;
    }
}

inline float readValue(juce::AudioProcessorValueTreeState& state, const juce::String& id)
{
    if (auto* value = state.getRawParameterValue(id))
        return value->load(std::memory_order_relaxed);
    return 0.0f;
}

inline juce::Colour bandColour(int band)
{
    juce::ignoreUnused(band);
    return juce::Colour(0xffc5ccd3);
}

inline juce::String bandRole(int band)
{
    if (band == 0) return "LOW";
    if (band == 1) return "L-MID";
    if (band == 2) return "MID";
    if (band == 3) return "H-MID";
    if (band == 4) return "HIGH";
    return "AIR";
}

inline void drawBrushed(juce::Graphics& g, juce::Rectangle<float> area, float alpha = 1.0f)
{
    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(area.toNearestInt());
    const int left = juce::roundToInt(area.getX());
    const int right = juce::roundToInt(area.getRight());
    for (int y = juce::roundToInt(area.getY()); y < juce::roundToInt(area.getBottom()); ++y)
    {
        const float wave = std::sin((float) y * 0.37f) * 0.5f + std::sin((float) y * 1.13f) * 0.5f;
        const float shade = 0.045f + 0.038f * wave;
        g.setColour(juce::Colours::white.withAlpha(juce::jmax(0.012f, shade) * alpha));
        g.drawHorizontalLine(y, (float) left, (float) right);
        if ((y & 1) == 0)
        {
            g.setColour(juce::Colours::black.withAlpha(0.07f * alpha));
            g.drawHorizontalLine(y, (float) left, (float) right);
        }
    }
}

inline void drawScrew(juce::Graphics& g, float x, float y)
{
    g.setColour(juce::Colours::black.withAlpha(0.62f));
    g.fillEllipse(x - 4.4f, y - 3.6f, 9.2f, 9.2f);
    juce::ColourGradient head(juce::Colour(0xffc5ccd3), x - 2.0f, y - 2.8f,
        juce::Colour(0xff2c3136), x + 2.2f, y + 3.0f, true);
    g.setGradientFill(head);
    g.fillEllipse(x - 3.5f, y - 3.5f, 7.0f, 7.0f);
    g.setColour(juce::Colour(0xff0c0d0f));
    g.drawEllipse(x - 3.5f, y - 3.5f, 7.0f, 7.0f, 0.8f);
    g.drawLine(x - 2.1f, y - 0.2f, x + 2.1f, y + 0.2f, 1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.28f));
    g.drawLine(x - 1.6f, y - 1.5f, x + 0.4f, y - 2.2f, 0.7f);
}

inline void drawBevel(juce::Graphics& g, juce::Rectangle<float> bounds, float radius)
{
    g.setColour(juce::Colours::white.withAlpha(0.10f));
    g.drawLine(bounds.getX() + radius, bounds.getY() + 1.0f, bounds.getRight() - radius, bounds.getY() + 1.0f, 1.0f);
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.drawLine(bounds.getX() + radius, bounds.getBottom() - 1.2f, bounds.getRight() - radius, bounds.getBottom() - 1.2f, 1.1f);
}

inline juce::String bandTypeName(int type)
{
    if (type == 1) return "Low Shelf";
    if (type == 2) return "High Shelf";
    if (type == 3) return "Low Cut";
    if (type == 4) return "High Cut";
    return "Bell";
}

inline juce::String bandTypeShort(int type)
{
    if (type == 1) return "LOW";
    if (type == 2) return "HIGH";
    if (type == 3) return "LCUT";
    if (type == 4) return "HCUT";
    return "BELL";
}

inline bool bandUsesQ(int type) { juce::ignoreUnused(type); return true; }
inline bool bandUsesGain(int type) { return type < 3; }
}
