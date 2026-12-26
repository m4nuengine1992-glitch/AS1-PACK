// A dragged EQ point has to stay under the mouse, and the other points must not move with it.
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "EqGraph.h"
#include <iostream>

static void set(M4NUVOK4LZAudioProcessor& p, const juce::String& id, float v)
{
    auto* q = p.parameters.getParameter(id);
    q->setValueNotifyingHost(q->convertTo0to1(v));
}

static juce::MouseEvent mouse(juce::Component& target, juce::Point<float> at, juce::Point<float> from, bool dragged, int modifiers = 0)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), at,
        juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | modifiers), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        &target, &target, now, from, now, 1, dragged };
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    M4NUVOK4LZAudioProcessor p;
    p.prepareToPlay(48000.0, 512);
    EqGraph graph(p);
    graph.setSize(640, 368);
    int failures = 0;
    auto report = [&](bool ok, const juce::String& text) { std::cout << (ok ? "PASS " : "FAIL ") << text << "\n"; failures += ok ? 0 : 1; };
    auto reset = [&]
    {
        const float hz[] { 90.0f, 250.0f, 900.0f, 3000.0f, 5000.0f, 9000.0f }, gain[] { 0.0f, -4.0f, 3.0f, 4.0f, -3.0f, 4.0f };
        const float type[] { 3.0f, 0.0f, 0.0f, 0.0f, 0.0f, 2.0f };
        for (int band = 0; band < 6; ++band)
        {
            const auto n = "eq" + juce::String(band + 1);
            set(p, n + "Freq", hz[band]); set(p, n + "Gain", gain[band]); set(p, n + "Q", 0.7f); set(p, n + "Type", type[band]);
        }
        graph.tick();
    };
    auto value = [&](const juce::String& id) { return p.parameters.getRawParameterValue(id)->load(); };

    for (int band = 0; band < 6; ++band)
    {
        reset();
        const auto name = "band " + juce::String(band + 1);
        const auto freq = "eq" + juce::String(band + 1) + "Freq", gainId = "eq" + juce::String(band + 1) + "Gain";
        const auto node = graph.nodePosition(band);
        const auto grab = node + juce::Point<float>(5.0f, 4.0f);
        const float hzBefore = value(freq), gainBefore = value(gainId);
        graph.mouseDown(mouse(graph, grab, grab, false));
        report(std::abs(value(freq) / hzBefore - 1.0f) < 0.002f && std::abs(value(gainId) - gainBefore) < 0.01f,
            name + " stays put on a plain click, freq " + juce::String(hzBefore, 0) + " -> " + juce::String(value(freq), 0));
        std::array<juce::Point<float>, 6> others;
        for (int i = 0; i < 6; ++i) others[(size_t) i] = graph.nodePosition(i);
        float lag = 0.0f, neighbours = 0.0f, jump = 0.0f;
        const bool cut = band == 0;
        const float q = value("eq1Q");
        auto last = node;
        for (int step = 1; step <= 40; ++step)
        {
            const juce::Point<float> travel((float) step * (band < 3 ? 2.0f : -2.0f), (float) step * 1.5f);
            graph.mouseDrag(mouse(graph, grab + travel, grab, true));
            graph.tick();
            if (step > 8) // the first pixels are the firm grip
                lag = juce::jmax(lag, graph.nodePosition(band).getDistanceFrom(node + (cut ? travel.withY(0.0f) : travel)));
            jump = juce::jmax(jump, graph.nodePosition(band).getDistanceFrom(last));
            last = graph.nodePosition(band);
            for (int i = 0; i < 6; ++i)
                if (i != band) neighbours = juce::jmax(neighbours, graph.nodePosition(i).getDistanceFrom(others[(size_t) i]));
        }
        const auto before = graph.nodePosition(band);
        graph.mouseUp(mouse(graph, grab + juce::Point<float>(80.0f, 60.0f), grab, true));
        graph.tick();
        report(jump < 5.0f, name + " moves without jumps, largest step " + juce::String(jump, 1) + " px for 2.5 px of mouse");
        if (cut)
            report(value("eq1Q") == q, "the cut keeps its shape while it is moved");
        // Allowed: 2 px and 6 px of firm grip plus 2.2 px of the 0 dB catch, still inside the 12 px point.
        report(lag < 8.6f, name + " follows the mouse, worst distance " + juce::String(lag, 1) + " px");
        report(neighbours < 0.5f, name + " leaves the others alone, they move " + juce::String(neighbours, 1) + " px");
        report(graph.nodePosition(band).getDistanceFrom(before) < 0.5f, name + " does not jump on release");
    }

    // Straight pulls stay straight although the hand shakes, and 0 dB catches.
    reset();
    const auto rest = graph.nodePosition(3);
    graph.mouseDown(mouse(graph, rest, rest, false));
    graph.mouseDrag(mouse(graph, rest.translated(-2.0f, 2.0f), rest, true));
    report(graph.nodePosition(3).getDistanceFrom(rest) < 0.1f, "2 px of shaking do not move a point");
    for (int step = 1; step <= 60; ++step)
        graph.mouseDrag(mouse(graph, rest.translated((float) -step, (float) ((step % 7) - 3)), rest, true));
    report(std::abs(value("eq4Gain") - 4.0f) < 0.01f, "a sideways pull keeps the gain");
    graph.mouseUp(mouse(graph, rest.translated(-60.0f, 0.0f), rest, true));
    const auto high = graph.nodePosition(3);
    graph.mouseDown(mouse(graph, high, high, false));
    graph.mouseDrag(mouse(graph, high.translated(0.0f, 2.5f), high, true));
    graph.mouseDrag(mouse(graph, high.translated(0.0f, 2.5f + 28.0f), high, true));
    report(value("eq4Gain") == 0.0f, "0 dB catches the point");
    graph.mouseUp(mouse(graph, high.translated(3.0f, 27.0f), high, true));

    // Two points on the same spot: the selected one keeps the grip.
    reset();
    set(p, "eq4Freq", 5000.0f); set(p, "eq4Gain", -3.0f);
    graph.selectBand(4);
    const auto spot = graph.nodePosition(4);
    graph.mouseDown(mouse(graph, spot, spot, false));
    graph.mouseDrag(mouse(graph, spot.translated(40.0f, 0.0f), spot, true));
    graph.mouseUp(mouse(graph, spot.translated(40.0f, 0.0f), spot, true));
    report(value("eq5Freq") > 5500.0f && std::abs(value("eq4Freq") - 5000.0f) < 2.0f, "overlapping points: the selected one moves");

    // Full travel stays on screen and under the mouse.
    reset();
    const auto start = graph.nodePosition(2);
    graph.mouseDown(mouse(graph, start, start, false));
    graph.mouseDrag(mouse(graph, { start.x, -200.0f }, start, true));
    graph.mouseUp(mouse(graph, { start.x, -200.0f }, start, true));
    graph.tick();
    report(std::abs(value("eq3Gain") - 18.0f) < 0.01f && graph.nodePosition(2).y > 40.0f, "gain reaches +18 dB in one drag");
    std::cout << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
