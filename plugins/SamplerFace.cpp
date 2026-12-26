// Pockey2 as an early sampler: a grey case, faders, and a coarse liquid crystal display with what was measured.

#include "MeasuredDisplay.h"
#include "PluginFace.h"

#include <Vok4lzData.h>

#include <cmath>

namespace
{
const juce::Colour ink { 0xff1d2022 }, wine { 0xff8d2f47 }, dark { 0xff202427 };

juce::Font makeFont (float height, bool bold = false)
{
    static const auto heavy = juce::Typeface::createSystemTypefaceFor (Vok4lzData::SairaSemiCondensedBold_ttf, (size_t) Vok4lzData::SairaSemiCondensedBold_ttfSize);
    static const auto usual = juce::Typeface::createSystemTypefaceFor (Vok4lzData::SairaSemiCondensedMedium_ttf, (size_t) Vok4lzData::SairaSemiCondensedMedium_ttfSize);
    return juce::Font (juce::FontOptions (bold ? heavy : usual).withHeight (height));
}

class SamplerLook final : public juce::LookAndFeel_V4
{
public:
    SamplerLook()
    {
        for (const auto& [id, colour] : std::initializer_list<std::pair<int, juce::Colour>> {
                 { juce::Label::textColourId, ink },                        { juce::Slider::textBoxTextColourId, ink },
                 { juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack }, { juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack },
                 { juce::Slider::textBoxHighlightColourId, juce::Colour (0xff8b9296) },
                 { juce::TextEditor::backgroundColourId, juce::Colour (0xffd8dadb) }, { juce::TextEditor::textColourId, ink },
                 { juce::TextEditor::highlightedTextColourId, ink },        { juce::TextEditor::focusedOutlineColourId, wine },
                 { juce::CaretComponent::caretColourId, ink } })
            setColour (id, colour);
    }

    juce::Font getLabelFont (juce::Label&) override         { return makeFont (15.0f, true); }
    int getSliderThumbRadius (juce::Slider&) override       { return 15; }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float position, float, float, juce::Slider::SliderStyle, juce::Slider& slider) override
    {
        const float centre = (float) x + (float) width * 0.5f, top = (float) y, bottom = (float) (y + height);

        for (int i = 0; i <= 10; ++i)
        {
            const float at = bottom - (float) (height * i) / 10.0f, length = i % 5 == 0 ? 11.0f : 6.0f;
            g.setColour (ink.withAlpha (0.75f));
            g.fillRect (centre - 22.0f - length, at - 0.6f, length, 1.2f);
            g.fillRect (centre + 22.0f, at - 0.6f, length, 1.2f);
        }

        const juce::Rectangle<float> slot (centre - 3.5f, top - 9.0f, 7.0f, bottom - top + 18.0f);
        g.setColour (juce::Colours::white.withAlpha (0.45f));
        g.fillRoundedRectangle (slot.translated (0.0f, 1.0f), 3.5f);
        g.setColour (juce::Colour (0xff0d0f10));
        g.fillRoundedRectangle (slot, 3.5f);

        const auto cap = juce::Rectangle<float> (36.0f, 28.0f).withCentre ({ centre, position });
        g.setGradientFill ({ juce::Colours::black.withAlpha (0.45f), centre, position + 6.0f, juce::Colours::transparentBlack, centre, position + 26.0f, true });
        g.fillEllipse (cap.translated (0.0f, 4.0f).expanded (4.0f, 2.0f));
        juce::ColourGradient hollow (juce::Colour (0xff5b6266), 0.0f, cap.getY(), juce::Colour (0xff4a5054), 0.0f, cap.getBottom(), false);
        hollow.addColour (0.18, juce::Colour (0xff3a3f42));
        hollow.addColour (0.5, juce::Colour (0xff17191b));
        hollow.addColour (0.82, juce::Colour (0xff353a3d));
        g.setGradientFill (hollow);
        g.fillRoundedRectangle (cap, 3.0f);
        g.setColour (slider.isMouseOverOrDragging() ? juce::Colours::white : juce::Colour (0xffe4e7e8));
        g.fillRect (cap.withSizeKeepingCentre (cap.getWidth(), 2.4f));
    }
};

