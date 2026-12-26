#pragma once

#include <JuceHeader.h>
#include "BinaryData.h"
#include "EqResponse.h"

namespace Ui
{
inline const juce::Colour bg { 0xff101315 };
inline const juce::Colour bgLight { 0xff2b3134 };
inline const juce::Colour panelTop { 0xff23282b };
inline const juce::Colour panel { 0xff1a1e20 };
inline const juce::Colour inset { 0xff0a0d0e };
inline const juce::Colour text { 0xffe4e7e8 };
inline const juce::Colour dim { 0xff8d9599 };
inline const juce::Colour faint { 0xff7f878b };
inline const juce::Colour silver { 0xffcfd8dc };
inline const juce::Colour accent { 0xfff47a45 };
inline const juce::Colour accentBright { 0xffff9e72 };
inline const juce::Colour accentDeep { 0xffd9652f };
inline const juce::Colour alert { 0xffd4684f };

inline juce::String utf8(const char* value) { return juce::String(juce::CharPointer_UTF8(value)); }

inline juce::String signedDb(double value)
{
    if (value >= 0.05) return "+" + juce::String(value, 1) + " dB";
    if (value <= -0.05) return juce::String(value, 1) + " dB";
    return "0.0 dB";
}

inline juce::String plainDb(double value) { return juce::String(value, 1) + " dB"; }
inline juce::String ratioText(double value) { return juce::String(value, 1) + " : 1"; }
inline juce::String milliseconds(double value) { return juce::String(value, value < 10.0 ? 1 : 0) + " ms"; }
inline juce::String percent(double value) { return juce::String(juce::roundToInt(value)) + " %"; }

inline juce::String hertz(double value)
{
    if (value >= 1000.0)
        return juce::String(value / 1000.0, value < 10000.0 ? 2 : 1) + " kHz";
    return juce::String(juce::roundToInt(value)) + " Hz";
}

enum class Weight { light, regular, medium };

// Shared by all open editors and released with the last one, before the plugin is unloaded.
struct Typefaces
{
    static juce::Typeface::Ptr load(const char* data, int size) { return juce::Typeface::createSystemTypefaceFor(data, (size_t) size); }
    std::array<juce::Typeface::Ptr, 3> faces {
        load(BinaryData::InterLight_ttf, BinaryData::InterLight_ttfSize),
        load(BinaryData::InterRegular_ttf, BinaryData::InterRegular_ttfSize),
        load(BinaryData::InterMedium_ttf, BinaryData::InterMedium_ttfSize)
    };
};

inline juce::Font font(float height, Weight weight = Weight::regular)
{
    const juce::SharedResourcePointer<Typefaces> typefaces;
    // Tabular digits keep live readouts from jittering sideways.
    return juce::Font(juce::FontOptions(typefaces->faces[(size_t) weight]).withPointHeight(height)
        .withFeatureEnabled(juce::FontFeatureTag("tnum")));
}

// Draws a reading with a true minus sign, which is as wide as the plus.
inline void drawReading(juce::Graphics& g, const juce::String& value, juce::Rectangle<float> area, juce::Justification justification)
{
    g.drawText(value.replaceCharacter('-', (juce::juce_wchar) 0x2212), area, justification, false);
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

inline juce::String bandTypeName(int type)
{
    if (type == 1) return "Low Shelf";
    if (type == 2) return "High Shelf";
    if (type == 3) return "Low Cut";
    if (type == 4) return "High Cut";
    return "Bell";
}

inline juce::String monitorModeName(int mode)
{
    static const char* const names[] { "Stereo", "Mono", "Side", "Left", "Right", "Mid" };
    return names[juce::jlimit(0, 5, mode)];
}

inline bool bandUsesQ(int type) { return type == 0 || type == 3 || type == 4; }
inline bool bandUsesGain(int type) { return type < 3; }
}
