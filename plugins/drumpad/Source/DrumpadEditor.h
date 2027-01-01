#pragma once

#include "DrumpadPlugin.h"
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

namespace finsta_drumpad
{
namespace ui
{
namespace Pal
{
    inline const juce::Colour outer     { 0xff06080b };
    inline const juce::Colour chassis   { 0xff0b0e14 };
    inline const juce::Colour panel     { 0xff10141c };
    inline const juce::Colour panelEdge { 0xff222a38 };
    inline const juce::Colour oledBg    { 0xff040609 };
    inline const juce::Colour oledRim   { 0xff1d3347 };
    inline const juce::Colour ember     { 0xff38bdf8 }; // Unified crisp studio cyan-steel
    inline const juce::Colour emberGlow { 0xff7dd3fc };
    inline const juce::Colour amber     { 0xff94a3b8 }; // Brushed silver-steel secondary
    inline const juce::Colour cyan      { 0xff38bdf8 };
    inline const juce::Colour emerald   { 0xff64748b }; // Gunmetal slate
    inline const juce::Colour crimson   { 0xffe11d48 }; // Danger / Mute / Clip only
    inline const juce::Colour text      { 0xffe8eef6 };
    inline const juce::Colour muted     { 0xff7c8a9e };
    inline const juce::Colour padBase   { 0xff181d27 };
    inline const juce::Colour padEdge   { 0xff2b3446 };
}

class DrumpadLook final : public juce::LookAndFeel_V4
{
public:
    DrumpadLook()
    {
        medType  = juce::Typeface::createSystemTypefaceFor (BinaryData::SairaSemiCondensedMedium_ttf,
                                                            BinaryData::SairaSemiCondensedMedium_ttfSize);
        semiType = juce::Typeface::createSystemTypefaceFor (BinaryData::SairaSemiCondensedSemiBold_ttf,
                                                            BinaryData::SairaSemiCondensedSemiBold_ttfSize);
        boldType = juce::Typeface::createSystemTypefaceFor (BinaryData::SairaSemiCondensedBold_ttf,
                                                            BinaryData::SairaSemiCondensedBold_ttfSize);

        setColour (juce::PopupMenu::backgroundColourId, Pal::chassis);
        setColour (juce::PopupMenu::textColourId, Pal::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Pal::ember);
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::black);
        setColour (juce::ComboBox::backgroundColourId, Pal::oledBg);
        setColour (juce::ComboBox::outlineColourId, Pal::panelEdge);
        setColour (juce::ComboBox::textColourId, Pal::text);
        setColour (juce::ComboBox::arrowColourId, Pal::ember);
    }

    juce::Font makeFont (float h, bool bold = false, bool semi = false) const
    {
        auto tf = bold ? boldType : (semi ? semiType : medType);
        return juce::Font (juce::FontOptions (tf).withHeight (h));
    }

    juce::Font getPopupMenuFont() override { return makeFont (13.5f, false, true); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return makeFont (12.0f, false, true); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return makeFont (12.0f, true); }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h,
                           float pos, float startA, float endA, juce::Slider& s) override
    {
        const auto b = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y),
                                               static_cast<float> (w), static_cast<float> (h)).reduced (2.0f);
        const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f;
        const float cx = b.getCentreX(), cy = b.getCentreY();
        const float arcR = r - 1.4f;
        const float capR = juce::jmax (6.0f, r - 5.8f);
        const auto accent = s.findColour (juce::Slider::rotarySliderFillColourId);
        const auto col = accent.isTransparent() ? Pal::ember : accent;

        juce::Path track;
        track.addCentredArc (cx, cy, arcR, arcR, 0.0f, startA, endA, true);
        g.setColour (juce::Colour (0xff272c3a));
        g.strokePath (track, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float angle = startA + pos * (endA - startA);
        juce::Path active;
        active.addCentredArc (cx, cy, arcR, arcR, 0.0f, startA, angle, true);
        g.setColour (col.withAlpha (0.26f));
        g.strokePath (active, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (col);
        g.strokePath (active, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::ColourGradient capGrad (juce::Colour (0xff353c4d), cx - capR * 0.4f, cy - capR * 0.45f,
                                      juce::Colour (0xff12151c), cx + capR * 0.5f, cy + capR * 0.55f, true);
        g.setGradientFill (capGrad);
        g.fillEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
        g.setColour (s.isMouseOverOrDragging() ? col : Pal::padEdge);
        g.drawEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 1.0f);

        juce::Path ptr;
        ptr.addRoundedRectangle (-1.25f, -capR + 2.0f, 2.5f, capR * 0.55f, 1.0f);
        ptr.applyTransform (juce::AffineTransform::rotation (angle).translated (cx, cy));
        g.setColour (juce::Colours::white.withAlpha (0.95f));
        g.fillPath (ptr);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0.5f, 0.5f, static_cast<float> (w) - 1.0f, static_cast<float> (h) - 1.0f);
        g.setColour (Pal::oledBg);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (box.isMouseOver() ? Pal::ember : Pal::panelEdge);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
        juce::Path tri;
        const float ax = static_cast<float> (w) - 11.0f, ay = static_cast<float> (h) * 0.5f - 2.0f;
        tri.addTriangle (ax, ay, ax + 6.0f, ay, ax + 3.0f, ay + 4.0f);
        g.setColour (Pal::ember);
        g.fillPath (tri);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto col = bg.isTransparent() ? Pal::padBase : bg;
        if (b.getToggleState())
            col = b.findColour (juce::TextButton::buttonOnColourId).isTransparent() ? Pal::ember : b.findColour (juce::TextButton::buttonOnColourId);
        else if (down)
            col = col.brighter (0.18f);
        else if (over)
            col = col.brighter (0.10f);

        g.setColour (col);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (b.getToggleState() ? col.brighter (0.3f) : (over ? Pal::ember.withAlpha (0.75f) : Pal::panelEdge));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
    }

private:
    juce::Typeface::Ptr medType, semiType, boldType;
};

// Reusable knob for either APVTS master controls or dynamic per-pad parameters
class ValueKnob final : public juce::Component
{
public:
    ValueKnob (const juce::String& title, juce::Colour accent, const juce::String& suf = {})
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        slider.setTextValueSuffix (suf);
        slider.onValueChange = [this] { updateText(); if (onChange && ! suppress) onChange (slider.getValue()); };
        addAndMakeVisible (slider);

