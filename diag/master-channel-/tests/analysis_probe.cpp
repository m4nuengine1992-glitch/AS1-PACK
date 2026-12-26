#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <cmath>
#include <functional>
#include <iostream>
#include <vector>

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto processorOwner = std::make_unique<M4NUMasterChannelAudioProcessor>();
    auto& processor = *processorOwner;
    processor.prepareToPlay(48000.0, 512);
    processor.editorOpen.store(true);
    std::cout << "probe start\n" << std::flush;
    juce::AudioBuffer<float> buffer(2, 512);
    juce::MidiBuffer midi;

    auto run = [&](bool invertRight)
    {
        for (int block = 0; block < 80; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float left = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 110.0f * t)
                    + 0.12f * std::sin(2.0f * juce::MathConstants<float>::pi * 880.0f * t);
                const float right = invertRight ? -left
                    : 0.20f * std::sin(2.0f * juce::MathConstants<float>::pi * 110.0f * t)
                        + 0.10f * std::sin(2.0f * juce::MathConstants<float>::pi * 1320.0f * t);
                buffer.setSample(0, i, left);
                buffer.setSample(1, i, right);
            }
            processor.processBlock(buffer, midi);
        }
    };

    run(false);
    int loudIn = 0, loudOut = 0;
    float peakIn = -72.0f, peakOut = -72.0f;
    for (int band = 0; band < M4NUMasterChannelAudioProcessor::spectrumBandCount; ++band)
    {
        const float in = processor.spectrumDb[(size_t) band].load();
        const float out = processor.outputSpectrumDb[(size_t) band].load();
        peakIn = juce::jmax(peakIn, in);
        peakOut = juce::jmax(peakOut, out);
        if (in > -60.0f) ++loudIn;
        if (out > -60.0f) ++loudOut;
    }

    std::cout << "latency " << processor.getLatencySamples() << "\n";
    std::cout << "stereo peakInDb " << processor.inputPeakDb[0].load() << " " << processor.inputPeakDb[1].load() << "\n";
    std::cout << "stereo rmsInDb " << processor.inputRmsDb[0].load() << " " << processor.inputRmsDb[1].load() << "\n";
    std::cout << "stereo peakOutDb " << processor.outputPeakDb[0].load() << " " << processor.outputPeakDb[1].load() << "\n";
    std::cout << "stereo rmsOutDb " << processor.outputRmsDb[0].load() << " " << processor.outputRmsDb[1].load() << "\n";
    for (int block = 0; block < 300; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) ((80 + block) * 512 + i) / 48000.0f;
            const float left = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 110.0f * t)
                + 0.12f * std::sin(2.0f * juce::MathConstants<float>::pi * 880.0f * t);
            const float right = 0.20f * std::sin(2.0f * juce::MathConstants<float>::pi * 110.0f * t)
                + 0.10f * std::sin(2.0f * juce::MathConstants<float>::pi * 1320.0f * t);
            buffer.setSample(0, i, left);
            buffer.setSample(1, i, right);
        }
        processor.processBlock(buffer, midi);
    }
    std::cout << "stereo settled peak " << processor.outputPeakDb[0].load() << " " << processor.outputPeakDb[1].load()
              << " rms " << processor.outputRmsDb[0].load() << " " << processor.outputRmsDb[1].load() << "\n";
    std::cout << "stereo corr " << processor.inputCorrelation.load() << " " << processor.outputCorrelation.load() << "\n";
    std::cout << "spectrum loudIn " << loudIn << " loudOut " << loudOut << " peakIn " << peakIn << " peakOut " << peakOut << "\n";

    run(true);
    std::cout << "invert corr " << processor.inputCorrelation.load() << " " << processor.outputCorrelation.load() << "\n";

    run(false);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
    editor->setSize(1100, 670);
    std::cout << "editor size " << editor->getWidth() << "x" << editor->getHeight() << "\n";
    editor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
    editor->setVisible(true);
    for (int block = 0; block < 40; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float left = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 110.0f * t)
                + 0.12f * std::sin(2.0f * juce::MathConstants<float>::pi * 880.0f * t);
            const float right = 0.20f * std::sin(2.0f * juce::MathConstants<float>::pi * 110.0f * t)
                + 0.10f * std::sin(2.0f * juce::MathConstants<float>::pi * 1320.0f * t);
            buffer.setSample(0, i, left);
            buffer.setSample(1, i, right);
        }
        processor.processBlock(buffer, midi);
        juce::Thread::sleep(16);
        juce::Timer::callPendingTimersSynchronously();
        if (block == 0 || block == 39)
            std::cout << "snap peak " << block << " " << processor.outputPeakDb[0].load()
                      << " " << processor.outputPeakDb[1].load() << "\n";
    }
    const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
    juce::File out("C:/safe/Master channel/build/ui-analysis-probe.png");
    out.deleteFile();
    juce::FileOutputStream stream(out);
    juce::PNGImageFormat png;
    png.writeImageToStream(image, stream);
    editor->removeFromDesktop();
    std::cout << "snapshot " << image.getWidth() << "x" << image.getHeight() << "\n";
    juce::Slider* driveSlider = nullptr;
    std::function<void(juce::Component*)> findDrive = [&](juce::Component* component)
    {
        if (driveSlider != nullptr || component == nullptr)
            return;
        if (auto* slider = dynamic_cast<juce::Slider*>(component))
            if (slider->getName() == "DRIVE")
                driveSlider = slider;
        for (auto* child : component->getChildren())
            findDrive(child);
    };
    findDrive(editor.get());
    if (driveSlider != nullptr)
    {
        if (auto* drive = processor.parameters.getParameter("satDrive"))
            drive->setValueNotifyingHost(drive->convertTo0to1(6.0f));
        const float before = processor.parameters.getRawParameterValue("satDrive")->load();
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        driveSlider->mouseDoubleClick(juce::MouseEvent(source, {}, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            driveSlider, driveSlider, juce::Time::getCurrentTime(), {}, juce::Time::getCurrentTime(), 2, false));
        std::cout << "doubleclick drive before " << before
                  << " after " << processor.parameters.getRawParameterValue("satDrive")->load() << "\n";
    }
    juce::ComboBox* presetBox = nullptr;
    std::function<void(juce::Component*)> findPresetBox = [&](juce::Component* component)
    {
        if (presetBox != nullptr || component == nullptr)
            return;
        if (auto* box = dynamic_cast<juce::ComboBox*>(component))
            if (box->indexOfItemId(1) >= 0 && box->getItemText(box->indexOfItemId(1)) == "Reference Neutral")
                presetBox = box;
        for (auto* child : component->getChildren())
            findPresetBox(child);
    };
    findPresetBox(editor.get());
    if (presetBox != nullptr)
    {
        auto* box = presetBox;
        {
            box->setSelectedId(2, juce::sendNotificationSync);
            std::cout << "preset modern ceiling " << processor.parameters.getRawParameterValue("limiterCeiling")->load()
                      << " mix " << processor.parameters.getRawParameterValue("satMix")->load()
                      << " width " << processor.parameters.getRawParameterValue("imageWidth")->load()
                      << " items " << box->getNumItems() << "\n";
            box->setSelectedId(1, juce::sendNotificationSync);
            std::cout << "preset transparent ratio " << processor.parameters.getRawParameterValue("compRatio")->load()
                      << " eq1 " << processor.parameters.getRawParameterValue("eq1Gain")->load()
                      << " mix " << processor.parameters.getRawParameterValue("satMix")->load()
                      << " width " << processor.parameters.getRawParameterValue("imageWidth")->load()
                      << " auto " << processor.parameters.getRawParameterValue("limiterAutoRelease")->load() << "\n";
            box->setSelectedId(1, juce::sendNotificationSync);
            auto feedPreset = [&](int blocks)
            {
                juce::AudioBuffer<float> buffer(2, 512);
                juce::MidiBuffer midi;
                for (int block = 0; block < blocks; ++block)
                {
                    for (int i = 0; i < 512; ++i)
                    {
                        const float phase = (float) ((block * 512 + i) * 2.0 * juce::MathConstants<double>::pi * 220.0 / 48000.0);
                        const float sample = 0.45f * std::sin(phase);
                        buffer.setSample(0, i, sample);
                        buffer.setSample(1, i, sample * 0.8f);
                    }
                    processor.processBlock(buffer, midi);
                }
            };
            for (int preset = 1; preset <= 10; ++preset)
            {
                box->setSelectedId(preset, juce::sendNotificationSync);
                feedPreset(220);
                std::cout << "preset lufs " << preset
                          << " " << processor.outputLufsS.load()
                          << " peak " << processor.outputPeakDb[0].load()
                          << " ceiling " << processor.parameters.getRawParameterValue("limiterCeiling")->load()
                          << " out " << processor.parameters.getRawParameterValue("outputLevel")->load()
                          << " match " << processor.parameters.getRawParameterValue("compareMatch")->load()
                          << "\n";
            }
            auto feedHot = [&](int blocks)
            {
                juce::AudioBuffer<float> hot(2, 512);
                juce::MidiBuffer hotMidi;
                for (int block = 0; block < blocks; ++block)
                {
                    for (int i = 0; i < 512; ++i)
                    {
                        const float t = (float) (block * 512 + i) / 48000.0f;
                        const float sample = 0.55f * std::sin(2.0f * juce::MathConstants<float>::pi * 55.0f * t)
                            + 0.35f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * t)
                            + 0.18f * std::sin(2.0f * juce::MathConstants<float>::pi * 1800.0f * t);
                        hot.setSample(0, i, sample);
                        hot.setSample(1, i, sample * 0.92f);
                    }
                    processor.processBlock(hot, hotMidi);
                }
            };
            for (int preset : { 1, 2, 5, 7, 10 })
            {
                box->setSelectedId(preset, juce::sendNotificationSync);
                feedHot(280);
                std::cout << "preset hot " << preset
                          << " lufs " << processor.outputLufsS.load()
                          << " peak " << processor.outputPeakDb[0].load()
                          << " in " << processor.inputLufsS.load()
                          << "\n";
            }
            auto feedReference = [&](int blocks)
            {
                juce::AudioBuffer<float> reference(2, 512);
                juce::MidiBuffer referenceMidi;
                const float amplitude = juce::Decibels::decibelsToGain(-6.0f);
                for (int block = 0; block < blocks; ++block)
                {
                    for (int i = 0; i < 512; ++i)
                    {
                        const float phase = (float) ((block * 512 + i) * 2.0 * juce::MathConstants<double>::pi * 220.0 / 48000.0);
                        const float sample = amplitude * std::sin(phase);
                        reference.setSample(0, i, sample);
                        reference.setSample(1, i, sample);
                    }
                    processor.processBlock(reference, referenceMidi);
                }
            };
            for (int preset = 1; preset <= 10; ++preset)
            {
                box->setSelectedId(preset, juce::sendNotificationSync);
                if (auto* sat = processor.parameters.getParameter("satOn"))
                    sat->setValueNotifyingHost(0.0f);
                if (auto* limiter = processor.parameters.getParameter("limiterOn"))
                    limiter->setValueNotifyingHost(0.0f);
                if (auto* image = processor.parameters.getParameter("imageOn"))
                    image->setValueNotifyingHost(0.0f);
                if (auto* clip = processor.parameters.getParameter("clipOn"))
                    clip->setValueNotifyingHost(0.0f);
                feedReference(180);
                std::cout << "preset gr " << preset
                          << " " << processor.reductionDb.load()
                          << " threshold " << processor.parameters.getRawParameterValue("compThreshold")->load()
                          << " ratio " << processor.parameters.getRawParameterValue("compRatio")->load()
                          << "\n";
            }
            box->setSelectedId(1, juce::sendNotificationSync);
        }
    }

    for (int band = 1; band <= 6; ++band)
        if (auto* gain = processor.parameters.getParameter("eq" + juce::String(band) + "Gain"))
            gain->setValueNotifyingHost(gain->convertTo0to1(0.0f));
    if (auto* ratio = processor.parameters.getParameter("compRatio"))
        ratio->setValueNotifyingHost(ratio->convertTo0to1(1.0f));
    if (auto* mix = processor.parameters.getParameter("satMix"))
        mix->setValueNotifyingHost(mix->convertTo0to1(0.0f));
    auto setParam = [&](const juce::String& id, float value)
    {
        if (auto* parameter = processor.parameters.getParameter(id))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    };
    auto feedTone = [&](float amplitude, int blocks)
    {
        for (int block = 0; block < blocks; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = amplitude * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
        }
    };
    for (int band = 1; band <= 6; ++band)
        setParam("eq" + juce::String(band) + "Gain", 0.0f);
    setParam("satMix", 0.0f);
    setParam("outputLevel", 0.0f);
    setParam("limiterCeiling", 0.0f);
    setParam("compThreshold", -18.0f);
    setParam("compRatio", 1.0f);
    setParam("compAttack", 10.0f);
    setParam("compRelease", 120.0f);
    feedTone(0.5f, 400);
    std::cout << "comp ratio1 gr " << processor.reductionDb.load()
              << " in " << processor.inputPeakDb[0].load()
              << " peak " << processor.outputPeakDb[0].load() << "\n";
    setParam("compRatio", 4.0f);
    feedTone(0.5f, 80);
    std::cout << "comp ratio4 gr " << processor.reductionDb.load()
              << " peak " << processor.outputPeakDb[0].load()
              << " drop " << (processor.inputPeakDb[0].load() - processor.outputPeakDb[0].load()) << "\n";
    auto recoverComp = [&](int loudBlocks)
    {
        for (int block = 0; block < 60; ++block)
        {
            buffer.clear();
            processor.processBlock(buffer, midi);
        }
        feedTone(0.5f, loudBlocks);
        float held = 0.0f;
        for (int block = 0; block < 4; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) ((loudBlocks + block) * 512 + i) / 48000.0f;
                const float sample = 0.05f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
            if (block == 2)
                held = processor.reductionDb.load();
        }
        return held;
    };
    const float shortComp = recoverComp(3);
    const float longComp = recoverComp(80);
    std::cout << "comp recover short " << shortComp << " long " << longComp
              << " delta " << (longComp - shortComp) << "\n";
    setParam("compRatio", 1.0f);
    setParam("compThreshold", -3.2f);
    setParam("limiterCeiling", -1.0f);
    setParam("outputLevel", 6.0f);
    float hottest = 0.0f;
    for (int block = 0; block < 80; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float sample = 0.9f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
        }
        processor.processBlock(buffer, midi);
        if (block >= 40)
            hottest = juce::jmax(hottest, buffer.getMagnitude(0, 512));
    }
    float crestPeak = 0.0f, crestPower = 0.0f;
    for (int i = 0; i < 512; ++i)
    {
        const float sample = buffer.getSample(0, i);
        crestPeak = juce::jmax(crestPeak, std::abs(sample));
        crestPower += sample * sample;
    }
    const float crestDb = juce::Decibels::gainToDecibels(crestPeak / std::sqrt(juce::jmax(1.0e-12f, crestPower / 512.0f)));
    std::cout << "ceiling hot peak " << juce::Decibels::gainToDecibels(hottest)
              << " limGR " << processor.limiterReductionDb[0].load()
              << " " << processor.limiterReductionDb[1].load()
              << " crest " << crestDb << "\n";
    {
        setParam("compOn", 0.0f);
        setParam("satOn", 0.0f);
        setParam("limiterOn", 1.0f);
        setParam("limiterCeiling", -1.0f);
        setParam("outputLevel", 6.0f);
        std::unique_ptr<juce::AudioProcessorEditor> ceilingEditor(processor.createEditor());
        ceilingEditor->setSize(1100, 670);
        ceilingEditor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        ceilingEditor->setVisible(true);
        for (int block = 0; block < 48; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = 0.9f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
            juce::Timer::callPendingTimersSynchronously();
        }
        std::cout << "ceiling display limGR " << processor.limiterReductionDb[0].load()
                  << " " << processor.limiterReductionDb[1].load()
                  << " ceiling " << processor.parameters.getRawParameterValue("limiterCeiling")->load()
                  << " peak " << juce::jmax(processor.outputPeakDb[0].load(), processor.outputPeakDb[1].load())
                  << " tp " << processor.outputTruePeakDb.load() << "\n";
        const auto ceilingImage = ceilingEditor->createComponentSnapshot(ceilingEditor->getLocalBounds(), true, 1.0f);
        juce::File ceilingOut("C:/safe/Master channel/build/ui-ceiling-active.png");
        ceilingOut.deleteFile();
        juce::FileOutputStream ceilingStream(ceilingOut);
        juce::PNGImageFormat ceilingPng;
        ceilingPng.writeImageToStream(ceilingImage, ceilingStream);
        ceilingEditor->removeFromDesktop();
        setParam("compOn", 1.0f);
        setParam("satOn", 1.0f);
        setParam("outputLevel", 0.0f);
    }
    for (int block = 0; block < 30; ++block)
    {
        buffer.clear();
        processor.processBlock(buffer, midi);
    }
    float onsetPeak = 0.0f;
    for (int block = 0; block < 24; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float sample = 0.9f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
        }
        processor.processBlock(buffer, midi);
        onsetPeak = juce::jmax(onsetPeak, buffer.getMagnitude(0, 512));
    }
    std::cout << "ceiling onset peak " << juce::Decibels::gainToDecibels(onsetPeak) << "\n";

    auto recoverAfter = [&](int loudBlocks)
    {
        for (int block = 0; block < 50; ++block)
        {
            buffer.clear();
            processor.processBlock(buffer, midi);
        }
        for (int block = 0; block < loudBlocks; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = 0.9f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
        }
        float recovered = 0.0f;
        for (int block = 0; block < 3; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = 0.05f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
            if (block == 1)
                recovered = buffer.getMagnitude(0, 512);
        }
        std::cout << "recover gr " << loudBlocks << " " << processor.limiterReductionDb[0].load()
                  << " peak " << juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, recovered)) << "\n";
        return juce::Decibels::gainToDecibels(juce::jmax(1.0e-6f, recovered));
    };
    const float shortRecover = recoverAfter(2);
    const float longRecover = recoverAfter(80);
    std::cout << "recover short " << shortRecover << " long " << longRecover
              << " delta " << (shortRecover - longRecover) << "\n";

    float burstPeak = 0.0f;
    for (int block = 0; block < 40; ++block)
    {
        buffer.clear();
        const int at = 64;
        buffer.setSample(0, at, 0.9f);
        buffer.setSample(1, at, 0.9f);
        processor.processBlock(buffer, midi);
        burstPeak = juce::jmax(burstPeak, buffer.getMagnitude(0, 512));
    }
    std::cout << "burst peak " << juce::Decibels::gainToDecibels(burstPeak)
              << " limGR " << processor.limiterReductionDb[0].load() << "\n";

    float ispSamplePeak = 0.0f;
    for (int block = 0; block < 80; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float sample = 0.9f * std::sin(2.0f * juce::MathConstants<float>::pi * 12000.0f * t + juce::MathConstants<float>::pi * 0.25f);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
        }
        processor.processBlock(buffer, midi);
        ispSamplePeak = juce::jmax(ispSamplePeak, buffer.getMagnitude(0, 512));
    }
    std::cout << "isp sample " << juce::Decibels::gainToDecibels(ispSamplePeak)
              << " dBTP " << processor.outputTruePeakDb.load()
              << " lufsS " << processor.outputLufsS.load() << "\n";

    if (auto* bypassOn = processor.parameters.getParameter("globalBypass"))
        bypassOn->setValueNotifyingHost(1.0f);
    float bypassSample = 0.0f;
    for (int block = 0; block < 40; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float sample = 0.5f * std::sin(2.0f * juce::MathConstants<float>::pi * 12000.0f * t + juce::MathConstants<float>::pi * 0.25f);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
        }
        processor.processBlock(buffer, midi);
        if (block >= 8)
            bypassSample = juce::jmax(bypassSample, buffer.getMagnitude(0, 512));
    }
    const float bypassSampleDb = juce::Decibels::gainToDecibels(bypassSample);
    const float bypassTruePeakDb = processor.outputTruePeakDb.load();
    std::cout << "bypass isp sample " << bypassSampleDb
              << " dBTP " << bypassTruePeakDb
              << " delta " << (bypassTruePeakDb - bypassSampleDb) << "\n";
    if (auto* bypassOff = processor.parameters.getParameter("globalBypass"))
        bypassOff->setValueNotifyingHost(0.0f);

    auto measureLufs = [&](float amplitude)
    {
        for (int block = 0; block < 400; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = amplitude * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
        }
        return processor.outputLufsS.load();
    };
    if (auto* bypass = processor.parameters.getParameter("globalBypass"))
        bypass->setValueNotifyingHost(1.0f);
    const float lufsA = measureLufs(0.2f);
    const float lufsB = measureLufs(0.1f);
    std::cout << "lufs drop " << lufsA << " -> " << lufsB << " delta " << (lufsA - lufsB)
              << " lra " << processor.outputLra.load() << "\n";

    if (auto* bypass = processor.parameters.getParameter("globalBypass"))
        bypass->setValueNotifyingHost(1.0f);
    const float tones[] = { 100.0f, 440.0f, 997.0f, 1000.0f, 2500.0f, 8000.0f, 12000.0f };
    const float levels[] = { -6.0f, -12.0f, -30.0f };
    for (float levelDb : levels)
    {
        for (float toneHz : tones)
        {
            const float amplitude = juce::Decibels::decibelsToGain(levelDb);
            for (int block = 0; block < 80; ++block)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float t = (float) (block * 512 + i) / 48000.0f;
                    const float sample = amplitude * std::sin(2.0f * juce::MathConstants<float>::pi * toneHz * t);
                    buffer.setSample(0, i, sample);
                    buffer.setSample(1, i, sample);
                }
                processor.processBlock(buffer, midi);
            }
            float bestDb = -72.0f;
            for (int band = 0; band < M4NUMasterChannelAudioProcessor::spectrumBandCount; ++band)
                bestDb = juce::jmax(bestDb, processor.spectrumDb[(size_t) band].load());
            std::cout << "cal " << levelDb << " dB " << toneHz << " Hz read " << bestDb
                      << " err " << (bestDb - levelDb) << "\n";
        }
    }

    if (auto* bypass = processor.parameters.getParameter("globalBypass"))
        bypass->setValueNotifyingHost(0.0f);
    for (int block = 0; block < 80; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float sample = 0.2f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
        }
        processor.processBlock(buffer, midi);
    }
    std::cout << "mono corr " << processor.inputCorrelation.load() << " " << processor.outputCorrelation.load()
              << " peakOut " << processor.outputPeakDb[0].load() << " " << processor.outputPeakDb[1].load() << "\n";

    auto setSat = [&](const juce::String& id, float value)
    {
        if (auto* parameter = processor.parameters.getParameter(id))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    };
    for (int band = 1; band <= 6; ++band)
        setSat("eq" + juce::String(band) + "Gain", 0.0f);
    setSat("compRatio", 1.0f);
    setSat("outputLevel", 0.0f);
    setSat("limiterCeiling", 0.0f);
    setSat("satOn", 1.0f);
    auto feedSat = [&](float amplitude, float hz, int blocks)
    {
        for (int block = 0; block < blocks; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = amplitude * std::sin(2.0f * juce::MathConstants<float>::pi * hz * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
        }
    };
    std::vector<float> captured(4800);
    auto captureTone = [&](float hz)
    {
        int written = 0;
        int seen = 0;
        for (int block = 0; written < (int) captured.size(); ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * hz * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
            for (int i = 0; i < 512; ++i)
            {
                if (seen++ < 1024)
                    continue;
                if (written < (int) captured.size())
                    captured[(size_t) written++] = buffer.getSample(0, i);
            }
        }
    };
    auto harmonicDb = [&](float hz)
    {
        double real = 0.0, imag = 0.0;
        for (int n = 0; n < (int) captured.size(); ++n)
        {
            const double phase = 2.0 * juce::MathConstants<double>::pi * (double) hz * (double) n / 48000.0;
            real += captured[(size_t) n] * std::cos(phase);
            imag -= captured[(size_t) n] * std::sin(phase);
        }
        const double magnitude = 2.0 * std::sqrt(real * real + imag * imag) / (double) captured.size();
        return juce::Decibels::gainToDecibels((float) magnitude, -120.0f);
    };
    auto capturedDc = [&]()
    {
        double dc = 0.0;
        for (float sample : captured)
            dc += sample;
        return dc / (double) captured.size();
    };
    setSat("satMix", 0.0f);
    setSat("satDrive", 3.5f);
    feedSat(0.25f, 1000.0f, 200);
    std::cout << "sat mix0 peak " << processor.outputPeakDb[0].load()
              << " rms " << processor.outputRmsDb[0].load() << "\n";
    for (int mode = 0; mode < 3; ++mode)
    {
        setSat("satType", (float) mode);
        setSat("satMix", 100.0f);
        setSat("satDrive", 6.0f);
        setSat("satTone", 2500.0f);
        feedSat(0.25f, 1000.0f, 240);
        captureTone(1000.0f);
        const float fundamental = harmonicDb(1000.0f);
        const float second = harmonicDb(2000.0f);
        const float third = harmonicDb(3000.0f);
        std::cout << "sat mode " << mode
                  << " peak " << processor.outputPeakDb[0].load()
                  << " rms " << processor.outputRmsDb[0].load()
                  << " h2 " << (second - fundamental)
                  << " h3 " << (third - fundamental)
                  << " dc " << capturedDc() << "\n";
    }
    setSat("satType", 1.0f);
    setSat("satMix", 100.0f);
    setSat("satDrive", -12.0f);
    feedSat(0.25f, 1000.0f, 200);
    captureTone(1000.0f);
    const float lowDriveH3 = harmonicDb(3000.0f) - harmonicDb(1000.0f);
    setSat("satDrive", 12.0f);
    feedSat(0.25f, 1000.0f, 280);
    captureTone(1000.0f);
    const float highDriveH3 = harmonicDb(3000.0f) - harmonicDb(1000.0f);
    std::cout << "sat drive h3 low " << lowDriveH3 << " high " << highDriveH3
              << " rms " << processor.outputRmsDb[0].load() << "\n";
    setSat("satDrive", 6.0f);
    for (int mode = 0; mode < 3; ++mode)
    {
        setSat("satType", (float) mode);
        setSat("satTone", 400.0f);
        feedSat(0.25f, 8000.0f, 200);
        const float hfLow = processor.outputPeakDb[0].load();
        setSat("satTone", 8000.0f);
        feedSat(0.25f, 8000.0f, 200);
        const float hfHigh = processor.outputPeakDb[0].load();
        std::cout << "sat hf mode " << mode << " peak400 " << hfLow
                  << " peak8000 " << hfHigh << " delta " << (hfHigh - hfLow) << "\n";
        setSat("satTone", 500.0f);
        feedSat(0.25f, 2000.0f, 200);
        captureTone(2000.0f);
        const float airH3 = harmonicDb(6000.0f) - harmonicDb(2000.0f);
        setSat("satTone", 7000.0f);
        feedSat(0.25f, 2000.0f, 200);
        captureTone(2000.0f);
        const float bodyH3 = harmonicDb(6000.0f) - harmonicDb(2000.0f);
        std::cout << "sat hf mode " << mode << " h3 air " << airH3
                  << " body " << bodyH3 << " delta " << (airH3 - bodyH3) << "\n";
    }

    for (int band = 1; band <= 6; ++band)
        setSat("eq" + juce::String(band) + "Gain", 0.0f);
    setSat("compRatio", 1.0f);
    setSat("satMix", 0.0f);
    setSat("outputLevel", 6.0f);
    setSat("limiterCeiling", 0.0f);
    setSat("compareDelta", 0.0f);
    setSat("compareMatch", 0.0f);
    setSat("globalBypass", 0.0f);
    feedSat(0.25f, 1000.0f, 360);
    const float processedLufs = processor.outputLufsS.load();
    const float processedPeak = processor.outputPeakDb[0].load();
    setSat("globalBypass", 1.0f);
    feedSat(0.25f, 1000.0f, 40);
    const float bypassPeak = processor.outputPeakDb[0].load();
    setSat("compareMatch", 1.0f);
    feedSat(0.25f, 1000.0f, 80);
    std::cout << "work processed lufs " << processedLufs
              << " peak " << processedPeak
              << " bypass peak " << bypassPeak
              << " match peak " << processor.outputPeakDb[0].load()
              << " match lufs " << processor.outputLufsS.load()
              << " gain " << processor.matchGainDb.load() << "\n";
    setSat("globalBypass", 0.0f);
    setSat("compareMatch", 0.0f);
    setSat("outputLevel", 0.0f);
    setSat("compareDelta", 1.0f);
    feedSat(0.25f, 1000.0f, 80);
    std::cout << "work delta peak " << processor.outputPeakDb[0].load() << "\n";
    setSat("compareDelta", 0.0f);
    setSat("compThreshold", -20.0f);
    setSat("eq1Gain", -10.0f);
    processor.switchCompareSlot(1);
    setSat("compThreshold", -8.0f);
    setSat("eq1Gain", 6.0f);
    processor.parameters.copyState();
    const bool undoAfterEdit = processor.undoManager.canUndo();
    processor.switchCompareSlot(0);
    const float slotA = processor.parameters.getRawParameterValue("compThreshold")->load();
    const float slotAEq = processor.parameters.getRawParameterValue("eq1Gain")->load();
    processor.switchCompareSlot(1);
    const float slotB = processor.parameters.getRawParameterValue("compThreshold")->load();
    const float slotBEq = processor.parameters.getRawParameterValue("eq1Gain")->load();
    std::cout << "work slots " << slotA << " " << slotB
              << " eq " << slotAEq << " " << slotBEq
              << " undoBeforeSwitch " << undoAfterEdit
              << " undoAfterSwitch " << processor.undoManager.canUndo()
              << " active " << processor.getCompareSlot() << "\n";
    std::unique_ptr<juce::AudioProcessorEditor> compareEditor(processor.createEditor());
    compareEditor->setSize(1280, 780);
    auto printGains = [&](const char* label)
    {
        std::cout << label;
        for (auto* child : compareEditor->getChildren())
            if (auto* slider = dynamic_cast<juce::Slider*>(child))
                if (slider->getName() == "GAIN")
                    std::cout << " " << slider->getValue();
        std::cout << "\n";
    };
    printGains("work editor gains B");
    const auto curveB = compareEditor->createComponentSnapshot(compareEditor->getLocalBounds(), true, 1.0f);
    processor.switchCompareSlot(0);
    juce::Timer::callPendingTimersSynchronously();
    std::cout << "work editor after A param " << processor.parameters.getRawParameterValue("eq1Gain")->load() << "\n";
    printGains("work editor gains A");
    const auto curveA = compareEditor->createComponentSnapshot(compareEditor->getLocalBounds(), true, 1.0f);
    int changed = 0;
    for (int y = 90; y < 360; y += 2)
        for (int x = 250; x < 1000; x += 2)
            if (curveA.getPixelAt(x, y) != curveB.getPixelAt(x, y))
                ++changed;
    std::cout << "work eq pixels changed " << changed << "\n";
    juce::File curveAFile("C:/safe/Master channel/build/ui-ab-a.png");
    juce::File curveBFile("C:/safe/Master channel/build/ui-ab-b.png");
    curveAFile.deleteFile();
    curveBFile.deleteFile();
    juce::PNGImageFormat pngFormat;
    juce::FileOutputStream streamA(curveAFile);
    juce::FileOutputStream streamB(curveBFile);
    pngFormat.writeImageToStream(curveA, streamA);
    pngFormat.writeImageToStream(curveB, streamB);
    compareEditor.reset();
    if (auto* drive = processor.parameters.getParameter("satDrive"))
    {
        processor.undoManager.beginNewTransaction();
        drive->beginChangeGesture();
        drive->setValueNotifyingHost(drive->convertTo0to1(6.0f));
        drive->endChangeGesture();
        processor.parameters.copyState();
        processor.undoManager.beginNewTransaction();
        drive->beginChangeGesture();
        drive->setValueNotifyingHost(drive->convertTo0to1(8.0f));
        drive->endChangeGesture();
    }
    processor.parameters.copyState();
    processor.switchCompareSlot(1);
    const float driveAfterSwitch = processor.parameters.getRawParameterValue("satDrive")->load();
    const bool undoKept = processor.undoManager.canUndo();
    const bool undone = processor.undoManager.undo();
    processor.parameters.copyState();
    auto fresh = std::make_unique<M4NUMasterChannelAudioProcessor>();
    if (auto* gain = fresh->parameters.getParameter("eq1Gain"))
        gain->setValueNotifyingHost(gain->convertTo0to1(6.0f));
    fresh->switchCompareSlot(1);
    std::cout << "work first switch eq " << fresh->parameters.getRawParameterValue("eq1Gain")->load() << "\n";
    auto setFresh = [&](const juce::String& id, float value)
    {
        if (auto* parameter = processor.parameters.getParameter(id))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    };
    auto feedHotBlock = [&](int blocks)
    {
        juce::AudioBuffer<float> hot(2, 512);
        juce::MidiBuffer hotMidi;
        for (int block = 0; block < blocks; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float sample = 0.8f * std::sin((float) ((block * 512 + i) * 2.0 * juce::MathConstants<double>::pi * 1000.0 / 48000.0));
                hot.setSample(0, i, sample);
                hot.setSample(1, i, sample);
            }
            processor.processBlock(hot, hotMidi);
        }
    };
    setFresh("compOn", 1.0f);
    setFresh("compRatio", 4.0f);
    setFresh("compThreshold", -12.0f);
    setFresh("satOn", 0.0f);
    setFresh("limiterOn", 1.0f);
    setFresh("limiterCeiling", -1.0f);
    setFresh("limiterAttack", 1.0f);
    feedHotBlock(80);
    const float limitedPeak = processor.outputPeakDb[0].load();
    const float limitedGr = processor.reductionDb.load();
    setFresh("compOn", 0.0f);
    feedHotBlock(80);
    const float compBypassGr = processor.reductionDb.load();
    setFresh("limiterOn", 0.0f);
    feedHotBlock(40);
    setFresh("compOn", 0.0f);
    setFresh("satOn", 0.0f);
    setFresh("limiterOn", 0.0f);
    setFresh("clipOn", 0.0f);
    setFresh("eqModuleOn", 1.0f);
    for (int band = 1; band <= 6; ++band)
        setFresh("eq" + juce::String(band) + "Gain", 0.0f);
    setFresh("imageOn", 1.0f);
    setFresh("imageWidth", 100.0f);
    setFresh("imageBass", 0.0f);
    setFresh("imageBalance", 0.0f);
    setFresh("outputLevel", 0.0f);
    float lastSideDb = -120.0f;
    float lastMidDb = -120.0f;
    auto feedStereo = [&](float leftAmp, float rightAmp, float hz, int blocks)
    {
        juce::AudioBuffer<float> stereo(2, 512);
        juce::MidiBuffer stereoMidi;
        for (int block = 0; block < blocks; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float phase = (float) ((block * 512 + i) * 2.0 * juce::MathConstants<double>::pi * hz / 48000.0);
                stereo.setSample(0, i, leftAmp * std::sin(phase));
                stereo.setSample(1, i, rightAmp * std::sin(phase));
            }
            processor.processBlock(stereo, stereoMidi);
        }
        double midEnergy = 0.0, sideEnergy = 0.0;
        for (int i = 0; i < 512; ++i)
        {
            const float mid = 0.5f * (stereo.getSample(0, i) + stereo.getSample(1, i));
            const float side = 0.5f * (stereo.getSample(0, i) - stereo.getSample(1, i));
            midEnergy += (double) mid * (double) mid;
            sideEnergy += (double) side * (double) side;
        }
        lastMidDb = juce::Decibels::gainToDecibels((float) std::sqrt(midEnergy / 512.0), -120.0f);
        lastSideDb = juce::Decibels::gainToDecibels((float) std::sqrt(sideEnergy / 512.0), -120.0f);
    };
    feedStereo(0.40f, 0.20f, 1000.0f, 40);
    const float widthUnityL = processor.outputPeakDb[0].load();
    const float widthUnityR = processor.outputPeakDb[1].load();
    const float unitySide = lastSideDb;
    setFresh("imageWidth", 120.0f);
    feedStereo(0.40f, 0.20f, 1000.0f, 40);
    const float widthWideL = processor.outputPeakDb[0].load();
    const float widthWideR = processor.outputPeakDb[1].load();
    const float wideSide = lastSideDb;
    setFresh("imageWidth", 100.0f);
    setFresh("imageBass", 100.0f);
    setFresh("imageFreq", 120.0f);
    feedStereo(0.40f, -0.40f, 50.0f, 80);
    const float bassMonoL = processor.outputPeakDb[0].load();
    const float bassMonoR = processor.outputPeakDb[1].load();
    const float bassSide = lastSideDb;
    const float bassMid = lastMidDb;
    feedStereo(0.40f, -0.40f, 2000.0f, 40);
    const float bassHighL = processor.outputPeakDb[0].load();
    const float bassHighR = processor.outputPeakDb[1].load();
    const float highSide = lastSideDb;
    setFresh("imageBass", 0.0f);
    setFresh("imageOn", 0.0f);
    feedStereo(0.40f, 0.20f, 1000.0f, 20);
    std::cout << "image unity " << widthUnityL << " " << widthUnityR
              << " side " << unitySide
              << " wide " << widthWideL << " " << widthWideR
              << " side " << wideSide
              << " bass50 " << bassMonoL << " " << bassMonoR
              << " side " << bassSide << " mid " << bassMid
              << " high2k " << bassHighL << " " << bassHighR
              << " side " << highSide
              << " bypass " << processor.outputPeakDb[0].load() << " " << processor.outputPeakDb[1].load()
              << "\n";
    std::cout << "bypass limited peak " << limitedPeak
              << " gr " << limitedGr
              << " compBypass gr " << compBypassGr
              << " limiterBypass peak " << processor.outputPeakDb[0].load()
              << " limGr " << processor.limiterReductionDb[0].load()
              << " latency " << processor.getLatencySamples() << "\n";

    setFresh("compOn", 0.0f);
    setFresh("satOn", 0.0f);
    setFresh("imageOn", 0.0f);
    setFresh("limiterOn", 0.0f);
    setFresh("clipOn", 1.0f);
    setFresh("clipMaxReduction", 1.0f);
    setFresh("limiterCeiling", -1.0f);
    for (int band = 1; band <= 6; ++band)
        setFresh("eq" + juce::String(band) + "Gain", 0.0f);
    auto feedClip = [&](float amplitude, int blocks)
    {
        juce::AudioBuffer<float> clipBuf(2, 512);
        juce::MidiBuffer clipMidi;
        for (int block = 0; block < blocks; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float phase = (float) ((block * 512 + i) * 2.0 * juce::MathConstants<double>::pi * 1000.0 / 48000.0);
                const float sample = amplitude * std::sin(phase);
                clipBuf.setSample(0, i, sample);
                clipBuf.setSample(1, i, sample);
            }
            processor.processBlock(clipBuf, clipMidi);
        }
    };
    feedClip(0.25f, 40);
    const float clipQuietPeak = processor.outputPeakDb[0].load();
    const float clipQuietRed = processor.clipReductionDb.load();
    feedClip(1.0f, 60);
    const float clipHotPeak = processor.outputPeakDb[0].load();
    const float clipHotRed = processor.clipReductionDb.load();
    const float clipHotActivity = processor.clipActivity.load();
    setFresh("clipOn", 0.0f);
    feedClip(1.0f, 40);
    const float clipOffPeak = processor.outputPeakDb[0].load();
    const float clipOffRed = processor.clipReductionDb.load();
    std::cout << "clip quiet peak " << clipQuietPeak << " red " << clipQuietRed
              << " hot peak " << clipHotPeak << " red " << clipHotRed
              << " activity " << clipHotActivity
              << " off peak " << clipOffPeak << " red " << clipOffRed << "\n";

    std::cout << "work undo kept " << undoKept
              << " driveAfterSwitch " << driveAfterSwitch
              << " undone " << undone
              << " canRedo " << processor.undoManager.canRedo()
              << " drive " << processor.parameters.getRawParameterValue("satDrive")->load() << "\n";

    setFresh("compOn", 1.0f);
    setFresh("compRatio", 4.0f);
    setFresh("compThreshold", -18.0f);
    setFresh("satOn", 1.0f);
    setFresh("satMix", 100.0f);
    setFresh("satDrive", 6.0f);
    setFresh("imageOn", 1.0f);
    setFresh("imageWidth", 120.0f);
    setFresh("limiterOn", 1.0f);
    setFresh("limiterCeiling", -3.0f);
    setFresh("outputLevel", 6.0f);
    feedHotBlock(80);
    std::cout << "lamps comp " << processor.reductionDb.load()
              << " sat " << processor.satActivity.load()
              << " image " << processor.imageActivity.load()
              << " lim " << processor.limiterReductionDb[0].load() << "\n";
    setFresh("satMix", 0.0f);
    setFresh("compRatio", 1.0f);
    setFresh("imageWidth", 100.0f);
    setFresh("limiterCeiling", 0.0f);
    setFresh("outputLevel", 0.0f);
    feedHotBlock(40);
    std::cout << "lamps idle comp " << processor.reductionDb.load()
              << " sat " << processor.satActivity.load()
              << " image " << processor.imageActivity.load()
              << " lim " << processor.limiterReductionDb[0].load() << "\n";

    setFresh("compRatio", 4.0f);
    setFresh("compThreshold", -18.0f);
    setFresh("satMix", 100.0f);
    setFresh("imageWidth", 120.0f);
    setFresh("limiterCeiling", -3.0f);
    setFresh("outputLevel", 6.0f);
    std::unique_ptr<juce::AudioProcessorEditor> litEditor(processor.createEditor());
    litEditor->setSize(1100, 670);
    litEditor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
    litEditor->setVisible(true);
    for (int block = 0; block < 24; ++block)
    {
        juce::AudioBuffer<float> lit(2, 512);
        juce::MidiBuffer litMidi;
        for (int i = 0; i < 512; ++i)
        {
            const float sample = 0.8f * std::sin((float) ((block * 512 + i) * 2.0 * juce::MathConstants<double>::pi * 1000.0 / 48000.0));
            lit.setSample(0, i, sample);
            lit.setSample(1, i, sample * 0.55f);
        }
        processor.processBlock(lit, litMidi);
        juce::Thread::sleep(16);
        juce::Timer::callPendingTimersSynchronously();
    }
    std::cout << "lamp image activity " << processor.imageActivity.load()
              << " clip " << processor.clipActivity.load()
              << " red " << processor.clipReductionDb.load()
              << " lim " << processor.limiterReductionDb[0].load()
              << " " << processor.limiterReductionDb[1].load() << "\n";
    const auto litImage = litEditor->createComponentSnapshot(litEditor->getLocalBounds(), true, 1.0f);
    juce::File litOut("C:/safe/Master channel/build/ui-lamps-probe.png");
    litOut.deleteFile();
    juce::FileOutputStream litStream(litOut);
    juce::PNGImageFormat litPng;
    litPng.writeImageToStream(litImage, litStream);
    litEditor->removeFromDesktop();
    std::cout << "lamp snapshot " << litImage.getWidth() << "x" << litImage.getHeight() << "\n";
    std::unique_ptr<juce::AudioProcessorEditor> scaleEditor(processor.createEditor());
    scaleEditor->setSize(1320, 804);
    scaleEditor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
    scaleEditor->setVisible(true);
    juce::Timer::callPendingTimersSynchronously();
    const auto scaleImage = scaleEditor->createComponentSnapshot(scaleEditor->getLocalBounds(), true, 1.0f);
    juce::File scaleOut("C:/safe/Master channel/build/ui-scale-probe.png");
    scaleOut.deleteFile();
    juce::FileOutputStream scaleStream(scaleOut);
    juce::PNGImageFormat scalePng;
    scalePng.writeImageToStream(scaleImage, scaleStream);
    scaleEditor->setSize(880, 536);
    juce::Timer::callPendingTimersSynchronously();
    const auto smallImage = scaleEditor->createComponentSnapshot(scaleEditor->getLocalBounds(), true, 1.0f);
    juce::File smallOut("C:/safe/Master channel/build/ui-small-probe.png");
    smallOut.deleteFile();
    juce::FileOutputStream smallStream(smallOut);
    juce::PNGImageFormat smallPng;
    smallPng.writeImageToStream(smallImage, smallStream);
    scaleEditor->removeFromDesktop();
    std::cout << "scale snapshot " << scaleImage.getWidth() << "x" << scaleImage.getHeight()
              << " small " << smallImage.getWidth() << "x" << smallImage.getHeight() << "\n";

    auto freshSilence = std::make_unique<M4NUMasterChannelAudioProcessor>();
    freshSilence->prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> silent(2, 512);
    juce::MidiBuffer silentMidi;
    for (int block = 0; block < 40; ++block)
    {
        silent.clear();
        freshSilence->processBlock(silent, silentMidi);
        if (block == 0 || block == 8 || block == 39)
            std::cout << "silence fresh " << block
                      << " peak " << freshSilence->outputPeakDb[0].load()
                      << " lim " << freshSilence->limiterReductionDb[0].load()
                      << " " << freshSilence->limiterReductionDb[1].load() << "\n";
    }
    for (int block = 0; block < 20; ++block)
    {
        silent.clear();
        processor.processBlock(silent, silentMidi);
        if (block == 0 || block == 4 || block == 19)
            std::cout << "silence after " << block
                      << " peak " << processor.outputPeakDb[0].load()
                      << " lim " << processor.limiterReductionDb[0].load()
                      << " gain ceiling " << processor.parameters.getRawParameterValue("limiterCeiling")->load() << "\n";
    }

    const juce::String probePreset = "Probe User Preset";
    processor.deleteUserPreset(probePreset);
    if (auto* drive = processor.parameters.getParameter("satDrive"))
        drive->setValueNotifyingHost(drive->convertTo0to1(4.0f));
    const bool presetSaved = processor.saveUserPreset(probePreset);
    const bool presetListed = processor.listUserPresets().contains(probePreset);
    if (auto* drive = processor.parameters.getParameter("satDrive"))
        drive->setValueNotifyingHost(drive->convertTo0to1(0.0f));
    const bool presetLoaded = processor.loadUserPreset(probePreset);
    std::cout << "user preset saved " << (int) presetSaved
              << " listed " << (int) presetListed
              << " loaded " << (int) presetLoaded
              << " drive " << processor.parameters.getRawParameterValue("satDrive")->load() << "\n";
    const bool factoryBlocked = ! processor.saveUserPreset("Reference Neutral");
    processor.deleteUserPreset(probePreset);
    std::cout << "user preset factory blocked " << (int) factoryBlocked
              << " deleted " << (int) ! processor.listUserPresets().contains(probePreset) << "\n";

    auto setDitherParam = [&](const char* id, float value)
    {
        if (auto* parameter = processor.parameters.getParameter(id))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    };
    auto feedDither = [&]()
    {
        juce::AudioBuffer<float> ditherBuffer(2, 512);
        juce::MidiBuffer ditherMidi;
        for (int block = 0; block < 24; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float sample = 0.18f * std::sin(2.0f * juce::MathConstants<float>::pi * 997.0f
                    * (float) (block * 512 + i) / 48000.0f);
                ditherBuffer.setSample(0, i, sample);
                ditherBuffer.setSample(1, i, sample * 0.85f);
            }
            processor.processBlock(ditherBuffer, ditherMidi);
        }
        return ditherBuffer;
    };
    auto gridError = [](const juce::AudioBuffer<float>& ditherBuffer, float scale)
    {
        float worst = 0.0f;
        for (int c = 0; c < ditherBuffer.getNumChannels(); ++c)
            for (int i = 0; i < ditherBuffer.getNumSamples(); ++i)
            {
                const float scaled = ditherBuffer.getSample(c, i) * scale;
                worst = juce::jmax(worst, std::abs(scaled - std::round(scaled)));
            }
        return worst;
    };
    setDitherParam("monitorMode", 0.0f);
    setDitherParam("globalBypass", 0.0f);
    setDitherParam("ditherMode", 0.0f);
    const auto ditherOff = feedDither();
    setDitherParam("ditherMode", 1.0f);
    const auto dither16 = feedDither();
    setDitherParam("ditherMode", 2.0f);
    const auto dither24 = feedDither();
    setDitherParam("ditherMode", 3.0f);
    const auto dither16ns = feedDither();
    setDitherParam("ditherMode", 4.0f);
    const auto dither24ns = feedDither();
    setDitherParam("ditherMode", 1.0f);
    setDitherParam("globalBypass", 1.0f);
    const auto ditherBypass = feedDither();
    setDitherParam("globalBypass", 0.0f);
    setDitherParam("ditherMode", 0.0f);
    std::cout << "dither off grid16 " << gridError(ditherOff, 32768.0f)
              << " on16 " << gridError(dither16, 32768.0f)
              << " on24 " << gridError(dither24, 8388608.0f)
              << " ns16 " << gridError(dither16ns, 32768.0f)
              << " ns24 " << gridError(dither24ns, 8388608.0f)
              << " bypass16 " << gridError(ditherBypass, 32768.0f) << "\n";

    auto feedEngineStereo = [&](float leftAmp, float rightAmp, float hz, int blocks)
    {
        juce::AudioBuffer<float> block(2, 512);
        juce::MidiBuffer blockMidi;
        for (int blockIndex = 0; blockIndex < blocks; ++blockIndex)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (blockIndex * 512 + i) / 48000.0f;
                const float wave = std::sin(2.0f * juce::MathConstants<float>::pi * hz * t);
                block.setSample(0, i, leftAmp * wave);
                block.setSample(1, i, rightAmp * wave);
            }
            processor.processBlock(block, blockMidi);
        }
        return block;
    };
    auto blockRms = [](const juce::AudioBuffer<float>& block)
    {
        double sum = 0.0;
        for (int c = 0; c < block.getNumChannels(); ++c)
            for (int i = 0; i < block.getNumSamples(); ++i)
                sum += (double) block.getSample(c, i) * (double) block.getSample(c, i);
        return (float) std::sqrt(sum / (double) juce::jmax(1, block.getNumChannels() * block.getNumSamples()));
    };

    setParam("globalBypass", 1.0f);
    setParam("monitorMode", 1.0f);
    const auto monoListen = feedEngineStereo(0.4f, -0.1f, 440.0f, 24);
    float monoMismatch = 0.0f;
    for (int i = 0; i < monoListen.getNumSamples(); ++i)
        monoMismatch = juce::jmax(monoMismatch, std::abs(monoListen.getSample(0, i) - monoListen.getSample(1, i)));
    setParam("monitorMode", 2.0f);
    const auto sideListen = feedEngineStereo(0.3f, 0.3f, 440.0f, 24);
    float sidePeak = 0.0f;
    for (int i = 0; i < sideListen.getNumSamples(); ++i)
        sidePeak = juce::jmax(sidePeak, std::abs(sideListen.getSample(0, i)));
    setParam("monitorMode", 5.0f);
    const auto midListen = feedEngineStereo(0.4f, -0.1f, 440.0f, 24);
    float midMismatch = 0.0f;
    float midPeak = 0.0f;
    for (int i = 0; i < midListen.getNumSamples(); ++i)
    {
        midMismatch = juce::jmax(midMismatch, std::abs(midListen.getSample(0, i) - midListen.getSample(1, i)));
        midPeak = juce::jmax(midPeak, std::abs(midListen.getSample(0, i)));
    }
    setParam("monitorMode", 0.0f);
    setParam("globalBypass", 0.0f);

    setParam("eqModuleOn", 1.0f);
    setParam("compOn", 0.0f);
    setParam("satOn", 0.0f);
    setParam("imageOn", 0.0f);
    setParam("clipOn", 0.0f);
    setParam("limiterOn", 0.0f);
    for (int band = 1; band <= 6; ++band)
    {
        setParam("eq" + juce::String(band) + "Gain", 0.0f);
        setParam("eq" + juce::String(band) + "Mode", 0.0f);
        setParam("eq" + juce::String(band) + "On", 1.0f);
    }
    setParam("eq3Freq", 1000.0f);
    setParam("eq3Q", 0.7f);
    setParam("eq3Gain", 6.0f);
    setParam("eq3Mode", 0.0f);
    const float stereoEq = blockRms(feedEngineStereo(0.2f, 0.2f, 1000.0f, 40));
    setParam("eq3Mode", 2.0f);
    const float sideEqMono = blockRms(feedEngineStereo(0.2f, 0.2f, 1000.0f, 40));
    setParam("eq3Gain", 0.0f);
    const float flatMono = blockRms(feedEngineStereo(0.2f, 0.2f, 1000.0f, 40));
    setParam("eq3Gain", 6.0f);
    const float sideEqSide = blockRms(feedEngineStereo(0.2f, -0.2f, 1000.0f, 40));
    setParam("eq3Gain", 0.0f);
    const float flatSide = blockRms(feedEngineStereo(0.2f, -0.2f, 1000.0f, 40));
    setParam("eq3Mode", 0.0f);

    setParam("compOn", 1.0f);
    setParam("compThreshold", -28.0f);
    setParam("compRatio", 8.0f);
    setParam("compAttack", 1.0f);
    setParam("compRelease", 80.0f);
    setParam("compScFreq", 20.0f);
    feedEngineStereo(0.45f, 0.45f, 40.0f, 50);
    const float grOpen = processor.reductionDb.load();
    setParam("compScFreq", 180.0f);
    feedEngineStereo(0.45f, 0.45f, 40.0f, 50);
    const float grFiltered = processor.reductionDb.load();
    setParam("compScFreq", 20.0f);
    setParam("compOn", 1.0f);

    std::cout << "monitor mono mismatch " << monoMismatch
              << " side peak " << sidePeak
              << " mid mismatch " << midMismatch
              << " mid peak " << midPeak << "\n";
    std::cout << "eq stereo " << stereoEq
              << " side-on-mono " << sideEqMono
              << " flat-mono " << flatMono
              << " side-on-side " << sideEqSide
              << " flat-side " << flatSide << "\n";
    std::cout << "sidechain gr open " << grOpen
              << " filtered " << grFiltered << "\n";

    setParam("loudnessTarget", 0.0f);
    setParam("outputLevel", 0.0f);
    setParam("limiterCeiling", -1.0f);
    setParam("monitorMode", 0.0f);
    setParam("globalBypass", 0.0f);
    const auto beforeTarget = feedEngineStereo(0.25f, 0.22f, 440.0f, 30);
    const float peakBefore = beforeTarget.getMagnitude(0, beforeTarget.getNumSamples());
    const float ceilingBefore = processor.parameters.getRawParameterValue("limiterCeiling")->load();
    const float outputBefore = processor.parameters.getRawParameterValue("outputLevel")->load();
    setParam("loudnessTarget", 1.0f);
    const auto afterTarget = feedEngineStereo(0.25f, 0.22f, 440.0f, 80);
    const float peakAfter = afterTarget.getMagnitude(0, afterTarget.getNumSamples());
    const float integrated = processor.outputLufsI.load();
    std::cout << "loudness target " << processor.parameters.getRawParameterValue("loudnessTarget")->load()
              << " integrated " << integrated
              << " delta " << (integrated + 14.0f)
              << " peak delta " << (peakAfter - peakBefore)
              << " ceiling " << processor.parameters.getRawParameterValue("limiterCeiling")->load()
              << " output " << processor.parameters.getRawParameterValue("outputLevel")->load()
              << " unchanged " << (int) (std::abs(ceilingBefore + 1.0f) < 0.001f && std::abs(outputBefore) < 0.001f) << "\n";
    {
        std::unique_ptr<juce::AudioProcessorEditor> targetEditor(processor.createEditor());
        targetEditor->setSize(1100, 670);
        targetEditor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        targetEditor->setVisible(true);
        for (int block = 0; block < 12; ++block)
        {
            feedEngineStereo(0.25f, 0.22f, 440.0f, 1);
            juce::Timer::callPendingTimersSynchronously();
        }
        const auto targetImage = targetEditor->createComponentSnapshot(targetEditor->getLocalBounds(), true, 1.0f);
        juce::File targetOut("C:/safe/Master channel/build/ui-loudness-target.png");
        targetOut.deleteFile();
        juce::FileOutputStream targetStream(targetOut);
        juce::PNGImageFormat targetPng;
        targetPng.writeImageToStream(targetImage, targetStream);
        targetEditor->removeFromDesktop();
        std::cout << "target snapshot " << targetImage.getWidth() << "x" << targetImage.getHeight() << "\n";
    }
    setParam("loudnessTarget", 1.0f);
    setParam("monitorMode", 0.0f);
    processor.editorOpen.store(true);
    feedEngineStereo(0.35f, 0.28f, 440.0f, 120);
    const float stereoShort = processor.outputLufsS.load();
    const float stereoIntegrated = processor.outputLufsI.load();
    const float stereoCorr = processor.outputCorrelation.load();
    const float stereoPeakL = processor.outputPeakDb[0].load();
    const float stereoPeakR = processor.outputPeakDb[1].load();
    float stereoBand = -120.0f;
    for (int band = 0; band < M4NUMasterChannelAudioProcessor::spectrumBandCount; ++band)
        stereoBand = juce::jmax(stereoBand, processor.outputSpectrumDb[(size_t) band].load());
    setParam("monitorMode", 2.0f);
    feedEngineStereo(0.35f, 0.28f, 440.0f, 40);
    const float sideShortEarly = processor.outputLufsS.load();
    const float sideIntegratedEarly = processor.outputLufsI.load();
    feedEngineStereo(0.35f, 0.28f, 440.0f, 200);
    const float sideShort = processor.outputLufsS.load();
    const float sideIntegrated = processor.outputLufsI.load();
    const float sideCorr = processor.outputCorrelation.load();
    const float sidePeakL = processor.outputPeakDb[0].load();
    const float sidePeakR = processor.outputPeakDb[1].load();
    float sideBand = -120.0f;
    for (int band = 0; band < M4NUMasterChannelAudioProcessor::spectrumBandCount; ++band)
        sideBand = juce::jmax(sideBand, processor.outputSpectrumDb[(size_t) band].load());
    std::cout << "monitor stereo S " << stereoShort << " I " << stereoIntegrated
              << " corr " << stereoCorr << " peak " << stereoPeakL << " " << stereoPeakR
              << " spec " << stereoBand << "\n";
    std::cout << "monitor side early S " << sideShortEarly << " I " << sideIntegratedEarly << "\n";
    std::cout << "monitor side S " << sideShort << " I " << sideIntegrated
              << " corr " << sideCorr << " peak " << sidePeakL << " " << sidePeakR
              << " spec " << sideBand << "\n";
    {
        std::unique_ptr<juce::AudioProcessorEditor> sideEditor(processor.createEditor());
        sideEditor->setSize(1100, 670);
        sideEditor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        sideEditor->setVisible(true);
        for (int block = 0; block < 16; ++block)
        {
            feedEngineStereo(0.35f, 0.28f, 440.0f, 1);
            juce::Timer::callPendingTimersSynchronously();
        }
        const auto sideImage = sideEditor->createComponentSnapshot(sideEditor->getLocalBounds(), true, 1.0f);
        juce::File sideOut("C:/safe/Master channel/build/ui-monitor-side.png");
        sideOut.deleteFile();
        juce::FileOutputStream sideStream(sideOut);
        juce::PNGImageFormat sidePng;
        sidePng.writeImageToStream(sideImage, sideStream);
        sideEditor->removeFromDesktop();
    }
    setParam("monitorMode", 0.0f);
    setParam("loudnessTarget", 0.0f);
    setParam("compOn", 0.0f);
    setParam("satOn", 0.0f);
    setParam("imageOn", 0.0f);
    setParam("clipOn", 0.0f);
    setParam("limiterOn", 0.0f);
    setParam("eqModuleOn", 1.0f);
    for (int band = 1; band <= 6; ++band)
    {
        setParam("eq" + juce::String(band) + "Gain", 0.0f);
        setParam("eq" + juce::String(band) + "Mode", 0.0f);
        setParam("eq" + juce::String(band) + "On", 1.0f);
        setParam("eq" + juce::String(band) + "Type", 0.0f);
    }
    setParam("eq1Type", 1.0f);
    setParam("eq1Freq", 120.0f);
    setParam("eq1Gain", 6.0f);
    const float shelfForcedLow = blockRms(feedEngineStereo(0.2f, 0.2f, 40.0f, 40));
    const float shelfForcedHigh = blockRms(feedEngineStereo(0.2f, 0.2f, 4000.0f, 40));
    setParam("eq1Gain", 0.0f);
    setParam("eq1Type", 3.0f);
    setParam("eq1Freq", 1000.0f);
    setParam("eq1Q", 0.7f);
    const float cutLow = blockRms(feedEngineStereo(0.2f, 0.2f, 200.0f, 40));
    const float cutHigh = blockRms(feedEngineStereo(0.2f, 0.2f, 4000.0f, 40));
    setParam("eq1Type", 0.0f);
    setParam("eq3Type", 3.0f);
    setParam("eq3Freq", 1000.0f);
    setParam("eq3Gain", 0.0f);
    const float midBellLow = blockRms(feedEngineStereo(0.2f, 0.2f, 200.0f, 40));
    setParam("eq3Type", 0.0f);
    setParam("eq6Type", 2.0f);
    setParam("eq6Freq", 12000.0f);
    setParam("eq6Gain", 6.0f);
    const float band6ShelfHigh = blockRms(feedEngineStereo(0.2f, 0.2f, 16000.0f, 40));
    setParam("eq6Gain", 0.0f);
    setParam("eq6Type", 4.0f);
    setParam("eq6Q", 0.7f);
    const float highCutLow = blockRms(feedEngineStereo(0.2f, 0.2f, 2000.0f, 40));
    const float highCutHigh = blockRms(feedEngineStereo(0.2f, 0.2f, 18000.0f, 40));
    std::cout << "eq band1 low shelf 40Hz " << shelfForcedLow << " 4kHz " << shelfForcedHigh
              << " low cut 200Hz " << cutLow << " 4kHz " << cutHigh
              << " band3 forced bell " << midBellLow
              << " band6 high shelf 16kHz " << band6ShelfHigh
              << " high cut 2kHz " << highCutLow << " 18kHz " << highCutHigh << "\n";
    setParam("eq6Type", 0.0f);
    {
        for (int band = 1; band <= 6; ++band)
        {
            setParam("eq" + juce::String(band) + "Gain", 0.0f);
            setParam("eq" + juce::String(band) + "Type", 0.0f);
            setParam("eq" + juce::String(band) + "On", 1.0f);
        }
        setParam("eqModuleOn", 1.0f);
        setParam("compOn", 0.0f);
        setParam("satOn", 0.0f);
        setParam("imageOn", 0.0f);
        setParam("clipOn", 0.0f);
        setParam("limiterOn", 0.0f);
        setParam("eq3Freq", 1000.0f);
        setParam("eq3Gain", 6.0f);
        setParam("eq3Q", 0.7f);
        const float measured = blockRms(feedEngineStereo(0.1f, 0.1f, 1000.0f, 48));
        setParam("eqModuleOn", 0.0f);
        const float flat = blockRms(feedEngineStereo(0.1f, 0.1f, 1000.0f, 48));
        const auto coeffs = EqResponse::makeBand(0, 48000.0, 1000.0, 0.7, 6.0);
        const float curveDb = (float) EqResponse::magnitudeDb(coeffs, 1000.0, 48000.0);
        const float audioDb = juce::Decibels::gainToDecibels(measured / juce::jmax(1.0e-9f, flat));
        std::cout << "eq curve 1k " << curveDb << " audio " << audioDb
                  << " delta " << (audioDb - curveDb) << "\n";
        setParam("eqModuleOn", 1.0f);
        setParam("eq3Gain", 0.0f);
    }
    {
        setParam("eq1Type", 3.0f);
        setParam("eq1Freq", 80.0f);
        setParam("eq6Type", 4.0f);
        setParam("eq6Freq", 16000.0f);
        std::unique_ptr<juce::AudioProcessorEditor> typeEditor(processor.createEditor());
        typeEditor->setSize(1100, 670);
        typeEditor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        typeEditor->setVisible(true);
        for (int block = 0; block < 8; ++block)
        {
            feedEngineStereo(0.2f, 0.2f, 80.0f, 1);
            juce::Timer::callPendingTimersSynchronously();
        }
        const auto typeImage = typeEditor->createComponentSnapshot(typeEditor->getLocalBounds(), true, 1.0f);
        juce::File typeOut("C:/safe/Master channel/build/ui-eq-type.png");
        typeOut.deleteFile();
        juce::FileOutputStream typeStream(typeOut);
        juce::PNGImageFormat typePng;
        typePng.writeImageToStream(typeImage, typeStream);

        juce::Component* graph = nullptr;
        std::function<void(juce::Component*)> findGraph = [&](juce::Component* root)
        {
            for (int i = 0; i < root->getNumChildComponents(); ++i)
            {
                auto* child = root->getChildComponent(i);
                if (child->getWidth() > 600 && child->getHeight() > 140 && child->getHeight() < 460)
                    graph = child;
                findGraph(child);
            }
        };
        findGraph(typeEditor.get());

        auto paramValue = [&](const juce::String& id)
        {
            if (auto* parameter = processor.parameters.getParameter(id))
                return parameter->convertFrom0to1(parameter->getValue());
            return 0.0f;
        };
        auto nodePoint = [&](float hz, float db)
        {
            auto plot = graph->getLocalBounds().toFloat();
            plot.removeFromLeft(28.0f);
            plot.removeFromRight(26.0f);
            plot.removeFromTop(14.0f);
            plot.removeFromBottom(16.0f);
            const float proportion = std::log(hz / 20.0f) / std::log(1000.0f);
            const float x = plot.getX() + juce::jlimit(0.0f, 1.0f, proportion) * plot.getWidth();
            const float mid = plot.getCentreY();
            const float half = plot.getHeight() * 0.5f;
            const float y = db >= 0.0f ? mid - (db / 18.0f) * half : mid + (db / -36.0f) * half;
            return juce::Point<float> { x, y };
        };
        auto dragNode = [&](juce::Point<float> start, juce::Point<float> end)
        {
            auto source = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            const auto mods = juce::ModifierKeys::leftButtonModifier;
            graph->mouseDown(juce::MouseEvent(source, start, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                graph, graph, now, start, now, 1, false));
            graph->mouseDrag(juce::MouseEvent(source, end, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                graph, graph, now, start, now, 1, true));
            graph->mouseUp(juce::MouseEvent(source, end, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                graph, graph, now, start, now, 1, true));
        };

        if (graph != nullptr)
        {
            for (int band = 1; band <= 6; ++band)
                setParam("eq" + juce::String(band) + "Gain", 0.0f);
            setParam("eq1Q", 0.7f);
            setParam("eq1Freq", 80.0f);
            const auto lowNode = nodePoint(80.0f, -3.1f);
            dragNode(lowNode, lowNode.translated(0.0f, -36.0f));
            const float lowCutQUp = paramValue("eq1Q");
            setParam("eq1Q", 0.7f);
            setParam("eq1Freq", 80.0f);
            dragNode(lowNode, lowNode.translated(40.0f, 0.0f));
            const float lowCutFreqRight = paramValue("eq1Freq");

            setParam("eq2Gain", 0.0f);
            setParam("eq2Freq", 250.0f);
            const auto bellNode = nodePoint(250.0f, 0.0f);
            dragNode(bellNode, bellNode.translated(0.0f, -36.0f));
            const float bellGainUp = paramValue("eq2Gain");
            setParam("eq2Gain", 0.0f);
            setParam("eq2Freq", 250.0f);
            dragNode(bellNode, bellNode.translated(40.0f, 0.0f));
            const float bellFreqRight = paramValue("eq2Freq");

            setParam("eq6Q", 0.7f);
            setParam("eq6Freq", 16000.0f);
            const auto highNode = nodePoint(16000.0f, -3.1f);
            dragNode(highNode, highNode.translated(0.0f, -36.0f));
            const float highCutQUp = paramValue("eq6Q");
            setParam("eq6Q", 0.7f);
            setParam("eq6Freq", 16000.0f);
            dragNode(highNode, highNode.translated(40.0f, 0.0f));
            const float highCutFreqRight = paramValue("eq6Freq");

            std::cout << "eq drag graph " << graph->getWidth() << "x" << graph->getHeight()
                      << " lowcut Q up " << lowCutQUp << " freq right " << lowCutFreqRight
                      << " bell gain up " << bellGainUp << " freq right " << bellFreqRight
                      << " highcut Q up " << highCutQUp << " freq right " << highCutFreqRight << "\n";
            setParam("eq2Type", 0.0f);
            setParam("eq2Freq", 250.0f);
            setParam("eq2Gain", 0.0f);
            setParam("eq2Q", 0.7f);
            const auto wheelNode = nodePoint(250.0f, 0.0f);
            auto source = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            graph->mouseWheelMove(juce::MouseEvent(source, wheelNode, juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                graph, graph, now, wheelNode, now, 1, false), juce::MouseWheelDetails { 0.0f, 1.0f, false, false, false });
            const float wheelQ = paramValue("eq2Q");
            setParam("eq2Gain", 3.0f);
            const auto resetNode = nodePoint(250.0f, 3.0f);
            graph->mouseDoubleClick(juce::MouseEvent(source, resetNode, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                graph, graph, now, resetNode, now, 2, false));
            std::cout << "eq wheel Q " << wheelQ << " doubleclick gain " << paramValue("eq2Gain")
                      << " freq " << paramValue("eq2Freq") << " q " << paramValue("eq2Q") << "\n";
        }
        else
            std::cout << "eq drag graph missing\n";

        typeEditor->removeFromDesktop();
    }
    {
        setParam("eq1Type", 1.0f);
        setParam("eq1Freq", 120.0f);
        setParam("eq1Gain", 6.0f);
        setParam("eq6Type", 2.0f);
        setParam("eq6Freq", 8000.0f);
        setParam("eq6Gain", 4.0f);
        std::unique_ptr<juce::AudioProcessorEditor> shelfEditor(processor.createEditor());
        shelfEditor->setSize(1100, 670);
        shelfEditor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        shelfEditor->setVisible(true);
        for (int block = 0; block < 8; ++block)
        {
            feedEngineStereo(0.2f, 0.2f, 80.0f, 1);
            juce::Timer::callPendingTimersSynchronously();
        }
        const auto shelfImage = shelfEditor->createComponentSnapshot(shelfEditor->getLocalBounds(), true, 1.0f);
        juce::File shelfOut("C:/safe/Master channel/build/ui-eq-shelf.png");
        shelfOut.deleteFile();
        juce::FileOutputStream shelfStream(shelfOut);
        juce::PNGImageFormat shelfPng;
        shelfPng.writeImageToStream(shelfImage, shelfStream);
        shelfEditor->removeFromDesktop();
        std::cout << "eq shelf snapshot " << shelfImage.getWidth() << "x" << shelfImage.getHeight() << "\n";
        setParam("eq1Type", 0.0f);
        setParam("eq1Gain", 0.0f);
        setParam("eq6Type", 0.0f);
        setParam("eq6Gain", 0.0f);
    }
    {
        setParam("eq1Type", 0.0f);
        setParam("eq6Type", 0.0f);
        setParam("eq1Freq", 60.0f);
        setParam("eq1Gain", 3.0f);
        setParam("eq2Freq", 250.0f);
        setParam("eq2Gain", -2.5f);
        setParam("eq4Freq", 3500.0f);
        setParam("eq4Gain", 2.0f);
        setParam("eq6Freq", 12000.0f);
        setParam("eq6Gain", 1.5f);
        std::unique_ptr<juce::AudioProcessorEditor> peakEditor(processor.createEditor());
        peakEditor->setSize(1100, 670);
        peakEditor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        peakEditor->setVisible(true);
        for (int block = 0; block < 8; ++block)
        {
            feedEngineStereo(0.2f, 0.2f, 80.0f, 1);
            juce::Timer::callPendingTimersSynchronously();
        }
        const auto peakImage = peakEditor->createComponentSnapshot(peakEditor->getLocalBounds(), true, 1.0f);
        juce::File peakOut("C:/safe/Master channel/build/ui-eq-peaks.png");
        peakOut.deleteFile();
        juce::FileOutputStream peakStream(peakOut);
        juce::PNGImageFormat peakPng;
        peakPng.writeImageToStream(peakImage, peakStream);
        peakEditor->removeFromDesktop();
    }
    {
        setParam("eq1Gain", 0.5f);
        setParam("eq2Gain", -0.8f);
        setParam("eq4Gain", 0.5f);
        setParam("eq6Gain", 0.5f);
        std::unique_ptr<juce::AudioProcessorEditor> masterEditor(processor.createEditor());
        masterEditor->setSize(1100, 670);
        masterEditor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        masterEditor->setVisible(true);
        for (int block = 0; block < 8; ++block)
        {
            feedEngineStereo(0.2f, 0.2f, 80.0f, 1);
            juce::Timer::callPendingTimersSynchronously();
        }
        const auto masterImage = masterEditor->createComponentSnapshot(masterEditor->getLocalBounds(), true, 1.0f);
        juce::File masterOut("C:/safe/Master channel/build/ui-eq-master-peaks.png");
        masterOut.deleteFile();
        juce::FileOutputStream masterStream(masterOut);
        juce::PNGImageFormat masterPng;
        masterPng.writeImageToStream(masterImage, masterStream);
        masterEditor->removeFromDesktop();
    }
    {
        juce::File referenceFile("C:/safe/Master channel/build/reference-probe.wav");
        referenceFile.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::FileOutputStream> referenceStream(referenceFile.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(referenceStream.get(), 48000.0, 2, 24, {}, 0));
        if (writer != nullptr)
        {
            referenceStream.release();
            juce::AudioBuffer<float> referenceAudio(2, 48000);
            for (int i = 0; i < referenceAudio.getNumSamples(); ++i)
            {
                const float t = (float) i / 48000.0f;
                const float sample = 0.22f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t)
                    + 0.16f * std::sin(2.0f * juce::MathConstants<float>::pi * 4000.0f * t);
                referenceAudio.setSample(0, i, sample);
                referenceAudio.setSample(1, i, sample);
            }
            writer->writeFromAudioSampleBuffer(referenceAudio, 0, referenceAudio.getNumSamples());
        }
        writer.reset();
        const bool loaded = processor.loadReferenceFile(referenceFile);
        auto bandNear = [](float hz)
        {
            const float proportion = std::log(hz / 20.0f) / std::log(1000.0f);
            return juce::jlimit(0, M4NUMasterChannelAudioProcessor::spectrumBandCount - 1,
                (int) std::floor(proportion * (float) M4NUMasterChannelAudioProcessor::spectrumBandCount));
        };
        const int band1k = bandNear(1000.0f);
        const int band4k = bandNear(4000.0f);
        const int band200 = bandNear(200.0f);
        float peak1k = -72.0f, peak4k = -72.0f, peak200 = -72.0f;
        for (int band = juce::jmax(0, band1k - 1); band <= juce::jmin(M4NUMasterChannelAudioProcessor::spectrumBandCount - 1, band1k + 1); ++band)
            peak1k = juce::jmax(peak1k, processor.referenceSpectrumDb[(size_t) band].load());
        for (int band = juce::jmax(0, band4k - 1); band <= juce::jmin(M4NUMasterChannelAudioProcessor::spectrumBandCount - 1, band4k + 1); ++band)
            peak4k = juce::jmax(peak4k, processor.referenceSpectrumDb[(size_t) band].load());
        for (int band = juce::jmax(0, band200 - 1); band <= juce::jmin(M4NUMasterChannelAudioProcessor::spectrumBandCount - 1, band200 + 1); ++band)
            peak200 = juce::jmax(peak200, processor.referenceSpectrumDb[(size_t) band].load());

        setParam("eq1Type", 0.0f);
        setParam("eq6Type", 0.0f);
        setParam("eq1Gain", 0.5f);
        setParam("eq2Gain", -0.8f);
        setParam("eq4Gain", 0.5f);
        setParam("eq6Gain", 0.5f);
        setParam("compOn", 1.0f);
        setParam("compThreshold", -18.0f);
        setParam("compRatio", 4.0f);
        setParam("limiterOn", 1.0f);
        setParam("limiterCeiling", 0.0f);
        for (int block = 0; block < 50; ++block)
            feedEngineStereo(0.85f, 0.85f, 110.0f, 1);
        setParam("compOn", 0.0f);
        setParam("limiterCeiling", -12.0f);
        for (int block = 0; block < 50; ++block)
            feedEngineStereo(0.85f, 0.85f, 110.0f, 1);

        float compPeak = 0.0f, limiterPeak = 0.0f, loudMin = 0.0f, loudMax = -70.0f;
        const int filled = processor.historyFilled();
        for (int index = 0; index < filled; ++index)
        {
            compPeak = juce::jmax(compPeak, processor.historyComp(index));
            limiterPeak = juce::jmax(limiterPeak, processor.historyLimiter(index));
            loudMin = juce::jmin(loudMin, processor.historyLoudness(index));
            loudMax = juce::jmax(loudMax, processor.historyLoudness(index));
        }
        std::cout << "reference loaded " << (loaded ? 1 : 0)
                  << " 1k " << peak1k << " 4k " << peak4k << " 200 " << peak200
                  << " history " << filled
                  << " comp " << compPeak << " lim " << limiterPeak
                  << " lufs " << loudMin << " " << loudMax << "\n";

        std::unique_ptr<juce::AudioProcessorEditor> historyEditor(processor.createEditor());
        historyEditor->setSize(1100, 670);
        historyEditor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        historyEditor->setVisible(true);
        for (int block = 0; block < 12; ++block)
        {
            feedEngineStereo(0.85f, 0.85f, 110.0f, 1);
            juce::Timer::callPendingTimersSynchronously();
        }
        const auto historyImage = historyEditor->createComponentSnapshot(historyEditor->getLocalBounds(), true, 1.0f);
        juce::File historyOut("C:/safe/Master channel/build/ui-history-probe.png");
        historyOut.deleteFile();
        juce::FileOutputStream historyStream(historyOut);
        juce::PNGImageFormat historyPng;
        historyPng.writeImageToStream(historyImage, historyStream);
        historyEditor->removeFromDesktop();
        processor.clearReference();
    }
    {
        setParam("globalBypass", 1.0f);
        setParam("monitorMode", 0.0f);
        setParam("ditherMode", 0.0f);
        const int latency = processor.getLatencySamples();
        std::vector<float> nullIn, nullOut;
        nullIn.reserve(512 * 40);
        nullOut.reserve(512 * 40);
        for (int block = 0; block < 40; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 997.0f * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample * 0.8f);
                nullIn.push_back(sample);
            }
            processor.processBlock(buffer, midi);
            for (int i = 0; i < 512; ++i)
                nullOut.push_back(buffer.getSample(0, i));
        }
        float nullError = 0.0f;
        const int nullStart = latency + 512;
        for (int i = nullStart; i < (int) nullOut.size(); ++i)
            nullError = juce::jmax(nullError, std::abs(nullOut[(size_t) i] - nullIn[(size_t) (i - latency)]));
        std::cout << "null latency " << latency
                  << " error " << nullError
                  << " db " << juce::Decibels::gainToDecibels(juce::jmax(1.0e-12f, nullError)) << "\n";

        setParam("globalBypass", 0.0f);
        setParam("eqModuleOn", 0.0f);
        setParam("compOn", 0.0f);
        setParam("satOn", 1.0f);
        setParam("satDrive", 12.0f);
        setParam("satMix", 100.0f);
        setParam("imageOn", 0.0f);
        setParam("clipOn", 0.0f);
        setParam("limiterOn", 0.0f);
        setParam("outputLevel", 0.0f);
        constexpr int aliasSize = 4096;
        std::vector<float> aliasBlock((size_t) aliasSize, 0.0f);
        int aliasWrite = 0;
        for (int block = 0; block < 48; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = 0.45f * std::sin(2.0f * juce::MathConstants<float>::pi * 15000.0f * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
            if (block >= 40)
            {
                for (int i = 0; i < 512 && aliasWrite < aliasSize; ++i)
                    aliasBlock[(size_t) aliasWrite++] = buffer.getSample(0, i);
            }
        }
        auto binMag = [&](float hz)
        {
            double re = 0.0, im = 0.0;
            for (int i = 0; i < aliasSize; ++i)
            {
                const double window = 0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * (double) i / (double) (aliasSize - 1));
                const double phase = 2.0 * juce::MathConstants<double>::pi * (double) hz * (double) i / 48000.0;
                re += (double) aliasBlock[(size_t) i] * window * std::cos(phase);
                im -= (double) aliasBlock[(size_t) i] * window * std::sin(phase);
            }
            return (float) std::sqrt(re * re + im * im);
        };
        const float fundamental = binMag(15000.0f);
        const float aliasBin = binMag(3000.0f);
        const float aliasDb = juce::Decibels::gainToDecibels(aliasBin / juce::jmax(1.0e-12f, fundamental));
        std::cout << "alias 15k fund " << fundamental
                  << " 3k " << aliasBin
                  << " rel " << aliasDb << " dB\n";

        setParam("satOn", 0.0f);
        setParam("satMix", 0.0f);
        setParam("globalBypass", 1.0f);
        setParam("limiterOn", 1.0f);
        float refSamplePeak = 0.0f;
        for (int block = 0; block < 40; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = 0.5f * std::sin(2.0f * juce::MathConstants<float>::pi * 12000.0f * t
                    + juce::MathConstants<float>::pi * 0.25f);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
            if (block >= 16)
                refSamplePeak = juce::jmax(refSamplePeak, buffer.getMagnitude(0, 512));
        }
        const float refTruePeak = processor.outputTruePeakDb.load();
        const float refSampleDb = juce::Decibels::gainToDecibels(refSamplePeak);
        std::cout << "tp ref sample " << refSampleDb
                  << " dBTP " << refTruePeak
                  << " expect sample " << juce::Decibels::gainToDecibels(0.5f / std::sqrt(2.0f))
                  << " expect tp " << juce::Decibels::gainToDecibels(0.5f)
                  << " isp " << (refTruePeak - refSampleDb) << "\n";

        setParam("globalBypass", 0.0f);
        setParam("limiterOn", 1.0f);
        setParam("limiterCeiling", -1.0f);
        setParam("outputLevel", 6.0f);
        setParam("ditherMode", 1.0f);
        setParam("clipOn", 1.0f);
        float ditherCeilPeak = 0.0f;
        float ditherGrid = 0.0f;
        for (int block = 0; block < 60; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = 0.9f * std::sin(2.0f * juce::MathConstants<float>::pi * 997.0f * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
            if (block >= 30)
            {
                ditherCeilPeak = juce::jmax(ditherCeilPeak, buffer.getMagnitude(0, 512));
                for (int i = 0; i < 512; ++i)
                {
                    const float scaled = buffer.getSample(0, i) * 32768.0f;
                    ditherGrid = juce::jmax(ditherGrid, std::abs(scaled - std::round(scaled)));
                }
            }
        }
        const float ceilingLin = juce::Decibels::decibelsToGain(-1.0f);
        std::cout << "dither ceiling peak " << juce::Decibels::gainToDecibels(ditherCeilPeak)
                  << " over " << (ditherCeilPeak - ceilingLin)
                  << " grid " << ditherGrid
                  << " dBTP " << processor.outputTruePeakDb.load() << "\n";
        setParam("ditherMode", 0.0f);
        setParam("outputLevel", 0.0f);

        juce::MemoryBlock session;
        processor.getStateInformation(session);
        int savedVersion = -1;
        if (auto xml = juce::AudioProcessor::getXmlFromBinary(session.getData(), (int) session.getSize()))
            savedVersion = xml->getIntAttribute("engineVersion", -1);
        processor.setStateInformation(session.getData(), (int) session.getSize());
        const int loadedVersion = processor.loadedEngineVersion();
        if (auto xml = juce::AudioProcessor::getXmlFromBinary(session.getData(), (int) session.getSize()))
        {
            xml->removeAttribute("engineVersion");
            juce::MemoryBlock legacy;
            juce::AudioProcessor::copyXmlToBinary(*xml, legacy);
            processor.setStateInformation(legacy.getData(), (int) legacy.getSize());
        }
        std::cout << "session version saved " << savedVersion
                  << " loaded " << loadedVersion
                  << " legacy " << processor.loadedEngineVersion() << "\n";
        processor.setStateInformation(session.getData(), (int) session.getSize());

        if (auto xml = juce::AudioProcessor::getXmlFromBinary(session.getData(), (int) session.getSize()))
        {
            xml->setAttribute("engineVersion", 2);
            juce::MemoryBlock frozen;
            juce::AudioProcessor::copyXmlToBinary(*xml, frozen);
            processor.setStateInformation(frozen.getData(), (int) frozen.getSize());
        }
        setParam("globalBypass", 0.0f);
        setParam("eqModuleOn", 0.0f);
        setParam("compOn", 0.0f);
        setParam("imageOn", 0.0f);
        setParam("clipOn", 0.0f);
        setParam("limiterOn", 0.0f);
        setParam("satOn", 1.0f);
        setParam("satDrive", 12.0f);
        setParam("satMix", 100.0f);
        auto frozenAlias = [&](int mode)
        {
            setParam("satType", (float) mode);
            constexpr int aliasSize = 4096;
            std::vector<float> aliasBlock((size_t) aliasSize, 0.0f);
            int aliasWrite = 0;
            for (int block = 0; block < 48; ++block)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float t = (float) (block * 512 + i) / 48000.0f;
                    const float sample = 0.45f * std::sin(2.0f * juce::MathConstants<float>::pi * 15000.0f * t);
                    buffer.setSample(0, i, sample);
                    buffer.setSample(1, i, sample);
                }
                processor.processBlock(buffer, midi);
                if (block >= 40)
                    for (int i = 0; i < 512 && aliasWrite < aliasSize; ++i)
                        aliasBlock[(size_t) aliasWrite++] = buffer.getSample(0, i);
            }
            auto binMag = [&](float hz)
            {
                double re = 0.0, im = 0.0;
                for (int i = 0; i < aliasSize; ++i)
                {
                    const double window = 0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * (double) i / (double) (aliasSize - 1));
                    const double phase = 2.0 * juce::MathConstants<double>::pi * (double) hz * (double) i / 48000.0;
                    re += (double) aliasBlock[(size_t) i] * window * std::cos(phase);
                    im -= (double) aliasBlock[(size_t) i] * window * std::sin(phase);
                }
                return (float) std::sqrt(re * re + im * im);
            };
            return juce::Decibels::gainToDecibels(binMag(3000.0f) / juce::jmax(1.0e-12f, binMag(15000.0f)));
        };
        const float frozenTape = frozenAlias(1);
        const float frozenTransistor = frozenAlias(2);
        juce::MemoryBlock frozenSaved;
        processor.getStateInformation(frozenSaved);
        int frozenSavedVersion = -1;
        if (auto xml = juce::AudioProcessor::getXmlFromBinary(frozenSaved.getData(), (int) frozenSaved.getSize()))
            frozenSavedVersion = xml->getIntAttribute("engineVersion", -1);
        std::cout << "frozen version " << processor.loadedEngineVersion()
                  << " dsp " << processor.dspEngineVersion()
                  << " tape " << frozenTape
                  << " transistor " << frozenTransistor
                  << " saved " << frozenSavedVersion << "\n";
        processor.setStateInformation(session.getData(), (int) session.getSize());
    }
    {
        auto sincPeakAt = [](const std::vector<float>& samples, int radius)
        {
            float peak = 0.0f;
            constexpr int factor = 16;
            for (int i = radius; i < (int) samples.size() - radius; ++i)
            {
                peak = juce::jmax(peak, std::abs(samples[(size_t) i]));
                for (int k = 1; k < factor; ++k)
                {
                    const float frac = (float) k / (float) factor;
                    float interpolated = 0.0f;
                    for (int tap = -radius + 1; tap <= radius; ++tap)
                    {
                        const float x = frac - (float) tap;
                        const float window = 0.5f + 0.5f * std::cos(juce::MathConstants<float>::pi * x / (float) radius);
                        const float sinc = std::abs(x) < 1.0e-6f ? 1.0f
                            : std::sin(juce::MathConstants<float>::pi * x) / (juce::MathConstants<float>::pi * x);
                        interpolated += samples[(size_t) (i + tap)] * sinc * window;
                    }
                    peak = juce::jmax(peak, std::abs(interpolated));
                }
            }
            return peak;
        };
        auto sincPeak = [&](const std::vector<float>& samples)
        {
            return sincPeakAt(samples, 12);
        };

        setParam("globalBypass", 1.0f);
        setParam("ditherMode", 0.0f);
        setParam("monitorMode", 0.0f);
        std::vector<float> ispOut;
        ispOut.reserve(512 * 24);
        for (int block = 0; block < 24; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = 0.5f * std::sin(2.0f * juce::MathConstants<float>::pi * 12000.0f * t
                    + juce::MathConstants<float>::pi * 0.25f);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
            if (block >= 8)
                for (int i = 0; i < 512; ++i)
                    ispOut.push_back(buffer.getSample(0, i));
        }
        std::cout << "sinc tp bypass " << juce::Decibels::gainToDecibels(sincPeak(ispOut))
                  << " meter " << processor.outputTruePeakDb.load() << "\n";

        setParam("globalBypass", 1.0f);
        std::vector<float> twoToneBypass;
        float twoToneMeter = -100.0f;
        for (int block = 0; block < 24; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = 0.7f * std::sin(2.0f * juce::MathConstants<float>::pi * 997.0f * t)
                    + 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 6500.0f * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
            twoToneMeter = juce::jmax(twoToneMeter, processor.outputTruePeakDb.load());
            if (block >= 8)
                for (int i = 0; i < 512; ++i)
                    twoToneBypass.push_back(buffer.getSample(0, i));
        }
        std::cout << "sinc tp two-tone bypass " << juce::Decibels::gainToDecibels(sincPeak(twoToneBypass))
                  << " long " << juce::Decibels::gainToDecibels(sincPeakAt(twoToneBypass, 64))
                  << " meter max " << twoToneMeter << "\n";

        setParam("globalBypass", 0.0f);
        setParam("eqModuleOn", 0.0f);
        setParam("compOn", 0.0f);
        setParam("imageOn", 0.0f);
        setParam("clipOn", 0.0f);
        setParam("limiterOn", 0.0f);
        setParam("satOn", 1.0f);
        setParam("satDrive", 12.0f);
        setParam("satMix", 100.0f);
        for (int mode = 0; mode < 3; ++mode)
        {
            setParam("satType", (float) mode);
            constexpr int aliasSize = 4096;
            std::vector<float> aliasBlock((size_t) aliasSize, 0.0f);
            int aliasWrite = 0;
            for (int block = 0; block < 48; ++block)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float t = (float) (block * 512 + i) / 48000.0f;
                    const float sample = 0.45f * std::sin(2.0f * juce::MathConstants<float>::pi * 15000.0f * t);
                    buffer.setSample(0, i, sample);
                    buffer.setSample(1, i, sample);
                }
                processor.processBlock(buffer, midi);
                if (block >= 40)
                    for (int i = 0; i < 512 && aliasWrite < aliasSize; ++i)
                        aliasBlock[(size_t) aliasWrite++] = buffer.getSample(0, i);
            }
            auto binMag = [&](float hz)
            {
                double re = 0.0, im = 0.0;
                for (int i = 0; i < aliasSize; ++i)
                {
                    const double window = 0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * (double) i / (double) (aliasSize - 1));
                    const double phase = 2.0 * juce::MathConstants<double>::pi * (double) hz * (double) i / 48000.0;
                    re += (double) aliasBlock[(size_t) i] * window * std::cos(phase);
                    im -= (double) aliasBlock[(size_t) i] * window * std::sin(phase);
                }
                return (float) std::sqrt(re * re + im * im);
            };
            const float fundamental = binMag(15000.0f);
            const float aliasBin = binMag(3000.0f);
            std::cout << "alias mode " << mode
                      << " rel " << juce::Decibels::gainToDecibels(aliasBin / juce::jmax(1.0e-12f, fundamental))
                      << " dB\n";
        }

        setParam("satOn", 0.0f);
        setParam("satMix", 0.0f);
        setParam("clipOn", 1.0f);
        setParam("limiterOn", 1.0f);
        setParam("limiterCeiling", -1.0f);
        setParam("outputLevel", 8.0f);
        setParam("ditherMode", 0.0f);
        std::vector<float> limited;
        limited.reserve(512 * 40);
        float limitedSample = 0.0f;
        float limitedMeter = -100.0f;
        for (int block = 0; block < 40; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = 0.7f * std::sin(2.0f * juce::MathConstants<float>::pi * 997.0f * t)
                    + 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 6500.0f * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
            if (block >= 16)
                limitedMeter = juce::jmax(limitedMeter, processor.outputTruePeakDb.load());
            if (block >= 16)
            {
                limitedSample = juce::jmax(limitedSample, buffer.getMagnitude(0, 512));
                for (int i = 0; i < 512; ++i)
                    limited.push_back(buffer.getSample(0, i));
            }
        }
        std::cout << "limited sample " << juce::Decibels::gainToDecibels(limitedSample)
                  << " sinc tp " << juce::Decibels::gainToDecibels(sincPeak(limited))
                  << " long " << juce::Decibels::gainToDecibels(sincPeakAt(limited, 64))
                  << " meter steady " << limitedMeter
                  << " meter last " << processor.outputTruePeakDb.load()
                  << " ceiling -1\n";
        setParam("clipOn", 0.0f);
        std::vector<float> limitedNoClip;
        float noClipSample = 0.0f;
        float noClipMeter = -100.0f;
        for (int block = 0; block < 40; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = 0.7f * std::sin(2.0f * juce::MathConstants<float>::pi * 997.0f * t)
                    + 0.25f * std::sin(2.0f * juce::MathConstants<float>::pi * 6500.0f * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
            if (block >= 16)
                noClipMeter = juce::jmax(noClipMeter, processor.outputTruePeakDb.load());
            if (block >= 16)
            {
                noClipSample = juce::jmax(noClipSample, buffer.getMagnitude(0, 512));
                for (int i = 0; i < 512; ++i)
                    limitedNoClip.push_back(buffer.getSample(0, i));
            }
        }
        std::cout << "limited noclip sample " << juce::Decibels::gainToDecibels(noClipSample)
                  << " sinc tp " << juce::Decibels::gainToDecibels(sincPeak(limitedNoClip))
                  << " long " << juce::Decibels::gainToDecibels(sincPeakAt(limitedNoClip, 64))
                  << " meter steady " << noClipMeter
                  << " meter last " << processor.outputTruePeakDb.load()
                  << " ceiling -1\n";
        setParam("outputLevel", 0.0f);
        setParam("clipOn", 1.0f);
    }
    {
        processor.prepareToPlay(48000.0, 512);
        setParam("globalBypass", 1.0f);
        auto feedTone = [&](float amplitude, int blocks)
        {
            for (int block = 0; block < blocks; ++block)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float t = (float) (block * 512 + i) / 48000.0f;
                    const float sample = amplitude * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t);
                    buffer.setSample(0, i, sample);
                    buffer.setSample(1, i, sample);
                }
                processor.processBlock(buffer, midi);
            }
        };
        feedTone(0.2f, 800);
        const float steadyLra = processor.outputLra.load();
        const float steadyS = processor.outputLufsS.load();
        feedTone(0.1f, 800);
        std::cout << "lra steady " << steadyLra
                  << " after step " << processor.outputLra.load()
                  << " short " << steadyS << " -> " << processor.outputLufsS.load() << "\n";

        juce::AudioBuffer<float> wide(2, 9000);
        for (int i = 0; i < 9000; ++i)
        {
            wide.setSample(0, i, 0.1f);
            wide.setSample(1, i, 0.1f);
        }
        processor.processBlock(wide, midi);
        std::cout << "wide block peak " << wide.getMagnitude(0, 9000)
                  << " latency " << processor.getLatencySamples() << "\n";
    }

    processor.editorOpen.store(true);
    auto setProbe = [&](const juce::String& id, float value)
    {
        if (auto* parameter = processor.parameters.getParameter(id))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    };
    setProbe("globalBypass", 0.0f);
    setProbe("compareMatch", 0.0f);
    setProbe("compareDelta", 0.0f);
    setProbe("eqModuleOn", 1.0f);
    for (int band = 1; band <= 6; ++band)
    {
        setProbe("eq" + juce::String(band) + "On", 1.0f);
        setProbe("eq" + juce::String(band) + "Gain", 0.0f);
        setProbe("eq" + juce::String(band) + "Type", 0.0f);
    }
    setProbe("eq3Gain", 12.0f);
    setProbe("eq3Freq", 1000.0f);
    setProbe("eq3Q", 0.7f);
    setProbe("compOn", 0.0f);
    setProbe("satOn", 0.0f);
    setProbe("imageOn", 0.0f);
    setProbe("limiterOn", 0.0f);
    setProbe("clipOn", 0.0f);
    setProbe("inputGain", 0.0f);
    setProbe("outputLevel", 0.0f);
    for (int block = 0; block < 80; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float sample = 0.2f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
        }
        processor.processBlock(buffer, midi);
    }
    int peakBandIn = 0, peakBandOut = 0;
    float peakInDb = -72.0f, peakOutDb = -72.0f, maxDiff = 0.0f, sumDiff = 0.0f;
    for (int band = 0; band < M4NUMasterChannelAudioProcessor::spectrumBandCount; ++band)
    {
        const float in = processor.spectrumDb[(size_t) band].load();
        const float out = processor.outputSpectrumDb[(size_t) band].load();
        if (in > peakInDb) { peakInDb = in; peakBandIn = band; }
        if (out > peakOutDb) { peakOutDb = out; peakBandOut = band; }
        const float diff = std::abs(out - in);
        maxDiff = juce::jmax(maxDiff, diff);
        sumDiff += diff;
    }
    const float hzIn = 20.0f * std::pow(1000.0f, ((float) peakBandIn + 0.5f) / 192.0f);
    const float hzOut = 20.0f * std::pow(1000.0f, ((float) peakBandOut + 0.5f) / 192.0f);
    std::cout << "analyzer split peakIn " << peakInDb << " @" << hzIn
              << " peakOut " << peakOutDb << " @" << hzOut
              << " maxDiff " << maxDiff
              << " meanDiff " << (sumDiff / 192.0f)
              << " eq3Gain " << processor.parameters.getRawParameterValue("eq3Gain")->load()
              << " bypass " << processor.parameters.getRawParameterValue("globalBypass")->load()
              << " sameSource " << (int) (&processor.spectrumDb == &processor.outputSpectrumDb) << "\n";

    {
        std::unique_ptr<juce::AudioProcessorEditor> splitEditor(processor.createEditor());
        splitEditor->setSize(1100, 670);
        splitEditor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        splitEditor->setVisible(true);
        for (int block = 0; block < 24; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = 0.2f * std::sin(2.0f * juce::MathConstants<float>::pi * 1000.0f * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
            juce::Timer::callPendingTimersSynchronously();
        }
        const auto splitImage = splitEditor->createComponentSnapshot(splitEditor->getLocalBounds(), true, 1.0f);
        juce::File splitOut("C:/safe/Master channel/build/ui-analyzer-split.png");
        splitOut.deleteFile();
        juce::FileOutputStream splitStream(splitOut);
        juce::PNGImageFormat splitPng;
        splitPng.writeImageToStream(splitImage, splitStream);
        splitEditor->removeFromDesktop();
        processor.editorOpen.store(true);
    }

    setProbe("limiterOn", 1.0f);
    setProbe("limiterCeiling", -3.0f);
    setProbe("outputLevel", 8.0f);
    setProbe("eq3Gain", 0.0f);
    for (int block = 0; block < 64; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float t = (float) (block * 512 + i) / 48000.0f;
            const float sample = 0.9f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * t);
            buffer.setSample(0, i, sample);
            buffer.setSample(1, i, sample);
        }
        processor.processBlock(buffer, midi);
    }
    std::cout << "limiter read ceiling " << processor.parameters.getRawParameterValue("limiterCeiling")->load()
              << " peak " << juce::jmax(processor.outputPeakDb[0].load(), processor.outputPeakDb[1].load())
              << " tp " << processor.outputTruePeakDb.load()
              << " gr " << processor.limiterReductionDb[0].load()
              << " " << processor.limiterReductionDb[1].load() << "\n";
    setProbe("limiterCeiling", -1.0f);
    std::cout << "ceiling param now " << processor.parameters.getRawParameterValue("limiterCeiling")->load() << "\n";

    {
        std::unique_ptr<juce::AudioProcessorEditor> liveEditor(processor.createEditor());
        liveEditor->setSize(1100, 670);
        liveEditor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        liveEditor->setVisible(true);
        for (int block = 0; block < 48; ++block)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float t = (float) (block * 512 + i) / 48000.0f;
                const float sample = 0.9f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * t);
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }
            processor.processBlock(buffer, midi);
            juce::Timer::callPendingTimersSynchronously();
        }
        const auto liveImage = liveEditor->createComponentSnapshot(liveEditor->getLocalBounds(), true, 1.0f);
        juce::File liveOut("C:/safe/Master channel/build/ui-analyzer-limiter.png");
        liveOut.deleteFile();
        juce::FileOutputStream liveStream(liveOut);
        juce::PNGImageFormat livePng;
        livePng.writeImageToStream(liveImage, liveStream);
        liveEditor->setSize(880, 536);
        juce::Timer::callPendingTimersSynchronously();
        const auto smallLiveImage = liveEditor->createComponentSnapshot(liveEditor->getLocalBounds(), true, 1.0f);
        juce::File smallLiveOut("C:/safe/Master channel/build/ui-small-limiter.png");
        smallLiveOut.deleteFile();
        juce::FileOutputStream smallLiveStream(smallLiveOut);
        juce::PNGImageFormat smallLivePng;
        smallLivePng.writeImageToStream(smallLiveImage, smallLiveStream);
        liveEditor->removeFromDesktop();
        processor.editorOpen.store(true);
    }

    processor.editorOpen.store(true);
    for (int block = 0; block < 160; ++block)
    {
        buffer.clear();
        processor.processBlock(buffer, midi);
    }
    float silentIn = -72.0f, silentOut = -72.0f;
    for (int band = 0; band < M4NUMasterChannelAudioProcessor::spectrumBandCount; ++band)
    {
        silentIn = juce::jmax(silentIn, processor.spectrumDb[(size_t) band].load());
        silentOut = juce::jmax(silentOut, processor.outputSpectrumDb[(size_t) band].load());
    }
    std::cout << "silence analyzer in " << silentIn
              << " out " << silentOut
              << " peak " << processor.outputPeakDb[0].load()
              << " tp " << processor.outputTruePeakDb.load()
              << " gr " << processor.limiterReductionDb[0].load() << "\n";
    {
        std::unique_ptr<juce::AudioProcessorEditor> silentEditor(processor.createEditor());
        silentEditor->setSize(1100, 670);
        silentEditor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        silentEditor->setVisible(true);
        for (int block = 0; block < 24; ++block)
        {
            buffer.clear();
            processor.processBlock(buffer, midi);
            juce::Timer::callPendingTimersSynchronously();
        }
        const auto silentImage = silentEditor->createComponentSnapshot(silentEditor->getLocalBounds(), true, 1.0f);
        juce::File silentOutFile("C:/safe/Master channel/build/ui-analyzer-silence.png");
        silentOutFile.deleteFile();
        juce::FileOutputStream silentStream(silentOutFile);
        juce::PNGImageFormat silentPng;
        silentPng.writeImageToStream(silentImage, silentStream);
        silentEditor->removeFromDesktop();
    }
    return 0;
}
