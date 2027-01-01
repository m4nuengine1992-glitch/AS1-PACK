#pragma once

#include <JuceHeader.h>
#include "AbyssParams.h"
#include "AbyssPresets.h"
#include "dsp/AbyssDsp.h"
#include "dsp/AbyssArp.h"
#include "dsp/AbyssFx.h"

#include <array>
#include <atomic>

class AbyssAudioProcessor final : public juce::AudioProcessor
{
public:
    AbyssAudioProcessor();
    ~AbyssAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override           { return true; }
    bool producesMidi() const override          { return false; }
    bool isMidiEffect() const override          { return false; }
    double getTailLengthSeconds() const override { return 4.5; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // --- Studio API ---
    juce::AudioProcessorValueTreeState apvts;
    juce::UndoManager undoManager;
    juce::MidiKeyboardState keyboardState;

    abyss::ParamSnapshot readSnapshot() const noexcept;
    void applySnapshot (const abyss::ParamSnapshot& s, bool recordUndo = true);
    void loadFactoryPreset (int index);
    void randomizePatch();
    void triggerPreviewNote (int midiNote = 48, float velocity = 0.88f);
    void panicStopAll();

    juce::File getUserPresetsFolder() const;
    juce::StringArray listUserPresets() const;
    bool saveUserPreset (const juce::String& name);
    bool loadUserPreset (const juce::String& name);

    juce::String getCurrentPresetName() const;
    void setCurrentPresetName (const juce::String& name);

    juce::Result renderOneShotToWav (const juce::File& targetFile, int midiNote = 48,
                                     double sampleRate = 44100.0, double holdSeconds = 1.2) const;

    // Live UI telemetry
    float getPeakL() const noexcept      { return meterPeakL.load (std::memory_order_relaxed); }
    float getPeakR() const noexcept      { return meterPeakR.load (std::memory_order_relaxed); }
    int getActiveVoices() const noexcept { return activeVoices.load (std::memory_order_relaxed); }

    static constexpr int kScopeSize = 512;
    void copyScopeData (std::array<float, kScopeSize>& dest) const noexcept;

private:
    void cacheParamPointers();
    void triggerVoice (int midiNote, float velocity, const abyss::ParamSnapshot& p) noexcept;
    void releaseVoice (int midiNote, const abyss::ParamSnapshot& p) noexcept;
    void renderVoices (float* outL, float* outR, int numOsSamples, const abyss::ParamSnapshot& p) noexcept;
    void pushMonoHeld (int note, float vel) noexcept;
    void removeMonoHeld (int note) noexcept;

    struct Ptrs
    {
        std::atomic<float>* wave1 = nullptr; std::atomic<float>* wave2 = nullptr;
        std::atomic<float>* oscMix = nullptr; std::atomic<float>* osc2Semi = nullptr; std::atomic<float>* osc2Detune = nullptr;
        std::atomic<float>* morph = nullptr; std::atomic<float>* fm = nullptr; std::atomic<float>* ringMod = nullptr;
        std::atomic<float>* sub = nullptr; std::atomic<float>* subWave = nullptr; std::atomic<float>* subOct = nullptr;
        std::atomic<float>* noise = nullptr;
        std::atomic<float>* unison = nullptr; std::atomic<float>* uniDetune = nullptr; std::atomic<float>* uniSpread = nullptr; std::atomic<float>* drift = nullptr;
        std::atomic<float>* fltMode = nullptr; std::atomic<float>* cutoff = nullptr; std::atomic<float>* res = nullptr; std::atomic<float>* fltDrive = nullptr;
        std::atomic<float>* fEnv = nullptr; std::atomic<float>* fVel = nullptr;
        std::atomic<float>* fAtk = nullptr; std::atomic<float>* fDec = nullptr; std::atomic<float>* fSus = nullptr; std::atomic<float>* fRel = nullptr;
        std::atomic<float>* keyTrack = nullptr;
        std::atomic<float>* aAtk = nullptr; std::atomic<float>* aDec = nullptr; std::atomic<float>* aSus = nullptr; std::atomic<float>* aRel = nullptr;
        std::atomic<float>* pEnv = nullptr; std::atomic<float>* pDec = nullptr;
        std::atomic<float>* lfo1Shape = nullptr; std::atomic<float>* lfo1Rate = nullptr; std::atomic<float>* lfo1Filter = nullptr; std::atomic<float>* lfo1Pitch = nullptr;
        std::atomic<float>* lfo2Rate = nullptr; std::atomic<float>* lfo2Morph = nullptr; std::atomic<float>* lfo2Amp = nullptr;
        std::atomic<float>* voiceMode = nullptr; std::atomic<float>* glide = nullptr; std::atomic<float>* bendRange = nullptr;
        std::atomic<float>* arpMode = nullptr; std::atomic<float>* arpRate = nullptr; std::atomic<float>* arpOctaves = nullptr; std::atomic<float>* arpGate = nullptr;
        std::atomic<float>* dirtMode = nullptr; std::atomic<float>* drive = nullptr; std::atomic<float>* chorus = nullptr;
        std::atomic<float>* delayMix = nullptr; std::atomic<float>* delayTime = nullptr; std::atomic<float>* delayFb = nullptr;
        std::atomic<float>* reverbMix = nullptr; std::atomic<float>* reverbSize = nullptr; std::atomic<float>* reverbDark = nullptr;
        std::atomic<float>* eqLow = nullptr; std::atomic<float>* eqMid = nullptr; std::atomic<float>* eqHigh = nullptr;
        std::atomic<float>* gainDb = nullptr;
    } ptrs;

    double sr = 44100.0, osRate = 88200.0;
    double lfo1Phase = 0.0, lfo2Phase = 0.0;
    float lfo1ShHold = 0.0f;
    uint32_t lfoRng = 0x9e3779b9u;
    float pitchBendNorm = 0.0f;
    float modWheel = 0.0f;
    bool sustainPedal = false;
    uint64_t voiceAge = 0;

    juce::dsp::Oversampling<float> oversampling;
    std::array<abyss::dsp::Voice, abyss::dsp::kMaxVoices> voices {};
    std::array<int, abyss::dsp::kMaxVoices> monoHeldNotes {};
    std::array<float, abyss::dsp::kMaxVoices> monoHeldVels {};
    int monoHeldCount = 0;

    abyss::dsp::DarkArpeggiator arp;
    abyss::dsp::AbyssFxRack fxRack;

    int currentProgramIndex = 0;
    juce::CriticalSection nameLock;
    juce::String currentPresetName { "Evil Reese" };
    uint32_t randomCounter = 42u;

    std::atomic<int> pendingPreviewNote { -1 };
    std::atomic<float> pendingPreviewVel { 0.88f };
    std::atomic<bool> pendingPanic { false };
    int activePreviewNote = -1;
    int previewReleaseCountdown = 0;

    std::atomic<float> meterPeakL { 0.0f };
    std::atomic<float> meterPeakR { 0.0f };
    std::atomic<int> activeVoices { 0 };
    std::array<std::atomic<float>, kScopeSize> scopeRing {};
    std::atomic<int> scopeWritePos { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AbyssAudioProcessor)
};