        nameLbl.setText (title, juce::dontSendNotification);
        nameLbl.setJustificationType (juce::Justification::centred);
        nameLbl.setColour (juce::Label::textColourId, Pal::muted);
        addAndMakeVisible (nameLbl);

        valLbl.setJustificationType (juce::Justification::centred);
        valLbl.setColour (juce::Label::textColourId, Pal::text);
        addAndMakeVisible (valLbl);
    }

    void attachApvts (juce::AudioProcessorValueTreeState& apvts, const char* id)
    {
        if (auto* p = apvts.getParameter (id))
            slider.setDoubleClickReturnValue (true, apvts.getParameterRange (id).convertFrom0to1 (p->getDefaultValue()));
        att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, slider);
        updateText();
    }

    void configureRange (double lo, double hi, double def, double skewMid = -1.0)
    {
        slider.setRange (lo, hi, 0.001);
        if (skewMid > lo && skewMid < hi)
            slider.setSkewFactorFromMidPoint (skewMid);
        slider.setDoubleClickReturnValue (true, def);
        setValSilent (def);
    }

    void setValSilent (double v)
    {
        suppress = true;
        slider.setValue (v, juce::dontSendNotification);
        updateText();
        suppress = false;
    }

    void setFonts (const DrumpadLook& lf)
    {
        nameLbl.setFont (lf.makeFont (10.8f, false, true));
        valLbl.setFont  (lf.makeFont (10.5f, false, false));
    }

    void resized() override
    {
        auto r = getLocalBounds();
        nameLbl.setBounds (r.removeFromTop (13));
        valLbl.setBounds  (r.removeFromBottom (13));
        slider.setBounds  (r);
    }

    std::function<void (double)> onChange;

private:
    void updateText()
    {
        const double v = slider.getValue();
        const auto s = slider.getTextValueSuffix();
        juce::String t;
        if (s == "Hz")       t = v >= 1000.0 ? juce::String (v * 0.001, 1) + "k" : juce::String (juce::roundToInt (v)) + "Hz";
        else if (s == "%")   t = juce::String (juce::roundToInt (v * 100.0)) + "%";
        else if (s == "dB")  t = (v > 0.0 ? "+" : "") + juce::String (v, 1) + "dB";
        else if (s == "st")  t = (v > 0.0 ? "+" : "") + juce::String (v, std::abs (v - std::round (v)) < 0.05 ? 0 : 1) + "st";
        else if (s == "s")   t = v < 0.1 ? juce::String (juce::roundToInt (v * 1000.0)) + "ms" : juce::String (v, 2) + "s";
        else if (s == "pan") t = std::abs (v) < 0.03 ? "C" : (v < 0 ? "L" : "R") + juce::String (juce::roundToInt (std::abs (v) * 100.0));
        else                 t = juce::String (v, 2);
        valLbl.setText (t, juce::dontSendNotification);
    }

    juce::Slider slider;
    juce::Label nameLbl, valLbl;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    bool suppress = false;
};

inline bool isAudioFile (const juce::File& f)
{
    const auto ext = f.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".flac" || ext == ".mp3" || ext == ".aif" || ext == ".aiff" || ext == ".ogg";
}

inline juce::File extractDraggedBrowserFile (const juce::DragAndDropTarget::SourceDetails& details)
{
    if (auto* obj = details.description.getDynamicObject())
    {
        const auto p = obj->getProperty ("filePath").toString();
        if (p.isNotEmpty())
        {
            juce::File f (p);
            if (isAudioFile (f) && f.existsAsFile())
                return f;
        }
    }
    return {};
}

