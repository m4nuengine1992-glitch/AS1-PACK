// GrindAmp as an amplifier: a scope on the left, four tubes on the right, and a steel panel with skirted knobs.
// The tubes glow with the distortion that was measured.

#include "MeasuredDisplay.h"
#include "PluginFace.h"

#include <Vok4lzData.h>

#include <cmath>

namespace
{
const juce::Colour ink { 0xff15181a }, glow { 0xffb03a58 }, steel { 0xffc3ced3 };

juce::Typeface::Ptr getTypeface (bool bold)
{
    static const auto heavy = juce::Typeface::createSystemTypefaceFor (Vok4lzData::SairaSemiCondensedBold_ttf, (size_t) Vok4lzData::SairaSemiCondensedBold_ttfSize);
    static const auto usual = juce::Typeface::createSystemTypefaceFor (Vok4lzData::SairaSemiCondensedSemiBold_ttf, (size_t) Vok4lzData::SairaSemiCondensedSemiBold_ttfSize);
    return bold ? heavy : usual;
}

juce::Font makeFont (float height, bool bold = false)       { return juce::Font (juce::FontOptions (getTypeface (bold)).withHeight (height)); }

class AmpLook final : public juce::LookAndFeel_V4
{
public:
    AmpLook()
    {
        for (const auto& [id, colour] : std::initializer_list<std::pair<int, juce::Colour>> {
                 { juce::Label::textColourId, ink },                        { juce::Slider::textBoxTextColourId, ink },
                 { juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack }, { juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack },
                 { juce::Slider::textBoxHighlightColourId, juce::Colour (0xff8b9296) },
                 { juce::TextEditor::backgroundColourId, steel },           { juce::TextEditor::textColourId, ink },
                 { juce::TextEditor::highlightedTextColourId, ink },        { juce::TextEditor::focusedOutlineColourId, ink },
                 { juce::CaretComponent::caretColourId, ink } })
            setColour (id, colour);
    }

    juce::Font getLabelFont (juce::Label& label) override
    {
        return makeFont (dynamic_cast<juce::Slider*> (label.getParentComponent()) != nullptr ? 15.0f : 17.0f, true);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position, float from, float to, juce::Slider& slider) override
    {
        const auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
        const auto centre = area.getCentre();
        const float outer = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f, skirt = outer - 17.0f, cap = skirt * 0.72f, angle = from + position * (to - from);

        // The scale is printed on the panel.
        g.setColour (ink);
        g.setFont (makeFont (12.0f));

        for (int i = 0; i <= 10; ++i)
        {
            const float at = from + (float) i / 10.0f * (to - from);
            g.drawLine ({ centre.getPointOnCircumference (skirt + 2.5f, at), centre.getPointOnCircumference (skirt + 6.5f, at) }, 1.4f);
            g.drawText (juce::String (i), juce::Rectangle<float> (20.0f, 12.0f).withCentre (centre.getPointOnCircumference (skirt + 13.0f, at)), juce::Justification::centred, false);
        }

        const auto disc = juce::Rectangle<float> (skirt * 2.0f, skirt * 2.0f).withCentre (centre);
        g.setGradientFill ({ juce::Colours::black.withAlpha (0.5f), centre.x, centre.y + 5.0f, juce::Colours::transparentBlack, centre.x, centre.y + 5.0f + skirt * 1.18f, true });
        g.fillEllipse (disc.translated (0.0f, 5.0f).expanded (skirt * 0.18f));
        g.setGradientFill ({ juce::Colour (0xff3a3e41), centre.x, disc.getY(), juce::Colour (0xff0d0f10), centre.x, disc.getBottom(), false });
        g.fillEllipse (disc);

        // The grip has flutes and turns with the value.
        juce::Path grip;
        constexpr int flutes = 18;

        for (int i = 0; i <= flutes * 8; ++i)
        {
            const float turn = juce::MathConstants<float>::twoPi * (float) i / (float) (flutes * 8);
            const auto point = centre.getPointOnCircumference (cap * (1.0f + 0.035f * std::cos (turn * (float) flutes)), turn + angle);

            if (i == 0)
                grip.startNewSubPath (point);
            else
                grip.lineTo (point);
        }

        grip.closeSubPath();
        g.setGradientFill ({ juce::Colour (0xff4b5054), centre.x - cap * 0.6f, centre.y - cap, juce::Colour (0xff101214), centre.x + cap * 0.5f, centre.y + cap, false });
        g.fillPath (grip);
        const auto top = juce::Rectangle<float> (cap * 1.56f, cap * 1.56f).withCentre (centre);
        g.setGradientFill ({ juce::Colour (0xff1b1e20), centre.x, top.getY(), juce::Colour (0xff33383b), centre.x, top.getBottom(), false });
        g.fillEllipse (top);
        g.setColour (juce::Colours::white.withAlpha (slider.isMouseOverOrDragging() ? 1.0f : 0.88f));
        g.drawLine ({ centre.getPointOnCircumference (cap * 0.35f, angle), centre.getPointOnCircumference (skirt - 1.5f, angle) }, 3.0f);
    }
};

/** What is seen behind the front: the scope and the tubes. */
class AmpDisplay final : public MeasuredDisplay
{
public:
    AmpDisplay (juce::AudioProcessor& p, const juce::String& key)  : MeasuredDisplay (p, key, PluginMeasurement::Kind::waveform) {}

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().toFloat();
        const auto scope = area.removeFromLeft (area.getWidth() * 0.54f);
        area.removeFromLeft (16.0f);
        paintScope (g, scope);
        paintTubes (g, area);
    }

private:
    void curveChanged() override
    {
        // Everything but the fundamental, compared with all of it
        double overtones = 0.0, all = 0.0;

        for (size_t k = 0; k < curve.harmonics.size(); ++k)
        {
            const double power = std::pow (10.0, curve.harmonics[k] / 10.0);
            all += power;
            overtones += k > 0 ? power : 0.0;
        }

        distortion = all > 0.0 ? (float) std::sqrt (overtones / all) : 0.0f;
    }

