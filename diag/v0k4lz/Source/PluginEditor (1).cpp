#include "PluginEditor.h"
#include "EqGraph.h"
#include "EditorLookAndFeel.h"
#include "EqResponse.h"
#include "BinaryData.h"
#include "UiSupport.h"
#include <cmath>
#include <utility>
#include <vector>

using namespace Ui;


struct M4NUVOK4LZAudioProcessorEditor::OriginResetListener final : public juce::MouseListener
{
    explicit OriginResetListener(M4NUVOK4LZAudioProcessorEditor& ownerToUse) : owner(ownerToUse) {}

    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        if (auto* slider = dynamic_cast<juce::Slider*>(event.eventComponent))
            owner.restoreSliderOrigin(*slider);
    }

    M4NUVOK4LZAudioProcessorEditor& owner;
};

class M4NUVOK4LZAudioProcessorEditor::Canvas final : public juce::Component
{
public:
    explicit Canvas(M4NUVOK4LZAudioProcessorEditor& ownerToUse) : owner(ownerToUse)
    {
        setOpaque(true);
    }

    void paint(juce::Graphics& g) override { owner.paintInterface(g); }
    void resized() override { owner.layoutInterface(); }

private:
    M4NUVOK4LZAudioProcessorEditor& owner;
};

M4NUVOK4LZAudioProcessorEditor::M4NUVOK4LZAudioProcessorEditor(M4NUVOK4LZAudioProcessor& processorToUse)
    : juce::AudioProcessorEditor(processorToUse), processor(processorToUse)
{
    processor.editorOpen.store(true, std::memory_order_relaxed);
    lookAndFeel = std::make_unique<EditorLookAndFeel>();
    setLookAndFeel(lookAndFeel.get());
    originResetListener = std::make_unique<OriginResetListener>(*this);
    openGLContext.setComponentPaintingEnabled(true);
    openGLContext.setContinuousRepainting(false);
    openGLContext.attachTo(*this);
    canvas = std::make_unique<Canvas>(*this);
    addAndMakeVisible(*canvas);
    canvas->setLookAndFeel(lookAndFeel.get());

    eqGraph = std::make_unique<EqGraph>(processor, eqReadout);
    eqGraph->setComponentID("eqGraph");
    canvas->addAndMakeVisible(*eqGraph);
    canvas->addAndMakeVisible(eqReadout);
    eqReadout.setInterceptsMouseClicks(false, false);
    eqReadout.setJustificationType(juce::Justification::centredRight);
    eqReadout.setColour(juce::Label::textColourId, juce::Colour(0xff9fd0da));
    eqReadout.setFont(font(10.0f));

    auto addKnob = [this](juce::Slider& slider, const juce::String& id, const juce::String& name, auto format)
    {
        configureKnob(slider);
        slider.setName(name);
        slider.textFromValueFunction = format;
        slider.valueFromTextFunction = [](const juce::String& valueText) { return valueText.getFloatValue(); };
        canvas->addAndMakeVisible(slider);
        armOriginReset(slider, id);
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
    configureKnob(inputGain);
    configureKnob(inputGainRight);
    configureKnob(outputLevel);
    configureKnob(outputGainRight);
    inputGain.setName("GAIN");
    outputLevel.setName("GAIN");

    compThresholdAttachment = addKnob(compThreshold, "compThreshold", "THRESHOLD", signedDb);
    compRatioAttachment = addKnob(compRatio, "compRatio", "RATIO", ratioText);
    compAttackAttachment = addKnob(compAttack, "compAttack", "ATTACK", milliseconds);
    compReleaseAttachment = addKnob(compRelease, "compRelease", "RELEASE", milliseconds);
    configureKnob(compSc);
    compSc.setName("SC");
    compSc.setVisible(true);
    compSc.textFromValueFunction = hertz;
    compSc.valueFromTextFunction = [](const juce::String& valueText) { return valueText.getFloatValue(); };
    canvas->addAndMakeVisible(compSc);
    armOriginReset(compSc, "compScFreq");
    compScAttachment = std::make_unique<SliderAttachment>(processor.parameters, "compScFreq", compSc);
    compSc.textFromValueFunction = hertz;
    compSc.updateText();
    compSc.setTooltip("Compressor sidechain high-pass. 20 Hz leaves the detector full-band. Higher values keep bass from driving the gain reduction.");
    satDriveAttachment = addKnob(satDrive, "satDrive", "DRIVE", signedDb);
    satModeAttachment = addKnob(satMode, "satType", "MODE", [](double value)
    {
        const int mode = juce::jlimit(0, 7, juce::roundToInt(value));
        if (mode == 0) return juce::String("Tube");
        if (mode == 2) return juce::String("Transistor");
        if (mode == 3) return juce::String("Soft Clip");
        if (mode == 4) return juce::String("Harmonics");
        if (mode == 5) return juce::String("Console");
        if (mode == 6) return juce::String("Hard Clip");
        if (mode == 7) return juce::String("Exciter");
        return juce::String("Tape");
    });
    satMode.setRange(0.0, 7.0, 1.0);
    satMode.textFromValueFunction = [](double value)
    {
        const int mode = juce::jlimit(0, 7, juce::roundToInt(value));
        if (mode == 0) return juce::String("Tube");
        if (mode == 2) return juce::String("Transistor");
        if (mode == 3) return juce::String("Soft Clip");
        if (mode == 4) return juce::String("Harmonics");
        if (mode == 5) return juce::String("Console");
        if (mode == 6) return juce::String("Hard Clip");
        if (mode == 7) return juce::String("Exciter");
        return juce::String("Tape");
    };
    satMode.updateText();
    satToneAttachment = addKnob(satTone, "satTone", "HF", hertz);
    satMixAttachment = addKnob(satMix, "satMix", "MIX", percent);
    gateThresholdAttachment = addKnob(gateThreshold, "gateThreshold", "THRESH", signedDb);
    gateAttackAttachment = addKnob(gateAttack, "gateAttack", "ATTACK", milliseconds);
    gateHoldAttachment = addKnob(gateHold, "gateHold", "HOLD", milliseconds);
    gateReleaseAttachment = addKnob(gateRelease, "gateRelease", "RELEASE", milliseconds);
    gateRangeAttachment = addKnob(gateRange, "gateRange", "RANGE", signedDb);
    gateHysteresisAttachment = addKnob(gateHysteresis, "gateHysteresis", "HYST", plainDb);
    deEssFreqAttachment = addKnob(deEssFreq, "deEssFreq", "FREQ", hertz);
    deEssThresholdAttachment = addKnob(deEssThreshold, "deEssThreshold", "THRESH", signedDb);
    deEssRangeAttachment = addKnob(deEssRange, "deEssRange", "RANGE", plainDb);
    deEssAmountAttachment = addKnob(deEssAmount, "deEssAmount", "AMOUNT", percent);
    deEssAttackAttachment = addKnob(deEssAttack, "deEssAttack", "ATTACK", milliseconds);
    deEssReleaseAttachment = addKnob(deEssRelease, "deEssRelease", "RELEASE", milliseconds);
    compKneeAttachment = addKnob(compKnee, "compKnee", "KNEE", plainDb);
    compMakeupAttachment = addKnob(compMakeup, "compMakeup", "MAKEUP", signedDb);
    chainMixAttachment = addKnob(chainMix, "chainMix", "WET", percent);
    limiterCeilingAttachment = addKnob(limiterCeiling, "limiterCeiling", "CEILING", plainDb);
    limiterAttackAttachment = addKnob(limiterAttack, "limiterAttack", "ATTACK", milliseconds);
    limiterReleaseAttachment = addKnob(limiterRelease, "limiterRelease", "RELEASE", milliseconds);
    limiterLinkAttachment = addKnob(limiterLink, "limiterLink", "LINK", percent);
    imageWidthAttachment = addKnob(imageWidth, "imageWidth", "WIDTH", percent);
    imageBassAttachment = addKnob(imageBass, "imageBass", "BASS", percent);
    imageFreqAttachment = addKnob(imageFreq, "imageFreq", "FREQ", hertz);
    imageBalanceAttachment = addKnob(imageBalance, "imageBalance", "BAL", signedDb);
    gateScAttachment = addKnob(gateSc, "gateScFreq", "GATE SC", hertz);
    gateLookaheadAttachment = addKnob(gateLookahead, "gateLookahead", "GATE LOOK", milliseconds);
    gateKneeAttachment = addKnob(gateKnee, "gateKnee", "GATE KNEE", signedDb);
    compTransientAttachment = addKnob(compTransient, "compTransient", "COMP TRANS", percent);
    deEssHighAttachment = addKnob(deEssHigh, "deEssHigh", "DESS HIGH", hertz);
    delayTimeAttachment = addKnob(delayTime, "delayTime", "DLY TIME", milliseconds);
    delayFeedbackAttachment = addKnob(delayFeedback, "delayFeedback", "DLY FB", percent);
    delayMixAttachment = addKnob(delayMix, "delayMix", "DLY MIX", percent);
    delayDuckAttachment = addKnob(delayDuck, "delayDuck", "DLY DUCK", percent);
    delayNoteAttachment = addKnob(delayNote, "delayNote", "DLY NOTE", [this](double value)
    {
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(processor.parameters.getParameter("delayNote")))
            return choice->choices[juce::jlimit(0, choice->choices.size() - 1, (int) std::lround(value))];
        return juce::String();
    });
    reverbDecayAttachment = addKnob(reverbDecay, "reverbDecay", "VRB DECAY", [](double value) { return juce::String(value, 2) + " s"; });
    reverbMixAttachment = addKnob(reverbMix, "reverbMix", "VRB MIX", percent);
    reverbDampAttachment = addKnob(reverbDamp, "reverbDamp", "VRB DAMP", percent);
    reverbPredelayAttachment = addKnob(reverbPredelay, "reverbPredelay", "VRB PRE", milliseconds);
    auto setupExtra = [this](juce::TextButton& button, const juce::String& tip)
    {
        button.setClickingTogglesState(true);
        button.setTooltip(tip);
        settingsPanel.addAndMakeVisible(button);
    };
    canvas->addChildComponent(settingsPanel);
    setupExtra(gateAdaptiveButton, "Adaptive gate. The open point follows the measured floor, never above the set threshold.");
    setupExtra(deEssWideButton, "Wide-band de-esser. Off keeps the split-band reduction.");
    setupExtra(deEssAdaptiveButton, "Relative sibilance detection. A loud vowel with little high band stays open.");
    setupExtra(delayOnButton, "Delay on or off. Mix 0 leaves the dry vocal unchanged.");
    setupExtra(delaySyncButton, "Sync delay time to the host tempo at the DLY NOTE value.");
    setupExtra(reverbOnButton, "Reverb on or off. Mix 0 leaves the dry vocal unchanged.");
    gateAdaptiveAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "gateAdaptive", gateAdaptiveButton);
    deEssWideAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "deEssWide", deEssWideButton);
    deEssAdaptiveAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "deEssAdaptive", deEssAdaptiveButton);
    delayOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "delayOn", delayOnButton);
    delaySyncAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "delaySync", delaySyncButton);
    reverbOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "reverbOn", reverbOnButton);
    for (auto* slider : { &gateSc, &gateLookahead, &gateKnee, &compTransient, &deEssHigh,
            &delayTime, &delayFeedback, &delayMix, &delayDuck, &delayNote,
            &reverbDecay, &reverbMix, &reverbDamp, &reverbPredelay })
        settingsPanel.addAndMakeVisible(*slider);
    settingsPanel.painter = [this](juce::Graphics& g)
    {
        auto area = settingsPanel.getLocalBounds();
        auto box = area.toFloat();
        g.setColour(surface);
        g.fillRoundedRectangle(box, 8.0f);
        g.setColour(steel.withAlpha(0.45f));
        g.drawRoundedRectangle(box.reduced(0.5f), 8.0f, 1.0f);
        g.setColour(text);
        g.setFont(font(12.0f, true));
        g.drawText("SETTINGS", area.reduced(16, 10).removeFromTop(20), juce::Justification::centredLeft, false);
        g.setColour(dim);
        g.setFont(font(11.0f));
        const double rate = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 0.0;
        juce::String info;
        info << "Sample rate  " << juce::String(rate, 0) << " Hz     "
             << "Latency  " << processor.getLatencySamples() << " samples     "
             << "Presets  " << presetDirectoryText;
        g.drawFittedText(info, area.reduced(16, 0).removeFromBottom(30), juce::Justification::centredLeft, 1);
        for (auto* child : settingsPanel.getChildren())
        {
            auto* slider = dynamic_cast<juce::Slider*>(child);
            if (slider == nullptr || slider->getName().isEmpty())
                continue;
            auto bounds = slider->getBounds();
            const int captionWidth = juce::jmax(bounds.getWidth() + 40, 96);
            const int captionX = bounds.getCentreX() - captionWidth / 2;
            g.setColour(steel);
            g.setFont(font(11.0f, true));
            g.drawText(slider->getName(), captionX, bounds.getY() - 16, captionWidth, 14, juce::Justification::centred, false);
            auto valueArea = juce::Rectangle<int>(bounds.getCentreX() - 40, bounds.getBottom() + 3, 80, 15);
            g.setColour(juce::Colour(0xff0c0d0f));
            g.fillRoundedRectangle(valueArea.toFloat(), 2.0f);
            g.setColour(juce::Colour(0xff343a40));
            g.drawRoundedRectangle(valueArea.toFloat(), 2.0f, 1.0f);
            g.setColour(text);
            g.setFont(font(12.0f, true));
            g.drawText(slider->getTextFromValue(slider->getValue()), valueArea, juce::Justification::centred, false);
        }
    };
    imageWidth.setTooltip("Stereo width. 100% leaves the image unchanged.");
    imageBass.setTooltip("Bass mono. Higher values pull low side energy toward the centre.");
    imageFreq.setTooltip("Bass mono frequency.");
    imageBalance.setTooltip("Stereo balance.");
    limiterRelease.setTooltip("Limiter release. Auto follows the programme. Moving this knob switches to a manual time.");
    limiterRelease.onDragStart = [this]
    {
        setParameter("limiterAutoRelease", 0.0f);
    };

    auto qText = [](double value) { return juce::String(value, 2); };
    for (int band = 0; band < 6; ++band)
    {
        const auto number = juce::String(band + 1);
        eqFreqAttachment[(size_t) band] = addKnob(eqFreq[(size_t) band], "eq" + number + "Freq", "FREQ", hertz);
        eqGainAttachment[(size_t) band] = addKnob(eqGain[(size_t) band], "eq" + number + "Gain", "GAIN", signedDb);
        eqQAttachment[(size_t) band] = addKnob(eqQ[(size_t) band], "eq" + number + "Q", "Q", qText);
        eqQ[(size_t) band].setVisible(true);
        const auto tone = bandColour(band);
        eqBandType[(size_t) band].setTooltip(band == 0
            ? "Filter type. Band 1: Bell or Low Shelf."
            : band == 5 ? "Filter type. Band 6: Bell or High Shelf."
                        : "Filter type. Bell, Low Shelf or High Shelf.");
        eqBandType[(size_t) band].getProperties().set("bandColour", (int) tone.getARGB());
        canvas->addAndMakeVisible(eqBandType[(size_t) band]);
        eqBandType[(size_t) band].setVisible(true);
        eqBandType[(size_t) band].onClick = [this, band]
        {
            const auto id = "eq" + juce::String(band + 1) + "Type";
            const int next = EqResponse::nextType(band, juce::roundToInt(readValue(processor.parameters, id)));
            setParameter(id, (float) next);
            resized();
        };
        eqFreq[(size_t) band].setColour(juce::Slider::rotarySliderFillColourId, tone);
        eqGain[(size_t) band].setColour(juce::Slider::rotarySliderFillColourId, tone);
        eqQ[(size_t) band].setColour(juce::Slider::rotarySliderFillColourId, tone);

        eqBandOn[(size_t) band].setButtonText("ON");
        eqBandOn[(size_t) band].setClickingTogglesState(true);
        eqBandOn[(size_t) band].getProperties().set("bandColour", (int) tone.getARGB());
        eqBandOn[(size_t) band].setTooltip("Band ein oder aus.");
        canvas->addAndMakeVisible(eqBandOn[(size_t) band]);
        eqBandOnAttachment[(size_t) band] = std::make_unique<ButtonAttachment>(
            processor.parameters, "eq" + number + "On", eqBandOn[(size_t) band]);

        eqBandMode[(size_t) band].setTooltip("Band channel. Stereo, Mid, or Side.");
        eqBandMode[(size_t) band].getProperties().set("bandColour", (int) tone.getARGB());
        canvas->addAndMakeVisible(eqBandMode[(size_t) band]);
        eqBandMode[(size_t) band].onClick = [this, band]
        {
            const auto id = "eq" + juce::String(band + 1) + "Mode";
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
    setupModule(gateOnButton, "Gate on or bypassed.");
    setupModule(compOnButton, "Compressor on or bypassed.");
    setupModule(satOnButton, "Saturation on or bypassed.");
    setupModule(deEssOnButton, "De-esser on or bypassed.");
    setupModule(eqOnButton, "Equalizer on or bypassed.");
    eqOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "eqModuleOn", eqOnButton);
    eqFftButton.setTooltip("Analyzer FFT size. 2K follows transients, 8K resolves neighbouring frequencies.");
    eqFftButton.onClick = [this]
    {
        const int current = processor.analyzerWindow.load(std::memory_order_relaxed);
        const int next = current <= 2048 ? 4096 : (current <= 4096 ? 8192 : 2048);
        processor.setAnalyzerWindow(next);
        processor.analyzerSmooth.store(next >= 8192 ? 0.28f : (next >= 4096 ? 0.45f : 0.68f), std::memory_order_relaxed);
        eqFftButton.setButtonText(next >= 8192 ? "8K" : (next >= 4096 ? "4K" : "2K"));
    };
    canvas->addAndMakeVisible(eqFftButton);
    eqModeButton.setTooltip("Channel mode of the selected EQ band. Stereo, Mid, or Side.");
    eqModeButton.onClick = [this]
    {
        const int band = eqGraph != nullptr ? eqGraph->selectedBand() : 0;
        const auto id = "eq" + juce::String(band + 1) + "Mode";
        const int next = (juce::roundToInt(readValue(processor.parameters, id)) + 1) % 3;
        setParameter(id, (float) next);
        eqModeButton.setButtonText(next == 1 ? "M" : (next == 2 ? "S" : "ST"));
    };
    canvas->addAndMakeVisible(eqModeButton);
    setupModule(limiterOnButton, "Limiter on or bypassed. Latency stays aligned.");
    setupModule(imageOnButton, "Stereo image on or bypassed.");
    imageOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "imageOn", imageOnButton);
    setupModule(clipOnButton, "Clipper on or bypassed. It only catches peaks above the limiter ceiling.");
    setupModule(deEssListenButton, "Listen to the de-esser detection band.");
    compDetectButton.setClickingTogglesState(false);
    canvas->addAndMakeVisible(compDetectButton);
    compDetectButton.onClick = [this]
    {
        const int next = (juce::roundToInt(readValue(processor.parameters, "compDetect")) + 1) % 3;
        setParameter("compDetect", (float) next);
    };
    setupModule(gateLink, "Gate stereo link. On uses one detector for both channels.");
    gateOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "gateOn", gateOnButton);
    gateLinkAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "gateLink", gateLink);
    deEssOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "deEssOn", deEssOnButton);
    deEssListenAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "deEssListen", deEssListenButton);
    compOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "compOn", compOnButton);
    satOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "satOn", satOnButton);
    limiterOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "limiterOn", limiterOnButton);
    clipOnAttachment = std::make_unique<ButtonAttachment>(processor.parameters, "clipOn", clipOnButton);
    gateThreshold.setTooltip("Gate threshold. Signal below this level is reduced.");
    gateAttack.setTooltip("Gate attack. How quickly the gate opens.");
    gateHold.setTooltip("Gate hold. Keeps the gate open after the signal falls.");
    gateRelease.setTooltip("Gate release. How quickly the gate closes.");
    gateRange.setTooltip("Gate range. Closed gain, 0 dB leaves the signal unchanged.");
    gateHysteresis.setTooltip("Gate hysteresis. Close threshold sits this far below the open threshold.");
    deEssFreq.setTooltip("De-esser frequency. Sibilance above this point is detected.");
    deEssThreshold.setTooltip("De-esser threshold.");
    deEssRange.setTooltip("De-esser range. Maximum reduction of the sibilant band.");
    deEssAmount.setTooltip("De-esser amount. Scales how strongly the band is reduced.");

    compThreshold.setTooltip("Compressor threshold. Linked peak and RMS detection.");
    compRatio.setTooltip("Compressor ratio. 1:1 leaves the signal unchanged.");
    compAttack.setTooltip("Compressor attack. A 1.5 ms lookahead lets the reduction start before the peak.");
    compRelease.setTooltip("Compressor release. Short peaks recover faster; sustained compression follows this time.");
    satMix.setTooltip("Saturation mix. 0% is dry, 100% is the saturated path. Level stays matched.");
    satMode.setTooltip("Tube, Tape, Transistor, Soft Clip, Harmonics, Console, Hard Clip or Exciter. Existing presets keep indices 0 to 4.");
    deEssAttack.setTooltip("De-esser attack. How quickly sibilance is reduced.");
    deEssRelease.setTooltip("De-esser release. How quickly the high band returns.");
    compKnee.setTooltip("Compressor knee. 0 dB is a hard knee.");
    compMakeup.setTooltip("Compressor makeup gain. Applied only while the compressor is on.");
    chainMix.setTooltip("Chain mix. 100% is the processed vocal chain, lower values blend the latency-aligned input.");
    compDetectButton.setTooltip("Compressor detection. Click to cycle Peak, RMS and Blend.");
    satDrive.setTooltip("Saturation drive in dB. Higher drive adds harmonics while the level stays matched.");
    satTone.setTooltip("HF crossover. Above this frequency the air path is saturated separately.");
    limiterAttack.setTooltip("Limiter lookahead. Longer attack starts the reduction earlier and keeps bass rounder.");
    limiterRelease.setTooltip("Limiter release. Short peaks recover faster; sustained limiting follows this time.");
    limiterLink.setTooltip("Limiter stereo link. 100% drives both channels from the louder peak.");
    limiterCeiling.setTooltip("Limiter ceiling.");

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

    presetDirectoryText = processor.userPresetDirectory().getFullPathName();
    presetBox.setTextWhenNothingSelected("No Preset");
    refreshPresetBox(presetIdForKey(processor.getCurrentPresetKey()));
    presetBox.setComponentID("presetBox");
    presetBox.onChange = [this]
    {
        const int selected = presetBox.getSelectedId();
        if (selected >= 1 && selected <= 10)
            applyPreset(selected);
        else if (selected >= 100)
        {
            processor.loadUserPreset(currentPresetName());
            deletePresetButton.setEnabled(true);
        }
        else
            deletePresetButton.setEnabled(false);
        favoriteButton.setToggleState(loadFavorites().contains(currentPresetKey()), juce::dontSendNotification);
        presetDirty = false;
    };
    canvas->addAndMakeVisible(presetBox);
    presetBox.setTooltip("Choose a factory or user preset.");
    presetBox.setJustificationType(juce::Justification::centred);
    savePresetButton.setTooltip("Save the current user preset. Factory presets open Save As.");
    saveAsPresetButton.setTooltip("Save the current settings under a new user preset name.");
    deletePresetButton.setTooltip("Delete the selected user preset.");
    favoriteButton.setTooltip("Mark or unmark the current preset as a favorite.");
    favoriteButton.setClickingTogglesState(true);
    deletePresetButton.setEnabled(false);
    savePresetButton.onClick = [this] { saveCurrentPreset(); };
    saveAsPresetButton.onClick = [this] { saveUserPreset(); };
    deletePresetButton.onClick = [this] { deleteUserPreset(); };
    favoriteButton.onClick = [this] { toggleFavorite(); };
    canvas->addAndMakeVisible(savePresetButton);
    canvas->addAndMakeVisible(saveAsPresetButton);
    canvas->addAndMakeVisible(deletePresetButton);
    canvas->addAndMakeVisible(favoriteButton);
    presetPrev.setTooltip("Previous preset.");
    presetNext.setTooltip("Next preset.");
    settingsButton.setTooltip("Show gate, de-esser, delay and reverb controls plus sample rate and latency.");
    settingsButton.setClickingTogglesState(true);
    presetPrev.onClick = [this] { stepPreset(-1); };
    presetNext.onClick = [this] { stepPreset(1); };
    settingsButton.onClick = [this]
    {
        settingsOpen = settingsButton.getToggleState();
        layoutInterface();
        if (canvas != nullptr)
            canvas->repaint();
    };
    canvas->addAndMakeVisible(presetPrev);
    canvas->addAndMakeVisible(presetNext);
    canvas->addAndMakeVisible(settingsButton);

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
    monitorBox.setTooltip("Monitor. Stereo is the master output. Mono, Side, Left, and Right change what leaves the plugin.");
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
    meterHoldButton.setTooltip("Peak hold. Click to cycle 1 s, 2 s and infinite hold.");
    meterHoldButton.onClick = [this]
    {
        meterHoldMs = meterHoldMs <= 1000 ? 2000 : (meterHoldMs <= 2000 ? 0 : 1000);
        meterHoldButton.setButtonText(meterHoldMs <= 0 ? "INF" : (meterHoldMs <= 1000 ? "1s" : "2s"));
        holdInputTicks = { 0, 0 };
        holdOutputTicks = { 0, 0 };
    };
    canvas->addAndMakeVisible(meterHoldButton);
    auto showCompareSlot = [this](int slot)
    {
        processor.switchCompareSlot(slot);
        if (eqGraph != nullptr)
            eqGraph->repaint();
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

    for (auto* hidden : { &slotA, &slotB, &matchButton, &deltaButton, &inputLink, &outputLink })
        hidden->setVisible(false);
    undoButton.setVisible(true);
    redoButton.setVisible(true);
    ditherBox.setVisible(false);
    monitorBox.setVisible(false);
    loudnessBox.setVisible(false);
    inputGainRight.setVisible(false);
    outputGainRight.setVisible(false);
    gateHysteresis.setVisible(false);
    satTone.setVisible(false);
    limiterAttack.setVisible(false);
    limiterRelease.setVisible(false);
    limiterLink.setVisible(false);
    for (int band = 0; band < 6; ++band)
        eqBandMode[(size_t) band].setVisible(false);

    setResizable(true, true);
    constexpr float minScale = 0.6f;
    setResizeLimits(juce::roundToInt(designWidth * minScale), juce::roundToInt(designHeight * minScale), 1920, 1229);
    if (auto* sizeLimits = getConstrainer())
        sizeLimits->setFixedAspectRatio((double) designWidth / (double) designHeight);
    float startScale = 0.75f;
    if (auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
    {
       #if JUCE_MAJOR_VERSION >= 9
        const auto area = display->userBounds;
       #else
        const auto area = display->userArea;
       #endif
        startScale = juce::jlimit(minScale, 0.75f, juce::jmin(
            area.getWidth() * 0.7f / (float) designWidth,
            area.getHeight() * 0.7f / (float) designHeight));
    }
    const int startWidth = juce::roundToInt((float) designWidth * startScale);
    const int startHeight = juce::roundToInt((float) designHeight * startScale);
    setSize(startWidth, startHeight);
    startTimerHz(60);
    setOpaque(true);
}

M4NUVOK4LZAudioProcessorEditor::~M4NUVOK4LZAudioProcessorEditor()
{
    openGLContext.detach();
    auto dropReset = [this](juce::Slider& slider)
    {
        if (originResetListener != nullptr)
            slider.removeMouseListener(originResetListener.get());
    };
    dropReset(inputGain);
    dropReset(inputGainRight);
    dropReset(outputLevel);
    dropReset(outputGainRight);
    dropReset(gateThreshold);
    dropReset(gateAttack);
    dropReset(gateHold);
    dropReset(gateRelease);
    dropReset(gateRange);
    dropReset(gateHysteresis);
    dropReset(compThreshold);
    dropReset(compRatio);
    dropReset(compAttack);
    dropReset(compRelease);
    dropReset(satDrive);
    dropReset(satMode);
    dropReset(satTone);
    dropReset(satMix);
    dropReset(deEssFreq);
    dropReset(deEssThreshold);
    dropReset(deEssRange);
    dropReset(deEssAmount);
    dropReset(limiterCeiling);
    dropReset(limiterAttack);
    dropReset(limiterRelease);
    dropReset(limiterLink);
    dropReset(imageWidth);
    dropReset(imageBass);
    dropReset(imageFreq);
    dropReset(imageBalance);
    for (int band = 0; band < 6; ++band)
    {
        dropReset(eqFreq[(size_t) band]);
        dropReset(eqGain[(size_t) band]);
        dropReset(eqQ[(size_t) band]);
    }
    processor.editorOpen.store(false, std::memory_order_relaxed);
    if (canvas != nullptr)
        canvas->setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

void M4NUVOK4LZAudioProcessorEditor::configureKnob(juce::Slider& slider)
{
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters(juce::MathConstants<float>::pi * 1.2f,
        juce::MathConstants<float>::pi * 2.8f, true);
    slider.setColour(juce::Slider::rotarySliderFillColourId, accent);
}

void M4NUVOK4LZAudioProcessorEditor::configureFader(juce::Slider& slider)
{
    slider.setSliderStyle(juce::Slider::LinearVertical);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
}

void M4NUVOK4LZAudioProcessorEditor::setParameter(const juce::String& id, float value)
{
    if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(processor.parameters.getParameter(id)))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

void M4NUVOK4LZAudioProcessorEditor::armOriginReset(juce::Slider& slider, const juce::String& id)
{
    slider.getProperties().set("paramId", id);
    slider.addMouseListener(originResetListener.get(), false);
}

void M4NUVOK4LZAudioProcessorEditor::restoreSliderOrigin(juce::Slider& slider)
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

void M4NUVOK4LZAudioProcessorEditor::applyPreset(int presetId)
{
    struct MasterPreset
    {
        float eq60, eq250, eq3500, eq12k;
        float compThreshold, compRatio, compAttack, compRelease;
        float satDrive, satMix;
        float width, bass;
        float clipMax;
    };

    // Thresholds are starting points for loud passages around -6 dBFS.
    // The listed gain-reduction targets still depend on the actual input level.
    static constexpr MasterPreset presets[] {
        {  0.0f,  0.0f,  0.0f,  0.0f,  -8.7f, 1.2f, 50.0f, 200.0f, 0.0f,  0.0f, 100.0f,   0.0f, 0.5f },
        {  0.5f, -0.8f,  0.5f,  0.5f, -10.3f, 2.0f, 25.0f, 100.0f, 1.5f, 15.0f, 105.0f,   0.0f, 2.0f },
        {  1.0f, -0.5f,  0.8f,  0.3f,  -9.3f, 2.0f, 40.0f, 120.0f, 1.0f, 10.0f, 100.0f,   0.0f, 2.0f },
        {  0.7f,  0.4f, -0.3f, -0.5f,  -9.3f, 1.5f, 30.0f, 180.0f, 2.0f, 25.0f, 100.0f,   0.0f, 1.0f },
        {  1.2f, -0.8f,  0.0f,  0.0f,  -9.3f, 1.5f, 40.0f, 150.0f, 0.8f, 10.0f, 100.0f,   0.0f, 1.0f },
        { -0.3f, -1.0f,  0.8f,  1.2f, -11.1f, 1.3f, 35.0f, 120.0f, 0.5f, 10.0f, 105.0f,   0.0f, 1.0f },
        {  0.0f, -0.3f,  0.3f,  0.6f,  -9.0f, 1.2f, 40.0f, 160.0f, 0.5f,  5.0f, 120.0f, 100.0f, 1.0f },
        {  0.0f,  0.0f,  0.0f,  0.0f,  -7.9f, 1.3f, 50.0f, 180.0f, 0.0f,  0.0f, 100.0f,   0.0f, 0.5f },
        { -0.3f, -0.7f,  1.0f,  0.5f,  -9.4f, 1.5f, 30.0f, 120.0f, 0.8f, 10.0f, 100.0f,   0.0f, 1.0f },
        {  0.0f,  0.0f,  0.0f,  0.0f, -10.3f, 1.3f, 40.0f, 150.0f, 0.0f,  0.0f, 100.0f,   0.0f, 0.5f }
    };

    const int index = juce::jlimit(1, 10, presetId) - 1;
    const auto& preset = presets[index];

    setParameter("globalBypass", 0.0f);
    setParameter("compareMatch", 0.0f);
    setParameter("compareDelta", 0.0f);
    setParameter("inputLink", 1.0f);
    setParameter("outputLink", 1.0f);
    setParameter("inputGain", 0.0f);
    setParameter("inputGainRight", 0.0f);
    setParameter("outputLevel", 0.0f);
    setParameter("outputGainRight", 0.0f);
    setParameter("eqModuleOn", 1.0f);
    setParameter("gateOn", presetId == 1 ? 0.0f : 1.0f);
    setParameter("gateThreshold", presetId == 7 ? -42.0f : -50.0f);
    setParameter("gateAttack", 6.0f);
    setParameter("gateHold", 45.0f);
    setParameter("gateRelease", 160.0f);
    setParameter("gateRange", presetId == 7 ? -18.0f : -28.0f);
    setParameter("gateHysteresis", 3.0f);
    setParameter("gateLink", 1.0f);
    setParameter("compOn", 1.0f);
    setParameter("deEssOn", presetId == 1 ? 0.0f : 1.0f);
    setParameter("deEssFreq", presetId == 6 ? 7200.0f : 6500.0f);
    setParameter("deEssThreshold", presetId == 9 ? -24.0f : -28.0f);
    setParameter("deEssRange", presetId == 9 ? 10.0f : 8.0f);
    setParameter("deEssAmount", presetId == 1 ? 0.0f : 55.0f);
    setParameter("deEssListen", 0.0f);
    setParameter("satOn", 1.0f);
    setParameter("imageOn", 1.0f);
    setParameter("clipOn", 1.0f);
    setParameter("clipMaxReduction", preset.clipMax);
    setParameter("limiterOn", 1.0f);

    const float frequencies[] { 60.0f, 250.0f, 1000.0f, 3500.0f, 8000.0f, 12000.0f };
    const float gains[] { preset.eq60, preset.eq250, 0.0f, preset.eq3500, 0.0f, preset.eq12k };
    for (int band = 0; band < 6; ++band)
    {
        const auto n = juce::String(band + 1);
        setParameter("eq" + n + "Freq", frequencies[band]);
        setParameter("eq" + n + "Gain", gains[band]);
        setParameter("eq" + n + "Q", 0.7f);
        setParameter("eq" + n + "On", 1.0f);
        setParameter("eq" + n + "Mode", 0.0f);
        setParameter("eq" + n + "Type", 0.0f);
    }

    setParameter("compThreshold", preset.compThreshold);
    setParameter("compRatio", preset.compRatio);
    setParameter("compAttack", preset.compAttack);
    setParameter("compRelease", preset.compRelease);
    setParameter("compScFreq", 20.0f);
    setParameter("compKnee", 6.0f);
    setParameter("compMakeup", 0.0f);
    setParameter("compDetect", 2.0f);
    setParameter("deEssAttack", 1.2f);
    setParameter("deEssRelease", 60.0f);
    setParameter("chainMix", 100.0f);
    setParameter("satDrive", preset.satDrive);
    setParameter("satType", 1.0f);
    setParameter("satTone", 2500.0f);
    setParameter("satMix", preset.satMix);
    setParameter("imageWidth", preset.width);
    setParameter("imageBass", preset.bass);
    setParameter("imageFreq", 120.0f);
    setParameter("imageBalance", 0.0f);
    setParameter("limiterCeiling", -1.0f);
    setParameter("limiterAttack", 1.0f);
    setParameter("limiterRelease", 100.0f);
    setParameter("limiterAutoRelease", 1.0f);
    setParameter("limiterLink", 100.0f);
    setParameter("ditherMode", 0.0f);
    setParameter("monitorMode", 0.0f);
    processor.capturePresetOrigin();
    deletePresetButton.setEnabled(false);
}




juce::String M4NUVOK4LZAudioProcessorEditor::currentPresetName() const
{
    auto name = presetBox.getText().trim();

    if (name.startsWith("* "))
        name = name.substring(2).trim();

    return name;
}

juce::String M4NUVOK4LZAudioProcessorEditor::currentPresetKey() const
{
    const int selected = presetBox.getSelectedId();

    if (selected >= 1 && selected <= 10)
        return "F" + juce::String(selected);

    if (selected >= 100)
        return "U:" + currentPresetName();

    return {};
}

int M4NUVOK4LZAudioProcessorEditor::presetIdForKey(
    const juce::String& key) const
{
    if (key.startsWith("F"))
    {
        const int id = key.substring(1).getIntValue();
        return (id >= 1 && id <= 10) ? id : 0;
    }

    if (key.startsWith("U:"))
    {
        const auto presetName = key.substring(2);
        const auto presets = processor.listUserPresets();
        const int index = presets.indexOf(presetName);

        return index >= 0 ? 100 + index : 0;
    }

    return 0;
}



juce::StringArray M4NUVOK4LZAudioProcessorEditor::loadFavorites() const
{
    juce::StringArray names;
    const auto file = processor.userPresetDirectory().getChildFile("favorites.txt");
    if (file.existsAsFile())
        names.addLines(file.loadFileAsString());
    names.trim();
    names.removeEmptyStrings();
    return names;
}

void M4NUVOK4LZAudioProcessorEditor::storeFavorites(const juce::StringArray& names) const
{
    processor.userPresetDirectory().getChildFile("favorites.txt").replaceWithText(names.joinIntoString("\n"));
}

bool M4NUVOK4LZAudioProcessorEditor::presetIsDirty() const
{
    for (auto* raw : processor.getParameters())
    {
        auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(raw);
        if (parameter == nullptr)
            continue;
        const float current = parameter->convertFrom0to1(parameter->getValue());
        if (std::abs(current - processor.presetOriginValue(parameter->getParameterID())) > 0.0005f)
            return true;
    }
    return false;
}

void M4NUVOK4LZAudioProcessorEditor::refreshPresetBox(int selectedId)
{
    const auto favorites = loadFavorites();
    const auto userPresets = processor.listUserPresets();
    presetBox.clear(juce::dontSendNotification);

    auto labelFor = [&](const juce::String& key, const juce::String& name)
    {
        return favorites.contains(key) ? "* " + name : name;
    };

    juce::Array<int> listed;
    auto addPresetItem = [&](const juce::String& key, const juce::String& name, int id)
    {
        if (listed.contains(id))
            return;
        presetBox.addItem(labelFor(key, name), id);
        listed.add(id);
    };

    if (! favorites.isEmpty())
    {
        presetBox.addSectionHeading("Favorites");
        const juce::String names[] { "Init Vocal", "Clean Lead", "Broadcast", "Warm Tape", "Intimate",
            "Pop Bright", "Rap Forward", "Soft Ballad", "Aggressive", "Spoken Word" };
        for (int id = 1; id <= 10; ++id)
            if (favorites.contains("F" + juce::String(id)))
                addPresetItem("F" + juce::String(id), names[id - 1], id);
        for (int index = 0; index < userPresets.size(); ++index)
            if (favorites.contains("U:" + userPresets[index]))
                addPresetItem("U:" + userPresets[index], userPresets[index], 100 + index);
        presetBox.addSeparator();
    }

    auto addCategory = [&](const juce::String& heading, std::initializer_list<std::pair<int, const char*>> items)
    {
        bool any = false;
        for (const auto& item : items)
            any = any || ! listed.contains(item.first);
        if (! any)
            return;
        presetBox.addSectionHeading(heading);
        for (const auto& item : items)
            addPresetItem("F" + juce::String(item.first), item.second, item.first);
    };
    addCategory("Init", { { 1, "Init Vocal" } });
    addCategory("Clean", { { 2, "Clean Lead" }, { 3, "Broadcast" }, { 10, "Spoken Word" } });
    addCategory("Character", { { 4, "Warm Tape" }, { 5, "Intimate" }, { 8, "Soft Ballad" } });
    addCategory("Forward", { { 6, "Pop Bright" }, { 7, "Rap Forward" }, { 9, "Aggressive" } });
    bool anyUser = false;
    for (int index = 0; index < userPresets.size(); ++index)
        anyUser = anyUser || ! listed.contains(100 + index);
    if (anyUser)
    {
        presetBox.addSeparator();
        presetBox.addSectionHeading("User");
        for (int index = 0; index < userPresets.size(); ++index)
            addPresetItem("U:" + userPresets[index], userPresets[index], 100 + index);
    }
    if (selectedId > 0)
        presetBox.setSelectedId(selectedId, juce::dontSendNotification);
    favoriteButton.setToggleState(favorites.contains(currentPresetKey()), juce::dontSendNotification);
    deletePresetButton.setEnabled(presetBox.getSelectedId() >= 100);
}

void M4NUVOK4LZAudioProcessorEditor::stepPreset(int direction)
{
    juce::Array<int> ids;
    for (int index = 0; index < presetBox.getNumItems(); ++index)
        ids.addIfNotAlreadyThere(presetBox.getItemId(index));
    if (ids.isEmpty())
        return;
    int position = ids.indexOf(presetBox.getSelectedId());
    if (position < 0)
        position = 0;
    position = (position + direction + ids.size()) % ids.size();
    presetBox.setSelectedId(ids[position], juce::sendNotificationSync);
}

void M4NUVOK4LZAudioProcessorEditor::toggleFavorite()
{
    const auto key = currentPresetKey();
    if (key.isEmpty())
        return;
    auto favorites = loadFavorites();
    if (favorites.contains(key))
        favorites.removeString(key);
    else
        favorites.add(key);
    storeFavorites(favorites);
    refreshPresetBox(presetBox.getSelectedId());
}

void M4NUVOK4LZAudioProcessorEditor::saveCurrentPreset()
{
    if (presetBox.getSelectedId() >= 100)
    {
        const auto name = currentPresetName();
        if (processor.saveUserPreset(name))
        {
            processor.capturePresetOrigin();
            presetDirty = false;
            refreshPresetBox(presetBox.getSelectedId());
        }
        return;
    }
    saveUserPreset();
}

void M4NUVOK4LZAudioProcessorEditor::saveUserPreset()
{
    auto* window = new juce::AlertWindow("Save Preset", "Name for this user preset.", juce::MessageBoxIconType::NoIcon);
    window->addTextEditor("name", "My Vocal");
    window->setMessage("Name for this user preset. An existing name is overwritten.");
    window->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    window->enterModalState(true, juce::ModalCallbackFunction::create([this, window](int result)
    {
        if (result == 1)
        {
            const auto name = window->getTextEditorContents("name").trim();
            if (processor.saveUserPreset(name))
            {
                refreshPresetBox();
                const auto names = processor.listUserPresets();
                const int index = names.indexOf(juce::File::createLegalFileName(name));
                if (index >= 0)
                    presetBox.setSelectedId(100 + index, juce::dontSendNotification);
                deletePresetButton.setEnabled(index >= 0);
                processor.capturePresetOrigin();
                presetDirty = false;
            }
        }
    }), true);
}

void M4NUVOK4LZAudioProcessorEditor::deleteUserPreset()
{
    if (presetBox.getSelectedId() < 100)
        return;
    const auto name = currentPresetName();
    if (processor.deleteUserPreset(name))
    {
        refreshPresetBox(1);
        applyPreset(1);
        deletePresetButton.setEnabled(false);
    }
}

void M4NUVOK4LZAudioProcessorEditor::timerCallback()
{
    processor.updateSpectrum();
    auto follow = [](float& shown, float target)
    {
        shown = target > shown ? target : juce::jmax(target, shown - 2.4f);
    };
    auto hold = [this](float& shown, int& ticks, float target)
    {
        if (target >= shown - 0.1f)
        {
            shown = target;
            ticks = meterHoldMs <= 0 ? 1 : juce::jmax(1, meterHoldMs * 60 / 1000);
        }
        else if (meterHoldMs <= 0)
            return;
        else if (--ticks <= 0)
            shown = juce::jmax(target, shown - 0.35f);
    };

    for (int channel = 0; channel < 2; ++channel)
    {
        follow(shownInput[(size_t) channel], processor.inputPeakDb[(size_t) channel].load(std::memory_order_relaxed));
        follow(shownOutput[(size_t) channel], processor.outputPeakDb[(size_t) channel].load(std::memory_order_relaxed));
        shownInputRms[(size_t) channel] += (processor.inputRmsDb[(size_t) channel].load(std::memory_order_relaxed) - shownInputRms[(size_t) channel]) * 0.25f;
        shownOutputRms[(size_t) channel] += (processor.outputRmsDb[(size_t) channel].load(std::memory_order_relaxed) - shownOutputRms[(size_t) channel]) * 0.25f;
        if (shownInput[(size_t) channel] >= holdInput[(size_t) channel] - 0.1f)
            holdInputTicks[(size_t) channel] = juce::jmax(1, meterHoldMs * 60 / 1000);
        if (shownOutput[(size_t) channel] >= holdOutput[(size_t) channel] - 0.1f)
            holdOutputTicks[(size_t) channel] = juce::jmax(1, meterHoldMs * 60 / 1000);
        hold(holdInput[(size_t) channel], holdInputTicks[(size_t) channel], shownInput[(size_t) channel]);
        hold(holdOutput[(size_t) channel], holdOutputTicks[(size_t) channel], shownOutput[(size_t) channel]);
        const float limiter = processor.limiterReductionDb[(size_t) channel].load(std::memory_order_relaxed);
        if (limiter < shownLimiterReduction[(size_t) channel])
            shownLimiterReduction[(size_t) channel] = limiter;
        else
            shownLimiterReduction[(size_t) channel] += (limiter - shownLimiterReduction[(size_t) channel]) * 0.12f;
    }
    const float reduction = processor.reductionDb.load(std::memory_order_relaxed);
    shownCompReduction += (reduction - shownCompReduction) * 0.35f;
    const float clipReduction = processor.clipReductionDb.load(std::memory_order_relaxed);
    if (clipReduction < shownClipReduction)
        shownClipReduction = clipReduction;
    else
        shownClipReduction += (clipReduction - shownClipReduction) * 0.18f;
    shownInputCorrelation += (processor.inputCorrelation.load(std::memory_order_relaxed) - shownInputCorrelation) * 0.22f;
    shownOutputCorrelation += (processor.outputCorrelation.load(std::memory_order_relaxed) - shownOutputCorrelation) * 0.22f;
    shownMidLevel += (processor.outputMidLevel.load(std::memory_order_relaxed) - shownMidLevel) * 0.28f;
    shownSideLevel += (processor.outputSideLevel.load(std::memory_order_relaxed) - shownSideLevel) * 0.28f;
    shownInputTruePeak = juce::jmax(processor.inputTruePeakDb.load(std::memory_order_relaxed), shownInputTruePeak - 0.4f);
    shownOutputTruePeak = juce::jmax(processor.outputTruePeakDb.load(std::memory_order_relaxed), shownOutputTruePeak - 0.4f);
    shownInputLufsS += (processor.inputLufsS.load(std::memory_order_relaxed) - shownInputLufsS) * 0.2f;
    shownOutputLufsS += (processor.outputLufsS.load(std::memory_order_relaxed) - shownOutputLufsS) * 0.2f;
    shownOutputLufsM += (processor.outputLufsM.load(std::memory_order_relaxed) - shownOutputLufsM) * 0.25f;
    shownOutputLufsI = processor.outputLufsI.load(std::memory_order_relaxed);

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
    for (int band = 0; band < 6; ++band)
    {
        const int mode = juce::jlimit(0, 2, juce::roundToInt(readValue(processor.parameters, "eq" + juce::String(band + 1) + "Mode")));
        eqBandMode[(size_t) band].setButtonText(mode == 1 ? "M" : (mode == 2 ? "S" : "ST"));
        if (eqGraph != nullptr && band == eqGraph->selectedBand())
            eqModeButton.setButtonText(mode == 1 ? "M" : (mode == 2 ? "S" : "ST"));
        const int type = EqResponse::allowedType(band, juce::roundToInt(readValue(processor.parameters, "eq" + juce::String(band + 1) + "Type")));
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
    shownGateGain += (processor.gateGain.load(std::memory_order_relaxed) - shownGateGain) * 0.35f;
    shownDeEssReduction += (processor.deEssReductionDb.load(std::memory_order_relaxed) - shownDeEssReduction) * 0.35f;
    followLamp(shownGateLamp, processing && signalPresent && readValue(processor.parameters, "gateOn") > 0.5f
        ? juce::jlimit(0.0f, 1.0f, 1.0f - shownGateGain) : 0.0f);
    followLamp(shownCompLamp, processing && signalPresent && readValue(processor.parameters, "compOn") > 0.5f
        ? juce::jlimit(0.0f, 1.0f, processor.reductionDb.load(std::memory_order_relaxed) / 6.0f) : 0.0f);
    followLamp(shownDeEssLamp, processing && signalPresent && readValue(processor.parameters, "deEssOn") > 0.5f
        ? juce::jlimit(0.0f, 1.0f, shownDeEssReduction / 8.0f) : 0.0f);
    const bool autoRelease = readValue(processor.parameters, "limiterAutoRelease") > 0.5f;
    limiterRelease.textFromValueFunction = [autoRelease](double value)
    {
        return autoRelease ? juce::String("Auto") : milliseconds(value);
    };
    limiterRelease.updateText();
    followLamp(shownLimiterLamp, processing && signalPresent && readValue(processor.parameters, "limiterOn") > 0.5f
        && limiterGr < -0.12f
        ? juce::jlimit(0.0f, 1.0f, -limiterGr / 6.0f) : 0.0f);
    followLamp(shownClipLamp, processing && signalPresent && readValue(processor.parameters, "clipOn") > 0.5f
        ? processor.clipActivity.load(std::memory_order_relaxed) : 0.0f);
    followLamp(shownImageLamp, processing && readValue(processor.parameters, "imageOn") > 0.5f
        ? processor.imageActivity.load(std::memory_order_relaxed) : 0.0f);
    shownOutputClip = processor.outputClipped.load(std::memory_order_relaxed);
    const int detect = juce::jlimit(0, 2, juce::roundToInt(readValue(processor.parameters, "compDetect")));
    compDetectButton.setButtonText(detect == 0 ? "PEAK" : detect == 1 ? "RMS" : "BLND");

    presetDirty = presetIsDirty();
    activityPhase += 0.18f;
    if (canvas != nullptr)
        canvas->repaint();
}

void M4NUVOK4LZAudioProcessorEditor::drawFrame(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title, juce::Colour tone) const
{
    juce::ignoreUnused(tone);
    auto bounds = area.toFloat();
    g.setColour(juce::Colours::black.withAlpha(0.62f));
    g.fillRoundedRectangle(bounds.translated(0.0f, 2.0f), 2.5f);
    juce::ColourGradient face(juce::Colour(0xff16191c), bounds.getX(), bounds.getY(),
        juce::Colour(0xff08090b), bounds.getX(), bounds.getBottom(), false);
    g.setGradientFill(face);
    g.fillRoundedRectangle(bounds, 2.5f);
    drawBrushed(g, bounds.reduced(1.0f), 0.55f);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.drawRoundedRectangle(bounds.reduced(1.2f), 2.0f, 2.2f);
    g.setColour(juce::Colour(0xff59616a));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 2.5f, 1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.035f));
    g.drawRoundedRectangle(bounds.reduced(2.0f), 1.8f, 0.7f);
    drawBevel(g, bounds, 6.0f);
    if (title.isNotEmpty())
    {
        g.setColour(tone.withAlpha(0.68f));
        g.fillRoundedRectangle(bounds.getX() + 12.0f, bounds.getY() + 2.0f, 26.0f, 1.5f, 0.75f);
        g.setColour(steel);
        g.setFont(font(11.5f, true));
        drawTracked(g, title, bounds.reduced(12.0f, 8.0f).removeFromTop(14.0f), 1.45f);
    }
}

void M4NUVOK4LZAudioProcessorEditor::drawMeter(juce::Graphics& g, juce::Rectangle<int> area,
    float leftDb, float rightDb, float leftRms, float rightRms, float leftHold, float rightHold, float floorDb, bool scaleOnRight,
    bool leftClip, bool rightClip) const
{
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRoundedRectangle(area.toFloat().expanded(3.0f, 4.0f), 2.0f);
    g.setColour(juce::Colour(0xff101316));
    g.fillRoundedRectangle(area.toFloat().expanded(2.0f, 3.0f), 2.0f);
    g.setColour(juce::Colour(0xff3a4046));
    g.drawRoundedRectangle(area.toFloat().expanded(2.0f, 3.0f), 2.0f, 1.0f);

    auto scale = scaleOnRight
        ? juce::Rectangle<int>(area.getRight() + 3, area.getY(), 26, area.getHeight())
        : juce::Rectangle<int>(area.getX() - 28, area.getY(), 26, area.getHeight());
    g.setFont(font(9.0f));
    const float scaleStep = area.getHeight() < 160 ? 12.0f : 6.0f;
    for (float db = 0.0f; db >= floorDb; db -= scaleStep)
    {
        const float level = juce::jlimit(0.0f, 1.0f, (db - floorDb) / -floorDb);
        const float y = (float) area.getBottom() - level * (float) area.getHeight();
        const int labelY = juce::jlimit(area.getY(), area.getBottom() - 10, juce::roundToInt(y) - 5);
        g.setColour(db >= -6.0f ? meterRed : (db >= -18.0f ? meterOrange : steel.withAlpha(0.78f)));
        g.drawText(juce::String(juce::roundToInt(db)), scale.withY(labelY).withHeight(11),
            scaleOnRight ? juce::Justification::centredLeft : juce::Justification::centredRight, false);
        g.setColour(steel.withAlpha(0.30f));
        const float tickX = scaleOnRight ? (float) area.getRight() + 1.0f : (float) area.getX() - 4.0f;
        g.drawHorizontalLine(juce::roundToInt(y), tickX, tickX + 3.0f);
    }

    auto colourForDb = [](float db)
    {
        if (db >= -6.0f) return meterRed;
        if (db >= -18.0f) return meterOrange;
        return meterGreen;
    };

    auto drawBar = [&](juce::Rectangle<int> bar, float db, float rmsDb, float holdDb, bool clipped)
    {
        auto well = bar.toFloat().reduced(0.5f, 0.0f);
        g.setColour(juce::Colour(0xff050607));
        g.fillRect(well);

        const float level = juce::jlimit(0.0f, 1.0f, (db - floorDb) / -floorDb);
        const float rmsLevel = juce::jlimit(0.0f, 1.0f, (rmsDb - floorDb) / -floorDb);
        constexpr int segments = 48;
        constexpr float gap = 1.0f;
        const float segmentHeight = (well.getHeight() - gap * (float) (segments - 1)) / (float) segments;
        const float fillTop = well.getBottom() - level * well.getHeight();

        for (int segment = 0; segment < segments; ++segment)
        {
            const float y = well.getBottom() - (float) (segment + 1) * segmentHeight - (float) segment * gap;
            juce::Rectangle<float> piece(well.getX() + 1.2f, y, juce::jmax(1.0f, well.getWidth() - 2.4f), juce::jmax(1.0f, segmentHeight));
            const float segmentDb = floorDb + ((float) segment + 0.5f) / (float) segments * -floorDb;
            const auto litColour = colourForDb(segmentDb);
            const bool lit = piece.getBottom() > fillTop + 0.4f && level > 0.001f;
            g.setColour(lit ? litColour : litColour.withAlpha(0.10f));
            g.fillRect(piece);
        }

        if (rmsLevel > 0.001f)
        {
            const float rmsY = juce::jlimit(well.getY() + 1.0f, well.getBottom() - 2.0f, well.getBottom() - rmsLevel * well.getHeight());
            g.setColour(text.withAlpha(0.9f));
            g.fillRect(well.getX() + 1.0f, rmsY, juce::jmax(1.0f, well.getWidth() - 2.0f), 1.5f);
        }

        const float holdLevel = juce::jlimit(0.0f, 1.0f, (holdDb - floorDb) / -floorDb);
        if (holdLevel > 0.001f)
        {
            const float holdY = juce::jlimit(well.getY() + 1.0f, well.getBottom() - 2.0f, well.getBottom() - holdLevel * well.getHeight());
            g.setColour(holdDb >= -6.0f ? meterRed : text);
            g.fillRect(well.getX() + 0.6f, holdY, juce::jmax(1.0f, well.getWidth() - 1.2f), 1.8f);
        }

        g.setColour(clipped ? meterRed : juce::Colour(0xff2a2e33));
        g.fillRect(well.getX() + 1.0f, well.getY() + 1.0f, well.getWidth() - 2.0f, 3.0f);
        g.setColour(juce::Colour(0xff2a2e33));
        g.drawRect(well, 1.0f);
    };

    const int gap = 5;
    const int barWidth = juce::jmax(8, (area.getWidth() - gap) / 2);
    auto left = juce::Rectangle<int>(area.getX(), area.getY(), barWidth, area.getHeight());
    auto right = juce::Rectangle<int>(area.getRight() - barWidth, area.getY(), barWidth, area.getHeight());
    drawBar(left, leftDb, leftRms, leftHold, leftClip);
    drawBar(right, rightDb, rightRms, rightHold, rightClip);

    g.setColour(steel);
    g.setFont(font(9.0f, true));
    g.drawText("L", left.getX(), left.getY() - 13, left.getWidth(), 12, juce::Justification::centred, false);
    g.drawText("R", right.getX(), right.getY() - 13, right.getWidth(), 12, juce::Justification::centred, false);
}

void M4NUVOK4LZAudioProcessorEditor::drawCorrelation(juce::Graphics& g, juce::Rectangle<int> area, float correlation, float peakDb, bool alignRight) const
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
        g.setColour(value < 0.0f ? meterRed : steel);
        g.fillRect(juce::Rectangle<float>(std::min(zeroX, x), (float) bar.getY() + 1.0f, std::abs(x - zeroX), (float) bar.getHeight() - 2.0f));
        g.setColour(text);
        g.fillRect(x - 1.0f, (float) bar.getY(), 2.0f, (float) bar.getHeight());
    }

    g.setColour(live ? text : dim);
    g.setFont(font(10.0f, true));
    const juce::String reading = live ? ((value >= 0.0f ? "+" : "") + juce::String(value, 2) + "  " + meaning) : meaning;
    g.drawText(reading, area, juce::Justification::centred, false);
}

