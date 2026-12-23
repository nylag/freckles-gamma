#pragma once

#include "parameters.h"
#include "dsp/adsr.h"
#include "dsp/delay_line.h"
#include "dsp/ladder_filter.h"
#include "dsp/reverb.h"

#include <array>

namespace freckulator {

struct MeterSnapshot {
    std::array<float, kNumFreckles> laneLevel{}; // linear RMS envelope, post-volume/pan
    float vuL = -80.0f;                          // VU reading (0 VU = -18 dBFS)
    float vuR = -80.0f;
    bool clip = false;
};

class Engine {
public:
    Engine();

    void prepare(double sampleRate, int maxBlockSize);
    void reset();

    void setParameter(int id, double normalized);
    void setTempo(double bpm);
    void noteOn(float velocity = 1.0f);
    void noteOff();

    void process(const float* inL, const float* inR, float* outL, float* outR,
                 int numSamples) noexcept;

    std::array<float, kNumFreckles> laneMeters() const;
    // Signed stereo balance per lane: -1 fully left, +1 fully right, 0 centered.
    std::array<float, kNumFreckles> laneSides() const;
    float vuLeft() const;
    float vuRight() const;
    bool clipActive() const;
    int activeCount() const;

    // Testing/inspection hooks.
    double debugBaseTimeSeconds(int lane) const;
    double debugActiveGain(int lane) const;
    bool debugLaneCleared(int lane) const;
    bool debugAudioGate() const;
    bool debugMidiGate() const;
    double debugVuCoefficient() const { return vuCoef_; }
    double tempo() const { return tempoBpm_; }
    double sampleRate() const { return sampleRate_; }
    // Signed cross-modulation value applied to a lane's time/cutoff on the most
    // recent sample (zero for inactive lanes). Intended for tests.
    double debugScatterDonor(int lane) const;
    double debugEnvValue(int lane) const;

private:
    struct Lane {
        StereoDelayLine delay;
        LadderFilter filterL;
        LadderFilter filterR;
        AdsrEnvelope env;

        // Targets from parameters.
        double timeMsTarget = 250.0;
        int divisionTarget = 7;
        double baseTimeTargetSec = 0.25;
        double feedbackTarget = 0.45;
        double volumeTargetGain = 0.31622776601683794; // -10 dB
        double cutoffLog2Target = 12.666;
        double resonanceTarget = 0.15;
        double envAmountTarget = 2.0;
        double attackMsTarget = 5.0;
        double decayMsTarget = 300.0;
        double sustainTarget = 0.40;
        double releaseMsTarget = 500.0;
        double panTarget = 0.0;

        // Smoothed runtime values.
        double baseTimeSm = 0.25;
        double feedbackSm = 0.45;
        double volumeSm = 0.31622776601683794;
        double cutoffLog2Sm = 12.666;
        double resonanceSm = 0.15;
        double envAmountSm = 2.0;
        double panSm = 0.0;

        int pingSide = 1;
        double activeGain = 0.0;
        bool cleared = true;
        double meterPower = 0.0;
        double meterPowerL = 0.0;
        double meterPowerR = 0.0;
        double dcX1 = 0.0;
        double dcY1 = 0.0;
    };

    void applyTarget(int id, double normalized, bool prepared);
    void updateBaseTime(Lane& lane);
    void updateLaneEnv(Lane& lane);
    void clearLane(Lane& lane);
    void resetRuntimeState();
    void updateAudioGate(double peak);
    void updateVu(double outL, double outR);
    int nextPingSide();

    bool prepared_ = false;
    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 0;
    int bufferSize_ = 0;
    double maxDelaySamples_ = 0.0;
    double maxCutoffHz_ = 20000.0;
    double tempoBpm_ = 120.0;

    std::array<double, kNumParams> paramsNorm_{};
    std::array<Lane, kNumFreckles> lanes_{};

    // Global targets.
    int activeCountTarget_ = 4;
    double dryWetTarget_ = 0.5;
    double gateThresholdDbTarget_ = -30.0;
    bool gateAudioDisabled_ = false;
    double scatterTarget_ = 0.0;
    bool pingPongTarget_ = false;
    bool masterSyncTarget_ = false;
    double delayMacroTarget_ = 0.0;   // octaves
    double feedbackMacroTarget_ = 1.0; // multiplier
    double pingPongCrossTarget_ = 0.0; // 0..1 neighbour reflection depth
    double revMixTarget_ = 0.25;
    double revSizeTarget_ = 0.55;
    double revDampTarget_ = 0.40;
    double revPreTargetSec_ = 0.02;
    double outGainTarget_ = 1.0;
    double compTarget_ = 0.5;

    // Smoothed globals.
    double dryWetSm_ = 0.5;
    double gateThresholdDbSm_ = -30.0;
    double scatterSm_ = 0.0;
    double feedbackMacroSm_ = 1.0;
    double pingPongCrossSm_ = 0.0;
    double revMixSm_ = 0.25;
    double revSizeSm_ = 0.55;
    double revDampSm_ = 0.40;
    double revPreSm_ = 0.02;
    double outGainSm_ = 1.0;
    double compSm_ = 0.5;

    // Random ping-pong L/R assignment.
    uint32_t pingRng_ = 0x9E3779B9u;

    // Count transition / cross-mod routing.
    int cycleOldCount_ = 4;
    int cycleNewCount_ = 4;
    double cycleMix_ = 1.0;

    // Smoother coefficients.
    double coefFast_ = 0.0;
    double coefTime_ = 0.0;
    double coefReverb_ = 0.0;
    double coefPreDelay_ = 0.0;
    double fadeStep_ = 0.0;
    double cycleStep_ = 0.0;
    double gateAttackCoef_ = 0.0;
    double gateReleaseCoef_ = 0.0;
    int gateHoldSamples_ = 0;
    double dcBlockR_ = 0.0;
    double laneMeterAttackCoef_ = 0.0;
    double laneMeterReleaseCoef_ = 0.0;
    double sideMeterReleaseCoef_ = 0.0;
    double vuCoef_ = 0.0;
    double clipThreshold_ = 0.98855;
    int clipHoldSamples_ = 0;

    // Gate state.
    double audioEnv_ = 0.0;
    bool audioGate_ = false;
    int belowGateSamples_ = 0;
    int midiHeld_ = 0;
    bool midiRetrigger_ = false;
    bool previousCombinedGate_ = false;

    // Cross-modulation donors (post-volume lane output, DC blocked, previous sample).
    std::array<double, kNumFreckles> donorPrev_{};
    std::array<double, kNumFreckles> donorNow_{};
    std::array<double, kNumFreckles> donorUsed_{};

    // Output metering state.
    double vuP1_[2] = {0.0, 0.0};
    double vuP2_[2] = {0.0, 0.0};
    double vuValues_[2] = {-80.0, -80.0};
    int clipHold_ = 0;

    Reverb reverb_;
};

} // namespace freckulator
