#include "AudioEditor.h"
#include "VocalMenus.h"
#include "../engine/AudioAnalysis.h"

#include <juce_dsp/juce_dsp.h>

namespace
{
juce::String formatSeconds (double time, int decimals = 3)
{
    const auto unit = (juce::int64) std::llround (std::pow (10.0, decimals));
    const auto whole = (juce::int64) std::llround (juce::jmax (0.0, time) * (double) unit);
    const auto seconds = whole / unit;
    const auto text = juce::String (seconds / 60) + ":" + juce::String (seconds % 60).paddedLeft ('0', 2);
    return decimals > 0 ? text + "," + juce::String (whole % unit).paddedLeft ('0', decimals) : text;
}

juce::String formatDecibels (float value)       { return (value > 0.0f ? "+" : "") + juce::String (juce::roundToInt (value)) + " dB"; }

float getFade (const Clip& clip, double time) noexcept
{
    float fade = 1.0f;

    if (clip.fadeIn > 0.0 && time < clip.start + clip.fadeIn)
        fade *= Clip::getFadeGain ((float) ((time - clip.start) / clip.fadeIn), clip.fadeInCurve);

    if (clip.fadeOut > 0.0 && time > clip.end - clip.fadeOut)
        fade *= Clip::getFadeGain ((float) ((clip.end - time) / clip.fadeOut), clip.fadeOutCurve);

    return fade;
}
}

//==============================================================================
/** Draws the spectrogram on a thread of its own, since it takes longer than a mouse move. */
class AudioEditor::Picture final : private juce::Thread
{
public:
    struct Wanted
    {
        std::vector<Clip> clips;
        double start = 0.0, end = 0.0;
        int width = 0, height = 0;

        bool operator== (const Wanted&) const = default;
    };

    explicit Picture (std::function<void()> done)  : Thread ("Spectrogram"), onDone (std::move (done)) { formats.registerBasicFormats(); }
    ~Picture() override         { stopThread (20000); }

    /** Starts over if anything is different. */
    void ask (Wanted next)
    {
        if (next == wanted)
            return;

        wanted = next;
        {
            const std::lock_guard guard (lock);
            request = std::move (next);
            ++version;
        }

        if (! isThreadRunning())
            startThread (Priority::low);

        notify();
    }

    /** The newest one, and which times it shows. */
    std::tuple<juce::Image, double, double> get() const
    {
        const std::lock_guard guard (lock);
        return { image, imageStart, imageEnd };
    }

private:
    void run() override
    {
        int done = 0;

        while (! threadShouldExit())
        {
            Wanted next;
            int number = 0;
            {
                const std::lock_guard guard (lock);
                next = request;
                number = version;
            }

            if (number == done)
            {
                wait (-1);
                continue;
            }

            done = number;

            if (auto made = render (next, number); made.isValid())
            {
                {
                    const std::lock_guard guard (lock);
                    image = std::move (made);
                    imageStart = next.start;
                    imageEnd = next.end;
                }

                onDone();
            }
        }
    }

    juce::Image render (const Wanted& w, int number)
    {
        juce::Image made (juce::Image::RGB, w.width, w.height, true, juce::SoftwareImageType());
        const juce::Image::BitmapData pixels (made, juce::Image::BitmapData::readWrite);
        std::array<juce::Colour, 256> colours;

        for (int i = 0; i < 256; ++i)
        {
            const float level = (float) i / 255.0f;
            colours[(size_t) i] = Colours::lane.interpolatedWith (Colours::clipSelected, juce::jmin (1.0f, level * 1.7f)).interpolatedWith (Colours::wave.brighter (0.4f), juce::jmax (0.0f, level * 1.8f - 0.8f));
        }

        for (int y = 0; y < w.height; ++y)
            for (int x = 0; x < w.width; ++x)
                pixels.setPixelColour (x, y, colours[0]);

        const double perPixel = (w.end - w.start) / w.width;
        const auto toFrequency = [&] (int y) { return lowest * std::pow (highest / lowest, (double) (w.height - y) / w.height); };

        for (const auto& clip : w.clips)
        {
            const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (clip.file));

            if (reader == nullptr)
                continue;

            // The closer, the shorter the window, so that single moments become visible.
            const double rate = reader->sampleRate;
            const int order = (perPixel < 0.0006 ? 9 : perPixel < 0.0025 ? 10 : 11) + (rate > 60000.0 ? 1 : 0), size = 1 << order;
            juce::dsp::FFT fft (order);
            juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann, false);
            juce::AudioBuffer<float> audio (2, size);
            std::vector<float> work ((size_t) size * 2), powers ((size_t) size / 2 + 1);
            const int looks = juce::jlimit (1, 4, (int) (perPixel * rate / (size * 0.5))); // from far away one window would miss a lot
            const int first = juce::jmax (0, (int) std::floor ((clip.start - w.start) / perPixel)), last = juce::jmin (w.width, (int) std::ceil ((clip.end - w.start) / perPixel));

            for (int x = first; x < last; ++x)
            {
                if (threadShouldExit() || version.load() != number)
                    return {};

                std::fill (powers.begin(), powers.end(), 0.0f);

                for (int look = 0; look < looks; ++look)
                {
                    const double time = w.start + (x + (look + 0.5) / looks) * perPixel;

                    if (time < clip.start || time > clip.end)
                        continue;

                    reader->read (&audio, 0, size, (juce::int64) std::llround (clip.toFileTime (time) * rate) - size / 2, true, true);
                    std::fill (work.begin(), work.end(), 0.0f);
                    juce::FloatVectorOperations::add (work.data(), audio.getReadPointer (0), size);
                    juce::FloatVectorOperations::add (work.data(), audio.getReadPointer (1), size);
                    window.multiplyWithWindowingTable (work.data(), (size_t) size);
                    fft.performFrequencyOnlyForwardTransform (work.data(), true);

                    for (size_t i = 0; i < powers.size(); ++i)
                        powers[i] = juce::jmax (powers[i], work[i]);
                }

                for (int y = 0; y < w.height; ++y)
                {
                    const double from = toFrequency (y + 1) * size / rate, to = toFrequency (y) * size / rate;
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

                    const float db = juce::Decibels::gainToDecibels (value * 2.0f / (float) size, -160.0f);
                    pixels.setPixelColour (x, y, colours[(size_t) juce::jlimit (0, 255, juce::roundToInt ((db + 96.0f) / 76.0f * 255.0f))]);
                }
            }
        }

        return made;
    }

    const std::function<void()> onDone;
    juce::AudioFormatManager formats;
    Wanted wanted;                          // message thread
    mutable std::mutex lock;
    Wanted request;
    std::atomic<int> version { 0 };
    juce::Image image;
    double imageStart = 0.0, imageEnd = 0.0;
};

