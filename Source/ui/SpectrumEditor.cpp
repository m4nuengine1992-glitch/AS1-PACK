#include "SpectrumEditor.h"
#include "Shortcuts.h"

#include <juce_dsp/juce_dsp.h>

SpectrumEditor::SpectrumEditor (Session& s, PlaybackEngine& e) : session (s), engine (e)
{
    formats.registerBasicFormats();
    erase.setButtonText (utf8 ("Löschen"));

    const auto setUp = [this] (juce::Button& button, const juce::String& tooltip, std::function<void()> action)
    {
        button.setTooltip (tooltip);
        button.onClick = std::move (action);
        button.setWantsKeyboardFocus (false);
        addAndMakeVisible (button);
    };

    setUp (clicks, utf8 ("Digitale Klickgeräusche entfernen (Auswahl oder ganzer Clip)"), [this]
    {
        repair ([range = getRange()] (auto& audio, double rate)
        {
            const int count = AudioRepair::removeClicks (audio, rate, range);
            return count == 0 ? juce::String() : juce::String (count) + utf8 (" Klickgeräusche entfernt");
        }, utf8 ("Keine Klickgeräusche gefunden"));
    });
    setUp (smacks, utf8 ("Mundgeräusche in Pausen entfernen (Auswahl oder ganzer Clip)"), [this]
    {
        repair ([range = getRange()] (auto& audio, double rate)
        {
            const int count = AudioRepair::removeSmacks (audio, rate, range);
            return count == 0 ? juce::String() : juce::String (count) + utf8 (" Mundgeräusche entfernt");
        }, utf8 ("Keine Mundgeräusche gefunden"));
    });
    setUp (hum, utf8 ("Netzbrummen einschließlich Obertönen aus der gesamten Aufnahme entfernen"), [this]
    {
        repair ([] (auto& audio, double rate)
        {
            const auto removed = AudioRepair::removeHum (audio, rate);
            return removed.empty() ? juce::String() : "Netzbrummen bei " + juce::String (juce::roundToInt (removed.front())) + " Hz entfernt, " + juce::String ((int) removed.size()) + utf8 (" Frequenzen");
        }, "Kein Netzbrummen gefunden");
    });
    setUp (healing, utf8 ("Auswahl anhand der umgebenden Audiodaten rekonstruieren, z. B. bei Husten oder Störgeräuschen"), [this]
    {
        repair ([r = region] (auto& audio, double rate) { AudioRepair::heal (audio, rate, r); return juce::String ("Auswahl repariert"); }, {});
    });
    setUp (softer, "Auswahl um 6 dB absenken", [this]
    {
        repair ([r = region] (auto& audio, double rate) { AudioRepair::change (audio, rate, r, -6.0f); return juce::String ("Um 6 dB abgesenkt"); }, {});
    });
    setUp (erase, {}, [this] { eraseSelection(); });
    Shortcuts::get().setTip (erase, utf8 ("Auswahl vollständig entfernen"), Action::remove);
    setUp (close, {}, [this] { if (onClose) onClose(); });
    Shortcuts::get().setTip (close, utf8 ("Schließen"), Action::spectrum);

    info.setColour (juce::Label::textColourId, Colours::dim);
    info.setFont (juce::FontOptions (13.0f));
    info.setJustificationType (juce::Justification::centredRight);
    info.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (info);
    setMouseCursor (juce::MouseCursor::CrosshairCursor);
    updateButtons();
}

const Clip* SpectrumEditor::getClip() const
{
    for (const auto& track : session.getSong().tracks)
        for (const auto& clip : track.clips)
            if (clip.id == clipID)
                return &clip;

    return nullptr;
}

void SpectrumEditor::setTarget (juce::int64 newClipID)
{
    if (clipID == newClipID)
    {
        repaint();
        return;
    }

    clipID = newClipID;
    hasRegion = false;
    updateButtons();

    if (const auto* clip = getClip())
    {
        viewStart = clip->start;
        viewEnd = clip->end;
    }

    repaint();
}

void SpectrumEditor::updateButtons()
{
    for (auto* button : { &healing, &softer, &erase })
        button->setEnabled (hasRegion);
}

