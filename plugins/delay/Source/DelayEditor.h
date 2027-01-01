#pragma once

#include "DelayPlugin.h"
#include <array>
#include <cmath>
#include <memory>
#include <vector>

namespace finsta_delay
{
namespace ui
{
namespace Pal
{
    inline const juce::Colour rackOuter  { 0xff100e0d };
    inline const juce::Colour rackEar    { 0xff24201c };
    inline const juce::Colour chassis    { 0xff171513 };
    inline const juce::Colour panel      { 0xff1f1c19 };
    inline const juce::Colour panelEdge  { 0xff3b332b };
    inline const juce::Colour oledBg     { 0xff0d0b09 };
    inline const juce::Colour oledRim    { 0xff523b1f };
    inline const juce::Colour amber      { 0xfff59e0b };
    inline const juce::Colour goldGlow   { 0xfffcd34d };
    inline const juce::Colour copper     { 0xffea580c };
    inline const juce::Colour teal       { 0xff2dd4bf };
    inline const juce::Colour emerald    { 0xff34d399 };
    inline const juce::Colour text       { 0xfff5efe6 };
    inline const juce::Colour muted      { 0xffa69888 };
    inline const juce::Colour knobCap    { 0xff2a2520 };
    inline const juce::Colour knobRim    { 0xff52473c };
}

class DelayLook final : public juce::LookAndFeel_V4
{
public:
    DelayLook()
    {
        medType  = juce::Typeface::createSystemTypefaceFor (BinaryData::SairaSemiCondensedMedium_ttf,
                                                            BinaryData::SairaSemiCondensedMedium_ttfSize);
        semiType = juce::Typeface::createSystemTypefaceFor (BinaryData::SairaSemiCondensedSemiBold_ttf,
                                                            BinaryData::SairaSemiCondensedSemiBold_ttfSize);
        boldType = juce::Typeface::createSystemTypefaceFor (BinaryData::SairaSemiCondensedBold_ttf,
                                                            BinaryData::SairaSemiCondensedBold_ttfSize);

        setColour (juce::PopupMenu::backgroundColourId, Pal::chassis);
        setColour (juce::PopupMenu::textColourId, Pal::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Pal::amber.withAlpha (0.85f));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::black);
        setColour (juce::ComboBox::backgroundColourId, Pal::oledBg);
        setColour (juce::ComboBox::outlineColourId, Pal::panelEdge);
        setColour (juce::ComboBox::textColourId, Pal::text);
        setColour (juce::ComboBox::arrowColourId, Pal::amber);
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
        const auto col = accent.isTransparent() ? Pal::amber : accent;

