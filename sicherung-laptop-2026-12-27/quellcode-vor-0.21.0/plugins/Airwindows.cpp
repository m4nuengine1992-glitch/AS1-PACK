// A choice of the free Airwindows effects by Chris Johnson (MIT licence, see airwindows/LICENSE.md).
// The sound code is unchanged, this file puts it into plugins for the DAW.

#include "BuiltInPlugins.h"
#include "PlainEditor.h"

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
        { "Dry/Wet", "Mischung" }, { "Wet", "Mischung" }, { "Inv/Wet", "Mischung (-/+)" }, { "Output", "Ausgang" }, { "Out Level", "Ausgang" },
        { "Out Pad", "Ausgang" }, { "Input", "Eingang" }, { "In Trim", "Eingang" }, { "Trim", "Eingang" }, { "Gain", "Verzerrung" },
        { "Drive", "Verzerrung" }, { "Density", "Dichte" }, { "Highpass", "Bässe weg" }, { "Highpas", "Bässe weg" }, { "Lowpass", "Höhen weg" },
        { "Tone", "Klang" }, { "Regen", "Wiederholung" }, { "Feedbck", "Rückkopplung" }, { "Time", "Zeit" }, { "Delay", "Zeit" },
        { "Freq", "Frequenz" }, { "Reso", "Resonanz" }, { "Pitch", "Tonhöhe" }, { "Note", "Halbtöne" }, { "Speed", "Tempo" }, { "Depth", "Tiefe" },
        { "Flutter", "Eiern" }, { "FlutSpd", "Eiern Tempo" }, { "Rate", "Abtastrate" }, { "Rez", "Bits" }, { "DeRez", "Auflösung runter" },
        { "Derez", "Auflösung runter" }, { "DeFreq", "Rate runter" }, { "Replace", "Nachschub" }, { "Brightns", "Helligkeit" },
        { "Detune", "Verstimmung" }, { "Bigness", "Größe" }, { "Positin", "Entfernung" }, { "EarlyRF", "Erste Echos" }, { "Thick", "Dichte" },
        { "Select", "Raum" }, { "Sustain", "Länge" }, { "Grain", "Körnung" }, { "Compres", "Kompression" }, { "Compress", "Kompression" },
        { "Ratio", "Verhältnis" }, { "Threshold", "Schwelle" }, { "Thresh", "Schwelle" }, { "MakeupGn", "Aufholen" }, { "TrebSus", "Höhen halten" },
        { "BassSus", "Bässe halten" }, { "AttackS", "Einsatz" }, { "Voicing", "Frequenz" }, { "BassOut", "Bass" }, { "SubOut", "Subbass" },
        { "HeadBmp", "Bandbass" }, { "HeadFrq", "Bandbass Frequenz" }, { "Steep", "Steilheit" }, { "Shape", "Form" }, { "Tilt", "Neigung" },
        { "Boost", "Anheben" }, { "Ceiling", "Obergrenze" }, { "Mode", "Art" }, { "High", "Höhen" }, { "Mid", "Mitten" }, { "Width", "Breite" },
        { "Center", "Mitte" }, { "Intense", "Stärke" }, { "Sharp", "Schärfe" }, { "Sense", "Nur S hören" }, { "Wreck", "Kaputt" }, { "Dust", "Staub" },
        { "Tighten", "Straffen" }, { "FMSpeed", "FM Tempo" }, { "FMDepth", "FM Tiefe" }, { "Fractre", "Brechen" }, { "Glitter", "Knirschen" } };

    const auto found = words.find (name);
    return found != words.end() ? utf8 (found->second) : name;
}

template <typename Effect>
class Airwindow final : public juce::AudioProcessor
{
public:
    Airwindow (juce::String n, juce::String d, int numParameters)
        : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo())),
          name (std::move (n)), description (std::move (d)), shown (makeEffect (44100.0))
    {
        for (int i = 0; i < numParameters; ++i)
        {
            char text[256] {};
            shown->getParameterName (i, text);
            const float initially = shown->getParameter (i);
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
    juce::AudioProcessorEditor* createEditor() override             { return new PlainEditor (*this, description, "Airwindows"); }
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

    // Message thread: the effect that plays is not touched for its texts.
    juce::String getText (int index, float value) const
    {
        char number[256] {}, unit[256] {};
        shown->setParameter (index, value);
        shown->getParameterDisplay (index, number);
        shown->getParameterLabel (index, unit);
        auto text = juce::String (number).trim();

        if (text.containsChar ('.') && text.containsOnly ("-0123456789."))
            text = juce::String (text.getDoubleValue(), 2).replaceCharacter ('.', ',');

        return (text + " " + juce::String (unit).trim()).trim();
    }

    float getValue (int index, const juce::String& entered) const
    {
        const auto text = entered.replaceCharacter (',', '.').retainCharacters ("-0123456789.");
        float value = 0.0f;
        return shown->parameterTextToValue (index, text.toRawUTF8(), value) ? juce::jlimit (0.0f, 1.0f, value) : juce::jlimit (0.0f, 1.0f, text.getFloatValue());
    }

    const juce::String name, description;
    std::unique_ptr<Effect> shown, effect;
    std::vector<juce::AudioParameterFloat*> values;
    std::vector<float> used;
};
}

