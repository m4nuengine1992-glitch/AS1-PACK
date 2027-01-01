#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "ui/AbyssLook.h"

#include <memory>
#include <set>
#include <vector>

class AbyssAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                        private juce::Timer
{
public:
    explicit AbyssAudioProcessorEditor (AbyssAudioProcessor&);
    ~AbyssAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

private:
    void timerCallback() override;
    void openPresetMenu();
    void saveUserPresetDialog();
    void refreshPresetTitle();
    void stepPreset (int delta);

    AbyssAudioProcessor& proc;
    abyss::ui::AbyssLook look;
    juce::TooltipWindow tooltipWindow { this, 550 };
    juce::Image brandLogo;

    // Top bar controls
    juce::TextButton prevPresetBtn { "<" };
    juce::TextButton presetBtn     { "Evil Reese" };
    juce::TextButton nextPresetBtn { ">" };
    juce::TextButton previewBtn    { "PLAY" };
    juce::TextButton randomBtn     { "RND" };
    juce::TextButton undoBtn       { "UNDO" };
    juce::TextButton panicBtn      { "PANIC" };
    juce::TextButton saveBtn       { "SAVE" };
    std::unique_ptr<abyss::ui::AbyssDragWavButton> dragWavBtn;

    abyss::ui::AbyssScope scope;
    abyss::ui::AbyssMeter meter;
    juce::Label voicesBadge;

    // Section panels layout rects (painted in paint())
    juce::Rectangle<int> oscPanel, fltPanel, modPanel, fxPanel;

    // Controls owned per section
    std::vector<std::unique_ptr<abyss::ui::AbyssCombo>> oscCombos, fltCombos, modCombos, fxCombos;
    std::vector<std::unique_ptr<abyss::ui::AbyssKnob>>  oscKnobs,  fltKnobs,  modKnobs,  fxKnobs;

    // Bottom keyboard bar
    juce::TextButton octDownBtn { "OCT -" };
    juce::TextButton octUpBtn   { "OCT +" };
    juce::Label octLabel;
    abyss::ui::AbyssKeybed keybed;

    // Computer keyboard live playing state
    std::set<int> heldComputerNotes;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AbyssAudioProcessorEditor)
};

