#include "PluginEditor.h"
#include "EqGraph.h"
#include "BinaryData.h"
#include "FactoryPresets.h"
#include <cmath>
#include <utility>

using namespace Ui;

namespace
{
constexpr int largeKnob = 98, smallKnob = 66;
constexpr int rowOne = 482, rowTwo = 716;
constexpr int frontBottom = 34 + largeKnob + 42;
const juce::Rectangle<int> voiceArea { 40, 92, 714, 368 }, eqArea { 774, 92, 640, 368 }, meterArea { 1434, 92, 66, 368 };
const juce::Rectangle<int> outputArea { 1262, 716, 238, 206 };

juce::String dbText(double value) { return signedDb(value); }
juce::String wholeDb(double value) { return juce::String(value, 1) + " dB"; }
juce::String percentText(double value) { return juce::String(juce::roundToInt(value)) + " %"; }
juce::String secondsText(double value) { return juce::String(value, 2) + " s"; }
juce::String timeText(double value) { return value >= 1000.0 ? juce::String(value / 1000.0, 2) + " s" : milliseconds(value); }
}

// The plate itself is drawn once per page and size; only screens and touched controls repaint after that.
struct M4NUVOK4LZAudioProcessorEditor::Plate final : juce::Component
{
    struct Face final : juce::Component
    {
        explicit Face(M4NUVOK4LZAudioProcessorEditor& ownerToUse) : owner(ownerToUse)
        {
            setOpaque(true);
            setInterceptsMouseClicks(false, false);
            setBufferedToImage(true);
        }
        void paint(juce::Graphics& g) override { owner.paintPlate(g); }
        M4NUVOK4LZAudioProcessorEditor& owner;
    };

    explicit Plate(M4NUVOK4LZAudioProcessorEditor& owner) : face(owner)
    {
        setSize(designWidth, designHeight);
        face.setBounds(getLocalBounds());
        addAndMakeVisible(face);
    }
    Face face;
};

