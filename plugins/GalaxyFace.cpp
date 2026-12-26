// Galactic3 as a galaxy: the way from the centre to the edge is the time, how bright it is there is the measured level.

#include "MeasuredDisplay.h"
#include "PluginFace.h"

#include <MasterData.h>

#include <cmath>

namespace
{
const juce::Colour space { 0xff08080d }, starlight { 0xffe9e6f2 }, violet { 0xff8a50aa }, plum { 0xff6a589c };
constexpr float twoPi = juce::MathConstants<float>::twoPi;

juce::Font makeFont (float height, bool light = false)
{
    static const auto thin = juce::Typeface::createSystemTypefaceFor (MasterData::InterLight_ttf, (size_t) MasterData::InterLight_ttfSize);
    static const auto usual = juce::Typeface::createSystemTypefaceFor (MasterData::InterRegular_ttf, (size_t) MasterData::InterRegular_ttfSize);
    return juce::Font (juce::FontOptions (light ? thin : usual).withHeight (height));
}

class GalaxyLook final : public juce::LookAndFeel_V4
{
public:
    GalaxyLook()
    {
        for (const auto& [id, colour] : std::initializer_list<std::pair<int, juce::Colour>> {
                 { juce::Label::textColourId, starlight.withAlpha (0.8f) }, { juce::Slider::textBoxTextColourId, starlight },
                 { juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack }, { juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack },
                 { juce::Slider::textBoxHighlightColourId, plum },          { juce::TextEditor::backgroundColourId, space },
                 { juce::TextEditor::textColourId, starlight },             { juce::TextEditor::highlightedTextColourId, juce::Colours::white },
                 { juce::TextEditor::focusedOutlineColourId, plum },        { juce::CaretComponent::caretColourId, starlight } })
            setColour (id, colour);
    }

    juce::Font getLabelFont (juce::Label&) override     { return makeFont (13.5f); }

    /** A planet on its orbit: the light comes from the galaxy above, the moon shows the value. */
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position, float from, float to, juce::Slider& slider) override
    {
        const auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
        const auto centre = area.getCentre();
        const float orbit = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 10.0f, planet = orbit - 9.0f, angle = from + position * (to - from);

        const auto arc = [&] (float start, float end, juce::Colour colour, float thickness)
        {
            juce::Path path;
            path.addCentredArc (centre.x, centre.y, orbit, orbit, 0.0f, start, end, true);
            g.setColour (colour);
            g.strokePath (path, juce::PathStrokeType (thickness));
        };

        arc (from, to, starlight.withAlpha (0.18f), 1.0f);
        arc (from, angle, starlight.withAlpha (0.85f), 1.6f);
        const auto body = juce::Rectangle<float> (planet * 2.0f, planet * 2.0f).withCentre (centre);
        juce::ColourGradient light (juce::Colour (0xff77718c), centre.x, centre.y - planet * 0.75f, juce::Colour (0xff0d0c13), centre.x, centre.y + planet * 1.1f, true);
        light.addColour (0.45, juce::Colour (0xff393547));
        g.setGradientFill (light);
        g.fillEllipse (body);
        g.setGradientFill ({ starlight.withAlpha (0.55f), centre.x, body.getY(), starlight.withAlpha (0.0f), centre.x, centre.y, false });
        g.drawEllipse (body.reduced (0.5f), 1.0f);

        const auto moon = centre.getPointOnCircumference (orbit, angle);
        const float size = slider.isMouseOverOrDragging() ? 5.0f : 4.0f;
        g.setGradientFill ({ starlight.withAlpha (0.45f), moon.x, moon.y, starlight.withAlpha (0.0f), moon.x + size * 2.4f, moon.y, true });
        g.fillEllipse (juce::Rectangle<float> (size * 4.8f, size * 4.8f).withCentre (moon));
        g.setColour (juce::Colours::white);
        g.fillEllipse (juce::Rectangle<float> (size * 2.0f, size * 2.0f).withCentre (moon));
    }
};

