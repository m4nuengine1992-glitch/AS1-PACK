#include "PluginEditor.h"
#include "EqGraph.h"
#include "EditorLookAndFeel.h"
#include "EqResponse.h"
#include "BinaryData.h"
#include "UiSupport.h"
#include <cmath>
#include <vector>

using namespace Ui;
using EqResponse::bandParameterId;


struct M4NUMasterChannelAudioProcessorEditor::OriginResetListener final : public juce::MouseListener
{
    explicit OriginResetListener(M4NUMasterChannelAudioProcessorEditor& ownerToUse) : owner(ownerToUse) {}

    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        if (auto* slider = dynamic_cast<juce::Slider*>(event.eventComponent))
            owner.restoreSliderOrigin(*slider);
    }

    M4NUMasterChannelAudioProcessorEditor& owner;
};

class M4NUMasterChannelAudioProcessorEditor::Canvas final : public juce::Component
{
public:
    explicit Canvas(M4NUMasterChannelAudioProcessorEditor& ownerToUse) : owner(ownerToUse)
    {
        setOpaque(true);
    }

    void paint(juce::Graphics& g) override { owner.paintInterface(g); }
    void resized() override { owner.layoutInterface(); }

private:
    M4NUMasterChannelAudioProcessorEditor& owner;
};

