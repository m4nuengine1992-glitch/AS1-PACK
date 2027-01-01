#include "PluginProcessor.h"
#include "PluginEditor.h"

AbyssAudioProcessor::AbyssAudioProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, &undoManager, "ABYSS_STATE", abyss::createLayout()),
      oversampling (2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true)
{
    cacheParamPointers();
    loadFactoryPreset (0);
    undoManager.clearUndoHistory();
}

void AbyssAudioProcessor::cacheParamPointers()
{
    using namespace abyss::ParamIDs;
    auto g = [this] (const char* id) { return apvts.getRawParameterValue (id); };

    ptrs.wave1 = g (wave1); ptrs.wave2 = g (wave2); ptrs.oscMix = g (oscMix); ptrs.osc2Semi = g (osc2Semi); ptrs.osc2Detune = g (osc2Detune);
    ptrs.morph = g (morph); ptrs.fm = g (fm); ptrs.ringMod = g (ringMod);
    ptrs.sub = g (sub); ptrs.subWave = g (subWave); ptrs.subOct = g (subOct); ptrs.noise = g (noise);
    ptrs.unison = g (unison); ptrs.uniDetune = g (uniDetune); ptrs.uniSpread = g (uniSpread); ptrs.drift = g (drift);
    ptrs.fltMode = g (fltMode); ptrs.cutoff = g (cutoff); ptrs.res = g (res); ptrs.fltDrive = g (fltDrive);
    ptrs.fEnv = g (fEnv); ptrs.fVel = g (fVel); ptrs.fAtk = g (fAtk); ptrs.fDec = g (fDec); ptrs.fSus = g (fSus); ptrs.fRel = g (fRel);
    ptrs.keyTrack = g (keyTrack);
    ptrs.aAtk = g (aAtk); ptrs.aDec = g (aDec); ptrs.aSus = g (aSus); ptrs.aRel = g (aRel);
    ptrs.pEnv = g (pEnv); ptrs.pDec = g (pDec);
    ptrs.lfo1Shape = g (lfo1Shape); ptrs.lfo1Rate = g (lfo1Rate); ptrs.lfo1Filter = g (lfo1Filter); ptrs.lfo1Pitch = g (lfo1Pitch);
    ptrs.lfo2Rate = g (lfo2Rate); ptrs.lfo2Morph = g (lfo2Morph); ptrs.lfo2Amp = g (lfo2Amp);
    ptrs.voiceMode = g (voiceMode); ptrs.glide = g (glide); ptrs.bendRange = g (bendRange);
    ptrs.arpMode = g (arpMode); ptrs.arpRate = g (arpRate); ptrs.arpOctaves = g (arpOctaves); ptrs.arpGate = g (arpGate);
    ptrs.dirtMode = g (dirtMode); ptrs.drive = g (drive); ptrs.chorus = g (chorus);
    ptrs.delayMix = g (delayMix); ptrs.delayTime = g (delayTime); ptrs.delayFb = g (delayFb);
    ptrs.reverbMix = g (reverbMix); ptrs.reverbSize = g (reverbSize); ptrs.reverbDark = g (reverbDark);
    ptrs.eqLow = g (eqLow); ptrs.eqMid = g (eqMid); ptrs.eqHigh = g (eqHigh); ptrs.gainDb = g (gainDb);
}

