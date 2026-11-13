#ifndef KPENGINE_EDITOR_SCENE_EDITOR_WORKSPACE_H
#define KPENGINE_EDITOR_SCENE_EDITOR_WORKSPACE_H

#include <string_view>

#include "editor/workspace/editor_workspace_model.h"

namespace kpengine::editor::scene
{
    inline constexpr std::string_view kViewportPanelId = "viewport";
    inline constexpr std::string_view kWorldOutlinerPanelId = "world_outliner";
    inline constexpr std::string_view kActorInspectorPanelId = "actor_inspector";
    inline constexpr std::string_view kCameraSettingsPanelId = "camera_settings";
    inline constexpr std::string_view kDebugViewerPanelId = "debug_viewer";
    inline constexpr std::string_view kPerformanceProfilerPanelId = "gpu_profiler";
    inline constexpr std::string_view kConsolePanelId = "console";
    inline constexpr std::string_view kAssetBrowserPanelId = "asset_browser";

    WorkspaceLayoutPreset MakeSceneEditorWorkspacePreset();
}

#endif