//==============================================================================
AudioEditor::AudioEditor (Session& s, PlaybackEngine& e)
    : session (s), engine (e), picture (std::make_unique<Picture> ([this] { triggerAsyncUpdate(); }))
{
    formats.registerBasicFormats();
    erase.setButtonText (utf8 ("Löschen"));
    closeGap.setButtonText (utf8 ("Aufrücken"));

    const auto setUp = [this] (juce::Button& button, const juce::String& tooltip, std::function<void()> action)
    {
        button.setTooltip (tooltip);
        button.onClick = std::move (action);
        button.setWantsKeyboardFocus (false);
        addAndMakeVisible (button);
    };
    const auto open = [this] (juce::Button& button, juce::PopupMenu menu) { menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button).withDeletionCheck (*this)); };

    setUp (erase, {}, [this] { remove (false); });
    Shortcuts::get().setTip (erase, utf8 ("Auswahl löschen, die Lücke bleibt und alles Folgende behält seine Position"), Action::remove);
    setUp (closeGap, {}, [this] { remove (true); });
    Shortcuts::get().setTip (closeGap, utf8 ("Auswahl löschen und die Lücke schließen. Direkt anschließende Clips rücken nach, Clips nach einer Pause behalten ihre Position"), Action::closeGap);
    setUp (silence, utf8 ("Stille einfügen"), [this, open] { open (silence, getSilenceMenu (selection ? selection->from : engine.getPositionSeconds())); });
    setUp (trim, utf8 ("Clip auf die Auswahl zuschneiden"), [this] { edit ([sel = *selection, id = trackID] (Song& song) { song.trimToRange (id, sel.from, sel.to); }); });
    setUp (fade, utf8 ("Fade-In oder Fade-Out über die Auswahl"), [this, open] { open (fade, getFadeMenu()); });
    setUp (gain, "Pegel der Auswahl, ohne Auswahl des ganzen Clips", [this, open] { open (gain, getGainMenu()); });
    setUp (repairs, utf8 ("De-Click, De-Hum, Entrauschen und Reparatur. Das Ergebnis ist eine neue Datei, das Original bleibt erhalten"), [this, open] { open (repairs, getRepairMenu()); });
    setUp (vocals, utf8 ("Pausen entfernen und Atmer absenken, in der Auswahl oder im ganzen Clip"), [this, open] { open (vocals, getVocalMenu()); });
    setUp (marker, {}, [this] { addMarker (engine.getPositionSeconds()); });
    Shortcuts::get().setTip (marker, "Marker am Abspielkopf setzen", Action::marker);
    setUp (close, {}, [this] { if (onClose) onClose(); });
    Shortcuts::get().setTip (close, utf8 ("Schließen"), Action::spectrum);

    setUp (listen, {}, [this] { togglePlay(); });
    Shortcuts::get().setTip (listen, "Nur die Auswahl abspielen", Action::play);

    for (auto* button : { &around, &runUp, &spectrum })
        button->setClickingTogglesState (true);

    const auto startOver = [this] { if (engine.isPlayingRange()) startRange(); };
    setUp (around, "Auswahl in Schleife abspielen", startOver);
    setUp (runUp, "Eine Sekunde vor der Auswahl beginnen", startOver);
    setUp (spectrum, "Spektrogramm anzeigen", [this] { resized(); repaint(); });
    spectrum.setToggleState (true, juce::dontSendNotification);
    setUp (cancel, "Berechnung abbrechen", [this] { renderer.cancel(); });
    cancel.setVisible (false);

    info.setColour (juce::Label::textColourId, Colours::dim);
    info.setFont (juce::FontOptions (13.0f));
    info.setJustificationType (juce::Justification::centredRight);
    info.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (info);

    markerName.setFont (juce::FontOptions (12.0f));
    markerName.onReturnKey = [this]
    {
        const auto name = markerName.getText().trim();
        markerName.setVisible (false);

        if (name.isNotEmpty() && renamedMarker < session.getSong().markers.size())
            edit ([this, name] (Song& song) { song.markers[renamedMarker].name = name; });
    };
    markerName.onEscapeKey = markerName.onFocusLost = [this] { markerName.setVisible (false); };
    addChildComponent (markerName);
    updateButtons();
}

AudioEditor::~AudioEditor() = default;

const Track* AudioEditor::getTrack() const      { return trackID != 0 ? session.getSong().findTrack (trackID) : nullptr; }

const Clip* AudioEditor::getClip() const
{
    if (const auto* track = getTrack())
        for (const auto& clip : track->clips)
            if (clip.id == clipID)
                return &clip;

    return nullptr;
}

double AudioEditor::getEnd() const
{
    double end = 1.0;

    if (const auto* track = getTrack())
        for (const auto& clip : track->clips)
            end = juce::jmax (end, clip.end);

    return end;
}

void AudioEditor::setTarget (juce::int64 newClipID)
{
    if (clipID != newClipID)
    {
        for (const auto& track : session.getSong().tracks)
            for (const auto& clip : track.clips)
                if (clip.id == newClipID)
                {
                    const bool sameTrack = trackID == track.id;
                    trackID = track.id;
                    clipID = newClipID;

                    if (! sameTrack)
                        select ({});

                    // A cut makes new clips, but the picture should not jump because of that.
                    if (! sameTrack || clip.end <= viewStart || clip.start >= viewEnd)
                        setView (clip.start, clip.getLength());
                }
    }

    updateButtons();
    repaint();
}

void AudioEditor::updateButtons()
{
    const bool idle = ! session.isRecording() && getTrack() != nullptr, marked = idle && selection.has_value();

    for (auto* button : { &erase, &closeGap, &trim, &fade })
        button->setEnabled (marked);

    silence.setEnabled (idle);
    marker.setEnabled (idle);
    gain.setEnabled (marked || (idle && getClip() != nullptr));
    repairs.setEnabled (gain.isEnabled() && ! renderer.isBusy());
    vocals.setEnabled (gain.isEnabled());
    listen.setEnabled (marked);
    listen.setButtonText (engine.isPlayingRange() ? "Stopp" : "Auswahl abspielen");
}

void AudioEditor::showInfo (const juce::String& text)
{
    if (text.isEmpty() && selection)
        describeSelection();
    else if (! renderer.isBusy())
        info.setText (text, juce::dontSendNotification);
}

void AudioEditor::describeSelection()
{
    if (renderer.isBusy() || ! selection)
        return;

    auto text = formatSeconds (selection->from) + " bis " + formatSeconds (selection->to) + ", " + (selection->getLength() < 1.0
              ? juce::String (selection->getLength() * 1000.0, 1).replaceCharacter ('.', ',') + " ms" : juce::String (selection->getLength(), 3).replaceCharacter ('.', ',') + " s");

    if (! selection->isWholeBand())
        text << ", " << juce::roundToInt (selection->low) << " bis " << (selection->high > highest ? juce::String ("oben") : juce::String (juce::roundToInt (selection->high)) + " Hz");

    info.setText (text, juce::dontSendNotification);
}

//==============================================================================
juce::Rectangle<int> AudioEditor::getWaveArea() const
{
    const auto view = getView();
    return spectrum.getToggleState() ? view.withHeight (view.getHeight() * 45 / 100) : view;
}

juce::Rectangle<int> AudioEditor::getSpectrumArea() const
{
    const auto view = getView();
    return spectrum.getToggleState() ? view.withTrimmedTop (getWaveArea().getHeight() + 4) : view.withTop (view.getBottom());
}

double AudioEditor::toTime (float x) const
{
    const auto view = getView();
    return viewStart + (viewEnd - viewStart) * (x - (float) view.getX()) / juce::jmax (1, view.getWidth());
}

