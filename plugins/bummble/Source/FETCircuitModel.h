#pragma once

#include <cstddef>
#include <cstdint>

namespace bummble::circuit {

// A calibratable low-VDS JFET channel model. It uses the Shockley/JFET
// square-law approximation around VDS ~= 0, not a full SPICE transistor model.
struct JfetParameters {
    float idssAmp = 0.003f;       // nominal 2N5457 mid-bin starting point; calibrate per device
    float vgsOffVolt = -3.0f;     // representative only; datasheet range is very wide
    float seriesResistanceOhm = 27000.0f; // R5 in the documented shunt attenuator
    float qBiasOffsetVolt = 0.20f; // operating distance from cutoff; calibration parameter
    float controlSpanVolt = 0.75f; // control voltage travel; calibration parameter
    float channelModulation = 0.015f; // provisional lambda [1/V], fit from reference captures
    float maxDrainVoltage = 24.0f; // numerical/model operating bound, not a claimed Rev-D rail
    float cgdFarad = 18.0e-12f; // provisional effective gate-drain capacitance
    float cdsFarad = 12.0e-12f; // provisional effective drain-source capacitance
};

struct JfetState {
    float gateVoltage = -2.8f;
    float channelResistanceOhm = 1.0e9f;
    float attenuation = 1.0f;
    float drainNodeVolt = 0.0f;
};

class JfetShuntCell {
public:
    void prepare(double sampleRate) noexcept;
    void configure(const JfetParameters& p) noexcept;
    float process(float input, float controlEnvelope) noexcept;
    float processWithGateVoltage(float input, float gateVoltage) noexcept;
    void reset() noexcept;
    JfetState state() const noexcept { return state_; }
private:
    JfetParameters p_{};
    JfetState state_{};
    float quiescentAttenuation_ = 1.0f;
    // Gain at idle bias, the 0 dB reference: at silence and at kIdleLevel.
    static constexpr float kIdleLevel = 0.01f;
    float idleGainZero_ = 1.0f, idleGain_ = 1.0f;
    double sampleRate_ = 48000.0;
    float previousDrainNode_ = 0.0f;
    float previousGateVoltage_ = -2.8f;
    bool idleGainsValid_ = false;
    float channelResistance(float vgs) const noexcept;
    float drainCurrent(float drainVoltage, float gateVoltage) const noexcept;
    float solveDrainNode(float inputMagnitude, float gateVoltage) const noexcept;
    float solveDynamicDrainNode(float inputVoltage, float gateVoltage) const noexcept;
    float attenuationForResistance(float resistance) const noexcept;
};

struct ControlParameters {
    float attackSeconds = 0.0002f;  // 0.2 ms provisional; UI mapping later calibrated
    float releaseSeconds = 0.3f;   // 300 ms provisional
    float detectorScale = 1.0f;    // ratio-network calibration multiplier
    float detectorBias = 0.0f;     // ratio-network calibration offset
    float qBias = 0.20f;           // normalized gate-bias trim 0..1
    float rectifierThresholdVolt = 0.0f; // provisional effective diode knee
    float rectifierSoftnessVolt = 0.015f; // provisional smooth-knee width
    float thresholdDb = -18.0f; // peak dBFS at the cell input
    float ratio = 4.0f;
    bool autoRelease = false;   // sustained reduction lets go more slowly
    float positiveLegGain = 1.0f; // provisional phase-leg balance trim
    float negativeLegGain = 1.0f; // provisional phase-leg balance trim
};

struct ControlState {
    float positiveRectifierLevel = 0.0f;
    float negativeRectifierLevel = 0.0f;
    float rectifiedLevel = 0.0f;
    float envelope = 0.0f; // detector storage-capacitor state, normalized by calibration
    float controlVoltage = 0.0f;
    float gainReductionDb = 0.0f;
};

// Functional two-leg detector model: opposite-polarity half-wave legs, an
// effective diode-knee model, asymmetric RC storage, and a calibrated control
// transfer. This is intentionally not a transistor-level Rev-D reconstruction.
class FeedbackControlLoop {
public:
    void prepare(double sampleRate) noexcept;
    void configure(const ControlParameters& p) noexcept;
    float process(float postCellSample) noexcept;
    void reset() noexcept;
    ControlState state() const noexcept { return state_; }
private:
    float rectifyLeg(float input, float gain) const noexcept;
    double sampleRate_ = 48000.0;
    ControlParameters p_{};
    ControlState state_{};
};

// Gate-driver abstraction between the detector storage node and the JFET gate.
// The output R/C are provisional effective values, not verified Rev-D component values.
struct GateDriverParameters {
    float outputResistanceOhm = 10000.0f;
    float effectiveGateCapacitanceFarad = 1.0e-9f;
    float minimumGateVoltage = -6.0f;
    float maximumGateVoltage = -0.001f;
};

struct GateDriverState {
    float detectorControl = 0.0f;
    float targetGateVoltage = -2.8f;
    float gateVoltage = -2.8f;
};

class GateDriver {
public:
    void prepare(double sampleRate) noexcept;
    void configure(float cutoffVoltage, float qBiasOffset, float controlSpan,
                   const GateDriverParameters& p) noexcept;
    float process(float detectorControl) noexcept;
    void reset() noexcept;
    GateDriverState state() const noexcept { return state_; }
private:
    double sampleRate_ = 48000.0;
    float cutoffVoltage_ = -3.0f;
    float qBiasOffset_ = 0.20f;
    float controlSpan_ = 0.75f;
    GateDriverParameters p_{};
    GateDriverState state_{};
    float smoothingCoefficient_ = 0.0f;
};

struct JfetOperatingPoint {
    float gateVoltage = 0.0f;
    float drainSourceVoltage = 0.0f;
    float drainCurrentAmp = 0.0f;
    float dcChannelResistanceOhm = 1.0e9f;
    float smallSignalResistanceOhm = 1.0e9f;
    float shuntDividerGain = 1.0f;
};

// Static characterization helpers for offline sweeps and calibration.
// They do not add work to the real-time audio callback.
class JfetCharacterization {
public:
    static JfetOperatingPoint evaluate(const JfetParameters& parameters,
                                       float gateVoltage,
                                       float drainSourceVoltage) noexcept;
};

struct CircuitParameters {
    JfetParameters fet{};
    ControlParameters control{};
    GateDriverParameters gateDriver{};
};

// Feedback-law compressor around the JFET cell. The detector solves
// GR = (ratio - 1) * (outputDb - thresholdDb) with no sample delay, assuming the
// cell delivers the requested gain, then sets the gate voltage that produces it.
// FeedbackControlLoop (the old rectifier model) is not part of this audio path.
class UreiStyleGainReduction {
public:
    void prepare(double sampleRate) noexcept;
    void configure(const CircuitParameters& p) noexcept;
    float process(float input) noexcept { return process(input, input); }
    // detectorInput may come from another channel so that a stereo pair moves together.
    float process(float input, float detectorInput) noexcept;
    // Cheap per-sample update, used to smooth knob moves.
    void setCurve(float thresholdDb, float ratio) noexcept {
        p_.control.thresholdDb = thresholdDb;
        p_.control.ratio = ratio;
    }
    void reset() noexcept;
    JfetState fetState() const noexcept { return cell_.state(); }
    // Normalized view (0..1 of the cell's range) of the same detector state.
    ControlState controlState() const noexcept {
        ControlState c;
        c.envelope = c.controlVoltage = maxReductionDb_ > 0.0f ? reductionDb_ / maxReductionDb_ : 0.0f;
        c.gainReductionDb = reductionDb_;
        return c;
    }
    GateDriverState gateDriverState() const noexcept { return gateDriver_.state(); }
    // Smoothed gain reduction the detector is asking for, positive dB.
    float requestedReductionDb() const noexcept { return reductionDb_; }
private:
    float gateVoltageFor(float reductionDb) const noexcept;
    JfetShuntCell cell_{};
    GateDriver gateDriver_{};
    CircuitParameters p_{};
    double sampleRate_ = 48000.0;
    float attackCoeff_ = 0.0f, releaseCoeff_ = 0.0f;
    float idleDivider_ = 1.0f, maxReductionDb_ = 0.0f;
    float reductionDb_ = 0.0f;
    // Slow memory for auto release: only sustained reduction charges it.
    float sustainedDb_ = 0.0f, sustainCharge_ = 0.0f, sustainDecay_ = 0.0f;
};

} // namespace bummble::circuit
