#include "animation_viewer_host.h"
#include "runtime/launch_options.h"

namespace kpengine::animation
{
    namespace
    {
        const runtime::ApplicationHostRegistration registration{
            {"animation-viewer",
             [](const runtime::RuntimeLaunchOptions &options) {
                 return CreateAnimationViewer(options.animation_model.value_or(""), options.vsync);
             },
             runtime::ApplicationHostLayout::OwnedWindow, false}};
    }
}
