#pragma once

#include "PluginProcessor.h"
#include "UiSupport.h"
#include <array>
#include <cmath>

using namespace Ui;

class EqGraph final : public juce::Component
{
public:
    EqGraph(M4NUMasterChannelAudioProcessor& processorToUse, juce::Label& readoutToUse)
        : processor(processorToUse), readout(readoutToUse)
    {
        readout.setText({}, juce::dontSendNotification);
        clipPath.preallocateSpace(16);
        traceFillPath.preallocateSpace(8192);
        traceOutPath.preallocateSpace(8192);
        traceInPath.preallocateSpace(8192);
        tracePeakPath.preallocateSpace(8192);
        traceReferencePath.preallocateSpace(8192);
        for (auto& path : curves.bandPaths)
            path.preallocateSpace((CurveCache::steps + 1) * 3);
        curves.mainPath.preallocateSpace((CurveCache::steps + 1) * 3);
        curves.sidePath.preallocateSpace((CurveCache::steps + 1) * 3);
    }

    void cycleResolution()
    {
        analyzerBands = analyzerBands == 192 ? 64 : (analyzerBands == 64 ? 128 : 192);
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
        auto bounds = getLocalBounds().toFloat();
        clipPath.clear();
        clipPath.addRoundedRectangle(bounds, 4.0f);
        g.saveState();
        g.reduceClipRegion(clipPath);

        g.setColour(inset);
        g.fillRect(bounds);
        juce::ColourGradient metal(panel, bounds.getX(), bounds.getY(),
            bg, bounds.getX(), bounds.getBottom(), false);
        g.setGradientFill(metal);
        g.fillRect(bounds);

        auto plot = plotBounds();
        const double sampleRate = currentSampleRate();
        const auto bands = readBands(sampleRate);
        g.setColour(juce::Colour(0xff0e1113));
        g.fillRect(plot);

        const float topDb = displayTop();
        const float floorDb = displayFloor();
        auto drawEqTick = [&](float db)
        {
            const float y = yForDb(db, plot);
            g.setColour(gunmetal.withAlpha(db == 0.0f ? 0.0f : 0.7f));
            g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
            g.setColour(silver);
            g.setFont(font(10.0f));
            drawTextAt(g, (db > 0 ? "+" : "") + juce::String(juce::roundToInt(db)),
                bounds.getX() + 1.0f, y - 6.0f, 26.0f, 12.0f, juce::Justification::centredRight, false);
        };
        for (float db = 6.0f; db <= topDb + 0.1f; db += 6.0f)
            drawEqTick(db);
        for (float db = -6.0f; db >= floorDb - 0.1f; db -= 6.0f)
            drawEqTick(db);
        g.setColour(silver.withAlpha(0.55f));
        g.drawHorizontalLine(juce::roundToInt(yForDb(0.0f, plot)), plot.getX(), plot.getRight());
        g.setColour(silver);
        g.setFont(font(10.0f, true));
        drawTextAt(g, "0", bounds.getX() + 1.0f, yForDb(0.0f, plot) - 6.0f, 26.0f, 12.0f, juce::Justification::centredRight, false);

        for (float hz : { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f })
        {
            const float x = xForHz(hz, plot);
            g.setColour(gunmetal.withAlpha(hz == 1000.0f ? 0.95f : 0.62f));
            g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
            g.setColour(silver);
            g.setFont(font(10.0f));
            drawTextAt(g, hz >= 1000.0f ? juce::String(juce::roundToInt(hz / 1000.0f)) + "k" : juce::String(juce::roundToInt(hz)),
                x - 16.0f, plot.getBottom() + 2.0f, 32.0f, 12.0f, juce::Justification::centred, false);
        }

        struct Region { float hz; const char* name; };
        const Region regions[] {
            { 35.0f, "SUB" }, { 120.0f, "BASS" }, { 350.0f, "LOW MID" }, { 1000.0f, "MID" },
            { 3500.0f, "HIGH MID" }, { 8500.0f, "HIGH" }, { 15000.0f, "AIR" }
        };
        g.setFont(font(9.0f, true));
        g.setColour(silver.withAlpha(0.72f));
        for (const auto& region : regions)
            drawTextAt(g, region.name, xForHz(region.hz, plot) - 28.0f, plot.getY() + 2.0f, 56.0f, 11.0f,
                juce::Justification::centred, false);

        auto spectrumY = [&](float db)
        {
            const float amount = juce::jlimit(0.0f, 1.0f, (db + 72.0f) / 72.0f);
            return plot.getBottom() - amount * plot.getHeight();
        };
        const int spectrumBands = M4NUMasterChannelAudioProcessor::spectrumBandCount;
        const auto now = juce::Time::getMillisecondCounter();
        const float frameMs = lastSpectrumMs == 0 ? 16.0f : (float) juce::jlimit(1u, 80u, now - lastSpectrumMs);
        lastSpectrumMs = now;
        const float follow = 1.0f - std::exp(-frameMs / 36.0f);
        const float decay = lastPeakMs == 0 ? 0.0f : 0.008f * frameMs;
        lastPeakMs = now;
        for (int band = 0; band < spectrumBands; ++band)
        {
            const float targetOut = processor.outputSpectrumDb[(size_t) band].load(std::memory_order_relaxed);
            const float targetIn = processor.spectrumDb[(size_t) band].load(std::memory_order_relaxed);
            if (! spectrumPrimed)
            {
                shownOut[(size_t) band] = targetOut;
                shownIn[(size_t) band] = targetIn;
                peakOut[(size_t) band] = targetOut;
            }
            else
            {
                shownOut[(size_t) band] += (targetOut - shownOut[(size_t) band]) * follow;
                shownIn[(size_t) band] += (targetIn - shownIn[(size_t) band]) * follow;
            }
            peakOut[(size_t) band] = shownOut[(size_t) band] >= peakOut[(size_t) band]
                ? shownOut[(size_t) band] : juce::jmax(shownOut[(size_t) band], peakOut[(size_t) band] - decay);
        }
        spectrumPrimed = true;

        auto bandHz = [&](int band)
        {
            return 20.0f * std::pow(1000.0f, ((float) band + 0.5f) / (float) spectrumBands);
        };
        auto weighted = [&](float db, float hz)
        {
            if (! analyzerTilt || db <= -70.0f)
                return db;
            return db + 3.0f * std::log2(juce::jmax(20.0f, hz) / 1000.0f);
        };
        auto displayValue = [&](const std::array<float, M4NUMasterChannelAudioProcessor::spectrumBandCount>& values, int displayBand)
        {
            // Fractional grouping: 192 source bands spread evenly over 64, 128 or 192 display bands.
            const int first = juce::jlimit(0, spectrumBands - 1, displayBand * spectrumBands / analyzerBands);
            const int last = juce::jlimit(first, spectrumBands - 1, (displayBand + 1) * spectrumBands / analyzerBands - 1);
            float peak = -72.0f;
            float hz = bandHz(first);
            for (int band = first; band <= last; ++band)
            {
                if (values[(size_t) band] > peak)
                {
                    peak = values[(size_t) band];
                    hz = bandHz(band);
                }
            }
            return weighted(peak, hz);
        };
        auto spectrumAt = [&](const std::array<float, M4NUMasterChannelAudioProcessor::spectrumBandCount>& values, float hz)
        {
            const float proportion = std::log(juce::jlimit(20.0f, 20000.0f, hz) / 20.0f) / std::log(1000.0f);
            const float position = juce::jlimit(0.0f, (float) analyzerBands - 1.0f, proportion * (float) analyzerBands - 0.5f);
            const int left = (int) std::floor(position);
            const int right = juce::jmin(analyzerBands - 1, left + 1);
            const float fraction = position - (float) left;
            return displayValue(values, left) + (displayValue(values, right) - displayValue(values, left)) * fraction;
        };
        auto buildTrace = [&](juce::Path& path,
            const std::array<float, M4NUMasterChannelAudioProcessor::spectrumBandCount>& values, bool closeFill)
        {
            path.clear();
            const int columns = juce::jmax(2, juce::roundToInt(plot.getWidth()));
            bool started = false;
            float firstX = plot.getX();
            float lastX = plot.getX();
            for (int column = 0; column <= columns; ++column)
            {
                const float x = plot.getX() + plot.getWidth() * (float) column / (float) columns;
                const float db = spectrumAt(values, hzFromX(x, plot));
                if (db <= -70.5f)
                {
                    if (started && closeFill)
                    {
                        path.lineTo(lastX, plot.getBottom());
                        path.lineTo(firstX, plot.getBottom());
                        path.closeSubPath();
                    }
                    started = false;
                    continue;
                }
                const float y = spectrumY(db);
                if (! started)
                {
                    if (closeFill)
                    {
                        path.startNewSubPath(x, plot.getBottom());
                        path.lineTo(x, y);
                    }
                    else
                        path.startNewSubPath(x, y);
                    firstX = x;
                    started = true;
                }
                else
                    path.lineTo(x, y);
                lastX = x;
            }
            if (started && closeFill)
            {
                path.lineTo(lastX, plot.getBottom());
                path.lineTo(firstX, plot.getBottom());
                path.closeSubPath();
            }
        };

        g.saveState();
        g.reduceClipRegion(plot.toNearestInt());
        g.setColour(gunmetal.withAlpha(0.45f));
        for (float db = -12.0f; db >= -60.0f; db -= 12.0f)
            g.drawHorizontalLine(juce::roundToInt(spectrumY(db)), plot.getX(), plot.getRight());

        buildTrace(traceFillPath, shownOut, true);
        juce::ColourGradient spectrumFill(silver.withAlpha(0.22f), plot.getX(), plot.getY(),
            silver.withAlpha(0.03f), plot.getX(), plot.getBottom(), false);
        g.setGradientFill(spectrumFill);
        g.fillPath(traceFillPath);
        // Angular joins preserve narrow spectral peaks instead of rounding them off.
        g.setColour(silver.withAlpha(0.62f));
        buildTrace(traceOutPath, shownOut, false);
        g.strokePath(traceOutPath, juce::PathStrokeType(1.2f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
        g.setColour(dim.withAlpha(0.7f));
        buildTrace(traceInPath, shownIn, false);
        g.strokePath(traceInPath, juce::PathStrokeType(1.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
        g.setColour(silver.withAlpha(0.48f));
        buildTrace(tracePeakPath, peakOut, false);
        g.strokePath(tracePeakPath, juce::PathStrokeType(1.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));

        if (processor.hasReference())
        {
            const float liveLevel = processor.outputLufsS.load(std::memory_order_relaxed);
            const float referenceLevel = processor.referenceLevelDb.load(std::memory_order_relaxed);
            const float shift = liveLevel > -69.0f && referenceLevel > -69.0f ? liveLevel - referenceLevel : 0.0f;
            std::array<float, M4NUMasterChannelAudioProcessor::spectrumBandCount> shifted {};
            for (int band = 0; band < spectrumBands; ++band)
                shifted[(size_t) band] = processor.referenceSpectrumDb[(size_t) band].load(std::memory_order_relaxed) + shift;
            g.setColour(accentDeep.withAlpha(0.9f));
            buildTrace(traceReferencePath, shifted, false);
            g.strokePath(traceReferencePath, juce::PathStrokeType(1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        if (hovering)
        {
            const float x = juce::jlimit(plot.getX(), plot.getRight(), hoverX);
            g.setColour(silver.withAlpha(0.22f));
            g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
        }

        g.setFont(font(9.0f));
        for (float db : { 0.0f, -12.0f, -24.0f, -36.0f, -48.0f, -60.0f, -72.0f })
        {
            const float y = spectrumY(db);
            g.setColour(dim);
            const float labelY = juce::jlimit(plot.getY() + 2.0f, plot.getBottom() - 12.0f, y - 6.0f);
            drawTextAt(g, juce::String(juce::roundToInt(db)), plot.getRight() + 2.0f, labelY, 24.0f, 12.0f, juce::Justification::centredLeft, false);
        }
        g.setColour(silver);
        g.setFont(font(8.0f, true));
        const int monitorMode = juce::roundToInt(readValue(processor.parameters, "monitorMode"));
        drawTextAt(g, monitorMode <= 0 ? juce::String("OUT") : monitorModeName(monitorMode), plot.getX() + 4.0f, plot.getBottom() - 14.0f, 36.0f, 10.0f, juce::Justification::centredLeft, false);
        g.setColour(dim);
        drawTextAt(g, "IN", plot.getX() + 40.0f, plot.getBottom() - 14.0f, 18.0f, 10.0f, juce::Justification::centredLeft, false);
        if (processor.hasReference())
        {
            g.setColour(accentDeep);
            drawTextAt(g, "REF", plot.getX() + 60.0f, plot.getBottom() - 14.0f, 24.0f, 10.0f, juce::Justification::centredLeft, false);
        }
        g.setColour(dim);
        g.setFont(font(8.0f, true));
        drawTextAt(g, juce::String(analyzerBands) + (analyzerTilt ? "  TILT" : "  FLAT"),
            plot.getRight() - 62.0f, plot.getBottom() - 14.0f, 58.0f, 10.0f, juce::Justification::centredRight, false);

        updateCurves(bands, sampleRate, plot);
        for (int band = 0; band < EqResponse::bandCount; ++band)
        {
            const auto& state = bands[(size_t) band];
            if (! state.on || (bandUsesGain(state.type) && std::abs(state.gain) < 0.05f))
                continue;
            const bool active = band == dragged;
            g.setColour(accentDeep.withAlpha(active ? 0.75f : 0.38f));
            g.strokePath(curves.bandPaths[(size_t) band],
                juce::PathStrokeType(active ? 1.5f : 1.1f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
        }
        g.setColour(accent.withAlpha(0.2f));
        g.strokePath(curves.mainPath, juce::PathStrokeType(3.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
        g.setColour(accent);
        g.strokePath(curves.mainPath, juce::PathStrokeType(1.7f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
        if (splitResponse(bands))
        {
            g.setColour(silver);
            g.strokePath(curves.sidePath, juce::PathStrokeType(1.25f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
        }
        g.restoreState();

        for (int band = 0; band < EqResponse::bandCount; ++band)
        {
            const auto& state = bands[(size_t) band];
            const bool on = state.on;
            const auto centre = nodeCentre(bands, band, plot, sampleRate);
            g.setColour(accent.withAlpha(on ? 0.18f : 0.06f));
            g.fillEllipse(juce::Rectangle<float>(15.0f, 15.0f).withCentre(centre));
            g.setColour(juce::Colours::black.withAlpha(0.55f));
            g.fillEllipse(juce::Rectangle<float>(10.0f, 10.0f).withCentre(centre.translated(1.0f, 1.6f)));
            juce::ColourGradient orb(on ? accentBright : dim, centre.x - 2.2f, centre.y - 3.0f,
                on ? accentDeep : gunmetal, centre.x + 3.0f, centre.y + 3.4f, true);
            g.setGradientFill(orb);
            g.fillEllipse(juce::Rectangle<float>(10.0f, 10.0f).withCentre(centre));
            g.setColour(on ? accent : silver.withAlpha(0.35f));
            g.drawEllipse(juce::Rectangle<float>(10.0f, 10.0f).withCentre(centre), 1.0f);

            const bool showLabel = band == dragged || band == hoveredBand;
            if (! showLabel)
                continue;
            g.setColour(accentBright.withAlpha(0.8f));
            g.drawEllipse(juce::Rectangle<float>(16.0f, 16.0f).withCentre(centre), 1.0f);
            juce::String label = hertz(state.freq);
            if (bandUsesGain(state.type))
                label += "  " + signedDb(state.gain);
            else
                label += "  Q " + juce::String(state.q, 2);
            g.setFont(font(10.0f, true));
            g.setColour(on ? text : dim);
            const float labelY = centre.y < plot.getCentreY() ? centre.y + 9.0f : centre.y - 21.0f;
            drawTextAt(g, label, juce::jlimit(plot.getX(), plot.getRight() - 88.0f, centre.x - 44.0f), labelY, 88.0f, 12.0f,
                juce::Justification::centred, false);
        }

        g.restoreState();
        g.setColour(gunmetal.withAlpha(0.8f));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        const auto bands = readBands(currentSampleRate());
        dragged = bandAt(bands, event.position);
        if (dragged < 0)
            return;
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
            return;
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
        readout.setText(frequency + "    IN " + juce::String(inDb, 1) + " dBFS    OUT " + juce::String(outDb, 1) + " dBFS",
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
    static void drawTextAt(juce::Graphics& g, const juce::String& label, float x, float y, float w, float h,
        juce::Justification justification, bool useEllipses)
    {
        g.drawText(label, juce::Rectangle<float>(x, y, w, h), justification, useEllipses);
    }

    static juce::String bandId(int band, const char* suffix) { return EqResponse::bandParameterId(band, suffix); }

    juce::Rectangle<float> plotBounds() const
    {
        auto plot = getLocalBounds().toFloat();
        plot.removeFromLeft(28.0f);
        plot.removeFromRight(26.0f);
        plot.removeFromTop(14.0f);
        plot.removeFromBottom(16.0f);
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

    struct BandView
    {
        bool on = false;
        int type = 0;
        int channel = 0;
        float freq = 1000.0f, gain = 0.0f, q = 0.71f;
        EqResponse::Coeffs coeffs {};
    };
    using Bands = std::array<BandView, EqResponse::bandCount>;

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
            state.type = EqResponse::allowedType(band, juce::roundToInt(readValue(processor.parameters, bandId(band, "Type"))));
            state.channel = juce::jlimit(0, 2, juce::roundToInt(readValue(processor.parameters, bandId(band, "Mode"))));
            state.freq = readValue(processor.parameters, bandId(band, "Freq"));
            state.gain = readValue(processor.parameters, bandId(band, "Gain"));
            state.q = readValue(processor.parameters, bandId(band, "Q"));
            state.coeffs = EqResponse::makeBand(state.type, sampleRate, state.freq, state.q, state.gain);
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

        auto pointAt = [&](int step, float db)
        {
            return juce::Point<float> { xForHz(curves.hz[(size_t) step], plot),
                yForDb(juce::jlimit(displayFloor(), displayTop(), db), plot) };
        };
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
        const int type = EqResponse::allowedType(band, juce::roundToInt(readValue(processor.parameters, bandId(band, "Type"))));
        juce::String line = bandTypeName(type) + "  "
            + hertz(readValue(processor.parameters, bandId(band, "Freq")));
        if (bandUsesGain(type))
            line += "  " + signedDb(readValue(processor.parameters, bandId(band, "Gain")));
        if (bandUsesQ(type))
            line += "  Q " + juce::String(readValue(processor.parameters, bandId(band, "Q")), 2);
        const int channel = juce::jlimit(0, 2, juce::roundToInt(readValue(processor.parameters, bandId(band, "Mode"))));
        line += channel == 1 ? "  MID" : (channel == 2 ? "  SIDE" : "  STEREO");
        if (readValue(processor.parameters, bandId(band, "On")) <= 0.5f)
            line += "  bypassed";
        readout.setText(line, juce::dontSendNotification);
    }

    M4NUMasterChannelAudioProcessor& processor;
    juce::Label& readout;
    int dragged = -1;
    int hoveredBand = -1;
    bool dragUsesGain = true;
    juce::Point<float> dragPoint, lastMouse;
    float dragQLog = 0.0f;
    std::array<float, M4NUMasterChannelAudioProcessor::spectrumBandCount> peakOut {};
    std::array<float, M4NUMasterChannelAudioProcessor::spectrumBandCount> shownIn {}, shownOut {};
    juce::uint32 lastPeakMs = 0;
    juce::uint32 lastSpectrumMs = 0;
    bool spectrumPrimed = false;
    bool hovering = false;
    float hoverX = 0.0f;
    juce::Path clipPath, traceFillPath, traceOutPath, traceInPath, tracePeakPath, traceReferencePath;
    int analyzerBands = 192;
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
