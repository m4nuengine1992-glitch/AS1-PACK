#pragma once

#include <JuceHeader.h>
#include "ReverbParams.h"
#include "ReverbDsp.h"
#include "ReverbPresets.h"

#include <atomic>

namespace finsta_reverb
{
class ReverbAudioProcessorEditor;

class ReverbAudioProcessor final : public juce::AudioProcessor
{
public:
    ReverbAudioProcessor()
        : AudioProcessor (BusesProperties()
                              .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          apvts (*this, nullptr, "FinstaReverbState", createLayout())
    {
        cachePtrs();
    }

    ~ReverbAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int) override
    {
        engine.prepare (sampleRate);
    }

    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        const auto in  = layouts.getMainInputChannelSet();
        const auto out = layouts.getMainOutputChannelSet();
        return out == juce::AudioChannelSet::stereo()
            && (in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono());
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        const int numCh = buffer.getNumChannels();
        const int numSamples = buffer.getNumSamples();
        if (numCh == 0 || numSamples == 0)
            return;
        if (numCh == 1)
        {
            // Mono safety
            auto* l = buffer.getWritePointer (0);
            const auto snap = readSnapshot();
            engine.process (l, nullptr, numSamples, snap, lastBpm);
            return;
        }

        if (getTotalNumInputChannels() == 1 && numCh >= 2)
            buffer.copyFrom (1, 0, buffer, 0, 0, numSamples);

        if (auto* ph = getPlayHead())
            if (const auto pos = ph->getPosition())
                if (const auto b = pos->getBpm())
                    if (*b >= 30.0 && *b <= 300.0)
                        lastBpm = *b;

        float inPeak = 0.0f;
        for (int i = 0; i < numSamples; ++i)
            inPeak = juce::jmax (inPeak, std::abs (buffer.getSample (0, i)), std::abs (buffer.getSample (1, i)));

        const auto snap = readSnapshot();
        const auto tel = engine.process (buffer.getWritePointer (0), buffer.getWritePointer (1), numSamples, snap, lastBpm);

        float pL = 0.0f, pR = 0.0f;
        const float* rL = buffer.getReadPointer (0);
        const float* rR = buffer.getReadPointer (1);
        for (int i = 0; i < numSamples; ++i)
        {
            pL = juce::jmax (pL, std::abs (rL[i]));
            pR = juce::jmax (pR, std::abs (rR[i]));
        }

        inPeakAtom.store (inPeak, std::memory_order_relaxed);
        outPeakLAtom.store (pL, std::memory_order_relaxed);
        outPeakRAtom.store (pR, std::memory_order_relaxed);
        wetPeakAtom.store (tel.wetPeak, std::memory_order_relaxed);
        duckGrAtom.store (tel.duckGainReduction, std::memory_order_relaxed);
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "REVERB"; }
    bool acceptsMidi() const override           { return false; }
    bool producesMidi() const override          { return false; }
    bool isMidiEffect() const override          { return false; }
    double getTailLengthSeconds() const override { return static_cast<double> (readSnapshot().decay) * 1.4; }

    int getNumPrograms() override { return static_cast<int> (getFactoryPresets().size()); }
    int getCurrentProgram() override { return curProg; }
    void setCurrentProgram (int index) override { loadFactoryPreset (index); }
    const juce::String getProgramName (int index) override
    {
        const auto& all = getFactoryPresets();
        return (index >= 0 && index < static_cast<int> (all.size())) ? all[static_cast<size_t> (index)].name : juce::String{};
    }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        auto st = apvts.copyState();
        st.setProperty ("presetName", getCurrentPresetName(), nullptr);
        if (auto xml = st.createXml())
            copyXmlToBinary (*xml, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
        {
            if (xml->hasTagName (apvts.state.getType()))
            {
                auto tree = juce::ValueTree::fromXml (*xml);
                if (tree.hasProperty ("presetName"))
                    setCurrentPresetName (tree.getProperty ("presetName").toString());
                apvts.replaceState (tree);
            }
        }
    }

    ParamSnapshot readSnapshot() const noexcept
    {
        ParamSnapshot s;
        s.mode      = static_cast<int> (std::lround (ptrs.mode->load (std::memory_order_relaxed)));
        s.preSync   = static_cast<int> (std::lround (ptrs.preSync->load (std::memory_order_relaxed)));
        s.decay     = ptrs.decay->load (std::memory_order_relaxed);
        s.size      = ptrs.size->load (std::memory_order_relaxed);
        s.predelay  = ptrs.predelay->load (std::memory_order_relaxed);
        s.diffusion = ptrs.diffusion->load (std::memory_order_relaxed);
        s.erLevel   = ptrs.erLevel->load (std::memory_order_relaxed);
        s.damp      = ptrs.damp->load (std::memory_order_relaxed);
        s.lowCut    = ptrs.lowCut->load (std::memory_order_relaxed);
        s.highCut   = ptrs.highCut->load (std::memory_order_relaxed);
        s.modDepth  = ptrs.modDepth->load (std::memory_order_relaxed);
        s.modRate   = ptrs.modRate->load (std::memory_order_relaxed);
        s.shimmer   = ptrs.shimmer->load (std::memory_order_relaxed);
        s.duck      = ptrs.duck->load (std::memory_order_relaxed);
        s.width     = ptrs.width->load (std::memory_order_relaxed);
        s.mix       = ptrs.mix->load (std::memory_order_relaxed);
        s.outDb     = ptrs.outDb->load (std::memory_order_relaxed);
        s.freeze    = ptrs.freeze->load (std::memory_order_relaxed) > 0.5f;
        return s;
    }

