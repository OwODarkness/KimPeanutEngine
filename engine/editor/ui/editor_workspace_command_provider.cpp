#include "editor/ui/editor_workspace_command_provider.h"

#include <utility>
#include <tuple>
#include <variant>

namespace kpengine::editor
{
    namespace
    {
        constexpr const char *kOwner = "EditorWorkspace";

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
        const CommandFlags read = CommandFlags::AgentAllowed | CommandFlags::LuaAllowed;
        const CommandFlags write = CommandFlags::AgentAllowed | CommandFlags::MutatesState;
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

        if (!register_one({"editor.workspace.query", kOwner,
                "Return current workspace splits, panels, and persistence file",
                CommandCategory::Debug, read, {},
                [enqueue](const CommandCall &, const CommandContext &context)
                {
                    return Queue(context, enqueue,
                                 {.kind = EditorWorkspaceCommandKind::Query});
                }, CommandThread::Game}))
            goto fail;

        if (!register_one({"editor.workspace.open_settings", kOwner,
                "Open the Workspace Settings panel",
                CommandCategory::Debug, write, {},
                [enqueue](const CommandCall &, const CommandContext &context)
                {
                    return Queue(context, enqueue,
                                 {.kind = EditorWorkspaceCommandKind::OpenSettings});
                }, CommandThread::Game}))
            goto fail;

        if (!register_one({"editor.workspace.set_split", kOwner,
                "Set a workspace split ratio between 0 and 1",
                CommandCategory::Debug, write,
                {{{"id", CommandValueType::String, true, {}, {}},
                  {"fraction", CommandValueType::Float, true, {}, {}}}},
                [enqueue](const CommandCall &call, const CommandContext &context)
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
                }, CommandThread::Game}))
            goto fail;

        if (!register_one({"editor.workspace.set_panel", kOwner,
                "Set a workspace panel's visibility",
                CommandCategory::Debug, write,
                {{{"id", CommandValueType::String, true, {}, {}},
                  {"open", CommandValueType::Boolean, true, {}, {}}}},
                [enqueue](const CommandCall &call, const CommandContext &context)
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
                }, CommandThread::Game}))
            goto fail;

        if (!register_one({"editor.workspace.set_lock", kOwner,
                "Set a dock lock by region ID or a floating-panel lock by panel ID",
                CommandCategory::Debug, write,
                {{{"id", CommandValueType::String, true, {}, {}},
                  {"locked", CommandValueType::Boolean, true, {}, {}}}},
                [enqueue](const CommandCall &call, const CommandContext &context)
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
                }, CommandThread::Game}))
            goto fail;

        if (!register_one({"editor.workspace.move_panel", kOwner,
                "Move a workspace panel to a dock or float it",
                CommandCategory::Debug, write,
                {{{"id", CommandValueType::String, true, {}, {}},
                  {"location", CommandValueType::String, true, {}, {}}}},
                [enqueue](const CommandCall &call, const CommandContext &context)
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
                }, CommandThread::Game}))
            goto fail;

        for (const auto &[name, kind, help] : {
                 std::tuple{"editor.workspace.save", EditorWorkspaceCommandKind::Save,
                            "Persist the current workspace layout"},
                 std::tuple{"editor.workspace.reset", EditorWorkspaceCommandKind::Reset,
                            "Restore default splits, panel placements, and visibility"}})
        {
            if (!register_one({name, kOwner, help, CommandCategory::Debug, write, {},
                    [enqueue, kind](const CommandCall &, const CommandContext &context)
                    {
                        return Queue(context, enqueue, {.kind = kind});
                    }, CommandThread::Game}))
                goto fail;
        }

        result.succeeded = true;
        return result;

    fail:
        result.registrations.clear();
        return result;
    }
}
