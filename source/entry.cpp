#include "plugin/controller.h"
#include "plugin/pluginids.h"
#include "plugin/processor.h"

#include "public.sdk/source/main/pluginfactory.h"

#define stringPluginName "Freckles Gamma"
#define stringCompanyName "Freckulator Audio"
#define stringCompanyWeb "https://example.com/freckulator"
#define stringCompanyEmail "mailto:audio@example.com"
#define FULL_VERSION_STR "1.0.0"

BEGIN_FACTORY_DEF(stringCompanyName, stringCompanyWeb, stringCompanyEmail)

DEF_CLASS2(INLINE_UID_FROM_FUID(Steinberg::Vst::FreckulatorProcessorUID),
           Steinberg::PClassInfo::kManyInstances,
           kVstAudioEffectClass,
           stringPluginName,
           Steinberg::Vst::kDistributable,
           FreckulatorCategory,
           FULL_VERSION_STR,
           kVstVersionString,
           Steinberg::Vst::FreckulatorProcessor::createInstance)

DEF_CLASS2(INLINE_UID_FROM_FUID(Steinberg::Vst::FreckulatorControllerUID),
           Steinberg::PClassInfo::kManyInstances,
           kVstComponentControllerClass,
           stringPluginName " Controller",
           0,
           "",
           FULL_VERSION_STR,
           kVstVersionString,
           Steinberg::Vst::FreckulatorController::createInstance)

END_FACTORY
