#pragma once

#include "ReverbPlugin.h"
#include <array>
#include <cmath>
#include <memory>
#include <vector>

namespace finsta_reverb
{
namespace ui
{
namespace Pal
{
    inline const juce::Colour rackOuter  { 0xff0c1016 };
    inline const juce::Colour rackEar    { 0xff1c232d };
    inline const juce::Colour chassis    { 0xff131922 };
    inline const juce::Colour panel      { 0xff18202b };
    inline const juce::Colour panelEdge  { 0xff2b3748 };
    inline const juce::Colour oledBg     { 0xff070c12 };
    inline const juce::Colour oledRim    { 0xff1f3c52 };
    inline const juce::Colour cyan       { 0xff38bdf8 };
    inline const juce::Colour cyanGlow   { 0xff7dd3fc };
    inline const juce::Colour indigo     { 0xff818cf8 };
    inline const juce::Colour amber      { 0xfff59e0b };
    inline const juce::Colour emerald    { 0xff34d399 };
    inline const juce::Colour text       { 0xffebf2f8 };
    inline const juce::Colour muted      { 0xff8598ad };
    inline const juce::Colour knobCap    { 0xff222b38 };
    inline const juce::Colour knobRim    { 0xff3d4d63 };
}

class ReverbLook final : public juce::LookAndFeel_V4
{
public:
    ReverbLook()
    {
        medType  = juce::Typeface::createSystemTypefaceFor (BinaryData::SairaSemiCondensedMedium_ttf,
                                                            BinaryData::SairaSemiCondensedMedium_ttfSize);
        semiType = juce::Typeface::createSystemTypefaceFor (BinaryData::SairaSemiCondensedSemiBold_ttf,
                                                            BinaryData::SairaSemiCondensedSemiBold_ttfSize);
        boldType = juce::Typeface::createSystemTypefaceFor (BinaryData::SairaSemiCondensedBold_ttf,
                                                            BinaryData::SairaSemiCondensedBold_ttfSize);

        setColour (juce::PopupMenu::backgroundColourId, Pal::chassis);
        setColour (juce::PopupMenu::textColourId, Pal::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Pal::cyan.withAlpha (0.85f));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::black);
        setColour (juce::ComboBox::backgroundColourId, Pal::oledBg);
        setColour (juce::ComboBox::outlineColourId, Pal::panelEdge);
        setColour (juce::ComboBox::textColourId, Pal::text);
        setColour (juce::ComboBox::arrowColourId, Pal::cyan);
    }

    juce::Font makeFont (float h, bool bold = false, bool semi = false) const
    {
        auto tf = bold ? boldType : (semi ? semiType : medType);
        return juce::Font (juce::FontOptions (tf).withHeight (h));
    }

