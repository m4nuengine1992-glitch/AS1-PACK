#pragma once

#include <JuceHeader.h>
#include "EqResponse.h"

namespace Ui
{
inline const juce::Colour bg { 0xff101214 };
inline const juce::Colour panel { 0xff191d20 };
inline const juce::Colour steel { 0xff292e32 };
inline const juce::Colour gunmetal { 0xff343a3f };
inline const juce::Colour inset { 0xff0c0e10 };
inline const juce::Colour stroke { 0xff343a3f };
inline const juce::Colour text { 0xffd5dadd };
inline const juce::Colour dim { 0xff8d959b };
inline const juce::Colour silver { 0xffb8bec3 };
inline const juce::Colour accent { 0xffc6a66b };
inline const juce::Colour accentBright { 0xffd4bc86 };
inline const juce::Colour accentDeep { 0xffa98c58 };
inline const juce::Colour meterGreen { 0xff3e9a64 };
inline const juce::Colour meterAmber { 0xffc6a24a };
inline const juce::Colour meterRed { 0xffc4453c };

inline juce::Colour meterColour(float db)
{
    if (db >= -1.0f) return meterRed;
    if (db >= -12.0f) return meterAmber;
    return meterGreen;
}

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

// Sets a parameter in its real-world unit and only notifies the host when the value changes.
inline void setParameterValue(juce::AudioProcessorValueTreeState& state, const juce::String& id, float value)
{
    if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(state.getParameter(id)))
    {
        const float normalised = parameter->convertTo0to1(value);
        if (std::abs(normalised - parameter->getValue()) > 1.0e-6f)
            parameter->setValueNotifyingHost(normalised);
    }
}

inline juce::Colour bandColour(int band)
{
    juce::ignoreUnused(band);
    return accent;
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

inline juce::String monitorModeName(int mode)
{
    static const char* const names[] { "STEREO", "MONO", "SIDE", "LEFT", "RIGHT", "MID" };
    return names[juce::jlimit(0, 5, mode)];
}

inline bool bandUsesQ(int type) { return type == 0 || type == 3 || type == 4; }
inline bool bandUsesGain(int type) { return type < 3; }
}