void SpectrumEditor::showInfo (const juce::String& text)     { info.setText (text, juce::dontSendNotification); }

double SpectrumEditor::toTime (float x) const
{
    const auto view = getView();
    return viewStart + (viewEnd - viewStart) * (x - (float) view.getX()) / juce::jmax (1, view.getWidth());
}

float SpectrumEditor::toX (double time) const
{
    const auto view = getView();
    return (float) (view.getX() + juce::jlimit (-10.0, 11.0, (time - viewStart) / juce::jmax (1.0e-6, viewEnd - viewStart)) * view.getWidth());
}

double SpectrumEditor::toFrequency (float y) const
{
    const auto view = getView();
    return lowest * std::pow (highest / lowest, juce::jlimit (0.0, 1.0, (double) ((float) view.getBottom() - y) / juce::jmax (1, view.getHeight())));
}

float SpectrumEditor::toY (double frequency) const
{
    const auto view = getView();
    return (float) (view.getBottom() - view.getHeight() * juce::jlimit (0.0, 1.0, std::log (juce::jmax (1.0, frequency) / lowest) / std::log (highest / lowest)));
}

juce::Range<double> SpectrumEditor::getRange() const
{
    if (hasRegion)
        return { region.from, region.to };

    const auto* clip = getClip();
    return clip != nullptr ? juce::Range<double>::between (clip->toFileTime (clip->start), clip->toFileTime (clip->end)) : juce::Range<double>();
}

bool SpectrumEditor::eraseSelection()
{
    if (! hasRegion)
        return false;

    repair ([r = region] (auto& audio, double rate) { AudioRepair::change (audio, rate, r, -200.0f); return juce::String ("Auswahl entfernt"); }, {});
    return true;
}

void SpectrumEditor::repair (const Change& change, const juce::String& nothingFound)
{
    const auto* clip = getClip();

    if (clip == nullptr || session.isRecording())
        return;

    juce::String done;
    juce::MouseCursor::showWaitCursor();
    const auto result = session.repair (clip->file, [&] (auto& audio, double rate)
    {
        done = change (audio, rate);
        return done.isNotEmpty();
    });
    juce::MouseCursor::hideWaitCursor();

    if (result.failed() && onProblem)
        onProblem (result.getErrorMessage());

    showInfo (result.failed() ? juce::String() : done.isNotEmpty() ? done : nothingFound);
    repaint();
}

//==============================================================================
void SpectrumEditor::update()
{
    const int x = juce::roundToInt (toX (engine.getPositionSeconds()));

    if (x != playhead)
    {
        const auto view = getView();
        repaint (playhead - 1, view.getY(), 3, view.getHeight());
        playhead = x;
        repaint (playhead - 1, view.getY(), 3, view.getHeight());
    }
}

