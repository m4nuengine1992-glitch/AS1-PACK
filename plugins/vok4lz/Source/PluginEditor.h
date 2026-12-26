#pragma once

#include "PluginProcessor.h"
#include "UiSupport.h"
#include "ui/SteelControls.h"
#include "ui/SteelScreens.h"
#include <memory>
#include <vector>

class EqGraph;

// Steel faceplate: three screens on top, every main control below. "Details" turns the lower half over
// to the settings that are needed less often, so the screens stay visible.
class M4NUVOK4LZAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                             private juce::Timer
{
public:
    explicit M4NUVOK4LZAudioProcessorEditor(M4NUVOK4LZAudioProcessor&);
    ~M4NUVOK4LZAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    static constexpr int designWidth = 1536;
    static constexpr int designHeight = 960;

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    enum class Page { front, details };
    struct Plate;
    struct Section
    {
        juce::String onId;
        std::unique_ptr<Steel::SectionTitle> title;
        std::vector<Steel::Knob*> knobs;
    };

    void timerCallback() override;
    void buildHeader();
    void buildFront();
    void buildDetails();
    void showPage(Page);
    void updateLights();
    void paintPlate(juce::Graphics&) const;
    void paintReadings(juce::Graphics&) const;

    Section& addSection(Page, int x, int y, int width, const juce::String& name, const juce::String& onId, const juce::String& tip);
    Steel::Knob& addKnob(Section&, int x, int bottom, int size, const juce::String& id, const juce::String& name,
        std::function<juce::String(double)> format, const juce::String& tip);
    juce::TextButton& addToggle(Page, juce::Rectangle<int> face, const juce::String& text, const juce::String& id, const juce::String& tip);
    juce::ComboBox& addChoice(Page, juce::Rectangle<int> face, const juce::String& id, const juce::String& tip);
    void addToPage(Page, juce::Component&);
    juce::String choiceText(const juce::String& id, double value) const;

    void applyPreset(int presetId);
    void refreshPresetBox(int selectedId = 0);
    void saveUserPreset();
    void saveCurrentPreset();
    void deleteUserPreset();
    void stepPreset(int direction);
    void toggleFavorite();
    void showPresetMenu();
    bool presetIsDirty() const;
    juce::String currentPresetKey() const;
    juce::String currentPresetName() const;
    int presetIdForKey(const juce::String& key) const;
    juce::StringArray loadFavorites() const;
    void storeFavorites(const juce::StringArray& names) const;
    void setParameter(const juce::String& id, float value);

    M4NUVOK4LZAudioProcessor& processor;
    juce::OpenGLContext openGLContext;
    Steel::Look look;
    std::unique_ptr<Plate> plate;
    juce::Image logo;

    std::unique_ptr<EqGraph> eqGraph;
    Steel::VoiceScreen voiceScreen;
    Steel::OutputMeter outputMeter;

    juce::ComboBox presetBox;
    juce::TextButton presetPrev, presetNext, savePresetButton { "Save" }, presetMenuButton { "..." };
    juce::TextButton undoButton { "Undo" }, redoButton { "Redo" }, slotA { "A" }, slotB { "B" };
    juce::TextButton bypassButton { "Bypass" }, detailsButton { "Details" };

    std::vector<std::unique_ptr<Section>> sections;
    std::vector<std::unique_ptr<Steel::Knob>> knobs;
    std::vector<std::unique_ptr<juce::TextButton>> toggles;
    std::vector<std::unique_ptr<juce::ComboBox>> choices;
    std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments;
    std::vector<std::unique_ptr<ComboAttachment>> comboAttachments;
    std::vector<juce::Component*> frontItems, detailItems;
    Steel::Knob* delayTime = nullptr;
    Steel::Knob* delayNote = nullptr;
    Steel::Knob* limiterRelease = nullptr;
    Steel::Knob* inputRight = nullptr;
    Steel::Knob* outputRight = nullptr;
    juce::TextButton* matchButton = nullptr;
    juce::TextButton* deltaButton = nullptr;

    struct Readings final : juce::Component
    {
        std::function<void(juce::Graphics&)> painter;
        void paint(juce::Graphics& g) override { if (painter) painter(g); }
    };
    Readings readings;

    Page page = Page::front;
    bool presetDirty = false;
    int frame = 0;
    // Last, so that it leaves before the look and feel does.
    std::unique_ptr<juce::TooltipWindow> tooltips;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(M4NUVOK4LZAudioProcessorEditor)
};
