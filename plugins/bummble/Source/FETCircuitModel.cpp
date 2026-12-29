#include "FETCircuitModel.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace bummble::circuit {
namespace {
constexpr float kMinResistance = 100.0f;
constexpr float kMaxResistance = 1.0e9f;
constexpr float kLn10Over20 = 0.11512925464970229f;
float finiteOr(float x, float fallback) noexcept { return std::isfinite(x) ? x : fallback; }
float clampFinite(float x, float fallback, float lo, float hi) noexcept {
    return std::clamp(finiteOr(x, fallback), lo, hi);
}
float onePoleCoefficient(double sampleRate, float seconds) noexcept {
    const double t = std::max(1.0e-6, static_cast<double>(seconds));
    return static_cast<float>(std::exp(-1.0 / (sampleRate * t)));
}
}

JfetOperatingPoint JfetCharacterization::evaluate(const JfetParameters& parameters,
                                                   float gateVoltage,
                                                   float drainSourceVoltage) noexcept {
    JfetParameters p = parameters;
    p.idssAmp = clampFinite(p.idssAmp, 0.003f, 0.0001f, 0.02f);
    p.vgsOffVolt = clampFinite(p.vgsOffVolt, -3.0f, -6.0f, -0.5f);
    p.seriesResistanceOhm = clampFinite(p.seriesResistanceOhm, 27000.0f, 1000.0f, 100000.0f);
    p.channelModulation = clampFinite(p.channelModulation, 0.015f, 0.0f, 0.2f);
    p.maxDrainVoltage = clampFinite(p.maxDrainVoltage, 24.0f, 1.0f, 100.0f);

    const float vgs = clampFinite(gateVoltage, p.vgsOffVolt, -20.0f, 0.0f);
    const float vds = clampFinite(drainSourceVoltage, 0.0f, 0.0f, p.maxDrainVoltage);
    const float overdrive = std::max(0.0f, vgs - p.vgsOffVolt);
    const float beta = p.idssAmp / (p.vgsOffVolt * p.vgsOffVolt);

    float current = 0.0f;
    if (overdrive > 1.0e-6f && vds > 0.0f) {
        const float vdsSat = std::min(overdrive, p.maxDrainVoltage);
        if (vds < vdsSat)
            current = beta * (2.0f * overdrive * vds - vds * vds);
        else
            current = beta * overdrive * overdrive;
        current *= (1.0f + p.channelModulation * vds);
    }
    current = std::max(0.0f, finiteOr(current, 0.0f));

    const float conductance = (overdrive > 1.0e-6f)
        ? 2.0f * beta * overdrive : 0.0f;
    const float smallSignalR = (conductance > 1.0e-12f)
        ? 1.0f / conductance : kMaxResistance;
    const float dcR = (current > 1.0e-12f)
        ? vds / current : kMaxResistance;
    const float safeR = std::clamp(smallSignalR, kMinResistance, kMaxResistance);
    const float divider = safeR / (p.seriesResistanceOhm + safeR);

    JfetOperatingPoint result;
    result.gateVoltage = vgs;
    result.drainSourceVoltage = vds;
    result.drainCurrentAmp = current;
    result.dcChannelResistanceOhm = std::clamp(dcR, kMinResistance, kMaxResistance);
    result.smallSignalResistanceOhm = safeR;
    result.shuntDividerGain = std::clamp(divider, 0.0f, 1.0f);
    return result;
}