    void paintScope (juce::Graphics& g, juce::Rectangle<float> area) const
    {
        g.setColour (juce::Colour (0xff060708));
        g.fillRoundedRectangle (area, 14.0f);
        const auto screen = area.reduced (5.0f);
        g.setGradientFill ({ juce::Colour (0xff1d2326), screen.getCentreX(), screen.getCentreY(), juce::Colour (0xff0a0c0d), screen.getX(), screen.getY(), true });
        g.fillRoundedRectangle (screen, 10.0f);
        g.setColour (steel.withAlpha (0.09f));

        for (int i = 1; i < 10; ++i)
            g.fillRect (screen.getX() + screen.getWidth() * (float) i / 10.0f, screen.getY() + 4.0f, 1.0f, screen.getHeight() - 8.0f);

        for (int i = 1; i < 6; ++i)
            g.fillRect (screen.getX() + 4.0f, screen.getY() + screen.getHeight() * (float) i / 6.0f, screen.getWidth() - 8.0f, 1.0f);

        if (curve.out.empty())
            return;

        float most = PluginMeasurement::wavePeak;

        for (const float value : curve.out)
            most = juce::jmax (most, std::abs (value));

        const auto make = [&] (const std::vector<float>& samples)
        {
            juce::Path path;

            for (size_t i = 0; i < samples.size(); ++i)
            {
                const juce::Point<float> point (screen.getX() + screen.getWidth() * (float) i / (float) (samples.size() - 1), screen.getCentreY() - samples[i] / most * screen.getHeight() * 0.42f);

                if (i == 0)
                    path.startNewSubPath (point);
                else
                    path.lineTo (point);
            }

            return path;
        };

        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (screen.toNearestInt());
        g.setColour (steel.withAlpha (0.25f));
        g.strokePath (make (curve.in), juce::PathStrokeType (1.2f));
        const auto trace = make (curve.out);

        for (const auto& [width, alpha] : std::initializer_list<std::pair<float, float>> { { 9.0f, 0.08f }, { 5.0f, 0.16f }, { 1.8f, 1.0f } })
        {
            g.setColour (juce::Colour (0xffe6edf0).withAlpha (alpha));
            g.strokePath (trace, juce::PathStrokeType (width, juce::PathStrokeType::curved));
        }

        g.setColour (steel.withAlpha (0.6f));
        g.setFont (makeFont (13.0f));
        g.drawText ("Sinus, 110 Hz", screen.reduced (10.0f, 6.0f), juce::Justification::topLeft, false);
    }