M4NUVOK4LZAudioProcessorEditor::M4NUVOK4LZAudioProcessorEditor(M4NUVOK4LZAudioProcessor& processorToUse)
    : juce::AudioProcessorEditor(processorToUse), processor(processorToUse), voiceScreen(processorToUse), outputMeter(processorToUse)
{
    processor.editorOpen.store(true, std::memory_order_relaxed);
    setLookAndFeel(&look);
    setOpaque(true);
    openGLContext.setComponentPaintingEnabled(true);
    openGLContext.setContinuousRepainting(false);
    openGLContext.attachTo(*this);

    logo = juce::ImageFileFormat::loadFrom(BinaryData::m4nuenginelogosteel_png, BinaryData::m4nuenginelogosteel_pngSize);
    plate = std::make_unique<Plate>(*this);
    addAndMakeVisible(*plate);

    eqGraph = std::make_unique<EqGraph>(processor);
    eqGraph->setComponentID("eqGraph");
    eqGraph->setBounds(eqArea);
    voiceScreen.setBounds(voiceArea);
    outputMeter.setBounds(meterArea);
    plate->addAndMakeVisible(voiceScreen);
    plate->addAndMakeVisible(*eqGraph);
    plate->addAndMakeVisible(outputMeter);

    buildHeader();
    buildFront();
    buildDetails();
    showPage(Page::front);
    updateLights();
    tooltips = std::make_unique<juce::TooltipWindow>(this, 800);
    tooltips->setLookAndFeel(&look);

    setResizable(true, true);
    constexpr float minScale = 0.6f;
    setResizeLimits(juce::roundToInt(designWidth * minScale), juce::roundToInt(designHeight * minScale), designWidth * 2, designHeight * 2);
    if (auto* sizeLimits = getConstrainer())
        sizeLimits->setFixedAspectRatio((double) designWidth / (double) designHeight);
    float startScale = 0.8f;
    if (auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
    {
       #if JUCE_MAJOR_VERSION >= 9
        const auto area = display->userBounds;
       #else
        const auto area = display->userArea;
       #endif
        startScale = juce::jlimit(minScale, 1.0f, juce::jmin(
            area.getWidth() * 0.75f / (float) designWidth,
            area.getHeight() * 0.80f / (float) designHeight));
    }
    setSize(juce::roundToInt(designWidth * startScale), juce::roundToInt(designHeight * startScale));
    startTimerHz(60);
}

M4NUVOK4LZAudioProcessorEditor::~M4NUVOK4LZAudioProcessorEditor()
{
    stopTimer();
    openGLContext.detach();
    tooltips->setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
    processor.editorOpen.store(false, std::memory_order_relaxed);
}

void M4NUVOK4LZAudioProcessorEditor::addToPage(Page target, juce::Component& component)
{
    plate->addChildComponent(component);
    (target == Page::front ? frontItems : detailItems).push_back(&component);
}

M4NUVOK4LZAudioProcessorEditor::Section& M4NUVOK4LZAudioProcessorEditor::addSection(Page target, int x, int y, int width,
    const juce::String& name, const juce::String& onId, const juce::String& tip)
{
    auto section = std::make_unique<Section>();
    section->onId = onId;
    section->title = std::make_unique<Steel::SectionTitle>();
    auto& title = *section->title;
    title.setButtonText(name);
    if (onId.isNotEmpty())
    {
        title.setClickingTogglesState(true);
        title.setTooltip(tip);
        title.setBounds(x - 9, y - 2, juce::jmin(width, 38 + juce::roundToInt(juce::GlyphArrangement::getStringWidth(Steel::font(18.0f, 700), name))), 30);
        buttonAttachments.push_back(std::make_unique<ButtonAttachment>(processor.parameters, onId, title));
    }
    else
    {
        title.setInterceptsMouseClicks(false, false);
        title.setBounds(x, y - 2, width, 30);
    }
    addToPage(target, title);
    sections.push_back(std::move(section));
    return *sections.back();
}

Steel::Knob& M4NUVOK4LZAudioProcessorEditor::addKnob(Section& section, int x, int bottom, int size, const juce::String& id,
    const juce::String& name, std::function<juce::String(double)> format, const juce::String& tip)
{
    knobs.push_back(std::make_unique<Steel::Knob>(processor, id, name, size, std::move(format), tip));
    auto& knob = *knobs.back();
    knob.place(x, bottom);
    section.knobs.push_back(&knob);
    return knob;
}

juce::TextButton& M4NUVOK4LZAudioProcessorEditor::addToggle(Page target, juce::Rectangle<int> face, const juce::String& text,
    const juce::String& id, const juce::String& tip)
{
    toggles.push_back(std::make_unique<juce::TextButton>(text));
    auto& button = *toggles.back();
    button.setClickingTogglesState(true);
    button.setTooltip(tip);
    button.getProperties().set("size", 13.0f);
    button.setBounds(face.expanded(3));
    if (id.isNotEmpty())
        buttonAttachments.push_back(std::make_unique<ButtonAttachment>(processor.parameters, id, button));
    addToPage(target, button);
    return button;
}

juce::ComboBox& M4NUVOK4LZAudioProcessorEditor::addChoice(Page target, juce::Rectangle<int> face, const juce::String& id, const juce::String& tip)
{
    choices.push_back(std::make_unique<juce::ComboBox>());
    auto& box = *choices.back();
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(processor.parameters.getParameter(id)))
        box.addItemList(choice->choices, 1);
    box.setTooltip(tip);
    box.setBounds(face.expanded(3));
    comboAttachments.push_back(std::make_unique<ComboAttachment>(processor.parameters, id, box));
    addToPage(target, box);
    return box;
}

juce::String M4NUVOK4LZAudioProcessorEditor::choiceText(const juce::String& id, double value) const
{
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(processor.parameters.getParameter(id)))
        return choice->choices[juce::jlimit(0, choice->choices.size() - 1, (int) std::lround(value))];
    return {};
}

