#pragma once

#include <array>
#include <string>
#include <vector>

namespace freckulator {

constexpr int kNumFreckles = 16;

// Global parameter IDs. The first nine keep their original order so legacy
// state files can be migrated by index.
enum GlobalParam : int {
    kCount = 0,
    kDryWet,
    kGateThreshold,
    kScatter,
    kReverbMix,
    kReverbSize,
    kReverbDamping,
    kReverbPreDelay,
    kOutputLevel,
    kPingPong,
    kMasterSync,
    kDelayMacro,
    kFeedbackMacro,
    kPingPongCross,
    kNumGlobalParams
};

// Per-Freckle parameter kinds
enum LaneParam : int {
    kLaneTime = 0,
    kLaneDivision,
    kLaneFeedback,
    kLaneVolume,
    kLaneCutoff,
    kLaneResonance,
    kLaneEnvAmount,
    kLaneAttack,
    kLaneDecay,
    kLaneSustain,
    kLaneRelease,
    kLanePan,
    kNumLaneParams
};

constexpr int kLaneParamBase = kNumGlobalParams;
constexpr int kNumParams = kNumGlobalParams + kNumFreckles * kNumLaneParams;

inline constexpr int laneParamId(int lane, int kind) {
    return kLaneParamBase + lane * kNumLaneParams + kind;
}

enum class Taper {
    Linear,
    Logarithmic
};

struct ParamSpec {
    int id = 0;
    std::string name;
    std::string shortName;
    std::string unit;
    double minValue = 0.0;
    double maxValue = 1.0;
    double defaultValue = 0.0;
    Taper taper = Taper::Linear;
    int steps = 0; // 0 = continuous, otherwise number of discrete values
    int lane = -1; // -1 for global parameters
    int laneKind = -1;
};

using NormalizedParams = std::array<double, kNumParams>;

const std::vector<ParamSpec>& paramSpecs();
const ParamSpec& paramSpec(int id);
std::string paramName(int id);
std::string paramShortName(int id);

double normalizedToPlain(int id, double normalized);
double plainToNormalized(int id, double plain);
NormalizedParams defaultNormalizedParams();

std::string divisionName(int index);
double divisionBeats(int index);
// Division index after the global delay macro shifts it (sync mode).
int effectiveDivision(int division, double delayMacroOctaves);
std::string formatParamValue(int id, double plainValue);
double parseParamValue(int id, const std::string& text, bool& ok);

constexpr int kNumDivisions = 13;

} // namespace freckulator
