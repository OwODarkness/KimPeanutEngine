#include "render_settings_command_provider.h"

#include <utility>

#include "render_settings_commands.commands.h"
#include "render/settings/render_settings.h"

namespace kpengine::runtime
{
    namespace command_specs = command::generated::engine_runtime_render_settings_commands_commands;

    command::CommandRegistrationResult RegisterHeightFogSettingsCommand(
        command::CommandRegistry &registry,
        std::function<command::CommandResult(
            std::string_view, settings::SettingValues,
            const command::CommandContext &)> submit_settings_edit)
    {
        return registry.Register(
            command_specs::Bind_HeightFogSettings(
             [submit = std::move(submit_settings_edit)](const command::CommandCall &call,
                                                        const command::CommandContext &context) {
                 if (!submit)
                     return command::CommandResult{command::CommandStatus::Failed,
                         "Render settings edit route is unavailable", context.request_id, {}};
                 const auto number = [&call](const char *name) {
                     return static_cast<float>(std::get<double>(call.arguments.at(name)));
                 };
                 const render::HeightFogSettings settings{
                     std::get<bool>(call.arguments.at("enabled")),
                     std::get<bool>(call.arguments.at("affect_sky")),
                     number("density"), number("reference_height"), number("height_falloff"),
                     number("max_distance"), {number("red"), number("green"), number("blue")}};
                 return submit("render.height_fog",
                               render::MakeHeightFogSettingValues(settings), context);
             }));
    }
}
