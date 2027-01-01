#include "PluginEditor.h"
#include "AbyssAssets.h"

namespace ac = abyss::ui::Colours;

namespace
{
struct KeyMapEntry { int keyCode; int semiOffset; };

const std::array<KeyMapEntry, 24>& getQwertyMap()
{
    static const std::array<KeyMapEntry, 24> kMap {{
        { 'z', 0 }, { 's', 1 }, { 'x', 2 }, { 'd', 3 }, { 'c', 4 }, { 'v', 5 }, { 'g', 6 },
        { 'b', 7 }, { 'h', 8 }, { 'n', 9 }, { 'j', 10 }, { 'm', 11 },
        { 'q', 12 }, { '2', 13 }, { 'w', 14 }, { '3', 15 }, { 'e', 16 }, { 'r', 17 }, { '5', 18 },
        { 't', 19 }, { '6', 20 }, { 'y', 21 }, { '7', 22 }, { 'u', 23 }
    }};
    return kMap;
}
} // namespace

AbyssAudioProcessorEditor::AbyssAudioProcessorEditor (AbyssAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p), scope (p), meter (p), keybed (p.keyboardState)
{
    setLookAndFeel (&look);
    setWantsKeyboardFocus (true);

    brandLogo = juce::ImageCache::getFromMemory (AbyssAssets::finstaaudioworkslogo_png,
                                                 AbyssAssets::finstaaudioworkslogo_pngSize);

    // --- Top bar controls ---
    auto styleBtn = [this] (juce::TextButton& b, const juce::String& tip, juce::Colour bg = ac::knobBody)
    {
        b.setColour (juce::TextButton::buttonColourId, bg);
        b.setColour (juce::TextButton::textColourOffId, ac::text);
        b.setTooltip (tip);
        addAndMakeVisible (b);
    };

    styleBtn (prevPresetBtn, "Previous factory preset");
    styleBtn (presetBtn,     "Click to browse 24 factory presets & user presets", ac::oledBg);
    styleBtn (nextPresetBtn, "Next factory preset");
    styleBtn (previewBtn,    "Audition current dark patch (Space)", juce::Colour (0xff42181f));
    styleBtn (randomBtn,     "Generate a musical dark random patch");
    styleBtn (undoBtn,       "Undo last parameter or preset change");
    styleBtn (panicBtn,      "All notes off & clear FX tails");
    styleBtn (saveBtn,       "Save current patch to User Presets");

    prevPresetBtn.onClick = [this] { stepPreset (-1); };
    nextPresetBtn.onClick = [this] { stepPreset (1); };
    presetBtn.onClick     = [this] { openPresetMenu(); };
    previewBtn.onClick    = [this] { proc.triggerPreviewNote ((keybed.getBaseOctave() + 1) * 12, 0.90f); };
    randomBtn.onClick     = [this] { proc.randomizePatch(); refreshPresetTitle(); };
    undoBtn.onClick       = [this] { proc.undoManager.undo(); refreshPresetTitle(); };
    panicBtn.onClick      = [this] { proc.panicStopAll(); };
    saveBtn.onClick       = [this] { saveUserPresetDialog(); };

    dragWavBtn = std::make_unique<abyss::ui::AbyssDragWavButton> (proc, look);
    addAndMakeVisible (*dragWavBtn);

    addAndMakeVisible (scope);
    addAndMakeVisible (meter);

    voicesBadge.setFont (look.makeFont (11.5f, true));
    voicesBadge.setJustificationType (juce::Justification::centred);
    voicesBadge.setColour (juce::Label::textColourId, ac::amber);
    voicesBadge.setText ("0/16 V", juce::dontSendNotification);
    addAndMakeVisible (voicesBadge);

    // --- Helper builders for the 4 hardware panels ---
    auto addCombo = [this] (auto& list, const char* id, const char* label)
    {
        auto c = std::make_unique<abyss::ui::AbyssCombo> (proc.apvts, id, label);
        c->setFontStyle (look);
        addAndMakeVisible (*c);
        list.push_back (std::move (c));
    };
    auto addKnob = [this] (auto& list, const char* id, const char* label, juce::Colour col, const char* suf = "")
    {
        auto k = std::make_unique<abyss::ui::AbyssKnob> (proc.apvts, id, label, col, suf);
        k->setFontStyle (look);
        addAndMakeVisible (*k);
        list.push_back (std::move (k));
    };

    using namespace abyss::ParamIDs;

    // 1) OSCILLATORS & UNISON (4 combos + 12 knobs)
    addCombo (oscCombos, wave1,   "OSC 1 WAVE");
    addCombo (oscCombos, wave2,   "OSC 2 WAVE");
    addCombo (oscCombos, subWave, "SUB WAVE");
    addCombo (oscCombos, subOct,  "SUB OCT");

    addKnob (oscKnobs, oscMix,     "MIX",    ac::crimson, "%");
    addKnob (oscKnobs, osc2Semi,   "SEMI 2", ac::crimson, "st");
    addKnob (oscKnobs, osc2Detune, "FINE 2", ac::crimson, "ct");
    addKnob (oscKnobs, morph,      "MORPH",  ac::amber,   "%");
    addKnob (oscKnobs, fm,         "FM",     ac::amber);
    addKnob (oscKnobs, ringMod,    "RING",   ac::amber,   "%");
    addKnob (oscKnobs, sub,        "SUB",    ac::crimson, "%");
    addKnob (oscKnobs, noise,      "NOISE",  ac::crimson, "%");
    addKnob (oscKnobs, unison,     "UNISON", ac::ice,     "x");
    addKnob (oscKnobs, uniDetune,  "DETUNE", ac::ice,     "ct");
    addKnob (oscKnobs, uniSpread,  "SPREAD", ac::ice,     "%");
    addKnob (oscKnobs, drift,      "DRIFT",  ac::ice,     "%");

    // 2) ZDF FILTER & ENVELOPES (1 combo + 16 knobs)
    addCombo (fltCombos, fltMode, "FILTER MODEL");

    addKnob (fltKnobs, cutoff,   "CUTOFF",  ac::crimson, "Hz");
    addKnob (fltKnobs, res,      "RESO",    ac::crimson, "%");
    addKnob (fltKnobs, fltDrive, "F-DRIVE", ac::crimson, "%");
    addKnob (fltKnobs, fEnv,     "F-ENV",   ac::amber,   "oct");
    addKnob (fltKnobs, fVel,     "VEL->F",  ac::amber,   "%");
    addKnob (fltKnobs, keyTrack, "KEYTRK",  ac::amber,   "%");
    addKnob (fltKnobs, fAtk,     "F-ATK",   ac::amber,   "s");
    addKnob (fltKnobs, fDec,     "F-DEC",   ac::amber,   "s");

    addKnob (fltKnobs, fSus,     "F-SUS",   ac::amber,   "%");
    addKnob (fltKnobs, fRel,     "F-REL",   ac::amber,   "s");
    addKnob (fltKnobs, aAtk,     "AMP ATK", ac::ice,     "s");
    addKnob (fltKnobs, aDec,     "AMP DEC", ac::ice,     "s");
    addKnob (fltKnobs, aSus,     "AMP SUS", ac::ice,     "%");
    addKnob (fltKnobs, aRel,     "AMP REL", ac::ice,     "s");
    addKnob (fltKnobs, pEnv,     "P-PUNCH", ac::crimson, "st");
    addKnob (fltKnobs, pDec,     "P-DEC",   ac::crimson, "s");

    // 3) MODULATION, VOICE & DARK ARP (5 combos + 9 knobs)
    addCombo (modCombos, lfo1Shape,  "LFO 1 SHAPE");
    addCombo (modCombos, voiceMode,  "VOICE MODE");
    addCombo (modCombos, arpMode,    "DARK ARP");
    addCombo (modCombos, arpRate,    "ARP RATE");
    addCombo (modCombos, arpOctaves, "ARP OCT");

    addKnob (modKnobs, lfo1Rate,   "LFO1 HZ",  ac::violet,  "Hz");
    addKnob (modKnobs, lfo1Filter, "L1->FLT",  ac::violet,  "oct");
    addKnob (modKnobs, lfo1Pitch,  "L1->PTCH", ac::violet,  "st");
    addKnob (modKnobs, lfo2Rate,   "LFO2 HZ",  ac::violet,  "Hz");
    addKnob (modKnobs, lfo2Morph,  "L2->MRPH", ac::violet,  "%");
    addKnob (modKnobs, lfo2Amp,    "L2->TREM", ac::violet,  "%");
    addKnob (modKnobs, glide,      "GLIDE",    ac::ice,     "s");
    addKnob (modKnobs, bendRange,  "BEND",     ac::ice,     "st");
    addKnob (modKnobs, arpGate,    "ARP GATE", ac::crimson, "%");

    // 4) DARK DIRT, FX RACK & OUTPUT (1 combo + 12 knobs)
    addCombo (fxCombos, dirtMode, "DIRT CHARACTER");

    addKnob (fxKnobs, drive,      "DRIVE",     ac::crimson, "%");
    addKnob (fxKnobs, chorus,     "CHORUS",    ac::ice,     "%");
    addKnob (fxKnobs, delayMix,   "DLY MIX",   ac::ice,     "%");
    addKnob (fxKnobs, delayTime,  "DLY TIME",  ac::ice,     "s");
    addKnob (fxKnobs, delayFb,    "DLY FB",    ac::ice,     "%");
    addKnob (fxKnobs, reverbMix,  "ABYSS VRB", ac::violet,  "%");
    addKnob (fxKnobs, reverbSize, "VRB SIZE",  ac::violet,  "s");
    addKnob (fxKnobs, reverbDark, "VRB DARK",  ac::violet,  "%");
    addKnob (fxKnobs, eqLow,      "EQ LOW",    ac::amber,   "dB");
    addKnob (fxKnobs, eqMid,      "EQ MID",    ac::amber,   "dB");
    addKnob (fxKnobs, eqHigh,     "EQ HIGH",   ac::amber,   "dB");
    addKnob (fxKnobs, gainDb,     "OUTPUT",    ac::emerald, "dB");

    // --- Bottom octave & keybed bar ---
    styleBtn (octDownBtn, "Shift keybed down one octave");
    styleBtn (octUpBtn,   "Shift keybed up one octave");
    octDownBtn.onClick = [this] { keybed.setBaseOctave (keybed.getBaseOctave() - 1); octLabel.setText ("C" + juce::String (keybed.getBaseOctave()) + "-B" + juce::String (keybed.getBaseOctave() + 2), juce::dontSendNotification); };
    octUpBtn.onClick   = [this] { keybed.setBaseOctave (keybed.getBaseOctave() + 1); octLabel.setText ("C" + juce::String (keybed.getBaseOctave()) + "-B" + juce::String (keybed.getBaseOctave() + 2), juce::dontSendNotification); };

    octLabel.setFont (look.makeFont (12.5f, true));
    octLabel.setJustificationType (juce::Justification::centred);
    octLabel.setColour (juce::Label::textColourId, ac::text);
    octLabel.setText ("C2-B4", juce::dontSendNotification);
    addAndMakeVisible (octLabel);
    addAndMakeVisible (keybed);

    refreshPresetTitle();

#ifdef ABYSS_EMBEDDED_IN_DAW
    setResizable (false, false);
#else
    setResizable (true, true);
    setResizeLimits (1040, 700, 1760, 1140);
#endif
    setSize (1200, 800);

    startTimerHz (30);
}

