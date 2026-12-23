#include "parameters.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace freckulator {

namespace {

const double kDivisionBeatsTable[kNumDivisions] = {
    0.125,        // 1/32
    1.0 / 6.0,    // 1/16T
    0.25,         // 1/16
    1.0 / 3.0,    // 1/8T
    0.375,        // 1/16D
    0.5,          // 1/8
    2.0 / 3.0,    // 1/4T
    0.75,         // 1/8D
    1.0,          // 1/4
    4.0 / 3.0,    // 1/2T
    1.5,          // 1/4D
    2.0,          // 1/2
    4.0           // 1/1
};

const char* const kDivisionNames[kNumDivisions] = {
    "1/32", "1/16T", "1/16", "1/8T", "1/16D", "1/8", "1/4T",
    "1/8D", "1/4", "1/2T", "1/4D", "1/2", "1/1"
};

int clampInt(int v, int lo, int hi) {
    return std::max(lo, std::min(hi, v));
}

std::vector<ParamSpec> buildSpecs() {
    std::vector<ParamSpec> specs;
    specs.reserve(kNumParams);

    auto addGlobal = [&](int id, const char* name, const char* shortName, const char* unit,
                         double minV, double maxV, double defV, Taper taper, int steps) {
        ParamSpec s;
        s.id = id;
        s.name = name;
        s.shortName = shortName;
        s.unit = unit;
        s.minValue = minV;
        s.maxValue = maxV;
        s.defaultValue = defV;
        s.taper = taper;
        s.steps = steps;
        specs.push_back(s);
    };

    addGlobal(kCount, "Freckles Active", "Freckles", "", 1.0, 16.0, 4.0, Taper::Linear, 16);
    addGlobal(kDryWet, "Dry/Wet", "Dry/Wet", "%", 0.0, 100.0, 50.0, Taper::Linear, 0);
    addGlobal(kGateThreshold, "Filter Gate Threshold", "Gate", "dB", -60.0, 0.0, -30.0,
              Taper::Linear, 0);
    addGlobal(kScatter, "Scatter", "Scatter", "%", 0.0, 100.0, 0.0, Taper::Linear, 0);
    addGlobal(kReverbMix, "Reverb Mix", "Mix", "%", 0.0, 100.0, 25.0, Taper::Linear, 0);
    addGlobal(kReverbSize, "Reverb Size", "Size", "%", 0.0, 100.0, 55.0, Taper::Linear, 0);
    addGlobal(kReverbDamping, "Reverb Damping", "Damp", "%", 0.0, 100.0, 40.0, Taper::Linear, 0);
    addGlobal(kReverbPreDelay, "Reverb Pre-Delay", "Pre", "ms", 0.0, 200.0, 20.0,
              Taper::Linear, 0);
    addGlobal(kOutputLevel, "Output Level", "Output", "dB", -60.0, 12.0, 0.0, Taper::Linear, 0);
    addGlobal(kPingPong, "Random Ping-Pong", "Ping-Pong", "", 0.0, 1.0, 0.0, Taper::Linear, 2);
    addGlobal(kMasterSync, "Master Tempo Sync", "Sync", "", 0.0, 1.0, 0.0, Taper::Linear, 2);
    addGlobal(kDelayMacro, "Delay Macro", "Delay", "oct", -2.0, 2.0, 0.0, Taper::Linear, 0);
    addGlobal(kFeedbackMacro, "Feedback Macro", "Feedback", "x", 0.0, 2.0, 1.0,
              Taper::Linear, 0);
    addGlobal(kPingPongCross, "Ping-Pong Cross", "X frecks X", "%", 0.0, 100.0, 0.0,
              Taper::Linear, 0);

    struct LaneDef {
        LaneParam kind;
        const char* name;
        const char* shortName;
        const char* unit;
        double minV;
        double maxV;
        double defV;
        Taper taper;
        int steps;
    };

    const LaneDef laneDefs[kNumLaneParams] = {
        {kLaneTime, "Length", "Length", "ms", 1.0, 2000.0, 250.0, Taper::Logarithmic, 0},
        {kLaneDivision, "Sync Division", "Division", "", 0.0, static_cast<double>(kNumDivisions - 1),
         7.0, Taper::Linear, kNumDivisions},
        {kLaneFeedback, "Feedback", "Feedback", "%", 0.0, 95.0, 45.0, Taper::Linear, 0},
        {kLaneVolume, "Volume", "Volume", "dB", -60.0, 6.0, -10.0, Taper::Linear, 0},
        {kLaneCutoff, "Filter Cutoff", "Cutoff", "Hz", 20.0, 20000.0, 6500.0, Taper::Logarithmic, 0},
        {kLaneResonance, "Filter Resonance", "Reso", "%", 0.0, 100.0, 15.0, Taper::Linear, 0},
        {kLaneEnvAmount, "Filter Env Amount", "Env Amt", "oct", -8.0, 8.0, 2.0, Taper::Linear, 0},
        {kLaneAttack, "Filter Attack", "Attack", "ms", 1.0, 10000.0, 5.0, Taper::Logarithmic, 0},
        {kLaneDecay, "Filter Decay", "Decay", "ms", 1.0, 10000.0, 300.0, Taper::Logarithmic, 0},
        {kLaneSustain, "Filter Sustain", "Sustain", "%", 0.0, 100.0, 40.0, Taper::Linear, 0},
        {kLaneRelease, "Filter Release", "Release", "ms", 1.0, 10000.0, 500.0, Taper::Logarithmic, 0},
        {kLanePan, "Pan", "Pan", "", -100.0, 100.0, 0.0, Taper::Linear, 0}
    };

    for (int lane = 0; lane < kNumFreckles; ++lane) {
        for (const auto& def : laneDefs) {
            ParamSpec s;
            s.id = laneParamId(lane, def.kind);
            const std::string prefix = "Freckle " + std::to_string(lane + 1) + " ";
            s.name = prefix + def.name;
            s.shortName = "F" + std::to_string(lane + 1) + " " + def.shortName;
            s.unit = def.unit;
            s.minValue = def.minV;
            s.maxValue = def.maxV;
            s.defaultValue = def.defV;
            s.taper = def.taper;
            s.steps = def.steps;
            s.lane = lane;
            s.laneKind = def.kind;
            specs.push_back(s);
        }
    }

    // Per-lane default lengths form a 16-tap rhythmic ladder at 120 BPM:
    // 125 ms, 250 ms, 375 ms ... 2000 ms. The first four are active by default.
    for (int lane = 0; lane < kNumFreckles; ++lane) {
        specs[laneParamId(lane, kLaneTime)].defaultValue = 125.0 * static_cast<double>(lane + 1);
    }

    return specs;
}

std::string trim(const std::string& s) {
    size_t a = 0;
    size_t b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string formatNumber(double value, int decimals) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", decimals, value);
    return std::string(buf);
}

} // namespace