void M4NUVOK4LZAudioProcessorEditor::buildHeader()
{
    auto add = [this](juce::TextButton& button, int x, int width, const juce::String& tip, bool toggle = false)
    {
        button.setTooltip(tip);
        button.setClickingTogglesState(toggle);
        button.setBounds(juce::Rectangle<int>(x, 29, width, 34).expanded(3));
        plate->addAndMakeVisible(button);
    };

    presetBox.getProperties().set("slot", true);
    presetBox.setTextWhenNothingSelected("No preset");
    presetBox.setTooltip("Choose a factory or user preset.");
    presetBox.setComponentID("presetBox");
    presetBox.setBounds(juce::Rectangle<int>(500, 25, 430, 42).expanded(3));
    plate->addAndMakeVisible(presetBox);
    refreshPresetBox(presetIdForKey(processor.getCurrentPresetKey()));
    presetBox.onChange = [this]
    {
        const int selected = presetBox.getSelectedId();
        if (selected >= 1 && selected <= 10)
            applyPreset(selected);
        else if (selected >= 100)
            processor.loadUserPreset(currentPresetName());
        processor.setCurrentPresetKey(currentPresetKey());
        presetDirty = false;
    };
    for (auto* arrow : { &presetPrev, &presetNext })
    {
        arrow->getProperties().set("plain", true);
        arrow->getProperties().set("size", 24.0f);
    }
    presetPrev.setButtonText(juce::String::charToString(0x2039));
    presetNext.setButtonText(juce::String::charToString(0x203a));
    add(presetPrev, 500, 42, "Previous preset.");
    add(presetNext, 888, 42, "Next preset.");
    presetPrev.onClick = [this] { stepPreset(-1); };
    presetNext.onClick = [this] { stepPreset(1); };

    add(savePresetButton, 944, 58, "Save the current user preset. Factory presets open Save As.");
    add(presetMenuButton, 1010, 40, "Save under a new name, mark as favorite, delete.");
    savePresetButton.onClick = [this] { saveCurrentPreset(); };
    presetMenuButton.onClick = [this] { showPresetMenu(); };

    add(undoButton, 1098, 60, "Undo the last parameter change.");
    add(redoButton, 1166, 60, "Redo the last undone parameter change.");
    add(slotA, 1242, 34, "Compare slot A.", true);
    add(slotB, 1284, 34, "Compare slot B.", true);
    add(bypassButton, 1334, 76, "Latency-aligned bypass.", true);
    add(detailsButton, 1418, 82, "Turn the lower half over to the fine controls, dither, monitoring and loudness.", true);

    undoButton.onClick = [this] { processor.undoManager.undo(); };
    redoButton.onClick = [this] { processor.undoManager.redo(); };
    slotA.onClick = [this] { processor.switchCompareSlot(0); };
    slotB.onClick = [this] { processor.switchCompareSlot(1); };
    bypassButton.onClick = [this]
    {
        setParameter("compareDelta", 0.0f);
        setParameter("compareMatch", 0.0f);
        setParameter("globalBypass", bypassButton.getToggleState() ? 1.0f : 0.0f);
    };
    detailsButton.onClick = [this] { showPage(detailsButton.getToggleState() ? Page::details : Page::front); };
}