        juce::Path track;
        track.addCentredArc (cx, cy, arcR, arcR, 0.0f, startA, endA, true);
        g.setColour (juce::Colour (0xff302922));
        g.strokePath (track, juce::PathStrokeType (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float angle = startA + pos * (endA - startA);
        juce::Path active;
        active.addCentredArc (cx, cy, arcR, arcR, 0.0f, startA, angle, true);
        g.setColour (col.withAlpha (0.26f));
        g.strokePath (active, juce::PathStrokeType (5.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (col);
        g.strokePath (active, juce::PathStrokeType (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Vintage dark-bronze machined tape knob
        juce::ColourGradient grad (juce::Colour (0xff463d34), cx - capR * 0.4f, cy - capR * 0.45f,
                                   juce::Colour (0xff191512), cx + capR * 0.5f, cy + capR * 0.55f, true);
        g.setGradientFill (grad);
        g.fillEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);

        g.setColour (s.isMouseOverOrDragging() ? col : Pal::knobRim);
        g.drawEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 1.15f);

        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawEllipse (cx - capR + 2.5f, cy - capR + 2.5f, (capR - 2.5f) * 2.0f, (capR - 2.5f) * 2.0f, 0.8f);

        juce::Path ptr;
        ptr.addRoundedRectangle (-1.4f, -capR + 2.4f, 2.8f, capR * 0.54f, 1.2f);
        ptr.applyTransform (juce::AffineTransform::rotation (angle).translated (cx, cy));
        g.setColour (Pal::goldGlow);
        g.fillPath (ptr);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0.5f, 0.5f, static_cast<float> (w) - 1.0f, static_cast<float> (h) - 1.0f);
        g.setColour (Pal::oledBg);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (box.isMouseOver() ? Pal::amber : Pal::panelEdge);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
        juce::Path tri;
        const float ax = static_cast<float> (w) - 12.0f, ay = static_cast<float> (h) * 0.5f - 2.0f;
        tri.addTriangle (ax, ay, ax + 6.5f, ay, ax + 3.25f, ay + 4.5f);
        g.setColour (Pal::amber);
        g.fillPath (tri);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto col = bg.isTransparent() ? Pal::knobCap : bg;
        if (b.getToggleState())
            col = b.findColour (juce::TextButton::buttonOnColourId).isTransparent() ? Pal::amber : b.findColour (juce::TextButton::buttonOnColourId);
        else if (down)
            col = col.brighter (0.18f);
        else if (over)
            col = col.brighter (0.10f);

        g.setColour (col);
        g.fillRoundedRectangle (r, 4.5f);
        g.setColour (b.getToggleState() ? col.brighter (0.3f) : (over ? Pal::amber.withAlpha (0.7f) : Pal::panelEdge));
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

    void setFonts (const DelayLook& lf)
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
        if (s == "Hz")       t = v >= 1000.0 ? juce::String (v * 0.001, 1) + "kHz" : (v < 10.0 ? juce::String (v, 2) + "Hz" : juce::String (juce::roundToInt (v)) + "Hz");
        else if (s == "%")   t = juce::String (juce::roundToInt (v * 100.0)) + "%";
        else if (s == "sw")  t = (v > 0.0 ? "+" : "") + juce::String (juce::roundToInt (v)) + "%";
        else if (s == "ms")  t = juce::String (juce::roundToInt (v)) + "ms";
        else if (s == "dB")  t = (v > 0.0 ? "+" : "") + juce::String (v, 1) + "dB";
        else                 t = juce::String (v, 2);
        valLbl.setText (t, juce::dontSendNotification);
    }

    juce::Slider slider;
    juce::Label nameLbl, valLbl;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

class EchoVisualizer final : public juce::Component
{
public:
    EchoVisualizer (DelayAudioProcessor& p, const DelayLook& lf) : proc (p), look (lf) {}

    void tick()
    {
        const float l = proc.getWetPeakL(), r = proc.getWetPeakR(), d = proc.getDuckGr();
        wetL = l > wetL ? l : wetL * 0.85f;
        wetR = r > wetR ? r : wetR * 0.85f;
        duck = d > duck ? d : duck * 0.85f;
        pulse += 0.06f;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (Pal::oledBg);
        g.fillRoundedRectangle (b, 6.0f);
        g.setColour (Pal::oledRim);
        g.drawRoundedRectangle (b.reduced (0.5f), 6.0f, 1.1f);

        auto in = b.reduced (10.0f, 8.0f);
        const auto snap = proc.readSnapshot();

        // Center stereo horizon (L goes UP, R goes DOWN)
        const float midY = in.getY() + 18.0f + (in.getHeight() - 18.0f) * 0.5f;
        const float maxAmp = (in.getHeight() - 24.0f) * 0.45f;

        g.setColour (Pal::panelEdge.withAlpha (0.45f));
        g.drawHorizontalLine (static_cast<int> (midY), in.getX(), in.getRight());
        for (int i = 1; i < 8; ++i)
            g.drawVerticalLine (static_cast<int> (in.getX() + in.getWidth() * (i / 8.0f)), in.getY() + 16.0f, in.getBottom());

        // Labels L / R
        g.setFont (look.makeFont (10.5f, true));
        g.setColour (Pal::muted);
        g.drawText ("L", static_cast<int> (in.getX()), static_cast<int> (midY - maxAmp), 14, 14, juce::Justification::centredLeft);
        g.drawText ("R", static_cast<int> (in.getX()), static_cast<int> (midY + maxAmp - 14), 14, 14, juce::Justification::centredLeft);

        // Draw Echo Tap Timeline
        const float msL = juce::jmax (15.0f, proc.getEffMsL());
        const float msR = juce::jmax (15.0f, proc.getEffMsR());
        const float fb  = snap.hold ? 0.96f : juce::jlimit (0.0f, 0.96f, snap.feedback);
        const float viewSpanMs = juce::jmax (1600.0f, juce::jmax (msL, msR) * 6.5f);
        const float x0 = in.getX() + 18.0f;
        const float spanW = in.getRight() - x0 - 4.0f;
        const float liveL = 0.65f + 0.35f * juce::jmin (1.0f, wetL * 2.2f);
        const float liveR = 0.65f + 0.35f * juce::jmin (1.0f, wetR * 2.2f);
        const float duckScale = 1.0f - duck * 0.50f;

        // Dry input marker at t=0
        g.setColour (Pal::text.withAlpha (0.85f));
        g.fillRoundedRectangle (x0 - 2.0f, midY - maxAmp * 0.85f, 4.0f, maxAmp * 1.70f, 2.0f);

        constexpr int maxTaps = 14;
        for (int k = 1; k <= maxTaps; ++k)
        {
            const float amp = std::pow (fb, static_cast<float> (k - 1)) * duckScale;
            if (amp < 0.03f) break;

            const float tL = (snap.routing == PingPong) ? ((k % 2 == 1) ? static_cast<float> (k) * msL : -1.0f)
                                                        : static_cast<float> (k) * msL;
            const float tR = (snap.routing == PingPong) ? ((k % 2 == 0) ? static_cast<float> (k) * msR : -1.0f)
                                                        : static_cast<float> (k) * msR;

            const float shimmer = 1.0f + 0.06f * snap.modDepth * std::sin (pulse + static_cast<float> (k) * 0.9f);
            const float barW = 4.0f + snap.diffusion * 8.0f;

            if (tL > 0.0f && tL <= viewSpanMs)
            {
                const float x = x0 + (tL / viewSpanMs) * spanW;
                const float h = juce::jlimit (2.0f, maxAmp, maxAmp * amp * liveL * shimmer);
                g.setColour (Pal::amber.withAlpha (0.25f + 0.55f * amp));
                g.fillRoundedRectangle (x - barW * 0.5f, midY - h, barW, h, 2.0f);
                g.setColour (Pal::goldGlow.withAlpha (0.85f * amp));
                g.fillEllipse (x - 2.5f, midY - h - 2.5f, 5.0f, 5.0f);
            }
            if (tR > 0.0f && tR <= viewSpanMs)
            {
                const float x = x0 + (tR / viewSpanMs) * spanW;
                const float h = juce::jlimit (2.0f, maxAmp, maxAmp * amp * liveR * shimmer);
                g.setColour (Pal::copper.withAlpha (0.28f + 0.55f * amp));
                g.fillRoundedRectangle (x - barW * 0.5f, midY, barW, h, 2.0f);
                g.setColour (Pal::amber.withAlpha (0.85f * amp));
                g.fillEllipse (x - 2.5f, midY + h - 2.5f, 5.0f, 5.0f);
            }
        }

        // Top HUD readout
        static const char* kEngNames[5] { "CLEAN DIGITAL", "TAPE ECHO", "ANALOG BBD", "LO-FI GRIT", "DIFFUSION WASH" };
        static const char* kRtgNames[4] { "STEREO", "PING-PONG", "DUAL TAP", "WIDE M/S" };
        g.setFont (look.makeFont (11.5f, true));
        g.setColour (snap.hold ? Pal::teal : Pal::goldGlow);
        const juce::String hud = snap.hold
            ? "HOLD ACTIVE  //  INFINITE ECHO LOOP"
            : juce::String (kEngNames[juce::jlimit (0, 4, snap.engine)])
              + "  //  " + kRtgNames[juce::jlimit (0, 3, snap.routing)]
              + "  //  L " + juce::String (juce::roundToInt (msL)) + "ms"
              + "  R " + juce::String (juce::roundToInt (msR)) + "ms";
        g.drawText (hud, in.withHeight (15.0f), juce::Justification::centredLeft);

        if (snap.duck > 0.01f)
        {
            g.setColour (Pal::teal);
            g.drawText ("DUCK GR -" + juce::String (duck * 18.0f, 1) + " dB",
                        in.withHeight (15.0f), juce::Justification::centredRight);
        }
    }

private:
    DelayAudioProcessor& proc;
    const DelayLook& look;
    float wetL = 0.0f, wetR = 0.0f, duck = 0.0f, pulse = 0.0f;
};

class StereoMeter final : public juce::Component
{
public:
    explicit StereoMeter (DelayAudioProcessor& p) : proc (p) {}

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
            juce::ColourGradient grad (Pal::copper, f.getX(), bar.getY(), Pal::amber, f.getX(), bar.getBottom(), false);
            grad.addColour (0.3, Pal::goldGlow);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (f, 1.5f);
        };
        auto in = b.reduced (3.0f);
        const float w = (in.getWidth() - 2.0f) * 0.5f;
        drawBar (in.withWidth (w), pkL);
        drawBar (in.withLeft (in.getX() + w + 2.0f), pkR);
    }

private:
    DelayAudioProcessor& proc;
    float pkL = 0.0f, pkR = 0.0f;
};
} // namespace ui

class DelayAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                        private juce::Timer
{
public:
    explicit DelayAudioProcessorEditor (DelayAudioProcessor& p)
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

