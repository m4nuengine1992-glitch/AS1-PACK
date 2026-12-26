// OUTPUT must be a clean level control after the limiter. Without factory presets the
// preset list starts empty, and a session that names a removed one keeps its sound.
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <map>
#include <cmath>
#include <iostream>
#include <utility>
#include <vector>

static void set(M4NUVOK4LZAudioProcessor& p, const juce::String& id, float v)
{
    auto* q = p.parameters.getParameter(id);
    q->setValueNotifyingHost(q->convertTo0to1(v));
}

struct Level { float peak = 0.0f, reductionDb = 0.0f; };

static Level render(float outputDb, float mix)
{
    M4NUVOK4LZAudioProcessor p;
    p.prepareToPlay(48000.0, 512);
    set(p, "compOn", 0.0f);
    set(p, "satOn", 0.0f);
    set(p, "clipOn", 0.0f);
    set(p, "limiterCeiling", -6.0f);
    set(p, "chainMix", mix);
    set(p, "outputLevel", outputDb);
    juce::AudioBuffer<float> b(2, 512);
    juce::MidiBuffer midi;
    Level level;
    int n = 0;
    for (int k = 0; k < 200; ++k)
    {
        for (int i = 0; i < 512; ++i, ++n)
        {
            const float s = 0.7f * std::sin(juce::MathConstants<float>::twoPi * 440.0f * (float) n / 48000.0f);
            b.setSample(0, i, s);
            b.setSample(1, i, s);
        }
        p.processBlock(b, midi);
        if (k >= 150)
        {
            level.peak = juce::jmax(level.peak, b.getMagnitude(0, 512));
            level.reductionDb = juce::jmin(level.reductionDb, p.limiterReductionDb[0].load());
        }
    }
    return level;
}

static juce::ComboBox* presetBox(juce::Component& root)
{
    if (auto* box = dynamic_cast<juce::ComboBox*>(&root))
        if (box->getTooltip().startsWith("Choose a user preset"))
            return box;
    for (auto* child : root.getChildren())
        if (auto* found = presetBox(*child))
            return found;
    return nullptr;
}

// The picture of the voice, and how hard the de-esser worked while it was taken.
static std::pair<std::vector<float>, float> voicePicture(bool deEsser)
{
    M4NUVOK4LZAudioProcessor p;
    p.prepareToPlay(48000.0, 512);
    p.editorOpen.store(true);
    set(p, "deEssOn", deEsser ? 1.0f : 0.0f);
    set(p, "deEssThreshold", -50.0f);
    set(p, "deEssRange", 18.0f);
    set(p, "deEssAmount", 100.0f);
    juce::AudioBuffer<float> b(2, 512);
    juce::MidiBuffer midi;
    std::pair<std::vector<float>, float> result;
    int n = 0;
    for (int k = 0; k < 80; ++k)
    {
        for (int i = 0; i < 512; ++i, ++n)
        {
            const float t = juce::MathConstants<float>::twoPi * (float) n / 48000.0f;
            const float s = 0.2f * std::sin(200.0f * t) + 0.3f * std::sin(8000.0f * t);
            b.setSample(0, i, s);
            b.setSample(1, i, s);
        }
        p.processBlock(b, midi);
        p.readVoiceSlices([&](const M4NUVOK4LZAudioProcessor::VoiceSlice& slice)
        {
            for (float value : { slice.high, slice.low, slice.power })
                result.first.push_back(value);
            result.second = juce::jmax(result.second, slice.deEssDb);
        });
    }
    return result;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    int failures = 0;
    auto report = [&](bool ok, const juce::String& text)
    {
        std::cout << (ok ? "PASS " : "FAIL ") << text << "\n";
        failures += ok ? 0 : 1;
    };

    {
        const auto off = voicePicture(false), on = voicePicture(true);
        float difference = off.first.size() == on.first.size() && ! on.first.empty() ? 0.0f : 1.0f;
        for (size_t i = 0; i < juce::jmin(off.first.size(), on.first.size()); ++i)
            difference = juce::jmax(difference, std::abs(off.first[i] - on.first[i]));
        report(on.second > 3.0f && difference < 1.0e-5f, "de-esser takes " + juce::String(on.second, 1)
            + " dB and changes the voice picture by " + juce::String(difference, 6));
    }

    for (float mix : { 100.0f, 50.0f, 0.0f })
    {
        const auto base = render(0.0f, mix);
        for (float db : { -12.0f, 6.0f })
        {
            const auto moved = render(db, mix);
            const float measured = juce::Decibels::gainToDecibels(moved.peak / base.peak);
            report(std::abs(measured - db) < 0.1f && std::abs(moved.reductionDb - base.reductionDb) < 0.1f,
                "output " + juce::String(db, 0) + " dB at mix " + juce::String(mix, 0) + ": level moved " + juce::String(measured, 2)
                    + " dB, limiter " + juce::String(base.reductionDb, 2) + " -> " + juce::String(moved.reductionDb, 2) + " dB");
        }
    }

    M4NUVOK4LZAudioProcessor p;
    p.prepareToPlay(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* box = presetBox(*editor);
    report(box != nullptr, "preset box found");
    editor.reset();

    // All factory presets were removed. A session or a favorites file that still names one must load cleanly.
    for (const juce::String removed : { "F1", "F11", "F20" })
    {
        const auto file = p.userPresetDirectory().getChildFile("favorites.txt");
        const bool existed = file.existsAsFile();
        const auto before = existed ? file.loadFileAsString() : juce::String();
        file.getParentDirectory().createDirectory();
        file.replaceWithText(removed);
        set(p, "compThreshold", -32.0f);
        p.setCurrentPresetKey(removed);
        juce::MemoryBlock session;
        p.getStateInformation(session);
        M4NUVOK4LZAudioProcessor q;
        q.prepareToPlay(48000.0, 512);
        q.setStateInformation(session.getData(), (int) session.getSize());
        std::unique_ptr<juce::AudioProcessorEditor> old(q.createEditor());
        auto* oldBox = presetBox(*old);
        const float threshold = q.parameters.getRawParameterValue("compThreshold")->load();
        report(oldBox != nullptr && oldBox->getSelectedId() == 0 && std::abs(threshold + 32.0f) < 0.01f,
            "a session on the removed preset " + removed + " keeps its sound and shows no preset");
        bool heading = false;
        for (juce::PopupMenu::MenuItemIterator it(*oldBox->getRootMenu()); it.next();)
            heading = heading || it.getItem().text == "Favorites";
        report(! heading, "a favorite on the removed preset " + removed + " is dropped");
        old.reset();
        existed ? (void) file.replaceWithText(before) : (void) file.deleteFile();
    }
    std::cout << "failures " << failures << "\n";
    return failures == 0 ? 0 : 1;
}
