#pragma once

#include <JuceHeader.h>
#include "AbyssAssets.h"
#include "../PluginProcessor.h"

#include <array>
#include <cmath>
#include <functional>

namespace abyss::ui
{
namespace Colours
{
    inline const juce::Colour bg          { 0xff060509 };
    inline const juce::Colour chassis     { 0xff0d0b12 };
    inline const juce::Colour cheek       { 0xff16121d };
    inline const juce::Colour panel       { 0xff110f17 };
    inline const juce::Colour panelTop    { 0xff181421 };
    inline const juce::Colour panelEdge   { 0xff2f2336 };
    inline const juce::Colour topBar      { 0xff09070d };
    inline const juce::Colour oledBg      { 0xff050408 };
    inline const juce::Colour oledBorder  { 0xff5a1c28 };
    inline const juce::Colour crimson     { 0xffe61e34 };
    inline const juce::Colour crimsonGlow { 0xffff475b };
    inline const juce::Colour ember       { 0xffff7a1a };
    inline const juce::Colour amber       { 0xfff59e0b };
    inline const juce::Colour ice         { 0xff52b8ff };
    inline const juce::Colour violet      { 0xffb35cff };
    inline const juce::Colour emerald     { 0xff2de08a };
    inline const juce::Colour text        { 0xfff2edf7 };
    inline const juce::Colour textMuted   { 0xff92849e };
    inline const juce::Colour knobBody    { 0xff1a1622 };
    inline const juce::Colour knobRim     { 0xff463650 };
}

class AbyssLook final : public juce::LookAndFeel_V4
{
public:
    AbyssLook()
    {
        medType  = juce::Typeface::createSystemTypefaceFor (AbyssAssets::SairaSemiCondensedMedium_ttf,
                                                            AbyssAssets::SairaSemiCondensedMedium_ttfSize);
        semiType = juce::Typeface::createSystemTypefaceFor (AbyssAssets::SairaSemiCondensedSemiBold_ttf,
                                                            AbyssAssets::SairaSemiCondensedSemiBold_ttfSize);
        boldType = juce::Typeface::createSystemTypefaceFor (AbyssAssets::SairaSemiCondensedBold_ttf,
                                                            AbyssAssets::SairaSemiCondensedBold_ttfSize);

        setColour (juce::PopupMenu::backgroundColourId, Colours::chassis);
        setColour (juce::PopupMenu::textColourId, Colours::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Colours::crimson.withAlpha (0.90f));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour (juce::ComboBox::backgroundColourId, Colours::oledBg);
        setColour (juce::ComboBox::outlineColourId, Colours::panelEdge);
        setColour (juce::ComboBox::textColourId, Colours::text);
        setColour (juce::ComboBox::arrowColourId, Colours::crimsonGlow);
        setColour (juce::TooltipWindow::backgroundColourId, Colours::chassis);
        setColour (juce::TooltipWindow::textColourId, Colours::text);
        setColour (juce::TooltipWindow::outlineColourId, Colours::crimson);
    }

    juce::Font makeFont (float height, bool bold = false, bool semi = false) const
    {
        auto tf = bold ? boldType : (semi ? semiType : medType);
        return juce::Font (juce::FontOptions (tf).withHeight (height));
    }

