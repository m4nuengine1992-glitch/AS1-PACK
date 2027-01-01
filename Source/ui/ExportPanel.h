#pragma once

#include "../engine/Exporter.h"

#include <juce_gui_extra/juce_gui_extra.h>

/** Asks what to export, which part of it and in which format. */
class ExportPanel final : public juce::Component
{
public:
    enum class What { mix, stems, rawStems };

    struct Choice
    {
        What what = What::mix;
        ExportSettings settings;
        bool onlyMeasure = false;
    };

    /** The last choice is kept in the properties. chosen is called when the button is pressed. */
    ExportPanel (const Song&, juce::PropertiesFile&, std::function<void (const Choice&)> chosen);

    void resized() override;

private:
    struct Range { juce::String name; double from = 0.0, to = 0.0; };

    void update();
    void takeTarget();
    void choose (bool onlyMeasure);

    juce::PropertiesFile& properties;
    std::vector<Range> ranges;
    std::function<void (const Choice&)> chosen;
    std::array<juce::Label, 8> labels;
    juce::ComboBox target, what, range, format, rate, level;
    juce::ComboBox quality;
    juce::ComboBox headroom;
    juce::Label hint;
    juce::TextButton start { "Exportieren..." }, measure { "Lautheit messen" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ExportPanel)
};
