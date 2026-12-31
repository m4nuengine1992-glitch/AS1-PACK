// Auto EQ: four bands with the filters of the Master Channel, and an analysis that sets them.

#include <JuceHeader.h>
#include "BinaryData.h"
#include "EqAdvice.h"

#include <array>
#include <atomic>
#include <cmath>
#include <optional>

namespace
{
#include "EqResponse.h"
#include "PluginBase.h"

constexpr int numBands = EqAdvice::numBands;
constexpr float lowest = 20.0f, highest = 20000.0f, mostGain = 18.0f;

juce::String utf8 (const char* s)           { return juce::String::fromUTF8 (s); }
juce::String getTypeName (int type)         { static const char* const names[] { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut" }; return names[juce::jlimit (0, 4, type)]; }
juce::String getProfileName (int profile)   { static const char* const names[] { "Neutral", "Vocals", "Mix" }; return names[juce::jlimit (0, 2, profile)]; }
juce::String getFrequencyText (float v)     { return v < 999.5f ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000.0f, 2) + " kHz"; }
juce::String getGainText (float v)          { return (v > 0.0f ? "+" : "") + juce::String (v, 1) + " dB"; }
bool usesGain (int type)                    { return type < 3; }
bool usesQ (int type)                       { return type == 0 || type > 2; }

/** Hands sound to the window without waiting. */
class Tap
{
public:
    void write (const juce::AudioBuffer<float>& audio)
    {
        const auto scope = fifo.write (juce::jmin (audio.getNumSamples(), fifo.getFreeSpace()));

        for (int c = 0; c < 2; ++c)
        {
            juce::FloatVectorOperations::copy (memory.getWritePointer (c, scope.startIndex1), audio.getReadPointer (juce::jmin (c, audio.getNumChannels() - 1)), scope.blockSize1);
            juce::FloatVectorOperations::copy (memory.getWritePointer (c, scope.startIndex2), audio.getReadPointer (juce::jmin (c, audio.getNumChannels() - 1), scope.blockSize1), scope.blockSize2);
        }
    }

    int read (juce::AudioBuffer<float>& target)
    {
        const auto scope = fifo.read (juce::jmin (target.getNumSamples(), fifo.getNumReady()));

        for (int c = 0; c < 2; ++c)
        {
            target.copyFrom (c, 0, memory, c, scope.startIndex1, scope.blockSize1);
            target.copyFrom (c, scope.blockSize1, memory, c, scope.startIndex2, scope.blockSize2);
        }

        return scope.blockSize1 + scope.blockSize2;
    }

private:
    static constexpr int size = 1 << 16;
    juce::AbstractFifo fifo { size };
    juce::AudioBuffer<float> memory { 2, size };
};

class FourBandEq final : public PluginBase
{
public:
    struct Band { juce::AudioParameterFloat *on, *type, *frequency, *gain, *q; };

    /** What one band does right now, the strength included. */
    struct Setting
    {
        bool on = false;
        int type = 0;
        float frequency = 1000.0f, gain = 0.0f, q = 1.0f;

        bool operator== (const Setting& o) const
        {
            return on == o.on && type == o.type && juce::exactlyEqual (frequency, o.frequency) && juce::exactlyEqual (gain, o.gain) && juce::exactlyEqual (q, o.q);
        }

        EqResponse::Coeffs design (double rate) const   { return on ? EqResponse::makeBand (type, rate, frequency, q, gain) : EqResponse::Coeffs(); }
    };

    FourBandEq()  : PluginBase ("Auto EQ")
    {
        static constexpr std::array<EqAdvice::Band, numBands> initial { { { 1, 100.0f, 0.0f, 0.71f }, { 0, 350.0f, 0.0f, 1.0f }, { 0, 2500.0f, 0.0f, 1.0f }, { 2, 9000.0f, 0.0f, 0.71f } } };

        for (size_t i = 0; i < bands.size(); ++i)
        {
            const juce::String n ((int) i + 1), label = "Band " + n + " ";
            bands[i].on = add ("on" + n, label + "aktiv", 0.0f, 1.0f, 0.5f, 1.0f, [] (float v) { return juce::String (v >= 0.5f ? "an" : "aus"); });
            bands[i].type = add ("type" + n, label + "Typ", 0.0f, 4.0f, 2.0f, (float) initial[i].type, [] (float v) { return getTypeName (juce::roundToInt (v)); });
            bands[i].frequency = add ("freq" + n, label + "Frequenz", lowest, highest, 0.0f, initial[i].frequency, getFrequencyText);
            bands[i].gain = add ("gain" + n, label + "Gain", -mostGain, mostGain, 0.0f, 0.0f, getGainText);
            bands[i].q = add ("q" + n, label + "Q", 0.2f, 10.0f, 1.0f, initial[i].q, [] (float v) { return juce::String (v, 2); });
        }

        amount = add ("amount", utf8 ("Stärke"), 0.0f, 100.0f, 50.0f, 100.0f, [] (float v) { return juce::String (juce::roundToInt (v)) + " %"; });
        output = add ("out", "Ausgang", -24.0f, 24.0f, 0.0f, 0.0f, getGainText);
        profile = add ("profile", "Profil", 0.0f, 2.0f, 1.0f, (float) EqAdvice::vocal, [] (float v) { return getProfileName (juce::roundToInt (v)); });
    }

    Setting getSetting (size_t band) const
    {
        const auto& b = bands[band];
        return { b.on->get() >= 0.5f, juce::roundToInt (b.type->get()), b.frequency->get(), b.gain->get() * amount->get() * 0.01f, b.q->get() };
    }

    void prepareToPlay (double, int) override
    {
        for (size_t i = 0; i < filters.size(); ++i)
        {
            filters[i] = {};
            filters[i].setting = getSetting (i);
            filters[i].now = filters[i].aim = filters[i].setting.design (getSampleRate());
        }

        level = juce::Decibels::decibelsToGain (output->get());
    }

    using AudioProcessor::processBlock;

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;

        if (watched.load (std::memory_order_relaxed))
            tap.write (audio);

        for (size_t i = 0; i < filters.size(); ++i)
        {
            if (const auto setting = getSetting (i); ! (setting == filters[i].setting))
            {
                filters[i].setting = setting;
                filters[i].aim = setting.design (getSampleRate());
                filters[i].moving = true;
            }

            filters[i].process (audio, 1.0 - std::exp (-1.0 / (0.008 * getSampleRate())));
        }

        const float aim = juce::Decibels::decibelsToGain (output->get());

        if (! juce::exactlyEqual (level, 1.0f) || ! juce::exactlyEqual (aim, 1.0f))
            for (int c = 0; c < audio.getNumChannels(); ++c)
                audio.applyGainRamp (c, 0, audio.getNumSamples(), level, aim);

        level = aim;
    }

    juce::AudioProcessorEditor* createEditor() override;

    std::array<Band, numBands> bands {};
    juce::AudioParameterFloat *amount = nullptr, *output = nullptr, *profile = nullptr;
    std::atomic<bool> watched { false };
    Tap tap;
    std::optional<std::array<std::array<float, 5>, numBands>> before; // the bands before the last analysis, for the window

private:
    struct Filter
    {
        /** The coefficients glide in a straight line. Between two stable filters every one on the way is stable too. */
        void process (juce::AudioBuffer<float>& audio, double blend)
        {
            const bool flat = juce::exactlyEqual (now.b0, 1.0) && juce::exactlyEqual (now.b1, 0.0) && juce::exactlyEqual (now.b2, 0.0)
                                && juce::exactlyEqual (now.a1, 0.0) && juce::exactlyEqual (now.a2, 0.0);

            if (flat && ! moving)
            {
                memory = {};
                return;
            }

            auto *left = audio.getWritePointer (0), *right = audio.getNumChannels() > 1 ? audio.getWritePointer (1) : nullptr;

            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                if (moving)
                {
                    double distance = 0.0;

                    for (auto part : { &EqResponse::Coeffs::b0, &EqResponse::Coeffs::b1, &EqResponse::Coeffs::b2, &EqResponse::Coeffs::a1, &EqResponse::Coeffs::a2 })
                    {
                        now.*part += (aim.*part - now.*part) * blend;
                        distance += std::abs (aim.*part - now.*part);
                    }

                    if (distance < 1.0e-7)
                    {
                        now = aim;
                        moving = false;
                    }
                }

                left[i] = run (left[i], memory[0]);

                if (right != nullptr)
                    right[i] = run (right[i], memory[1]);
            }
        }

        float run (double in, std::array<double, 2>& z) const
        {
            const double out = now.b0 * in + z[0];
            z[0] = now.b1 * in - now.a1 * out + z[1];
            z[1] = now.b2 * in - now.a2 * out;
            return (float) out;
        }

        Setting setting;
        EqResponse::Coeffs now, aim;
        std::array<std::array<double, 2>, 2> memory {};
        bool moving = false;
    };

