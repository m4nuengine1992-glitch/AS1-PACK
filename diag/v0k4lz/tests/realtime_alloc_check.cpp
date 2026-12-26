#ifndef JucePlugin_Name
 #define JucePlugin_Name "M4NN4M VOK4LZ"
#endif
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>

namespace { std::atomic<bool> tracking { false }; std::atomic<unsigned long long> allocations { 0 }; }
void* operator new(std::size_t size)
{
    if (tracking.load(std::memory_order_relaxed)) allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size == 0 ? 1 : size)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size)
{
    if (tracking.load(std::memory_order_relaxed)) allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size == 0 ? 1 : size)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

int main()
{
    auto processorOwner = std::make_unique<M4NUVOK4LZAudioProcessor>();
    auto& processor = *processorOwner;
    processor.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buffer(2, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const float s = 0.1f * std::sin(0.017f * (float) i);
        buffer.setSample(0, i, s); buffer.setSample(1, i, s * 0.97f);
    }
    for (int block = 0; block < 16; ++block)
        processor.processBlock(buffer, midi);
    allocations.store(0, std::memory_order_relaxed);
    tracking.store(true, std::memory_order_release);
    for (int block = 0; block < 512; ++block)
        processor.processBlock(buffer, midi);
    tracking.store(false, std::memory_order_release);
    const auto count = allocations.load(std::memory_order_relaxed);
    std::cout << "REALTIME_CPP_HEAP_ALLOCATIONS=" << count << "\n";
    return count == 0 ? 0 : 1;
}