AbyssAudioProcessorEditor::~AbyssAudioProcessorEditor()
{
    stopTimer();
    for (int note : heldComputerNotes)
        proc.keyboardState.noteOff (1, note, 0.0f);
    heldComputerNotes.clear();
    setLookAndFeel (nullptr);
}

void AbyssAudioProcessorEditor::paint (juce::Graphics& g)
{
    const auto full = getLocalBounds();
    const float fw = static_cast<float> (full.getWidth());
    const float fh = static_cast<float> (full.getHeight());

    // Deep volcanic obsidian monolith backdrop with subtle crimson-violet underglow
    juce::ColourGradient bgGrad (juce::Colour (0xff120c1b), fw * 0.5f, 0.0f,
                                 ac::bg, fw * 0.5f, fh, false);
    g.setGradientFill (bgGrad);
    g.fillAll();

    // Subtle molten crimson abyssal aura behind center seam
    juce::ColourGradient abyssAura (ac::crimson.withAlpha (0.14f), fw * 0.5f, fh * 0.48f,
                                    juce::Colours::transparentBlack, fw * 0.5f, fh * 0.96f, true);
    g.setGradientFill (abyssAura);
    g.fillRect (full);

    // Forged dark-metal side monolith armor cheeks (left & right 16px)
    auto drawCheek = [&] (juce::Rectangle<int> cheek, bool isLeft)
    {
        juce::ColourGradient cg (juce::Colour (0xff231b2d), static_cast<float> (isLeft ? cheek.getRight() : cheek.getX()), 0.0f,
                                 juce::Colour (0xff0a080f), static_cast<float> (isLeft ? cheek.getX() : cheek.getRight()), 0.0f, false);
        g.setGradientFill (cg);
        g.fillRect (cheek);
        g.setColour (ac::crimson.withAlpha (0.45f));
        g.fillRect (isLeft ? cheek.getRight() - 2 : cheek.getX(), 0, 2, full.getHeight());

        // Armor hex bolts along side cheek
        const float bx = cheek.toFloat().getCentreX();
        for (float yf : { 0.05f, 0.50f, 0.95f })
        {
            const float by = fh * yf;
            g.setColour (juce::Colour (0xff060508));
            g.fillEllipse (bx - 4.5f, by - 4.5f, 9.0f, 9.0f);
            g.setColour (juce::Colour (0xff493857));
            g.drawEllipse (bx - 4.5f, by - 4.5f, 9.0f, 9.0f, 1.0f);
            g.setColour (ac::crimson.withAlpha (0.55f));
            g.fillEllipse (bx - 1.5f, by - 1.5f, 3.0f, 3.0f);
        }
    };
    drawCheek (full.withWidth (16), true);
    drawCheek (full.withLeft (full.getRight() - 16), false);

    // Top sculpted obsidian-steel monolith header bar (64 px)
    auto topBar = full.reduced (16, 0).removeFromTop (64);
    juce::ColourGradient topGrad (juce::Colour (0xff191324), 0.0f, 0.0f,
                                  ac::topBar, 0.0f, static_cast<float> (topBar.getBottom()), false);
    g.setGradientFill (topGrad);
    g.fillRect (topBar);

    // Molten glowing crimson-ember divider line under header
    juce::ColourGradient seamGrad (ac::violet.withAlpha (0.2f), static_cast<float> (topBar.getX()), 0.0f,
                                   ac::violet.withAlpha (0.2f), static_cast<float> (topBar.getRight()), 0.0f, false);
    seamGrad.addColour (0.25, ac::crimson);
    seamGrad.addColour (0.50, ac::ember);
    seamGrad.addColour (0.75, ac::crimson);
    g.setGradientFill (seamGrad);
    g.fillRect (topBar.getX(), topBar.getBottom() - 2, topBar.getWidth(), 2);

    // Brand logo + sculpted glowing ABYSS wordmark
    int textX = topBar.getX() + 10;
    if (brandLogo.isValid())
    {
        // Subtle crimson halo behind logo
        g.setColour (ac::crimson.withAlpha (0.18f));
        g.fillEllipse (static_cast<float> (textX - 2), 9.0f, 44.0f, 44.0f);
        g.drawImageWithin (brandLogo, textX, 11, 40, 40, juce::RectanglePlacement::centred);
        textX += 48;
    }

    // Glowing wordmark shadow + metallic foreground
    g.setFont (look.makeFont (29.0f, true));
    g.setColour (ac::crimson.withAlpha (0.45f));
    g.drawText ("A B Y S S", textX + 1, 7, 175, 30, juce::Justification::centredLeft);
    g.setColour (ac::text);
    g.drawText ("A B Y S S", textX, 6, 175, 30, juce::Justification::centredLeft);

    g.setFont (look.makeFont (10.0f, true));
    g.setColour (ac::crimsonGlow);
    g.drawText ("FINSTA AUDIOWORKS  //  DARK MONOLITH SYNTH", textX, 37, 250, 15, juce::Justification::centredLeft);

    // Forged dark-hardware section panels with corner rivets & crimson-glow tags
    auto drawPanel = [&] (juce::Rectangle<int> area, const juce::String& title, juce::Colour tagCol)
    {
        auto rf = area.toFloat();
        juce::ColourGradient pGrad (ac::panelTop, rf.getX(), rf.getY(), ac::panel, rf.getX(), rf.getBottom(), false);
        g.setGradientFill (pGrad);
        g.fillRoundedRectangle (rf, 7.0f);

        // Subtle outer glow edge
        g.setColour (tagCol.withAlpha (0.16f));
        g.drawRoundedRectangle (rf.expanded (0.5f), 7.5f, 1.5f);
        g.setColour (ac::panelEdge);
        g.drawRoundedRectangle (rf.reduced (0.5f), 7.0f, 1.0f);

        // Recessed header bar
        auto hdr = area.withHeight (26);
        juce::ColourGradient hGrad (juce::Colour (0xff0a080f), rf.getX(), rf.getY(),
                                    juce::Colour (0xff15101d), rf.getRight(), rf.getY(), false);
        g.setGradientFill (hGrad);
        g.fillRoundedRectangle (hdr.toFloat(), 7.0f);
        g.fillRect (hdr.withTop (hdr.getBottom() - 6));

        // Glowing LED vertical blade + status dot
        g.setColour (tagCol.withAlpha (0.35f));
        g.fillRoundedRectangle (static_cast<float> (hdr.getX() + 7), static_cast<float> (hdr.getY() + 5), 6.0f, 16.0f, 2.5f);
        g.setColour (tagCol);
        g.fillRoundedRectangle (static_cast<float> (hdr.getX() + 8.5f), static_cast<float> (hdr.getY() + 6.5f), 3.0f, 13.0f, 1.5f);

        g.setFont (look.makeFont (12.5f, true));
        g.setColour (ac::text);
        g.drawText (title, hdr.withTrimmedLeft (20), juce::Justification::centredLeft);

        // Corner micro rivets on right side of panel header
        const float rx = rf.getRight() - 12.0f, ry = static_cast<float> (hdr.getCentreY());
        g.setColour (tagCol.withAlpha (0.7f));
        g.fillEllipse (rx - 2.5f, ry - 2.5f, 5.0f, 5.0f);

        g.setColour (tagCol.withAlpha (0.35f));
        g.drawHorizontalLine (hdr.getBottom(), rf.getX() + 2.0f, rf.getRight() - 2.0f);
    };

    drawPanel (oscPanel, "OSCILLATORS, DARK WAVETABLES & UNISON", ac::crimsonGlow);
    drawPanel (fltPanel, "ZDF FILTER, ENVELOPES & PITCH PUNCH",   ac::ember);
    drawPanel (modPanel, "MODULATION, VOICE & DARK ARPEGGIATOR",  ac::violet);
    drawPanel (fxPanel,  "DARK DIRT, ABYSS FX RACK & SCULPT EQ",  ac::crimson);
}

void AbyssAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (16, 0);

    // --- Top bar (64 px) ---
    auto top = area.removeFromTop (64).reduced (10, 11);
    top.removeFromLeft (288); // logo & wordmark area

    // Preset browser cluster
    prevPresetBtn.setBounds (top.removeFromLeft (28));
    top.removeFromLeft (3);
    presetBtn.setBounds (top.removeFromLeft (195));
    top.removeFromLeft (3);
    nextPresetBtn.setBounds (top.removeFromLeft (28));
    top.removeFromLeft (10);

    // Action buttons aligned right
    const int btnGap = 5;
    dragWavBtn->setBounds (top.removeFromRight (74));
    top.removeFromRight (btnGap);
    saveBtn.setBounds (top.removeFromRight (48));
    top.removeFromRight (btnGap);
    panicBtn.setBounds (top.removeFromRight (52));
    top.removeFromRight (btnGap);
    undoBtn.setBounds (top.removeFromRight (48));
    top.removeFromRight (btnGap);
    randomBtn.setBounds (top.removeFromRight (44));
    top.removeFromRight (btnGap);
    previewBtn.setBounds (top.removeFromRight (50));
    top.removeFromRight (10);

    // Dramatic center Abyssal Rift Scope + Meter + Voice Badge fill all remaining center space
    voicesBadge.setBounds (top.removeFromRight (44));
    top.removeFromRight (4);
    meter.setBounds (top.removeFromRight (22));
    top.removeFromRight (6);
    scope.setBounds (top);

    // --- Bottom keybed bar (92 px) ---
    auto bottom = area.removeFromBottom (92).reduced (10, 6);
    auto octCol = bottom.removeFromLeft (86);
    bottom.removeFromLeft (8);
    octUpBtn.setBounds (octCol.removeFromTop (24));
    octCol.removeFromTop (3);
    octLabel.setBounds (octCol.removeFromTop (24));
    octCol.removeFromTop (3);
    octDownBtn.setBounds (octCol.removeFromTop (24));
    keybed.setBounds (bottom);

    // --- 2x2 Hardware Section Grid ---
    auto body = area.reduced (10, 6);
    const int gap = 10;
    const int leftW = (body.getWidth() - gap) * 46 / 100;
    const int topH  = (body.getHeight() - gap) * 53 / 100;

    auto topRow = body.removeFromTop (topH);
    body.removeFromTop (gap);

    oscPanel = topRow.removeFromLeft (leftW);
    topRow.removeFromLeft (gap);
    fltPanel = topRow;

    modPanel = body.removeFromLeft (leftW);
    body.removeFromLeft (gap);
    fxPanel = body;

    auto layoutPanel = [] (juce::Rectangle<int> panel,
                           std::vector<std::unique_ptr<abyss::ui::AbyssCombo>>& combos,
                           std::vector<std::unique_ptr<abyss::ui::AbyssKnob>>& knobs,
                           int knobCols, int knobRows)
    {
        auto inner = panel.withTrimmedTop (28).reduced (10, 6);

        if (! combos.empty())
        {
            auto comboRow = inner.removeFromTop (38);
            inner.removeFromTop (6);
            const int n = static_cast<int> (combos.size());
            const int cGap = 8;
            const int cw = (comboRow.getWidth() - cGap * (n - 1)) / n;
            for (int i = 0; i < n; ++i)
                combos[static_cast<size_t> (i)]->setBounds (comboRow.getX() + i * (cw + cGap),
                                                            comboRow.getY(), cw, comboRow.getHeight());
        }

        if (! knobs.empty() && knobCols > 0 && knobRows > 0)
        {
            const int kGapX = 4;
            const int kGapY = 6;
            const int kw = (inner.getWidth()  - kGapX * (knobCols - 1)) / knobCols;
            const int kh = (inner.getHeight() - kGapY * (knobRows - 1)) / knobRows;
            for (size_t i = 0; i < knobs.size(); ++i)
            {
                const int r = static_cast<int> (i) / knobCols;
                const int c = static_cast<int> (i) % knobCols;
                knobs[i]->setBounds (inner.getX() + c * (kw + kGapX),
                                     inner.getY() + r * (kh + kGapY),
                                     kw, kh);
            }
        }
    };

    layoutPanel (oscPanel, oscCombos, oscKnobs, 6, 2);
    layoutPanel (fltPanel, fltCombos, fltKnobs, 8, 2);
    layoutPanel (modPanel, modCombos, modKnobs, 5, 2);
    layoutPanel (fxPanel,  fxCombos,  fxKnobs,  6, 2);
}