M4NUMasterChannelAudioProcessorEditor::M4NUMasterChannelAudioProcessorEditor(M4NUMasterChannelAudioProcessor& processorToUse)
    : juce::AudioProcessorEditor(processorToUse), processor(processorToUse)
{
    processor.editorOpen.store(true, std::memory_order_relaxed);
    lookAndFeel = std::make_unique<EditorLookAndFeel>();
    setLookAndFeel(lookAndFeel.get());
    brandLogo = juce::ImageCache::getFromMemory(BinaryData::m4nuenginelogo_png, BinaryData::m4nuenginelogo_pngSize);
    originResetListener = std::make_unique<OriginResetListener>(*this);
    canvas = std::make_unique<Canvas>(*this);
    addAndMakeVisible(*canvas);
    canvas->setLookAndFeel(lookAndFeel.get());

    eqGraph = std::make_unique<EqGraph>(processor, eqReadout);
    canvas->addAndMakeVisible(*eqGraph);
    canvas->addAndMakeVisible(eqReadout);
    eqReadout.setInterceptsMouseClicks(false, false);
    eqReadout.setJustificationType(juce::Justification::centredLeft);

    auto addKnob = [this](juce::Slider& slider, const juce::String& id, const juce::String& name, auto format)
    {
        configureKnob(slider);
        slider.setName(name);
        canvas->addAndMakeVisible(slider);
        armOriginReset(slider, id);
        // The attachment installs its own text functions, so the display format is set afterwards.
        auto attachment = std::make_unique<SliderAttachment>(processor.parameters, id, slider);
        slider.textFromValueFunction = format;
        slider.valueFromTextFunction = [](const juce::String& valueText) { return valueText.getFloatValue(); };
        slider.updateText();
        return attachment;
    };

    inputGainAttachment = addKnob(inputGain, "inputGain", {}, [](double) { return juce::String(); });
    inputGainRightAttachment = addKnob(inputGainRight, "inputGainRight", {}, [](double) { return juce::String(); });
    outputLevelAttachment = addKnob(outputLevel, "outputLevel", {}, [](double) { return juce::String(); });
    outputGainRightAttachment = addKnob(outputGainRight, "outputGainRight", {}, [](double) { return juce::String(); });
    configureFader(inputGain);
    configureFader(inputGainRight);
    configureFader(outputLevel);
    configureFader(outputGainRight);

    compThresholdAttachment = addKnob(compThreshold, "compThreshold", "THRESHOLD", signedDb);
    compRatioAttachment = addKnob(compRatio, "compRatio", "RATIO", ratioText);
    compAttackAttachment = addKnob(compAttack, "compAttack", "ATTACK", milliseconds);
    compReleaseAttachment = addKnob(compRelease, "compRelease", "RELEASE", milliseconds);
    compKneeAttachment = addKnob(compKnee, "compKnee", "KNEE", [](double v) { return juce::String(v, 1) + " dB"; });
    compParallelAttachment = addKnob(compParallel, "compParallel", "PARALLEL", percent);
    compRmsBlendAttachment = addKnob(compRmsBlend, "compRmsBlend", "RMS BLEND", percent);
    compMakeupAttachment = addKnob(compMakeup, "compMakeup", "MAKEUP", [](double v) { return juce::String(v, 1) + " dB"; });
    compAutoMakeupAttachment = addKnob(compAutoMakeup, "compAutoMakeup", "AUTO", percent);
    compScAttachment = addKnob(compSc, "compScFreq", "SC HPF", hertz);
    compSc.setTooltip("Compressor sidechain high-pass. 20 Hz leaves the detector full-band. Higher values keep bass from driving the gain reduction.");
    satDriveAttachment = addKnob(satDrive, "satDrive", "DRIVE", signedDb);
    satModeAttachment = addKnob(satMode, "satType", "MODE", [](double value)
    {
        const int mode = juce::jlimit(0, 2, juce::roundToInt(value));
        if (mode == 0) return juce::String("Tube");
        if (mode == 2) return juce::String("Transistor");
        return juce::String("Tape");
    });
    satToneAttachment = addKnob(satTone, "satTone", "HF", hertz);
    satMixAttachment = addKnob(satMix, "satMix", "MIX", percent);
    limiterCeilingAttachment = addKnob(limiterCeiling, "limiterCeiling", "CEILING",
        [](double value) { return juce::String(value, 1) + " dBTP"; });
    limiterAttackAttachment = addKnob(limiterAttack, "limiterAttack", "ATTACK", milliseconds);
    limiterReleaseAttachment = addKnob(limiterRelease, "limiterRelease", "RELEASE", milliseconds);
    limiterLinkAttachment = addKnob(limiterLink, "limiterLink", "LINK", percent);
    clipTransientAttachment = addKnob(clipTransient, "clipTransient", "TRANSIENT", percent);
    clipSustainAttachment = addKnob(clipSustain, "clipSustain", "SUSTAIN", percent);
    clipDriveAttachment = addKnob(clipDrive, "clipDrive", "DRIVE", [](double value) { return juce::String(value, 1) + " dB"; });
    clipMixAttachment = addKnob(clipMix, "clipMix", "MIX", percent);
    clipKneeAttachment = addKnob(clipKnee, "clipKnee", "KNEE", [](double value) { return juce::String(value * 100.0, 0) + "%"; });
    clipKnee.setTooltip("ADAA clipper knee softness. Higher values round the transition around the ceiling.");
    clipMix.setTooltip("Latency-aligned dry/wet blend inside the 16x oversampled clipper path.");
    clipDrive.setTooltip("Clipper drive. Raises the signal into the ADAA curve with inverse linear compensation.");
    imageWidthAttachment = addKnob(imageWidth, "imageWidth", "WIDTH", percent);
    imageBassAttachment = addKnob(imageBass, "imageBass", "BASS", percent);
    imageFreqAttachment = addKnob(imageFreq, "imageFreq", "XOVER", hertz);
    imageBalanceAttachment = addKnob(imageBalance, "imageBalance", "BAL", signedDb);
    imageLowWidthAttachment = addKnob(imageLowWidth, "imageLowWidth", "LOW", percent);
    imageMidWidthAttachment = addKnob(imageMidWidth, "imageMidWidth", "MID", percent);
    imageHighWidthAttachment = addKnob(imageHighWidth, "imageHighWidth", "HIGH", percent);
    imageLowXoverAttachment = addKnob(imageLowXover, "imageLowXover", "LOW XO", hertz);
    imageHighXoverAttachment = addKnob(imageHighXover, "imageHighXover", "HIGH XO", hertz);
    imageWidth.setTooltip("Stereo width. 100% leaves the image unchanged.");
    imageBass.setTooltip("Bass mono. Pulls the side signal below the crossover toward the centre.");
    imageFreq.setTooltip("Bass crossover. Frequencies below this stay centred when bass mono is raised.");
    imageBalance.setTooltip("Balance. Positive values favour the right channel.");
    imageLowWidth.setTooltip("Stereo width of the low band, below LOW XO.");
    imageMidWidth.setTooltip("Stereo width of the mid band, between LOW XO and HIGH XO.");
    imageHighWidth.setTooltip("Stereo width of the high band, above HIGH XO.");
    imageLowXover.setTooltip("Crossover between the low and mid width bands (LR4).");
    imageHighXover.setTooltip("Crossover between the mid and high width bands (LR4), at least 1.5x LOW XO.");
    limiterRelease.setTooltip("Limiter release. Auto follows the programme. Moving this knob switches to a manual time.");
    limiterRelease.onDragStart = [this]
    {
        setParameter("limiterAutoRelease", 0.0f);
    };

    auto qText = [](double value) { return juce::String(value, 2); };
    for (int band = 0; band < EqResponse::bandCount; ++band)
    {
        eqFreqAttachment[(size_t) band] = addKnob(eqFreq[(size_t) band], bandParameterId(band, "Freq"), "FREQ", hertz);
        eqGainAttachment[(size_t) band] = addKnob(eqGain[(size_t) band], bandParameterId(band, "Gain"), "GAIN", signedDb);
        eqQAttachment[(size_t) band] = addKnob(eqQ[(size_t) band], bandParameterId(band, "Q"), "Q", qText);
        eqQ[(size_t) band].setVisible(true);
        const auto tone = bandColour(band);
        eqBandType[(size_t) band].setTooltip(band == 0
            ? "Band 1: Bell or Low Shelf."
            : "Band 6: Bell or High Shelf.");
        eqBandType[(size_t) band].getProperties().set("bandColour", (int) tone.getARGB());
        canvas->addAndMakeVisible(eqBandType[(size_t) band]);
        eqBandType[(size_t) band].setVisible(band == 0 || band == 5);
        eqBandType[(size_t) band].onClick = [this, band]
        {
            if (band != 0 && band != 5)
                return;
            const auto id = bandParameterId(band, "Type");
            const int current = juce::roundToInt(readValue(processor.parameters, id));
            // Keep the user-facing EQ simple: the outer bands cycle only Bell/Shelf.
            // Legacy Low/High Cut values remain readable for old sessions, but are
            // not offered as selectable filter modes anymore.
            const int next = band == 0
                ? (current == 1 ? 0 : 1)
                : (current == 2 ? 0 : 2);
            setParameter(id, (float) next);
            resized();
        };
        eqFreq[(size_t) band].setColour(juce::Slider::rotarySliderFillColourId, tone);
        eqGain[(size_t) band].setColour(juce::Slider::rotarySliderFillColourId, tone);
        eqQ[(size_t) band].setColour(juce::Slider::rotarySliderFillColourId, tone);
        // Longer drag travel gives the outer low/high bands usable fine adjustment.
        eqFreq[(size_t) band].setMouseDragSensitivity(480);
        eqGain[(size_t) band].setMouseDragSensitivity(480);
        eqQ[(size_t) band].setMouseDragSensitivity(420);

        eqBandOn[(size_t) band].setButtonText("ON");
        eqBandOn[(size_t) band].setClickingTogglesState(true);
        eqBandOn[(size_t) band].getProperties().set("bandColour", (int) tone.getARGB());
        eqBandOn[(size_t) band].setTooltip("Band ein oder aus.");
        canvas->addAndMakeVisible(eqBandOn[(size_t) band]);
        eqBandOnAttachment[(size_t) band] = std::make_unique<ButtonAttachment>(
            processor.parameters, bandParameterId(band, "On"), eqBandOn[(size_t) band]);

        eqBandMode[(size_t) band].setTooltip("Band channel. Stereo, Mid, or Side.");
        eqBandMode[(size_t) band].getProperties().set("bandColour", (int) tone.getARGB());
        canvas->addAndMakeVisible(eqBandMode[(size_t) band]);
        eqBandMode[(size_t) band].onClick = [this, band]
        {
            const auto id = bandParameterId(band, "Mode");
            const int next = (juce::roundToInt(readValue(processor.parameters, id)) + 1) % 3;
            setParameter(id, (float) next);
        };
    }

    auto setupModule = [this](juce::TextButton& button, const juce::String& tip)
    {
        button.setClickingTogglesState(true);
        button.setTooltip(tip);
        canvas->addAndMakeVisible(button);
    };
    setupModule(eqOnButton, "Equalizer on or bypassed.");
    eqOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "eqModuleOn", eqOnButton);
    analyzerResButton.setTooltip("Analyzer resolution. 64, 128 or 192 bands from the live FFT.");
    analyzerTiltButton.setTooltip("Analyzer weighting. Flat keeps dBFS. Tilt pivots at 1 kHz with +3 dB per octave, so pink noise reads flat.");
    analyzerResButton.onClick = [this]
    {
        if (eqGraph != nullptr)
        {
            eqGraph->cycleResolution();
            analyzerResButton.setButtonText(juce::String(eqGraph->resolution()));
        }
    };
    analyzerTiltButton.onClick = [this]
    {
        if (eqGraph != nullptr)
        {
            eqGraph->cycleTilt();
            analyzerTiltButton.setButtonText(eqGraph->tiltEnabled() ? "TILT" : "FLAT");
        }
    };
    canvas->addAndMakeVisible(analyzerResButton);
    canvas->addAndMakeVisible(analyzerTiltButton);
    setupModule(compOnButton, "Compressor on or bypassed.");
    setupModule(satOnButton, "Saturation on or bypassed.");
    setupModule(imageOnButton, "Stereo image on or bypassed.");
    setupModule(limiterOnButton, "Limiter on or bypassed. Latency stays aligned.");
    setupModule(clipOnButton, "Clipper on or bypassed. The clipper remains latency-aligned.");
    setupModule(compSetButton, "Show or hide advanced compressor parameters.");
    setupModule(satSetButton, "Show or hide advanced saturation parameters.");
    setupModule(imageSetButton, "Show or hide advanced stereo imaging parameters.");
    setupModule(limiterSetButton, "Show or hide advanced limiter and clipper parameters.");
    imageCorrProtectButton.setClickingTogglesState(true);
    imageCorrProtectButton.setButtonText("PHASE");
    imageCorrProtectButton.setTooltip("Phase guard: reduces excessive side energy in the M/S image.");
    canvas->addAndMakeVisible(imageCorrProtectButton);
    imageCorrProtectAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "imageCorrProtect", imageCorrProtectButton);
    clipOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "clipOn", clipOnButton);
    auto setupSet = [this](juce::TextButton& button, bool& state)
    {
        button.onClick = [this, buttonPtr = &button, statePtr = &state]
        {
            *statePtr = !*statePtr;
            buttonPtr->setButtonText(*statePtr ? "MAIN" : "SET");
            layoutInterface();
            canvas->repaint();
        };
    };
    setupSet(compSetButton, compAdvanced);
    // Saturation has no separate advanced control group; hide the ineffective toggle.
    satSetButton.setVisible(false);
    setupSet(imageSetButton, imageAdvanced);
    setupSet(limiterSetButton, limiterAdvanced);
    limiterOnButton.setComponentID("limitToggle");
    compOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "compOn", compOnButton);
    satOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "satOn", satOnButton);
    imageOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "imageOn", imageOnButton);
    limiterOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "limiterOn", limiterOnButton);

    compThreshold.setTooltip("Compressor threshold. Linked peak and RMS detection.");
    compRatio.setTooltip("Compressor ratio. 1:1 leaves the signal unchanged.");
    compAttack.setTooltip("Compressor attack. A 1.5 ms lookahead lets the reduction start before the peak.");
    compRelease.setTooltip("Compressor release. Short peaks recover faster; sustained compression follows this time.");
    compKnee.setTooltip("Soft-knee width in decibels. Zero is a hard knee.");
    compParallel.setTooltip("Parallel compressor blend. 100% is fully compressed; lower values blend the dry signal.");
    compRmsBlend.setTooltip("Detector blend. 0% is peak-focused; 100% is RMS-focused.");
    compMakeup.setTooltip("Manual compressor makeup gain, applied to the compressed signal.");
    compAutoMakeup.setTooltip("Automatic makeup blend, derived from smoothed gain reduction.");
    satMix.setTooltip("Saturation mix. 0% is dry, 100% is the saturated path. Level stays matched.");
    satMode.setTooltip("Tube adds even harmonics, Tape rounds the top, Transistor adds hard odd harmonics.");
    satDrive.setTooltip("Saturation drive in dB. Higher drive adds harmonics while the level stays matched.");
    satTone.setTooltip("HF crossover. Above this frequency the air path is saturated separately.");
    limiterAttack.setTooltip("Limiter attack. Longer attack starts the reduction earlier and keeps bass rounder. Latency stays the same.");
    limiterRelease.setTooltip("Limiter release. Short peaks recover faster; sustained limiting follows this time.");
    limiterLink.setTooltip("Limiter stereo link. 100% drives both channels from the louder peak.");
    limiterCeiling.setTooltip("Limiter ceiling in dBTP.");

    for (auto* button : { &inputLink, &outputLink })
    {
        button->setClickingTogglesState(true);
        canvas->addAndMakeVisible(*button);
    }
    inputLinkAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "inputLink", inputLink);
    outputLinkAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "outputLink", outputLink);
    inputLink.onClick = [this]
    {
        setParameter("inputGainRight", (float) inputGain.getValue());
        resized();
    };
    outputLink.onClick = [this]
    {
        setParameter("outputGainRight", (float) outputLevel.getValue());
        resized();
    };
    inputLink.setTooltip("Input Link. On: one gain for both channels. Off: separate right gain.");
    outputLink.setTooltip("Output Link. On: one gain for both channels. Off: separate right gain.");

    presetBox.setTextWhenNothingSelected("Preset");
    presetBox.onChange = [this]
    {
        const int selected = presetBox.getSelectedId();
        const int factoryCount = M4NUMasterChannelAudioProcessor::factoryPresetNames().size();
        if (selected >= 1 && selected <= factoryCount)
        {
            processor.applyFactoryPreset(selected - 1);
            deletePresetButton.setEnabled(false);
        }
        else if (selected >= 100)
        {
            processor.loadUserPreset(presetBox.getText());
            deletePresetButton.setEnabled(true);
        }
        else
            deletePresetButton.setEnabled(false);
    };
    canvas->addAndMakeVisible(presetBox);
    savePresetButton.setTooltip("Save the current settings as a user preset.");
    deletePresetButton.setTooltip("Delete the selected user preset.");
    syncPresetBox();
    savePresetButton.onClick = [this] { saveUserPreset(); };
    deletePresetButton.onClick = [this] { deleteUserPreset(); };
    canvas->addAndMakeVisible(savePresetButton);
    canvas->addAndMakeVisible(deletePresetButton);
    referenceButton.setTooltip("Load a reference master. The gold curve follows the live loudness so the tone can be compared.");
    clearReferenceButton.setTooltip("Clear the reference curve.");
    referenceButton.onClick = [this] { chooseReference(); };
    clearReferenceButton.onClick = [this]
    {
        processor.clearReference();
        clearReferenceButton.setVisible(false);
        if (eqGraph != nullptr)
            eqGraph->repaint();
    };
    canvas->addAndMakeVisible(referenceButton);
    canvas->addAndMakeVisible(clearReferenceButton);
    clearReferenceButton.setVisible(processor.hasReference());

    ditherBox.addItem("Dither Off", 1);
    ditherBox.addItem("16-bit", 2);
    ditherBox.addItem("24-bit", 3);
    ditherBox.addItem("16-bit NS", 4);
    ditherBox.addItem("24-bit NS", 5);
    ditherBox.setTooltip("Dither and noise shaping for 16-bit or 24-bit delivery. Off leaves 32-bit float.");
    canvas->addAndMakeVisible(ditherBox);
    ditherAttachment = std::make_unique<ComboAttachment>(processor.parameters, "ditherMode", ditherBox);

    monitorBox.addItem("Stereo", 1);
    monitorBox.addItem("Mono", 2);
    monitorBox.addItem("Side", 3);
    monitorBox.addItem("Left", 4);
    monitorBox.addItem("Right", 5);
    monitorBox.addItem("Mid", 6);
    monitorBox.setTooltip("Monitor. Stereo is the master output. Mono, Mid, Side, Left, and Right change what leaves the plugin.");
    canvas->addAndMakeVisible(monitorBox);
    monitorAttachment = std::make_unique<ComboAttachment>(processor.parameters, "monitorMode", monitorBox);

    loudnessBox.addItem("Ziel Off", 1);
    loudnessBox.addItem("Streaming -14", 2);
    loudnessBox.addItem("Apple -16", 3);
    loudnessBox.addItem("Club -9", 4);
    loudnessBox.setTooltip("Loudness target. S is the live short-term distance, I is the integrated distance. It does not change gain or the limiter.");
    canvas->addAndMakeVisible(loudnessBox);
    loudnessAttachment = std::make_unique<ComboAttachment>(processor.parameters, "loudnessTarget", loudnessBox);

    auto setupCompare = [this](juce::TextButton& button, const juce::String& tip)
    {
        button.setClickingTogglesState(true);
        button.setTooltip(tip);
        canvas->addAndMakeVisible(button);
    };
    setupCompare(slotA, "Compare slot A.");
    setupCompare(slotB, "Compare slot B.");
    setupCompare(bypassButton, "Latency-aligned bypass.");
    setupCompare(matchButton, "Bypass matched to the processed short-term loudness.");
    setupCompare(deltaButton, "Listen to the difference between the processed signal and the aligned input.");
    undoButton.setTooltip("Undo the last parameter change.");
    redoButton.setTooltip("Redo the last undone parameter change.");
    canvas->addAndMakeVisible(undoButton);
    canvas->addAndMakeVisible(redoButton);
    auto showCompareSlot = [this](int slot)
    {
        processor.switchCompareSlot(slot);
        // The preset selector is part of the A/B state too; reflect the restored bank.
        syncPresetBox();
        if (eqGraph != nullptr)
            eqGraph->repaint();
        resized();
        repaint();
    };
    slotA.onClick = [this, showCompareSlot] { showCompareSlot(0); };
    slotB.onClick = [this, showCompareSlot] { showCompareSlot(1); };
    bypassButton.onClick = [this]
    {
        setParameter("compareDelta", 0.0f);
        setParameter("compareMatch", 0.0f);
        setParameter("globalBypass", bypassButton.getToggleState() ? 1.0f : 0.0f);
    };
    matchButton.onClick = [this]
    {
        const bool on = matchButton.getToggleState();
        setParameter("compareDelta", 0.0f);
        setParameter("compareMatch", on ? 1.0f : 0.0f);
        setParameter("globalBypass", on ? 1.0f : 0.0f);
    };
    deltaButton.onClick = [this]
    {
        const bool on = deltaButton.getToggleState();
        setParameter("globalBypass", 0.0f);
        setParameter("compareMatch", 0.0f);
        setParameter("compareDelta", on ? 1.0f : 0.0f);
    };
    undoButton.onClick = [this] { processor.undoManager.undo(); };
    redoButton.onClick = [this] { processor.undoManager.redo(); };

    setResizable(true, true);
    // Read before setResizeLimits: it resizes to the minimum and resized() records that width.
    const int storedWidth = processor.editorWidth.load();
    auto heightFor = [](int width) { return juce::roundToInt((double) width * designHeight / designWidth); };
    setResizeLimits(minimumWidth, heightFor(minimumWidth), maximumWidth, heightFor(maximumWidth));
    if (auto* sizeConstrainer = getConstrainer())
        sizeConstrainer->setFixedAspectRatio((double) designWidth / (double) designHeight);
    const int startWidth = storedWidth > 0 ? juce::jlimit(minimumWidth, maximumWidth, storedWidth) : defaultWidth;
    setSize(startWidth, heightFor(startWidth));
    startTimerHz(30);
    setOpaque(true);
    processor.capturePresetOrigin();
}

