#include "level_command_provider.h"

#include <utility>
#include "level_commands.commands.h"

namespace kpengine::runtime
{
    command::CommandRegistrationResult RegisterLevelCommands(
        command::CommandRegistry &registry, std::function<LevelReloadResult()> reload)
    {
        if (!reload)
            return {{}, command::CommandRegistrationStatus::InvalidDescriptor,
                    "Level command provider requires a reload operation"};
        return registry.Register(
            command::generated::engine_runtime_level_level_commands_commands::Bind_LevelReload(
                [reload = std::move(reload)](const command::CommandCall &,
                                           const command::CommandContext &context)
                {
                    const LevelReloadResult result = reload();
                    return command::CommandResult{
                        result.success ? command::CommandStatus::Success : command::CommandStatus::Failed,
                        result.success ? "Startup level reloaded" : result.diagnostic,
                        context.request_id, {}};
                }));
    }
}