void JfetShuntCell::configure(const JfetParameters& p) noexcept {
    const float idss = clampFinite(p.idssAmp, 0.003f, 0.0001f, 0.02f);
    const float vp = clampFinite(p.vgsOffVolt, -3.0f, -6.0f, -0.5f);
    const float rs = clampFinite(p.seriesResistanceOhm, 27000.0f, 1000.0f, 100000.0f);
    const float qb = clampFinite(p.qBiasOffsetVolt, 0.20f, 0.01f, 2.0f);
    const float span = clampFinite(p.controlSpanVolt, 0.75f, 0.01f, 2.5f);
    const float mod = clampFinite(p.channelModulation, 0.015f, 0.0f, 0.2f);
    const float maxV = clampFinite(p.maxDrainVoltage, 24.0f, 1.0f, 100.0f);
    const float cgd = clampFinite(p.cgdFarad, 18.0e-12f, 0.0f, 5.0e-9f);
    const float cds = clampFinite(p.cdsFarad, 12.0e-12f, 0.0f, 5.0e-9f);

    const bool idleDirty = !idleGainsValid_
        || p_.idssAmp != idss
        || p_.vgsOffVolt != vp
        || p_.seriesResistanceOhm != rs
        || p_.qBiasOffsetVolt != qb
        || p_.channelModulation != mod
        || p_.maxDrainVoltage != maxV;

    p_.idssAmp = idss;
    p_.vgsOffVolt = vp;
    p_.seriesResistanceOhm = rs;
    p_.qBiasOffsetVolt = qb;
    p_.controlSpanVolt = span;
    p_.channelModulation = mod;
    p_.maxDrainVoltage = maxV;
    p_.cgdFarad = cgd;
    p_.cdsFarad = cds;
    previousDrainNode_ = std::clamp(previousDrainNode_, -p_.maxDrainVoltage, p_.maxDrainVoltage);

    if (idleDirty) {
        const float idleGate = std::min(-0.001f, p_.vgsOffVolt + p_.qBiasOffsetVolt);
        idleGain_ = std::max(1.0e-6f, solveDrainNode(kIdleLevel, idleGate) / kIdleLevel);
        idleGainZero_ = std::max(1.0e-6f, solveDrainNode(1.0e-5f, idleGate) / 1.0e-5f);
        idleGainsValid_ = true;
    }
}

void JfetShuntCell::prepare(double sampleRate) noexcept {
    sampleRate_ = (std::isfinite(sampleRate) && sampleRate >= 8000.0 && sampleRate <= 384000.0)
        ? sampleRate : 48000.0;
    reset();
}

float JfetShuntCell::channelResistance(float vgs) const noexcept {
    // Small-VDS channel conductance from the JFET square-law relation:
    // Id ~= beta * (2*(Vgs - Vp)*Vds - Vds^2), beta = IDSS / Vp^2.
    // dId/dVds at VDS=0 is 2*beta*(Vgs - Vp).
    const float vp = p_.vgsOffVolt;
    const float overdrive = std::max(0.0f, vgs - vp);
    if (overdrive <= 1.0e-5f) return kMaxResistance;
    const float beta = p_.idssAmp / (vp * vp);
    const float conductance = 2.0f * beta * overdrive;
    if (!(conductance > 0.0f) || !std::isfinite(conductance)) return kMaxResistance;
    return std::clamp(1.0f / conductance, kMinResistance, kMaxResistance);
}

float JfetShuntCell::drainCurrent(float drainVoltage, float gateVoltage) const noexcept {
    // Symmetric-magnitude, quasi-static N-JFET model. The channel follows the
    // Shockley gradual-channel relation in the ohmic region and pinches off in
    // saturation. Channel-length modulation is a first-order fitted term.
    const float vp = p_.vgsOffVolt;
    const float vds = std::clamp(std::fabs(drainVoltage), 0.0f, p_.maxDrainVoltage);
    const float vov = std::max(0.0f, gateVoltage - vp);
    if (vov <= 1.0e-6f || vds <= 0.0f)
        return 0.0f;

    const float beta = p_.idssAmp / (vp * vp);
    const float vdsSat = std::min(vov, p_.maxDrainVoltage);
    float current = 0.0f;
    if (vds < vdsSat) {
        current = beta * (2.0f * vov * vds - vds * vds);
    } else {
        current = beta * vov * vov;
    }
    current *= (1.0f + p_.channelModulation * vds);
    return std::max(0.0f, current);
}

