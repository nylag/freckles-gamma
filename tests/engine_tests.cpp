// Standalone DSP / parameter / state verification for Freckulator.
// No VST3 SDK runtime is required beyond headers used by state serialization.

#include "parameters.h"
#include "state.h"
#include "sky_physics.h"
#include "dsp/adsr.h"
#include "dsp/engine.h"
#include "dsp/ladder_filter.h"
#include "dsp/reverb.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

using namespace freckulator;

namespace {

int gChecks = 0;
int gFailures = 0;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        ++gChecks;                                                                       \
        if (!(cond)) {                                                                   \
            ++gFailures;                                                                 \
            std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);                \
        }                                                                                \
    } while (0)

#define CHECK_CLOSE(a, b, tol)                                                           \
    do {                                                                                 \
        ++gChecks;                                                                       \
        const double va_ = static_cast<double>(a);                                       \
        const double vb_ = static_cast<double>(b);                                       \
        const double vt_ = static_cast<double>(tol);                                     \
        if (!(std::abs(va_ - vb_) <= vt_)) {                                             \
            ++gFailures;                                                                 \
            std::printf("  FAIL %s:%d  |%s - %s| = %.6g > %.6g  (%s=%.6g, %s=%.6g)\n",    \
                        __FILE__, __LINE__, #a, #b, std::abs(va_ - vb_), vt_, #a, va_,   \
                        #b, vb_);                                                        \
        }                                                                                \
    } while (0)

#define CHECK_MSG(cond, fmt, ...)                                                        \
    do {                                                                                 \
        ++gChecks;                                                                       \
        if (!(cond)) {                                                                   \
            ++gFailures;                                                                 \
            std::printf("  FAIL %s:%d  %s  [" fmt "]\n", __FILE__, __LINE__, #cond,       \
                        __VA_ARGS__);                                                    \
        }                                                                                \
    } while (0)

using Sig = std::vector<float>;

constexpr double kPi = 3.14159265358979323846;

void setPlain(Engine& e, int id, double plain) {
    e.setParameter(id, plainToNormalized(id, plain));
}

void setLane(Engine& e, int lane, int kind, double plain) {
    setPlain(e, laneParamId(lane, kind), plain);
}

void processBlocks(Engine& e, const Sig& inL, const Sig& inR, Sig& outL, Sig& outR,
                   int block) {
    const int n = static_cast<int>(inL.size());
    outL.assign(static_cast<size_t>(n), 0.0f);
    outR.assign(static_cast<size_t>(n), 0.0f);
    for (int start = 0; start < n; start += block) {
        const int count = std::min(block, n - start);
        e.process(inL.data() + start, inR.data() + start, outL.data() + start,
                  outR.data() + start, count);
    }
}

void processZeros(Engine& e, int samples, int block = 512) {
    Sig z(static_cast<size_t>(samples), 0.0f);
    Sig oL, oR;
    processBlocks(e, z, z, oL, oR, block);
}

void runImpulse(Engine& e, int length, Sig& outL, Sig& outR, float ampL = 1.0f,
                float ampR = 1.0f) {
    Sig inL(static_cast<size_t>(length), 0.0f);
    Sig inR(static_cast<size_t>(length), 0.0f);
    inL[0] = ampL;
    inR[0] = ampR;
    processBlocks(e, inL, inR, outL, outR, 512);
}

Sig makeNoise(size_t n, uint32_t seed, float amp) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(-amp, amp);
    Sig v(n);
    for (auto& s : v) s = dist(rng);
    return v;
}

Sig makeSine(size_t n, double freq, double amp, double sr) {
    Sig v(n);
    for (size_t i = 0; i < n; ++i) {
        v[i] = static_cast<float>(amp * std::sin(2.0 * kPi * freq * static_cast<double>(i) / sr));
    }
    return v;
}

int firstAbove(const Sig& v, float threshold, int start = 0) {
    for (int i = start; i < static_cast<int>(v.size()); ++i) {
        if (std::abs(v[static_cast<size_t>(i)]) > threshold) return i;
    }
    return -1;
}

int argMaxAbs(const Sig& v, int a, int b) {
    a = std::max(0, a);
    b = std::min(static_cast<int>(v.size()), b);
    int best = a;
    float bestV = -1.0f;
    for (int i = a; i < b; ++i) {
        const float m = std::abs(v[static_cast<size_t>(i)]);
        if (m > bestV) {
            bestV = m;
            best = i;
        }
    }
    return best;
}

double windowRms(const Sig& v, int a, int b) {
    a = std::max(0, a);
    b = std::min(static_cast<int>(v.size()), b);
    if (b <= a) return 0.0;
    double sum = 0.0;
    for (int i = a; i < b; ++i) {
        const double x = v[static_cast<size_t>(i)];
        sum += x * x;
    }
    return std::sqrt(sum / static_cast<double>(b - a));
}

double windowPeak(const Sig& v, int a, int b) {
    a = std::max(0, a);
    b = std::min(static_cast<int>(v.size()), b);
    double peak = 0.0;
    for (int i = a; i < b; ++i) peak = std::max(peak, std::abs(static_cast<double>(v[i])));
    return peak;
}

double maxAbsDiff(const Sig& a, const Sig& b) {
    const size_t n = std::min(a.size(), b.size());
    double d = 0.0;
    for (size_t i = 0; i < n; ++i) {
        d = std::max(d, std::abs(static_cast<double>(a[i]) - static_cast<double>(b[i])));
    }
    return d;
}

bool allFinite(const Sig& v) {
    for (float x : v) {
        if (!std::isfinite(x)) return false;
    }
    return true;
}

// Configures a lane as a plain filtered delay with no envelope influence and no sync.
void configureCleanLane(Engine& e, int lane, double timeMs, double feedback,
                        double volumeDb, double cutoff = 20000.0) {
    setLane(e, lane, kLaneTime, timeMs);
    setLane(e, lane, kLaneFeedback, feedback);
    setLane(e, lane, kLaneVolume, volumeDb);
    setLane(e, lane, kLaneCutoff, cutoff);
    setLane(e, lane, kLaneResonance, 0.0);
    setLane(e, lane, kLaneEnvAmount, 0.0);
}

// ============================================================================
// Parameters
// ============================================================================
void testParameters() {
    std::printf("[test] parameters\n");
    CHECK(kNumParams == 206);
    CHECK(static_cast<int>(paramSpecs().size()) == kNumParams);
    CHECK(paramSpec(0).name == "Freckles Active");

    for (int id = 0; id < kNumParams; ++id) {
        const auto& spec = paramSpec(id);
        CHECK(!spec.name.empty());
        CHECK(!spec.shortName.empty());
        CHECK(spec.maxValue > spec.minValue);
        CHECK(spec.defaultValue >= spec.minValue && spec.defaultValue <= spec.maxValue);
        const double n = plainToNormalized(id, spec.defaultValue);
        CHECK(n >= 0.0 && n <= 1.0);
        CHECK_CLOSE(normalizedToPlain(id, n), spec.defaultValue,
                    std::max(1e-9, std::abs(spec.defaultValue) * 1e-9));
    }

    // Count / Scatter
    CHECK_CLOSE(normalizedToPlain(kCount, 0.0), 1.0, 1e-12);
    CHECK_CLOSE(normalizedToPlain(kCount, 1.0), 16.0, 1e-12);
    CHECK_CLOSE(plainToNormalized(kCount, 4.0), 3.0 / 15.0, 1e-12);
    CHECK_CLOSE(plainToNormalized(kCount, 9.0), 8.0 / 15.0, 1e-12);
    CHECK_CLOSE(plainToNormalized(kScatter, 0.0), 0.0, 1e-12);
    CHECK_CLOSE(normalizedToPlain(kScatter, 0.5), 50.0, 1e-9);

    // Log tapers
    const int t0 = laneParamId(0, kLaneTime);
    CHECK_CLOSE(normalizedToPlain(t0, 0.5), std::sqrt(1.0 * 2000.0), 1e-9);
    CHECK_CLOSE(normalizedToPlain(t0, 1.0), 2000.0, 1e-9);
    CHECK_CLOSE(normalizedToPlain(t0, 0.0), 1.0, 1e-12);
    const int cut0 = laneParamId(0, kLaneCutoff);
    CHECK_CLOSE(normalizedToPlain(cut0, 0.5), std::sqrt(20.0 * 20000.0), 1e-9);
    const int att0 = laneParamId(0, kLaneAttack);
    CHECK_CLOSE(normalizedToPlain(att0, 0.5), 100.0, 1e-9);
    CHECK_CLOSE(plainToNormalized(cut0, 20000.0), 1.0, 1e-12);
    CHECK_CLOSE(plainToNormalized(att0, 1.0), 0.0, 1e-12);
    CHECK_CLOSE(plainToNormalized(att0, 10000.0), 1.0, 1e-12);

    // Per-lane defaults from the default rhythmic ladder (125 ms steps).
    CHECK_CLOSE(normalizedToPlain(t0, plainToNormalized(t0, 125.0)), 125.0, 1e-9);
    CHECK(paramSpec(laneParamId(0, kLaneTime)).defaultValue == 125.0);
    CHECK(paramSpec(laneParamId(1, kLaneTime)).defaultValue == 250.0);
    CHECK(paramSpec(laneParamId(15, kLaneTime)).defaultValue == 2000.0);
    CHECK_CLOSE(paramSpec(laneParamId(2, kLaneCutoff)).defaultValue, 6500.0, 1e-12);
    CHECK_CLOSE(paramSpec(laneParamId(2, kLaneEnvAmount)).defaultValue, 2.0, 1e-12);
    CHECK_CLOSE(paramSpec(laneParamId(0, kLaneVolume)).defaultValue, -10.0, 1e-12);
    CHECK_CLOSE(paramSpec(laneParamId(0, kLanePan)).defaultValue, 0.0, 1e-12);
    CHECK(paramSpec(kMasterSync).defaultValue == 0.0);
    CHECK(paramSpec(kPingPong).defaultValue == 0.0);
    CHECK(paramSpec(kDelayMacro).defaultValue == 0.0);
    CHECK(paramSpec(kFeedbackMacro).defaultValue == 1.0);
    CHECK(paramSpec(kPingPongCross).defaultValue == 0.0);
    CHECK(paramSpec(laneParamId(2, kLaneDivision)).defaultValue == 7.0);
    CHECK(paramSpec(laneParamId(2, kLaneDivision)).steps == kNumDivisions);
    CHECK(paramSpec(kCount).steps == 16);
    CHECK(paramSpec(kScatter).steps == 0);
    CHECK(paramSpec(kReverbPreDelay).defaultValue == 20.0);

    // Tempo divisions
    CHECK(divisionName(0) == "1/32");
    CHECK(divisionName(1) == "1/16T");
    CHECK(divisionName(7) == "1/8D");
    CHECK(divisionName(12) == "1/1");
    CHECK_CLOSE(divisionBeats(0), 0.125, 1e-12);
    CHECK_CLOSE(divisionBeats(1), 1.0 / 6.0, 1e-12);
    CHECK_CLOSE(divisionBeats(2), 0.25, 1e-12);
    CHECK_CLOSE(divisionBeats(7), 0.75, 1e-12);
    CHECK_CLOSE(divisionBeats(8), 1.0, 1e-12);
    CHECK_CLOSE(divisionBeats(12), 4.0, 1e-12);

    // Formatting
    CHECK(formatParamValue(kCount, 4.0) == "4");
    CHECK(formatParamValue(kCount, 16.0) == "16");
    CHECK(formatParamValue(kScatter, 0.0) == "Off");
    CHECK(formatParamValue(kScatter, 37.0) == "37%");
    CHECK(formatParamValue(kGateThreshold, -30.0) == "-30.0 dB");
    CHECK(formatParamValue(kGateThreshold, -60.0) == "Off");
    CHECK(formatParamValue(kOutputLevel, -60.0) == "-inf dB");
    CHECK(formatParamValue(kOutputLevel, 0.0) == "0.0 dB");
    CHECK(formatParamValue(kDryWet, 50.0) == "50%");
    CHECK(formatParamValue(kReverbPreDelay, 20.0) == "20.0 ms");
    CHECK(formatParamValue(t0, 125.0) == "125 ms");
    CHECK(formatParamValue(t0, 1.0) == "1.0 ms");
    CHECK(formatParamValue(cut0, 6500.0) == "6.50 kHz");
    CHECK(formatParamValue(cut0, 440.0) == "440 Hz");
    CHECK(formatParamValue(laneParamId(0, kLaneEnvAmount), 2.0) == "+2.0 oct");
    CHECK(formatParamValue(laneParamId(0, kLaneEnvAmount), -3.0) == "-3.0 oct");
    CHECK(formatParamValue(att0, 5.0) == "5 ms");
    CHECK(formatParamValue(att0, 1500.0) == "1.50 s");
    CHECK(formatParamValue(laneParamId(0, kLanePan), 0.0) == "C");
    CHECK(formatParamValue(laneParamId(0, kLanePan), -42.0) == "L 42");
    CHECK(formatParamValue(laneParamId(0, kLanePan), 42.0) == "R 42");
    CHECK(formatParamValue(kMasterSync, 1.0) == "On");
    CHECK(formatParamValue(kPingPong, 0.0) == "Off");
    CHECK(formatParamValue(kDelayMacro, 0.0) == "1.00x");
    CHECK(formatParamValue(kDelayMacro, 1.0) == "2.00x");
    CHECK(formatParamValue(kFeedbackMacro, 0.5) == "0.50x");
    CHECK(formatParamValue(laneParamId(0, kLaneDivision), 7.0) == "1/8D");
    CHECK(formatParamValue(laneParamId(0, kLaneVolume), -6.0) == "-6.0 dB");
    CHECK(formatParamValue(laneParamId(0, kLaneVolume), -60.0) == "-inf dB");

    // Parsing
    bool ok = false;
    CHECK_CLOSE(parseParamValue(kCount, "12", ok), 12.0, 0.0);
    CHECK(ok);
    parseParamValue(kCount, "0", ok);
    CHECK(!ok);
    parseParamValue(kCount, "17", ok);
    CHECK(!ok);
    CHECK_CLOSE(parseParamValue(laneParamId(0, kLaneDivision), "1/8D", ok), 7.0, 0.0);
    CHECK(ok);
    CHECK_CLOSE(parseParamValue(laneParamId(0, kLanePan), "l 30", ok), -30.0, 0.0);
    CHECK(ok);
    CHECK_CLOSE(parseParamValue(laneParamId(0, kLanePan), "r45", ok), 45.0, 0.0);
    CHECK(ok);
    CHECK_CLOSE(parseParamValue(laneParamId(0, kLanePan), "center", ok), 0.0, 0.0);
    CHECK(ok);
    CHECK_CLOSE(parseParamValue(kMasterSync, "on", ok), 1.0, 0.0);
    CHECK(ok);
    CHECK_CLOSE(parseParamValue(kPingPong, "off", ok), 0.0, 0.0);
    CHECK(ok);
    CHECK_CLOSE(parseParamValue(kGateThreshold, "off", ok), -60.0, 0.0);
    CHECK(ok);
    CHECK_CLOSE(parseParamValue(kGateThreshold, "-30 db", ok), -30.0, 1e-9);
    CHECK(ok);
    CHECK_CLOSE(parseParamValue(cut0, "6.5 kHz", ok), 6500.0, 1e-9);
    CHECK(ok);
    CHECK_CLOSE(parseParamValue(att0, "2.5 s", ok), 2500.0, 1e-9);
    CHECK(ok);
    CHECK_CLOSE(parseParamValue(kDryWet, "80%", ok), 80.0, 1e-9);
    CHECK(ok);
    CHECK_CLOSE(parseParamValue(laneParamId(0, kLaneEnvAmount), "+3 oct", ok), 3.0, 1e-9);
    CHECK(ok);
    parseParamValue(kScatter, "nonsense", ok);
    CHECK(!ok);
}

