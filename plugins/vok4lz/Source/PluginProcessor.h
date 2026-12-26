#pragma once

#include <JuceHeader.h>
#include <array>
#include <unordered_map>
#include "EqResponse.h"
#include "dsp/Gate.h"
#include "dsp/DeEsser.h"
#include "dsp/Space.h"
#include "dsp/SvfEq.h"

class M4NUVOK4LZAudioProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    M4NUVOK4LZAudioProcessor();
    ~M4NUVOK4LZAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void timerCallback() override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override
    {
        const bool reverbOn = parameters.getRawParameterValue("reverbOn") != nullptr
            && parameters.getRawParameterValue("reverbOn")->load() > 0.5f;
        const bool delayOn = parameters.getRawParameterValue("delayOn") != nullptr
            && parameters.getRawParameterValue("delayOn")->load() > 0.5f;
        if (! reverbOn && ! delayOn)
            return 0.25;
        const float decay = parameters.getRawParameterValue("reverbDecay") != nullptr
            ? parameters.getRawParameterValue("reverbDecay")->load() : 1.4f;
        return juce::jmax(reverbOn ? juce::jmax(0.4, 1.2 * (double) decay) : 0.0, delayOn ? 3.0 : 0.0);
    }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    void switchCompareSlot(int slot);
    int getCompareSlot() const noexcept { return compareSlot; }
    void capturePresetOrigin();
    float presetOriginValue(const juce::String& id) const;
    void restorePresetOrigin(const juce::String& id);
    juce::File userPresetDirectory() const;
    juce::StringArray listUserPresets() const;
    bool saveUserPreset(const juce::String& name);
    bool loadUserPreset(const juce::String& name);
    bool deleteUserPreset(const juce::String& name);
    // "F11".."F20" for factory presets, "U:<file name>" for user presets, empty when none is selected.
    juce::String getCurrentPresetKey() const;
    void setCurrentPresetKey(const juce::String& key);

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState parameters;
    std::atomic<float> matchGainDb { 0.0f };
    std::atomic<bool> editorOpen { false };
    std::array<std::atomic<float>, 2> inputPeakDb { -60.0f, -60.0f };
    std::array<std::atomic<float>, 2> outputPeakDb { -60.0f, -60.0f };
    std::array<std::atomic<float>, 2> inputRmsDb { -60.0f, -60.0f };
    std::array<std::atomic<float>, 2> outputRmsDb { -60.0f, -60.0f };
    std::atomic<float> reductionDb { 0.0f };
    std::array<std::atomic<float>, 2> limiterReductionDb { 0.0f, 0.0f };
    std::atomic<float> clipReductionDb { 0.0f };
    std::atomic<float> satActivity { 0.0f };
    std::atomic<float> clipActivity { 0.0f };
    std::atomic<float> imageActivity { 0.0f };
    std::atomic<float> gateGain { 1.0f };
    std::atomic<float> deEssReductionDb { 0.0f };
    std::atomic<bool> outputClipped { false };
    std::atomic<bool> inputClipped { false };
    std::atomic<float> inputCorrelation { 0.0f };
    std::atomic<float> outputCorrelation { 0.0f };
    static constexpr int stereoScopeSize = 384;
    std::array<std::atomic<float>, stereoScopeSize> stereoScopeLeft {};
    std::array<std::atomic<float>, stereoScopeSize> stereoScopeRight {};
    std::atomic<int> stereoScopeWrite { 0 };
    std::atomic<int> stereoScopeFilled { 0 };
    std::atomic<float> outputMidLevel { 0.0f };
    std::atomic<float> outputSideLevel { 0.0f };
    std::atomic<float> inputTruePeakDb { -60.0f };
    std::atomic<float> outputTruePeakDb { -60.0f };
    std::atomic<float> inputLufsM { -70.0f }, inputLufsS { -70.0f }, inputLufsI { -70.0f };
    std::atomic<float> outputLufsM { -70.0f }, outputLufsS { -70.0f }, outputLufsI { -70.0f };
    static constexpr int spectrumBandCount = 1536;
    std::array<std::atomic<float>, spectrumBandCount> spectrumDb {};
    std::array<std::atomic<float>, spectrumBandCount> outputSpectrumDb {};
    std::atomic<int> analyzerWindow { 8192 };
    std::atomic<float> analyzerSmooth { 0.45f };
    void setAnalyzerWindow(int samples) noexcept;
    void updateSpectrum() noexcept;

    // One time slice of the voice display. input is a linear peak, high and low are the furthest samples after the compressor,
    // power is their mean square. Gains are the lowest gain inside the slice.
    struct VoiceSlice
    {
        float input = 0.0f, high = 0.0f, low = 0.0f, power = 0.0f;
        float gateGain = 1.0f, compGain = 1.0f, deEssDb = 0.0f;
        float hiss = 0.0f; // Power above 5 kHz, tells sibilants from voiced sound.
    };
    static constexpr double voiceSliceSeconds = 0.003;
    // Message thread only. Hands over the slices measured since the last call.
    template <typename Callback>
    void readVoiceSlices(Callback&& callback)
    {
        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        voiceFifo.prepareToRead(voiceFifo.getNumReady(), start1, size1, start2, size2);
        for (int i = 0; i < size1; ++i)
            callback(voiceSlices[(size_t) (start1 + i)]);
        for (int i = 0; i < size2; ++i)
            callback(voiceSlices[(size_t) (start2 + i)]);
        voiceFifo.finishedRead(size1 + size2);
    }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    using ControlSmoother = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>;

    std::array<SvfEq::Band, 6> eqBands;
    std::array<std::atomic<float>*, 6> eqBandOn {};
    std::array<std::atomic<float>*, 6> eqBandMode {};
    std::array<std::atomic<float>*, 6> eqBandType {};
    std::array<std::atomic<float>*, 6> eqBandFreq {};
    std::array<std::atomic<float>*, 6> eqBandGain {};
    std::array<std::atomic<float>*, 6> eqBandQ {};
    struct SidechainHighpass
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float z1[2] {}, z2[2] {};
        float process(float input, int channel) noexcept
        {
            const float output = b0 * input + z1[channel];
            z1[channel] = b1 * input - a1 * output + z2[channel];
            z2[channel] = b2 * input - a2 * output;
            return output;
        }
        void reset() noexcept
        {
            z1[0] = z1[1] = z2[0] = z2[1] = 0.0f;
        }
    };
    SidechainHighpass compSidechain;
    float compSidechainHz = -1.0f;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    std::unique_ptr<juce::dsp::Oversampling<float>> clipOversampling;
    std::unique_ptr<juce::dsp::Oversampling<float>> truePeakOversampling;
    std::unique_ptr<juce::dsp::Oversampling<float>> truePeakInputMeterOversampling;
    std::unique_ptr<juce::dsp::Oversampling<float>> truePeakOutputMeterOversampling;
    juce::AudioBuffer<float> truePeakScratch;
    juce::AudioBuffer<float> inputMeterBuffer;
    std::array<juce::dsp::IIR::Filter<float>, 2> kShelfIn, kHighpassIn, kShelfOut, kHighpassOut;
    std::vector<float> inputLoudnessRing, outputLoudnessRing;
    static constexpr int maxIntegratedHops = 72000;
    // Mean-square energy of each 400 ms block (100 ms hop), not LUFS, so gating needs no pow() per hop.
    std::array<float, maxIntegratedHops> inputIntegratedHops {};
    std::array<float, maxIntegratedHops> outputIntegratedHops {};
    int integratedHopWrite = 0, integratedHopFilled = 0;
    int loudnessWrite = 0, loudnessFilled = 0, integratedHopCount = 0, loudnessPublishCounter = 0;
    int momentarySamples = 0, shortSamples = 0, hopSamples = 0, hopCounter = 0;
    double inputMomentarySum = 0.0, inputShortSum = 0.0, outputMomentarySum = 0.0, outputShortSum = 0.0;
    double inputHopEnergy = 0.0, outputHopEnergy = 0.0;
    static constexpr int truePeakLookahead = 128;
    // Shorter than the lookahead by more than the delay of the true-peak detector.
    static constexpr int truePeakRamp = 112;
    std::array<float, truePeakRamp> truePeakGainRing {};
    double truePeakGainSum = (double) truePeakRamp;
    int truePeakGainWrite = 0;
    std::array<std::array<float, truePeakLookahead>, 2> truePeakDelay {};
    std::array<float, truePeakLookahead> truePeakWindow {};
    int truePeakDelayWrite = 0;
    float truePeakGain = 1.0f;
    float measureTruePeak(juce::dsp::Oversampling<float>& meter, const juce::AudioBuffer<float>& buffer, int channels, int samples);
    void pushLoudness(float leftIn, float rightIn, float leftOut, float rightOut) noexcept;
    float integratedLufs(const std::array<float, maxIntegratedHops>& hops, int count) const noexcept;
    float applyTruePeakLimit(juce::AudioBuffer<float>& buffer, int channels, int samples, float ceiling, bool limit, float releaseMs) noexcept;
    void applyMonitor(juce::AudioBuffer<float>& buffer, int channels, int samples) noexcept;
    void updateCompSidechain(float frequencyHz) noexcept;
    void resetOutputAnalysis() noexcept;
    int lastMonitorMode = -1;
    ControlSmoother compThresholdSmoother, compAttackSmoother, compReleaseSmoother, compRatioSmoother;
    ControlSmoother compKneeSmoother, compMakeupSmoother, chainMixSmoother;
    ControlSmoother deEssAttackSmoother, deEssReleaseSmoother;
    ControlSmoother satDriveSmoother, satToneSmoother, satMixSmoother;
    ControlSmoother inputGainSmoother, inputGainRightSmoother, outputLevelSmoother, outputGainRightSmoother;
    ControlSmoother limiterCeilingSmoother, limiterAttackSmoother, limiterReleaseSmoother, limiterLinkSmoother;
    ControlSmoother imageWidthSmoother, imageBassSmoother, imageFreqSmoother, imageBalanceSmoother;
    ControlSmoother gateThresholdSmoother, gateAttackSmoother, gateHoldSmoother, gateReleaseSmoother;
    ControlSmoother gateRangeSmoother, gateHysteresisSmoother, gateScSmoother, gateLookaheadSmoother, gateKneeSmoother;
    ControlSmoother deEssFreqSmoother, deEssThresholdSmoother;
    ControlSmoother deEssRangeSmoother, deEssAmountSmoother, deEssHighSmoother;
    Gate gate;
    DeEsser deEsser;
    Space space;
    float clipPeakEnv = 0.0f;
    int clipHoldSamples = 0;
    float clipSustain = 0.0f;
    float clipBodyPower = 0.0f;
    float clipCeiling = 8.0f;
    float clipBlockReduction = 0.0f;
    juce::Random ditherRandom;
    float ditherError[2] {};
    float ditherErrorPrev[2] {};
    void applyDither(juce::AudioBuffer<float>& buffer, int channels, int samples) noexcept;
    std::unordered_map<juce::String, float> presetOrigin;
    void applyStateWithDefaults(juce::ValueTree state);
    int limiterDelaySamples(float lookaheadMs) const noexcept;
    int oversamplingDelaySamples() const noexcept;
    int limiterAlignmentSamples(int delaySamples) const noexcept;
    void resetTruePeakGain() noexcept;
    int chainLatencySamples(float lookaheadMs) const noexcept;
    void resetClipState() noexcept;
    void clearProcessingState() noexcept;
    void processClipper(juce::dsp::AudioBlock<float>& highRateBlock, int channels, float ceilingDb,
        float maxReductionDb, bool clipOn) noexcept;
    float imageBassLow = 0.0f;
    float imageBassLowL = 0.0f, imageBassLowR = 0.0f;
    float imageBassB0 = 1.0f, imageBassB1 = 0.0f, imageBassB2 = 0.0f, imageBassA1 = 0.0f, imageBassA2 = 0.0f;
    float imageBassZ1[2] {}, imageBassZ2[2] {};
    float imageBassHz = -1.0f;
    void updateImageBassFilter(float frequencyHz, float sampleRate) noexcept;
    float processImageBass(float input) noexcept;
    juce::dsp::FFT analyzerFFT { 14 };
    struct SpectrumAnalyzer
    {
        std::array<float, 8192> ring {};
        std::array<float, 8192> ringRight {};
        std::array<float, spectrumBandCount> smooth {};
        int write = 0, filled = 0, until = 0;
    };
    // Audio thread only writes samples here; the FFT runs on the message thread in updateSpectrum().
    struct SpectrumFeed
    {
        static constexpr int capacity = 32768;
        juce::AbstractFifo fifo { capacity };
        std::array<float, capacity> left {}, right {};
    };
    SpectrumAnalyzer inputAnalyzer, outputAnalyzer;
    SpectrumFeed inputFeed, outputFeed;
    std::atomic<bool> inputAnalysisReset { true }, outputAnalysisReset { true };
    std::atomic<double> analyzerSampleRate { 44100.0 };
    std::array<float, 8192> hannWindow {};
    float hannSum = 1.0f;
    int hannWindowSize = 0;
    std::array<float, 8192> spectrumMagnitude {}, spectrumMagnitudeRight {};
    std::array<juce::dsp::Complex<float>, 16384> spectrumPacked {}, spectrumTransformed {};
    static void pushSpectrum(SpectrumFeed&, float left, float right) noexcept;
    void drainSpectrum(SpectrumFeed&, SpectrumAnalyzer&, std::array<std::atomic<float>, spectrumBandCount>&,
        std::atomic<bool>& resetPending) noexcept;
    void publishSpectrum(SpectrumAnalyzer&, std::array<std::atomic<float>, spectrumBandCount>&) noexcept;
    static constexpr int voiceFifoSize = 2048;
    juce::AbstractFifo voiceFifo { voiceFifoSize };
    std::array<VoiceSlice, voiceFifoSize> voiceSlices {};
    VoiceSlice voiceCurrent;
    int voiceCurrentSamples = 0;
    std::array<juce::IIRFilter, 2> hissFilter;
    void pushVoiceSample(float input, float output, float gateGainNow, float compGainNow, float deEssDbNow) noexcept;
    float inputRmsPower[2] = {}, outputRmsPower[2] = {};
    double currentSampleRate = 44100.0;
    int preparedMaximumBlock = 0;
    float compressorEnvelope[2] = {}, satToneLowpass[2] = {};
    float compressorPowerEnvelope = 0.0f;
    float compressorPeakEnvelope = 0.0f;
    float compressorPeakHold = 0.0f;
    float compressorPreviousDetector = 0.0f;
    float compressorSustain = 0.0f;
    float compressorGain = 1.0f;
    static constexpr int compressorDelayCapacity = 2048;
    static constexpr float compressorLookaheadMs = 1.5f;
    std::array<std::array<float, compressorDelayCapacity>, 2> compressorDelay {};
    int compressorDelayWrite = 0;
    int compressorLookaheadSamples = 72;
    static constexpr int bypassDelayCapacity = 8192;
    std::array<std::array<float, bypassDelayCapacity>, 2> bypassDelay {};
    int bypassDelayWrite = 0;
    juce::AudioBuffer<float> compareDelay;
    int compareDelayWrite = 0;
    juce::AudioBuffer<float> compareScratch;
    juce::ValueTree compareSlotA, compareSlotB;
    int compareSlot = 0;
    float matchGain = 1.0f;
    float saturationInputPower = 0.0f, saturationOutputPower = 0.0f;
    float saturationCompLinear = 1.0f;
    float eqMix = 1.0f;
    float satEnable = 1.0f;
    float compEnable = 1.0f;
    float imageEnable = 1.0f;
    float moduleBypassCoef = 0.0f;
    std::atomic<int> pendingHostLatency { -1 };
    // Latency the audio thread actually applies; the host value follows asynchronously via the timer.
    int processingLatency = 1;
    float satLowMemory[2] = {}, satHighMemory[2] = {};
    float outputLimiterGain[2] = { 1.0f, 1.0f };
    float limiterAverageGain[2] = { 1.0f, 1.0f };
    float limiterAutoReleaseCoef[2] = {};
    float limiterSustain[2] = {};
    float limiterSlowLevel[2] = {};
    float truePeakSustain = 0.0f;
    static constexpr int limiterDelayCapacity = 16384;
    std::array<std::array<float, limiterDelayCapacity>, 2> limiterDelay {};
    std::array<std::array<float, limiterDelayCapacity>, 2> limiterDetector {};
    std::array<std::array<int, limiterDelayCapacity>, 2> limiterMaxIndex {};
    int limiterMaxHead[2] {}, limiterMaxTail[2] {}, limiterMaxCount[2] {};
    int limiterDelayWrite = 0;
    int limiterSampleIndex = 0;
    int limiterWindowSamples = 0;
    float dcBlockX[2] = {}, dcBlockY[2] = {};
    float inputCorrLR = 0.0f, inputCorrLL = 0.0f, inputCorrRR = 0.0f;
    float outputCorrLR = 0.0f, outputCorrLL = 0.0f, outputCorrRR = 0.0f;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(M4NUVOK4LZAudioProcessor)
};
