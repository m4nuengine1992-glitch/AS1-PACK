// Six bands on a curve that can be pulled with the mouse, with what is playing behind it.

#include "BuiltInBase.h"
#include "BuiltInPlugins.h"

#if __has_include("MasterData.h")
 #include "MasterData.h"
#elif __has_include("BinaryData.h")
 #include "BinaryData.h"
#endif

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>
#include <cmath>

namespace
{
juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }

enum class Shape { lowCut, lowShelf, bell, highShelf, highCut };

constexpr int numBands = 6;
constexpr float lowest = 20.0f, highest = 20000.0f;

struct BandInfo { Shape shape; const char* name; float frequency; };

constexpr std::array<BandInfo, numBands> infos { {
    { Shape::lowCut, "Hochpass", lowest },
    { Shape::lowShelf, "Bässe", 110.0f },
    { Shape::bell, "Tiefe Mitten", 350.0f },
    { Shape::bell, "Mitten", 1500.0f },
    { Shape::bell, "Präsenz", 4500.0f },
    { Shape::highShelf, "Höhen", 10000.0f } } };

/** One filter with two poles that may be turned while it runs (after Andrew Simper). */
struct Coefficients
{
    float a1 = 1.0f, a2 = 0.0f, a3 = 0.0f, m0 = 1.0f, m1 = 0.0f, m2 = 0.0f;
    double g = 1.0, k = 1.0;

    static Coefficients make (Shape shape, double frequency, double dB, double q, double rate)
    {
        const double a = std::pow (10.0, dB / 40.0);
        Coefficients c;
        c.g = std::tan (juce::MathConstants<double>::pi * juce::jmin (frequency, rate * 0.49) / rate);
        c.k = 1.0 / q;

        switch (shape)
        {
            case Shape::lowCut:     c.m0 = 1.0f; c.m1 = (float) -c.k; c.m2 = -1.0f; break;
            case Shape::highCut:    c.m0 = 0.0f; c.m1 = 0.0f; c.m2 = 1.0f; break;
            case Shape::lowShelf:   c.g /= std::sqrt (a); c.m1 = (float) (c.k * (a - 1.0)); c.m2 = (float) (a * a - 1.0); break;
            case Shape::highShelf:  c.g *= std::sqrt (a); c.m0 = (float) (a * a); c.m1 = (float) (c.k * (1.0 - a) * a); c.m2 = (float) (1.0 - a * a); break;
            case Shape::bell:
            default:                c.k /= a; c.m1 = (float) (c.k * (a * a - 1.0)); break;
        }

        const double a1 = 1.0 / (1.0 + c.g * (c.g + c.k));
        c.a1 = (float) a1;
        c.a2 = (float) (c.g * a1);
        c.a3 = (float) (c.g * c.g * a1);
        return c;
    }

    double getGain (double frequency, double rate) const
    {
        const std::complex<double> s (0.0, std::tan (juce::MathConstants<double>::pi * juce::jmin (frequency, rate * 0.4999) / rate) / g);
        return std::abs ((double) m0 + ((double) m1 * s + (double) m2) / (s * s + k * s + 1.0));
    }
};

class Equaliser final : public BuiltInBase
{
public:
    struct Band { juce::AudioParameterFloat *frequency = nullptr, *gain = nullptr, *q = nullptr; juce::AudioParameterBool* active = nullptr; };

    Equaliser()  : BuiltInBase ("EQ")
    {
        const auto hertz = [] (float v) { return v < 1000.0f ? juce::String (v, 0) + " Hz" : juce::String (v / 1000.0f, 2) + " kHz"; };
        const auto dB = [] (float v) { return (v > 0.0f ? "+" : "") + juce::String (v, 1) + " dB"; };

        for (size_t i = 0; i < infos.size(); ++i)
        {
            const juce::String number ((int) i), label = utf8 (infos[i].name);
            const bool cut = infos[i].shape == Shape::lowCut;
            bands[i].frequency = add ("f" + number, label, lowest, highest, 0.0f, infos[i].frequency,
                                      cut ? ToText ([hertz] (float v) { return v < lowest * 1.02f ? juce::String ("aus") : hertz (v); }) : ToText (hertz));
            bands[i].active = new juce::AudioParameterBool (juce::ParameterID ("b" + number, 1), label + " Aktiv", true);
            addParameter (bands[i].active);

            if (cut)
                continue;

            bands[i].gain = add ("g" + number, label + " dB", -24.0f, 24.0f, 0.0f, 0.0f, dB);
            bands[i].q = add ("q" + number, label + utf8 (" Güte (Q)"), 0.2f, 8.0f, 1.0f, infos[i].shape == Shape::bell ? 1.0f : 0.71f, [] (float v) { return juce::String (v, 2); });
        }

        highCut = add ("f6", utf8 ("Tiefpass"), lowest, highest, 0.0f, highest, [hertz] (float v) { return v > highest * 0.98f ? juce::String ("aus") : hertz (v); });
        highCutActive = new juce::AudioParameterBool (juce::ParameterID ("b6", 1), utf8 ("Tiefpass Aktiv"), true);
        addParameter (highCutActive);
        output = add ("out", "Ausgang", -24.0f, 24.0f, 0.0f, 0.0f, dB);
    }

