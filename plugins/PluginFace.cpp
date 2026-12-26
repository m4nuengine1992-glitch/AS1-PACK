#include "PluginFace.h"
#include "BuiltInPlugins.h"
#include "PluginMeasurement.h"

#include <atomic>
#include <cmath>
#include <map>

namespace
{
using Kind = PluginMeasurement::Kind;

juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }

// The steel of the DAW, see Source/ui/TrackHeader.h.
const juce::Colour background { 0xff171c1f }, panel { 0xff20262a }, screen { 0xff0b0e0f }, line { 0xff2c3235 }, outline { 0xff54595e },
                   text { 0xffd5d9db }, dim { 0xff8b9296 }, key { 0xff2f3539 }, accent { 0xffc3ced3 }, muted { 0xff5f6a70 };

//==============================================================================
struct Layout
{
    Kind kind = Kind::spectrum;
    const char* sections = nullptr;     // "Section:Knob,Knob|Section:Knob", in the order of the parameters. Null: the names the plugin gives.
    double testFrequency = 1000.0;      // dynamics
};

const Layout& getLayout (const juce::String& plugin)
{
    static const std::map<juce::String, Layout> layouts {
        { "compressor",      { Kind::dynamics } },
        { "limiter",         { Kind::dynamics } },
        { "hall",            { Kind::decay } },
        { "delay",           { Kind::decay } },
        { "demon",           { Kind::spectrum } },
        { "aw-Galactic3",    { Kind::decay } },
        { "aw-kCathedral5",  { Kind::decay } },
        { "aw-CrunchCoat",   { Kind::decay } },
        { "aw-ClearCoat",    { Kind::decay } },
        { "aw-Chamber2",     { Kind::decay } },
        { "aw-TapeDelay2",   { Kind::decay } },
        { "aw-PitchDelay",   { Kind::decay } },
        { "aw-StarChild2",   { Kind::decay } },
        { "aw-Drive",        { Kind::waveform } },
        { "aw-Edge",         { Kind::waveform } },
        { "aw-GrindAmp",     { Kind::waveform } },
        { "aw-Fracture2",    { Kind::waveform } },
        { "aw-Mackity",      { Kind::waveform } },
        { "aw-Density3",     { Kind::waveform } },
        { "aw-Creature",     { Kind::waveform } },
        { "aw-Pockey2",      { Kind::waveform } },
        { "aw-DeRez3",       { Kind::waveform } },
        { "aw-BitGlitter",   { Kind::waveform } },
        { "aw-Deckwrecka",   { Kind::waveform } },
        { "aw-ToTape9",      { Kind::waveform } },
        { "aw-ClipOnly2",    { Kind::waveform } },
        { "aw-ADClip8",      { Kind::waveform } },
        { "aw-Flutter2",     { Kind::pitch } },
        { "aw-Vibrato",      { Kind::pitch } },
        { "aw-Pressure6",    { Kind::dynamics } },
        { "aw-ButterComp2",  { Kind::dynamics } },
        { "aw-Logical4",     { Kind::dynamics } },
        { "aw-Gatelope",     { Kind::dynamics } },
        { "aw-DeBess",       { Kind::dynamics, nullptr, 8000.0 } },
        { "aw-DubSub2",      { Kind::response } },
        { "aw-SubTight",     { Kind::response } },
        { "aw-SmoothEQ3",    { Kind::response } },
        { "mda-JX10",        { Kind::note, "Oszillatoren:Mix,Tune,Fine,Modus,Glide,Bend|Filter:Cutoff,Resonanz,Envelope,LFO,Velocity|Filter-Envelope:Attack,Decay,Sustain,Release|"
                                           "Amp-Envelope:Attack,Decay,Sustain,Release|LFO:Rate,Vibrato|Master:Noise,Oktave,Tuning" } },
        { "mda-DX10",        { Kind::note, "Amp-Envelope:Attack,Decay,Release|Modulator:Coarse,Fine,Pegel,Decay,Sustain,Release,Velocity|Master:Vibrato,Oktave,Tuning,Wellenform,Mod Thru,LFO-Rate" } },
        { "mda-EPiano",      { Kind::note, "Envelope:Decay,Release|Klang:Hardness,Höhen,Modulation,LFO-Rate|Master:Velocity,Breite,Stimmen,Tuning,Random,Overdrive" } },
        { "mda-Piano",       { Kind::note, "Envelope:Decay,Release|Klang:Hardness,Vel > Hard,Muffling,Vel > Muff|Master:Velocity,Breite,Stimmen,Tuning,Random,Stretch" } },
        { "mda-SubSynth",    { Kind::spectrum, ":Modus,Pegel,Frequenz,Dry,Threshold,Release" } },
        { "mda-Shepard",     { Kind::spectrum, ":Modus,Rate,Ausgang" } } };
    static const Layout other;
    const auto found = layouts.find (plugin);
    return found != layouts.end() ? found->second : other;
}