void AbyssAudioProcessorEditor::timerCallback()
{
    scope.refresh();
    meter.refresh();
    keybed.repaint();

    const int v = proc.getActiveVoices();
    voicesBadge.setText (juce::String (v) + "/16 V", juce::dontSendNotification);
    voicesBadge.setColour (juce::Label::textColourId, v > 0 ? ac::crimsonGlow : ac::textMuted);

    const auto name = proc.getCurrentPresetName();
    if (presetBtn.getButtonText() != name)
        presetBtn.setButtonText (name);
}

bool AbyssAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    if (key.isKeyCode (juce::KeyPress::spaceKey))
    {
        proc.triggerPreviewNote ((keybed.getBaseOctave() + 1) * 12, 0.90f);
        return true;
    }

    const int ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    for (const auto& entry : getQwertyMap())
    {
        if (entry.keyCode == ch)
        {
            const int note = (keybed.getBaseOctave() + 1) * 12 + entry.semiOffset;
            if (heldComputerNotes.insert (note).second)
                proc.keyboardState.noteOn (1, note, 0.88f);
            return true;
        }
    }
    return false;
}

bool AbyssAudioProcessorEditor::keyStateChanged (bool)
{
    bool handled = false;
    std::vector<int> toRelease;
    for (const auto& entry : getQwertyMap())
    {
        const int note = (keybed.getBaseOctave() + 1) * 12 + entry.semiOffset;
        if (heldComputerNotes.count (note) > 0 && ! juce::KeyPress::isKeyCurrentlyDown (entry.keyCode)
            && ! juce::KeyPress::isKeyCurrentlyDown (juce::CharacterFunctions::toUpperCase (entry.keyCode)))
        {
            toRelease.push_back (note);
        }
    }
    for (int note : toRelease)
    {
        heldComputerNotes.erase (note);
        proc.keyboardState.noteOff (1, note, 0.0f);
        handled = true;
    }
    return handled;
}