void M4NUVOK4LZAudioProcessorEditor::buildFront()
{
    const auto place = [this](Section& section)
    {
        for (auto* knob : section.knobs)
            addToPage(Page::front, *knob);
    };
    const int one = rowOne + frontBottom, two = rowTwo + frontBottom;

    auto& gate = addSection(Page::front, 40, rowOne, 440, "Gate", "gateOn", "Gate on or bypassed.");
    addKnob(gate, 40, one, largeKnob, "gateThreshold", "Threshold", wholeDb, "Signal below this level is turned down.");
    addKnob(gate, 142, one, smallKnob, "gateAttack", "Attack", milliseconds, "How quickly the gate opens.").centreOn(10.0);
    addKnob(gate, 212, one, smallKnob, "gateHold", "Hold", milliseconds, "Keeps the gate open after the voice falls.").centreOn(80.0);
    addKnob(gate, 282, one, smallKnob, "gateRelease", "Release", milliseconds, "How quickly the gate closes.").centreOn(150.0);
    addKnob(gate, 352, one, smallKnob, "gateRange", "Range", wholeDb, "How far the gate turns down. 0 dB leaves the signal unchanged.");
    addToggle(Page::front, { 420, rowOne + 1, 60, 24 }, "Link", "gateLink", "Gate stereo link. On uses one detector for both channels.");
    place(gate);

    auto& comp = addSection(Page::front, 516, rowOne, 560, "Comp", "compOn", "Compressor on or bypassed.");
    addKnob(comp, 516, one, largeKnob, "compThreshold", "Threshold", wholeDb, "The compressor works above this level.");
    addKnob(comp, 618, one, largeKnob, "compRatio", "Ratio", ratioText, "1:1 leaves the signal unchanged.").centreOn(4.0);
    addKnob(comp, 720, one, smallKnob, "compAttack", "Attack", milliseconds, "How quickly it turns down. A 1.5 ms lookahead lets it start before the peak.").centreOn(15.0);
    addKnob(comp, 790, one, smallKnob, "compRelease", "Release", timeText, "Short peaks recover faster, sustained compression follows this time.").centreOn(200.0);
    addKnob(comp, 860, one, smallKnob, "compKnee", "Knee", wholeDb, "0 dB is a hard knee.");
    addKnob(comp, 930, one, smallKnob, "compMakeup", "Makeup", dbText, "Gain after the compressor.");
    addChoice(Page::front, { 996, rowOne + 1, 80, 24 }, "compDetect", "What the compressor listens to: peaks, average level or both.");
    place(comp);

    auto& deEss = addSection(Page::front, 1112, rowOne, 392, "De-ess", "deEssOn", "De-esser on or bypassed.");
    addKnob(deEss, 1112, one, largeKnob, "deEssFreq", "Frequency", hertz, "Sibilance above this point is caught.");
    addKnob(deEss, 1214, one, smallKnob, "deEssThreshold", "Threshold", wholeDb, "The de-esser works above this level.");
    addKnob(deEss, 1284, one, smallKnob, "deEssRange", "Range", wholeDb, "The most it takes away.");
    addKnob(deEss, 1354, one, smallKnob, "deEssRelease", "Release", milliseconds, "How quickly the highs return.").centreOn(70.0);
    addToggle(Page::front, { 1436, rowOne + 1, 64, 24 }, "Listen", "deEssListen", "Listen to the de-esser detection band.");
    place(deEss);

    auto& drive = addSection(Page::front, 40, rowTwo, 280, "Drive", "satOn", "Saturation on or bypassed.");
    addKnob(drive, 40, two, largeKnob, "satDrive", "Drive", dbText, "More drive adds harmonics, the level stays matched.");
    addKnob(drive, 142, two, smallKnob, "satTone", "Tone", hertz, "Above this frequency the air is saturated separately.");
    addKnob(drive, 212, two, smallKnob, "satMix", "Mix", percentText, "0 % is clean, 100 % fully saturated.");
    addChoice(Page::front, { 196, rowTwo + 1, 108, 24 }, "satType", "The kind of dirt.");
    place(drive);

    auto& delay = addSection(Page::front, 336, rowTwo, 276, "Delay", "delayOn", "Delay on or off. Mix 0 leaves the dry vocal unchanged.");
    addKnob(delay, 336, two, largeKnob, "delayMix", "Mix", percentText, "Delay level.").centreOn(25.0);
    delayTime = &addKnob(delay, 438, two, smallKnob, "delayTime", "Time", timeText, "Delay time.").centreOn(300.0);
    delayNote = &addKnob(delay, 438, two, smallKnob, "delayNote", "Time",
        [this](double value) { return choiceText("delayNote", value); }, "Delay time in notes of the host tempo.");
    addKnob(delay, 508, two, smallKnob, "delayFeedback", "Feedback", percentText, "How long the repeats go on.");
    addToggle(Page::front, { 540, rowTwo + 1, 60, 24 }, "Sync", "delaySync", "Follow the host tempo.");
    place(delay);

    auto& reverb = addSection(Page::front, 628, rowTwo, 280, "Reverb", "reverbOn", "Reverb on or off. Mix 0 leaves the dry vocal unchanged.");
    addKnob(reverb, 628, two, largeKnob, "reverbMix", "Mix", percentText, "Reverb level.").centreOn(25.0);
    addKnob(reverb, 730, two, smallKnob, "reverbDecay", "Decay", secondsText, "How long the room rings.").centreOn(1.6);
    addKnob(reverb, 800, two, smallKnob, "reverbPredelay", "Predelay", milliseconds, "Gap before the room answers. Keeps words clear.").centreOn(30.0);
    place(reverb);

    auto& width = addSection(Page::front, 926, rowTwo, 186, "Width", "imageOn", "Stereo width on or bypassed.");
    addKnob(width, 926, two, largeKnob, "imageWidth", "Width", percentText, "100 % leaves the image unchanged.");
    addKnob(width, 1030, two, smallKnob, "imageBass", "Bass mono", percentText, "Pulls the low sides to the centre.");
    place(width);

    auto& limit = addSection(Page::front, 1140, rowTwo, 110, "Limit", "limiterOn", "Limiter on or bypassed.");
    addKnob(limit, 1140, two, largeKnob, "limiterCeiling", "Ceiling", wholeDb, "The loudest the limiter lets through.").centreOn(-3.0);
    place(limit);

    auto& levels = addSection(Page::front, 1262, rowTwo, 0, {}, {}, {});
    const int x = outputArea.getX(), bottom = outputArea.getY() + 186;
    addKnob(levels, x + 4, bottom, smallKnob, "inputGain", "Input", dbText, "Level into the chain. Gate, compressor and drive react to it.");
    addKnob(levels, x + 72, bottom, smallKnob, "chainMix", "Mix", percentText, "100 % is the processed voice, less blends in the dry one.");
    addKnob(levels, x + 138, bottom, 94, "outputLevel", "Output", dbText, "Level out of the plugin. Above 0 dB it can pass the limiter's ceiling.");
    for (auto* knob : levels.knobs)
        knob->setOnDark(true);
    place(levels);
}