//==============================================================================
class Look final : public juce::LookAndFeel_V4
{
public:
    Look()
    {
        for (const auto& [id, colour] : std::initializer_list<std::pair<int, juce::Colour>> {
                 { juce::ComboBox::backgroundColourId, key },               { juce::ComboBox::outlineColourId, outline },
                 { juce::ComboBox::textColourId, text },                    { juce::ComboBox::arrowColourId, dim },
                 { juce::TextButton::buttonColourId, key },                 { juce::TextButton::textColourOffId, text },
                 { juce::Slider::textBoxTextColourId, text },               { juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack },
                 { juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack }, { juce::Slider::textBoxHighlightColourId, muted },
                 { juce::Label::textColourId, text },                       { juce::TextEditor::backgroundColourId, screen },
                 { juce::TextEditor::textColourId, text },                  { juce::TextEditor::highlightColourId, muted },
                 { juce::TextEditor::focusedOutlineColourId, accent },      { juce::CaretComponent::caretColourId, accent },
                 { juce::PopupMenu::backgroundColourId, screen },           { juce::PopupMenu::textColourId, text },
                 { juce::PopupMenu::highlightedBackgroundColourId, muted }, { juce::PopupMenu::highlightedTextColourId, juce::Colours::white } })
            setColour (id, colour);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position, float startAngle, float endAngle, juce::Slider& slider) override
    {
        const auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
        const auto centre = area.getCentre();
        const float radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 2.0f, angle = startAngle + position * (endAngle - startAngle);
        const float thickness = juce::jmax (2.5f, radius * 0.09f), ring = radius - thickness * 0.5f, cap = radius - thickness - 4.0f;

        const auto arc = [&] (float from, float to, juce::Colour colour)
        {
            juce::Path path;
            path.addCentredArc (centre.x, centre.y, ring, ring, 0.0f, from, to, true);
            g.setColour (colour);
            g.strokePath (path, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        };

        // Knobs that go both ways fill from the middle.
        const auto range = slider.getRange();
        const float origin = range.getStart() < 0.0 && range.getEnd() > 0.0 ? startAngle + (float) slider.valueToProportionOfLength (0.0) * (endAngle - startAngle) : startAngle;
        arc (startAngle, endAngle, line);
        arc (juce::jmin (origin, angle), juce::jmax (origin, angle), slider.isMouseOverOrDragging() ? juce::Colours::white : accent);

        const auto body = juce::Rectangle<float> (cap * 2.0f, cap * 2.0f).withCentre (centre);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillEllipse (body.translated (0.0f, 2.0f).expanded (1.0f));
        g.setGradientFill ({ juce::Colour (0xff545d62), centre.x, body.getY(), juce::Colour (0xff23292c), centre.x, body.getBottom(), false });
        g.fillEllipse (body);
        const auto face = body.reduced (juce::jmax (2.0f, cap * 0.12f));
        g.setGradientFill ({ juce::Colour (0xff343b3f), centre.x, face.getY(), juce::Colour (0xff2a3034), centre.x, face.getBottom(), false });
        g.fillEllipse (face);

        juce::Path pointer;
        const float pointerWidth = juce::jmax (2.0f, cap * 0.1f);
        pointer.addRoundedRectangle (-pointerWidth * 0.5f, -cap + 2.0f, pointerWidth, cap * 0.5f, pointerWidth * 0.5f);
        g.setColour (juce::Colours::white.withAlpha (0.92f));
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre));
    }
};

