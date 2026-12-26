#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M VOK4LZ"
#endif
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <chrono>
#include <cmath>
#include <iostream>

static void setParam(M4NUVOK4LZAudioProcessor& processor, const juce::String& id, float value)
{
    if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(processor.parameters.getParameter(id)))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

static void fill(juce::AudioBuffer<float>& buffer, int block, int mode)
{
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const float t = (float) (block * buffer.getNumSamples() + i) / 48000.0f;
        const float tone = 0.28f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * t);
        const float high = 0.16f * std::sin(2.0f * juce::MathConstants<float>::pi * 1800.0f * t);
        if (mode == 0)
        {
            buffer.setSample(0, i, tone);
            buffer.setSample(1, i, tone);
        }
        else if (mode == 1)
        {
            buffer.setSample(0, i, tone + high);
            buffer.setSample(1, i, 0.22f * std::sin(2.0f * juce::MathConstants<float>::pi * 330.0f * t) - high);
        }
        else
        {
            buffer.setSample(0, i, tone + high);
            buffer.setSample(1, i, -(tone + high));
        }
    }
}

static void runBlocks(M4NUVOK4LZAudioProcessor& processor, juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi,
    int blocks, int mode, int startBlock = 0)
{
    for (int block = 0; block < blocks; ++block)
    {
        fill(buffer, startBlock + block, mode);
        processor.processBlock(buffer, midi);
    }
}

static void saveSnapshot(juce::AudioProcessorEditor& editor, const juce::String& path)
{
    const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
    juce::File file(path);
    file.deleteFile();
    juce::FileOutputStream stream(file);
    juce::PNGImageFormat png;
    png.writeImageToStream(image, stream);
    std::cout << "snapshot " << path << " " << image.getWidth() << "x" << image.getHeight() << "\n";
}

