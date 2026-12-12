#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "command/command_registry.h"
#include "render/path_trace_settings.h"
#include "render/render_capture_service.h"
#include "settings/settings_types.h"

namespace kpengine::render
{
    class RenderSystem;

    using RenderSettingsCommandSubmit = std::function<runtime::command::CommandResult(
        std::string_view, settings::SettingValues,
        const runtime::command::CommandContext &, std::optional<PathTraceOutputProbe>)>;
    using RenderScreenshotSubmit = std::function<runtime::command::CommandResult(
        CaptureView, const runtime::command::CommandCall &,
        const runtime::command::CommandContext &)>;

    struct RenderCommandRegistrationResult
    {
        std::array<runtime::command::CommandRegistration, 15> registrations;
        std::string diagnostic;
        bool succeeded = false;

        bool IsSuccess() const noexcept { return succeeded; }
    };

    RenderCommandRegistrationResult RegisterRenderCommands(
        runtime::command::CommandRegistry &registry,
        std::function<RenderSystem *()> resolve_render_system,
        RenderSettingsCommandSubmit submit_settings_edit);

    runtime::command::CommandRegistrationResult RegisterRenderScreenshotCommand(
        runtime::command::CommandRegistry &registry, RenderScreenshotSubmit submit);
}
