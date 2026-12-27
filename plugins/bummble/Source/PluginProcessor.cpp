#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <vector>

namespace {
constexpr auto inputId = "input";
constexpr auto thresholdId = "threshold";
constexpr auto ratioId = "ratio";
constexpr auto attackId = "attack";
constexpr auto releaseId = "release";
constexpr auto outputId = "output";
constexpr auto mixId = "mix";
constexpr auto sidechainId = "schpf";
constexpr auto autoReleaseId = "autorelease";

float readParam(juce::AudioProcessorValueTreeState& state, const char* id, float fallback) noexcept
{
    if (auto* value = state.getRawParameterValue(id))
        return value->load(std::memory_order_relaxed);
    return fallback;
}
}

BummbleGAudioProcessor::BummbleGAudioProcessor()
    : AudioProcessor(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "BUMMBLE_G_STATE", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout BummbleGAudioProcessor::createParameterLayout()
{
    using Float = juce::AudioParameterFloat;
    using Choice = juce::AudioParameterChoice;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    // Automation finds parameters by their position: only ever add at the end.
    // A saved project holds every value, so other starting values do not touch it.
    p.push_back(std::make_unique<Float>(inputId, "Input", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<Float>(thresholdId, "Threshold", juce::NormalisableRange<float>(-60.0f, 0.0f, 0.1f), -24.0f));
    p.push_back(std::make_unique<Choice>(ratioId, "Ratio", juce::StringArray { "4:1", "8:1", "12:1", "20:1", "ALL" }, 1));
    p.push_back(std::make_unique<Float>(attackId, "Attack", juce::NormalisableRange<float>(0.02f, 0.8f, 0.001f, 0.35f), 0.15f,
        // Stored in ms, shown in microseconds: "0.020 ms" reads like 20 ms.
        juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float ms, int) {
            return juce::String(juce::roundToInt(ms * 1000.0f)) + juce::String::fromUTF8(" \xc2\xb5s"); })
        .withValueFromStringFunction([](const juce::String& text) {
            const float number = text.replaceCharacter(',', '.').getFloatValue();
            return text.containsIgnoreCase("ms") || number < 1.0f ? number : number * 0.001f; })));
    p.push_back(std::make_unique<Float>(releaseId, "Release", juce::NormalisableRange<float>(50.0f, 1100.0f, 1.0f, 0.35f), 120.0f));
    p.push_back(std::make_unique<Float>(outputId, "Make-up", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f));
    p.push_back(std::make_unique<Float>(mixId, "Mix", juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f));
    p.push_back(std::make_unique<Float>(sidechainId, "SC Low Cut", juce::NormalisableRange<float>(20.0f, 500.0f, 1.0f, 0.4f), 20.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float hz, int) {
            return hz > 20.5f ? juce::String(juce::roundToInt(hz)) + " Hz" : juce::String("OFF"); })
        .withValueFromStringFunction([](const juce::String& text) {
            return text.trim().equalsIgnoreCase("off") ? 20.0f : text.getFloatValue(); })));
    p.push_back(std::make_unique<juce::AudioParameterBool>(autoReleaseId, "Auto Release", true));
    return { p.begin(), p.end() };
}

void BummbleGAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    const double rate = sampleRate * oversamplingFactor;
    oversampledRate_ = rate;
    maxBlock_ = juce::jmax(1, samplesPerBlock);
    work_.setSize(2, maxBlock_);
    oversampling_.reset();
    oversampling_.initProcessing(static_cast<size_t>(maxBlock_));
    setLatencySamples(juce::roundToInt(oversampling_.getLatencyInSamples()));

    bypassDelay_.prepare({ sampleRate, static_cast<juce::uint32>(maxBlock_), 2 });
    bypassDelay_.setDelay(static_cast<float>(getLatencySamples()));
    chainL_.prepare(rate);
    chainR_.prepare(rate);
    for (auto* value : { &inputGain_, &outputGain_, &mix_, &threshold_, &ratio_, &allButtons_ })
        value->reset(rate, 0.02);
    updateTargets();
    for (auto* value : { &inputGain_, &outputGain_, &mix_, &threshold_, &ratio_, &allButtons_ })
        value->setCurrentAndTargetValue(value->getTargetValue());
    reductionDb_.store(0.0f, std::memory_order_relaxed);
}

void BummbleGAudioProcessor::updateTargets() noexcept
{
    constexpr float ratios[] = { 4.0f, 8.0f, 12.0f, 20.0f, 20.0f };
    const int ratioIndex = juce::jlimit(0, bummble::allButtonsIndex, juce::roundToInt(readParam(parameters, ratioId, 0.0f)));
    inputGain_.setTargetValue(juce::Decibels::decibelsToGain(readParam(parameters, inputId, 0.0f)));
    outputGain_.setTargetValue(juce::Decibels::decibelsToGain(readParam(parameters, outputId, 0.0f)));
    mix_.setTargetValue(readParam(parameters, mixId, 100.0f) * 0.01f);
    threshold_.setTargetValue(readParam(parameters, thresholdId, -18.0f));
    ratio_.setTargetValue(ratios[ratioIndex]);
    allButtons_.setTargetValue(ratioIndex == bummble::allButtonsIndex ? 1.0f : 0.0f);
}