void SpectrumEditor::render()
{
    const auto view = getView();
    const auto* clip = getClip();

    if (clip == nullptr || view.getWidth() < 10 || view.getHeight() < 10)
        return;

    // Volume and fades do not show here, only what the file holds.
    auto now = Clip();
    now.file = clip->file;
    now.fileStart = clip->fileStart;
    now.fileLength = clip->fileLength;
    now.start = clip->start;
    now.end = clip->end;
    now.stretch = clip->stretch;
    now.reversed = clip->reversed;
    now.warp = clip->warp;

    if (image.getWidth() == view.getWidth() && image.getHeight() == view.getHeight() && shown == now
         && juce::exactlyEqual (shownStart, viewStart) && juce::exactlyEqual (shownEnd, viewEnd))
        return;

    shown = now;
    shownStart = viewStart;
    shownEnd = viewEnd;
    image = juce::Image (juce::Image::RGB, view.getWidth(), view.getHeight(), true, juce::SoftwareImageType());
    const juce::Image::BitmapData pixels (image, juce::Image::BitmapData::readWrite);

    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (now.file));
    std::array<juce::Colour, 256> colours;

    for (int i = 0; i < 256; ++i)
    {
        const float level = (float) i / 255.0f;
        colours[(size_t) i] = Colours::lane.interpolatedWith (Colours::clipSelected, juce::jmin (1.0f, level * 1.7f)).interpolatedWith (Colours::wave.brighter (0.4f), juce::jmax (0.0f, level * 1.8f - 0.8f));
    }

    if (reader == nullptr)
        return;

    // The closer, the shorter the window, so that single moments become visible.
    const double rate = reader->sampleRate, perPixel = (viewEnd - viewStart) / view.getWidth();
    const int order = (perPixel < 0.0006 ? 9 : perPixel < 0.0025 ? 10 : 11) + (rate > 60000.0 ? 1 : 0), size = 1 << order;
    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann, false);
    juce::AudioBuffer<float> audio (2, size);
    std::vector<float> work ((size_t) size * 2), powers ((size_t) size / 2 + 1);
    const double step = juce::jmax (1.0e-9, perPixel);
    const int looks = juce::jlimit (1, 4, (int) (step * rate / (size * 0.5))); // from far away one window would miss a lot

    for (int x = 0; x < view.getWidth(); ++x)
    {
        std::fill (powers.begin(), powers.end(), 0.0f);

        for (int look = 0; look < looks; ++look)
        {
            const double time = viewStart + (x + (look + 0.5) / looks) * perPixel;

            if (time < now.start || time > now.end)
                continue;

            reader->read (&audio, 0, size, (juce::int64) std::llround (now.toFileTime (time) * rate) - size / 2, true, true);
            std::fill (work.begin(), work.end(), 0.0f);
            juce::FloatVectorOperations::add (work.data(), audio.getReadPointer (0), size);
            juce::FloatVectorOperations::add (work.data(), audio.getReadPointer (1), size);
            window.multiplyWithWindowingTable (work.data(), (size_t) size);
            fft.performFrequencyOnlyForwardTransform (work.data(), true);

            for (size_t i = 0; i < powers.size(); ++i)
                powers[i] = juce::jmax (powers[i], work[i]);
        }

        for (int y = 0; y < view.getHeight(); ++y)
        {
            const double from = toFrequency ((float) (view.getY() + y + 1)) * size / rate, to = toFrequency ((float) (view.getY() + y)) * size / rate;
            float value = 0.0f;

            if (to >= (double) powers.size() - 1.0)
                value = 0.0f;
            else if (to - from < 1.0)
            {
                const auto bin = (size_t) from;
                value = powers[bin] + (powers[bin + 1] - powers[bin]) * (float) (from - (double) bin);
            }
            else
                for (auto bin = (size_t) from; bin <= (size_t) to; ++bin)
                    value = juce::jmax (value, powers[bin]);

            const float db = juce::Decibels::gainToDecibels (value * 2.0f / (float) size, -160.0f) + (float) y * 0.0f;
            pixels.setPixelColour (x, y, colours[(size_t) juce::jlimit (0, 255, juce::roundToInt ((db + 96.0f) / 76.0f * 255.0f))]);
        }
    }
}

void SpectrumEditor::paint (juce::Graphics& g)
{
    render();
    const auto view = getView();
    g.setColour (Colours::panel);
    g.fillRect (getLocalBounds());
    g.drawImageAt (image, view.getX(), view.getY());

    g.setFont (juce::FontOptions (11.0f));

    for (const auto& [frequency, name] : std::initializer_list<std::pair<double, const char*>> { { 100.0, "100" }, { 300.0, "300" }, { 1000.0, "1k" }, { 3000.0, "3k" }, { 10000.0, "10k" } })
    {
        const float y = toY (frequency);
        g.setColour (Colours::text.withAlpha (0.08f));
        g.fillRect ((float) view.getX(), y, (float) view.getWidth(), 1.0f);
        g.setColour (Colours::dim);
        g.drawText (name, 0, juce::roundToInt (y) - 7, 30, 14, juce::Justification::centredRight);
    }

    const auto* clip = getClip();

    if (clip == nullptr)
        return;

    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (view);

    if (hasRegion)
    {
        const auto edges = std::minmax ({ toX (clip->toTime (region.from)), toX (clip->toTime (region.to)) });
        const auto box = juce::Rectangle<float>::leftTopRightBottom (edges.first, toY (region.high), edges.second, toY (region.low));
        g.setColour (Colours::text.withAlpha (0.12f));
        g.fillRect (box);
        g.setColour (Colours::text);
        g.drawRect (box, 1.0f);
    }

    g.setColour (Colours::text);
    g.fillRect (toX (engine.getPositionSeconds()), (float) view.getY(), 1.0f, (float) view.getHeight());
}

