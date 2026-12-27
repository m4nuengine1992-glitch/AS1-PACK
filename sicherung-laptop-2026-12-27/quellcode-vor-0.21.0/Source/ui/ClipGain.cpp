// The volume line inside the audio clips of the ArrangeView.

#include "ArrangeView.h"
#include "../engine/AudioAnalysis.h"

namespace
{
/** Most of the height is for the range that matters. 1 is the top. */
float toHeight (float gain) noexcept
{
    return gain >= -24.0f ? 0.15f + (gain + 24.0f) / 36.0f * 0.85f : juce::jmax (0.0f, (gain - Clip::lowestLineGain) / 36.0f * 0.15f);
}

float fromHeight (float height) noexcept
{
    const float gain = height >= 0.15f ? (height - 0.15f) / 0.85f * 36.0f - 24.0f : Clip::lowestLineGain + height / 0.15f * 36.0f;
    return juce::jlimit (Clip::lowestLineGain, Clip::highestLineGain, std::abs (gain) < 0.4f ? 0.0f : gain);
}

juce::Rectangle<float> getLineArea (juce::Rectangle<int> clipBounds)    { return clipBounds.toFloat().withTrimmedTop (17.0f).withTrimmedBottom (4.0f); }
}

void ArrangeView::showGainLines (bool shouldShow)
{
    gainLines = shouldShow;
    repaint();
}

ArrangeView::GainHit ArrangeView::hitTestGainLine (const Clip& clip, juce::Rectangle<int> bounds, juce::Point<int> position) const
{
    if (! gainLines || bounds.getWidth() < 24)
        return {};

    const auto area = getLineArea (bounds);
    GainHit hit;
    float nearest = 8.0f;

    for (int i = 0; i < (int) clip.gainCurve.points.size(); ++i)
    {
        const auto& point = clip.gainCurve.points[(size_t) i];

        if (const double time = clip.toTime (point.time); time < clip.start - 1.0e-6 || time > clip.end + 1.0e-6)
            continue;
        else if (const float distance = position.toFloat().getDistanceFrom ({ (float) toX (time), area.getBottom() - toHeight (point.value) * area.getHeight() }); distance < nearest)
        {
            nearest = distance;
            hit = { true, i };
        }
    }

    if (! hit.isOnLine)
        hit.isOnLine = std::abs ((float) position.y - (area.getBottom() - toHeight (clip.gainCurve.getValue (clip.toFileTime (toTime (position.x)), 0.0f)) * area.getHeight())) <= 6.0f;

    return hit;
}

void ArrangeView::startGain (const juce::MouseEvent& e, const Clip& clip, GainHit hit)
{
    const double fileTime = clip.toFileTime (dragTime);
    dragOriginal = clip;
    drag = Drag::gain;
    dragIndex = lastDragIndex = hit.point;

    if (e.mods.isPopupMenu() || e.getNumberOfClicks() > 1)
    {
        // The first click of two may just have made the point.
        if (hit.point >= 0 && (e.mods.isPopupMenu() || ! pointIsNew))
            editGain ([&] (Clip& c) { c.gainCurve.points.erase (c.gainCurve.points.begin() + hit.point); }, {});

        drag = Drag::none;
        return;
    }

    pointIsNew = hit.point < 0;

    if (hit.point >= 0)
        return;

    session.finishGesture();

    if (e.mods.isShiftDown())
    {
        // The whole syllable at once
        if (const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (clip.file)); reader != nullptr)
            if (const auto range = AudioAnalysis::findSound (*reader, fileTime); range.getLength() > 0.01)
            {
                dragIndex = (int) dragOriginal.addGainStep (range.getStart(), range.getEnd());
                lastDragIndex = dragIndex + 1;
            }

        if (dragIndex < 0)
        {
            drag = Drag::none;
            return;
        }
    }
    else
        dragIndex = lastDragIndex = (int) dragOriginal.gainCurve.add ({ fileTime, dragOriginal.gainCurve.getValue (fileTime, 0.0f) });

    editGain ([&] (Clip& c) { c.gainCurve = dragOriginal.gainCurve; }, "gain");
}