abyss::ParamSnapshot AbyssAudioProcessor::readSnapshot() const noexcept
{
    auto ld = [] (const std::atomic<float>* p, float fb = 0.0f) noexcept
    {
        return p != nullptr ? p->load (std::memory_order_relaxed) : fb;
    };

    abyss::ParamSnapshot s;
    s.wave1 = static_cast<int> (std::lround (ld (ptrs.wave1)));
    s.wave2 = static_cast<int> (std::lround (ld (ptrs.wave2)));
    s.subWave = static_cast<int> (std::lround (ld (ptrs.subWave)));
    s.subOct = static_cast<int> (std::lround (ld (ptrs.subOct)));
    s.fltMode = static_cast<int> (std::lround (ld (ptrs.fltMode)));
    s.dirtMode = static_cast<int> (std::lround (ld (ptrs.dirtMode)));
    s.lfo1Shape = static_cast<int> (std::lround (ld (ptrs.lfo1Shape)));
    s.voiceMode = static_cast<int> (std::lround (ld (ptrs.voiceMode, 2.0f)));
    s.arpMode = static_cast<int> (std::lround (ld (ptrs.arpMode)));
    s.arpRate = static_cast<int> (std::lround (ld (ptrs.arpRate, 2.0f)));
    s.arpOctaves = static_cast<int> (std::lround (ld (ptrs.arpOctaves)));

    s.oscMix = ld (ptrs.oscMix, 0.55f); s.osc2Semi = ld (ptrs.osc2Semi, -12.0f); s.osc2Detune = ld (ptrs.osc2Detune, 9.0f);
    s.morph = ld (ptrs.morph, 0.32f); s.fm = ld (ptrs.fm); s.ringMod = ld (ptrs.ringMod);
    s.sub = ld (ptrs.sub, 0.85f); s.noise = ld (ptrs.noise, 0.03f);
    s.unison = ld (ptrs.unison, 7.0f); s.uniDetune = ld (ptrs.uniDetune, 36.0f); s.uniSpread = ld (ptrs.uniSpread, 0.92f); s.drift = ld (ptrs.drift, 0.22f);
    s.cutoff = ld (ptrs.cutoff, 480.0f); s.res = ld (ptrs.res, 0.38f); s.fltDrive = ld (ptrs.fltDrive, 0.25f);
    s.fEnv = ld (ptrs.fEnv, 2.8f); s.fVel = ld (ptrs.fVel, 0.35f);
    s.fAtk = ld (ptrs.fAtk, 0.01f); s.fDec = ld (ptrs.fDec, 0.75f); s.fSus = ld (ptrs.fSus, 0.52f); s.fRel = ld (ptrs.fRel, 0.35f);
    s.keyTrack = ld (ptrs.keyTrack, 0.45f);
    s.aAtk = ld (ptrs.aAtk, 0.008f); s.aDec = ld (ptrs.aDec, 0.6f); s.aSus = ld (ptrs.aSus, 0.88f); s.aRel = ld (ptrs.aRel, 0.28f);
    s.pEnv = ld (ptrs.pEnv); s.pDec = ld (ptrs.pDec, 0.04f);
    s.lfo1Rate = ld (ptrs.lfo1Rate, 0.35f); s.lfo1Filter = ld (ptrs.lfo1Filter, 0.55f); s.lfo1Pitch = ld (ptrs.lfo1Pitch, 0.08f);
    s.lfo2Rate = ld (ptrs.lfo2Rate, 0.8f); s.lfo2Morph = ld (ptrs.lfo2Morph); s.lfo2Amp = ld (ptrs.lfo2Amp);
    s.glide = ld (ptrs.glide, 0.08f); s.bendRange = ld (ptrs.bendRange, 2.0f); s.arpGate = ld (ptrs.arpGate, 0.65f);
    s.drive = ld (ptrs.drive, 0.72f); s.chorus = ld (ptrs.chorus, 0.48f);
    s.delayMix = ld (ptrs.delayMix); s.delayTime = ld (ptrs.delayTime, 0.375f); s.delayFb = ld (ptrs.delayFb, 0.38f);
    s.reverbMix = ld (ptrs.reverbMix, 0.14f); s.reverbSize = ld (ptrs.reverbSize, 2.8f); s.reverbDark = ld (ptrs.reverbDark, 0.55f);
    s.eqLow = ld (ptrs.eqLow); s.eqMid = ld (ptrs.eqMid); s.eqHigh = ld (ptrs.eqHigh); s.gainDb = ld (ptrs.gainDb, -5.0f);
    return s;
}

