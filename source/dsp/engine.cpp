#include "dsp/engine.h"

#include <algorithm>
#include <cmath>
#include <limits>

#if defined(_MSC_VER)
#include <xmmintrin.h>
#endif

namespace freckulator {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 6.28318530717958647692;
constexpr double kMaxDelaySeconds = 4.0;

#if defined(_MSC_VER)
struct ScopedDenormalGuard {
    unsigned int saved = 0;
    ScopedDenormalGuard() noexcept {
        saved = _mm_getcsr();
        _mm_setcsr(saved | 0x8040u); // flush-to-zero and denormals-are-zero
    }
    ~ScopedDenormalGuard() noexcept { _mm_setcsr(saved); }
};
#endif

inline double smoothToward(double current, double target, double coef) noexcept {
    return current + (target - current) * coef;
}

inline double gainFromDb(double db) noexcept {
    if (db <= -59.95) return 0.0;
    return std::pow(10.0, db / 20.0);
}

} // namespace

Engine::Engine() {
    paramsNorm_ = defaultNormalizedParams();
    for (int id = 0; id < kNumParams; ++id) {
        applyTarget(id, paramsNorm_[static_cast<size_t>(id)], false);
    }
}

void Engine::prepare(double sampleRate, int maxBlockSize) {
    sampleRate_ = std::max(sampleRate, 8000.0);
    maxBlockSize_ = std::max(maxBlockSize, 1);
    bufferSize_ = static_cast<int>(std::ceil(kMaxDelaySeconds * sampleRate_)) + 8;
    maxDelaySamples_ = static_cast<double>(bufferSize_);
    maxCutoffHz_ = std::min(20000.0, sampleRate_ * 0.45);

    // Smoothing and control coefficients.
    coefFast_ = 1.0 - std::exp(-1.0 / (0.020 * sampleRate_));
    coefTime_ = 1.0 - std::exp(-1.0 / (0.030 * sampleRate_));
    coefReverb_ = 1.0 - std::exp(-1.0 / (0.035 * sampleRate_));
    coefPreDelay_ = 1.0 - std::exp(-1.0 / (0.050 * sampleRate_));
    fadeStep_ = 1.0 / (0.010 * sampleRate_);
    cycleStep_ = 1.0 / (0.010 * sampleRate_);
    gateAttackCoef_ = 1.0 - std::exp(-1.0 / (0.001 * sampleRate_));
    gateReleaseCoef_ = 1.0 - std::exp(-1.0 / (0.030 * sampleRate_));
    gateHoldSamples_ = static_cast<int>(std::lround(0.050 * sampleRate_));
    dcBlockR_ = std::exp(-kTwoPi * 10.0 / sampleRate_);
    laneMeterAttackCoef_ = 1.0 - std::exp(-1.0 / (0.020 * sampleRate_));
    laneMeterReleaseCoef_ = 1.0 - std::exp(-1.0 / (0.180 * sampleRate_));
    sideMeterReleaseCoef_ = 1.0 - std::exp(-1.0 / (0.030 * sampleRate_));
    vuCoef_ = 1.0 - std::exp(-1.0 / (0.045 * sampleRate_));
    clipHoldSamples_ = static_cast<int>(std::lround(2.0 * sampleRate_));

    for (auto& lane : lanes_) {
        lane.delay.prepare(bufferSize_);
    }
    reverb_.prepare(sampleRate_);
    prepared_ = true;
    resetRuntimeState();
}

void Engine::reset() {
    if (prepared_) resetRuntimeState();
}