    void paintTubes (juce::Graphics& g, juce::Rectangle<float> area) const
    {
        g.setColour (juce::Colour (0xff060708));
        g.fillRoundedRectangle (area, 6.0f);
        const auto bay = area.reduced (4.0f);
        g.setGradientFill ({ juce::Colour (0xff1a1d1f), 0.0f, bay.getY(), juce::Colour (0xff0b0c0d), 0.0f, bay.getBottom(), false });
        g.fillRoundedRectangle (bay, 4.0f);
        const float heat = std::sqrt (juce::jlimit (0.0f, 1.0f, distortion)); // even a little shows
        const auto foot = bay.withTrimmedTop (bay.getHeight() - 14.0f);
        g.setGradientFill ({ glow.withAlpha (0.45f * heat), bay.getCentreX(), bay.getCentreY() + 20.0f, glow.withAlpha (0.0f), bay.getX(), bay.getCentreY() + 20.0f, true });
        g.fillRoundedRectangle (bay, 4.0f);
        g.setGradientFill ({ juce::Colour (0xff4a5156), 0.0f, foot.getY(), juce::Colour (0xff23282b), 0.0f, foot.getBottom(), false });
        g.fillRect (foot);

        for (int i = 0; i < 4; ++i)
        {
            const float each = bay.getWidth() / 4.0f, width = juce::jmin (46.0f, each - 14.0f), height = bay.getHeight() - 42.0f;
            paintTube (g, juce::Rectangle<float> (width, height).withCentre ({ bay.getX() + each * ((float) i + 0.5f), 0.0f }).withBottomY (foot.getY() + 1.0f), heat);
        }

        g.setColour (steel.withAlpha (0.85f));
        g.setFont (makeFont (13.0f));
        g.drawText ("Klirrfaktor " + juce::String (juce::roundToInt (distortion * 100.0f)) + " %", bay.reduced (9.0f, 5.0f), juce::Justification::topLeft, false);
    }

