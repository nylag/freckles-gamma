#pragma once

#include "parameters.h"

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/vst/vsttypes.h"
#include <cstdint>

namespace Steinberg {
namespace Vst {

static const FUID FreckulatorProcessorUID(0xD4B27A61, 0xE85C4F30, 0x9A7D1B42, 0x63F0C518);
static const FUID FreckulatorControllerUID(0xD4B27A62, 0xE85C4F30, 0x9A7D1B42, 0x63F0C519);

} // namespace Vst
} // namespace Steinberg

#define FreckulatorBundleName "Freckles Gamma"
#define FreckulatorCategory "Fx|Delay"