void AbyssAudioProcessor::applySnapshot (const abyss::ParamSnapshot& s, bool recordUndo)
{
    if (recordUndo)
        undoManager.beginNewTransaction ("Load Preset");

    auto setP = [this] (const char* id, float val)
    {
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (val));
    };

    using namespace abyss::ParamIDs;
    setP (wave1, static_cast<float> (s.wave1)); setP (wave2, static_cast<float> (s.wave2));
    setP (oscMix, s.oscMix); setP (osc2Semi, s.osc2Semi); setP (osc2Detune, s.osc2Detune);
    setP (morph, s.morph); setP (fm, s.fm); setP (ringMod, s.ringMod);
    setP (sub, s.sub); setP (subWave, static_cast<float> (s.subWave)); setP (subOct, static_cast<float> (s.subOct));
    setP (noise, s.noise);
    setP (unison, s.unison); setP (uniDetune, s.uniDetune); setP (uniSpread, s.uniSpread); setP (drift, s.drift);
    setP (fltMode, static_cast<float> (s.fltMode)); setP (cutoff, s.cutoff); setP (res, s.res); setP (fltDrive, s.fltDrive);
    setP (fEnv, s.fEnv); setP (fVel, s.fVel); setP (fAtk, s.fAtk); setP (fDec, s.fDec); setP (fSus, s.fSus); setP (fRel, s.fRel);
    setP (keyTrack, s.keyTrack);
    setP (aAtk, s.aAtk); setP (aDec, s.aDec); setP (aSus, s.aSus); setP (aRel, s.aRel);
    setP (pEnv, s.pEnv); setP (pDec, s.pDec);
    setP (lfo1Shape, static_cast<float> (s.lfo1Shape)); setP (lfo1Rate, s.lfo1Rate); setP (lfo1Filter, s.lfo1Filter); setP (lfo1Pitch, s.lfo1Pitch);
    setP (lfo2Rate, s.lfo2Rate); setP (lfo2Morph, s.lfo2Morph); setP (lfo2Amp, s.lfo2Amp);
    setP (voiceMode, static_cast<float> (s.voiceMode)); setP (glide, s.glide); setP (bendRange, s.bendRange);
    setP (arpMode, static_cast<float> (s.arpMode)); setP (arpRate, static_cast<float> (s.arpRate)); setP (arpOctaves, static_cast<float> (s.arpOctaves)); setP (arpGate, s.arpGate);
    setP (dirtMode, static_cast<float> (s.dirtMode)); setP (drive, s.drive); setP (chorus, s.chorus);
    setP (delayMix, s.delayMix); setP (delayTime, s.delayTime); setP (delayFb, s.delayFb);
    setP (reverbMix, s.reverbMix); setP (reverbSize, s.reverbSize); setP (reverbDark, s.reverbDark);
    setP (eqLow, s.eqLow); setP (eqMid, s.eqMid); setP (eqHigh, s.eqHigh); setP (gainDb, s.gainDb);
}

void AbyssAudioProcessor::loadFactoryPreset (int index)
{
    const auto& all = abyss::getFactoryPresets();
    if (all.empty()) return;
    currentProgramIndex = juce::jlimit (0, static_cast<int> (all.size()) - 1, index);
    applySnapshot (all[static_cast<size_t> (currentProgramIndex)].snap, true);
    setCurrentPresetName (all[static_cast<size_t> (currentProgramIndex)].name);
    panicStopAll();
}

void AbyssAudioProcessor::randomizePatch()
{
    const auto next = abyss::randomizeDarkPatch (++randomCounter * 7919u + static_cast<uint32_t> (juce::Time::getMillisecondCounter()));
    applySnapshot (next, true);
    setCurrentPresetName ("Abyss Dark #" + juce::String (randomCounter % 100u));
}

void AbyssAudioProcessor::triggerPreviewNote (int midiNote, float velocity)
{
    pendingPreviewVel.store (velocity, std::memory_order_relaxed);
    pendingPreviewNote.store (midiNote, std::memory_order_release);
}

void AbyssAudioProcessor::panicStopAll()
{
    pendingPanic.store (true, std::memory_order_release);
}

void AbyssAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate > 1.0 ? sampleRate : 44100.0;
    oversampling.reset();
    oversampling.initProcessing (static_cast<size_t> (std::max (1, samplesPerBlock)));
    osRate = sr * 2.0;
    setLatencySamples (juce::roundToInt (oversampling.getLatencyInSamples()));

    for (auto& v : voices) v.reset();
    monoHeldCount = 0;
    sustainPedal = false;
    pitchBendNorm = 0.0f;
    modWheel = 0.0f;
    lfo1Phase = lfo2Phase = 0.0;
    activePreviewNote = -1;
    previewReleaseCountdown = 0;

    arp.prepare (sr);
    fxRack.prepare (sr);
}

void AbyssAudioProcessor::releaseResources()
{
    for (auto& v : voices) v.reset();
    arp.reset();
    fxRack.reset();
}

bool AbyssAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void AbyssAudioProcessor::pushMonoHeld (int note, float vel) noexcept
{
    removeMonoHeld (note);
    if (monoHeldCount < abyss::dsp::kMaxVoices)
    {
        monoHeldNotes[static_cast<size_t> (monoHeldCount)] = note;
        monoHeldVels[static_cast<size_t> (monoHeldCount)] = vel;
        ++monoHeldCount;
    }
}

void AbyssAudioProcessor::removeMonoHeld (int note) noexcept
{
    for (int i = 0; i < monoHeldCount; ++i)
    {
        if (monoHeldNotes[static_cast<size_t> (i)] == note)
        {
            for (int j = i; j + 1 < monoHeldCount; ++j)
            {
                monoHeldNotes[static_cast<size_t> (j)] = monoHeldNotes[static_cast<size_t> (j + 1)];
                monoHeldVels[static_cast<size_t> (j)] = monoHeldVels[static_cast<size_t> (j + 1)];
            }
            --monoHeldCount;
            return;
        }
    }
}

