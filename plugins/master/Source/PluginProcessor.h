#pragma once

#include <JuceHeader.h>
#include <array>
#include <unordered_map>
#include "EqResponse.h"

// The last two results of a saturation curve's second antiderivative. Second-order ADAA needs
// the values at the current and the two previous samples; only the current one is new.
// A result is reused only for exactly the same curve and input, so the audio is unchanged.
struct AdaaHistory
{
    using Function = double (*)(double);

    double lookUp(Function function, double x) const
    {
        if (function == curve)
        {
            if (count > 0 && x == input[0]) return result[0];
            if (count > 1 && x == input[1]) return result[1];
        }
        return function(x);
    }

    void push(Function function, double x, double value) noexcept
    {
        if (function != curve)
        {
            curve = function;
            count = 0;
        }
        input[1] = input[0];
        result[1] = result[0];
        input[0] = x;
        result[0] = value;
        count = count < 2 ? count + 1 : 2;
    }

    void reset() noexcept { *this = {}; }

    Function curve = nullptr;
    double input[2] {}, result[2] {};
    int count = 0;
};

// Work buffers of one spectrum analysis: a 32768 point FFT and half as many magnitudes.
struct SpectrumScratch
{
    juce::dsp::FFT fft { 15 };
    std::vector<juce::dsp::Complex<float>> time = std::vector<juce::dsp::Complex<float>>(32768);
    std::vector<juce::dsp::Complex<float>> bins = std::vector<juce::dsp::Complex<float>>(32768);
    std::vector<float> magnitude = std::vector<float>(16384);
};

