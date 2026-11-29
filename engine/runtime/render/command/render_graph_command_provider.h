#pragma once

#include <array>
#include "command/command_registry.h"
#include <functional>
#include <memory>
#include <string>

namespace kpengine::render
{
    struct RenderGraphObservationFrame;
    struct GraphInspectionCommandRegistration
    {
        std::array<runtime::command::CommandRegistration, 6> registrations;
        bool succeeded = false;
        std::string diagnostic;
    };

    GraphInspectionCommandRegistration RegisterRenderGraphCommands(
        runtime::command::CommandRegistry &registry,
        std::function<std::shared_ptr<const RenderGraphObservationFrame>()> source,
        std::function<std::shared_ptr<const RenderGraphObservationFrame>()> failure_source = {});
}
