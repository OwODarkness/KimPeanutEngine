#include <array>
#include "editor/ui/editor_panel_commands.commands.h"
#include "editor/ui/editor_panel_command_provider.h"

#include <utility>
#include <variant>

namespace kpengine::editor
{
    namespace
    {

        runtime::command::CommandResult QueueRequest(
            const runtime::command::CommandContext &context,
            const EditorPanelCommandEnqueue &enqueue, EditorPanelCommandRequest request)
        {
            if (!context.complete)
            {
                return {runtime::command::CommandStatus::Failed,
                        "Editor panel command requires deferred completion", context.request_id,
                        {}};
            }
            if (!enqueue(std::move(request)))
            {
                return {runtime::command::CommandStatus::Failed,
                        "Editor panel command queue is unavailable", context.request_id, {}};
            }
            return {runtime::command::CommandStatus::Pending,
                    "Editor panel command queued", context.request_id, {}};
        }


    }

    EditorPanelCommandRegistrationResult RegisterEditorPanelCommands(
        runtime::command::CommandRegistry &registry, EditorPanelCommandEnqueue enqueue)
    {
        EditorPanelCommandRegistrationResult result;
        if (!enqueue)
        {
            result.diagnostic = "editor panel command provider requires an enqueue sink";
            return result;
        }

        namespace command = runtime::command;
        namespace specs = command::generated::engine_editor_ui_editor_panel_commands_commands;
        const auto make_panel_handler = [enqueue](EditorPanelCommandKind kind) -> command::CommandHandler
        {
            return [enqueue, kind](const command::CommandCall &call, const command::CommandContext &context)
            {
                const auto &id = std::get<std::string>(call.arguments.at("id"));
                if (id.empty())
                    return command::CommandResult{command::CommandStatus::InvalidArguments,
                        "editor panel command requires a non-empty id", context.request_id, {}};
                return QueueRequest(context, enqueue, {kind, id, context.complete});
            };
        };
        std::array descriptors{
            specs::Bind_EditorPanelList([enqueue](const command::CommandCall &,
                                                const command::CommandContext &context)
            {
                return QueueRequest(context, enqueue, {EditorPanelCommandKind::List, {}, context.complete});
            }),
            specs::Bind_EditorPanelShow(make_panel_handler(EditorPanelCommandKind::Show)),
            specs::Bind_EditorPanelFocus(make_panel_handler(EditorPanelCommandKind::Focus))};
        for (auto &descriptor : descriptors)
        {
            auto registration = registry.Register(std::move(descriptor));
            if (!registration.IsSuccess())
            {
                result.registrations.clear();
                result.diagnostic = registration.diagnostic;
                return result;
            }
            result.registrations.push_back(std::move(registration.registration));
        }

        result.succeeded = true;
        return result;
    }
}