// Single tactile MPC-style illuminated drum pad supporting Explorer & DAW Browser Drag-and-Drop
class DrumPadCell final : public juce::Component,
                          public juce::FileDragAndDropTarget,
                          public juce::DragAndDropTarget
{
public:
    DrumPadCell (DrumpadAudioProcessor& p, const DrumpadLook& lf, int idx)
        : proc (p), look (lf), padIdx (idx) {}

    void setVisualState (const PadConfig& c, bool sel, bool learning)
    {
        cfg = c;
        selected = sel;
        isLearning = learning;
        repaint();
    }

    void tickFlash (float newHit)
    {
        if (newHit > flash) flash = newHit;
        else flash *= 0.80f;
        if (flash > 0.01f || isLearning) repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.5f);

        // Unified dark studio pad LED (steel-cyan when active/selected, subtle slate when idle)
        juce::Colour led = (padIdx < 4) ? Pal::cyan : (padIdx < 8 ? Pal::emberGlow : Pal::amber);
        if (cfg.mute) led = Pal::muted.darker (0.4f);
        if (isLearning) led = Pal::crimson;

        // Outer tactile rim glow
        if (selected || dragHover || flash > 0.05f)
        {
            const auto rimCol = dragHover ? Pal::cyan : (flash > 0.1f ? led.brighter (0.3f) : led);
            g.setColour (rimCol.withAlpha (dragHover ? 0.55f : (selected ? 0.35f : flash * 0.45f)));
            g.fillRoundedRectangle (r.expanded (1.5f), 7.5f);
        }

        // Silicone pad surface gradient
        const float lit = juce::jlimit (0.0f, 1.0f, flash);
        auto topCol = Pal::padBase.interpolatedWith (led, 0.12f + lit * 0.55f);
        auto botCol = juce::Colour (0xff171a22).interpolatedWith (led, lit * 0.32f);
        juce::ColourGradient grad (topCol, r.getX(), r.getY(), botCol, r.getX(), r.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (r, 6.0f);

        // Border
        g.setColour (dragHover ? Pal::cyan : (selected ? led : Pal::padEdge));
        g.drawRoundedRectangle (r, 6.0f, (selected || dragHover) ? 1.8f : 1.0f);

        // Top LED indicator bar
        g.setColour (led.withAlpha (cfg.mute ? 0.25f : (0.55f + 0.45f * lit)));
        g.fillRoundedRectangle (r.getX() + 7.0f, r.getY() + 4.5f, r.getWidth() - 14.0f, 3.0f, 1.5f);

        // Top-left Pad # + MIDI Note pill
        g.setFont (look.makeFont (11.0f, true));
        g.setColour (Pal::muted);
        g.drawText ("P" + juce::String (padIdx + 1).paddedLeft ('0', 2),
                    static_cast<int> (r.getX() + 7), static_cast<int> (r.getY() + 10), 28, 14, juce::Justification::centredLeft);

        // MIDI note pill (top-right)
        auto notePill = juce::Rectangle<float> (r.getRight() - 40.0f, r.getY() + 10.0f, 34.0f, 15.0f);
        g.setColour (isLearning ? Pal::crimson : Pal::oledBg);
        g.fillRoundedRectangle (notePill, 3.0f);
        g.setColour (isLearning ? juce::Colours::white : led.withAlpha (0.7f));
        g.drawRoundedRectangle (notePill, 3.0f, 0.8f);
        g.setFont (look.makeFont (10.5f, true));
        g.setColour (isLearning ? juce::Colours::white : Pal::text);
        g.drawText (isLearning ? "LRN" : midiNoteToName (cfg.midiNote), notePill.toNearestInt(), juce::Justification::centred);

        // Center sound name
        g.setFont (look.makeFont (12.5f, true));
        g.setColour (cfg.mute ? Pal::muted : Pal::text);
        g.drawFittedText (cfg.name, r.toNearestInt().reduced (6, 24), juce::Justification::centred, 2, 0.85f);

        // Bottom badges: Mute/Solo mini-hit zones + Choke/Custom/Chroma indicators
        const float by = r.getBottom() - 18.0f;
        muteRect = juce::Rectangle<float> (r.getX() + 6.0f, by, 16.0f, 13.0f);
        soloRect = juce::Rectangle<float> (r.getX() + 24.0f, by, 16.0f, 13.0f);

        g.setColour (cfg.mute ? Pal::crimson : juce::Colour (0xff151820));
        g.fillRoundedRectangle (muteRect, 2.5f);
        g.setColour (cfg.mute ? juce::Colours::white : Pal::muted);
        g.setFont (look.makeFont (9.5f, true));
        g.drawText ("M", muteRect.toNearestInt(), juce::Justification::centred);

        g.setColour (cfg.solo ? Pal::amber : juce::Colour (0xff151820));
        g.fillRoundedRectangle (soloRect, 2.5f);
        g.setColour (cfg.solo ? juce::Colours::black : Pal::muted);
        g.drawText ("S", soloRect.toNearestInt(), juce::Justification::centred);

        // Right-side micro tags (CH1, KEY, USR)
        juce::String tag;
        if (cfg.chokeGroup > 0) tag += "C" + juce::String (cfg.chokeGroup) + " ";
        if (cfg.chromatic)      tag += "KEY ";
        if (cfg.soundIndex < 0) tag += "USR";
        if (tag.isNotEmpty())
        {
            g.setColour (cfg.soundIndex < 0 ? Pal::cyan : Pal::amber);
            g.drawText (tag.trim(), static_cast<int> (r.getX() + 42), static_cast<int> (by),
                        static_cast<int> (r.getWidth() - 48), 13, juce::Justification::centredRight);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (muteRect.contains (e.position))
        {
            auto c = proc.getPadConfig (padIdx);
            c.mute = ! c.mute;
            proc.updatePadConfig (padIdx, c);
            if (onSelect) onSelect (padIdx);
            return;
        }
        if (soloRect.contains (e.position))
        {
            auto c = proc.getPadConfig (padIdx);
            c.solo = ! c.solo;
            proc.updatePadConfig (padIdx, c);
            if (onSelect) onSelect (padIdx);
            return;
        }

        if (onSelect) onSelect (padIdx);
        // Velocity sensitive by vertical click position (bottom = harder, top = softer)
        const float vel = juce::jlimit (0.35f, 1.0f, 0.35f + 0.65f * (e.position.y / juce::jmax (1.0f, static_cast<float> (getHeight()))));
        proc.triggerPadFromUI (padIdx, vel);
        flash = vel;
        repaint();
    }

    // Explorer Drag & Drop
    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        for (const auto& f : files)
            if (isAudioFile (juce::File (f))) return true;
        return false;
    }
    void fileDragEnter (const juce::StringArray&, int, int) override { dragHover = true; repaint(); }
    void fileDragExit  (const juce::StringArray&) override           { dragHover = false; repaint(); }
    void filesDropped  (const juce::StringArray& files, int, int) override
    {
        dragHover = false;
        for (const auto& f : files)
        {
            juce::File file (f);
            if (isAudioFile (file) && proc.loadCustomSampleOnPad (padIdx, file))
            {
                if (onSelect) onSelect (padIdx);
                proc.triggerPadFromUI (padIdx, 0.92f);
                break;
            }
        }
        repaint();
    }

    // AS1 PAC Browser internal Drag & Drop
    bool isInterestedInDragSource (const SourceDetails& details) override { return extractDraggedBrowserFile (details).existsAsFile(); }
    void itemDragEnter (const SourceDetails&) override { dragHover = true; repaint(); }
    void itemDragExit  (const SourceDetails&) override { dragHover = false; repaint(); }
    void itemDropped   (const SourceDetails& details) override
    {
        dragHover = false;
        const auto file = extractDraggedBrowserFile (details);
        if (file.existsAsFile() && proc.loadCustomSampleOnPad (padIdx, file))
        {
            if (onSelect) onSelect (padIdx);
            proc.triggerPadFromUI (padIdx, 0.92f);
        }
        repaint();
    }

    std::function<void (int)> onSelect;

private:
    DrumpadAudioProcessor& proc;
    const DrumpadLook& look;
    int padIdx = 0;
    PadConfig cfg;
    bool selected = false, isLearning = false, dragHover = false;
    float flash = 0.0f;
    juce::Rectangle<float> muteRect, soloRect;
};

