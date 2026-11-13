#include "scene_editor_workspace.h"

namespace kpengine::editor::scene
{
    WorkspaceLayoutPreset MakeSceneEditorWorkspacePreset()
    {
        WorkspaceLayoutPreset preset;
        preset.regions = {
            {"world_outliner", "World Outliner"},
            {"actor_inspector", "Actor Inspector"},
            {"viewport", "Viewport"},
            {"tool_row", "Tools"},
            {"camera_settings", "Camera Settings"},
            {"debug_viewer", "Debug Viewer"},
            {"gpu_profiler", "Performance Profiler"},
        };
        preset.splits = {
            {"right_column", WorkspaceAxis::Horizontal, 0.80f, 240.0f, 160.0f, 1, 4},
            {"tool_row", WorkspaceAxis::Vertical, 0.70f, 160.0f, 100.0f, 2, -4},
            {"left_column", WorkspaceAxis::Horizontal, 0.22f / 0.80f,
                140.0f, 200.0f, 3, -3},
            {"outliner", WorkspaceAxis::Vertical, 0.28f / 0.70f,
                80.0f, 80.0f, -1, -2},
            {"camera", WorkspaceAxis::Vertical, 0.35f, 80.0f, 120.0f, -5, 5},
            {"debug", WorkspaceAxis::Vertical, 0.35f / 0.65f,
                80.0f, 80.0f, -6, -7},
        };
        preset.root = 0;
        return preset;
    }
}