    juce::Font getPopupMenuFont() override { return makeFont (14.0f, false, true); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return makeFont (12.5f, false, true); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return makeFont (12.5f, true); }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h,
                           float pos, float startA, float endA, juce::Slider& s) override
    {
        const auto b = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y),
                                               static_cast<float> (w), static_cast<float> (h)).reduced (3.0f);
        const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f;
        const float cx = b.getCentreX(), cy = b.getCentreY();
        const float arcR = r - 1.5f;
        const float capR = juce::jmax (7.0f, r - 6.5f);
        const auto accent = s.findColour (juce::Slider::rotarySliderFillColourId);
        const auto col = accent.isTransparent() ? Pal::cyan : accent;

        juce::Path track;
        track.addCentredArc (cx, cy, arcR, arcR, 0.0f, startA, endA, true);
        g.setColour (juce::Colour (0xff232e3d));
        g.strokePath (track, juce::PathStrokeType (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float angle = startA + pos * (endA - startA);
        juce::Path active;
        active.addCentredArc (cx, cy, arcR, arcR, 0.0f, startA, angle, true);
        g.setColour (col.withAlpha (0.25f));
        g.strokePath (active, juce::PathStrokeType (5.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (col);
        g.strokePath (active, juce::PathStrokeType (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Milled aluminum-obsidian knob body
        juce::ColourGradient grad (juce::Colour (0xff344257), cx - capR * 0.4f, cy - capR * 0.45f,
                                   juce::Colour (0xff121821), cx + capR * 0.5f, cy + capR * 0.55f, true);
        g.setGradientFill (grad);
        g.fillEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);

        g.setColour (s.isMouseOverOrDragging() ? col : Pal::knobRim);
        g.drawEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 1.15f);

        // Inner chamfer ring
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawEllipse (cx - capR + 2.5f, cy - capR + 2.5f, (capR - 2.5f) * 2.0f, (capR - 2.5f) * 2.0f, 0.8f);

        juce::Path ptr;
        ptr.addRoundedRectangle (-1.4f, -capR + 2.4f, 2.8f, capR * 0.54f, 1.2f);
        ptr.applyTransform (juce::AffineTransform::rotation (angle).translated (cx, cy));
        g.setColour (juce::Colours::white.withAlpha (0.95f));
        g.fillPath (ptr);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0.5f, 0.5f, static_cast<float> (w) - 1.0f, static_cast<float> (h) - 1.0f);
        g.setColour (Pal::oledBg);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (box.isMouseOver() ? Pal::cyan : Pal::panelEdge);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
        juce::Path tri;
        const float ax = static_cast<float> (w) - 12.0f, ay = static_cast<float> (h) * 0.5f - 2.0f;
        tri.addTriangle (ax, ay, ax + 6.5f, ay, ax + 3.25f, ay + 4.5f);
        g.setColour (Pal::cyan);
        g.fillPath (tri);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto col = bg.isTransparent() ? Pal::knobCap : bg;
        if (b.getToggleState())
            col = b.findColour (juce::TextButton::buttonOnColourId).isTransparent() ? Pal::cyan : b.findColour (juce::TextButton::buttonOnColourId);
        else if (down)
            col = col.brighter (0.18f);
        else if (over)
            col = col.brighter (0.10f);

        g.setColour (col);
        g.fillRoundedRectangle (r, 4.5f);
        g.setColour (b.getToggleState() ? col.brighter (0.35f) : (over ? Pal::cyan.withAlpha (0.7f) : Pal::panelEdge));
        g.drawRoundedRectangle (r, 4.5f, 1.0f);
    }

private:
    juce::Typeface::Ptr medType, semiType, boldType;
};

class Knob final : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& apvts, const char* id, const juce::String& title,
          juce::Colour accent, const juce::String& suf = {})
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        if (auto* param = apvts.getParameter (id))
            slider.setDoubleClickReturnValue (true, apvts.getParameterRange (id).convertFrom0to1 (param->getDefaultValue()));
        slider.setTextValueSuffix (suf);
        slider.onValueChange = [this] { updateText(); };
        addAndMakeVisible (slider);

        nameLbl.setText (title, juce::dontSendNotification);
        nameLbl.setJustificationType (juce::Justification::centred);
        nameLbl.setColour (juce::Label::textColourId, Pal::muted);
        addAndMakeVisible (nameLbl);

        valLbl.setJustificationType (juce::Justification::centred);
        valLbl.setColour (juce::Label::textColourId, Pal::text);
        addAndMakeVisible (valLbl);

        att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, slider);
        updateText();
    }

    void setFonts (const ReverbLook& lf)
    {
        nameLbl.setFont (lf.makeFont (11.5f, false, true));
        valLbl.setFont  (lf.makeFont (11.5f, false, false));
    }

    void resized() override
    {
        auto r = getLocalBounds();
        nameLbl.setBounds (r.removeFromTop (14));
        valLbl.setBounds  (r.removeFromBottom (14));
        slider.setBounds  (r);
    }

private:
    void updateText()
    {
        const double v = slider.getValue();
        const auto s = slider.getTextValueSuffix();
        juce::String t;
        if (s == "Hz")      t = v >= 1000.0 ? juce::String (v * 0.001, 1) + "kHz" : (v < 10.0 ? juce::String (v, 2) + "Hz" : juce::String (juce::roundToInt (v)) + "Hz");
        else if (s == "%")  t = juce::String (juce::roundToInt (v * 100.0)) + "%";
        else if (s == "ms") t = juce::String (juce::roundToInt (v)) + "ms";
        else if (s == "s")  t = juce::String (v, v < 1.0 ? 2 : 1) + "s";
        else if (s == "dB") t = (v > 0.0 ? "+" : "") + juce::String (v, 1) + "dB";
        else                t = juce::String (juce::roundToInt (v * 100.0)) + "%";
        valLbl.setText (t, juce::dontSendNotification);
    }

    juce::Slider slider;
    juce::Label nameLbl, valLbl;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

