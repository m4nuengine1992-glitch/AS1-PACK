#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "EqGraph.h"
#include <cstdio>

static float value(M4NUMasterChannelAudioProcessor& p, const char* id)
{
    return p.parameters.getRawParameterValue(id)->load();
}

static juce::MouseEvent makeEvent(juce::Component& c, juce::Point<float> pos, juce::ModifierKeys mods)
{
    auto source = juce::Desktop::getInstance().getMainMouseSource();
    return juce::MouseEvent(source, pos, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c,
        juce::Time::getCurrentTime(), pos, juce::Time::getCurrentTime(), 1, false);
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    auto owned = std::make_unique<M4NUMasterChannelAudioProcessor>();
    auto& processor = *owned;
    processor.prepareToPlay(48000.0, 480);
    juce::Label readout;
    EqGraph graph(processor, readout);
    graph.setBounds(0, 0, 700, 260);
    int failures = 0;
    auto check = [&](bool ok, const char* what) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); if (! ok) ++failures; };

    // Find band 3's node by scanning for a hit.
    const float f0 = value(processor, "eq3Freq"), g0 = value(processor, "eq3Gain");
    std::printf("eq3 start %.1f Hz %.2f dB\n", f0, g0);
    juce::Point<float> node;
    bool found = false;
    for (int y = 0; y < 260 && ! found; ++y)
        for (int x = 0; x < 700 && ! found; ++x)
        {
            graph.mouseMove(makeEvent(graph, { (float) x, (float) y }, {}));
            if (readout.getText().contains(hertz(f0)) && ! readout.getText().contains("dBFS"))
            { node = { (float) x + 9.0f, (float) y + 9.0f }; found = true; }
        }
    check(found, "node hit found");
    std::printf("grab at %.0f,%.0f readout '%s'\n", node.x, node.y, readout.getText().toRawUTF8());

    const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
    graph.mouseDown(makeEvent(graph, node, left));
    check(std::abs(value(processor, "eq3Freq") - f0) < 0.2f && std::abs(value(processor, "eq3Gain") - g0) < 0.02f, "grabbing off-centre does not move band");

    graph.mouseDrag(makeEvent(graph, node.translated(60.0f, -40.0f), left));
    const float f1 = value(processor, "eq3Freq"), g1 = value(processor, "eq3Gain");
    std::printf("after drag %.1f Hz %.2f dB\n", f1, g1);
    check(f1 > f0 * 1.3f && g1 > g0 + 3.0f, "drag moves freq up and gain up");

    graph.mouseDrag(makeEvent(graph, node, left));
    check(std::abs(value(processor, "eq3Freq") - f0) < f0 * 0.01f && std::abs(value(processor, "eq3Gain") - g0) < 0.1f, "dragging back returns to start");

    graph.mouseDrag(makeEvent(graph, node.translated(60.0f, 0.0f), left.withFlags(juce::ModifierKeys::shiftModifier)));
    const float fFine = value(processor, "eq3Freq");
    std::printf("shift drag 60px -> %.1f Hz\n", fFine);
    check(fFine > f0 && fFine < f1, "shift is fine mode");
    graph.mouseUp(makeEvent(graph, node.translated(60.0f, 0.0f), {}));

    // Double click on free space: the nearest unused band moves there.
    const float g2 = value(processor, "eq3Gain");
    const juce::Point<float> empty(560.0f, 40.0f);
    graph.mouseDoubleClick(makeEvent(graph, empty, {}));
    int placed = -1;
    for (int band = 0; band < 6; ++band)
        if (std::abs(value(processor, ("eq" + juce::String(band + 1) + "Gain").toRawUTF8())) > 3.0f)
            placed = band;
    std::printf("double click placed band %d: '%s'\n", placed + 1, readout.getText().toRawUTF8());
    check(placed >= 3 && graph.selectedBand() == placed, "double click places the nearest unused band");
    check(value(processor, "eq3Gain") == g2, "double click leaves the other bands alone");
    graph.mouseDoubleClick(makeEvent(graph, empty, {}));
    check(std::abs(value(processor, ("eq" + juce::String(placed + 1) + "Gain").toRawUTF8())) < 0.05f, "double click on a node resets it");

    juce::Image image(juce::Image::ARGB, 700, 260, true);
    {
        juce::Graphics g(image);
        const auto start = juce::Time::getHighResolutionTicks();
        for (int i = 0; i < 60; ++i)
            graph.paintEntireComponent(g, false);
        std::printf("paint %.2f ms per frame\n", juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - start) * 1000.0 / 60.0);
    }
    juce::PNGImageFormat png;
    juce::FileOutputStream out(juce::File::getCurrentWorkingDirectory().getChildFile("ui-eq-drag.png"));
    out.setPosition(0); out.truncate();
    png.writeImageToStream(image, out);
    std::printf("failures %d\n", failures);
    return failures;
}
