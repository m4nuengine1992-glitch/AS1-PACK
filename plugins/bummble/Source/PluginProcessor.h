#pragma once

#include <JuceHeader.h>
#include "SignalChain.h"
#include <atomic>

class BummbleGAudioProcessor final : public juce::AudioProcessor {
public:
    BummbleGAudioProcessor();
    ~BummbleGAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState parameters;
    // Positive dB, the most since the last call: a mean would hide what happens to the peaks.
    float readReductionDb() noexcept { return reductionDb_.exchange(0.0f, std::memory_order_relaxed); }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    static constexpr int oversamplingFactor = 4;
    void processChunk(float* left, float* right, int samples);
    void updateTargets() noexcept;

    bummble::ChannelChain chainL_, chainR_;
    juce::dsp::Oversampling<float> oversampling_ {
        2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true };
    juce::AudioBuffer<float> work_;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> bypassDelay_ { 1024 };
    juce::SmoothedValue<float> inputGain_, outputGain_, mix_, threshold_, ratio_, allButtons_;
    std::atomic<float> reductionDb_ { 0.0f };
    int maxBlock_ = 0;
    double oversampledRate_ = 192000.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BummbleGAudioProcessor)
};
