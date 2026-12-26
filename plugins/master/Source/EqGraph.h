#pragma once

#include "PluginProcessor.h"
#include "EditorLookAndFeel.h"
#include "UiSupport.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

using namespace Ui;

class EqGraph final : public juce::Component
{
public:
    EqGraph(M4NUMasterChannelAudioProcessor& processorToUse, juce::Label& readoutToUse)
        : processor(processorToUse), readout(readoutToUse)
    {
        readout.setText({}, juce::dontSendNotification);
        tracePath.preallocateSpace(8192);
        for (auto& path : curves.bandPaths)
            path.preallocateSpace((CurveCache::steps + 1) * 3);
        curves.mainPath.preallocateSpace((CurveCache::steps + 1) * 3);
        curves.sidePath.preallocateSpace((CurveCache::steps + 1) * 3);
    }

    void cycleResolution()
    {
        analyzerBands = analyzerBands == spectrumBands ? 120 : analyzerBands * 2;
        repaint();
    }

    void cycleTilt()
    {
        analyzerTilt = ! analyzerTilt;
        repaint();
    }

    int resolution() const noexcept { return analyzerBands; }
    bool tiltEnabled() const noexcept { return analyzerTilt; }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        EditorLookAndFeel::drawWell(g, bounds.reduced(0.8f), 3.0f);

        const auto plot = plotBounds();
        const double sampleRate = currentSampleRate();
        const auto bands = readBands(sampleRate);
        drawGrid(g, plot);

        advanceSpectrum();
        g.saveState();
        g.reduceClipRegion(plot.toNearestIntEdges());
        buildTrace(tracePath, shownOut, plot, true);
        g.setGradientFill(juce::ColourGradient::vertical(silver.withAlpha(0.24f), plot.getY() + plot.getHeight() * 0.12f,
            silver.withAlpha(0.0f), plot.getBottom()));
        g.fillPath(tracePath);
        const auto hairline = [](float width) { return juce::PathStrokeType(width, juce::PathStrokeType::beveled, juce::PathStrokeType::butt); };
        buildTrace(tracePath, shownIn, plot, false);
        g.setColour(juce::Colour(0xff9aa5aa).withAlpha(0.38f));
        g.strokePath(tracePath, hairline(0.7f));
        buildTrace(tracePath, shownOut, plot, false);
        g.setColour(silver.withAlpha(0.68f));
        g.strokePath(tracePath, hairline(0.85f));

        if (processor.hasReference())
        {
            const float liveLevel = processor.outputLufsS.load(std::memory_order_relaxed);
            const float referenceLevel = processor.referenceLevelDb.load(std::memory_order_relaxed);
            const float shift = liveLevel > -69.0f && referenceLevel > -69.0f ? liveLevel - referenceLevel : 0.0f;
            Spectrum shifted {};
            for (size_t band = 0; band < shifted.size(); ++band)
                shifted[band] = processor.referenceSpectrumDb[band].load(std::memory_order_relaxed) + shift;
            buildTrace(tracePath, shifted, plot, false);
            g.setColour(alert.withAlpha(0.8f));
            g.strokePath(tracePath, hairline(0.9f));
        }

        if (hovering)
        {
            g.setColour(silver.withAlpha(0.16f));
            g.fillRect(juce::Rectangle<float>(0.7f, plot.getHeight()).withCentre({ juce::jlimit(plot.getX(), plot.getRight(), hoverX), plot.getCentreY() }));
        }

