#include "plugin/controller.h"

#include "editor.h"
#include "plugin/pluginids.h"
#include "state.h"

#include "pluginterfaces/base/ustring.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace Steinberg {
namespace Vst {

using namespace freckulator;

namespace {

constexpr UnitID kUnitGlobal = 1;
constexpr UnitID kUnitFreckleBase = 2;

std::string unitTextFor(const ParamSpec& spec) {
    if (spec.lane >= 0 && spec.laneKind == kLaneDivision) return "";
    if (spec.lane >= 0 && spec.laneKind == kLanePan) return "";
    if (spec.id == kCount) return "";
    if (spec.id == kPingPong || spec.id == kMasterSync) return "";
    if (spec.id == kDelayMacro || spec.id == kFeedbackMacro) return "";
    if (spec.unit == "%") return "%";
    return spec.unit;
}

} // namespace

FreckulatorController::FreckulatorController() {
    for (auto& a : laneMeter_) a.store(0.0f, std::memory_order_relaxed);
    for (auto& a : laneSide_) a.store(0.0f, std::memory_order_relaxed);
}

tresult PLUGIN_API FreckulatorController::initialize(FUnknown* context) {
    tresult result = EditControllerEx1::initialize(context);
    if (result != kResultTrue) return result;

    UnitInfo root{};
    root.id = kRootUnitId;
    root.parentUnitId = kNoParentUnitId;
    UString(root.name, USTRINGSIZE(root.name)).assign(USTRING("Freckulator"));
    addUnit(new Unit(root));

    {
        UnitInfo info{};
        info.id = kUnitGlobal;
        info.parentUnitId = kRootUnitId;
        UString(info.name, USTRINGSIZE(info.name)).assign(USTRING("Global"));
        addUnit(new Unit(info));
    }
    for (int lane = 0; lane < kNumFreckles; ++lane) {
        UnitInfo info{};
        info.id = static_cast<UnitID>(kUnitFreckleBase + lane);
        info.parentUnitId = kRootUnitId;
        std::string unitName = "Freckle " + std::to_string(lane + 1);
        UString(info.name, USTRINGSIZE(info.name)).assign(USTRING(unitName.c_str()));
        addUnit(new Unit(info));
    }

    for (ParamID id = 0; id < kNumParams; ++id) {
        const auto& spec = paramSpec(static_cast<int>(id));
        auto* param = new Parameter();
        ParameterInfo& info = param->getInfo();
        UString(info.title, USTRINGSIZE(info.title)).assign(USTRING(spec.name.c_str()));
        UString(info.shortTitle, USTRINGSIZE(info.shortTitle))
            .assign(USTRING(spec.shortName.c_str()));
        const std::string unitText = unitTextFor(spec);
        UString(info.units, USTRINGSIZE(info.units)).assign(USTRING(unitText.c_str()));
        info.id = id;
        info.unitId = spec.lane < 0
                          ? kUnitGlobal
                          : static_cast<UnitID>(kUnitFreckleBase + spec.lane);
        info.flags = ParameterInfo::kCanAutomate;
        info.defaultNormalizedValue =
            plainToNormalized(static_cast<int>(id), spec.defaultValue);
        info.stepCount = spec.steps > 1 ? spec.steps - 1 : kStepCountContinuous;
        param->setNormalized(info.defaultNormalizedValue);
        parameters.addParameter(param);
    }

    return kResultTrue;
}

tresult PLUGIN_API FreckulatorController::terminate() {
    return EditControllerEx1::terminate();
}

NormalizedParams FreckulatorController::currentNormalized() {
    NormalizedParams out{};
    for (ParamID id = 0; id < kNumParams; ++id) {
        out[static_cast<size_t>(id)] = getParamNormalized(id);
    }
    return out;
}

tresult PLUGIN_API FreckulatorController::setComponentState(IBStream* state) {
    NormalizedParams loaded{};
    if (!readState(state, loaded)) return kResultFalse;
    for (ParamID id = 0; id < kNumParams; ++id) {
        setParamNormalized(id, loaded[static_cast<size_t>(id)]);
    }
    return kResultOk;
}

tresult PLUGIN_API FreckulatorController::getState(IBStream* state) {
    return writeState(state, currentNormalized()) ? kResultOk : kResultFalse;
}

tresult PLUGIN_API FreckulatorController::setState(IBStream* state) {
    NormalizedParams loaded{};
    if (!readState(state, loaded)) return kResultFalse;
    for (ParamID id = 0; id < kNumParams; ++id) {
        setParamNormalized(id, loaded[static_cast<size_t>(id)]);
    }
    return kResultOk;
}

tresult PLUGIN_API FreckulatorController::getParamStringByValue(ParamID tag,
                                                                 ParamValue valueNormalized,
                                                                 String128 string) {
    if (tag < 0 || tag >= kNumParams) return kInvalidArgument;
    const double plain =
        normalizedToPlain(static_cast<int>(tag), static_cast<double>(valueNormalized));
    const std::string text = formatParamValue(static_cast<int>(tag), plain);
    UString(string, 128).fromAscii(text.c_str());
    return kResultTrue;
}

tresult PLUGIN_API FreckulatorController::getParamValueByString(ParamID tag, TChar* string,
                                                                 ParamValue& valueNormalized) {
    if (tag < 0 || tag >= kNumParams) return kInvalidArgument;
    UString wrapper(string, -1);
    char ascii[128] = {};
    wrapper.toAscii(ascii, static_cast<int32>(sizeof(ascii)));
    bool ok = false;
    const double plain =
        parseParamValue(static_cast<int>(tag), std::string(ascii), ok);
    if (!ok) return kResultFalse;
    valueNormalized = plainToNormalized(static_cast<int>(tag), plain);
    return kResultTrue;
}

IPlugView* PLUGIN_API FreckulatorController::createView(FIDString name) {
    if (name && std::strcmp(name, ViewType::kEditor) == 0) {
        return new FreckulatorEditor(this);
    }
    return nullptr;
}

tresult PLUGIN_API FreckulatorController::notify(IMessage* message) {
    if (message) {
        const char* id = message->getMessageID();
        if (id && std::strcmp(id, kMeterMessageId) == 0) {
            if (auto* attrs = message->getAttributes()) {
                const void* data = nullptr;
                uint32 size = 0;
                if (attrs->getBinary(kMeterAttributeId, data, size) == kResultOk &&
                    data && size == sizeof(MeterPayload)) {
                    MeterPayload payload{};
                    std::memcpy(&payload, data, sizeof(payload));
                    for (int i = 0; i < kNumFreckles; ++i) {
                        const float v = std::isfinite(payload.lane[i])
                                            ? std::clamp(payload.lane[i], 0.0f, 8.0f)
                                            : 0.0f;
                        laneMeter_[static_cast<size_t>(i)].store(v,
                                                                 std::memory_order_relaxed);
                        const float side = std::isfinite(payload.laneSide[i])
                                               ? std::clamp(payload.laneSide[i], -1.0f, 1.0f)
                                               : 0.0f;
                        laneSide_[static_cast<size_t>(i)].store(side,
                                                               std::memory_order_relaxed);
                    }
                    vuL_.store(payload.vuL, std::memory_order_relaxed);
                    vuR_.store(payload.vuR, std::memory_order_relaxed);
                    tempo_.store(payload.tempo, std::memory_order_relaxed);
                    clip_.store(payload.clip, std::memory_order_relaxed);
                    audioGate_.store(payload.audioGate, std::memory_order_relaxed);
                    midiGate_.store(payload.midiGate, std::memory_order_relaxed);
                }
            }
            return kResultOk;
        }
    }
    return EditControllerEx1::notify(message);
}

} // namespace Vst
} // namespace Steinberg