/** One hundred by fifty dots: above two waves of the sine, below its overtones. */
class Crystal final : public MeasuredDisplay
{
public:
    Crystal (juce::AudioProcessor& p, const juce::String& key)  : MeasuredDisplay (p, key, PluginMeasurement::Kind::waveform) {}

    static constexpr int columns = 100, rows = 50, dot = 4;

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.setGradientFill ({ juce::Colour (0xffb4bfc4), 0.0f, area.getY(), juce::Colour (0xff98a5ab), 0.0f, area.getBottom(), false });
        g.fillRect (area);

        for (int row = 0; row < rows; ++row)
            for (int column = 0; column < columns; ++column)
            {
                const juce::Rectangle<float> place ((float) (column * dot), (float) (row * dot), (float) dot - 0.7f, (float) dot - 0.7f);
                const bool isOn = dots[(size_t) (row * columns + column)];

                if (isOn)
                {
                    g.setColour (ink.withAlpha (0.18f)); // a crystal throws a shadow on the back
                    g.fillRect (place.translated (1.3f, 1.6f));
                }

                g.setColour (ink.withAlpha (isOn ? 0.9f : 0.045f));
                g.fillRect (place);
            }

        g.setGradientFill ({ juce::Colours::black.withAlpha (0.35f), 0.0f, 0.0f, juce::Colours::transparentBlack, 0.0f, 9.0f, false });
        g.fillRect (area.withHeight (9.0f));
    }

private:
    void set (int column, int row)
    {
        if (juce::isPositiveAndBelow (column, columns) && juce::isPositiveAndBelow (row, rows))
            dots[(size_t) (row * columns + column)] = true;
    }

    void curveChanged() override
    {
        dots.fill (false);

        if (curve.out.empty())
            return;

        float most = PluginMeasurement::wavePeak;

        for (const float value : curve.out)
            most = juce::jmax (most, std::abs (value));

        int last = -1;

        for (int column = 0; column < columns; ++column)
        {
            const float value = curve.out[(size_t) column * curve.out.size() / (size_t) columns];
            const int row = 16 - juce::roundToInt (value / most * 14.0f);

            for (int r = last < 0 ? row : juce::jmin (last, row); r <= (last < 0 ? row : juce::jmax (last, row)); ++r)
                set (column, r);

            last = row;

            if (column % 3 == 0)
                set (column, 16);

            set (column, 33); // the line below
        }

        for (int k = 0; k < (int) curve.harmonics.size(); ++k)
            for (int r = 0; r < juce::roundToInt (juce::jlimit (0.0f, 1.0f, 1.0f + curve.harmonics[(size_t) k] / 96.0f) * 13.0f); ++r)
                for (int c = 0; c < 3; ++c)
                    set (2 + k * 4 + c, rows - 2 - r);
    }

    std::array<bool, (size_t) (columns * rows)> dots {};
};

