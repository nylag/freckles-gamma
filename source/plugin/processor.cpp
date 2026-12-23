#include "plugin/processor.h"

#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Steinberg {
namespace Vst {

using namespace freckulator;

FreckulatorProcessor::FreckulatorProcessor() {
    params_ = defaultNormalizedParams();
    for (int i = 0; i < kNumParams; ++i) {
        paramSnapshot_[static_cast<size_t>(i)].store(params_[static_cast<size_t>(i)],
                                                     std::memory_order_relaxed);
    }
    timeline_.reserve(512);
}

tresult PLUGIN_API FreckulatorProcessor::initialize(FUnknown* context) {
    tresult result = AudioEffect::initialize(context);
    if (result != kResultTrue) return result;

    addAudioInput(STR16("Audio Input"), SpeakerArr::kStereo);
    addAudioOutput(STR16("Audio Output"), SpeakerArr::kStereo);
    addEventInput(STR16("MIDI Input"), 16);

    meterMessage_ = owned(allocateMessage());
    if (meterMessage_) {
        meterMessage_->setMessageID(kMeterMessageId);
        if (auto attrs = meterMessage_->getAttributes()) {
            MeterPayload zero{};
            zero.vuL = -80.0f;
            zero.vuR = -80.0f;
            attrs->setBinary(kMeterAttributeId, &zero, sizeof(zero));
        }
    }
    return kResultTrue;
}

tresult PLUGIN_API FreckulatorProcessor::terminate() {
    meterMessage_ = nullptr;
    return AudioEffect::terminate();
}

tresult PLUGIN_API FreckulatorProcessor::getControllerClassId(TUID classId) {
    FreckulatorControllerUID.toTUID(classId);
    return kResultTrue;
}

tresult PLUGIN_API FreckulatorProcessor::setBusArrangements(SpeakerArrangement* inputs,
                                                             int32 numIns,
                                                             SpeakerArrangement* outputs,
                                                             int32 numOuts) {
    if (numIns == 1 && numOuts == 1 && inputs && outputs &&
        inputs[0] == SpeakerArr::kStereo && outputs[0] == SpeakerArr::kStereo) {
        return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
    }
    return kResultFalse;
}

tresult PLUGIN_API FreckulatorProcessor::canProcessSampleSize(int32 symbolicSampleSize) {
    return (symbolicSampleSize == kSample32 || symbolicSampleSize == kSample64)
               ? kResultTrue
               : kResultFalse;
}

tresult PLUGIN_API FreckulatorProcessor::setupProcessing(ProcessSetup& setup) {
    tresult result = AudioEffect::setupProcessing(setup);
    if (result != kResultTrue) return result;

    sampleRate_ = setup.sampleRate;
    maxBlockSize_ = setup.maxSamplesPerBlock;
    meterPeriodSamples_ = std::max(1.0, sampleRate_ / 30.0);
    meterAccumulator_ = 0.0;

    for (int i = 0; i < kNumParams; ++i) {
        params_[static_cast<size_t>(i)] =
            paramSnapshot_[static_cast<size_t>(i)].load(std::memory_order_relaxed);
        engine_.setParameter(i, params_[static_cast<size_t>(i)]);
    }
    engine_.prepare(setup.sampleRate, setup.maxSamplesPerBlock);

    const int scratch = std::max(maxBlockSize_, 64);
    tempInL_.assign(static_cast<size_t>(scratch), 0.0f);
    tempInR_.assign(static_cast<size_t>(scratch), 0.0f);
    tempOutL_.assign(static_cast<size_t>(scratch), 0.0f);
    tempOutR_.assign(static_cast<size_t>(scratch), 0.0f);
    return kResultTrue;
}

tresult PLUGIN_API FreckulatorProcessor::setProcessing(TBool state) {
    if (!state) engine_.reset();
    return AudioEffect::setProcessing(state);
}

uint32 PLUGIN_API FreckulatorProcessor::getProcessContextRequirements() {
    return IProcessContextRequirements::kNeedTempo;
}

void FreckulatorProcessor::applyParameter(int id, double normalized) {
    if (id < 0 || id >= kNumParams) return;
    const double n = std::clamp(normalized, 0.0, 1.0);
    params_[static_cast<size_t>(id)] = n;
    paramSnapshot_[static_cast<size_t>(id)].store(n, std::memory_order_relaxed);
    engine_.setParameter(id, n);
}

tresult PLUGIN_API FreckulatorProcessor::setState(IBStream* state) {
    NormalizedParams loaded{};
    if (!readState(state, loaded)) return kResultFalse;
    for (int i = 0; i < kNumParams; ++i) {
        applyParameter(i, loaded[static_cast<size_t>(i)]);
    }
    return kResultOk;
}

tresult PLUGIN_API FreckulatorProcessor::getState(IBStream* state) {
    NormalizedParams snapshot{};
    for (int i = 0; i < kNumParams; ++i) {
        snapshot[static_cast<size_t>(i)] =
            paramSnapshot_[static_cast<size_t>(i)].load(std::memory_order_relaxed);
    }
    return writeState(state, snapshot) ? kResultOk : kResultFalse;
}

void FreckulatorProcessor::sendMeters() {
    if (!meterMessage_) return;
    auto attrs = meterMessage_->getAttributes();
    if (!attrs) return;

    MeterPayload payload{};
    const auto lane = engine_.laneMeters();
    const auto side = engine_.laneSides();
    for (int i = 0; i < kNumFreckles; ++i) {
        payload.lane[i] = lane[static_cast<size_t>(i)];
        payload.laneSide[i] = side[static_cast<size_t>(i)];
    }
    payload.vuL = engine_.vuLeft();
    payload.vuR = engine_.vuRight();
    payload.tempo = static_cast<float>(engine_.tempo());
    payload.clip = engine_.clipActive() ? 1u : 0u;
    payload.audioGate = engine_.debugAudioGate() ? 1u : 0u;
    payload.midiGate = engine_.debugMidiGate() ? 1u : 0u;
    attrs->setBinary(kMeterAttributeId, &payload, sizeof(payload));
    sendMessage(meterMessage_);
}

tresult PLUGIN_API FreckulatorProcessor::process(ProcessData& data) {
    const int32 numSamples = data.numSamples;
    if (numSamples <= 0) return kResultOk;
    if (data.numOutputs <= 0 || !data.outputs || !data.outputs[0].channelBuffers32) {
        // In 64-bit mode channelBuffers32 is not used; check the real output below.
    }

    timeline_.clear();

    if (data.inputParameterChanges) {
        const int32 numQueues = data.inputParameterChanges->getParameterCount();
        for (int32 q = 0; q < numQueues; ++q) {
            IParamValueQueue* queue = data.inputParameterChanges->getParameterData(q);
            if (!queue) continue;
            const int32 numPoints = queue->getPointCount();
            for (int32 p = 0; p < numPoints; ++p) {
                int32 sampleOffset = 0;
                ParamValue value = 0.0;
                if (queue->getPoint(p, sampleOffset, value) == kResultTrue) {
                    TimelineEvent ev;
                    ev.sampleOffset = sampleOffset;
                    ev.kind = TimelineEvent::Kind::Param;
                    ev.paramId = static_cast<int>(queue->getParameterId());
                    ev.norm = value;
                    timeline_.push_back(ev);
                }
            }
        }
    }

    if (data.inputEvents) {
        const int32 numEvents = data.inputEvents->getEventCount();
        for (int32 e = 0; e < numEvents; ++e) {
            Event event{};
            if (data.inputEvents->getEvent(e, event) != kResultTrue) continue;
            if (event.type == Event::kNoteOnEvent) {
                TimelineEvent ev;
                ev.sampleOffset = event.sampleOffset;
                if (event.noteOn.velocity > 0.0f) {
                    ev.kind = TimelineEvent::Kind::NoteOn;
                    ev.velocity = event.noteOn.velocity;
                } else {
                    ev.kind = TimelineEvent::Kind::NoteOff;
                }
                timeline_.push_back(ev);
            } else if (event.type == Event::kNoteOffEvent) {
                TimelineEvent ev;
                ev.sampleOffset = event.sampleOffset;
                ev.kind = TimelineEvent::Kind::NoteOff;
                timeline_.push_back(ev);
            }
        }
    }

    std::stable_sort(timeline_.begin(), timeline_.end(),
                     [](const TimelineEvent& a, const TimelineEvent& b) {
                         return a.sampleOffset < b.sampleOffset;
                     });

    double tempo = 120.0;
    if (data.processContext &&
        (data.processContext->state & ProcessContext::kTempoValid) != 0 &&
        data.processContext->tempo > 0.0) {
        tempo = data.processContext->tempo;
    }
    engine_.setTempo(tempo);

    const bool is64 = data.symbolicSampleSize == kSample64;
    float* inL = nullptr;
    float* inR = nullptr;
    float* outL = nullptr;
    float* outR = nullptr;

    const int32 numInCh = (data.numInputs > 0 && data.inputs) ? data.inputs[0].numChannels : 0;
    const int32 numOutCh = (data.numOutputs > 0 && data.outputs) ? data.outputs[0].numChannels : 0;

    if (is64) {
        if (static_cast<int32>(tempInL_.size()) < numSamples) {
            tempInL_.resize(static_cast<size_t>(numSamples));
            tempInR_.resize(static_cast<size_t>(numSamples));
            tempOutL_.resize(static_cast<size_t>(numSamples));
            tempOutR_.resize(static_cast<size_t>(numSamples));
        }
        if (numInCh >= 2 && data.inputs[0].channelBuffers64) {
            const double* srcL = data.inputs[0].channelBuffers64[0];
            const double* srcR = data.inputs[0].channelBuffers64[1];
            for (int32 i = 0; i < numSamples; ++i) {
                tempInL_[static_cast<size_t>(i)] = static_cast<float>(srcL[i]);
                tempInR_[static_cast<size_t>(i)] = static_cast<float>(srcR[i]);
            }
        } else {
            std::fill_n(tempInL_.begin(), numSamples, 0.0f);
            std::fill_n(tempInR_.begin(), numSamples, 0.0f);
        }
        inL = tempInL_.data();
        inR = tempInR_.data();
        outL = tempOutL_.data();
        outR = tempOutR_.data();
    } else {
        if (numInCh >= 2 && data.inputs[0].channelBuffers32) {
            inL = data.inputs[0].channelBuffers32[0];
            inR = data.inputs[0].channelBuffers32[1];
        }
        if (numOutCh >= 2 && data.outputs && data.outputs[0].channelBuffers32) {
            outL = data.outputs[0].channelBuffers32[0];
            outR = data.outputs[0].channelBuffers32[1];
        }
    }

    if (!outL || !outR) {
        if (data.numOutputs > 0 && data.outputs) data.outputs[0].silenceFlags = 0x3;
        return kResultOk;
    }

    int32 cursor = 0;
    auto render = [&](int32 start, int32 count) {
        if (count <= 0) return;
        engine_.process(inL ? inL + start : nullptr, inR ? inR + start : nullptr,
                        outL + start, outR + start, count);
    };

    for (const auto& ev : timeline_) {
        const int32 target = std::clamp(ev.sampleOffset, 0, numSamples);
        if (target > cursor) {
            render(cursor, target - cursor);
            cursor = target;
        }
        switch (ev.kind) {
            case TimelineEvent::Kind::Param:
                applyParameter(ev.paramId, ev.norm);
                break;
            case TimelineEvent::Kind::NoteOn:
                engine_.noteOn(ev.velocity);
                break;
            case TimelineEvent::Kind::NoteOff:
                engine_.noteOff();
                break;
        }
    }
    if (cursor < numSamples) render(cursor, numSamples - cursor);

    if (is64 && data.numOutputs > 0 && data.outputs && numOutCh >= 2 &&
        data.outputs[0].channelBuffers64) {
        double* dstL = data.outputs[0].channelBuffers64[0];
        double* dstR = data.outputs[0].channelBuffers64[1];
        for (int32 i = 0; i < numSamples; ++i) {
            dstL[i] = static_cast<double>(outL[i]);
            dstR[i] = static_cast<double>(outR[i]);
        }
    }

    if (data.numOutputs > 0 && data.outputs) data.outputs[0].silenceFlags = 0;

    meterAccumulator_ += static_cast<double>(numSamples);
    if (meterAccumulator_ >= meterPeriodSamples_) {
        meterAccumulator_ = std::fmod(meterAccumulator_, meterPeriodSamples_);
        sendMeters();
    }
    return kResultOk;
}

} // namespace Vst
} // namespace Steinberg
