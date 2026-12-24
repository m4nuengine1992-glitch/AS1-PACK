#pragma once

#include "../PluginProcessor.h"
#include "../UiSupport.h"
#include "SteelLook.h"
#include <array>
#include <cmath>

namespace Steel
{
// Muted instrument colours. Only measured values carry colour, everything else stays steel.
inline const juce::Colour scaleText { 0xff8b9296 };
inline const juce::Colour scaleStrong { 0xff9fa9ae };
inline const juce::Colour traceLight { 0xffc3ced3 };
inline const juce::Colour traceDark { 0xff6f7d84 };
inline const juce::Colour reduction { 0xffd5d9db };
inline const juce::Colour sibilant { 0xffb8604a };
inline const juce::Colour reading { 0xffd5d9db };

inline void drawInstrumentGlass(juce::Graphics& g, juce::Rectangle<float> area)
{
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0b0d0e), 0.0f, area.getY(), juce::Colour(0xff101314), 0.0f, area.getBottom(), false));
    g.fillRoundedRectangle(area, 8.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.8f), 0.0f, area.getY(),
        juce::Colours::transparentBlack, 0.0f, area.getY() + 10.0f, false));
    g.fillRoundedRectangle(area, 8.0f);
}

// A small label with its value behind it. Returns where the next one can start.
inline float drawReading(juce::Graphics& g, float x, const juce::String& label, const juce::String& value, juce::Colour colour,
    float valueSize, float valueWidth = 0.0f)
{
    g.setFont(font(11.0f, 600));
    g.setColour(juce::Colours::white.withAlpha(0.75f));
    const float labelWidth = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), label);
    g.drawText(label, juce::Rectangle<float>(x, 13.0f, labelWidth + 2.0f, 24.0f), juce::Justification::centredLeft, false);
    x += labelWidth + 7.0f;
    g.setFont(font(valueSize, 600));
    g.setColour(colour);
    const float width = juce::jmax(valueWidth, juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), value));
    g.drawText(value, juce::Rectangle<float>(x, 12.0f, width + 2.0f, 24.0f), juce::Justification::centredLeft, false);
    return x + width + 16.0f;
}

// The voice over time, drawn from its real highest and lowest samples, the brighter core is its average level.
// On sibilants the sharp peaks outside the core are tinted.
class VoiceScreen final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit VoiceScreen(M4NUVOK4LZAudioProcessor& processorToUse) : processor(processorToUse)
    {
        setTooltip("Your voice over the last seconds, after the compressor: peaks dark, average level bright, "
                   "grey is shut out by the gate. Tinted peaks are sibilants.");
        setBufferedToImage(false);
    }

    void tick()
    {
        int received = 0;
        processor.readVoiceSlices([&](const Slice& slice)
        {
            slices[(size_t) write] = slice;
            write = (write + 1) % count;
            filled = juce::jmin(count, filled + 1);
            ++total;
            ++received;
            hold(compShown, compTicks, slice.gateGain > 0.5f && slice.input > 0.003f
                ? juce::Decibels::gainToDecibels(slice.compGain, -60.0f) : 0.0f);
            hold(deEssShown, deEssTicks, -slice.deEssDb);
        });
        const float limiter = juce::jmin(processor.limiterReductionDb[0].load(std::memory_order_relaxed),
            processor.limiterReductionDb[1].load(std::memory_order_relaxed));
        hold(limitShown, limitTicks, limiter);
        for (auto [value, ticks] : { std::pair { &compShown, &compTicks }, { &deEssShown, &deEssTicks }, { &limitShown, &limitTicks } })
            if (--*ticks <= 0)
                *value *= 0.90f;
        if (received > 0 || idle < 60)
            repaint();
        idle = received > 0 ? 0 : juce::jmin(60, idle + 1);
    }

    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        drawInstrumentGlass(g, area);
        const float left = 42.0f, right = area.getRight() - 14.0f;
        const float middle = 196.0f, reach = 138.0f;

        // Time runs to the right edge.
        g.setFont(font(10.0f));
        const float pixelsPerSecond = (right - left) / ((float) count * (float) M4NUVOK4LZAudioProcessor::voiceSliceSeconds);
        for (int second = 0; right - (float) second * pixelsPerSecond > left + 10.0f; ++second)
        {
            const float x = right - (float) second * pixelsPerSecond;
            g.setColour(juce::Colours::white.withAlpha(0.06f));
            g.fillRect(x - 0.25f, middle - reach, 0.5f, 2.0f * reach + 8.0f);
            g.setColour(scaleText);
            g.drawText(second == 0 ? juce::String("0 s") : "-" + juce::String(second) + " s",
                juce::Rectangle<float>(x - (second == 0 ? 30.0f : 15.0f), 348.0f, 30.0f, 14.0f),
                second == 0 ? juce::Justification::centredRight : juce::Justification::centred, false);
        }
        auto line = [&](float y, const juce::String& label, bool strong)
        {
            g.setColour(juce::Colours::white.withAlpha(strong ? 0.15f : 0.06f));
            g.fillRect(left, y - 0.25f, right - left, 0.5f);
            if (label.isEmpty())
                return;
            g.setColour(scaleText);
            g.drawText(label, juce::Rectangle<float>(4.0f, y - 7.0f, left - 12.0f, 14.0f), juce::Justification::centredRight, false);
        };
        for (int db : { 0, -6, -12, -24 })
        {
            const float y = reach * height(juce::Decibels::decibelsToGain((float) db));
            line(middle - y, juce::String(db), db == 0);
            line(middle + y, {}, db == 0);
        }

        drawTraces(g, left, right, middle, reach);
        g.setColour(traceLight.withAlpha(0.45f));
        g.fillRect(left, middle - 0.25f, right - left, 0.5f);

        auto value = [](float db) { return juce::String(std::abs(db) < 0.05f ? 0.0f : db, 1) + " dB"; };
        float x = drawReading(g, 18.0f, "COMP", value(compShown), reduction, 16.0f, 58.0f);
        x = drawReading(g, x, "DE-ESS", value(deEssShown), reduction, 16.0f, 58.0f);
        drawReading(g, x, "LIMIT", value(limitShown), reading, 16.0f, 58.0f);

        if (filled == 0)
        {
            g.setFont(font(14.0f));
            g.setColour(scaleStrong);
            g.drawText("Press play in your DAW to see your voice here", juce::Rectangle<float>(left, 150.0f, right - left, 30.0f), juce::Justification::centred, false);
        }
    }

