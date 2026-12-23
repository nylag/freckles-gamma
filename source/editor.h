#pragma once

#include "parameters.h"

#include "public.sdk/source/vst/vstguieditor.h"

namespace Steinberg {
namespace Vst {

namespace frkui {
class FreckulatorView;
}

class FreckulatorEditor : public VSTGUIEditor {
public:
    explicit FreckulatorEditor(void* controller);
    ~FreckulatorEditor() override;

    bool PLUGIN_API open(void* parent, const VSTGUI::PlatformType& platformType) override;
    void PLUGIN_API close() override;
    VSTGUI::CMessageResult notify(VSTGUI::CBaseObject* sender,
                                  const char* message) override;

private:
    frkui::FreckulatorView* view_ = nullptr;
};

} // namespace Vst
} // namespace Steinberg