//==============================================================================
/** Measures a second copy of the plugin on its own thread, so nothing of this touches the one that plays. */
class Display final : public juce::Component, private juce::Timer, private juce::Thread
{
public:
    Display (juce::AudioProcessor& p, const juce::String& plugin, const Layout& l)
        : Thread ("Plugin-Anzeige"), playing (p), probe (createBuiltInPlugin (plugin)), layout (l), isDelay (plugin == "delay")
    {
        setComponentID ("measurement");
        setInterceptsMouseClicks (false, false);
        startThread (Priority::low);
        startTimerHz (20);
        timerCallback();
    }

    ~Display() override
    {
        stopTimer();
        stopThread (10000);
    }

    void paint (juce::Graphics& g) override
    {
        const auto frame = getLocalBounds().toFloat();
        g.setColour (screen);
        g.fillRoundedRectangle (frame, 4.0f);
        g.setColour (line);
        g.drawRoundedRectangle (frame.reduced (0.5f), 4.0f, 1.0f);
        auto area = frame.reduced (12.0f, 8.0f);
        auto caption = area.removeFromTop (16.0f);
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (dim);
        g.drawText (getCaption(), caption, juce::Justification::centredLeft);
        area.removeFromTop (4.0f);

        if (curve.kind == Kind::none)
            return;

        if (curve.kind == Kind::waveform)
        {
            auto right = area.removeFromRight (area.getWidth() * 0.42f).withTrimmedLeft (20.0f);
            drawWave (g, area);
            drawHarmonics (g, right);
            g.setFont (juce::FontOptions (12.0f));
            g.setColour (dim);
            g.drawText (utf8 ("Obertöne"), caption.withLeft (right.getX()), juce::Justification::centredLeft);
        }
        else if (curve.kind == Kind::note)
        {
            drawNote (g, area);
        }
        else
        {
            drawCurve (g, area);
        }
    }

private:
    std::vector<float> getValues() const
    {
        std::vector<float> values;

        for (const auto* parameter : playing.getParameters())
            values.push_back (parameter->getValue());

        values.push_back (0.0f); // so that a plugin without parameters is measured, too
        return values;
    }

    void timerCallback() override
    {
        if (busy.load())
            return;

        if (fresh)
        {
            fresh = false;
            curve = std::move (result);
            getProperties().set ("ready", true);
            repaint();
        }

        const auto values = getValues();

        if (probe == nullptr || values == measured)
            return;

        measured = values;
        const auto& parameters = probe->getParameters();

        for (int i = 0; i < parameters.size(); ++i)
            parameters[i]->setValueNotifyingHost (values[(size_t) i]);

        fresh = true;
        busy = true;
        notify();
    }

    void run() override
    {
        while (! threadShouldExit())
        {
            if (busy.load())
            {
                result = PluginMeasurement::measure (*probe, layout.kind, layout.testFrequency, [this] { return threadShouldExit(); });
                busy = false;
            }

            wait (100);
        }
    }

    juce::String getCaption() const
    {
        switch (layout.kind)
        {
            case Kind::response:    return "Frequenzgang";
            case Kind::waveform:    return "Wellenform (Sinus, 110 Hz)";
            case Kind::dynamics:    return layout.testFrequency > 2000.0 ? "Kennlinie bei 8 kHz" : "Kennlinie";
            case Kind::decay:       return isDelay ? "Ausklang (120 BPM)" : "Ausklang";
            case Kind::note:        return utf8 ("Klangverlauf (C3, 1,5 s gehalten)");
            case Kind::pitch:       return utf8 ("Tonhöhe über die Zeit");
            case Kind::spectrum:    return utf8 ("Spektrum (Sägezahn, 110 Hz)");
            case Kind::none:        break;
        }

        return {};
    }

    static void drawText (juce::Graphics& g, const juce::String& string, float x, float y, juce::Justification where)
    {
        g.setFont (juce::FontOptions (10.5f));
        g.setColour (dim.withAlpha (0.8f));
        g.drawText (string, juce::Rectangle<float> (60.0f, 12.0f).withCentre ({ x, y }), where, false);
    }

