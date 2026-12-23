#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace freckulator {

// Fractional read from a circular buffer. writePosition is the index at which the next
// sample will be written; delaySamples is how far behind that position to read.
inline float readFractional(const std::vector<float>& buffer, double writePosition,
                            double delaySamples) {
    const int size = static_cast<int>(buffer.size());
    if (size <= 0) return 0.0f;
    const double position = writePosition - delaySamples;
    const double floored = std::floor(position);
    const double frac = position - floored;
    long long i0 = static_cast<long long>(floored);
    while (i0 < 0) i0 += size;
    while (i0 >= size) i0 -= size;
    const int i1 = static_cast<int>(i0);
    const int i0p = (i1 == 0) ? (size - 1) : (i1 - 1);
    const int i2p = (i1 + 1 == size) ? 0 : (i1 + 1);
    const int i3p = (i2p + 1 == size) ? 0 : (i2p + 1);

    // Catmull-Rom cubic interpolation.
    const double y0 = static_cast<double>(buffer[static_cast<size_t>(i0p)]);
    const double y1 = static_cast<double>(buffer[static_cast<size_t>(i1)]);
    const double y2 = static_cast<double>(buffer[static_cast<size_t>(i2p)]);
    const double y3 = static_cast<double>(buffer[static_cast<size_t>(i3p)]);
    const double c0 = y1;
    const double c1 = 0.5 * (y2 - y0);
    const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
    const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return static_cast<float>(((c3 * frac + c2) * frac + c1) * frac + c0);
}

class StereoDelayLine {
public:
    void prepare(int maxDelaySamples) {
        size_ = std::max(maxDelaySamples, 8);
        left_.assign(static_cast<size_t>(size_), 0.0f);
        right_.assign(static_cast<size_t>(size_), 0.0f);
        writeIndex_ = 0;
    }

    void clear() {
        std::fill(left_.begin(), left_.end(), 0.0f);
        std::fill(right_.begin(), right_.end(), 0.0f);
        writeIndex_ = 0;
    }

    int size() const { return size_; }
    int writeIndex() const { return writeIndex_; }

    void read(double delaySamples, float& outL, float& outR) const {
        outL = readFractional(left_, static_cast<double>(writeIndex_), delaySamples);
        outR = readFractional(right_, static_cast<double>(writeIndex_), delaySamples);
    }

    void write(float inL, float inR) {
        if (size_ <= 0) return;
        left_[static_cast<size_t>(writeIndex_)] = inL;
        right_[static_cast<size_t>(writeIndex_)] = inR;
        ++writeIndex_;
        if (writeIndex_ >= size_) writeIndex_ = 0;
    }

private:
    std::vector<float> left_;
    std::vector<float> right_;
    int size_ = 0;
    int writeIndex_ = 0;
};

} // namespace freckulator
