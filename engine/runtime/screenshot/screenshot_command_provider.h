#pragma once

#include <functional>
#include <memory>

#include "render/command/render_command_provider.h"
#include "window/window_command_provider.h"

namespace kpengine::runtime
{
    class RuntimeScreenshotService;
    using ScreenshotServiceResolver = std::function<RuntimeScreenshotService *()>;

    // Export adapters retain service ownership or resolve a host service at dispatch.
    render::RenderScreenshotSubmit MakeRenderScreenshotSubmit(
        std::shared_ptr<RuntimeScreenshotService> service);
    render::RenderScreenshotSubmit MakeRenderScreenshotSubmit(ScreenshotServiceResolver resolve);
    command::CommandHandler MakeWindowScreenshotSubmit(ScreenshotServiceResolver resolve);
}