    void prepareToPlay (double, int) override
    {
        stages = {};

        for (auto& stage : stages)
            stage.fresh = true;

        level = juce::Decibels::decibelsToGain (output->get());
    }

    using AudioProcessor::processBlock;

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        const float aim = juce::Decibels::decibelsToGain (output->get());

        for (int from = 0; from < audio.getNumSamples(); from += step)
        {
            const int count = juce::jmin (step, audio.getNumSamples() - from);

            for (size_t s = 0; s < stages.size(); ++s)
                run (stages[s], getWish (s), audio, from, count);

            const float next = std::abs (aim - level) < 1.0e-5f ? aim : level + (aim - level) * 0.15f;

            if (! juce::exactlyEqual (level, 1.0f) || ! juce::exactlyEqual (next, 1.0f))
                for (int c = 0; c < 2; ++c)
                    audio.applyGainRamp (c, from, count, level, next);

            level = next;
        }

        if (watched.load (std::memory_order_relaxed))
        {
            const int count = juce::jmin (audio.getNumSamples(), fifo.getFreeSpace());
            const auto scope = fifo.write (count);

            for (int i = 0; i < count; ++i)
                heard[(size_t) (i < scope.blockSize1 ? scope.startIndex1 + i : scope.startIndex2 + i - scope.blockSize1)] = (audio.getSample (0, i) + audio.getSample (1, i)) * 0.5f;
        }
    }

    /** Of all bands together. */
    double getGain (double frequency) const
    {
        const double rate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
        double gain = juce::Decibels::decibelsToGain ((double) output->get());

        for (size_t s = 0; s < numStages; ++s)
            if (const auto wish = getWish (s); wish.active)
                gain *= Coefficients::make (wish.shape, wish.frequency, wish.dB, wish.q, rate).getGain (frequency, rate);

        return gain;
    }

    /** Message thread. */
    int readHeard (float* target, int most)
    {
        const int count = juce::jmin (most, fifo.getNumReady());
        const auto scope = fifo.read (count);

        for (int i = 0; i < count; ++i)
            target[i] = heard[(size_t) (i < scope.blockSize1 ? scope.startIndex1 + i : scope.startIndex2 + i - scope.blockSize1)];

        return count;
    }

    juce::AudioProcessorEditor* createEditor() override;

    std::array<Band, numBands> bands;
    juce::AudioParameterFloat *highCut = nullptr, *output = nullptr;
    juce::AudioParameterBool* highCutActive = nullptr;
    std::atomic<bool> watched { false };