    std::array<Filter, numBands> filters;
    float level = 1.0f;
};

//==============================================================================
const juce::Colour back { 0xff2a3140 }, panel { 0xff394256 }, well { 0xff1b212e }, print { 0xfff0f4fa }, quiet { 0xffb4bfd4 }, line { 0xff5f6e8c };
const std::array<juce::Colour, numBands> tints { juce::Colour (0xffcf5474), juce::Colour (0xffc062a0), juce::Colour (0xffa678cc), juce::Colour (0xff6a9fd6) };

juce::Font makeFont (float height, bool strong = false)
{
    static const auto medium = juce::Typeface::createSystemTypefaceFor (BinaryData::InterMedium_ttf, (size_t) BinaryData::InterMedium_ttfSize);
    static const auto regular = juce::Typeface::createSystemTypefaceFor (BinaryData::InterRegular_ttf, (size_t) BinaryData::InterRegular_ttfSize);
    return juce::Font (juce::FontOptions (strong ? medium : regular).withHeight (height));
}

class Look final : public juce::LookAndFeel_V4
{
public:
    Look()
    {
        for (const auto& [id, colour] : std::initializer_list<std::pair<int, juce::Colour>> {
                 { juce::Label::textColourId, quiet },                      { juce::Slider::textBoxTextColourId, print },
                 { juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack }, { juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack },
                 { juce::Slider::textBoxHighlightColourId, line },          { juce::Slider::rotarySliderFillColourId, quiet },
                 { juce::TextEditor::backgroundColourId, well },            { juce::TextEditor::textColourId, print },
                 { juce::TextEditor::highlightedTextColourId, print },      { juce::TextEditor::focusedOutlineColourId, line },
                 { juce::CaretComponent::caretColourId, print },            { juce::PopupMenu::backgroundColourId, panel },
                 { juce::PopupMenu::textColourId, print },                  { juce::PopupMenu::highlightedBackgroundColourId, line },
                 { juce::PopupMenu::highlightedTextColourId, print } })
            setColour (id, colour);
    }