float JfetShuntCell::solveDrainNode(float inputMagnitude, float gateVoltage) const noexcept {
    // Solve KCL: (Vin - Vnode)/Rseries = ID(Vnode,VGS).
    // Bisection is deterministic and bounded; no allocation or iteration
    // dependent on signal history occurs in the audio callback.
    const float vin = std::clamp(std::fabs(inputMagnitude), 0.0f, p_.maxDrainVoltage);
    if (vin <= 1.0e-12f)
        return 0.0f;

    float lo = 0.0f;
    float hi = vin;
    for (int i = 0; i < 28; ++i) {
        const float mid = 0.5f * (lo + hi);
        const float sourceCurrent = (vin - mid) / p_.seriesResistanceOhm;
        const float fetCurrent = drainCurrent(mid, gateVoltage);
        if (sourceCurrent > fetCurrent)
            lo = mid;
        else
            hi = mid;
    }
    return 0.5f * (lo + hi);
}

float JfetShuntCell::solveDynamicDrainNode(float inputVoltage, float gateVoltage) const noexcept {
    // Backward-Euler charge model for effective Cds + Cgd on a bipolar drain node.
    // Using signed voltage avoids rectifying the capacitive current at zero crossings.
    const float vin = std::clamp(inputVoltage, -p_.maxDrainVoltage, p_.maxDrainVoltage);
    if (std::fabs(vin) <= 1.0e-12f && p_.cgdFarad == 0.0f && p_.cdsFarad == 0.0f)
        return 0.0f;

    const float dt = static_cast<float>(1.0 / sampleRate_);
    const float cTotal = p_.cdsFarad + p_.cgdFarad;
    const float gCap = cTotal / dt;
    const float gateFeed = p_.cgdFarad * (gateVoltage - previousGateVoltage_) / dt;
    const float gateMargin = std::fabs(gateFeed) * p_.seriesResistanceOhm + 1.0e-9f;
    // The node lies between the source/previous-node extremes widened by gate feedthrough.
    float lo = std::max(-p_.maxDrainVoltage, std::min(vin, previousDrainNode_) - gateMargin);
    float hi = std::min(p_.maxDrainVoltage, std::max(vin, previousDrainNode_) + gateMargin);
    for (int i = 0; i < 20; ++i) {
        const float node = 0.5f * (lo + hi);
        const float sourceCurrent = (vin - node) / p_.seriesResistanceOhm;
        const float fetCurrent = std::copysign(drainCurrent(node, gateVoltage), node);
        const float capacitorCurrent = gCap * (node - previousDrainNode_) - gateFeed;
        const float residual = sourceCurrent - fetCurrent - capacitorCurrent;
        if (residual > 0.0f) lo = node;
        else hi = node;
    }
    return 0.5f * (lo + hi);
}

float JfetShuntCell::attenuationForResistance(float resistance) const noexcept {
    // Documented 1176 shunt topology: 27k series resistor and FET to ground.
    return resistance / (p_.seriesResistanceOhm + resistance);
}

void JfetShuntCell::reset() noexcept {
    const float vgs = std::min(-0.001f, p_.vgsOffVolt + p_.qBiasOffsetVolt);
    const float r = channelResistance(vgs);
    quiescentAttenuation_ = attenuationForResistance(r);
    state_.gateVoltage = vgs;
    state_.channelResistanceOhm = r;
    state_.attenuation = 1.0f;
    state_.drainNodeVolt = 0.0f;
    previousDrainNode_ = 0.0f;
    previousGateVoltage_ = vgs;
}

float JfetShuntCell::process(float input, float controlEnvelope) noexcept {
    controlEnvelope = clampFinite(controlEnvelope, 0.0f, 0.0f, 1.0f);
    const float gateVoltage = std::min(-0.001f, p_.vgsOffVolt + p_.qBiasOffsetVolt
        + controlEnvelope * p_.controlSpanVolt);
    return processWithGateVoltage(input, gateVoltage);
}