void AbyssAudioProcessorEditor::refreshPresetTitle()
{
    presetBtn.setButtonText (proc.getCurrentPresetName());
}

void AbyssAudioProcessorEditor::stepPreset (int delta)
{
    const int n = proc.getNumPrograms();
    if (n <= 0) return;
    int idx = (proc.getCurrentProgram() + delta) % n;
    if (idx < 0) idx += n;
    proc.loadFactoryPreset (idx);
    refreshPresetTitle();
}

void AbyssAudioProcessorEditor::openPresetMenu()
{
    juce::PopupMenu menu;
    const auto& presets = abyss::getFactoryPresets();

    // Group factory presets by category
    juce::StringArray categories;
    for (const auto& fp : presets)
        categories.addIfNotAlreadyThere (fp.category);

    for (const auto& cat : categories)
    {
        juce::PopupMenu sub;
        for (size_t i = 0; i < presets.size(); ++i)
        {
            if (presets[i].category == cat)
            {
                const bool isCur = (proc.getCurrentPresetName() == presets[i].name);
                sub.addItem (static_cast<int> (i) + 1, presets[i].name, true, isCur);
            }
        }
        menu.addSubMenu (cat, sub);
    }

    const auto users = proc.listUserPresets();
    if (! users.isEmpty())
    {
        menu.addSeparator();
        juce::PopupMenu userSub;
        for (int i = 0; i < users.size(); ++i)
            userSub.addItem (1000 + i, users[i], true, proc.getCurrentPresetName() == users[i]);
        menu.addSubMenu ("User Presets", userSub);
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetBtn),
        [this, users] (int result)
        {
            if (result >= 1 && result < 1000)
            {
                proc.loadFactoryPreset (result - 1);
                refreshPresetTitle();
            }
            else if (result >= 1000)
            {
                const int idx = result - 1000;
                if (idx >= 0 && idx < users.size())
                {
                    proc.loadUserPreset (users[idx]);
                    refreshPresetTitle();
                }
            }
        });
}

void AbyssAudioProcessorEditor::saveUserPresetDialog()
{
    auto* aw = new juce::AlertWindow ("Save ABYSS User Preset",
                                      "Enter a name for your dark preset:",
                                      juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("name", proc.getCurrentPresetName(), "Preset Name:");
    aw->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    aw->enterModalState (true, juce::ModalCallbackFunction::create (
        [this, aw] (int res)
        {
            if (res == 1)
            {
                auto name = aw->getTextEditorContents ("name").trim();
                if (name.isNotEmpty())
                {
                    proc.saveUserPreset (name);
                    refreshPresetTitle();
                }
            }
            delete aw;
        }), false);
}

