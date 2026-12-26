// A choice of the free Airwindows effects by Chris Johnson (MIT licence, see airwindows/LICENSE.md).
// The sound code is unchanged, this file puts it into plugins for the DAW.

#include "BuiltInPlugins.h"
#include "PluginFace.h"

#if JUCE_MSVC
 #pragma warning (push, 0)
#elif JUCE_GCC || JUCE_CLANG
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wunused-parameter"
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wsuggest-override"
 #pragma GCC diagnostic ignored "-Woverloaded-virtual"
 #pragma GCC diagnostic ignored "-Wshadow"
#endif
#include "airwindows/effects/Galactic3.h"
#include "airwindows/effects/kCathedral5.h"
#include "airwindows/effects/CrunchCoat.h"
#include "airwindows/effects/ClearCoat.h"
#include "airwindows/effects/Chamber2.h"
#include "airwindows/effects/TapeDelay2.h"
#include "airwindows/effects/PitchDelay.h"
#include "airwindows/effects/StarChild2.h"
#include "airwindows/effects/Drive.h"
#include "airwindows/effects/Edge.h"
#include "airwindows/effects/GrindAmp.h"
#include "airwindows/effects/Fracture2.h"
#include "airwindows/effects/Mackity.h"
#include "airwindows/effects/Density3.h"
#include "airwindows/effects/Creature.h"
#include "airwindows/effects/Pockey2.h"
#include "airwindows/effects/DeRez3.h"
#include "airwindows/effects/BitGlitter.h"
#include "airwindows/effects/Deckwrecka.h"
#include "airwindows/effects/TapeDust.h"
#include "airwindows/effects/Flutter2.h"
#include "airwindows/effects/Vibrato.h"
#include "airwindows/effects/Pressure6.h"
#include "airwindows/effects/ButterComp2.h"
#include "airwindows/effects/Logical4.h"
#include "airwindows/effects/Gatelope.h"
#include "airwindows/effects/DeBess.h"
#include "airwindows/effects/BassKit.h"
#include "airwindows/effects/DubSub2.h"
#include "airwindows/effects/SubTight.h"
#include "airwindows/effects/SmoothEQ3.h"
#include "airwindows/effects/ToTape9.h"
#include "airwindows/effects/Wider.h"
#include "airwindows/effects/ClipOnly2.h"
#include "airwindows/effects/ADClip8.h"
#if JUCE_MSVC
 #pragma warning (pop)
#elif JUCE_GCC || JUCE_CLANG
 #pragma GCC diagnostic pop
#endif

namespace
{
juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }

juce::String toGerman (const juce::String& name)
{
    static const std::map<juce::String, const char*> words {
        { "Dry/Wet", "Mix" }, { "Wet", "Mix" }, { "Inv/Wet", "Mischung (-/+)" }, { "Output", "Ausgang" }, { "Out Level", "Ausgang" },
        { "Out Pad", "Ausgang" }, { "Input", "Eingang" }, { "In Trim", "Eingang" }, { "Trim", "Eingang" }, { "Gain", "Drive" },
        { "Drive", "Drive" }, { "Density", "Dichte" }, { "Highpass", "Hochpass" }, { "Highpas", "Hochpass" }, { "Lowpass", "Tiefpass" },
        { "Tone", "Klang" }, { "Regen", "Feedback" }, { "Feedbck", "Feedback" }, { "Time", "Zeit" }, { "Delay", "Zeit" },
        { "Freq", "Frequenz" }, { "Reso", "Resonanz" }, { "Pitch", "Tonhöhe" }, { "Note", "Halbtöne" }, { "Speed", "Tempo" }, { "Depth", "Tiefe" },
        { "Flutter", "Flutter" }, { "FlutSpd", "Flutter-Rate" }, { "Rate", "Abtastrate" }, { "Rez", "Bits" }, { "DeRez", "Bit-Reduktion" },
        { "Derez", "Bit-Reduktion" }, { "DeFreq", "Rate-Reduktion" }, { "Replace", "Replace" }, { "Brightns", "Helligkeit" },
        { "Detune", "Verstimmung" }, { "Bigness", "Größe" }, { "Positin", "Entfernung" }, { "EarlyRF", "Early Reflections" }, { "Thick", "Dichte" },
        { "Select", "Raum" }, { "Sustain", "Länge" }, { "Grain", "Körnung" }, { "Compres", "Kompression" }, { "Compress", "Kompression" },
        { "Ratio", "Ratio" }, { "Threshold", "Threshold" }, { "Thresh", "Threshold" }, { "MakeupGn", "Make-up" }, { "TrebSus", "Höhen-Sustain" },
        { "BassSus", "Bass-Sustain" }, { "AttackS", "Attack" }, { "Voicing", "Frequenz" }, { "BassOut", "Bass" }, { "SubOut", "Subbass" },
        { "HeadBmp", "Head Bump" }, { "HeadFrq", "Head-Bump-Frequenz" }, { "Steep", "Steilheit" }, { "Shape", "Form" }, { "Tilt", "Neigung" },
        { "Boost", "Boost" }, { "Ceiling", "Ceiling" }, { "Mode", "Modus" }, { "High", "Höhen" }, { "Mid", "Mitten" }, { "Width", "Breite" },
        { "Center", "Mitte" }, { "Intense", "Stärke" }, { "Sharp", "Schärfe" }, { "Sense", "Nur S-Laute" }, { "Wreck", "Wreck" }, { "Dust", "Dust" },
        { "Tighten", "Tighten" }, { "FMSpeed", "FM-Rate" }, { "FMDepth", "FM-Tiefe" }, { "Fractre", "Fracture" }, { "Glitter", "Glitter" } };

    const auto found = words.find (name);
    return found != words.end() ? utf8 (found->second) : name;
}

template <typename Effect>
class Airwindow final : public juce::AudioProcessor
{
public:
    Airwindow (juce::String n, int numParameters)
        : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo())),
          name (std::move (n)), shown (makeEffect (44100.0))
    {
        for (int i = 0; i < numParameters; ++i)
        {
            char text[256] {};
            shown->getParameterName (i, text);
            const float initially = shown->getParameter (i);
            plain.push_back (isPlain (i));
            shown->setParameter (i, initially);
            auto parameter = std::make_unique<juce::AudioParameterFloat> (juce::ParameterID ("p" + juce::String (i), 1), toGerman (juce::String (text).trim()),
                juce::NormalisableRange<float> (0.0f, 1.0f), initially,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction ([this, i] (float v, int) { return getText (i, v); })
                                                     .withValueFromStringFunction ([this, i] (const juce::String& entered) { return getValue (i, entered); }));
            values.push_back (parameter.get());
            addParameter (parameter.release());
        }

        used.assign (values.size(), -1.0f);
    }

    using AudioProcessor::processBlock;

    void prepareToPlay (double rate, int) override
    {
        effect = makeEffect (rate);
        std::fill (used.begin(), used.end(), -1.0f);
    }

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;

        for (size_t i = 0; i < values.size(); ++i)
            if (const float value = values[i]->get(); ! juce::exactlyEqual (value, used[i]))
                effect->setParameter ((int) i, used[i] = value);

        float* channels[] { audio.getWritePointer (0), audio.getWritePointer (1) };
        effect->processReplacing (channels, channels, audio.getNumSamples());
    }

    bool isBusesLayoutSupported (const BusesLayout& layout) const override
    {
        return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    const juce::String getName() const override                     { return name; }
    double getTailLengthSeconds() const override                    { return 6.0; }
    void releaseResources() override                                {}
    juce::AudioProcessorEditor* createEditor() override             { return makePluginFace (*this, "aw-" + name); }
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

        for (const auto* value : values)
            stream.writeFloat (value->get());
    }

    void setStateInformation (const void* data, int size) override
    {
        juce::MemoryInputStream stream (data, (size_t) size, false);

        for (auto* value : values)
            if (stream.getNumBytesRemaining() >= 4)
                *value = juce::jlimit (0.0f, 1.0f, stream.readFloat());
    }