    static void drawTrace (juce::Graphics& g, const juce::Path& path, juce::Rectangle<float> plot, bool filled)
    {
        if (filled)
        {
            juce::Path area (path);
            area.lineTo (plot.getBottomRight());
            area.lineTo (plot.getBottomLeft());
            area.closeSubPath();
            g.setGradientFill ({ accent.withAlpha (0.28f), 0.0f, plot.getY(), accent.withAlpha (0.03f), 0.0f, plot.getBottom(), false });
            g.fillPath (area);
        }

        g.setColour (accent);
        g.strokePath (path, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved));
    }

    void drawWave (juce::Graphics& g, juce::Rectangle<float> plot) const
    {
        float most = PluginMeasurement::wavePeak;

        for (const float value : curve.out)
            most = juce::jmax (most, std::abs (value));

        g.setColour (line);
        g.drawHorizontalLine (juce::roundToInt (plot.getCentreY()), plot.getX(), plot.getRight());

        const auto make = [&] (const std::vector<float>& samples)
        {
            juce::Path path;

            for (size_t i = 0; i < samples.size(); ++i)
            {
                const juce::Point<float> point (plot.getX() + plot.getWidth() * (float) i / (float) (samples.size() - 1), plot.getCentreY() - samples[i] / most * plot.getHeight() * 0.48f);

                if (i == 0)
                    path.startNewSubPath (point);
                else
                    path.lineTo (point);
            }

            return path;
        };

        g.setColour (muted.withAlpha (0.8f));
        g.strokePath (make (curve.in), juce::PathStrokeType (1.2f));
        drawTrace (g, make (curve.out), plot, false);
    }

    void drawHarmonics (juce::Graphics& g, juce::Rectangle<float> plot) const
    {
        const auto marks = plot.removeFromBottom (13.0f);
        const float each = plot.getWidth() / (float) curve.harmonics.size();

        for (size_t k = 0; k < curve.harmonics.size(); ++k)
        {
            const float height = juce::jlimit (0.0f, 1.0f, 1.0f + curve.harmonics[k] / 80.0f) * plot.getHeight(), x = plot.getX() + each * (float) k;
            g.setColour (line);
            g.fillRect (x, plot.getBottom() - 1.0f, each - 3.0f, 1.0f);
            g.setColour (k == 0 ? accent : accent.withAlpha (0.65f));
            g.fillRect (juce::Rectangle<float> (x, plot.getBottom() - height, each - 3.0f, height));

            if (k == 0 || k % 4 == 3)
                drawText (g, juce::String (k + 1), x + (each - 3.0f) * 0.5f, marks.getCentreY() + 1.0f, juce::Justification::centred);
        }
    }

    void drawNote (juce::Graphics& g, juce::Rectangle<float> plot) const
    {
        const auto marks = plot.removeFromBottom (13.0f);
        float most = 0.05f;

        for (size_t i = 0; i < curve.out.size(); ++i)
            most = juce::jmax (most, curve.out[i], -curve.in[i]);

        for (int tenths = 0; tenths <= 25; tenths += 5)
        {
            const float x = plot.getX() + plot.getWidth() * (float) tenths / 25.0f;
            g.setColour (line);
            g.drawVerticalLine (juce::roundToInt (x), plot.getY(), plot.getBottom());

            if (tenths > 0 && tenths < 25)
                drawText (g, juce::String (tenths / 10) + "," + juce::String (tenths % 10) + " s", x, marks.getCentreY() + 1.0f, juce::Justification::centred);
        }

        g.setColour (accent.withAlpha (0.85f));
        const float each = plot.getWidth() / (float) curve.out.size();

        for (size_t i = 0; i < curve.out.size(); ++i)
        {
            const float top = plot.getCentreY() - curve.out[i] / most * plot.getHeight() * 0.48f, bottom = plot.getCentreY() - curve.in[i] / most * plot.getHeight() * 0.48f;
            g.fillRect (plot.getX() + each * (float) i, top, each, juce::jmax (1.0f, bottom - top));
        }
    }

    /** Everything with a value over a scale: what differs is only the scale. */
    void drawCurve (juce::Graphics& g, juce::Rectangle<float> plot) const
    {
        const auto marks = plot.removeFromBottom (13.0f);
        const auto side = plot.removeFromLeft (32.0f);
        float low = -60.0f, high = 0.0f, step = 20.0f;
        juce::String unit;

        if (curve.kind == Kind::response)
        {
            low = -24.0f; high = 24.0f; step = 12.0f;
        }
        else if (curve.kind == Kind::spectrum)
        {
            low = -100.0f; step = 25.0f;
        }
        else if (curve.kind == Kind::pitch)
        {
            float most = 10.0f;

            for (const float value : curve.out)
                most = juce::jmax (most, std::abs (value));

            for (const float limit : { 10.0f, 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1200.0f, 2400.0f })
                if (high = limit; most <= limit)
                    break;

            low = -high;
            step = high;
            unit = " ct";
        }

        const auto toY = [&] (float value) { return plot.getBottom() - plot.getHeight() * juce::jlimit (0.0f, 1.0f, (value - low) / (high - low)); };

        for (float value = low; value <= high + 0.1f; value += step)
        {
            g.setColour (line);
            g.drawHorizontalLine (juce::roundToInt (toY (value)), plot.getX(), plot.getRight());
            drawText (g, juce::String (juce::roundToInt (value)) + unit, side.getRight() - 36.0f, juce::jlimit (plot.getY() + 5.0f, plot.getBottom() - 5.0f, toY (value)), juce::Justification::centredRight);
        }

        const auto addMark = [&] (float at, const juce::String& name)
        {
            const float x = plot.getX() + plot.getWidth() * at;
            g.setColour (line);
            g.drawVerticalLine (juce::roundToInt (x), plot.getY(), plot.getBottom());
            drawText (g, name, juce::jmin (x, plot.getRight() - 12.0f), marks.getCentreY() + 1.0f, juce::Justification::centred);
        };

        if (curve.kind == Kind::response || curve.kind == Kind::spectrum)
            for (const float frequency : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
                addMark (std::log (frequency / PluginMeasurement::lowestFrequency) / std::log (PluginMeasurement::highestFrequency / PluginMeasurement::lowestFrequency),
                         frequency < 1000.0f ? juce::String ((int) frequency) : juce::String ((int) frequency / 1000) + "k");
        else if (curve.kind == Kind::dynamics)
            for (int level = -60; level <= 0; level += 10)
                addMark (1.0f + (float) level / 60.0f, juce::String (level) + (level == 0 ? " dB" : ""));
        else
        {
            const int seconds = juce::roundToInt (curve.kind == Kind::decay ? PluginMeasurement::decaySeconds : PluginMeasurement::pitchSeconds);

            for (int second = 0; second <= seconds; ++second)
                addMark ((float) second / (float) seconds, juce::String (second) + " s");
        }

        const auto make = [&] (const std::vector<float>& values)
        {
            juce::Path path;

            for (size_t i = 0; i < values.size(); ++i)
            {
                const juce::Point<float> point (plot.getX() + plot.getWidth() * (float) i / (float) (values.size() - 1), toY (values[i]));

                if (i == 0)
                    path.startNewSubPath (point);
                else
                    path.lineTo (point);
            }

            return path;
        };

        if (! curve.in.empty())
        {
            g.setColour (muted.withAlpha (0.8f));
            g.strokePath (make (curve.in), juce::PathStrokeType (1.2f));
        }

        drawTrace (g, make (curve.out), plot, curve.kind == Kind::decay || curve.kind == Kind::dynamics);
    }

    juce::AudioProcessor& playing;
    const std::unique_ptr<juce::AudioProcessor> probe;
    const Layout layout;
    const bool isDelay;
    std::vector<float> measured;
    PluginMeasurement::Curve curve, result;     // result belongs to the thread while busy
    std::atomic<bool> busy { false };
    bool fresh = false;
};