// ============================================================================
// State serialization
// ============================================================================
void testState() {
    std::printf("[test] state serialization\n");
    NormalizedParams p{};
    std::mt19937 rng(1234);
    std::uniform_real_distribution<double> dist(0.0, 1.0);
    for (auto& v : p) v = dist(rng);

    const auto bytes = serializeState(p);
    CHECK(bytes.size() == kStateBytes);
    CHECK(bytes.size() == 16 + static_cast<size_t>(kNumParams) * 8);

    NormalizedParams q{};
    CHECK(deserializeState(bytes.data(), bytes.size(), q));
    for (int i = 0; i < kNumParams; ++i) {
        CHECK(p[static_cast<size_t>(i)] == q[static_cast<size_t>(i)]);
    }

    // Bad magic
    auto bad = bytes;
    bad[0] ^= 0xFF;
    CHECK(!deserializeState(bad.data(), bad.size(), q));
    // Bad version
    bad = bytes;
    bad[4] = 99;
    CHECK(!deserializeState(bad.data(), bad.size(), q));
    // Truncated
    CHECK(!deserializeState(bytes.data(), bytes.size() - 1, q));
    CHECK(!deserializeState(nullptr, 0, q));

    // Clamping and default fallback
    NormalizedParams extreme{};
    for (auto& v : extreme) v = 5.0;
    extreme[0] = -3.0;
    const auto clamped = serializeState(extreme);
    CHECK(deserializeState(clamped.data(), clamped.size(), q));
    CHECK(q[0] == 0.0);
    CHECK(q[1] == 1.0);

    // Default params survive a round trip
    const auto def = defaultNormalizedParams();
    const auto defBytes = serializeState(def);
    NormalizedParams defBack{};
    CHECK(deserializeState(defBytes.data(), defBytes.size(), defBack));
    for (int i = 0; i < kNumParams; ++i) {
        CHECK(def[static_cast<size_t>(i)] == defBack[static_cast<size_t>(i)]);
    }

    // Version 1 payload migrates into the current layout.
    {
        std::vector<uint8_t> legacy(kLegacyStateBytes, 0);
        const uint32_t header[4] = {kStateMagic, kLegacyStateVersion,
                                    static_cast<uint32_t>(kLegacyNumParams), 0u};
        std::memcpy(legacy.data(), header, sizeof(header));
        auto setLegacy = [&](int index, double value) {
            std::memcpy(legacy.data() + kStateHeaderBytes +
                            static_cast<size_t>(index) * sizeof(double),
                        &value, sizeof(double));
        };
        setLegacy(kCount, plainToNormalized(kCount, 9.0));
        setLegacy(kLegacyGlobalParams + 0 * kLegacyLaneParams + 0, 0.5); // lane 1 time
        setLegacy(kLegacyGlobalParams + 0 * kLegacyLaneParams + kLegacyLaneSync, 1.0);
        setLegacy(kLegacyGlobalParams + 1 * kLegacyLaneParams + 3, 0.7); // lane 2 feedback
        NormalizedParams migrated{};
        CHECK(deserializeState(legacy.data(), legacy.size(), migrated));
        CHECK_CLOSE(normalizedToPlain(kCount, migrated[kCount]), 9.0, 1e-12);
        CHECK_CLOSE(migrated[laneParamId(0, kLaneTime)], 0.5, 1e-12);
        CHECK_CLOSE(migrated[laneParamId(1, kLaneFeedback)], 0.7, 1e-12);
        CHECK(migrated[kMasterSync] >= 0.5);
        CHECK_CLOSE(migrated[laneParamId(0, kLanePan)],
                    plainToNormalized(laneParamId(0, kLanePan), 0.0), 1e-12);
        // Truncated legacy payload is rejected.
        CHECK(!deserializeState(legacy.data(), legacy.size() - 1, migrated));
    }
}