class Galaxy final : public MeasuredDisplay
{
public:
    Galaxy (juce::AudioProcessor& p, const juce::String& key)  : MeasuredDisplay (p, key, PluginMeasurement::Kind::decay) {}

    void paint (juce::Graphics& g) override
    {
        if (picture.isValid())
            g.drawImage (picture, getLocalBounds().toFloat());

        const auto centre = getLocalBounds().toFloat().getCentre();
        g.setFont (makeFont (11.5f));

        for (int second = 1; second <= 4; ++second)
        {
            const float rx = getReach().x * (float) second / 4.0f, ry = getReach().y * (float) second / 4.0f;
            juce::Path ring;
            ring.addCentredArc (centre.x, centre.y, rx, ry, tilt, 0.0f, twoPi, true);
            g.setColour (starlight.withAlpha (0.13f));
            g.strokePath (ring, juce::PathStrokeType (0.8f));
            const auto mark = juce::Point<float> (rx, 0.0f).transformedBy (juce::AffineTransform::rotation (tilt).translated (centre));
            const auto plate = juce::Rectangle<float> (28.0f, 16.0f).withCentre (mark);
            g.setColour (space.withAlpha (0.75f));
            g.fillRoundedRectangle (plate, 8.0f);
            g.setColour (starlight.withAlpha (0.9f));
            g.drawText (juce::String (second) + " s", plate, juce::Justification::centred, false);
        }
    }

private:
    static constexpr float tilt = -0.16f;

    juce::Point<float> getReach() const     { return { (float) getWidth() * 0.46f, (float) getHeight() * 0.37f }; }

    void curveChanged() override
    {
        if (curve.out.empty())
            return;

        picture = juce::Image (juce::Image::ARGB, getWidth() * 2, getHeight() * 2, true, juce::SoftwareImageType());
        juce::Image fog (juce::Image::ARGB, getWidth() / 2, getHeight() / 2, true, juce::SoftwareImageType()); // blurred anyway, so small is enough and fast
        juce::Graphics sharp (picture), soft (fog);
        sharp.addTransform (juce::AffineTransform::scale (2.0f));
        soft.addTransform (juce::AffineTransform::scale (0.5f));
        const auto toScreen = juce::AffineTransform::rotation (tilt).translated (getLocalBounds().toFloat().getCentre());
        const auto reach = getReach();
        const auto levelAt = [&] (float time) { return juce::jlimit (0.0f, 1.0f, 1.0f + curve.out[(size_t) juce::jlimit (0, (int) curve.out.size() - 1, (int) (time * (float) curve.out.size()))] / 48.0f); };
        const auto colourAt = [] (float time)
        {
            return time < 0.3f ? starlight.interpolatedWith (violet.brighter (0.5f), time / 0.3f) : violet.brighter (0.5f).interpolatedWith (plum.brighter (0.15f), (time - 0.3f) / 0.7f);
        };
        juce::Random random (11);
        const auto spread = [&] { return random.nextFloat() + random.nextFloat() + random.nextFloat() - 1.5f; };

        // Mist first, then the stars, on two arms
        for (const bool mist : { true, false })
        {
            auto& g = mist ? soft : sharp;

            for (int i = 0; i < (mist ? 1500 : 9000); ++i)
            {
                const float time = std::pow (random.nextFloat(), 0.8f), level = levelAt (time);

                if (level <= 0.0f)
                {
                    spread();
                    continue;
                }

                const float arm = (float) (i % 2) * juce::MathConstants<float>::pi, winding = arm + 2.3f * std::log (0.12f + time) * 1.35f;
                const float stray = i % 5 == 0 ? random.nextFloat() * twoPi : spread() * (mist ? 0.55f : 0.75f), angle = winding + stray;
                const auto at = juce::Point<float> (std::cos (angle) * reach.x * time, std::sin (angle) * reach.y * time).transformedBy (toScreen);
                const float brightness = std::pow (level, 1.6f);

                if (mist)
                {
                    const float size = 14.0f + 26.0f * time;
                    const auto colour = colourAt (time);
                    g.setGradientFill ({ colour.withAlpha (0.05f * brightness), at.x, at.y, colour.withAlpha (0.0f), at.x + size, at.y, true });
                    g.fillEllipse (juce::Rectangle<float> (size * 2.0f, size * 2.0f).withCentre (at));
                }
                else
                {
                    const float shine = random.nextFloat(), size = 0.5f + 1.5f * shine * shine * shine;
                    g.setColour (colourAt (time).interpolatedWith (juce::Colours::white, shine * 0.55f).withAlpha ((0.2f + 0.8f * shine) * brightness));
                    g.fillEllipse (juce::Rectangle<float> (size, size).withCentre (at));
                }
            }

            if (mist)
            {
                sharp.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                sharp.setOpacity (1.0f);
                sharp.drawImage (fog, getLocalBounds().toFloat());
            }
        }

    }