    juce::Font getPopupMenuFont() override { return makeFont (14.5f, false, true); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return makeFont (12.5f, false, true); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return makeFont (12.5f, true, false); }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h,
                           float sliderPos, float startAngle, float endAngle, juce::Slider& s) override
    {
        const auto bounds = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y),
                                                    static_cast<float> (w), static_cast<float> (h)).reduced (2.5f);
        const float r = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto cx = bounds.getCentreX();
        const auto cy = bounds.getCentreY();
        const float arcR = r - 1.5f;
        const float bodyR = juce::jmax (6.5f, r - 6.2f);

        const auto accent = s.findColour (juce::Slider::rotarySliderFillColourId);
        const auto useAccent = accent.isTransparent() ? Colours::crimson : accent;

        // Subtle recessed dial well shadow
        g.setColour (juce::Colours::black.withAlpha (0.65f));
        g.fillEllipse (cx - bodyR - 1.5f, cy - bodyR + 0.5f, (bodyR + 1.5f) * 2.0f, (bodyR + 1.5f) * 2.0f);

        // Outer dark track arc + 11 micro scale pips
        juce::Path track;
        track.addCentredArc (cx, cy, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (juce::Colour (0xff241c2c));
        g.strokePath (track, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        for (int t = 0; t <= 10; ++t)
        {
            const float ta = startAngle + (static_cast<float> (t) / 10.0f) * (endAngle - startAngle);
            const float p0 = arcR - 1.2f;
            const float p1 = arcR + 1.2f;
            const bool lit = (static_cast<float> (t) / 10.0f) <= sliderPos + 0.02f;
            g.setColour (lit ? useAccent.withAlpha (0.85f) : juce::Colour (0xff3a2c44));
            g.drawLine (cx + std::sin (ta) * p0, cy - std::cos (ta) * p0,
                        cx + std::sin (ta) * p1, cy - std::cos (ta) * p1, 1.0f);
        }

        // Glowing active value halo + core arc
        const float angle = startAngle + sliderPos * (endAngle - startAngle);
        juce::Path valArc;
        valArc.addCentredArc (cx, cy, arcR, arcR, 0.0f, startAngle, angle, true);
        g.setColour (useAccent.withAlpha (0.28f));
        g.strokePath (valArc, juce::PathStrokeType (5.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (useAccent);
        g.strokePath (valArc, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Knurled obsidian-metal cap
        juce::ColourGradient outerBevel (juce::Colour (0xff34293f), cx - bodyR * 0.45f, cy - bodyR * 0.55f,
                                         juce::Colour (0xff0a080e), cx + bodyR * 0.55f, cy + bodyR * 0.60f, true);
        g.setGradientFill (outerBevel);
        g.fillEllipse (cx - bodyR, cy - bodyR, bodyR * 2.0f, bodyR * 2.0f);

        // Inner concave forged cap
        const float innerR = bodyR * 0.78f;
        juce::ColourGradient innerCap (juce::Colour (0xff120e18), cx - innerR * 0.35f, cy - innerR * 0.35f,
                                       juce::Colour (0xff231b2c), cx + innerR * 0.45f, cy + innerR * 0.55f, true);
        g.setGradientFill (innerCap);
        g.fillEllipse (cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f);

        g.setColour (s.isMouseOverOrDragging() ? useAccent : Colours::knobRim.withAlpha (0.85f));
        g.drawEllipse (cx - bodyR, cy - bodyR, bodyR * 2.0f, bodyR * 2.0f, 1.05f);

        // Glowing pointer blade
        juce::Path ptr;
        ptr.addRoundedRectangle (-1.35f, -bodyR + 2.0f, 2.7f, bodyR * 0.58f, 1.1f);
        ptr.applyTransform (juce::AffineTransform::rotation (angle).translated (cx, cy));
        g.setColour (useAccent.withAlpha (0.45f));
        g.strokePath (ptr, juce::PathStrokeType (2.4f));
        g.setColour (juce::Colours::white.withAlpha (0.96f));
        g.fillPath (ptr);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0.5f, 0.5f, static_cast<float> (w) - 1.0f, static_cast<float> (h) - 1.0f);
        juce::ColourGradient grad (juce::Colour (0xff0c0912), 0.0f, 0.0f, Colours::oledBg, 0.0f, static_cast<float> (h), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (r, 3.5f);
        g.setColour (box.isMouseOver() ? Colours::crimsonGlow : Colours::oledBorder);
        g.drawRoundedRectangle (r, 3.5f, 1.0f);

        juce::Path arrow;
        const float ax = static_cast<float> (w) - 12.0f;
        const float ay = static_cast<float> (h) * 0.5f - 2.0f;
        arrow.addTriangle (ax, ay, ax + 6.5f, ay, ax + 3.25f, ay + 4.5f);
        g.setColour (Colours::crimsonGlow);
        g.fillPath (arrow);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                               bool isHighlighted, bool isDown) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto col = bg.isTransparent() ? Colours::knobBody : bg;
        if (b.getToggleState())
            col = Colours::crimson;
        else if (isDown)
            col = col.brighter (0.20f);
        else if (isHighlighted)
            col = col.brighter (0.10f);

        juce::ColourGradient grad (col.brighter (0.12f), 0.0f, r.getY(), col.darker (0.18f), 0.0f, r.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (b.getToggleState() ? Colours::crimsonGlow : (isHighlighted ? Colours::crimsonGlow.withAlpha (0.8f) : Colours::panelEdge));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
    }

private:
    juce::Typeface::Ptr medType, semiType, boldType;
};

class AbyssKnob final : public juce::Component
{
public:
    AbyssKnob (juce::AudioProcessorValueTreeState& apvts, const char* paramID,
               const juce::String& labelText, juce::Colour accent = Colours::crimson,
               const juce::String& suffix = {})
        : title (labelText)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        slider.setDoubleClickReturnValue (true, 0.0);
        if (auto* param = apvts.getParameter (paramID))
        {
            const auto range = apvts.getParameterRange (paramID);
            slider.setDoubleClickReturnValue (true, range.convertFrom0to1 (param->getDefaultValue()));
        }
        slider.setTextValueSuffix (suffix);
        slider.onValueChange = [this] { updateValueLabel(); };
        addAndMakeVisible (slider);

        nameLabel.setText (title, juce::dontSendNotification);
        nameLabel.setJustificationType (juce::Justification::centred);
        nameLabel.setColour (juce::Label::textColourId, Colours::textMuted);
        addAndMakeVisible (nameLabel);

        valLabel.setJustificationType (juce::Justification::centred);
        valLabel.setColour (juce::Label::textColourId, Colours::text);
        addAndMakeVisible (valLabel);

        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramID, slider);
        updateValueLabel();
    }

    void setFontStyle (const AbyssLook& lf)
    {
        nameLabel.setFont (lf.makeFont (11.0f, false, true));
        valLabel.setFont  (lf.makeFont (10.8f, false, false));
    }

    void resized() override
    {
        auto r = getLocalBounds();
        nameLabel.setBounds (r.removeFromTop (13));
        valLabel.setBounds  (r.removeFromBottom (13));
        slider.setBounds    (r);
    }

private:
    void updateValueLabel()
    {
        const double v = slider.getValue();
        const auto suf = slider.getTextValueSuffix();
        juce::String txt;
        if (suf == "Hz")
            txt = v >= 1000.0 ? juce::String (v * 0.001, 2) + "k"
                              : (v < 10.0 ? juce::String (v, 2) + "Hz" : juce::String (juce::roundToInt (v)) + "Hz");
        else if (suf == "%")
            txt = juce::String (juce::roundToInt (v * 100.0)) + "%";
        else if (suf == "s")
            txt = v < 0.1 ? juce::String (juce::roundToInt (v * 1000.0)) + "ms" : juce::String (v, 2) + "s";
        else if (suf == "st" || suf == "ct")
            txt = (v > 0.0 ? "+" : "") + juce::String (v, std::abs (v - std::round (v)) < 0.01 ? 0 : 1) + suf;
        else if (suf == "dB")
            txt = (v > 0.0 ? "+" : "") + juce::String (v, 1) + "dB";
        else if (suf == "oct")
            txt = (v > 0.0 ? "+" : "") + juce::String (v, 1) + "o";
        else if (suf == "x")
            txt = juce::String (juce::roundToInt (v)) + "x";
        else
            txt = juce::String (v, 2);

        valLabel.setText (txt, juce::dontSendNotification);
    }

    juce::String title;
    juce::Slider slider;
    juce::Label nameLabel, valLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

class AbyssCombo final : public juce::Component
{
public:
    AbyssCombo (juce::AudioProcessorValueTreeState& apvts, const char* paramID, const juce::String& labelText)
    {
        label.setText (labelText, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centredLeft);
        label.setColour (juce::Label::textColourId, Colours::textMuted);
        addAndMakeVisible (label);

        if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (apvts.getParameter (paramID)))
            box.addItemList (p->choices, 1);

        box.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (box);

        attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, paramID, box);
    }

    void setFontStyle (const AbyssLook& lf)
    {
        label.setFont (lf.makeFont (10.5f, false, true));
    }

    void resized() override
    {
        auto r = getLocalBounds();
        label.setBounds (r.removeFromTop (13));
        box.setBounds (r.reduced (0, 1));
    }

private:
    juce::Label label;
    juce::ComboBox box;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
};

