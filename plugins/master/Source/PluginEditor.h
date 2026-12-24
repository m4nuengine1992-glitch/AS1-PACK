#pragma once

#include "PluginProcessor.h"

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

    static constexpr int designWidth = 1100;
    static constexpr int designHeight = 670;
    static constexpr int defaultWidth = 880;
    static constexpr int minimumWidth = 715;
    static constexpr int maximumWidth = 1650;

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
    void drawMasterLimiter(juce::Graphics&, juce::Rectangle<int>) const;
    void drawLimiterReduction(juce::Graphics&, juce::Rectangle<int>) const;
    void setParameter(const juce::String& id, float value);
    void armOriginReset(juce::Slider& slider, const juce::String& id);
    void restoreSliderOrigin(juce::Slider& slider);
    void drawFrame(juce::Graphics&, juce::Rectangle<int>, const juce::String&) const;
    void drawMeter(juce::Graphics&, juce::Rectangle<int>, float leftDb, float rightDb, float leftRms, float rightRms,
        float leftHold, float rightHold, float floorDb, bool scaleOnRight) const;
    void drawCorrelation(juce::Graphics&, juce::Rectangle<int>, float correlation, float peakDb, bool alignRight) const;
    M4NUMasterChannelAudioProcessor& processor;
    std::unique_ptr<EditorLookAndFeel> lookAndFeel;
    std::unique_ptr<Canvas> canvas;
    std::unique_ptr<EqGraph> eqGraph;
    juce::Image brandLogo;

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
    juce::TextButton inputLink { "LINK" }, outputLink { "LINK" };
    juce::TextButton slotA { "A" }, slotB { "B" }, bypassButton { "BYP" }, matchButton { "MATCH" }, deltaButton { "DELTA" };
    juce::TextButton undoButton { "UNDO" }, redoButton { "REDO" };
    juce::TextButton compOnButton { "ON" }, satOnButton { "ON" }, imageOnButton { "ON" }, limiterOnButton { "ON" }, clipOnButton { "CLIP" };
    juce::TextButton eqOnButton { "ON" }, analyzerResButton { "192" }, analyzerTiltButton { "FLAT" };
    juce::TextButton compSetButton { "SET" }, satSetButton { "SET" }, imageSetButton { "SET" }, limiterSetButton { "SET" };
    juce::TextButton imageCorrProtectButton { "CORR" };
    bool compAdvanced = false, satAdvanced = false, imageAdvanced = false, limiterAdvanced = false;
    juce::ComboBox presetBox;
    juce::ComboBox ditherBox;
    juce::ComboBox monitorBox;
    juce::ComboBox loudnessBox;
    juce::TextButton savePresetButton { "SAVE" }, deletePresetButton { "DEL" };
    juce::TextButton referenceButton { "REF" }, clearReferenceButton { "X" };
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

    juce::Rectangle<int> headerArea, footerArea, inputArea, outputArea, eqArea, compArea, satArea, imageArea, limArea;
    std::array<juce::Rectangle<int>, 6> eqBandArea;
    juce::Rectangle<int> inputMeterArea, outputMeterArea, inputReadoutArea, outputReadoutArea, inputCorrArea, outputCorrArea, inputLoudnessArea, outputLoudnessArea, inputFaderArea, outputFaderArea, limiterStripArea, limMeterArea;
    std::array<float, 2> shownInput { -60.0f, -60.0f }, shownOutput { -60.0f, -60.0f };
    std::array<float, 2> shownInputRms { -60.0f, -60.0f }, shownOutputRms { -60.0f, -60.0f };
    std::array<float, 2> holdInput { -60.0f, -60.0f }, holdOutput { -60.0f, -60.0f };
    std::array<int, 2> holdInputTicks { 0, 0 }, holdOutputTicks { 0, 0 };
    float shownLimiterGr = 0.0f;
    float holdLimiterGr = 0.0f;
    int holdLimiterGrTicks = 0;
    float shownInputCorrelation = 0.0f, shownOutputCorrelation = 0.0f;
    float shownInputTruePeak = -60.0f, shownOutputTruePeak = -60.0f;
    float shownInputLufsS = -70.0f, shownOutputLufsS = -70.0f;
    float shownOutputLufsM = -70.0f, shownOutputLufsI = -70.0f, shownOutputLra = 0.0f;
    bool limiterReleaseShowsAuto = false;
    float shownCompLamp = 0.0f, shownImageLamp = 0.0f, shownLimiterLamp = 0.0f;
    struct OriginResetListener;
    std::unique_ptr<OriginResetListener> originResetListener;
    std::vector<juce::Slider*> originResetSliders;
    int shownReferenceGeneration = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(M4NUMasterChannelAudioProcessorEditor)
};