void SpectrumEditor::resized()
{
    auto bar = getLocalBounds().removeFromTop (28).reduced (4, 2);
    close.setBounds (bar.removeFromRight (26));
    bar.removeFromRight (8);

    for (auto* button : { &clicks, &smacks, &hum })
    {
        button->setBounds (bar.removeFromLeft (88));
        bar.removeFromLeft (5);
    }

    bar.removeFromLeft (14);

    for (auto* button : { &healing, &softer, &erase })
    {
        button->setBounds (bar.removeFromLeft (72));
        bar.removeFromLeft (5);
    }

    info.setBounds (bar);
}

//==============================================================================
void SpectrumEditor::mouseDown (const juce::MouseEvent& e)
{
    dragging = getView().contains (e.getPosition()) && getClip() != nullptr;
    dragStart = e.position;
}

void SpectrumEditor::mouseDrag (const juce::MouseEvent& e)
{
    const auto* clip = getClip();

    if (! dragging || clip == nullptr || e.getDistanceFromDragStart() < 4)
        return;

    const auto view = getView().toFloat();
    const auto limit = [&] (float x) { return juce::jlimit (clip->start, clip->end, toTime (juce::jlimit (view.getX(), view.getRight(), x))); };
    const auto times = std::minmax ({ clip->toFileTime (limit (dragStart.x)), clip->toFileTime (limit (e.position.x)) });
    region.from = times.first;
    region.to = times.second;

    // Shift, or reaching the edge, takes everything up or down to there.
    const float top = juce::jmin (dragStart.y, e.position.y), bottom = juce::jmax (dragStart.y, e.position.y);
    region.high = top <= view.getY() + 3.0f || e.mods.isShiftDown() ? 1.0e6 : toFrequency (top);
    region.low = bottom >= view.getBottom() - 3.0f || e.mods.isShiftDown() ? 0.0 : toFrequency (bottom);
    hasRegion = ! region.isEmpty();
    updateButtons();
    showInfo (juce::String (juce::roundToInt ((region.to - region.from) * 1000.0)) + " ms, " + juce::String (juce::roundToInt (region.low)) + " bis "
               + (region.high > highest ? juce::String ("oben") : juce::String (juce::roundToInt (region.high)) + " Hz"));
    repaint();
}

void SpectrumEditor::mouseUp (const juce::MouseEvent& e)
{
    if (! dragging || e.getDistanceFromDragStart() >= 4)
        return;

    hasRegion = false;
    updateButtons();
    engine.seek (juce::jmax (0.0, toTime (e.position.x)));
    repaint();
}

void SpectrumEditor::mouseMove (const juce::MouseEvent& e)
{
    if (! getView().contains (e.getPosition()))
        return;

    const double time = toTime (e.position.x), frequency = toFrequency (e.position.y);
    showInfo (juce::String (time, 3).replaceCharacter ('.', ',') + " s, " + juce::String (juce::roundToInt (frequency)) + " Hz");
}

void SpectrumEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto* clip = getClip();

    if (clip == nullptr)
        return;

    const double length = viewEnd - viewStart;

    if (e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
    {
        const float turned = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        viewStart = juce::jlimit (clip->start, juce::jmax (clip->start, clip->end - length), viewStart - turned * length * 0.5);
        viewEnd = viewStart + length;
    }
    else
    {
        const double fixed = toTime (e.position.x), factor = std::pow (0.5, (double) wheel.deltaY * 1.5);
        const double newLength = juce::jlimit (juce::jmin (0.02, clip->getLength()), clip->getLength(), length * factor);
        viewStart = juce::jlimit (clip->start, juce::jmax (clip->start, clip->end - newLength), fixed - (fixed - viewStart) * newLength / length);
        viewEnd = viewStart + newLength;
    }

    playhead = -1;
    repaint();
}
