// Reverb and delay for effect tracks.

#include <JuceHeader.h>
#include "BuiltInPlugins.h"

#include <array>
#include <cmath>
#include <vector>

namespace space
{
#include "space/Delay.h"
#include "space/Reverb.h"
}

namespace
{
juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }

/** One slider under the other, in the colours the program gives them. */
class SliderEditor final : public juce::AudioProcessorEditor
{
public:
    SliderEditor (juce::AudioProcessor& p, juce::AudioProcessorValueTreeState& state)  : AudioProcessorEditor (p)
    {
        for (auto* parameter : p.getParameters())
        {
            auto& row = rows.emplace_back (std::make_unique<Row>());
            auto* withID = dynamic_cast<juce::RangedAudioParameter*> (parameter);
            row->label.setText (parameter->getName (64), juce::dontSendNotification);
            addAndMakeVisible (row->label);

            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (parameter))
            {
                row->box = std::make_unique<juce::ComboBox>();
                row->box->addItemList (choice->choices, 1);
                addAndMakeVisible (*row->box);
                row->boxAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (state, withID->paramID, *row->box);
                continue;
            }

            row->slider.setSliderStyle (juce::Slider::LinearHorizontal);
            row->slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 86, 22);
            addAndMakeVisible (row->slider);
            row->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, withID->paramID, row->slider);
        }

        setSize (460, (int) rows.size() * 34 + 24);
    }

    void paint (juce::Graphics& g) override     { g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId)); }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);

        for (auto& row : rows)
        {
            auto line = area.removeFromTop (34).reduced (0, 4);
            row->label.setBounds (line.removeFromLeft (120));

            if (row->box != nullptr)
                row->box->setBounds (line.removeFromLeft (120));
            else
                row->slider.setBounds (line);
        }
    }

private:
    struct Row
    {
        juce::Label label;
        juce::Slider slider;
        std::unique_ptr<juce::ComboBox> box;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> boxAttachment;
    };

    std::vector<std::unique_ptr<Row>> rows;
};

/** What both have in common: everything but the sound. */
class SpaceEffect  : public juce::AudioProcessor
{
public:
    explicit SpaceEffect (juce::AudioProcessorValueTreeState::ParameterLayout layout)
        : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo())),
          state (*this, nullptr, "state", std::move (layout))
    {
    }

    using AudioProcessor::processBlock;

    void prepareToPlay (double rate, int longestBlock) override
    {
        dry.setSize (2, longestBlock);
        lowCutState = {};
        prepareSound (rate);
    }

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        const int numFrames = juce::jmin (audio.getNumSamples(), dry.getNumSamples());

        for (int c = 0; c < 2; ++c)
            dry.copyFrom (c, 0, audio, c, 0, numFrames);

        processSound (audio.getWritePointer (0), audio.getWritePointer (1), numFrames);

        // The original is in there at full level. On an effect track only the effect is wanted.
        const float original = value ("dry") * 0.01f;
        const float coefficient = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * value ("lowCut") / (float) getSampleRate());

        for (int c = 0; c < 2; ++c)
        {
            float* samples = audio.getWritePointer (c);
            const float* in = dry.getReadPointer (c);
            auto& low = lowCutState[(size_t) c];

            for (int i = 0; i < numFrames; ++i)
            {
                const float effect = samples[i] - in[i];
                low += coefficient * (effect - low);
                samples[i] = effect - low + original * in[i];
            }
        }
    }

    bool isBusesLayoutSupported (const BusesLayout& layout) const override
    {
        return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    void releaseResources() override                                {}
    juce::AudioProcessorEditor* createEditor() override             { return new SliderEditor (*this, state); }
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
        if (const auto xml = state.copyState().createXml())
            copyXmlToBinary (*xml, block);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (const auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName (state.state.getType()))
            state.replaceState (juce::ValueTree::fromXml (*xml));
    }

protected:
    virtual void prepareSound (double rate) = 0;
    virtual void processSound (float* left, float* right, int numFrames) = 0;

    float value (const char* id) const      { return state.getRawParameterValue (id)->load (std::memory_order_relaxed); }

    static std::unique_ptr<juce::AudioParameterFloat> makeParameter (const char* id, const char* name, float low, float high, float middle, float initially, const char* unit, int decimals = 0)
    {
        juce::NormalisableRange<float> range (low, high);
        range.setSkewForCentre (middle);
        return std::make_unique<juce::AudioParameterFloat> (juce::ParameterID (id, 1), utf8 (name), range, initially,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction ([unit, decimals] (float v, int)
            {
                return juce::String (v, decimals).replaceCharacter ('.', ',') + " " + unit;
            }).withValueFromStringFunction ([] (const juce::String& text) { return text.replaceCharacter (',', '.').getFloatValue(); }));
    }

    juce::AudioProcessorValueTreeState state;

private:
    juce::AudioBuffer<float> dry;
    std::array<float, 2> lowCutState {};
};

