#pragma once

#include <algorithm>
#include <cmath>

namespace freckulator {

// Zero-delay-feedback style four-pole transistor ladder low-pass.
// The linear TPT ladder is solved for the global feedback loop, then the input to the
// first stage is soft-saturated with tanh. This keeps the filter musical, bounded and
// well behaved under audio-rate cutoff modulation.
class LadderFilter {
public:
    void reset() {
        s1_ = s2_ = s3_ = s4_ = 0.0;
    }

    static double computeG(double cutoffHz, double sampleRate) {
        const double fc = std::clamp(cutoffHz, 10.0, sampleRate * 0.45);
        const double g = std::tan(3.14159265358979323846 * fc / sampleRate);
        return g / (1.0 + g);
    }

    void setParams(double cutoffHz, double sampleRate, double resonance01) {
        setFromG(computeG(cutoffHz, sampleRate), resonance01);
    }

    void setFromG(double G, double resonance01) {
        G_ = G;
        k_ = std::clamp(resonance01, 0.0, 1.0) * 3.8;
    }

    inline float process(float input) noexcept {
        const double u = static_cast<double>(input);
        const double G = G_;
        const double oneMinusG = 1.0 - G;
        const double G2 = G * G;
        const double G3 = G2 * G;
        const double G4 = G2 * G2;

        // Contribution of the four integrator states to the output before feedback is
        // applied.
        const double stateContribution =
            (G3 * s1_ + G2 * s2_ + G * s3_ + s4_) * oneMinusG;
        const double denom = 1.0 + k_ * G4;
        const double y4Estimated = (G4 * u + stateContribution) / denom;

        // Smoothly saturate the ladder input (which includes the resonant feedback).
        double x = std::tanh(u - k_ * y4Estimated);

        // Four cascaded topology-preserving one-pole low-pass stages.
        double v = (x - s1_) * G;
        double y = v + s1_;
        s1_ = y + v;

        v = (y - s2_) * G;
        double y2 = v + s2_;
        s2_ = y2 + v;

        v = (y2 - s3_) * G;
        double y3 = v + s3_;
        s3_ = y3 + v;

        v = (y3 - s4_) * G;
        double y4 = v + s4_;
        s4_ = y4 + v;

        // Flush tiny states to avoid slow denormal tails.
        if (std::abs(s1_) < 1e-22) s1_ = 0.0;
        if (std::abs(s2_) < 1e-22) s2_ = 0.0;
        if (std::abs(s3_) < 1e-22) s3_ = 0.0;
        if (std::abs(s4_) < 1e-22) s4_ = 0.0;

        return static_cast<float>(y4);
    }

private:
    double s1_ = 0.0;
    double s2_ = 0.0;
    double s3_ = 0.0;
    double s4_ = 0.0;
    double G_ = 0.0;
    double k_ = 0.0;
};

} // namespace freckulator