void Engine::resetRuntimeState() {
    for (int i = 0; i < kNumFreckles; ++i) {
        Lane& lane = lanes_[static_cast<size_t>(i)];
        clearLane(lane);
        lane.baseTimeSm = lane.baseTimeTargetSec;
        lane.feedbackSm = lane.feedbackTarget;
        lane.volumeSm = lane.volumeTargetGain;
        lane.cutoffLog2Sm = lane.cutoffLog2Target;
        lane.resonanceSm = lane.resonanceTarget;
        lane.envAmountSm = lane.envAmountTarget;
        lane.panSm = lane.panTarget;
        updateLaneEnv(lane);
        if (i < activeCountTarget_) {
            lane.cleared = false;
            lane.activeGain = 1.0;
        } else {
            lane.cleared = true;
            lane.activeGain = 0.0;
        }
    }

    dryWetSm_ = dryWetTarget_;
    gateThresholdDbSm_ = gateThresholdDbTarget_;
    scatterSm_ = scatterTarget_;
    feedbackMacroSm_ = feedbackMacroTarget_;
    pingPongCrossSm_ = pingPongCrossTarget_;
    revMixSm_ = revMixTarget_;
    revSizeSm_ = revSizeTarget_;
    revDampSm_ = revDampTarget_;
    revPreSm_ = revPreTargetSec_;
    outGainSm_ = outGainTarget_;
    compSm_ = compTarget_;

    cycleOldCount_ = activeCountTarget_;
    cycleNewCount_ = activeCountTarget_;
    cycleMix_ = 1.0;

    audioEnv_ = 0.0;
    audioGate_ = false;
    belowGateSamples_ = 0;
    midiHeld_ = 0;
    midiRetrigger_ = false;
    previousCombinedGate_ = false;

    donorPrev_.fill(0.0);
    donorNow_.fill(0.0);
    donorUsed_.fill(0.0);
    pingRng_ = 0x9E3779B9u;
    for (auto& lane : lanes_) lane.pingSide = nextPingSide();
    vuP1_[0] = vuP1_[1] = 0.0;
    vuP2_[0] = vuP2_[1] = 0.0;
    vuValues_[0] = vuValues_[1] = -80.0;
    clipHold_ = 0;
    reverb_.reset();
}

void Engine::clearLane(Lane& lane) {
    lane.delay.clear();
    lane.filterL.reset();
    lane.filterR.reset();
    lane.env.reset();
    lane.activeGain = 0.0;
    lane.cleared = true;
    lane.meterPower = 0.0;
    lane.meterPowerL = 0.0;
    lane.meterPowerR = 0.0;
    lane.dcX1 = 0.0;
    lane.dcY1 = 0.0;
}

void Engine::updateBaseTime(Lane& lane) {
    double seconds = 0.0;
    if (masterSyncTarget_) {
        const int division = effectiveDivision(lane.divisionTarget, delayMacroTarget_);
        seconds = divisionBeats(division) * 60.0 / tempoBpm_;
    } else {
        seconds = lane.timeMsTarget * 0.001 * std::pow(2.0, delayMacroTarget_);
    }
    lane.baseTimeTargetSec = std::clamp(seconds, 0.001, kMaxDelaySeconds);
}

int Engine::nextPingSide() {
    pingRng_ = pingRng_ * 1664525u + 1013904223u;
    return (pingRng_ & 0x80000000u) ? 1 : -1;
}

void Engine::updateLaneEnv(Lane& lane) {
    if (prepared_) {
        lane.env.setParams(lane.attackMsTarget * 0.001, lane.decayMsTarget * 0.001,
                           lane.sustainTarget, lane.releaseMsTarget * 0.001, sampleRate_);
    }
}