const std::vector<ParamSpec>& paramSpecs() {
    static const std::vector<ParamSpec> specs = buildSpecs();
    return specs;
}

const ParamSpec& paramSpec(int id) {
    static const ParamSpec invalid{};
    const auto& specs = paramSpecs();
    if (id < 0 || id >= static_cast<int>(specs.size())) return invalid;
    return specs[static_cast<size_t>(id)];
}

std::string paramName(int id) {
    return paramSpec(id).name;
}

std::string paramShortName(int id) {
    return paramSpec(id).shortName;
}

double normalizedToPlain(int id, double normalized) {
    const auto& spec = paramSpec(id);
    if (spec.name.empty()) return 0.0;
    normalized = std::clamp(normalized, 0.0, 1.0);
    if (spec.steps > 1) {
        const double index = std::round(normalized * static_cast<double>(spec.steps - 1));
        return spec.minValue + (spec.maxValue - spec.minValue) * index /
                                   static_cast<double>(spec.steps - 1);
    }
    if (spec.taper == Taper::Logarithmic) {
        return spec.minValue * std::pow(spec.maxValue / spec.minValue, normalized);
    }
    return spec.minValue + normalized * (spec.maxValue - spec.minValue);
}

double plainToNormalized(int id, double plain) {
    const auto& spec = paramSpec(id);
    if (spec.name.empty()) return 0.0;
    plain = std::clamp(plain, spec.minValue, spec.maxValue);
    if (spec.steps > 1) {
        const double index = std::round((plain - spec.minValue) * (spec.steps - 1) /
                                        (spec.maxValue - spec.minValue));
        return std::clamp(index / static_cast<double>(spec.steps - 1), 0.0, 1.0);
    }
    if (spec.taper == Taper::Logarithmic) {
        return std::clamp(std::log(plain / spec.minValue) /
                              std::log(spec.maxValue / spec.minValue),
                          0.0, 1.0);
    }
    return std::clamp((plain - spec.minValue) / (spec.maxValue - spec.minValue), 0.0, 1.0);
}