private:
    static constexpr int step = 32;
    static constexpr size_t numStages = 9; // two for each of the cuts, one for every other band

    struct Wish { Shape shape = Shape::bell; double frequency = 1000.0, dB = 0.0, q = 1.0; bool active = false; };

    struct Stage
    {
        Coefficients c;
        Wish now;
        std::array<std::array<float, 2>, 2> memory {};
        bool fresh = true, running = false;
    };

    Wish getWish (size_t stage) const
    {
        static constexpr double steep[] { 0.5411961, 1.3065630 }; // together 24 dB per octave without a peak

        if (stage < 2)
            return { Shape::lowCut, bands[0].frequency->get(), 0.0, steep[stage], bands[0].active->get() && bands[0].frequency->get() >= lowest * 1.02f };

        if (stage >= 7)
            return { Shape::highCut, highCut->get(), 0.0, steep[stage - 7], highCutActive->get() && highCut->get() <= highest * 0.98f };

        const auto& band = bands[stage - 1];
        return { infos[stage - 1].shape, band.frequency->get(), band.gain->get(), band.q->get(), band.active->get() && std::abs (band.gain->get()) > 0.02f };
    }

    void run (Stage& stage, Wish wish, juce::AudioBuffer<float>& audio, int from, int count) const
    {
        const bool cut = wish.shape == Shape::lowCut || wish.shape == Shape::highCut;

        if (! wish.active && ! stage.running)
            return;

        // Out of use: a bell glides to nothing, a cut to the end of what can be heard.
        if (! wish.active && ! cut)
            wish.dB = 0.0;

        if (! stage.running)
        {
            stage.running = true;
            stage.memory = {};

            if (! stage.fresh)
            {
                stage.now = wish;
                stage.now.dB = 0.0;

                if (cut)
                    stage.now.frequency = wish.shape == Shape::lowCut ? lowest : highest;
            }
            else
            {
                stage.now = wish;
            }

            stage.c = Coefficients::make (stage.now.shape, stage.now.frequency, stage.now.dB, stage.now.q, getSampleRate());
        }

        stage.fresh = false;

        if (! juce::exactlyEqual (stage.now.frequency, wish.frequency) || ! juce::exactlyEqual (stage.now.dB, wish.dB) || ! juce::exactlyEqual (stage.now.q, wish.q))
        {
            auto next = stage.now;
            const auto approach = [] (double value, double target, double close) { return std::abs (target - value) < close ? target : value + (target - value) * 0.15; };
            next.frequency = std::exp (approach (std::log (stage.now.frequency), std::log (wish.frequency), 1.0e-4));
            next.dB = approach (stage.now.dB, wish.dB, 1.0e-3);
            next.q = approach (stage.now.q, wish.q, 1.0e-3);
            stage.now = next;
            stage.c = Coefficients::make (next.shape, next.frequency, next.dB, next.q, getSampleRate());
        }

        const auto c = stage.c;

        for (int channel = 0; channel < 2; ++channel)
        {
            auto* samples = audio.getWritePointer (channel, from);
            auto& m = stage.memory[(size_t) channel];

            for (int i = 0; i < count; ++i)
            {
                const float in = samples[i], v3 = in - m[1], v1 = c.a1 * m[0] + c.a2 * v3, v2 = m[1] + c.a2 * m[0] + c.a3 * v3;
                m[0] = 2.0f * v1 - m[0];
                m[1] = 2.0f * v2 - m[1];
                samples[i] = c.m0 * in + c.m1 * v1 + c.m2 * v2;
            }
        }

        if (! wish.active && (cut ? std::abs (std::log (stage.now.frequency / wish.frequency)) < 1.0e-3 : juce::exactlyEqual (stage.now.dB, 0.0)))
            stage.running = false;
    }

    std::array<Stage, numStages> stages;
    float level = 1.0f;
    juce::AbstractFifo fifo { 1 << 15 };
    std::vector<float> heard = std::vector<float> (1 << 15);
};