    juce::Font getLabelFont (juce::Label&) override                 { return makeFont (13.5f); }
    juce::Font getPopupMenuFont() override                          { return makeFont (15.0f); }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position, float from, float to, juce::Slider& slider) override
    {
        const auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
        const auto centre = area.getCentre();
        const float radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 3.0f, angle = from + position * (to - from), alpha = slider.isEnabled() ? 1.0f : 0.3f;
        const float zero = slider.getMinimum() < 0.0 ? from + (float) slider.valueToProportionOfLength (0.0) * (to - from) : from;
        const juce::PathStrokeType stroke (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        juce::Path track, value;
        track.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, from, to, true);
        value.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, juce::jmin (zero, angle), juce::jmax (zero, angle), true);
        g.setColour (well);
        g.strokePath (track, stroke);
        g.setColour (slider.findColour (juce::Slider::rotarySliderFillColourId).withMultipliedAlpha (alpha));
        g.strokePath (value, stroke);

        const auto disc = juce::Rectangle<float> (radius * 1.52f, radius * 1.52f).withCentre (centre);
        g.setColour (juce::Colours::black.withAlpha (0.35f * alpha));
        g.fillEllipse (disc.translated (0.0f, 2.5f));
        g.setGradientFill ({ juce::Colour (slider.isMouseOverOrDragging() ? 0xff7f8fb0 : 0xff6d7b9b).withAlpha (alpha), centre.x, disc.getY(), juce::Colour (0xff3c4760).withAlpha (alpha), centre.x, disc.getBottom(), false });
        g.fillEllipse (disc);
        g.setColour (print.withAlpha (0.20f * alpha));
        g.drawEllipse (disc.reduced (0.5f), 1.0f);
        g.setColour (print.withAlpha (alpha));
        g.drawLine ({ centre.getPointOnCircumference (radius * 0.3f, angle), centre.getPointOnCircumference (radius * 0.66f, angle) }, 2.4f);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&, bool over, bool down) override
    {
        const auto area = button.getLocalBounds().toFloat().reduced (0.5f);
        const float alpha = button.isEnabled() ? 1.0f : 0.4f;
        const bool strong = button.getComponentID() == "strong";
        g.setColour ((strong ? juce::Colour (0xff8a50aa) : panel.brighter (0.12f)).brighter (down ? 0.25f : over ? 0.12f : 0.0f).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (area, 5.0f);
        g.setColour (print.withAlpha (0.16f * alpha));
        g.drawRoundedRectangle (area, 5.0f, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool) override
    {
        g.setColour (print.withAlpha (button.isEnabled() ? 1.0f : 0.4f));
        g.setFont (makeFont (14.5f, true));
        auto area = button.getLocalBounds().toFloat();

        if (button.getComponentID() == "menu") // an arrow says that it opens a list
        {
            const auto tip = area.removeFromRight (20.0f).getCentre().translated (-3.0f, 2.5f);
            juce::Path arrow;
            arrow.startNewSubPath (tip.translated (-4.0f, -4.0f));
            arrow.lineTo (tip);
            arrow.lineTo (tip.translated (4.0f, -4.0f));
            g.strokePath (arrow, juce::PathStrokeType (1.5f));
        }

        g.drawText (button.getButtonText(), area, juce::Justification::centred, false);
    }
};

void setWithGesture (juce::AudioParameterFloat& parameter, float value)
{
    if (juce::exactlyEqual (parameter.get(), value))
        return;

    parameter.beginChangeGesture();
    parameter = value;
    parameter.endChangeGesture();
}

/** The curve with the spectrum behind it. */
class Graph final : public juce::Component
{
public:
    explicit Graph (FourBandEq& e)  : eq (e) {}

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        juce::Path shape;
        shape.addRoundedRectangle (area.reduced (0.5f), 6.0f);
        g.setColour (well);
        g.fillPath (shape);
        {
            const juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (shape);
            g.setFont (makeFont (12.0f));

            for (const float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
            {
                g.setColour (print.withAlpha (0.13f));
                g.fillRect (toX (f), 0.0f, 1.0f, area.getHeight());
                g.setColour (quiet);
                g.drawText (f < 1000.0f ? juce::String ((int) f) : juce::String ((int) f / 1000) + "k", juce::Rectangle<float> (toX (f) + 4.0f, area.getBottom() - 18.0f, 40.0f, 14.0f), juce::Justification::centredLeft, false);
            }

            for (int dB = -12; dB <= 12; dB += 6)
            {
                g.setColour (print.withAlpha (dB == 0 ? 0.38f : 0.13f));
                g.fillRect (0.0f, toY ((float) dB), area.getWidth(), 1.0f);
                g.setColour (quiet);
                g.drawText ((dB > 0 ? "+" : "") + juce::String (dB), juce::Rectangle<float> (6.0f, toY ((float) dB) - 15.0f, 30.0f, 14.0f), juce::Justification::centredLeft, false);
            }

        // The filters change nothing but the spectrum's level, so the output is the input plus the curve.
        const double rate = eq.getSampleRate() > 0.0 ? eq.getSampleRate() : 44100.0;
        std::array<FourBandEq::Setting, numBands> settings;
        std::array<EqResponse::Coeffs, numBands> filters;

        for (size_t b = 0; b < settings.size(); ++b)
        {
            settings[b] = eq.getSetting (b);
            filters[b] = settings[b].design (rate);
        }

        const int steps = getWidth() / 2 + 1;
        std::array<juce::Path, numBands> single;
        juce::Path in, out, sum;
        in.startNewSubPath (-4.0f, area.getBottom());
        out.startNewSubPath (-4.0f, area.getBottom());

        for (int i = 0; i <= steps; ++i)
        {
            const float x = (float) i * 2.0f, frequency = toFrequency (x);
            const auto phase = EqResponse::UnitPhase::at (juce::jmin ((double) frequency, rate * 0.4999), rate);
            float dB = 0.0f;

            for (size_t b = 0; b < filters.size(); ++b)
            {
                const auto own = (float) EqResponse::magnitudeDb (filters[b], phase);
                dB += own;

                if (settings[b].on)
                    i == 0 ? single[b].startNewSubPath (x, toY (own)) : single[b].lineTo (x, toY (own));
            }

            i == 0 ? sum.startNewSubPath (x, toY (dB)) : sum.lineTo (x, toY (dB));
            const float heard = readSpectrum (frequency, rate);
            in.lineTo (x, toSpectrumY (heard));
            out.lineTo (x, toSpectrumY (heard + dB));
        }

        in.lineTo (area.getRight() + 4.0f, area.getBottom());
        out.lineTo (area.getRight() + 4.0f, area.getBottom());
        g.setGradientFill ({ juce::Colour (0xff6a7fb0).withAlpha (0.42f), 0.0f, area.getHeight() * 0.2f, juce::Colour (0xff6a7fb0).withAlpha (0.08f), 0.0f, area.getBottom(), false });
        g.fillPath (out);
        g.setColour (quiet.withAlpha (0.4f));
        g.strokePath (in, juce::PathStrokeType (1.0f));

        for (size_t b = 0; b < single.size(); ++b)
            if (settings[b].on && ! single[b].isEmpty())
            {
                auto body = single[b];
                body.lineTo (area.getRight() + 4.0f, toY (0.0f));
                body.lineTo (0.0f, toY (0.0f));
                body.closeSubPath();
                g.setColour (tints[b].withAlpha ((int) b == active ? 0.42f : 0.26f));
                g.fillPath (body);
            }

        g.setColour (print);
        g.strokePath (sum, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved));

        for (int b = 0; b < numBands; ++b)
        {
            const auto disc = juce::Rectangle<float> (22.0f, 22.0f).withCentre (getPoint (b));
            const bool on = settings[(size_t) b].on;

            if (b == active)
            {
                g.setColour (tints[(size_t) b].withAlpha (0.35f));
                g.fillEllipse (disc.expanded (5.0f));
            }

            g.setColour (on ? tints[(size_t) b] : panel);
            g.fillEllipse (disc);
            g.setColour (on ? print : quiet);
            g.drawEllipse (disc, 1.3f);
            g.setFont (makeFont (13.5f, true));
            g.drawText (juce::String (b + 1), disc, juce::Justification::centred, false);
        }
        }

        g.setColour (line.withAlpha (0.85f));
        g.strokePath (shape, juce::PathStrokeType (1.0f));
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int hit = findBand (e.position);
        setMouseCursor (hit >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);

        if (hit >= 0)
            active = hit;
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int hit = findBand (e.position);

        if (hit < 0)
            return;

        active = hit;
        auto& band = eq.bands[(size_t) hit];

        if (e.mods.isPopupMenu())
        {
            setWithGesture (*band.on, band.on->get() >= 0.5f ? 0.0f : 1.0f);
            return;
        }

        dragged = hit;
        grabbed = getPoint (hit) - e.position;
        band.frequency->beginChangeGesture();
        band.gain->beginChangeGesture();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged < 0)
            return;

        auto& band = eq.bands[(size_t) dragged];
        const auto target = e.position + grabbed;
        *band.frequency = juce::jlimit (lowest, highest, toFrequency (target.x));

        if (usesGain (juce::roundToInt (band.type->get())))
            *band.gain = juce::jlimit (-mostGain, mostGain, toDecibels (target.y) / juce::jmax (0.05f, eq.amount->get() * 0.01f)); // the point shows the gain with the strength
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragged < 0)
            return;

        eq.bands[(size_t) dragged].frequency->endChangeGesture();
        eq.bands[(size_t) dragged].gain->endChangeGesture();
        dragged = -1;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (const int hit = findBand (e.position); hit >= 0)
            setWithGesture (*eq.bands[(size_t) hit].gain, 0.0f);
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (const int hit = findBand (e.position); hit >= 0)
        {
            auto& q = *eq.bands[(size_t) hit].q;
            setWithGesture (q, juce::jlimit (0.2f, 10.0f, q.get() * std::exp ((wheel.isReversed ? -1.0f : 1.0f) * wheel.deltaY)));
        }
    }

    void listen (const juce::AudioBuffer<float>& audio, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            recent[(size_t) place] = (audio.getSample (0, i) + audio.getSample (1, i)) * 0.5f;
            place = (place + 1) % size;
        }

        std::vector<float> work ((size_t) size * 2, 0.0f);

        if (count > 0)
        {
            for (int i = 0; i < size; ++i)
                work[(size_t) i] = recent[(size_t) ((place + i) % size)];

            window.multiplyWithWindowingTable (work.data(), (size_t) size);
            fft.performFrequencyOnlyForwardTransform (work.data(), true);
        }

        for (size_t i = 0; i < shown.size(); ++i)
            shown[i] = juce::jmax (shown[i] - 1.2f, juce::Decibels::gainToDecibels (work[i] * 4.0f / (float) size, -120.0f));

        repaint();
    }

