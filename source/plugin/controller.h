#pragma once

#include "parameters.h"
#include "plugin/meter_protocol.h"

#include "public.sdk/source/vst/vsteditcontroller.h"

#include <array>
#include <atomic>

namespace Steinberg {
namespace Vst {

class FreckulatorController : public EditControllerEx1 {
public:
    static FUnknown* createInstance(void* /*context*/) {
        return static_cast<IEditController*>(new FreckulatorController());
    }

    FreckulatorController();

    tresult PLUGIN_API initialize(FUnknown* context) SMTG_OVERRIDE;
    tresult PLUGIN_API terminate() SMTG_OVERRIDE;

    tresult PLUGIN_API setComponentState(IBStream* state) SMTG_OVERRIDE;
    tresult PLUGIN_API setState(IBStream* state) SMTG_OVERRIDE;
    tresult PLUGIN_API getState(IBStream* state) SMTG_OVERRIDE;

    tresult PLUGIN_API getParamStringByValue(ParamID tag, ParamValue valueNormalized,
                                             String128 string) SMTG_OVERRIDE;
    tresult PLUGIN_API getParamValueByString(ParamID tag, TChar* string,
                                             ParamValue& valueNormalized) SMTG_OVERRIDE;

    IPlugView* PLUGIN_API createView(FIDString name) SMTG_OVERRIDE;

    tresult PLUGIN_API notify(IMessage* message) SMTG_OVERRIDE;

    // Lock-free meter snapshot for the editor (filled from the processor's
    // IMessage stream at roughly 30 Hz).
    float laneMeter(int lane) const {
        if (lane < 0 || lane >= freckulator::kNumFreckles) return 0.0f;
        return laneMeter_[static_cast<size_t>(lane)].load(std::memory_order_relaxed);
    }
    float laneSide(int lane) const {
        if (lane < 0 || lane >= freckulator::kNumFreckles) return 0.0f;
        return laneSide_[static_cast<size_t>(lane)].load(std::memory_order_relaxed);
    }
    float meterVuL() const { return vuL_.load(std::memory_order_relaxed); }
    float meterVuR() const { return vuR_.load(std::memory_order_relaxed); }
    float meterTempo() const { return tempo_.load(std::memory_order_relaxed); }
    bool meterClip() const { return clip_.load(std::memory_order_relaxed) != 0; }
    bool meterAudioGate() const { return audioGate_.load(std::memory_order_relaxed) != 0; }
    bool meterMidiGate() const { return midiGate_.load(std::memory_order_relaxed) != 0; }

    OBJ_METHODS(FreckulatorController, EditControllerEx1)
    DEFINE_INTERFACES
    END_DEFINE_INTERFACES(EditControllerEx1)
    DELEGATE_REFCOUNT(EditControllerEx1)

private:
    freckulator::NormalizedParams currentNormalized();

    std::array<std::atomic<float>, freckulator::kNumFreckles> laneMeter_;
    std::array<std::atomic<float>, freckulator::kNumFreckles> laneSide_;
    std::atomic<float> vuL_{-80.0f};
    std::atomic<float> vuR_{-80.0f};
    std::atomic<float> tempo_{120.0f};
    std::atomic<uint32_t> clip_{0};
    std::atomic<uint32_t> audioGate_{0};
    std::atomic<uint32_t> midiGate_{0};
};

} // namespace Vst
} // namespace Steinberg
