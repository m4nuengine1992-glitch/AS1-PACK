#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M VOK4LZ"
#endif
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/EqGraph.h"
#include "../Source/EqResponse.h"
#include <iostream>

static void setParam(M4NUVOK4LZAudioProcessor& processor, const juce::String& id, float value)
{
    if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(processor.parameters.getParameter(id)))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

static juce::Component* findById(juce::Component& root, const juce::String& id)
{
    if (root.getComponentID() == id)
        return &root;
    for (auto* child : root.getChildren())
        if (auto* found = findById(*child, id))
            return found;
    return nullptr;
}

static juce::Point<float> nodeForBand(juce::Component& graph, M4NUVOK4LZAudioProcessor&, int band)
{
    return dynamic_cast<EqGraph&>(graph).nodePosition(band);
}

static juce::MouseEvent mouseAt(juce::Component& target, juce::Point<float> position, juce::ModifierKeys mods, int clicks, bool dragged)
{
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
        position, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        &target, &target, now, position, now, clicks, dragged);
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto processorOwner = std::make_unique<M4NUVOK4LZAudioProcessor>();
    auto& processor = *processorOwner;
    processor.prepareToPlay(48000.0, 256);
    setParam(processor, "gateOn", 0.0f);
    setParam(processor, "deEssOn", 0.0f);
    setParam(processor, "compRatio", 1.0f);
    setParam(processor, "compThreshold", 0.0f);
    setParam(processor, "satMix", 0.0f);
    setParam(processor, "clipOn", 0.0f);
    setParam(processor, "limiterOn", 0.0f);
    setParam(processor, "delayOn", 0.0f);
    setParam(processor, "reverbOn", 0.0f);
    setParam(processor, "eq1Type", 3.0f);
    setParam(processor, "eq1Freq", 80.0f);
    setParam(processor, "eq3Freq", 1000.0f);
    setParam(processor, "eq3Gain", 6.0f);
    setParam(processor, "eq3Q", 1.0f);
    setParam(processor, "eq4Freq", 3500.0f);
    setParam(processor, "eq4Gain", 3.0f);
    setParam(processor, "eq6Type", 2.0f);
    setParam(processor, "eq6Freq", 12000.0f);
    setParam(processor, "eq6Gain", 2.5f);

    // Double-click returns to the loaded preset, so the settings above count as that preset.
    processor.capturePresetOrigin();
    auto editorOwner = std::unique_ptr<juce::AudioProcessorEditor>(processor.createEditor());
    auto* editor = dynamic_cast<M4NUVOK4LZAudioProcessorEditor*>(editorOwner.get());
    if (editor == nullptr)
    {
        std::cout << "EDITOR FAIL\n";
        return 1;
    }
    editor->setSize(M4NUVOK4LZAudioProcessorEditor::designWidth, M4NUVOK4LZAudioProcessorEditor::designHeight);
    editor->resized();

    juce::AudioBuffer<float> block(2, 256);
    juce::MidiBuffer midi;
    for (int offset = 0; offset < 48000; offset += 256)
    {
        for (int i = 0; i < 256; ++i)
        {
            const float t = (float) (offset + i) / 48000.0f;
            const float sample = 0.18f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * t)
                + 0.10f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t)
                + 0.06f * std::sin(2.0f * juce::MathConstants<float>::pi * 3500.0f * t)
                + 0.03f * std::sin(2.0f * juce::MathConstants<float>::pi * 8000.0f * t);
            block.setSample(0, i, sample);
            block.setSample(1, i, sample);
        }
        processor.processBlock(block, midi);
        processor.updateSpectrum();
    }

    auto* graph = findById(*editor, "eqGraph");
    if (graph == nullptr)
    {
        std::cout << "GRAPH FAIL\n";
        return 1;
    }

    const float beforeFreq = processor.parameters.getRawParameterValue("eq3Freq")->load();
    const float beforeGain = processor.parameters.getRawParameterValue("eq3Gain")->load();
    const auto startNode = nodeForBand(*graph, processor, 2);
    graph->mouseDown(mouseAt(*graph, startNode, juce::ModifierKeys::leftButtonModifier, 1, false));
    graph->mouseDrag(mouseAt(*graph, startNode + juce::Point<float>(40.0f, -24.0f), juce::ModifierKeys::leftButtonModifier, 1, true));
    graph->mouseUp(mouseAt(*graph, startNode + juce::Point<float>(40.0f, -24.0f), juce::ModifierKeys::leftButtonModifier, 1, true));
    const float draggedFreq = processor.parameters.getRawParameterValue("eq3Freq")->load();
    const float draggedGain = processor.parameters.getRawParameterValue("eq3Gain")->load();

    const auto draggedNode = nodeForBand(*graph, processor, 2);
    graph->mouseDoubleClick(mouseAt(*graph, draggedNode, juce::ModifierKeys::leftButtonModifier, 2, false));
    const float resetFreq = processor.parameters.getRawParameterValue("eq3Freq")->load();
    const float resetGain = processor.parameters.getRawParameterValue("eq3Gain")->load();

    const auto resetNode = nodeForBand(*graph, processor, 2);
    const float beforeQ = processor.parameters.getRawParameterValue("eq3Q")->load();
    juce::MouseWheelDetails wheel {};
    wheel.deltaY = 0.4f;
    graph->mouseWheelMove(mouseAt(*graph, resetNode, {}, 1, false), wheel);
    const float wheeledQ = processor.parameters.getRawParameterValue("eq3Q")->load();
    setParam(processor, "eq3Q", 1.0f);

    const auto toggleNode = nodeForBand(*graph, processor, 2);
    const bool onBefore = processor.parameters.getRawParameterValue("eq3On")->load() > 0.5f;
    graph->mouseDown(mouseAt(*graph, toggleNode, juce::ModifierKeys::rightButtonModifier, 1, false));
    const bool onAfter = processor.parameters.getRawParameterValue("eq3On")->load() > 0.5f;
    setParam(processor, "eq3On", 1.0f);
    setParam(processor, "eq3Q", 1.0f);
    setParam(processor, "eq3Freq", 1000.0f);
    setParam(processor, "eq3Gain", 6.0f);
    for (int offset = 0; offset < 24000; offset += 256)
    {
        for (int i = 0; i < 256; ++i)
        {
            const float t = (float) (offset + i) / 48000.0f;
            const float sample = 0.18f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * t)
                + 0.10f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t)
                + 0.06f * std::sin(2.0f * juce::MathConstants<float>::pi * 3500.0f * t)
                + 0.03f * std::sin(2.0f * juce::MathConstants<float>::pi * 8000.0f * t);
            block.setSample(0, i, sample);
            block.setSample(1, i, sample);
        }
        processor.processBlock(block, midi);
        processor.updateSpectrum();
    }

    // Every parameter needs a control in the editor: knob, switch or EQ point.
    juce::StringArray covered;
    juce::StringArray tooNarrow;
    juce::Array<juce::Component*> stack { editor };
    while (! stack.isEmpty())
    {
        auto* current = stack.removeAndReturn(stack.size() - 1);
        if (auto* slider = dynamic_cast<juce::Slider*>(current))
        {
            covered.add(slider->getProperties()["paramId"].toString());
            const auto before = processor.parameters.getRawParameterValue(covered[covered.size() - 1])->load();
            slider->setValue(slider->getMinimum() + 0.6 * (slider->getMaximum() - slider->getMinimum()), juce::sendNotificationSync);
            const auto after = processor.parameters.getRawParameterValue(covered[covered.size() - 1])->load();
            if (std::abs(after - (float) slider->getValue()) > 0.6f)
                tooNarrow.add(covered[covered.size() - 1]);
            slider->setValue(before, juce::sendNotificationSync);
        }
        for (auto* child : current->getChildren())
            stack.add(child);
    }
    int knobParameters = 0;
    juce::StringArray missing;
    for (auto* raw : processor.getParameters())
    {
        auto* parameter = dynamic_cast<juce::AudioParameterFloat*>(raw);
        if (parameter == nullptr || parameter->getParameterID().startsWith("eq"))
            continue;
        ++knobParameters;
        if (! covered.contains(parameter->getParameterID()))
            missing.add(parameter->getParameterID());
    }
    std::cout << "knob parameters " << knobParameters << " missing [" << missing.joinIntoString(" ")
              << "] not following [" << tooNarrow.joinIntoString(" ") << "]\n";
    const bool controlsComplete = missing.isEmpty() && tooNarrow.isEmpty();
    const int graphHeight = graph->getHeight();

    editor->setSize(1024, 640);
    editor->resized();
    const auto smallImage = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
    juce::PNGImageFormat png;
    juce::File smallOut(juce::File::getSpecialLocation(juce::File::tempDirectory).getFullPathName() + "/vok4lz-ui-layout-small.png");
    smallOut.deleteFile();
    juce::FileOutputStream smallStream(smallOut);
    const bool smallWrote = smallStream.openedOk() && png.writeImageToStream(smallImage, smallStream);
    const bool smallOk = smallWrote && smallImage.getWidth() == 1024 && smallImage.getHeight() == 640
        && graph->getWidth() > 120 && graph->getHeight() > 180;
    editor->setSize(M4NUVOK4LZAudioProcessorEditor::designWidth, M4NUVOK4LZAudioProcessorEditor::designHeight);
    editor->resized();

    const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
    juce::File out(juce::File::getSpecialLocation(juce::File::tempDirectory).getFullPathName() + "/vok4lz-ui-eq-curve.png");
    out.deleteFile();
    juce::FileOutputStream stream(out);
    const bool wrote = stream.openedOk() && png.writeImageToStream(image, stream);

    int peakBand = 0;
    float peakDb = -120.0f;
    for (int band = 0; band < M4NUVOK4LZAudioProcessor::spectrumBandCount; ++band)
    {
        const float db = processor.outputSpectrumDb[(size_t) band].load(std::memory_order_relaxed);
        if (db > peakDb)
        {
            peakDb = db;
            peakBand = band;
        }
    }

    const bool dragOk = draggedFreq > beforeFreq + 50.0f && draggedGain > beforeGain + 0.4f;
    const bool resetOk = std::abs(resetFreq - 1000.0f) < 1.0f && std::abs(resetGain - 6.0f) < 0.05f;
    const bool wheelOk = wheeledQ > beforeQ + 0.05f;
    const bool toggleOk = onBefore && ! onAfter;
    const bool analyzerOk = peakDb > -40.0f;
    std::cout << "drag freq " << beforeFreq << " -> " << draggedFreq << " gain " << beforeGain << " -> " << draggedGain << "\n";
    std::cout << "reset freq " << resetFreq << " gain " << resetGain << "\n";
    std::cout << "wheel q " << beforeQ << " -> " << wheeledQ << "\n";
    std::cout << "band toggle " << (int) onBefore << " -> " << (int) onAfter << "\n";
    std::cout << "analyzer peak band " << peakBand << " db " << peakDb << "\n";
    std::cout << "snapshot " << (wrote ? 1 : 0) << " " << image.getWidth() << "x" << image.getHeight() << "\n";
    std::cout << "graph height " << graphHeight << "\n";
    std::cout << "small window " << smallImage.getWidth() << "x" << smallImage.getHeight()
              << " graph " << graph->getWidth() << "x" << graph->getHeight() << "\n";
    std::cout << (dragOk ? "DRAG PASS" : "DRAG FAIL") << "\n";
    std::cout << (resetOk ? "RESET PASS" : "RESET FAIL") << "\n";
    std::cout << (wheelOk ? "WHEEL PASS" : "WHEEL FAIL") << "\n";
    std::cout << (toggleOk ? "TOGGLE PASS" : "TOGGLE FAIL") << "\n";
    std::cout << (analyzerOk ? "ANALYZER PASS" : "ANALYZER FAIL") << "\n";
    std::cout << (wrote ? "SNAPSHOT PASS" : "SNAPSHOT FAIL") << "\n";
    std::cout << (controlsComplete ? "CONTROLS PASS" : "CONTROLS FAIL") << "\n";
    std::cout << (smallOk ? "RESIZE PASS" : "RESIZE FAIL") << "\n";
    return dragOk && resetOk && wheelOk && toggleOk && analyzerOk && wrote && controlsComplete && smallOk ? 0 : 1;
}