void M4NUVOK4LZAudioProcessorEditor::drawCaption(juce::Graphics&, juce::Rectangle<int>, const juce::String&, const juce::String&) const
{
}

void M4NUVOK4LZAudioProcessorEditor::drawStereoField(juce::Graphics& g, juce::Rectangle<int> area) const
{
    if (area.isEmpty())
        return;

    auto bounds = area.toFloat();
    juce::ColourGradient well(juce::Colour(0xff1c2126), bounds.getX(), bounds.getY(),
        juce::Colour(0xff08090b), bounds.getX(), bounds.getBottom(), false);
    g.setGradientFill(well);
    g.fillRoundedRectangle(bounds, 4.0f);
    drawBrushed(g, bounds.reduced(1.0f), 0.4f);
    g.setColour(juce::Colour(0xff4a5158));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.06f));
    g.drawLine(bounds.getX() + 8.0f, bounds.getY() + 1.2f, bounds.getRight() - 8.0f, bounds.getY() + 1.2f, 1.0f);

    auto plot = area.reduced(10, 8);
    auto readout = plot.removeFromBottom(30);
    auto meter = plot.removeFromBottom(16);
    const float maxWidth = juce::jmax(40.0f, (float) plot.getWidth() - 18.0f);
    const float maxHeight = juce::jmax(40.0f, (float) plot.getHeight() - 8.0f);
    const float scopeWidth = juce::jmin(maxWidth, maxHeight * 1.22f);
    const float scopeHeight = juce::jmin(maxHeight, maxWidth / 1.22f);
    auto scope = juce::Rectangle<float>(scopeWidth, scopeHeight).withCentre(plot.toFloat().getCentre());
    const auto centre = scope.getCentre();
    const float radiusX = scope.getWidth() * 0.5f;
    const float radiusY = scope.getHeight() * 0.5f;

    g.setColour(juce::Colours::black.withAlpha(0.48f));
    g.fillEllipse(scope.translated(0.0f, 2.5f).expanded(6.0f));
    juce::ColourGradient bezel(juce::Colour(0xff59616a), scope.getX(), scope.getY(),
        juce::Colour(0xff111519), scope.getX(), scope.getBottom(), false);
    g.setGradientFill(bezel);
    g.fillEllipse(scope.expanded(5.0f));
    juce::ColourGradient glass(juce::Colour(0xff172027), centre.x, scope.getY(),
        juce::Colour(0xff05080b), centre.x, scope.getBottom(), false);
    g.setGradientFill(glass);
    g.fillEllipse(scope);
    g.setColour(juce::Colours::white.withAlpha(0.075f));
    g.drawEllipse(scope.reduced(1.5f), 1.0f);

    // Precision grid: three elliptical rings, centre axes and diagonal stereo guides.
    for (float ring : { 0.34f, 0.67f, 1.0f })
    {
        const auto ringBounds = scope.withSizeKeepingCentre(scopeWidth * ring, scopeHeight * ring);
        g.setColour(steel.withAlpha(ring >= 0.99f ? 0.38f : 0.17f));
        g.drawEllipse(ringBounds, ring >= 0.99f ? 1.15f : 0.8f);
    }

    g.setColour(steel.withAlpha(0.36f));
    g.drawLine(centre.x, scope.getY() + 5.0f, centre.x, scope.getBottom() - 5.0f, 1.0f);
    g.drawLine(scope.getX() + 5.0f, centre.y, scope.getRight() - 5.0f, centre.y, 1.0f);
    g.setColour(steel.withAlpha(0.20f));
    const float guideX = radiusX * 0.72f;
    const float guideY = radiusY * 0.72f;
    g.drawLine(centre.x - guideX, centre.y - guideY, centre.x + guideX, centre.y + guideY, 1.0f);
    g.drawLine(centre.x + guideX, centre.y - guideY, centre.x - guideX, centre.y + guideY, 1.0f);

    for (int tick = 0; tick < 16; ++tick)
    {
        const float angle = juce::MathConstants<float>::twoPi * (float) tick / 16.0f
            - juce::MathConstants<float>::halfPi;
        const float outerX = std::cos(angle) * (radiusX - 1.5f);
        const float outerY = std::sin(angle) * (radiusY - 1.5f);
        const float inset = tick % 4 == 0 ? 8.0f : 4.5f;
        const float innerX = std::cos(angle) * (radiusX - inset);
        const float innerY = std::sin(angle) * (radiusY - inset);
        g.setColour(steel.withAlpha(tick % 4 == 0 ? 0.48f : 0.22f));
        g.drawLine(centre.x + innerX, centre.y + innerY,
            centre.x + outerX, centre.y + outerY, tick % 4 == 0 ? 1.2f : 0.8f);
    }

    const int filled = processor.stereoScopeFilled.load(std::memory_order_relaxed);
    const int write = processor.stereoScopeWrite.load(std::memory_order_acquire);
    const bool live = shownMidLevel > 0.0008f || shownSideLevel > 0.0008f;
    if (live && filled > 8)
    {
        const int count = juce::jmin(filled, M4NUVOK4LZAudioProcessor::stereoScopeSize);
        float peak = 0.0008f;
        for (int i = 0; i < count; ++i)
        {
            const int index = (write - 1 - i + M4NUVOK4LZAudioProcessor::stereoScopeSize * 2) % M4NUVOK4LZAudioProcessor::stereoScopeSize;
            peak = juce::jmax(peak, std::abs(processor.stereoScopeLeft[(size_t) index].load(std::memory_order_relaxed)));
            peak = juce::jmax(peak, std::abs(processor.stereoScopeRight[(size_t) index].load(std::memory_order_relaxed)));
        }
        const float scaleX = (radiusX * 0.86f) / peak;
        const float scaleY = (radiusY * 0.86f) / peak;
        juce::Graphics::ScopedSaveState traceState(g);
        juce::Path traceClip;
        traceClip.addEllipse(scope.reduced(2.0f));
        g.reduceClipRegion(traceClip);
        bool started = false;
        juce::Point<float> previous;
        for (int i = count - 1; i >= 0; --i)
        {
            const int index = (write - 1 - i + M4NUVOK4LZAudioProcessor::stereoScopeSize * 2) % M4NUVOK4LZAudioProcessor::stereoScopeSize;
            const float left = processor.stereoScopeLeft[(size_t) index].load(std::memory_order_relaxed);
            const float right = processor.stereoScopeRight[(size_t) index].load(std::memory_order_relaxed);
            const float mid = 0.5f * (left + right);
            const float side = 0.5f * (left - right);
            const float x = centre.x + juce::jlimit(-radiusX * 0.92f, radiusX * 0.92f, side * scaleX);
            const float y = centre.y - juce::jlimit(-radiusY * 0.92f, radiusY * 0.92f, mid * scaleY);
            const juce::Point<float> point(x, y);
            const float age = 1.0f - (float) i / (float) juce::jmax(1, count - 1);
            if (std::abs(mid) < 0.0008f && std::abs(side) < 0.0008f)
            {
                started = false;
                continue;
            }
            if (started)
            {
                g.setColour(accent.withAlpha(0.10f + 0.22f * age));
                g.drawLine(previous.x, previous.y, point.x, point.y, 5.0f);
                g.setColour(accent.withAlpha(0.24f + 0.42f * age));
                g.drawLine(previous.x, previous.y, point.x, point.y, 2.4f);
                g.setColour(accentBright.withAlpha(0.42f + 0.52f * age));
                g.drawLine(previous.x, previous.y, point.x, point.y, 1.0f);
            }
            previous = point;
            started = true;
        }
    }

    g.setColour(dim);
    g.setFont(font(9.0f, true));
    g.drawText("M", juce::roundToInt(centre.x) - 10, juce::roundToInt(scope.getY()) - 12, 20, 12, juce::Justification::centred, false);
    g.drawText("S", juce::roundToInt(scope.getRight()) + 2, juce::roundToInt(centre.y) - 6, 14, 12, juce::Justification::centredLeft, false);
    g.drawText("L", juce::roundToInt(centre.x - guideX) - 16, juce::roundToInt(centre.y - guideY) - 12, 14, 12, juce::Justification::centred, false);
    g.drawText("R", juce::roundToInt(centre.x + guideX) + 2, juce::roundToInt(centre.y - guideY) - 12, 14, 12, juce::Justification::centred, false);

    const float corr = juce::jlimit(-1.0f, 1.0f, shownOutputCorrelation);
    auto corrBar = meter.reduced(18, 5).toFloat();
    g.setColour(juce::Colour(0xff0c0e10));
    g.fillRoundedRectangle(corrBar, 2.0f);
    g.setColour(steel.withAlpha(0.35f));
    g.drawRoundedRectangle(corrBar, 2.0f, 1.0f);
    const float midX = corrBar.getCentreX();
    g.setColour(steel.withAlpha(0.45f));
    g.drawLine(midX, corrBar.getY(), midX, corrBar.getBottom(), 1.0f);
    if (live)
    {
        const float x = midX + corr * (corrBar.getWidth() * 0.5f - 2.0f);
        g.setColour(corr < 0.0f ? juce::Colour(0xffc47a6a) : accent);
        g.fillRoundedRectangle(juce::Rectangle<float>(juce::jmin(midX, x), corrBar.getY() + 2.0f,
            std::abs(x - midX), corrBar.getHeight() - 4.0f), 1.0f);
    }
    g.setColour(dim);
    g.setFont(font(8.0f, true));
    g.drawText("-1", meter.getX() + 2, meter.getY(), 16, meter.getHeight(), juce::Justification::centredLeft, false);
    g.drawText("+1", meter.getRight() - 18, meter.getY(), 16, meter.getHeight(), juce::Justification::centredRight, false);

    juce::String midSideText = "--";
    if (live)
    {
        if (shownMidLevel <= 1.0e-4f)
            midSideText = shownSideLevel > 1.0e-4f ? "SIDE" : "0.00";
        else
            midSideText = juce::String(juce::jmin(99.9f, shownSideLevel / shownMidLevel), 2);
    }
    const float measuredWidth = (shownMidLevel + shownSideLevel) > 1.0e-6f
        ? 100.0f * shownSideLevel / (shownMidLevel + shownSideLevel) * 2.0f : 0.0f;
    juce::String phase = "NO SIGNAL";
    if (live)
    {
        if (corr >= 0.90f) phase = "IN PHASE";
        else if (corr >= 0.35f) phase = "STEREO";
        else if (corr >= 0.0f) phase = "WIDE";
        else phase = "OUT OF PHASE";
    }

    readout.reduce(4, 1);
    const int cell = readout.getWidth() / 4;
    auto drawReadout = [&](juce::Rectangle<int> slot, const juce::String& name, const juce::String& value)
    {
        g.setColour(dim);
        g.setFont(font(8.0f, true));
        g.drawText(name, slot.removeFromTop(11), juce::Justification::centred, false);
        g.setColour(live ? text : dim);
        g.setFont(font(10.0f, true));
        g.drawFittedText(value, slot, juce::Justification::centred, 1, 0.7f);
    };
    drawReadout(readout.removeFromLeft(cell), "CORR", live ? juce::String(corr, 2) : "--");
    drawReadout(readout.removeFromLeft(cell), "M/S", midSideText);
    drawReadout(readout.removeFromLeft(cell), "WIDTH", live ? juce::String(juce::roundToInt(measuredWidth)) + "%" : "--");
    drawReadout(readout, "PHASE", phase);
}