private:
    static std::unique_ptr<Effect> makeEffect (double rate)
    {
        auto made = std::make_unique<Effect> (0);
        made->setSampleRate ((float) rate);
        return made;
    }

    /** Whether the effect shows nothing but the position of the knob. Then per cent say more. */
    bool isPlain (int index) const
    {
        for (const float value : { 0.25f, 0.75f })
        {
            char number[256] {}, unit[256] {};
            shown->setParameter (index, value);
            shown->getParameterDisplay (index, number);
            shown->getParameterLabel (index, unit);

            if (juce::String (unit).trim().isNotEmpty() || std::abs (juce::String (number).getFloatValue() - value) > 0.001f)
                return false;
        }

        return true;
    }

    // Message thread: the effect that plays is not touched for its texts.
    juce::String getText (int index, float value) const
    {
        if (plain[(size_t) index])
            return juce::String (value * 100.0f, 0) + " %";

        char number[256] {}, unit[256] {};
        shown->setParameter (index, value);
        shown->getParameterDisplay (index, number);
        shown->getParameterLabel (index, unit);
        auto text = juce::String (number).trim();

        if (text.containsChar ('.') && text.containsOnly ("-0123456789."))
            text = juce::String (text.getDoubleValue(), 2).replaceCharacter ('.', ',');

        return (text + " " + juce::String (unit).trim().replace ("hz", "Hz")).trim();
    }

    float getValue (int index, const juce::String& entered) const
    {
        const auto text = entered.replaceCharacter (',', '.').retainCharacters ("-0123456789.");
        float value = 0.0f;

        if (plain[(size_t) index])
            return juce::jlimit (0.0f, 1.0f, text.getFloatValue() * 0.01f);

        return shown->parameterTextToValue (index, text.toRawUTF8(), value) ? juce::jlimit (0.0f, 1.0f, value) : juce::jlimit (0.0f, 1.0f, text.getFloatValue());
    }

    const juce::String name;
    std::unique_ptr<Effect> shown, effect;
    std::vector<juce::AudioParameterFloat*> values;
    std::vector<float> used;
    std::vector<bool> plain;
};
}