    juce::Image picture;
};

class GalaxyFace final : public juce::AudioProcessorEditor
{
public:
    GalaxyFace (juce::AudioProcessor& p, const juce::String& key)  : AudioProcessorEditor (p), galaxy (p, key)
    {
        setLookAndFeel (&look);
        setOpaque (true);
        addAndMakeVisible (galaxy);

        for (auto* parameter : p.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
                knobs.push_back (std::make_unique<FaceKnob> (*this, *ranged, parameter->getName (32)));

        setSize (780, 560);
    }

    ~GalaxyFace() override      { setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (space);
        g.setGradientFill ({ juce::Colour (0xff1b1626), 390.0f, 215.0f, space, 390.0f, 640.0f, true });
        g.fillAll();
        juce::Random random (5);

        for (int i = 0; i < 260; ++i)
        {
            const float size = 0.6f + random.nextFloat() * 0.9f;
            g.setColour (starlight.withAlpha (0.08f + random.nextFloat() * 0.3f));
            g.fillEllipse (random.nextFloat() * (float) getWidth(), random.nextFloat() * (float) getHeight(), size, size);
        }

        g.setColour (juce::Colours::white);
        g.setFont (makeFont (34.0f, true));
        g.drawText ("Galactic3", 26, 18, 300, 40, juce::Justification::centredLeft, false);
        g.setColour (starlight.withAlpha (0.65f));
        g.setFont (makeFont (13.5f));
        g.drawText ("Ambient-Hall", 28, 56, 300, 18, juce::Justification::centredLeft, false);
        g.drawText ("Airwindows", getWidth() - 228, 28, 200, 18, juce::Justification::centredRight, false);
    }

    void resized() override
    {
        galaxy.setBounds (20, 40, getWidth() - 40, 360);

        // Size and mix are the big ones in the middle, the others follow the curve of the disc.
        static constexpr int order[] { 0, 1, 4, 5, 2, 3 };

        for (int i = 0; i < (int) knobs.size() && i < 6; ++i)
        {
            const bool isBig = i == 2 || i == 3;
            const float across = ((float) i - 2.5f) / 2.5f;
            const int width = isBig ? 120 : 104, height = isBig ? 148 : 122, x = getWidth() / 2 + juce::roundToInt (across * 314.0f), bottom = getHeight() - 14 - juce::roundToInt (across * across * 34.0f);
            knobs[(size_t) order[i]]->setBounds ({ x - width / 2, bottom - height, width, height }, 18, 18);
        }
    }

private:
    GalaxyLook look;
    Galaxy galaxy;
    std::vector<std::unique_ptr<FaceKnob>> knobs;
};
}

juce::AudioProcessorEditor* makeGalaxyFace (juce::AudioProcessor& processor, const juce::String& key)      { return new GalaxyFace (processor, key); }