void M4NUVOK4LZAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::black);
}

void M4NUVOK4LZAudioProcessorEditor::paintInterface(juce::Graphics& g)
{
    const auto view = canvas != nullptr ? canvas->getLocalBounds() : getLocalBounds();
    g.fillAll(bg);
    juce::ColourGradient chassis(juce::Colour(0xff24282d), (float) view.getCentreX(), 0.0f,
        juce::Colour(0xff0c0e10), (float) view.getCentreX(), (float) view.getBottom(), false);
    g.setGradientFill(chassis);
    g.fillRect(view);
    drawBrushed(g, view.toFloat(), 1.0f);
    g.setColour(juce::Colour(0xff5a6168));
    g.drawRect(view.reduced(1), 1);
    g.setColour(juce::Colours::black.withAlpha(0.7f));
    g.drawRect(view, 2);
    g.setColour(juce::Colours::white.withAlpha(0.06f));
    g.drawLine(3.0f, 2.0f, (float) view.getRight() - 3.0f, 2.0f, 1.0f);
    drawScrew(g, 9.0f, 9.0f);
    drawScrew(g, (float) view.getRight() - 9.0f, 9.0f);
    drawScrew(g, 9.0f, (float) view.getBottom() - 9.0f);
    drawScrew(g, (float) view.getRight() - 9.0f, (float) view.getBottom() - 9.0f);

    g.setColour(juce::Colour(0xff2a2e33));
    g.fillRect((float) headerArea.getX(), (float) headerArea.getBottom() - 1.0f, (float) headerArea.getWidth(), 1.0f);

    // Original M4NU ENGINE wordmark, horizontal matte-black treatment.
    // The asset is kept under its existing project filename and embedded by JUCE BinaryData.
    static const juce::Image brandLogo = juce::ImageCache::getFromMemory(
        BinaryData::m4nu_engine_logo_png, BinaryData::m4nu_engine_logo_pngSize);
    if (brandLogo.isValid())
    {
        const auto logoBounds = juce::Rectangle<float>(
            (float) headerArea.getX() + 12.0f,
            (float) headerArea.getY() + 4.0f,
            116.0f,
            (float) headerArea.getHeight() - 8.0f);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImageWithin(brandLogo, juce::roundToInt(logoBounds.getX()),
            juce::roundToInt(logoBounds.getY()), juce::roundToInt(logoBounds.getWidth()),
            juce::roundToInt(logoBounds.getHeight()), juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize);
    }

    const bool satOn = readValue(processor.parameters, "satOn") > 0.5f;
    const float satLevel = processor.satActivity.load(std::memory_order_relaxed);
    juce::ignoreUnused(activityPhase);

    auto drawModule = [&](juce::Rectangle<int> area, const juce::String& title, juce::Colour tone)
    {
        juce::ignoreUnused(tone);
        if (area.isEmpty())
            return;
        auto bounds = area.toFloat();
        g.setColour(juce::Colours::black.withAlpha(0.7f));
        g.fillRoundedRectangle(bounds.translated(0.0f, 4.0f), 3.0f);
        juce::ColourGradient shell(juce::Colour(0xff2c3136), bounds.getX(), bounds.getY(),
            juce::Colour(0xff121518), bounds.getX(), bounds.getBottom(), false);
        g.setGradientFill(shell);
        g.fillRoundedRectangle(bounds, 3.0f);
        drawBrushed(g, bounds.reduced(1.0f), 1.0f);
        g.setColour(juce::Colour(0xff6a727a));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 3.0f, 1.15f);
        g.setColour(juce::Colours::black.withAlpha(0.5f));
        g.drawRoundedRectangle(bounds.reduced(2.2f), 2.0f, 1.2f);
        drawBevel(g, bounds, 8.0f);
        auto well = bounds.reduced(6.0f, 32.0f).withTrimmedBottom(6.0f);
        g.setColour(juce::Colours::black.withAlpha(0.28f));
        g.fillRoundedRectangle(well, 2.0f);
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.drawRoundedRectangle(well, 2.0f, 1.0f);
        drawScrew(g, bounds.getX() + 9.0f, bounds.getY() + 9.0f);
        drawScrew(g, bounds.getRight() - 9.0f, bounds.getY() + 9.0f);
        drawScrew(g, bounds.getX() + 9.0f, bounds.getBottom() - 9.0f);
        drawScrew(g, bounds.getRight() - 9.0f, bounds.getBottom() - 9.0f);
        g.setColour(text);
        g.setFont(font(13.0f, true));
        drawTracked(g, title, bounds.reduced(18.0f, 8.0f).removeFromTop(16.0f), 1.7f);
        g.setColour(juce::Colour(0xff2a2e33));
        g.fillRect(bounds.getX() + 16.0f, bounds.getY() + 30.0f, bounds.getWidth() - 32.0f, 1.0f);
    };
    drawModule(dynamicsArea, "DYNAMICS", steel);
    drawModule(toneArea, "TONE", steel);
    drawModule(spaceArea, "SPACE", steel);
    drawModule(characterArea, "CHARACTER", steel);

    drawFrame(g, eqArea, {}, steel);
    drawFrame(g, gateArea, "GATE", steel);
    drawFrame(g, compArea, "COMP", steel);
    drawFrame(g, deEssArea, "DE-ESS", steel);
    drawFrame(g, satArea, "SAT", steel);
    drawFrame(g, limArea, "LIMIT", steel);
    drawFrame(g, imageArea, "IMAGE", steel);
    drawFrame(g, inputArea, {}, steel);

    auto drawLamp = [&](juce::Rectangle<int> area, float level, juce::Colour tone)
    {
        const float glow = juce::jlimit(0.0f, 1.0f, level);
        const float x = (float) area.getX() + 78.0f;
        const float y = (float) area.getY() + 10.0f;
        juce::ignoreUnused(tone);
        g.setColour(juce::Colour(0xff1a1d21));
        g.fillEllipse(x - 1.5f, y - 1.5f, 9.0f, 9.0f);
        g.setColour(glow > 0.02f ? accent.withAlpha(0.35f + 0.65f * glow) : juce::Colour(0xff2a2e33));
        g.fillEllipse(x, y, 6.0f, 6.0f);
    };
    drawLamp(gateArea, shownGateLamp, accent);
    drawLamp(compArea, shownCompLamp, accent);
    drawLamp(deEssArea, shownDeEssLamp, accent);
    drawLamp(satArea, satOn ? satLevel : 0.0f, accent);
    drawLamp(limArea, juce::jmax(shownLimiterLamp, shownClipLamp), accent);
    drawLamp(imageArea, shownImageLamp, accent);

    auto drawActivity = [&](juce::Rectangle<int> area, float level)
    {
        const int width = juce::roundToInt((float) (area.getWidth() - 8) * juce::jlimit(0.0f, 1.0f, level));
        g.setColour(juce::Colour(0xff0a0c0e));
        g.fillRect(area.getX() + 4, area.getBottom() - 5, area.getWidth() - 8, 2);
        g.setColour(level > 0.02f ? accent : stroke);
        g.fillRect(area.getX() + 4, area.getBottom() - 5, juce::jmax(0, width), 2);
    };
    drawActivity(gateArea, shownGateLamp);
    drawActivity(compArea, shownCompLamp);
    drawActivity(deEssArea, shownDeEssLamp);
    drawActivity(satArea, satOn ? satLevel : 0.0f);
    drawActivity(limArea, juce::jmax(shownLimiterLamp, shownClipLamp));
    drawActivity(imageArea, shownImageLamp);

    if (! imageArea.isEmpty())
    {
        auto visual = imageArea.reduced(10, 28).removeFromTop(juce::jmax(228, imageArea.getHeight() * 58 / 100));
        drawStereoField(g, visual);
    }

    // The IN/OUT side meter rails are intentionally removed to reclaim horizontal space.

    auto knobCaption = [&](juce::Slider& slider, bool boxed)
    {
        if (! slider.isVisible() || slider.getName().isEmpty())
            return;
        auto bounds = slider.getBounds();
        const int captionWidth = juce::jmax(bounds.getWidth() + 16, 54);
        const int captionX = bounds.getCentreX() - captionWidth / 2;
        juce::ignoreUnused(boxed);
        g.setColour(steel);
        g.setFont(font(11.0f, true));
        g.drawText(slider.getName(), captionX, bounds.getY() - 15, captionWidth, 14, juce::Justification::centred, false);
        auto valueArea = juce::Rectangle<int>(captionX, bounds.getBottom() + 2, captionWidth, 15);
        juce::ColourGradient glass(juce::Colour(0xff15181b), (float) valueArea.getX(), (float) valueArea.getY(),
            juce::Colour(0xff090a0c), (float) valueArea.getX(), (float) valueArea.getBottom(), false);
        g.setGradientFill(glass);
        g.fillRoundedRectangle(valueArea.toFloat(), 2.0f);
        g.setColour(juce::Colour(0xff343a40));
        g.drawRoundedRectangle(valueArea.toFloat(), 2.0f, 1.0f);
        g.setColour(text);
        g.setFont(font(12.0f, true));
        g.drawText(slider.getTextFromValue(slider.getValue()), valueArea, juce::Justification::centred, false);
    };

    for (auto* knob : { &gateAttack, &gateHold, &gateRelease, &gateRange, &gateHysteresis,
            &compRatio, &compAttack, &compRelease, &compKnee, &compMakeup,
            &deEssFreq, &deEssThreshold, &deEssRange, &deEssAttack, &deEssRelease,
            &satDrive, &satMode, &satTone, &satMix, &limiterCeiling, &limiterAttack, &limiterRelease,
            &imageWidth, &imageBass, &imageFreq, &imageBalance, &compSc })
        knobCaption(*knob, false);
    for (auto* knob : { &inputGain, &gateThreshold, &compThreshold, &deEssAmount,
            &chainMix, &outputLevel })
        knobCaption(*knob, true);

    auto drawGr = [&](juce::Rectangle<int> area, const juce::String& label, float reductionDb)
    {
        const float amount = juce::jlimit(0.0f, 1.0f, reductionDb / 18.0f);
        g.setColour(dim);
        g.setFont(font(9.0f, true));
        g.drawText(label, area.getX() + 88, area.getY() + 7, juce::jmax(40, area.getWidth() - 186), 13, juce::Justification::centredRight, false);
        auto bar = juce::Rectangle<float>((float) area.getX() + 10.0f, (float) area.getBottom() - 12.0f,
            (float) area.getWidth() - 20.0f, 6.0f);
        g.setColour(juce::Colour(0xff07090b));
        g.fillRect(bar);
        g.setColour(reductionDb > 12.0f ? meterRed : (reductionDb > 6.0f ? meterOrange : steel));
        g.fillRect(bar.withWidth(bar.getWidth() * amount));
        g.setColour(steel.withAlpha(0.35f));
        for (float mark : { 0.0f, 6.0f, 12.0f, 18.0f })
        {
            const float x = bar.getX() + bar.getWidth() * (mark / 18.0f);
            g.drawVerticalLine(juce::roundToInt(x), bar.getY(), bar.getBottom());
        }
        g.setColour(juce::Colour(0xff2a2e33));
        g.drawRect(bar, 1.0f);
    };
    const float gateReduction = juce::jmax(0.0f, -juce::Decibels::gainToDecibels(juce::jmax(0.0001f, shownGateGain)));
    drawGr(compArea, "GR " + juce::String(shownCompReduction, 1) + " dB", shownCompReduction);
    drawGr(deEssArea, "GR " + juce::String(shownDeEssReduction, 1) + " dB", shownDeEssReduction);
    drawGr(gateArea, "GR " + juce::String(gateReduction, 1) + " dB", gateReduction);
    const float limiterGr = juce::jmax(0.0f, -juce::jmin(shownLimiterReduction[0], shownLimiterReduction[1]));
    drawGr(limArea, "GR " + juce::String(limiterGr, 1) + " dB", limiterGr);
    if (! limArea.isEmpty())
    {
        auto well = limArea.reduced(16, 36).removeFromTop(juce::jmax(48, limArea.getHeight() / 3)).toFloat();
        g.setColour(juce::Colour(0xff0a0b0d));
        g.fillRoundedRectangle(well, 4.0f);
        g.setColour(stroke);
        g.drawRoundedRectangle(well.reduced(0.5f), 4.0f, 1.0f);
        g.setColour(dim);
        g.setFont(font(9.0f, true));
        g.drawText("LIMITER REDUCTION", well.toNearestInt().removeFromTop(16), juce::Justification::centred, false);
        auto meter = well.reduced(14.0f, 22.0f);
        g.setColour(juce::Colour(0xff07090d));
        g.fillRoundedRectangle(meter, 3.0f);
        const float amount = juce::jlimit(0.0f, 1.0f, limiterGr / 12.0f);
        g.setColour(steel);
        g.fillRoundedRectangle(meter.withWidth(meter.getWidth() * amount), 3.0f);
        g.setColour(text);
        g.setFont(font(12.0f, true));
        g.drawText(juce::String(limiterGr, 1) + " dB", well.toNearestInt(), juce::Justification::centred, false);
    }
    {
        g.setColour(dim);
        g.setFont(font(9.0f, true));
        g.drawText("DRIVE " + signedDb(satDrive.getValue()), satArea.getX() + 88, satArea.getY() + 7,
            juce::jmax(40, satArea.getWidth() - 186), 13, juce::Justification::centredRight, false);
    }

    for (int band = 0; band < 6; ++band)
    {
        const auto tone = bandColour(band);
        const bool on = eqBandOn[(size_t) band].getToggleState();
        auto column = eqBandArea[(size_t) band];
        juce::ignoreUnused(tone);
        g.setColour(on ? steel : dim.withAlpha(0.45f));
        g.setFont(font(10.0f, true));
        g.drawText(bandRole(band), column.getX(), column.getY() + 1, column.getWidth(), 12,
            juce::Justification::centred, false);
        const float hz = readValue(processor.parameters, "eq" + juce::String(band + 1) + "Freq");
        const float gain = readValue(processor.parameters, "eq" + juce::String(band + 1) + "Gain");
        const float q = readValue(processor.parameters, "eq" + juce::String(band + 1) + "Q");
        g.setFont(font(10.0f));
        g.setColour(on ? text : dim);
        g.drawText(hertz(hz), column.getX(), column.getY() + 14, column.getWidth(), 12, juce::Justification::centred, false);
        g.drawText(signedDb(gain), column.getX(), column.getY() + 26, column.getWidth(), 12, juce::Justification::centred, false);
        g.setColour(dim);
        g.drawText("Q " + juce::String(q, 2), column.getX(), column.getY() + 38, column.getWidth(), 12, juce::Justification::centred, false);
    }

}