        updateCurves(bands, sampleRate, plot);
        // Every band stands on the 0 dB line with its own shape, so the sum curve has visible supports.
        const float zero = yForDb(0.0f, plot);
        for (int band = 0; band < EqResponse::bandCount; ++band)
        {
            const auto& outline = curves.bandPaths[(size_t) band];
            if (! bands[(size_t) band].on || outline.isEmpty())
                continue;
            const bool strong = band == selected || band == dragged || band == hoveredBand;
            auto body = outline;
            body.lineTo(body.getCurrentPosition().x, zero);
            body.lineTo(outline.getBounds().getX(), zero);
            body.closeSubPath();
            g.setColour(accentDeep.withAlpha(strong ? 0.24f : 0.10f));
            g.fillPath(body);
            if (std::abs(bands[(size_t) band].gain) > 0.05f)
            {
                g.setColour(accentDeep.withAlpha(strong ? 0.55f : 0.22f));
                g.strokePath(outline, juce::PathStrokeType(0.7f));
            }
            const float top = nodeCentre(bands, band, plot, sampleRate).y;
            g.setColour(accent.withAlpha(strong ? 0.55f : 0.28f));
            g.fillRect(juce::Rectangle<float>(0.8f, std::abs(zero - top)).withPosition(xForHz(bands[(size_t) band].freq, plot) - 0.4f, juce::jmin(zero, top)));
        }
        if (splitResponse(bands))
        {
            g.setColour(silver.withAlpha(0.85f));
            g.strokePath(curves.sidePath, juce::PathStrokeType(1.0f));
        }
        // The 0 dB line lies on top of the spectrum and never moves, whatever the curve does.
        g.setColour(juce::Colours::white.withAlpha(0.34f));
        g.fillRect(juce::Rectangle<float>(plot.getX(), zero - 0.4f, plot.getWidth(), 0.8f));
        g.setColour(accent);
        g.strokePath(curves.mainPath, juce::PathStrokeType(1.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.restoreState();

        for (int band = 0; band < EqResponse::bandCount; ++band)
            drawNode(g, bands, band, plot, sampleRate);
    }

    // The band whose values the editor highlights below the graph.
    void selectBand(int band)
    {
        selected = juce::jlimit(0, EqResponse::bandCount - 1, band);
        repaint();
    }
    int selectedBand() const noexcept { return selected; }
    std::function<void(int)> onBandSelected;

    void mouseDown(const juce::MouseEvent& event) override
    {
        const auto bands = readBands(currentSampleRate());
        dragged = bandAt(bands, event.position);
        if (dragged < 0)
            return;
        selected = dragged;
        if (onBandSelected != nullptr)
            onBandSelected(selected);
        if (event.mods.isRightButtonDown())
        {
            const auto id = bandId(dragged, "On");
            setParameter(id, readValue(processor.parameters, id) > 0.5f ? 0.0f : 1.0f);
            updateReadout(dragged);
            dragged = -1;
            repaint();
            return;
        }
        const auto& state = bands[(size_t) dragged];
        dragUsesGain = bandUsesGain(state.type);
        if (auto* parameter = processor.parameters.getParameter(bandId(dragged, "Freq")))
            parameter->beginChangeGesture();
        if (auto* parameter = processor.parameters.getParameter(bandId(dragged, dragUsesGain ? "Gain" : "Q")))
            parameter->beginChangeGesture();
        // The node keeps its offset to the cursor, so grabbing it never moves the band.
        dragPoint = nodeCentre(bands, dragged, plotBounds(), currentSampleRate());
        if (dragUsesGain)
            dragPoint.y = yForDb(state.gain, plotBounds());
        lastMouse = event.position;
        dragQLog = std::log2(juce::jlimit(0.2f, 10.0f, state.q));
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        updateReadout(dragged);
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (dragged < 0)
            return;
        auto plot = plotBounds();
        const float scale = event.mods.isShiftDown() ? 0.15f : 1.0f;
        const auto delta = (event.position - lastMouse) * scale;
        lastMouse = event.position;
        dragPoint.x = juce::jlimit(plot.getX(), plot.getRight(), dragPoint.x + delta.x);
        setParameter(bandId(dragged, "Freq"), hzFromX(dragPoint.x, plot));
        if (dragUsesGain)
        {
            dragPoint.y = juce::jlimit(plot.getY(), plot.getBottom(), dragPoint.y + delta.y);
            setParameter(bandId(dragged, "Gain"), dbFromY(dragPoint.y, plot));
        }
        else
        {
            // Five octaves of Q over the plot height: fine at low Q, fast towards resonance.
            dragQLog = juce::jlimit(std::log2(0.2f), std::log2(10.0f),
                dragQLog - delta.y / juce::jmax(1.0f, plot.getHeight()) * 5.0f);
            setParameter(bandId(dragged, "Q"), std::exp2(dragQLog));
        }
        updateReadout(dragged);
        repaint();
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (dragged < 0)
            return;
        if (auto* parameter = processor.parameters.getParameter(bandId(dragged, "Freq")))
            parameter->endChangeGesture();
        if (auto* parameter = processor.parameters.getParameter(bandId(dragged, dragUsesGain ? "Gain" : "Q")))
            parameter->endChangeGesture();
        dragged = -1;
        hoveredBand = bandAt(readBands(currentSampleRate()), event.position);
        setMouseCursor(hoveredBand >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }

    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        const int band = bandAt(readBands(currentSampleRate()), event.position);
        if (band < 0)
        {
            placeBand(event.position);
            return;
        }
        processor.restorePresetOrigin(bandId(band, "Freq"));
        processor.restorePresetOrigin(bandId(band, "Gain"));
        processor.restorePresetOrigin(bandId(band, "Q"));
        updateReadout(band);
        repaint();
    }

    void mouseMove(const juce::MouseEvent& event) override
    {
        auto plot = plotBounds();
        const int overBand = bandAt(readBands(currentSampleRate()), event.position);
        if (overBand != hoveredBand)
        {
            hoveredBand = overBand;
            setMouseCursor(hoveredBand >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        }
        if (hoveredBand >= 0)
        {
            hovering = true;
            hoverX = event.position.x;
            updateReadout(hoveredBand);
            repaint();
            return;
        }
        if (! plot.contains(event.position))
        {
            hovering = false;
            readout.setText({}, juce::dontSendNotification);
            repaint();
            return;
        }
        hovering = true;
        hoverX = event.position.x;
        const float hz = hzFromX(event.position.x, plot);
        const float proportion = std::log(juce::jlimit(20.0f, 20000.0f, hz) / 20.0f) / std::log(1000.0f);
        const int band = juce::jlimit(0, M4NUMasterChannelAudioProcessor::spectrumBandCount - 1,
            (int) std::floor(proportion * (float) M4NUMasterChannelAudioProcessor::spectrumBandCount));
        const float inDb = processor.spectrumDb[(size_t) band].load(std::memory_order_relaxed);
        const float outDb = processor.outputSpectrumDb[(size_t) band].load(std::memory_order_relaxed);
        repaint();
        const juce::String frequency = hz >= 1000.0f
            ? juce::String(hz / 1000.0f, hz < 10000.0f ? 2 : 1) + " kHz"
            : juce::String(juce::roundToInt(hz)) + " Hz";
        readout.setText(frequency + "    In " + juce::String(inDb, 1) + " dBFS    Out " + juce::String(outDb, 1) + " dBFS",
            juce::dontSendNotification);
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        hovering = false;
        hoveredBand = -1;
        readout.setText({}, juce::dontSendNotification);
        repaint();
    }

    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        const auto bands = readBands(currentSampleRate());
        const int band = dragged >= 0 ? dragged : bandAt(bands, event.position);
        if (band < 0 || ! bandUsesQ(bands[(size_t) band].type))
            return;
        const auto id = bandId(band, "Q");
        const float step = wheel.deltaY * (event.mods.isShiftDown() ? 0.25f : 1.0f);
        const float next = juce::jlimit(0.2f, 10.0f, bands[(size_t) band].q * std::exp2(step));
        if (dragged == band)
        {
            dragQLog = std::log2(next);
            setParameter(id, next);
        }
        else if (auto* parameter = processor.parameters.getParameter(id))
        {
            parameter->beginChangeGesture();
            setParameter(id, next);
            parameter->endChangeGesture();
        }
        updateReadout(band);
        repaint();
    }

private:
    static constexpr int spectrumBands = M4NUMasterChannelAudioProcessor::spectrumBandCount;
    using Spectrum = std::array<float, (size_t) spectrumBands>;

    struct BandView
    {
        bool on = false;
        int type = 0;
        int channel = 0;
        float freq = 1000.0f, gain = 0.0f, q = 0.71f;
        EqResponse::Coeffs coeffs {};
    };
    using Bands = std::array<BandView, EqResponse::bandCount>;

    struct Design
    {
        double rate = 0.0;
        int type = 0;
        float freq = 0.0f, gain = 0.0f, q = 0.0f;
        EqResponse::Coeffs coeffs {};
    };
    mutable std::array<Design, EqResponse::bandCount> designs;

    // The brand mark lies behind the spectrum and the curve, faint enough to leave both readable.
    void drawWatermark(juce::Graphics& g, juce::Rectangle<float> plot) const
    {
        g.saveState();
        g.setOpacity(0.24f);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(watermark, plot.expanded(0.0f, plot.getHeight() * 0.17f), juce::RectanglePlacement::centred);
        g.restoreState();
    }

    void drawGrid(juce::Graphics& g, juce::Rectangle<float> plot) const
    {
        auto rule = [&](bool vertical, float position, float alpha)
        {
            g.setColour(juce::Colours::white.withAlpha(alpha));
            g.fillRect(vertical ? juce::Rectangle<float>(position - 0.4f, plot.getY(), 0.8f, plot.getHeight())
                : juce::Rectangle<float>(plot.getX(), position - 0.4f, plot.getWidth(), 0.8f));
        };
        g.setFont(font(8.5f));
        for (float db = displayFloor(); db <= displayTop() + 0.1f; db += 6.0f)
        {
            const float y = yForDb(db, plot);
            rule(false, y, std::abs(db) < 0.1f ? 0.16f : 0.05f);
            g.setColour(faint);
            const int whole = juce::roundToInt(db);
            drawReading(g, (whole > 0 ? "+" : "") + juce::String(whole), { plot.getX() - 32.0f, y - 6.0f, 24.0f, 12.0f }, juce::Justification::centredRight);
        }
        for (float decade : { 10.0f, 100.0f, 1000.0f, 10000.0f })
            for (int step = 1; step < 10; ++step)
                if (const float hz = decade * (float) step; hz > 20.0f && hz < 20000.0f)
                    rule(true, xForHz(hz, plot), step == 1 ? 0.075f : 0.028f);
        g.setColour(faint);
        for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
            g.drawText(hz >= 1000.0f ? juce::String(juce::roundToInt(hz / 1000.0f)) + "k" : juce::String(juce::roundToInt(hz)),
                juce::Rectangle<float>(32.0f, 12.0f).withCentre({ xForHz(hz, plot), plot.getBottom() + 10.0f }), juce::Justification::centred, false);
    }

    void drawNode(juce::Graphics& g, const Bands& bands, int band, juce::Rectangle<float> plot, double sampleRate) const
    {
        const auto& state = bands[(size_t) band];
        const auto centre = nodeCentre(bands, band, plot, sampleRate);
        const bool focused = band == dragged || band == hoveredBand;
        const auto disc = [&](float size) { return juce::Rectangle<float>(size, size).withCentre(centre); };
        const auto line = state.on ? accent : faint;
        if (focused || band == selected)
        {
            g.setColour(line.withAlpha(0.12f));
            g.fillEllipse(disc(22.0f));
            g.setColour(line.withAlpha(focused ? 0.8f : 0.45f));
            g.drawEllipse(disc(22.0f), 0.7f);
        }
        const bool solid = band == selected && state.on;
        g.setColour(solid ? accentBright : juce::Colour(0xff12171a));
        g.fillEllipse(disc(14.0f));
        g.setColour(line);
        g.drawEllipse(disc(14.0f), 0.9f);
        g.setColour(solid ? juce::Colour(0xff12171a) : line);
        g.setFont(font(8.5f, Weight::medium));
        g.drawText(juce::String(band + 1), disc(14.0f), juce::Justification::centred, false);
        if (! focused)
            return;
        const auto label = hertz(state.freq) + "   " + (bandUsesGain(state.type) ? signedDb(state.gain) : "Q " + juce::String(state.q, 2));
        g.setFont(font(10.0f, Weight::medium));
        g.setColour(state.on ? text : dim);
        const float y = centre.y < plot.getCentreY() ? centre.y + 15.0f : centre.y - 28.0f;
        drawReading(g, label, { juce::jlimit(plot.getX(), plot.getRight() - 120.0f, centre.x - 60.0f), y, 120.0f, 13.0f }, juce::Justification::centred);
    }

    void advanceSpectrum()
    {
        const auto now = juce::Time::getMillisecondCounter();
        const float frameMs = lastSpectrumMs == 0 ? 16.0f : (float) juce::jlimit(1u, 80u, now - lastSpectrumMs);
        lastSpectrumMs = now;
        const float follow = spectrumPrimed ? 1.0f - std::exp(-frameMs / 36.0f) : 1.0f;
        for (size_t band = 0; band < (size_t) spectrumBands; ++band)
        {
            shownOut[band] += (processor.outputSpectrumDb[band].load(std::memory_order_relaxed) - shownOut[band]) * follow;
            shownIn[band] += (processor.spectrumDb[band].load(std::memory_order_relaxed) - shownIn[band]) * follow;
        }
        spectrumPrimed = true;
    }

    // One point per displayed band; neighbouring bands merge to their peak at lower resolutions.
    // Levels at the analyzer floor sit on the lower edge, where the clip hides the line.
    void buildTrace(juce::Path& path, const Spectrum& values, juce::Rectangle<float> plot, bool closeFill) const
    {
        path.clear();
        const int group = spectrumBands / analyzerBands;
        float y = plot.getBottom() + 3.0f;
        for (int point = 0; point < analyzerBands; ++point)
        {
            const auto first = values.begin() + point * group;
            const float hz = 20.0f * std::pow(1000.0f, ((float) point + 0.5f) / (float) analyzerBands);
            float db = *std::max_element(first, first + group);
            if (db <= -71.5f)
                y = plot.getBottom() + 3.0f;
            else
            {
                if (analyzerTilt)
                    db += 3.0f * std::log2(hz / 1000.0f);
                y = plot.getBottom() - juce::jlimit(0.0f, 1.0f, (db + 72.0f) / 72.0f) * plot.getHeight();
            }
            if (point == 0)
                path.startNewSubPath(plot.getX(), y);
            else
                path.lineTo(xForHz(hz, plot), y);
        }
        path.lineTo(plot.getRight(), y);
        if (closeFill)
        {
            path.lineTo(plot.getRight(), plot.getBottom() + 3.0f);
            path.lineTo(plot.getX(), plot.getBottom() + 3.0f);
            path.closeSubPath();
        }
    }

    // A double click on free space puts the nearest unused band there as a bell. A band counts as
    // unused while it changes nothing: switched off, or a bell or shelf at 0 dB.
    void placeBand(juce::Point<float> position)
    {
        const auto plot = plotBounds();
        if (! plot.contains(position) || readValue(processor.parameters, "eqModuleOn") < 0.5f)
            return;
        const auto bands = readBands(currentSampleRate());
        int chosen = -1;
        float nearest = 0.0f;
        for (int band = 0; band < EqResponse::bandCount; ++band)
        {
            const auto& state = bands[(size_t) band];
            if (state.on && ! (bandUsesGain(state.type) && std::abs(state.gain) < 0.05f))
                continue;
            const float distance = std::abs(xForHz(state.freq, plot) - position.x);
            if (chosen < 0 || distance < nearest)
            {
                chosen = band;
                nearest = distance;
            }
        }
        if (chosen < 0)
        {
            readout.setText(utf8("Alle sechs B\xc3\xa4nder sind in Benutzung"), juce::dontSendNotification);
            return;
        }
        setParameter(bandId(chosen, "Type"), 0.0f);
        setParameter(bandId(chosen, "Mode"), 0.0f);
        setParameter(bandId(chosen, "Freq"), hzFromX(position.x, plot));
        setParameter(bandId(chosen, "Gain"), dbFromY(position.y, plot));
        setParameter(bandId(chosen, "On"), 1.0f);
        selected = hoveredBand = chosen;
        if (onBandSelected != nullptr)
            onBandSelected(chosen);
        updateReadout(chosen);
        repaint();
    }

    static juce::String bandId(int band, const char* suffix) { return EqResponse::bandParameterId(band, suffix); }

    juce::Rectangle<float> plotBounds() const
    {
        auto plot = getLocalBounds().toFloat();
        plot.removeFromLeft(36.0f);
        plot.removeFromRight(14.0f);
        plot.removeFromTop(13.0f);
        plot.removeFromBottom(24.0f);
        return plot;
    }

    static float xForHz(float hz, juce::Rectangle<float> plot)
    {
        const float proportion = std::log(hz / 20.0f) / std::log(1000.0f);
        return plot.getX() + juce::jlimit(0.0f, 1.0f, proportion) * plot.getWidth();
    }

    static float hzFromX(float x, juce::Rectangle<float> plot)
    {
        const float proportion = juce::jlimit(0.0f, 1.0f, (x - plot.getX()) / plot.getWidth());
        return 20.0f * std::pow(1000.0f, proportion);
    }

    // The EQ scale matches the ±18 dB gain range, so dragging a node maps 1:1 to the parameter.
    // The analyzer keeps its independent -72 dBFS scale.
    float displayTop() const { return 18.0f; }
    float displayFloor() const { return -18.0f; }

    float yForDb(float db, juce::Rectangle<float> plot) const
    {
        const float topDb = displayTop();
        const float floorDb = displayFloor();
        const float mid = plot.getCentreY();
        const float half = plot.getHeight() * 0.5f;
        if (db >= 0.0f)
            return mid - (juce::jmin(db, topDb) / topDb) * half;
        return mid + (juce::jmax(db, floorDb) / floorDb) * half;
    }

    float dbFromY(float y, juce::Rectangle<float> plot) const
    {
        const float topDb = displayTop();
        const float floorDb = displayFloor();
        const float mid = plot.getCentreY();
        const float half = juce::jmax(1.0f, plot.getHeight() * 0.5f);
        if (y <= mid)
            return topDb * juce::jlimit(0.0f, 1.0f, (mid - y) / half);
        return floorDb * juce::jlimit(0.0f, 1.0f, (y - mid) / half);
    }

    double currentSampleRate() const
    {
        return processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 48000.0;
    }

    Bands readBands(double sampleRate) const
    {
        Bands bands;
        const bool moduleOn = readValue(processor.parameters, "eqModuleOn") > 0.5f;
        for (int band = 0; band < EqResponse::bandCount; ++band)
        {
            auto& state = bands[(size_t) band];
            state.on = moduleOn && readValue(processor.parameters, bandId(band, "On")) > 0.5f;
            state.type = EqResponse::allowedType(juce::roundToInt(readValue(processor.parameters, bandId(band, "Type"))));
            state.channel = juce::jlimit(0, 2, juce::roundToInt(readValue(processor.parameters, bandId(band, "Mode"))));
            state.freq = readValue(processor.parameters, bandId(band, "Freq"));
            state.gain = readValue(processor.parameters, bandId(band, "Gain"));
            state.q = readValue(processor.parameters, bandId(band, "Q"));
            // The filter design is a small fit, so it only runs again when the band has changed.
            auto& known = designs[(size_t) band];
            if (known.rate != sampleRate || known.type != state.type || known.freq != state.freq
                || known.q != state.q || known.gain != state.gain)
                known = { sampleRate, state.type, state.freq, state.gain, state.q,
                    EqResponse::makeBand(state.type, sampleRate, state.freq, state.q, state.gain) };
            state.coeffs = known.coeffs;
        }
        return bands;
    }

    int bandAt(const Bands& bands, juce::Point<float> position) const
    {
        auto plot = plotBounds();
        int found = -1;
        float best = 12.0f;
        const double sampleRate = currentSampleRate();
        for (int band = 0; band < EqResponse::bandCount; ++band)
        {
            const float distance = nodeCentre(bands, band, plot, sampleRate).getDistanceFrom(position);
            if (distance < best)
            {
                best = distance;
                found = band;
            }
        }
        return found;
    }

    static bool splitResponse(const Bands& bands)
    {
        for (const auto& state : bands)
            if (state.on && state.channel != 0)
                return true;
        return false;
    }

    static bool sameBand(const BandView& a, const BandView& b)
    {
        return a.on == b.on && a.type == b.type && a.channel == b.channel
            && a.freq == b.freq && a.gain == b.gain && a.q == b.q;
    }

    // Response curves only change with the band parameters, the sample rate or the plot size,
    // so they are evaluated once per change instead of on every 60 Hz repaint.
    void updateCurves(const Bands& bands, double sampleRate, juce::Rectangle<float> plot)
    {
        constexpr int points = CurveCache::steps + 1;
        bool responseChanged = false;
        if (sampleRate != curves.sampleRate)
        {
            curves.sampleRate = sampleRate;
            for (int step = 0; step < points; ++step)
            {
                const double hz = 20.0 * std::pow(1000.0, (double) step / (double) CurveCache::steps);
                curves.hz[(size_t) step] = (float) hz;
                curves.phases[(size_t) step] = EqResponse::UnitPhase::at(hz, sampleRate);
            }
            curves.valid = false;
        }
        for (int band = 0; band < EqResponse::bandCount; ++band)
        {
            const auto& state = bands[(size_t) band];
            if (curves.valid && sameBand(state, curves.bands[(size_t) band]))
                continue;
            curves.bands[(size_t) band] = state;
            auto& db = curves.bandDb[(size_t) band];
            for (int step = 0; step < points; ++step)
                db[(size_t) step] = (float) EqResponse::magnitudeDb(state.coeffs, curves.phases[(size_t) step]);
            responseChanged = true;
        }
        curves.valid = true;
        if (! responseChanged && plot == curves.plot)
            return;
        curves.plot = plot;

        auto buildPath = [&](juce::Path& path, auto&& dbAt)
        {
            // Do not clamp out-of-range response samples to the plot floor/ceiling:
            // doing so creates long horizontal traces along the graph edge. Instead,
            // clip each crossing at the boundary and keep only the visible response.
            path.clear();
            path.preallocateSpace(points * 3);
            bool drawing = false;
            float previousDb = dbAt(0);
            auto boundaryPoint = [&](int step, float db)
            {
                return juce::Point<float> { xForHz(curves.hz[(size_t) step], plot),
                    yForDb(juce::jlimit(displayFloor(), displayTop(), db), plot) };
            };
            if (previousDb >= displayFloor() && previousDb <= displayTop())
            {
                path.startNewSubPath(boundaryPoint(0, previousDb));
                drawing = true;
            }
            for (int step = 1; step < points; ++step)
            {
                const float currentDb = dbAt(step);
                const bool previousInside = previousDb >= displayFloor() && previousDb <= displayTop();
                const bool currentInside = currentDb >= displayFloor() && currentDb <= displayTop();
                if (previousInside && currentInside)
                {
                    if (! drawing)
                    {
                        path.startNewSubPath(boundaryPoint(step - 1, previousDb));
                        drawing = true;
                    }
                    path.lineTo(boundaryPoint(step, currentDb));
                }
                else if (previousInside != currentInside)
                {
                    const float boundary = currentDb < displayFloor() || previousDb < displayFloor()
                        ? displayFloor() : displayTop();
                    const float denominator = currentDb - previousDb;
                    const float fraction = std::abs(denominator) > 1.0e-6f
                        ? juce::jlimit(0.0f, 1.0f, (boundary - previousDb) / denominator) : 0.0f;
                    const float crossingHz = curves.hz[(size_t) step - 1]
                        + (curves.hz[(size_t) step] - curves.hz[(size_t) step - 1]) * fraction;
                    const juce::Point<float> crossing { xForHz(crossingHz, plot), yForDb(boundary, plot) };
                    if (previousInside)
                    {
                        if (! drawing)
                            path.startNewSubPath(boundaryPoint(step - 1, previousDb));
                        path.lineTo(crossing);
                        drawing = false;
                    }
                    else
                    {
                        path.startNewSubPath(crossing);
                        path.lineTo(boundaryPoint(step, currentDb));
                        drawing = true;
                    }
                }
                else
                    drawing = false;
                previousDb = currentDb;
            }
        };
        for (int band = 0; band < EqResponse::bandCount; ++band)
            buildPath(curves.bandPaths[(size_t) band], [&](int step) { return curves.bandDb[(size_t) band][(size_t) step]; });
        // Path 0 is stereo plus mid bands, path 1 stereo plus side bands.
        auto combined = [&](int path)
        {
            return [&, path](int step)
            {
                float db = 0.0f;
                for (int band = 0; band < EqResponse::bandCount; ++band)
                {
                    const auto& state = curves.bands[(size_t) band];
                    if (! state.on || (path == 0 && state.channel == 2) || (path == 1 && state.channel == 1))
                        continue;
                    db += curves.bandDb[(size_t) band][(size_t) step];
                }
                return db;
            };
        };
        buildPath(curves.mainPath, combined(0));
        buildPath(curves.sidePath, combined(1));
    }

    // Gain bands sit at their own gain so the node stays under the cursor while dragging;
    // cut bands sit on their own response at the cutoff.
    juce::Point<float> nodeCentre(const Bands& bands, int band, juce::Rectangle<float> plot, double sampleRate) const
    {
        const auto& state = bands[(size_t) band];
        const float db = bandUsesGain(state.type) ? state.gain
            : (float) EqResponse::magnitudeDb(state.coeffs, state.freq, sampleRate);
        return { xForHz(state.freq, plot), yForDb(juce::jlimit(displayFloor(), displayTop(), db), plot) };
    }

    void setParameter(const juce::String& id, float value) { setParameterValue(processor.parameters, id, value); }

    void updateReadout(int band)
    {
        if (band < 0)
            return;
        const int type = EqResponse::allowedType(juce::roundToInt(readValue(processor.parameters, bandId(band, "Type"))));
        juce::String line = bandTypeName(type) + "  "
            + hertz(readValue(processor.parameters, bandId(band, "Freq")));
        if (bandUsesGain(type))
            line += "  " + signedDb(readValue(processor.parameters, bandId(band, "Gain")));
        if (bandUsesQ(type))
            line += "  Q " + juce::String(readValue(processor.parameters, bandId(band, "Q")), 2);
        const int channel = juce::jlimit(0, 2, juce::roundToInt(readValue(processor.parameters, bandId(band, "Mode"))));
        line += channel == 1 ? "  Mid" : (channel == 2 ? "  Side" : "  Stereo");
        if (readValue(processor.parameters, bandId(band, "On")) <= 0.5f)
            line += "  aus";
        readout.setText(line, juce::dontSendNotification);
    }

    M4NUMasterChannelAudioProcessor& processor;
    juce::Label& readout;
    const juce::Image watermark = juce::ImageCache::getFromMemory(BinaryData::m4nuenginewatermark_png, BinaryData::m4nuenginewatermark_pngSize);
    int dragged = -1;
    int hoveredBand = -1;
    int selected = 0;
    bool dragUsesGain = true;
    juce::Point<float> dragPoint, lastMouse;
    float dragQLog = 0.0f;
    Spectrum shownIn {}, shownOut {};
    juce::uint32 lastSpectrumMs = 0;
    bool spectrumPrimed = false;
    bool hovering = false;
    float hoverX = 0.0f;
    juce::Path tracePath;
    int analyzerBands = spectrumBands;
    bool analyzerTilt = false;

    struct CurveCache
    {
        static constexpr int steps = 2048;
        bool valid = false;
        double sampleRate = 0.0;
        juce::Rectangle<float> plot;
        Bands bands;
        std::array<float, steps + 1> hz {};
        std::array<EqResponse::UnitPhase, steps + 1> phases {};
        std::array<std::array<float, steps + 1>, EqResponse::bandCount> bandDb {};
        std::array<juce::Path, EqResponse::bandCount> bandPaths;
        juce::Path mainPath, sidePath;
    };
    CurveCache curves;
};