float JfetShuntCell::processWithGateVoltage(float input, float gateVoltage) noexcept {
    input = finiteOr(input, 0.0f);
    gateVoltage = clampFinite(gateVoltage, p_.vgsOffVolt, -6.0f, -0.001f);
    const float vgs = std::min(-0.001f, gateVoltage);
    const float resistance = channelResistance(vgs);

    // The sample itself now participates in the FET law. This replaces the
    // previous static small-signal divider multiplier with a nonlinear
    // drain-node solution, producing level-dependent transfer and harmonics.
    const float node = solveDynamicDrainNode(input, vgs);
    const float absIn = std::fabs(input);
    const float idleNorm = idleGainZero_ + (idleGain_ - idleGainZero_)
        * std::min(absIn / kIdleLevel, 1.0f);
    const float rawGain = (absIn > 1.0e-9f) ? (node / input) : idleGainZero_;
    const float gain = std::clamp(rawGain / idleNorm, 0.0f, 2.0f);

    state_.gateVoltage = vgs;
    state_.channelResistanceOhm = resistance;
    state_.attenuation = gain;
    state_.drainNodeVolt = node;
    previousDrainNode_ = node;
    previousGateVoltage_ = vgs;
    return input * gain;
}

void FeedbackControlLoop::prepare(double sampleRate) noexcept {
    sampleRate_ = (std::isfinite(sampleRate) && sampleRate >= 8000.0 && sampleRate <= 384000.0)
        ? sampleRate : 48000.0;
    reset();
}

void FeedbackControlLoop::configure(const ControlParameters& p) noexcept {
    p_.attackSeconds = clampFinite(p.attackSeconds, 0.0002f, 0.00002f, 0.0008f);
    p_.releaseSeconds = clampFinite(p.releaseSeconds, 0.3f, 0.05f, 1.1f);
    p_.detectorScale = clampFinite(p.detectorScale, 1.0f, 0.01f, 100.0f);
    p_.detectorBias = clampFinite(p.detectorBias, 0.0f, 0.0f, 1.0f);
    p_.qBias = clampFinite(p.qBias, 0.20f, 0.0f, 1.0f);
    p_.rectifierThresholdVolt = clampFinite(p.rectifierThresholdVolt, 0.0f, 0.0f, 1.0f);
    p_.rectifierSoftnessVolt = clampFinite(p.rectifierSoftnessVolt, 0.015f, 0.001f, 0.25f);
    p_.positiveLegGain = clampFinite(p.positiveLegGain, 1.0f, 0.0f, 2.0f);
    p_.negativeLegGain = clampFinite(p.negativeLegGain, 1.0f, 0.0f, 2.0f);
}

float FeedbackControlLoop::rectifyLeg(float input, float gain) const noexcept {
    // Smooth, bounded approximation of a diode leg. Subtracting the zero-input
    // offset prevents the soft knee from charging the storage state at silence.
    const float x = input - p_.rectifierThresholdVolt;
    const float softness = p_.rectifierSoftnessVolt;
    const float knee = 0.5f * (x + std::sqrt(x * x + softness * softness));
    const float zeroOffset = 0.5f * softness;
    return std::max(0.0f, knee - zeroOffset) * gain;
}

float FeedbackControlLoop::process(float postCellSample) noexcept {
    const float sample = finiteOr(postCellSample, 0.0f);
    // The two legs represent opposite phases of the documented full-wave
    // detector concept. Their detailed diode/transistor circuit remains open.
    state_.positiveRectifierLevel = rectifyLeg(sample, p_.positiveLegGain);
    state_.negativeRectifierLevel = rectifyLeg(-sample, p_.negativeLegGain);
    const float rectified = state_.positiveRectifierLevel + state_.negativeRectifierLevel;
    state_.rectifiedLevel = rectified;
    const float target = std::clamp(rectified * p_.detectorScale + p_.detectorBias, 0.0f, 1.0f);
    const float seconds = target > state_.envelope ? p_.attackSeconds : p_.releaseSeconds;
    const float coeff = onePoleCoefficient(sampleRate_, seconds);
    state_.envelope = coeff * state_.envelope + (1.0f - coeff) * target;
    state_.controlVoltage = state_.envelope;
    return state_.controlVoltage;
}

