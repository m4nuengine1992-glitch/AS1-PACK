#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>

namespace
{
    const juce::Colour kBgDark    { 0xff11141a };
    const juce::Colour kBgPanel   { 0xff181c24 };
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
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff0d1015));
    setColour (juce::Slider::textBoxOutlineColourId, kBorder);
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0f131a));
    setColour (juce::ComboBox::textColourId, kTextMain);
    setColour (juce::ComboBox::outlineColourId, kBorder);
    setColour (juce::ComboBox::arrowColourId, kAmber);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff181c24));
    setColour (juce::PopupMenu::textColourId, kTextMain);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, kAmber.withAlpha (0.25f));
}

void PreampLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                          float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                                          juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (5.0f);
    const auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const auto angle  = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
    const auto accent = slider.findColour (juce::Slider::rotarySliderFillColourId);

    juce::Path bgArc;
    bgArc.addCentredArc (centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f,
                         rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (juce::Colour (0xff252b37));
    g.strokePath (bgArc, juce::PathStrokeType (3.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path valArc;
    valArc.addCentredArc (centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f,
                          rotaryStartAngle, angle, true);
    g.setColour (accent);
    g.strokePath (valArc, juce::PathStrokeType (3.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float knobRadius = radius - 8.5f;
    juce::ColourGradient grad (juce::Colour (0xff2f3747), centre.x, centre.y - knobRadius,
                               juce::Colour (0xff171b22), centre.x, centre.y + knobRadius, false);
    g.setGradientFill (grad);
    g.fillEllipse (centre.x - knobRadius, centre.y - knobRadius, knobRadius * 2.0f, knobRadius * 2.0f);

    g.setColour (juce::Colour (0xff3f495c));
    g.drawEllipse (centre.x - knobRadius, centre.y - knobRadius, knobRadius * 2.0f, knobRadius * 2.0f, 1.1f);

    juce::Path pointer;
    const float pointerLen = knobRadius * 0.6f;
    pointer.addRoundedRectangle (-1.4f, -knobRadius + 2.5f, 2.8f, pointerLen * 0.55f, 1.4f);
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
        // value is positive dB of gain reduction (0 to 18 dB)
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

    auto labelArea = bounds.removeFromBottom (18.0f);
    g.setColour (kTextMuted);
    g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
    g.drawText (label, labelArea, juce::Justification::centred);

    if (! grMode)
    {
        auto clipArea = bounds.removeFromTop (9.0f).reduced (3.0f, 2.0f);
        g.setColour (clipped ? kRed : juce::Colour (0xff2a1619));
        g.fillRoundedRectangle (clipArea, 2.0f);
        bounds.removeFromTop (3.0f);
    }
    else
    {
        bounds.removeFromTop (12.0f);
    }

    auto barArea = bounds.reduced (4.0f, 2.0f);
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

    // Row 1 Knobs
    setupKnob (inputGainSlider, inputGainLabel, "INPUT GAIN",   kAmber);
    setupKnob (hpfSlider,       hpfLabel,       "LOW CUT",      kAmber);
    setupKnob (gateSlider,      gateLabel,      "NOISE GATE",   kEmerald);
    setupKnob (bodySlider,      bodyLabel,      "BODY 140Hz",   kCyan);
    setupKnob (boxCutSlider,    boxCutLabel,    "DE-BOX 320Hz", kCyan);

    // Row 2 Knobs
    setupKnob (compSlider,       compLabel,       "VOCAL COMP",  kEmerald);
    setupKnob (deEssSlider,      deEssLabel,      "DE-ESSER",    kViolet);
    setupKnob (warmthSlider,     warmthLabel,     "WARMTH",      kAmber);
    setupKnob (shineSlider,      shineLabel,      "SILKY SHINE", kCyan);
    setupKnob (outputGainSlider, outputGainLabel, "OUTPUT TRIM", kEmerald);

    auto& apvts = audioProcessor.getAPVTS();
    inputGainAtt  = std::make_unique<SliderAttachment> (apvts, "inputGain",  inputGainSlider);
    hpfAtt        = std::make_unique<SliderAttachment> (apvts, "hpfFreq",    hpfSlider);
    gateAtt       = std::make_unique<SliderAttachment> (apvts, "gateThresh", gateSlider);
    bodyAtt       = std::make_unique<SliderAttachment> (apvts, "body",       bodySlider);
    boxCutAtt     = std::make_unique<SliderAttachment> (apvts, "boxCut",     boxCutSlider);

    compAtt       = std::make_unique<SliderAttachment> (apvts, "comp",       compSlider);
    deEssAtt      = std::make_unique<SliderAttachment> (apvts, "deEss",      deEssSlider);
    warmthAtt     = std::make_unique<SliderAttachment> (apvts, "warmth",     warmthSlider);
    shineAtt      = std::make_unique<SliderAttachment> (apvts, "shine",      shineSlider);
    outputGainAtt = std::make_unique<SliderAttachment> (apvts, "outputGain", outputGainSlider);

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

    setSize (840, 440);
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
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 18);
    slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
    addAndMakeVisible (slider);

    label.setText (text, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (juce::FontOptions (10.5f, juce::Font::bold));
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
    compGrDb    = dsp.getCompReductionDb();
    deEssGrDb   = dsp.getDeEssReductionDb();
    limiterGrDb = dsp.getLimiterReductionDb();
    repaint (juce::Rectangle<int> (520, 14, 300, 36));
}

void UsbMicPreampAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBgDark);

    auto panel = getLocalBounds().toFloat().reduced (10.0f);
    g.setColour (kBgPanel);
    g.fillRoundedRectangle (panel, 10.0f);
    g.setColour (kBorder);
    g.drawRoundedRectangle (panel, 10.0f, 1.5f);

    // Header
    if (brandLogo.isValid())
    {
        g.drawImageWithin (brandLogo, 24, 15, 130, 40, juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid);
        g.setColour (kTextMain);
        g.setFont (juce::FontOptions (16.5f, juce::Font::bold));
        g.drawText ("iRig HD2 SHINE", 162, 18, 160, 22, juce::Justification::centredLeft);

        g.setColour (kAmber);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText ("STUDIO VOCAL CHANNEL", 162, 40, 160, 14, juce::Justification::centredLeft);
    }
    else
    {
        g.setColour (kTextMain);
        g.setFont (juce::FontOptions (19.0f, juce::Font::bold));
        g.drawText ("iRig HD2 SHINE", 26, 18, 220, 24, juce::Justification::centredLeft);

        g.setColour (kAmber);
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        g.drawText ("STUDIO VOCAL CHANNEL", 26, 42, 220, 14, juce::Justification::centredLeft);
    }

    // Status LEDs
    auto drawLed = [&] (int x, const juce::String& name, bool active, juce::Colour col)
    {
        g.setColour (active ? col : juce::Colour (0xff262b36));
        g.fillEllipse (static_cast<float> (x), 27.0f, 8.0f, 8.0f);
        g.setColour (kTextMuted);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText (name, x + 12, 23, 46, 16, juce::Justification::centredLeft);
    };

    drawLed (530, "GATE",  gateClosed,          kAmber);
    drawLed (590, "COMP",  compGrDb > 0.3f,     kEmerald);
    drawLed (654, "DE-ESS", deEssGrDb > 0.3f,   kViolet);
    drawLed (724, "LIMIT", limiterGrDb > 0.2f,  kRed);

    g.setColour (kBorder);
    g.drawLine (24.0f, 64.0f, static_cast<float> (getWidth()) - 24.0f, 64.0f, 1.0f);

    // Row section backgrounds
    auto drawRowBox = [&] (int y, const juce::String& title)
    {
        juce::Rectangle<float> r (24.0f, static_cast<float> (y), 686.0f, 144.0f);
        g.setColour (juce::Colour (0xff141820));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (kBorder.withAlpha (0.7f));
        g.drawRoundedRectangle (r, 8.0f, 1.0f);

        g.setColour (kTextMuted.withAlpha (0.55f));
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText (title, 34, y + 5, 300, 14, juce::Justification::centredLeft);
    };

    drawRowBox (76,  "INPUT CONDITIONING & TONE SCULPT");
    drawRowBox (230, "DYNAMICS, HARMONICS & AIR");
}

void UsbMicPreampAudioProcessorEditor::resized()
{
    presetBox.setBounds (334, 22, 180, 26);

    const int knobW = 90;
    const int knobH = 100;
    const int colStart = 42;
    const int colStep  = 134;

    auto placeRow = [&] (int yKnob, int yLabel, std::initializer_list<std::pair<juce::Slider*, juce::Label*>> items)
    {
        int i = 0;
        for (auto& item : items)
        {
            const int x = colStart + i * colStep;
            item.first->setBounds  (x, yKnob, knobW, knobH);
            item.second->setBounds (x - 6, yLabel, knobW + 12, 16);
            ++i;
        }
    };

    placeRow (96, 198, {
        { &inputGainSlider, &inputGainLabel },
        { &hpfSlider,       &hpfLabel },
        { &gateSlider,      &gateLabel },
        { &bodySlider,      &bodyLabel },
        { &boxCutSlider,    &boxCutLabel }
    });

    placeRow (250, 352, {
        { &compSlider,       &compLabel },
        { &deEssSlider,      &deEssLabel },
        { &warmthSlider,     &warmthLabel },
        { &shineSlider,      &shineLabel },
        { &outputGainSlider, &outputGainLabel }
    });

    // Meters on the right
    inputMeter.setBounds  (724, 76, 28, 298);
    compGrMeter.setBounds (756, 76, 24, 298);
    outputMeter.setBounds (784, 76, 28, 298);

    // Bottom utility buttons
    const int btnY = 390;
    const int btnH = 28;
    phaseButton.setBounds   (24,  btnY, 100, btnH);
    monoButton.setBounds    (134, btnY, 100, btnH);
    limiterButton.setBounds (244, btnY, 110, btnH);
    bypassButton.setBounds  (600, btnY, 110, btnH);
}