    static void paintTube (juce::Graphics& g, juce::Rectangle<float> tube, float heat)
    {
        const auto socket = tube.removeFromBottom (13.0f);
        const float w = tube.getWidth(), x = tube.getX(), y = tube.getY(), centre = tube.getCentreX();
        juce::Path glass;
        glass.startNewSubPath (x + w * 0.12f, tube.getBottom());
        glass.lineTo (x + w * 0.04f, tube.getBottom() - tube.getHeight() * 0.18f);
        glass.lineTo (x, y + w * 0.62f);
        glass.cubicTo (x, y + w * 0.18f, centre - w * 0.2f, y + w * 0.16f, centre - w * 0.07f, y);
        glass.lineTo (centre + w * 0.07f, y);
        glass.cubicTo (centre + w * 0.2f, y + w * 0.16f, x + w, y + w * 0.18f, x + w, y + w * 0.62f);
        glass.lineTo (x + w * 0.96f, tube.getBottom() - tube.getHeight() * 0.18f);
        glass.lineTo (x + w * 0.88f, tube.getBottom());
        glass.closeSubPath();
        g.setGradientFill ({ glow.withAlpha (0.06f + 0.7f * heat), centre, tube.getY() + tube.getHeight() * 0.56f, juce::Colour (0xff12161a).withAlpha (0.35f), centre, y + 4.0f, true });
        g.fillPath (glass);

        // Plate, with the heater showing through the gap
        const auto plate = juce::Rectangle<float> (w * 0.58f, tube.getHeight() * 0.5f).withCentre ({ centre, tube.getY() + tube.getHeight() * 0.56f });
        g.setGradientFill ({ juce::Colour (0xff40464a), plate.getX(), 0.0f, juce::Colour (0xff1c2022), plate.getRight(), 0.0f, false });
        g.fillRoundedRectangle (plate, 2.0f);
        const auto slot = plate.withSizeKeepingCentre (w * 0.16f, plate.getHeight() - 8.0f);
        g.setColour (juce::Colour (0xff0b0c0d));
        g.fillRoundedRectangle (slot, 2.0f);
        const juce::Colour hot (0xffffd9df);

        for (const auto& [size, alpha] : std::initializer_list<std::pair<float, float>> { { w * 0.62f, 0.18f }, { w * 0.42f, 0.3f }, { w * 0.28f, 0.5f }, { w * 0.13f, 1.0f } })
        {
            g.setColour (glow.interpolatedWith (hot, size < w * 0.2f ? 0.9f : 0.2f).withAlpha (alpha * juce::jmin (1.0f, 0.1f + heat * 1.1f)));
            g.fillRoundedRectangle (slot.withSizeKeepingCentre (size, slot.getHeight() + size * 0.4f), size * 0.4f);
        }

        g.setColour (juce::Colour (0xff6a7277));
        g.fillRect (juce::Rectangle<float> (w * 0.7f, 2.0f).withCentre ({ centre, plate.getY() - 3.0f }));
        g.fillRect (juce::Rectangle<float> (w * 0.7f, 2.0f).withCentre ({ centre, plate.getBottom() + 3.0f }));
        g.setColour (juce::Colours::white.withAlpha (0.22f));
        g.strokePath (glass, juce::PathStrokeType (1.1f));
        g.setColour (juce::Colours::white.withAlpha (0.16f));
        g.fillRoundedRectangle (x + w * 0.1f, y + w * 0.62f, w * 0.07f, tube.getHeight() * 0.42f, w * 0.03f);
        g.setGradientFill ({ juce::Colour (0xff2b2f32), socket.getX(), 0.0f, juce::Colour (0xff0c0d0e), socket.getRight(), 0.0f, false });
        g.fillRoundedRectangle (socket, 2.0f);
    }

    float distortion = 0.0f;
};