// Dramatic Abyssal Rift / Spectral Vortex Oscilloscope reacting to live audio & active voices
class AbyssScope final : public juce::Component
{
public:
    explicit AbyssScope (AbyssAudioProcessor& p) : proc (p) {}

    void refresh()
    {
        proc.copyScopeData (samples);
        const float pk = juce::jmax (proc.getPeakL(), proc.getPeakR());
        energy = pk > energy ? pk : energy * 0.88f;
        phase += 0.055f;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Colours::oledBg);
        g.fillRoundedRectangle (r, 5.0f);

        // Abyssal radial vortex core glow behind waveform
        const float glowAlpha = 0.24f + 0.42f * juce::jmin (1.0f, energy * 1.6f);
        juce::ColourGradient vortex (Colours::crimson.withAlpha (glowAlpha), r.getCentreX(), r.getCentreY(),
                                     Colours::violet.withAlpha (0.04f), r.getX(), r.getY(), true);
        vortex.addColour (0.55, Colours::violet.withAlpha (glowAlpha * 0.45f));
        g.setGradientFill (vortex);
        g.fillRoundedRectangle (r.reduced (1.0f), 4.5f);

        // Subtle dark concentric abyss rings
        const float pulseR = 14.0f + 7.0f * std::sin (phase) + 12.0f * juce::jmin (1.0f, energy);
        g.setColour (Colours::crimsonGlow.withAlpha (0.14f + 0.16f * energy));
        g.drawEllipse (r.getCentreX() - pulseR, r.getCentreY() - pulseR * 0.52f, pulseR * 2.0f, pulseR * 1.04f, 1.0f);
        g.setColour (Colours::violet.withAlpha (0.12f));
        g.drawEllipse (r.getCentreX() - pulseR * 1.8f, r.getCentreY() - pulseR * 0.9f, pulseR * 3.6f, pulseR * 1.8f, 0.9f);