class SpaceVisualizer final : public juce::Component
{
public:
    SpaceVisualizer (ReverbAudioProcessor& p, const ReverbLook& lf) : proc (p), look (lf) {}

    void tick()
    {
        const float w = proc.getWetPeak();
        const float d = proc.getDuckGr();
        smoothWet  = w > smoothWet  ? w : smoothWet  * 0.86f;
        smoothDuck = d > smoothDuck ? d : smoothDuck * 0.86f;
        animPhase += 0.055f;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Pal::oledBg);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (Pal::oledRim);
        g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.1f);

        auto inner = r.reduced (10.0f, 8.0f);
        const auto snap = proc.readSnapshot();

        // Subtle acoustic grid
        g.setColour (Pal::panelEdge.withAlpha (0.35f));
        for (int i = 1; i < 4; ++i)
            g.drawHorizontalLine (static_cast<int> (inner.getY() + inner.getHeight() * (i * 0.25f)), inner.getX(), inner.getRight());
        for (int i = 1; i < 8; ++i)
            g.drawVerticalLine (static_cast<int> (inner.getX() + inner.getWidth() * (i / 8.0f)), inner.getY(), inner.getBottom());

        const float preFrac = juce::jlimit (0.0f, 0.22f, snap.predelay / 250.0f * 0.22f);
        const float startX = inner.getX() + inner.getWidth() * preFrac;
        const float baseY = inner.getBottom() - 2.0f;
        const float topH = inner.getHeight() - 18.0f;

        // Pre-delay gap indicator
        if (preFrac > 0.008f)
        {
            g.setColour (Pal::amber.withAlpha (0.14f));
            g.fillRect (inner.getX(), inner.getY() + 14.0f, startX - inner.getX(), topH + 2.0f);
            g.setColour (Pal::amber.withAlpha (0.75f));
            g.drawVerticalLine (static_cast<int> (startX), inner.getY() + 14.0f, baseY);
        }

        // Early reflections vertical stems
        if (snap.erLevel > 0.01f)
        {
            static constexpr float erOffsets[8] { 0.02f, 0.045f, 0.075f, 0.11f, 0.15f, 0.195f, 0.24f, 0.29f };
            for (int t = 0; t < 8; ++t)
            {
                const float x = startX + erOffsets[t] * (inner.getRight() - startX) * juce::jlimit (0.6f, 1.4f, snap.size);
                if (x >= inner.getRight()) break;
                const float amp = (1.0f - t * 0.10f) * snap.erLevel * (0.65f + 0.35f * juce::jmin (1.0f, smoothWet * 2.0f));
                const float h = topH * 0.65f * amp;
                g.setColour (Pal::cyanGlow.withAlpha (0.55f));
                g.drawLine (x, baseY, x, baseY - h, 1.8f);
            }
        }

        // Decay envelope curve (low-mid tail + damped HF curve + shimmer aura)
        const float tailW = juce::jmax (10.0f, inner.getRight() - startX);
        const float normDecay = snap.freeze ? 1.0f : juce::jlimit (0.08f, 1.0f, std::log (1.0f + snap.decay) / std::log (17.0f));
        const float liveBoost = 0.68f + 0.32f * juce::jmin (1.0f, smoothWet * 2.2f);
        const float duckScale = 1.0f - smoothDuck * 0.55f;

        auto buildCurve = [&] (float decayRate, float ampMul) -> juce::Path
        {
            juce::Path p;
            p.startNewSubPath (startX, baseY);
            constexpr int steps = 96;
            for (int i = 0; i <= steps; ++i)
            {
                const float u = static_cast<float> (i) / static_cast<float> (steps);
                const float attack = 1.0f - std::exp (-u * (14.0f + (1.0f - snap.diffusion) * 18.0f));
                const float env = snap.freeze ? (0.86f + 0.05f * std::sin (animPhase + u * 8.0f))
                                              : (attack * std::exp (-u * decayRate));
                const float modRipple = 1.0f + 0.03f * snap.modDepth * std::sin (animPhase * 1.4f + u * 18.0f);
                const float y = baseY - juce::jlimit (0.0f, 1.0f, env * ampMul * liveBoost * duckScale * modRipple) * topH;
                p.lineTo (startX + u * tailW, y);
            }
            p.lineTo (inner.getRight(), baseY);
            p.closeSubPath();
            return p;
        };

        const float mainRate = 1.2f + (1.0f - normDecay) * 6.5f;
        const auto mainCurve = buildCurve (mainRate, 0.92f);
        juce::ColourGradient fillGrad (Pal::cyan.withAlpha (snap.freeze ? 0.42f : 0.30f), startX, inner.getY(),
                                       Pal::indigo.withAlpha (0.04f), inner.getRight(), baseY, false);
        g.setGradientFill (fillGrad);
        g.fillPath (mainCurve);
        g.setColour (snap.freeze ? Pal::amber : Pal::cyanGlow);
        g.strokePath (mainCurve, juce::PathStrokeType (1.8f));

        // High-frequency damped decay contour
        const float hfRate = mainRate * (1.15f + snap.damp * 2.8f);
        const auto hfCurve = buildCurve (hfRate, 0.72f);
        g.setColour (Pal::indigo.withAlpha (0.75f));
        g.strokePath (hfCurve, juce::PathStrokeType (1.2f));

        // Shimmer harmonic aura
        if (snap.shimmer > 0.02f || snap.mode == Shimmer)
        {
            const float shimAmt = juce::jmax (snap.shimmer, snap.mode == Shimmer ? 0.38f : 0.0f);
            const auto shimCurve = buildCurve (mainRate * 0.85f, 0.50f + 0.35f * shimAmt);
            g.setColour (Pal::amber.withAlpha (0.35f + 0.35f * shimAmt));
            g.strokePath (shimCurve, juce::PathStrokeType (1.3f));
        }

        // Top HUD readout inside OLED
        static const char* kModeNames[6] { "CONCERT HALL", "STUDIO PLATE", "WARM ROOM", "CATHEDRAL", "DARK VOID", "SHIMMER" };
        g.setFont (look.makeFont (11.5f, true));
        g.setColour (snap.freeze ? Pal::amber : Pal::cyanGlow);
        const juce::String status = snap.freeze ? "FREEZE ACTIVE  //  INFINITE TANK"
                                                : juce::String (kModeNames[juce::jlimit (0, 5, snap.mode)])
                                                  + "  //  RT60 " + juce::String (snap.decay, 1) + "s"
                                                  + "  //  PRE " + juce::String (juce::roundToInt (snap.predelay)) + "ms";
        g.drawText (status, inner.withHeight (15.0f), juce::Justification::centredLeft);

        if (snap.duck > 0.01f)
        {
            g.setColour (Pal::amber);
            const juce::String duckTxt = "DUCK GR -" + juce::String (smoothDuck * 18.0f, 1) + " dB";
            g.drawText (duckTxt, inner.withHeight (15.0f), juce::Justification::centredRight);
        }
    }