class AmpFace final : public juce::AudioProcessorEditor
{
public:
    AmpFace (juce::AudioProcessor& p, const juce::String& key)  : AudioProcessorEditor (p), display (p, key)
    {
        setLookAndFeel (&look);
        setOpaque (true);
        addAndMakeVisible (display);

        for (auto* parameter : p.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
                knobs.push_back (std::make_unique<FaceKnob> (*this, *ranged, parameter->getName (32)));

        setSize (780, 470);
    }

    ~AmpFace() override     { setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override
    {
        if (cabinet.isNull())
            cabinet = drawCabinet();

        g.drawImage (cabinet, getLocalBounds().toFloat());
    }

    void resized() override
    {
        display.setBounds (window.toNearestInt().reduced (14));
        auto area = panel.toNearestInt().withTrimmedLeft (182).withTrimmedRight (22).reduced (0, 9);
        const int count = (int) knobs.size();

        for (int i = 0; i < count; ++i)
            knobs[(size_t) i]->setBounds (area.withX (area.getX() + area.getWidth() * i / count).withWidth (area.getWidth() / count), 18, 18);
    }

private:
    /** Black vinyl, a frame of steel and the panel. None of it moves, so once is enough. */
    static juce::Image drawCabinet()
    {
        juce::Image image (juce::Image::RGB, 780 * 2, 470 * 2, true);
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::scale (2.0f));
        g.fillAll (juce::Colour (0xff121415));
        juce::Random random (3);

        for (int i = 0; i < 15000; ++i) // the grain of the vinyl
        {
            g.setColour ((random.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (random.nextFloat() * 0.09f));
            const float x = random.nextFloat() * 780.0f, y = random.nextFloat() * 470.0f, turn = random.nextFloat() * 3.14f;
            g.drawLine (x, y, x + std::cos (turn) * 3.5f, y + std::sin (turn) * 3.5f, 1.1f);
        }

        g.setGradientFill ({ juce::Colours::white.withAlpha (0.07f), 0.0f, 0.0f, juce::Colours::black.withAlpha (0.35f), 0.0f, 470.0f, false });
        g.fillAll();

        // The opening
        g.setGradientFill ({ juce::Colour (0xffb4bdc1), 0.0f, window.getY(), juce::Colour (0xff59636a), 0.0f, window.getBottom(), false });
        g.fillRoundedRectangle (window.expanded (3.0f), 9.0f);
        g.setColour (juce::Colour (0xff08090a));
        g.fillRoundedRectangle (window, 6.0f);

        for (float y = window.getY() + 3.0f; y < window.getBottom() - 2.0f; y += 4.0f) // a perforated sheet behind it
            for (float x = window.getX() + 4.0f + (std::fmod (y, 8.0f) < 4.0f ? 2.5f : 0.0f); x < window.getRight() - 3.0f; x += 5.0f)
            {
                g.setColour (juce::Colour (0xff24292c));
                g.fillEllipse (x, y, 1.8f, 1.8f);
            }

        // The panel, brushed from side to side
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillRoundedRectangle (panel.translated (0.0f, 3.0f).expanded (1.0f), 5.0f);
        g.setGradientFill ({ juce::Colour (0xffb9c1c5), 0.0f, panel.getY(), juce::Colour (0xff8a9499), 0.0f, panel.getBottom(), false });
        g.fillRoundedRectangle (panel, 4.0f);

        for (int i = 0; i < 1500; ++i)
        {
            g.setColour ((random.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (random.nextFloat() * 0.07f));
            const float y = panel.getY() + 1.0f + random.nextFloat() * (panel.getHeight() - 2.0f), x = panel.getX() + random.nextFloat() * panel.getWidth(), width = 40.0f + random.nextFloat() * 260.0f;
            g.fillRect (juce::Rectangle<float> (x, y, width, 0.6f).getIntersection (panel.reduced (1.0f)));
        }

        g.setColour (juce::Colours::white.withAlpha (0.5f));
        g.fillRect (panel.reduced (4.0f, 0.0f).withHeight (1.0f));

        for (const auto corner : { panel.reduced (11.0f).getTopLeft(), panel.reduced (11.0f).getBottomLeft(), panel.reduced (11.0f).getTopRight(), panel.reduced (11.0f).getBottomRight() })
        {
            const auto head = juce::Rectangle<float> (9.0f, 9.0f).withCentre (corner);
            g.setGradientFill ({ juce::Colour (0xffe0e5e7), head.getX(), head.getY(), juce::Colour (0xff626b70), head.getRight(), head.getBottom(), false });
            g.fillEllipse (head);
            const float turn = random.nextFloat() * 3.0f;
            g.setColour (ink);
            g.drawLine ({ corner.getPointOnCircumference (3.4f, turn), corner.getPointOnCircumference (-3.4f, turn) }, 1.3f);
        }

        auto text = panel.withTrimmedLeft (24.0f).withWidth (160.0f);
        g.setColour (ink);
        g.setFont (makeFont (38.0f, true));
        g.drawText ("GrindAmp", text.withTrimmedTop (50.0f).withHeight (38.0f), juce::Justification::centredLeft, false);
        g.setFont (makeFont (15.0f));
        g.drawText ("High-Gain-Amp-Simulation", text.withTrimmedTop (90.0f).withHeight (18.0f), juce::Justification::centredLeft, false);
        g.drawText ("Airwindows", text.withTrimmedTop (108.0f).withHeight (18.0f), juce::Justification::centredLeft, false);
        return image;
    }

    static inline const juce::Rectangle<float> window { 24.0f, 24.0f, 732.0f, 236.0f }, panel { 24.0f, 284.0f, 732.0f, 162.0f };

    AmpLook look;
    AmpDisplay display;
    std::vector<std::unique_ptr<FaceKnob>> knobs;
    juce::Image cabinet;
};
}

juce::AudioProcessorEditor* makeAmpFace (juce::AudioProcessor& processor, const juce::String& key)     { return new AmpFace (processor, key); }
