#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PreampDSP.h"

class UsbMicPreampAudioProcessor : public juce::AudioProcessor
{
public:
    UsbMicPreampAudioProcessor();
    ~UsbMicPreampAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    const PreampDSP& getDSP() const noexcept { return preampDSP; }

    void applyPreset (int index);
    void startAutoSet() noexcept;
    bool checkAndApplyAutoSet (juce::String& statusOut);

    static juce::StringArray getPresetNames();
    static juce::StringArray getMicTypeNames();
    static juce::StringArray getPreampModelNames();

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    void setParamValue (const juce::String& id, float plainValue);

    juce::AudioProcessorValueTreeState apvts;
    PreampDSP preampDSP;
    int currentProgramIndex = 0;

    std::atomic<float>* micTypeParam     = nullptr;
    std::atomic<float>* preampModelParam = nullptr;
    std::atomic<float>* inputGainParam   = nullptr;
    std::atomic<float>* hpfFreqParam     = nullptr;
    std::atomic<float>* deNoiseParam     = nullptr;
    std::atomic<float>* gateThreshParam  = nullptr;
    std::atomic<float>* plosiveParam     = nullptr;
    std::atomic<float>* bodyParam        = nullptr;
    std::atomic<float>* boxCutParam      = nullptr;
    std::atomic<float>* presenceParam    = nullptr;
    std::atomic<float>* compParam        = nullptr;
    std::atomic<float>* deEssParam       = nullptr;
    std::atomic<float>* warmthParam      = nullptr;
    std::atomic<float>* shineParam       = nullptr;
    std::atomic<float>* outputGainParam  = nullptr;
    std::atomic<float>* phaseParam       = nullptr;
    std::atomic<float>* monoParam        = nullptr;
    std::atomic<float>* limiterParam     = nullptr;
    std::atomic<float>* bypassParam      = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UsbMicPreampAudioProcessor)
};
