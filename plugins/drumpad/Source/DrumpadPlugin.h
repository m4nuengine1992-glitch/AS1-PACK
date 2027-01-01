#pragma once

#include <JuceHeader.h>
#include "DrumpadParams.h"
#include "DrumpadDsp.h"
#include "DrumpadKits.h"

#include <array>
#include <atomic>
#include <memory>

namespace finsta_drumpad
{
class DrumpadAudioProcessorEditor;

class DrumpadAudioProcessor final : public juce::AudioProcessor
{
public:
    DrumpadAudioProcessor()
        : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          apvts (*this, nullptr, "FinstaDrumpadState", createLayout())
    {
        cachePtrs();
        applyMidiLayout (MidiLayout::MpcC1);
        loadFactoryKit (0);
    }

    ~DrumpadAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int) override
    {
        sr = sampleRate > 1.0 ? sampleRate : 44100.0;
        busFx.prepare (sr);
        for (auto& v : voices) v.active = false;
    }

    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        const juce::ScopedNoDenormals noDenormals;
        buffer.clear();
        const int numSamples = buffer.getNumSamples();
        if (numSamples <= 0 || buffer.getNumChannels() < 2)
            return;

        // Panic flush
        if (pendingPanic.exchange (false, std::memory_order_acq_rel))
        {
            for (auto& v : voices) { v.active = false; v.sample.reset(); }
            busFx.reset();
        }

        // Snapshot pad configs & samples safely (brief try-lock or copy under spin-fast lock)
        std::array<PadConfig, kNumPads> localPads;
        std::array<std::shared_ptr<const SampleBuffer>, kNumPads> localSamples;
        bool anySolo = false;
        {
            const juce::ScopedLock sl (padLock);
            localPads = pads;
            localSamples = padSamples;
        }
        for (const auto& pc : localPads)
            if (pc.solo) { anySolo = true; break; }

        // Handle UI pad audition trigger
        const int uiTrig = pendingUiPad.exchange (-1, std::memory_order_acq_rel);
        if (uiTrig >= 0 && uiTrig < kNumPads)
        {
            const float vel = pendingUiVel.load (std::memory_order_relaxed);
            triggerPad (uiTrig, localPads[static_cast<size_t> (uiTrig)].midiNote, vel, localPads, localSamples, anySolo);
        }

        const auto m = readMaster();

        // Process sample-accurately across MIDI events
        auto* outL = buffer.getWritePointer (0);
        auto* outR = buffer.getWritePointer (1);

        int cursor = 0;
        for (const auto meta : midi)
        {
            const int evPos = juce::jlimit (0, numSamples, meta.samplePosition);
            if (evPos > cursor)
            {
                renderRange (outL, outR, cursor, evPos, m);
                cursor = evPos;
            }
            handleMidiMessage (meta.getMessage(), localPads, localSamples, anySolo);
        }
        if (cursor < numSamples)
            renderRange (outL, outR, cursor, numSamples, m);

