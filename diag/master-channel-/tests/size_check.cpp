#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <cstdio>

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    auto processor = std::make_unique<M4NUMasterChannelAudioProcessor>();
    processor->prepareToPlay(48000.0, 480);
    int failures = 0;
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditor());
        std::printf("default %d x %d\n", editor->getWidth(), editor->getHeight());
        failures += editor->getWidth() != 1080;
        auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
        juce::PNGImageFormat png;
        juce::FileOutputStream out(juce::File::getCurrentWorkingDirectory().getChildFile("ui-default-size.png"));
        out.setPosition(0); out.truncate();
        png.writeImageToStream(image, out);
        editor->setSize(990, 660);
    }
    juce::MemoryBlock state;
    processor->getStateInformation(state);
    auto restored = std::make_unique<M4NUMasterChannelAudioProcessor>();
    restored->setStateInformation(state.getData(), (int) state.getSize());
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(restored->createEditor());
        std::printf("restored %d x %d\n", editor->getWidth(), editor->getHeight());
        failures += editor->getWidth() != 990;
    }
    std::printf("failures %d\n", failures);
    return failures;
}