void Engine::applyTarget(int id, double normalized, bool prepared) {
    if (id < 0 || id >= kNumParams) return;
    const auto& spec = paramSpec(id);
    const double plain = normalizedToPlain(id, std::clamp(normalized, 0.0, 1.0));

    if (spec.lane < 0) {
        switch (id) {
            case kCount: {
                const int newCount =
                    std::clamp(static_cast<int>(std::lround(plain)), 1, kNumFreckles);
                if (newCount != activeCountTarget_) {
                    activeCountTarget_ = newCount;
                    compTarget_ = 1.0 / std::sqrt(static_cast<double>(newCount));
                    if (prepared) {
                        cycleOldCount_ = cycleNewCount_;
                        cycleNewCount_ = newCount;
                        cycleMix_ = (cycleOldCount_ == cycleNewCount_) ? 1.0 : 0.0;
                    } else {
                        cycleOldCount_ = newCount;
                        cycleNewCount_ = newCount;
                        cycleMix_ = 1.0;
                    }
                }
                break;
            }
            case kDryWet:
                dryWetTarget_ = plain / 100.0;
                break;
            case kGateThreshold:
                gateThresholdDbTarget_ = plain;
                gateAudioDisabled_ = plain <= -59.95;
                break;
            case kScatter:
                scatterTarget_ = plain / 100.0;
                break;
            case kReverbMix:
                revMixTarget_ = plain / 100.0;
                break;
            case kReverbSize:
                revSizeTarget_ = plain / 100.0;
                break;
            case kReverbDamping:
                revDampTarget_ = plain / 100.0;
                break;
            case kReverbPreDelay:
                revPreTargetSec_ = plain * 0.001;
                break;
            case kOutputLevel:
                outGainTarget_ = gainFromDb(plain);
                break;
            case kPingPong: {
                const bool on = plain >= 0.5;
                if (on && !pingPongTarget_) {
                    for (auto& lane : lanes_) lane.pingSide = nextPingSide();
                }
                pingPongTarget_ = on;
                break;
            }
            case kMasterSync:
                masterSyncTarget_ = plain >= 0.5;
                for (auto& lane : lanes_) updateBaseTime(lane);
                break;
            case kDelayMacro:
                delayMacroTarget_ = plain;
                for (auto& lane : lanes_) updateBaseTime(lane);
                break;
            case kFeedbackMacro:
                feedbackMacroTarget_ = plain;
                break;
            case kPingPongCross:
                pingPongCrossTarget_ = std::clamp(plain / 100.0, 0.0, 1.0);
                break;
            default:
                break;
        }
        return;
    }

    const int laneIndex = spec.lane;
    if (laneIndex < 0 || laneIndex >= kNumFreckles) return;
    Lane& lane = lanes_[static_cast<size_t>(laneIndex)];

    switch (spec.laneKind) {
        case kLaneTime:
            lane.timeMsTarget = plain;
            updateBaseTime(lane);
            break;
        case kLaneDivision:
            lane.divisionTarget = std::clamp(static_cast<int>(std::lround(plain)), 0,
                                             kNumDivisions - 1);
            updateBaseTime(lane);
            break;
        case kLaneFeedback:
            lane.feedbackTarget = plain / 100.0;
            break;
        case kLaneVolume:
            lane.volumeTargetGain = gainFromDb(plain);
            break;
        case kLaneCutoff:
            lane.cutoffLog2Target = std::log2(std::clamp(plain, 20.0, 20000.0));
            break;
        case kLaneResonance:
            lane.resonanceTarget = plain / 100.0;
            break;
        case kLaneEnvAmount:
            lane.envAmountTarget = plain;
            break;
        case kLaneAttack:
            lane.attackMsTarget = plain;
            updateLaneEnv(lane);
            break;
        case kLaneDecay:
            lane.decayMsTarget = plain;
            updateLaneEnv(lane);
            break;
        case kLaneSustain:
            lane.sustainTarget = plain / 100.0;
            updateLaneEnv(lane);
            break;
        case kLaneRelease:
            lane.releaseMsTarget = plain;
            updateLaneEnv(lane);
            break;
        case kLanePan:
            lane.panTarget = std::clamp(plain / 100.0, -1.0, 1.0);
            break;
        default:
            break;
    }
}

void Engine::setParameter(int id, double normalized) {
    if (id < 0 || id >= kNumParams) return;
    const double n = std::clamp(normalized, 0.0, 1.0);
    paramsNorm_[static_cast<size_t>(id)] = n;
    applyTarget(id, n, prepared_);
}

void Engine::setTempo(double bpm) {
    if (!std::isfinite(bpm) || bpm <= 0.0) return;
    const double clamped = std::clamp(bpm, 10.0, 400.0);
    if (std::abs(clamped - tempoBpm_) < 1e-9) return;
    tempoBpm_ = clamped;
    for (auto& lane : lanes_) updateBaseTime(lane);
}

void Engine::noteOn(float velocity) {
    if (velocity <= 0.0f) {
        noteOff();
        return;
    }
    if (midiHeld_ < 32) ++midiHeld_;
    midiRetrigger_ = true;
}

void Engine::noteOff() {
    if (midiHeld_ > 0) --midiHeld_;
}