class SamplerFace final : public juce::AudioProcessorEditor
{
public:
    SamplerFace (juce::AudioProcessor& p, const juce::String& key)  : AudioProcessorEditor (p), crystal (p, key)
    {
        setLookAndFeel (&look);
        setOpaque (true);
        addAndMakeVisible (crystal);

        for (auto* parameter : p.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
            {
                auto& fader = faders.emplace_back (std::make_unique<FaceKnob> (*this, *ranged, faders.size() == 1 ? "Bits" : parameter->getName (32))); // up means more of them
                fader->slider.setSliderStyle (juce::Slider::LinearVertical);
            }

        setSize (780, 372);
    }

    ~SamplerFace() override     { setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override
    {
        if (housing.isNull())
            housing = drawHousing();

        g.drawImage (housing, getLocalBounds().toFloat());
    }

    void resized() override
    {
        crystal.setBounds (crystalArea.toNearestInt());

        for (int i = 0; i < (int) faders.size(); ++i)
            faders[(size_t) i]->setBounds ({ 466 + i * 98, 76, 94, 270 }, 30, 20);
    }

private:
    static juce::Image drawHousing()
    {
        juce::Image image (juce::Image::RGB, 780 * 2, 372 * 2, true, juce::SoftwareImageType());
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::scale (2.0f));
        const juce::Rectangle<float> all (780.0f, 372.0f);
        g.setGradientFill ({ juce::Colour (0xffc3c6c7), 0.0f, 0.0f, juce::Colour (0xffa3a8aa), 0.0f, all.getHeight(), false });
        g.fillAll();
        juce::Random random (9);

        for (int i = 0; i < 26000; ++i) // the texture of the plastic
        {
            g.setColour ((random.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (random.nextFloat() * 0.07f));
            g.fillRect (random.nextFloat() * all.getWidth(), random.nextFloat() * all.getHeight(), 1.0f, 1.0f);
        }

        // Head with the name
        g.setGradientFill ({ juce::Colour (0xff33393c), 0.0f, 0.0f, dark, 0.0f, 54.0f, false });
        g.fillRect (all.withHeight (54.0f));
        g.setColour (wine);
        g.fillRect (0.0f, 54.0f, all.getWidth(), 5.0f);
        g.setColour (juce::Colours::black.withAlpha (0.22f));
        g.fillRect (0.0f, 59.0f, all.getWidth(), 2.0f);
        const auto big = makeFont (33.0f, true);
        g.setColour (juce::Colour (0xffe9ebec));
        g.setFont (big);
        g.drawText ("Pockey2", juce::Rectangle<float> (26.0f, 9.0f, 200.0f, 36.0f), juce::Justification::centredLeft, false);
        g.setColour (juce::Colour (0xffb4bbbe));
        g.setFont (makeFont (16.0f));
        g.drawText ("12-Bit-Sampler-Simulation", juce::Rectangle<float> (26.0f + juce::GlyphArrangement::getStringWidth (big, "Pockey2") + 14.0f, 17.0f, 260.0f, 24.0f), juce::Justification::centredLeft, false);
        g.drawText ("Airwindows", juce::Rectangle<float> (554.0f, 17.0f, 200.0f, 24.0f), juce::Justification::centredRight, false);

        // The frame of the display, sunk into the case
        const auto frame = crystalArea.expanded (16.0f, 16.0f).withBottom (crystalArea.getBottom() + 30.0f);
        g.setColour (juce::Colours::white.withAlpha (0.55f));
        g.fillRoundedRectangle (frame.translated (0.0f, 1.5f), 8.0f);
        g.setGradientFill ({ juce::Colour (0xff131517), 0.0f, frame.getY(), juce::Colour (0xff2b3033), 0.0f, frame.getBottom(), false });
        g.fillRoundedRectangle (frame, 8.0f);
        g.setColour (juce::Colour (0xffb4bbbe));
        g.setFont (makeFont (14.0f));
        const auto caption = juce::Rectangle<float> (crystalArea.getX(), crystalArea.getBottom() + 5.0f, crystalArea.getWidth(), 20.0f);
        g.drawText ("Sinus, 110 Hz", caption, juce::Justification::centredLeft, false);
        g.drawText (juce::String::fromUTF8 ("unten: Obertöne 1 bis 24"), caption, juce::Justification::centredRight, false);
        return image;
    }

    static inline const juce::Rectangle<float> crystalArea { 42.0f, 94.0f, (float) (Crystal::columns * Crystal::dot), (float) (Crystal::rows * Crystal::dot) };

    SamplerLook look;
    Crystal crystal;
    std::vector<std::unique_ptr<FaceKnob>> faders;
    juce::Image housing;
};
}

juce::AudioProcessorEditor* makeSamplerFace (juce::AudioProcessor& processor, const juce::String& key)     { return new SamplerFace (processor, key); }