void AbyssAudioProcessor::triggerVoice (int midiNote, float velocity, const abyss::ParamSnapshot& p) noexcept
{
    const bool isMono = (p.voiceMode != abyss::Poly16);
    const bool isLegato = (p.voiceMode == abyss::Legato);

    if (isMono)
    {
        pushMonoHeld (midiNote, velocity);
        auto& v = voices[0];
        const bool doLegato = isLegato && v.active && v.ampEnv.stage != abyss::dsp::Adsr::Release && v.ampEnv.stage != abyss::dsp::Adsr::Killing && monoHeldCount > 1;
        const double startP = v.active ? v.curPitch : static_cast<double> (midiNote);
        for (int i = 1; i < abyss::dsp::kMaxVoices; ++i)
            if (voices[static_cast<size_t> (i)].active)
                voices[static_cast<size_t> (i)].ampEnv.kill();
        v.start (midiNote, velocity, doLegato, startP, ++voiceAge);
        return;
    }

    int chosen = -1;
    for (int i = 0; i < abyss::dsp::kMaxVoices; ++i)
        if (! voices[static_cast<size_t> (i)].active) { chosen = i; break; }
    if (chosen < 0)
    {
        uint64_t oldest = UINT64_MAX;
        for (int i = 0; i < abyss::dsp::kMaxVoices; ++i)
            if (voices[static_cast<size_t> (i)].ampEnv.stage == abyss::dsp::Adsr::Release && voices[static_cast<size_t> (i)].age < oldest)
            {
                oldest = voices[static_cast<size_t> (i)].age;
                chosen = i;
            }
    }
    if (chosen < 0)
    {
        uint64_t oldest = UINT64_MAX;
        for (int i = 0; i < abyss::dsp::kMaxVoices; ++i)
            if (voices[static_cast<size_t> (i)].age < oldest)
            {
                oldest = voices[static_cast<size_t> (i)].age;
                chosen = i;
            }
    }
    voices[static_cast<size_t> (chosen)].start (midiNote, velocity, false, static_cast<double> (midiNote), ++voiceAge);
}

void AbyssAudioProcessor::releaseVoice (int midiNote, const abyss::ParamSnapshot& p) noexcept
{
    if (p.voiceMode != abyss::Poly16)
    {
        removeMonoHeld (midiNote);
        if (monoHeldCount > 0)
        {
            const int prev = monoHeldNotes[static_cast<size_t> (monoHeldCount - 1)];
            const float pv = monoHeldVels[static_cast<size_t> (monoHeldCount - 1)];
            voices[0].start (prev, pv, p.voiceMode == abyss::Legato, voices[0].curPitch, ++voiceAge);
        }
        else if (voices[0].active)
        {
            if (sustainPedal)
                voices[0].sustainedByPedal = true;
            else
            {
                voices[0].released = true;
                voices[0].ampEnv.noteOff();
                voices[0].filtEnv.noteOff();
            }
        }
        return;
    }

    for (auto& v : voices)
    {
        if (v.active && v.note == midiNote && ! v.released)
        {
            if (sustainPedal)
                v.sustainedByPedal = true;
            else
            {
                v.released = true;
                v.ampEnv.noteOff();
                v.filtEnv.noteOff();
            }
        }
    }
}

