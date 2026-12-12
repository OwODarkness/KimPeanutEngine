#ifndef KPENGINE_EDITOR_WORKSPACE_COMMAND_PROVIDER_H
#define KPENGINE_EDITOR_WORKSPACE_COMMAND_PROVIDER_H

#include <functional>
#include <string>
#include <vector>

#include "command/command_registry.h"

namespace kpengine::editor
{
    enum class EditorWorkspaceCommandKind
    {
        Query,
        OpenSettings,
        SetSplit,
        SetPanel,
        SetLock,
        MovePanel,
        Save,
        Reset,
        SetFullscreen,
    };

    struct EditorWorkspaceCommandRequest final
    {
        EditorWorkspaceCommandKind kind = EditorWorkspaceCommandKind::Query;
        std::string id;
        std::string location;
        double fraction = 0.0;
        bool open = false;
        bool locked = false;
        bool fullscreen = false;
        runtime::command::CommandCompletionSink completion;
    };

    using EditorWorkspaceCommandEnqueue =
        std::function<bool(EditorWorkspaceCommandRequest)>;

    struct EditorWorkspaceCommandRegistrationResult final
    {
        bool succeeded = false;
        std::string diagnostic;
        std::vector<runtime::command::CommandRegistration> registrations;
    };

    EditorWorkspaceCommandRegistrationResult RegisterEditorWorkspaceCommands(
        runtime::command::CommandRegistry &registry, EditorWorkspaceCommandEnqueue enqueue);
}

#endif
