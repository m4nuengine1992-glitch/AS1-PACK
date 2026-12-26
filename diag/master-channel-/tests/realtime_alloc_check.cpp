#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M Master Channel"
#endif
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include <atomic>
#include <cstdlib>
#include <cmath>
#include <iostream>
#include <memory>
#include <new>

namespace
{
std::atomic<bool> tracking { false };
std::atomic<unsigned long long> allocations { 0 };

void resetAndTrack()
{
    allocations.store(0, std::memory_order_relaxed);
    tracking.store(true, std::memory_order_release);
}

unsigned long long stopTracking()
{
    tracking.store(false, std::memory_order_release);
    return allocations.load(std::memory_order_relaxed);
}

void fill(juce::AudioBuffer<float>& buffer, int blockIndex)
{
    for (int c = 0; c < buffer.getNumChannels(); ++c)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            buffer.setSample(c, i, 0.1f * std::sin(0.013f * (float) (i + blockIndex * 17 + c * 3)));
}

bool runCase(M4NUMasterChannelAudioProcessor& processor, double sampleRate,
    int preparedBlockSize, int channels, int callbackBlockSize, const char* label,
    float limiterLookaheadMs = 20.0f)
{
    if (auto* parameter = processor.parameters.getParameter("limiterAttack"))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(limiterLookaheadMs));
    processor.prepareToPlay(sampleRate, preparedBlockSize);
    juce::AudioBuffer<float> buffer(channels, callbackBlockSize);
    juce::MidiBuffer midi;
    for (int i = 0; i < 16; ++i)
    {
        fill(buffer, i);
        processor.processBlock(buffer, midi);
    }

    resetAndTrack();
    for (int i = 0; i < 128; ++i)
    {
        fill(buffer, i + 16);
        processor.processBlock(buffer, midi);
    }
    const auto count = stopTracking();
    std::cout << label << " allocations=" << count << "\n";
    return count == 0;
}
}

void* operator new(std::size_t size)
{
    if (tracking.load(std::memory_order_relaxed))
        allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size)
{
    if (tracking.load(std::memory_order_relaxed))
        allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    // Larger than the default 1 MB stack, so it has to live on the heap.
    auto owner = std::make_unique<M4NUMasterChannelAudioProcessor>();
    auto& processor = *owner;
    bool passed = true;

    passed = runCase(processor, 44100.0, 512, 2, 64, "stereo_44k_block64") && passed;
    passed = runCase(processor, 48000.0, 512, 2, 512, "stereo_48k_block512") && passed;
    passed = runCase(processor, 96000.0, 2048, 2, 2048, "stereo_96k_block2048") && passed;
    passed = runCase(processor, 48000.0, 512, 1, 512, "mono_48k_block512") && passed;
    passed = runCase(processor, 48000.0, 512, 2, 9000, "stereo_oversized_block9000") && passed;
    passed = runCase(processor, 192000.0, 512, 2, 64, "stereo_192k_block64_lookahead20ms") && passed;
    passed = runCase(processor, 384000.0, 512, 2, 64, "stereo_384k_block64_lookahead20ms") && passed;

    std::cout << "REALTIME_CPP_HEAP_ALLOCATIONS_TEST=" << (passed ? "PASS" : "FAIL") << "\n";
    return passed ? 0 : 1;
}