void AbyssAudioProcessor::renderVoices (float* outL, float* outR, int count, const abyss::ParamSnapshot& p) noexcept
{
    using namespace abyss::dsp;
    const int unison = std::clamp (static_cast<int> (std::lround (p.unison)), 1, kMaxUnison);
    const float uniNorm = 1.0f / std::sqrt (static_cast<float> (unison));
    const float glideCoef = p.glide > 0.001f ? static_cast<float> (std::exp (-1.0 / (static_cast<double> (p.glide) * osRate * 0.25))) : 0.0f;
    const float pEnvCoef = static_cast<float> (std::exp (-4.0 / std::max (1.0, static_cast<double> (p.pDec) * osRate)));
    const double osc2Ratio = std::pow (2.0, (static_cast<double> (p.osc2Semi) + static_cast<double> (p.osc2Detune) * 0.01) / 12.0);
    const double subMult = (p.subOct == 1) ? 0.25 : 0.5;
    const float bendSt = pitchBendNorm * p.bendRange;

    for (int i = 0; i < count; ++i)
    {
        // LFO 1 (multi-shape)
        const double prevP1 = lfo1Phase;
        lfo1Phase += static_cast<double> (p.lfo1Rate) / osRate;
        if (lfo1Phase >= 1.0)
        {
            lfo1Phase -= 1.0;
            lfoRng = lfoRng * 1664525u + 1013904223u;
            lfo1ShHold = static_cast<float> ((lfoRng >> 8u) & 0xffffffu) / 8388608.0f - 1.0f;
        }
        else if (prevP1 == 0.0 && lfo1ShHold == 0.0f)
        {
            lfo1ShHold = 0.25f;
        }

        float lfo1 = 0.0f;
        if (p.lfo1Shape == abyss::LfoSine)      lfo1 = std::sin (static_cast<float> (kTwoPi * lfo1Phase));
        else if (p.lfo1Shape == abyss::LfoTri)  lfo1 = static_cast<float> (1.0 - 4.0 * std::abs (lfo1Phase - 0.5));
        else if (p.lfo1Shape == abyss::LfoSaw)  lfo1 = static_cast<float> (1.0 - 2.0 * lfo1Phase);
        else                                    lfo1 = lfo1ShHold;

        // LFO 2 (Morph / PWM + Tremolo)
        lfo2Phase += static_cast<double> (p.lfo2Rate) / osRate;
        if (lfo2Phase >= 1.0) lfo2Phase -= 1.0;
        const float lfo2 = std::sin (static_cast<float> (kTwoPi * lfo2Phase));
        const float curMorph = clampf (p.morph + lfo2 * p.lfo2Morph * 0.42f + modWheel * 0.25f, 0.05f, 0.95f);
        const float trem = 1.0f - p.lfo2Amp * 0.45f + lfo2 * p.lfo2Amp * 0.45f;

        float sumL = 0.0f, sumR = 0.0f;
        for (auto& v : voices)
        {
            if (! v.active) continue;

            v.curPitch = v.targetPitch + (v.curPitch - v.targetPitch) * static_cast<double> (glideCoef);
            v.pitchEnv *= pEnvCoef;
            v.driftP += 0.31 / osRate;
            if (v.driftP >= 1.0) v.driftP -= 1.0;
            const float driftSemi = p.drift * 0.14f * std::sin (static_cast<float> (kTwoPi * v.driftP));

            const double midiPitch = v.curPitch + static_cast<double> (p.pEnv * v.pitchEnv + lfo1 * (p.lfo1Pitch + modWheel * 0.25f) + driftSemi + bendSt);
            const double baseHz = clampd (440.0 * std::pow (2.0, (midiPitch - 69.0) / 12.0), 12.0, osRate * 0.44);

            const float amp = v.ampEnv.next (p.aAtk, p.aDec, p.aSus, p.aRel, osRate);
            const float fe  = v.filtEnv.next (p.fAtk, p.fDec, p.fSus, p.fRel, osRate);
            if (! v.ampEnv.active()) { v.active = false; continue; }

            float vL = 0.0f, vR = 0.0f;
            for (int u = 0; u < unison; ++u)
            {
                const float normU = unison > 1 ? (static_cast<float> (u) / static_cast<float> (unison - 1)) * 2.0f - 1.0f : 0.0f;
                const double det = std::pow (2.0, static_cast<double> (normU * p.uniDetune) / 1200.0);
                const double dt1 = std::min (0.45, baseHz * det / osRate);
                const double dt2 = std::min (0.45, baseHz * det * osc2Ratio / osRate);

                const float o2 = renderOsc (p.wave2, v.p2[u], dt2, curMorph);
                const double fmOff = p.fm > 0.001f ? static_cast<double> (p.fm * (0.25f + 0.75f * amp) * o2 / static_cast<float> (kTwoPi)) : 0.0;
                const float o1 = renderOsc (p.wave1, v.p1[u] + fmOff, dt1, curMorph);

                float mixed = o1 * (1.0f - p.oscMix) + o2 * p.oscMix;
                if (p.ringMod > 0.001f)
                    mixed = mixed * (1.0f - p.ringMod) + (o1 * o2 * 1.45f) * p.ringMod;

                const float pan = normU * p.uniSpread;
                vL += mixed * (0.5f * (1.0f - pan * 0.8f));
                vR += mixed * (0.5f * (1.0f + pan * 0.8f));

                v.p1[u] += dt1; if (v.p1[u] >= 1.0) v.p1[u] -= std::floor (v.p1[u]);
                v.p2[u] += dt2; if (v.p2[u] >= 1.0) v.p2[u] -= std::floor (v.p2[u]);
            }

            vL *= uniNorm * 1.35f;
            vR *= uniNorm * 1.35f;

            if (p.sub > 0.001f)
            {
                const double dtS = std::min (0.45, baseHz * subMult / osRate);
                const int sw = (p.subWave == abyss::SubSine) ? abyss::Sine : (p.subWave == abyss::SubTri ? abyss::Tri : abyss::Square);
                const float subSig = p.sub * renderOsc (sw, v.subP, dtS, 0.5f);
                vL += subSig; vR += subSig;
                v.subP += dtS; if (v.subP >= 1.0) v.subP -= 1.0;
            }

            if (p.noise > 0.001f)
            {
                v.rng = v.rng * 1664525u + 1013904223u;
                const float n = p.noise * 0.6f * (static_cast<float> ((v.rng >> 8u) & 0xffffffu) / 8388608.0f - 1.0f);
                vL += n; vR += n;
            }

            const float trackOct = p.keyTrack * static_cast<float> (v.curPitch - 60.0) / 12.0f;
            const float velOct = p.fVel * (v.vel - 0.5f) * 2.2f;
            const float cutHz = p.cutoff * std::pow (2.0f, p.fEnv * fe + lfo1 * p.lfo1Filter + modWheel * 1.6f + trackOct + velOct);
            vL = v.fltL.process (vL, p.fltMode, cutHz, p.res, p.fltDrive, osRate);
            vR = v.fltR.process (vR, p.fltMode, cutHz, p.res, p.fltDrive, osRate);

            vL = applyDirt (vL, p.dirtMode, p.drive, v.holdL, v.holdCountL);
            vR = applyDirt (vR, p.dirtMode, p.drive, v.holdR, v.holdCountR);

            const float g = amp * v.vel * trem;
            sumL += vL * g;
            sumR += vR * g;
        }

        outL[i] = sumL * 0.45f;
        outR[i] = sumR * 0.45f;
    }
}

void AbyssAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels <= 0)
        return;

    buffer.clear();
    keyboardState.processNextMidiBuffer (midiMessages, 0, numSamples, true);
    const auto snap = readSnapshot();

    double bpm = 120.0;
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition())
            if (const auto hostBpm = pos->getBpm())
                bpm = *hostBpm;

    if (pendingPanic.exchange (false, std::memory_order_acquire))
    {
        for (auto& v : voices) v.reset();
        monoHeldCount = 0;
        sustainPedal = false;
        arp.reset();
        activePreviewNote = -1;
        previewReleaseCountdown = 0;
    }

    const int prevReq = pendingPreviewNote.exchange (-1, std::memory_order_acquire);
    if (prevReq >= 0)
    {
        if (activePreviewNote >= 0) releaseVoice (activePreviewNote, snap);
        triggerVoice (prevReq, pendingPreviewVel.load (std::memory_order_relaxed), snap);
        activePreviewNote = prevReq;
        previewReleaseCountdown = static_cast<int> (sr * 0.8);
    }

    // Ensure stereo working buffer for oversampling (handles mono host cleanly)
    juce::AudioBuffer<float> stereoWork;
    juce::AudioBuffer<float>* targetBuf = &buffer;
    if (numChannels == 1)
    {
        stereoWork.setSize (2, numSamples, false, false, true);
        stereoWork.clear();
        targetBuf = &stereoWork;
    }

    juce::dsp::AudioBlock<float> baseBlock (*targetBuf);
    auto osBlock = oversampling.processSamplesUp (baseBlock);
    auto* osL = osBlock.getChannelPointer (0);
    auto* osR = osBlock.getChannelPointer (1);

    auto handleIncomingOn = [&] (int n, float v) noexcept
    {
        if (snap.arpMode != abyss::ArpOff) arp.noteOn (n, v);
        else                               triggerVoice (n, v, snap);
    };
    auto handleIncomingOff = [&] (int n) noexcept
    {
        if (snap.arpMode != abyss::ArpOff) arp.noteOff (n);
        else                               releaseVoice (n, snap);
    };

    auto renderSpan = [&] (int baseFrom, int baseCount) noexcept
    {
        if (baseCount <= 0) return;
        arp.advance (baseCount, bpm, snap,
                     [&] (int n, float v) noexcept { triggerVoice (n, v, snap); },
                     [&] (int n) noexcept          { releaseVoice (n, snap); });
        renderVoices (osL + baseFrom * 2, osR + baseFrom * 2, baseCount * 2, snap);
    };

    int pos = 0;
    for (const auto meta : midiMessages)
    {
        const int evtPos = juce::jlimit (pos, numSamples, meta.samplePosition);
        if (evtPos > pos)
        {
            renderSpan (pos, evtPos - pos);
            pos = evtPos;
        }
        const auto m = meta.getMessage();
        if (m.isNoteOn())        handleIncomingOn (m.getNoteNumber(), m.getFloatVelocity());
        else if (m.isNoteOff())  handleIncomingOff (m.getNoteNumber());
        else if (m.isPitchWheel()) pitchBendNorm = (static_cast<float> (m.getPitchWheelValue()) - 8192.0f) / 8192.0f;
        else if (m.isController())
        {
            if (m.getControllerNumber() == 1)
                modWheel = static_cast<float> (m.getControllerValue()) / 127.0f;
            else if (m.getControllerNumber() == 64)
            {
                sustainPedal = (m.getControllerValue() >= 64);
                if (! sustainPedal)
                    for (auto& v : voices)
                        if (v.active && v.sustainedByPedal)
                        {
                            v.sustainedByPedal = false;
                            v.released = true;
                            v.ampEnv.noteOff();
                            v.filtEnv.noteOff();
                        }
            }
            else if (m.getControllerNumber() == 120 || m.getControllerNumber() == 123)
            {
                for (auto& v : voices) v.reset();
                monoHeldCount = 0;
                arp.reset();
            }
        }
        else if (m.isAllNotesOff() || m.isAllSoundOff())
        {
            for (auto& v : voices) v.reset();
            monoHeldCount = 0;
            arp.reset();
        }
    }
    if (pos < numSamples)
        renderSpan (pos, numSamples - pos);

    if (previewReleaseCountdown > 0)
    {
        previewReleaseCountdown -= numSamples;
        if (previewReleaseCountdown <= 0 && activePreviewNote >= 0)
        {
            releaseVoice (activePreviewNote, snap);
            activePreviewNote = -1;
        }
    }

    oversampling.processSamplesDown (baseBlock);

    auto* outL = targetBuf->getWritePointer (0);
    auto* outR = targetBuf->getWritePointer (1);
    fxRack.process (outL, outR, numSamples, snap);

    if (numChannels == 1)
    {
        auto* monoOut = buffer.getWritePointer (0);
        for (int i = 0; i < numSamples; ++i)
            monoOut[i] = 0.5f * (outL[i] + outR[i]);
    }

    // Update live meters & scope
    float pkL = 0.0f, pkR = 0.0f;
    int wp = scopeWritePos.load (std::memory_order_relaxed);
    for (int i = 0; i < numSamples; ++i)
    {
        pkL = std::max (pkL, std::abs (outL[i]));
        pkR = std::max (pkR, std::abs (outR[i]));
        scopeRing[static_cast<size_t> (wp)].store (0.5f * (outL[i] + outR[i]), std::memory_order_relaxed);
        wp = (wp + 1) & (kScopeSize - 1);
    }
    scopeWritePos.store (wp, std::memory_order_release);

    meterPeakL.store (std::max (pkL, meterPeakL.load (std::memory_order_relaxed) * 0.88f), std::memory_order_relaxed);
    meterPeakR.store (std::max (pkR, meterPeakR.load (std::memory_order_relaxed) * 0.88f), std::memory_order_relaxed);

    int vCnt = 0;
    for (const auto& v : voices) if (v.active) ++vCnt;
    activeVoices.store (vCnt, std::memory_order_relaxed);
}

