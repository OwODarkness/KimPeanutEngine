#include "editor/ui/editor_workspace_commands.commands.h"
#include "editor/ui/editor_workspace_command_provider.h"

#include <utility>
#include <variant>

namespace kpengine::editor
{
    namespace command_specs = runtime::command::generated::engine_editor_ui_editor_workspace_commands_commands;
    namespace
    {

        runtime::command::CommandResult Queue(
            const runtime::command::CommandContext &context,
            const EditorWorkspaceCommandEnqueue &enqueue,
            EditorWorkspaceCommandRequest request)
        {
            if (!context.complete)
                return {runtime::command::CommandStatus::Failed,
                        "Workspace command requires deferred completion", context.request_id, {}};
            request.completion = context.complete;
            if (!enqueue(std::move(request)))
                return {runtime::command::CommandStatus::Failed,
                        "Workspace command queue is unavailable", context.request_id, {}};
            return {runtime::command::CommandStatus::Pending,
                    "Workspace command queued", context.request_id, {}};
        }

        runtime::command::CommandRegistrationResult Add(
            runtime::command::CommandRegistry &registry,
            runtime::command::CommandDesc descriptor)
        {
            return registry.Register(std::move(descriptor));
        }
    }

    EditorWorkspaceCommandRegistrationResult RegisterEditorWorkspaceCommands(
        runtime::command::CommandRegistry &registry,
        EditorWorkspaceCommandEnqueue enqueue)
    {
        EditorWorkspaceCommandRegistrationResult result;
        if (!enqueue)
        {
            result.diagnostic = "workspace command provider requires an enqueue sink";
            return result;
        }

        using namespace runtime::command;
        const auto register_one = [&](CommandDesc descriptor)
        {
            CommandRegistrationResult added = Add(registry, std::move(descriptor));
            if (!added.IsSuccess())
            {
                result.diagnostic = added.diagnostic;
                return false;
            }
            result.registrations.push_back(std::move(added.registration));
            return true;
        };

        if (!register_one(command_specs::Bind_WorkspaceQuery([enqueue](const CommandCall &, const CommandContext &context)
                {
                    return Queue(context, enqueue,
                                 {.kind = EditorWorkspaceCommandKind::Query});
                })))
            goto fail;

        if (!register_one(command_specs::Bind_WorkspaceSettings([enqueue](const CommandCall &, const CommandContext &context)
                {
                    return Queue(context, enqueue,
                                 {.kind = EditorWorkspaceCommandKind::OpenSettings});
                })))
            goto fail;

        if (!register_one(command_specs::Bind_WorkspaceSplit([enqueue](const CommandCall &call, const CommandContext &context)
                {
                    const auto id = call.arguments.find("id");
                    const auto amount = call.arguments.find("fraction");
                    const auto *split = id == call.arguments.end()
                        ? nullptr : std::get_if<std::string>(&id->second);
                    const auto *fraction = amount == call.arguments.end()
                        ? nullptr : std::get_if<double>(&amount->second);
                    if (split == nullptr || split->empty() || fraction == nullptr ||
                        !(*fraction >= 0.0 && *fraction <= 1.0))
                        return CommandResult{CommandStatus::InvalidArguments,
                            "split id and fraction in [0,1] are required", context.request_id, {}};
                    return Queue(context, enqueue, {.kind = EditorWorkspaceCommandKind::SetSplit,
                        .id = *split, .fraction = *fraction});
                })))
            goto fail;

        if (!register_one(command_specs::Bind_WorkspacePanel([enqueue](const CommandCall &call, const CommandContext &context)
                {
                    const auto id = call.arguments.find("id");
                    const auto open = call.arguments.find("open");
                    const auto *panel = id == call.arguments.end()
                        ? nullptr : std::get_if<std::string>(&id->second);
                    const auto *visible = open == call.arguments.end()
                        ? nullptr : std::get_if<bool>(&open->second);
                    if (panel == nullptr || panel->empty() || visible == nullptr)
                        return CommandResult{CommandStatus::InvalidArguments,
                            "panel id and boolean open are required", context.request_id, {}};
                    return Queue(context, enqueue, {.kind = EditorWorkspaceCommandKind::SetPanel,
                        .id = *panel, .open = *visible});
                })))
            goto fail;

        if (!register_one(command_specs::Bind_ViewportFullscreen([enqueue](const CommandCall &call, const CommandContext &context)
                {
                    const auto enabled = call.arguments.find("enabled");
                    const auto *fullscreen = enabled == call.arguments.end()
                        ? nullptr : std::get_if<bool>(&enabled->second);
                    if (fullscreen == nullptr)
                        return CommandResult{CommandStatus::InvalidArguments,
                            "enabled must be a boolean", context.request_id, {}};
                    return Queue(context, enqueue, {.kind = EditorWorkspaceCommandKind::SetFullscreen,
                        .fullscreen = *fullscreen});
                })))
            goto fail;

        if (!register_one(command_specs::Bind_WorkspaceLock([enqueue](const CommandCall &call, const CommandContext &context)
                {
                    const auto id = call.arguments.find("id");
                    const auto locked = call.arguments.find("locked");
                    const auto *target = id == call.arguments.end()
                        ? nullptr : std::get_if<std::string>(&id->second);
                    const auto *value = locked == call.arguments.end()
                        ? nullptr : std::get_if<bool>(&locked->second);
                    if (target == nullptr || target->empty() || value == nullptr)
                        return CommandResult{CommandStatus::InvalidArguments,
                            "workspace id and boolean locked are required",
                            context.request_id, {}};
                    return Queue(context, enqueue, {.kind = EditorWorkspaceCommandKind::SetLock,
                        .id = *target, .locked = *value});
                })))
            goto fail;

        if (!register_one(command_specs::Bind_WorkspaceMove([enqueue](const CommandCall &call, const CommandContext &context)
                {
                    const auto id = call.arguments.find("id");
                    const auto location = call.arguments.find("location");
                    const auto *panel = id == call.arguments.end()
                        ? nullptr : std::get_if<std::string>(&id->second);
                    const auto *target = location == call.arguments.end()
                        ? nullptr : std::get_if<std::string>(&location->second);
                    if (panel == nullptr || panel->empty() || target == nullptr)
                        return CommandResult{CommandStatus::InvalidArguments,
                            "panel id and destination location are required", context.request_id, {}};
                    return Queue(context, enqueue, {.kind = EditorWorkspaceCommandKind::MovePanel,
                        .id = *panel, .location = *target});
                })))
            goto fail;

        if (!register_one(command_specs::Bind_WorkspaceSave(
                [enqueue](const CommandCall &, const CommandContext &context)
                {
                    return Queue(context, enqueue, {.kind = EditorWorkspaceCommandKind::Save});
                })))
            goto fail;

        if (!register_one(command_specs::Bind_WorkspaceReset(
                [enqueue](const CommandCall &, const CommandContext &context)
                {
                    return Queue(context, enqueue, {.kind = EditorWorkspaceCommandKind::Reset});
                })))
            goto fail;

        result.succeeded = true;
        return result;

    fail:
        result.registrations.clear();
        return result;
    }
}
