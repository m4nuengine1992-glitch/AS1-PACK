// The compressors as a rack unit: a needle for the gain reduction, the measured curve beside it, and six metal knobs.

#include "MeasuredDisplay.h"
#include "PluginFace.h"

#include <Vok4lzData.h>

#include <cmath>

namespace
{
const juce::Colour print { 0xffe3e9f1 }, ink { 0xff1a1f29 }, lamp { 0xffdfe8f3 }, wine { 0xff9c2f4e };

juce::Font makeFont (float height, bool bold = false)
{
    static const auto heavy = juce::Typeface::createSystemTypefaceFor (Vok4lzData::SairaSemiCondensedBold_ttf, (size_t) Vok4lzData::SairaSemiCondensedBold_ttfSize);
    static const auto usual = juce::Typeface::createSystemTypefaceFor (Vok4lzData::SairaSemiCondensedSemiBold_ttf, (size_t) Vok4lzData::SairaSemiCondensedSemiBold_ttfSize);
    return juce::Font (juce::FontOptions (bold ? heavy : usual).withHeight (height));
}

class RackLook final : public juce::LookAndFeel_V4
{
public:
    RackLook()
    {
        for (const auto& [id, colour] : std::initializer_list<std::pair<int, juce::Colour>> {
                 { juce::Label::textColourId, print },                      { juce::Slider::textBoxTextColourId, print },
                 { juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack }, { juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack },
                 { juce::Slider::textBoxHighlightColourId, juce::Colour (0xff6f83a6) },
                 { juce::TextEditor::backgroundColourId, lamp },            { juce::TextEditor::textColourId, ink },
                 { juce::TextEditor::highlightedTextColourId, ink },        { juce::TextEditor::focusedOutlineColourId, ink },
                 { juce::CaretComponent::caretColourId, ink } })
            setColour (id, colour);
    }

    juce::Font getLabelFont (juce::Label& label) override
    {
        return makeFont (dynamic_cast<juce::Slider*> (label.getParentComponent()) != nullptr ? 15.0f : 16.0f, true);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position, float from, float to, juce::Slider& slider) override
    {
        const auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
        const auto centre = area.getCentre();
        const float radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 11.0f, angle = from + position * (to - from);

        for (int i = 0; i <= 20; ++i)
        {
            const float at = from + (float) i / 20.0f * (to - from);
            const bool isLong = i % 5 == 0;
            g.setColour (print.withAlpha (isLong ? 0.95f : 0.5f));
            g.drawLine ({ centre.getPointOnCircumference (radius + 4.0f, at), centre.getPointOnCircumference (radius + (isLong ? 10.0f : 7.5f), at) }, isLong ? 1.6f : 1.1f);
        }

        const auto disc = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre);
        g.setGradientFill ({ juce::Colours::black.withAlpha (0.55f), centre.x, centre.y + 5.0f, juce::Colours::transparentBlack, centre.x, centre.y + 5.0f + radius * 1.2f, true });
        g.fillEllipse (disc.translated (0.0f, 5.0f).expanded (radius * 0.2f));

        // The knurled edge turns with the value.
        g.setGradientFill ({ juce::Colour (0xffc4cbd3), centre.x, disc.getY(), juce::Colour (0xff4c545e), centre.x, disc.getBottom(), false });
        g.fillEllipse (disc);
        g.setColour (juce::Colour (0xff20252c).withAlpha (0.55f));

        for (int i = 0; i < 48; ++i)
        {
            const float at = angle + juce::MathConstants<float>::twoPi * (float) i / 48.0f;
            g.drawLine ({ centre.getPointOnCircumference (radius * 0.86f, at), centre.getPointOnCircumference (radius - 0.5f, at) }, 1.2f);
        }

        // Turned aluminium: the light stays where it is.
        const auto face = disc.reduced (radius * 0.15f);
        juce::Path cap;
        cap.addEllipse (face);
        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (cap);
            constexpr int rays = 60;

            for (int i = 0; i < rays; ++i)
            {
                const float turn = juce::MathConstants<float>::twoPi * (float) i / (float) rays;
                const float shine = 0.5f + 0.5f * std::cos (2.0f * (turn - 0.7f));
                juce::Path ray;
                ray.addPieSegment (face.expanded (1.0f), turn, turn + juce::MathConstants<float>::twoPi / (float) rays + 0.02f, 0.0f);
                g.setColour (juce::Colour (0xff868f9a).interpolatedWith (juce::Colour (0xffeef2f6), shine * shine));
                g.fillPath (ray);
            }
        }
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.drawEllipse (face, 1.0f);
        g.setColour (slider.isMouseOverOrDragging() ? wine : ink);
        g.drawLine ({ centre.getPointOnCircumference (radius * 0.34f, angle), centre.getPointOnCircumference (radius * 0.8f, angle) }, 3.2f);
    }
};

