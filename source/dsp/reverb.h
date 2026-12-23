#pragma once

#include "delay_line.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace freckulator {

// Stereo eight-line feedback delay network reverb.
// Size scales the loop lengths and RT60; Damping tilts the loop low-pass;
// Pre-Delay runs before diffusion. All parameters are expected to be smoothed
// by the caller.
class Reverb {
public:
    static constexpr int kNumLines = 8;
    static constexpr double kMaxPreDelaySeconds = 0.2;

    void prepare(double sampleRate) {
        sampleRate_ = std::max(sampleRate, 8000.0);
        const double maxScale = 0.55 + 1.05 * 1.0;
        for (int i = 0; i < kNumLines; ++i) {
            const double maxSeconds =
                (kBaseMs[i] * 0.001) * maxScale * 1.02 + 0.01;
            const int maxSamples =
                std::max(64, static_cast<int>(std::ceil(maxSeconds * sampleRate_)) + 16);
            lines_[i].assign(static_cast<size_t>(maxSamples), 0.0f);
        }
        const int preSamples =
            std::max(64, static_cast<int>(std::ceil(kMaxPreDelaySeconds * sampleRate_)) + 16);
        preL_.assign(static_cast<size_t>(preSamples), 0.0f);
        preR_.assign(static_cast<size_t>(preSamples), 0.0f);
        reset();
    }

    void reset() {
        for (int i = 0; i < kNumLines; ++i) {
            std::fill(lines_[i].begin(), lines_[i].end(), 0.0f);
            lineWrite_[i] = 0;
            lp_[i] = 0.0;
        }
        std::fill(preL_.begin(), preL_.end(), 0.0f);
        std::fill(preR_.begin(), preR_.end(), 0.0f);
        preWrite_ = 0;
        cachedSize_ = -1.0;
        cachedDamp_ = -1.0;
    }

    // wet returns the reverb-only signal; use the two-output overload below to get
    // the mixed signal directly.
    inline void processSample(float inL, float inR, float mix, float size01, float damping01,
                              float preDelaySeconds, float& outL, float& outR) noexcept {
        const double inDl = static_cast<double>(inL);
        const double inDr = static_cast<double>(inR);

        // 1. Pre-delay. Writing before reading with a minimum read delay of one sample
        // makes zero pre-delay read the current sample exactly.
        preL_[static_cast<size_t>(preWrite_)] = inL;
        preR_[static_cast<size_t>(preWrite_)] = inR;
        ++preWrite_;
        if (preWrite_ >= static_cast<int>(preL_.size())) preWrite_ = 0;
        const double preSamples =
            std::clamp(static_cast<double>(preDelaySeconds) * sampleRate_, 0.0,
                       static_cast<double>(preL_.size() - 4));
        const double pdL = static_cast<double>(
            readFractional(preL_, static_cast<double>(preWrite_), std::max(1.0, preSamples)));
        const double pdR = static_cast<double>(
            readFractional(preR_, static_cast<double>(preWrite_), std::max(1.0, preSamples)));

        // 2. Read the delay network and apply damping in the loop.
        const double sizeClamped = std::clamp(static_cast<double>(size01), 0.0, 1.0);
        const double dampingClamped = std::clamp(static_cast<double>(damping01), 0.0, 1.0);
        if (std::abs(sizeClamped - cachedSize_) > 1e-9) {
            cachedSize_ = sizeClamped;
            const double scale = 0.55 + 1.05 * sizeClamped;
            const double rt60 = 0.6 + 8.0 * sizeClamped;
            for (int i = 0; i < kNumLines; ++i) {
                const double lengthSeconds = (kBaseMs[i] * 0.001) * scale;
                delaySamples_[i] =
                    std::clamp(lengthSeconds * sampleRate_, 2.0,
                               static_cast<double>(lines_[i].size() - 4));
                gain_[i] = std::pow(10.0, -3.0 * lengthSeconds / rt60);
            }
        }
        if (std::abs(dampingClamped - cachedDamp_) > 1e-9) {
            cachedDamp_ = dampingClamped;
            const double dampCutoff = 16000.0 * std::pow(850.0 / 16000.0, dampingClamped);
            dampCoef_ =
                1.0 - std::exp(-2.0 * 3.14159265358979323846 * dampCutoff / sampleRate_);
        }

        double v[kNumLines];
        double lineValues[kNumLines];
        for (int i = 0; i < kNumLines; ++i) {
            const double raw = static_cast<double>(
                readFractional(lines_[i], static_cast<double>(lineWrite_[i]),
                               delaySamples_[i]));
            lineValues[i] = raw;
            lp_[i] += dampCoef_ * (raw - lp_[i]);
            if (std::abs(lp_[i]) < 1e-22) lp_[i] = 0.0;
            v[i] = lp_[i] * gain_[i];
        }

        // 3. Output taps (two different sign patterns for stereo decorrelation).
        double wetL = 0.50 * (v[0] - v[2] + v[4] - v[6]);
        double wetR = 0.50 * (v[1] - v[3] + v[5] - v[7]);

        // 4. Eight-point normalized Hadamard feedback matrix.
        for (int len = 1; len < kNumLines; len <<= 1) {
            for (int i = 0; i < kNumLines; i += (len << 1)) {
                for (int j = 0; j < len; ++j) {
                    const double a = v[i + j];
                    const double b = v[i + j + len];
                    v[i + j] = a + b;
                    v[i + j + len] = a - b;
                }
            }
        }
        const double hadamardScale = 1.0 / std::sqrt(static_cast<double>(kNumLines));
        const double injection = 0.30;

        // 5. Feed input plus matrix output into the delay lines.
        for (int i = 0; i < kNumLines; ++i) {
            const double inj = injection * ((i & 1) == 0 ? pdL : pdR);
            const double toWrite = inj + v[i] * hadamardScale;
            lines_[i][static_cast<size_t>(lineWrite_[i])] = static_cast<float>(toWrite);
            ++lineWrite_[i];
            if (lineWrite_[i] >= static_cast<int>(lines_[i].size())) lineWrite_[i] = 0;
        }

        const double mixD = std::clamp(static_cast<double>(mix), 0.0, 1.0);
        outL = static_cast<float>(inDl + (wetL - inDl) * mixD);
        outR = static_cast<float>(inDr + (wetR - inDr) * mixD);
    }

    // Accessors for tests.
    double lastWetL() const { return lastWetL_; }
    double lastWetR() const { return lastWetR_; }

private:
    static constexpr double kBaseMs[kNumLines] = {
        29.7, 37.1, 41.1, 43.7, 47.9, 53.3, 59.3, 67.1
    };

    double sampleRate_ = 48000.0;
    std::array<std::vector<float>, kNumLines> lines_;
    int lineWrite_[kNumLines] = {};
    double lp_[kNumLines] = {};
    std::vector<float> preL_;
    std::vector<float> preR_;
    int preWrite_ = 0;
    double lastWetL_ = 0.0;
    double lastWetR_ = 0.0;
    double cachedSize_ = -1.0;
    double cachedDamp_ = -1.0;
    double delaySamples_[kNumLines] = {};
    double gain_[kNumLines] = {};
    double dampCoef_ = 1.0;
};

} // namespace freckulator