private:
    using Slice = M4NUVOK4LZAudioProcessor::VoiceSlice;
    static constexpr int count = 1312;
    static constexpr float hissShare = 0.35f; // Share of power above 5 kHz from which a column counts as sibilant.
    using Curve = std::array<float, count>;

    static float height(float gain) { return std::sqrt(juce::jlimit(0.0f, 1.0f, gain)); }

    static void hold(float& shown, int& ticks, float value)
    {
        if (value <= shown)
        {
            shown = value;
            ticks = 45;
        }
    }

    void drawTraces(juce::Graphics& g, float left, float right, float middle, float reach)
    {
        // One column per screen pixel. Columns always hold the same slices, so nothing flickers while the picture scrolls.
        const float scale = juce::jmax(0.1f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const int group = juce::jlimit(1, 16, (int) std::ceil((float) count / ((right - left) * scale) - 0.05f));
        const int columns = count / group - 1;
        const float step = (right - left) / (float) columns;
        const int newest = (int) (total % (juce::uint32) group);

        int first = columns;
        for (int column = columns - 1; column >= 0; --column)
        {
            const int age = newest + (columns - column) * group; // Slices between the end and the start of this column.
            if (age > filled)
                break;
            first = column;
            float high = 0.0f, low = 0.0f, power = 0.0f, hiss = 0.0f, shut = 0.0f;
            for (int i = 0; i < group; ++i)
            {
                const auto& slice = slices[(size_t) ((write - age + i + 2 * count) % count)];
                high = juce::jmax(high, slice.high);
                low = juce::jmin(low, slice.low);
                power += slice.power;
                hiss += slice.hiss;
                if (slice.gateGain < 0.5f)
                    shut = juce::jmax(shut, slice.input);
            }
            const auto at = (size_t) column;
            highs[at] = height(high);
            lows[at] = height(-low);
            cores[at] = juce::jmin(height(std::sqrt(power / (float) group)), highs[at], lows[at]);
            gated[at] = height(shut);
            sibilants[at] = hiss > hissShare * power && juce::jmax(high, -low) > 0.01f;
        }
        if (columns - first < 2)
            return;

        // Upright columns joined to one shape, so there are no seams between them.
        auto columnsBetween = [&](const Curve& up, const Curve& down)
        {
            juce::Path path;
            path.startNewSubPath(left + (float) first * step, middle);
            for (int column = first; column < columns; ++column)
            {
                const float y = middle - juce::jmax(0.25f, up[(size_t) column] * reach);
                path.lineTo(left + (float) column * step, y);
                path.lineTo(left + (float) (column + 1) * step, y);
            }
            for (int column = columns - 1; column >= first; --column)
            {
                const float y = middle + juce::jmax(0.25f, down[(size_t) column] * reach);
                path.lineTo(left + (float) (column + 1) * step, y);
                path.lineTo(left + (float) column * step, y);
            }
            path.closeSubPath();
            return path;
        };
        g.setColour(muted.withAlpha(0.45f));
        g.fillPath(columnsBetween(gated, gated));
        g.setColour(juce::Colour(0xff3d454a));
        g.fillPath(columnsBetween(highs, lows));
        g.setColour(juce::Colour(0xff5f6a70));
        g.fillPath(columnsBetween(cores, cores));

        // Only the peaks of sibilant columns, above and below the core.
        juce::RectangleList<float> peaks;
        for (int column = first; column < columns; ++column)
        {
            const auto at = (size_t) column;
            if (! sibilants[at])
                continue;
            const float x = left + (float) column * step;
            peaks.addWithoutMerging({ x, middle - highs[at] * reach, step * 1.8f, (highs[at] - cores[at]) * reach });
            peaks.addWithoutMerging({ x, middle + cores[at] * reach, step * 1.8f, (lows[at] - cores[at]) * reach });
        }
        g.setColour(juce::Colour(0xff8a4326));
        g.fillRectList(peaks);
    }

    M4NUVOK4LZAudioProcessor& processor;
    std::array<Slice, count> slices {};
    Curve highs {}, lows {}, cores {}, gated {};
    std::array<bool, count> sibilants {};
    juce::uint32 total = 0;
    int write = 0, filled = 0, idle = 0;
    float compShown = 0.0f, deEssShown = 0.0f, limitShown = 0.0f;
    int compTicks = 0, deEssTicks = 0, limitTicks = 0;
};