void M4NUVOK4LZAudioProcessorEditor::resized()
{
    if (canvas == nullptr)
        return;
    const float scale = juce::jmin((float) getWidth() / (float) designWidth,
                                   (float) getHeight() / (float) designHeight);
    const int scaledWidth = juce::roundToInt((float) designWidth * scale);
    const int scaledHeight = juce::roundToInt((float) designHeight * scale);
    canvas->setTransform(juce::AffineTransform::scale(scale));
    canvas->setBounds((getWidth() - scaledWidth) / 2, (getHeight() - scaledHeight) / 2, designWidth, designHeight);
    layoutInterface();
}

void M4NUVOK4LZAudioProcessorEditor::layoutInterface()
{
    if (canvas == nullptr)
        return;

    // Full-width module layout: both side meter rails and their readouts are removed.
    auto bounds = canvas->getLocalBounds().withTrimmedTop(0).withTrimmedBottom(14);
    headerArea = bounds.removeFromTop(36);
    bounds.removeFromTop(2);
    footerArea = {};
    inputArea = bounds.removeFromBottom(144);
    bounds.removeFromBottom(6);
    inputMeterArea = {};
    outputMeterArea = {};
    inputReadoutArea = {};
    outputReadoutArea = {};
    meterHoldButton.setVisible(false);

    const int gap = 6;
    dynamicsArea = bounds.removeFromLeft(300);
    bounds.removeFromLeft(gap);
    characterArea = bounds.removeFromRight(296);
    bounds.removeFromRight(gap);
    spaceArea = bounds.removeFromRight(272);
    bounds.removeFromRight(gap);
    toneArea = bounds;

    auto dynamicsInner = dynamicsArea.reduced(8, 34);
    const int dynGap = 8;
    const int dynHeight = (dynamicsInner.getHeight() - dynGap * 2) / 3;
    gateArea = dynamicsInner.removeFromTop(dynHeight);
    dynamicsInner.removeFromTop(dynGap);
    compArea = dynamicsInner.removeFromTop(dynHeight);
    dynamicsInner.removeFromTop(dynGap);
    deEssArea = dynamicsInner;

    eqArea = toneArea.reduced(0, 24);
    imageArea = spaceArea.reduced(8, 34);
    auto characterInner = characterArea.reduced(8, 34);
    satArea = characterInner.removeFromTop(characterInner.getHeight() / 2 - 4);
    characterInner.removeFromTop(8);
    limArea = characterInner;
    settingsArea = settingsOpen
        ? juce::Rectangle<int>(headerArea.getX() + 40, headerArea.getBottom() + 8, headerArea.getWidth() - 80, 430)
        : juce::Rectangle<int>(headerArea.getRight() - 360, headerArea.getBottom() + 8, 340, 92);

    constexpr int rowH = 32;
    constexpr int rowGap = 0;
    const int rowY = headerArea.getY() + (headerArea.getHeight() - rowH) / 2;
    int rowRight = characterArea.getRight();
    auto placeFromRight = [&](juce::Component& control, int width)
    {
        rowRight -= width;
        control.setBounds(rowRight, rowY, width, rowH);
        rowRight -= rowGap;
    };
    placeFromRight(presetNext, 32);
    constexpr int boxWidth = 280;
    placeFromRight(presetBox, boxWidth);
    placeFromRight(presetPrev, 32);
    // Keep the preset selector flush with the top edge of the header rail.
    const int presetTop = headerArea.getY();
    presetPrev.setBounds(presetPrev.getX(), presetTop, presetPrev.getWidth(), presetPrev.getHeight());
    presetBox.setBounds(presetBox.getX(), presetTop, presetBox.getWidth(), presetBox.getHeight());
    presetNext.setBounds(presetNext.getX(), presetTop, presetNext.getWidth(), presetNext.getHeight());
    placeFromRight(settingsButton, 48);
    placeFromRight(bypassButton, 48);
    placeFromRight(deletePresetButton, 48);
    placeFromRight(redoButton, 48);
    placeFromRight(undoButton, 48);
    placeFromRight(saveAsPresetButton, 36);
    placeFromRight(savePresetButton, 52);
    placeFromRight(favoriteButton, 40);
    slotA.setVisible(false);
    slotB.setVisible(false);
    bypassButton.setVisible(true);
    undoButton.setVisible(true);
    redoButton.setVisible(true);
    deletePresetButton.setVisible(true);
    settingsButton.setVisible(true);

    auto analyzer = eqArea.reduced(1, 1);
    auto bandStrip = analyzer.removeFromBottom(66);
    analyzer.removeFromBottom(2);
    if (eqGraph != nullptr)
        eqGraph->setBounds(analyzer);

    for (int band = 0; band < 6; ++band)
    {
        const int x0 = bandStrip.getX() + band * bandStrip.getWidth() / 6;
        const int x1 = bandStrip.getX() + (band + 1) * bandStrip.getWidth() / 6;
        auto column = juce::Rectangle<int>(x0, bandStrip.getY(), x1 - x0, bandStrip.getHeight());
        eqBandArea[(size_t) band] = column;
        eqBandOn[(size_t) band].setBounds(column.getRight() - 28, column.getBottom() - 18, 26, 16);
        eqBandMode[(size_t) band].setVisible(false);
        eqBandType[(size_t) band].setVisible(true);
        eqBandType[(size_t) band].setBounds(column.getX() + 2, column.getBottom() - 18, juce::jmax(28, column.getWidth() - 32), 16);
        eqFreq[(size_t) band].setVisible(false);
        eqGain[(size_t) band].setVisible(false);
        eqQ[(size_t) band].setVisible(false);
    }

    auto placeRow = [](juce::Rectangle<int> area, std::initializer_list<juce::Slider*> knobs, int topOffset, int knob)
    {
        const int count = (int) knobs.size();
        const int top = area.getY() + topOffset;
        int index = 0;
        for (auto* slider : knobs)
        {
            const int cell = area.getWidth() / juce::jmax(1, count);
            const int x = area.getX() + index * cell + (cell - knob) / 2;
            slider->setBounds(x, top, knob, knob);
            slider->setVisible(true);
            ++index;
        }
    };
    auto placeGrid = [](juce::Rectangle<int> area, std::initializer_list<juce::Slider*> knobs, int topOffset, int knob,
                        std::initializer_list<int> columns)
    {
        constexpr int grid = 3;
        const int top = area.getY() + topOffset;
        const int cell = area.getWidth() / grid;
        auto column = columns.begin();
        int index = 0;
        for (auto* slider : knobs)
        {
            const int slot = column != columns.end() ? *column++ : index;
            const int x = area.getX() + slot * cell + (cell - knob) / 2;
            slider->setBounds(x, top, knob, knob);
            slider->setVisible(true);
            ++index;
        }
    };
    auto tint = [](juce::Slider& slider, juce::Colour tone)
    {
        slider.setColour(juce::Slider::rotarySliderFillColourId, tone);
    };
    for (auto* slider : { &gateAttack, &gateHold, &gateRelease, &gateRange, &gateHysteresis, &gateThreshold,
            &compRatio, &compAttack, &compRelease, &compKnee, &compMakeup, &compSc, &compThreshold,
            &deEssFreq, &deEssThreshold, &deEssRange, &deEssAttack, &deEssRelease, &deEssAmount,
            &imageWidth, &imageBass, &imageFreq, &imageBalance,
            &satDrive, &satMode, &satTone, &satMix, &limiterCeiling, &limiterAttack, &limiterRelease,
            &inputGain, &chainMix, &outputLevel })
        tint(*slider, accent);
    for (int band = 0; band < 6; ++band)
    {
        tint(eqFreq[(size_t) band], bandColour(band));
        tint(eqGain[(size_t) band], bandColour(band));
        tint(eqQ[(size_t) band], bandColour(band));
    }

    const int cardKnob = 54;
    const int gateSecond = juce::jmax(116, gateArea.getHeight() - 84);
    const int compSecond = juce::jmax(116, compArea.getHeight() - 84);
    const int deEssSecond = juce::jmax(116, deEssArea.getHeight() - 84);
    placeGrid(gateArea, { &gateAttack, &gateHold, &gateRelease }, 36, cardKnob, { 0, 1, 2 });
    placeGrid(gateArea, { &gateRange, &gateHysteresis }, gateSecond, cardKnob, { 0, 2 });
    placeGrid(compArea, { &compRatio, &compAttack, &compRelease }, 36, cardKnob, { 0, 1, 2 });
    placeGrid(compArea, { &compKnee, &compMakeup, &compSc }, compSecond, cardKnob, { 0, 1, 2 });
    placeGrid(deEssArea, { &deEssFreq, &deEssThreshold, &deEssRange }, 36, cardKnob, { 0, 1, 2 });
    placeGrid(deEssArea, { &deEssAttack, &deEssRelease }, deEssSecond, cardKnob, { 0, 2 });
    placeRow(satArea, { &satDrive, &satMode }, 40, 72);
    placeRow(satArea, { &satTone, &satMix }, juce::jmax(128, satArea.getHeight() / 2 + 8), 72);
    satTone.setVisible(true);
    satDrive.setVisible(true);
    satMix.setVisible(true);
    placeRow(limArea, { &limiterCeiling, &limiterAttack, &limiterRelease }, juce::jmax(48, limArea.getHeight() - 122), 70);
    limiterAttack.setVisible(true);
    limiterRelease.setVisible(true);
    limiterCeiling.setVisible(true);
    const int imageVisual = juce::jmax(228, imageArea.getHeight() * 58 / 100);
    const int imageKnobTop = 28 + imageVisual + 16;
    const int imageRowGap = juce::jmax(112, (imageArea.getHeight() - imageKnobTop - 18) / 2);
    placeRow(imageArea, { &imageWidth, &imageBass }, imageKnobTop, 76);
    placeRow(imageArea, { &imageFreq, &imageBalance }, imageKnobTop + imageRowGap, 76);

    auto markButton = [](juce::TextButton& button, juce::Colour tone)
    {
        button.getProperties().set("bandColour", (int) tone.getARGB());
    };
    markButton(gateOnButton, steel);
    markButton(gateLink, steel);
    markButton(compOnButton, steel);
    markButton(compDetectButton, steel);
    markButton(deEssOnButton, steel);
    markButton(deEssListenButton, steel);
    markButton(eqOnButton, steel);
    markButton(eqFftButton, steel);
    markButton(eqModeButton, steel);
    markButton(imageOnButton, steel);
    markButton(satOnButton, steel);
    markButton(limiterOnButton, steel);
    markButton(clipOnButton, steel);
    markButton(bypassButton, steel);

    auto placeHeaderButtons = [](juce::Rectangle<int> area, juce::TextButton& on, juce::TextButton* secondary, int secondaryWidth)
    {
        on.setBounds(area.getRight() - 42, area.getY() + 6, 34, 18);
        on.setVisible(true);
        if (secondary != nullptr)
        {
            secondary->setBounds(on.getX() - secondaryWidth - 4, area.getY() + 6, secondaryWidth, 18);
            secondary->setVisible(true);
        }
    };
    placeHeaderButtons(gateArea, gateOnButton, &gateLink, 36);
    placeHeaderButtons(compArea, compOnButton, &compDetectButton, 44);
    placeHeaderButtons(deEssArea, deEssOnButton, &deEssListenButton, 36);
    placeHeaderButtons(satArea, satOnButton, nullptr, 0);
    placeHeaderButtons(limArea, limiterOnButton, &clipOnButton, 36);
    placeHeaderButtons(imageArea, imageOnButton, nullptr, 0);
    eqOnButton.setBounds(toneArea.getRight() - 46, toneArea.getY() + 8, 38, 18);
    eqOnButton.setVisible(true);
    eqModeButton.setBounds(eqOnButton.getX() - 40, toneArea.getY() + 8, 36, 18);
    eqFftButton.setBounds(eqModeButton.getX() - 40, toneArea.getY() + 8, 36, 18);
    eqModeButton.setVisible(true);
    eqFftButton.setVisible(true);
    eqReadout.setBounds(toneArea.getX() + 78, toneArea.getY() + 8,
        juce::jmax(80, eqFftButton.getX() - toneArea.getX() - 86), 16);

    juce::Slider* rail[] { &inputGain, &gateThreshold, &compThreshold, &deEssAmount, &chainMix, &outputLevel };
    const int railCount = 6;
    const int railKnob = 92;
    for (int index = 0; index < railCount; ++index)
    {
        const int cell = inputArea.getWidth() / railCount;
        const int x = inputArea.getX() + index * cell + (cell - railKnob) / 2;
        rail[index]->setBounds(x, inputArea.getY() + 26, railKnob, railKnob);
        rail[index]->setVisible(true);
    }

    inputGain.setName("INPUT");
    outputLevel.setName("OUTPUT");
    inputGain.textFromValueFunction = signedDb;
    outputLevel.textFromValueFunction = signedDb;
    inputGain.updateText();
    outputLevel.updateText();
    gateThreshold.setName("GATE");
    compThreshold.setName("COMP");
    deEssAmount.setName("DE-ESS");
    satDrive.setName("DRIVE");
    satMix.setName("MIX");
    limiterCeiling.setName("CEILING");
    chainMix.setName("WET");
    satMode.setName("MODE");
    satTone.setName("HF");

    inputGainRight.setVisible(false);
    outputGainRight.setVisible(false);
    limiterLink.setVisible(false);
    outputArea = inputArea;

    juce::Slider* extraKnobs[] { &gateSc, &gateLookahead, &gateKnee, &compTransient, &deEssHigh,
        &delayTime, &delayFeedback, &delayMix, &delayDuck, &delayNote,
        &reverbDecay, &reverbMix, &reverbDamp, &reverbPredelay };
    juce::TextButton* extraButtons[] { &gateAdaptiveButton, &deEssWideButton, &deEssAdaptiveButton,
        &delayOnButton, &delaySyncButton, &reverbOnButton };
    settingsPanel.setBounds(settingsArea);
    settingsPanel.setVisible(settingsOpen);
    if (settingsOpen)
    {
        settingsPanel.toFront(false);
        auto panel = settingsPanel.getLocalBounds().reduced(16, 40);
        auto buttonRow = panel.removeFromTop(24);
        const int buttonWidth = buttonRow.getWidth() / 6;
        for (int i = 0; i < 6; ++i)
            extraButtons[i]->setBounds(buttonRow.getX() + i * buttonWidth, buttonRow.getY(), buttonWidth - 6, 22);
        panel.removeFromTop(24);
        const int columns = 7;
        const int knob = 62;
        const int rowHeight = juce::jmax(knob + 40, panel.getHeight() / 2);
        for (int i = 0; i < (int) std::size(extraKnobs); ++i)
        {
            const int column = i % columns;
            const int row = i / columns;
            const int cell = panel.getWidth() / columns;
            extraKnobs[i]->setBounds(panel.getX() + column * cell + (cell - knob) / 2,
                panel.getY() + row * rowHeight, knob, knob);
        }
    }
}
