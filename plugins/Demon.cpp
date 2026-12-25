// Voice changer: pitch and voice colour apart from each other. The sound comes from Signalsmith Stretch
// (MIT licence, see signalsmith/LICENSE.txt).

#include "BuiltInPlugins.h"
#include "PlainEditor.h"

#if JUCE_MSVC
 #pragma warning (push, 0)
#elif JUCE_GCC || JUCE_CLANG
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wall"
 #pragma GCC diagnostic ignored "-Wextra"
 #pragma GCC diagnostic ignored "-Wshadow"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wfloat-equal"
#endif
#include "signalsmith/signalsmith-stretch.h"
#if JUCE_MSVC
 #pragma warning (pop)
#elif JUCE_GCC || JUCE_CLANG
 #pragma GCC diagnostic pop
#endif

namespace
{
juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }

class Demon final : public juce::AudioProcessor
{
public:
    Demon()  : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo()))
    {
        addParameter (pitch = make ("pitch", "Tonhöhe", -24.0f, 24.0f, -5.0f, " Halbtöne", 1));
        addParameter (colour = make ("colour", "Formant", -12.0f, 12.0f, -3.0f, " Halbtöne", 1));
        addParameter (mix = make ("mix", "Mix", 0.0f, 100.0f, 100.0f, " %", 0));
        setLatencySamples (getDelay (44100.0));
    }

    using AudioProcessor::processBlock;

    void prepareToPlay (double rate, int longestBlock) override
    {
        stretch = std::make_unique<Stretch> (1); // the same every time
        stretch->presetDefault (2, (float) rate, true);
        stretch->setFormantBase (150.0f / (float) rate);
        const int delay = stretch->inputLatency() + stretch->outputLatency();
        setLatencySamples (delay);
        dry.setSize (2, delay + longestBlock);
        dry.clear();
        wet.setSize (2, longestBlock);
        position = 0;
        smoothedMix = mix->get() * 0.01f;
    }

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        const int numFrames = juce::jmin (audio.getNumSamples(), wet.getNumSamples()), length = dry.getNumSamples(), delay = getLatencySamples();
        stretch->setTransposeSemitones (pitch->get());
        stretch->setFormantSemitones (colour->get(), true);
        float* const* in = audio.getArrayOfWritePointers();
        float* const* out = wet.getArrayOfWritePointers();
        stretch->process (in, numFrames, out, numFrames);
        const float target = mix->get() * 0.01f;

        for (int i = 0; i < numFrames; ++i)
        {
            smoothedMix += (target - smoothedMix) * 0.002f;
            const int from = (position + length - delay) % length;

            for (int c = 0; c < 2; ++c)
            {
                dry.setSample (c, position, in[c][i]);
                in[c][i] = dry.getSample (c, from) * (1.0f - smoothedMix) + out[c][i] * smoothedMix;
            }

            position = (position + 1) % length;
        }
    }

    bool isBusesLayoutSupported (const BusesLayout& layout) const override
    {
        return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    const juce::String getName() const override                     { return utf8 ("Pitch & Formant"); }
    double getTailLengthSeconds() const override                    { return 0.3; }
    void releaseResources() override                                {}
    juce::AudioProcessorEditor* createEditor() override             { return new PlainEditor (*this, utf8 ("Tonhöhe und Formanten unabhängig regelbar"), "Signalsmith Stretch"); }
    bool hasEditor() const override                                 { return true; }
    bool acceptsMidi() const override                               { return false; }
    bool producesMidi() const override                              { return false; }
    int getNumPrograms() override                                   { return 1; }
    int getCurrentProgram() override                                { return 0; }
    void setCurrentProgram (int) override                           {}
    const juce::String getProgramName (int) override                { return {}; }
    void changeProgramName (int, const juce::String&) override      {}

    void getStateInformation (juce::MemoryBlock& block) override
    {
        juce::MemoryOutputStream stream (block, false);

        for (auto* value : { pitch, colour, mix })
            stream.writeFloat (value->get());
    }

    void setStateInformation (const void* data, int size) override
    {
        juce::MemoryInputStream stream (data, (size_t) size, false);

        for (auto* value : { pitch, colour, mix })
            if (stream.getNumBytesRemaining() >= 4)
                *value = value->range.snapToLegalValue (stream.readFloat());
    }

private:
    using Stretch = signalsmith::stretch::SignalsmithStretch<float>;

    static int getDelay (double rate)
    {
        Stretch probe (1);
        probe.presetDefault (2, (float) rate, true);
        return probe.inputLatency() + probe.outputLatency();
    }

    static juce::AudioParameterFloat* make (const char* id, const char* name, float low, float high, float initially, const char* unit, int decimals)
    {
        return new juce::AudioParameterFloat (juce::ParameterID (id, 1), utf8 (name), juce::NormalisableRange<float> (low, high), initially,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction ([unit, decimals] (float v, int)
            {
                return juce::String (v, decimals).replaceCharacter ('.', ',') + utf8 (unit);
            }).withValueFromStringFunction ([] (const juce::String& text) { return text.replaceCharacter (',', '.').getFloatValue(); }));
    }

    juce::AudioParameterFloat *pitch, *colour, *mix;
    std::unique_ptr<Stretch> stretch;
    juce::AudioBuffer<float> dry, wet;
    int position = 0;
    float smoothedMix = 1.0f;
};
}

std::unique_ptr<juce::AudioProcessor> createDemon()     { return std::make_unique<Demon>(); }