//==============================================================================
class EqualiserEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit EqualiserEditor (Equaliser& e)  : AudioProcessorEditor (e), eq (e)
    {
        for (auto* slider : { &frequency, &gain, &width, &output })
        {
            slider->setSliderStyle (juce::Slider::LinearHorizontal);
            slider->setTextBoxStyle (juce::Slider::TextBoxRight, false, 78, 22);
            addAndMakeVisible (slider);
        }

        for (auto* label : { &name, &frequencyLabel, &gainLabel, &widthLabel, &outputLabel })
            addAndMakeVisible (label);

        addAndMakeVisible (bandActive);
        bandActive.setButtonText ("Aktiv");
        bandActive.setClickingTogglesState (true);
        bandActive.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffd98b2b));
        bandActive.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff121417));
        addAndMakeVisible (resetBand);
        resetBand.setButtonText ("Reset");
        resetBand.onClick = [this]
        {
            const auto band = getBand (selected);
            for (auto* p : { band.frequency, band.gain, band.q })
                if (p != nullptr)
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (static_cast<juce::AudioProcessorParameter*> (p)->getDefaultValue());
                    p->endChangeGesture();
                }
            if (band.active != nullptr)
            {
                band.active->beginChangeGesture();
                band.active->setValueNotifyingHost (1.0f);
                band.active->endChangeGesture();
            }
        };

        name.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        frequencyLabel.setText ("Frequenz", juce::dontSendNotification);
        gainLabel.setText ("Pegel", juce::dontSendNotification);
        widthLabel.setText (utf8 ("Schärfe"), juce::dontSendNotification);
        outputLabel.setText ("Ausgang", juce::dontSendNotification);
        outputAttachment = std::make_unique<juce::SliderParameterAttachment> (*eq.output, output);
        recent.assign (size, 0.0f);
        shown.assign (size / 2, -100.0f);
        fftWork.assign (size * 2, 0.0f);
        select (3);
        setSize (720, 450);
        eq.watched = true;
        startTimerHz (30);
    }

    ~EqualiserEditor() override     { eq.watched = false; }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);
        auto lower = area.removeFromBottom (96);
        curve = area.withTrimmedBottom (6);
        auto topRow = lower.removeFromTop (26);
        resetBand.setBounds (topRow.removeFromRight (64));
        topRow.removeFromRight (6);
        bandActive.setBounds (topRow.removeFromRight (64));
        name.setBounds (topRow);
        lower.removeFromTop (2);
        auto first = lower.removeFromTop (34), second = lower;
        const auto put = [] (juce::Rectangle<int> line, juce::Label& label, juce::Slider& slider)
        {
            label.setBounds (line.removeFromLeft (76));
            slider.setBounds (line);
        };
        put (first.removeFromLeft (first.getWidth() / 2 - 8), frequencyLabel, frequency);
        put (first.withTrimmedLeft (16), gainLabel, gain);
        put (second.removeFromLeft (second.getWidth() / 2 - 8), widthLabel, width);
        put (second.withTrimmedLeft (16), outputLabel, output);
    }

    void paint (juce::Graphics& g) override
    {
        auto& look = getLookAndFeel();
        const auto text = look.findColour (juce::Label::textColourId), line = look.findColour (juce::Slider::backgroundColourId), back = look.findColour (juce::ResizableWindow::backgroundColourId);
        g.fillAll (back);
        g.setColour (back.darker (0.35f));
        g.fillRect (curve);
        g.saveState();
        g.reduceClipRegion (curve);
        g.setFont (juce::FontOptions (11.0f));

        for (const float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        {
            const int x = juce::roundToInt (toX (f));
            g.setColour (line);
            g.fillRect (x, curve.getY(), 1, curve.getHeight());
            g.setColour (text.withAlpha (0.5f));
            g.drawText (f < 1000.0f ? juce::String ((int) f) : juce::String ((int) f / 1000) + "k", x + 3, curve.getBottom() - 16, 40, 14, juce::Justification::centredLeft);
        }

        for (int dB = -18; dB <= 18; dB += 6)
        {
            g.setColour (line.withMultipliedAlpha (dB == 0 ? 1.0f : 0.6f));
            g.fillRect (curve.getX(), juce::roundToInt (toY ((float) dB)), curve.getWidth(), dB == 0 ? 2 : 1);
            g.setColour (text.withAlpha (0.5f));
            g.drawText ((dB > 0 ? "+" : "") + juce::String (dB), curve.getX() + 3, juce::roundToInt (toY ((float) dB)) - 14, 30, 13, juce::Justification::centredLeft);
        }

        // What is playing, from 0 to -84 dB
        juce::Path sound;
        const float bottom = (float) curve.getBottom();
        sound.startNewSubPath ((float) curve.getX(), bottom);

        for (int x = 0; x <= curve.getWidth(); x += 2)
        {
            const double rate = juce::jmax (8000.0, eq.getSampleRate());
            const float bin = toFrequency ((float) (curve.getX() + x)) * (float) size / (float) rate, next = toFrequency ((float) (curve.getX() + x + 2)) * (float) size / (float) rate;
            const int first = juce::jlimit (0, size / 2 - 2, (int) bin), last = juce::jlimit (first, size / 2 - 2, (int) next);
            float value = shown[(size_t) first] + (shown[(size_t) first + 1] - shown[(size_t) first]) * juce::jlimit (0.0f, 1.0f, bin - (float) first);

            for (int i = first + 1; i <= last; ++i)
                value = juce::jmax (value, shown[(size_t) i]);

            sound.lineTo ((float) (curve.getX() + x), juce::jmap (juce::jlimit (-84.0f, 0.0f, value), -84.0f, 0.0f, bottom, (float) curve.getY()));
        }

        sound.lineTo ((float) curve.getRight(), bottom);
        sound.closeSubPath();
        g.setColour (juce::Colour (0xff4e8c6f).withAlpha (0.18f));
        g.fillPath (sound);

        juce::Path path;

        for (int x = 0; x <= curve.getWidth(); ++x)
        {
            const auto dB = (float) juce::Decibels::gainToDecibels (eq.getGain (toFrequency ((float) (curve.getX() + x))), -100.0);
            const juce::Point<float> p ((float) (curve.getX() + x), toY (juce::jlimit (-60.0f, 60.0f, dB)));

            if (x == 0)
                path.startNewSubPath (p);
            else
                path.lineTo (p);
        }

        const auto amber = juce::Colour (0xffd98b2b);
        g.setColour (amber);
        g.strokePath (path, juce::PathStrokeType (2.0f));

       #if __has_include("MasterData.h")
        if (const auto logo = juce::ImageCache::getFromMemory (MasterData::m4nuenginewatermark_png, MasterData::m4nuenginewatermark_pngSize); logo.isValid())
        {
            g.setOpacity (0.82f);
            g.drawImageWithin (logo, curve.getRight() - 114, curve.getY() + 8, 104, 32, juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize);
            g.setOpacity (1.0f);
        }
       #elif __has_include("BinaryData.h")
        if (const auto logo = juce::ImageCache::getFromMemory (BinaryData::finstaaudioworkslogo_png, BinaryData::finstaaudioworkslogo_pngSize); logo.isValid())
        {
            g.setOpacity (0.82f);
            g.drawImageWithin (logo, curve.getRight() - 114, curve.getY() + 8, 104, 32, juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize);
            g.setOpacity (1.0f);
        }
       #endif

        for (int i = 0; i < numPoints; ++i)
        {
            const auto area = juce::Rectangle<float> (16.0f, 16.0f).withCentre (getPoint (i));
            const bool active = isUsed (i);
            g.setColour (i == selected ? amber : back.brighter (0.25f));
            g.fillEllipse (area);
            g.setColour (i == selected ? back : active ? text : text.withAlpha (0.4f));
            g.drawEllipse (area, 1.0f);
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText (juce::String (i + 1), area, juce::Justification::centred);
        }

        g.restoreState();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragged = findPoint (e.position);

        if (dragged < 0)
            return;

        select (dragged);
        const auto band = getBand (dragged);
        band.frequency->beginChangeGesture();

        if (band.gain != nullptr)
            band.gain->beginChangeGesture();

        grabbed = getPoint (dragged) - e.position;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged < 0)
            return;

        const auto band = getBand (dragged);
        const auto place = e.position + grabbed;
        *band.frequency = juce::jlimit (lowest, highest, toFrequency (place.x));

        if (band.gain != nullptr)
            *band.gain = juce::jlimit (-24.0f, 24.0f, toDecibels (place.y));
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragged < 0)
            return;

        const auto band = getBand (dragged);
        band.frequency->endChangeGesture();

        if (band.gain != nullptr)
            band.gain->endChangeGesture();

        dragged = -1;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (const int i = findPoint (e.position); i >= 0)
        {
            const auto band = getBand (i);

            for (auto* parameter : { band.frequency, band.gain, band.q })
                if (parameter != nullptr)
                {
                    parameter->beginChangeGesture();
                    parameter->setValueNotifyingHost (static_cast<juce::AudioProcessorParameter*> (parameter)->getDefaultValue());
                    parameter->endChangeGesture();
                }
        }
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (! curve.contains (e.getPosition()))
            return;

        if (const auto band = getBand (selected); band.q != nullptr)
        {
            band.q->beginChangeGesture();
            *band.q = juce::jlimit (0.2f, 8.0f, band.q->get() * std::exp ((wheel.isReversed ? -1.0f : 1.0f) * wheel.deltaY));
            band.q->endChangeGesture();
        }
    }