void Engine::updateAudioGate(double peak) {
    const double coef = peak > audioEnv_ ? gateAttackCoef_ : gateReleaseCoef_;
    audioEnv_ += (peak - audioEnv_) * coef;
    if (std::abs(audioEnv_) < 1e-20) audioEnv_ = 0.0;

    if (gateAudioDisabled_) {
        audioGate_ = false;
        belowGateSamples_ = 0;
        return;
    }

    const double thresholdLin = std::pow(10.0, gateThresholdDbSm_ / 20.0);
    const double hysteresisLin = thresholdLin * 0.7079457843841379; // -3 dB
    if (!audioGate_) {
        if (audioEnv_ >= thresholdLin) {
            audioGate_ = true;
            belowGateSamples_ = 0;
        }
    } else {
        if (audioEnv_ < hysteresisLin) {
            ++belowGateSamples_;
            if (belowGateSamples_ >= gateHoldSamples_) {
                audioGate_ = false;
                belowGateSamples_ = 0;
            }
        } else {
            belowGateSamples_ = 0;
        }
    }
}

void Engine::updateVu(double outL, double outR) {
    const double out[2] = {outL, outR};
    for (int ch = 0; ch < 2; ++ch) {
        const double p = out[ch] * out[ch];
        vuP1_[ch] += (p - vuP1_[ch]) * vuCoef_;
        vuP2_[ch] += (vuP1_[ch] - vuP2_[ch]) * vuCoef_;
        if (std::abs(vuP1_[ch]) < 1e-24) vuP1_[ch] = 0.0;
        if (std::abs(vuP2_[ch]) < 1e-24) vuP2_[ch] = 0.0;
        const double rms = std::sqrt(std::max(0.0, vuP2_[ch]));
        if (rms < 1e-6) {
            vuValues_[ch] = -80.0;
        } else {
            vuValues_[ch] = std::clamp(20.0 * std::log10(rms) + 18.0, -80.0, 9.0);
        }
    }
}