private:
    static constexpr int order = 12, size = 1 << order;

    float toX (float f) const               { return (float) getWidth() * std::log (f / lowest) / std::log (highest / lowest); }
    float toFrequency (float x) const       { return lowest * std::pow (highest / lowest, x / (float) getWidth()); }
    float toY (float dB) const              { return (float) getHeight() * (0.5f - juce::jlimit (-60.0f, 60.0f, dB) / 38.0f); }
    float toDecibels (float y) const        { return (0.5f - y / (float) getHeight()) * 38.0f; }
    float toSpectrumY (float dB) const      { return juce::jmap (juce::jlimit (-90.0f, 0.0f, dB), -90.0f, 0.0f, (float) getHeight() + 2.0f, 0.0f); }

    /** Raised by 3 dB per octave from 1 kHz on, so an even mix looks level. */
    float readSpectrum (float frequency, double rate) const
    {
        const float bin = frequency * (float) size / (float) rate;
        const int first = juce::jlimit (0, size / 2 - 2, (int) (bin / 1.03f)), last = juce::jlimit (first, size / 2 - 2, (int) (bin * 1.03f));
        float value = shown[(size_t) first] + (shown[(size_t) first + 1] - shown[(size_t) first]) * juce::jlimit (0.0f, 1.0f, bin - (float) first);

        for (int i = first + 1; i <= last; ++i)
            value = juce::jmax (value, shown[(size_t) i]);

        return value + 3.0f * std::log2 (frequency / 1000.0f);
    }

    juce::Point<float> getPoint (int b) const
    {
        const auto s = eq.getSetting ((size_t) b);
        return { juce::jlimit (13.0f, (float) getWidth() - 13.0f, toX (s.frequency)), juce::jlimit (13.0f, (float) getHeight() - 13.0f, toY (usesGain (s.type) ? s.gain : 0.0f)) };
    }

    int findBand (juce::Point<float> position) const
    {
        int best = -1;
        float nearest = 17.0f;

        for (int b = 0; b < numBands; ++b)
            if (const float distance = getPoint (b).getDistanceFrom (position); distance < nearest)
            {
                nearest = distance;
                best = b;
            }

        return best;
    }

    FourBandEq& eq;
    int active = -1, dragged = -1, place = 0;
    juce::Point<float> grabbed;
    std::vector<float> recent = std::vector<float> ((size_t) size, 0.0f), shown = std::vector<float> ((size_t) size / 2, -120.0f);
    juce::dsp::FFT fft { order };
    juce::dsp::WindowingFunction<float> window { (size_t) size, juce::dsp::WindowingFunction<float>::hann, false };
};

