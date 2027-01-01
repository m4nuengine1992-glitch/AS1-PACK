#pragma once

#include <JuceHeader.h>
#include "DelayParams.h"
#include "DelayDsp.h"
#include "DelayPresets.h"

#include <atomic>

namespace finsta_delay
{
class DelayAudioProcessorEditor;

class DelayAudioProcessor final : public juce::AudioProcessor
{
public:
    DelayAudioProcessor()
        : AudioProcessor (BusesProperties()
                              .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          apvts (*this, nullptr, "FinstaDelayState", createLayout())
    {
        cachePtrs();
    }

    ~DelayAudioProcessor() override = default;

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
            const auto snap = readSnapshot();
            engine.process (buffer.getWritePointer (0), nullptr, numSamples, snap, lastBpm);
            return;
        }

        if (getTotalNumInputChannels() == 1 && numCh >= 2)
            buffer.copyFrom (1, 0, buffer, 0, 0, numSamples);

        if (auto* ph = getPlayHead())
            if (const auto pos = ph->getPosition())
                if (const auto b = pos->getBpm())
                    if (*b >= 30.0 && *b <= 300.0)
                        lastBpm = *b;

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

        outPeakLAtom.store (pL, std::memory_order_relaxed);
        outPeakRAtom.store (pR, std::memory_order_relaxed);
        wetPeakLAtom.store (tel.wetPeakL, std::memory_order_relaxed);
        wetPeakRAtom.store (tel.wetPeakR, std::memory_order_relaxed);
        duckGrAtom.store (tel.duckGr, std::memory_order_relaxed);
        effMsLAtom.store (tel.effectiveMsL, std::memory_order_relaxed);
        effMsRAtom.store (tel.effectiveMsR, std::memory_order_relaxed);
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "DELAY"; }
    bool acceptsMidi() const override           { return false; }
    bool producesMidi() const override          { return false; }
    bool isMidiEffect() const override          { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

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
        s.engine    = static_cast<int> (std::lround (ptrs.engine->load (std::memory_order_relaxed)));
        s.routing   = static_cast<int> (std::lround (ptrs.routing->load (std::memory_order_relaxed)));
        s.sync      = ptrs.sync->load (std::memory_order_relaxed) > 0.5f;
        s.hold      = ptrs.hold->load (std::memory_order_relaxed) > 0.5f;
        s.divL      = static_cast<int> (std::lround (ptrs.divL->load (std::memory_order_relaxed)));
        s.divR      = static_cast<int> (std::lround (ptrs.divR->load (std::memory_order_relaxed)));
        s.timeMs    = ptrs.timeMs->load (std::memory_order_relaxed);
        s.lrOffset  = ptrs.lrOffset->load (std::memory_order_relaxed);
        s.feedback  = ptrs.feedback->load (std::memory_order_relaxed);
        s.drive     = ptrs.drive->load (std::memory_order_relaxed);
        s.lowCut    = ptrs.lowCut->load (std::memory_order_relaxed);
        s.highCut   = ptrs.highCut->load (std::memory_order_relaxed);
        s.modDepth  = ptrs.modDepth->load (std::memory_order_relaxed);
        s.modRate   = ptrs.modRate->load (std::memory_order_relaxed);
        s.diffusion = ptrs.diffusion->load (std::memory_order_relaxed);
        s.duck      = ptrs.duck->load (std::memory_order_relaxed);
        s.width     = ptrs.width->load (std::memory_order_relaxed);
        s.mix       = ptrs.mix->load (std::memory_order_relaxed);
        s.outDb     = ptrs.outDb->load (std::memory_order_relaxed);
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
        setP (ParamIDs::engine, static_cast<float> (s.engine));
        setP (routing, static_cast<float> (s.routing));
        setP (sync, s.sync ? 1.0f : 0.0f);
        setP (hold, s.hold ? 1.0f : 0.0f);
        setP (divL, static_cast<float> (s.divL));
        setP (divR, static_cast<float> (s.divR));
        setP (timeMs, s.timeMs);
        setP (lrOffset, s.lrOffset);
        setP (feedback, s.feedback);
        setP (drive, s.drive);
        setP (lowCut, s.lowCut);
        setP (highCut, s.highCut);
        setP (modDepth, s.modDepth);
        setP (modRate, s.modRate);
        setP (diffusion, s.diffusion);
        setP (duck, s.duck);
        setP (width, s.width);
        setP (mix, s.mix);
        setP (outDb, s.outDb);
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
    float getWetPeakL() const noexcept { return wetPeakLAtom.load (std::memory_order_relaxed); }
    float getWetPeakR() const noexcept { return wetPeakRAtom.load (std::memory_order_relaxed); }
    float getDuckGr()   const noexcept { return duckGrAtom.load (std::memory_order_relaxed); }
    float getEffMsL()   const noexcept { return effMsLAtom.load (std::memory_order_relaxed); }
    float getEffMsR()   const noexcept { return effMsRAtom.load (std::memory_order_relaxed); }

    juce::AudioProcessorValueTreeState apvts;

private:
    void cachePtrs()
    {
        using namespace ParamIDs;
        ptrs.engine    = apvts.getRawParameterValue (ParamIDs::engine);
        ptrs.routing   = apvts.getRawParameterValue (routing);
        ptrs.sync      = apvts.getRawParameterValue (sync);
        ptrs.hold      = apvts.getRawParameterValue (hold);
        ptrs.divL      = apvts.getRawParameterValue (divL);
        ptrs.divR      = apvts.getRawParameterValue (divR);
        ptrs.timeMs    = apvts.getRawParameterValue (timeMs);
        ptrs.lrOffset  = apvts.getRawParameterValue (lrOffset);
        ptrs.feedback  = apvts.getRawParameterValue (feedback);
        ptrs.drive     = apvts.getRawParameterValue (drive);
        ptrs.lowCut    = apvts.getRawParameterValue (lowCut);
        ptrs.highCut   = apvts.getRawParameterValue (highCut);
        ptrs.modDepth  = apvts.getRawParameterValue (modDepth);
        ptrs.modRate   = apvts.getRawParameterValue (modRate);
        ptrs.diffusion = apvts.getRawParameterValue (diffusion);
        ptrs.duck      = apvts.getRawParameterValue (duck);
        ptrs.width     = apvts.getRawParameterValue (width);
        ptrs.mix       = apvts.getRawParameterValue (mix);
        ptrs.outDb     = apvts.getRawParameterValue (outDb);
    }

    struct Ptrs
    {
        std::atomic<float>* engine = nullptr; std::atomic<float>* routing = nullptr;
        std::atomic<float>* sync = nullptr; std::atomic<float>* hold = nullptr;
        std::atomic<float>* divL = nullptr; std::atomic<float>* divR = nullptr;
        std::atomic<float>* timeMs = nullptr; std::atomic<float>* lrOffset = nullptr;
        std::atomic<float>* feedback = nullptr; std::atomic<float>* drive = nullptr;
        std::atomic<float>* lowCut = nullptr; std::atomic<float>* highCut = nullptr;
        std::atomic<float>* modDepth = nullptr; std::atomic<float>* modRate = nullptr;
        std::atomic<float>* diffusion = nullptr; std::atomic<float>* duck = nullptr;
        std::atomic<float>* width = nullptr; std::atomic<float>* mix = nullptr;
        std::atomic<float>* outDb = nullptr;
    } ptrs;

    DelayEngine engine;
    double lastBpm = 120.0;
    int curProg = 0;
    mutable juce::CriticalSection nameLock;
    juce::String presetName { "Vocal 1/8D Ping-Pong" };

    std::atomic<float> outPeakLAtom { 0.0f }, outPeakRAtom { 0.0f };
    std::atomic<float> wetPeakLAtom { 0.0f }, wetPeakRAtom { 0.0f };
    std::atomic<float> duckGrAtom { 0.0f }, effMsLAtom { 375.0f }, effMsRAtom { 375.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DelayAudioProcessor)
};
} // namespace finsta_delay

