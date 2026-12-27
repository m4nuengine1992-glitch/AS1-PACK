#pragma once

#include <array>
#include <vector>

// The ten factory presets. Everything a preset does not name is common() or the parameter default.
// Tuned on a dry, boomy rap vocal at about -21 LUFS with peaks near 0 dBFS, levelled to about -14 LUFS at the output.
// A much quieter or louder recording needs INPUT moved first, or the thresholds and the drive miss their target.
namespace FactoryPresets
{
struct Value { const char* id; float value; };
struct Preset { const char* name; const char* category; std::vector<Value> values; };

inline const std::vector<Value>& common()
{
    static const std::vector<Value> values {
        { "gateOn", 1.0f }, { "gateThreshold", -33.0f }, { "gateAttack", 2.0f }, { "gateHold", 90.0f },
        { "gateRelease", 160.0f }, { "gateRange", -14.0f }, { "gateHysteresis", 5.0f }, { "gateScFreq", 120.0f },
        { "gateKnee", 4.0f }, { "compThreshold", -24.0f }, { "compRatio", 4.0f }, { "compAttack", 6.0f },
        { "compRelease", 90.0f }, { "compKnee", 6.0f }, { "compScFreq", 110.0f }, { "compMakeup", 8.0f },
        { "deEssOn", 1.0f }, { "deEssFreq", 5800.0f }, { "deEssThreshold", -20.0f }, { "deEssRange", 9.0f },
        { "deEssAmount", 65.0f }, { "deEssAttack", 0.8f }, { "deEssRelease", 45.0f }, { "satType", 1.0f },
        { "satTone", 2500.0f }, { "clipMaxReduction", 2.0f },
    };
    return values;
}

// The position is the preset id minus one. Sessions and favorites store that id, so keep the order.
inline const std::array<Preset, 10>& all()
{
    static const std::array<Preset, 10> presets { {
        { "Dicke Eier", "Lead", {
            { "eq1Type", 3.0f }, { "eq1Freq", 95.0f }, { "eq1Q", 0.8f }, { "eq2Freq", 260.0f }, { "eq2Gain", -5.0f },
            { "eq2Q", 0.8f }, { "eq3Freq", 1300.0f }, { "eq3Gain", 5.5f }, { "eq3Q", 0.7f }, { "eq4Freq", 3200.0f },
            { "eq4Gain", 2.0f }, { "eq4Q", 1.0f }, { "eq5Freq", 5200.0f }, { "eq5Gain", -1.0f }, { "eq5Q", 2.0f },
            { "eq6Type", 2.0f }, { "eq6Freq", 9500.0f }, { "eq6Gain", 5.5f }, { "eq6Q", 0.7f }, { "satType", 1.0f },
            { "satDrive", 8.0f }, { "satMix", 55.0f }, { "compMakeup", 16.0f } } },
        { "Stahlbeton", "Lead", {
            { "eq1Type", 3.0f }, { "eq1Freq", 105.0f }, { "eq1Q", 0.8f }, { "eq2Freq", 250.0f }, { "eq2Gain", -6.0f },
            { "eq2Q", 0.8f }, { "eq3Freq", 1500.0f }, { "eq3Gain", 6.5f }, { "eq3Q", 0.7f }, { "eq4Freq", 2800.0f },
            { "eq4Gain", 2.5f }, { "eq4Q", 1.0f }, { "eq5Freq", 5200.0f }, { "eq5Gain", -1.5f }, { "eq5Q", 2.0f },
            { "eq6Type", 2.0f }, { "eq6Freq", 9000.0f }, { "eq6Gain", 4.5f }, { "eq6Q", 0.7f },
            { "compThreshold", -26.0f }, { "compRatio", 6.0f }, { "compAttack", 3.0f }, { "compRelease", 70.0f },
            { "compMakeup", 18.5f }, { "satType", 2.0f }, { "satDrive", 6.0f }, { "satMix", 50.0f } } },
        { "Frontal", "Lead", {
            { "eq1Type", 3.0f }, { "eq1Freq", 110.0f }, { "eq1Q", 0.75f }, { "eq2Freq", 300.0f }, { "eq2Gain", -5.5f },
            { "eq2Q", 0.8f }, { "eq3Freq", 1100.0f }, { "eq3Gain", 5.5f }, { "eq3Q", 0.8f }, { "eq4Freq", 2400.0f },
            { "eq4Gain", 4.0f }, { "eq4Q", 0.9f }, { "eq5Freq", 5200.0f }, { "eq5Gain", -1.0f }, { "eq5Q", 2.0f },
            { "eq6Type", 2.0f }, { "eq6Freq", 9500.0f }, { "eq6Gain", 5.0f }, { "eq6Q", 0.7f },
            { "compThreshold", -23.0f }, { "compRatio", 5.0f }, { "compAttack", 12.0f }, { "compRelease", 60.0f },
            { "compTransient", 60.0f }, { "compMakeup", 14.0f }, { "satType", 5.0f }, { "satDrive", 9.0f },
            { "satMix", 60.0f } } },
        { "Bunker", "Lead", {
            { "eq1Type", 3.0f }, { "eq1Freq", 70.0f }, { "eq1Q", 0.9f }, { "eq2Freq", 190.0f }, { "eq2Gain", 2.0f },
            { "eq2Q", 0.9f }, { "eq3Freq", 420.0f }, { "eq3Gain", -5.0f }, { "eq3Q", 0.9f }, { "eq4Freq", 1500.0f },
            { "eq4Gain", 6.0f }, { "eq4Q", 0.7f }, { "eq5Freq", 3600.0f }, { "eq5Gain", 2.0f }, { "eq5Q", 1.0f },
            { "eq6Type", 2.0f }, { "eq6Freq", 9000.0f }, { "eq6Gain", 1.0f }, { "eq6Q", 0.7f }, { "compAttack", 10.0f },
            { "compRelease", 140.0f }, { "satType", 0.0f }, { "satDrive", 9.0f }, { "satMix", 70.0f },
            { "reverbOn", 1.0f }, { "reverbMix", 8.0f }, { "reverbDecay", 0.7f }, { "reverbDamp", 70.0f },
            { "reverbPredelay", 8.0f }, { "reverbWidth", 80.0f }, { "compMakeup", 14.5f } } },
        { "Breitseite", "Hook", {
            { "eq1Type", 3.0f }, { "eq1Freq", 120.0f }, { "eq1Q", 0.75f }, { "eq2Freq", 260.0f }, { "eq2Gain", -6.0f },
            { "eq2Q", 0.8f }, { "eq3Freq", 1300.0f }, { "eq3Gain", 5.5f }, { "eq3Q", 0.7f }, { "eq4Freq", 3400.0f },
            { "eq4Gain", 2.5f }, { "eq4Q", 1.0f }, { "eq5Freq", 5400.0f }, { "eq5Gain", -1.0f }, { "eq5Q", 2.0f },
            { "eq6Type", 2.0f }, { "eq6Freq", 9500.0f }, { "eq6Gain", 6.5f }, { "eq6Q", 0.7f }, { "satType", 4.0f },
            { "satDrive", 6.0f }, { "satMix", 45.0f }, { "imageWidth", 160.0f }, { "imageBass", 100.0f },
            { "imageFreq", 200.0f }, { "reverbOn", 1.0f }, { "reverbMix", 20.0f }, { "reverbDecay", 1.6f },
            { "reverbPredelay", 28.0f }, { "reverbWidth", 100.0f }, { "reverbDamp", 45.0f }, { "delayOn", 1.0f },
            { "delaySync", 1.0f }, { "delayNote", 3.0f }, { "delayFeedback", 22.0f }, { "delayMix", 14.0f },
            { "delayTone", 4000.0f }, { "delayDuck", 70.0f }, { "compMakeup", 16.0f } } },
        { "Flutlicht", "Hook", {
            { "eq1Type", 3.0f }, { "eq1Freq", 125.0f }, { "eq1Q", 0.75f }, { "eq2Freq", 270.0f }, { "eq2Gain", -6.5f },
            { "eq2Q", 0.8f }, { "eq3Freq", 1500.0f }, { "eq3Gain", 5.0f }, { "eq3Q", 0.7f }, { "eq4Freq", 3600.0f },
            { "eq4Gain", 3.0f }, { "eq4Q", 0.9f }, { "eq5Freq", 5600.0f }, { "eq5Gain", -1.0f }, { "eq5Q", 2.0f },
            { "eq6Type", 2.0f }, { "eq6Freq", 9000.0f }, { "eq6Gain", 9.0f }, { "eq6Q", 0.7f },
            { "compThreshold", -25.0f }, { "compAttack", 8.0f }, { "deEssThreshold", -18.0f }, { "deEssRange", 10.0f },
            { "deEssAmount", 60.0f }, { "satType", 7.0f }, { "satDrive", 7.0f }, { "satMix", 45.0f },
            { "satTone", 3500.0f }, { "reverbOn", 1.0f }, { "reverbMix", 14.0f }, { "reverbDecay", 1.9f },
            { "reverbPredelay", 35.0f }, { "reverbWidth", 100.0f }, { "reverbDamp", 25.0f }, { "compMakeup", 16.5f } } },
        { "Nachbrenner", "Hook", {
            { "eq1Type", 3.0f }, { "eq1Freq", 120.0f }, { "eq1Q", 0.75f }, { "eq2Freq", 260.0f }, { "eq2Gain", -5.5f },
            { "eq2Q", 0.8f }, { "eq3Freq", 1400.0f }, { "eq3Gain", 6.0f }, { "eq3Q", 0.7f }, { "eq4Freq", 3000.0f },
            { "eq4Gain", 3.0f }, { "eq4Q", 1.0f }, { "eq5Freq", 5400.0f }, { "eq5Gain", -1.0f }, { "eq5Q", 2.0f },
            { "eq6Type", 2.0f }, { "eq6Freq", 9500.0f }, { "eq6Gain", 5.5f }, { "eq6Q", 0.7f }, { "satType", 1.0f },
            { "satDrive", 9.0f }, { "satMix", 60.0f }, { "delayOn", 1.0f }, { "delaySync", 1.0f }, { "delayNote", 4.0f },
            { "delayFeedback", 45.0f }, { "delayMix", 30.0f }, { "delayTone", 2800.0f }, { "delayDuck", 80.0f },
            { "reverbOn", 1.0f }, { "reverbMix", 10.0f }, { "reverbDecay", 1.2f }, { "reverbWidth", 100.0f },
            { "imageWidth", 140.0f }, { "compMakeup", 16.0f } } },
        { "Abriss", "Brutal", {
            { "eq1Type", 3.0f }, { "eq1Freq", 110.0f }, { "eq1Q", 0.8f }, { "eq2Freq", 270.0f }, { "eq2Gain", -6.0f },
            { "eq2Q", 0.8f }, { "eq3Freq", 1200.0f }, { "eq3Gain", 7.0f }, { "eq3Q", 0.7f }, { "eq4Freq", 2700.0f },
            { "eq4Gain", 4.0f }, { "eq4Q", 0.9f }, { "eq5Freq", 5200.0f }, { "eq5Gain", -2.0f }, { "eq5Q", 2.0f },
            { "eq6Type", 2.0f }, { "eq6Freq", 9000.0f }, { "eq6Gain", 4.5f }, { "eq6Q", 0.7f },
            { "compThreshold", -28.0f }, { "compRatio", 10.0f }, { "compAttack", 1.5f }, { "compRelease", 50.0f },
            { "compMakeup", 21.0f }, { "deEssRange", 12.0f }, { "satType", 6.0f }, { "satDrive", 11.0f },
            { "satMix", 65.0f } } },
        { "Starkstrom", "Brutal", {
            { "eq1Type", 3.0f }, { "eq1Freq", 130.0f }, { "eq1Q", 0.8f }, { "eq2Freq", 300.0f }, { "eq2Gain", -7.0f },
            { "eq2Q", 0.8f }, { "eq3Freq", 1500.0f }, { "eq3Gain", 8.0f }, { "eq3Q", 0.7f }, { "eq4Freq", 3500.0f },
            { "eq4Gain", 3.0f }, { "eq4Q", 1.0f }, { "eq5Freq", 5200.0f }, { "eq5Gain", -3.0f }, { "eq5Q", 1.8f },
            { "eq6Type", 4.0f }, { "eq6Freq", 11000.0f }, { "eq6Gain", 0.0f }, { "eq6Q", 0.7f },
            { "compThreshold", -28.0f }, { "compRatio", 12.0f }, { "compAttack", 1.0f }, { "compRelease", 45.0f },
            { "compMakeup", 21.0f }, { "deEssRange", 14.0f }, { "deEssAmount", 80.0f }, { "satType", 2.0f },
            { "satDrive", 12.0f }, { "satMix", 90.0f } } },
        { "Megafon", "Brutal", {
            { "eq1Type", 3.0f }, { "eq1Freq", 480.0f }, { "eq1Q", 1.1f }, { "eq2Freq", 500.0f }, { "eq2Gain", -6.0f },
            { "eq2Q", 0.8f }, { "eq3Freq", 1500.0f }, { "eq3Gain", 9.0f }, { "eq3Q", 0.7f }, { "eq4Freq", 2600.0f },
            { "eq4Gain", 5.0f }, { "eq4Q", 1.0f }, { "eq5Freq", 5500.0f }, { "eq5Gain", -8.0f }, { "eq5Q", 1.2f },
            { "eq6Type", 4.0f }, { "eq6Freq", 4200.0f }, { "eq6Gain", 0.0f }, { "eq6Q", 0.9f },
            { "compThreshold", -32.0f }, { "compRatio", 12.0f }, { "compAttack", 1.0f }, { "compRelease", 45.0f },
            { "compMakeup", 24.0f }, { "deEssOn", 0.0f }, { "satType", 6.0f }, { "satDrive", 12.0f },
            { "satMix", 85.0f }, { "gateRange", -24.0f } } },
    } };
    return presets;
}
}