// ============================================================================
// Delay timing and tempo sync
// ============================================================================
void testDelayTiming() {
    std::printf("[test] delay timing and tempo sync\n");
    {
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        configureCleanLane(e, 0, 50.0, 0.0, 0.0);
        e.prepare(48000.0, 512);
        Sig oL, oR;
        runImpulse(e, 4800, oL, oR);
        CHECK(allFinite(oL));
        const int onsetL = firstAbove(oL, 1e-5f);
        const int onsetR = firstAbove(oR, 1e-5f);
        CHECK_MSG(std::abs(onsetL - 2400) <= 2, "onset=%d", onsetL);
        CHECK_MSG(std::abs(onsetR - 2400) <= 2, "onset=%d", onsetR);
        // Nothing before the 50 ms tap.
        CHECK(windowPeak(oL, 0, 2395) < 1e-5);

        // Change Length at runtime: smoothing settles to the new 120 ms tap.
        setLane(e, 0, kLaneTime, 120.0);
        processZeros(e, 24000);
        CHECK_CLOSE(e.debugBaseTimeSeconds(0), 0.120, 1e-6);
        Sig oL2, oR2;
        runImpulse(e, 7000, oL2, oR2);
        const int onset2 = firstAbove(oL2, 1e-5f);
        CHECK_MSG(std::abs(onset2 - 5760) <= 2, "onset=%d", onset2);
    }

    // Sync: 1/8D = 0.75 beats at 120 BPM -> 375 ms -> 18000 samples at 48 kHz.
    {
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        configureCleanLane(e, 0, 250.0, 0.0, 0.0);
        setPlain(e, kMasterSync, 1.0);
        setLane(e, 0, kLaneDivision, 7.0);
        e.setTempo(120.0);
        e.prepare(48000.0, 512);
        CHECK_CLOSE(e.debugBaseTimeSeconds(0), 0.375, 1e-9);
        Sig oL, oR;
        runImpulse(e, 19000, oL, oR);
        const int onset = firstAbove(oL, 1e-5f);
        CHECK_MSG(std::abs(onset - 18000) <= 2, "onset=%d", onset);
        // Time knob (ms) is ignored while synced.
        setLane(e, 0, kLaneTime, 10.0);
        processZeros(e, 2400);
        CHECK_CLOSE(e.debugBaseTimeSeconds(0), 0.375, 1e-4);
        // Division change to 1/4 (1 beat) -> 0.5 s.
        setLane(e, 0, kLaneDivision, 8.0);
        processZeros(e, 24000);
        CHECK_CLOSE(e.debugBaseTimeSeconds(0), 0.5, 1e-6);
        // Sync off returns to the free Length setting (10 ms).
        setPlain(e, kMasterSync, 0.0);
        processZeros(e, 24000);
        CHECK_CLOSE(e.debugBaseTimeSeconds(0), 0.010, 1e-6);
    }

    // Tempo changes and host tempo fallback / invalid tempo guarding.
    {
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        configureCleanLane(e, 0, 250.0, 0.0, 0.0);
        setPlain(e, kMasterSync, 1.0);
        setLane(e, 0, kLaneDivision, 7.0); // 0.75 beat
        e.setTempo(90.0);
        CHECK_CLOSE(e.tempo(), 90.0, 1e-12);
        e.prepare(48000.0, 512);
        CHECK_CLOSE(e.debugBaseTimeSeconds(0), 0.5, 1e-9); // 0.75 * 60 / 90
        Sig oL, oR;
        runImpulse(e, 25000, oL, oR);
        CHECK_MSG(std::abs(firstAbove(oL, 1e-5f) - 24000) <= 2, "onset=%d",
                  firstAbove(oL, 1e-5f));

        e.setTempo(180.0);
        processZeros(e, 24000);
        CHECK_CLOSE(e.debugBaseTimeSeconds(0), 0.25, 1e-6);
        runImpulse(e, 13000, oL, oR);
        CHECK_MSG(std::abs(firstAbove(oL, 1e-5f) - 12000) <= 2, "onset=%d",
                  firstAbove(oL, 1e-5f));

        e.setTempo(0.0);
        CHECK_CLOSE(e.tempo(), 180.0, 1e-12);
        e.setTempo(std::numeric_limits<double>::quiet_NaN());
        CHECK_CLOSE(e.tempo(), 180.0, 1e-12);
        e.setTempo(-50.0);
        CHECK_CLOSE(e.tempo(), 180.0, 1e-12);

        // Default engine tempo is 120 BPM when the host gives none.
        Engine def;
        CHECK_CLOSE(def.tempo(), 120.0, 1e-12);
    }

    // Master sync applies to every lane at once.
    {
        Engine e;
        setPlain(e, kCount, 2.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        configureCleanLane(e, 0, 100.0, 0.0, 0.0);
        configureCleanLane(e, 1, 200.0, 0.0, 0.0);
        setLane(e, 0, kLaneDivision, 8.0);  // 1/4 = 1 beat
        setLane(e, 1, kLaneDivision, 11.0); // 1/2 = 2 beats
        e.setTempo(120.0);
        setPlain(e, kMasterSync, 1.0);
        e.prepare(48000.0, 512);
        processZeros(e, 24000);
        CHECK_CLOSE(e.debugBaseTimeSeconds(0), 0.5, 1e-6);
        CHECK_CLOSE(e.debugBaseTimeSeconds(1), 1.0, 1e-6);
        setPlain(e, kMasterSync, 0.0);
        processZeros(e, 24000);
        CHECK_CLOSE(e.debugBaseTimeSeconds(0), 0.1, 1e-6);
        CHECK_CLOSE(e.debugBaseTimeSeconds(1), 0.2, 1e-6);
    }

    // Delay macro: doubles free time per octave and shifts sync divisions.
    {
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        configureCleanLane(e, 0, 50.0, 0.0, 0.0);
        setPlain(e, kDelayMacro, 1.0); // +1 octave = 2x
        e.prepare(48000.0, 512);
        processZeros(e, 12000);
        CHECK_CLOSE(e.debugBaseTimeSeconds(0), 0.100, 1e-3);

        setPlain(e, kMasterSync, 1.0);
        setLane(e, 0, kLaneDivision, 8.0); // 1/4 = 1 beat
        setPlain(e, kDelayMacro, 2.0);     // +4 table steps -> 1/1 = 4 beats
        processZeros(e, 12000);
        CHECK_CLOSE(e.debugBaseTimeSeconds(0), 2.0, 1e-3);
        setPlain(e, kDelayMacro, 0.0);
        processZeros(e, 12000);
        CHECK_CLOSE(e.debugBaseTimeSeconds(0), 0.5, 1e-3);

        // At 120 BPM 1/4 = 0.5 s; the macro must not exceed the delay memory.
        setPlain(e, kMasterSync, 0.0);
        setPlain(e, kDelayMacro, 2.0);
        setLane(e, 0, kLaneTime, 2000.0);
        processZeros(e, 24000);
        CHECK(e.debugBaseTimeSeconds(0) <= 4.0 + 1e-9);
    }
}

// ============================================================================
// Active-count gating
// ============================================================================
void testCountGating() {
    std::printf("[test] active count gating\n");
    {
        Engine e;
        e.prepare(48000.0, 512);
        CHECK(e.activeCount() == 4);
        for (int i = 0; i < kNumFreckles; ++i) {
            if (i < 4) {
                CHECK(!e.debugLaneCleared(i));
                CHECK_CLOSE(e.debugActiveGain(i), 1.0, 1e-12);
            } else {
                CHECK(e.debugLaneCleared(i));
                CHECK_CLOSE(e.debugActiveGain(i), 0.0, 1e-12);
            }
        }

        setPlain(e, kCount, 2.0);
        CHECK(e.activeCount() == 2);
        processZeros(e, 0);
        // Lanes 3 and 4 ramp down over ~10 ms and are cleared afterwards.
        processZeros(e, 960); // 20 ms
        CHECK_CLOSE(e.debugActiveGain(0), 1.0, 1e-12);
        CHECK_CLOSE(e.debugActiveGain(1), 1.0, 1e-12);
        CHECK_CLOSE(e.debugActiveGain(2), 0.0, 1e-12);
        CHECK_CLOSE(e.debugActiveGain(3), 0.0, 1e-12);
        CHECK(e.debugLaneCleared(2));
        CHECK(e.debugLaneCleared(3));
        CHECK(!e.debugLaneCleared(0));

        // Raise to 6: lanes 3..6 reactivate cleanly, lanes 7..16 stay off.
        setPlain(e, kCount, 6.0);
        processZeros(e, 960);
        for (int i = 0; i < 6; ++i) {
            CHECK(!e.debugLaneCleared(i));
            CHECK_CLOSE(e.debugActiveGain(i), 1.0, 1e-12);
        }
        for (int i = 6; i < kNumFreckles; ++i) {
            CHECK(e.debugLaneCleared(i));
            CHECK_CLOSE(e.debugActiveGain(i), 0.0, 1e-12);
        }
    }

    // Inactive lanes must not contribute to the audio output.
    {
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        configureCleanLane(e, 0, 50.0, 0.0, 0.0);   // Freckle 1: 50 ms
        configureCleanLane(e, 5, 10.0, 0.0, 0.0);   // Freckle 6: 10 ms (inactive)
        configureCleanLane(e, 15, 20.0, 0.0, 0.0);  // Freckle 16: 20 ms (inactive)
        e.prepare(48000.0, 512);
        Sig oL, oR;
        runImpulse(e, 4800, oL, oR);
        CHECK(windowPeak(oL, 0, 2300) < 1e-6);
        CHECK(windowPeak(oL, 2300, 2500) > 0.05);
        CHECK(windowPeak(oL, 2500, 4800) < 1e-5); // feedback = 0, so single tap only
    }

    // Wet-bus 1/sqrt(N) compensation with identical lanes:
    // N lanes sum to sqrt(N) times one lane (N=1 -> 1x, N=2 -> 1.414x, N=4 -> 2x).
    {
        auto peakForCount = [](double count) {
            Engine e;
            setPlain(e, kCount, count);
            setPlain(e, kDryWet, 100.0);
            setPlain(e, kReverbMix, 0.0);
            setPlain(e, kGateThreshold, -60.0);
            for (int i = 0; i < 4; ++i) configureCleanLane(e, i, 40.0, 0.0, 0.0);
            e.prepare(48000.0, 512);
            Sig oL, oR;
            runImpulse(e, 3000, oL, oR);
            return windowPeak(oL, 1850, 2000);
        };
        const double p1 = peakForCount(1.0);
        const double p2 = peakForCount(2.0);
        const double p4 = peakForCount(4.0);
        CHECK(p1 > 0.05);
        CHECK_CLOSE(p2 / p1, std::sqrt(2.0), 0.03);
        CHECK_CLOSE(p4 / p1, 2.0, 0.05);
    }

    // Deactivation clears lane state; reactivation starts clean (no stale echo).
    {
        Engine e;
        setPlain(e, kCount, 2.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        configureCleanLane(e, 0, 30.0, 0.0, 0.0);
        configureCleanLane(e, 1, 15.0, 90.0, 0.0);
        e.prepare(48000.0, 512);
        Sig oL, oR;
        runImpulse(e, 48000, oL, oR); // 1 s, lane 2 has ringing echoes
        CHECK(windowPeak(oL, 700, 740) > 0.02);
        CHECK(windowPeak(oL, 7200, 7600) > 0.005);

        setPlain(e, kCount, 1.0);
        processZeros(e, 960);
        CHECK(e.debugLaneCleared(1));

        // Reactivate lane 2 after clearing; with no new input it must be silent
        // (the old ringing state is gone).
        setPlain(e, kCount, 2.0);
        Sig inL(48000, 0.0f), inR(48000, 0.0f);
        processBlocks(e, inL, inR, oL, oR, 512);
        CHECK(!e.debugLaneCleared(1));
        CHECK(windowPeak(oL, 0, 48000) < 1e-6);
    }
}

// ============================================================================
// Feedback stability at maximum settings
// ============================================================================
void testFeedbackStability() {
    std::printf("[test] feedback stability at maximum settings\n");
    Engine e;
    setPlain(e, kCount, 4.0);
    setPlain(e, kDryWet, 100.0);
    setPlain(e, kReverbMix, 0.0);
    for (int i = 0; i < 4; ++i) {
        configureCleanLane(e, i, 7.0 + 4.0 * i, 95.0, 0.0, 6000.0);
        setLane(e, i, kLaneResonance, 100.0);
    }
    e.prepare(48000.0, 512);
    Sig inL = makeNoise(48000 * 3, 77, 1.0f);
    Sig inR = makeNoise(48000 * 3, 78, 1.0f);
    Sig oL, oR;
    processBlocks(e, inL, inR, oL, oR, 512);
    CHECK(allFinite(oL));
    CHECK(allFinite(oR));
    const double peak = std::max(windowPeak(oL, 0, static_cast<int>(oL.size())),
                                 windowPeak(oR, 0, static_cast<int>(oR.size())));
    CHECK_MSG(peak < 8.0, "peak=%.4f", peak);
    CHECK(windowRms(oL, 0, static_cast<int>(oL.size())) < 3.0);
    for (float m : e.laneMeters()) CHECK(std::isfinite(m) && m < 8.0f);
}

// ============================================================================
// Ladder filter and ADSR
// ============================================================================
double ladderGain(double freq, double cutoff, double reso, double sr) {
    LadderFilter f;
    f.setParams(cutoff, sr, reso);
    const int settle = static_cast<int>(0.4 * sr);
    const int measure = static_cast<int>(0.3 * sr);
    double sumIn = 0.0, sumOut = 0.0;
    for (int n = 0; n < settle + measure; ++n) {
        const double x = 0.05 * std::sin(2.0 * kPi * freq * static_cast<double>(n) / sr);
        const double y = f.process(static_cast<float>(x));
        if (n >= settle) {
            sumIn += x * x;
            sumOut += y * y;
        }
    }
    return std::sqrt(sumOut / std::max(1e-18, sumIn));
}

void testLadderAndAdsr() {
    std::printf("[test] ladder filter and ADSR\n");
    const double sr = 48000.0;
    const double g100 = ladderGain(100.0, 1000.0, 0.0, sr);
    const double g1000 = ladderGain(1000.0, 1000.0, 0.0, sr);
    const double g2000 = ladderGain(2000.0, 1000.0, 0.0, sr);
    const double g4000 = ladderGain(4000.0, 1000.0, 0.0, sr);
    CHECK_MSG(g100 > 0.85 && g100 < 1.05, "g100=%.4f", g100);
    CHECK_MSG(g1000 < g100, "g1000=%.4f g100=%.4f", g1000, g100);
    // 4-pole rolloff: 1 octave above cutoff -> well under -12 dB, 2 octaves
    // clearly below the 1-octave point (~24 dB/oct).
    CHECK_MSG(g2000 < 0.14, "g2000=%.5f", g2000);
    CHECK_MSG(g4000 < 0.025, "g4000=%.5f", g4000);
    CHECK_MSG(g4000 < g2000 * 0.35, "g2000=%.5f g4000=%.5f", g2000, g4000);

    // Resonance produces a peak at the cutoff.
    const double gRes0 = ladderGain(1000.0, 1000.0, 0.0, sr);
    const double gRes100 = ladderGain(1000.0, 1000.0, 1.0, sr);
    CHECK_MSG(gRes100 > gRes0 * 1.3, "res0=%.4f res100=%.4f", gRes0, gRes100);

    // Full-scale drive at max resonance stays bounded for all cutoff regions.
    for (double fc : {60.0, 400.0, 2000.0, 12000.0, 20000.0}) {
        LadderFilter f;
        f.setParams(fc, sr, 1.0);
        double peak = 0.0;
        for (int n = 0; n < 48000; ++n) {
            const float x = static_cast<float>(std::sin(2.0 * kPi * 220.0 * n / sr));
            const float y = f.process(x);
            CHECK(std::isfinite(y));
            peak = std::max(peak, std::abs(static_cast<double>(y)));
        }
        CHECK_MSG(peak < 4.0, "fc=%.0f peak=%.3f", fc, peak);
    }

    // ---------------- ADSR
    {
        AdsrEnvelope env;
        env.setParams(0.010, 0.050, 0.4, 0.080, 1000.0);
        env.reset();
        CHECK(env.value() == 0.0);
        env.gateOn();
        double peak = 0.0;
        for (int n = 0; n < 12; ++n) peak = std::max(peak, env.value());
        for (int n = 0; n < 12; ++n) {
            const double v = env.process();
            CHECK(v >= 0.0 && v <= 1.0);
            peak = std::max(peak, v);
        }
        CHECK_MSG(peak >= 0.99, "attack peak=%.4f", peak);
        // Run through decay into sustain.
        for (int n = 0; n < 300; ++n) env.process();
        CHECK_MSG(std::abs(env.value() - 0.4) < 0.01, "sustain=%.4f", env.value());
        CHECK(env.stage() == AdsrEnvelope::Stage::Sustain);
        env.gateOff();
        // Release is audible while decaying, then reaches idle.
        for (int n = 0; n < 20; ++n) env.process();
        CHECK(env.value() > 0.05 && env.value() < 0.4);
        for (int n = 0; n < 300; ++n) env.process();
        CHECK(env.value() == 0.0);
        CHECK(env.stage() == AdsrEnvelope::Stage::Idle);

        // Retrigger from a non-zero release level continues upward.
        env.gateOn();
        for (int n = 0; n < 200; ++n) env.process();
        env.gateOff();
        for (int n = 0; n < 25; ++n) env.process();
        const double midRelease = env.value();
        CHECK(midRelease > 0.01);
        env.gateOn();
        env.process();
        CHECK(env.value() > midRelease);
    }

    // Longer attack takes proportionally longer to open (~100 ms at 1 kHz sr).
    {
        AdsrEnvelope env;
        env.setParams(0.100, 0.200, 1.0, 0.100, 1000.0);
        env.reset();
        env.gateOn();
        for (int n = 0; n < 50; ++n) env.process();
        const double at50 = env.value();
        CHECK_MSG(at50 > 0.5 && at50 < 0.95, "at50=%.3f", at50);
        for (int n = 0; n < 50; ++n) env.process();
        CHECK_MSG(env.value() > 0.98, "at100=%.4f", env.value());
    }

    // ---------------- Engine: ADSR opens lane filter cutoff on a MIDI gate.
    {
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        setPlain(e, kGateThreshold, -60.0); // audio gate disabled; MIDI only
        configureCleanLane(e, 0, 1.0, 0.0, 0.0, 250.0);
        setLane(e, 0, kLaneEnvAmount, 5.0); // 250 Hz * 2^5 = 8 kHz
        setLane(e, 0, kLaneAttack, 5.0);
        setLane(e, 0, kLaneDecay, 200.0);
        setLane(e, 0, kLaneSustain, 100.0);
        setLane(e, 0, kLaneRelease, 80.0);
        setLane(e, 0, kLaneResonance, 0.0);
        e.prepare(48000.0, 512);

        const double srE = 48000.0;
        Sig in = makeSine(19200, 2000.0, 0.25, srE); // 0.4 s
        Sig oL, oR;
        processBlocks(e, in, in, oL, oR, 512);
        const double rmsClosed = windowRms(oL, 14400, 19200);

        e.noteOn(1.0f);
        processBlocks(e, in, in, oL, oR, 512);
        const double rmsOpen = windowRms(oL, 14400, 19200);
        CHECK_MSG(e.debugEnvValue(0) > 0.9, "env=%.3f", e.debugEnvValue(0));
        CHECK_MSG(rmsOpen > 20.0 * rmsClosed, "closed=%.6f open=%.5f", rmsClosed, rmsOpen);

        e.noteOff();
        processBlocks(e, in, in, oL, oR, 512);
        const double rmsReleased = windowRms(oL, 17000, 19200); // last 45 ms
        CHECK_MSG(e.debugEnvValue(0) < 0.15, "env=%.3f", e.debugEnvValue(0));
        CHECK_MSG(rmsReleased < rmsOpen * 0.25, "open=%.5f released=%.5f", rmsOpen,
                  rmsReleased);
    }
}

// ============================================================================
// Gate logic (audio + MIDI)
// ============================================================================
void testGateLogic() {
    std::printf("[test] audio and MIDI gate\n");
    const double sr = 48000.0;

    // Audio gate threshold, hysteresis and hold.
    {
        Engine e;
        e.prepare(sr, 512);
        processZeros(e, 4800);
        CHECK(!e.debugAudioGate());
        CHECK_CLOSE(e.debugEnvValue(0), 0.0, 1e-12);

        Sig loud = makeSine(4800, 500.0, 0.3, sr); // ~ -10.5 dBFS peak
        Sig oL, oR;
        processBlocks(e, loud, loud, oL, oR, 512);
        CHECK(e.debugAudioGate());
        CHECK(e.debugEnvValue(0) > 0.1);

        // Quiet below threshold does not open the gate.
        Engine q;
        q.prepare(sr, 512);
        Sig quiet = makeSine(14400, 500.0, 0.01, sr); // -40 dBFS peak
        processBlocks(q, quiet, quiet, oL, oR, 512);
        CHECK(!q.debugAudioGate());
        CHECK_CLOSE(q.debugEnvValue(0), 0.0, 1e-9);

        // After loud input stops, gate stays open briefly, then closes (release+hold).
        processZeros(e, 2880); // 60 ms
        CHECK(e.debugAudioGate());
        processZeros(e, 9120); // +190 ms
        CHECK(!e.debugAudioGate());
        CHECK_MSG(e.debugEnvValue(0) < 0.12, "env=%.4f", e.debugEnvValue(0));
        processZeros(e, 12000); // +250 ms: envelope fully released
        CHECK_MSG(e.debugEnvValue(0) < 0.02, "env=%.4f", e.debugEnvValue(0));

        // Threshold Off disables the audio gate entirely.
        Engine off;
        setPlain(off, kGateThreshold, -60.0);
        off.prepare(sr, 512);
        processBlocks(off, loud, loud, oL, oR, 512);
        CHECK(!off.debugAudioGate());
        CHECK_CLOSE(off.debugEnvValue(0), 0.0, 1e-9);
    }

    // MIDI gate OR'ed with audio gate; held-note counting; note retrigger.
    {
        Engine e;
        setPlain(e, kGateThreshold, -60.0); // audio gate off, isolate MIDI
        e.prepare(sr, 512);
        processZeros(e, 4800);
        CHECK(!e.debugMidiGate());
        e.noteOn(1.0f);
        CHECK(e.debugMidiGate());
        processZeros(e, 2400);
        CHECK(e.debugEnvValue(0) > 0.1);

        // Second held note: one note-off keeps the gate open.
        e.noteOn(0.8f);
        e.noteOff();
        CHECK(e.debugMidiGate());
        e.noteOff();
        CHECK(!e.debugMidiGate());

        // After the last note-off the envelope releases.
        processZeros(e, 14400);
        CHECK(e.debugEnvValue(0) < 0.02);

        // Note-on retriggers even if the envelope is already releasing.
        e.noteOn(0.9f);
        processZeros(e, 2400);
        const double before = e.debugEnvValue(0);
        CHECK(before > 0.1);
        e.noteOff();
        processZeros(e, 3000);
        const double released = e.debugEnvValue(0);
        e.noteOn(1.0f);
        processZeros(e, 240);
        CHECK(e.debugEnvValue(0) > released);
        e.noteOff();

        // Velocity 0 note-on behaves as note-off.
        e.noteOn(1.0f);
        e.noteOn(0.0f);
        CHECK(!e.debugMidiGate());
    }

    // Audio gate + held MIDI: gate stays open while either is active.
    {
        Engine e; // default threshold -30 dB
        e.prepare(sr, 512);
        Sig loud = makeSine(9600, 500.0, 0.3, sr);
        Sig oL, oR;
        processBlocks(e, loud, loud, oL, oR, 512);
        CHECK(e.debugAudioGate());
        e.noteOn(1.0f);
        processZeros(e, 14400);
        CHECK(!e.debugAudioGate());
        CHECK(e.debugMidiGate());
        processZeros(e, 2400);
        CHECK(e.debugEnvValue(0) > 0.2);
        e.noteOff();
        processZeros(e, 14400);
        CHECK(e.debugEnvValue(0) < 0.02);
    }
}

// ============================================================================
// Scatter cross-modulation
// ============================================================================
void configureScatterLane(Engine& e, int lane, double timeMs, double volumeDb,
                          double cutoff = 20000.0) {
    configureCleanLane(e, lane, timeMs, 0.0, volumeDb, cutoff);
}

void testScatter() {
    std::printf("[test] scatter cross-modulation\n");

    // --- 0%: lanes are independent; a 4-lane wet sum equals the average of four
    // single-lane engines (same input, same per-lane settings).
    {
        struct LaneCfg {
            double timeMs, fb, volDb, cutoff, reso, envAmt, att, dec, sus, rel;
        };
        const LaneCfg cfg[4] = {
            {23.0, 30.0, 0.0, 1800.0, 20.0, 2.0, 5.0, 100.0, 40.0, 200.0},
            {47.0, 45.0, -3.0, 3600.0, 50.0, -1.5, 20.0, 250.0, 70.0, 300.0},
            {71.0, 20.0, -6.0, 5200.0, 10.0, 3.0, 3.0, 400.0, 20.0, 150.0},
            {113.0, 55.0, -9.0, 1200.0, 70.0, 0.5, 50.0, 80.0, 90.0, 400.0},
        };
        auto applyLaneCfg = [&](Engine& e, int lane, const LaneCfg& c) {
            setLane(e, lane, kLaneTime, c.timeMs);
            setLane(e, lane, kLaneFeedback, c.fb);
            setLane(e, lane, kLaneVolume, c.volDb);
            setLane(e, lane, kLaneCutoff, c.cutoff);
            setLane(e, lane, kLaneResonance, c.reso);
            setLane(e, lane, kLaneEnvAmount, c.envAmt);
            setLane(e, lane, kLaneAttack, c.att);
            setLane(e, lane, kLaneDecay, c.dec);
            setLane(e, lane, kLaneSustain, c.sus);
            setLane(e, lane, kLaneRelease, c.rel);
        };

        const int n = 24000;
        Sig inL = makeNoise(n, 101, 0.4f);
        Sig inR = makeNoise(n, 102, 0.4f);
        Sig multiL, multiR;
        {
            Engine e;
            setPlain(e, kCount, 4.0);
            setPlain(e, kDryWet, 100.0);
            setPlain(e, kReverbMix, 0.0);
            setPlain(e, kScatter, 0.0);
            for (int i = 0; i < 4; ++i) applyLaneCfg(e, i, cfg[i]);
            e.prepare(48000.0, 512);
            processBlocks(e, inL, inR, multiL, multiR, 512);
        }
        Sig sumL(n, 0.0f), sumR(n, 0.0f);
        for (int k = 0; k < 4; ++k) {
            Engine s;
            setPlain(s, kCount, 1.0);
            setPlain(s, kDryWet, 100.0);
            setPlain(s, kReverbMix, 0.0);
            setPlain(s, kScatter, 0.0);
            applyLaneCfg(s, 0, cfg[k]);
            s.prepare(48000.0, 512);
            Sig sl, sr;
            processBlocks(s, inL, inR, sl, sr, 512);
            for (int i = 0; i < n; ++i) {
                sumL[i] += sl[i];
                sumR[i] += sr[i];
            }
        }
        double maxDiffL = 0.0, maxDiffR = 0.0;
        for (int i = 0; i < n; ++i) {
            maxDiffL = std::max(maxDiffL, std::abs(static_cast<double>(multiL[i]) -
                                                  0.5 * static_cast<double>(sumL[i])));
            maxDiffR = std::max(maxDiffR, std::abs(static_cast<double>(multiR[i]) -
                                                  0.5 * static_cast<double>(sumR[i])));
        }
        CHECK_MSG(maxDiffL < 3e-6 && maxDiffR < 3e-6, "diffL=%.3g diffR=%.3g", maxDiffL,
                  maxDiffR);
    }

    // --- 100% with only one active lane is completely inert (bit exact).
    {
        auto runSingle = [](double scatter) {
            Engine e;
            setPlain(e, kCount, 1.0);
            setPlain(e, kDryWet, 100.0);
            setPlain(e, kReverbMix, 0.0);
            setPlain(e, kScatter, scatter);
            configureCleanLane(e, 0, 37.0, 55.0, 0.0, 2200.0);
            setLane(e, 0, kLaneResonance, 60.0);
            e.prepare(48000.0, 512);
            Sig inL = makeNoise(24000, 301, 0.5f);
            Sig inR = makeNoise(24000, 302, 0.5f);
            Sig oL, oR;
            processBlocks(e, inL, inR, oL, oR, 512);
            return oL;
        };
        const Sig a = runSingle(0.0);
        const Sig b = runSingle(100.0);
        CHECK(maxAbsDiff(a, b) == 0.0);

        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kScatter, 100.0);
        e.prepare(48000.0, 512);
        setLane(e, 0, kLaneTime, 20.0);
        processZeros(e, 2000);
        CHECK(e.debugScatterDonor(0) == 0.0);
    }

    // --- 100% with multiple lanes changes the sound.
    {
        auto run = [](double scatter) {
            Engine e;
            setPlain(e, kCount, 4.0);
            setPlain(e, kDryWet, 100.0);
            setPlain(e, kReverbMix, 0.0);
            setPlain(e, kScatter, scatter);
            for (int i = 0; i < 4; ++i) {
                configureCleanLane(e, i, 20.0 + 13.0 * i, 50.0, 0.0, 2500.0);
                setLane(e, i, kLaneResonance, 40.0);
            }
            e.prepare(48000.0, 512);
            Sig inL = makeNoise(24000, 401, 0.5f);
            Sig inR = makeNoise(24000, 402, 0.5f);
            Sig oL, oR;
            processBlocks(e, inL, inR, oL, oR, 512);
            return oL;
        };
        const Sig a = run(0.0);
        const Sig b = run(100.0);
        CHECK(allFinite(b));
        const double diffRms = windowRms([&] {
            Sig d(a.size());
            for (size_t i = 0; i < a.size(); ++i) d[i] = b[i] - a[i];
            return d;
        }(), 0, static_cast<int>(a.size()));
        const double baseRms = windowRms(a, 0, static_cast<int>(a.size()));
        CHECK_MSG(diffRms > 0.01 * baseRms, "diffRms=%.5f baseRms=%.5f", diffRms, baseRms);
        std::printf("  (scatter difference RMS %.4f vs base %.4f)\n", diffRms, baseRms);
    }

    // --- Cycle mapping: N=3 lanes with impulse pings; donor used by lane 1 comes
    // from lane 0, lane 2 from lane 1, and lane 0 wraps from lane 2.
    {
        Engine e;
        setPlain(e, kCount, 3.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        setPlain(e, kScatter, 100.0);
        setPlain(e, kGateThreshold, -60.0);
        configureScatterLane(e, 0, 10.0, 0.0);
        configureScatterLane(e, 1, 20.0, 0.0);
        configureScatterLane(e, 2, 30.0, 0.0);
        e.prepare(48000.0, 512);
        const int n = 3840;
        Sig inL(n, 0.0f), inR(n, 0.0f);
        inL[0] = 1.0f;
        inR[0] = 1.0f;
        Sig donor[3] = {Sig(n, 0.0f), Sig(n, 0.0f), Sig(n, 0.0f)};
        Sig oL(n), oR(n);
        for (int t = 0; t < n; ++t) {
            e.process(inL.data() + t, inR.data() + t, oL.data() + t, oR.data() + t, 1);
            for (int lane = 0; lane < 3; ++lane) {
                donor[lane][static_cast<size_t>(t)] =
                    static_cast<float>(e.debugScatterDonor(lane));
            }
        }
        for (int lane = 3; lane < kNumFreckles; ++lane) CHECK(e.debugScatterDonor(lane) == 0.0);
        // lane 1 donor peaks just after lane 0's ping (~480), lane 2 after lane 1
        // (~960), lane 0 (wrap) after lane 2 (~1440).
        const int p1 = argMaxAbs(donor[1], 0, n);
        const int p2 = argMaxAbs(donor[2], 0, n);
        const int p0 = argMaxAbs(donor[0], 0, n);
        CHECK_MSG(std::abs(p1 - 481) <= 30, "donor[1] peak=%d", p1);
        CHECK_MSG(std::abs(p2 - 961) <= 50, "donor[2] peak=%d", p2);
        CHECK_MSG(std::abs(p0 - 1441) <= 90, "donor[0] peak=%d", p0);
        CHECK(windowPeak(donor[0], 0, 900) < 0.01);
        CHECK(windowPeak(donor[1], 0, 300) < 0.01);
        CHECK(windowPeak(donor[2], 0, 700) < 0.01);
    }

    // --- Cycle mapping N=2: lane 0 -> lane 1, lane 1 -> lane 0 (wrap).
    {
        Engine e;
        setPlain(e, kCount, 2.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        setPlain(e, kScatter, 100.0);
        setPlain(e, kGateThreshold, -60.0);
        configureScatterLane(e, 0, 10.0, 0.0);
        configureScatterLane(e, 1, 25.0, 0.0);
        e.prepare(48000.0, 512);
        const int n = 3200;
        Sig inL(n, 0.0f), inR(n, 0.0f);
        inL[0] = 1.0f;
        inR[0] = 1.0f;
        Sig donor0(n, 0.0f), donor1(n, 0.0f), oL(n), oR(n);
        for (int t = 0; t < n; ++t) {
            e.process(inL.data() + t, inR.data() + t, oL.data() + t, oR.data() + t, 1);
            donor0[static_cast<size_t>(t)] = static_cast<float>(e.debugScatterDonor(0));
            donor1[static_cast<size_t>(t)] = static_cast<float>(e.debugScatterDonor(1));
        }
        const int p1 = argMaxAbs(donor1, 0, n);
        const int p0 = argMaxAbs(donor0, 0, n);
        CHECK_MSG(std::abs(p1 - 481) <= 30, "N=2 donor[1] peak=%d", p1);
        CHECK_MSG(std::abs(p0 - 1201) <= 60, "N=2 donor[0] peak=%d", p0);
        CHECK(windowPeak(donor0, 0, 700) < 0.01);
    }

    // --- Cycle mapping N=16: every lane feeds the next, lane 16 wraps to lane 1.
    {
        Engine e;
        setPlain(e, kCount, 16.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        setPlain(e, kScatter, 100.0);
        setPlain(e, kGateThreshold, -60.0);
        for (int i = 0; i < 16; ++i) configureScatterLane(e, i, 3.0 * (i + 1), 0.0);
        e.prepare(48000.0, 512);
        const int n = 4800;
        Sig inL(n, 0.0f), inR(n, 0.0f);
        inL[0] = 1.0f;
        inR[0] = 1.0f;
        std::vector<Sig> donors(16, Sig(n, 0.0f));
        Sig oL(n), oR(n);
        for (int t = 0; t < n; ++t) {
            e.process(inL.data() + t, inR.data() + t, oL.data() + t, oR.data() + t, 1);
            for (int lane = 0; lane < 16; ++lane) {
                donors[static_cast<size_t>(lane)][static_cast<size_t>(t)] =
                    static_cast<float>(e.debugScatterDonor(lane));
            }
        }
        for (int lane = 0; lane < 16; ++lane) {
            const int expectedPing = static_cast<int>((lane + 1) * 0.003 * 48000.0);
            const int receiver = (lane + 1) % 16;
            const int peak = argMaxAbs(donors[static_cast<size_t>(receiver)], 0, n);
            CHECK_MSG(std::abs(peak - (expectedPing + 1)) <= 120,
                      "lane %d -> %d: peak=%d expected=%d", lane, receiver, peak,
                      expectedPing + 1);
        }
    }

    // --- Bounds and stability at 100% scatter, 16 lanes, high feedback/resonance.
    {
        Engine e;
        setPlain(e, kCount, 16.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        setPlain(e, kScatter, 100.0);
        for (int i = 0; i < 16; ++i) {
            configureCleanLane(e, i, 5.0 + 5.0 * i, 95.0, 0.0, 200.0 + 25.0 * i);
            setLane(e, i, kLaneResonance, 80.0);
            setLane(e, i, kLaneEnvAmount, 4.0);
            setLane(e, i, kLaneAttack, 2.0);
            setLane(e, i, kLaneDecay, 100.0);
            setLane(e, i, kLaneSustain, 70.0);
            setLane(e, i, kLaneRelease, 200.0);
        }
        e.prepare(48000.0, 512);
        Sig inL = makeNoise(48000 * 3, 501, 1.0f);
        Sig inR = makeNoise(48000 * 3, 502, 1.0f);
        Sig oL, oR;
        processBlocks(e, inL, inR, oL, oR, 512);
        CHECK(allFinite(oL));
        CHECK(allFinite(oR));
        const double peak = std::max(windowPeak(oL, 0, static_cast<int>(oL.size())),
                                     windowPeak(oR, 0, static_cast<int>(oR.size())));
        CHECK_MSG(peak < 20.0, "peak=%.4f", peak);
        std::printf("  (16-lane 100%% scatter stress peak %.3f)\n", peak);
    }
}

// ============================================================================
// Pan
// ============================================================================
void testPan() {
    std::printf("[test] lane pan\n");
    const double sr = 48000.0;
    auto runPan = [&](double pan, Sig& oL, Sig& oR) {
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        setPlain(e, kGateThreshold, -60.0);
        configureCleanLane(e, 0, 40.0, 0.0, 0.0);
        setLane(e, 0, kLanePan, pan);
        e.prepare(sr, 512);
        Sig inL(4000, 0.0f), inR(4000, 0.0f);
        inL[0] = 1.0f;
        inR[0] = 1.0f;
        processBlocks(e, inL, inR, oL, oR, 512);
    };
    Sig cL, cR, lL, lR, rL, rR, hL, hR;
    runPan(0.0, cL, cR);
    runPan(-100.0, lL, lR);
    runPan(100.0, rL, rR);
    runPan(50.0, hL, hR);

    CHECK(maxAbsDiff(cL, cR) == 0.0); // centered mono source stays identical
    const double centerPeak = windowPeak(cL, 1850, 2000);
    CHECK(centerPeak > 0.05);
    CHECK_MSG(windowPeak(lR, 0, 4000) < 1e-6, "hard left leaks right");
    CHECK_MSG(windowPeak(rL, 0, 4000) < 1e-6, "hard right leaks left");
    CHECK_CLOSE(windowPeak(lL, 1850, 2000), centerPeak, 1e-6);
    CHECK_CLOSE(windowPeak(rR, 1850, 2000), centerPeak, 1e-6);
    CHECK_CLOSE(windowPeak(hL, 1850, 2000) / windowPeak(hR, 1850, 2000),
                std::cos(0.25 * kPi), 0.02);
}

// ============================================================================
// Random ping-pong
// ============================================================================
void testPingPong() {
    std::printf("[test] random ping-pong\n");
    const double sr = 48000.0;
    auto run = [&](bool pingPong, Sig& oL, Sig& oR) {
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        setPlain(e, kGateThreshold, -60.0);
        configureCleanLane(e, 0, 50.0, 70.0, 0.0);
        if (pingPong) setPlain(e, kPingPong, 1.0);
        e.prepare(sr, 512);
        Sig inL(24000, 0.0f), inR(24000, 0.0f);
        inL[0] = 1.0f;
        processBlocks(e, inL, inR, oL, oR, 512);
    };

    Sig pL, pR;
    run(true, pL, pR);
    const double tap1L = windowPeak(pL, 2300, 2500);
    const double tap1R = windowPeak(pR, 2300, 2500);
    const double tap2L = windowPeak(pL, 4700, 4900);
    const double tap2R = windowPeak(pR, 4700, 4900);
    CHECK_MSG((tap1L > 0.02) != (tap1R > 0.02), "tap1 L=%.4f R=%.4f", tap1L, tap1R);
    if (tap1L > tap1R) {
        CHECK_MSG(tap2R > tap2L, "tap2 L=%.4f R=%.4f", tap2L, tap2R);
    } else {
        CHECK_MSG(tap2L > tap2R, "tap2 L=%.4f R=%.4f", tap2L, tap2R);
    }

    // Off: no channel crossing.
    Sig nL, nR;
    run(false, nL, nR);
    CHECK_MSG(windowPeak(nR, 0, 24000) < 1e-4, "unexpected right=%.6f",
              windowPeak(nR, 0, 24000));

    // The stereo side meter follows the bouncing echo: successive repeats
    // land on opposite channels.
    {
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        setPlain(e, kGateThreshold, -60.0);
        configureCleanLane(e, 0, 50.0, 70.0, 0.0);
        setPlain(e, kPingPong, 1.0);
        e.prepare(sr, 512);
        Sig inL(8000, 0.0f), inR(8000, 0.0f), oL(8000), oR(8000);
        inL[0] = 1.0f;
        float sideFirst = 0.0f;
        float sideSecond = 0.0f;
        for (int t = 0; t < 8000; ++t) {
            e.process(inL.data() + t, inR.data() + t, oL.data() + t, oR.data() + t, 1);
            if (t == 4600) sideFirst = e.laneSides()[0];
            if (t == 7000) sideSecond = e.laneSides()[0];
        }
        CHECK_MSG(std::abs(sideFirst) > 0.1f, "side1=%.3f", sideFirst);
        CHECK_MSG(sideFirst * sideSecond < 0.0f, "side1=%.3f side2=%.3f", sideFirst,
                  sideSecond);
    }

    // FREXXXLES: neighbour reflection is inert when ping-pong is off and
    // changes the stereo bounce when it is on.
    {
        auto runCross = [&](bool pingPong, double cross) {
            Engine e;
            setPlain(e, kCount, 2.0);
            setPlain(e, kDryWet, 100.0);
            setPlain(e, kReverbMix, 0.0);
            setPlain(e, kGateThreshold, -60.0);
            configureCleanLane(e, 0, 24.0, 55.0, 0.0);
            configureCleanLane(e, 1, 31.0, 55.0, 0.0);
            if (pingPong) setPlain(e, kPingPong, 1.0);
            setPlain(e, kPingPongCross, cross);
            e.prepare(sr, 512);
            Sig inL = makeNoise(12000, 901, 0.5f);
            Sig inR = makeNoise(12000, 902, 0.5f);
            Sig oL, oR;
            processBlocks(e, inL, inR, oL, oR, 512);
            return oL;
        };
        const Sig off0 = runCross(false, 0.0);
        const Sig off100 = runCross(false, 100.0);
        CHECK(maxAbsDiff(off0, off100) == 0.0);
        const Sig on0 = runCross(true, 0.0);
        const Sig on100 = runCross(true, 100.0);
        CHECK(allFinite(on100));
        CHECK_MSG(maxAbsDiff(on0, on100) > 1e-3, "diff=%.6f", maxAbsDiff(on0, on100));
    }
}

// ============================================================================
// Feedback macro
// ============================================================================
void testFeedbackMacro() {
    std::printf("[test] feedback macro\n");
    const double sr = 48000.0;
    auto tail = [&](double macro) {
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        setPlain(e, kGateThreshold, -60.0);
        configureCleanLane(e, 0, 20.0, 90.0, 0.0);
        setPlain(e, kFeedbackMacro, macro);
        e.prepare(sr, 512);
        Sig oL, oR;
        runImpulse(e, 12000, oL, oR);
        return windowPeak(oL, 4000, 11800);
    };
    const double one = tail(1.0);
    const double zero = tail(0.0);
    const double two = tail(2.0);
    CHECK_MSG(zero < 1e-6, "macro 0 tail=%.6f", zero);
    CHECK_MSG(one > 0.01, "macro 1 tail=%.6f", one);
    CHECK_MSG(two > one, "macro 2 tail=%.5f vs %.5f", two, one);
}

// ============================================================================
// Freckle Sky physics
// ============================================================================
void testSkyPhysics() {
    std::printf("[test] sky physics\n");
    const float mass[2] = {1.0f, 1.0f};

    // Head-on collision: stars separate and reverse direction.
    {
        SkyStar stars[2];
        stars[0] = {100.0f, 100.0f, 20.0f, 0.0f};
        stars[1] = {112.0f, 100.0f, -20.0f, 0.0f};
        float impact[2] = {};
        const int hits = resolveSkyCollisions(stars, mass, impact, 2, 7.0f, 0.85f);
        CHECK(hits == 1);
        const float dx = stars[1].x - stars[0].x;
        const float dy = stars[1].y - stars[0].y;
        const float d = std::sqrt(dx * dx + dy * dy);
        CHECK_MSG(d >= 14.0f - 1e-3f, "d=%.4f", d);
        CHECK_MSG(stars[0].vx < 0.0f && stars[1].vx > 0.0f, "v0=%.3f v1=%.3f",
                  stars[0].vx, stars[1].vx);
        CHECK(impact[0] > 0.0f && impact[1] > 0.0f);
    }

    // Overlapping stationary stars separate without NaNs.
    {
        SkyStar stars[2];
        stars[0] = {50.0f, 50.0f, 0.0f, 0.0f};
        stars[1] = {54.0f, 51.0f, 0.0f, 0.0f};
        const int hits = resolveSkyCollisions(stars, mass, nullptr, 2, 7.0f, 0.85f);
        CHECK(hits == 0);
        const float dx = stars[1].x - stars[0].x;
        const float dy = stars[1].y - stars[0].y;
        CHECK(std::sqrt(dx * dx + dy * dy) >= 14.0f - 1e-3f);
        CHECK(std::isfinite(stars[0].x) && std::isfinite(stars[1].x));
    }

    // Higher restitution returns more speed but never adds energy.
    {
        auto closingSpeedAfter = [&](float restitution) {
            SkyStar stars[2];
            stars[0] = {100.0f, 100.0f, 10.0f, 0.0f};
            stars[1] = {110.0f, 100.0f, -10.0f, 0.0f};
            resolveSkyCollisions(stars, mass, nullptr, 2, 7.0f, restitution);
            return std::abs(stars[1].vx - stars[0].vx);
        };
        const double soft = closingSpeedAfter(0.2f);
        const double hard = closingSpeedAfter(0.95f);
        CHECK_MSG(hard > soft, "soft=%.3f hard=%.3f", soft, hard);
        CHECK(hard <= 20.0 + 1e-3);
        CHECK(soft <= 20.0 + 1e-3);
    }

    // Mass weighting: the lighter star is deflected more.
    {
        SkyStar stars[2];
        stars[0] = {100.0f, 100.0f, 10.0f, 0.0f};
        stars[1] = {110.0f, 100.0f, -10.0f, 0.0f};
        const float masses[2] = {1.0f, 0.1f};
        resolveSkyCollisions(stars, masses, nullptr, 2, 7.0f, 0.8f);
        CHECK_MSG(std::abs(stars[1].vx - (-10.0f)) > std::abs(stars[0].vx - 10.0f),
                  "heavy=%.3f light=%.3f", stars[0].vx, stars[1].vx);
    }

    // Launch boost: a slow impact still shoots the pair apart and marks them.
    {
        SkyStar stars[2];
        stars[0] = {100.0f, 100.0f, 1.0f, 0.0f};
        stars[1] = {112.0f, 100.0f, -1.0f, 0.0f};
        resolveSkyCollisions(stars, mass, nullptr, 2, 7.0f, 0.5f, 80.0f);
        const float relative = stars[1].vx - stars[0].vx;
        CHECK_MSG(relative >= 80.0f - 1e-3f, "relative=%.3f", relative);
        CHECK(stars[0].boost > 0.0f && stars[1].boost > 0.0f);
    }

    // Stereo placement maps left/center/right across the strip and clamps.
    {
        const float minX = 46.0f, maxX = 1274.0f;
        CHECK_CLOSE(skyStereoX(-1.0f, minX, maxX), minX, 1e-3);
        CHECK_CLOSE(skyStereoX(0.0f, minX, maxX), 0.5f * (minX + maxX), 1e-3);
        CHECK_CLOSE(skyStereoX(1.0f, minX, maxX), maxX, 1e-3);
        CHECK_CLOSE(skyStereoX(-3.0f, minX, maxX), minX, 1e-3);
        CHECK_CLOSE(skyStereoX(3.0f, minX, maxX), maxX, 1e-3);
    }
}

// ============================================================================
// Reverb
// ============================================================================
void runReverbImpulse(Reverb& rv, int n, float mix, float size, float damp,
                      float preDelaySec, Sig& outL, Sig& outR) {
    outL.assign(static_cast<size_t>(n), 0.0f);
    outR.assign(static_cast<size_t>(n), 0.0f);
    for (int i = 0; i < n; ++i) {
        const float inL = (i == 0) ? 1.0f : 0.0f;
        const float inR = (i == 0) ? 1.0f : 0.0f;
        float l = 0.0f, r = 0.0f;
        rv.processSample(inL, inR, mix, size, damp, preDelaySec, l, r);
        outL[static_cast<size_t>(i)] = l;
        outR[static_cast<size_t>(i)] = r;
    }
}

double diffEnergyRatio(const Sig& v, int a, int b) {
    double e = 0.0, de = 0.0;
    for (int i = a; i < b; ++i) {
        const double x = v[static_cast<size_t>(i)];
        const double d = x - v[static_cast<size_t>(i - 1)];
        e += x * x;
        de += d * d;
    }
    return de / std::max(1e-30, e);
}

void testReverb() {
    std::printf("[test] reverb\n");
    const double sr = 48000.0;

    // Mix 0 passes the input untouched.
    {
        Reverb rv;
        rv.prepare(sr);
        Sig oL, oR;
        runReverbImpulse(rv, 1000, 0.0f, 0.5f, 0.4f, 0.0f, oL, oR);
        CHECK(oL[0] == 1.0f && oR[0] == 1.0f);
        CHECK(windowPeak(oL, 1, 1000) == 0.0);
        CHECK(windowPeak(oR, 1, 1000) == 0.0);
    }

    // Pre-delay delays the wet onset: nothing before 100 ms, energy afterwards.
    {
        Reverb rv;
        rv.prepare(sr);
        Sig oL, oR;
        runReverbImpulse(rv, 24000, 1.0f, 0.5f, 0.3f, 0.1f, oL, oR);
        CHECK(windowPeak(oL, 0, static_cast<int>(0.1 * sr)) == 0.0);
        CHECK(windowPeak(oR, 0, static_cast<int>(0.1 * sr)) == 0.0);
        CHECK(windowPeak(oL, static_cast<int>(0.1 * sr), 9600) > 0.01);
    }

    // Decay: small room decays much faster than a large one.
    {
        double earlySmall, lateSmall, earlyLarge, lateLarge;
        {
            Reverb rv;
            rv.prepare(sr);
            Sig oL, oR;
            runReverbImpulse(rv, 96000, 1.0f, 0.15f, 0.2f, 0.0f, oL, oR);
            earlySmall = windowRms(oL, 2400, 7200);    // 50..150 ms
            lateSmall = windowRms(oL, 76800, 81600); // 1.6..1.7 s
            double e = windowRms(oL, 48000, 52800);  // 1.0..1.1 s reference
            CHECK_MSG(lateSmall < e, "late=%.6f mid=%.6f", lateSmall, e);
            CHECK_MSG(earlySmall > 0.002, "early=%.6f", earlySmall);
        }
        {
            Reverb rv;
            rv.prepare(sr);
            Sig oL, oR;
            runReverbImpulse(rv, 96000, 1.0f, 0.85f, 0.2f, 0.0f, oL, oR);
            earlyLarge = windowRms(oL, 2400, 7200);
            lateLarge = windowRms(oL, 76800, 81600);
            CHECK_MSG(earlyLarge > 0.002, "early=%.6f", earlyLarge);
        }
        CHECK_MSG(lateLarge > lateSmall * 3.0, "large=%.6f small=%.6f", lateLarge,
                  lateSmall);
        CHECK_MSG(lateSmall < earlySmall * 0.5, "late=%.6f early=%.6f", lateSmall,
                  earlySmall);
    }

    // Damping darkens the tail (less high-frequency energy relative to total).
    {
        double bright, dark;
        {
            Reverb rv;
            rv.prepare(sr);
            Sig oL, oR;
            runReverbImpulse(rv, 48000, 1.0f, 0.6f, 0.0f, 0.0f, oL, oR);
            bright = diffEnergyRatio(oL, 9600, 48000);
        }
        {
            Reverb rv;
            rv.prepare(sr);
            Sig oL, oR;
            runReverbImpulse(rv, 48000, 1.0f, 0.6f, 0.95f, 0.0f, oL, oR);
            dark = diffEnergyRatio(oL, 9600, 48000);
        }
        CHECK_MSG(dark < bright * 0.7, "bright=%.4f dark=%.4f", bright, dark);
    }

    // Bounded under sustained full-scale input at maximum size.
    {
        Reverb rv;
        rv.prepare(sr);
        Sig in = makeNoise(48000 * 2, 601, 1.0f);
        double peak = 0.0;
        for (int i = 0; i < static_cast<int>(in.size()); ++i) {
            float l = 0.0f, r = 0.0f;
            rv.processSample(in[i], in[i], 1.0f, 1.0f, 0.0f, 0.0f, l, r);
            CHECK(std::isfinite(l) && std::isfinite(r));
            peak = std::max(peak, std::max(std::abs(static_cast<double>(l)),
                                           std::abs(static_cast<double>(r))));
        }
        CHECK_MSG(peak < 15.0, "reverb peak=%.3f", peak);
    }

    // Stereo output decorrelates the two channels.
    {
        Reverb rv;
        rv.prepare(sr);
        Sig oL, oR;
        runReverbImpulse(rv, 24000, 1.0f, 0.5f, 0.3f, 0.0f, oL, oR);
        CHECK(maxAbsDiff(oL, oR) > 0.005);
    }

    // Engine: output-stage reverb sits after Dry/Wet; 100% mix replaces the dry
    // signal with the wet tail.
    {
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 0.0); // pure dry feeding the reverb
        setPlain(e, kReverbMix, 100.0);
        setPlain(e, kReverbSize, 50.0);
        setPlain(e, kReverbDamping, 0.0);
        setPlain(e, kReverbPreDelay, 0.0);
        setPlain(e, kGateThreshold, -60.0);
        e.prepare(sr, 512);
        Sig oL, oR;
        runImpulse(e, 24000, oL, oR);
        CHECK(windowPeak(oL, 0, static_cast<int>(0.02 * sr)) < 1e-6);
        CHECK(windowPeak(oL, static_cast<int>(0.04 * sr), 9600) > 1e-4);
        CHECK(allFinite(oL));
    }
    {
        // With Reverb Mix at 0 the output stage is transparent.
        Engine e;
        setPlain(e, kCount, 4.0);
        setPlain(e, kDryWet, 0.0);
        setPlain(e, kReverbMix, 0.0);
        setPlain(e, kGateThreshold, -60.0);
        setPlain(e, kOutputLevel, 0.0);
        e.prepare(sr, 512);
        Sig inL = makeNoise(4096, 611, 0.7f);
        Sig inR = makeNoise(4096, 612, 0.7f);
        Sig oL, oR;
        processBlocks(e, inL, inR, oL, oR, 512);
        CHECK(maxAbsDiff(inL, oL) == 0.0);
        CHECK(maxAbsDiff(inR, oR) == 0.0);
    }
}

// ============================================================================
// VU meter and output gain
// ============================================================================
void testVuAndOutput() {
    std::printf("[test] VU meter and output fader\n");
    const double sr = 48000.0;
    // A 1 kHz sine at -18 dBFS RMS: RMS = 10^(-18/20) = 0.12589, peak = 0.17802.
    const double amp = std::sqrt(2.0) * std::pow(10.0, -18.0 / 20.0);

    auto makeCalEngine = [&]() {
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 0.0);
        setPlain(e, kReverbMix, 0.0);
        setPlain(e, kGateThreshold, -60.0);
        setPlain(e, kOutputLevel, 0.0);
        e.prepare(sr, 512);
        return e;
    };

    // Ballistics coefficient matches tau = 45 ms.
    {
        Engine e = makeCalEngine();
        const double expected = 1.0 - std::exp(-1.0 / (0.045 * sr));
        CHECK_CLOSE(e.debugVuCoefficient(), expected, 1e-9);
    }

    // 300 ms rise is ~99% of final; calibrated 0 VU at -18 dBFS.
    {
        Engine e = makeCalEngine();
        Sig in = makeSine(static_cast<size_t>(0.9 * sr), 1000.0, amp, sr);
        Sig oL, oR;
        processBlocks(e, in, in, oL, oR, 512);
        CHECK_MSG(e.vuLeft() > -0.5f && e.vuLeft() < 0.3f, "vuL(final)=%.3f", e.vuLeft());
        CHECK_MSG(e.vuRight() > -0.5f && e.vuRight() < 0.3f, "vuR(final)=%.3f", e.vuRight());
        CHECK_CLOSE(e.vuLeft(), e.vuRight(), 0.05);

        // After 300 ms the reading is within ~0.5 VU of the steady value.
        Engine e2 = makeCalEngine();
        Sig shortIn = makeSine(static_cast<size_t>(0.3 * sr), 1000.0, amp, sr);
        processBlocks(e2, shortIn, shortIn, oL, oR, 512);
        CHECK_MSG(e2.vuLeft() > -0.65f && e2.vuLeft() < 0.1f, "vuL(300ms)=%.3f",
                  e2.vuLeft());

        // 0.1 s is still climbing (not instant).
        Engine e3 = makeCalEngine();
        Sig tinyIn = makeSine(static_cast<size_t>(0.1 * sr), 1000.0, amp, sr);
        processBlocks(e3, tinyIn, tinyIn, oL, oR, 512);
        CHECK_MSG(e3.vuLeft() < -1.0f, "vuL(100ms)=%.3f", e3.vuLeft());
    }

    // Post-fader: the meter follows the output fader.
    {
        Engine e = makeCalEngine();
        setPlain(e, kOutputLevel, -6.0);
        Sig in = makeSine(static_cast<size_t>(0.9 * sr), 1000.0, amp, sr);
        Sig oL, oR;
        processBlocks(e, in, in, oL, oR, 512);
        CHECK_MSG(std::abs(e.vuLeft() + 6.0f) < 0.25f, "vuL(-6dB)=%.3f", e.vuLeft());
        // Actual sample gain matches -6 dB.
        const double outRms = windowRms(oL, 24000, 43200);
        const double inRms = amp / std::sqrt(2.0);
        CHECK_CLOSE(20.0 * std::log10(outRms / inRms), -6.0, 0.1);
    }

    // Output gain range and mute at -60 dB.
    for (double db : {-60.0, -12.0, 0.0, 6.0, 12.0}) {
        Engine e = makeCalEngine();
        setPlain(e, kOutputLevel, db);
        processZeros(e, 12000); // let the output gain smoother settle
        Sig in = makeSine(4096, 1000.0, 0.25, sr);
        Sig oL, oR;
        processBlocks(e, in, in, oL, oR, 512);
        if (db <= -59.95) {
            CHECK(windowPeak(oL, 0, 4096) < 1e-4);
        } else {
            const double gain = std::pow(10.0, db / 20.0);
            const double expectPeak = 0.25 * gain;
            const double peak = windowPeak(oL, 1000, 4000);
            CHECK_CLOSE(peak / expectPeak, 1.0, 0.02);
        }
    }

    // L/R independence.
    {
        Engine e = makeCalEngine();
        Sig in = makeSine(static_cast<size_t>(0.9 * sr), 1000.0, amp, sr);
        Sig zero(in.size(), 0.0f);
        Sig oL, oR;
        processBlocks(e, in, zero, oL, oR, 512);
        CHECK_MSG(std::abs(e.vuLeft()) < 0.3f, "vuL=%.3f", e.vuLeft());
        CHECK_MSG(e.vuRight() <= -79.0f, "vuR=%.3f", e.vuRight());
    }

    // Clip indicator: threshold, hold for ~2 s, release afterwards.
    {
        Engine e = makeCalEngine();
        Sig hot = makeSine(static_cast<size_t>(0.5 * sr), 1000.0, 1.0, sr);
        Sig oL, oR;
        processBlocks(e, hot, hot, oL, oR, 512);
        CHECK(e.clipActive());
        CHECK_CLOSE(e.vuLeft(), 9.0, 0.01); // +15 VU clamped to +9 ceiling
        processZeros(e, static_cast<int>(1.5 * sr));
        CHECK(e.clipActive()); // still inside 2 s hold
        processZeros(e, static_cast<int>(0.7 * sr));
        CHECK(!e.clipActive());

        Engine e2 = makeCalEngine();
        Sig warm = makeSine(static_cast<size_t>(0.5 * sr), 1000.0, 0.9, sr);
        processBlocks(e2, warm, warm, oL, oR, 512);
        CHECK(!e2.clipActive());

        Engine e3 = makeCalEngine();
        Sig hotR(static_cast<size_t>(0.2 * sr), 0.0f);
        Sig hotL(static_cast<size_t>(0.2 * sr), 0.0f);
        hotL[10] = 0.995f;
        processBlocks(e3, hotL, hotR, oL, oR, 512);
        CHECK(e3.clipActive());
    }
}

// ============================================================================
// Lane output meters (Freckle Sky input)
// ============================================================================
void testLaneMeters() {
    std::printf("[test] lane meters (sky levels)\n");
    const double sr = 48000.0;
    Engine e;
    setPlain(e, kCount, 4.0);
    setPlain(e, kDryWet, 100.0);
    setPlain(e, kReverbMix, 0.0);
    setPlain(e, kGateThreshold, -60.0);
    const double vol[4] = {0.0, -6.0, -12.0, -60.0};
    for (int i = 0; i < 4; ++i) {
        configureCleanLane(e, i, 5.0 + 3.0 * i, 0.0, vol[i]);
    }
    e.prepare(sr, 512);
    Sig in = makeSine(static_cast<size_t>(1.5 * sr), 1000.0, 0.5, sr);
    Sig oL, oR;
    processBlocks(e, in, in, oL, oR, 512);
    const auto m = e.laneMeters();
    CHECK_MSG(m[0] > 0.25f && m[0] < 0.42f, "m0=%.4f", m[0]);
    CHECK_CLOSE(m[1] / m[0], std::pow(10.0, -6.0 / 20.0), 0.02);
    CHECK_CLOSE(m[2] / m[0], std::pow(10.0, -12.0 / 20.0), 0.02);
    CHECK_MSG(m[3] == 0.0f, "m3=%.6f", m[3]);
    for (int i = 4; i < kNumFreckles; ++i) CHECK(m[static_cast<size_t>(i)] == 0.0f);

    // Inactive lanes report zero and clear their meters.
    setPlain(e, kCount, 2.0);
    processZeros(e, 1920);
    const auto m2 = e.laneMeters();
    for (int i = 2; i < kNumFreckles; ++i) CHECK(m2[static_cast<size_t>(i)] == 0.0f);
    CHECK(m2[0] > 0.1f);

    // dB mapping used by the sky: -54 dB floor, 0 dB full.
    const float amp = m[2];
    const float db = 20.0f * std::log10(amp);
    const float lit = std::clamp((db + 54.0f) / 54.0f, 0.0f, 1.0f);
    CHECK(lit > 0.0f && lit < 1.0f);
}

// ============================================================================
// Block size and sample-rate invariance
// ============================================================================
void configureRichEngine(Engine& e) {
    setPlain(e, kCount, 6.0);
    setPlain(e, kDryWet, 72.0);
    setPlain(e, kScatter, 65.0);
    setPlain(e, kReverbMix, 35.0);
    setPlain(e, kReverbSize, 55.0);
    setPlain(e, kReverbDamping, 40.0);
    setPlain(e, kReverbPreDelay, 20.0);
    setPlain(e, kOutputLevel, -2.0);
    for (int i = 0; i < 16; ++i) {
        setLane(e, i, kLaneTime, 17.0 + 11.0 * i);
        setLane(e, i, kLaneFeedback, 25.0 + 3.0 * i);
        setLane(e, i, kLaneVolume, -12.0 + 0.5 * i);
        setLane(e, i, kLaneCutoff, 700.0 + 350.0 * i);
        setLane(e, i, kLaneResonance, 10.0 + 3.0 * i);
        setLane(e, i, kLaneEnvAmount, -2.0 + 0.4 * i);
        setLane(e, i, kLaneAttack, 2.0 + i);
        setLane(e, i, kLaneDecay, 80.0 + 20.0 * i);
        setLane(e, i, kLaneSustain, 20.0 + 4.0 * i);
        setLane(e, i, kLaneRelease, 100.0 + 15.0 * i);
    }
}

void testBlockAndRateInvariance() {
    std::printf("[test] block-size and sample-rate invariance\n");
    // Block size must not change output (sample-accurate state machine).
    {
        const int n = 24000;
        Sig inL = makeNoise(n, 701, 0.3f);
        Sig inR = makeNoise(n, 702, 0.3f);
        auto runWithBlock = [&](int block) {
            Engine e;
            configureRichEngine(e);
            e.prepare(48000.0, 512);
            Sig oL, oR;
            processBlocks(e, inL, inR, oL, oR, block);
            return oL;
        };
        const Sig a = runWithBlock(64);
        const Sig b = runWithBlock(512);
        const Sig c = runWithBlock(37);
        CHECK(maxAbsDiff(a, b) == 0.0);
        CHECK(maxAbsDiff(a, c) == 0.0);
    }

    // Delay time in samples tracks the sample rate for the same millisecond length.
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        setPlain(e, kGateThreshold, -60.0);
        configureCleanLane(e, 0, 50.0, 0.0, 0.0);
        e.prepare(sr, 512);
        const int expected = static_cast<int>(std::lround(0.05 * sr));
        Sig oL, oR;
        runImpulse(e, expected + 2000, oL, oR);
        const int onset = firstAbove(oL, 1e-5f);
        CHECK_MSG(std::abs(onset - expected) <= 3, "sr=%.0f onset=%d expected=%d", sr, onset,
                  expected);
    }

    // VU calibration and filter response are sample-rate independent.
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        const double amp = std::sqrt(2.0) * std::pow(10.0, -18.0 / 20.0);
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 0.0);
        setPlain(e, kReverbMix, 0.0);
        setPlain(e, kGateThreshold, -60.0);
        e.prepare(sr, 512);
        Sig in = makeSine(static_cast<size_t>(0.9 * sr), 1000.0, amp, sr);
        Sig oL, oR;
        processBlocks(e, in, in, oL, oR, 512);
        CHECK_MSG(std::abs(e.vuLeft()) < 0.45f, "sr=%.0f vu=%.3f", sr, e.vuLeft());

        const double g100 = ladderGain(100.0, 1000.0, 0.0, sr);
        const double g4000 = ladderGain(4000.0, 1000.0, 0.0, sr);
        CHECK_MSG(g100 > 0.85 && g4000 < 0.03, "sr=%.0f g100=%.4f g4000=%.5f", sr, g100,
                  g4000);
    }

    // Tempo sync holds the same millisecond delay across sample rates.
    for (double sr : {44100.0, 96000.0}) {
        Engine e;
        setPlain(e, kCount, 1.0);
        setPlain(e, kDryWet, 100.0);
        setPlain(e, kReverbMix, 0.0);
        setPlain(e, kGateThreshold, -60.0);
        configureCleanLane(e, 0, 250.0, 0.0, 0.0);
        setPlain(e, kMasterSync, 1.0);
        setLane(e, 0, kLaneDivision, 8.0); // 1 beat at 120 BPM = 0.5 s
        e.setTempo(120.0);
        e.prepare(sr, 512);
        CHECK_CLOSE(e.debugBaseTimeSeconds(0), 0.5, 1e-9);
        const int expected = static_cast<int>(std::lround(0.5 * sr));
        Sig oL, oR;
        runImpulse(e, expected + 4000, oL, oR);
        const int onset = firstAbove(oL, 1e-5f);
        CHECK_MSG(std::abs(onset - expected) <= 3, "sr=%.0f onset=%d expected=%d", sr, onset,
                  expected);
    }
}