M4NUMasterChannelAudioProcessorEditor::~M4NUMasterChannelAudioProcessorEditor()
{
    referenceChooser.reset();
    for (auto* slider : originResetSliders)
        slider->removeMouseListener(originResetListener.get());
    processor.editorOpen.store(false, std::memory_order_relaxed);
    if (canvas != nullptr)
        canvas->setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

void M4NUMasterChannelAudioProcessorEditor::configureKnob(juce::Slider& slider)
{
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters(juce::MathConstants<float>::pi * 1.2f,
        juce::MathConstants<float>::pi * 2.8f, true);
    slider.setColour(juce::Slider::rotarySliderFillColourId, accent);
}

void M4NUMasterChannelAudioProcessorEditor::configureFader(juce::Slider& slider)
{
    slider.setSliderStyle(juce::Slider::LinearVertical);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
}

void M4NUMasterChannelAudioProcessorEditor::setParameter(const juce::String& id, float value)
{
    setParameterValue(processor.parameters, id, value);
}

void M4NUMasterChannelAudioProcessorEditor::armOriginReset(juce::Slider& slider, const juce::String& id)
{
    slider.getProperties().set("paramId", id);
    slider.addMouseListener(originResetListener.get(), false);
    originResetSliders.push_back(&slider);
}

void M4NUMasterChannelAudioProcessorEditor::restoreSliderOrigin(juce::Slider& slider)
{
    const auto id = slider.getProperties()["paramId"].toString();
    if (id.isEmpty())
        return;
    processor.restorePresetOrigin(id);
    if (id == "inputGain" && inputLink.getToggleState())
        processor.restorePresetOrigin("inputGainRight");
    if (id == "outputLevel" && outputLink.getToggleState())
        processor.restorePresetOrigin("outputGainRight");
    if (id == "limiterRelease")
        processor.restorePresetOrigin("limiterAutoRelease");
}

void M4NUMasterChannelAudioProcessorEditor::syncPresetBox()
{
    const auto activePreset = processor.parameters.state.getProperty("activePreset").toString();
    int selectedId = 0;
    const int factoryIndex = M4NUMasterChannelAudioProcessor::factoryPresetNames().indexOf(activePreset);
    if (factoryIndex >= 0)
        selectedId = factoryIndex + 1;
    else if (activePreset.isNotEmpty())
    {
        const int userIndex = processor.listUserPresets().indexOf(activePreset);
        if (userIndex >= 0)
            selectedId = 100 + userIndex;
    }
    refreshPresetBox(selectedId);
    deletePresetButton.setEnabled(selectedId >= 100);
}

void M4NUMasterChannelAudioProcessorEditor::refreshPresetBox(int selectedId)
{
    presetBox.clear(juce::dontSendNotification);
    presetBox.addSectionHeading("Factory");
    int itemId = 1;
    for (const auto& name : M4NUMasterChannelAudioProcessor::factoryPresetNames())
        presetBox.addItem(name, itemId++);
    const auto userPresets = processor.listUserPresets();
    if (! userPresets.isEmpty())
    {
        presetBox.addSeparator();
        presetBox.addSectionHeading("User");
        itemId = 100;
        for (const auto& name : userPresets)
            presetBox.addItem(name, itemId++);
    }
    if (selectedId > 0)
        presetBox.setSelectedId(selectedId, juce::dontSendNotification);
}

void M4NUMasterChannelAudioProcessorEditor::saveUserPreset()
{
    auto* window = new juce::AlertWindow("Save Preset", "Name for this user preset.", juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor("name", "My Master");
    window->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    addAndMakeVisible(window);
    window->setCentrePosition(getLocalBounds().getCentre());
    juce::Component::SafePointer<M4NUMasterChannelAudioProcessorEditor> editor(this);
    juce::Component::SafePointer<juce::AlertWindow> dialog(window);
    window->enterModalState(true, juce::ModalCallbackFunction::create([editor, dialog](int result)
    {
        if (editor == nullptr || dialog == nullptr || result != 1)
            return;
        if (editor->processor.saveUserPreset(dialog->getTextEditorContents("name")))
            editor->syncPresetBox();
    }), true);
}

void M4NUMasterChannelAudioProcessorEditor::chooseReference()
{
    referenceChooser = std::make_unique<juce::FileChooser>(
        "Referenz laden",
        juce::File::getSpecialLocation(juce::File::userMusicDirectory),
        "*.wav;*.aiff;*.aif;*.flac");

    // FileChooser completes asynchronously. The editor can be closed while the
    // native dialog is still open, so never capture the editor as a raw pointer.
    juce::Component::SafePointer<M4NUMasterChannelAudioProcessorEditor> editor(this);
    constexpr auto browserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    referenceChooser->launchAsync(browserFlags, [editor](const juce::FileChooser& chooser)
    {
        if (editor == nullptr)
            return;

        // The analysis runs on the processor's loader thread; timerCallback picks up the result.
        const auto file = chooser.getResult();
        if (file.existsAsFile())
            editor->processor.requestReferenceLoad(file);
    });
}
void M4NUMasterChannelAudioProcessorEditor::drawMasterLimiter(juce::Graphics& g, juce::Rectangle<int> area) const
{
    if (area.isEmpty())
        return;
    auto bounds = area.toFloat();
    juce::ColourGradient face(steel, bounds.getX(), bounds.getY(), panel, bounds.getX(), bounds.getBottom(), false);
    g.setGradientFill(face);
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(stroke);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);

    const float ceiling = readValue(processor.parameters, "limiterCeiling");
    const bool limiterOn = readValue(processor.parameters, "limiterOn") > 0.5f;
    const float peak = juce::jmax(processor.outputPeakDb[0].load(std::memory_order_relaxed),
        processor.outputPeakDb[1].load(std::memory_order_relaxed));
    const float truePeak = processor.outputTruePeakDb.load(std::memory_order_relaxed);

    auto content = area.reduced(8, 5);
    const int meterWidth = juce::jlimit(150, 178, content.getWidth() / 3);
    auto meterArea = content.removeFromRight(meterWidth);
    content.removeFromRight(8);
    const int cellW = content.getWidth() / 3;
    auto drawCell = [&](juce::Rectangle<int> slot, const juce::String& name, const juce::String& value, juce::Colour colour)
    {
        g.setColour(dim);
        g.setFont(font(8.0f, true));
        g.drawText(name, slot.removeFromTop(12), juce::Justification::centredLeft, false);
        g.setColour(colour);
        g.setFont(font(13.0f, true));
        g.drawText(value, slot, juce::Justification::centredLeft, false);
    };

    drawCell(content.removeFromLeft(cellW), "OUTPUT CEILING",
        "CEILING: " + juce::String(ceiling, 1) + " dBTP", limiterOn ? accentBright : dim);
    drawCell(content.removeFromLeft(cellW), "PEAK", juce::String(peak, 1) + " dB", text);
    drawCell(content, "TRUE PEAK", juce::String(truePeak, 1) + " dBTP", text);
    drawLimiterReduction(g, meterArea);
}

void M4NUMasterChannelAudioProcessorEditor::drawLimiterReduction(juce::Graphics& g, juce::Rectangle<int> area) const
{
    if (area.isEmpty())
        return;

    const float reduction = juce::jmin(processor.limiterReductionDb[0].load(std::memory_order_relaxed),
        processor.limiterReductionDb[1].load(std::memory_order_relaxed));
    auto bounds = area.toFloat().reduced(1.0f, 5.0f);
    auto label = bounds.removeFromLeft(28.0f);
    g.setColour(dim);
    g.setFont(font(9.0f, true));
    g.drawText("GR", label.toNearestInt(), juce::Justification::centredLeft, false);

    auto value = bounds.removeFromRight(43.0f);
    g.setColour(reduction < -0.05f ? accentBright : text);
    g.setFont(font(10.5f, true));
    g.drawText(juce::String(reduction, 1) + " dB", value.toNearestInt(), juce::Justification::centredRight, false);

    auto track = bounds.reduced(1.0f, 1.0f).withHeight(9.0f).withCentre(bounds.getCentre());
    juce::ColourGradient well(inset.brighter(0.10f), track.getX(), track.getY(),
        juce::Colour(0xff080a0c), track.getX(), track.getBottom(), false);
    g.setGradientFill(well);
    g.fillRoundedRectangle(track, 3.0f);
    g.setColour(silver.withAlpha(0.24f));
    g.drawRoundedRectangle(track, 3.0f, 1.0f);
    const float amount = juce::jlimit(0.0f, 1.0f, -reduction / 12.0f);
    if (amount > 0.001f)
    {
        auto fill = track.reduced(1.0f);
        fill.setWidth(juce::jmax(2.0f, fill.getWidth() * amount));
        juce::ColourGradient level(accentBright, fill.getX(), fill.getY(), accentDeep, fill.getX(), fill.getBottom(), false);
        g.setGradientFill(level);
        g.fillRoundedRectangle(fill, 2.0f);
        g.setColour(accentBright.withAlpha(0.32f));
        g.drawRoundedRectangle(fill.expanded(0.5f), 2.5f, 1.0f);
    }
}


void M4NUMasterChannelAudioProcessorEditor::deleteUserPreset()
{
    if (presetBox.getSelectedId() < 100)
        return;
    const auto name = presetBox.getText();
    // Deleting only removes the file; the current sound and the selection state stay untouched.
    if (processor.deleteUserPreset(name))
    {
        processor.parameters.state.removeProperty("activePreset", nullptr);
        syncPresetBox();
    }
}

void M4NUMasterChannelAudioProcessorEditor::timerCallback()
{
    auto follow = [](float& shown, float target)
    {
        shown = target > shown ? target : juce::jmax(target, shown - 2.4f);
    };
    auto hold = [](float& shown, int& ticks, float target)
    {
        if (target >= shown - 0.1f)
        {
            shown = target;
            ticks = 45;
        }
        else if (--ticks <= 0)
            shown = juce::jmax(target, shown - 0.5f);
    };

    for (int channel = 0; channel < 2; ++channel)
    {
        follow(shownInput[(size_t) channel], processor.inputPeakDb[(size_t) channel].load(std::memory_order_relaxed));
        follow(shownOutput[(size_t) channel], processor.outputPeakDb[(size_t) channel].load(std::memory_order_relaxed));
        shownInputRms[(size_t) channel] += (processor.inputRmsDb[(size_t) channel].load(std::memory_order_relaxed) - shownInputRms[(size_t) channel]) * 0.25f;
        shownOutputRms[(size_t) channel] += (processor.outputRmsDb[(size_t) channel].load(std::memory_order_relaxed) - shownOutputRms[(size_t) channel]) * 0.25f;
        hold(holdInput[(size_t) channel], holdInputTicks[(size_t) channel], shownInput[(size_t) channel]);
        hold(holdOutput[(size_t) channel], holdOutputTicks[(size_t) channel], shownOutput[(size_t) channel]);
    }
    const float liveLimiterGr = juce::jmin(processor.limiterReductionDb[0].load(std::memory_order_relaxed),
        processor.limiterReductionDb[1].load(std::memory_order_relaxed));
    if (liveLimiterGr < shownLimiterGr)
        shownLimiterGr = liveLimiterGr;
    else
        shownLimiterGr += (liveLimiterGr - shownLimiterGr) * 0.18f;
    if (liveLimiterGr <= holdLimiterGr - 0.05f)
    {
        holdLimiterGr = liveLimiterGr;
        holdLimiterGrTicks = 90;
    }
    else if (--holdLimiterGrTicks <= 0)
        holdLimiterGr = juce::jmin(0.0f, holdLimiterGr + 0.08f);

    shownInputCorrelation += (processor.inputCorrelation.load(std::memory_order_relaxed) - shownInputCorrelation) * 0.22f;
    shownOutputCorrelation += (processor.outputCorrelation.load(std::memory_order_relaxed) - shownOutputCorrelation) * 0.22f;
    shownInputTruePeak = juce::jmax(processor.inputTruePeakDb.load(std::memory_order_relaxed), shownInputTruePeak - 0.4f);
    shownOutputTruePeak = juce::jmax(processor.outputTruePeakDb.load(std::memory_order_relaxed), shownOutputTruePeak - 0.4f);
    shownInputLufsS += (processor.inputLufsS.load(std::memory_order_relaxed) - shownInputLufsS) * 0.2f;
    shownOutputLufsS += (processor.outputLufsS.load(std::memory_order_relaxed) - shownOutputLufsS) * 0.2f;
    shownOutputLufsM += (processor.outputLufsM.load(std::memory_order_relaxed) - shownOutputLufsM) * 0.25f;
    shownOutputLufsI = processor.outputLufsI.load(std::memory_order_relaxed);
    shownOutputLra = processor.outputLra.load(std::memory_order_relaxed);

    if (inputLink.getToggleState() == inputGainRight.isVisible()
        || outputLink.getToggleState() == outputGainRight.isVisible())
        resized();

    slotA.setToggleState(processor.getCompareSlot() == 0, juce::dontSendNotification);
    slotB.setToggleState(processor.getCompareSlot() == 1, juce::dontSendNotification);
    const bool deltaOn = readValue(processor.parameters, "compareDelta") > 0.5f;
    const bool matchOn = readValue(processor.parameters, "compareMatch") > 0.5f;
    const bool bypassOn = readValue(processor.parameters, "globalBypass") > 0.5f;
    bypassButton.setToggleState(bypassOn && ! matchOn, juce::dontSendNotification);
    matchButton.setToggleState(matchOn, juce::dontSendNotification);
    deltaButton.setToggleState(deltaOn, juce::dontSendNotification);
    undoButton.setEnabled(processor.undoManager.canUndo());
    redoButton.setEnabled(processor.undoManager.canRedo());
    for (int band = 0; band < EqResponse::bandCount; ++band)
    {
        const int mode = juce::jlimit(0, 2, juce::roundToInt(readValue(processor.parameters, bandParameterId(band, "Mode"))));
        eqBandMode[(size_t) band].setButtonText(mode == 1 ? "M" : (mode == 2 ? "S" : "ST"));
        const int type = EqResponse::allowedType(band, juce::roundToInt(readValue(processor.parameters, bandParameterId(band, "Type"))));
        const auto typeText = bandTypeShort(type);
        if (eqBandType[(size_t) band].getButtonText() != typeText)
        {
            eqBandType[(size_t) band].setButtonText(typeText);
            resized();
        }
    }

    const bool processing = readValue(processor.parameters, "globalBypass") <= 0.5f;
    auto followLamp = [](float& shown, float target)
    {
        shown = target > shown ? juce::jmin(1.0f, shown + 0.45f) : shown + (target - shown) * 0.18f;
        if (shown < 0.01f)
            shown = 0.0f;
    };
    const float limiterGr = juce::jmin(processor.limiterReductionDb[0].load(std::memory_order_relaxed),
        processor.limiterReductionDb[1].load(std::memory_order_relaxed));
    const bool signalPresent = juce::jmax(processor.inputPeakDb[0].load(std::memory_order_relaxed),
        processor.inputPeakDb[1].load(std::memory_order_relaxed)) > -72.0f
        || juce::jmax(processor.outputPeakDb[0].load(std::memory_order_relaxed),
            processor.outputPeakDb[1].load(std::memory_order_relaxed)) > -72.0f;
    followLamp(shownCompLamp, processing && signalPresent && readValue(processor.parameters, "compOn") > 0.5f
        ? juce::jlimit(0.0f, 1.0f, processor.reductionDb.load(std::memory_order_relaxed) / 6.0f) : 0.0f);
    followLamp(shownImageLamp, processing && signalPresent ? processor.imageActivity.load(std::memory_order_relaxed) : 0.0f);
    const bool autoRelease = readValue(processor.parameters, "limiterAutoRelease") > 0.5f;
    if (autoRelease != limiterReleaseShowsAuto)
    {
        limiterReleaseShowsAuto = autoRelease;
        limiterRelease.textFromValueFunction = [autoRelease](double value)
        {
            return autoRelease ? juce::String("Auto") : milliseconds(value);
        };
        limiterRelease.updateText();
    }
    followLamp(shownLimiterLamp, processing && signalPresent && readValue(processor.parameters, "limiterOn") > 0.5f
        && limiterGr < -0.12f
        ? juce::jlimit(0.0f, 1.0f, -limiterGr / 6.0f) : 0.0f);

    // The reference loads on a background thread; follow its result here.
    if (const int generation = processor.referenceGeneration(); generation != shownReferenceGeneration)
    {
        shownReferenceGeneration = generation;
        const auto name = processor.getReferenceName();
        referenceButton.setTooltip(processor.hasReference() && name.isNotEmpty()
            ? "Referenz: " + name
            : "Load a reference master. The gold curve follows the live loudness so the tone can be compared.");
        layoutInterface();
    }

    // The canvas holds every control and the EQ graph, so one repaint covers the whole editor.
    if (canvas != nullptr)
        canvas->repaint();
}

void M4NUMasterChannelAudioProcessorEditor::drawFrame(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title) const
{
    auto bounds = area.toFloat();
    juce::ColourGradient face(steel, bounds.getX(), bounds.getY(),
        panel, bounds.getX(), bounds.getBottom(), false);
    g.setGradientFill(face);
    g.fillRoundedRectangle(bounds, 6.0f);
    g.setColour(stroke);
    g.drawRoundedRectangle(bounds.reduced(0.5f), 6.0f, 1.0f);
    g.setColour(dim);
    g.setFont(font(10.0f, true));
    if (title.isNotEmpty())
    {
        auto titleArea = bounds.reduced(12.0f, 7.0f).removeFromTop(14.0f);
        drawTracked(g, title, titleArea, 1.2f);
    }
}

void M4NUMasterChannelAudioProcessorEditor::drawMeter(juce::Graphics& g, juce::Rectangle<int> area,
    float leftDb, float rightDb, float leftRms, float rightRms, float leftHold, float rightHold, float floorDb, bool scaleOnRight) const
{
    auto scale = scaleOnRight
        ? juce::Rectangle<int>(area.getRight() + 2, area.getY(), 26, area.getHeight())
        : juce::Rectangle<int>(area.getX() - 28, area.getY(), 26, area.getHeight());
    g.setFont(font(8.0f));
    const float scaleStep = area.getHeight() < 130 ? 12.0f : 6.0f;
    for (float db = 0.0f; db >= floorDb; db -= scaleStep)
    {
        const float level = juce::jlimit(0.0f, 1.0f, (db - floorDb) / -floorDb);
        const float y = (float) area.getBottom() - level * (float) area.getHeight();
        const int labelY = juce::jlimit(area.getY(), area.getBottom() - 10, juce::roundToInt(y) - 5);
        g.setColour(db >= -1.0f ? meterRed : (db >= -12.0f ? meterAmber : dim));
        g.drawText(juce::String(juce::roundToInt(db)), scale.withY(labelY).withHeight(10),
            scaleOnRight ? juce::Justification::centredLeft : juce::Justification::centredRight, false);
    }

    auto drawBar = [&](juce::Rectangle<int> bar, float db, float rmsDb, float holdDb)
    {
        auto well = bar.toFloat().reduced(2.0f, 0.0f);
        g.setColour(juce::Colour(0xff050506));
        g.fillRoundedRectangle(well, 3.0f);

        const float level = juce::jlimit(0.0f, 1.0f, (db - floorDb) / -floorDb);
        const float rmsLevel = juce::jlimit(0.0f, 1.0f, (rmsDb - floorDb) / -floorDb);
        if (rmsLevel > 0.001f)
        {
            const float rmsTop = well.getBottom() - rmsLevel * well.getHeight();
            g.setColour(meterColour(rmsDb).withAlpha(0.38f));
            g.fillRoundedRectangle(well.getX() + 3.0f, rmsTop, juce::jmax(1.0f, well.getWidth() - 6.0f), well.getBottom() - rmsTop, 2.0f);
        }

        constexpr int segments = 28;
        constexpr float gap = 1.2f;
        const float segmentHeight = (well.getHeight() - gap * (float) (segments - 1)) / (float) segments;
        const float fillTop = well.getBottom() - level * well.getHeight();

        for (int segment = 0; segment < segments; ++segment)
        {
            const float y = well.getBottom() - (float) (segment + 1) * segmentHeight - (float) segment * gap;
            juce::Rectangle<float> piece(well.getX() + 1.5f, y, juce::jmax(1.0f, well.getWidth() - 3.0f), juce::jmax(1.0f, segmentHeight));
            const bool lit = piece.getBottom() > fillTop + 0.4f && level > 0.001f;
            if (lit)
            {
                const float segmentDb = floorDb + ((float) segment + 0.5f) / (float) segments * -floorDb;
                g.setColour(meterColour(segmentDb));
            }
            else
            {
                g.setColour(juce::Colour(0xff121214).withAlpha(0.45f));
            }
            g.fillRoundedRectangle(piece, 1.0f);
        }

        if (rmsLevel > 0.001f)
        {
            const float rmsY = juce::jlimit(well.getY() + 1.0f, well.getBottom() - 2.0f, well.getBottom() - rmsLevel * well.getHeight());
            g.setColour(juce::Colours::white.withAlpha(0.9f));
            g.fillRect(well.getX() + 1.0f, rmsY, juce::jmax(1.0f, well.getWidth() - 2.0f), 1.6f);
        }

        if (level > 0.001f)
        {
            g.setColour(meterColour(db));
            g.fillRect(well.getX() + 1.5f, juce::jlimit(well.getY(), well.getBottom() - 2.0f, fillTop), juce::jmax(1.0f, well.getWidth() - 3.0f), 2.0f);
        }
        const float holdLevel = juce::jlimit(0.0f, 1.0f, (holdDb - floorDb) / -floorDb);
        if (holdLevel > 0.001f)
        {
            const float holdY = juce::jlimit(well.getY() + 1.0f, well.getBottom() - 2.0f, well.getBottom() - holdLevel * well.getHeight());
            g.setColour(meterColour(holdDb));
            g.fillRect(well.getX() + 1.0f, holdY, juce::jmax(1.0f, well.getWidth() - 2.0f), 1.4f);
        }

        g.setColour(juce::Colours::white.withAlpha(0.22f));
        g.drawRoundedRectangle(well, 3.0f, 1.0f);
    };

    const int gap = 8;
    const int barWidth = juce::jmax(8, (area.getWidth() - gap) / 2);
    auto left = juce::Rectangle<int>(area.getX(), area.getY(), barWidth, area.getHeight());
    auto right = juce::Rectangle<int>(area.getRight() - barWidth, area.getY(), barWidth, area.getHeight());
    drawBar(left, leftDb, leftRms, leftHold);
    drawBar(right, rightDb, rightRms, rightHold);

    g.setColour(dim);
    g.setFont(font(8.0f, true));
    g.drawText("L", left.getX(), left.getY() - 13, left.getWidth(), 11, juce::Justification::centred, false);
    g.drawText("R", right.getX(), right.getY() - 13, right.getWidth(), 11, juce::Justification::centred, false);
}

void M4NUMasterChannelAudioProcessorEditor::drawCorrelation(juce::Graphics& g, juce::Rectangle<int> area, float correlation, float peakDb, bool alignRight) const
{
    juce::ignoreUnused(alignRight);
    const bool live = peakDb > -54.0f;
    const float value = juce::jlimit(-1.0f, 1.0f, correlation);
    juce::String meaning = "NO SIGNAL";
    if (live)
    {
        if (value >= 0.90f) meaning = "MONO";
        else if (value >= 0.35f) meaning = "STEREO";
        else if (value >= 0.0f) meaning = "WIDE";
        else meaning = "PHASE";
    }

    g.setColour(dim);
    g.setFont(font(8.0f, true));
    g.drawText("L/R PHASE", area.removeFromTop(12), juce::Justification::centred, false);

    auto scale = area.removeFromTop(11);
    g.setFont(font(8.0f));
    g.setColour(dim);
    g.drawText("-1", scale.removeFromLeft(18), juce::Justification::centredLeft, false);
    g.drawText("+1", scale.removeFromRight(18), juce::Justification::centredRight, false);
    g.drawText("0", scale, juce::Justification::centred, false);

    auto bar = area.removeFromTop(8).reduced(0, 1);
    g.setColour(inset);
    g.fillRoundedRectangle(bar.toFloat(), 2.0f);
    const float zeroX = (float) bar.getCentreX();
    g.setColour(stroke);
    g.drawVerticalLine(juce::roundToInt(zeroX), (float) bar.getY(), (float) bar.getBottom());
    if (live)
    {
        const float x = juce::jmap(value, -1.0f, 1.0f, (float) bar.getX(), (float) bar.getRight());
        g.setColour(value < 0.0f ? meterAmber : accent);
        g.fillRect(juce::Rectangle<float>(std::min(zeroX, x), (float) bar.getY() + 1.0f, std::abs(x - zeroX), (float) bar.getHeight() - 2.0f));
        g.setColour(value < 0.0f ? meterAmber : accentBright);
        g.fillRect(x - 1.0f, (float) bar.getY(), 2.0f, (float) bar.getHeight());
    }

    g.setColour(live ? text : dim);
    g.setFont(font(10.0f, true));
    const juce::String reading = live ? ((value >= 0.0f ? "+" : "") + juce::String(value, 2) + "  " + meaning) : meaning;
    g.drawText(reading, area, juce::Justification::centred, false);
}

void M4NUMasterChannelAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::black);
}