// Live Stereo Sample Waveform Display with Start/End trim regions, Playhead & Drag-and-Drop
class PadWaveformView final : public juce::Component,
                              public juce::FileDragAndDropTarget,
                              public juce::DragAndDropTarget
{
public:
    PadWaveformView (DrumpadAudioProcessor& p, const DrumpadLook& lf) : proc (p), look (lf) {}

    void setPad (int idx) { padIdx = idx; repaint(); }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (Pal::oledBg);
        g.fillRoundedRectangle (b, 5.0f);
        g.setColour (dragHover ? Pal::cyan : Pal::oledRim);
        g.drawRoundedRectangle (b.reduced (0.5f), 5.0f, dragHover ? 1.8f : 1.0f);

        auto in = b.reduced (6.0f, 5.0f);
        const auto sb = proc.getPadSample (padIdx);
        const auto cfg = proc.getPadConfig (padIdx);

        g.setColour (Pal::panelEdge.withAlpha (0.4f));
        g.drawHorizontalLine (static_cast<int> (in.getCentreY()), in.getX(), in.getRight());

        if (sb != nullptr && sb->audio.getNumSamples() > 4)
        {
            const int n = sb->audio.getNumSamples();
            const float* rd = sb->audio.getReadPointer (0);
            const int cols = juce::jmax (16, static_cast<int> (in.getWidth()));
            juce::Path topP, botP;
            const float midY = in.getCentreY();
            const float halfH = in.getHeight() * 0.44f;

            for (int c = 0; c < cols; ++c)
            {
                const int i0 = static_cast<int> (static_cast<double> (c) / cols * n);
                const int i1 = juce::jlimit (i0 + 1, n, static_cast<int> (static_cast<double> (c + 1) / cols * n));
                float pk = 0.0f;
                const int stride = juce::jmax (1, (i1 - i0) / 32);
                for (int k = i0; k < i1; k += stride)
                    pk = juce::jmax (pk, std::abs (rd[k]));
                const float x = in.getX() + static_cast<float> (c);
                const float h = juce::jmin (1.0f, pk) * halfH;
                if (c == 0) { topP.startNewSubPath (x, midY - h); botP.startNewSubPath (x, midY + h); }
                else        { topP.lineTo (x, midY - h);          botP.lineTo (x, midY + h); }
            }

            g.setColour (Pal::ember.withAlpha (0.28f));
            g.strokePath (topP, juce::PathStrokeType (2.6f));
            g.strokePath (botP, juce::PathStrokeType (2.6f));
            g.setColour (cfg.soundIndex < 0 ? Pal::cyan : Pal::emberGlow);
            g.strokePath (topP, juce::PathStrokeType (1.2f));
            g.strokePath (botP, juce::PathStrokeType (1.2f));

            // Shaded Start/End trim regions
            const float sx = in.getX() + cfg.startFrac * in.getWidth();
            const float ex = in.getX() + cfg.endFrac * in.getWidth();
            if (cfg.startFrac > 0.005f)
            {
                g.setColour (juce::Colours::black.withAlpha (0.58f));
                g.fillRect (in.getX(), in.getY(), sx - in.getX(), in.getHeight());
                g.setColour (Pal::amber);
                g.drawVerticalLine (static_cast<int> (sx), in.getY(), in.getBottom());
            }
            if (cfg.endFrac < 0.995f)
            {
                g.setColour (juce::Colours::black.withAlpha (0.58f));
                g.fillRect (ex, in.getY(), in.getRight() - ex, in.getHeight());
                g.setColour (Pal::amber);
                g.drawVerticalLine (static_cast<int> (ex), in.getY(), in.getBottom());
            }

            // Live playhead cursor
            const float ph = proc.getSelectedPlayhead();
            if (ph >= 0.0f && ph <= 1.0f)
            {
                const float px = in.getX() + ph * in.getWidth();
                g.setColour (juce::Colours::white.withAlpha (0.9f));
                g.drawVerticalLine (static_cast<int> (px), in.getY(), in.getBottom());
            }

            // HUD label (sample duration + source badge)
            const double durMs = (static_cast<double> (n) / sb->sampleRate) * 1000.0;
            g.setFont (look.makeFont (10.5f, true));
            g.setColour (Pal::muted);
            g.drawText ((cfg.soundIndex < 0 ? "USER SAMPLE  //  " : "FACTORY  //  ")
                        + juce::String (juce::roundToInt (durMs)) + " ms"
                        + (cfg.reverse ? "  //  REV" : ""),
                        in.withHeight (14.0f), juce::Justification::centredRight);
        }

        if (dragHover)
        {
            g.setFont (look.makeFont (13.0f, true));
            g.setColour (Pal::cyan);
            g.drawText ("DROP AUDIO SAMPLE ON PAD " + juce::String (padIdx + 1), in, juce::Justification::centred);
        }
    }

    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        for (const auto& f : files) if (isAudioFile (juce::File (f))) return true;
        return false;
    }
    void fileDragEnter (const juce::StringArray&, int, int) override { dragHover = true; repaint(); }
    void fileDragExit  (const juce::StringArray&) override           { dragHover = false; repaint(); }
    void filesDropped  (const juce::StringArray& files, int, int) override
    {
        dragHover = false;
        for (const auto& f : files)
            if (isAudioFile (juce::File (f)) && proc.loadCustomSampleOnPad (padIdx, juce::File (f)))
                { proc.triggerPadFromUI (padIdx, 0.92f); break; }
        repaint();
    }

    bool isInterestedInDragSource (const SourceDetails& d) override { return extractDraggedBrowserFile (d).existsAsFile(); }
    void itemDragEnter (const SourceDetails&) override { dragHover = true; repaint(); }
    void itemDragExit  (const SourceDetails&) override { dragHover = false; repaint(); }
    void itemDropped   (const SourceDetails& d) override
    {
        dragHover = false;
        const auto f = extractDraggedBrowserFile (d);
        if (f.existsAsFile() && proc.loadCustomSampleOnPad (padIdx, f))
            proc.triggerPadFromUI (padIdx, 0.92f);
        repaint();
    }

private:
    DrumpadAudioProcessor& proc;
    const DrumpadLook& look;
    int padIdx = 0;
    bool dragHover = false;
};

class StereoMeter final : public juce::Component
{
public:
    explicit StereoMeter (DrumpadAudioProcessor& p) : proc (p) {}

    void tick()
    {
        const float l = proc.getPeakL(), r = proc.getPeakR();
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
            juce::ColourGradient grad (Pal::crimson, f.getX(), bar.getY(), Pal::emerald, f.getX(), bar.getBottom(), false);
            grad.addColour (0.35, Pal::ember);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (f, 1.5f);
        };
        auto in = b.reduced (3.0f);
        const float w = (in.getWidth() - 2.0f) * 0.5f;
        drawBar (in.withWidth (w), pkL);
        drawBar (in.withLeft (in.getX() + w + 2.0f), pkR);
    }

private:
    DrumpadAudioProcessor& proc;
    float pkL = 0.0f, pkR = 0.0f;
};
} // namespace ui

class DrumpadAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                          private juce::Timer
{
public:
    explicit DrumpadAudioProcessorEditor (DrumpadAudioProcessor& p)
        : AudioProcessorEditor (&p), proc (p), waveView (p, look), meter (p)
    {
        setLookAndFeel (&look);
        logo = juce::ImageCache::getFromMemory (BinaryData::finstaaudioworkslogo_png,
                                                BinaryData::finstaaudioworkslogo_pngSize);

        auto styleBtn = [this] (juce::TextButton& b, juce::Colour bg = ui::Pal::padBase)
        {
            b.setColour (juce::TextButton::buttonColourId, bg);
            b.setColour (juce::TextButton::textColourOffId, ui::Pal::text);
            addAndMakeVisible (b);
        };

        // Top Bar: Kit Browser + MIDI Layout + Panic
        styleBtn (kitPrevBtn); styleBtn (kitBtn, ui::Pal::oledBg); styleBtn (kitNextBtn);
        styleBtn (mapBtn); styleBtn (panicBtn, juce::Colour (0xff3a171c));

        kitPrevBtn.onClick = [this] { stepKit (-1); };
        kitNextBtn.onClick = [this] { stepKit (1); };
        kitBtn.onClick     = [this] { openKitMenu(); };
        mapBtn.onClick     = [this] { openLayoutMenu(); };
        panicBtn.onClick   = [this] { proc.panicStopAll(); };
        addAndMakeVisible (meter);

        // 16 MPC Pads
        for (int i = 0; i < kNumPads; ++i)
        {
            auto cell = std::make_unique<ui::DrumPadCell> (proc, look, i);
            cell->onSelect = [this] (int idx) { selectPad (idx); };
            addAndMakeVisible (*cell);
            padCells[static_cast<size_t> (i)] = std::move (cell);
        }

        // Selected Pad Sound Header
        styleBtn (sndPrevBtn); styleBtn (sndBtn, ui::Pal::oledBg); styleBtn (sndNextBtn);
        styleBtn (loadBtn, juce::Colour (0xff193242));
        loadBtn.setColour (juce::TextButton::textColourOffId, ui::Pal::cyan);
        sndPrevBtn.onClick = [this] { stepPadSound (-1); };
        sndNextBtn.onClick = [this] { stepPadSound (1); };
        sndBtn.onClick     = [this] { openSoundMenu(); };
        loadBtn.onClick    = [this] { chooseCustomSample(); };

        revBtn.setButtonText ("REV");
        revBtn.setClickingTogglesState (true);
        revBtn.setColour (juce::TextButton::buttonColourId, ui::Pal::padBase);
        revBtn.setColour (juce::TextButton::buttonOnColourId, ui::Pal::amber);
        revBtn.setColour (juce::TextButton::textColourOffId, ui::Pal::text);
        revBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        revBtn.onClick = [this] { editSelected ([this] (PadConfig& c) { c.reverse = revBtn.getToggleState(); }); };
        addAndMakeVisible (revBtn);

        addAndMakeVisible (waveView);

        // MIDI Note & Trigger Strip
        styleBtn (noteDownBtn); styleBtn (noteValBtn, ui::Pal::oledBg); styleBtn (noteUpBtn);
        noteDownBtn.onClick = [this] { editSelected ([] (PadConfig& c) { c.midiNote = juce::jlimit (0, 127, c.midiNote - 1); }); };
        noteUpBtn.onClick   = [this] { editSelected ([] (PadConfig& c) { c.midiNote = juce::jlimit (0, 127, c.midiNote + 1); }); };
        noteValBtn.onClick  = [this] { proc.triggerPadFromUI (selectedPad, 0.92f); };

        learnBtn.setButtonText ("MIDI LEARN");
        learnBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff342314));
        learnBtn.setColour (juce::TextButton::buttonOnColourId, ui::Pal::crimson);
        learnBtn.setColour (juce::TextButton::textColourOffId, ui::Pal::amber);
        learnBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        learnBtn.onClick = [this]
        {
            const bool armed = proc.getMidiLearnPad() == selectedPad;
            proc.setMidiLearnPad (armed ? -1 : selectedPad);
            refreshFromProcessor();
        };
        addAndMakeVisible (learnBtn);

        chokeBox.addItemList ({ "Choke Off", "Choke 1", "Choke 2", "Choke 3", "Choke 4" }, 1);
        chokeBox.onChange = [this]
        {
            if (syncingUi) return;
            editSelected ([this] (PadConfig& c) { c.chokeGroup = juce::jlimit (0, 4, chokeBox.getSelectedId() - 1); });
        };
        addAndMakeVisible (chokeBox);

        oneShotBtn.setButtonText ("ONE-SHOT");
        oneShotBtn.setClickingTogglesState (true);
        oneShotBtn.setColour (juce::TextButton::buttonColourId, ui::Pal::padBase);
        oneShotBtn.setColour (juce::TextButton::buttonOnColourId, ui::Pal::emerald);
        oneShotBtn.setColour (juce::TextButton::textColourOffId, ui::Pal::text);
        oneShotBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        oneShotBtn.onClick = [this] { editSelected ([this] (PadConfig& c) { c.oneShot = oneShotBtn.getToggleState(); }); };
        addAndMakeVisible (oneShotBtn);

        chromaBtn.setButtonText ("CHROMA");
        chromaBtn.setClickingTogglesState (true);
        chromaBtn.setColour (juce::TextButton::buttonColourId, ui::Pal::padBase);
        chromaBtn.setColour (juce::TextButton::buttonOnColourId, ui::Pal::cyan);
        chromaBtn.setColour (juce::TextButton::textColourOffId, ui::Pal::text);
        chromaBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        chromaBtn.onClick = [this] { editSelected ([this] (PadConfig& c) { c.chromatic = chromaBtn.getToggleState(); }); };
        addAndMakeVisible (chromaBtn);

        // 10 Per-Pad Sculpting Knobs
        auto makePadK = [this] (const char* title, juce::Colour col, const char* suf,
                                double lo, double hi, double def, double skew,
                                std::function<void (PadConfig&, double)> setter)
        {
            auto k = std::make_unique<ui::ValueKnob> (title, col, suf);
            k->setFonts (look);
            k->configureRange (lo, hi, def, skew);
            k->onChange = [this, setter] (double v) { editSelected ([&] (PadConfig& c) { setter (c, v); }); };
            addAndMakeVisible (*k);
            padKnobs.push_back (std::move (k));
        };

        makePadK ("LEVEL",  ui::Pal::ember,   "dB",  -36.0, 12.0,    0.0,  -4.0, [] (PadConfig& c, double v) { c.volumeDb = static_cast<float> (v); });
        makePadK ("PAN",    ui::Pal::ember,   "pan", -1.0,  1.0,     0.0,  -1.0, [] (PadConfig& c, double v) { c.pan = static_cast<float> (v); });
        makePadK ("TUNE",   ui::Pal::amber,   "st",  -24.0, 24.0,    0.0,  -1.0, [] (PadConfig& c, double v) { c.tune = static_cast<float> (v); });
        makePadK ("START",  ui::Pal::amber,   "%",   0.0,   0.90,    0.0,  -1.0, [] (PadConfig& c, double v) { c.startFrac = static_cast<float> (v); if (c.endFrac < c.startFrac + 0.04f) c.endFrac = juce::jmin (1.0f, c.startFrac + 0.04f); });
        makePadK ("DECAY",  ui::Pal::amber,   "s",   0.02,  5.0,     1.8,   0.5, [] (PadConfig& c, double v) { c.decaySec = static_cast<float> (v); });
        makePadK ("FILTER", ui::Pal::cyan,    "Hz",  120.0, 20000.0, 19500, 2200,[] (PadConfig& c, double v) { c.filterHz = static_cast<float> (v); });
        makePadK ("RESO",   ui::Pal::cyan,    "%",   0.0,   0.85,    0.10, -1.0, [] (PadConfig& c, double v) { c.filterRes = static_cast<float> (v); });
        makePadK ("PUNCH",  ui::Pal::crimson, "%",   0.0,   1.0,     0.0,  -1.0, [] (PadConfig& c, double v) { c.drive = static_cast<float> (v); });
        makePadK ("VERB",   ui::Pal::emerald, "%",   0.0,   1.0,     0.0,  -1.0, [] (PadConfig& c, double v) { c.verbSend = static_cast<float> (v); });
        makePadK ("DELAY",  ui::Pal::emerald, "%",   0.0,   1.0,     0.0,  -1.0, [] (PadConfig& c, double v) { c.dlySend = static_cast<float> (v); });

        // 8 Master Bus APVTS Knobs
        auto makeBusK = [this] (const char* id, const char* title, juce::Colour col, const char* suf)
        {
            auto k = std::make_unique<ui::ValueKnob> (title, col, suf);
            k->setFonts (look);
            k->attachApvts (proc.apvts, id);
            addAndMakeVisible (*k);
            busKnobs.push_back (std::move (k));
        };

        using namespace ParamIDs;
        makeBusK (busPunch, "BUS PUNCH", ui::Pal::ember,   "%");
        makeBusK (busClip,  "CLIPPER",   ui::Pal::crimson, "%");
        makeBusK (verbMix,  "VERB RET",  ui::Pal::cyan,    "%");
        makeBusK (verbSize, "VERB SIZE", ui::Pal::cyan,    "s");
        makeBusK (dlyMix,   "DLY RET",   ui::Pal::amber,   "%");
        makeBusK (dlyTime,  "DLY TIME",  ui::Pal::amber,   "s");
        makeBusK (dlyFb,    "DLY FB",    ui::Pal::amber,   "%");
        makeBusK (outDb,    "MASTER",    ui::Pal::emerald, "dB");

        selectPad (0);

        setResizable (true, true);
        setResizeLimits (820, 500, 1480, 920);
        setSize (1020, 620);
        startTimerHz (30);
    }

    ~DrumpadAudioProcessorEditor() override
    {
        stopTimer();
        proc.setMidiLearnPad (-1);
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        const auto full = getLocalBounds();
        g.fillAll (ui::Pal::outer);

        // Brushed titanium MPC hardware side cheeks (14 px)
        auto drawCheek = [&] (juce::Rectangle<int> c)
        {
            juce::ColourGradient cg (juce::Colour (0xff232732), static_cast<float> (c.getX()), 0.0f,
                                     juce::Colour (0xff12141a), static_cast<float> (c.getRight()), 0.0f, false);
            g.setGradientFill (cg);
            g.fillRect (c);
            g.setColour (ui::Pal::panelEdge);
            g.drawRect (c, 1);
        };
        drawCheek (full.withWidth (14));
        drawCheek (full.withLeft (full.getRight() - 14));

        // Main chassis
        auto face = full.reduced (14, 3).toFloat();
        juce::ColourGradient fg (juce::Colour (0xff1a1d26), face.getX(), face.getY(),
                                 ui::Pal::chassis, face.getX(), face.getBottom(), false);
        g.setGradientFill (fg);
        g.fillRoundedRectangle (face, 7.0f);
        g.setColour (ui::Pal::panelEdge);
        g.drawRoundedRectangle (face.reduced (0.5f), 7.0f, 1.1f);

        // Ember top divider line
        g.setColour (ui::Pal::ember.withAlpha (0.65f));
        g.fillRect (static_cast<int> (face.getX()) + 12, 56, static_cast<int> (face.getWidth()) - 24, 2);

        // Brand logo + DRUMPAD title
        int tx = static_cast<int> (face.getX()) + 16;
        if (logo.isValid())
        {
            g.drawImageWithin (logo, tx, 11, 36, 36, juce::RectanglePlacement::centred);
            tx += 44;
        }
        g.setFont (look.makeFont (23.0f, true));
        g.setColour (ui::Pal::text);
        g.drawText ("DRUMPAD", tx, 9, 130, 24, juce::Justification::centredLeft);
        g.setFont (look.makeFont (10.0f, false, true));
        g.setColour (ui::Pal::emberGlow);
        g.drawText ("FINSTA AUDIOWORKS  //  16-PAD STUDIO DRUM MACHINE", tx, 33, 270, 14, juce::Justification::centredLeft);

        auto drawPanel = [&] (juce::Rectangle<int> p, const juce::String& title, juce::Colour tag)
        {
            auto rf = p.toFloat();
            g.setColour (ui::Pal::panel);
            g.fillRoundedRectangle (rf, 6.0f);
            g.setColour (ui::Pal::panelEdge);
            g.drawRoundedRectangle (rf.reduced (0.5f), 6.0f, 1.0f);
            g.setColour (tag);
            g.fillRoundedRectangle (rf.getX() + 8.0f, rf.getY() + 6.5f, 3.5f, 11.0f, 1.5f);
            g.setFont (look.makeFont (11.5f, true));
            g.setColour (ui::Pal::text);
            g.drawText (title, p.withHeight (23).withTrimmedLeft (18), juce::Justification::centredLeft);
            g.setColour (ui::Pal::panelEdge.withAlpha (0.6f));
            g.drawHorizontalLine (p.getY() + 23, rf.getX() + 6.0f, rf.getRight() - 6.0f);
        };

        drawPanel (padBankPanel,  "4x4 VELOCITY PAD MATRIX  (DRAG & DROP WAV / FLAC / MP3)", ui::Pal::ember);
        drawPanel (padEditPanel,  "PAD " + juce::String (selectedPad + 1).paddedLeft ('0', 2) + " EDITOR  //  NOTE, SAMPLE & SCULPT", ui::Pal::cyan);
        drawPanel (masterPanel,   "MASTER DRUM BUS  //  PUNCH, CLIPPER, REVERB & DELAY", ui::Pal::emerald);
    }

    void resized() override
    {
        auto face = getLocalBounds().reduced (24, 10);

        // Top Bar (44 px)
        auto hdr = face.removeFromTop (44);
        hdr.removeFromLeft (310);
        meter.setBounds (hdr.removeFromRight (22).reduced (0, 2));
        hdr.removeFromRight (8);
        panicBtn.setBounds (hdr.removeFromRight (56).reduced (0, 6));
        hdr.removeFromRight (6);
        mapBtn.setBounds (hdr.removeFromRight (82).reduced (0, 6));
        hdr.removeFromRight (10);
        kitNextBtn.setBounds (hdr.removeFromRight (26).reduced (0, 6));
        hdr.removeFromRight (3);
        kitBtn.setBounds (hdr.removeFromRight (180).reduced (0, 6));
        hdr.removeFromRight (3);
        kitPrevBtn.setBounds (hdr.removeFromRight (26).reduced (0, 6));

        face.removeFromTop (10);

        // Bottom Master Bus Panel (104 px)
        masterPanel = face.removeFromBottom (104);
        face.removeFromBottom (8);

        // Main Split: Left 47% = 4x4 Pad Matrix, Right 53% = Selected Pad Editor
        const int gap = 10;
        const int leftW = (face.getWidth() - gap) * 47 / 100;
        padBankPanel = face.removeFromLeft (leftW);
        face.removeFromLeft (gap);
        padEditPanel = face;

        // Layout 4x4 Pads (MPC standard: bottom row = Pads 0..3, top row = Pads 12..15)
        auto pIn = padBankPanel.withTrimmedTop (26).reduced (8, 6);
        const int pGap = 6;
        const int pw = (pIn.getWidth()  - 3 * pGap) / 4;
        const int ph = (pIn.getHeight() - 3 * pGap) / 4;
        for (int i = 0; i < kNumPads; ++i)
        {
            const int rowFromBottom = i / 4;
            const int visualRow = 3 - rowFromBottom;
            const int col = i % 4;
            padCells[static_cast<size_t> (i)]->setBounds (pIn.getX() + col * (pw + pGap),
                                                          pIn.getY() + visualRow * (ph + pGap),
                                                          pw, ph);
        }

        // Layout Pad Editor Panel
        auto eIn = padEditPanel.withTrimmedTop (27).reduced (10, 6);

        // Row 1: Sound browser + LOAD + REV
        auto sndRow = eIn.removeFromTop (28);
        sndPrevBtn.setBounds (sndRow.removeFromLeft (26));
        sndRow.removeFromLeft (3);
        revBtn.setBounds (sndRow.removeFromRight (44));
        sndRow.removeFromRight (5);
        loadBtn.setBounds (sndRow.removeFromRight (66));
        sndRow.removeFromRight (5);
        sndNextBtn.setBounds (sndRow.removeFromRight (26));
        sndRow.removeFromRight (3);
        sndBtn.setBounds (sndRow);

        eIn.removeFromTop (7);

        // Row 2: Live Waveform Display
        waveView.setBounds (eIn.removeFromTop (88));
        eIn.removeFromTop (7);

        // Row 3: MIDI Note stepper + MIDI LEARN + Choke + One-Shot + Chroma
        auto midiRow = eIn.removeFromTop (26);
        noteDownBtn.setBounds (midiRow.removeFromLeft (24));
        midiRow.removeFromLeft (2);
        noteValBtn.setBounds (midiRow.removeFromLeft (72));
        midiRow.removeFromLeft (2);
        noteUpBtn.setBounds (midiRow.removeFromLeft (24));
        midiRow.removeFromLeft (6);
        learnBtn.setBounds (midiRow.removeFromLeft (78));
        midiRow.removeFromLeft (6);
        chokeBox.setBounds (midiRow.removeFromLeft (86));
        midiRow.removeFromLeft (6);
        const int halfRem = (midiRow.getWidth() - 5) / 2;
        oneShotBtn.setBounds (midiRow.removeFromLeft (halfRem));
        midiRow.removeFromLeft (5);
        chromaBtn.setBounds (midiRow);

        eIn.removeFromTop (8);

        // Row 4+5: 10 Pad Sculpting Knobs (2x5 grid)
        const int kw = eIn.getWidth() / 5;
        const int kh = eIn.getHeight() / 2;
        for (size_t i = 0; i < padKnobs.size(); ++i)
        {
            const int r = static_cast<int> (i) / 5;
            const int c = static_cast<int> (i) % 5;
            padKnobs[i]->setBounds (eIn.getX() + c * kw, eIn.getY() + r * kh, kw, kh);
        }

        // Master Bus 8 knobs
        auto mIn = masterPanel.withTrimmedTop (25).reduced (10, 3);
        const int mw = mIn.getWidth() / static_cast<int> (busKnobs.size());
        for (size_t i = 0; i < busKnobs.size(); ++i)
            busKnobs[i]->setBounds (mIn.getX() + static_cast<int> (i) * mw, mIn.getY(), mw, mIn.getHeight());
    }