float AudioEditor::toX (double time) const
{
    const auto view = getView();
    return (float) (view.getX() + juce::jlimit (-10.0, 11.0, (time - viewStart) / juce::jmax (1.0e-6, viewEnd - viewStart)) * view.getWidth());
}

double AudioEditor::toFrequency (float y) const
{
    const auto area = getSpectrumArea();
    return lowest * std::pow (highest / lowest, juce::jlimit (0.0, 1.0, (double) ((float) area.getBottom() - y) / juce::jmax (1, area.getHeight())));
}

float AudioEditor::toY (double frequency) const
{
    const auto area = getSpectrumArea();
    return (float) (area.getBottom() - area.getHeight() * juce::jlimit (0.0, 1.0, std::log (juce::jmax (1.0, frequency) / lowest) / std::log (highest / lowest)));
}

double AudioEditor::toCut (float x) const
{
    if (const auto* track = getTrack())
        for (const auto& [time, index] : session.getSong().findMarkers (*track))
            if (std::abs (toX (time) - x) < 5.0f)
                return time;

    const double rate = engine.getSampleRate();
    // Fix: guard against sampleRate == 0 (before audio device opens).
    // Without a valid sample rate we can't snap to samples; just return the raw time.
    if (rate <= 0.0)
        return juce::jmax (0.0, toTime (x));

    return juce::jmax (0.0, std::round (toTime (x) * rate) / rate);
}

void AudioEditor::setView (double start, double length)
{
    const double whole = getEnd() + 1.0;
    length = juce::jlimit (0.002, whole, length);
    viewStart = juce::jlimit (0.0, juce::jmax (0.0, whole - length), start);
    viewEnd = viewStart + length;
    playhead = -1;
    markerName.setVisible (false);
    repaint();
}

void AudioEditor::zoom (double factor, double fixedTime)
{
    const double length = juce::jlimit (0.002, getEnd() + 1.0, (viewEnd - viewStart) / factor);
    setView (fixedTime - (fixedTime - viewStart) * length / (viewEnd - viewStart), length);
}

//==============================================================================
void AudioEditor::select (std::optional<Selection> next)
{
    selection = next && next->to > next->from ? next : std::nullopt;
    updateButtons();
    showInfo ({});
    repaint();
}

bool AudioEditor::edit (const std::function<void (Song&)>& change)
{
    if (session.isRecording() || getTrack() == nullptr)
        return false;

    session.finishGesture();
    session.edit (change);
    session.finishGesture();
    updateButtons();
    repaint();
    return true;
}

void AudioEditor::remove (bool closesGap)
{
    if (! selection)
        return;

    const auto sel = *selection;

    if (! edit ([&] (Song& song)
        {
            if (closesGap)
                song.closeRange (trackID, sel.from, sel.to);
            else
                song.findTrack (trackID)->eraseRange (sel.from, sel.to, song.nextID);
        }))
        return;

    if (closesGap)
    {
        select ({});
        engine.seek (sel.from);
    }
}

bool AudioEditor::copy()
{
    if (! selection)
        return false;

    auto copied = session.getSong().copyClipRange (trackID, selection->from, selection->to);

    if (copied.isEmpty())
        return false;

    clipboard = std::move (copied);
    return true;
}

void AudioEditor::paste (bool makeRoom)
{
    if (clipboard.isEmpty())
        return;

    const double time = selection ? selection->from : juce::jmax (0.0, engine.getPositionSeconds());

    if (edit ([&] (Song& song) { song.pasteClipRange (clipboard, time, trackID, makeRoom); }))
        select (Selection { time, time + clipboard.length });
}

void AudioEditor::split()
{
    const auto times = selection ? std::vector<double> { selection->from, selection->to } : std::vector<double> { engine.getPositionSeconds() };
    edit ([&] (Song& song)
    {
        for (const double time : times)
            for (const auto& clip : std::vector<Clip> (song.findTrack (trackID)->clips))
                song.splitClip (clip.id, time);
    });
}

void AudioEditor::addMarker (double time)
{
    const auto* track = getTrack();

    if (track == nullptr)
        return;

    for (const auto& clip : track->clips)
        if (time >= clip.start && time < clip.end)
        {
            const Marker made { clip.file, clip.toFileTime (time), "Marker " + juce::String ((int) session.getSong().findMarkers (*track).size() + 1) };
            edit ([&] (Song& song) { song.addMarker (made); });
            return;
        }

    showInfo ("Hier liegt keine Aufnahme");
}

std::optional<size_t> AudioEditor::findMarker (juce::Point<int> position) const
{
    std::optional<size_t> found;

    if (const auto* track = getTrack(); track != nullptr && getMarkerArea().contains (position))
        for (const auto& [time, index] : session.getSong().findMarkers (*track))
            if (const float x = toX (time); (float) position.x >= x - 4.0f && (float) position.x < x + 70.0f)
                found = index;

    return found;
}

void AudioEditor::renameMarker (size_t index)
{
    const auto* track = getTrack();

    if (track == nullptr || index >= session.getSong().markers.size())
        return;

    for (const auto& [time, number] : session.getSong().findMarkers (*track))
        if (number == index && time >= viewStart && time <= viewEnd)
        {
            renamedMarker = index;
            markerName.setText (session.getSong().markers[index].name, false);
            markerName.setBounds (juce::jlimit (0, juce::jmax (0, getWidth() - 130), juce::roundToInt (toX (time))), getMarkerArea().getY() - 2, 130, 20);
            markerName.setVisible (true);
            markerName.grabKeyboardFocus();
            markerName.selectAll();
            return;
        }
}

//==============================================================================
void AudioEditor::startRange()
{
    if (! selection || session.isRecording())
        return;

    rangeStart = selection->from;
    playsRange = true;
    engine.playRange (selection->from, selection->to, around.getToggleState(), runUp.getToggleState() ? 1.0 : 0.0);
    updateButtons();
}

void AudioEditor::togglePlay()
{
    if (! engine.isPlaying())
    {
        startRange();
        return;
    }

    engine.stop();

    if (std::exchange (playsRange, false))
        engine.seek (rangeStart);

    updateButtons();
}

bool AudioEditor::perform (Action action)
{
    JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wswitch-enum") // most actions are none of its business
    const auto needsSelection = [this] { if (! selection) showInfo ("Keine Auswahl"); return selection.has_value(); };

    switch (action)
    {
        case Action::play:
            if (session.isRecording() || (engine.isPlaying() ? ! engine.isPlayingRange() : ! selection))
                return false;

            togglePlay();
            return true;

        // Without a selection nothing happens. Otherwise the whole clip would be gone, which nobody expects here.
        case Action::remove:        if (needsSelection()) remove (false); return true;
        case Action::closeGap:      if (needsSelection()) remove (true); return true;
        case Action::copy:          if (needsSelection()) copy(); return true;
        case Action::cut:           if (needsSelection() && copy()) remove (false); return true;
        case Action::paste:
            if (clipboard.isEmpty())
                return false;

            paste (false);
            return true;

        case Action::selectAll:
            if (const auto* clip = getClip())
                select (Selection { clip->start, clip->end });

            return true;

        case Action::split:         split(); return true;
        case Action::mute:
            if (needsSelection())
                edit ([this] (Song& song) { song.muteRange (trackID, selection->from, selection->to); });

            return true;

        case Action::marker:        addMarker (engine.getPositionSeconds()); return true;
        case Action::zoomIn:        zoom (1.5, juce::jlimit (viewStart, viewEnd, engine.getPositionSeconds())); return true;
        case Action::zoomOut:       zoom (1.0 / 1.5, juce::jlimit (viewStart, viewEnd, engine.getPositionSeconds())); return true;
        case Action::zoomToFit:
            if (const auto* clip = getClip())
                setView (clip->start, clip->getLength());

            return true;

        default:                    return false;
    }
    JUCE_END_IGNORE_WARNINGS_GCC_LIKE
}