void addAirwindows (std::vector<BuiltInPlugin>& list)
{
    auto add = [&list]<typename Effect> (const char* group, const char* name, const char* description, int numParameters)
    {
        list.push_back ({ "aw-" + juce::String (name), name, utf8 (description), group, false, [name, description, numParameters]
        {
            return std::unique_ptr<juce::AudioProcessor> (std::make_unique<Airwindow<Effect>> (name, utf8 (description), numParameters));
        } });
    };

    add.operator()<airwinconsolidated::Galactic3::Galactic3> ("Hall und Echo", "Galactic3", "riesige düstere Fläche", 6);
    add.operator()<airwinconsolidated::kCathedral5::kCathedral5> ("Hall und Echo", "kCathedral5", "Kathedrale", 6);
    add.operator()<airwinconsolidated::CrunchCoat::CrunchCoat> ("Hall und Echo", "CrunchCoat", "kaputter Digitalhall", 4);
    add.operator()<airwinconsolidated::ClearCoat::ClearCoat> ("Hall und Echo", "ClearCoat", "heller Raum", 2);
    add.operator()<airwinconsolidated::Chamber2::Chamber2> ("Hall und Echo", "Chamber2", "Kammer mit Störungen", 4);
    add.operator()<airwinconsolidated::TapeDelay2::TapeDelay2> ("Hall und Echo", "TapeDelay2", "Bandecho", 6);
    add.operator()<airwinconsolidated::PitchDelay::PitchDelay> ("Hall und Echo", "PitchDelay", "Echo, das die Tonhöhe zieht", 6);
    add.operator()<airwinconsolidated::StarChild2::StarChild2> ("Hall und Echo", "StarChild2", "schräger alter Digitalhall", 3);
    add.operator()<airwinconsolidated::Drive::Drive> ("Verzerrer", "Drive", "wütend", 4);
    add.operator()<airwinconsolidated::Edge::Edge> ("Verzerrer", "Edge", "sieben Stufen, brutal", 5);
    add.operator()<airwinconsolidated::GrindAmp::GrindAmp> ("Verzerrer", "GrindAmp", "harter Gitarrenamp", 4);
    add.operator()<airwinconsolidated::Fracture2::Fracture2> ("Verzerrer", "Fracture2", "zerlegt den Klang", 5);
    add.operator()<airwinconsolidated::Mackity::Mackity> ("Verzerrer", "Mackity", "altes Mischpult übersteuert", 2);
    add.operator()<airwinconsolidated::Density3::Density3> ("Verzerrer", "Density3", "macht dicht und fett", 4);
    add.operator()<airwinconsolidated::Creature::Creature> ("Verzerrer", "Creature", "weiche Sättigung", 3);
    add.operator()<airwinconsolidated::Pockey2::Pockey2> ("Lo-Fi", "Pockey2", "alter Sampler", 3);
    add.operator()<airwinconsolidated::DeRez3::DeRez3> ("Lo-Fi", "DeRez3", "Bits und Rate runter", 3);
    add.operator()<airwinconsolidated::BitGlitter::BitGlitter> ("Lo-Fi", "BitGlitter", "knirschender Sampler", 4);
    add.operator()<airwinconsolidated::Deckwrecka::Deckwrecka> ("Lo-Fi", "Deckwrecka", "macht Beats dick und dreckig", 1);
    add.operator()<airwinconsolidated::TapeDust::TapeDust> ("Lo-Fi", "TapeDust", "Bandrauschen am Klang", 2);
    add.operator()<airwinconsolidated::Flutter2::Flutter2> ("Lo-Fi", "Flutter2", "eiernde Kassette", 3);
    add.operator()<airwinconsolidated::Vibrato::Vibrato> ("Lo-Fi", "Vibrato", "Leiern bis Alarm", 5);
    add.operator()<airwinconsolidated::Pressure6::Pressure6> ("Dynamik", "Pressure6", "Kompressor, packt zu", 2);
    add.operator()<airwinconsolidated::ButterComp2::ButterComp2> ("Dynamik", "ButterComp2", "weicher Kompressor", 3);
    add.operator()<airwinconsolidated::Logical4::Logical4> ("Dynamik", "Logical4", "Kompressor für Summen", 5);
    add.operator()<airwinconsolidated::Gatelope::Gatelope> ("Dynamik", "Gatelope", "Gate für Bässe und Höhen getrennt", 5);
    add.operator()<airwinconsolidated::DeBess::DeBess> ("Dynamik", "DeBess", "zähmt S-Laute", 5);
    add.operator()<airwinconsolidated::BassKit::BassKit> ("Bass", "BassKit", "Subbass dazu", 4);
    add.operator()<airwinconsolidated::DubSub2::DubSub2> ("Bass", "DubSub2", "Bandbass, breit", 3);
    add.operator()<airwinconsolidated::SubTight::SubTight> ("Bass", "SubTight", "strafft den Tiefbass", 2);
    add.operator()<airwinconsolidated::SmoothEQ3::SmoothEQ3> ("Klang und Summe", "SmoothEQ3", "EQ mit drei Reglern", 3);
    add.operator()<airwinconsolidated::ToTape9::ToTape9> ("Klang und Summe", "ToTape9", "Bandmaschine", 9);
    add.operator()<airwinconsolidated::Wider::Wider> ("Klang und Summe", "Wider", "Breite und Mitte", 3);
    add.operator()<airwinconsolidated::ClipOnly2::ClipOnly2> ("Klang und Summe", "ClipOnly2", "Schutz vor Übersteuern, ohne Regler", 0);
    add.operator()<airwinconsolidated::ADClip8::ADClip8> ("Klang und Summe", "ADClip8", "laut machen", 3);
}