void FeedbackControlLoop::reset() noexcept { state_ = {}; }

void GateDriver::prepare(double sampleRate) noexcept {
    sampleRate_ = (std::isfinite(sampleRate) && sampleRate >= 8000.0 && sampleRate <= 384000.0)
        ? sampleRate : 48000.0;
    reset();
}

void GateDriver::configure(float cutoffVoltage, float qBiasOffset, float controlSpan,
                           const GateDriverParameters& p) noexcept {
    cutoffVoltage_ = clampFinite(cutoffVoltage, -3.0f, -6.0f, -0.5f);
    qBiasOffset_ = clampFinite(qBiasOffset, 0.20f, 0.0f, 2.0f);
    controlSpan_ = clampFinite(controlSpan, 0.75f, 0.0f, 6.0f);
    p_.outputResistanceOhm = clampFinite(p.outputResistanceOhm, 10000.0f, 0.0f, 1.0e7f);
    p_.effectiveGateCapacitanceFarad = clampFinite(
        p.effectiveGateCapacitanceFarad, 1.0e-9f, 0.0f, 1.0e-6f);
    p_.minimumGateVoltage = clampFinite(p.minimumGateVoltage, -6.0f, -20.0f, -0.001f);
    p_.maximumGateVoltage = clampFinite(p.maximumGateVoltage, -0.001f,
                                        p_.minimumGateVoltage, 0.0f);
    state_.gateVoltage = std::clamp(state_.gateVoltage, p_.minimumGateVoltage, p_.maximumGateVoltage);
    const double tau = static_cast<double>(p_.outputResistanceOhm)
        * static_cast<double>(p_.effectiveGateCapacitanceFarad);
    smoothingCoefficient_ = tau > 0.0
        ? static_cast<float>(std::exp(-1.0 / (sampleRate_ * tau))) : 0.0f;
}

float GateDriver::process(float detectorControl) noexcept {
    detectorControl = clampFinite(detectorControl, 0.0f, 0.0f, 1.0f);
    const float target = std::clamp(cutoffVoltage_ + qBiasOffset_
        + detectorControl * controlSpan_, p_.minimumGateVoltage, p_.maximumGateVoltage);
    state_.detectorControl = detectorControl;
    state_.targetGateVoltage = target;

    state_.gateVoltage = smoothingCoefficient_ * state_.gateVoltage
        + (1.0f - smoothingCoefficient_) * target;
    state_.gateVoltage = std::clamp(state_.gateVoltage,
                                    p_.minimumGateVoltage, p_.maximumGateVoltage);
    return state_.gateVoltage;
}

void GateDriver::reset() noexcept {
    const float idle = std::clamp(cutoffVoltage_ + qBiasOffset_,
                                  p_.minimumGateVoltage, p_.maximumGateVoltage);
    state_ = {};
    state_.targetGateVoltage = idle;
    state_.gateVoltage = idle;
}

void UreiStyleGainReduction::prepare(double sampleRate) noexcept {
    sampleRate_ = (std::isfinite(sampleRate) && sampleRate >= 8000.0 && sampleRate <= 384000.0)
        ? sampleRate : 48000.0;
    configure(CircuitParameters{});
    cell_.prepare(sampleRate_);
    gateDriver_.prepare(sampleRate_);
    reductionDb_ = sustainedDb_ = 0.0f;
}