class Hall final : public SpaceEffect
{
public:
    Hall()  : SpaceEffect ({ makeParameter ("decay", "Länge", 0.2f, 10.0f, 2.0f, 1.8f, "s", 1),
                             makeParameter ("predelay", "Pre-Delay", 0.0f, 120.0f, 40.0f, 20.0f, "ms"),
                             makeParameter ("damp", "Dämpfung", 0.0f, 100.0f, 50.0f, 40.0f, "%"),
                             makeParameter ("width", "Breite", 0.0f, 100.0f, 50.0f, 100.0f, "%"),
                             makeParameter ("lowCut", "Hochpass", 20.0f, 1000.0f, 200.0f, 180.0f, "Hz"),
                             makeParameter ("dry", "Dry", 0.0f, 100.0f, 50.0f, 0.0f, "%") }) {}

    const juce::String getName() const override             { return "Hall"; }
    double getTailLengthSeconds() const override            { return (double) value ("decay") * 1.3; }

private:
    void prepareSound (double rate) override                { reverb.prepare (rate); }

    void processSound (float* left, float* right, int numFrames) override
    {
        reverb.process (left, right, numFrames, true, value ("decay"), 1.0f, value ("damp") * 0.01f, value ("predelay"), value ("width") * 0.01f, 0.7f);
    }

    space::FdnReverb reverb;
};

class Echo final : public SpaceEffect
{
public:
    Echo()  : SpaceEffect ({ std::make_unique<juce::AudioParameterChoice> (juce::ParameterID ("time", 1), "Zeit", getTimes(), 3),
                             makeParameter ("feedback", "Feedback", 0.0f, 90.0f, 45.0f, 35.0f, "%"),
                             makeParameter ("tone", "Höhen", 500.0f, 12000.0f, 3000.0f, 4500.0f, "Hz"),
                             makeParameter ("duck", "Ducking", 0.0f, 100.0f, 50.0f, 0.0f, "%"),
                             makeParameter ("lowCut", "Hochpass", 20.0f, 1000.0f, 200.0f, 180.0f, "Hz"),
                             makeParameter ("dry", "Dry", 0.0f, 100.0f, 50.0f, 0.0f, "%") }) {}

    const juce::String getName() const override             { return "Delay"; }
    double getTailLengthSeconds() const override            { return 8.0; }

private:
    static juce::StringArray getTimes()                     { return { "1/16", "1/8 T", "1/8", "1/8 P", "1/4", "1/4 P", "1/2" }; }

    void prepareSound (double rate) override                { delay.prepare (rate); }

    void processSound (float* left, float* right, int numFrames) override
    {
        if (auto* head = getPlayHead())
            if (const auto position = head->getPosition())
                bpm = position->getBpm().orFallback (bpm);

        static constexpr double beats[] { 0.25, 1.0 / 3.0, 0.5, 0.75, 1.0, 1.5, 2.0 };
        const double ms = beats[juce::jlimit (0, 6, (int) value ("time"))] * 60000.0 / juce::jmax (20.0, bpm);
        delay.process (left, right, numFrames, true, (float) juce::jmin (ms, 2990.0), value ("feedback") * 0.01f, 1.0f, value ("tone"), value ("duck") * 0.01f);
    }

    space::StereoDelay delay;
    double bpm = 120.0;
};
}

const std::vector<BuiltInPlugin>& getBuiltInPlugins()
{
    static const auto list = []
    {
        std::vector<BuiltInPlugin> made {
            { "vok4lz", "V0K4LZ", "Vocal-Kette", {}, false, createVok4lz },
            { "master", "Master Channel", "Mastering-Kette", {}, false, createMasterChannel },
            { "eq", "EQ", utf8 ("parametrisch, 6 Bänder, mit Analyzer"), {}, false, createEqualiser },
            { "compressor", "Kompressor", utf8 ("mit Sidechain-Eingang"), {}, false, createCompressor },
            { "limiter", "Limiter", utf8 ("True Peak, für den Master"), {}, false, createLimiter },
            { "hall", "Hall", utf8 ("algorithmisch"), {}, false, [] { return std::make_unique<Hall>(); } },
            { "delay", "Delay", utf8 ("temposynchron"), {}, false, [] { return std::make_unique<Echo>(); } } };
        made.push_back ({ "demon", utf8 ("Pitch & Formant"), utf8 ("Tonhöhe und Formanten unabhängig regelbar"), {}, false, createDemon });
        addAirwindows (made);
        addMda (made);

        // Two of them belong to the short selection. The keys stay, so older projects find them.
        for (auto& plugin : made)
        {
            if (plugin.key == "aw-Density3")
                plugin.name = utf8 ("Sättigung");
            else if (plugin.key == "aw-DeBess")
                plugin.name = "De-Esser";
            else
                continue;

            plugin.description = {};
            plugin.group = {};
        }

        return made;
    }();
    return list;
}

std::unique_ptr<juce::AudioProcessor> createBuiltInPlugin (const juce::String& key)
{
    for (const auto& plugin : getBuiltInPlugins())
        if (key == plugin.key)
            return plugin.create();

    return nullptr;
}
