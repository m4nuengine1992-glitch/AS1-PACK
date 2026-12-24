// Turns loud passages down. With a side chain, another track decides when: the kick pushes the 808 out of the way.

#include "BuiltInPlugins.h"
#include "PlainEditor.h"

#include <array>
#include <atomic>
#include <cmath>

namespace
{
juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }

class Compressor final : public juce::AudioProcessor
{
public:
    Compressor()
        : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo())
                                           .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)
                                           .withOutput ("Out", juce::AudioChannelSet::stereo()))
    {
        const auto add = [this] (const char* id, const char* name, float low, float high, float middle, float initially, std::function<juce::String (float)> toText)
        {
            juce::NormalisableRange<float> range (low, high);
            range.setSkewForCentre (middle);
            auto* parameter = new juce::AudioParameterFloat (juce::ParameterID (id, 1), utf8 (name), range, initially,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction ([toText] (float v, int) { return toText (v).replaceCharacter ('.', ','); })
                                                     .withValueFromStringFunction ([] (const juce::String& text) { return text.replaceCharacter (',', '.').getFloatValue(); }));
            addParameter (parameter);
            return parameter;
        };
        threshold = add ("threshold", "Schwelle", -60.0f, 0.0f, -24.0f, -24.0f, [] (float v) { return juce::String (v, 1) + " dB"; });
        ratio     = add ("ratio", "Verhältnis", 1.0f, 20.0f, 4.0f, 4.0f, [] (float v) { return juce::String (v, 1) + " : 1"; });
        attack    = add ("attack", "Attack", 0.1f, 100.0f, 8.0f, 3.0f, [] (float v) { return juce::String (v, 1) + " ms"; });
        release   = add ("release", "Release", 10.0f, 1000.0f, 150.0f, 120.0f, [] (float v) { return juce::String (v, 0) + " ms"; });
        listen    = add ("listen", "Hört nur unter", 60.0f, 20000.0f, 1000.0f, 20000.0f, [] (float v) { return v > 19900.0f ? juce::String ("alles") : juce::String (v, 0) + " Hz"; });
        makeup    = add ("makeup", "Aufholen", 0.0f, 24.0f, 8.0f, 0.0f, [] (float v) { return juce::String (v, 1) + " dB"; });
    }

    /** dB it takes away right now, the most since the last call. */
    float readReduction() noexcept                                  { return shown.exchange (0.0f); }

    void prepareToPlay (double, int) override
    {
        filters = {};
        reduction = 0.0f;
    }

    using AudioProcessor::processBlock;

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        const float rate = (float) getSampleRate(), pi = juce::MathConstants<float>::pi;
        const int numFrames = audio.getNumSamples();
        const auto* side = getBus (true, 1);
        const int first = side != nullptr && side->isEnabled() ? getChannelIndexInProcessBlockBuffer (true, 1, 0) : 0;
        const int second = first == 0 ? 1 : first + juce::jmax (0, side->getNumberOfChannels() - 1);
        const float* const heard[] { audio.getReadPointer (first), audio.getReadPointer (second) };

        const auto toStep = [&] (float ms) { return 1.0f - std::exp (-1000.0f / (juce::jmax (0.05f, ms) * rate)); };
        const float down = toStep (attack->get()), up = toStep (release->get());
        const float start = threshold->get(), slope = 1.0f - 1.0f / ratio->get(), gain = makeup->get();
        const bool filtered = listen->get() < 19900.0f;

        // Two poles, no peak
        const float g = std::tan (pi * juce::jmin (listen->get(), rate * 0.45f) / rate), k = 1.41421356f, a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        float most = 0.0f;

        for (int i = 0; i < numFrames; ++i)
        {
            float level = 0.0f;

            for (size_t c = 0; c < 2; ++c)
            {
                float sample = heard[c][i];
                auto& f = filters[c];
                const float v3 = sample - f[1], v1 = a1 * f[0] + a2 * v3, v2 = f[1] + a2 * f[0] + a3 * v3;
                f[0] = 2.0f * v1 - f[0];
                f[1] = 2.0f * v2 - f[1];

                if (filtered)
                    sample = v2;

                level = juce::jmax (level, std::abs (sample));
            }

            // How far over, with a soft bend 6 dB wide
            const float over = juce::Decibels::gainToDecibels (level, -120.0f) - start;
            const float wanted = slope * (over <= -3.0f ? 0.0f : over >= 3.0f ? over : (over + 3.0f) * (over + 3.0f) / 12.0f);
            reduction += (wanted > reduction ? down : up) * (wanted - reduction);
            most = juce::jmax (most, reduction);
            const float factor = juce::Decibels::decibelsToGain (gain - reduction, -200.0f);

            for (int c = 0; c < 2; ++c)
                audio.getWritePointer (c)[i] *= factor;
        }

        if (most > shown.load (std::memory_order_relaxed))
            shown.store (most, std::memory_order_relaxed);
    }

    bool isBusesLayoutSupported (const BusesLayout& layout) const override
    {
        const auto stereo = juce::AudioChannelSet::stereo();
        const auto side = layout.getChannelSet (true, 1);
        return layout.getMainInputChannelSet() == stereo && layout.getMainOutputChannelSet() == stereo && (side.isDisabled() || side == stereo || side == juce::AudioChannelSet::mono());
    }

    const juce::String getName() const override                     { return "Kompressor"; }
    void releaseResources() override                                {}
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                                 { return true; }
    bool acceptsMidi() const override                               { return false; }
    bool producesMidi() const override                              { return false; }
    double getTailLengthSeconds() const override                    { return 0.0; }
    int getNumPrograms() override                                   { return 1; }
    int getCurrentProgram() override                                { return 0; }
    void setCurrentProgram (int) override                           {}
    const juce::String getProgramName (int) override                { return {}; }
    void changeProgramName (int, const juce::String&) override      {}

    void getStateInformation (juce::MemoryBlock& block) override
    {
        juce::XmlElement xml ("KOMPRESSOR");

        for (const auto* p : getAll())
            xml.setAttribute (p->paramID, p->get());

        copyXmlToBinary (xml, block);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (const auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName ("KOMPRESSOR"))
            for (auto* p : getAll())
                *p = (float) xml->getDoubleAttribute (p->paramID, p->get());
    }