//==============================================================================
class Meter final : public juce::Component, private juce::Timer
{
public:
    explicit Meter (std::function<float()> r)  : read (std::move (r))
    {
        setInterceptsMouseClicks (false, false);
        startTimerHz (30);
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds();
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (dim);
        g.drawText ("Gain Reduction", area.removeFromLeft (100), juce::Justification::centredLeft);
        g.setColour (text);
        g.drawText (juce::String (level, 1).replaceCharacter ('.', ',') + " dB", area.removeFromRight (64), juce::Justification::centredRight);
        const auto bar = area.withSizeKeepingCentre (area.getWidth(), 6).toFloat();
        g.setColour (screen);
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, level / 24.0f)), 3.0f);
    }

private:
    void timerCallback() override
    {
        level = juce::jmax (read(), level * 0.85f);
        repaint();
    }

    const std::function<float()> read;
    float level = 0.0f;
};

//==============================================================================
class Face final : public juce::AudioProcessorEditor
{
public:
    Face (juce::AudioProcessor& p, const juce::String& plugin, std::function<float()> readReduction)
        : AudioProcessorEditor (p), layout (getLayout (plugin)), display (p, plugin, layout)
    {
        setLookAndFeel (&look);
        setOpaque (true);

        for (const auto& entry : getBuiltInPlugins())
            if (entry.key == plugin)
            {
                name = entry.name;
                description = entry.description;
            }

        maker = plugin.startsWith ("aw-") ? "Airwindows" : plugin.startsWith ("mda-") ? "mda" : plugin == "demon" ? "Signalsmith Audio" : "";
        addAndMakeVisible (display);

        if (readReduction != nullptr)
        {
            meter = std::make_unique<Meter> (std::move (readReduction));
            addAndMakeVisible (*meter);
        }

        if (p.getNumPrograms() > 1)
            addPresets();

        addSections();
        arrange (true);
    }