void addAirwindows (std::vector<BuiltInPlugin>& list)
{
    auto add = [&list]<typename Effect> (const char* group, const char* name, const char* description, int numParameters)
    {
        list.push_back ({ "aw-" + juce::String (name), name, utf8 (description), group, false, [name, numParameters]
        {
            return std::unique_ptr<juce::AudioProcessor> (std::make_unique<Airwindow<Effect>> (name, numParameters));
        } });
    };

    add.operator()<airwinconsolidated::Galactic3::Galactic3> ("Hall und Delay", "Galactic3", "weiträumiger Ambient-Hall", 6);
    add.operator()<airwinconsolidated::kCathedral5::kCathedral5> ("Hall und Delay", "kCathedral5", "Kathedralenhall", 6);
    add.operator()<airwinconsolidated::CrunchCoat::CrunchCoat> ("Hall und Delay", "CrunchCoat", "Lo-Fi-Digitalhall", 4);
    add.operator()<airwinconsolidated::ClearCoat::ClearCoat> ("Hall und Delay", "ClearCoat", "Raumhall", 2);
    add.operator()<airwinconsolidated::Chamber2::Chamber2> ("Hall und Delay", "Chamber2", "Kammerhall", 4);
    add.operator()<airwinconsolidated::TapeDelay2::TapeDelay2> ("Hall und Delay", "TapeDelay2", "Tape-Delay", 6);
    add.operator()<airwinconsolidated::PitchDelay::PitchDelay> ("Hall und Delay", "PitchDelay", "Delay mit Pitch-Modulation", 6);
    add.operator()<airwinconsolidated::StarChild2::StarChild2> ("Hall und Delay", "StarChild2", "Vintage-Digitalhall", 3);
    add.operator()<airwinconsolidated::Drive::Drive> ("Distortion", "Drive", "Overdrive", 4);
    add.operator()<airwinconsolidated::Edge::Edge> ("Distortion", "Edge", "mehrstufige High-Gain-Distortion", 5);
    add.operator()<airwinconsolidated::GrindAmp::GrindAmp> ("Distortion", "GrindAmp", "High-Gain-Amp-Simulation", 4);
    add.operator()<airwinconsolidated::Fracture2::Fracture2> ("Distortion", "Fracture2", "Wavefolder", 5);
    add.operator()<airwinconsolidated::Mackity::Mackity> ("Distortion", "Mackity", "Konsolensättigung", 2);
    add.operator()<airwinconsolidated::Density3::Density3> ("Distortion", "Density3", "Sättigung", 4);
    add.operator()<airwinconsolidated::Creature::Creature> ("Distortion", "Creature", "Soft-Saturation", 3);
    add.operator()<airwinconsolidated::Pockey2::Pockey2> ("Lo-Fi", "Pockey2", "12-Bit-Sampler-Simulation", 3);
    add.operator()<airwinconsolidated::DeRez3::DeRez3> ("Lo-Fi", "DeRez3", "Bitcrusher", 3);
    add.operator()<airwinconsolidated::BitGlitter::BitGlitter> ("Lo-Fi", "BitGlitter", "Digital-Sampler-Simulation", 4);
    add.operator()<airwinconsolidated::Deckwrecka::Deckwrecka> ("Lo-Fi", "Deckwrecka", "Beat-Sättigung", 1);
    add.operator()<airwinconsolidated::TapeDust::TapeDust> ("Lo-Fi", "TapeDust", "Bandrauschen", 2);
    add.operator()<airwinconsolidated::Flutter2::Flutter2> ("Lo-Fi", "Flutter2", "Wow und Flutter", 3);
    add.operator()<airwinconsolidated::Vibrato::Vibrato> ("Lo-Fi", "Vibrato", "Vibrato mit FM", 5);
    add.operator()<airwinconsolidated::Pressure6::Pressure6> ("Dynamik", "Pressure6", "Kompressor", 2);
    add.operator()<airwinconsolidated::ButterComp2::ButterComp2> ("Dynamik", "ButterComp2", "Bus-Kompressor", 3);
    add.operator()<airwinconsolidated::Logical4::Logical4> ("Dynamik", "Logical4", "Summenkompressor", 5);
    add.operator()<airwinconsolidated::Gatelope::Gatelope> ("Dynamik", "Gatelope", "frequenzabhängiges Gate", 5);
    add.operator()<airwinconsolidated::DeBess::DeBess> ("Dynamik", "DeBess", "De-Esser", 5);
    add.operator()<airwinconsolidated::BassKit::BassKit> ("Bass", "BassKit", "Subbass-Generator", 4);
    add.operator()<airwinconsolidated::DubSub2::DubSub2> ("Bass", "DubSub2", "Bassanhebung mit Tape-Charakter", 3);
    add.operator()<airwinconsolidated::SubTight::SubTight> ("Bass", "SubTight", "Subbass-Kontrolle", 2);
    add.operator()<airwinconsolidated::SmoothEQ3::SmoothEQ3> ("Klang und Mastering", "SmoothEQ3", "3-Band-EQ", 3);
    add.operator()<airwinconsolidated::ToTape9::ToTape9> ("Klang und Mastering", "ToTape9", "Tape-Simulation", 9);
    add.operator()<airwinconsolidated::Wider::Wider> ("Klang und Mastering", "Wider", "Stereobreite", 3);
    add.operator()<airwinconsolidated::ClipOnly2::ClipOnly2> ("Klang und Mastering", "ClipOnly2", "Clipper ohne Parameter", 0);
    add.operator()<airwinconsolidated::ADClip8::ADClip8> ("Klang und Mastering", "ADClip8", "Clipper und Loudness-Maximizer", 3);
}
