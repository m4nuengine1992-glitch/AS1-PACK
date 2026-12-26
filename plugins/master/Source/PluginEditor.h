#pragma once

#include "PluginProcessor.h"
#include "UiSupport.h"

class EqGraph;
class EditorLookAndFeel;

class M4NUMasterChannelAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                                     private juce::Timer
{
public:
    explicit M4NUMasterChannelAudioProcessorEditor(M4NUMasterChannelAudioProcessor&);
    ~M4NUMasterChannelAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void paintInterface(juce::Graphics&);
    void layoutInterface();

    static constexpr int designWidth = 1200;
    static constexpr int designHeight = 840;
    static constexpr int defaultWidth = 1080;
    static constexpr int minimumWidth = 840;
    static constexpr int maximumWidth = 1920;

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    class Canvas;

    void timerCallback() override;
    void configureKnob(juce::Slider&);
    void configureFader(juce::Slider&);
    void syncPresetBox();
    void refreshPresetBox(int selectedId = 0);
    void saveUserPreset();
    void deleteUserPreset();
    void chooseReference();
    void setParameter(const juce::String& id, float value);
    void armOriginReset(juce::Slider& slider, const juce::String& id);
    void restoreSliderOrigin(juce::Slider& slider);

    struct StripLayout
    {
        juce::Rectangle<int> area, meter, readouts, gain;
    };
    struct StripView
    {
        std::array<float, 2> peak { -100.0f, -100.0f }, hold { -100.0f, -100.0f }, holdLeft { 0.0f, 0.0f };
        float maxPeak = -100.0f, maxTruePeak = -100.0f, correlation = 0.0f, lufsShort = -70.0f;
    };
    void updateMeters();
    void resetMaxima();
    bool isOverMeters(juce::Point<int> position) const
    {
        return inputStrip.meter.getUnion(inputStrip.readouts).contains(position)
            || outputStrip.meter.getUnion(outputStrip.readouts).contains(position);
    }
    void selectEqBand(int band);
    void drawStrip(juce::Graphics&, const StripLayout&, const StripView&, bool output) const;
    void drawReduction(juce::Graphics&, juce::Rectangle<int>, float reductionDb) const;

    M4NUMasterChannelAudioProcessor& processor;
    std::unique_ptr<EditorLookAndFeel> lookAndFeel;
    std::unique_ptr<Canvas> canvas;
    std::unique_ptr<EqGraph> eqGraph;
    // Keeps the shared fonts loaded while the editor is open.
    juce::SharedResourcePointer<Ui::Typefaces> typefaces;
    std::vector<juce::Slider*> moduleKnobs;

    juce::Slider inputGain, inputGainRight, outputLevel, outputGainRight;
    juce::Slider compThreshold, compRatio, compAttack, compRelease, compSc;
    juce::Slider compKnee, compParallel, compRmsBlend, compMakeup, compAutoMakeup;
    juce::Slider satDrive, satMode, satTone, satMix;
    juce::Slider limiterCeiling, limiterAttack, limiterRelease, limiterLink, clipTransient, clipSustain, clipDrive, clipMix, clipKnee;
    juce::Slider imageWidth, imageBass, imageFreq, imageBalance, imageLowWidth, imageMidWidth, imageHighWidth, imageLowXover, imageHighXover;
    std::array<juce::Slider, 6> eqFreq, eqGain, eqQ;
    std::array<juce::TextButton, 6> eqBandOn;
    std::array<juce::TextButton, 6> eqBandMode;
    std::array<juce::TextButton, 6> eqBandType;
    juce::TextButton inputLink { "Link" }, outputLink { "Link" };
    juce::TextButton slotA { "A" }, slotB { "B" }, bypassButton { "Bypass" }, matchButton { "Match" }, deltaButton { "Delta" };
    juce::TextButton undoButton { "Undo" }, redoButton { "Redo" };
    juce::TextButton compOnButton { "Kompressor" }, satOnButton, imageOnButton { "Stereo" }, limiterOnButton { "Limiter" }, clipOnButton { "Clipper" };
    juce::TextButton eqOnButton { "Equalizer" }, analyzerResButton { "Fein" }, analyzerTiltButton { "Flat" };
    juce::TextButton compSetButton, satSetButton, imageSetButton, limiterSetButton;
    juce::TextButton imageCorrProtectButton { "Phasenschutz" };
    bool compAdvanced = false, imageAdvanced = false, limiterAdvanced = false;
    juce::ComboBox presetBox;
    juce::ComboBox ditherBox;
    juce::ComboBox monitorBox;
    juce::ComboBox loudnessBox;
    juce::TextButton savePresetButton { "Sichern" }, deletePresetButton { "Entfernen" };
    juce::TextButton referenceButton { "Referenz" }, clearReferenceButton { "x" };
    std::unique_ptr<juce::FileChooser> referenceChooser;
    juce::Label eqReadout;

    std::unique_ptr<SliderAttachment> inputGainAttachment, inputGainRightAttachment, outputLevelAttachment, outputGainRightAttachment;
    std::unique_ptr<SliderAttachment> compThresholdAttachment, compRatioAttachment, compAttackAttachment, compReleaseAttachment, compScAttachment;
    std::unique_ptr<SliderAttachment> compKneeAttachment, compParallelAttachment, compRmsBlendAttachment, compMakeupAttachment, compAutoMakeupAttachment;
    std::unique_ptr<SliderAttachment> satDriveAttachment, satModeAttachment, satToneAttachment, satMixAttachment;
    std::unique_ptr<SliderAttachment> limiterCeilingAttachment, limiterAttackAttachment, limiterReleaseAttachment, limiterLinkAttachment, clipTransientAttachment, clipSustainAttachment, clipDriveAttachment, clipMixAttachment, clipKneeAttachment;
    std::unique_ptr<SliderAttachment> imageWidthAttachment, imageBassAttachment, imageFreqAttachment, imageBalanceAttachment;
    std::unique_ptr<SliderAttachment> imageLowWidthAttachment, imageMidWidthAttachment, imageHighWidthAttachment, imageLowXoverAttachment, imageHighXoverAttachment;
    std::array<std::unique_ptr<SliderAttachment>, 6> eqFreqAttachment, eqGainAttachment, eqQAttachment;
    std::unique_ptr<ButtonAttachment> inputLinkAttachment, outputLinkAttachment;
    std::unique_ptr<ButtonAttachment> eqOnAttachment, compOnAttachment, satOnAttachment, imageOnAttachment, limiterOnAttachment,
        clipOnAttachment, imageCorrProtectAttachment;
    std::unique_ptr<ComboAttachment> ditherAttachment, monitorAttachment, loudnessAttachment;
    std::array<std::unique_ptr<ButtonAttachment>, 6> eqBandOnAttachment;

    juce::Rectangle<int> headerArea, footerArea, eqArea, compArea, satArea, imageArea, limArea, compReductionArea, limiterReductionArea;
    std::array<juce::Rectangle<int>, 6> eqBandArea;
    StripLayout inputStrip, outputStrip;
    StripView inputView, outputView;
    juce::uint32 lastMeterMs = 0;
    float shownCompReduction = 0.0f, shownLimiterReduction = 0.0f;
    float shownOutputLufsM = -70.0f, shownOutputLufsI = -70.0f, shownOutputLra = 0.0f;
    bool limiterReleaseShowsAuto = false;
    struct OriginResetListener;
    std::unique_ptr<OriginResetListener> originResetListener;
    std::vector<juce::Slider*> originResetSliders;
    int shownReferenceGeneration = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(M4NUMasterChannelAudioProcessorEditor)
};