void M4NUVOK4LZAudioProcessorEditor::buildDetails()
{
    const auto place = [this](Section& section)
    {
        for (auto* knob : section.knobs)
            addToPage(Page::details, *knob);
    };
    constexpr int detailBottom = 34 + smallKnob + 42;
    const int one = rowOne + detailBottom + 22, two = rowTwo + detailBottom + 22;

    auto& gate = addSection(Page::details, 40, rowOne, 290, "Gate", "gateOn", "Gate on or bypassed.");
    addKnob(gate, 40, one, smallKnob, "gateScFreq", "Ignore below", hertz, "The gate does not hear anything below this frequency. Keeps rumble from opening it.");
    addKnob(gate, 114, one, smallKnob, "gateLookahead", "Lookahead", milliseconds, "Opens the gate ahead of the word. Higher values keep first letters whole.");
    addKnob(gate, 188, one, smallKnob, "gateHysteresis", "Hysteresis", wholeDb, "The gate closes this far below the point where it opens.");
    addKnob(gate, 262, one, smallKnob, "gateKnee", "Knee", wholeDb, "Softens the edge of the gate.");
    addToggle(Page::details, { 248, rowOne + 1, 80, 24 }, "Adaptive", "gateAdaptive", "The open point follows the measured noise floor, never above the set threshold.");
    place(gate);

    auto& comp = addSection(Page::details, 384, rowOne, 150, "Comp", "compOn", "Compressor on or bypassed.");
    addKnob(comp, 384, one, smallKnob, "compScFreq", "Ignore below", hertz, "Compressor sidechain high-pass. 20 Hz leaves the detector full-band.");
    addKnob(comp, 458, one, smallKnob, "compTransient", "Transient", percentText, "Lets the start of each word through.");
    place(comp);

    auto& deEss = addSection(Page::details, 580, rowOne, 220, "De-ess", "deEssOn", "De-esser on or bypassed.");
    addKnob(deEss, 580, one, smallKnob, "deEssAmount", "Amount", percentText, "Scales how strongly the band is reduced.");
    addKnob(deEss, 654, one, smallKnob, "deEssAttack", "Attack", milliseconds, "How quickly sibilance is caught.").centreOn(4.0);
    addKnob(deEss, 728, one, smallKnob, "deEssHigh", "Listen up to", hertz, "Upper edge of the detection band.");
    addToggle(Page::details, { 672, rowOne + 1, 54, 24 }, "Wide", "deEssWide", "Turns the whole voice down instead of only the highs.");
    addToggle(Page::details, { 732, rowOne + 1, 72, 24 }, "Relative", "deEssAdaptive", "Compares the highs with the rest of the voice, so loud vowels stay untouched.");
    place(deEss);

    auto& limit = addSection(Page::details, 850, rowOne, 220, "Limit", "limiterOn", "Limiter on or bypassed.");
    addKnob(limit, 850, one, smallKnob, "limiterAttack", "Lookahead", milliseconds, "Longer starts earlier and keeps the low end rounder.").centreOn(3.0);
    limiterRelease = &addKnob(limit, 924, one, smallKnob, "limiterRelease", "Release", milliseconds, "Turning this knob switches Auto off.").centreOn(90.0);
    addKnob(limit, 998, one, smallKnob, "limiterLink", "Stereo link", percentText, "100 % drives both channels from the louder peak.");
    limiterRelease->onDragStart = [this] { setParameter("limiterAutoRelease", 0.0f); };
    limiterRelease->onReset = [this] { processor.restorePresetOrigin("limiterAutoRelease"); };
    addToggle(Page::details, { 1000, rowOne + 1, 64, 24 }, "Auto", "limiterAutoRelease", "The release follows the programme.");
    place(limit);

    auto& clip = addSection(Page::details, 1120, rowOne, 110, "Clipper", "clipOn", "Clipper on or bypassed.");
    addKnob(clip, 1126, one, smallKnob, "clipMaxReduction", "Maximum", [](double value) { return juce::String(value, 2) + " dB"; }, "The most the clipper shaves off a peak before the limiter.");
    place(clip);

    auto& right = addSection(Page::details, 1280, rowOne, 220, "Right channel", {}, {});
    inputRight = &addKnob(right, 1280, one, smallKnob, "inputGainRight", "Input", dbText, "Input gain of the right channel. Needs Input link off.");
    outputRight = &addKnob(right, 1354, one, smallKnob, "outputGainRight", "Output", dbText, "Output gain of the right channel. Needs Output link off.");
    auto& inputLink = addToggle(Page::details, { 1432, one - 98, 68, 26 }, "In link", "inputLink", "On: one input gain for both channels.");
    auto& outputLink = addToggle(Page::details, { 1432, one - 62, 68, 26 }, "Out link", "outputLink", "On: one output gain for both channels.");
    inputLink.onClick = [this] { setParameter("inputGainRight", readValue(processor.parameters, "inputGain")); };
    outputLink.onClick = [this] { setParameter("outputGainRight", readValue(processor.parameters, "outputLevel")); };
    place(right);

    auto& delay = addSection(Page::details, 40, rowTwo, 150, "Delay", "delayOn", "Delay on or off. Mix 0 leaves the dry vocal unchanged.");
    addKnob(delay, 40, two, smallKnob, "delayTone", "Tone", hertz, "Rounds the repeats off above this frequency.").centreOn(3000.0);
    addKnob(delay, 114, two, smallKnob, "delayDuck", "Duck", percentText, "Holds the repeats back while the voice is on.");
    place(delay);

    auto& reverb = addSection(Page::details, 236, rowTwo, 220, "Reverb", "reverbOn", "Reverb on or off. Mix 0 leaves the dry vocal unchanged.");
    addKnob(reverb, 236, two, smallKnob, "reverbDamp", "Damping", percentText, "Darkens the tail.");
    addKnob(reverb, 310, two, smallKnob, "reverbWidth", "Width", percentText, "Stereo width of the room.");
    addKnob(reverb, 384, two, smallKnob, "reverbDiff", "Density", percentText, "Low values leave single echoes, high values smear them.");
    place(reverb);

    auto& width = addSection(Page::details, 506, rowTwo, 150, "Width", "imageOn", "Stereo width on or bypassed.");
    addKnob(width, 506, two, smallKnob, "imageFreq", "Bass up to", hertz, "Bass mono works below this frequency.");
    addKnob(width, 580, two, smallKnob, "imageBalance", "Balance", dbText, "Left and right balance.");
    place(width);

    addSection(Page::details, 704, rowTwo, 200, "Listen and deliver", {}, {});
    addChoice(Page::details, { 796, rowTwo + 38, 132, 28 }, "monitorMode", "Stereo is the master output. Mono, Side, Left and Right change what leaves the plugin.");
    addChoice(Page::details, { 796, rowTwo + 76, 132, 28 }, "ditherMode", "Dither for 16-bit or 24-bit delivery. Off leaves 32-bit float.");
    addChoice(Page::details, { 796, rowTwo + 114, 132, 28 }, "loudnessTarget", "Shows the distance to this loudness. It does not change the sound.");
    choices.push_back(std::make_unique<juce::ComboBox>());
    auto& fft = *choices.back();
    fft.addItem("Fast", 1);
    fft.addItem("Normal", 2);
    fft.addItem("Fine", 3);
    fft.setSelectedId(processor.analyzerWindow.load() >= 8192 ? 3 : processor.analyzerWindow.load() >= 4096 ? 2 : 1, juce::dontSendNotification);
    fft.setTooltip("Fast follows transients, Fine separates neighbouring frequencies.");
    fft.setBounds(juce::Rectangle<int>(796, rowTwo + 152, 132, 28).expanded(3));
    fft.onChange = [this, &fft] { processor.setAnalyzerWindow(2048 << (fft.getSelectedId() - 1)); };
    addToPage(Page::details, fft);
    matchButton = &addToggle(Page::details, { 944, rowTwo + 38, 118, 28 }, "Fair bypass", {}, "Bypass matched to the processed loudness, so louder does not win by itself.");
    deltaButton = &addToggle(Page::details, { 944, rowTwo + 76, 118, 28 }, "Hear difference", {}, "Listen only to what the plugin changes.");
    matchButton->onClick = [this]
    {
        const float on = matchButton->getToggleState() ? 1.0f : 0.0f;
        setParameter("compareDelta", 0.0f);
        setParameter("compareMatch", on);
        setParameter("globalBypass", on);
    };
    deltaButton->onClick = [this]
    {
        const float on = deltaButton->getToggleState() ? 1.0f : 0.0f;
        setParameter("globalBypass", 0.0f);
        setParameter("compareMatch", 0.0f);
        setParameter("compareDelta", on);
    };

    readings.setBounds(1100, rowTwo, 400, 206);
    readings.setInterceptsMouseClicks(false, false);
    readings.painter = [this](juce::Graphics& g) { paintReadings(g); };
    addToPage(Page::details, readings);
}