/** The needle rests at 0 on the right and swings to the left, as on the real ones. */
class Needle final : public juce::Component, private juce::Timer
{
public:
    explicit Needle (std::function<float()> readReduction)  : read (std::move (readReduction))
    {
        setInterceptsMouseClicks (false, false);
        startTimerHz (40);
    }

    void paint (juce::Graphics& g) override
    {
        if (scale.isNull())
            scale = drawScale();

        g.drawImage (scale, getLocalBounds().toFloat());
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (getFace().withTrimmedBottom (26.0f).toNearestInt());
        const auto pivot = getPivot();
        const float angle = getAngle (shown), length = getRadius() + 9.0f;
        g.setColour (juce::Colours::black.withAlpha (0.16f));
        g.drawLine ({ pivot.translated (5.0f, 4.0f), pivot.getPointOnCircumference (length, angle).translated (5.0f, 4.0f) }, 2.2f);
        g.setColour (juce::Colour (0xff14181f));
        g.drawLine ({ pivot, pivot.getPointOnCircumference (length, angle) }, 1.9f);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        const auto face = getFace();
        const auto foot = face.withTrimmedTop (face.getHeight() - 26.0f);
        g.setColour (ink);
        g.setFont (makeFont (15.0f, true));
        g.drawText ("Gain Reduction", foot.withTrimmedLeft (14.0f), juce::Justification::centredLeft, false);
        g.drawText (juce::String (held, 1).replaceCharacter ('.', ',') + " dB", foot.withTrimmedRight (14.0f), juce::Justification::centredRight, false);
    }

private:
    juce::Rectangle<float> getFace() const          { return getLocalBounds().toFloat().reduced (9.0f); }
    juce::Point<float> getPivot() const             { return { getFace().getCentreX(), getFace().getBottom() + 74.0f }; }
    float getRadius() const                         { return getPivot().y - getFace().getY() - 48.0f; }

    /** More room for the first few dB. */
    static float getAngle (float reduction)         { return 0.72f - 1.44f * std::pow (juce::jlimit (0.0f, 1.03f, reduction / 20.0f), 0.65f); }

    juce::Image drawScale() const
    {
        juce::Image image (juce::Image::RGB, getWidth() * 2, getHeight() * 2, true, juce::SoftwareImageType());
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::scale (2.0f));
        const auto all = getLocalBounds().toFloat(), face = getFace();
        g.setGradientFill ({ juce::Colour (0xff0b0d11), 0.0f, 0.0f, juce::Colour (0xff343b47), 0.0f, all.getBottom(), false });
        g.fillAll();
        g.setGradientFill ({ juce::Colour (0xfff4f8fc), face.getCentreX(), face.getBottom() - 20.0f, juce::Colour (0xffa9bad0), face.getX(), face.getY(), true });
        g.fillRoundedRectangle (face, 4.0f);

        const auto pivot = getPivot();
        const float radius = getRadius();
        juce::Path arc;
        arc.addCentredArc (pivot.x, pivot.y, radius, radius, 0.0f, getAngle (20.0f), getAngle (0.0f), true);
        g.setColour (ink);
        g.strokePath (arc, juce::PathStrokeType (1.6f));
        juce::Path much;
        much.addCentredArc (pivot.x, pivot.y, radius + 4.0f, radius + 4.0f, 0.0f, getAngle (20.0f), getAngle (10.0f), true);
        g.setColour (wine);
        g.strokePath (much, juce::PathStrokeType (6.0f));

        for (int dB = 0; dB <= 20; ++dB)
        {
            const bool isNamed = dB <= 3 || dB == 5 || dB == 7 || dB == 10 || dB == 15 || dB == 20;
            const float at = getAngle ((float) dB);
            g.setColour (dB > 10 ? wine : ink);
            g.drawLine ({ pivot.getPointOnCircumference (radius, at), pivot.getPointOnCircumference (radius + (isNamed ? 12.0f : 7.0f), at) }, isNamed ? 1.8f : 1.1f);

            if (isNamed)
            {
                g.setFont (makeFont (17.0f, true));
                g.drawText (juce::String (dB), juce::Rectangle<float> (30.0f, 18.0f).withCentre (pivot.getPointOnCircumference (radius + 23.0f, at)), juce::Justification::centred, false);
            }
        }

