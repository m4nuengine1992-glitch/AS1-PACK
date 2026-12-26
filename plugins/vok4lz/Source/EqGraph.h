#pragma once

#include "PluginProcessor.h"
#include "UiSupport.h"
#include "ui/SteelControls.h"
#include "ui/SteelScreens.h"
#include <cmath>
#include <vector>

using namespace Ui;

class EqGraph final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit EqGraph(M4NUVOK4LZAudioProcessor& processorToUse) : processor(processorToUse)
    {
        setTooltip("Drag a point for frequency and gain, cuts only sideways, mouse wheel or Alt-drag for Q, Shift for fine steps, double-click resets, right-click switches the band. "
                   "Bright: output spectrum. Dark behind it: input spectrum. The highs are lifted for the eye only.");
        for (auto* button : { &typeButton, &channelButton })
        {
            button->getProperties().set("size", 13.0f);
            addAndMakeVisible(*button);
        }
        moduleButton.setComponentID("eqModuleOn");
        moduleButton.setButtonText("EQ");
        moduleButton.onDark = true;
        moduleButton.setClickingTogglesState(true);
        moduleButton.setTooltip("Equalizer on or bypassed.");
        addAndMakeVisible(moduleButton);
        moduleAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            processor.parameters, "eqModuleOn", moduleButton);
        typeButton.setTooltip("Filter type of the selected band. Band 1 can cut the lows, band 6 the highs.");
        channelButton.setTooltip("Channel mode of the selected EQ band. Stereo, Mid, or Side.");
        typeButton.onClick = [this]
        {
            const auto id = bandId(selected, "Type");
            processor.undoManager.beginNewTransaction();
            setParameter(id, (float) EqResponse::nextType(selected, juce::roundToInt(readValue(processor.parameters, id))));
            // A cut starts flat instead of inheriting a sharp Q that would ring at the edge.
            if (! bandUsesGain(typeOf(selected)))
                setParameter(bandId(selected, "Q"), 0.71f);
            tick();
        };
        channelButton.onClick = [this]
        {
            processor.undoManager.beginNewTransaction();
            setParameter(bandId(selected, "Mode"), (float) ((bandChannel(selected) + 1) % 3));
            tick();
        };
        tick();
    }

    int selectedBand() const noexcept { return selected; }
    void selectBand(int band) { selected = juce::jlimit(0, 5, band); tick(); }
    juce::Point<float> nodePosition(int band) const { return nodeCentre(band, plotBounds()); }

    // Called by the editor's timer.
    void tick()
    {
        const int type = typeOf(selected);
        typeButton.setButtonText(bandTypeName(type));
        const int channel = bandChannel(selected);
        channelButton.setButtonText(channel == 1 ? "Mid" : channel == 2 ? "Side" : "Stereo");
        repaint();
    }

    void resized() override
    {
        moduleButton.setBounds(12, 9, 66, 28);
        channelButton.setBounds(getWidth() - 84, 8, 74, 30);
        typeButton.setBounds(getWidth() - 180, 8, 98, 30);
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        const auto plot = plotBounds();
        const double sampleRate = sampleRateNow();

        Steel::drawInstrumentGlass(g, bounds);
        for (float decade : { 10.0f, 100.0f, 1000.0f, 10000.0f })
            for (int part = 2; part <= 10; ++part)
            {
                const float hz = decade * (float) part;
                if (hz <= 20.0f || hz >= 20000.0f)
                    continue;
                g.setColour(juce::Colours::white.withAlpha(part == 10 ? 0.13f : 0.05f));
                g.fillRect(xForHz(hz, plot) - 0.25f, plot.getY(), 0.5f, plot.getHeight());
            }
        g.setFont(Steel::font(10.5f));
        for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        {
            const bool strong = hz == 100.0f || hz == 1000.0f || hz == 10000.0f;
            g.setColour(strong ? Steel::scaleStrong : Steel::scaleText);
            g.drawText(hz >= 1000.0f ? juce::String(juce::roundToInt(hz / 1000.0f)) + "k" : juce::String(juce::roundToInt(hz)),
                juce::Rectangle<float>(xForHz(hz, plot) - 30.0f, plot.getBottom() + 5.0f, 60.0f, 16.0f), juce::Justification::centred, false);
        }
        for (int db = -18; db <= 18; db += 3)
        {
            const float y = yForDb((float) db, plot);
            if (db % 6 != 0)
            {
                g.setColour(juce::Colours::white.withAlpha(0.20f));
                g.fillRect(plot.getRight() - 3.0f, y - 0.25f, 3.0f, 0.5f);
                continue;
            }
            g.setColour(juce::Colours::white.withAlpha(0.055f));
            g.fillRect(plot.getX(), y - 0.25f, plot.getWidth(), 0.5f);
            g.setColour(db == 0 ? Steel::scaleStrong : Steel::scaleText);
            g.drawText((db > 0 ? "+" : "") + juce::String(db),
                juce::Rectangle<float>(plot.getRight() + 2.0f, y - 8.0f, bounds.getRight() - plot.getRight() - 11.0f, 16.0f), juce::Justification::centredRight, false);
        }
        if (hover.isNotEmpty())
        {
            g.setFont(Steel::font(13.5f, 600));
            g.setColour(Steel::scaleStrong);
            g.drawText(hover, juce::Rectangle<float>(86.0f, 12.0f, bounds.getWidth() - 270.0f, 24.0f), juce::Justification::centredLeft, true);
        }
        else
        {
            const bool on = readValue(processor.parameters, bandId(selected, "On")) > 0.5f;
            const auto colour = on ? Steel::reading : Steel::scaleStrong;
            float x = Steel::drawReading(g, 86.0f, "BAND", juce::String(selected + 1), colour, 13.5f);
            x = Steel::drawReading(g, x, "FREQ", hertz(readValue(processor.parameters, bandId(selected, "Freq"))), colour, 13.5f);
            if (bandUsesGain(typeOf(selected)))
                x = Steel::drawReading(g, x, "GAIN", signedDb(readValue(processor.parameters, bandId(selected, "Gain"))), colour, 13.5f);
            x = Steel::drawReading(g, x, "Q", juce::String(readValue(processor.parameters, bandId(selected, "Q")), 2), colour, 13.5f);
            if (! on)
                Steel::drawReading(g, x, "OFF", {}, colour, 13.5f);
        }

        auto spectrumY = [&](float db)
        {
            const float amount = juce::jlimit(0.0f, 1.0f, (db + 72.0f) / 72.0f);
            return plot.getBottom() - amount * plot.getHeight() * 0.74f;
        };
        // A voice falls towards the highs. 3 dB per octave around 1 kHz make them readable, silence stays on the floor.
        auto lifted = [](float db, float hz)
        {
            const float t = juce::jlimit(0.0f, 1.0f, (db + 72.0f) / 18.0f);
            return db + 3.0f * std::log2(hz / 1000.0f) * t * t * (3.0f - 2.0f * t);
        };
        const int spectrumBands = M4NUVOK4LZAudioProcessor::spectrumBandCount;
        const auto now = juce::Time::getMillisecondCounter();
        const float frameMs = lastSpectrumMs == 0 ? 16.0f : (float) juce::jlimit(1u, 80u, now - lastSpectrumMs);
        lastSpectrumMs = now;
        const float follow = 1.0f - std::exp(-frameMs / 28.0f);
        std::array<float, M4NUVOK4LZAudioProcessor::spectrumBandCount> smoothOut {}, smoothIn {};
        for (int band = 0; band < spectrumBands; ++band)
        {
            const float targetOut = processor.outputSpectrumDb[(size_t) band].load(std::memory_order_relaxed);
            const float targetIn = processor.spectrumDb[(size_t) band].load(std::memory_order_relaxed);
            if (! spectrumPrimed)
            {
                shownOut[(size_t) band] = targetOut;
                shownIn[(size_t) band] = targetIn;
            }
            else
            {
                shownOut[(size_t) band] += (targetOut - shownOut[(size_t) band]) * follow;
                shownIn[(size_t) band] += (targetIn - shownIn[(size_t) band]) * follow;
            }
        }
        spectrumPrimed = true;
        std::vector<juce::Point<float>> outPoints, inPoints;
        outPoints.reserve((size_t) spectrumBands);
        inPoints.reserve((size_t) spectrumBands);
        for (int band = 0; band < spectrumBands; ++band)
        {
            const float hz = 20.0f * std::pow(1000.0f, ((float) band + 0.5f) / (float) spectrumBands);
            const float x = xForHz(hz, plot);
            outPoints.push_back({ x, spectrumY(lifted(shownOut[(size_t) band], hz)) });
            inPoints.push_back({ x, spectrumY(lifted(shownIn[(size_t) band], hz)) });
        }
        // Straight lines from band to band, so the spikes stay sharp.
        auto spikePath = [](const std::vector<juce::Point<float>>& points)
        {
            juce::Path path;
            path.startNewSubPath(points.front());
            for (size_t i = 1; i < points.size(); ++i)
                path.lineTo(points[i]);
            return path;
        };
        auto closedFill = [&](const juce::Path& edge)
        {
            juce::Path fill(edge);
            fill.lineTo(plot.getRight(), plot.getBottom());
            fill.lineTo(plot.getX(), plot.getBottom());
            fill.closeSubPath();
            return fill;
        };

        const auto outEdge = spikePath(outPoints);
        const auto inEdge = spikePath(inPoints);
        {
            juce::Graphics::ScopedSaveState clip(g);
            g.reduceClipRegion(plot.toNearestInt());

            // The input is a quiet shape behind the output.
            g.setColour(juce::Colour(0xff50606a).withAlpha(0.34f));
            g.fillPath(closedFill(inEdge));
            g.setGradientFill(juce::ColourGradient(Steel::traceLight.withAlpha(0.85f), 0.0f, plot.getBottom() - plot.getHeight() * 0.74f,
                juce::Colour(0xff5c6a71).withAlpha(0.30f), 0.0f, plot.getBottom(), false));
            g.fillPath(closedFill(outEdge));
            g.setColour(Steel::traceLight.withAlpha(0.9f));
            g.strokePath(outEdge, juce::PathStrokeType(0.6f));
        }

        constexpr int curveSteps = 512;
        auto curvePoint = [&](float hz, float db)
        {
            return juce::Point<float> { xForHz(hz, plot), yForDb(juce::jlimit(-range * 1.3f, range * 1.3f, db), plot) };
        };

        const bool moduleOn = readValue(processor.parameters, "eqModuleOn") > 0.5f;
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(plot.expanded(14.0f, 6.0f).toNearestInt());
        // Every band keeps the shadow of what it does, in its own tone. The selected one is drawn last and stronger.
        for (int order = 0; moduleOn && order < 6; ++order)
        {
            const int band = order == 5 ? selected : order < selected ? order : order + 1;
            const bool idle = bandUsesGain(typeOf(band)) && std::abs(readValue(processor.parameters, bandId(band, "Gain"))) < 0.05f;
            if (idle || readValue(processor.parameters, bandId(band, "On")) <= 0.5f)
                continue;
            const auto coeffs = coefficients(band, sampleRate);
            juce::Path share;
            share.startNewSubPath(plot.getX(), yForDb(0.0f, plot));
            for (int step = 0; step <= curveSteps / 2; ++step)
            {
                const float hz = 20.0f * std::pow(1000.0f, (float) step / (float) (curveSteps / 2));
                share.lineTo(curvePoint(hz, (float) EqResponse::magnitudeDb(coeffs, hz, sampleRate)));
            }
            share.lineTo(plot.getRight(), yForDb(0.0f, plot));
            share.closeSubPath();
            g.setColour(tone(band).withAlpha(band == selected ? 0.34f : 0.17f));
            g.fillPath(share);
        }

        // The 0 dB line stands still above the shadows, whatever the bands do.
        g.setColour(Steel::reading.withAlpha(0.38f));
        g.fillRect(plot.getX(), yForDb(0.0f, plot) - 0.4f, plot.getWidth(), 0.8f);

        juce::Path curve;
        for (int step = 0; step <= curveSteps; ++step)
        {
            const float hz = 20.0f * std::pow(1000.0f, (float) step / (float) curveSteps);
            const auto point = curvePoint(hz, (float) responseDb(hz, sampleRate, 0));
            if (step == 0) curve.startNewSubPath(point);
            else curve.lineTo(point);
        }
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.strokePath(curve, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(moduleOn ? Steel::reading : Steel::muted);
        g.strokePath(curve, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (splitResponse())
        {
            juce::Path sideCurve;
            for (int step = 0; step <= curveSteps; ++step)
            {
                const float hz = 20.0f * std::pow(1000.0f, (float) step / (float) curveSteps);
                const auto point = curvePoint(hz, (float) responseDb(hz, sampleRate, 1));
                if (step == 0) sideCurve.startNewSubPath(point);
                else sideCurve.lineTo(point);
            }
            g.setColour(Steel::sibilant);
            g.strokePath(sideCurve, juce::PathStrokeType(1.4f));
        }

        for (int band = 0; band < 6; ++band)
        {
            const bool on = readValue(processor.parameters, bandId(band, "On")) > 0.5f;
            const auto centre = nodeCentre(band, plot);
            const bool chosen = band == selected;
            const bool live = on && moduleOn;
            const juce::Colour pick(0xffffffff), dark(0xff0d0f10);
            const auto dot = juce::Rectangle<float>().withCentre(centre).expanded(chosen ? 6.5f : 5.0f);
            g.setColour(chosen && live ? pick : dark);
            g.fillEllipse(dot);
            g.setColour(chosen && live ? dark : live ? tone(band) : Steel::muted);
            g.drawEllipse(dot, 1.5f);
            if (chosen)
            {
                g.setColour((live ? pick : Steel::muted).withAlpha(0.7f));
                g.drawEllipse(juce::Rectangle<float>().withCentre(centre).expanded(9.5f), 1.0f);
            }
            // The number stands outside the curve, away from the shadow's own side.
            const float side = nodeDb(band) < 0.0f ? 16.0f : -16.0f;
            g.setColour(! live ? Steel::muted : chosen ? pick : juce::Colour(0xffcdd4d8).withAlpha(0.85f));
            g.setFont(Steel::font(11.0f, 600));
            g.drawText(juce::String(band + 1), juce::Rectangle<float>(20.0f, 14.0f).withCentre(centre.translated(0.0f, side)), juce::Justification::centred, false);
        }
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        dragged = bandAt(event.position);
        if (dragged < 0)
            return;
        selected = dragged;
        hover = {};
        processor.undoManager.beginNewTransaction();
        if (event.mods.isRightButtonDown())
        {
            const auto id = bandId(dragged, "On");
            setParameter(id, readValue(processor.parameters, id) > 0.5f ? 0.0f : 1.0f);
            dragged = -1;
            tick();
            return;
        }
        if (auto* parameter = processor.parameters.getParameter(bandId(dragged, "Freq")))
            parameter->beginChangeGesture();
        const int dragType = EqResponse::allowedType(dragged, juce::roundToInt(readValue(processor.parameters, bandId(dragged, "Type"))));
        dragQ = event.mods.isAltDown();
        dragGain = ! dragQ && bandUsesGain(dragType);
        if (dragQ || dragGain)
            if (auto* parameter = processor.parameters.getParameter(bandId(dragged, dragQ ? "Q" : "Gain")))
                parameter->beginChangeGesture();
        if (event.mods.isAltDown())
            dragStart = { 0.0f, decibels(readValue(processor.parameters, bandId(dragged, "Q"))) };
        else
            dragStart = { readValue(processor.parameters, bandId(dragged, "Freq")), nodeDb(dragged) };
        lastPosition = event.position;
        travelled = {};
        freeX = freeY = false;
        slack = {};
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (dragged < 0)
            return;
        // The point keeps the distance to the mouse it was grabbed with. Shift moves it finely.
        const auto plot = plotBounds();
        travelled += (event.position - lastPosition) * (event.mods.isShiftDown() ? 0.2f : 1.0f);
        lastPosition = event.position;
        // The point sits firmly until it is really pulled, runs straight along one axis and catches at 0 dB.
        const auto moved = firm(travelled);
        float db = dragStart.y - moved.y / juce::jmax(1.0f, plot.getHeight()) * 2.0f * range;
        if (dragStart.x > 0.0f)
            setParameter(bandId(dragged, "Freq"), hzFromX(xForHz(dragStart.x, plot) + moved.x, plot));
        if (! dragQ && ! event.mods.isShiftDown() && moved.y != 0.0f && std::abs(db) < 0.3f)
            db = 0.0f;
        if (dragQ)
            setParameter(bandId(dragged, "Q"), juce::jlimit(0.2f, 10.0f, std::pow(10.0f, db / 20.0f)));
        else if (dragGain)
            setParameter(bandId(dragged, "Gain"), juce::jlimit(-18.0f, 18.0f, db / nodeShare(dragged)));
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (dragged < 0)
            return;
        if (auto* parameter = processor.parameters.getParameter(bandId(dragged, "Freq")))
            parameter->endChangeGesture();
        if (dragQ || dragGain)
            if (auto* parameter = processor.parameters.getParameter(bandId(dragged, dragQ ? "Q" : "Gain")))
                parameter->endChangeGesture();
        dragged = -1;
    }

    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        const int band = bandAt(event.position);
        if (band < 0)
            return;
        selected = band;
        processor.undoManager.beginNewTransaction();
        processor.restorePresetOrigin(bandId(band, "Freq"));
        processor.restorePresetOrigin(bandId(band, "Gain"));
        processor.restorePresetOrigin(bandId(band, "Q"));
        hover = {};
        repaint();
    }

    void mouseMove(const juce::MouseEvent& event) override
    {
        auto plot = plotBounds();
        const int band = bandAt(event.position);
        setMouseCursor(band >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        if (band >= 0 || ! plot.contains(event.position))
        {
            hover = band >= 0 && band != selected ? bandText(band) : juce::String();
            return;
        }
        const float hz = hzFromX(event.position.x, plot);
        const float proportion = std::log(juce::jlimit(20.0f, 20000.0f, hz) / 20.0f) / std::log(1000.0f);
        const int bin = juce::jlimit(0, M4NUVOK4LZAudioProcessor::spectrumBandCount - 1,
            (int) std::floor(proportion * (float) M4NUVOK4LZAudioProcessor::spectrumBandCount));
        const float inDb = processor.spectrumDb[(size_t) bin].load(std::memory_order_relaxed);
        const float outDb = processor.outputSpectrumDb[(size_t) bin].load(std::memory_order_relaxed);
        const juce::String frequency = hz >= 1000.0f
            ? juce::String(hz / 1000.0f, hz < 10000.0f ? 2 : 1) + " kHz"
            : juce::String(juce::roundToInt(hz)) + " Hz";
        hover = frequency + "   in " + juce::String(inDb, 0) + " dB   out " + juce::String(outDb, 0) + " dB";
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        hover = {};
    }

    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        const int band = bandAt(event.position);
        if (band < 0)
            return;
        selected = band;
        const auto id = bandId(band, "Q");
        const float next = juce::jlimit(0.2f, 10.0f, readValue(processor.parameters, id) * std::exp((wheel.isReversed ? -wheel.deltaY : wheel.deltaY) * 0.8f));
        setParameter(id, next);
        hover = {};
        repaint();
    }

private:
    static juce::String bandId(int band, const char* suffix) { return "eq" + juce::String(band + 1) + suffix; }

    juce::Rectangle<float> plotBounds() const
    {
        auto plot = getLocalBounds().toFloat().withTrimmedLeft(14.0f).withTrimmedRight(38.0f);
        plot.removeFromTop(46.0f);
        plot.removeFromBottom(30.0f);
        return plot;
    }

    static float xForHz(float hz, juce::Rectangle<float> plot)
    {
        const float proportion = std::log(juce::jlimit(20.0f, 20000.0f, hz) / 20.0f) / std::log(1000.0f);
        return plot.getX() + proportion * plot.getWidth();
    }

    static float hzFromX(float x, juce::Rectangle<float> plot)
    {
        const float proportion = juce::jlimit(0.0f, 1.0f, (x - plot.getX()) / juce::jmax(1.0f, plot.getWidth()));
        return 20.0f * std::pow(1000.0f, proportion);
    }

    float yForDb(float db, juce::Rectangle<float> plot) const
    {
        return plot.getY() + ((range - db) / (2.0f * range)) * plot.getHeight();
    }

    int bandAt(juce::Point<float> position) const
    {
        auto plot = plotBounds();
        int found = -1;
        float best = 16.0f;
        // Where points overlap, the selected one keeps the grip.
        if (nodeCentre(selected, plot).getDistanceFrom(position) < 13.0f)
            return selected;
        for (int band = 0; band < 6; ++band)
        {
            const float distance = nodeCentre(band, plot).getDistanceFrom(position);
            if (distance < best)
            {
                best = distance;
                found = band;
            }
        }
        return found;
    }

    int bandChannel(int band) const
    {
        return juce::jlimit(0, 2, juce::roundToInt(readValue(processor.parameters, bandId(band, "Mode"))));
    }

    bool splitResponse() const
    {
        if (readValue(processor.parameters, "eqModuleOn") <= 0.5f)
            return false;
        for (int band = 0; band < 6; ++band)
            if (readValue(processor.parameters, bandId(band, "On")) > 0.5f && bandChannel(band) != 0)
                return true;
        return false;
    }

    double responseDb(float hz, double sampleRate, int path = 0) const
    {
        if (readValue(processor.parameters, "eqModuleOn") <= 0.5f)
            return 0.0;
        double db = 0.0;
        for (int band = 0; band < 6; ++band)
        {
            if (readValue(processor.parameters, bandId(band, "On")) <= 0.5f)
                continue;
            const int channel = bandChannel(band);
            if (path == 0 && channel == 2)
                continue;
            if (path == 1 && channel == 1)
                continue;
            db += EqResponse::magnitudeDb(coefficients(band, sampleRate), hz, sampleRate);
        }
        return db;
    }

    // Each direction needs its own clear pull. Once both are free the point goes anywhere.
    juce::Point<float> firm(juce::Point<float> pull)
    {
        const float x = std::abs(pull.x), y = std::abs(pull.y);
        // A direction starts from where it came free, so nothing jumps.
        if (! freeX && x > 2.0f && (x >= y || x > 6.0f))
        {
            freeX = true;
            slack.x = std::copysign(x >= y ? 2.0f : 6.0f, pull.x);
        }
        if (! freeY && y > 2.0f && (y > x || y > 6.0f))
        {
            freeY = true;
            slack.y = std::copysign(y > x ? 2.0f : 6.0f, pull.y);
        }
        return { freeX ? pull.x - slack.x : 0.0f, freeY ? pull.y - slack.y : 0.0f };
    }

    static float decibels(float q) { return 20.0f * std::log10(juce::jmax(0.2f, q)); }

    // Slightly different tones of the same metal and fire.
    static juce::Colour tone(int band)
    {
        static constexpr juce::uint32 tones[] { 0xffe4e8ea, 0xffd2d9dc, 0xffc3ced3, 0xffb2bfc5, 0xffa1afb6, 0xff8fa3ac };
        return juce::Colour(tones[juce::jlimit(0, 5, band)]);
    }

    // At its own frequency a bell reaches the full gain and a shelf half of it.
    float nodeShare(int band) const { return typeOf(band) == 0 ? 1.0f : 0.5f; }

    // A point sits on the edge of its own shadow. A cut has no gain, its point runs along the 0 dB line.
    float nodeDb(int band) const
    {
        return bandUsesGain(typeOf(band)) ? nodeShare(band) * readValue(processor.parameters, bandId(band, "Gain")) : 0.0f;
    }

    juce::Point<float> nodeCentre(int band, juce::Rectangle<float> plot) const
    {
        const float hz = readValue(processor.parameters, bandId(band, "Freq"));
        return { xForHz(hz, plot), yForDb(nodeDb(band), plot) };
    }

    EqResponse::Coeffs coefficients(int band, double sampleRate) const
    {
        const float hz = readValue(processor.parameters, bandId(band, "Freq"));
        const float gain = readValue(processor.parameters, bandId(band, "Gain"));
        const float q = readValue(processor.parameters, bandId(band, "Q"));
        const int type = EqResponse::allowedType(band, juce::roundToInt(readValue(processor.parameters, bandId(band, "Type"))));
        return EqResponse::makeBand(type, sampleRate, hz, q, gain);
    }

    void setParameter(const juce::String& id, float value)
    {
        if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(processor.parameters.getParameter(id)))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    }

    double sampleRateNow() const { return processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 48000.0; }
    int typeOf(int band) const { return EqResponse::allowedType(band, juce::roundToInt(readValue(processor.parameters, bandId(band, "Type")))); }

    juce::String bandText(int band) const
    {
        juce::String line = "Band " + juce::String(band + 1) + "   " + hertz(readValue(processor.parameters, bandId(band, "Freq")));
        if (bandUsesGain(typeOf(band)))
            line += "   " + signedDb(readValue(processor.parameters, bandId(band, "Gain")));
        line += "   Q " + juce::String(readValue(processor.parameters, bandId(band, "Q")), 2);
        if (readValue(processor.parameters, bandId(band, "On")) <= 0.5f)
            line += "   off";
        return line;
    }

    M4NUVOK4LZAudioProcessor& processor;
    juce::TextButton typeButton, channelButton;
    Steel::SectionTitle moduleButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> moduleAttachment;
    juce::String hover;
    static constexpr float range = 20.0f; // Fixed, so the scale never moves under the mouse.
    int dragged = -1;
    int selected = 0;
    bool dragQ = false, dragGain = false, freeX = false, freeY = false;
    juce::Point<float> dragStart, lastPosition, travelled, slack; // dragStart holds Hz and dB.
    std::array<float, M4NUVOK4LZAudioProcessor::spectrumBandCount> shownIn {}, shownOut {};
    juce::uint32 lastSpectrumMs = 0;
    bool spectrumPrimed = false;
};