        // Peak meters + pad flash decay
        float pL = 0.0f, pR = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            pL = juce::jmax (pL, std::abs (outL[i]));
            pR = juce::jmax (pR, std::abs (outR[i]));
        }
        peakL.store (pL, std::memory_order_relaxed);
        peakR.store (pR, std::memory_order_relaxed);

        // Track active playhead for selected pad UI visualization
        const int sel = selectedPadAtom.load (std::memory_order_relaxed);
        float ph = -1.0f;
        uint64_t bestAge = 0;
        for (const auto& v : voices)
        {
            if (v.active && v.padIndex == sel && v.sample != nullptr && v.sample->audio.getNumSamples() > 0 && v.age >= bestAge)
            {
                bestAge = v.age;
                ph = static_cast<float> (v.pos / static_cast<double> (v.sample->audio.getNumSamples()));
            }
        }
        selectedPlayhead.store (ph, std::memory_order_relaxed);
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "DRUMPAD"; }
    bool acceptsMidi() const override           { return true; }
    bool producesMidi() const override          { return false; }
    bool isMidiEffect() const override          { return false; }
    double getTailLengthSeconds() const override { return 3.5; }

    int getNumPrograms() override { return static_cast<int> (getFactoryKits().size()); }
    int getCurrentProgram() override { return curKitIndex; }
    void setCurrentProgram (int index) override { loadFactoryKit (index); }
    const juce::String getProgramName (int index) override
    {
        const auto& kits = getFactoryKits();
        return (index >= 0 && index < static_cast<int> (kits.size())) ? kits[static_cast<size_t> (index)].name : juce::String{};
    }
    void changeProgramName (int, const juce::String&) override {}

    // Full state persistence including EVERY pad's MIDI note, sound sculpting, AND embedded custom samples!
    void getStateInformation (juce::MemoryBlock& dest) override
    {
        auto root = apvts.copyState();
        root.setProperty ("kitName", getCurrentKitName(), nullptr);
        root.setProperty ("kitIndex", curKitIndex, nullptr);

        juce::ValueTree padsTree ("Pads");
        std::array<PadConfig, kNumPads> copyPads;
        std::array<std::shared_ptr<const SampleBuffer>, kNumPads> copySamples;
        {
            const juce::ScopedLock sl (padLock);
            copyPads = pads;
            copySamples = padSamples;
        }

        for (int i = 0; i < kNumPads; ++i)
        {
            const auto& pc = copyPads[static_cast<size_t> (i)];
            juce::ValueTree pt ("Pad");
            pt.setProperty ("idx", i, nullptr);
            pt.setProperty ("midiNote", pc.midiNote, nullptr);
            pt.setProperty ("soundIndex", pc.soundIndex, nullptr);
            pt.setProperty ("name", pc.name, nullptr);
            pt.setProperty ("customPath", pc.customPath, nullptr);
            pt.setProperty ("volumeDb", pc.volumeDb, nullptr);
            pt.setProperty ("pan", pc.pan, nullptr);
            pt.setProperty ("tune", pc.tune, nullptr);
            pt.setProperty ("startFrac", pc.startFrac, nullptr);
            pt.setProperty ("endFrac", pc.endFrac, nullptr);
            pt.setProperty ("attackSec", pc.attackSec, nullptr);
            pt.setProperty ("decaySec", pc.decaySec, nullptr);
            pt.setProperty ("filterHz", pc.filterHz, nullptr);
            pt.setProperty ("filterRes", pc.filterRes, nullptr);
            pt.setProperty ("drive", pc.drive, nullptr);
            pt.setProperty ("verbSend", pc.verbSend, nullptr);
            pt.setProperty ("dlySend", pc.dlySend, nullptr);
            pt.setProperty ("chokeGroup", pc.chokeGroup, nullptr);
            pt.setProperty ("oneShot", pc.oneShot, nullptr);
            pt.setProperty ("reverse", pc.reverse, nullptr);
            pt.setProperty ("chromatic", pc.chromatic, nullptr);
            pt.setProperty ("mute", pc.mute, nullptr);
            pt.setProperty ("solo", pc.solo, nullptr);

            // Embed custom sample audio directly in plugin state (up to 4 MB WAV) so it works everywhere!
            if (pc.soundIndex < 0 && copySamples[static_cast<size_t> (i)] != nullptr)
            {
                const auto& sb = *copySamples[static_cast<size_t> (i)];
                if (sb.audio.getNumSamples() > 0 && sb.audio.getNumSamples() <= 44100 * 12)
                {
                    juce::MemoryBlock wavBytes;
                    {
                        std::unique_ptr<juce::OutputStream> memOut = std::make_unique<juce::MemoryOutputStream> (wavBytes, false);
                        juce::WavAudioFormat wav;
                        auto writer = wav.createWriterFor (memOut, juce::AudioFormatWriterOptions{}
                                                                       .withSampleRate (sb.sampleRate)
                                                                       .withNumChannels (2)
                                                                       .withBitsPerSample (16));
                        if (writer != nullptr)
                            writer->writeFromAudioSampleBuffer (sb.audio, 0, sb.audio.getNumSamples());
                    }
                    if (wavBytes.getSize() > 44 && wavBytes.getSize() <= 4 * 1024 * 1024)
                        pt.setProperty ("embeddedWav", wavBytes.toBase64Encoding(), nullptr);
                }
            }
            padsTree.appendChild (pt, nullptr);
        }
        root.appendChild (padsTree, nullptr);

        if (auto xml = root.createXml())
            copyXmlToBinary (*xml, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        auto xml = getXmlFromBinary (data, size);
        if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
            return;

        auto tree = juce::ValueTree::fromXml (*xml);
        if (tree.hasProperty ("kitName"))
            setCurrentKitName (tree.getProperty ("kitName").toString());
        if (tree.hasProperty ("kitIndex"))
            curKitIndex = static_cast<int> (tree.getProperty ("kitIndex"));

        auto padsTree = tree.getChildWithName ("Pads");
        if (padsTree.isValid())
        {
            std::array<PadConfig, kNumPads> loadedPads;
            std::array<std::shared_ptr<const SampleBuffer>, kNumPads> loadedSamples;
            {
                const juce::ScopedLock sl (padLock);
                loadedPads = pads;
                loadedSamples = padSamples;
            }
            for (int c = 0; c < padsTree.getNumChildren(); ++c)
            {
                auto pt = padsTree.getChild (c);
                const int i = static_cast<int> (pt.getProperty ("idx", c));
                if (i < 0 || i >= kNumPads) continue;
                auto& pc = loadedPads[static_cast<size_t> (i)];
                pc.midiNote   = juce::jlimit (0, 127, static_cast<int> (pt.getProperty ("midiNote", 36 + i)));
                pc.soundIndex = static_cast<int> (pt.getProperty ("soundIndex", 0));
                pc.name       = pt.getProperty ("name", pc.name).toString();
                pc.customPath = pt.getProperty ("customPath", "").toString();
                pc.volumeDb   = static_cast<float> (pt.getProperty ("volumeDb", 0.0f));
                pc.pan        = static_cast<float> (pt.getProperty ("pan", 0.0f));
                pc.tune       = static_cast<float> (pt.getProperty ("tune", 0.0f));
                pc.startFrac  = static_cast<float> (pt.getProperty ("startFrac", 0.0f));
                pc.endFrac    = static_cast<float> (pt.getProperty ("endFrac", 1.0f));
                pc.attackSec  = static_cast<float> (pt.getProperty ("attackSec", 0.001f));
                pc.decaySec   = static_cast<float> (pt.getProperty ("decaySec", 1.8f));
                pc.filterHz   = static_cast<float> (pt.getProperty ("filterHz", 19500.0f));
                pc.filterRes  = static_cast<float> (pt.getProperty ("filterRes", 0.10f));
                pc.drive      = static_cast<float> (pt.getProperty ("drive", 0.0f));
                pc.verbSend   = static_cast<float> (pt.getProperty ("verbSend", 0.0f));
                pc.dlySend    = static_cast<float> (pt.getProperty ("dlySend", 0.0f));
                pc.chokeGroup = static_cast<int> (pt.getProperty ("chokeGroup", 0));
                pc.oneShot    = static_cast<bool> (pt.getProperty ("oneShot", true));
                pc.reverse    = static_cast<bool> (pt.getProperty ("reverse", false));
                pc.chromatic  = static_cast<bool> (pt.getProperty ("chromatic", false));
                pc.mute       = static_cast<bool> (pt.getProperty ("mute", false));
                pc.solo       = static_cast<bool> (pt.getProperty ("solo", false));

                if (pc.soundIndex >= 0 && pc.soundIndex < kNumFactorySounds)
                {
                    loadedSamples[static_cast<size_t> (i)] = FactorySampleBank::getSound (pc.soundIndex);
                }
                else
                {
                    std::shared_ptr<const SampleBuffer> custom;
                    if (pt.hasProperty ("embeddedWav"))
                    {
                        juce::MemoryBlock decoded;
                        if (decoded.fromBase64Encoding (pt.getProperty ("embeddedWav").toString()))
                            custom = FactorySampleBank::loadFromMemoryWav (decoded.getData(), decoded.getSize(), pc.name, pc.customPath);
                    }
                    if (custom == nullptr && pc.customPath.isNotEmpty())
                        custom = FactorySampleBank::loadUserAudioFile (juce::File (pc.customPath));
                    loadedSamples[static_cast<size_t> (i)] = custom != nullptr ? custom : FactorySampleBank::getSound (0);
                }
            }
            {
                const juce::ScopedLock sl (padLock);
                pads = loadedPads;
                padSamples = loadedSamples;
            }
            tree.removeChild (padsTree, nullptr);
        }

        apvts.replaceState (tree);
        uiRevision.fetch_add (1, std::memory_order_release);
    }

    // --- Public Studio API for Editor & Tests ---
    MasterSnapshot readMaster() const noexcept
    {
        MasterSnapshot m;
        m.busPunch = ptrs.busPunch->load (std::memory_order_relaxed);
        m.busClip  = ptrs.busClip->load (std::memory_order_relaxed);
        m.verbMix  = ptrs.verbMix->load (std::memory_order_relaxed);
        m.verbSize = ptrs.verbSize->load (std::memory_order_relaxed);
        m.dlyMix   = ptrs.dlyMix->load (std::memory_order_relaxed);
        m.dlyTime  = ptrs.dlyTime->load (std::memory_order_relaxed);
        m.dlyFb    = ptrs.dlyFb->load (std::memory_order_relaxed);
        m.outDb    = ptrs.outDb->load (std::memory_order_relaxed);
        return m;
    }

    PadConfig getPadConfig (int padIdx) const
    {
        const juce::ScopedLock sl (padLock);
        return pads[static_cast<size_t> (juce::jlimit (0, kNumPads - 1, padIdx))];
    }

    std::shared_ptr<const SampleBuffer> getPadSample (int padIdx) const
    {
        const juce::ScopedLock sl (padLock);
        return padSamples[static_cast<size_t> (juce::jlimit (0, kNumPads - 1, padIdx))];
    }

    void updatePadConfig (int padIdx, const PadConfig& cfg)
    {
        if (padIdx < 0 || padIdx >= kNumPads) return;
        {
            const juce::ScopedLock sl (padLock);
            pads[static_cast<size_t> (padIdx)] = cfg;
        }
        uiRevision.fetch_add (1, std::memory_order_release);
    }

    void setPadFactorySound (int padIdx, int soundIdx)
    {
        if (padIdx < 0 || padIdx >= kNumPads || soundIdx < 0 || soundIdx >= kNumFactorySounds) return;
        auto sample = FactorySampleBank::getSound (soundIdx);
        const auto& info = getFactorySoundList()[static_cast<size_t> (soundIdx)];
        {
            const juce::ScopedLock sl (padLock);
            auto& pc = pads[static_cast<size_t> (padIdx)];
            pc.soundIndex = soundIdx;
            pc.name = info.name;
            pc.customPath = {};
            pc.startFrac = 0.0f;
            pc.endFrac = 1.0f;
            pc.chokeGroup = info.defaultChoke;
            padSamples[static_cast<size_t> (padIdx)] = std::move (sample);
        }
        uiRevision.fetch_add (1, std::memory_order_release);
    }

    bool loadCustomSampleOnPad (int padIdx, const juce::File& file)
    {
        if (padIdx < 0 || padIdx >= kNumPads) return false;
        auto sample = FactorySampleBank::loadUserAudioFile (file);
        if (sample == nullptr) return false;
        {
            const juce::ScopedLock sl (padLock);
            auto& pc = pads[static_cast<size_t> (padIdx)];
            pc.soundIndex = -1;
            pc.name = sample->name;
            pc.customPath = sample->sourcePath;
            pc.startFrac = 0.0f;
            pc.endFrac = 1.0f;
            padSamples[static_cast<size_t> (padIdx)] = std::move (sample);
        }
        uiRevision.fetch_add (1, std::memory_order_release);
        return true;
    }

    void loadFactoryKit (int kitIndex)
    {
        const auto& kits = getFactoryKits();
        if (kits.empty()) return;
        curKitIndex = juce::jlimit (0, static_cast<int> (kits.size()) - 1, kitIndex);
        const auto& kit = kits[static_cast<size_t> (curKitIndex)];

        for (int i = 0; i < kNumPads; ++i)
        {
            const int sIdx = kit.sounds[static_cast<size_t> (i)];
            auto sample = FactorySampleBank::getSound (sIdx);
            const auto& info = getFactorySoundList()[static_cast<size_t> (sIdx)];
            const juce::ScopedLock sl (padLock);
            auto& pc = pads[static_cast<size_t> (i)];
            const int keepNote = pc.midiNote;
            pc = PadConfig{};
            pc.midiNote = keepNote;
            pc.soundIndex = sIdx;
            pc.name = info.name;
            pc.chokeGroup = info.defaultChoke;
            // Subtle tasteful send defaults on snares/claps/synths
            if (juce::String (info.category) == "Snares" || juce::String (info.category) == "Claps")
                pc.verbSend = 0.22f;
            else if (juce::String (info.category) == "Synths")
                { pc.verbSend = 0.30f; pc.dlySend = 0.25f; }
            padSamples[static_cast<size_t> (i)] = std::move (sample);
        }

        auto setP = [this] (const char* id, float v)
        {
            if (auto* param = apvts.getParameter (id))
                param->setValueNotifyingHost (apvts.getParameterRange (id).convertTo0to1 (v));
        };
        setP (ParamIDs::busPunch, kit.master.busPunch);
        setP (ParamIDs::busClip,  kit.master.busClip);
        setP (ParamIDs::verbMix,  kit.master.verbMix);
        setP (ParamIDs::dlyMix,   kit.master.dlyMix);

        setCurrentKitName (kit.name);
        uiRevision.fetch_add (1, std::memory_order_release);
    }

    void applyMidiLayout (MidiLayout layout)
    {
        const auto notes = getMidiLayoutNotes (layout);
        {
            const juce::ScopedLock sl (padLock);
            for (int i = 0; i < kNumPads; ++i)
                pads[static_cast<size_t> (i)].midiNote = notes[static_cast<size_t> (i)];
        }
        uiRevision.fetch_add (1, std::memory_order_release);
    }

    void triggerPadFromUI (int padIdx, float velocity = 0.90f) noexcept
    {
        pendingUiVel.store (juce::jlimit (0.1f, 1.0f, velocity), std::memory_order_relaxed);
        pendingUiPad.store (padIdx, std::memory_order_release);
    }

    void panicStopAll() noexcept { pendingPanic.store (true, std::memory_order_release); }

    void setMidiLearnPad (int padIdx) noexcept { midiLearnPad.store (padIdx, std::memory_order_release); }
    int  getMidiLearnPad() const noexcept      { return midiLearnPad.load (std::memory_order_acquire); }

    void setSelectedPad (int padIdx) noexcept  { selectedPadAtom.store (juce::jlimit (0, kNumPads - 1, padIdx), std::memory_order_relaxed); }
    int  getSelectedPad() const noexcept       { return selectedPadAtom.load (std::memory_order_relaxed); }

    float consumePadActivity (int padIdx) noexcept
    {
        if (padIdx < 0 || padIdx >= kNumPads) return 0.0f;
        return padActivity[static_cast<size_t> (padIdx)].exchange (0.0f, std::memory_order_relaxed);
    }

    float getPeakL() const noexcept            { return peakL.load (std::memory_order_relaxed); }
    float getPeakR() const noexcept            { return peakR.load (std::memory_order_relaxed); }
    float getSelectedPlayhead() const noexcept { return selectedPlayhead.load (std::memory_order_relaxed); }
    uint32_t getUiRevision() const noexcept    { return uiRevision.load (std::memory_order_acquire); }

    juce::String getCurrentKitName() const { const juce::ScopedLock sl (nameLock); return kitName; }
    void setCurrentKitName (const juce::String& n) { const juce::ScopedLock sl (nameLock); kitName = n; }

    juce::AudioProcessorValueTreeState apvts;

private:
    void cachePtrs()
    {
        using namespace ParamIDs;
        ptrs.busPunch = apvts.getRawParameterValue (busPunch);
        ptrs.busClip  = apvts.getRawParameterValue (busClip);
        ptrs.verbMix  = apvts.getRawParameterValue (verbMix);
        ptrs.verbSize = apvts.getRawParameterValue (verbSize);
        ptrs.dlyMix   = apvts.getRawParameterValue (dlyMix);
        ptrs.dlyTime  = apvts.getRawParameterValue (dlyTime);
        ptrs.dlyFb    = apvts.getRawParameterValue (dlyFb);
        ptrs.outDb    = apvts.getRawParameterValue (outDb);
    }

    void handleMidiMessage (const juce::MidiMessage& msg,
                            std::array<PadConfig, kNumPads>& localPads,
                            const std::array<std::shared_ptr<const SampleBuffer>, kNumPads>& localSamples,
                            bool anySolo) noexcept
    {
        if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            for (auto& v : voices) v.choking = true;
            return;
        }

        if (msg.isNoteOn())
        {
            const int note = msg.getNoteNumber();
            const float vel = msg.getFloatVelocity();

            // MIDI Learn interception
            const int learnPad = midiLearnPad.exchange (-1, std::memory_order_acq_rel);
            if (learnPad >= 0 && learnPad < kNumPads)
            {
                {
                    const juce::ScopedLock sl (padLock);
                    pads[static_cast<size_t> (learnPad)].midiNote = note;
                }
                localPads[static_cast<size_t> (learnPad)].midiNote = note;
                uiRevision.fetch_add (1, std::memory_order_release);
            }

            // 1) Trigger any pad directly mapped to this MIDI note
            bool matchedDirect = false;
            for (int p = 0; p < kNumPads; ++p)
            {
                if (localPads[static_cast<size_t> (p)].midiNote == note)
                {
                    triggerPad (p, note, vel, localPads, localSamples, anySolo);
                    matchedDirect = true;
                }
            }

            // 2) If any pad has Chromatic Mode enabled, also play it pitched across all keys!
            for (int p = 0; p < kNumPads; ++p)
            {
                if (localPads[static_cast<size_t> (p)].chromatic && (! matchedDirect || localPads[static_cast<size_t> (p)].midiNote != note))
                    triggerPad (p, note, vel, localPads, localSamples, anySolo);
            }
        }
        else if (msg.isNoteOff())
        {
            const int note = msg.getNoteNumber();
            for (auto& v : voices)
                if (v.active && ! v.oneShot && v.midiNote == note)
                    v.released = true;
        }
    }

    void triggerPad (int padIdx, int playedNote, float vel,
                     const std::array<PadConfig, kNumPads>& localPads,
                     const std::array<std::shared_ptr<const SampleBuffer>, kNumPads>& localSamples,
                     bool anySolo) noexcept
    {
        const auto& pc = localPads[static_cast<size_t> (padIdx)];
        if (pc.mute || (anySolo && ! pc.solo))
            return;
        const auto& sb = localSamples[static_cast<size_t> (padIdx)];
        if (sb == nullptr || sb->audio.getNumSamples() <= 0)
            return;

        padActivity[static_cast<size_t> (padIdx)].store (juce::jmax (0.25f, vel), std::memory_order_relaxed);

        // Choke matching group (or self-choke in chromatic mode so 808 glides cleanly)
        const int effChoke = pc.chokeGroup > 0 ? pc.chokeGroup : (pc.chromatic ? 99 + padIdx : 0);
        if (effChoke > 0)
        {
            for (auto& v : voices)
                if (v.active && v.chokeGroup == effChoke)
                    v.choking = true;
        }

        // Allocate voice (free or oldest)
        DrumVoice* slot = nullptr;
        uint64_t oldestAge = UINT64_MAX;
        for (auto& v : voices)
        {
            if (! v.active) { slot = &v; break; }
            if (v.age < oldestAge) { oldestAge = v.age; slot = &v; }
        }
        if (slot == nullptr) return;

        const double totalFrames = static_cast<double> (sb->audio.getNumSamples());
        const double sF = juce::jlimit (0.0, totalFrames - 2.0, static_cast<double> (pc.startFrac) * totalFrames);
        const double eF = juce::jlimit (sF + 2.0, totalFrames, static_cast<double> (pc.endFrac) * totalFrames);
        const double chromaticSemi = pc.chromatic ? static_cast<double> (playedNote - pc.midiNote) : 0.0;
        const double totalSemi = static_cast<double> (pc.tune) + chromaticSemi;
        const double pitchRatio = std::pow (2.0, totalSemi / 12.0) * (sb->sampleRate / sr);

        slot->active = true;
        slot->padIndex = padIdx;
        slot->midiNote = playedNote;
        slot->chokeGroup = effChoke;
        slot->oneShot = pc.oneShot;
        slot->reverse = pc.reverse;
        slot->choking = false;
        slot->released = false;
        slot->sample = sb;
        slot->startFrame = sF;
        slot->endFrame = eF;
        slot->pos = pc.reverse ? (eF - 1.001) : sF;
        slot->step = pitchRatio;
        slot->vel = juce::jlimit (0.05f, 1.0f, vel);

        const float volG = juce::Decibels::decibelsToGain (pc.volumeDb) * (0.25f + 0.75f * slot->vel);
        const float panAngle = (juce::jlimit (-1.0f, 1.0f, pc.pan) + 1.0f) * 0.25f * juce::MathConstants<float>::pi;
        slot->gainL = volG * std::cos (panAngle) * 1.4142135f;
        slot->gainR = volG * std::sin (panAngle) * 1.4142135f;
        slot->verbSend = pc.verbSend;
        slot->dlySend  = pc.dlySend;
        slot->drive    = pc.drive;

        slot->env = (pc.attackSec <= 0.002f) ? 1.0f : 0.0f;
        slot->atkStep = 1.0f / static_cast<float> (juce::jmax (1.0, static_cast<double> (pc.attackSec) * sr));
        slot->decCoef = std::exp (-4.6f / static_cast<float> (juce::jmax (0.015, static_cast<double> (pc.decaySec) * sr)));
        slot->chokeGain = 1.0f;
        slot->chokeStep = 1.0f / static_cast<float> (juce::jmax (16.0, 0.005 * sr));

        slot->filterOn = pc.filterHz < 19000.0f;
        if (slot->filterOn)
        {
            const float fc = juce::jlimit (80.0f, static_cast<float> (sr * 0.45), pc.filterHz);
            slot->fG = std::tan (juce::MathConstants<float>::pi * fc / static_cast<float> (sr));
            slot->fK = 2.0f - 1.85f * juce::jlimit (0.0f, 0.92f, pc.filterRes);
        }
        slot->ic1L = slot->ic2L = slot->ic1R = slot->ic2R = 0.0f;
        slot->age = ++voiceCounter;
    }

    void renderRange (float* outL, float* outR, int start, int end, const MasterSnapshot& m) noexcept
    {
        for (int i = start; i < end; ++i)
        {
            float sumL = 0.0f, sumR = 0.0f;
            float vInL = 0.0f, vInR = 0.0f;
            float dInL = 0.0f, dInR = 0.0f;

            for (auto& v : voices)
            {
                if (! v.active || v.sample == nullptr) continue;
                const auto& audio = v.sample->audio;
                const int nFrames = audio.getNumSamples();
                if (v.pos < v.startFrame || v.pos >= v.endFrame - 1.0 || v.pos < 0.0 || v.pos >= nFrames - 1)
                {
                    v.active = false;
                    continue;
                }

                const int idx = static_cast<int> (v.pos);
                const float frac = static_cast<float> (v.pos - static_cast<double> (idx));
                const float* chL = audio.getReadPointer (0);
                const float* chR = audio.getReadPointer (1);
                float sL = chL[idx] + (chL[idx + 1] - chL[idx]) * frac;
                float sR = chR[idx] + (chR[idx + 1] - chR[idx]) * frac;

                // Per-voice filter
                if (v.filterOn)
                {
                    const float a1 = 1.0f / (1.0f + v.fG * (v.fG + v.fK));
                    const float a2 = v.fG * a1;
                    const float a3 = v.fG * a2;
                    auto svf = [&] (float x, float& ic1, float& ic2) noexcept
                    {
                        const float v3 = x - ic2;
                        const float v1 = a1 * ic1 + a2 * v3;
                        const float v2 = ic2 + a2 * ic1 + a3 * v3;
                        ic1 = 2.0f * v1 - ic1;
                        ic2 = 2.0f * v2 - ic2;
                        return v2;
                    };
                    sL = svf (sL, v.ic1L, v.ic2L);
                    sR = svf (sR, v.ic1R, v.ic2R);
                }

                // Per-voice Punch / Saturation drive
                if (v.drive > 0.005f)
                {
                    const float g = 1.0f + v.drive * 4.0f;
                    const float norm = 1.0f / std::tanh (g);
                    sL = std::tanh (sL * g) * norm;
                    sR = std::tanh (sR * g) * norm;
                }

                // Attack / Decay / Gate / Choke envelope
                if (v.env < 1.0f && ! v.released)
                    v.env = juce::jmin (1.0f, v.env + v.atkStep);
                else
                    v.env *= v.released ? 0.992f : v.decCoef;

                if (v.choking)
                {
                    v.chokeGain -= v.chokeStep;
                    if (v.chokeGain <= 0.0f) { v.active = false; continue; }
                }
                if (v.env < 1.0e-4f) { v.active = false; continue; }

                const float amp = v.env * v.chokeGain;
                const float oL = sL * v.gainL * amp;
                const float oR = sR * v.gainR * amp;

                sumL += oL;
                sumR += oR;
                vInL += oL * v.verbSend;
                vInR += oR * v.verbSend;
                dInL += oL * v.dlySend;
                dInR += oR * v.dlySend;

                v.pos += v.reverse ? -v.step : v.step;
            }

            busFx.process (sumL, sumR, vInL, vInR, dInL, dInR, m);
            outL[i] = sumL;
            outR[i] = sumR;
        }
    }

    struct Ptrs
    {
        std::atomic<float>* busPunch = nullptr; std::atomic<float>* busClip = nullptr;
        std::atomic<float>* verbMix  = nullptr; std::atomic<float>* verbSize = nullptr;
        std::atomic<float>* dlyMix   = nullptr; std::atomic<float>* dlyTime = nullptr;
        std::atomic<float>* dlyFb    = nullptr; std::atomic<float>* outDb = nullptr;
    } ptrs;

    double sr = 44100.0;
    mutable juce::CriticalSection padLock, nameLock;
    std::array<PadConfig, kNumPads> pads {};
    std::array<std::shared_ptr<const SampleBuffer>, kNumPads> padSamples {};
    std::array<DrumVoice, kMaxVoices> voices {};
    uint64_t voiceCounter = 0;
    DrumBusFx busFx;

    int curKitIndex = 0;
    juce::String kitName { "Trap 808" };

    std::atomic<int> pendingUiPad { -1 };
    std::atomic<float> pendingUiVel { 0.90f };
    std::atomic<bool> pendingPanic { false };
    std::atomic<int> midiLearnPad { -1 };
    std::atomic<int> selectedPadAtom { 0 };
    std::atomic<uint32_t> uiRevision { 1 };
    std::atomic<float> peakL { 0.0f }, peakR { 0.0f }, selectedPlayhead { -1.0f };
    std::array<std::atomic<float>, kNumPads> padActivity {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumpadAudioProcessor)
};
} // namespace finsta_drumpad