NormalizedParams defaultNormalizedParams() {
    NormalizedParams params{};
    const auto& specs = paramSpecs();
    for (int i = 0; i < kNumParams; ++i) {
        params[static_cast<size_t>(i)] =
            plainToNormalized(i, specs[static_cast<size_t>(i)].defaultValue);
    }
    return params;
}

std::string divisionName(int index) {
    return kDivisionNames[clampInt(index, 0, kNumDivisions - 1)];
}

double divisionBeats(int index) {
    return kDivisionBeatsTable[clampInt(index, 0, kNumDivisions - 1)];
}

int effectiveDivision(int division, double delayMacroOctaves) {
    // Two table steps per octave keeps the musical grid while giving the macro
    // a useful sweep across the division table.
    const int shift = clampInt(static_cast<int>(std::lround(delayMacroOctaves * 2.0)), -6, 6);
    return clampInt(division + shift, 0, kNumDivisions - 1);
}

std::string formatParamValue(int id, double plainValue) {
    const auto& spec = paramSpec(id);
    if (spec.name.empty()) return {};

    if (id == kCount) {
        return std::to_string(clampInt(static_cast<int>(std::lround(plainValue)), 1, kNumFreckles));
    }
    if (id == kGateThreshold) {
        if (plainValue <= -59.95) return "Off";
        return formatNumber(plainValue, 1) + " dB";
    }
    if (id == kScatter) {
        if (plainValue <= 0.05) return "Off";
        return formatNumber(plainValue, 0) + "%";
    }
    if (id == kPingPong || id == kMasterSync) {
        return plainValue >= 0.5 ? "On" : "Off";
    }
    if (id == kDelayMacro) {
        return formatNumber(std::pow(2.0, plainValue), 2) + "x";
    }
    if (id == kFeedbackMacro) {
        return formatNumber(plainValue, 2) + "x";
    }
    if (id == kOutputLevel || (spec.lane >= 0 && spec.laneKind == kLaneVolume)) {
        if (plainValue <= -59.95) return "-inf dB";
        return formatNumber(plainValue, 1) + " dB";
    }
    if (spec.lane >= 0) {
        switch (spec.laneKind) {
            case kLaneDivision:
                return divisionName(static_cast<int>(std::lround(plainValue)));
            case kLanePan: {
                const int v = clampInt(static_cast<int>(std::lround(plainValue)), -100, 100);
                if (v == 0) return "C";
                return std::string(v < 0 ? "L " : "R ") + std::to_string(std::abs(v));
            }
            case kLaneTime: {
                if (plainValue < 10.0) return formatNumber(plainValue, 1) + " ms";
                return formatNumber(plainValue, 0) + " ms";
            }
            case kLaneCutoff: {
                if (plainValue >= 1000.0) return formatNumber(plainValue / 1000.0, 2) + " kHz";
                return formatNumber(plainValue, 0) + " Hz";
            }
            case kLaneEnvAmount: {
                const std::string num = formatNumber(plainValue, 1);
                return (plainValue >= 0.0 ? "+" : "") + num + " oct";
            }
            case kLaneAttack:
            case kLaneDecay:
            case kLaneRelease: {
                if (plainValue >= 1000.0) return formatNumber(plainValue / 1000.0, 2) + " s";
                return formatNumber(plainValue, 0) + " ms";
            }
            default:
                break;
        }
    }
    if (spec.unit == "%") return formatNumber(plainValue, 0) + "%";
    if (spec.unit == "ms") {
        if (plainValue >= 1000.0) return formatNumber(plainValue / 1000.0, 2) + " s";
        return formatNumber(plainValue, 1) + " ms";
    }
    if (spec.unit == "dB") return formatNumber(plainValue, 1) + " dB";
    if (spec.unit == "Hz") return formatNumber(plainValue, 0) + " Hz";
    return formatNumber(plainValue, 2) + (spec.unit.empty() ? "" : " " + spec.unit);
}