        // Center rift axis
        g.setColour (Colours::crimson.withAlpha (0.28f));
        g.drawHorizontalLine (static_cast<int> (r.getCentreY()), r.getX() + 4.0f, r.getRight() - 4.0f);

        juce::Path wave;
        juce::Path mirror;
        const auto inner = r.reduced (4.0f, 4.0f);
        constexpr int n = AbyssAudioProcessor::kScopeSize;
        const bool idle = energy < 0.004f;
        for (int i = 0; i < n; ++i)
        {
            const float u = static_cast<float> (i) / static_cast<float> (n - 1);
            const float x = inner.getX() + u * inner.getWidth();
            float s = samples[static_cast<size_t> (i)];
            if (idle)
            {
                // Subtle living abyssal idle shimmer
                const float env = std::sin (u * juce::MathConstants<float>::pi);
                s = 0.14f * env * (std::sin (u * 16.0f + phase * 1.3f) + 0.5f * std::sin (u * 31.0f - phase * 2.1f));
            }
            const float y  = inner.getCentreY() - juce::jlimit (-1.0f, 1.0f, s) * (inner.getHeight() * 0.44f);
            const float ym = inner.getCentreY() + juce::jlimit (-1.0f, 1.0f, s) * (inner.getHeight() * 0.24f);
            if (i == 0) { wave.startNewSubPath (x, y); mirror.startNewSubPath (x, ym); }
            else        { wave.lineTo (x, y);          mirror.lineTo (x, ym); }
        }