void Engine::process(const float* inL, const float* inR, float* outL, float* outR,
                     int numSamples) noexcept {
    if (!prepared_ || numSamples <= 0) return;

#if defined(_MSC_VER)
    ScopedDenormalGuard denormalGuard;
#endif

    for (int s = 0; s < numSamples; ++s) {
        const double xL = inL ? static_cast<double>(inL[s]) : 0.0;
        const double xR = inR ? static_cast<double>(inR[s]) : 0.0;

        // Global parameter smoothing.
        dryWetSm_ = smoothToward(dryWetSm_, dryWetTarget_, coefFast_);
        gateThresholdDbSm_ = smoothToward(gateThresholdDbSm_, gateThresholdDbTarget_, coefFast_);
        scatterSm_ = smoothToward(scatterSm_, scatterTarget_, coefFast_);
        feedbackMacroSm_ = smoothToward(feedbackMacroSm_, feedbackMacroTarget_, coefFast_);
        pingPongCrossSm_ = smoothToward(pingPongCrossSm_, pingPongCrossTarget_, coefFast_);
        revMixSm_ = smoothToward(revMixSm_, revMixTarget_, coefReverb_);
        revSizeSm_ = smoothToward(revSizeSm_, revSizeTarget_, coefReverb_);
        revDampSm_ = smoothToward(revDampSm_, revDampTarget_, coefReverb_);
        revPreSm_ = smoothToward(revPreSm_, revPreTargetSec_, coefPreDelay_);
        outGainSm_ = smoothToward(outGainSm_, outGainTarget_, coefFast_);
        compSm_ = smoothToward(compSm_, compTarget_, coefFast_);

        // Audio / MIDI gate.
        updateAudioGate(std::max(std::abs(xL), std::abs(xR)));
        const bool gateNow = audioGate_ || midiHeld_ > 0;
        if (gateNow && !previousCombinedGate_) {
            for (auto& lane : lanes_) lane.env.gateOn();
        } else if (!gateNow && previousCombinedGate_) {
            for (auto& lane : lanes_) lane.env.gateOff();
        } else if (gateNow && midiRetrigger_) {
            for (auto& lane : lanes_) lane.env.gateOn();
        }
        midiRetrigger_ = false;
        previousCombinedGate_ = gateNow;

        const double scatterSq = scatterSm_ * scatterSm_;
        const double cycleMixNow = (cycleOldCount_ == cycleNewCount_) ? 1.0 : cycleMix_;

        auto mappedDonor = [&](int count, int laneIndex) -> double {
            if (count < 2 || laneIndex >= count) return 0.0;
            const int source = (laneIndex == 0) ? (count - 1) : (laneIndex - 1);
            return donorPrev_[static_cast<size_t>(source)];
        };

        // Previous-sample stereo balance of a lane (used by FREXXXLES).
        auto laneSideNow = [&](int index) -> double {
            const Lane& l = lanes_[static_cast<size_t>(index)];
            const double left = std::sqrt(std::max(0.0, l.meterPowerL));
            const double right = std::sqrt(std::max(0.0, l.meterPowerR));
            const double sum = left + right;
            return sum > 1e-9 ? (right - left) / sum : 0.0;
        };

        double wetL = 0.0;
        double wetR = 0.0;

        for (int i = 0; i < kNumFreckles; ++i) {
            Lane& lane = lanes_[static_cast<size_t>(i)];
            donorNow_[static_cast<size_t>(i)] = 0.0;
            donorUsed_[static_cast<size_t>(i)] = 0.0;
            const bool shouldBeActive = i < activeCountTarget_;

            if (shouldBeActive && lane.cleared) {
                clearLane(lane);
                lane.cleared = false;
                lane.activeGain = 0.0;
                if (pingPongTarget_) lane.pingSide = nextPingSide();
                if (gateNow) lane.env.gateOn();
            }

            if (shouldBeActive) {
                lane.activeGain = std::min(1.0, lane.activeGain + fadeStep_);
            } else {
                lane.activeGain = std::max(0.0, lane.activeGain - fadeStep_);
            }

            if (lane.cleared) continue;
            if (!shouldBeActive && lane.activeGain <= 0.0) {
                clearLane(lane);
                continue;
            }

            // Lane parameter smoothing.
            lane.baseTimeSm = smoothToward(lane.baseTimeSm, lane.baseTimeTargetSec, coefTime_);
            lane.feedbackSm = smoothToward(lane.feedbackSm, lane.feedbackTarget, coefFast_);
            lane.volumeSm = smoothToward(lane.volumeSm, lane.volumeTargetGain, coefFast_);
            lane.cutoffLog2Sm = smoothToward(lane.cutoffLog2Sm, lane.cutoffLog2Target, coefFast_);
            lane.resonanceSm = smoothToward(lane.resonanceSm, lane.resonanceTarget, coefFast_);
            lane.envAmountSm = smoothToward(lane.envAmountSm, lane.envAmountTarget, coefFast_);
            lane.panSm = smoothToward(lane.panSm, lane.panTarget, coefFast_);

            // Cyclic cross-modulation donor (from the previous sample of the previous
            // active Freckle, crossfading the count-cycle during Count transitions).
            const double donorRaw =
                (1.0 - cycleMixNow) * mappedDonor(cycleOldCount_, i) +
                cycleMixNow * mappedDonor(cycleNewCount_, i);
            const double donor = std::tanh(donorRaw);
            donorUsed_[static_cast<size_t>(i)] = donor;

            const double envValue = static_cast<double>(lane.env.process());

            // Delay read position: base length plus audio-rate time cross-modulation.
            const double effectiveTime =
                lane.baseTimeSm + scatterSq * 0.0015 * donor;
            const double delaySamples =
                std::clamp(effectiveTime * sampleRate_, 2.0, maxDelaySamples_ - 4.0);

            float delayedL = 0.0f;
            float delayedR = 0.0f;
            lane.delay.read(delaySamples, delayedL, delayedR);

            // Ladder cutoff: base cutoff + own ADSR + audio-rate filter cross-modulation.
            const double cutoffLog2 = lane.cutoffLog2Sm + lane.envAmountSm * envValue +
                                      scatterSq * 2.0 * donor;
            const double cutoffHz =
                std::clamp(std::exp2(cutoffLog2), 20.0, maxCutoffHz_);
            const double filterG = LadderFilter::computeG(cutoffHz, sampleRate_);
            lane.filterL.setFromG(filterG, lane.resonanceSm);
            lane.filterR.setFromG(filterG, lane.resonanceSm);
            const double filteredL = static_cast<double>(lane.filterL.process(delayedL));
            const double filteredR = static_cast<double>(lane.filterR.process(delayedR));

            // Post-volume, post-pan output feeds the wet mix and the sky display.
            const double prePanL = filteredL * lane.volumeSm * lane.activeGain;
            const double prePanR = filteredR * lane.volumeSm * lane.activeGain;

            // FREXXXLES: while ping-pong runs, reflect each lane's pan against
            // its neighbour's stereo side, strongest when the fields cross.
            double pan = lane.panSm;
            if (pingPongTarget_ && pingPongCrossSm_ > 0.0 && activeCountTarget_ > 0) {
                const int neighbor = (i + 1) % activeCountTarget_;
                const double sideSelf = laneSideNow(i);
                const double sideNeighbor = laneSideNow(neighbor);
                const double crossing = std::max(0.0, -sideSelf * sideNeighbor);
                pan = std::clamp(pan - pingPongCrossSm_ * sideNeighbor *
                                            (0.35 + 0.65 * crossing),
                                 -1.0, 1.0);
            }
            double panGainL = 1.0;
            double panGainR = 1.0;
            if (pan > 0.0) {
                panGainL = std::cos(pan * 0.5 * kPi);
            } else if (pan < 0.0) {
                panGainR = std::cos(-pan * 0.5 * kPi);
            }
            const double laneOutL = prePanL * panGainL;
            const double laneOutR = prePanR * panGainR;
            wetL += laneOutL;
            wetR += laneOutR;

            // Feedback into this lane's delay line (macro applied, soft-limited).
            // Ping-pong crosses the feedback so repeats bounce between channels.
            const double fbAmount =
                std::clamp(lane.feedbackSm * feedbackMacroSm_, 0.0, 0.95);
            double fbL = 0.0;
            double fbR = 0.0;
            if (pingPongTarget_) {
                fbL = std::tanh(filteredR * fbAmount);
                fbR = std::tanh(filteredL * fbAmount);
            } else {
                fbL = std::tanh(filteredL * fbAmount);
                fbR = std::tanh(filteredR * fbAmount);
            }
            double laneInL = xL;
            double laneInR = xR;
            if (pingPongTarget_) {
                const double mono = xL + xR;
                laneInL = lane.pingSide < 0 ? mono : 0.0;
                laneInR = lane.pingSide > 0 ? mono : 0.0;
            }
            lane.delay.write(static_cast<float>(laneInL + fbL),
                             static_cast<float>(laneInR + fbR));

            // Lane output meter for the Freckle Sky display.
            const double lanePower = 0.5 * (laneOutL * laneOutL + laneOutR * laneOutR);
            if (lanePower > lane.meterPower) {
                lane.meterPower += (lanePower - lane.meterPower) * laneMeterAttackCoef_;
            } else {
                lane.meterPower += (lanePower - lane.meterPower) * laneMeterReleaseCoef_;
            }
            if (lane.meterPower < 1e-24) lane.meterPower = 0.0;

            // Per-channel meters drive the left/right sky drift.
            const double powerL = laneOutL * laneOutL;
            const double powerR = laneOutR * laneOutR;
            if (powerL > lane.meterPowerL) {
                lane.meterPowerL += (powerL - lane.meterPowerL) * laneMeterAttackCoef_;
            } else {
                lane.meterPowerL += (powerL - lane.meterPowerL) * sideMeterReleaseCoef_;
            }
            if (powerR > lane.meterPowerR) {
                lane.meterPowerR += (powerR - lane.meterPowerR) * laneMeterAttackCoef_;
            } else {
                lane.meterPowerR += (powerR - lane.meterPowerR) * sideMeterReleaseCoef_;
            }
            if (lane.meterPowerL < 1e-24) lane.meterPowerL = 0.0;
            if (lane.meterPowerR < 1e-24) lane.meterPowerR = 0.0;

            // DC-blocked mono lane output (pre-pan) becomes next sample's cross-mod donor.
            const double laneMono = 0.5 * (prePanL + prePanR);
            const double dcOut = laneMono - lane.dcX1 + dcBlockR_ * lane.dcY1;
            lane.dcX1 = laneMono;
            lane.dcY1 = std::abs(dcOut) < 1e-24 ? 0.0 : dcOut;
            donorNow_[static_cast<size_t>(i)] = lane.dcY1;
        }

        if (cycleOldCount_ != cycleNewCount_) {
            cycleMix_ = std::min(1.0, cycleMix_ + cycleStep_);
            if (cycleMix_ >= 1.0) {
                cycleOldCount_ = cycleNewCount_;
                cycleMix_ = 1.0;
            }
        }

        for (int i = 0; i < kNumFreckles; ++i) {
            donorPrev_[static_cast<size_t>(i)] = donorNow_[static_cast<size_t>(i)];
        }

        // Sum the active lanes with energy-style compensation, then dry/wet.
        wetL *= compSm_;
        wetR *= compSm_;
        const double mixedL = xL * (1.0 - dryWetSm_) + wetL * dryWetSm_;
        const double mixedR = xR * (1.0 - dryWetSm_) + wetR * dryWetSm_;

        // Output-stage reverb, then post-fader output gain.
        float revL = 0.0f;
        float revR = 0.0f;
        reverb_.processSample(static_cast<float>(mixedL), static_cast<float>(mixedR),
                              static_cast<float>(revMixSm_), static_cast<float>(revSizeSm_),
                              static_cast<float>(revDampSm_), static_cast<float>(revPreSm_),
                              revL, revR);
        const double yL = static_cast<double>(revL) * outGainSm_;
        const double yR = static_cast<double>(revR) * outGainSm_;

        if (outL) outL[s] = static_cast<float>(yL);
        if (outR) outR[s] = static_cast<float>(yR);

        // Post-fader VU meter and clip hold.
        updateVu(yL, yR);
        if (std::abs(yL) >= clipThreshold_ || std::abs(yR) >= clipThreshold_) {
            clipHold_ = clipHoldSamples_;
        } else if (clipHold_ > 0) {
            --clipHold_;
        }
    }
}