    void applySnapshot (const ParamSnapshot& s)
    {
        auto setP = [this] (const char* id, float val)
        {
            if (auto* param = apvts.getParameter (id))
                param->setValueNotifyingHost (apvts.getParameterRange (id).convertTo0to1 (val));
        };
        using namespace ParamIDs;
        setP (mode, static_cast<float> (s.mode));
        setP (preSync, static_cast<float> (s.preSync));
        setP (decay, s.decay);
        setP (size, s.size);
        setP (predelay, s.predelay);
        setP (diffusion, s.diffusion);
        setP (erLevel, s.erLevel);
        setP (damp, s.damp);
        setP (lowCut, s.lowCut);
        setP (highCut, s.highCut);
        setP (modDepth, s.modDepth);
        setP (modRate, s.modRate);
        setP (shimmer, s.shimmer);
        setP (duck, s.duck);
        setP (width, s.width);
        setP (mix, s.mix);
        setP (outDb, s.outDb);
        setP (freeze, s.freeze ? 1.0f : 0.0f);
    }

    void loadFactoryPreset (int index)
    {
        const auto& all = getFactoryPresets();
        if (all.empty()) return;
        curProg = juce::jlimit (0, static_cast<int> (all.size()) - 1, index);
        applySnapshot (all[static_cast<size_t> (curProg)].snap);
        setCurrentPresetName (all[static_cast<size_t> (curProg)].name);
    }

    juce::String getCurrentPresetName() const { const juce::ScopedLock sl (nameLock); return presetName; }
    void setCurrentPresetName (const juce::String& n) { const juce::ScopedLock sl (nameLock); presetName = n; }

    float getOutPeakL() const noexcept { return outPeakLAtom.load (std::memory_order_relaxed); }
    float getOutPeakR() const noexcept { return outPeakRAtom.load (std::memory_order_relaxed); }
    float getWetPeak()  const noexcept { return wetPeakAtom.load (std::memory_order_relaxed); }
    float getDuckGr()   const noexcept { return duckGrAtom.load (std::memory_order_relaxed); }

    juce::AudioProcessorValueTreeState apvts;

private:
    void cachePtrs()
    {
        using namespace ParamIDs;
        ptrs.mode      = apvts.getRawParameterValue (mode);
        ptrs.preSync   = apvts.getRawParameterValue (preSync);
        ptrs.decay     = apvts.getRawParameterValue (decay);
        ptrs.size      = apvts.getRawParameterValue (size);
        ptrs.predelay  = apvts.getRawParameterValue (predelay);
        ptrs.diffusion = apvts.getRawParameterValue (diffusion);
        ptrs.erLevel   = apvts.getRawParameterValue (erLevel);
        ptrs.damp      = apvts.getRawParameterValue (damp);
        ptrs.lowCut    = apvts.getRawParameterValue (lowCut);
        ptrs.highCut   = apvts.getRawParameterValue (highCut);
        ptrs.modDepth  = apvts.getRawParameterValue (modDepth);
        ptrs.modRate   = apvts.getRawParameterValue (modRate);
        ptrs.shimmer   = apvts.getRawParameterValue (shimmer);
        ptrs.duck      = apvts.getRawParameterValue (duck);
        ptrs.width     = apvts.getRawParameterValue (width);
        ptrs.mix       = apvts.getRawParameterValue (mix);
        ptrs.outDb     = apvts.getRawParameterValue (outDb);
        ptrs.freeze    = apvts.getRawParameterValue (freeze);
    }

    struct Ptrs
    {
        std::atomic<float>* mode = nullptr; std::atomic<float>* preSync = nullptr;
        std::atomic<float>* decay = nullptr; std::atomic<float>* size = nullptr;
        std::atomic<float>* predelay = nullptr; std::atomic<float>* diffusion = nullptr;
        std::atomic<float>* erLevel = nullptr; std::atomic<float>* damp = nullptr;
        std::atomic<float>* lowCut = nullptr; std::atomic<float>* highCut = nullptr;
        std::atomic<float>* modDepth = nullptr; std::atomic<float>* modRate = nullptr;
        std::atomic<float>* shimmer = nullptr; std::atomic<float>* duck = nullptr;
        std::atomic<float>* width = nullptr; std::atomic<float>* mix = nullptr;
        std::atomic<float>* outDb = nullptr; std::atomic<float>* freeze = nullptr;
    } ptrs;

    ReverbEngine engine;
    double lastBpm = 120.0;
    int curProg = 0;
    mutable juce::CriticalSection nameLock;
    juce::String presetName { "Vocal Hall" };

    std::atomic<float> inPeakAtom { 0.0f }, outPeakLAtom { 0.0f }, outPeakRAtom { 0.0f };
    std::atomic<float> wetPeakAtom { 0.0f }, duckGrAtom { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReverbAudioProcessor)
};
} // namespace finsta_reverb