class M4NUMasterChannelAudioProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    M4NUMasterChannelAudioProcessor();
    ~M4NUMasterChannelAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override;
    void timerCallback() override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.25; }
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
    static const juce::StringArray& factoryPresetNames();
    void applyFactoryPreset(int index);
    juce::File userPresetDirectory() const;
    juce::StringArray listUserPresets() const;
    bool saveUserPreset(const juce::String& name);
    bool loadUserPreset(const juce::String& name);
    bool deleteUserPreset(const juce::String& name);
    // Blocking analysis; the UI and session restore use requestReferenceLoad instead.
    bool loadReferenceFile(const juce::File& file);
    void requestReferenceLoad(const juce::File& file);
    void clearReference();
    bool hasReference() const noexcept { return referenceLoaded.load(std::memory_order_relaxed); }
    int referenceGeneration() const noexcept { return referenceVersion.load(std::memory_order_relaxed); }
    juce::String getReferenceName() const;
    static constexpr int historyCount = 240;
    float historyComp(int index) const noexcept;
    float historyLimiter(int index) const noexcept;
    float historyLoudness(int index) const noexcept;
    float historyTruePeak(int index) const noexcept;
    int historyFilled() const noexcept { return historyFilledCount.load(std::memory_order_relaxed); }
    int historyWriteIndex() const noexcept { return historyWrite.load(std::memory_order_relaxed); }
    static constexpr int currentEngineVersion = 4;
    int loadedEngineVersion() const noexcept { return sessionEngineVersion; }
    int dspEngineVersion() const noexcept { return juce::jlimit(2, currentEngineVersion, sessionEngineVersion); }
    // Engine 4 releases faster under sustained limiting; older sessions keep their timing.
    float autoReleaseBaseMs() const noexcept { return dspEngineVersion() >= 4 ? 35.0f : 45.0f; }
    float autoReleaseRangeMs() const noexcept { return dspEngineVersion() >= 4 ? 30.0f : 155.0f; }
    double preparedSampleRate() const noexcept { return currentSampleRate; }

    juce::UndoManager undoManager;
    // Last editor width the user chose; 0 means the default size. Stored with the session.
    std::atomic<int> editorWidth { 0 };
    juce::AudioProcessorValueTreeState parameters;
    std::atomic<float> matchGainDb { 0.0f };
    std::atomic<bool> editorOpen { false };
    std::array<std::atomic<float>, 2> inputPeakDb { -60.0f, -60.0f };
    std::array<std::atomic<float>, 2> outputPeakDb { -60.0f, -60.0f };
    std::array<std::atomic<float>, 2> inputRmsDb { -60.0f, -60.0f };
    std::array<std::atomic<float>, 2> outputRmsDb { -60.0f, -60.0f };
    std::atomic<float> reductionDb { 0.0f };

    // The per-block values above are overwritten with every audio block, far more often than the
    // editor draws. These keep the highest value until the editor takes it, so no peak is lost.
    class HeldPeak
    {
    public:
        void push(float value) noexcept
        {
            float current = held.load(std::memory_order_relaxed);
            while (value > current && ! held.compare_exchange_weak(current, value, std::memory_order_relaxed)) {}
        }
        // Returns the highest value since the last call, or nothing() if no block was processed.
        float take() noexcept { return held.exchange(nothing(), std::memory_order_relaxed); }
        static constexpr float nothing() noexcept { return -1000.0f; }

    private:
        std::atomic<float> held { nothing() };
    };
    std::array<HeldPeak, 2> inputPeakHeld, outputPeakHeld;
    HeldPeak inputTruePeakHeld, outputTruePeakHeld;
    // Gain reduction in positive dB.
    HeldPeak compReductionHeld, limiterReductionHeld;
    std::array<std::atomic<float>, 2> limiterReductionDb { 0.0f, 0.0f };
    std::atomic<float> clipReductionDb { 0.0f };
    std::atomic<float> satActivity { 0.0f };
    std::atomic<float> clipActivity { 0.0f };
    std::atomic<float> imageActivity { 0.0f };
    std::atomic<float> inputCorrelation { 0.0f };
    std::atomic<float> outputCorrelation { 0.0f };
    std::atomic<float> inputTruePeakDb { -60.0f };
    std::atomic<float> outputTruePeakDb { -60.0f };
    std::atomic<float> inputLufsM { -70.0f }, inputLufsS { -70.0f }, inputLufsI { -70.0f };
    std::atomic<float> outputLufsM { -70.0f }, outputLufsS { -70.0f }, outputLufsI { -70.0f };
    std::atomic<float> outputLra { 0.0f };
    static constexpr int spectrumBandCount = 480;
    std::array<std::atomic<float>, spectrumBandCount> spectrumDb {};
    std::array<std::atomic<float>, spectrumBandCount> outputSpectrumDb {};
    std::array<std::atomic<float>, spectrumBandCount> referenceSpectrumDb {};
    std::atomic<float> referenceLevelDb { -70.0f };
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    using ControlSmoother = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>;

    static constexpr int chainOversamplingStages = 3;
    static constexpr int chainOversamplingFactor = 1 << chainOversamplingStages;
    static constexpr int clipOversamplingFactor = chainOversamplingFactor * 2;

    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        double tb0 = 1.0, tb1 = 0.0, tb2 = 0.0, ta1 = 0.0, ta2 = 0.0;
        double z1[2] = {}, z2[2] = {};
        float process(float input, int channel) noexcept;
        void setTargets(const EqResponse::Coeffs&) noexcept;
        void snap() noexcept;
        void approach(double amount) noexcept;
        bool settled() const noexcept;
    };

    std::array<Biquad, EqResponse::bandCount> eqBands;
    std::array<std::atomic<float>*, EqResponse::bandCount> eqBandOn {};
    std::array<std::atomic<float>*, EqResponse::bandCount> eqBandMode {};
    std::array<std::atomic<float>*, EqResponse::bandCount> eqBandType {};
    std::array<std::atomic<float>*, EqResponse::bandCount> eqBandFreq {}, eqBandGain {}, eqBandQ {};
    enum class Live
    {
        compareDelta, compareMatch, globalBypass, monitorMode, ditherMode, compScFreq,
        compOn, eqModuleOn, satOn, limiterOn, imageOn, limiterAutoRelease, inputLink, outputLink, satType,
        compThreshold, compAttack, compRelease, compRatio, compKnee, compParallel, compRmsBlend, compMakeup, compAutoMakeup, clipMaxReduction, clipDrive, clipTransient, clipSustain, clipMix, clipKnee, clipOn, satDrive, satTone, satMix,
        inputGain, inputGainRight, outputLevel, outputGainRight,
        limiterCeiling, limiterAttack, limiterRelease, limiterLink,
        imageWidth, imageBass, imageFreq, imageBalance, imageLowWidth, imageMidWidth, imageHighWidth,
        imageLowXover, imageHighXover, imageCorrProtect, clipDelta, count
    };
    std::array<std::atomic<float>*, (size_t) Live::count> liveParameters {};
    float live(Live id) const noexcept { return liveParameters[(size_t) id]->load(std::memory_order_relaxed); }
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
    juce::AudioBuffer<float> clipDryScratch;
    juce::AudioBuffer<float> inputMeterBuffer;
    std::array<juce::dsp::IIR::Filter<float>, 2> kShelfIn, kHighpassIn, kShelfOut, kHighpassOut;
    std::vector<float> inputLoudnessRing, outputLoudnessRing, rawLoudnessRing;
    // Gated BS.1770 integration over a 0.01 LU histogram, so the cost stays flat however long it runs.
    struct IntegratedLoudness
    {
        static constexpr int binCount = 8001;
        std::array<double, binCount> energy {};
        std::array<int, binCount> count {};
        double totalEnergy = 0.0;
        int totalCount = 0;
        void reset() noexcept;
        void add(float hopLufs) noexcept;
        float value() const noexcept;
    };
    IntegratedLoudness inputIntegrated, outputIntegrated;
    static constexpr int lraBinCount = 701;
    std::array<int, lraBinCount> outputLraBins {};
    int outputLraCount = 0;
    int outputLraPublish = 0;
    int loudnessWrite = 0, loudnessFilled = 0, integratedHopCount = 0, loudnessPublishCounter = 0;
    int momentarySamples = 0, shortSamples = 0, hopSamples = 0, hopCounter = 0;
    double inputMomentarySum = 0.0, inputShortSum = 0.0, outputMomentarySum = 0.0, outputShortSum = 0.0;
    // Short-term loudness of the input before input gain, i.e. of the signal bypass plays.
    double rawShortSum = 0.0;
    double inputHopEnergy = 0.0, outputHopEnergy = 0.0;
    static constexpr int truePeakLookahead = 128;
    std::array<std::array<float, truePeakLookahead>, 2> truePeakDelay {};
    static constexpr int truePeakQueueSize = 256;
    std::array<float, truePeakQueueSize> truePeakQueueValue {};
    std::array<int, truePeakQueueSize> truePeakQueueIndex {};
    int truePeakQueueHead = 0, truePeakQueueCount = 0, truePeakSampleIndex = 0;
    int truePeakDelayWrite = 0;
    float truePeakGain = 1.0f;
    // Moving average over the lookahead turns the held gain into a ramp. The 64 spare samples
    // cover the delay of the detector's linear-phase oversampling filter.
    static constexpr int truePeakRampLength = truePeakLookahead - 64;
    std::array<float, truePeakRampLength> truePeakRamp {};
    int truePeakRampWrite = 0;
    double truePeakRampSum = 0.0;
    float truePeakAppliedGain = 1.0f;
    void resetTruePeakRamp() noexcept;
    std::array<float, EqResponse::bandCount> eqLastFrequency {}, eqLastGain {}, eqLastQ {};
    std::array<int, EqResponse::bandCount> eqLastType {};
    std::vector<float> ceilingTrace;
    float measureTruePeak(juce::dsp::Oversampling<float>& meter, const juce::AudioBuffer<float>& buffer, int channels, int samples);
    void pushLoudness(float leftIn, float rightIn, float leftOut, float rightOut, float leftRaw, float rightRaw, int channels) noexcept;
    void noteLoudnessRange(float shortTermLufs) noexcept;
    float loudnessRange() const noexcept;
    void resetLoudnessRange() noexcept;
    float applyTruePeakLimit(juce::AudioBuffer<float>& buffer, int channels, int samples, float ceiling,
        bool limit, float releaseMs, bool autoRelease) noexcept;
    void applyMonitor(juce::AudioBuffer<float>& buffer, int channels, int samples) noexcept;
    void updateCompSidechain(float frequencyHz) noexcept;
    void resetOutputAnalysis() noexcept;
    int lastMonitorMode = -1;
    bool hostBypassCall = false;
    ControlSmoother compThresholdSmoother, compAttackSmoother, compReleaseSmoother, compRatioSmoother, compKneeSmoother, compParallelSmoother, compRmsBlendSmoother, compMakeupSmoother, compAutoMakeupSmoother;
    ControlSmoother satDriveSmoother, satToneSmoother, satMixSmoother;
    ControlSmoother inputGainSmoother, inputGainRightSmoother, outputLevelSmoother, outputGainRightSmoother;
    ControlSmoother limiterCeilingSmoother, limiterAttackSmoother, limiterReleaseSmoother, limiterLinkSmoother;
    ControlSmoother clipDriveSmoother, clipTransientSmoother, clipSustainSmoother, clipMixSmoother, clipKneeSmoother;
    ControlSmoother imageWidthSmoother, imageBassSmoother, imageFreqSmoother, imageBalanceSmoother;
    ControlSmoother imageLowWidthSmoother, imageMidWidthSmoother, imageHighWidthSmoother;
    ControlSmoother imageLowXoverSmoother, imageHighXoverSmoother;
    float imageCorrMidPower = 0.0f, imageCorrSidePower = 0.0f, imageCorrGain = 1.0f;
    double clipMemory[2] = {};
    float clipPeakEnv = 0.0f;
    int clipHoldSamples = 0;
    float clipSustain = 0.0f;
    float clipSlowPower = 0.0f;
    float clipCeiling = 1.0f;
    // Clip ceiling relative to the peak envelope; negative means "start from neutral".
    float clipCeilingRatio = -1.0f;
    // Short lookahead: the ceiling glides into place before the peak that needs it arrives.
    static constexpr float clipLookaheadMs = 2.0f;
    static constexpr int clipDelayCapacity = 16384;
    std::array<std::array<float, clipDelayCapacity>, 2> clipDelay {};
    int clipDelayWrite = 0;
    int clipLookaheadSamples() const noexcept;
    float clipBlockReduction = 0.0f;
    juce::Random ditherRandom;
    float ditherError[2] {};
    float ditherErrorPrev[2] {};
    void applyDither(juce::AudioBuffer<float>& buffer, int channels, int samples, float ceiling, bool holdCeiling) noexcept;
    float holdDeliveryCeiling(juce::AudioBuffer<float>& buffer, int channels, int samples, float ceiling) noexcept;
    int sessionEngineVersion = currentEngineVersion;
    std::unordered_map<juce::String, float> presetOrigin;
    float clipLatencyBaseSamples() const noexcept;
    // Fixed limiter delay. The attack only sets how early the reduction starts inside it,
    // so moving the attack never changes the reported latency.
    static constexpr float limiterLookaheadMs = 20.0f;
    static constexpr float limiterBassLookaheadMs = 4.0f;
    int chainLatencySamples() const noexcept;
    double fractionalLatencySamples() const noexcept;
    int latencyPaddingSamples() const noexcept;
    void resetClipState() noexcept;
    void clearProcessingState() noexcept;
    void processClipper(juce::dsp::AudioBlock<float>& highRateBlock, int channels, float ceilingDb,
        float maxReductionDb, bool clipOn, float transientAmount, float sustainAmount, float drive, float wetMix, float knee, bool deltaMode) noexcept;
    struct Lr4Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        double z1[2] {}, z2[2] {};
        double process(double input) noexcept
        {
            double sample = input;
            for (int stage = 0; stage < 2; ++stage)
            {
                const double output = b0 * sample + z1[stage];
                z1[stage] = b1 * sample - a1 * output + z2[stage];
                z2[stage] = b2 * sample - a2 * output;
                sample = output;
            }
            return sample;
        }
        void reset() noexcept { z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }
    };
    struct AllpassBiquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        double z1 = 0.0, z2 = 0.0;
        double process(double input) noexcept
        {
            const double output = b0 * input + z1;
            z1 = b1 * input - a1 * output + z2;
            z2 = b2 * input - a2 * output;
            return output;
        }
        void reset() noexcept { z1 = z2 = 0.0; }
    };
    // Double precision: at 8x rate a 60-250 Hz section in float loses up to 2 dB of accuracy.
    Lr4Biquad imageBassLowFilter, imageBassHighFilter;
    Lr4Biquad imageSplitLowLp, imageSplitLowHp, imageSplitHighLp, imageSplitHighHp;
    AllpassBiquad imageSplitLowAllpass;
    // The mid channel follows the same phase rotation as the split side channel.
    AllpassBiquad imageMidBassAllpass, imageMidLowAllpass, imageMidHighAllpass;
    // 0 = splits out of circuit (untouched phase), 1 = bass mono or band widths in use.
    float imageSplitBlend = 0.0f;
    double imageSideBass[2] {}, imageSideLow = 0.0, imageSideHigh = 0.0;
    float imageBassHz = -1.0f, imageLowXoverHz = -1.0f, imageHighXoverHz = -1.0f;
    static void configureLr4Split(float frequencyHz, float sampleRate, Lr4Biquad& lp, Lr4Biquad& hp,
        AllpassBiquad* ap = nullptr) noexcept;
    void updateImageBassFilter(float frequencyHz, float sampleRate) noexcept;
    struct SpectrumAnalyzer
    {
        std::vector<float> ring = std::vector<float>(16384), ringRight = std::vector<float>(16384);
        std::array<float, spectrumBandCount> smooth {};
        static constexpr uint32_t queueCapacity = 16384;
        std::array<float, queueCapacity> queueLeft {}, queueRight {};
        std::atomic<uint32_t> queueWrite { 0 }, queueRead { 0 };
        int write = 0, filled = 0, until = 0;
    };
    SpectrumAnalyzer inputAnalyzer, outputAnalyzer;
    // Message thread only, shared by both analyzers.
    SpectrumScratch spectrumScratch;
    std::vector<float> spectrumFrameLeft = std::vector<float>(16384), spectrumFrameRight = std::vector<float>(16384);
    void pushSpectrum(SpectrumAnalyzer&, std::array<std::atomic<float>, spectrumBandCount>&, float left, float right) noexcept;
    void serviceSpectrumQueue(SpectrumAnalyzer&, std::array<std::atomic<float>, spectrumBandCount>&) noexcept;
    std::atomic<int> pendingHostLatency { -1 };
    std::atomic<bool> inputSpectrumResetRequested { false }, outputSpectrumResetRequested { false };
    void publishSpectrum(SpectrumAnalyzer&, std::array<std::atomic<float>, spectrumBandCount>&) noexcept;
    void pushHistory(int samples, float compReduction, float limiterReduction) noexcept;
    std::array<std::atomic<float>, historyCount> compHistory {};
    std::array<std::atomic<float>, historyCount> limiterHistory {};
    std::array<std::atomic<float>, historyCount> loudnessHistory {};
    std::array<std::atomic<float>, historyCount> truePeakHistory {};
    std::atomic<int> historyWrite { 0 };
    std::atomic<int> historyFilledCount { 0 };
    int historyHoldSamples = 0;
    float historyCompPeak = 0.0f;
    float historyLimiterPeak = 0.0f;
    std::atomic<bool> referenceLoaded { false };
    std::atomic<int> referenceVersion { 0 };
    juce::String referenceName;
    juce::String referencePath;
    mutable juce::CriticalSection referenceLock;
    struct ReferenceAnalysis
    {
        std::array<float, spectrumBandCount> bandsDb {};
        float levelDb = -70.0f;
    };
    static bool analyseReference(const juce::File& file, ReferenceAnalysis& result, const std::function<bool()>& shouldAbort);
    void publishReference(const juce::File& file, const ReferenceAnalysis& analysis);
    void resetReferenceSpectrum();
    class ReferenceLoader;
    std::unique_ptr<ReferenceLoader> referenceLoader;
    float inputRmsPower[2] = {}, outputRmsPower[2] = {};
    double currentSampleRate = 44100.0;
    int preparedMaximumBlock = 0;
    float satToneLowpass[2] = {};
    float compressorPowerEnvelope = 0.0f;
    float compressorPeakEnvelope = 0.0f;
    float compressorSustain = 0.0f;
    float compressorAverageReductionDb = 0.0f;
    float compressorGain = 1.0f;
    static constexpr int compressorDelayCapacity = 2048;
    static constexpr float compressorLookaheadMs = 1.5f;
    std::array<std::array<float, compressorDelayCapacity>, 2> compressorDelay {};
    int compressorDelayWrite = 0;
    int compressorLookaheadSamples = 72;
    // Holds the full reported chain latency at high host rates, including limiter lookahead and fixed DSP delays.
    static constexpr int bypassDelayCapacity = 16384;
    juce::AudioBuffer<float> compareDelay;
    int compareDelayWrite = 0;
    juce::AudioBuffer<float> compareScratch;
    // Hosts may call getStateInformation off the message thread while A/B switches on it.
    juce::CriticalSection compareLock;
    juce::ValueTree compareSlotA, compareSlotB;
    std::atomic<int> compareSlot { 0 };
    float matchGain = 1.0f;
    // Match pauses until the 3 s output window holds only processed audio again.
    int matchHoldSamples = 0;
    float deltaDryGain[2] = { 1.0f, 1.0f };
    float saturationInputPower = 0.0f, saturationOutputPower = 0.0f;
    float saturationCompLinear = 1.0f;
    float satLowMemory[2] = {}, satHighMemory[2] = {};
    float satLowMemoryPrev[2] = {}, satHighMemoryPrev[2] = {};
    AdaaHistory satLowHistory[2], satHighHistory[2];
    float outputLimiterGain[2] = { 1.0f, 1.0f };
    float limiterSustain[2] = {};
    // Bass stage in front of the limiter: a dynamic first-order low shelf that takes the
    // bass share of a peak, so the limiter does not pull everything else down with it.
    float limiterBassDetector[2] = {}, limiterBassLow[2] = {};
    float limiterBassHeld = 0.0f, limiterBassCut = 0.0f;
    int limiterBassHold = 0;
    float clipInputGain = 1.0f;
    void resetLimiterBass() noexcept;
    float limiterSlowLevel[2] = {};
    float truePeakSustain = 0.0f;
    // 20 ms at 8x oversampling and up to 384 kHz host rate requires 61,440 samples.
    // Keep this power-of-two ring large enough for that supported operating range.
    static constexpr int limiterDelayCapacity = 65536;
    static_assert((limiterDelayCapacity & (limiterDelayCapacity - 1)) == 0,
        "Limiter delay capacity must remain a power of two");
    // Large limiter history rings are heap-backed and allocated only during prepareToPlay,
    // never embedded as multi-megabyte arrays in the processor object or touched by allocation in processBlock.
    std::array<std::vector<float>, 2> limiterDelay;
    std::array<std::vector<float>, 2> limiterDetector;
    std::array<std::vector<int>, 2> limiterMaxIndex;
    int limiterMaxHead[2] {}, limiterMaxTail[2] {}, limiterMaxCount[2] {};
    int limiterDelayWrite = 0;
    int limiterSampleIndex = 0;
    int limiterWindowSamples = 0;
    float dcBlockX[2] = {}, dcBlockY[2] = {};
    bool eqPrimed = false;
    float inputCorrLR = 0.0f, inputCorrLL = 0.0f, inputCorrRR = 0.0f;
    float outputCorrLR = 0.0f, outputCorrLL = 0.0f, outputCorrRR = 0.0f;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(M4NUMasterChannelAudioProcessor)
};