std::array<float, kNumFreckles> Engine::laneMeters() const {
    std::array<float, kNumFreckles> out{};
    for (int i = 0; i < kNumFreckles; ++i) {
        out[static_cast<size_t>(i)] =
            static_cast<float>(std::sqrt(std::max(0.0, lanes_[static_cast<size_t>(i)].meterPower)));
    }
    return out;
}

std::array<float, kNumFreckles> Engine::laneSides() const {
    std::array<float, kNumFreckles> out{};
    for (int i = 0; i < kNumFreckles; ++i) {
        const Lane& lane = lanes_[static_cast<size_t>(i)];
        const double l = std::sqrt(std::max(0.0, lane.meterPowerL));
        const double r = std::sqrt(std::max(0.0, lane.meterPowerR));
        const double sum = l + r;
        out[static_cast<size_t>(i)] =
            sum > 1e-9 ? static_cast<float>((r - l) / sum) : 0.0f;
    }
    return out;
}

float Engine::vuLeft() const {
    return static_cast<float>(vuValues_[0]);
}

float Engine::vuRight() const {
    return static_cast<float>(vuValues_[1]);
}

bool Engine::clipActive() const {
    return clipHold_ > 0;
}

int Engine::activeCount() const {
    return activeCountTarget_;
}

double Engine::debugBaseTimeSeconds(int lane) const {
    if (lane < 0 || lane >= kNumFreckles) return 0.0;
    return lanes_[static_cast<size_t>(lane)].baseTimeSm;
}

double Engine::debugActiveGain(int lane) const {
    if (lane < 0 || lane >= kNumFreckles) return 0.0;
    return lanes_[static_cast<size_t>(lane)].activeGain;
}

bool Engine::debugLaneCleared(int lane) const {
    if (lane < 0 || lane >= kNumFreckles) return true;
    return lanes_[static_cast<size_t>(lane)].cleared;
}

bool Engine::debugAudioGate() const {
    return audioGate_;
}

bool Engine::debugMidiGate() const {
    return midiHeld_ > 0;
}

double Engine::debugScatterDonor(int lane) const {
    if (lane < 0 || lane >= kNumFreckles) return 0.0;
    return donorUsed_[static_cast<size_t>(lane)];
}

double Engine::debugEnvValue(int lane) const {
    if (lane < 0 || lane >= kNumFreckles) return 0.0;
    return lanes_[static_cast<size_t>(lane)].env.value();
}

} // namespace freckulator