void M4NUMasterChannelAudioProcessorEditor::paintInterface(juce::Graphics& g)
{
    const auto view = canvas != nullptr ? canvas->getLocalBounds() : getLocalBounds();
    juce::ColourGradient chassis(steel, 0.0f, 0.0f, bg, 0.0f, (float) view.getHeight(), false);
    g.setGradientFill(chassis);
    g.fillAll();
    auto outer = view.toFloat().reduced(6.0f);
    g.setColour(panel);
    g.fillRoundedRectangle(outer, 8.0f);
    g.setColour(stroke);
    g.drawRoundedRectangle(outer, 8.0f, 1.0f);
    g.setColour(silver.withAlpha(0.18f));
    g.fillRect((float) headerArea.getX(), (float) headerArea.getBottom() - 1.0f, (float) headerArea.getWidth(), 1.0f);

    if (brandLogo.isValid())
    {
        const float logoAspect = (float) brandLogo.getWidth() / (float) juce::jmax(1, brandLogo.getHeight());
        const int logoH = juce::jmin(headerArea.getHeight() - 6, 60);
        const int logoW = juce::jmin(inputArea.getWidth() - 8, juce::roundToInt((float) logoH * logoAspect));
        const int logoX = inputArea.getCentreX() - logoW / 2;
        const int logoY = headerArea.getCentreY() - logoH / 2;
        g.setOpacity(1.0f);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(brandLogo, logoX, logoY, logoW, logoH, 0, 0, brandLogo.getWidth(), brandLogo.getHeight());
    }
    else
    {
        const auto brandFont = font(38.0f, true);
        const float brandWidth = juce::GlyphArrangement::getStringWidth(brandFont, "M4NU");
        const int brandX = inputArea.getCentreX() - juce::roundToInt(brandWidth * 0.5f);
        const int brandW = juce::roundToInt(brandWidth) + 2;
        g.setFont(brandFont);
        g.setColour(text);
        g.drawText("M4NU", brandX, headerArea.getY(), brandW, headerArea.getHeight(), juce::Justification::centredLeft, false);
    }
    const auto titleFont = font(15.0f, true);
    const juce::String title = "MASTER CHANNEL";
    float titleWidth = 0.0f;
    for (auto character : title)
        titleWidth += juce::GlyphArrangement::getStringWidth(titleFont, juce::String::charToString(character)) + 2.4f;
    titleWidth -= 2.4f;
    const auto subtitleFont = font(9.0f, true);
    const juce::String subtitle = "PROFESSIONAL MASTERING SYSTEM";
    float subtitleWidth = 0.0f;
    for (auto character : subtitle)
        subtitleWidth += juce::GlyphArrangement::getStringWidth(subtitleFont, juce::String::charToString(character)) + 1.3f;
    subtitleWidth -= 1.3f;
    const float titleLeft = (float) inputArea.getRight() + 8.0f;
    const float titleRight = (float) slotA.getX() - 8.0f;
    const float blockWidth = juce::jmax(titleWidth, subtitleWidth);
    const float titleX = titleLeft + juce::jmax(0.0f, (titleRight - titleLeft - blockWidth) * 0.5f);
    g.setColour(silver);
    g.setFont(titleFont);
    drawTracked(g, title, juce::Rectangle<float>(titleX + (blockWidth - titleWidth) * 0.5f, (float) headerArea.getY() + 16.0f, titleWidth + 4.0f, 18.0f), 2.4f);
    g.setColour(accent);
    g.setFont(subtitleFont);
    drawTracked(g, subtitle, juce::Rectangle<float>(titleX + (blockWidth - subtitleWidth) * 0.5f, (float) headerArea.getY() + 36.0f, subtitleWidth + 4.0f, 12.0f), 1.3f);
    g.setColour(dim);
    g.setFont(font(11.0f));

    drawFrame(g, inputArea, "INPUT");
    drawFrame(g, outputArea, "OUTPUT");
    drawFrame(g, eqArea, "EQ");
    drawFrame(g, compArea, "COMP");
    drawFrame(g, satArea, "SAT");
    drawFrame(g, imageArea, "IMAGE");
    drawFrame(g, limArea, {});
    auto drawLampAt = [&](float cx, float cy, float level, juce::Colour lit)
    {
        const float glow = juce::jlimit(0.0f, 1.0f, level);
        g.setColour(glow > 0.02f ? lit.interpolatedWith(accentBright, 0.15f * glow) : gunmetal);
        g.fillEllipse(cx - 4.0f, cy - 4.0f, 8.0f, 8.0f);
        g.setColour(glow > 0.02f ? lit : stroke);
        g.drawEllipse(cx - 4.0f, cy - 4.0f, 8.0f, 8.0f, 1.0f);
    };
    auto drawLamp = [&](juce::Rectangle<int> area, float level)
    {
        drawLampAt((float) area.getRight() - 58.0f, (float) area.getY() + 14.0f, level, accent);
    };
    drawLamp(compArea, shownCompLamp);
    drawLamp(imageArea, shownImageLamp);
    drawLamp(limArea, shownLimiterLamp);

    g.setColour(dim);
    g.setFont(font(10.0f, true));
    g.drawText("STEREO", inputArea.getRight() - 92, inputArea.getY() + 8, 78, 16, juce::Justification::centredRight, false);
    const int monitorMode = juce::roundToInt(readValue(processor.parameters, "monitorMode"));
    g.drawText(monitorModeName(monitorMode), outputArea.getRight() - 92, outputArea.getY() + 8, 78, 16, juce::Justification::centredRight, false);

    drawMeter(g, inputMeterArea, shownInput[0], shownInput[1], shownInputRms[0], shownInputRms[1], holdInput[0], holdInput[1], -60.0f, false);
    drawMeter(g, outputMeterArea, shownOutput[0], shownOutput[1], shownOutputRms[0], shownOutputRms[1], holdOutput[0], holdOutput[1], -60.0f, true);
    drawCorrelation(g, inputCorrArea, shownInputCorrelation, juce::jmax(shownInput[0], shownInput[1]), false);
    drawCorrelation(g, outputCorrArea, shownOutputCorrelation, juce::jmax(shownOutput[0], shownOutput[1]), true);

    auto drawPeaks = [&](juce::Rectangle<int> area, float leftDb, float rightDb)
    {
        if (area.isEmpty())
            return;
        g.setColour(text);
        g.setFont(font(9.0f, true));
        const int gap = 8;
        const int barWidth = juce::jmax(8, (area.getWidth() - gap) / 2);
        g.drawText(plainDb(leftDb), area.getX(), area.getY(), barWidth, area.getHeight(), juce::Justification::centred, false);
        g.drawText(plainDb(rightDb), area.getRight() - barWidth, area.getY(), barWidth, area.getHeight(), juce::Justification::centred, false);
    };
    drawPeaks(inputReadoutArea, holdInput[0], holdInput[1]);
    drawPeaks(outputReadoutArea, holdOutput[0], holdOutput[1]);

    auto drawLoudness = [&](juce::Rectangle<int> area, float lufs, float truePeak)
    {
        if (area.isEmpty())
            return;
        g.setColour(dim);
        g.setFont(font(8.0f, true));
        g.drawText("LUFS-S  " + juce::String(lufs, 1), area.getX(), area.getY(), area.getWidth(), 13, juce::Justification::centred, false);
        g.setColour(text);
        g.setFont(font(9.0f, true));
        g.drawText("dBTP  " + juce::String(truePeak, 1), area.getX(), area.getY() + 13, area.getWidth(), 13, juce::Justification::centred, false);
    };
    drawLoudness(inputLoudnessArea, shownInputLufsS, shownInputTruePeak);
    drawLoudness(outputLoudnessArea, shownOutputLufsS, shownOutputTruePeak);
    drawMasterLimiter(g, limiterStripArea);
    const int loudnessTarget = juce::roundToInt(readValue(processor.parameters, "loudnessTarget"));
    const float targetLufs = loudnessTarget == 1 ? -14.0f : (loudnessTarget == 2 ? -16.0f : (loudnessTarget == 3 ? -9.0f : 0.0f));
    if (loudnessTarget > 0 && ! outputLoudnessArea.isEmpty())
    {
        const bool live = shownOutputLufsS > -69.0f;
        const float deltaLufs = shownOutputLufsS - targetLufs;
        g.setColour(live && std::abs(deltaLufs) <= 1.0f ? accent : text);
        g.setFont(font(8.0f, true));
        const juce::String deltaText = live
            ? ("ZIEL " + juce::String(targetLufs, 0) + "  " + (deltaLufs >= 0.0f ? "+" : "") + juce::String(deltaLufs, 1))
            : ("ZIEL " + juce::String(targetLufs, 0));
        g.drawText(deltaText, outputLoudnessArea.getX(), outputLoudnessArea.getBottom() - 11, outputLoudnessArea.getWidth(), 11,
            juce::Justification::centred, false);
    }

    auto knobCaption = [&](juce::Slider& slider)
    {
        if (!slider.isVisible() || slider.getName().isEmpty())
            return;
        auto bounds = slider.getBounds();
        const bool limiterKnob = &slider == &limiterCeiling || &slider == &limiterAttack
            || &slider == &limiterRelease || &slider == &limiterLink;
        const bool compactKnob = &slider == &compSc || &slider == &imageLowWidth || &slider == &imageMidWidth
            || &slider == &imageHighWidth || &slider == &imageLowXover || &slider == &imageHighXover
            || &slider == &clipTransient || &slider == &clipSustain || &slider == &clipDrive
            || &slider == &clipMix || &slider == &clipKnee;
        const int captionWidth = limiterKnob ? juce::jmax(bounds.getWidth() + 8, 52)
            : juce::jmax(bounds.getWidth() + (compactKnob ? 8 : 16), compactKnob ? 48 : 64);
        const int captionX = bounds.getCentreX() - captionWidth / 2;
        g.setColour(dim);
        g.setFont(font(9.0f, true));
        g.drawText(slider.getName(), captionX, bounds.getY() - 14, captionWidth, 12, juce::Justification::centred, false);
        const int boxW = limiterKnob ? 52 : (compactKnob ? 46 : 54);
        auto valueBox = juce::Rectangle<int>(bounds.getCentreX() - boxW / 2, bounds.getBottom() + 3, boxW, 15);
        g.setColour(inset);
        g.fillRoundedRectangle(valueBox.toFloat(), 2.0f);
        g.setColour(stroke);
        g.drawRoundedRectangle(valueBox.toFloat(), 2.0f, 1.0f);
        g.setColour(text);
        g.setFont(font(9.0f, true));
        g.drawText(slider.getTextFromValue(slider.getValue()), valueBox, juce::Justification::centred, false);
    };
    for (auto* knob : { &compThreshold, &compRatio, &compAttack, &compRelease, &compKnee, &compParallel, &compRmsBlend, &compMakeup, &compAutoMakeup, &compSc,
            &satDrive, &satMode, &satTone, &satMix, &imageWidth, &imageBass, &imageFreq, &imageBalance,
            &imageLowWidth, &imageMidWidth, &imageHighWidth, &imageLowXover, &imageHighXover,
            &limiterCeiling, &limiterAttack, &limiterRelease, &limiterLink, &clipTransient, &clipSustain, &clipDrive, &clipMix, &clipKnee })
        knobCaption(*knob);

    for (int band = 0; band < EqResponse::bandCount; ++band)
    {
        const bool on = eqBandOn[(size_t) band].getToggleState();
        auto column = eqBandArea[(size_t) band].toFloat();
        g.setColour(steel.withAlpha(on ? 0.55f : 0.22f));
        g.fillRoundedRectangle(column.reduced(2.0f, 1.0f), 4.0f);
        g.setColour(on ? accent.withAlpha(0.7f) : gunmetal);
        g.fillRoundedRectangle(column.getX() + 8.0f, column.getY() + 3.0f, column.getWidth() - 16.0f, 1.4f, 0.7f);
        if (band != 0 && band != 5)
        {
            g.setColour(on ? silver : dim);
            g.setFont(font(10.0f, true));
            g.drawText("BELL", juce::roundToInt(column.getX()) + 8, juce::roundToInt(column.getY()) + 4,
                juce::roundToInt(column.getWidth()) - 78, 16, juce::Justification::centredLeft, false);
        }
        auto paintEq = [&](juce::Slider& slider)
        {
            if (!slider.isVisible() || slider.getName().isEmpty())
                return;
            auto bounds = slider.getBounds();
            g.setColour(on ? silver : dim);
            g.setFont(font(10.0f, true));
            g.drawText(slider.getName(), bounds.getX() - 6, bounds.getY() - 14, bounds.getWidth() + 12, 13, juce::Justification::centred, false);
            g.setColour(on ? text : dim);
            g.setFont(font(10.0f, true));
            g.drawText(slider.getTextFromValue(slider.getValue()), bounds.getX() - 8, bounds.getBottom() + 2, bounds.getWidth() + 16, 14, juce::Justification::centred, false);
        };
        paintEq(eqFreq[(size_t) band]);
        paintEq(eqGain[(size_t) band]);
        paintEq(eqQ[(size_t) band]);
    }

    auto faderLabel = [&](const juce::Slider& slider, const juce::String& name)
    {
        if (!slider.isVisible())
            return;
        g.setColour(dim);
        g.setFont(font(10.0f, true));
        g.drawText(name, slider.getX() - 10, slider.getBottom() + 3, slider.getWidth() + 20, 12, juce::Justification::centred, false);
        g.setColour(text);
        g.setFont(font(11.0f, true));
        g.drawText(signedDb(slider.getValue()), slider.getX() - 18, slider.getBottom() + 15, slider.getWidth() + 36, 13, juce::Justification::centred, false);
    };
    if (inputLink.getToggleState())
        faderLabel(inputGain, "IN");
    else
    {
        faderLabel(inputGain, "L");
        faderLabel(inputGainRight, "R");
    }
    if (outputLink.getToggleState())
        faderLabel(outputLevel, "OUT");
    else
    {
        faderLabel(outputLevel, "L");
        faderLabel(outputGainRight, "R");
    }

    g.setColour(dim);
    g.setFont(font(11.0f, true));
    const double sampleRate = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : processor.preparedSampleRate();
    const juce::String rate = sampleRate > 0.0 ? juce::String(sampleRate / 1000.0, 1) + " kHz" : "-";
    const int ditherMode = juce::roundToInt(readValue(processor.parameters, "ditherMode"));
    const juce::String ditherText = ditherMode <= 0 ? "32-float"
        : (ditherMode == 1 ? "16-bit" : (ditherMode == 2 ? "24-bit" : (ditherMode == 3 ? "16-bit NS" : "24-bit NS")));
    const int latencySamples = processor.getLatencySamples();
    const juce::String latencyText = sampleRate > 0.0
        ? juce::String(latencySamples) + " smp " + juce::String(1000.0 * (double) latencySamples / sampleRate, 1) + " ms"
        : juce::String(latencySamples) + " smp";
    g.drawText(rate + "  " + ditherText + "  " + latencyText + "  " + juce::String(JucePlugin_VersionString),
        footerArea.withTrimmedLeft(118).reduced(8, 0), juce::Justification::centredLeft, false);
    g.setColour(text);
    g.setFont(font(10.0f, true));
    const juce::String loudnessLine = "M " + juce::String(shownOutputLufsM, 1) + "  S " + juce::String(shownOutputLufsS, 1)
            + "  I " + juce::String(shownOutputLufsI, 1) + "  LRA " + juce::String(shownOutputLra, 1)
            + "  TP " + juce::String(shownOutputTruePeak, 1);
    g.drawText(loudnessLine, footerArea.withTrimmedLeft(390).withTrimmedRight(370), juce::Justification::centred, false);
    const bool delta = readValue(processor.parameters, "compareDelta") > 0.5f;
    const bool match = readValue(processor.parameters, "compareMatch") > 0.5f;
    const bool bypassed = readValue(processor.parameters, "globalBypass") > 0.5f;
    const juce::String status = delta ? "DELTA" : (match ? "MATCH" : (bypassed ? "BYPASS" : "PROCESSING"));
    const bool processing = ! delta && ! bypassed;
    g.setColour(processing ? accent : stroke);
    g.fillEllipse((float) footerArea.getRight() - 118.0f, (float) footerArea.getCentreY() - 4.0f, 8.0f, 8.0f);
    g.setColour(processing ? text : dim);
    g.drawText(status, footerArea.getRight() - 104, footerArea.getY(), 96, footerArea.getHeight(), juce::Justification::centredLeft, false);
}