//==============================================================================
juce::PopupMenu AudioEditor::getSilenceMenu (double time)
{
    juce::PopupMenu menu;
    const auto add = [&] (const juce::String& name, double length)
    {
        menu.addItem (name, [this, time, length]
        {
            if (edit ([&] (Song& song) { song.insertSilence (trackID, time, length); }))
                select (Selection { time, time + length });
        });
    };

    menu.addSectionHeader (utf8 ("Stille einfügen bei ") + formatSeconds (time));

    if (selection)
        add (utf8 ("Länge der Auswahl"), selection->getLength());

    const auto& song = session.getSong();
    const double beat = song.toBeats (time);
    add ("100 ms", 0.1);
    add ("500 ms", 0.5);
    add ("1 s", 1.0);
    add ("1 Schlag", song.toSeconds (beat + 1.0) - time);
    add ("1 Takt", song.toSeconds (beat + song.getBar (beat).length) - time);
    return menu;
}

juce::PopupMenu AudioEditor::getFadeMenu()
{
    juce::PopupMenu menu;

    for (const bool in : { true, false })
        menu.addItem (in ? utf8 ("Fade-In über die Auswahl") : utf8 ("Fade-Out über die Auswahl"), selection.has_value(), false, [this, in]
        {
            if (selection)
                edit ([&] (Song& song) { song.fadeRange (trackID, selection->from, selection->to, in); });
        });

    return menu;
}

juce::PopupMenu AudioEditor::getGainMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader (selection ? "Pegel der Auswahl" : "Pegel des Clips");

    for (const float value : { 6.0f, 3.0f, 1.0f, -1.0f, -3.0f, -6.0f, -12.0f })
        menu.addItem (formatDecibels (value), [this, value]
        {
            const auto* clip = getClip();

            if (selection || clip != nullptr)
                edit ([&, from = selection ? selection->from : clip->start, to = selection ? selection->to : clip->end, id = selection ? 0 : clip->id] (Song& song)
                {
                    if (id == 0)
                        song.changeGain (trackID, from, to, value);
                    else if (auto* whole = song.findClip (id))
                        whole->gain = juce::jlimit (Clip::minGain, Clip::maxGain, whole->gain + value);
                });
        });

    return menu;
}

juce::PopupMenu AudioEditor::getRepairMenu()
{
    using Kind = EditRenderer::Kind;
    juce::PopupMenu menu;
    const bool idle = ! renderer.isBusy() && ! session.isRecording();
    menu.addSectionHeader (selection ? "In der Auswahl" : "Im ganzen Clip");
    menu.addItem ("De-Click", idle, false, [this] { repair (Kind::clicks); });
    menu.addItem ("Mouth De-Click", idle, false, [this] { repair (Kind::smacks); });

    if (juce::PopupMenu noise; roomFile.existsAsFile())
    {
        noise.addSectionHeader (utf8 ("Raumprofil vom ") + roomFile.getLastModificationTime().formatted ("%d.%m.%Y, %H:%M") + " Uhr");

        for (const auto& [name, decibels] : std::initializer_list<std::pair<const char*, int>> { { "Leicht", 6 }, { "Mittel", 12 }, { "Stark", 18 } })
            noise.addItem (juce::String (name) + ", bis " + juce::String (decibels) + " dB", [this, amount = (float) decibels] { repair (Kind::noise, amount); });

        noise.addSeparator();
        noise.addItem ("Raum neu aufnehmen...", [this] { if (onRoom) onRoom(); });
        menu.addSubMenu ("Entrauschen", noise, idle);
    }
    else
    {
        menu.addItem ("Entrauschen: zuerst Raum aufnehmen...", idle, false, [this] { if (onRoom) onRoom(); });
    }

    menu.addSectionHeader ("In der ganzen Aufnahme");
    menu.addItem ("De-Hum", idle, false, [this] { repair (Kind::hum); });
    menu.addSectionHeader ("Nur Auswahl, auch ein Ausschnitt im Spektrogramm");
    menu.addItem ("Reparieren", idle && selection, false, [this] { repair (Kind::heal); });
    menu.addItem ("Um 6 dB absenken", idle && selection, false, [this] { repair (Kind::gain, -6.0f); });
    menu.addItem ("Frequenzbereich entfernen", idle && selection && ! selection->isWholeBand(), false, [this] { repair (Kind::gain, -200.0f); });
    return menu;
}

juce::PopupMenu AudioEditor::getVocalMenu()
{
    const auto getRange = [this] { return selection ? juce::Range<double> (selection->from, selection->to) : VocalParts::everywhere; };
    const auto getClips = [this]
    {
        std::set<juce::int64> ids;

        if (const auto* track = getTrack())
            for (const auto& c : track->clips)
                if (selection ? c.start < selection->to && c.end > selection->from : c.id == clipID)
                    ids.insert (c.id);

        return ids;
    };
    const auto run = [this] (const std::function<juce::String()>& work)
    {
        if (session.isRecording())
            return;

        juce::MouseCursor::showWaitCursor();
        session.finishGesture();
        const auto text = work();
        session.finishGesture();
        juce::MouseCursor::hideWaitCursor();
        info.setText (text, juce::dontSendNotification);
        updateButtons();
        repaint();
    };

    juce::PopupMenu menu;
    menu.addSectionHeader (selection ? "In der Auswahl" : "Im ganzen Clip");
    menu.addSubMenu ("Pausen entfernen", makePauseMenu ([=, this] (double shortest) { run ([=, this] { auto ids = getClips(); return describePauses (session.removePauses (ids, shortest, getRange())); }); }));
    menu.addSubMenu ("Atmer absenken", makeBreathMenu ([=, this] (float decibels) { run ([=, this] { return describeBreaths (session.setBreathLevel (getClips(), decibels, getRange()).first, decibels); }); }));
    return menu;
}