    ~Face() override        { setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (background);
        auto top = getLocalBounds().removeFromTop (headHeight);
        g.setGradientFill ({ juce::Colour (0xff2b3236), 0.0f, 0.0f, panel, 0.0f, (float) headHeight, false });
        g.fillRect (top);
        g.setColour (outline.withAlpha (0.5f));
        g.fillRect (top.removeFromBottom (1));
        top.reduce (edge, 0);
        const juce::Font big (juce::FontOptions (21.0f, juce::Font::bold)), small (juce::FontOptions (13.0f));
        g.setColour (juce::Colours::white);
        g.setFont (big);
        g.drawText (name, top, juce::Justification::centredLeft);
        g.setFont (small);
        g.setColour (dim);

        if (! presets.isVisible())
            g.drawText (maker, top, juce::Justification::centredRight);

        top.removeFromLeft (juce::roundToInt (juce::GlyphArrangement::getStringWidth (big, name)) + 12);
        g.drawText (presets.isVisible() && maker.isNotEmpty() ? description + "  |  " + maker : description,
                    top.withTrimmedTop (4).withTrimmedRight (presets.isVisible() ? 290 : 100), juce::Justification::centredLeft);

        for (const auto& section : sections)
        {
            if (section.cells.empty())
                continue;

            g.setColour (panel);
            g.fillRoundedRectangle (section.bounds.toFloat(), 4.0f);
            g.setColour (line);
            g.drawRoundedRectangle (section.bounds.toFloat().reduced (0.5f), 4.0f, 1.0f);
            g.setColour (dim);
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (section.name, section.bounds.withHeight (titleHeight).reduced (10, 0).translated (0, 3), juce::Justification::centredLeft);
        }
    }

    void resized() override     { arrange (false); }

private:
    static constexpr int headHeight = 46, edge = 12, gap = 8, displayHeight = 170, titleHeight = 20, meterHeight = 24;

    struct Cell
    {
        juce::Label label;
        juce::Slider slider;
        juce::ComboBox box;
        std::unique_ptr<juce::SliderParameterAttachment> sliderAttachment;
        std::unique_ptr<juce::ComboBoxParameterAttachment> boxAttachment;
    };

    struct Section
    {
        juce::String name;
        std::vector<std::unique_ptr<Cell>> cells;
        juce::Rectangle<int> bounds;
    };