private:
    void timerCallback() override
    {
        meter.tick();
        for (int i = 0; i < kNumPads; ++i)
            padCells[static_cast<size_t> (i)]->tickFlash (proc.consumePadActivity (i));

        if (proc.getSelectedPlayhead() >= 0.0f)
            waveView.repaint();

        const uint32_t rev = proc.getUiRevision();
        if (rev != lastRevision)
        {
            lastRevision = rev;
            refreshFromProcessor();
        }
    }

    void selectPad (int idx)
    {
        selectedPad = juce::jlimit (0, kNumPads - 1, idx);
        proc.setSelectedPad (selectedPad);
        waveView.setPad (selectedPad);
        refreshFromProcessor();
        repaint();
    }

    void editSelected (std::function<void (PadConfig&)> fn)
    {
        auto c = proc.getPadConfig (selectedPad);
        fn (c);
        proc.updatePadConfig (selectedPad, c);
        refreshFromProcessor();
    }

    void refreshFromProcessor()
    {
        syncingUi = true;
        const int learnIdx = proc.getMidiLearnPad();
        for (int i = 0; i < kNumPads; ++i)
            padCells[static_cast<size_t> (i)]->setVisualState (proc.getPadConfig (i), i == selectedPad, i == learnIdx);

        const auto cfg = proc.getPadConfig (selectedPad);
        kitBtn.setButtonText (proc.getCurrentKitName());
        sndBtn.setButtonText (cfg.name);
        revBtn.setToggleState (cfg.reverse, juce::dontSendNotification);
        noteValBtn.setButtonText (midiNoteToName (cfg.midiNote) + " (" + juce::String (cfg.midiNote) + ")");
        learnBtn.setToggleState (learnIdx == selectedPad, juce::dontSendNotification);
        chokeBox.setSelectedId (cfg.chokeGroup + 1, juce::dontSendNotification);
        oneShotBtn.setToggleState (cfg.oneShot, juce::dontSendNotification);
        chromaBtn.setToggleState (cfg.chromatic, juce::dontSendNotification);

        padKnobs[0]->setValSilent (cfg.volumeDb);
        padKnobs[1]->setValSilent (cfg.pan);
        padKnobs[2]->setValSilent (cfg.tune);
        padKnobs[3]->setValSilent (cfg.startFrac);
        padKnobs[4]->setValSilent (cfg.decaySec);
        padKnobs[5]->setValSilent (cfg.filterHz);
        padKnobs[6]->setValSilent (cfg.filterRes);
        padKnobs[7]->setValSilent (cfg.drive);
        padKnobs[8]->setValSilent (cfg.verbSend);
        padKnobs[9]->setValSilent (cfg.dlySend);

        waveView.repaint();
        syncingUi = false;
    }

    void stepKit (int delta)
    {
        const int n = proc.getNumPrograms();
        int next = (proc.getCurrentProgram() + delta) % n;
        if (next < 0) next += n;
        proc.loadFactoryKit (next);
        refreshFromProcessor();
    }

    void openKitMenu()
    {
        juce::PopupMenu menu;
        const auto& kits = getFactoryKits();
        for (size_t i = 0; i < kits.size(); ++i)
            menu.addItem (static_cast<int> (i) + 1, kits[i].name + "  [" + kits[i].category + "]",
                          true, proc.getCurrentProgram() == static_cast<int> (i));
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&kitBtn),
            [this] (int r) { if (r >= 1) { proc.loadFactoryKit (r - 1); refreshFromProcessor(); } });
    }

    void openLayoutMenu()
    {
        juce::PopupMenu menu;
        menu.addItem (1, "MPC Layout (C1 - D#2)");
        menu.addItem (2, "GM Drums Standard");
        menu.addItem (3, "MPC Upper (C2 - D#3)");
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&mapBtn),
            [this] (int r)
            {
                if (r == 1) proc.applyMidiLayout (MidiLayout::MpcC1);
                if (r == 2) proc.applyMidiLayout (MidiLayout::GmDrums);
                if (r == 3) proc.applyMidiLayout (MidiLayout::MpcC2);
                refreshFromProcessor();
            });
    }

    void stepPadSound (int delta)
    {
        auto c = proc.getPadConfig (selectedPad);
        int idx = c.soundIndex < 0 ? 0 : (c.soundIndex + delta) % kNumFactorySounds;
        if (idx < 0) idx += kNumFactorySounds;
        proc.setPadFactorySound (selectedPad, idx);
        proc.triggerPadFromUI (selectedPad, 0.90f);
        refreshFromProcessor();
    }

    void openSoundMenu()
    {
        juce::PopupMenu menu;
        const auto& all = getFactorySoundList();
        const int cur = proc.getPadConfig (selectedPad).soundIndex;
        juce::StringArray cats;
        for (const auto& s : all) cats.addIfNotAlreadyThere (s.category);
        for (const auto& cat : cats)
        {
            juce::PopupMenu sub;
            for (int i = 0; i < kNumFactorySounds; ++i)
                if (juce::String (all[static_cast<size_t> (i)].category) == cat)
                    sub.addItem (i + 1, all[static_cast<size_t> (i)].name, true, cur == i);
            menu.addSubMenu (cat, sub);
        }
        menu.addSeparator();
        menu.addItem (999, "Load Custom Audio File (WAV / FLAC / MP3)...");
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&sndBtn),
            [this] (int r)
            {
                if (r == 999) chooseCustomSample();
                else if (r >= 1 && r <= kNumFactorySounds)
                {
                    proc.setPadFactorySound (selectedPad, r - 1);
                    proc.triggerPadFromUI (selectedPad, 0.90f);
                    refreshFromProcessor();
                }
            });
    }

    void chooseCustomSample()
    {
        chooser = std::make_unique<juce::FileChooser> (
            "Load Drum Sample for Pad " + juce::String (selectedPad + 1),
            juce::File::getSpecialLocation (juce::File::userMusicDirectory),
            "*.wav;*.flac;*.mp3;*.aif;*.aiff;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc)
            {
                const auto file = fc.getResult();
                if (file.existsAsFile() && proc.loadCustomSampleOnPad (selectedPad, file))
                {
                    proc.triggerPadFromUI (selectedPad, 0.92f);
                    refreshFromProcessor();
                }
            });
    }

    DrumpadAudioProcessor& proc;
    ui::DrumpadLook look;
    juce::Image logo;

    juce::TextButton kitPrevBtn { "<" }, kitBtn { "Trap 808" }, kitNextBtn { ">" };
    juce::TextButton mapBtn { "MIDI MAP" }, panicBtn { "PANIC" };
    ui::StereoMeter meter;

    std::array<std::unique_ptr<ui::DrumPadCell>, kNumPads> padCells;

    juce::TextButton sndPrevBtn { "<" }, sndBtn { "Kick 01 Punch" }, sndNextBtn { ">" };
    juce::TextButton loadBtn { "LOAD" }, revBtn;
    ui::PadWaveformView waveView;

    juce::TextButton noteDownBtn { "-" }, noteValBtn { "C1 (36)" }, noteUpBtn { "+" };
    juce::TextButton learnBtn, oneShotBtn, chromaBtn;
    juce::ComboBox chokeBox;

    std::vector<std::unique_ptr<ui::ValueKnob>> padKnobs, busKnobs;
    juce::Rectangle<int> padBankPanel, padEditPanel, masterPanel;
    std::unique_ptr<juce::FileChooser> chooser;

    int selectedPad = 0;
    uint32_t lastRevision = 0;
    bool syncingUi = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumpadAudioProcessorEditor)
};

inline juce::AudioProcessorEditor* DrumpadAudioProcessor::createEditor()
{
    return new DrumpadAudioProcessorEditor (*this);
}
} // namespace finsta_drumpad