        // 5 Character Engine pills
        static const char* kEngLabels[5] { "DIGITAL", "TAPE", "BBD ANALOG", "LO-FI", "DIFFUSE" };
        for (int i = 0; i < 5; ++i)
        {
            engBtns[static_cast<size_t> (i)].setButtonText (kEngLabels[i]);
            engBtns[static_cast<size_t> (i)].setClickingTogglesState (false);
            engBtns[static_cast<size_t> (i)].setColour (juce::TextButton::buttonColourId, ui::Pal::knobCap);
            engBtns[static_cast<size_t> (i)].setColour (juce::TextButton::buttonOnColourId, ui::Pal::amber);
            engBtns[static_cast<size_t> (i)].setColour (juce::TextButton::textColourOffId, ui::Pal::text);
            engBtns[static_cast<size_t> (i)].setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            engBtns[static_cast<size_t> (i)].onClick = [this, i]
            {
                if (auto* param = proc.apvts.getParameter (ParamIDs::engine))
                    param->setValueNotifyingHost (proc.apvts.getParameterRange (ParamIDs::engine).convertTo0to1 (static_cast<float> (i)));
                syncModeButtons();
            };
            addAndMakeVisible (engBtns[static_cast<size_t> (i)]);
        }

        syncBtn.setButtonText ("SYNC");
        syncBtn.setClickingTogglesState (true);
        syncBtn.setColour (juce::TextButton::buttonColourId, ui::Pal::knobCap);
        syncBtn.setColour (juce::TextButton::buttonOnColourId, ui::Pal::amber);
        syncBtn.setColour (juce::TextButton::textColourOffId, ui::Pal::muted);
        syncBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        addAndMakeVisible (syncBtn);
        syncAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, ParamIDs::sync, syncBtn);