void M4NUMasterChannelAudioProcessorEditor::resized()
{
    if (canvas == nullptr)
        return;
    processor.editorWidth.store(getWidth());
    const float scale = (float) getWidth() / (float) designWidth;
    canvas->setTransform(juce::AffineTransform::scale(scale));
    canvas->setBounds(0, 0, designWidth, designHeight);
    layoutInterface();
}

void M4NUMasterChannelAudioProcessorEditor::layoutInterface()
{
    if (canvas == nullptr)
        return;
    auto bounds = canvas->getLocalBounds().reduced(14);
    headerArea = bounds.removeFromTop(68);
    footerArea = bounds.removeFromBottom(28);
    bounds.removeFromTop(8);
    inputArea = bounds.removeFromLeft(juce::roundToInt(bounds.getWidth() * 0.155f));
    outputArea = bounds.removeFromRight(inputArea.getWidth());
    bounds.removeFromLeft(8);
    bounds.removeFromRight(8);
    constexpr int moduleRowHeight = 172;
    eqArea = bounds.removeFromTop(juce::jmax(220, bounds.getHeight() - 8 - moduleRowHeight));
    bounds.removeFromTop(8);
    const int moduleWidth = bounds.getWidth() / 4;
    compArea = bounds.removeFromLeft(moduleWidth).reduced(3, 0);
    satArea = bounds.removeFromLeft(moduleWidth).reduced(3, 0);
    imageArea = bounds.removeFromLeft(moduleWidth).reduced(3, 0);
    limArea = bounds.reduced(3, 0);

    presetBox.setBounds(headerArea.getRight() - 176, headerArea.getCentreY() - 14, 164, 28);
    deletePresetButton.setBounds(presetBox.getX() - 40, headerArea.getCentreY() - 11, 36, 22);
    savePresetButton.setBounds(deletePresetButton.getX() - 46, headerArea.getCentreY() - 11, 42, 22);
    ditherBox.setBounds(footerArea.getRight() - 248, footerArea.getY() + 3, 118, 22);
    loudnessBox.setBounds(footerArea.getRight() - 368, footerArea.getY() + 3, 112, 22);
    monitorBox.setBounds(footerArea.getX() + 10, footerArea.getY() + 3, 100, 22);
    int compareX = savePresetButton.getX() - 6;
    auto placeCompare = [&](juce::Button& button, int width)
    {
        compareX -= width;
        button.setBounds(compareX, headerArea.getCentreY() - 11, width, 22);
        compareX -= 4;
    };
    placeCompare(redoButton, 46);
    placeCompare(undoButton, 46);
    placeCompare(deltaButton, 54);
    placeCompare(matchButton, 58);
    placeCompare(bypassButton, 40);
    placeCompare(slotB, 28);
    placeCompare(slotA, 28);

    auto layoutStrip = [](juce::Rectangle<int> area, juce::Rectangle<int>& meter, juce::Rectangle<int>& readout,
        juce::Rectangle<int>& correlation, juce::Rectangle<int>& loudness, juce::Rectangle<int>& faderArea,
        juce::Button& link, juce::Slider& gain, juce::Slider& gainRight, bool scaleOnRight)
    {
        auto body = area.reduced(12, 38);
        constexpr int scaleW = 28;
        body.removeFromLeft(scaleW);
        body.removeFromRight(scaleW);
        juce::ignoreUnused(scaleOnRight);

        const int meterHeight = juce::jlimit(160, 176, body.getHeight() * 37 / 100);
        meter = body.removeFromTop(meterHeight);
        body.removeFromTop(3);
        readout = body.removeFromTop(14);
        body.removeFromTop(6);
        link.setBounds(body.removeFromTop(24));
        body.removeFromTop(8);
        correlation = body.removeFromTop(44);
        body.removeFromTop(4);
        loudness = body.removeFromTop(28);

        faderArea = body;
        faderArea.setTop(loudness.getBottom() + 8);
        faderArea.setBottom(area.getBottom() - 10);
        auto faderBody = faderArea;
        faderBody.removeFromBottom(28);

        const int gap = 8;
        const int barWidth = juce::jmax(8, (meter.getWidth() - gap) / 2);
        auto leftBar = juce::Rectangle<int>(meter.getX(), meter.getY(), barWidth, meter.getHeight());
        auto rightBar = juce::Rectangle<int>(meter.getRight() - barWidth, meter.getY(), barWidth, meter.getHeight());

        if (link.getToggleState())
        {
            gain.setBounds(faderBody.withSizeKeepingCentre(22, faderBody.getHeight()));
            gain.setVisible(true);
            gainRight.setVisible(false);
        }
        else
        {
            gain.setBounds(leftBar.getCentreX() - 9, faderBody.getY(), 18, faderBody.getHeight());
            gainRight.setBounds(rightBar.getCentreX() - 9, faderBody.getY(), 18, faderBody.getHeight());
            gain.setVisible(true);
            gainRight.setVisible(true);
        }
    };
    layoutStrip(inputArea, inputMeterArea, inputReadoutArea, inputCorrArea, inputLoudnessArea, inputFaderArea, inputLink, inputGain, inputGainRight, false);
    layoutStrip(outputArea, outputMeterArea, outputReadoutArea, outputCorrArea, outputLoudnessArea, outputFaderArea, outputLink, outputLevel, outputGainRight, true);

    auto eqBody = eqArea.reduced(6, 4);
    auto eqTop = eqBody.removeFromTop(20);
    eqTop.removeFromLeft(28);
    eqOnButton.setBounds(eqTop.removeFromLeft(34).reduced(0, 1));
    eqTop.removeFromLeft(4);
    analyzerResButton.setBounds(eqTop.removeFromLeft(36).reduced(1, 1));
    eqTop.removeFromLeft(4);
    analyzerTiltButton.setBounds(eqTop.removeFromLeft(40).reduced(1, 1));
    eqTop.removeFromLeft(4);
    referenceButton.setBounds(eqTop.removeFromLeft(34).reduced(1, 0));
    clearReferenceButton.setVisible(processor.hasReference());
    if (processor.hasReference())
    {
        eqTop.removeFromLeft(2);
        clearReferenceButton.setBounds(eqTop.removeFromLeft(18));
    }
    eqTop.removeFromLeft(8);
    eqReadout.setJustificationType(juce::Justification::centredRight);
    eqReadout.setBounds(eqTop);
    limiterStripArea = eqBody.removeFromTop(46);
    eqBody.removeFromTop(4);
    const int bandStripHeight = juce::jlimit(96, 108, eqBody.getHeight() * 28 / 100);
    auto bandStrip = eqBody.removeFromBottom(bandStripHeight);
    eqBody.removeFromBottom(3);
    if (eqGraph != nullptr)
        eqGraph->setBounds(eqBody);

    const int columnWidth = bandStrip.getWidth() / 6;
    for (int band = 0; band < EqResponse::bandCount; ++band)
    {
        auto column = juce::Rectangle<int>(bandStrip.getX() + band * columnWidth, bandStrip.getY(), columnWidth, bandStrip.getHeight()).reduced(4, 0);
        eqBandArea[(size_t) band] = column;
        eqBandOn[(size_t) band].setBounds(column.getRight() - 36, column.getY() + 4, 32, 16);
        eqBandMode[(size_t) band].setBounds(column.getRight() - 68, column.getY() + 4, 28, 16);
        eqBandType[(size_t) band].setVisible(band == 0 || band == 5);
        eqBandType[(size_t) band].setBounds(column.getX() + 4, column.getY() + 3, juce::jmax(36, column.getWidth() - 76), 18);
        const int type = EqResponse::allowedType(band, juce::roundToInt(readValue(processor.parameters, bandParameterId(band, "Type"))));
        const bool threeKnobs = type == 0;
        const int eqKnob = threeKnobs ? juce::jlimit(30, 34, (column.getWidth() - 18) / 3) : 36;
        const int knobY = column.getBottom() - eqKnob - 16;
        eqGain[(size_t) band].setVisible(bandUsesGain(type));
        eqQ[(size_t) band].setVisible(bandUsesQ(type));
        if (threeKnobs)
        {
            const int gap = juce::jmax(6, (column.getWidth() - eqKnob * 3) / 4);
            const int trioWidth = eqKnob * 3 + gap * 2;
            const int left = column.getCentreX() - trioWidth / 2;
            eqFreq[(size_t) band].setBounds(left, knobY, eqKnob, eqKnob);
            eqGain[(size_t) band].setBounds(left + eqKnob + gap, knobY, eqKnob, eqKnob);
            eqQ[(size_t) band].setBounds(left + (eqKnob + gap) * 2, knobY, eqKnob, eqKnob);
        }
        else
        {
            const int gap = 18;
            const int pairWidth = eqKnob * 2 + gap;
            const int left = column.getCentreX() - pairWidth / 2;
            eqFreq[(size_t) band].setBounds(left, knobY, eqKnob, eqKnob);
            if (bandUsesGain(type))
                eqGain[(size_t) band].setBounds(left + eqKnob + gap, knobY, eqKnob, eqKnob);
            else
                eqQ[(size_t) band].setBounds(left + eqKnob + gap, knobY, eqKnob, eqKnob);
        }
    }

    auto compBody = compArea.reduced(10, 26);
    auto satBody = satArea.reduced(10, 26);
    auto imageBody = imageArea.reduced(10, 26);
    auto limBody = limArea.reduced(10, 26);
    limMeterArea = {};

    auto placeFour = [](juce::Rectangle<int> area, juce::Slider& a, juce::Slider& b, juce::Slider& c, juce::Slider& d)
    {
        const int cell = juce::jlimit(28, 38, juce::jmin(38, (area.getWidth() - 30) / 2));
        const int rowStep = cell + 30;
        const int top = area.getCentreY() - (cell + rowStep) / 2;
        const int left = area.getCentreX() - cell - 8;
        const int right = area.getCentreX() + 8;
        a.setBounds(left, top, cell, cell); b.setBounds(right, top, cell, cell);
        c.setBounds(left, top + rowStep, cell, cell); d.setBounds(right, top + rowStep, cell, cell);
    };
    auto show = [](std::initializer_list<juce::Slider*> sliders, bool visible)
    { for (auto* slider : sliders) if (slider != nullptr) slider->setVisible(visible); };

    show({ &compThreshold, &compRatio, &compAttack, &compRelease }, !compAdvanced);
    show({ &compKnee, &compParallel, &compRmsBlend, &compMakeup, &compAutoMakeup, &compSc }, compAdvanced);
    if (!compAdvanced) placeFour(compBody, compThreshold, compRatio, compAttack, compRelease);
    else
    {
        const int cell=juce::jlimit(25,34,juce::jmin(34,(compBody.getWidth()-24)/3)), step=cell+31;
        const int top=compBody.getCentreY()-(cell+step)/2;
        std::array<juce::Slider*,6> v{&compKnee,&compParallel,&compRmsBlend,&compMakeup,&compAutoMakeup,&compSc};
        for(size_t i=0;i<v.size();++i){int col=(int)(i%3),row=(int)(i/3);int x=compBody.getX()+(int)std::lround((col+0.5)*compBody.getWidth()/3.0);v[i]->setBounds(x-cell/2,top+row*step,cell,cell);}
    }

    show({ &satDrive, &satMode, &satTone, &satMix }, true);
    placeFour(satBody, satDrive, satMode, satTone, satMix);

    show({ &imageWidth, &imageBass, &imageFreq, &imageBalance }, !imageAdvanced);
    show({ &imageLowWidth, &imageMidWidth, &imageHighWidth, &imageLowXover, &imageHighXover }, imageAdvanced);
    if (!imageAdvanced) placeFour(imageBody, imageWidth, imageBass, imageFreq, imageBalance);
    else
    {
        // Match the Limiter advanced layout: three controls above, two centred below.
        const int cell = juce::jlimit(24, 31, juce::jmin(31, (imageBody.getWidth() - 24) / 3));
        const int gapX = juce::jmax(5, (imageBody.getWidth() - cell * 3) / 4);
        const int stepY = cell + 26;
        const int top = imageBody.getCentreY() - (cell + stepY) / 2;
        std::array<juce::Slider*, 5> imageKnobs { &imageLowWidth, &imageMidWidth, &imageHighWidth, &imageLowXover, &imageHighXover };
        for (size_t i = 0; i < imageKnobs.size(); ++i)
        {
            const int row = (int) (i / 3);
            const int col = (int) (i % 3);
            const int rowCount = row == 0 ? 3 : 2;
            const int rowWidth = rowCount * cell + (rowCount - 1) * gapX;
            const int left = imageBody.getCentreX() - rowWidth / 2;
            imageKnobs[i]->setBounds(left + col * (cell + gapX), top + row * stepY, cell, cell);
        }
    }

    // The compact face exposes the four limiter controls. SET swaps in the
    // clipper controls instead of stacking two cramped panels on top of each other.
    show({ &limiterCeiling, &limiterAttack, &limiterRelease, &limiterLink }, !limiterAdvanced);
    show({ &clipTransient, &clipSustain, &clipDrive, &clipMix, &clipKnee }, limiterAdvanced);
    if (!limiterAdvanced)
        placeFour(limBody, limiterCeiling, limiterAttack, limiterRelease, limiterLink);
    else
    {
        const int cell = juce::jlimit(24, 31, juce::jmin(31, (limBody.getWidth() - 24) / 3));
        const int gapX = juce::jmax(5, (limBody.getWidth() - cell * 3) / 4);
        const int stepY = cell + 26;
        const int top = limBody.getCentreY() - (cell + stepY) / 2;
        std::array<juce::Slider*, 5> clipKnobs { &clipTransient, &clipSustain, &clipDrive, &clipMix, &clipKnee };
        for (size_t i = 0; i < clipKnobs.size(); ++i)
        {
            const int row = (int) (i / 3);
            const int col = (int) (i % 3);
            const int rowCount = row == 0 ? 3 : 2;
            const int rowWidth = rowCount * cell + (rowCount - 1) * gapX;
            const int left = limBody.getCentreX() - rowWidth / 2;
            clipKnobs[i]->setBounds(left + col * (cell + gapX), top + row * stepY, cell, cell);
        }
    }
    limiterSetButton.setVisible(true);
    clipOnButton.setVisible(limiterAdvanced);
    compSetButton.setButtonText(compAdvanced ? "MAIN" : "SET");
    satSetButton.setButtonText(satAdvanced ? "MAIN" : "SET");
    imageSetButton.setButtonText(imageAdvanced ? "MAIN" : "SET");
    limiterSetButton.setButtonText(limiterAdvanced ? "MAIN" : "SET");

    compOnButton.setBounds(compArea.getRight() - 44, compArea.getY() + 6, 34, 18);
    compSetButton.setBounds(compArea.getX() + 10, compArea.getY() + 6, 46, 18);
    satOnButton.setBounds(satArea.getRight() - 44, satArea.getY() + 6, 34, 18);
    satSetButton.setBounds(satArea.getX() + 10, satArea.getY() + 6, 46, 18);
    imageOnButton.setBounds(imageArea.getRight() - 44, imageArea.getY() + 6, 34, 18);
    imageSetButton.setBounds(imageArea.getX() + 10, imageArea.getY() + 6, 46, 18);
    imageCorrProtectButton.setBounds(imageArea.getRight() - 94, imageArea.getY() + 6, 46, 18);
    imageCorrProtectButton.setVisible(imageAdvanced);
    // Keep all three limiter header controls on one shared baseline:
    // SET/MAIN on the left, CLIP centred, LIMITER ON on the right.
    const int limiterButtonY = limArea.getY() + 6;
    limiterSetButton.setBounds(limArea.getX() + 10, limiterButtonY, 46, 18);
    clipOnButton.setBounds(limArea.getCentreX() - 21, limiterButtonY, 42, 18);
    limiterOnButton.setBounds(limArea.getRight() - 44, limiterButtonY, 34, 18);
    clipOnButton.setVisible(limiterAdvanced);
}
