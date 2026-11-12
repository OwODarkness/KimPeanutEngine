#ifndef KPENGINE_EDITOR_WORKSPACE_SETTINGS_H
#define KPENGINE_EDITOR_WORKSPACE_SETTINGS_H

#include <string>
#include <string_view>

#include "editor_workspace_model.h"

namespace kpengine::editor
{
    WorkspaceLayoutState ReadWorkspaceLayoutState(const std::string &path,
        std::string_view workspace_id, std::string *diagnostic = nullptr);
    void WriteWorkspaceLayoutState(const std::string &path, std::string_view workspace_id,
                                   const WorkspaceLayoutState &state);
}

#endif