void M4NUVOK4LZAudioProcessorEditor::showPage(Page next)
{
    page = next;
    for (auto* item : frontItems)
        item->setVisible(page == Page::front);
    for (auto* item : detailItems)
        item->setVisible(page == Page::details);
    plate->face.repaint();
    updateLights();
}

void M4NUVOK4LZAudioProcessorEditor::updateLights()
{
    for (auto& section : sections)
    {
        const bool on = section->onId.isEmpty() || readValue(processor.parameters, section->onId) > 0.5f;
        for (auto* knob : section->knobs)
            knob->setLit(on);
    }
    inputRight->setLit(readValue(processor.parameters, "inputLink") <= 0.5f);
    outputRight->setLit(readValue(processor.parameters, "outputLink") <= 0.5f);
    limiterRelease->setLit(readValue(processor.parameters, "limiterOn") > 0.5f && readValue(processor.parameters, "limiterAutoRelease") <= 0.5f);
    const bool sync = readValue(processor.parameters, "delaySync") > 0.5f;
    delayTime->setVisible(page == Page::front && ! sync);
    delayNote->setVisible(page == Page::front && sync);
}

void M4NUVOK4LZAudioProcessorEditor::timerCallback()
{
    processor.updateSpectrum();
    voiceScreen.tick();
    outputMeter.tick();
    eqGraph->tick();
    updateLights();

    slotA.setToggleState(processor.getCompareSlot() == 0, juce::dontSendNotification);
    slotB.setToggleState(processor.getCompareSlot() == 1, juce::dontSendNotification);
    const bool matchOn = readValue(processor.parameters, "compareMatch") > 0.5f;
    bypassButton.setToggleState(readValue(processor.parameters, "globalBypass") > 0.5f && ! matchOn, juce::dontSendNotification);
    matchButton->setToggleState(matchOn, juce::dontSendNotification);
    deltaButton->setToggleState(readValue(processor.parameters, "compareDelta") > 0.5f, juce::dontSendNotification);
    undoButton.setEnabled(processor.undoManager.canUndo());
    redoButton.setEnabled(processor.undoManager.canRedo());

    if (++frame % 10 == 0)
    {
        if (std::exchange(presetDirty, presetIsDirty()) != presetDirty)
        {
            presetBox.getProperties().set("edited", presetDirty && presetBox.getSelectedId() > 0);
            presetBox.repaint();
        }
        if (page == Page::details)
            readings.repaint();
    }
}