void AbyssAudioProcessor::copyScopeData (std::array<float, kScopeSize>& dest) const noexcept
{
    const int wp = scopeWritePos.load (std::memory_order_acquire);
    for (int i = 0; i < kScopeSize; ++i)
        dest[static_cast<size_t> (i)] = scopeRing[static_cast<size_t> ((wp + i) & (kScopeSize - 1))].load (std::memory_order_relaxed);
}

int AbyssAudioProcessor::getNumPrograms() { return static_cast<int> (abyss::getFactoryPresets().size()); }
int AbyssAudioProcessor::getCurrentProgram() { return currentProgramIndex; }
void AbyssAudioProcessor::setCurrentProgram (int index) { loadFactoryPreset (index); }
const juce::String AbyssAudioProcessor::getProgramName (int index)
{
    const auto& all = abyss::getFactoryPresets();
    return (index >= 0 && index < static_cast<int> (all.size())) ? all[static_cast<size_t> (index)].name : juce::String();
}

juce::String AbyssAudioProcessor::getCurrentPresetName() const { const juce::ScopedLock sl (nameLock); return currentPresetName; }
void AbyssAudioProcessor::setCurrentPresetName (const juce::String& name) { const juce::ScopedLock sl (nameLock); currentPresetName = name; }

void AbyssAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("presetName", getCurrentPresetName(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void AbyssAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            const auto n = tree.getProperty ("presetName").toString();
            apvts.replaceState (tree);
            if (n.isNotEmpty()) setCurrentPresetName (n);
        }
    }
}