private:
    std::array<juce::AudioParameterFloat*, 6> getAll() const        { return { threshold, ratio, attack, release, listen, makeup }; }

    juce::AudioParameterFloat *threshold, *ratio, *attack, *release, *listen, *makeup;
    std::array<std::array<float, 2>, 2> filters {};
    float reduction = 0.0f;
    std::atomic<float> shown { 0.0f };
};

/** The sliders, and below them how much is taken away. */
class CompressorEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CompressorEditor (Compressor& p)  : AudioProcessorEditor (p), compressor (p), sliders (p, "Kompressor", "auch mit Sidechain")
    {
        addAndMakeVisible (sliders);
        setSize (sliders.getWidth(), sliders.getHeight() + 34);
        startTimerHz (30);
    }

    void resized() override             { sliders.setTopLeftPosition (0, 0); }

    void paint (juce::Graphics& g) override
    {
        auto& look = getLookAndFeel();
        g.fillAll (look.findColour (juce::ResizableWindow::backgroundColourId));
        auto area = getLocalBounds().removeFromBottom (34).reduced (12, 0).withTrimmedBottom (12);
        g.setColour (look.findColour (juce::Label::textColourId));
        g.setFont (juce::FontOptions (15.0f));
        g.drawText (utf8 ("Drückt weg"), area.removeFromLeft (124).withTrimmedLeft (5), juce::Justification::centredLeft);
        g.drawText (juce::String (level, 1).replaceCharacter ('.', ',') + " dB", area.removeFromRight (82), juce::Justification::centredRight);
        const auto bar = area.withSizeKeepingCentre (area.getWidth() - 12, 6).toFloat();
        g.setColour (look.findColour (juce::Slider::backgroundColourId));
        g.fillRect (bar);
        g.setColour (look.findColour (juce::Slider::thumbColourId));
        g.fillRect (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, level / 24.0f)));
    }

private:
    void timerCallback() override
    {
        level = juce::jmax (compressor.readReduction(), level * 0.85f);
        repaint (getLocalBounds().removeFromBottom (34));
    }

    Compressor& compressor;
    PlainEditor sliders;
    float level = 0.0f;
};

juce::AudioProcessorEditor* Compressor::createEditor()      { return new CompressorEditor (*this); }
}

std::unique_ptr<juce::AudioProcessor> createCompressor()    { return std::make_unique<Compressor>(); }