void M4NUVOK4LZAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff171c1f));
}

void M4NUVOK4LZAudioProcessorEditor::paintPlate(juce::Graphics& g) const
{
    Steel::drawPlate(g, { 0.0f, 0.0f, (float) designWidth, (float) designHeight });
    if (logo.isValid())
    {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.setOpacity(1.0f);
        const float height = 42.0f, width = height * (float) logo.getWidth() / (float) logo.getHeight();
        g.drawImage(logo, { 36.0f, 25.0f, width, height });
        g.setFont(Steel::font(24.0f, 700));
        Steel::drawEngraved(g, "V0K4LZ", { 36.0f + width + 14.0f, 25.0f, 120.0f, 42.0f }, juce::Justification::centredLeft);
    }
    for (const auto& screen : { voiceArea, eqArea, meterArea })
        Steel::drawScreenBase(g, screen.toFloat());

    auto vertical = [&](int x, int y, int height)
    {
        g.setColour(juce::Colour(0xff0e1012).withAlpha(0.7f));
        g.fillRect(x, y, 1, height);
        g.setColour(juce::Colour(0xff6b7278).withAlpha(0.6f));
        g.fillRect(x + 1, y, 1, height);
    };
    g.setColour(juce::Colour(0xff0e1012).withAlpha(0.7f));
    g.fillRect(40, 700, 1460, 1);
    g.setColour(juce::Colour(0xff6b7278).withAlpha(0.6f));
    g.fillRect(40, 701, 1460, 1);

    if (page == Page::front)
    {
        for (int x : { 498, 1094 })
            vertical(x, 486, 196);
        for (int x : { 320, 614, 912, 1126 })
            vertical(x, 718, 204);
        vertical(outputArea.getX() - 8, 718, 204);
        return;
    }
    for (int x : { 354, 550, 826, 1096, 1254 })
        vertical(x, 486, 196);
    for (int x : { 208, 478, 678, 1080 })
        vertical(x, 718, 204);
    g.setFont(Steel::font(14.0f, 600));
    int y = rowTwo + 38;
    for (const auto* label : { "Monitor", "Dither", "Loudness", "Analyzer" })
    {
        Steel::drawEngraved(g, label, { 704.0f, (float) y, 90.0f, 28.0f }, juce::Justification::centredLeft);
        y += 38;
    }
    Steel::drawSlot(g, { 1100.0f, (float) rowTwo, 400.0f, 206.0f }, 8.0f);
}