juce::File AbyssAudioProcessor::getUserPresetsFolder() const
{
    auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("FINSTA AUDIOWORKS").getChildFile ("ABYSS").getChildFile ("Presets");
    dir.createDirectory();
    return dir;
}

juce::StringArray AbyssAudioProcessor::listUserPresets() const
{
    juce::StringArray out;
    for (const auto& f : getUserPresetsFolder().findChildFiles (juce::File::findFiles, false, "*.xml"))
        out.add (f.getFileNameWithoutExtension());
    out.sort (true);
    return out;
}

bool AbyssAudioProcessor::saveUserPreset (const juce::String& name)
{
    const auto safe = juce::File::createLegalFileName (name).trim();
    if (safe.isEmpty()) return false;
    auto state = apvts.copyState();
    state.setProperty ("presetName", safe, nullptr);
    if (auto xml = state.createXml())
        if (xml->writeTo (getUserPresetsFolder().getChildFile (safe + ".xml")))
        {
            setCurrentPresetName (safe);
            return true;
        }
    return false;
}

bool AbyssAudioProcessor::loadUserPreset (const juce::String& name)
{
    if (auto xml = juce::parseXML (getUserPresetsFolder().getChildFile (name + ".xml")))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            setCurrentPresetName (name);
            panicStopAll();
            return true;
        }
    return false;
}

juce::Result AbyssAudioProcessor::renderOneShotToWav (const juce::File& targetFile, int midiNote, double sampleRate, double holdSeconds) const
{
    AbyssAudioProcessor offline;
    offline.applySnapshot (readSnapshot(), false);
    offline.prepareToPlay (sampleRate, 256);

    const auto snap = readSnapshot();
    const double tail = (snap.reverbMix > 0.005f ? static_cast<double> (snap.reverbSize) * 0.85 : 0.0)
                      + (snap.delayMix > 0.005f ? static_cast<double> (snap.delayTime) * 3.0 : 0.0)
                      + static_cast<double> (snap.aRel) + 0.3;
    const double totalSec = juce::jlimit (0.6, 14.0, holdSeconds + tail);
    const int totalFrames = static_cast<int> (std::ceil (totalSec * sampleRate));
    const int releaseFrame = static_cast<int> (std::ceil (holdSeconds * sampleRate));

    juce::AudioBuffer<float> audio (2, totalFrames);
    audio.clear();
    juce::AudioBuffer<float> blk (2, 256);
    juce::MidiBuffer midi;
    bool sentOn = false, sentOff = false;

    for (int pos = 0; pos < totalFrames; pos += 256)
    {
        const int n = std::min (256, totalFrames - pos);
        blk.setSize (2, n, false, false, true);
        midi.clear();
        if (! sentOn) { midi.addEvent (juce::MidiMessage::noteOn (1, midiNote, 0.9f), 0); sentOn = true; }
        if (! sentOff && pos >= releaseFrame) { midi.addEvent (juce::MidiMessage::noteOff (1, midiNote), 0); sentOff = true; }
        offline.processBlock (blk, midi);
        audio.copyFrom (0, pos, blk, 0, 0, n);
        audio.copyFrom (1, pos, blk, 1, 0, n);
    }

    int lastNonSilent = std::min (totalFrames, static_cast<int> (sampleRate * 0.25));
    for (int i = totalFrames - 1; i >= lastNonSilent; --i)
        if (std::abs (audio.getSample (0, i)) > 1.0e-4f || std::abs (audio.getSample (1, i)) > 1.0e-4f)
        {
            lastNonSilent = std::min (totalFrames, i + static_cast<int> (sampleRate * 0.02));
            break;
        }

    targetFile.getParentDirectory().createDirectory();
    std::unique_ptr<juce::OutputStream> outStream (targetFile.createOutputStream());
    if (outStream == nullptr) return juce::Result::fail ("Cannot create WAV output file.");
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (outStream, juce::AudioFormatWriterOptions{}
                                                      .withSampleRate (sampleRate)
                                                      .withNumChannels (2)
                                                      .withBitsPerSample (24)
                                                      .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::integral));
    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (audio, 0, lastNonSilent))
        return juce::Result::fail ("Failed writing WAV file.");
    return juce::Result::ok();
}

juce::AudioProcessorEditor* AbyssAudioProcessor::createEditor() { return new AbyssAudioProcessorEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()        { return new AbyssAudioProcessor(); }