void AudioEditor::showMenu (double time)
{
    juce::PopupMenu menu;
    const bool idle = ! session.isRecording(), marked = idle && selection.has_value();
    const auto& keys = Shortcuts::get();
    menu.addItem (keys.label ("Ausschneiden", Action::cut), marked, false, [this] { perform (Action::cut); });
    menu.addItem (keys.label ("Kopieren", Action::copy), marked, false, [this] { perform (Action::copy); });
    menu.addItem (keys.label (utf8 ("Einfügen und ersetzen"), Action::paste), idle && ! clipboard.isEmpty(), false, [this] { paste (false); });
    menu.addItem (utf8 ("Einfügen und Platz schaffen"), idle && ! clipboard.isEmpty(), false, [this] { paste (true); });
    menu.addSeparator();
    menu.addItem (keys.label (utf8 ("Löschen"), Action::remove), marked, false, [this] { remove (false); });
    menu.addItem (keys.label (utf8 ("Löschen und aufrücken"), Action::closeGap), marked, false, [this] { remove (true); });
    menu.addItem ("Auf Auswahl zuschneiden", marked, false, [this] { if (trim.isEnabled()) trim.onClick(); });
    menu.addItem (keys.label ("Stummschalten", Action::mute), marked, false, [this] { perform (Action::mute); });
    menu.addItem (selection ? "An den Auswahlgrenzen teilen" : "Am Abspielkopf teilen", idle, false, [this] { split(); });
    menu.addSubMenu (utf8 ("Stille einfügen"), getSilenceMenu (selection ? selection->from : time), idle);
    menu.addSeparator();
    menu.addSubMenu ("Fade", getFadeMenu(), marked);
    menu.addSubMenu ("Pegel", getGainMenu(), idle);
    menu.addSubMenu ("Reparatur", getRepairMenu(), idle);
    menu.addSubMenu ("Vocals", getVocalMenu(), idle);
    menu.addSeparator();
    menu.addItem ("Marker hier setzen", idle, false, [this, time] { addMarker (time); });
    menu.addItem ("An Markern teilen", idle && getTrack() != nullptr && ! session.getSong().findMarkers (*getTrack()).empty(), false, [this]
    {
        const auto* clip = getClip();

        if (selection || clip != nullptr)
            edit ([&, from = selection ? selection->from : clip->start, to = selection ? selection->to : clip->end] (Song& song) { song.splitAtMarkers (trackID, from, to); });
    });
    {
        juce::PopupMenu chops;
        const bool canChop = idle && (selection.has_value() || getClip() != nullptr);
        const auto chopEqual = [this] (int count)
        {
            const auto* clip = getClip();
            if (! selection && clip == nullptr)
                return;
            const double from = selection ? selection->from : clip->start;
            const double to   = selection ? selection->to   : clip->end;
            if (to - from < 0.02 || count < 2)
                return;
            edit ([this, from, to, count] (Song& song)
            {
                auto* track = song.findTrack (trackID);
                if (track == nullptr)
                    return;
                for (int i = 1; i < count; ++i)
                {
                    const double cut = from + (to - from) * (double) i / (double) count;
                    for (const auto& c : std::vector<Clip> (track->clips))
                        song.splitClip (c.id, cut);
                }
            });
        };
        const auto chopGrid = [this] (double stepBeats)
        {
            const auto* clip = getClip();
            if (! selection && clip == nullptr)
                return;
            const double from = selection ? selection->from : clip->start;
            const double to   = selection ? selection->to   : clip->end;
            if (to - from < 0.02 || stepBeats <= 0.0)
                return;
            edit ([this, from, to, stepBeats] (Song& song)
            {
                auto* track = song.findTrack (trackID);
                if (track == nullptr)
                    return;
                const double startBeat = std::ceil (song.toBeats (from) / stepBeats) * stepBeats;
                const double endBeat   = song.toBeats (to);
                for (double b = startBeat; b < endBeat - 1.0e-4; b += stepBeats)
                {
                    const double cut = song.toSeconds (b);
                    if (cut <= from + 0.005 || cut >= to - 0.005)
                        continue;
                    for (const auto& c : std::vector<Clip> (track->clips))
                        song.splitClip (c.id, cut);
                }
            });
        };
        chops.addItem ("4 gleiche Chops",  canChop, false, [chopEqual] { chopEqual (4); });
        chops.addItem ("8 gleiche Chops",  canChop, false, [chopEqual] { chopEqual (8); });
        chops.addItem ("16 gleiche Chops", canChop, false, [chopEqual] { chopEqual (16); });
        chops.addSeparator();
        chops.addItem ("Nach Takten (1/1)",    canChop, false, [chopGrid] { chopGrid (4.0); });
        chops.addItem ("Nach Vierteln (1/4)",  canChop, false, [chopGrid] { chopGrid (1.0); });
        chops.addItem ("Nach Achteln (1/8)",   canChop, false, [chopGrid] { chopGrid (0.5); });
        chops.addItem ("Nach 16teln (1/16)",   canChop, false, [chopGrid] { chopGrid (0.25); });
        menu.addSubMenu ("In Chops teilen", chops, canChop);
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
}

void AudioEditor::showMarkerMenu (size_t index)
{
    juce::PopupMenu menu;
    const bool idle = ! session.isRecording();
    menu.addItem ("Umbenennen", idle, false, [this, index] { renameMarker (index); });
    menu.addItem ("Marker entfernen", idle, false, [this, index]
    {
        edit ([index] (Song& song)
        {
            if (index < song.markers.size())
                song.markers.erase (song.markers.begin() + (std::ptrdiff_t) index);
        });
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
}

//==============================================================================
void AudioEditor::repair (EditRenderer::Kind kind, float decibels)
{
    const auto* track = getTrack();
    const auto* clip = getClip();

    if (track == nullptr || session.isRecording() || renderer.isBusy() || (! selection && clip == nullptr))
        return;

    // Fix: When no selection exists (whole clip), use full frequency range (20 Hz - 20 kHz)
    // instead of default 0 Hz - 0 Hz which would process silence.
    Selection range;
    if (selection)
    {
        range = *selection;
    }
    else if (clip != nullptr)
    {
        range = { clip->start, clip->end, 20.0, 20000.0 }; // full audible range
    }
    else
    {
        range = { 0.0, 0.0, 20.0, 20000.0 };
    }

    EditRenderer::Job job { kind, decibels, {}, session.getAudioFolder(), roomFile };

    for (const auto& c : track->clips)
    {
        const double from = juce::jmax (range.from, c.start), to = juce::jmin (range.to, c.end);

        if (to <= from || (! selection && c.id != clipID))
            continue;

        auto part = std::find_if (job.parts.begin(), job.parts.end(), [&] (const auto& p) { return p.file == c.file; });

        if (part == job.parts.end())
            part = job.parts.insert (part, { c.file, {} });

        const auto times = std::minmax ({ c.toFileTime (from), c.toFileTime (to) });
        part->regions.push_back ({ times.first, times.second, range.low, range.high });
    }

    if (job.parts.empty())
    {
        showInfo ("Hier liegt keine Aufnahme");
        return;
    }

    renderer.start (std::move (job));
    update();
}

void AudioEditor::takeRepair()
{
    if (session.isRecording()) // the song has to stay as it is until then
        return;

    const auto done = renderer.takeResult();

    if (! done)
        return;

    using Kind = EditRenderer::Kind;
    juce::String text;

    if (done->cancelled)
        text = "Abgebrochen";
    else if (done->result.failed())
    {
        if (onProblem)
            onProblem (done->result.getErrorMessage());
    }
    else if (done->files.empty())
        text = done->kind == Kind::noise ? utf8 ("Kein Rauschen gefunden") : done->kind == Kind::clicks ? utf8 ("Keine Klickgeräusche gefunden") : done->kind == Kind::smacks ? utf8 ("Keine Mundgeräusche gefunden") : utf8 ("Kein Netzbrummen gefunden");
    else if (! session.replaceRecordings (done->files))
    {
        for (const auto& [before, after] : done->files)
            after.deleteFile();

        text = utf8 ("Aufnahme inzwischen geändert, Ergebnis verworfen");
    }
    else
        text = done->kind == Kind::clicks ? juce::String (done->count) + utf8 (" Klickgeräusche entfernt")
             : done->kind == Kind::smacks ? juce::String (done->count) + utf8 (" Mundgeräusche entfernt")
             : done->kind == Kind::hum ? "Netzbrummen bei " + juce::String (juce::roundToInt (done->frequency)) + " Hz entfernt, " + juce::String (done->count) + " Frequenzen"
             : done->kind == Kind::noise ? juce::String ("Entrauscht")
             : done->kind == Kind::heal ? juce::String ("Auswahl repariert") : juce::String ("Auswahl bearbeitet");

    info.setText (text, juce::dontSendNotification);
    slices.clear();
    repaint();
}

void AudioEditor::update()
{
    if (renderer.isBusy())
    {
        info.setText (session.isRecording() ? juce::String (utf8 ("Fertig nach der Aufnahme")) : "Berechnung " + juce::String (juce::roundToInt (renderer.getProgress() * 100.0)) + " %", juce::dontSendNotification);
        takeRepair();
    }

    if (std::exchange (wasRendering, renderer.isBusy()) != renderer.isBusy())
    {
        cancel.setVisible (renderer.isBusy());
        resized();
    }

    // At its end, a range leaves the playhead where it began, ready for the next time.
    if (playsRange && ! engine.isPlayingRange())
    {
        playsRange = false;

        if (! engine.isPlaying())
            engine.seek (rangeStart);
    }

    if (! isShowing())
        return;

    updateButtons();
    const double position = engine.getPositionSeconds();
    const int x = juce::roundToInt (toX (position));

    if (x != playhead)
    {
        const auto view = getView();
        repaint (playhead - 1, view.getY(), 3, view.getHeight());
        playhead = x;
        repaint (playhead - 1, view.getY(), 3, view.getHeight());
    }

    if (waitsForWave)
        repaint (getWaveArea());
}

//==============================================================================
void AudioEditor::handleAsyncUpdate()      { repaint (getSpectrumArea()); }

void AudioEditor::updatePicture()
{
    const auto area = getSpectrumArea();
    const auto* track = getTrack();

    if (track == nullptr || area.getWidth() < 10 || area.getHeight() < 10)
        return;

    Picture::Wanted wanted { {}, viewStart, viewEnd, area.getWidth(), area.getHeight() };

    for (const auto& clip : track->clips)
        if (clip.end > viewStart && clip.start < viewEnd)
        {
            // Volume and fades do not show here, only what the file holds.
            Clip c;
            c.file = clip.file;
            c.fileStart = clip.fileStart;
            c.fileLength = clip.fileLength;
            c.start = clip.start;
            c.end = clip.end;
            c.stretch = clip.stretch;
            c.reversed = clip.reversed;
            c.warp = clip.warp;
            wanted.clips.push_back (std::move (c));
        }

    picture->ask (std::move (wanted));
}

const AudioEditor::Slice* AudioEditor::getSlice (const Clip& clip)
{
    auto& slice = slices[clip.file.getFullPathName()];
    const auto times = std::minmax ({ clip.toFileTime (juce::jmax (viewStart, clip.start)), clip.toFileTime (juce::jmin (viewEnd, clip.end)) });

    if (slice.rate > 0.0 && times.first * slice.rate >= (double) slice.first + 2.0 && times.second * slice.rate <= (double) (slice.first + slice.audio.getNumSamples()) - 3.0)
        return &slice;

    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (clip.file));

    if (reader == nullptr)
        return nullptr;

    // Some more on both sides, so that scrolling does not read all the time
    const double margin = (times.second - times.first) * 0.5 + 0.01;
    slice.rate = reader->sampleRate;
    slice.first = (juce::int64) std::floor ((times.first - margin) * slice.rate);
    slice.audio.setSize (juce::jlimit (1, 2, (int) reader->numChannels), juce::jlimit (16, 1 << 21, (int) ((times.second - times.first + 2.0 * margin) * slice.rate) + 8));
    reader->read (&slice.audio, 0, slice.audio.getNumSamples(), slice.first, true, slice.audio.getNumChannels() > 1);
    return &slice;
}

void AudioEditor::paintWave (juce::Graphics& g, const Clip& clip, juce::Rectangle<int> lane, int channel)
{
    const float middle = (float) lane.getCentreY(), half = (float) lane.getHeight() * 0.48f;
    const auto visible = g.getClipBounds().getIntersection (lane);
    const int first = juce::jmax (visible.getX(), (int) std::floor (toX (clip.start))), last = juce::jmin (visible.getRight(), (int) std::ceil (toX (clip.end)));
    const double perPixel = (viewEnd - viewStart) / juce::jmax (1, lane.getWidth()), fileRate = juce::jmax (8000.0, engine.getSampleRate());
    const bool isClose = perPixel / clip.stretch * fileRate < 256.0 * 1.5; // the overview knows nothing finer
    const auto* slice = isClose ? getSlice (clip) : nullptr;
    auto* overview = slice == nullptr && getThumbnail ? &getThumbnail (clip.file) : nullptr;
    const auto loudness = [&] (double time) { return clip.getGainAt (time) * getFade (clip, time) * half; };
    const int source = slice != nullptr ? juce::jmin (channel, slice->audio.getNumChannels() - 1) : overview != nullptr ? juce::jlimit (0, juce::jmax (0, overview->getNumChannels() - 1), channel) : 0;

    if (overview != nullptr && ! overview->isFullyLoaded())
        waitsForWave = true;

    g.setColour (clip.muted ? Colours::outline : Colours::wave);

    if (slice != nullptr && perPixel / clip.stretch * slice->rate < 1.0)
    {
        // Single samples, joined by a line
        const auto times = std::minmax ({ clip.toFileTime (juce::jmax (clip.start, toTime ((float) first - 2.0f))), clip.toFileTime (juce::jmin (clip.end, toTime ((float) last + 2.0f))) });
        const auto from = juce::jmax (slice->first, (juce::int64) std::floor (times.first * slice->rate)), to = juce::jmin (slice->first + slice->audio.getNumSamples() - 1, (juce::int64) std::ceil (times.second * slice->rate));
        const bool dots = perPixel / clip.stretch * slice->rate < 0.15;
        juce::Path path;

        for (auto frame = from; frame <= to; ++frame)
        {
            const double time = clip.toTime ((double) frame / slice->rate);
            const juce::Point<float> point { toX (time), middle - slice->audio.getSample (source, (int) (frame - slice->first)) * loudness (juce::jlimit (clip.start, clip.end, time)) };

            if (path.isEmpty())
                path.startNewSubPath (point);
            else
                path.lineTo (point);

            if (dots)
                g.fillEllipse (point.x - 2.0f, point.y - 2.0f, 4.0f, 4.0f);
        }

        g.strokePath (path, juce::PathStrokeType (1.2f));
        return;
    }

    juce::RectangleList<float> columns;

    for (int x = first; x < last; ++x)
    {
        const double from = juce::jlimit (clip.start, clip.end, toTime ((float) x)), to = juce::jlimit (clip.start, clip.end, toTime ((float) x + 1.0f));

        if (to <= from)
            continue;

        const auto times = std::minmax ({ clip.toFileTime (from), clip.toFileTime (to) });
        float low = 0.0f, high = 0.0f;

        if (slice != nullptr)
        {
            const int length = slice->audio.getNumSamples(), start = juce::jlimit (0, length - 1, (int) (times.first * slice->rate - (double) slice->first)), end = juce::jlimit (start + 1, length, (int) std::ceil (times.second * slice->rate - (double) slice->first) + 1);
            const auto range = juce::FloatVectorOperations::findMinAndMax (slice->audio.getReadPointer (source, start), end - start);
            low = range.getStart();
            high = range.getEnd();
        }
        else if (overview != nullptr)
        {
            overview->getApproximateMinMax (times.first, times.second, source, low, high);
        }

        const float scale = loudness ((from + to) * 0.5);
        const float top = juce::jlimit ((float) lane.getY(), (float) lane.getBottom(), middle - high * scale), bottom = juce::jlimit ((float) lane.getY(), (float) lane.getBottom(), middle - low * scale);
        columns.addWithoutMerging ({ (float) x, top, 1.0f, juce::jmax (1.0f, bottom - top) });
    }

    g.fillRectList (columns);
}

void AudioEditor::paintRuler (juce::Graphics& g)
{
    const auto view = getView();
    const auto area = view.withY (view.getY() - 15).withHeight (14);
    const double wanted = 80.0 * (viewEnd - viewStart) / juce::jmax (1, view.getWidth());
    double step = 0.0001;

    for (const double s : { 0.0001, 0.0002, 0.0005, 0.001, 0.002, 0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 30.0, 60.0, 120.0, 300.0, 600.0 })
        if (step = s; s >= wanted)
            break;

    g.setFont (juce::FontOptions (11.0f));

    for (auto i = (juce::int64) std::ceil (viewStart / step); (double) i * step < viewEnd; ++i)
    {
        const float x = toX ((double) i * step);
        g.setColour (Colours::outline);
        g.fillRect (x, (float) area.getBottom() - 4.0f, 1.0f, 4.0f);
        g.setColour (Colours::dim);
        g.drawText (formatSeconds ((double) i * step, step >= 1.0 ? 0 : step >= 0.1 ? 1 : step >= 0.001 ? 3 : 4), juce::roundToInt (x) + 3, area.getY(), 76, 13, juce::Justification::centredLeft);
    }
}

void AudioEditor::paint (juce::Graphics& g)
{
    const auto view = getView(), wave = getWaveArea(), below = getSpectrumArea(), top = getMarkerArea();
    const auto* track = getTrack();
    g.fillAll (Colours::panel);
    g.setColour (Colours::lane);
    g.fillRect (wave);
    g.fillRect (below);

    if (track == nullptr || view.getHeight() < 20)
    {
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText (utf8 ("Audio-Clip auswählen"), view, juce::Justification::centred);
        return;
    }

    paintRuler (g);

    if (! below.isEmpty())
    {
        updatePicture();
        const auto [image, start, end] = picture->get();
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (below);

        // Until the new one is there, the old one goes where it belongs.
        if (image.isValid())
            g.drawImage (image, juce::Rectangle<float>::leftTopRightBottom ((float) (view.getX() + (start - viewStart) / (viewEnd - viewStart) * view.getWidth()), (float) below.getY(),
                                                                             (float) (view.getX() + (end - viewStart) / (viewEnd - viewStart) * view.getWidth()), (float) below.getBottom()));
    }

    g.setFont (juce::FontOptions (11.0f));

    if (! below.isEmpty())
        for (const auto& [frequency, name] : std::initializer_list<std::pair<double, const char*>> { { 100.0, "100" }, { 300.0, "300" }, { 1000.0, "1k" }, { 3000.0, "3k" }, { 10000.0, "10k" } })
        {
            const float y = toY (frequency);
            g.setColour (Colours::text.withAlpha (0.08f));
            g.fillRect ((float) view.getX(), y, (float) view.getWidth(), 1.0f);
            g.setColour (Colours::dim);
            g.drawText (name, 0, juce::roundToInt (y) - 7, 30, 14, juce::Justification::centredRight);
        }

    int channels = 1;
    waitsForWave = false;

    for (const auto& clip : track->clips)
        if (clip.end > viewStart && clip.start < viewEnd && getThumbnail)
            channels = juce::jmax (channels, juce::jmin (2, getThumbnail (clip.file).getNumChannels()));

    for (int channel = 0; channel < channels; ++channel)
    {
        const auto lane = wave.withTop (wave.getY() + wave.getHeight() * channel / channels).withBottom (wave.getY() + wave.getHeight() * (channel + 1) / channels);
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (lane);

        for (const auto& clip : track->clips)
        {
            if (clip.end <= viewStart || clip.start >= viewEnd)
                continue;

            const auto box = juce::Rectangle<float>::leftTopRightBottom (toX (clip.start), (float) lane.getY(), toX (clip.end), (float) lane.getBottom());
            g.setColour (clip.id == clipID ? Colours::clip : Colours::clip.withAlpha (0.6f));
            g.fillRect (box);
            g.setColour (Colours::lane);
            g.fillRect (box.withHeight (1.0f).withY ((float) lane.getCentreY()));
            g.fillRect (box.withWidth (1.0f));
            g.fillRect (box.withLeft (box.getRight() - 1.0f));
            paintWave (g, clip, lane, channel);
        }
    }

    if (channels == 2)
    {
        g.setColour (Colours::panel);
        g.fillRect (wave.withY (wave.getCentreY()).withHeight (1));
    }

    for (const auto& [time, index] : session.getSong().findMarkers (*track))
    {
        if (time < viewStart || time > viewEnd)
            continue;

        const float x = toX (time);
        g.setColour (Colours::accent);
        g.fillRect (x, (float) top.getY(), 1.0f, (float) (wave.getBottom() - top.getY()));
        juce::Path flag;
        flag.addTriangle (x, (float) top.getY() + 2.0f, x + 7.0f, (float) top.getY() + 6.0f, x, (float) top.getY() + 10.0f);
        g.fillPath (flag);
        g.setColour (Colours::text);
        g.drawText (session.getSong().markers[index].name, juce::roundToInt (x) + 10, top.getY(), 100, 13, juce::Justification::centredLeft);
    }

    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (view);

    if (selection)
    {
        const float from = toX (selection->from), to = toX (selection->to);
        const auto band = juce::Rectangle<float>::leftTopRightBottom (from, (float) wave.getY(), to, (float) wave.getBottom());
        g.setColour (Colours::text.withAlpha (0.16f));
        g.fillRect (band);
        const auto box = juce::Rectangle<float>::leftTopRightBottom (from, toY (selection->high), to, selection->low <= 0.0 ? (float) below.getBottom() : toY (selection->low));

        if (! below.isEmpty())
            g.fillRect (box);

        g.setColour (Colours::text);
        g.fillRect (band.withWidth (1.0f));
        g.fillRect (band.withLeft (band.getRight() - 1.0f));

        if (! below.isEmpty())
            g.drawRect (box, 1.0f);
    }

    g.setColour (Colours::text);
    g.fillRect (toX (engine.getPositionSeconds()), (float) view.getY(), 1.0f, (float) view.getHeight());
}

void AudioEditor::resized()
{
    auto bar = getLocalBounds().removeFromTop (28).reduced (4, 2), foot = getLocalBounds().removeFromBottom (28).reduced (4, 3);

    close.setBounds (bar.removeFromRight (26));
    bar.removeFromRight (6);

    for (const auto& [button, width] : std::initializer_list<std::pair<juce::TextButton*, int>> { { &erase, 64 }, { &closeGap, 76 }, { &silence, 54 }, { &trim, 86 }, { &fade, 50 }, { &gain, 54 }, { &repairs, 78 }, { &vocals, 58 }, { &marker, 58 } })
    {
        button->setBounds (bar.removeFromLeft (width));
        bar.removeFromLeft (3);
    }

    for (const auto& [button, width] : std::initializer_list<std::pair<juce::TextButton*, int>> { { &listen, 122 }, { &around, 64 }, { &runUp, 62 }, { &spectrum, 94 } })
    {
        button->setBounds (foot.removeFromLeft (width));
        foot.removeFromLeft (3);
    }

    if (cancel.isVisible())
        cancel.setBounds (foot.removeFromRight (78));

    info.setBounds (foot);
}

//==============================================================================
void AudioEditor::mouseDown (const juce::MouseEvent& e)
{
    drag = Drag::none;

    if (getTrack() == nullptr)
        return;

    if (getMarkerArea().contains (e.getPosition()))
    {
        const auto found = findMarker (e.getPosition());

        if (found && e.mods.isPopupMenu())
            showMarkerMenu (*found);
        else if (found)
            for (const auto& [time, index] : session.getSong().findMarkers (*getTrack()))
                if (index == *found && std::abs (toX (time) - e.position.x) < 71.0f)
                    engine.seek (time);

        return;
    }

    if (! getView().contains (e.getPosition()))
        return;

    if (e.mods.isPopupMenu())
    {
        showMenu (toCut (e.position.x));
        return;
    }

    if (e.mods.isMiddleButtonDown())
    {
        drag = Drag::view;
        anchor = viewStart;
        return;
    }

    const bool inWave = getWaveArea().contains (e.getPosition());

    if (selection && (e.mods.isShiftDown() || (inWave && juce::jmin (std::abs (toX (selection->from) - e.position.x), std::abs (toX (selection->to) - e.position.x)) < 5.0f)))
    {
        // The nearer edge moves, the other one stays.
        const double time = toTime (e.position.x);
        anchor = std::abs (time - selection->from) < std::abs (time - selection->to) ? selection->to : selection->from;
        drag = Drag::time;
        mouseDrag (e);
        return;
    }

    drag = inWave ? Drag::time : Drag::box;
    anchor = toCut (e.position.x);
    anchorFrequency = toFrequency (e.position.y);
    select ({});
}

void AudioEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Drag::view)
    {
        setView (anchor - e.getDistanceFromDragStartX() * (viewEnd - viewStart) / juce::jmax (1, getView().getWidth()), viewEnd - viewStart);
        return;
    }

    if (drag == Drag::none || (! selection && std::abs (e.getDistanceFromDragStartX()) < 3))
        return;

    const auto view = getView().toFloat();

    // Beyond the edge the picture follows.
    if (const float over = e.position.x > view.getRight() ? e.position.x - view.getRight() : juce::jmin (0.0f, e.position.x - view.getX()); std::abs (over) > 0.5f)
    {
        setView (viewStart + (viewEnd - viewStart) * juce::jlimit (-0.05, 0.05, over * 0.001), viewEnd - viewStart);
        beginDragAutoRepeat (30);
    }

    const double time = juce::jmin (toCut (juce::jlimit (view.getX(), view.getRight(), e.position.x)), getEnd());
    Selection next { juce::jmin (anchor, time), juce::jmax (anchor, time) };

    if (drag == Drag::box)
    {
        // Reaching the edge takes everything up or down to there.
        const auto area = getSpectrumArea().toFloat();
        const double frequency = toFrequency (e.position.y);
        next.high = e.position.y <= area.getY() + 3.0f || (float) e.getMouseDownY() <= area.getY() + 3.0f ? 1.0e6 : juce::jmax (anchorFrequency, frequency);
        next.low = e.position.y >= area.getBottom() - 3.0f || (float) e.getMouseDownY() >= area.getBottom() - 3.0f ? 0.0 : juce::jmin (anchorFrequency, frequency);
    }
    else if (selection)
    {
        next.low = selection->low;
        next.high = selection->high;
    }

    select (next);
}

