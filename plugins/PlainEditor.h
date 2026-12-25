#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/** A window for plugins that bring none: presets if there are any, then one slider for each parameter. */
class PlainEditor final : public juce::AudioProcessorEditor
{
public:
    PlainEditor (juce::AudioProcessor& p, const juce::String& description, const juce::String& maker)  : AudioProcessorEditor (p)
    {
        title.setText (description, juce::dontSendNotification);
        title.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        credit.setText (maker, juce::dontSendNotification);
        credit.setFont (juce::FontOptions (12.0f));
        credit.setJustificationType (juce::Justification::centredRight);
        credit.setAlpha (0.6f);
        addAndMakeVisible (title);
        addAndMakeVisible (credit);

        if (p.getNumPrograms() > 1)
        {
            for (int i = 0; i < p.getNumPrograms(); ++i)
                presets.addItem (p.getProgramName (i).trim().isEmpty() ? "Sound " + juce::String (i + 1) : p.getProgramName (i).trim(), i + 1);

            presets.setSelectedId (p.getCurrentProgram() + 1, juce::dontSendNotification);
            presets.onChange = [this, &p] { p.setCurrentProgram (presets.getSelectedId() - 1); };
            addAndMakeVisible (presets);
        }

        for (auto* parameter : p.getParameters())
        {
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter);

            if (ranged == nullptr)
                continue;

            auto& row = rows.emplace_back (std::make_unique<Row>());
            row->label.setText (parameter->getName (64), juce::dontSendNotification);
            row->slider.setSliderStyle (juce::Slider::LinearHorizontal);
            row->slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 86, 22);
            addAndMakeVisible (row->label);
            addAndMakeVisible (row->slider);
            row->attachment = std::make_unique<juce::SliderParameterAttachment> (*ranged, row->slider);
        }

        columns = rows.size() > 12 ? 2 : 1;
        setSize (columns == 2 ? 860 : 460, (int) (rows.size() + (size_t) columns - 1) / columns * 34 + 24 + 34 + (presets.isVisible() ? 40 : 0));
    }

    void paint (juce::Graphics& g) override     { g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId)); }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);
        auto top = area.removeFromTop (34).withTrimmedBottom (8);
        credit.setBounds (top.removeFromRight (150));
        title.setBounds (top);

        if (presets.isVisible())
            presets.setBounds (area.removeFromTop (40).withTrimmedBottom (12).removeFromLeft (300));

        const auto perColumn = (rows.size() + (size_t) columns - 1) / (size_t) columns;
        const int width = (area.getWidth() - (columns - 1) * 24) / columns;

        for (size_t i = 0; i < rows.size(); ++i)
        {
            auto line = juce::Rectangle<int> (area.getX() + (int) (i / perColumn) * (width + 24), area.getY() + (int) (i % perColumn) * 34, width, 34).reduced (0, 4);
            rows[i]->label.setBounds (line.removeFromLeft (120));
            rows[i]->slider.setBounds (line);
        }
    }

private:
    struct Row
    {
        juce::Label label;
        juce::Slider slider;
        std::unique_ptr<juce::SliderParameterAttachment> attachment;
    };

    juce::Label title, credit;
    juce::ComboBox presets;
    std::vector<std::unique_ptr<Row>> rows;
    int columns = 1;
};

/** The sliders, and below them how much is taken away. */
class MeteredEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    MeteredEditor (juce::AudioProcessor& p, const juce::String& description, const juce::String& maker, float most, std::function<float()> readReduction)
        : AudioProcessorEditor (p), read (std::move (readReduction)), sliders (p, description, maker), range (most)
    {
        addAndMakeVisible (sliders);
        setSize (sliders.getWidth(), sliders.getHeight() + 34);
        startTimerHz (30);
    }

    void resized() override             { sliders.setTopLeftPosition (0, 0); }

    void paint (juce::Graphics& g) override
    {
        auto& look = getLookAndFeel();
        g.fillAll (look.findColour (juce::ResizableWindow::backgroundColourId));
        auto area = getLocalBounds().removeFromBottom (34).reduced (12, 0).withTrimmedBottom (12);
        g.setColour (look.findColour (juce::Label::textColourId));
        g.setFont (juce::FontOptions (15.0f));
        g.drawText (juce::String::fromUTF8 ("Gain Reduction"), area.removeFromLeft (124).withTrimmedLeft (5), juce::Justification::centredLeft);
        g.drawText (juce::String (level, 1).replaceCharacter ('.', ',') + " dB", area.removeFromRight (82), juce::Justification::centredRight);
        const auto bar = area.withSizeKeepingCentre (area.getWidth() - 12, 6).toFloat();
        g.setColour (look.findColour (juce::Slider::backgroundColourId));
        g.fillRect (bar);
        g.setColour (look.findColour (juce::Slider::thumbColourId));
        g.fillRect (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, level / range)));
    }

private:
    void timerCallback() override
    {
        level = juce::jmax (read(), level * 0.85f);
        repaint (getLocalBounds().removeFromBottom (34));
    }

    const std::function<float()> read;
    PlainEditor sliders;
    const float range;
    float level = 0.0f;
};