void BummbleGAudioProcessor::releaseResources() {}

bool BummbleGAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& input = layouts.getMainInputChannelSet();
    const auto& output = layouts.getMainOutputChannelSet();
    return input == output && (input == juce::AudioChannelSet::mono() || input == juce::AudioChannelSet::stereo());
}

void BummbleGAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int channels = buffer.getNumChannels();
    const int samples = buffer.getNumSamples();
    if (channels < 1 || samples < 1 || maxBlock_ < 1)
        return;

    updateTargets();
    const int ratioIndex = juce::jlimit(0, bummble::allButtonsIndex, juce::roundToInt(readParam(parameters, ratioId, 0.0f)));
    const auto cp = bummble::makeCircuitParameters(readParam(parameters, thresholdId, -18.0f), ratioIndex,
                                                   readParam(parameters, attackId, 0.15f),
                                                   readParam(parameters, releaseId, 120.0f),
                                                   readParam(parameters, autoReleaseId, 1.0f) > 0.5f);
    chainL_.cell.configure(cp);
    chainR_.cell.configure(cp);
    const float cutoff = readParam(parameters, sidechainId, 20.0f);
    chainL_.sidechain.setCutoff(cutoff, oversampledRate_);
    chainR_.sidechain.setCutoff(cutoff, oversampledRate_);

    // Hosts may send more than announced, so work in chunks.
    for (int start = 0; start < samples; start += maxBlock_)
        processChunk(buffer.getWritePointer(0, start),
                     channels > 1 ? buffer.getWritePointer(1, start) : nullptr,
                     juce::jmin(maxBlock_, samples - start));
}

void BummbleGAudioProcessor::processChunk(float* left, float* right, int samples)
{
    // A NaN would stay in the oversampling filters for good, so clean the input first.
    for (int c = 0; c < 2; ++c) {
        const float* source = (c == 1 && right != nullptr) ? right : left;
        auto* dest = work_.getWritePointer(c);
        for (int i = 0; i < samples; ++i)
            dest[i] = std::isfinite(source[i]) ? std::clamp(source[i], -32.0f, 32.0f) : 0.0f;
    }

    juce::dsp::AudioBlock<float> block(work_.getArrayOfWritePointers(), 2, static_cast<size_t>(samples));
    auto high = oversampling_.processSamplesUp(block);
    auto* l = high.getChannelPointer(0);
    auto* r = high.getChannelPointer(1);
    const auto count = static_cast<int>(high.getNumSamples());
    float most = 0.0f;

    for (int i = 0; i < count; ++i) {
        const float inputGain = inputGain_.getNextValue();
        const float outputGain = outputGain_.getNextValue();
        const float mix = mix_.getNextValue();
        const float threshold = threshold_.getNextValue();
        const float ratio = ratio_.getNextValue();
        const float all = allButtons_.getNextValue();
        chainL_.cell.setCurve(threshold, ratio);
        chainR_.cell.setCurve(threshold, ratio);

        const float xl = chainL_.frontEnd(l[i], inputGain);
        const float xr = chainR_.frontEnd(r[i], inputGain);
        const float linked = juce::jmax(std::abs(chainL_.sidechain.process(xl)),
                                        std::abs(chainR_.sidechain.process(xr))); // stereo link
        l[i] = chainL_.backEnd(l[i], xl, linked, outputGain, mix, threshold, all);
        r[i] = chainR_.backEnd(r[i], xr, linked, outputGain, mix, threshold, all);
        most = juce::jmax(most, chainL_.cell.requestedReductionDb());
    }

    oversampling_.processSamplesDown(block);
    std::copy_n(work_.getReadPointer(0), samples, left);
    if (right != nullptr)
        std::copy_n(work_.getReadPointer(1), samples, right);
    if (most > reductionDb_.load(std::memory_order_relaxed))
        reductionDb_.store(most, std::memory_order_relaxed);
}

// Keeps a bypassed track in time with the latency we report to the host.
void BummbleGAudioProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    for (int c = 0; c < juce::jmin(2, buffer.getNumChannels()); ++c) {
        auto* data = buffer.getWritePointer(c);
        for (int i = 0; i < buffer.getNumSamples(); ++i) {
            bypassDelay_.pushSample(c, data[i]);
            data[i] = bypassDelay_.popSample(c);
        }
    }
    reductionDb_.store(0.0f, std::memory_order_relaxed);
}

juce::AudioProcessorEditor* BummbleGAudioProcessor::createEditor()
{
    return new BummbleGAudioProcessorEditor(*this);
}

void BummbleGAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = parameters.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void BummbleGAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(parameters.state.getType()))
            parameters.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BummbleGAudioProcessor();
}
