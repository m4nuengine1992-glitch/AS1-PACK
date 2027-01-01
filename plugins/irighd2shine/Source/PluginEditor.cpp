#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>

namespace
{
    const juce::Colour kBgDark    { 0xff101319 };
    const juce::Colour kBgPanel   { 0xff171b23 };
    const juce::Colour kBorder    { 0xff2b3342 };
    const juce::Colour kTextMain  { 0xfff3f4f6 };
    const juce::Colour kTextMuted { 0xff9ca3af };
    const juce::Colour kAmber     { 0xfff59e0b };
    const juce::Colour kCyan      { 0xff38bdf8 };
    const juce::Colour kEmerald   { 0xff10b981 };
    const juce::Colour kViolet    { 0xffc084fc };
    const juce::Colour kRed       { 0xffef4444 };
}

PreampLookAndFeel::PreampLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, kTextMain);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff0c0f15));
    setColour (juce::Slider::textBoxOutlineColourId, kBorder);
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0f131a));
    setColour (juce::ComboBox::textColourId, kTextMain);
    setColour (juce::ComboBox::outlineColourId, kBorder);
    setColour (juce::ComboBox::arrowColourId, kAmber);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff181c24));
    setColour (juce::PopupMenu::textColourId, kTextMain);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, kAmber.withAlpha (0.25f));
    setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1b212d));
    setColour (juce::TextButton::textColourOffId, kTextMain);
}

void PreampLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                          float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                                          juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
    const auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const auto angle  = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
    const auto accent = slider.findColour (juce::Slider::rotarySliderFillColourId);

    juce::Path bgArc;
    bgArc.addCentredArc (centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f,
                         rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (juce::Colour (0xff252b37));
    g.strokePath (bgArc, juce::PathStrokeType (3.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path valArc;
    valArc.addCentredArc (centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f,
                          rotaryStartAngle, angle, true);
    g.setColour (accent);
    g.strokePath (valArc, juce::PathStrokeType (3.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float knobRadius = std::max (8.0f, radius - 8.0f);
    juce::ColourGradient grad (juce::Colour (0xff31394a), centre.x, centre.y - knobRadius,
                               juce::Colour (0xff151921), centre.x, centre.y + knobRadius, false);
    g.setGradientFill (grad);
    g.fillEllipse (centre.x - knobRadius, centre.y - knobRadius, knobRadius * 2.0f, knobRadius * 2.0f);

    g.setColour (juce::Colour (0xff404a5e));
    g.drawEllipse (centre.x - knobRadius, centre.y - knobRadius, knobRadius * 2.0f, knobRadius * 2.0f, 1.1f);

    juce::Path pointer;
    const float pointerLen = knobRadius * 0.6f;
    pointer.addRoundedRectangle (-1.3f, -knobRadius + 2.4f, 2.6f, pointerLen * 0.55f, 1.3f);
    pointer.applyTransform (juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
    g.setColour (kTextMain);
    g.fillPath (pointer);
}

void PreampLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                          bool shouldDrawButtonAsHighlighted, bool)
{
    const auto bounds = button.getLocalBounds().toFloat().reduced (1.5f);
    const bool isOn = button.getToggleState();

    juce::Colour activeCol = kCyan;
    if (button.getButtonText() == "BYPASS")
        activeCol = kRed;
    else if (button.getButtonText() == "LIMITER")
        activeCol = kEmerald;
    else if (button.getButtonText() == "PHASE")
        activeCol = kAmber;

    g.setColour (isOn ? activeCol.withAlpha (0.22f) : juce::Colour (0xff101319));
    g.fillRoundedRectangle (bounds, 5.0f);

    g.setColour (isOn ? activeCol : (shouldDrawButtonAsHighlighted ? kTextMuted : kBorder));
    g.drawRoundedRectangle (bounds, 5.0f, 1.2f);

    g.setColour (isOn ? activeCol.brighter (0.2f) : kTextMuted);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText (button.getButtonText(), bounds, juce::Justification::centred);
}

void PreampLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                              const juce::Colour&,
                                              bool shouldDrawButtonAsHighlighted,
                                              bool shouldDrawButtonAsDown)
{
    const auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
    const bool active = button.getButtonText().contains ("%");
    const auto accent = active ? kEmerald : kAmber;

    g.setColour (shouldDrawButtonAsDown ? accent.withAlpha (0.35f)
               : shouldDrawButtonAsHighlighted ? accent.withAlpha (0.24f)
               : accent.withAlpha (0.14f));
    g.fillRoundedRectangle (bounds, 5.0f);

    g.setColour (accent.withAlpha (shouldDrawButtonAsHighlighted ? 1.0f : 0.8f));
    g.drawRoundedRectangle (bounds, 5.0f, 1.2f);
}

// ==============================================================================
LevelMeter::LevelMeter (juce::String title, bool isGainReduction)
    : label (std::move (title)), grMode (isGainReduction)
{
    if (grMode)
        currentDb = 0.0f;
}

void LevelMeter::setLevel (float value)
{
    if (grMode)
    {
        currentDb = (value > currentDb) ? value : (currentDb * 0.8f + value * 0.2f);
        repaint();
        return;
    }

    const float db = juce::Decibels::gainToDecibels (value, -60.0f);
    currentDb = (db > currentDb) ? db : (currentDb * 0.82f + db * 0.18f);

    if (db >= peakHoldDb)
    {
        peakHoldDb = db;
        peakHoldFrames = 24;
    }
    else if (peakHoldFrames > 0)
    {
        --peakHoldFrames;
    }
    else
    {
        peakHoldDb = juce::jmax (-60.0f, peakHoldDb - 1.2f);
    }

    clipped = (db >= -0.2f);
    repaint();
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    auto labelArea = bounds.removeFromBottom (16.0f);
    g.setColour (kTextMuted);
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    g.drawText (label, labelArea, juce::Justification::centred);

    if (! grMode)
    {
        auto clipArea = bounds.removeFromTop (8.0f).reduced (3.0f, 1.5f);
        g.setColour (clipped ? kRed : juce::Colour (0xff2a1619));
        g.fillRoundedRectangle (clipArea, 2.0f);
        bounds.removeFromTop (3.0f);
    }
    else
    {
        bounds.removeFromTop (11.0f);
    }

    auto barArea = bounds.reduced (3.5f, 2.0f);
    g.setColour (juce::Colour (0xff0b0d12));
    g.fillRoundedRectangle (barArea, 3.0f);
    g.setColour (kBorder);
    g.drawRoundedRectangle (barArea, 3.0f, 1.0f);

    if (grMode)
    {
        const float norm = juce::jlimit (0.0f, 1.0f, currentDb / 18.0f);
        const float fillH = barArea.getHeight() * norm;
        auto fillRect = barArea.withHeight (fillH).reduced (1.5f, 1.0f);
        g.setColour (kAmber);
        g.fillRoundedRectangle (fillRect, 2.0f);
        return;
    }

    const float norm = juce::jlimit (0.0f, 1.0f, (currentDb + 60.0f) / 60.0f);
    const float fillH = barArea.getHeight() * norm;
    auto fillRect = barArea.withTop (barArea.getBottom() - fillH).reduced (1.5f, 1.0f);

    juce::ColourGradient meterGrad (kEmerald, fillRect.getBottomLeft(),
                                    kRed,     barArea.getTopLeft(), false);
    meterGrad.addColour (0.72, kAmber);
    g.setGradientFill (meterGrad);
    g.fillRoundedRectangle (fillRect, 2.0f);

    const float holdNorm = juce::jlimit (0.0f, 1.0f, (peakHoldDb + 60.0f) / 60.0f);
    if (holdNorm > 0.02f)
    {
        const float yPos = barArea.getBottom() - barArea.getHeight() * holdNorm;
        g.setColour (kTextMain.withAlpha (0.85f));
        g.fillRect (barArea.getX() + 1.5f, yPos, barArea.getWidth() - 3.0f, 1.5f);
    }
}

// ==============================================================================
UsbMicPreampAudioProcessorEditor::UsbMicPreampAudioProcessorEditor (UsbMicPreampAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    setLookAndFeel (&lookAndFeel);

    // Preset selector
    auto names = UsbMicPreampAudioProcessor::getPresetNames();
    for (int i = 0; i < names.size(); ++i)
        presetBox.addItem (names[i], i + 1);
    presetBox.setSelectedId (audioProcessor.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.onChange = [this]()
    {
        const int idx = presetBox.getSelectedId() - 1;
        if (idx >= 0)
            audioProcessor.applyPreset (idx);
    };
    addAndMakeVisible (presetBox);

    // Character selectors
    auto micNames = UsbMicPreampAudioProcessor::getMicTypeNames();
    for (int i = 0; i < micNames.size(); ++i)
        micTypeBox.addItem (micNames[i], i + 1);
    addAndMakeVisible (micTypeBox);

    auto modelNames = UsbMicPreampAudioProcessor::getPreampModelNames();
    for (int i = 0; i < modelNames.size(); ++i)
        preampModelBox.addItem (modelNames[i], i + 1);
    addAndMakeVisible (preampModelBox);

    for (auto* lbl : { &micTypeLabel, &preampModelLabel })
    {
        lbl->setFont (juce::FontOptions (10.0f, juce::Font::bold));
        lbl->setColour (juce::Label::textColourId, kTextMuted);
        lbl->setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (lbl);
    }
    micTypeLabel.setText ("MIC TYPE", juce::dontSendNotification);
    preampModelLabel.setText ("PREAMP", juce::dontSendNotification);

    statusLabel.setText ("USB Mic Studio Channel bereit — AUTO SET misst 2,5 s", juce::dontSendNotification);
    statusLabel.setFont (juce::FontOptions (10.5f));
    statusLabel.setColour (juce::Label::textColourId, kTextMuted);
    statusLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (statusLabel);

    autoSetButton.setTooltip (juce::String::fromUTF8 ("2,5 Sekunden normal sprechen/rappen: misst Rauschpegel, Gain, Gate, De-Box, De-Esser & Comp automatisch."));
    autoSetButton.onClick = [this]()
    {
        if (! audioProcessor.getDSP().isCalibrating())
        {
            audioProcessor.startAutoSet();
            statusLabel.setText (juce::String::fromUTF8 ("Bitte normal ins Mikrofon sprechen / rappen..."), juce::dontSendNotification);
            statusLabel.setColour (juce::Label::textColourId, kAmber);
        }
    };
    addAndMakeVisible (autoSetButton);

    // Row 1 Knobs: Input & Cleanup
    setupKnob (inputGainSlider, inputGainLabel, "INPUT GAIN", kAmber);
    setupKnob (hpfSlider,       hpfLabel,       "LOW CUT",    kAmber);
    setupKnob (deNoiseSlider,   deNoiseLabel,   "DE-NOISE",   kEmerald);
    setupKnob (gateSlider,      gateLabel,      "NOISE GATE", kEmerald);
    setupKnob (plosiveSlider,   plosiveLabel,   "DE-POP",     kCyan);
    setupKnob (boxCutSlider,    boxCutLabel,    "DE-BOX",     kCyan);

    // Row 2 Knobs: Tone, Dynamics & Air
    setupKnob (bodySlider,     bodyLabel,     "BODY 140Hz",  kCyan);
    setupKnob (presenceSlider, presenceLabel, "PRESENCE",    kCyan);
    setupKnob (compSlider,     compLabel,     "VOCAL COMP",  kEmerald);
    setupKnob (deEssSlider,    deEssLabel,    "DE-ESSER",    kViolet);
    setupKnob (warmthSlider,   warmthLabel,   "WARMTH",      kAmber);
    setupKnob (shineSlider,    shineLabel,    "SILKY SHINE", kCyan);

    // Master Output Trim
    setupKnob (outputGainSlider, outputGainLabel, "OUTPUT TRIM", kEmerald);

    auto& apvts = audioProcessor.getAPVTS();
    micTypeAtt     = std::make_unique<ComboBoxAttachment> (apvts, "micType",     micTypeBox);
    preampModelAtt = std::make_unique<ComboBoxAttachment> (apvts, "preampModel", preampModelBox);

    inputGainAtt   = std::make_unique<SliderAttachment> (apvts, "inputGain",  inputGainSlider);
    hpfAtt         = std::make_unique<SliderAttachment> (apvts, "hpfFreq",    hpfSlider);
    deNoiseAtt     = std::make_unique<SliderAttachment> (apvts, "deNoise",    deNoiseSlider);
    gateAtt        = std::make_unique<SliderAttachment> (apvts, "gateThresh", gateSlider);
    plosiveAtt     = std::make_unique<SliderAttachment> (apvts, "plosive",    plosiveSlider);
    boxCutAtt      = std::make_unique<SliderAttachment> (apvts, "boxCut",     boxCutSlider);

    bodyAtt        = std::make_unique<SliderAttachment> (apvts, "body",       bodySlider);
    presenceAtt    = std::make_unique<SliderAttachment> (apvts, "presence",   presenceSlider);
    compAtt        = std::make_unique<SliderAttachment> (apvts, "comp",       compSlider);
    deEssAtt       = std::make_unique<SliderAttachment> (apvts, "deEss",      deEssSlider);
    warmthAtt      = std::make_unique<SliderAttachment> (apvts, "warmth",     warmthSlider);
    shineAtt       = std::make_unique<SliderAttachment> (apvts, "shine",      shineSlider);

    outputGainAtt  = std::make_unique<SliderAttachment> (apvts, "outputGain", outputGainSlider);

    for (auto* btn : { &phaseButton, &monoButton, &limiterButton, &bypassButton })
        addAndMakeVisible (btn);

    phaseAtt   = std::make_unique<ButtonAttachment> (apvts, "phaseInvert", phaseButton);
    monoAtt    = std::make_unique<ButtonAttachment> (apvts, "monoSum",     monoButton);
    limiterAtt = std::make_unique<ButtonAttachment> (apvts, "limiterOn",   limiterButton);
    bypassAtt  = std::make_unique<ButtonAttachment> (apvts, "bypass",      bypassButton);

    addAndMakeVisible (inputMeter);
    addAndMakeVisible (compGrMeter);
    addAndMakeVisible (outputMeter);

    brandLogo = juce::ImageCache::getFromMemory (BinaryData::finstaaudioworkslogo_png,
                                                 BinaryData::finstaaudioworkslogo_pngSize);

    setSize (900, 490);
    startTimerHz (30);
}

UsbMicPreampAudioProcessorEditor::~UsbMicPreampAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void UsbMicPreampAudioProcessorEditor::setupKnob (juce::Slider& slider, juce::Label& label,
                                                  const juce::String& text, juce::Colour accent)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 62, 17);
    slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
    addAndMakeVisible (slider);

    label.setText (text, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    label.setColour (juce::Label::textColourId, kTextMuted);
    addAndMakeVisible (label);
}

void UsbMicPreampAudioProcessorEditor::timerCallback()
{
    const auto& dsp = audioProcessor.getDSP();
    inputMeter.setLevel  (dsp.getInputPeakLinear());
    compGrMeter.setLevel (dsp.getCompReductionDb());
    outputMeter.setLevel (dsp.getOutputPeakLinear());

    gateClosed  = dsp.isGateActive();
    plosiveGrDb = dsp.getPlosiveReductionDb();
    compGrDb    = dsp.getCompReductionDb();
    deEssGrDb   = dsp.getDeEssReductionDb();
    limiterGrDb = dsp.getLimiterReductionDb();

    if (dsp.isCalibrating())
    {
        const int pct = juce::roundToInt (dsp.getCalibrationProgress() * 100.0f);
        autoSetButton.setButtonText (juce::String (pct) + "% ...");
    }
    else
    {
        if (autoSetButton.getButtonText() != "AUTO SET")
            autoSetButton.setButtonText ("AUTO SET");

        juce::String resultMsg;
        if (audioProcessor.checkAndApplyAutoSet (resultMsg))
        {
            statusLabel.setText (resultMsg, juce::dontSendNotification);
            statusLabel.setColour (juce::Label::textColourId, kEmerald);
        }
    }

    repaint (juce::Rectangle<int> (580, 14, 305, 42));
}

void UsbMicPreampAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBgDark);

    auto panel = getLocalBounds().toFloat().reduced (10.0f);
    g.setColour (kBgPanel);
    g.fillRoundedRectangle (panel, 10.0f);
    g.setColour (kBorder);
    g.drawRoundedRectangle (panel, 10.0f, 1.5f);

    // Header brand
    if (brandLogo.isValid())
    {
        g.drawImageWithin (brandLogo, 22, 16, 118, 36, juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid);
        g.setColour (kTextMain);
        g.setFont (juce::FontOptions (15.5f, juce::Font::bold));
        g.drawText ("FINSTA PREAMP", 146, 17, 165, 21, juce::Justification::centredLeft);

        g.setColour (kAmber);
        g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        g.drawText ("USB MIC STUDIO CHANNEL", 146, 38, 165, 13, juce::Justification::centredLeft);
    }
    else
    {
        g.setColour (kTextMain);
        g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
        g.drawText ("FINSTA PREAMP", 24, 17, 220, 22, juce::Justification::centredLeft);

        g.setColour (kAmber);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText ("USB MIC STUDIO CHANNEL", 24, 39, 220, 14, juce::Justification::centredLeft);
    }

    // Status LEDs (top right)
    auto drawLed = [&] (int x, const juce::String& name, bool active, juce::Colour col)
    {
        g.setColour (active ? col : juce::Colour (0xff262b36));
        g.fillEllipse (static_cast<float> (x), 29.0f, 8.0f, 8.0f);
        g.setColour (kTextMuted);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText (name, x + 11, 25, 45, 16, juce::Justification::centredLeft);
    };

    drawLed (590, "GATE",   gateClosed,         kAmber);
    drawLed (646, "DE-POP", plosiveGrDb > 0.4f, kCyan);
    drawLed (710, "COMP",   compGrDb > 0.3f,    kEmerald);
    drawLed (768, "DE-ESS", deEssGrDb > 0.3f,   kViolet);
    drawLed (830, "LIMIT",  limiterGrDb > 0.2f, kRed);

    g.setColour (kBorder);
    g.drawLine (22.0f, 62.0f, static_cast<float> (getWidth()) - 22.0f, 62.0f, 1.0f);

    // Character Bar background
    juce::Rectangle<float> charBar (22.0f, 70.0f, 856.0f, 36.0f);
    g.setColour (juce::Colour (0xff13171f));
    g.fillRoundedRectangle (charBar, 6.0f);
    g.setColour (kBorder.withAlpha (0.7f));
    g.drawRoundedRectangle (charBar, 6.0f, 1.0f);

    // Row section backgrounds
    auto drawRowBox = [&] (int y, const juce::String& title)
    {
        juce::Rectangle<float> r (22.0f, static_cast<float> (y), 716.0f, 150.0f);
        g.setColour (juce::Colour (0xff13171f));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (kBorder.withAlpha (0.7f));
        g.drawRoundedRectangle (r, 8.0f, 1.0f);

        g.setColour (kTextMuted.withAlpha (0.6f));
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText (title, 34, y + 6, 400, 14, juce::Justification::centredLeft);
    };

    drawRowBox (116, "STAGE 1–4  |  INPUT CONDITIONING, DE-NOISE, DE-POP & DE-BOX");
    drawRowBox (276, "STAGE 5–9  |  TONE SCULPT, DUAL COMP, DE-ESS, 2x WARMTH & AIR");

    // Master section frame
    juce::Rectangle<float> masterBox (750.0f, 116.0f, 128.0f, 310.0f);
    g.setColour (juce::Colour (0xff13171f));
    g.fillRoundedRectangle (masterBox, 8.0f);
    g.setColour (kBorder.withAlpha (0.7f));
    g.drawRoundedRectangle (masterBox, 8.0f, 1.0f);
}

void UsbMicPreampAudioProcessorEditor::resized()
{
    presetBox.setBounds     (308, 20, 180, 26);
    autoSetButton.setBounds (496, 20, 86,  26);

    // Character bar
    micTypeLabel.setBounds     (30,  77, 62,  22);
    micTypeBox.setBounds       (98,  76, 158, 24);
    preampModelLabel.setBounds (270, 77, 56,  22);
    preampModelBox.setBounds   (332, 76, 142, 24);
    statusLabel.setBounds      (486, 77, 380, 22);

    const int knobW    = 88;
    const int knobH    = 96;
    const int colStart = 38;
    const int colStep  = 118;

    auto placeRow = [&] (int yKnob, int yLabel, std::initializer_list<std::pair<juce::Slider*, juce::Label*>> items)
    {
        int i = 0;
        for (auto& item : items)
        {
            const int x = colStart + i * colStep;
            item.first->setBounds  (x, yKnob, knobW, knobH);
            item.second->setBounds (x - 8, yLabel, knobW + 16, 16);
            ++i;
        }
    };

    placeRow (140, 240, {
        { &inputGainSlider, &inputGainLabel },
        { &hpfSlider,       &hpfLabel },
        { &deNoiseSlider,   &deNoiseLabel },
        { &gateSlider,      &gateLabel },
        { &plosiveSlider,   &plosiveLabel },
        { &boxCutSlider,    &boxCutLabel }
    });

    placeRow (300, 400, {
        { &bodySlider,     &bodyLabel },
        { &presenceSlider, &presenceLabel },
        { &compSlider,     &compLabel },
        { &deEssSlider,    &deEssLabel },
        { &warmthSlider,   &warmthLabel },
        { &shineSlider,    &shineLabel }
    });

    // Master section on the right
    inputMeter.setBounds  (764, 126, 30, 184);
    compGrMeter.setBounds (800, 126, 26, 184);
    outputMeter.setBounds (832, 126, 30, 184);

    outputGainSlider.setBounds (772, 316, 84, 86);
    outputGainLabel.setBounds  (760, 404, 108, 16);

    // Bottom utility bar
    const int btnY = 442;
    const int btnH = 28;
    phaseButton.setBounds   (22,  btnY, 102, btnH);
    monoButton.setBounds    (134, btnY, 102, btnH);
    limiterButton.setBounds (246, btnY, 112, btnH);
    bypassButton.setBounds  (766, btnY, 112, btnH);
}