// Output level per side. The number is the highest peak since the last click.
class OutputMeter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit OutputMeter(M4NUVOK4LZAudioProcessor& processorToUse) : processor(processorToUse)
    {
        setTooltip("Output peak level. The number is the highest peak so far, click to reset it.");
    }

    void tick()
    {
        bool changed = false;
        for (size_t channel = 0; channel < 2; ++channel)
        {
            const float target = processor.outputPeakDb[channel].load(std::memory_order_relaxed);
            const float next = target > shown[channel] ? target : juce::jmax(target, shown[channel] - 0.7f);
            changed = changed || std::abs(next - shown[channel]) > 0.02f;
            shown[channel] = next;
            if (next >= held[channel])
            {
                held[channel] = next;
                ticks[channel] = 90;
            }
            else if (--ticks[channel] <= 0)
                held[channel] = juce::jmax(next, held[channel] - 0.5f);
            if (target > highest)
            {
                highest = target;
                changed = true;
            }
        }
        if (changed)
            repaint();
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        highest = -60.0f;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        drawInstrumentGlass(g, area);
        const float base = area.getHeight() - 34.0f, full = 312.0f;
        juce::ColourGradient level(sibilant, 0.0f, base - full, traceDark, 0.0f, base, false);
        level.addColour(0.05, sibilant);
        level.addColour(0.10, juce::Colour(0xffc3ced3));
        level.addColour(0.26, juce::Colour(0xffc3ced3));
        level.addColour(0.32, juce::Colour(0xffb4c0c6));
        for (size_t channel = 0; channel < 2; ++channel)
        {
            const float x = channel == 0 ? 9.0f : 23.0f;
            const float lit = position(shown[channel]) * full;
            g.setColour(juce::Colour(0xff171b1d));
            g.fillRect(x, base - full, 11.0f, full);
            g.setGradientFill(level);
            g.fillRect(x, base - lit, 11.0f, lit);
            if (held[channel] > -59.0f)
            {
                g.setColour(held[channel] > -0.05f ? sibilant : reading);
                g.fillRect(x, base - position(held[channel]) * full - 0.8f, 11.0f, 1.6f);
            }
        }
        g.setFont(font(10.0f));
        g.setColour(scaleText);
        for (int db : { 0, -3, -6, -12, -18, -24, -36, -48 })
        {
            const float y = base - position((float) db) * full;
            g.fillRect(37.0f, y - 0.25f, 4.0f, 0.5f);
            g.drawText(juce::String(db), juce::Rectangle<float>(41.0f, y - 7.0f, area.getRight() - 46.0f, 14.0f), juce::Justification::centredRight, false);
        }
        g.setFont(font(13.0f, 600));
        g.setColour(highest > -0.05f ? sibilant : reading);
        g.drawText(highest <= -59.9f ? juce::String("-inf") : juce::String(highest, 1), area.withTop(area.getBottom() - 26.0f).withTrimmedBottom(4.0f),
            juce::Justification::centred, false);
    }

private:
    static float position(float db)
    {
        static constexpr float level[] { -60.0f, -48.0f, -24.0f, -12.0f, -6.0f, 0.0f };
        static constexpr float place[] { 0.0f, 0.15f, 0.46f, 0.72f, 0.86f, 1.0f };
        for (int i = 1; i < 6; ++i)
            if (db <= level[i])
                return juce::jmax(0.0f, juce::jmap(db, level[i - 1], level[i], place[i - 1], place[i]));
        return 1.0f;
    }

    M4NUVOK4LZAudioProcessor& processor;
    std::array<float, 2> shown { -60.0f, -60.0f }, held { -60.0f, -60.0f };
    std::array<int, 2> ticks {};
    float highest = -60.0f;
};
}