        const auto foot = face.withTrimmedTop (face.getHeight() - 26.0f);
        g.setColour (juce::Colour (0xffb7c5d8));
        g.fillRoundedRectangle (foot, 4.0f);
        g.setColour (ink.withAlpha (0.35f));
        g.fillRect (foot.withHeight (1.0f));
        g.setGradientFill ({ juce::Colours::black.withAlpha (0.3f), 0.0f, face.getY(), juce::Colours::transparentBlack, 0.0f, face.getY() + 12.0f, false });
        g.fillRect (face.withHeight (12.0f));
        return image;
    }

    void timerCallback() override
    {
        const float now = juce::jlimit (0.0f, 60.0f, read());
        const float next = shown + (now - shown) * (now > shown ? 0.55f : 0.2f), before = shown;
        shown = next < 0.02f && now <= 0.0f ? 0.0f : next;

        // The number stands still long enough to be read.
        if (now >= held || --hold <= 0)
        {
            const bool differs = std::abs (held - now) > 0.04f;
            held = now;
            hold = 20;

            if (differs)
                repaint();
        }

        if (std::abs (shown - before) > 0.005f)
            repaint();
    }

    std::function<float()> read;
    float shown = 0.0f, held = 0.0f;
    int hold = 0;
    juce::Image scale;
};

/** Level in against level out, in steps of 12 dB. */
class CurveScreen final : public MeasuredDisplay
{
public:
    CurveScreen (juce::AudioProcessor& p, const juce::String& key)  : MeasuredDisplay (p, key, PluginMeasurement::Kind::dynamics) {}

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff0b0d11));
        g.fillRect (area);
        const auto screen = area.reduced (9.0f);
        g.setGradientFill ({ juce::Colour (0xff1c2940), screen.getCentreX(), screen.getCentreY(), juce::Colour (0xff0f1623), screen.getX(), screen.getY(), true });
        g.fillRoundedRectangle (screen, 4.0f);

        const auto plot = screen.withTrimmedLeft (34.0f).withTrimmedBottom (24.0f).withTrimmedTop (12.0f).withTrimmedRight (14.0f);
        g.setFont (makeFont (13.0f));

        for (int dB = -48; dB <= 0; dB += 12)
        {
            const float part = ((float) dB + 60.0f) / 60.0f, x = plot.getX() + part * plot.getWidth(), y = plot.getBottom() - part * plot.getHeight();
            g.setColour (lamp.withAlpha (0.1f));
            g.fillRect (x, plot.getY(), 1.0f, plot.getHeight());
            g.fillRect (plot.getX(), y, plot.getWidth(), 1.0f);
            g.setColour (lamp.withAlpha (0.62f));
            g.drawText (juce::String (dB), juce::Rectangle<float> (plot.getX() - 32.0f, y - 8.0f, 27.0f, 16.0f), juce::Justification::centredRight, false);
            g.drawText (juce::String (dB), juce::Rectangle<float> (40.0f, 16.0f).withCentre ({ x, plot.getBottom() + 12.0f }), juce::Justification::centred, false);
        }

        if (curve.out.size() < 2)
            return;

        const auto make = [&] (const std::vector<float>& levels)
        {
            juce::Path path;

            for (size_t i = 0; i < levels.size(); ++i)
            {
                const juce::Point<float> point (plot.getX() + plot.getWidth() * (float) i / (float) (levels.size() - 1), plot.getBottom() - (levels[i] + 60.0f) / 60.0f * plot.getHeight());

                if (i == 0)
                    path.startNewSubPath (point);
                else
                    path.lineTo (point);
            }

            return path;
        };

        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (plot.expanded (3.0f).toNearestInt());
        const auto trace = make (curve.out);
        auto taken = trace; // what the compressor takes away
        taken.lineTo (plot.getTopRight());
        taken.lineTo (plot.getBottomLeft());
        taken.closeSubPath();
        {
            const juce::Graphics::ScopedSaveState half (g);
            juce::Path below; // above the diagonal it is louder than before, by the make-up
            below.addTriangle (plot.getBottomLeft(), plot.getTopRight(), plot.getBottomRight());
            g.reduceClipRegion (below);
            g.setColour (wine.withAlpha (0.5f));
            g.fillPath (taken);
        }
        g.setColour (lamp.withAlpha (0.35f));
        g.drawLine ({ plot.getBottomLeft(), plot.getTopRight() }, 1.1f);

        for (const auto& [width, alpha] : std::initializer_list<std::pair<float, float>> { { 8.0f, 0.09f }, { 4.5f, 0.18f }, { 2.0f, 1.0f } })
        {
            g.setColour (lamp.withAlpha (alpha));
            g.strokePath (trace, juce::PathStrokeType (width, juce::PathStrokeType::curved));
        }
    }
};