void M4NUVOK4LZAudioProcessorEditor::paintReadings(juce::Graphics& g) const
{
    float y = 18.0f;
    auto row = [&](const juce::String& label, const juce::String& value, juce::Colour colour)
    {
        g.setFont(Steel::font(14.0f));
        g.setColour(Steel::glassText);
        g.drawText(label, juce::Rectangle<float>(18.0f, y, 170.0f, 22.0f), juce::Justification::centredLeft, false);
        g.setFont(Steel::font(14.5f, 600));
        g.setColour(colour);
        g.drawText(value, juce::Rectangle<float>(190.0f, y, 194.0f, 22.0f), juce::Justification::centredRight, false);
        y += 29.0f;
    };
    const float targets[] { 0.0f, -14.0f, -16.0f, -9.0f };
    const int target = juce::jlimit(0, 3, juce::roundToInt(readValue(processor.parameters, "loudnessTarget")));
    auto loudness = [&](float value)
    {
        if (value <= -69.0f)
            return juce::String("no signal yet");
        auto line = juce::String(value, 1) + " LUFS";
        if (target > 0)
            line = signedDb(value - targets[target]) + " to target   " + line;
        return line;
    };
    row("Loudness, last 3 s", loudness(processor.outputLufsS.load(std::memory_order_relaxed)), Steel::white);
    row("Loudness, whole take", loudness(processor.outputLufsI.load(std::memory_order_relaxed)), Steel::white);
    const float peak = processor.outputTruePeakDb.load(std::memory_order_relaxed);
    row("True peak", peak <= -59.0f ? juce::String("no signal yet") : juce::String(peak, 1) + " dBTP", peak > 0.0f ? Steel::ember : Steel::white);
    row("Mono compatibility", juce::String(processor.outputCorrelation.load(std::memory_order_relaxed), 2), Steel::white);
    const double rate = processor.getSampleRate();
    row("Sample rate", rate > 0.0 ? juce::String(rate / 1000.0, 1) + " kHz" : juce::String("not running"), Steel::bone);
    const int latency = processor.getLatencySamples();
    row("Latency", juce::String(latency) + " samples" + (rate > 0.0 ? "   " + juce::String(1000.0 * latency / rate, 1) + " ms" : juce::String()), Steel::bone);
}

void M4NUVOK4LZAudioProcessorEditor::resized()
{
    if (plate == nullptr)
        return;
    const float scale = juce::jmin((float) getWidth() / (float) designWidth, (float) getHeight() / (float) designHeight);
    plate->setTransform(juce::AffineTransform::scale(scale).translated(
        ((float) getWidth() - scale * (float) designWidth) * 0.5f, ((float) getHeight() - scale * (float) designHeight) * 0.5f));
}

void M4NUVOK4LZAudioProcessorEditor::setParameter(const juce::String& id, float value)
{
    if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(processor.parameters.getParameter(id)))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

void M4NUVOK4LZAudioProcessorEditor::applyPreset(int presetId)
{
    const auto& presets = FactoryPresets::all();
    const auto& preset = presets[(size_t) juce::jlimit(1, (int) presets.size(), presetId) - 1];

    // Parameters a preset does not name return to their defaults, so nothing from the previous sound stays on.
    for (auto* parameter : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
            if (ranged->getParameterID() != "loudnessTarget")
                ranged->setValueNotifyingHost(ranged->getDefaultValue());

    for (const auto* values : { &FactoryPresets::common(), &preset.values })
        for (const auto& entry : *values)
            setParameter(entry.id, entry.value);

    processor.capturePresetOrigin();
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
    const auto& factory = FactoryPresets::all();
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
        for (int id = 1; id <= (int) factory.size(); ++id)
            if (favorites.contains("F" + juce::String(id)))
                addPresetItem("F" + juce::String(id), factory[(size_t) id - 1].name, id);
        for (int index = 0; index < userPresets.size(); ++index)
            if (favorites.contains("U:" + userPresets[index]))
                addPresetItem("U:" + userPresets[index], userPresets[index], 100 + index);
        presetBox.addSeparator();
    }

    juce::String category;
    for (int id = 1; id <= (int) factory.size(); ++id)
    {
        if (listed.contains(id))
            continue;
        const auto& preset = factory[(size_t) id - 1];
        if (category != preset.category)
            presetBox.addSectionHeading(category = preset.category);
        addPresetItem("F" + juce::String(id), preset.name, id);
    }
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
    }
}

void M4NUVOK4LZAudioProcessorEditor::showPresetMenu()
{
    const bool user = presetBox.getSelectedId() >= 100;
    const bool favorite = loadFavorites().contains(currentPresetKey());
    juce::PopupMenu menu;
    menu.setLookAndFeel(&look);
    menu.addItem("Save as...", [this] { saveUserPreset(); });
    menu.addItem(favorite ? "Remove from favorites" : "Add to favorites", currentPresetKey().isNotEmpty(), false, [this] { toggleFavorite(); });
    menu.addSeparator();
    menu.addItem("Delete preset", user, false, [this] { deleteUserPreset(); });
    menu.addItem("Open preset folder", [this] { processor.userPresetDirectory().revealToUser(); });
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(presetMenuButton).withDeletionCheck(*this));
}
