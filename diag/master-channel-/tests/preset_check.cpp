#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <iostream>

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto processor = std::make_unique<M4NUMasterChannelAudioProcessor>();
    if (auto* drive = processor->parameters.getParameter("satDrive"))
        drive->setValueNotifyingHost(drive->convertTo0to1(4.0f));
    std::cout << "before save " << processor->parameters.getRawParameterValue("satDrive")->load() << "\n";
    const bool saved = processor->saveUserPreset("Probe User Preset");
    auto file = processor->userPresetDirectory().getChildFile("Probe User Preset.mnupreset");
    std::cout << "saved " << (int) saved << " exists " << (int) file.existsAsFile() << " path " << file.getFullPathName() << "\n";
    std::cout << file.loadFileAsString().substring(0, 400) << "\n";
    auto xml = juce::XmlDocument::parse(file);
    std::cout << "xml " << (int) (xml != nullptr);
    if (xml != nullptr)
        std::cout << " tag " << xml->getTagName() << " state " << processor->parameters.state.getType().toString()
                  << " children " << xml->getNumChildElements();
    std::cout << "\n";
    if (xml != nullptr)
    {
        auto state = juce::ValueTree::fromXml(*xml);
        int params = 0;
        for (const auto& child : state)
        {
            if (! child.hasType("PARAM"))
                continue;
            ++params;
            if (child.getProperty("id").toString() == "satDrive")
                std::cout << "xml drive " << child.getProperty("value").toString()
                          << " type " << child.getType().toString() << "\n";
        }
        std::cout << "param children " << params << " tree children " << state.getNumChildren() << "\n";
        auto live = processor->parameters.state.getChildWithProperty("id", "satDrive");
        std::cout << "live valid " << (int) live.isValid() << " live drive " << live.getProperty("value").toString() << "\n";
    }
    if (auto* drive = processor->parameters.getParameter("satDrive"))
        drive->setValueNotifyingHost(drive->convertTo0to1(0.0f));
    const bool loaded = processor->loadUserPreset("Probe User Preset");
    std::cout << "loaded " << (int) loaded << " after " << processor->parameters.getRawParameterValue("satDrive")->load() << "\n";
    processor->deleteUserPreset("Probe User Preset");
    return 0;
}