void ArrangeView::dragGain (const juce::MouseEvent& e)
{
    auto curve = dragOriginal.gainCurve;
    auto& points = curve.points;

    if (dragIndex < 0 || lastDragIndex >= (int) points.size())
        return;

    const auto area = getLineArea (getClipBounds (dragOriginal.start, dragOriginal.end, dragTrack));
    const float value = fromHeight (juce::jlimit (0.0f, 1.0f, toHeight (points[(size_t) dragIndex].value) - (float) e.getDistanceFromDragStartY() / area.getHeight()));

    for (int i = dragIndex; i <= lastDragIndex; ++i)
        points[(size_t) i].value = value;

    if (dragIndex == lastDragIndex)
    {
        const auto index = (size_t) dragIndex;
        const double low = index > 0 ? points[index - 1].time : 0.0, high = index + 1 < points.size() ? points[index + 1].time : dragOriginal.fileLength / dragOriginal.stretch;
        points[index].time = juce::jlimit (low, juce::jmax (low, high), points[index].time + dragOriginal.toFileTime (toTime (e.x)) - dragOriginal.toFileTime (dragTime));
    }

    editGain ([&] (Clip& c) { c.gainCurve = curve; }, "gain");
}

void ArrangeView::editGain (const std::function<void (Clip&)>& change, const juce::String& mergeKey)
{
    session.edit ([&] (Song& s)
    {
        if (auto* clip = s.findClip (dragOriginal.id))
            change (*clip);
    }, mergeKey);
}

void ArrangeView::paintGainLine (juce::Graphics& g, const Clip& clip, juce::Rectangle<int> bounds)
{
    if (! gainLines || bounds.getWidth() < 24)
        return;

    const auto area = getLineArea (bounds);
    const auto toY = [&] (float gain) { return area.getBottom() - toHeight (gain) * area.getHeight(); };
    const auto visible = area.getIntersection (getLanes().toFloat());
    const bool empty = clip.gainCurve.isEmpty();
    juce::Path line;
    bool started = false; // a path that has only been started still counts as empty

    for (float x = visible.getX(); x < visible.getRight() + 2.0f; x += 2.0f)
    {
        const float y = toY (clip.gainCurve.getValue (clip.toFileTime (toTime ((int) x)), 0.0f));

        if (! std::exchange (started, true))
            line.startNewSubPath (x, y);
        else
            line.lineTo (x, y);
    }

    if (! empty) // set off from the wave behind it
    {
        g.setColour (Colours::lane.withAlpha (0.8f));
        g.strokePath (line, juce::PathStrokeType (3.6f));
    }

    g.setColour (Colours::text.withAlpha (empty ? 0.55f : 1.0f));
    g.strokePath (line, juce::PathStrokeType (1.4f));

    for (int i = 0; i < (int) clip.gainCurve.points.size(); ++i)
    {
        const auto& point = clip.gainCurve.points[(size_t) i];
        const double time = clip.toTime (point.time);

        if (time < clip.start - 1.0e-6 || time > clip.end + 1.0e-6)
            continue;

        const bool held = drag == Drag::gain && clip.id == dragOriginal.id && i >= dragIndex && i <= lastDragIndex;
        const juce::Point<float> centre ((float) toX (time), toY (point.value));
        g.setColour (Colours::lane.withAlpha (0.8f));
        g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (centre));
        g.setColour (held ? juce::Colours::white : Colours::text);
        g.fillEllipse (juce::Rectangle<float> (held ? 9.0f : 7.0f, held ? 9.0f : 7.0f).withCentre (centre));

        if (held && i == dragIndex)
        {
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            const auto text = point.value <= Clip::lowestLineGain ? juce::String ("stumm") : (point.value > 0.0f ? "+" : "") + juce::String (point.value, 1).replaceCharacter ('.', ',') + " dB";
            g.drawText (text, juce::Rectangle<float> (80.0f, 14.0f).withPosition (centre.x + 8.0f, juce::jmax ((float) bounds.getY() + 14.0f, centre.y - 15.0f)), juce::Justification::centredLeft);
        }
    }
}