    void addPresets()
    {
        auto& p = *getAudioProcessor();

        for (int i = 0; i < p.getNumPrograms(); ++i)
            presets.addItem (p.getProgramName (i).trim().isEmpty() ? "Sound " + juce::String (i + 1) : p.getProgramName (i).trim(), i + 1);

        presets.setSelectedId (p.getCurrentProgram() + 1, juce::dontSendNotification);
        presets.onChange = [this] { getAudioProcessor()->setCurrentProgram (presets.getSelectedId() - 1); };
        previous.onClick = [this] { stepPreset (-1); };
        next.onClick = [this] { stepPreset (1); };
        previous.setTooltip ("Vorheriges Preset");
        next.setTooltip (utf8 ("Nächstes Preset"));

        for (auto* component : std::initializer_list<juce::Component*> { &presets, &previous, &next })
            addAndMakeVisible (component);
    }

    void stepPreset (int by)
    {
        const int count = presets.getNumItems();
        presets.setSelectedItemIndex ((presets.getSelectedItemIndex() + by + count) % count);
    }

    void addSections()
    {
        std::vector<juce::RangedAudioParameter*> parameters;

        for (auto* parameter : getAudioProcessor()->getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
                parameters.push_back (ranged);

        size_t used = 0;

        if (layout.sections != nullptr)
            for (const auto& part : juce::StringArray::fromTokens (utf8 (layout.sections), "|", ""))
            {
                auto& section = sections.emplace_back();
                section.name = part.upToFirstOccurrenceOf (":", false, false);

                for (const auto& label : juce::StringArray::fromTokens (part.fromFirstOccurrenceOf (":", false, false), ",", ""))
                    if (used < parameters.size())
                        section.cells.push_back (makeCell (*parameters[used++], label));
            }

        // Whatever the layout does not name still gets its knob.
        if (used < parameters.size())
        {
            auto& section = sections.emplace_back();

            while (used < parameters.size())
            {
                section.cells.push_back (makeCell (*parameters[used], parameters[used]->getName (32)));
                ++used;
            }
        }

        for (const auto& section : sections)
            isDense = isDense || section.name.isNotEmpty();
    }

    std::unique_ptr<Cell> makeCell (juce::RangedAudioParameter& parameter, const juce::String& name_)
    {
        auto cell = std::make_unique<Cell>();
        cell->label.setText (name_, juce::dontSendNotification);
        cell->label.setJustificationType (juce::Justification::centred);
        cell->label.setFont (juce::FontOptions (13.0f));
        cell->label.setMinimumHorizontalScale (0.7f);
        cell->label.setBorderSize ({});
        cell->label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (cell->label);

        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&parameter))
        {
            cell->box.addItemList (choice->choices, 1);
            cell->box.setTitle (name_);
            addAndMakeVisible (cell->box);
            cell->boxAttachment = std::make_unique<juce::ComboBoxParameterAttachment> (parameter, cell->box);
            return cell;
        }