void UreiStyleGainReduction::configure(const CircuitParameters& p) noexcept {
    // Called once per audio block: must not reset any signal state.
    p_ = p;
    p_.fet.idssAmp = clampFinite(p.fet.idssAmp, 0.003f, 0.0001f, 0.02f);
    p_.fet.vgsOffVolt = clampFinite(p.fet.vgsOffVolt, -3.0f, -6.0f, -0.5f);
    p_.fet.seriesResistanceOhm = clampFinite(p.fet.seriesResistanceOhm, 27000.0f, 1000.0f, 100000.0f);
    p_.fet.qBiasOffsetVolt = clampFinite(p.fet.qBiasOffsetVolt, 0.20f, 0.01f, 2.0f);
    p_.control.thresholdDb = clampFinite(p.control.thresholdDb, -18.0f, -60.0f, 0.0f);
    p_.control.ratio = clampFinite(p.control.ratio, 4.0f, 1.0f, 20.0f);
    cell_.configure(p_.fet);
    attackCoeff_ = onePoleCoefficient(sampleRate_, clampFinite(p.control.attackSeconds, 0.0002f, 0.00002f, 0.01f));
    const float release = clampFinite(p.control.releaseSeconds, 0.3f, 0.02f, 1.1f);
    releaseCoeff_ = onePoleCoefficient(sampleRate_, release);
    sustainCharge_ = 1.0f - onePoleCoefficient(sampleRate_, 0.5f);
    sustainDecay_ = onePoleCoefficient(sampleRate_, std::max(0.4f, 4.0f * release));

    const float vp = p_.fet.vgsOffVolt;
    const float beta = p_.fet.idssAmp / (vp * vp);
    auto divider = [&](float overdrive) {
        const float r = 1.0f / (2.0f * beta * overdrive);
        return r / (p_.fet.seriesResistanceOhm + r);
    };
    idleDivider_ = divider(p_.fet.qBiasOffsetVolt);
    maxReductionDb_ = 20.0f * std::log10(idleDivider_ / divider(-0.001f - vp));
    // Control 0..1 spans idle bias up to the fully conducting gate voltage.
    gateDriver_.configure(vp, p_.fet.qBiasOffsetVolt,
                          -0.001f - vp - p_.fet.qBiasOffsetVolt, p_.gateDriver);
}

float UreiStyleGainReduction::gateVoltageFor(float reductionDb) const noexcept {
    // Inverse of the small-signal shunt divider.
    const float d = idleDivider_ * std::exp(-kLn10Over20 * reductionDb);
    const float vp = p_.fet.vgsOffVolt;
    const float beta = p_.fet.idssAmp / (vp * vp);
    return vp + (1.0f - d) / (2.0f * beta * p_.fet.seriesResistanceOhm * d);
}

float UreiStyleGainReduction::process(float input, float detectorInput) noexcept {
    input = finiteOr(input, 0.0f);
    const float inputDb = 20.0f * std::log10(std::max(std::fabs(finiteOr(detectorInput, 0.0f)), 1.0e-6f));
    const float k = p_.control.ratio - 1.0f;
    const float a = 1.0f - attackCoeff_;
    const float attacked = (attackCoeff_ * reductionDb_ + a * k * (inputDb - p_.control.thresholdDb))
        / (1.0f + a * k);
    if (p_.control.autoRelease) {
        const float target = 0.6f * reductionDb_;
        sustainedDb_ = target > sustainedDb_ ? sustainedDb_ + sustainCharge_ * (target - sustainedDb_)
                                             : sustainedDb_ * sustainDecay_;
    } else {
        sustainedDb_ = 0.0f;
    }
    const float released = std::max(releaseCoeff_ * reductionDb_, sustainedDb_);
    reductionDb_ = std::min(std::max(attacked, released), maxReductionDb_);
    const float idle = p_.fet.vgsOffVolt + p_.fet.qBiasOffsetVolt;
    const float drive = (gateVoltageFor(reductionDb_) - idle) / (-0.001f - idle);
    return cell_.processWithGateVoltage(input, gateDriver_.process(drive));
}

void UreiStyleGainReduction::reset() noexcept {
    cell_.reset();
    gateDriver_.reset();
    reductionDb_ = sustainedDb_ = 0.0f;
}

} // namespace bummble::circuit