        // Mirrored violet ghost wave
        g.setColour (Colours::violet.withAlpha (0.28f));
        g.strokePath (mirror, juce::PathStrokeType (1.4f));

        // Molten crimson outer aura + bright ember core
        g.setColour (Colours::crimson.withAlpha (0.35f));
        g.strokePath (wave, juce::PathStrokeType (4.2f));
        g.setColour (Colours::crimsonGlow);
        g.strokePath (wave, juce::PathStrokeType (1.7f));
        g.setColour (Colours::ember.withAlpha (0.55f + 0.45f * juce::jmin (1.0f, energy)));
        g.strokePath (wave, juce::PathStrokeType (0.9f));

        g.setColour (Colours::oledBorder);
        g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.1f);
    }

private:
    AbyssAudioProcessor& proc;
    std::array<float, AbyssAudioProcessor::kScopeSize> samples {};
    float energy = 0.0f, phase = 0.0f;
};

class AbyssMeter final : public juce::Component
{
public:
    explicit AbyssMeter (AbyssAudioProcessor& p) : proc (p) {}

    void refresh()
    {
        const float nl = proc.getPeakL();
        const float nr = proc.getPeakR();
        levelL = nl > levelL ? nl : levelL * 0.84f;
        levelR = nr > levelR ? nr : levelR * 0.84f;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Colours::oledBg);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (Colours::oledBorder);
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);

        auto drawBar = [&] (juce::Rectangle<float> bar, float lvl)
        {
            const float norm = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (lvl, -60.0f) + 60.0f) / 60.0f);
            const float fillH = bar.getHeight() * norm;
            if (fillH <= 0.5f) return;
            auto fill = bar.withTop (bar.getBottom() - fillH);
            juce::ColourGradient grad (Colours::ember, fill.getX(), bar.getY(),
                                       Colours::violet, fill.getX(), bar.getBottom(), false);
            grad.addColour (0.28, Colours::crimsonGlow);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (fill, 1.5f);
        };

        auto inner = r.reduced (3.0f);
        const float halfW = (inner.getWidth() - 2.0f) * 0.5f;
        drawBar (inner.withWidth (halfW), levelL);
        drawBar (inner.withLeft (inner.getX() + halfW + 2.0f), levelR);
    }

private:
    AbyssAudioProcessor& proc;
    float levelL = 0.0f, levelR = 0.0f;
};

class AbyssDragWavButton final : public juce::Component,
                                 public juce::SettableTooltipClient
{
public:
    AbyssDragWavButton (AbyssAudioProcessor& p, const AbyssLook& lf) : proc (p), look (lf)
    {
        setTooltip ("Drag onto DAW timeline or click to export a 24-bit WAV one-shot of the current ABYSS patch.");
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        juce::ColourGradient grad (hovered ? Colours::crimson.withAlpha (0.45f) : juce::Colour (0xff2b111b),
                                   0.0f, r.getY(), juce::Colour (0xff12080d), 0.0f, r.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (hovered ? Colours::crimsonGlow : Colours::crimson.withAlpha (0.85f));
        g.drawRoundedRectangle (r, 4.0f, 1.1f);

        g.setFont (look.makeFont (11.8f, true));
        g.setColour (Colours::text);
        g.drawText ("DRAG WAV", getLocalBounds(), juce::Justification::centred);
    }

    void mouseEnter (const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit  (const juce::MouseEvent&) override { hovered = false; repaint(); }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragStarted || e.getDistanceFromDragStart() < 6)
            return;
        dragStarted = true;
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory)
                       .getChildFile ("FINSTA_ABYSS_" + juce::File::createLegalFileName (proc.getCurrentPresetName()) + ".wav");
        if (proc.renderOneShotToWav (tmp, 48, 44100.0, 1.35).wasOk())
            juce::DragAndDropContainer::performExternalDragDropOfFiles ({ tmp.getFullPathName() }, false);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const bool wasDrag = dragStarted;
        dragStarted = false;
        if (wasDrag || ! getLocalBounds().contains (e.getPosition()))
            return;

        chooser = std::make_unique<juce::FileChooser> (
            "Export ABYSS 24-bit One-Shot WAV",
            juce::File::getSpecialLocation (juce::File::userDesktopDirectory)
                .getChildFile ("ABYSS_" + juce::File::createLegalFileName (proc.getCurrentPresetName()) + ".wav"),
            "*.wav");

        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc)
            {
                auto target = fc.getResult();
                if (target != juce::File{})
                {
                    if (! target.hasFileExtension (".wav"))
                        target = target.withFileExtension (".wav");
                    proc.renderOneShotToWav (target, 48, 44100.0, 1.5);
                }
            });
    }

