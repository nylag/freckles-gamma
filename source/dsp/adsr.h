#pragma once

#include <algorithm>
#include <cmath>

namespace freckulator {

// Exponential-segment ADSR with sample-rate independent coefficients.
class AdsrEnvelope {
public:
    enum class Stage { Idle, Attack, Decay, Sustain, Release };

    void setParams(double attackSeconds, double decaySeconds, double sustain01,
                   double releaseSeconds, double sampleRate) {
        sampleRate = std::max(sampleRate, 1.0);
        sustain_ = std::clamp(sustain01, 0.0, 1.0);
        const double sr = sampleRate;
        const double aSec = std::max(attackSeconds, 0.0005);
        const double dSec = std::max(decaySeconds, 0.0005);
        const double rSec = std::max(releaseSeconds, 0.0005);
        // Attack approaches 1.05 and hands over at 1.0, giving a natural rounded shape.
        aCoef_ = 1.0 - std::exp(-3.045 / (aSec * sr));
        dCoef_ = 1.0 - std::exp(-6.9 / (dSec * sr));
        rCoef_ = 1.0 - std::exp(-6.9 / (rSec * sr));
    }

    void reset() {
        level_ = 0.0;
        stage_ = Stage::Idle;
    }

    void gateOn() {
        stage_ = Stage::Attack;
    }

    void gateOff() {
        if (stage_ != Stage::Idle) stage_ = Stage::Release;
    }

    inline float process() noexcept {
        switch (stage_) {
            case Stage::Idle:
                return 0.0f;
            case Stage::Attack:
                level_ += (1.05 - level_) * aCoef_;
                if (level_ >= 1.0) {
                    level_ = 1.0;
                    stage_ = Stage::Decay;
                }
                break;
            case Stage::Decay:
                level_ += (sustain_ - level_) * dCoef_;
                if (std::abs(level_ - sustain_) < 0.0005) {
                    level_ = sustain_;
                    stage_ = Stage::Sustain;
                }
                break;
            case Stage::Sustain:
                level_ = sustain_;
                break;
            case Stage::Release:
                level_ -= level_ * rCoef_;
                if (level_ < 0.0001) {
                    level_ = 0.0;
                    stage_ = Stage::Idle;
                }
                break;
        }
        return static_cast<float>(std::clamp(level_, 0.0, 1.0));
    }

    Stage stage() const { return stage_; }
    double value() const { return level_; }

private:
    Stage stage_ = Stage::Idle;
    double level_ = 0.0;
    double aCoef_ = 0.01;
    double dCoef_ = 0.01;
    double rCoef_ = 0.01;
    double sustain_ = 0.5;
};

} // namespace freckulator
