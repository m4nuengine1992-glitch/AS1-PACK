#include "PluginProcessor.h"
#include "PluginEditor.h"

UsbMicPreampAudioProcessor::UsbMicPreampAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    micTypeParam     = apvts.getRawParameterValue ("micType");
    preampModelParam = apvts.getRawParameterValue ("preampModel");
    inputGainParam   = apvts.getRawParameterValue ("inputGain");
    hpfFreqParam     = apvts.getRawParameterValue ("hpfFreq");
    deNoiseParam     = apvts.getRawParameterValue ("deNoise");
    gateThreshParam  = apvts.getRawParameterValue ("gateThresh");
    plosiveParam     = apvts.getRawParameterValue ("plosive");
    bodyParam        = apvts.getRawParameterValue ("body");
    boxCutParam      = apvts.getRawParameterValue ("boxCut");
    presenceParam    = apvts.getRawParameterValue ("presence");
    compParam        = apvts.getRawParameterValue ("comp");
    deEssParam       = apvts.getRawParameterValue ("deEss");
    warmthParam      = apvts.getRawParameterValue ("warmth");
    shineParam       = apvts.getRawParameterValue ("shine");
    outputGainParam  = apvts.getRawParameterValue ("outputGain");
    phaseParam       = apvts.getRawParameterValue ("phaseInvert");
    monoParam        = apvts.getRawParameterValue ("monoSum");
    limiterParam     = apvts.getRawParameterValue ("limiterOn");
    bypassParam      = apvts.getRawParameterValue ("bypass");
}

juce::StringArray UsbMicPreampAudioProcessor::getMicTypeNames()
{
    return { "Condenser USB", "Dynamic USB", "Bright / Headset", "Flat / Neutral" };
}

juce::StringArray UsbMicPreampAudioProcessor::getPreampModelNames()
{
    return { "Clean Studio", "Tube Valve", "Neve Iron", "API Punch" };
}

juce::AudioProcessorValueTreeState::ParameterLayout UsbMicPreampAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "micType", 1 }, "Mic Type", getMicTypeNames(), 0));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "preampModel", 1 }, "Preamp Model", getPreampModelNames(), 1));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "inputGain", 1 }, "Input Gain",
        juce::NormalisableRange<float> (-12.0f, 36.0f, 0.1f), 8.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "hpfFreq", 1 }, "Low Cut",
        juce::NormalisableRange<float> (20.0f, 250.0f, 1.0f, 0.5f), 85.0f,
        juce::AudioParameterFloatAttributes().withLabel ("Hz")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "deNoise", 1 }, "De-Noise",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 25.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "gateThresh", 1 }, "Noise Gate",
        juce::NormalisableRange<float> (-80.0f, -20.0f, 0.5f), -60.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "plosive", 1 }, "De-Pop",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 40.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "body", 1 }, "Body (140Hz)",
        juce::NormalisableRange<float> (0.0f, 6.0f, 0.1f), 2.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "boxCut", 1 }, "De-Box (320Hz)",
        juce::NormalisableRange<float> (0.0f, 6.0f, 0.1f), 2.5f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "presence", 1 }, "Presence (3.2k)",
        juce::NormalisableRange<float> (-4.0f, 6.0f, 0.1f), 1.5f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "comp", 1 }, "Vocal Comp",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 40.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "deEss", 1 }, "De-Esser",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 35.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "warmth", 1 }, "Analog Warmth",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 25.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "shine", 1 }, "Silky Shine",
        juce::NormalisableRange<float> (-3.0f, 9.0f, 0.1f), 3.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "outputGain", 1 }, "Output Trim",
        juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "phaseInvert", 1 }, "Phase Invert", false));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "monoSum", 1 }, "Mono Sum", true));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "limiterOn", 1 }, "Safety Limiter", true));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "bypass", 1 }, "Bypass", false));

    return { params.begin(), params.end() };
}

juce::StringArray UsbMicPreampAudioProcessor::getPresetNames()
{
    return {
        "Studio Vocal (USB)",
        "Rap / Direct Punch",
        "Podcast / Broadcast",
        "Warm Radio (Tube)",
        "Crisp Stream / Voice",
        "Dynamic USB (MV7 / Q2U)",
        "Bright Condenser Tame",
        "Clean Preamp"
    };
}

int UsbMicPreampAudioProcessor::getNumPrograms() { return 8; }
int UsbMicPreampAudioProcessor::getCurrentProgram() { return currentProgramIndex; }

void UsbMicPreampAudioProcessor::setCurrentProgram (int index)
{
    if (index >= 0 && index < getNumPrograms())
        applyPreset (index);
}

const juce::String UsbMicPreampAudioProcessor::getProgramName (int index)
{
    auto names = getPresetNames();
    return (index >= 0 && index < names.size()) ? names[index] : juce::String();
}

void UsbMicPreampAudioProcessor::setParamValue (const juce::String& id, float plainValue)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
}

void UsbMicPreampAudioProcessor::startAutoSet() noexcept
{
    preampDSP.startCalibration();
}

