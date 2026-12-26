#pragma once

#include "../PluginProcessor.h"
#include "../UiSupport.h"
#include "SteelLook.h"
#include <functional>

namespace Steel
{
// Knob with its printed name and value window. Drag turns it, double-click returns to the loaded preset,
// a click on the value opens it for typing.
class Knob final : public juce::Slider
{
public:
    static constexpr int margin = 7;

    Knob(M4NUVOK4LZAudioProcessor& processorToUse, const juce::String& parameterId, const juce::String& nameToShow,
        int sizeToUse, std::function<juce::String(double)> format, const juce::String& tip)
        : juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox),
          processor(processorToUse), id(parameterId), name(nameToShow), size(sizeToUse)
    {
        getProperties().set("paramId", id);
        setComponentID(id);
        setTooltip(tip);
        setTitle(nameToShow);
        setMouseDragSensitivity(220);
        setBufferedToImage(true);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.parameters, id, *this);
        textFromValueFunction = std::move(format);
        setDoubleClickReturnValue(false, 0.0);
        updateText();
    }

    // Spreads a range so that its musically useful part covers most of the travel. The host still sees the plain parameter.
    Knob& centreOn(double value)
    {
        const double low = getMinimum(), high = getMaximum(), step = getInterval();
        juce::NormalisableRange<double> range(low, high, step);
        range.setSkewForCentre(value);
        setNormalisableRange(range);
        return *this;
    }

    static int slotWidth(int knobSize) { return juce::jmax(knobSize, 66); }
    static int slotHeight(int knobSize) { return knobSize + 42; }
    void place(int x, int bottom)
    {
        setBounds(juce::Rectangle<int>(x, bottom - slotHeight(size), slotWidth(size), slotHeight(size)).expanded(margin));
    }

    void setLit(bool shouldBeLit)
    {
        if (std::exchange(lit, shouldBeLit) != shouldBeLit)
            repaint();
    }
    void setOnDark(bool dark) { onDark = dark; }
    void setText(const std::function<juce::String(double)>& format)
    {
        textFromValueFunction = format;
        updateText();
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().reduced(margin).toFloat();
        const float knobSize = (float) size;
        drawKnob(g, { area.getCentreX(), area.getY() + knobSize * 0.5f }, knobSize,
            (float) valueToProportionOfLength(getValue()), lit, isMouseOverOrDragging(), onDark);
        g.setFont(font(14.0f, 600));
        const auto nameColour = onDark ? juce::Colour(0xffe4e8ea) : juce::Colour(0xffd6dbde);
        drawEngraved(g, name, { area.getX() - 6.0f, area.getY() + knobSize - 1.0f, area.getWidth() + 12.0f, 19.0f },
            juce::Justification::centred, nameColour.withMultipliedAlpha(lit ? 1.0f : 0.74f));
        const auto window = valueWindow().toFloat();
        drawSlot(g, window, 3.0f);
        g.setFont(font(13.5f, 600));
        g.setColour(lit ? white : white.withMultipliedBrightness(0.55f));
        g.drawText(getTextFromValue(getValue()), window, juce::Justification::centred, false);
    }

    bool hitTest(int x, int y) override { return getLocalBounds().reduced(margin).contains(x, y); }

    void mouseDown(const juce::MouseEvent& event) override
    {
        typing = valueWindow().contains(event.getPosition());
        if (! typing)
            juce::Slider::mouseDown(event);
    }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (! typing)
            juce::Slider::mouseDrag(event);
    }
    void mouseUp(const juce::MouseEvent& event) override
    {
        if (! typing)
            juce::Slider::mouseUp(event);
        else if (! event.mouseWasDraggedSinceMouseDown())
            openEditor();
        typing = false;
    }
    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        if (valueWindow().contains(event.getPosition()))
            return;
        processor.restorePresetOrigin(id);
        if (onReset)
            onReset();
    }

    double getValueFromText(const juce::String& text) override
    {
        const auto typed = text.trim().toLowerCase().replaceCharacter(',', '.');
        double value = typed.retainCharacters("+-.0123456789").getDoubleValue();
        const bool thousands = typed.containsChar('k') || (typed.endsWithChar('s') && ! typed.endsWith("ms") && id != "reverbDecay");
        return thousands ? value * 1000.0 : value;
    }

    std::function<void()> onReset;

private:
    juce::Rectangle<int> valueWindow() const
    {
        const auto area = getLocalBounds().reduced(margin);
        return { area.getCentreX() - 32, area.getY() + size + 21, 64, 21 };
    }

    void openEditor()
    {
        entry = std::make_unique<juce::TextEditor>();
        entry->setFont(font(13.5f, 600));
        entry->setJustification(juce::Justification::centred);
        entry->setBounds(valueWindow());
        entry->setText(getTextFromValue(getValue()), false);
        entry->onReturnKey = [this] { closeEditor(true); };
        entry->onEscapeKey = [this] { closeEditor(false); };
        entry->onFocusLost = [this] { closeEditor(true); };
        addAndMakeVisible(*entry);
        entry->grabKeyboardFocus();
        entry->selectAll();
    }

    void closeEditor(bool apply)
    {
        if (entry == nullptr)
            return;
        entry->onFocusLost = nullptr;
        const auto typed = entry->getText();
        if (apply && typed != getTextFromValue(getValue()) && typed.containsAnyOf("0123456789"))
            setValue(getValueFromText(typed), juce::sendNotificationSync);
        // The editor is still on the call stack here, so it is removed on the next message.
        juce::Component::SafePointer<Knob> self(this);
        juce::MessageManager::callAsync([self] { if (self != nullptr) self->entry.reset(); });
    }

    M4NUVOK4LZAudioProcessor& processor;
    juce::String id, name;
    int size;
    bool lit = true, onDark = false, typing = false;
    std::unique_ptr<juce::TextEditor> entry;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// Section name with its lamp. A click switches the section.
class SectionTitle final : public juce::TextButton
{
public:
    void paintButton(juce::Graphics& g, bool hover, bool) override
    {
        const auto area = getLocalBounds().toFloat();
        float x = 0.0f;
        if (getClickingTogglesState())
        {
            drawLamp(g, { 14.0f, area.getCentreY() }, getToggleState());
            x = 28.0f;
        }
        g.setFont(font(18.0f, 700));
        const auto colour = onDark ? bone : ink;
        drawEngraved(g, getButtonText(), area.withTrimmedLeft(x), juce::Justification::centredLeft,
            hover && getClickingTogglesState() ? colour.brighter(0.35f) : colour);
    }
    bool onDark = false;
};
}