private:
    AbyssAudioProcessor& proc;
    const AbyssLook& look;
    bool hovered = false;
    bool dragStarted = false;
    std::unique_ptr<juce::FileChooser> chooser;
};

// Dark Obsidian Custom Keybed with smoked charcoal naturals, gloss-black sharps, and crimson backlit glow
class AbyssKeybed final : public juce::Component
{
public:
    explicit AbyssKeybed (juce::MidiKeyboardState& ks) : state (ks) {}

    void setBaseOctave (int oct)
    {
        baseOctave = juce::jlimit (1, 6, oct);
        repaint();
    }

    int getBaseOctave() const noexcept { return baseOctave; }

    void paint (juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        g.setColour (Colours::oledBg);
        g.fillRoundedRectangle (bounds, 4.0f);

        // Molten crimson top felt rail above keys
        g.setColour (Colours::crimson.withAlpha (0.75f));
        g.fillRect (bounds.getX() + 1.0f, bounds.getY(), bounds.getWidth() - 2.0f, 3.0f);

        auto keyBounds = bounds.withTrimmedTop (3.0f);
        constexpr int totalWhite = 21; // 3 full octaves
        const float whiteW = keyBounds.getWidth() / static_cast<float> (totalWhite);
        const float whiteH = keyBounds.getHeight();
        const float blackW = whiteW * 0.62f;
        const float blackH = whiteH * 0.60f;

        static constexpr int whiteSemi[7] = { 0, 2, 4, 5, 7, 9, 11 };

        // Smoked dark-graphite naturals (dark edition monolith keyboard!)
        for (int i = 0; i < totalWhite; ++i)
        {
            const int oct = i / 7;
            const int deg = i % 7;
            const int midi = (baseOctave + oct + 1) * 12 + whiteSemi[deg];
            const bool active = state.isNoteOn (1, midi);

            juce::Rectangle<float> kr (keyBounds.getX() + i * whiteW + 0.6f, keyBounds.getY() + 0.5f,
                                       whiteW - 1.2f, whiteH - 1.5f);
            if (active)
            {
                juce::ColourGradient act (Colours::crimsonGlow, kr.getX(), kr.getY(),
                                          Colours::crimson.darker (0.25f), kr.getX(), kr.getBottom(), false);
                g.setGradientFill (act);
            }
            else
            {
                juce::ColourGradient darkKey (juce::Colour (0xff2d2738), kr.getX(), kr.getY(),
                                              juce::Colour (0xff1a1622), kr.getX(), kr.getBottom(), false);
                g.setGradientFill (darkKey);
            }
            g.fillRoundedRectangle (kr, 2.5f);
            g.setColour (active ? Colours::ember : juce::Colour (0xff413752));
            g.drawRoundedRectangle (kr, 2.5f, 0.85f);

            // Subtle bottom specular bevel
            g.setColour (active ? juce::Colours::white.withAlpha (0.35f) : juce::Colours::white.withAlpha (0.06f));
            g.fillRect (kr.getX() + 2.0f, kr.getBottom() - 4.0f, kr.getWidth() - 4.0f, 2.0f);

            if (deg == 0)
            {
                g.setColour (active ? juce::Colours::white : Colours::crimsonGlow.withAlpha (0.8f));
                g.setFont (juce::FontOptions (10.5f));
                g.drawText ("C" + juce::String (baseOctave + oct),
                            kr.withTop (kr.getBottom() - 18.0f), juce::Justification::centred);
            }
        }

        // Pitch-black glossy sharps with ember edge when pressed
        static constexpr int blackAfter[5] = { 0, 1, 3, 4, 5 };
        static constexpr int blackSemi[5]  = { 1, 3, 6, 8, 10 };
        for (int oct = 0; oct < 3; ++oct)
        {
            for (int k = 0; k < 5; ++k)
            {
                const int wIdx = oct * 7 + blackAfter[k];
                const int midi = (baseOctave + oct + 1) * 12 + blackSemi[k];
                const bool active = state.isNoteOn (1, midi);

                const float bx = keyBounds.getX() + (static_cast<float> (wIdx) + 1.0f) * whiteW - blackW * 0.5f;
                juce::Rectangle<float> kr (bx, keyBounds.getY() + 0.5f, blackW, blackH);
                if (active)
                {
                    juce::ColourGradient act (Colours::ember, kr.getX(), kr.getY(),
                                              Colours::crimson, kr.getX(), kr.getBottom(), false);
                    g.setGradientFill (act);
                }
                else
                {
                    juce::ColourGradient blk (juce::Colour (0xff120f18), kr.getX(), kr.getY(),
                                              juce::Colour (0xff050408), kr.getX(), kr.getBottom(), false);
                    g.setGradientFill (blk);
                }
                g.fillRoundedRectangle (kr, 2.0f);
                g.setColour (active ? juce::Colours::white.withAlpha (0.7f) : juce::Colour (0xff2b2236));
                g.drawRoundedRectangle (kr, 2.0f, 0.9f);
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override { handlePointer (e.position); }
    void mouseDrag (const juce::MouseEvent& e) override { handlePointer (e.position); }
    void mouseUp   (const juce::MouseEvent&) override
    {
        if (mouseNote >= 0)
        {
            state.noteOff (1, mouseNote, 0.0f);
            mouseNote = -1;
            repaint();
        }
    }

private:
    int noteAt (juce::Point<float> p) const noexcept
    {
        const auto bounds = getLocalBounds().toFloat().withTrimmedTop (3.0f);
        if (! bounds.contains (p)) return -1;

        constexpr int totalWhite = 21;
        const float whiteW = bounds.getWidth() / static_cast<float> (totalWhite);
        const float blackW = whiteW * 0.62f;
        const float blackH = bounds.getHeight() * 0.60f;

        if (p.y <= bounds.getY() + blackH)
        {
            static constexpr int blackAfter[5] = { 0, 1, 3, 4, 5 };
            static constexpr int blackSemi[5]  = { 1, 3, 6, 8, 10 };
            for (int oct = 0; oct < 3; ++oct)
            {
                for (int k = 0; k < 5; ++k)
                {
                    const int wIdx = oct * 7 + blackAfter[k];
                    const float bx = bounds.getX() + (static_cast<float> (wIdx) + 1.0f) * whiteW - blackW * 0.5f;
                    if (p.x >= bx && p.x <= bx + blackW)
                        return (baseOctave + oct + 1) * 12 + blackSemi[k];
                }
            }
        }

        static constexpr int whiteSemi[7] = { 0, 2, 4, 5, 7, 9, 11 };
        const int wIdx = juce::jlimit (0, totalWhite - 1, static_cast<int> ((p.x - bounds.getX()) / whiteW));
        return (baseOctave + (wIdx / 7) + 1) * 12 + whiteSemi[wIdx % 7];
    }

    void handlePointer (juce::Point<float> p)
    {
        const int note = noteAt (p);
        if (note == mouseNote) return;
        if (mouseNote >= 0) state.noteOff (1, mouseNote, 0.0f);
        mouseNote = note;
        if (mouseNote >= 0) state.noteOn (1, mouseNote, 0.88f);
        repaint();
    }

    juce::MidiKeyboardState& state;
    int baseOctave = 2;
    int mouseNote = -1;
};
} // namespace abyss::ui