private:
    ReverbAudioProcessor& proc;
    const ReverbLook& look;
    float smoothWet = 0.0f, smoothDuck = 0.0f, animPhase = 0.0f;
};

class StereoMeter final : public juce::Component
{
public:
    explicit StereoMeter (ReverbAudioProcessor& p) : proc (p) {}

    void tick()
    {
        const float l = proc.getOutPeakL(), r = proc.getOutPeakR();
        pkL = l > pkL ? l : pkL * 0.85f;
        pkR = r > pkR ? r : pkR * 0.85f;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (Pal::oledBg);
        g.fillRoundedRectangle (b, 4.0f);
        g.setColour (Pal::panelEdge);
        g.drawRoundedRectangle (b.reduced (0.5f), 4.0f, 1.0f);

        auto drawBar = [&] (juce::Rectangle<float> bar, float lvl)
        {
            const float n = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (lvl, -60.0f) + 60.0f) / 60.0f);
            const float h = bar.getHeight() * n;
            if (h <= 0.5f) return;
            auto f = bar.withTop (bar.getBottom() - h);
            juce::ColourGradient grad (Pal::amber, f.getX(), bar.getY(), Pal::cyan, f.getX(), bar.getBottom(), false);
            grad.addColour (0.25, Pal::cyanGlow);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (f, 1.5f);
        };
        auto in = b.reduced (3.0f);
        const float w = (in.getWidth() - 2.0f) * 0.5f;
        drawBar (in.withWidth (w), pkL);
        drawBar (in.withLeft (in.getX() + w + 2.0f), pkR);
    }

