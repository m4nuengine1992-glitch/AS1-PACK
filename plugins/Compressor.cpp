// Turns loud passages down. With a side chain, another track decides when: the kick pushes the 808 out of the way.
// Two of a kind: the smooth one is in the menu, the plain one stays as it was for older projects.

#include "BuiltInPlugins.h"
#include "PluginFace.h"

#include <array>
#include <atomic>
#include <cmath>

namespace
{
juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }

class Compressor final : public juce::AudioProcessor
{
public:
    explicit Compressor (bool smooth)
        : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo())
                                           .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)
                                           .withOutput ("Out", juce::AudioChannelSet::stereo())), isSmooth (smooth)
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
        threshold = add ("threshold", "Threshold", -60.0f, 0.0f, -24.0f, -24.0f, [] (float v) { return juce::String (v, 1) + " dB"; });
        ratio     = add ("ratio", "Ratio", 1.0f, 20.0f, 4.0f, isSmooth ? 3.0f : 4.0f, [] (float v) { return juce::String (v, 1) + " : 1"; });
        attack    = add ("attack", "Attack", isSmooth ? 1.0f : 0.1f, 100.0f, isSmooth ? 15.0f : 8.0f, isSmooth ? 15.0f : 3.0f, [] (float v) { return juce::String (v, 1) + " ms"; });
        release   = add ("release", "Release", 10.0f, 1000.0f, 150.0f, 120.0f, [] (float v) { return juce::String (v, 0) + " ms"; });
        listen    = add ("listen", "SC-Tiefpass", 60.0f, 20000.0f, 1000.0f, 20000.0f, [] (float v) { return v > 19900.0f ? juce::String ("alles") : juce::String (v, 0) + " Hz"; });
        makeup    = add ("makeup", "Make-up", 0.0f, 24.0f, 8.0f, 0.0f, [] (float v) { return juce::String (v, 1) + " dB"; });
    }

    /** dB it takes away right now, the most since the last call. */
    float readReduction() noexcept                                  { return shown.exchange (0.0f); }

    void prepareToPlay (double, int) override
    {
        filters = {};
        reduction = memory = power = 0.0f;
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

        // Smooth: it hears the mean power and bends over 18 dB. What was held down for long comes back slowly, a short peak soon.
        const float listening = toStep (juce::jlimit (2.0f, 20.0f, attack->get())), knee = isSmooth ? 18.0f : 6.0f;
        const float remember = toStep (400.0f), forget = toStep (release->get() * 6.0f);

        // Fast log2/exp2 constants for per-sample dB conversion (20 / log2(10) and log2(10) / 20).
        constexpr float kLog2ToDb = 6.020599913f;
        constexpr float kDbToLog2 = 0.166096405f;
        const float minLevel = 1.0e-6f; // -120 dB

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

            if (isSmooth)
            {
                power += listening * (level * level - power);
                level = std::sqrt (2.0f * power); // a sine counts with its peak
            }

            // How far over, with a soft bend
            const float levelDb = level > minLevel ? kLog2ToDb * std::log2 (level) : -120.0f;
            const float over = levelDb - start;
            const float wanted = slope * (over <= -0.5f * knee ? 0.0f : over >= 0.5f * knee ? over : juce::square (over + 0.5f * knee) / (2.0f * knee));
            reduction += (wanted > reduction ? down : up) * (wanted - reduction);
            memory += (wanted > memory ? remember : forget) * (wanted - memory);
            const float taken = isSmooth ? juce::jmax (reduction, 0.75f * memory) : reduction;
            most = juce::jmax (most, taken);
            const float totalDb = gain - taken;
            const float factor = totalDb > -200.0f ? std::exp2 (totalDb * kDbToLog2) : 0.0f;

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

    const juce::String getName() const override                     { return isSmooth ? "Smooth Comp" : "Kompressor"; }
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

    const bool isSmooth;
    juce::AudioParameterFloat *threshold, *ratio, *attack, *release, *listen, *makeup;
    std::array<std::array<float, 2>, 2> filters {};
    float reduction = 0.0f, memory = 0.0f, power = 0.0f;
    std::atomic<float> shown { 0.0f };
};

juce::AudioProcessorEditor* Compressor::createEditor()      { return makeCompressorFace (*this, isSmooth ? "smooth" : "compressor", [this] { return readReduction(); }); }
}

std::unique_ptr<juce::AudioProcessor> createCompressor()    { return std::make_unique<Compressor> (false); }
std::unique_ptr<juce::AudioProcessor> createSmoothComp()    { return std::make_unique<Compressor> (true); }