/** A knob with its name above and its value below. */
struct Knob
{
    Knob (juce::Component& parent, juce::AudioParameterFloat& parameter, const juce::String& text, juce::Colour colour)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 76, 20);
        slider.setColour (juce::Slider::rotarySliderFillColourId, colour);
        label.setText (text, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        parent.addAndMakeVisible (slider);
        parent.addAndMakeVisible (label);
        attachment = std::make_unique<juce::SliderParameterAttachment> (parameter, slider);
        slider.setDoubleClickReturnValue (true, parameter.convertFrom0to1 (static_cast<juce::AudioProcessorParameter&> (parameter).getDefaultValue()));
    }

    void setBounds (juce::Rectangle<int> area)
    {
        label.setBounds (area.removeFromTop (18));
        slider.setBounds (area);
    }

    juce::Slider slider;
    juce::Label label;
    std::unique_ptr<juce::SliderParameterAttachment> attachment;
};

/** On or off, in the colour of the band. */
class Lamp final : public juce::Button
{
public:
    explicit Lamp (juce::Colour c)  : Button ({}), colour (c) {}

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto disc = getLocalBounds().toFloat().withSizeKeepingCentre (14.0f, 14.0f);
        g.setColour (getToggleState() ? colour : well);
        g.fillEllipse (disc);
        g.setColour (print.withAlpha (over ? 0.9f : 0.5f));
        g.drawEllipse (disc, 1.2f);
    }