static juce::Component* findByTooltip(juce::Component& root, const juce::String& tip)
{
    if (auto* tipClient = dynamic_cast<juce::SettableTooltipClient*>(&root))
        if (tipClient->getTooltip() == tip)
            return &root;
    for (auto* child : root.getChildren())
        if (auto* found = findByTooltip(*child, tip))
            return found;
    return nullptr;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto processor = std::make_unique<M4NUVOK4LZAudioProcessor>();
    processor->prepareToPlay(48000.0, 512);
    processor->editorOpen.store(true);
    juce::AudioBuffer<float> buffer(2, 512);
    juce::MidiBuffer midi;

    setParam(*processor, "gateOn", 0.0f);
    setParam(*processor, "compOn", 0.0f);
    setParam(*processor, "deEssOn", 0.0f);
    setParam(*processor, "satOn", 0.0f);
    setParam(*processor, "delayOn", 0.0f);
    setParam(*processor, "reverbOn", 0.0f);
    setParam(*processor, "clipOn", 0.0f);
    setParam(*processor, "limiterOn", 0.0f);
    setParam(*processor, "imageOn", 1.0f);
    setParam(*processor, "imageWidth", 100.0f);
    setParam(*processor, "imageBass", 0.0f);
    setParam(*processor, "eqModuleOn", 0.0f);

    runBlocks(*processor, buffer, midi, 48, 0);
    std::cout << "mono corr " << processor->outputCorrelation.load()
              << " mid " << processor->outputMidLevel.load()
              << " side " << processor->outputSideLevel.load()
              << " filled " << processor->stereoScopeFilled.load() << "\n";

    runBlocks(*processor, buffer, midi, 48, 1, 48);
    const float wideCorr = processor->outputCorrelation.load();
    const float wideMid = processor->outputMidLevel.load();
    const float wideSide = processor->outputSideLevel.load();
    std::cout << "wide corr " << wideCorr << " mid " << wideMid << " side " << wideSide << "\n";

    setParam(*processor, "imageWidth", 180.0f);
    runBlocks(*processor, buffer, midi, 48, 1, 96);
    std::cout << "width180 corr " << processor->outputCorrelation.load()
              << " mid " << processor->outputMidLevel.load()
              << " side " << processor->outputSideLevel.load() << "\n";

    setParam(*processor, "imageWidth", 100.0f);
    setParam(*processor, "imageBass", 100.0f);
    setParam(*processor, "imageFreq", 180.0f);
    runBlocks(*processor, buffer, midi, 64, 1, 144);
    std::cout << "bass100 corr " << processor->outputCorrelation.load()
              << " mid " << processor->outputMidLevel.load()
              << " side " << processor->outputSideLevel.load() << "\n";

    setParam(*processor, "imageBass", 0.0f);
    runBlocks(*processor, buffer, midi, 48, 2, 208);
    std::cout << "invert corr " << processor->outputCorrelation.load()
              << " mid " << processor->outputMidLevel.load()
              << " side " << processor->outputSideLevel.load() << "\n";

    std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditor());
    editor->setSize(1536, 983);
    editor->setVisible(true);
    auto* presets = dynamic_cast<juce::ComboBox*>(findByTooltip(*editor, "Choose a factory or user preset."));
    auto* next = dynamic_cast<juce::TextButton*>(findByTooltip(*editor, "Next preset."));
    auto* prev = dynamic_cast<juce::TextButton*>(findByTooltip(*editor, "Previous preset."));
    auto* undo = dynamic_cast<juce::TextButton*>(findByTooltip(*editor, "Undo the last parameter change."));
    auto* redo = dynamic_cast<juce::TextButton*>(findByTooltip(*editor, "Redo the last undone parameter change."));
    auto* bypass = dynamic_cast<juce::TextButton*>(findByTooltip(*editor, "Latency-aligned bypass."));
    auto* save = dynamic_cast<juce::TextButton*>(findByTooltip(*editor, "Save the current user preset. Factory presets open Save As."));
    auto* del = dynamic_cast<juce::TextButton*>(findByTooltip(*editor, "Save under a new name, mark as favorite, delete."));
    std::cout << "controls preset=" << (presets != nullptr)
              << " next=" << (next != nullptr)
              << " prev=" << (prev != nullptr)
              << " undo=" << (undo != nullptr)
              << " redo=" << (redo != nullptr)
              << " bypass=" << (bypass != nullptr)
              << " save=" << (save != nullptr)
              << " menu=" << (del != nullptr) << "\n";
    if (presets != nullptr)
        std::cout << "preset bounds " << presets->getBounds().toString()
                  << " name " << presets->getText() << "\n";
    if (undo != nullptr && redo != nullptr && del != nullptr && bypass != nullptr)
        std::cout << "global bounds undo " << undo->getBounds().toString()
                  << " redo " << redo->getBounds().toString()
                  << " menu " << del->getBounds().toString()
                  << " byp " << bypass->getBounds().toString() << "\n";

    auto pump = []
    {
        for (int i = 0; i < 8; ++i)
            juce::Timer::callPendingTimersSynchronously();
        juce::Thread::sleep(20);
    };

    if (presets != nullptr && next != nullptr && prev != nullptr)
    {
        presets->setSelectedId(1, juce::sendNotificationSync);
        pump();
        const auto first = presets->getText();
        if (next->onClick)
            next->onClick();
        pump();
        const auto second = presets->getText();
        if (prev->onClick)
            prev->onClick();
        pump();
        std::cout << "preset step " << first << " -> " << second << " -> " << presets->getText()
                  << " id " << presets->getSelectedId() << "\n";
    }

    juce::Slider* widthSlider = nullptr;
    {
        juce::Array<juce::Component*> stack;
        stack.add(editor.get());
        while (! stack.isEmpty())
        {
            auto* component = stack.removeAndReturn(stack.size() - 1);
            if (auto* slider = dynamic_cast<juce::Slider*>(component))
                if (slider->getProperties()["paramId"].toString() == "imageWidth")
                    widthSlider = slider;
            for (auto* child : component->getChildren())
                stack.add(child);
        }
    }
    const float widthBefore = processor->parameters.getRawParameterValue("imageWidth")->load();
    if (widthSlider != nullptr)
        widthSlider->setValue(140.0, juce::sendNotificationSync);
    pump();
    const float widthEdited = processor->parameters.getRawParameterValue("imageWidth")->load();
    if (undo != nullptr && undo->onClick)
        undo->onClick();
    pump();
    const float widthUndo = processor->parameters.getRawParameterValue("imageWidth")->load();
    if (redo != nullptr && redo->onClick)
        redo->onClick();
    pump();
    const float widthRedo = processor->parameters.getRawParameterValue("imageWidth")->load();
    std::cout << "undo redo width " << widthBefore << " " << widthEdited << " " << widthUndo << " " << widthRedo
              << " dirty " << (int) editor->getName().isNotEmpty() << "\n";

    if (bypass != nullptr)
    {
        bypass->setToggleState(true, juce::sendNotificationSync);
        std::cout << "bypass on " << processor->parameters.getRawParameterValue("globalBypass")->load() << "\n";
        bypass->setToggleState(false, juce::sendNotificationSync);
        std::cout << "bypass off " << processor->parameters.getRawParameterValue("globalBypass")->load() << "\n";
    }

    const auto presetName = "Header Stereo Probe";
    const bool saved = processor->saveUserPreset(presetName);
    const bool listed = processor->listUserPresets().contains(juce::File::createLegalFileName(presetName));
    const bool loaded = processor->loadUserPreset(juce::File::createLegalFileName(presetName));
    const bool deleted = processor->deleteUserPreset(juce::File::createLegalFileName(presetName));
    std::cout << "user preset saved " << (int) saved << " listed " << (int) listed
              << " loaded " << (int) loaded << " deleted " << (int) deleted << "\n";

    setParam(*processor, "imageWidth", 100.0f);
    setParam(*processor, "imageBass", 0.0f);
    runBlocks(*processor, buffer, midi, 96, 1, 256);
    for (int i = 0; i < 24; ++i)
    {
        juce::Timer::callPendingTimersSynchronously();
        juce::Thread::sleep(20);
    }
    float scopeSide = 0.0f;
    const int scopeWrite = processor->stereoScopeWrite.load();
    for (int i = 0; i < M4NUVOK4LZAudioProcessor::stereoScopeSize; ++i)
    {
        const int index = (scopeWrite - 1 - i + M4NUVOK4LZAudioProcessor::stereoScopeSize) % M4NUVOK4LZAudioProcessor::stereoScopeSize;
        const float left = processor->stereoScopeLeft[(size_t) index].load();
        const float right = processor->stereoScopeRight[(size_t) index].load();
        scopeSide = juce::jmax(scopeSide, std::abs(0.5f * (left - right)));
    }
    std::cout << "snapshot wide corr " << processor->outputCorrelation.load()
              << " mid " << processor->outputMidLevel.load()
              << " side " << processor->outputSideLevel.load()
              << " scopeSide " << scopeSide << "\n";
    saveSnapshot(*editor, juce::File::getSpecialLocation(juce::File::tempDirectory).getFullPathName() + "/vok4lz-ui-header-stereo.png");

    runBlocks(*processor, buffer, midi, 96, 0, 360);
    for (int i = 0; i < 24; ++i)
    {
        juce::Timer::callPendingTimersSynchronously();
        juce::Thread::sleep(20);
    }
    saveSnapshot(*editor, juce::File::getSpecialLocation(juce::File::tempDirectory).getFullPathName() + "/vok4lz-ui-stereo-mono.png");

    std::cout << "snapshot mono settled corr " << processor->outputCorrelation.load()
              << " mid " << processor->outputMidLevel.load()
              << " side " << processor->outputSideLevel.load() << "\n";
    runBlocks(*processor, buffer, midi, 96, 2, 460);
    for (int i = 0; i < 24; ++i)
    {
        juce::Timer::callPendingTimersSynchronously();
        juce::Thread::sleep(20);
    }
    std::cout << "snapshot invert corr " << processor->outputCorrelation.load()
              << " mid " << processor->outputMidLevel.load()
              << " side " << processor->outputSideLevel.load() << "\n";
    saveSnapshot(*editor, juce::File::getSpecialLocation(juce::File::tempDirectory).getFullPathName() + "/vok4lz-ui-stereo-invert.png");

    if (auto* settings = dynamic_cast<juce::TextButton*>(findByTooltip(*editor,
            "Turn the lower half over to the fine controls, dither, monitoring and loudness.")))
    {
        settings->setToggleState(true, juce::dontSendNotification);
        if (settings->onClick)
            settings->onClick();
        for (int i = 0; i < 8; ++i)
        {
            juce::Timer::callPendingTimersSynchronously();
            juce::Thread::sleep(20);
        }
        saveSnapshot(*editor, juce::File::getSpecialLocation(juce::File::tempDirectory).getFullPathName() + "/vok4lz-ui-settings-open.png");
        settings->setToggleState(false, juce::dontSendNotification);
        if (settings->onClick)
            settings->onClick();
    }

    editor->setSize(1024, 655);
    for (int i = 0; i < 8; ++i)
    {
        juce::Timer::callPendingTimersSynchronously();
        juce::Thread::sleep(20);
    }
    saveSnapshot(*editor, juce::File::getSpecialLocation(juce::File::tempDirectory).getFullPathName() + "/vok4lz-ui-header-stereo-small.png");

    editor.reset();
    processor->editorOpen.store(false);
    constexpr int blocks = 400;
    const auto startClosed = std::chrono::steady_clock::now();
    runBlocks(*processor, buffer, midi, blocks, 1, 400);
    const auto endClosed = std::chrono::steady_clock::now();
    const double closedSeconds = std::chrono::duration<double>(endClosed - startClosed).count();
    const double audioSeconds = (double) blocks * 512.0 / 48000.0;
    std::cout << "cpu closed " << (100.0 * closedSeconds / audioSeconds) << " %\n";

    processor->editorOpen.store(true);
    std::unique_ptr<juce::AudioProcessorEditor> openEditor(processor->createEditor());
    openEditor->setSize(1536, 983);
    const auto startOpen = std::chrono::steady_clock::now();
    runBlocks(*processor, buffer, midi, blocks, 1, 800);
    const auto endOpen = std::chrono::steady_clock::now();
    const double openSeconds = std::chrono::duration<double>(endOpen - startOpen).count();
    std::cout << "cpu open " << (100.0 * openSeconds / audioSeconds) << " %\n";
    return 0;
}