// ============================================================================
// CPU / throughput sanity
// ============================================================================
void testPerformance() {
    std::printf("[test] CPU throughput\n");
    Engine e;
    setPlain(e, kCount, 16.0);
    setPlain(e, kDryWet, 80.0);
    setPlain(e, kScatter, 100.0);
    setPlain(e, kReverbMix, 40.0);
    for (int i = 0; i < 16; ++i) {
        setLane(e, i, kLaneTime, 15.0 + 9.0 * i);
        setLane(e, i, kLaneFeedback, 70.0);
        setLane(e, i, kLaneVolume, -10.0);
        setLane(e, i, kLaneCutoff, 600.0 + 800.0 * i);
        setLane(e, i, kLaneResonance, 30.0 + 3.0 * i);
        setLane(e, i, kLaneEnvAmount, 2.0);
    }
    e.prepare(48000.0, 512);
    const int seconds = 4;
    const int n = 48000 * seconds;
    Sig inL = makeNoise(static_cast<size_t>(n), 801, 0.4f);
    Sig inR = makeNoise(static_cast<size_t>(n), 802, 0.4f);
    Sig oL, oR;
    const auto t0 = std::chrono::steady_clock::now();
    processBlocks(e, inL, inR, oL, oR, 512);
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsed =
        std::chrono::duration<double>(t1 - t0).count();
    const double realtimeFactor = static_cast<double>(seconds) / std::max(elapsed, 1e-9);
    std::printf("  processed %d s of 16-lane audio in %.3f s (%.0fx realtime)\n", seconds,
                elapsed, realtimeFactor);
    CHECK(allFinite(oL));
    CHECK_MSG(realtimeFactor > 2.5, "realtimeFactor=%.2f", realtimeFactor);

    // Worst-case memory footprint estimate at 48 kHz (4 s stereo delay per lane).
    const double laneBytes = 4.0 * 48000.0 * 2.0 * sizeof(float) * 1.5; // + interpolation pad
    std::printf("  ~%.1f MB delay memory for 16 lanes at 48 kHz (4 s max)\n",
                laneBytes * 16.0 / (1024.0 * 1024.0));
}

} // namespace

int main() {
    std::printf("Freckulator standalone engine tests\n");
    testParameters();
    testState();
    testDelayTiming();
    testCountGating();
    testFeedbackStability();
    testLadderAndAdsr();
    testGateLogic();
    testScatter();
    testPan();
    testPingPong();
    testFeedbackMacro();
    testSkyPhysics();
    testReverb();
    testVuAndOutput();
    testLaneMeters();
    testBlockAndRateInvariance();
    testPerformance();

    std::printf("\n%d checks, %d failures\n", gChecks, gFailures);
    if (gFailures == 0) std::printf("ALL TESTS PASSED\n");
    return gFailures == 0 ? 0 : 1;
}