private:
    const juce::Colour colour;
};

class FourBandEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit FourBandEditor (FourBandEq& e)  : AudioProcessorEditor (e), eq (e), graph (e)
    {
        addAndMakeVisible (graph);

        for (size_t b = 0; b < strips.size(); ++b)
        {
            strips[b] = std::make_unique<Strip> (*this, eq.bands[b], tints[b]);
            auto& strip = *strips[b];
            strip.lamp.onClick = [this, b] { auto& on = *eq.bands[b].on; setWithGesture (on, on.get() >= 0.5f ? 0.0f : 1.0f); };
            strip.type.onClick = [this, b]
            {
                juce::PopupMenu menu;

                for (int t = 0; t < EqResponse::typeCount; ++t)
                    menu.addItem (getTypeName (t), true, t == juce::roundToInt (eq.bands[b].type->get()), [safe = juce::Component::SafePointer (this), b, t] { if (safe != nullptr) setWithGesture (*safe->eq.bands[b].type, (float) t); });

                open (menu, strips[b]->type);
            };
        }

        profile.setComponentID ("menu");
        profile.onClick = [this]
        {
            juce::PopupMenu menu;

            for (const auto& profileChoice : { std::pair { EqAdvice::vocal, "Vocals (Zielkurve Stimme)" }, std::pair { EqAdvice::mix, "Mix (Zielkurve Beat und Master)" }, std::pair { EqAdvice::neutral, "Neutral (nur Resonanzen und Löcher)" } })
                menu.addItem (utf8 (profileChoice.second), true, profileChoice.first == juce::roundToInt (eq.profile->get()), [safe = juce::Component::SafePointer (this), v = profileChoice.first] { if (safe != nullptr) setWithGesture (*safe->eq.profile, (float) v); });

            open (menu, profile);
        };

        analyse.setComponentID ("strong");
        analyse.onClick = [this]
        {
            if (listener != nullptr)
            {
                listener.reset();
                status = "Analyse abgebrochen";
            }
            else
            {
                listener = std::make_unique<EqAdvice::Listener> (eq.getSampleRate());
            }

            refresh();
        };

        undo.setTooltip (utf8 ("Wechselt zwischen den Bändern vor und nach der Analyse"));
        undo.onClick = [this]
        {
            if (! eq.before)
                return;

            const auto now = readBands();
            writeBands (*eq.before);
            eq.before = now;
            isBefore = ! isBefore;
            refresh();
        };

        for (auto* button : { &profile, &analyse, &undo })
            addAndMakeVisible (button);

        setLookAndFeel (&look); // after the children, so their value boxes take the colours over
        setSize (900, 560);
        eq.watched = true;
        refresh();
        startTimerHz (30);
    }

    ~FourBandEditor() override
    {
        eq.watched = false;
        setLookAndFeel (nullptr);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (14);
        auto top = area.removeFromTop (32);
        top.removeFromLeft (120);
        analyse.setBounds (top.removeFromRight (110));
        top.removeFromRight (8);
        profile.setBounds (top.removeFromRight (120));
        top.removeFromRight (8);
        undo.setBounds (top.removeFromRight (90));
        statusArea = top.withTrimmedRight (12);
        area.removeFromTop (12);
        auto lower = area.removeFromBottom (170);
        area.removeFromBottom (12);
        graph.setBounds (area);
        auto last = lower.removeFromRight (100);
        lower.removeFromRight (10);
        const int width = (lower.getWidth() - 3 * 10) / numBands;

        for (auto& strip : strips)
        {
            strip->area = lower.removeFromLeft (width);
            lower.removeFromLeft (10);
            auto inner = strip->area.reduced (8);
            auto head = inner.removeFromTop (26);
            strip->lamp.setBounds (head.removeFromLeft (24));
            strip->type.setBounds (head.withTrimmedLeft (20));
            inner.removeFromTop (10);
            const int knob = inner.getWidth() / 3;
            strip->frequency.setBounds (inner.removeFromLeft (knob).withHeight (112));
            strip->gain.setBounds (inner.removeFromLeft (knob).withHeight (112));
            strip->q.setBounds (inner.withHeight (112));
        }

        side = last;
        last.reduce (10, 8);
        amount.setBounds (last.removeFromTop (74));
        last.removeFromTop (4);
        output.setBounds (last.removeFromTop (74));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (back);
        g.setColour (print);
        g.setFont (makeFont (20.0f, true));
        g.drawText ("Auto EQ", juce::Rectangle<int> (14, 14, 104, 32), juce::Justification::centredLeft, false);
        if (const auto logo = juce::ImageCache::getFromMemory (BinaryData::m4nuenginewatermark_png, BinaryData::m4nuenginewatermark_pngSize); logo.isValid())
            g.drawImageWithin (logo, 118, 16, 100, 28, juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize);
        g.setColour (listener != nullptr ? print : quiet);
        g.setFont (makeFont (14.0f));
        g.drawText (status, statusArea, juce::Justification::centredRight, true);

        if (listener != nullptr)
        {
            const auto bar = juce::Rectangle<int> (14, 50, getWidth() - 28, 3).toFloat();
            g.setColour (well);
            g.fillRect (bar);
            g.setColour (tints[2]);
            g.fillRect (bar.withWidth (bar.getWidth() * listener->getProgress()));
        }

        g.setColour (panel);
        g.fillRoundedRectangle (side.toFloat().reduced (0.5f), 6.0f);
        g.setColour (line.withAlpha (0.85f));
        g.drawRoundedRectangle (side.toFloat().reduced (0.5f), 6.0f, 1.0f);

        for (size_t b = 0; b < strips.size(); ++b)
        {
            const auto area = strips[b]->area.toFloat().reduced (0.5f);
            juce::Path shape;
            shape.addRoundedRectangle (area, 6.0f);
            g.setColour (panel);
            g.fillPath (shape);
            const bool active = eq.bands[b].on->get() >= 0.5f;
            {
                const juce::Graphics::ScopedSaveState state (g);
                g.reduceClipRegion (shape);
                g.setColour (tints[b].withAlpha (active ? 1.0f : 0.35f));
                g.fillRect (area.withHeight (3.0f));
            }
            g.setColour (active ? line.brighter (0.12f) : line.withAlpha (0.65f));
            g.drawRoundedRectangle (area, 6.0f, 1.0f);
            g.setColour (print);
            g.setFont (makeFont (15.0f, true));
            g.drawText (juce::String ((int) b + 1), strips[b]->area.reduced (8).removeFromTop (26).withTrimmedLeft (26), juce::Justification::centredLeft, false);
        }
    }