private:
    static constexpr int order = 12, size = 1 << order, numPoints = numBands + 1;

    Equaliser::Band getBand (int i) const       { return i < numBands ? eq.bands[(size_t) i] : Equaliser::Band { eq.highCut, nullptr, nullptr, eq.highCutActive }; }

    bool isUsed (int i) const
    {
        const auto band = getBand (i);
        if (band.active != nullptr && ! band.active->get())
            return false;
        return band.gain != nullptr ? std::abs (band.gain->get()) > 0.02f : i == 0 ? band.frequency->get() >= lowest * 1.02f : band.frequency->get() <= highest * 0.98f;
    }

    float toX (float f) const                   { return (float) curve.getX() + (float) curve.getWidth() * std::log (f / lowest) / std::log (highest / lowest); }
    float toFrequency (float x) const           { return lowest * std::pow (highest / lowest, (x - (float) curve.getX()) / (float) curve.getWidth()); }
    float toY (float dB) const                  { return (float) curve.getCentreY() - dB * (float) curve.getHeight() / 52.0f; }
    float toDecibels (float y) const            { return ((float) curve.getCentreY() - y) * 52.0f / (float) curve.getHeight(); }

    juce::Point<float> getPoint (int i) const
    {
        const auto band = getBand (i);
        return { juce::jlimit ((float) curve.getX() + 9.0f, (float) curve.getRight() - 9.0f, toX (band.frequency->get())), toY (band.gain != nullptr ? band.gain->get() : 0.0f) };
    }

    int findPoint (juce::Point<float> place) const
    {
        int best = -1;
        float nearest = 16.0f;

        for (int i = 0; i < numPoints; ++i)
            if (const float distance = getPoint (i).getDistanceFrom (place) - (i == selected ? 1.0f : 0.0f); distance < nearest)
            {
                nearest = distance;
                best = i;
            }

        return best;
    }

    void select (int i)
    {
        if (i == selected)
            return;

        selected = i;
        const auto band = getBand (i);
        name.setText (juce::String (i + 1) + "  " + utf8 (i < numBands ? infos[(size_t) i].name : "Tiefpass"), juce::dontSendNotification);
        activeAttachment.reset();
        frequencyAttachment.reset(); // all of the old ones first, or the band before takes over the values of this one
        gainAttachment.reset();
        widthAttachment.reset();
        if (band.active != nullptr)
            activeAttachment = std::make_unique<juce::ButtonParameterAttachment> (*band.active, bandActive);
        frequencyAttachment = std::make_unique<juce::SliderParameterAttachment> (*band.frequency, frequency);
        gain.setEnabled (band.gain != nullptr);
        width.setEnabled (band.q != nullptr);

        if (band.gain != nullptr)
        {
            gainAttachment = std::make_unique<juce::SliderParameterAttachment> (*band.gain, gain);
            widthAttachment = std::make_unique<juce::SliderParameterAttachment> (*band.q, width);
        }
        else
        {
            gain.setValue (0.0, juce::dontSendNotification);
            width.setValue (0.71, juce::dontSendNotification);
        }

        repaint();
    }

    void timerCallback() override
    {
        std::array<float, 8192> fresh;
        bool any = false;

        while (const int count = eq.readHeard (fresh.data(), (int) fresh.size()))
        {
            const int kept = juce::jmin (count, (int) size);
            std::rotate (recent.begin(), recent.begin() + kept, recent.end());
            std::copy (fresh.data() + count - kept, fresh.data() + count, recent.end() - kept);
            any = true;
        }

        std::fill (fftWork.begin(), fftWork.end(), 0.0f);

        if (any)
        {
            std::copy (recent.begin(), recent.end(), fftWork.begin());
            window.multiplyWithWindowingTable (fftWork.data(), size);
            fft.performFrequencyOnlyForwardTransform (fftWork.data(), true);
        }

        for (size_t i = 0; i < shown.size(); ++i)
            shown[i] = juce::jmax (shown[i] - 1.5f, juce::Decibels::gainToDecibels (fftWork[i] * 4.0f / (float) size, -100.0f));

        repaint (curve);
    }

    Equaliser& eq;
    juce::Rectangle<int> curve;
    juce::Slider frequency, gain, width, output;
    juce::TextButton bandActive, resetBand;
    juce::Label name, frequencyLabel, gainLabel, widthLabel, outputLabel;
    std::unique_ptr<juce::ButtonParameterAttachment> activeAttachment;
    std::unique_ptr<juce::SliderParameterAttachment> frequencyAttachment, gainAttachment, widthAttachment, outputAttachment;
    int selected = -1, dragged = -1;
    juce::Point<float> grabbed;
    std::vector<float> recent, shown, fftWork;
    juce::dsp::FFT fft { order };
    juce::dsp::WindowingFunction<float> window { (size_t) size, juce::dsp::WindowingFunction<float>::hann, false };
};

juce::AudioProcessorEditor* Equaliser::createEditor()       { return new EqualiserEditor (*this); }
}

std::unique_ptr<juce::AudioProcessor> createEqualiser()     { return std::make_unique<Equaliser>(); }