double parseParamValue(int id, const std::string& raw, bool& ok) {
    ok = false;
    const auto& spec = paramSpec(id);
    if (spec.name.empty()) return 0.0;
    if (spec.steps > 1) {
        const std::string s = lower(trim(raw));
        if (id == kCount) {
            const int v = std::atoi(s.c_str());
            if (v >= 1 && v <= kNumFreckles) {
                ok = true;
                return static_cast<double>(v);
            }
            return 0.0;
        }
        if (id == kPingPong || id == kMasterSync) {
            if (s == "on" || s == "1" || s == "true" || s == "yes") {
                ok = true;
                return 1.0;
            }
            if (s == "off" || s == "0" || s == "false" || s == "no") {
                ok = true;
                return 0.0;
            }
            return 0.0;
        }
        if (spec.lane >= 0 && spec.laneKind == kLaneDivision) {
            for (int i = 0; i < kNumDivisions; ++i) {
                if (s == lower(kDivisionNames[i])) {
                    ok = true;
                    return static_cast<double>(i);
                }
            }
            return 0.0;
        }
    }

    const std::string s = lower(trim(raw));
    if (spec.lane >= 0 && spec.laneKind == kLanePan) {
        if (s == "c" || s == "center" || s == "centre") {
            ok = true;
            return 0.0;
        }
        double sign = 1.0;
        std::string t = s;
        if (!t.empty() && (t[0] == 'l' || t[0] == 'r')) {
            sign = t[0] == 'l' ? -1.0 : 1.0;
            t = trim(t.substr(1));
        }
        char* end = nullptr;
        const double v = std::strtod(t.c_str(), &end);
        if (end != t.c_str()) {
            ok = true;
            return std::clamp(sign * v, -100.0, 100.0);
        }
        return 0.0;
    }
    if (spec.lane >= 0 && spec.laneKind == kLaneDivision) {
        for (int i = 0; i < kNumDivisions; ++i) {
            if (s == lower(kDivisionNames[i])) {
                ok = true;
                return static_cast<double>(i);
            }
        }
    }
    if ((id == kGateThreshold || id == kScatter || id == kOutputLevel ||
         (spec.lane >= 0 && spec.laneKind == kLaneVolume)) &&
        (s == "off" || s == "-inf" || s == "-infinity")) {
        ok = true;
        return spec.minValue;
    }

    char* end = nullptr;
    double value = std::strtod(s.c_str(), &end);
    if (end == s.c_str()) return 0.0;
    const std::string suffix = lower(trim(std::string(end)));
    if (suffix == "khz") value *= 1000.0;
    else if (suffix == "k") value *= 1000.0;
    else if (suffix == "s" || suffix == "sec") value *= 1000.0;
    else if (suffix == "%" || suffix == "percent") { /* already plain percent */ }
    value = std::clamp(value, spec.minValue, spec.maxValue);
    ok = true;
    return value;
}

} // namespace freckulator