private:
    struct Strip
    {
        Strip (juce::Component& parent, FourBandEq::Band& band, juce::Colour colour)
            : lamp (colour), frequency (parent, *band.frequency, "Freq", colour), gain (parent, *band.gain, "Gain", colour), q (parent, *band.q, "Q", colour)
        {
            type.setComponentID ("menu");
            parent.addAndMakeVisible (lamp);
            parent.addAndMakeVisible (type);
        }

        Lamp lamp;
        juce::TextButton type;
        Knob frequency, gain, q;
        juce::Rectangle<int> area;
    };

    using Values = std::array<std::array<float, 5>, numBands>;

    static std::array<juce::AudioParameterFloat*, 5> list (const FourBandEq::Band& b)   { return { b.on, b.type, b.frequency, b.gain, b.q }; }

    Values readBands() const
    {
        Values values {};

        for (size_t b = 0; b < values.size(); ++b)
            for (size_t p = 0; p < 5; ++p)
                values[b][p] = list (eq.bands[b])[p]->get();

        return values;
    }

    void writeBands (const Values& values)
    {
        for (size_t b = 0; b < values.size(); ++b)
            for (size_t p = 0; p < 5; ++p)
                setWithGesture (*list (eq.bands[b])[p], values[b][p]);
    }

    void open (juce::PopupMenu& menu, juce::Component& below)
    {
        menu.setLookAndFeel (&look);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (below));
    }

    void finish()
    {
        const auto result = EqAdvice::suggest (listener->getLevels(), (EqAdvice::Profile) juce::roundToInt (eq.profile->get()));
        listener.reset();
        eq.before = readBands();
        isBefore = false;
        Values values {};
        int used = 0;

        for (size_t b = 0; b < values.size(); ++b)
        {
            const auto& band = result.bands[b];
            values[b] = { 1.0f, (float) band.type, band.frequency, band.gain, band.q };
            used += juce::exactlyEqual (band.gain, 0.0f) ? 0 : 1;
        }

        writeBands (values);
        status = used == 0 ? utf8 ("Analyse fertig, keine Korrektur nötig") : "Analyse fertig, " + juce::String (used) + (used == 1 ? " Band" : utf8 (" Bänder")) + " gesetzt";
    }

    void refresh()
    {
        if (listener != nullptr)
            status = listener->isHearing() ? "Analyse " + juce::String (juce::roundToInt (listener->getProgress() * 100.0f)) + " %" : utf8 ("Kein Signal, Wiedergabe starten");

        analyse.setButtonText (listener != nullptr ? "Abbrechen" : "Analyse");
        undo.setButtonText (isBefore ? "Nachher" : "Vorher");
        undo.setEnabled (eq.before.has_value() && listener == nullptr);
        profile.setButtonText (getProfileName (juce::roundToInt (eq.profile->get())));

        for (size_t b = 0; b < strips.size(); ++b)
        {
            auto& strip = *strips[b];
            const int type = juce::roundToInt (eq.bands[b].type->get());
            strip.type.setButtonText (getTypeName (type));
            strip.lamp.setToggleState (eq.bands[b].on->get() >= 0.5f, juce::dontSendNotification);
            strip.gain.slider.setEnabled (usesGain (type));
            strip.q.slider.setEnabled (usesQ (type));
        }

        repaint (getLocalBounds().removeFromTop (54));

        for (const auto& strip : strips)
            repaint (strip->area.withHeight (40));
    }

    void timerCallback() override
    {
        int total = 0;

        while (const int count = eq.tap.read (fresh))
        {
            if (listener != nullptr)
                listener->add (fresh.getReadPointer (0), fresh.getReadPointer (1), count);

            graph.listen (fresh, count);
            total += count;
        }

        if (total == 0)
            graph.listen (fresh, 0);

        if (listener != nullptr && listener->getProgress() >= 1.0f)
            finish();

        refresh();
    }

    FourBandEq& eq;
    Look look;
    Graph graph;
    std::array<std::unique_ptr<Strip>, numBands> strips;
    juce::TextButton profile, analyse, undo;
    Knob amount { *this, *eq.amount, utf8 ("Stärke"), quiet }, output { *this, *eq.output, "Ausgang", quiet };
    juce::Rectangle<int> side, statusArea;
    juce::String status;
    bool isBefore = false;
    std::unique_ptr<EqAdvice::Listener> listener;
    juce::AudioBuffer<float> fresh { 2, 8192 };
};

juce::AudioProcessorEditor* FourBandEq::createEditor()      { return new FourBandEditor (*this); }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()    { return new FourBandEq(); }