class CompressorFace final : public juce::AudioProcessorEditor
{
public:
    CompressorFace (juce::AudioProcessor& p, const juce::String& key, std::function<float()> readReduction)
        : AudioProcessorEditor (p), needle (std::move (readReduction)), screen (p, key)
    {
        setLookAndFeel (&look);
        setOpaque (true);
        addAndMakeVisible (needle);
        addAndMakeVisible (screen);

        for (auto* parameter : p.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
                knobs.push_back (std::make_unique<FaceKnob> (*this, *ranged, parameter->getName (32)));

        setSize (840, 440);
    }

    ~CompressorFace() override     { setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override
    {
        if (panel.isNull())
            panel = drawPanel (processor.getName());

        g.drawImage (panel, getLocalBounds().toFloat());
    }

    void resized() override
    {
        needle.setBounds (needleArea.toNearestInt());
        screen.setBounds (screenArea.toNearestInt());
        const int count = (int) knobs.size();

        for (int i = 0; i < count; ++i)
            knobs[(size_t) i]->setBounds ({ 58 + 724 * i / count, 288, 724 / count, 134 }, 20, 20);
    }

private:
    /** The front with its ears. None of it moves, so once is enough. */
    static juce::Image drawPanel (const juce::String& name)
    {
        juce::Image image (juce::Image::RGB, 840 * 2, 440 * 2, true, juce::SoftwareImageType());
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::scale (2.0f));
        const juce::Rectangle<float> all (840.0f, 440.0f);
        g.setGradientFill ({ juce::Colour (0xff3a5079), 0.0f, 0.0f, juce::Colour (0xff1f2c47), 0.0f, all.getHeight(), false });
        g.fillAll();
        juce::Random random (5);

        for (int i = 0; i < 30000; ++i) // hammered paint
        {
            g.setColour ((random.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (random.nextFloat() * 0.06f));
            g.fillEllipse (random.nextFloat() * all.getWidth(), random.nextFloat() * all.getHeight(), 1.6f, 1.3f);
        }

        for (const float x : { 40.0f, 799.0f }) // where the ears begin
        {
            g.setColour (juce::Colours::black.withAlpha (0.45f));
            g.fillRect (x, 0.0f, 1.2f, all.getHeight());
            g.setColour (juce::Colours::white.withAlpha (0.14f));
            g.fillRect (x + 1.2f, 0.0f, 1.0f, all.getHeight());
        }

        g.setColour (juce::Colours::white.withAlpha (0.25f));
        g.fillRect (all.withHeight (1.0f));

        for (const float x : { 20.0f, 820.0f })
            for (const float y : { 44.0f, 396.0f })
            {
                g.setColour (juce::Colour (0xff0b0f18));
                g.fillRoundedRectangle (juce::Rectangle<float> (27.0f, 18.0f).withCentre ({ x, y }), 9.0f);
                const auto head = juce::Rectangle<float> (17.0f, 17.0f).withCentre ({ x, y });
                g.setGradientFill ({ juce::Colour (0xffdde2e8), head.getX(), head.getY(), juce::Colour (0xff5b636d), head.getRight(), head.getBottom(), false });
                g.fillEllipse (head);
                const float turn = random.nextFloat() * 3.0f;
                g.setColour (ink);

                for (const float quarter : { 0.0f, juce::MathConstants<float>::halfPi })
                    g.drawLine ({ head.getCentre().getPointOnCircumference (5.0f, turn + quarter), head.getCentre().getPointOnCircumference (-5.0f, turn + quarter) }, 2.0f);
            }

        g.setColour (print);
        const auto big = makeFont (30.0f, true);
        g.setFont (big);
        g.drawText (name, juce::Rectangle<float> (60.0f, 14.0f, 300.0f, 34.0f), juce::Justification::centredLeft, false);
        g.setFont (makeFont (15.0f));
        g.setColour (print.withAlpha (0.75f));
        g.drawText ("Kennlinie, 1 kHz", juce::Rectangle<float> (screenArea.getX(), 22.0f, screenArea.getWidth(), 24.0f), juce::Justification::centredLeft, false);

        for (const auto& window : { needleArea, screenArea }) // both sit in a frame
        {
            g.setColour (juce::Colours::white.withAlpha (0.2f));
            g.fillRoundedRectangle (window.expanded (4.0f).translated (0.0f, 1.5f), 5.0f);
            g.setColour (juce::Colour (0xff0b0d11));
            g.fillRoundedRectangle (window.expanded (4.0f), 5.0f);
        }

        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRect (60.0f, 276.0f, 720.0f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.fillRect (60.0f, 277.0f, 720.0f, 1.0f);
        return image;
    }

    static inline const juce::Rectangle<float> needleArea { 64.0f, 56.0f, 410.0f, 204.0f }, screenArea { 498.0f, 56.0f, 278.0f, 204.0f };

    RackLook look;
    Needle needle;
    CurveScreen screen;
    std::vector<std::unique_ptr<FaceKnob>> knobs;
    juce::Image panel;
};
}

juce::AudioProcessorEditor* makeCompressorFace (juce::AudioProcessor& processor, const juce::String& key, std::function<float()> readReduction)
{
    return new CompressorFace (processor, key, std::move (readReduction));
}