        holdBtn.setButtonText ("HOLD");
        holdBtn.setClickingTogglesState (true);
        holdBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff152b28));
        holdBtn.setColour (juce::TextButton::buttonOnColourId, ui::Pal::teal);
        holdBtn.setColour (juce::TextButton::textColourOffId, ui::Pal::teal);
        holdBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        addAndMakeVisible (holdBtn);
        holdAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, ParamIDs::hold, holdBtn);

        addAndMakeVisible (viz);
        addAndMakeVisible (meter);

        // Combos for Routing, Div L, Div R
        auto initCombo = [this] (juce::Label& lbl, juce::ComboBox& box, const char* id, const char* title)
        {
            lbl.setText (title, juce::dontSendNotification);
            lbl.setFont (look.makeFont (11.0f, false, true));
            lbl.setColour (juce::Label::textColourId, ui::Pal::muted);
            lbl.setJustificationType (juce::Justification::centred);
            addAndMakeVisible (lbl);
            if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (id)))
                box.addItemList (ch->choices, 1);
            addAndMakeVisible (box);
            return std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, id, box);
        };

        routingAtt = initCombo (routingLbl, routingBox, ParamIDs::routing, "ROUTING");
        divLAtt    = initCombo (divLLbl,    divLBox,    ParamIDs::divL,    "TIME L");
        divRAtt    = initCombo (divRLbl,    divRBox,    ParamIDs::divR,    "TIME R");

        auto addK = [this] (auto& vec, const char* id, const char* lbl, juce::Colour col, const char* suf = "")
        {
            auto k = std::make_unique<ui::Knob> (proc.apvts, id, lbl, col, suf);
            k->setFonts (look);
            addAndMakeVisible (*k);
            vec.push_back (std::move (k));
        };

        using namespace ParamIDs;
        addK (timeKnobs, timeMs,    "FREE MS",   ui::Pal::amber,   "ms");
        addK (timeKnobs, lrOffset,  "L/R SWING", ui::Pal::copper,  "sw");
        addK (timeKnobs, feedback,  "FEEDBACK",  ui::Pal::amber,   "%");

        addK (toneKnobs, drive,     "DRIVE",     ui::Pal::copper,  "%");
        addK (toneKnobs, lowCut,    "LOW CUT",   ui::Pal::amber,   "Hz");
        addK (toneKnobs, highCut,   "HIGH CUT",  ui::Pal::amber,   "Hz");
        addK (toneKnobs, modDepth,  "WOW / MOD", ui::Pal::teal,    "%");
        addK (toneKnobs, modRate,   "MOD RATE",  ui::Pal::teal,    "Hz");
        addK (toneKnobs, diffusion, "DIFFUSION", ui::Pal::teal,    "%");

        addK (outKnobs,  duck,      "DUCKING",   ui::Pal::teal,    "%");
        addK (outKnobs,  width,     "WIDTH",     ui::Pal::emerald, "%");
        addK (outKnobs,  mix,       "MIX",       ui::Pal::amber,   "%");
        addK (outKnobs,  outDb,     "OUTPUT",    ui::Pal::emerald, "dB");

        presetBtn.setButtonText (proc.getCurrentPresetName());
        syncModeButtons();

        setResizable (true, true);
        setResizeLimits (760, 460, 1400, 860);
        setSize (920, 560);
        startTimerHz (30);
    }

    ~DelayAudioProcessorEditor() override
    {
        stopTimer();
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        const auto full = getLocalBounds();
        g.fillAll (ui::Pal::rackOuter);

        // Brushed gunmetal-bronze rack ears
        auto drawRackEar = [&] (juce::Rectangle<int> ear)
        {
            juce::ColourGradient eg (juce::Colour (0xff2e2822), static_cast<float> (ear.getX()), 0.0f,
                                     juce::Colour (0xff191613), static_cast<float> (ear.getRight()), 0.0f, false);
            g.setGradientFill (eg);
            g.fillRect (ear);
            g.setColour (ui::Pal::panelEdge);
            g.drawRect (ear, 1);

            const float cx = ear.toFloat().getCentreX();
            for (float yFrac : { 0.14f, 0.86f })
            {
                const float cy = ear.getY() + ear.getHeight() * yFrac;
                g.setColour (juce::Colour (0xff0c0a09));
                g.fillRoundedRectangle (cx - 4.5f, cy - 11.0f, 9.0f, 22.0f, 4.0f);
                g.setColour (juce::Colour (0xff5c4d3e));
                g.drawRoundedRectangle (cx - 4.5f, cy - 11.0f, 9.0f, 22.0f, 4.0f, 1.0f);
            }
        };
        drawRackEar (full.withWidth (18));
        drawRackEar (full.withLeft (full.getRight() - 18));

        // Main dark-bronze vintage studio faceplate
        auto face = full.reduced (18, 4).toFloat();
        juce::ColourGradient fg (juce::Colour (0xff211d19), face.getX(), face.getY(),
                                 ui::Pal::chassis, face.getX(), face.getBottom(), false);
        g.setGradientFill (fg);
        g.fillRoundedRectangle (face, 8.0f);
        g.setColour (ui::Pal::panelEdge);
        g.drawRoundedRectangle (face.reduced (0.5f), 8.0f, 1.2f);

        auto drawScrew = [&] (float sx, float sy)
        {
            g.setColour (juce::Colour (0xff453b31));
            g.fillEllipse (sx - 4.5f, sy - 4.5f, 9.0f, 9.0f);
            g.setColour (juce::Colour (0xff120f0d));
            g.drawLine (sx - 2.5f, sy - 1.5f, sx + 2.5f, sy + 1.5f, 1.2f);
        };
        drawScrew (face.getX() + 10.0f, face.getY() + 10.0f);
        drawScrew (face.getRight() - 10.0f, face.getY() + 10.0f);
        drawScrew (face.getX() + 10.0f, face.getBottom() - 10.0f);
        drawScrew (face.getRight() - 10.0f, face.getBottom() - 10.0f);

        g.setColour (ui::Pal::amber.withAlpha (0.5f));
        g.fillRect (static_cast<int> (face.getX()) + 14, 58, static_cast<int> (face.getWidth()) - 28, 2);

        int tx = static_cast<int> (face.getX()) + 22;
        if (logo.isValid())
        {
            g.drawImageWithin (logo, tx, 13, 36, 36, juce::RectanglePlacement::centred);
            tx += 44;
        }
        g.setFont (look.makeFont (23.0f, true));
        g.setColour (ui::Pal::text);
        g.drawText ("DELAY", tx, 11, 110, 24, juce::Justification::centredLeft);
        g.setFont (look.makeFont (10.0f, false, true));
        g.setColour (ui::Pal::goldGlow);
        g.drawText ("FINSTA AUDIOWORKS  //  MULTI-ENGINE STEREO ECHO", tx, 35, 250, 14, juce::Justification::centredLeft);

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

        drawSection (timePanel, "TIME, ROUTING & FEEDBACK", ui::Pal::amber);
        drawSection (tonePanel, "CHARACTER, TONE & MODULATION", ui::Pal::copper);
        drawSection (outPanel,  "DYNAMICS, WIDTH & OUTPUT", ui::Pal::emerald);
    }

    void resized() override
    {
        auto face = getLocalBounds().reduced (28, 12);

        auto hdr = face.removeFromTop (46);
        hdr.removeFromLeft (284);
        meter.setBounds (hdr.removeFromRight (24).reduced (0, 2));
        hdr.removeFromRight (8);
        holdBtn.setBounds (hdr.removeFromRight (64).reduced (0, 6));
        hdr.removeFromRight (5);
        syncBtn.setBounds (hdr.removeFromRight (62).reduced (0, 6));
        hdr.removeFromRight (8);
        nextBtn.setBounds (hdr.removeFromRight (26).reduced (0, 7));
        hdr.removeFromRight (3);
        presetBtn.setBounds (hdr.removeFromRight (182).reduced (0, 7));
        hdr.removeFromRight (3);
        prevBtn.setBounds (hdr.removeFromRight (26).reduced (0, 7));

        face.removeFromTop (10);

        // 5 Character Engine pills
        auto modeRow = face.removeFromTop (30);
        const int mw = (modeRow.getWidth() - 4 * 6) / 5;
        for (int i = 0; i < 5; ++i)
            engBtns[static_cast<size_t> (i)].setBounds (modeRow.getX() + i * (mw + 6), modeRow.getY(), mw, modeRow.getHeight());

        face.removeFromTop (8);

        // Live Echo Tap OLED Screen (112 px)
        viz.setBounds (face.removeFromTop (112));
        face.removeFromTop (10);

        const int gap = 10;
        const int topRowH = (face.getHeight() - gap) / 2;
        auto row1 = face.removeFromTop (topRowH);
        face.removeFromTop (gap);
        tonePanel = face;

        const int timeW = (row1.getWidth() - gap) * 60 / 100;
        timePanel = row1.removeFromLeft (timeW);
        row1.removeFromLeft (gap);
        outPanel = row1;

        auto placeRow = [] (juce::Rectangle<int> area, std::vector<std::unique_ptr<ui::Knob>>& knobs)
        {
            const int n = static_cast<int> (knobs.size());
            if (n <= 0) return;
            const int kw = area.getWidth() / n;
            for (int i = 0; i < n; ++i)
                knobs[static_cast<size_t> (i)]->setBounds (area.getX() + i * kw, area.getY(), kw, area.getHeight());
        };

        // Time panel: left = 3 stacked/grid combos (Routing, Time L, Time R), right = 3 knobs (Free ms, Swing, Feedback)
        auto tmIn = timePanel.withTrimmedTop (26).reduced (8, 4);
        auto comboArea = tmIn.removeFromLeft (tmIn.getWidth() * 44 / 100).reduced (2, 6);
        tmIn.removeFromLeft (6);

        auto topC = comboArea.removeFromTop (comboArea.getHeight() / 2);
        routingLbl.setBounds (topC.removeFromTop (14));
        routingBox.setBounds (topC.removeFromTop (24));

        comboArea.removeFromTop (4);
        const int halfC = (comboArea.getWidth() - 6) / 2;
        auto cL = comboArea.removeFromLeft (halfC);
        comboArea.removeFromLeft (6);
        auto cR = comboArea;
        divLLbl.setBounds (cL.removeFromTop (14));
        divLBox.setBounds (cL.removeFromTop (24));
        divRLbl.setBounds (cR.removeFromTop (14));
        divRBox.setBounds (cR.removeFromTop (24));

        placeRow (tmIn, timeKnobs);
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
        const int cur = proc.readSnapshot().engine;
        for (int i = 0; i < 5; ++i)
            engBtns[static_cast<size_t> (i)].setToggleState (i == cur, juce::dontSendNotification);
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

    DelayAudioProcessor& proc;
    ui::DelayLook look;
    juce::Image logo;

    juce::TextButton prevBtn { "<" }, presetBtn { "Vocal 1/8D Ping-Pong" }, nextBtn { ">" };
    std::array<juce::TextButton, 5> engBtns;
    juce::TextButton syncBtn, holdBtn;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> syncAtt, holdAtt;

    ui::EchoVisualizer viz;
    ui::StereoMeter meter;

    juce::Label routingLbl, divLLbl, divRLbl;
    juce::ComboBox routingBox, divLBox, divRBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> routingAtt, divLAtt, divRAtt;

    juce::Rectangle<int> timePanel, tonePanel, outPanel;
    std::vector<std::unique_ptr<ui::Knob>> timeKnobs, toneKnobs, outKnobs;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DelayAudioProcessorEditor)
};

inline juce::AudioProcessorEditor* DelayAudioProcessor::createEditor()
{
    return new DelayAudioProcessorEditor (*this);
}
} // namespace finsta_delay