bool UsbMicPreampAudioProcessor::checkAndApplyAutoSet (juce::String& statusOut)
{
    PreampCalibrationResult res;
    if (! preampDSP.consumeCalibrationResult (res))
        return false;

    setParamValue ("inputGain",  res.inputGainDb);
    setParamValue ("gateThresh", res.gateThreshDb);
    setParamValue ("deNoise",    res.deNoisePct);
    setParamValue ("boxCut",     res.boxCutDb);
    setParamValue ("deEss",      res.deEssPct);
    setParamValue ("comp",       res.compPct);
    setParamValue ("hpfFreq",    res.hpfFreqHz);

    statusOut = juce::String::formatted ("Auto-Set OK: Gain %+.1f dB | Gate %.0f dB | Floor %.0f dB",
                                         res.inputGainDb, res.gateThreshDb, res.noiseFloorDb);
    return true;
}

void UsbMicPreampAudioProcessor::applyPreset (int index)
{
    currentProgramIndex = index;
    switch (index)
    {
        case 0: // Studio Vocal (USB)
            setParamValue ("micType", 0.0f);     setParamValue ("preampModel", 1.0f);
            setParamValue ("inputGain", 8.0f);   setParamValue ("hpfFreq", 85.0f);
            setParamValue ("deNoise", 25.0f);    setParamValue ("gateThresh", -62.0f);
            setParamValue ("plosive", 40.0f);    setParamValue ("body", 2.0f);
            setParamValue ("boxCut", 2.5f);      setParamValue ("presence", 1.5f);
            setParamValue ("comp", 40.0f);       setParamValue ("deEss", 35.0f);
            setParamValue ("warmth", 25.0f);     setParamValue ("shine", 3.5f);
            setParamValue ("outputGain", 0.0f);  setParamValue ("limiterOn", 1.0f);
            break;

        case 1: // Rap / Direct Punch
            setParamValue ("micType", 0.0f);     setParamValue ("preampModel", 3.0f);
            setParamValue ("inputGain", 10.0f);  setParamValue ("hpfFreq", 95.0f);
            setParamValue ("deNoise", 30.0f);    setParamValue ("gateThresh", -56.0f);
            setParamValue ("plosive", 65.0f);    setParamValue ("body", 1.8f);
            setParamValue ("boxCut", 3.2f);      setParamValue ("presence", 2.8f);
            setParamValue ("comp", 65.0f);       setParamValue ("deEss", 45.0f);
            setParamValue ("warmth", 38.0f);     setParamValue ("shine", 3.0f);
            setParamValue ("outputGain", 0.0f);  setParamValue ("limiterOn", 1.0f);
            break;

        case 2: // Podcast / Broadcast
            setParamValue ("micType", 0.0f);     setParamValue ("preampModel", 2.0f);
            setParamValue ("inputGain", 11.0f);  setParamValue ("hpfFreq", 90.0f);
            setParamValue ("deNoise", 40.0f);    setParamValue ("gateThresh", -52.0f);
            setParamValue ("plosive", 55.0f);    setParamValue ("body", 3.2f);
            setParamValue ("boxCut", 3.5f);      setParamValue ("presence", 1.8f);
            setParamValue ("comp", 60.0f);       setParamValue ("deEss", 45.0f);
            setParamValue ("warmth", 30.0f);     setParamValue ("shine", 2.2f);
            setParamValue ("outputGain", 0.5f);  setParamValue ("limiterOn", 1.0f);
            break;

        case 3: // Warm Radio (Tube)
            setParamValue ("micType", 0.0f);     setParamValue ("preampModel", 1.0f);
            setParamValue ("inputGain", 9.0f);   setParamValue ("hpfFreq", 70.0f);
            setParamValue ("deNoise", 25.0f);    setParamValue ("gateThresh", -58.0f);
            setParamValue ("plosive", 45.0f);    setParamValue ("body", 4.5f);
            setParamValue ("boxCut", 3.0f);      setParamValue ("presence", 0.5f);
            setParamValue ("comp", 55.0f);       setParamValue ("deEss", 50.0f);
            setParamValue ("warmth", 55.0f);     setParamValue ("shine", 1.0f);
            setParamValue ("outputGain", 0.5f);  setParamValue ("limiterOn", 1.0f);
            break;

        case 4: // Crisp Stream / Voice
            setParamValue ("micType", 2.0f);     setParamValue ("preampModel", 0.0f);
            setParamValue ("inputGain", 10.0f);  setParamValue ("hpfFreq", 110.0f);
            setParamValue ("deNoise", 50.0f);    setParamValue ("gateThresh", -46.0f);
            setParamValue ("plosive", 50.0f);    setParamValue ("body", 1.5f);
            setParamValue ("boxCut", 3.0f);      setParamValue ("presence", 1.0f);
            setParamValue ("comp", 50.0f);       setParamValue ("deEss", 45.0f);
            setParamValue ("warmth", 15.0f);     setParamValue ("shine", 3.5f);
            setParamValue ("outputGain", 0.5f);  setParamValue ("limiterOn", 1.0f);
            break;

        case 5: // Dynamic USB (MV7 / Q2U)
            setParamValue ("micType", 1.0f);     setParamValue ("preampModel", 2.0f);
            setParamValue ("inputGain", 16.0f);  setParamValue ("hpfFreq", 80.0f);
            setParamValue ("deNoise", 20.0f);    setParamValue ("gateThresh", -58.0f);
            setParamValue ("plosive", 35.0f);    setParamValue ("body", 2.2f);
            setParamValue ("boxCut", 2.2f);      setParamValue ("presence", 2.2f);
            setParamValue ("comp", 50.0f);       setParamValue ("deEss", 30.0f);
            setParamValue ("warmth", 35.0f);     setParamValue ("shine", 4.0f);
            setParamValue ("outputGain", 0.0f);  setParamValue ("limiterOn", 1.0f);
            break;

        case 6: // Bright Condenser Tame
            setParamValue ("micType", 2.0f);     setParamValue ("preampModel", 1.0f);
            setParamValue ("inputGain", 8.0f);   setParamValue ("hpfFreq", 85.0f);
            setParamValue ("deNoise", 30.0f);    setParamValue ("gateThresh", -60.0f);
            setParamValue ("plosive", 40.0f);    setParamValue ("body", 2.8f);
            setParamValue ("boxCut", 2.5f);      setParamValue ("presence", -1.2f);
            setParamValue ("comp", 42.0f);       setParamValue ("deEss", 60.0f);
            setParamValue ("warmth", 42.0f);     setParamValue ("shine", -0.5f);
            setParamValue ("outputGain", 0.0f);  setParamValue ("limiterOn", 1.0f);
            break;

        case 7: // Clean Preamp
        default:
            setParamValue ("micType", 3.0f);     setParamValue ("preampModel", 0.0f);
            setParamValue ("inputGain", 12.0f);  setParamValue ("hpfFreq", 60.0f);
            setParamValue ("deNoise", 0.0f);     setParamValue ("gateThresh", -80.0f);
            setParamValue ("plosive", 0.0f);     setParamValue ("body", 0.0f);
            setParamValue ("boxCut", 0.0f);      setParamValue ("presence", 0.0f);
            setParamValue ("comp", 0.0f);        setParamValue ("deEss", 0.0f);
            setParamValue ("warmth", 0.0f);      setParamValue ("shine", 0.0f);
            setParamValue ("outputGain", 0.0f);  setParamValue ("limiterOn", 1.0f);
            break;
    }
}

void UsbMicPreampAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    juce::dsp::ProcessSpec spec;
    spec.sampleRate       = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (samplesPerBlock);
    spec.numChannels      = static_cast<juce::uint32> (juce::jmax (1, getTotalNumOutputChannels()));
    preampDSP.prepare (spec);
    setLatencySamples (preampDSP.getLatencySamples());
}

void UsbMicPreampAudioProcessor::releaseResources()
{
    preampDSP.reset();
}

bool UsbMicPreampAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& mainOut = layouts.getMainOutputChannelSet();
    const auto& mainIn  = layouts.getMainInputChannelSet();

    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;

    if (mainIn != juce::AudioChannelSet::mono() && mainIn != juce::AudioChannelSet::stereo())
        return false;

    return true;
}

void UsbMicPreampAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const auto totalNumInputChannels  = getTotalNumInputChannels();
    const auto totalNumOutputChannels = getTotalNumOutputChannels();

    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    PreampParams p;
    p.micType      = static_cast<int> (std::lround (micTypeParam->load()));
    p.preampModel  = static_cast<int> (std::lround (preampModelParam->load()));
    p.inputGainDb  = inputGainParam->load();
    p.hpfFreqHz    = hpfFreqParam->load();
    p.deNoisePct   = deNoiseParam->load();
    p.gateThreshDb = gateThreshParam->load();
    p.plosivePct   = plosiveParam->load();
    p.bodyDb       = bodyParam->load();
    p.boxCutDb     = boxCutParam->load();
    p.presenceDb   = presenceParam->load();
    p.compPct      = compParam->load();
    p.deEssPct     = deEssParam->load();
    p.warmthPct    = warmthParam->load();
    p.shineDb      = shineParam->load();
    p.outputGainDb = outputGainParam->load();
    p.phaseInvert  = phaseParam->load() > 0.5f;
    p.monoSum      = monoParam->load() > 0.5f;
    p.limiterOn    = limiterParam->load() > 0.5f;
    p.bypass       = bypassParam->load() > 0.5f;

    preampDSP.process (buffer, p);
}

juce::AudioProcessorEditor* UsbMicPreampAudioProcessor::createEditor()
{
    return new UsbMicPreampAudioProcessorEditor (*this);
}

void UsbMicPreampAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void UsbMicPreampAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xmlState));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new UsbMicPreampAudioProcessor();
}
