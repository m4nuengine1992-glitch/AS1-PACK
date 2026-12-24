// A choice of the free mda plugins by Paul Kellett, JUCE version by M.I. Hollemans (MIT licence, see mda/LICENSE.txt).
// Their source is unchanged. Each one gets a namespace, because they use the same names.

#include <JuceHeader.h>
#include "BuiltInPlugins.h"
#include "PlainEditor.h"

#if JUCE_MSVC
 #pragma warning (disable: 4244 4267 4305 4456 4457 4458 4838)
#elif JUCE_GCC || JUCE_CLANG
 #pragma GCC diagnostic ignored "-Wall"
 #pragma GCC diagnostic ignored "-Wextra"
 #pragma GCC diagnostic ignored "-Wshadow"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wfloat-equal"
 #pragma GCC diagnostic ignored "-Wunused-parameter"
 #pragma GCC diagnostic ignored "-Woverloaded-virtual"
 #pragma GCC diagnostic ignored "-Wsuggest-override"
 #pragma GCC diagnostic ignored "-Wmissing-field-initializers"
 #pragma GCC diagnostic ignored "-Wzero-as-null-pointer-constant"
#endif

#define JucePlugin_Name "JX10"
namespace mdaJX10
{
#include "mda/JX10/PluginProcessor.cpp"
}
#undef JucePlugin_Name

#define JucePlugin_Name "DX10"
namespace mdaDX10
{
#include "mda/DX10/PluginProcessor.cpp"
}
#undef JucePlugin_Name

#define JucePlugin_Name "E-Piano"
namespace mdaEPiano
{
#include "mda/EPiano/PluginProcessor.cpp"
}
#undef JucePlugin_Name

#define JucePlugin_Name "Klavier"
namespace mdaPiano
{
#include "mda/Piano/PluginProcessor.cpp"
}
#undef JucePlugin_Name

#define JucePlugin_Name "SubSynth"
namespace mdaSubSynth
{
#include "mda/SubSynth/PluginProcessor.cpp"
}
#undef JucePlugin_Name

#define JucePlugin_Name "Shepard"
namespace mdaShepard
{
#include "mda/Shepard/PluginProcessor.cpp"
}
#undef JucePlugin_Name

namespace
{
/** Adds a window in the look of the DAW and remembers which preset was chosen. */
template <typename Original>
class Mda final : public Original
{
public:
    explicit Mda (juce::String d)  : description (std::move (d)) {}

    juce::AudioProcessorEditor* createEditor() override     { return new PlainEditor (*this, description, "mda"); }

    void getStateInformation (juce::MemoryBlock& block) override
    {
        juce::MemoryBlock settings;
        Original::getStateInformation (settings);
        juce::MemoryOutputStream stream (block, false);
        stream.writeInt (this->getCurrentProgram());
        stream << settings;
    }

    void setStateInformation (const void* data, int size) override
    {
        if (size < 4)
            return;

        if (const int program = juce::MemoryInputStream (data, (size_t) size, false).readInt(); this->getNumPrograms() > 1 && juce::isPositiveAndBelow (program, this->getNumPrograms()))
            this->setCurrentProgram (program);

        Original::setStateInformation (static_cast<const char*> (data) + 4, size - 4);
    }

private:
    const juce::String description;
};
}

void addMda (std::vector<BuiltInPlugin>& list)
{
    auto add = [&list]<typename Original> (const char* key, const char* name, const char* description, const char* group, bool isInstrument)
    {
        list.push_back ({ key, name, juce::String::fromUTF8 (description), group, isInstrument, [description]
        {
            return std::unique_ptr<juce::AudioProcessor> (std::make_unique<Mda<Original>> (juce::String::fromUTF8 (description)));
        } });
    };

    add.operator()<mdaJX10::JX10AudioProcessor> ("mda-JX10", "JX10", "fetter Analogsynth, viele Presets", "", true);
    add.operator()<mdaDX10::DX10AudioProcessor> ("mda-DX10", "DX10", "FM-Synth: Glocken, kalte Bässe", "", true);
    add.operator()<mdaEPiano::MDAEPianoAudioProcessor> ("mda-EPiano", "E-Piano", "warm und glockig", "", true);
    add.operator()<mdaPiano::MDAPianoAudioProcessor> ("mda-Piano", "Klavier", "Flügel", "", true);
    add.operator()<mdaSubSynth::MDASubSynthAudioProcessor> ("mda-SubSynth", "SubSynth", "baut Subbass aus dem Signal", "Bass", false);
    add.operator()<mdaShepard::MDAShepardAudioProcessor> ("mda-Shepard", "Shepard", "Ton, der endlos steigt oder fällt", "Klang und Summe", false);
}