        cell->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        cell->slider.setTitle (name_);
        addAndMakeVisible (cell->slider);
        cell->sliderAttachment = std::make_unique<juce::SliderParameterAttachment> (parameter, cell->slider);
        cell->slider.textFromValueFunction = [&parameter] (double value)
        {
            // mda leaves the unit to the window.
            const auto shown = parameter.getText (parameter.convertTo0to1 ((float) value), 0).trim().replaceCharacter ('.', ','), unit = parameter.getLabel();
            const bool isMissing = juce::StringArray { "%", "Hz", "ms", "dB" }.contains (unit) && shown.containsOnly ("-0123456789,");
            return isMissing ? shown + " " + unit : shown;
        };
        cell->slider.valueFromTextFunction = [&parameter] (const juce::String& entered) { return (double) parameter.convertFrom0to1 (parameter.getValueForText (entered.replaceCharacter (',', '.'))); };
        cell->slider.updateText();
        cell->slider.setDoubleClickReturnValue (true, parameter.convertFrom0to1 (parameter.getDefaultValue()));
        return cell;
    }

    /** Sections side by side as long as they fit, each row filled to the full width. */
    void arrange (bool findSize)
    {
        const int cellWidth = isDense ? 76 : 96, cellHeight = isDense ? 100 : 122, padding = 8, most = 13;
        std::vector<std::vector<Section*>> rows;
        int inRow = 0, widest = 0;

        // One long section without a name becomes several rows of knobs.
        const int plainCells = isDense || sections.empty() ? 0 : (int) sections.front().cells.size(), plainColumns = plainCells <= 6 ? plainCells : (plainCells + 1) / 2;

        for (auto& section : sections)
        {
            const int cells = (int) section.cells.size();

            if (rows.empty() || inRow + cells > most)
            {
                rows.emplace_back();
                inRow = 0;
            }

            rows.back().push_back (&section);
            inRow += cells;
            widest = juce::jmax (widest, isDense ? inRow * cellWidth + (int) rows.back().size() * padding * 2 + ((int) rows.back().size() - 1) * gap : 0);
        }

        const int plainRows = plainColumns > 0 ? (plainCells + plainColumns - 1) / plainColumns : 0;

        if (! isDense && plainColumns > 0)
            widest = plainColumns * cellWidth + padding * 2;

        if (findSize)
        {
            const int knobs = isDense ? (int) rows.size() * (cellHeight + titleHeight + padding + gap) : plainRows > 0 ? plainRows * cellHeight + padding * 2 + gap : 0;
            setSize (juce::jmax (560, widest + edge * 2), headHeight + edge + displayHeight + edge + knobs + (meter != nullptr ? meterHeight + gap : 0));
            return; // resized() does the rest
        }

        auto area = getLocalBounds();
        auto head = area.removeFromTop (headHeight).reduced (edge, 10);
        next.setBounds (head.removeFromRight (26));
        head.removeFromRight (4);
        presets.setBounds (head.removeFromRight (200));
        head.removeFromRight (4);
        previous.setBounds (head.removeFromRight (26));
        area.reduce (edge, 0);
        area.removeFromTop (edge);
        display.setBounds (area.removeFromTop (displayHeight));
        area.removeFromTop (gap);

        if (meter != nullptr)
        {
            meter->setBounds (area.removeFromTop (meterHeight));
            area.removeFromTop (gap);
        }

        for (const auto& row : rows)
        {
            const int columns = isDense ? 0 : plainColumns;
            auto strip = area.removeFromTop (isDense ? cellHeight + titleHeight + padding : plainRows * cellHeight + padding * 2);
            area.removeFromTop (gap);
            int cells = 0;

            for (const auto* section : row)
                cells += (int) section->cells.size();

            const int room = strip.getWidth() - ((int) row.size() - 1) * gap - (int) row.size() * padding * 2;

            for (auto* section : row)
            {
                const int count = (int) section->cells.size(), width = section == row.back() ? strip.getWidth() : room * count / juce::jmax (1, cells) + padding * 2;
                section->bounds = strip.removeFromLeft (width);
                strip.removeFromLeft (gap);
                auto inner = section->bounds.reduced (padding, 0);
                inner.removeFromTop (isDense ? titleHeight : padding);
                const int perLine = columns > 0 ? columns : juce::jmax (1, count);

                for (int i = 0; i < count; ++i)
                {
                    const int x = inner.getX() + inner.getWidth() * (i % perLine) / perLine, right = inner.getX() + inner.getWidth() * (i % perLine + 1) / perLine;
                    place (*section->cells[(size_t) i], { x, inner.getY() + i / perLine * cellHeight, right - x, cellHeight });
                }
            }
        }
    }

    void place (Cell& cell, juce::Rectangle<int> area) const
    {
        area = area.reduced (3, 4);
        cell.label.setBounds (area.removeFromTop (17));

        if (cell.boxAttachment != nullptr)
        {
            cell.box.setBounds (area.withSizeKeepingCentre (juce::jmin (area.getWidth(), 110), 24));
            return;
        }

        cell.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, area.getWidth(), 18);
        cell.slider.setBounds (area);
    }

    Look look;
    const Layout& layout;
    juce::String name, description, maker;
    Display display;
    std::unique_ptr<Meter> meter;
    juce::ComboBox presets;
    juce::TextButton previous { "<" }, next { ">" };
    std::vector<Section> sections;
    bool isDense = false;
};
}

juce::AudioProcessorEditor* makePluginFace (juce::AudioProcessor& processor, const juce::String& key, std::function<float()> readReduction)
{
    return new Face (processor, key, std::move (readReduction));
}
