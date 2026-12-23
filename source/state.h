#pragma once

#include "parameters.h"

#include "pluginterfaces/base/ibstream.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace freckulator {

constexpr uint32_t kStateMagic = 0x46524543u; // 'FREC'
constexpr uint32_t kStateVersion = 2u;
constexpr uint32_t kLegacyStateVersion = 1u;
constexpr size_t kStateHeaderBytes = 16;

// Version 1 layout: 9 global parameters followed by 16 lane blocks of 12.
constexpr int kLegacyNumParams = 201;
constexpr int kLegacyGlobalParams = 9;
constexpr int kLegacyLaneParams = 12;
constexpr int kLegacyLaneSync = 1;

constexpr size_t kStatePayloadBytes = static_cast<size_t>(kNumParams) * sizeof(double);
constexpr size_t kStateBytes = kStateHeaderBytes + kStatePayloadBytes;
constexpr size_t kLegacyStateBytes =
    kStateHeaderBytes + static_cast<size_t>(kLegacyNumParams) * sizeof(double);

// Binary layout: 16-byte header (magic, version, param count, reserved) followed
// by little-endian IEEE-754 doubles holding normalized values.

// Maps a version 1 payload onto the current parameter layout. The old nine
// globals keep their indices, lane values are matched by kind, Pan defaults to
// center and Master Sync turns on when any lane was tempo-synced.
inline NormalizedParams migrateLegacyParams(const double* legacy) {
    NormalizedParams out = defaultNormalizedParams();
    for (int g = 0; g < kLegacyGlobalParams; ++g) {
        out[static_cast<size_t>(g)] = std::clamp(legacy[g], 0.0, 1.0);
    }

    bool anySync = false;
    for (int lane = 0; lane < kNumFreckles; ++lane) {
        const double sync =
            legacy[kLegacyGlobalParams + lane * kLegacyLaneParams + kLegacyLaneSync];
        if (sync >= 0.5) anySync = true;
    }
    out[static_cast<size_t>(kMasterSync)] =
        plainToNormalized(kMasterSync, anySync ? 1.0 : 0.0);

    static const int legacyToNew[kLegacyLaneParams] = {
        kLaneTime,      -1,             kLaneDivision, kLaneFeedback,
        kLaneVolume,    kLaneCutoff,    kLaneResonance, kLaneEnvAmount,
        kLaneAttack,    kLaneDecay,     kLaneSustain,  kLaneRelease};
    for (int lane = 0; lane < kNumFreckles; ++lane) {
        const double* src = legacy + kLegacyGlobalParams + lane * kLegacyLaneParams;
        for (int k = 0; k < kLegacyLaneParams; ++k) {
            if (legacyToNew[k] < 0) continue;
            out[static_cast<size_t>(laneParamId(lane, legacyToNew[k]))] =
                std::clamp(src[k], 0.0, 1.0);
        }
        out[static_cast<size_t>(laneParamId(lane, kLanePan))] =
            plainToNormalized(laneParamId(lane, kLanePan), 0.0);
    }
    return out;
}

inline std::vector<uint8_t> serializeState(const NormalizedParams& params) {
    std::vector<uint8_t> bytes(kStateBytes, 0);
    const uint32_t header[4] = {kStateMagic, kStateVersion,
                                static_cast<uint32_t>(kNumParams), 0u};
    std::memcpy(bytes.data(), header, sizeof(header));
    for (int i = 0; i < kNumParams; ++i) {
        const double v = std::clamp(params[static_cast<size_t>(i)], 0.0, 1.0);
        std::memcpy(bytes.data() + kStateHeaderBytes + static_cast<size_t>(i) * sizeof(double),
                    &v, sizeof(double));
    }
    return bytes;
}

inline bool deserializeState(const uint8_t* data, size_t size, NormalizedParams& params) {
    if (!data || size < kStateHeaderBytes) return false;
    uint32_t header[4] = {};
    std::memcpy(header, data, sizeof(header));
    if (header[0] != kStateMagic) return false;

    if (header[1] == kLegacyStateVersion && header[2] == kLegacyNumParams) {
        if (size < kLegacyStateBytes) return false;
        double legacy[kLegacyNumParams] = {};
        std::memcpy(legacy, data + kStateHeaderBytes, sizeof(legacy));
        for (double& v : legacy) {
            if (!std::isfinite(v)) v = 0.0;
            v = std::clamp(v, 0.0, 1.0);
        }
        params = migrateLegacyParams(legacy);
        return true;
    }

    if (header[1] != kStateVersion || header[2] != static_cast<uint32_t>(kNumParams)) {
        return false;
    }
    if (size < kStateBytes) return false;
    NormalizedParams loaded{};
    for (int i = 0; i < kNumParams; ++i) {
        double v = 0.0;
        std::memcpy(&v, data + kStateHeaderBytes + static_cast<size_t>(i) * sizeof(double),
                    sizeof(double));
        if (!std::isfinite(v)) v = 0.0;
        loaded[static_cast<size_t>(i)] = std::clamp(v, 0.0, 1.0);
    }
    params = loaded;
    return true;
}

inline bool writeState(Steinberg::IBStream* stream, const NormalizedParams& params) {
    if (!stream) return false;
    std::vector<uint8_t> bytes = serializeState(params);
    Steinberg::int32 written = 0;
    if (stream->write(bytes.data(), static_cast<Steinberg::int32>(bytes.size()), &written) !=
            Steinberg::kResultOk ||
        written != static_cast<Steinberg::int32>(bytes.size())) {
        return false;
    }
    return true;
}

inline bool readState(Steinberg::IBStream* stream, NormalizedParams& params) {
    if (!stream) return false;
    uint32_t header[4] = {};
    Steinberg::int32 readBytes = 0;
    if (stream->read(header, static_cast<Steinberg::int32>(sizeof(header)), &readBytes) !=
            Steinberg::kResultOk ||
        readBytes != static_cast<Steinberg::int32>(sizeof(header))) {
        return false;
    }
    if (header[0] != kStateMagic) return false;

    if (header[1] == kLegacyStateVersion && header[2] == kLegacyNumParams) {
        double legacy[kLegacyNumParams] = {};
        if (stream->read(legacy, static_cast<Steinberg::int32>(sizeof(legacy)), &readBytes) !=
                Steinberg::kResultOk ||
            readBytes != static_cast<Steinberg::int32>(sizeof(legacy))) {
            return false;
        }
        for (double& v : legacy) {
            if (!std::isfinite(v)) v = 0.0;
            v = std::clamp(v, 0.0, 1.0);
        }
        params = migrateLegacyParams(legacy);
        return true;
    }

    if (header[1] != kStateVersion || header[2] != static_cast<uint32_t>(kNumParams)) {
        return false;
    }
    NormalizedParams loaded{};
    for (int i = 0; i < kNumParams; ++i) {
        double v = 0.0;
        if (stream->read(&v, static_cast<Steinberg::int32>(sizeof(v)), &readBytes) !=
                Steinberg::kResultOk ||
            readBytes != static_cast<Steinberg::int32>(sizeof(v))) {
            return false;
        }
        if (!std::isfinite(v)) v = 0.0;
        loaded[static_cast<size_t>(i)] = std::clamp(v, 0.0, 1.0);
    }
    params = loaded;
    return true;
}

} // namespace freckulator
