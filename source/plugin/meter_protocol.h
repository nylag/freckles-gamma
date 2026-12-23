#pragma once

#include "parameters.h"

#include <cstdint>

namespace freckulator {

constexpr char kMeterMessageId[] = "FreckulatorMeters";
constexpr char kMeterAttributeId[] = "Meters";

// Snapshot sent from processor to controller via IMessage at ~30 Hz.
struct MeterPayload {
    float lane[kNumFreckles];     // post-volume/pan lane RMS amplitude (linear)
    float laneSide[kNumFreckles]; // signed stereo balance, -1 left .. +1 right
    float vuL;                    // VU meter reading, 0 VU = -18 dBFS
    float vuR;
    float tempo;                  // host tempo in BPM (120 fallback)
    uint32_t clip;                // non-zero while clip hold is active
    uint32_t audioGate;           // non-zero while the audio gate is open
    uint32_t midiGate;            // non-zero while MIDI notes are held
};

} // namespace freckulator