private:
    ReverbAudioProcessor& proc;
    float pkL = 0.0f, pkR = 0.0f;
};
} // namespace ui

class ReverbAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                         private juce::Timer
{
public:
    explicit ReverbAudioProcessorEditor (ReverbAudioProcessor& p)
        : AudioProcessorEditor (&p), proc (p), viz (p, look), meter (p)
    {
        setLookAndFeel (&look);
        logo = juce::ImageCache::getFromMemory (BinaryData::finstaaudioworkslogo_png,
                                                BinaryData::finstaaudioworkslogo_pngSize);

        auto styleBtn = [this] (juce::TextButton& b, juce::Colour bg = ui::Pal::knobCap)
        {
            b.setColour (juce::TextButton::buttonColourId, bg);
            b.setColour (juce::TextButton::textColourOffId, ui::Pal::text);
            addAndMakeVisible (b);
        };

        styleBtn (prevBtn);
        styleBtn (presetBtn, ui::Pal::oledBg);
        styleBtn (nextBtn);
        prevBtn.onClick   = [this] { stepPreset (-1); };
        nextBtn.onClick   = [this] { stepPreset (1); };
        presetBtn.onClick = [this] { openPresetMenu(); };

        // 6 Mode hardware selector pills
        static const char* kModeLabels[6] { "HALL", "PLATE", "ROOM", "CATHEDRAL", "VOID", "SHIMMER" };
        for (int i = 0; i < 6; ++i)
        {
            modeBtns[static_cast<size_t> (i)].setButtonText (kModeLabels[i]);
            modeBtns[static_cast<size_t> (i)].setClickingTogglesState (false);
            modeBtns[static_cast<size_t> (i)].setColour (juce::TextButton::buttonColourId, ui::Pal::knobCap);
            modeBtns[static_cast<size_t> (i)].setColour (juce::TextButton::buttonOnColourId, ui::Pal::cyan);
            modeBtns[static_cast<size_t> (i)].setColour (juce::TextButton::textColourOffId, ui::Pal::text);
            modeBtns[static_cast<size_t> (i)].setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            modeBtns[static_cast<size_t> (i)].onClick = [this, i]
            {
                if (auto* param = proc.apvts.getParameter (ParamIDs::mode))
                    param->setValueNotifyingHost (proc.apvts.getParameterRange (ParamIDs::mode).convertTo0to1 (static_cast<float> (i)));
                syncModeButtons();
            };
            addAndMakeVisible (modeBtns[static_cast<size_t> (i)]);
        }

        freezeBtn.setButtonText ("FREEZE");
        freezeBtn.setClickingTogglesState (true);
        freezeBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2c2214));
        freezeBtn.setColour (juce::TextButton::buttonOnColourId, ui::Pal::amber);
        freezeBtn.setColour (juce::TextButton::textColourOffId, ui::Pal::amber);
        freezeBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        addAndMakeVisible (freezeBtn);
        freezeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, ParamIDs::freeze, freezeBtn);

        addAndMakeVisible (viz);
        addAndMakeVisible (meter);

        // Pre-Sync dropdown
        preSyncLbl.setText ("PRE-SYNC", juce::dontSendNotification);
        preSyncLbl.setFont (look.makeFont (11.0f, false, true));
        preSyncLbl.setColour (juce::Label::textColourId, ui::Pal::muted);
        preSyncLbl.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (preSyncLbl);
        if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (ParamIDs::preSync)))
            preSyncBox.addItemList (ch->choices, 1);
        addAndMakeVisible (preSyncBox);
        preSyncAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, ParamIDs::preSync, preSyncBox);

        auto addK = [this] (auto& vec, const char* id, const char* lbl, juce::Colour col, const char* suf = "")
        {
            auto k = std::make_unique<ui::Knob> (proc.apvts, id, lbl, col, suf);
            k->setFonts (look);
            addAndMakeVisible (*k);
            vec.push_back (std::move (k));
        };

        using namespace ParamIDs;
        addK (spaceKnobs, decay,     "DECAY",     ui::Pal::cyan,    "s");
        addK (spaceKnobs, size,      "SIZE",      ui::Pal::cyan,    "");
        addK (spaceKnobs, predelay,  "PRE-DLY",   ui::Pal::amber,   "ms");
        addK (spaceKnobs, diffusion, "DIFFUSION", ui::Pal::cyan,    "%");
        addK (spaceKnobs, erLevel,   "EARLY REFL",ui::Pal::cyan,    "%");

        addK (toneKnobs,  damp,      "DAMPING",   ui::Pal::indigo,  "%");
        addK (toneKnobs,  lowCut,    "LOW CUT",   ui::Pal::indigo,  "Hz");
        addK (toneKnobs,  highCut,   "HIGH CUT",  ui::Pal::indigo,  "Hz");
        addK (toneKnobs,  modDepth,  "MOD DEPTH", ui::Pal::cyan,    "%");
        addK (toneKnobs,  modRate,   "MOD RATE",  ui::Pal::cyan,    "Hz");
        addK (toneKnobs,  shimmer,   "SHIMMER",   ui::Pal::amber,   "%");

        addK (outKnobs,   duck,      "DUCKING",   ui::Pal::amber,   "%");
        addK (outKnobs,   width,     "WIDTH",     ui::Pal::emerald, "%");
        addK (outKnobs,   mix,       "MIX",       ui::Pal::cyan,    "%");
        addK (outKnobs,   outDb,     "OUTPUT",    ui::Pal::emerald, "dB");

        presetBtn.setButtonText (proc.getCurrentPresetName());
        syncModeButtons();

        setResizable (true, true);
        setResizeLimits (760, 460, 1400, 860);
        setSize (920, 560);
        startTimerHz (30);
    }

    ~ReverbAudioProcessorEditor() override
    {
        stopTimer();
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        const auto full = getLocalBounds();
        g.fillAll (ui::Pal::rackOuter);

        // Brushed aluminum rack ears (left & right 18px)
        auto drawRackEar = [&] (juce::Rectangle<int> ear)
        {
            juce::ColourGradient eg (juce::Colour (0xff232c38), static_cast<float> (ear.getX()), 0.0f,
                                     juce::Colour (0xff141a23), static_cast<float> (ear.getRight()), 0.0f, false);
            g.setGradientFill (eg);
            g.fillRect (ear);
            g.setColour (ui::Pal::panelEdge);
            g.drawRect (ear, 1);

            // Rack mount slots & hex screws
            const float cx = ear.toFloat().getCentreX();
            for (float yFrac : { 0.14f, 0.86f })
            {
                const float cy = ear.getY() + ear.getHeight() * yFrac;
                g.setColour (juce::Colour (0xff0a0e13));
                g.fillRoundedRectangle (cx - 4.5f, cy - 11.0f, 9.0f, 22.0f, 4.0f);
                g.setColour (juce::Colour (0xff3c4c61));
                g.drawRoundedRectangle (cx - 4.5f, cy - 11.0f, 9.0f, 22.0f, 4.0f, 1.0f);
            }
        };
        drawRackEar (full.withWidth (18));
        drawRackEar (full.withLeft (full.getRight() - 18));

        // Main anodized chassis faceplate
        auto face = full.reduced (18, 4).toFloat();
        juce::ColourGradient fg (juce::Colour (0xff171f2a), face.getX(), face.getY(),
                                 ui::Pal::chassis, face.getX(), face.getBottom(), false);
        g.setGradientFill (fg);
        g.fillRoundedRectangle (face, 8.0f);
        g.setColour (ui::Pal::panelEdge);
        g.drawRoundedRectangle (face.reduced (0.5f), 8.0f, 1.2f);

        // Corner chassis screws
        auto drawScrew = [&] (float sx, float sy)
        {
            g.setColour (juce::Colour (0xff2b3646));
            g.fillEllipse (sx - 4.5f, sy - 4.5f, 9.0f, 9.0f);
            g.setColour (juce::Colour (0xff0d1218));
            g.drawLine (sx - 2.5f, sy - 1.5f, sx + 2.5f, sy + 1.5f, 1.2f);
        };
        drawScrew (face.getX() + 10.0f, face.getY() + 10.0f);
        drawScrew (face.getRight() - 10.0f, face.getY() + 10.0f);
        drawScrew (face.getX() + 10.0f, face.getBottom() - 10.0f);
        drawScrew (face.getRight() - 10.0f, face.getBottom() - 10.0f);

        // Header bar accent line
        g.setColour (ui::Pal::cyan.withAlpha (0.45f));
        g.fillRect (static_cast<int> (face.getX()) + 14, 58, static_cast<int> (face.getWidth()) - 28, 2);

        // Brand logo & REVERB title
        int tx = static_cast<int> (face.getX()) + 22;
        if (logo.isValid())
        {
            g.drawImageWithin (logo, tx, 13, 36, 36, juce::RectanglePlacement::centred);
            tx += 44;
        }
        g.setFont (look.makeFont (23.0f, true));
        g.setColour (ui::Pal::text);
        g.drawText ("REVERB", tx, 11, 120, 24, juce::Justification::centredLeft);
        g.setFont (look.makeFont (10.0f, false, true));
        g.setColour (ui::Pal::cyanGlow);
        g.drawText ("FINSTA AUDIOWORKS  //  ALGORITHMIC SPACE ENGINE", tx, 35, 250, 14, juce::Justification::centredLeft);

        auto drawSection = [&] (juce::Rectangle<int> p, const juce::String& title, juce::Colour tag)
        {
            auto rf = p.toFloat();
            g.setColour (ui::Pal::panel);
            g.fillRoundedRectangle (rf, 6.0f);
            g.setColour (ui::Pal::panelEdge);
            g.drawRoundedRectangle (rf.reduced (0.5f), 6.0f, 1.0f);

            g.setColour (tag);
            g.fillRoundedRectangle (rf.getX() + 8.0f, rf.getY() + 7.0f, 3.5f, 11.0f, 1.5f);
            g.setFont (look.makeFont (11.5f, true));
            g.setColour (ui::Pal::text);
            g.drawText (title, p.withHeight (24).withTrimmedLeft (18), juce::Justification::centredLeft);
            g.setColour (ui::Pal::panelEdge.withAlpha (0.65f));
            g.drawHorizontalLine (p.getY() + 24, rf.getX() + 6.0f, rf.getRight() - 6.0f);
        };

        drawSection (spacePanel, "SPACE & EARLY REFLECTIONS", ui::Pal::cyan);
        drawSection (tonePanel,  "MODULATION, DAMPING & SHIMMER", ui::Pal::indigo);
        drawSection (outPanel,   "DYNAMICS, WIDTH & OUTPUT", ui::Pal::emerald);
    }

    void resized() override
    {
        auto face = getLocalBounds().reduced (28, 12);

        // Top header bar (46 px)
        auto hdr = face.removeFromTop (46);
        hdr.removeFromLeft (290);
        meter.setBounds (hdr.removeFromRight (24).reduced (0, 2));
        hdr.removeFromRight (8);
        freezeBtn.setBounds (hdr.removeFromRight (84).reduced (0, 6));
        hdr.removeFromRight (10);
        nextBtn.setBounds (hdr.removeFromRight (26).reduced (0, 7));
        hdr.removeFromRight (3);
        presetBtn.setBounds (hdr.removeFromRight (190).reduced (0, 7));
        hdr.removeFromRight (3);
        prevBtn.setBounds (hdr.removeFromRight (26).reduced (0, 7));

        face.removeFromTop (10);

        // Mode strip (30 px)
        auto modeRow = face.removeFromTop (30);
        const int mw = (modeRow.getWidth() - 5 * 6) / 6;
        for (int i = 0; i < 6; ++i)
            modeBtns[static_cast<size_t> (i)].setBounds (modeRow.getX() + i * (mw + 6), modeRow.getY(), mw, modeRow.getHeight());

        face.removeFromTop (8);

        // Live OLED Space Visualizer (112 px)
        viz.setBounds (face.removeFromTop (112));
        face.removeFromTop (10);

        // Lower knob deck: top row = Space (55%) + Output (45%), bottom row = Tone & Modulation (100%)
        const int gap = 10;
        const int topRowH = (face.getHeight() - gap) / 2;
        auto row1 = face.removeFromTop (topRowH);
        face.removeFromTop (gap);
        tonePanel = face;

        const int spaceW = (row1.getWidth() - gap) * 60 / 100;
        spacePanel = row1.removeFromLeft (spaceW);
        row1.removeFromLeft (gap);
        outPanel = row1;

        // Place knobs cleanly inside panels
        auto placeRow = [] (juce::Rectangle<int> area, std::vector<std::unique_ptr<ui::Knob>>& knobs)
        {
            const int n = static_cast<int> (knobs.size());
            if (n <= 0) return;
            const int kw = area.getWidth() / n;
            for (int i = 0; i < n; ++i)
                knobs[static_cast<size_t> (i)]->setBounds (area.getX() + i * kw, area.getY(), kw, area.getHeight());
        };

        auto spIn = spacePanel.withTrimmedTop (26).reduced (6, 4);
        auto syncCol = spIn.removeFromRight (84).reduced (4, 18);
        preSyncLbl.setBounds (syncCol.removeFromTop (14));
        preSyncBox.setBounds (syncCol.removeFromTop (26));
        placeRow (spIn, spaceKnobs);

        placeRow (outPanel.withTrimmedTop (26).reduced (6, 4), outKnobs);
        placeRow (tonePanel.withTrimmedTop (26).reduced (8, 4), toneKnobs);
    }

