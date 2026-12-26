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

    // A click on the meters or their readouts starts the maxima over.
    void mouseMove(const juce::MouseEvent& event) override
    {
        setMouseCursor(owner.isOverMeters(event.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseUp(const juce::MouseEvent& event) override
    {
        if (owner.isOverMeters(event.getPosition()))
            owner.resetMaxima();
    }

private:
    M4NUMasterChannelAudioProcessorEditor& owner;
};

M4NUMasterChannelAudioProcessorEditor::M4NUMasterChannelAudioProcessorEditor(M4NUMasterChannelAudioProcessor& processorToUse)
    : juce::AudioProcessorEditor(processorToUse), processor(processorToUse)
{
    processor.editorOpen.store(true, std::memory_order_relaxed);
    lookAndFeel = std::make_unique<EditorLookAndFeel>();
    setLookAndFeel(lookAndFeel.get());
    originResetListener = std::make_unique<OriginResetListener>(*this);
    canvas = std::make_unique<Canvas>(*this);
    addAndMakeVisible(*canvas);
    canvas->setLookAndFeel(lookAndFeel.get());

    eqGraph = std::make_unique<EqGraph>(processor, eqReadout);
    canvas->addAndMakeVisible(*eqGraph);
    canvas->addAndMakeVisible(eqReadout);
    eqReadout.setInterceptsMouseClicks(false, false);
    eqReadout.setJustificationType(juce::Justification::centredRight);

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

    inputGainAttachment = addKnob(inputGain, "inputGain", {}, signedDb);
    inputGainRightAttachment = addKnob(inputGainRight, "inputGainRight", {}, signedDb);
    outputLevelAttachment = addKnob(outputLevel, "outputLevel", {}, signedDb);
    outputGainRightAttachment = addKnob(outputGainRight, "outputGainRight", {}, signedDb);
    configureFader(inputGain);
    configureFader(inputGainRight);
    configureFader(outputLevel);
    configureFader(outputGainRight);

    compThresholdAttachment = addKnob(compThreshold, "compThreshold", "Threshold", signedDb);
    compRatioAttachment = addKnob(compRatio, "compRatio", "Ratio", ratioText);
    compAttackAttachment = addKnob(compAttack, "compAttack", "Attack", milliseconds);
    compReleaseAttachment = addKnob(compRelease, "compRelease", "Release", milliseconds);
    compKneeAttachment = addKnob(compKnee, "compKnee", "Knee", [](double v) { return juce::String(v, 1) + " dB"; });
    compParallelAttachment = addKnob(compParallel, "compParallel", "Parallel", percent);
    compRmsBlendAttachment = addKnob(compRmsBlend, "compRmsBlend", "RMS-Anteil", percent);
    compMakeupAttachment = addKnob(compMakeup, "compMakeup", "Makeup", [](double v) { return juce::String(v, 1) + " dB"; });
    compAutoMakeupAttachment = addKnob(compAutoMakeup, "compAutoMakeup", "Auto Makeup", percent);
    compScAttachment = addKnob(compSc, "compScFreq", "Sidechain HP", hertz);
    compSc.setTooltip("Compressor sidechain high-pass. 20 Hz leaves the detector full-band. Higher values keep bass from driving the gain reduction.");
    satDriveAttachment = addKnob(satDrive, "satDrive", "Drive", signedDb);
    satModeAttachment = addKnob(satMode, "satType", "Typ", [](double value)
    {
        const int mode = juce::jlimit(0, 2, juce::roundToInt(value));
        if (mode == 0) return juce::String("Tube");
        if (mode == 2) return juce::String("Transistor");
        return juce::String("Tape");
    });
    satToneAttachment = addKnob(satTone, "satTone", utf8("H\xc3\xb6hen"), hertz);
    satMixAttachment = addKnob(satMix, "satMix", "Mix", percent);
    limiterCeilingAttachment = addKnob(limiterCeiling, "limiterCeiling", "Ceiling",
        [](double value) { return juce::String(value, 1) + " dB"; });
    limiterAttackAttachment = addKnob(limiterAttack, "limiterAttack", "Attack", milliseconds);
    limiterReleaseAttachment = addKnob(limiterRelease, "limiterRelease", "Release", milliseconds);
    limiterLinkAttachment = addKnob(limiterLink, "limiterLink", "Link", percent);
    clipTransientAttachment = addKnob(clipTransient, "clipTransient", "Transienten", percent);
    clipSustainAttachment = addKnob(clipSustain, "clipSustain", "Sustain", percent);
    clipDriveAttachment = addKnob(clipDrive, "clipDrive", "Drive", [](double value) { return juce::String(value, 1) + " dB"; });
    clipMixAttachment = addKnob(clipMix, "clipMix", "Mix", percent);
    clipKneeAttachment = addKnob(clipKnee, "clipKnee", "Knee", [](double value) { return juce::String(value * 100.0, 0) + " %"; });
    clipKnee.setTooltip("ADAA clipper knee softness. Higher values round the transition around the ceiling.");
    clipMix.setTooltip("Latency-aligned dry/wet blend inside the 16x oversampled clipper path.");
    clipDrive.setTooltip("Clipper drive. Pushes the signal into the clipper. The clipper then takes more of each peak and leaves less for the limiter.");
    imageWidthAttachment = addKnob(imageWidth, "imageWidth", "Breite", percent);
    imageBassAttachment = addKnob(imageBass, "imageBass", "Bass Mono", percent);
    imageFreqAttachment = addKnob(imageFreq, "imageFreq", "Xover", hertz);
    imageBalanceAttachment = addKnob(imageBalance, "imageBalance", "Balance", signedDb);
    imageLowWidthAttachment = addKnob(imageLowWidth, "imageLowWidth", "Tiefen", percent);
    imageMidWidthAttachment = addKnob(imageMidWidth, "imageMidWidth", "Mitten", percent);
    imageHighWidthAttachment = addKnob(imageHighWidth, "imageHighWidth", utf8("H\xc3\xb6hen"), percent);
    imageLowXoverAttachment = addKnob(imageLowXover, "imageLowXover", "Trennung tief", hertz);
    imageHighXoverAttachment = addKnob(imageHighXover, "imageHighXover", "Trennung hoch", hertz);
    imageWidth.setTooltip("Stereo width. 100% leaves the image unchanged.");
    imageBass.setTooltip("Bass mono. Pulls the side signal below the crossover toward the centre.");
    imageFreq.setTooltip("Bass crossover. Frequencies below this stay centred when bass mono is raised.");
    imageBalance.setTooltip("Balance. Positive values favour the right channel.");
    imageLowWidth.setTooltip("Stereo width of the low band, below the low crossover.");
    imageMidWidth.setTooltip("Stereo width of the mid band, between the two crossovers.");
    imageHighWidth.setTooltip("Stereo width of the high band, above the high crossover.");
    imageLowXover.setTooltip("Crossover between the low and mid width bands (LR4).");
    imageHighXover.setTooltip("Crossover between the mid and high width bands (LR4), at least 1.5x the low crossover.");
    limiterRelease.setTooltip("Limiter release. Auto follows the programme. Moving this knob switches to a manual time.");
    limiterRelease.onDragStart = [this]
    {
        setParameter("limiterAutoRelease", 0.0f);
    };

    auto qText = [](double value) { return juce::String(value, 2); };
    for (int band = 0; band < EqResponse::bandCount; ++band)
    {
        eqFreqAttachment[(size_t) band] = addKnob(eqFreq[(size_t) band], bandParameterId(band, "Freq"), {}, hertz);
        eqGainAttachment[(size_t) band] = addKnob(eqGain[(size_t) band], bandParameterId(band, "Gain"), {}, signedDb);
        eqQAttachment[(size_t) band] = addKnob(eqQ[(size_t) band], bandParameterId(band, "Q"), {}, qText);
        eqQ[(size_t) band].setVisible(true);
        for (auto* slider : { &eqFreq[(size_t) band], &eqGain[(size_t) band], &eqQ[(size_t) band] })
        {
            slider->getProperties().set("textOnly", true);
            slider->setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
            slider->onDragStart = [this, band] { selectEqBand(band); };
        }
        eqFreq[(size_t) band].getProperties().set("caption", "Freq");
        eqGain[(size_t) band].getProperties().set("caption", "Gain");
        eqQ[(size_t) band].getProperties().set("caption", "Q");
        eqBandType[(size_t) band].setComponentID("band");
        eqBandOn[(size_t) band].setComponentID("lamp");
        eqBandType[(size_t) band].setTooltip("Filtertyp: Bell, Low Shelf, High Shelf, Low Cut oder High Cut.");
        canvas->addAndMakeVisible(eqBandType[(size_t) band]);
        eqBandType[(size_t) band].onClick = [this, band]
        {
            selectEqBand(band);
            const auto id = bandParameterId(band, "Type");
            const int current = EqResponse::allowedType(juce::roundToInt(readValue(processor.parameters, id)));
            juce::PopupMenu menu;
            for (int type = 0; type < EqResponse::typeCount; ++type)
                menu.addItem(type + 1, bandTypeName(type), true, type == current);
            auto& button = eqBandType[(size_t) band];
            menu.setLookAndFeel(&button.getLookAndFeel());
            // MSVC resolves "this" in a nested init-capture to the outer lambda, so the pointer is made here.
            const juce::Component::SafePointer<M4NUMasterChannelAudioProcessorEditor> safeThis(this);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&button).withDeletionCheck(*this)
                .withPreferredPopupDirection(juce::PopupMenu::Options::PopupDirection::downwards),
                [safe = safeThis, id](int choice)
                {
                    if (safe == nullptr || choice <= 0)
                        return;
                    safe->setParameter(id, (float) (choice - 1));
                    safe->resized();
                });
        };
        // Longer drag travel gives the outer low/high bands usable fine adjustment.
        eqFreq[(size_t) band].setMouseDragSensitivity(480);
        eqGain[(size_t) band].setMouseDragSensitivity(480);
        eqQ[(size_t) band].setMouseDragSensitivity(420);

        eqBandOn[(size_t) band].setClickingTogglesState(true);
        eqBandOn[(size_t) band].setTooltip("Band ein oder aus.");
        canvas->addAndMakeVisible(eqBandOn[(size_t) band]);
        eqBandOnAttachment[(size_t) band] = std::make_unique<ButtonAttachment>(
            processor.parameters, bandParameterId(band, "On"), eqBandOn[(size_t) band]);

        eqBandMode[(size_t) band].setTooltip("Band channel. Stereo, Mid, or Side.");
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
    analyzerResButton.setTooltip("Analyzer resolution: 480, 240 or 120 points.");
    analyzerTiltButton.setTooltip("Analyzer weighting. Flat keeps dBFS. Tilt pivots at 1 kHz with +3 dB per octave, so pink noise reads flat.");
    analyzerResButton.onClick = [this]
    {
        if (eqGraph != nullptr)
        {
            eqGraph->cycleResolution();
            analyzerResButton.setButtonText(eqGraph->resolution() >= 480 ? "Fein" : (eqGraph->resolution() >= 240 ? "Mittel" : "Grob"));
        }
    };
    analyzerTiltButton.onClick = [this]
    {
        if (eqGraph != nullptr)
        {
            eqGraph->cycleTilt();
            analyzerTiltButton.setButtonText(eqGraph->tiltEnabled() ? "Tilt" : "Flat");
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
    imageCorrProtectButton.setTooltip("Phase guard: reduces excessive side energy in the M/S image.");
    canvas->addAndMakeVisible(imageCorrProtectButton);
    imageCorrProtectAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "imageCorrProtect", imageCorrProtectButton);
    clipOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "clipOn", clipOnButton);
    auto setupSet = [this](juce::TextButton& button, bool& state)
    {
        button.onClick = [this, buttonPtr = &button, statePtr = &state]
        {
            *statePtr = !*statePtr;
            buttonPtr->setToggleState(*statePtr, juce::dontSendNotification);
            layoutInterface();
            canvas->repaint();
        };
    };
    setupSet(compSetButton, compAdvanced);
    // Saturation has no separate advanced control group; hide the ineffective toggle.
    satSetButton.setVisible(false);
    setupSet(imageSetButton, imageAdvanced);
    setupSet(limiterSetButton, limiterAdvanced);
    satOnButton.setButtonText(utf8("S\xc3\xa4ttigung"));
    for (auto* button : { &eqOnButton, &compOnButton, &satOnButton, &imageOnButton, &limiterOnButton })
        button->setComponentID("module");
    for (auto* button : { &compSetButton, &satSetButton, &imageSetButton, &limiterSetButton })
        button->setComponentID("more");
    moduleKnobs = { &compThreshold, &compRatio, &compAttack, &compRelease, &compKnee, &compParallel, &compRmsBlend, &compMakeup,
        &compAutoMakeup, &compSc, &satDrive, &satMode, &satTone, &satMix, &imageWidth, &imageBass, &imageFreq, &imageBalance,
        &imageLowWidth, &imageMidWidth, &imageHighWidth, &imageLowXover, &imageHighXover, &limiterCeiling, &limiterAttack,
        &limiterRelease, &limiterLink, &clipTransient, &clipSustain, &clipDrive, &clipMix, &clipKnee };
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

    ditherBox.addItem("Dither aus", 1);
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

    loudnessBox.addItem("Kein Ziel", 1);
    loudnessBox.addItem("Streaming -14", 2);
    loudnessBox.addItem("Apple -16", 3);
    loudnessBox.addItem("Club -9", 4);
    loudnessBox.setTooltip("Loudness target. The output strip shows the short-term distance. It does not change gain or the limiter.");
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
    eqGraph->onBandSelected = [this](int band) { selectEqBand(band); };
    selectEqBand(0);
    // Peaks held while no editor was open are history, not signal.
    updateMeters();
    inputView = outputView = {};
    shownCompReduction = shownLimiterReduction = 0.0f;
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
    slider.setRotaryParameters(juce::MathConstants<float>::pi * 1.2222f,
        juce::MathConstants<float>::pi * 2.7778f, true);
    slider.setColour(juce::Slider::rotarySliderFillColourId, accent);
}

void M4NUMasterChannelAudioProcessorEditor::configureFader(juce::Slider& slider)
{
    slider.setSliderStyle(juce::Slider::LinearHorizontal);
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
    presetBox.addSectionHeading("MASTERING");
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

void M4NUMasterChannelAudioProcessorEditor::resetMaxima()
{
    for (auto* view : { &inputView, &outputView })
        view->maxPeak = view->maxTruePeak = -100.0f;
    canvas->repaint();
}

void M4NUMasterChannelAudioProcessorEditor::updateMeters()
{
    using Held = M4NUMasterChannelAudioProcessor::HeldPeak;
    const auto now = juce::Time::getMillisecondCounter();
    const float seconds = 0.001f * (float) juce::jlimit(1u, 200u, now - lastMeterMs);
    lastMeterMs = now;
    constexpr float fallDbPerSecond = 20.0f;
    constexpr float holdSeconds = 1.5f;

    auto updateStrip = [&](StripView& view, std::array<Held, 2>& peaks, Held& truePeak, float correlation, float lufsShort)
    {
        for (size_t channel = 0; channel < 2; ++channel)
        {
            const float peak = peaks[channel].take();
            view.peak[channel] = juce::jmax(peak, view.peak[channel] - fallDbPerSecond * seconds, -100.0f);
            view.maxPeak = juce::jmax(view.maxPeak, peak);
            if (peak >= view.hold[channel])
            {
                view.hold[channel] = peak;
                view.holdLeft[channel] = holdSeconds;
            }
            else if ((view.holdLeft[channel] -= seconds) <= 0.0f)
                view.hold[channel] = juce::jmax(view.peak[channel], view.hold[channel] - fallDbPerSecond * seconds);
        }
        view.maxTruePeak = juce::jmax(view.maxTruePeak, truePeak.take());
        view.correlation += (correlation - view.correlation) * (1.0f - std::exp(-seconds / 0.13f));
        view.lufsShort = lufsShort;
    };
    updateStrip(inputView, processor.inputPeakHeld, processor.inputTruePeakHeld,
        processor.inputCorrelation.load(std::memory_order_relaxed), processor.inputLufsS.load(std::memory_order_relaxed));
    updateStrip(outputView, processor.outputPeakHeld, processor.outputTruePeakHeld,
        processor.outputCorrelation.load(std::memory_order_relaxed), processor.outputLufsS.load(std::memory_order_relaxed));

    auto updateReduction = [&](float& shown, Held& reduction)
    {
        shown = juce::jmax(reduction.take(), shown - fallDbPerSecond * seconds, 0.0f);
    };
    updateReduction(shownCompReduction, processor.compReductionHeld);
    updateReduction(shownLimiterReduction, processor.limiterReductionHeld);
    shownOutputLufsM = processor.outputLufsM.load(std::memory_order_relaxed);
    shownOutputLufsI = processor.outputLufsI.load(std::memory_order_relaxed);
    shownOutputLra = processor.outputLra.load(std::memory_order_relaxed);
}

void M4NUMasterChannelAudioProcessorEditor::selectEqBand(int selectedBand)
{
    for (int band = 0; band < EqResponse::bandCount; ++band)
    {
        const bool selected = band == selectedBand;
        eqBandType[(size_t) band].getProperties().set("selected", selected);
        for (auto* slider : { &eqFreq[(size_t) band], &eqGain[(size_t) band], &eqQ[(size_t) band] })
            slider->getProperties().set("selected", selected);
    }
    if (eqGraph->selectedBand() != selectedBand)
        eqGraph->selectBand(selectedBand);
    canvas->repaint();
}

void M4NUMasterChannelAudioProcessorEditor::timerCallback()
{
    updateMeters();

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
        eqBandMode[(size_t) band].setButtonText(mode == 1 ? "Mid" : (mode == 2 ? "Side" : "Stereo"));
        const bool off = eqBandOn[(size_t) band].getToggleState() == false;
        for (auto* slider : { &eqFreq[(size_t) band], &eqGain[(size_t) band], &eqQ[(size_t) band] })
            slider->getProperties().set("off", off);
        const int type = EqResponse::allowedType(juce::roundToInt(readValue(processor.parameters, bandParameterId(band, "Type"))));
        const auto typeText = bandTypeName(type);
        if (eqBandType[(size_t) band].getButtonText() != typeText)
        {
            eqBandType[(size_t) band].setButtonText(typeText);
            resized();
        }
    }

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

namespace
{
constexpr float meterFloorDb = -60.0f;

// 0 dB is the top edge; the upper range gets more room than the quiet one.
float meterY(float db, juce::Rectangle<float> scale)
{
    return scale.getY() + std::pow(juce::jlimit(0.0f, 1.0f, db / meterFloorDb), 0.72f) * scale.getHeight();
}

juce::String readingOrDash(float value, float lowest, int decimals = 1)
{
    return value <= lowest ? utf8("\xe2\x80\x93") : juce::String(value, decimals);
}

juce::String peakReading(float value)
{
    return (value >= 0.05f ? "+" : "") + readingOrDash(value, -99.0f);
}
}

void M4NUMasterChannelAudioProcessorEditor::drawStrip(juce::Graphics& g, const StripLayout& strip, const StripView& view, bool output) const
{
    EditorLookAndFeel::drawPanel(g, strip.area.toFloat());
    auto titleRow = strip.area.toFloat().reduced(12.0f, 0.0f).withTrimmedTop(12.0f).withHeight(16.0f);
    g.setColour(juce::Colour(0xffeceeef));
    g.setFont(font(11.0f, Weight::medium));
    g.drawText(output ? "Output" : "Input", titleRow, juce::Justification::centredLeft, false);
    const int monitorMode = juce::roundToInt(readValue(processor.parameters, "monitorMode"));
    if (output && monitorMode > 0)
    {
        g.setColour(accent);
        g.setFont(font(10.0f));
        g.drawText(monitorModeName(monitorMode), titleRow, juce::Justification::centredRight, false);
    }

    const auto scale = strip.meter.toFloat();
    const float barLeft = scale.getX() + 22.0f;
    g.setFont(font(8.5f));
    for (int db = 0; db <= 60; db += db < 12 ? 1 : 3)
    {
        const bool major = db <= 12 ? db % 3 == 0 : (db == 18 || db == 24 || db == 36 || db == 48 || db == 60);
        const float y = meterY((float) -db, scale);
        g.setColour(juce::Colours::white.withAlpha(major ? 0.32f : 0.13f));
        g.fillRect(juce::Rectangle<float>::leftTopRightBottom(barLeft + (major ? 32.0f : 35.0f), y - 0.35f, barLeft + 40.0f, y + 0.35f));
        if (major)
        {
            g.setColour(faint);
            g.drawText(juce::String(db), juce::Rectangle<float>(barLeft + 45.0f, y - 6.0f, 20.0f, 12.0f), juce::Justification::centredLeft, false);
        }
    }

    juce::ColourGradient level(juce::Colour(0xffd4684f), 0.0f, scale.getY(), juce::Colour(0xff4b5355), 0.0f, scale.getBottom(), false);
    level.addColour(0.07, juce::Colour(0xffff9e72));
    level.addColour(0.20, juce::Colour(0xffc9ced0));
    level.addColour(0.42, juce::Colour(0xffa9aca4));
    for (size_t channel = 0; channel < 2; ++channel)
    {
        const auto well = juce::Rectangle<float>(barLeft + 13.0f * (float) channel, scale.getY(), 9.0f, scale.getHeight());
        EditorLookAndFeel::drawWell(g, well.expanded(0.0f, 1.0f), 1.5f);
        const auto bar = well.reduced(1.0f, 0.0f);
        if (view.peak[channel] > meterFloorDb)
        {
            const auto lit = bar.withTop(meterY(view.peak[channel], scale));
            g.setGradientFill(level);
            g.fillRect(lit);
            g.setColour(juce::Colours::white.withAlpha(0.10f));
            g.fillRect(lit.withWidth(2.0f));
        }
        if (view.hold[channel] > meterFloorDb)
        {
            g.setColour(view.hold[channel] >= 0.0f ? alert : juce::Colour(0xffeceeef));
            g.fillRect(bar.withY(meterY(view.hold[channel], scale) - 0.5f).withHeight(1.0f));
        }
        g.setColour(faint);
        g.drawText(channel == 0 ? "L" : "R", well.withY(well.getBottom() + 5.0f).withHeight(12.0f).expanded(4.0f, 0.0f), juce::Justification::centred, false);
    }

    const float loudnessX = barLeft + 78.0f;
    g.setColour(juce::Colours::white.withAlpha(0.10f));
    g.fillRect(juce::Rectangle<float>(0.8f, scale.getHeight()).withCentre({ loudnessX, scale.getCentreY() }));
    if (view.lufsShort > meterFloorDb)
    {
        const float y = meterY(view.lufsShort, scale);
        juce::Path marker;
        marker.addTriangle(loudnessX - 4.0f, y, loudnessX + 3.0f, y - 3.5f, loudnessX + 3.0f, y + 3.5f);
        g.setColour(juce::Colour(0xffeceeef));
        g.fillPath(marker);
        g.drawText("S", juce::Rectangle<float>(loudnessX + 6.0f, y - 6.0f, 10.0f, 12.0f), juce::Justification::centredLeft, false);
    }

    auto readouts = strip.readouts.toFloat();
    g.setColour(juce::Colour(0xffeceeef));
    g.setFont(font(18.0f));
    drawReading(g, readingOrDash(view.lufsShort, -69.0f), readouts.removeFromTop(22.0f), juce::Justification::centred);
    auto unitRow = readouts.removeFromTop(13.0f);
    g.setFont(font(9.0f));
    const int target = output ? juce::roundToInt(readValue(processor.parameters, "loudnessTarget")) : 0;
    if (target > 0)
    {
        const float targetLufs = target == 1 ? -14.0f : (target == 2 ? -16.0f : -9.0f);
        const float distance = view.lufsShort - targetLufs;
        g.setColour(std::abs(distance) <= 1.0f ? accent : dim);
        drawReading(g, "Ziel " + juce::String(targetLufs, 0)
            + (view.lufsShort > -69.0f ? "   " + juce::String(distance >= 0.0f ? "+" : "") + juce::String(distance, 1) + " LU" : juce::String()),
            unitRow, juce::Justification::centred);
    }
    else
    {
        g.setColour(faint);
        g.drawText("LUFS short", unitRow, juce::Justification::centred, false);
    }
    readouts.removeFromTop(10.0f);
    auto row = [&](const char* name, const juce::String& value, juce::Colour colour)
    {
        const auto line = readouts.removeFromTop(17.0f);
        g.setFont(font(10.0f));
        g.setColour(dim);
        g.drawText(name, line, juce::Justification::centredLeft, false);
        g.setColour(colour);
        drawReading(g, value, line, juce::Justification::centredRight);
    };
    if (output)
        row("Integriert", readingOrDash(shownOutputLufsI, -69.0f), text);
    else
        row("Max Peak", peakReading(view.maxPeak), view.maxPeak >= 0.0f ? alert : text);
    row("True Peak", peakReading(view.maxTruePeak), view.maxTruePeak > (output ? -0.05f : 0.0f) ? alert : text);
    const bool live = juce::jmax(view.peak[0], view.peak[1]) > -54.0f;
    row("Phase", live ? (view.correlation >= 0.0f ? "+" : "") + juce::String(view.correlation, 2) : readingOrDash(0.0f, 0.0f),
        live && view.correlation < 0.0f ? alert : text);

    auto gain = strip.gain.toFloat();
    g.setColour(juce::Colours::white.withAlpha(0.08f));
    g.fillRect(gain.withHeight(0.8f));
    const auto line = gain.withTrimmedTop(9.0f).withHeight(14.0f);
    const auto& left = output ? outputLevel : inputGain;
    const auto& right = output ? outputGainRight : inputGainRight;
    g.setFont(font(11.0f));
    g.setColour(text);
    drawReading(g, right.isVisible() ? juce::String(left.getValue(), 1) + " / " + juce::String(right.getValue(), 1) : signedDb(left.getValue()),
        line, juce::Justification::centredRight);
    g.setColour(dim);
    g.drawText("Gain", line, juce::Justification::centredLeft, false);
}

void M4NUMasterChannelAudioProcessorEditor::drawReduction(juce::Graphics& g, juce::Rectangle<int> area, float reductionDb) const
{
    auto bounds = area.toFloat();
    g.setColour(reductionDb > 0.05f ? accent : faint);
    g.setFont(font(9.5f));
    drawReading(g, reductionDb > 0.05f ? "-" + juce::String(reductionDb, 1) : juce::String("0.0"), bounds.removeFromRight(27.0f), juce::Justification::centredRight);
    const auto track = bounds.withSizeKeepingCentre(bounds.getWidth(), 3.0f);
    g.setColour(juce::Colour(0xff07090a));
    g.fillRoundedRectangle(track, 1.5f);
    const float width = track.getWidth() * juce::jlimit(0.0f, 1.0f, reductionDb / 12.0f);
    if (width > 0.4f)
    {
        g.setColour(accent);
        g.fillRoundedRectangle(track.withLeft(track.getRight() - width), 1.5f);
    }
}

void M4NUMasterChannelAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(bg);
}

void M4NUMasterChannelAudioProcessorEditor::paintInterface(juce::Graphics& g)
{
    const auto view = canvas->getLocalBounds().toFloat();
    juce::ColourGradient chassis(bgLight, view.getCentreX(), -80.0f, bg, view.getCentreX(), view.getHeight() * 0.72f, true);
    chassis.addColour(0.6, juce::Colour(0xff15191b));
    g.setGradientFill(chassis);
    g.fillAll();

    drawStrip(g, inputStrip, inputView, false);
    drawStrip(g, outputStrip, outputView, true);
    for (const auto& area : { eqArea, compArea, satArea, imageArea, limArea })
        EditorLookAndFeel::drawPanel(g, area.toFloat());
    drawReduction(g, compReductionArea, shownCompReduction);
    if (! limiterAdvanced)
        drawReduction(g, limiterReductionArea, shownLimiterReduction);

    for (auto* knob : moduleKnobs)
    {
        if (! knob->isVisible())
            continue;
        const auto bounds = knob->getBounds().toFloat();
        const auto caption = juce::Rectangle<float>(92.0f, 12.0f);
        g.setColour(dim);
        g.setFont(font(9.0f));
        g.drawText(knob->getName(), caption.withCentre({ bounds.getCentreX(), bounds.getY() - 5.0f }), juce::Justification::centred, false);
        g.setColour(text);
        g.setFont(font(10.5f));
        drawReading(g, knob->getTextFromValue(knob->getValue()), caption.withCentre({ bounds.getCentreX(), bounds.getBottom() + 6.0f }), juce::Justification::centred);
    }

    for (size_t band = 0; band < eqBandArea.size(); ++band)
    {
        const auto cell = eqBandArea[band].toFloat();
        const bool chosen = (int) band == eqGraph->selectedBand();
        EditorLookAndFeel::drawWell(g, cell, 4.0f);
        if (chosen)
        {
            g.setColour(accent.withAlpha(0.42f));
            g.drawRoundedRectangle(cell.reduced(0.4f), 4.0f, 0.8f);
        }
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        g.fillRect(cell.reduced(8.0f, 0.0f).withY(cell.getY() + 24.0f).withHeight(0.8f));
        g.setColour(chosen ? accentBright : text);
        g.setFont(font(10.5f, Weight::medium));
        g.drawText(juce::String((int) band + 1), cell.withTrimmedLeft(25.0f).withSize(10.0f, 24.0f), juce::Justification::centredLeft, false);
    }

    g.setColour(faint);
    g.setFont(font(10.0f));
    const double sampleRate = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : processor.preparedSampleRate();
    juce::String info = "Version " JucePlugin_VersionString;
    if (sampleRate > 0.0)
        info = juce::String(sampleRate / 1000.0, 1) + " kHz     Latenz "
            + juce::String(1000.0 * (double) processor.getLatencySamples() / sampleRate, 1) + " ms     " + info;
    g.drawText(info, footerArea.withTrimmedLeft(112), juce::Justification::centredLeft, false);
    drawReading(g, "Momentan " + readingOrDash(shownOutputLufsM, -69.0f) + " LUFS     Dynamik " + juce::String(shownOutputLra, 1) + " LU",
        footerArea.toFloat(), juce::Justification::centred);

    const bool delta = readValue(processor.parameters, "compareDelta") > 0.5f;
    const bool match = readValue(processor.parameters, "compareMatch") > 0.5f;
    const bool bypassed = readValue(processor.parameters, "globalBypass") > 0.5f;
    auto status = footerArea.toFloat().removeFromRight(62.0f);
    EditorLookAndFeel::drawLamp(g, { status.getX() + 4.0f, status.getCentreY() }, ! delta && ! bypassed);
    g.setColour(delta || bypassed ? accent : dim);
    g.drawText(delta ? "Delta" : (match ? "Match" : (bypassed ? "Bypass" : "Aktiv")), status.withTrimmedLeft(14.0f), juce::Justification::centredLeft, false);
    {
        static const juce::Image mark = juce::ImageCache::getFromMemory(BinaryData::m4nuenginewatermark_png, BinaryData::m4nuenginewatermark_pngSize);
        const auto row = headerArea.withTrimmedBottom(8).removeFromBottom(30).toFloat();
        const float h = 17.0f, w = h * (float) mark.getWidth() / (float) mark.getHeight();
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(mark, juce::Rectangle<float>(row.getX() + 4.0f, row.getCentreY() - h * 0.5f, w, h), juce::RectanglePlacement::stretchToFit);
        const float line = row.getX() + 4.0f + w + 12.0f;
        g.setColour(juce::Colours::white.withAlpha(0.22f));
        g.fillRect(line, row.getCentreY() - 9.0f, 1.0f, 18.0f);
        g.setColour(juce::Colour(0xffeceeef));
        g.setFont(font(12.0f, Weight::medium));
        g.drawText("Master Channel", juce::Rectangle<float>(line + 12.0f, row.getY(), 130.0f, row.getHeight()), juce::Justification::centredLeft, false);
    }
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
    auto bounds = canvas->getLocalBounds().reduced(10, 0);
    headerArea = bounds.removeFromTop(54).withTrimmedTop(6);
    footerArea = bounds.removeFromBottom(38);

    auto placeLeftOf = [](int right, juce::Rectangle<int> row, juce::TextButton& button, int gap)
    {
        const int width = juce::roundToInt(juce::GlyphArrangement::getStringWidth(font(11.0f), button.getButtonText())) + 4;
        button.setBounds(right - width, row.getCentreY() - 13, width, 26);
        return right - width - gap;
    };
    // The preset box sits just above the output panel and ends flush with it.
    const auto headerRow = headerArea.withTrimmedBottom(8).removeFromBottom(30);
    presetBox.setBounds(headerRow.withTrimmedLeft(headerRow.getWidth() - 236));
    int x = presetBox.getX() - 14;
    x = placeLeftOf(x, headerRow, deletePresetButton, 12);
    x = placeLeftOf(x, headerRow, savePresetButton, 28);
    x = placeLeftOf(x, headerRow, redoButton, 12);
    x = placeLeftOf(x, headerRow, undoButton, 28);
    x = placeLeftOf(x, headerRow, deltaButton, 12);
    x = placeLeftOf(x, headerRow, matchButton, 12);
    x = placeLeftOf(x, headerRow, bypassButton, 28);
    x = placeLeftOf(x, headerRow, slotB, 12);
    placeLeftOf(x, headerRow, slotA, 0);

    const auto footerRow = footerArea.withSizeKeepingCentre(footerArea.getWidth(), 22);
    monitorBox.setBounds(footerRow.withWidth(96));
    auto footerRight = footerRow.withTrimmedRight(78);
    ditherBox.setBounds(footerRight.removeFromRight(104));
    footerRight.removeFromRight(8);
    loudnessBox.setBounds(footerRight.removeFromRight(116));

    auto layoutStrip = [](juce::Rectangle<int> area, StripLayout& strip, juce::Button& link, juce::Slider& gain, juce::Slider& gainRight)
    {
        strip.area = area;
        auto body = area.reduced(12, 0).withTrimmedTop(44).withTrimmedBottom(8);
        const bool linked = link.getToggleState();
        strip.gain = body.removeFromBottom(64);
        strip.readouts = body.removeFromBottom(104);
        body.removeFromBottom(24);
        strip.meter = body;
        link.setBounds(strip.gain.getX() + 32, strip.gain.getY() + 5, 30, 22);
        auto sliders = strip.gain.withTrimmedTop(27);
        gain.setBounds(sliders.removeFromTop(linked ? 26 : 17));
        gainRight.setBounds(sliders.removeFromTop(17));
        gainRight.setVisible(! linked);
    };
    layoutStrip(bounds.removeFromLeft(154), inputStrip, inputLink, inputGain, inputGainRight);
    layoutStrip(bounds.removeFromRight(154), outputStrip, outputLink, outputLevel, outputGainRight);
    bounds.reduce(10, 0);

    auto modules = bounds.removeFromBottom(218);
    bounds.removeFromBottom(10);
    eqArea = bounds;
    const int moduleWidth = (modules.getWidth() - 30) / 4;
    for (auto* area : { &compArea, &satArea, &imageArea, &limArea })
    {
        *area = area == &limArea ? modules : modules.removeFromLeft(moduleWidth);
        modules.removeFromLeft(10);
    }

    auto eqBody = eqArea.reduced(13, 0).withTrimmedTop(8).withTrimmedBottom(10);
    auto eqTop = eqBody.removeFromTop(24);
    eqOnButton.setBounds(eqTop.removeFromLeft(80).translated(-4, 0));
    int eqRight = eqTop.getRight();
    clearReferenceButton.setVisible(processor.hasReference());
    if (processor.hasReference())
        eqRight = placeLeftOf(eqRight, eqTop, clearReferenceButton, 4);
    eqRight = placeLeftOf(eqRight, eqTop, referenceButton, 14);
    eqRight = placeLeftOf(eqRight, eqTop, analyzerTiltButton, 14);
    eqRight = placeLeftOf(eqRight, eqTop, analyzerResButton, 24);
    eqReadout.setBounds(eqTop.withRight(eqRight));
    eqBody.removeFromTop(6);
    auto bandStrip = eqBody.removeFromBottom(80);
    eqBody.removeFromBottom(9);
    eqGraph->setBounds(eqBody);

    constexpr int cellGap = 6;
    const int columnWidth = (bandStrip.getWidth() - cellGap * (EqResponse::bandCount - 1)) / EqResponse::bandCount;
    for (size_t band = 0; band < eqBandArea.size(); ++band)
    {
        eqBandArea[band] = band + 1 < eqBandArea.size() ? bandStrip.removeFromLeft(columnWidth) : bandStrip;
        bandStrip.removeFromLeft(cellGap);
        auto cell = eqBandArea[band].reduced(8, 0);
        auto top = cell.removeFromTop(24);
        eqBandOn[band].setBounds(top.removeFromLeft(17).translated(-4, 0));
        eqBandMode[band].setBounds(top.removeFromRight(36));
        eqBandType[band].setBounds(top.withTrimmedLeft(12));
        const int type = EqResponse::allowedType(juce::roundToInt(readValue(processor.parameters, bandParameterId((int) band, "Type"))));
        cell.removeFromTop(3);
        eqFreq[band].setBounds(cell.removeFromTop(16));
        eqGain[band].setBounds(cell.removeFromTop(16));
        eqGain[band].setVisible(bandUsesGain(type));
        eqQ[band].setBounds(cell.removeFromTop(16));
        eqQ[band].setVisible(bandUsesQ(type));
    }

    auto layoutHeader = [](juce::Rectangle<int> area, juce::Button& on, juce::Button& more)
    {
        auto top = area.reduced(7, 0).withTrimmedTop(6).withHeight(24);
        more.setBounds(top.removeFromRight(22));
        on.setBounds(top.removeFromLeft(94));
        return top;
    };
    compReductionArea = layoutHeader(compArea, compOnButton, compSetButton).reduced(2, 0);
    layoutHeader(satArea, satOnButton, satSetButton);
    imageCorrProtectButton.setBounds(layoutHeader(imageArea, imageOnButton, imageSetButton).withTrimmedLeft(-20));
    imageCorrProtectButton.setVisible(imageAdvanced);
    limiterReductionArea = layoutHeader(limArea, limiterOnButton, limiterSetButton).reduced(2, 0);
    clipOnButton.setBounds(limiterReductionArea);
    clipOnButton.setVisible(limiterAdvanced);

    auto placeKnobs = [](juce::Rectangle<int> area, std::initializer_list<juce::Slider*> knobs, bool visible)
    {
        for (auto* knob : knobs)
            knob->setVisible(visible);
        if (! visible)
            return;
        const int perRow = knobs.size() > 4 ? 3 : 2;
        const int size = perRow == 3 ? 46 : 56;
        const auto body = area.reduced(6, 0).withTrimmedTop(34).withTrimmedBottom(8);
        int index = 0;
        for (auto* knob : knobs)
        {
            const int row = index / perRow, column = index % perRow;
            const int inRow = juce::jmin(perRow, (int) knobs.size() - row * perRow);
            const float cell = (float) body.getWidth() / (float) inRow;
            const int rowHeight = body.getHeight() / 2;
            const juce::Point<int> centre(body.getX() + juce::roundToInt(((float) column + 0.5f) * cell), body.getY() + row * rowHeight + rowHeight / 2);
            knob->setBounds(juce::Rectangle<int>(size, size).withCentre(centre));
            ++index;
        }
    };
    placeKnobs(compArea, { &compThreshold, &compRatio, &compAttack, &compRelease }, ! compAdvanced);
    placeKnobs(compArea, { &compKnee, &compParallel, &compRmsBlend, &compMakeup, &compAutoMakeup, &compSc }, compAdvanced);
    placeKnobs(satArea, { &satDrive, &satMode, &satTone, &satMix }, true);
    placeKnobs(imageArea, { &imageWidth, &imageBass, &imageFreq, &imageBalance }, ! imageAdvanced);
    placeKnobs(imageArea, { &imageLowWidth, &imageMidWidth, &imageHighWidth, &imageLowXover, &imageHighXover }, imageAdvanced);
    placeKnobs(limArea, { &limiterCeiling, &limiterAttack, &limiterRelease, &limiterLink }, ! limiterAdvanced);
    placeKnobs(limArea, { &clipTransient, &clipSustain, &clipDrive, &clipMix, &clipKnee }, limiterAdvanced);
}
