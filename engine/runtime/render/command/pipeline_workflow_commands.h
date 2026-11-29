#pragma once
#include "command/command_registry.h"
#include <array>
#include <functional>

namespace kpengine::render
{
    namespace command = runtime::command;
    struct PipelineWorkflowCommands
    {
        std::array<command::CommandRegistration, 12> registrations;
        std::string diagnostic;
        bool succeeded = false;
    };
    PipelineWorkflowCommands RegisterPipelineWorkflowCommands(command::CommandRegistry &,
        std::function<std::string(std::string_view)> execute);
}
