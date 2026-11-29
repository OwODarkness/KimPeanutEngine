#pragma once

#include <functional>
#include <string>
#include "command/command_registry.h"

namespace kpengine::runtime
{
    struct LevelReloadResult
    {
        bool success = false;
        std::string diagnostic;
    };

    command::CommandRegistrationResult RegisterLevelCommands(
        command::CommandRegistry &registry, std::function<LevelReloadResult()> reload);
}