private:
    void timerCallback() override
    {
        viz.tick();
        meter.tick();
        syncModeButtons();
        const auto name = proc.getCurrentPresetName();
        if (presetBtn.getButtonText() != name)
            presetBtn.setButtonText (name);
    }

    void syncModeButtons()
    {
        const int cur = proc.readSnapshot().mode;
        for (int i = 0; i < 6; ++i)
            modeBtns[static_cast<size_t> (i)].setToggleState (i == cur, juce::dontSendNotification);
    }

    void stepPreset (int delta)
    {
        const int n = proc.getNumPrograms();
        if (n <= 0) return;
        int idx = (proc.getCurrentProgram() + delta) % n;
        if (idx < 0) idx += n;
        proc.loadFactoryPreset (idx);
        presetBtn.setButtonText (proc.getCurrentPresetName());
        syncModeButtons();
    }

    void openPresetMenu()
    {
        juce::PopupMenu menu;
        const auto& all = getFactoryPresets();
        juce::StringArray cats;
        for (const auto& fp : all) cats.addIfNotAlreadyThere (fp.category);
        for (const auto& cat : cats)
        {
            juce::PopupMenu sub;
            for (size_t i = 0; i < all.size(); ++i)
                if (all[i].category == cat)
                    sub.addItem (static_cast<int> (i) + 1, all[i].name, true, proc.getCurrentPresetName() == all[i].name);
            menu.addSubMenu (cat, sub);
        }
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetBtn),
            [this] (int res)
            {
                if (res >= 1)
                {
                    proc.loadFactoryPreset (res - 1);
                    presetBtn.setButtonText (proc.getCurrentPresetName());
                    syncModeButtons();
                }
            });
    }

    ReverbAudioProcessor& proc;
    ui::ReverbLook look;
    juce::Image logo;

    juce::TextButton prevBtn { "<" }, presetBtn { "Vocal Hall" }, nextBtn { ">" };
    std::array<juce::TextButton, 6> modeBtns;
    juce::TextButton freezeBtn;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> freezeAtt;

    ui::SpaceVisualizer viz;
    ui::StereoMeter meter;

    juce::Label preSyncLbl;
    juce::ComboBox preSyncBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> preSyncAtt;

    juce::Rectangle<int> spacePanel, tonePanel, outPanel;
    std::vector<std::unique_ptr<ui::Knob>> spaceKnobs, toneKnobs, outKnobs;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReverbAudioProcessorEditor)
};

inline juce::AudioProcessorEditor* ReverbAudioProcessor::createEditor()
{
    return new ReverbAudioProcessorEditor (*this);
}
} // namespace finsta_reverb