void AudioEditor::mouseUp (const juce::MouseEvent& e)
{
    if (const auto was = std::exchange (drag, Drag::none); was != Drag::time && was != Drag::box)
        return;

    if (! selection)
        engine.seek (toCut (e.position.x));
    else if (engine.isPlayingRange())
        startRange(); // hears the new one at once
    else if (! engine.isPlaying())
        engine.seek (selection->from);
}

void AudioEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto* track = getTrack();

    if (track == nullptr)
        return;

    if (getMarkerArea().contains (e.getPosition()))
    {
        if (const auto found = findMarker (e.getPosition()))
            renameMarker (*found);
        else
            addMarker (toCut (e.position.x));

        return;
    }

    const double time = toTime (e.position.x);

    if (getView().contains (e.getPosition()))
        for (const auto& clip : track->clips)
            if (time >= clip.start && time < clip.end)
                if (const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (clip.file)); reader != nullptr)
                    if (const auto sound = AudioAnalysis::findSound (*reader, clip.toFileTime (time)); ! sound.isEmpty())
                    {
                        const auto times = std::minmax ({ clip.toTime (sound.getStart()), clip.toTime (sound.getEnd()) });
                        drag = Drag::none;
                        select (Selection { juce::jmax (clip.start, times.first), juce::jmin (clip.end, times.second) });
                        engine.seek (selection ? selection->from : time);
                        return;
                    }
}

void AudioEditor::mouseMove (const juce::MouseEvent& e)
{
    const bool inWave = getWaveArea().contains (e.getPosition()), inPicture = getSpectrumArea().contains (e.getPosition());
    const bool atEdge = inWave && selection && juce::jmin (std::abs (toX (selection->from) - e.position.x), std::abs (toX (selection->to) - e.position.x)) < 5.0f;
    setMouseCursor (atEdge ? juce::MouseCursor::LeftRightResizeCursor : inWave ? juce::MouseCursor::IBeamCursor : inPicture ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);

    if (! selection && (inWave || inPicture))
        showInfo (formatSeconds (toTime (e.position.x)) + (inPicture ? ", " + juce::String (juce::roundToInt (toFrequency (e.position.y))) + " Hz" : juce::String()));
}

void AudioEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (getTrack() == nullptr)
        return;

    if (e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
    {
        const float turned = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        setView (viewStart - turned * (viewEnd - viewStart) * 0.5, viewEnd - viewStart);
    }
    else
    {
        zoom (std::pow (2.0, (double) wheel.deltaY * 1.5), toTime (e.position.x));
    }
}
