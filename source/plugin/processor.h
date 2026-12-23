#pragma once

#include "parameters.h"
#include "pluginids.h"
#include "meter_protocol.h"
#include "state.h"
#include "dsp/engine.h"

#include "public.sdk/source/vst/vstaudioeffect.h"

#include <array>
#include <atomic>
#include <vector>

namespace Steinberg {
namespace Vst {

class FreckulatorProcessor : public AudioEffect {
public:
    static FUnknown* createInstance(void* /*context*/) {
        return static_cast<IAudioProcessor*>(new FreckulatorProcessor());
    }

    FreckulatorProcessor();

    tresult PLUGIN_API initialize(FUnknown* context) SMTG_OVERRIDE;
    tresult PLUGIN_API terminate() SMTG_OVERRIDE;
    tresult PLUGIN_API getControllerClassId(TUID classId) SMTG_OVERRIDE;
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                          SpeakerArrangement* outputs, int32 numOuts) SMTG_OVERRIDE;
    tresult PLUGIN_API canProcessSampleSize(int32 symbolicSampleSize) SMTG_OVERRIDE;
    tresult PLUGIN_API setupProcessing(ProcessSetup& setup) SMTG_OVERRIDE;
    tresult PLUGIN_API setProcessing(TBool state) SMTG_OVERRIDE;
    tresult PLUGIN_API process(ProcessData& data) SMTG_OVERRIDE;
    uint32 PLUGIN_API getProcessContextRequirements() SMTG_OVERRIDE;

    tresult PLUGIN_API setState(IBStream* state) SMTG_OVERRIDE;
    tresult PLUGIN_API getState(IBStream* state) SMTG_OVERRIDE;

    OBJ_METHODS(FreckulatorProcessor, AudioEffect)
    DEFINE_INTERFACES
    END_DEFINE_INTERFACES(AudioEffect)
    REFCOUNT_METHODS(AudioEffect)

private:
    struct TimelineEvent {
        int32 sampleOffset = 0;
        enum class Kind { Param, NoteOn, NoteOff } kind = Kind::Param;
        int paramId = 0;
        double norm = 0.0;
        float velocity = 0.0f;
    };

    void applyParameter(int id, double normalized);
    void sendMeters();

    freckulator::Engine engine_;
    freckulator::NormalizedParams params_{};
    std::array<std::atomic<double>, freckulator::kNumParams> paramSnapshot_{};
    std::vector<TimelineEvent> timeline_;

    // Scratch buffers for 64-bit processing and empty-input handling.
    std::vector<float> tempInL_;
    std::vector<float> tempInR_;
    std::vector<float> tempOutL_;
    std::vector<float> tempOutR_;

    IPtr<IMessage> meterMessage_;
    double meterAccumulator_ = 0.0;
    double meterPeriodSamples_ = 1600.0;
    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 0;
};

} // namespace Vst
} // namespace Steinberg
