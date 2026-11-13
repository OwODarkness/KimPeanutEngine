#include "scene_editor_diagnostics.h"

#include "debug_viewer_view.h"
#include "gpu_profiler_view.h"
#include "editor/workspace/editor_workspace.h"
#include "scene_editor_workspace.h"

namespace kpengine::editor::scene
{
    SceneEditorDiagnostics::SceneEditorDiagnostics(render::RenderSystem *const render_system)
        : debug_view_(std::make_unique<render::editor::DebugViewerView>(render_system)),
          gpu_profiler_view_(std::make_unique<render::editor::GpuProfilerView>(render_system))
    {
    }

    SceneEditorDiagnostics::~SceneEditorDiagnostics() = default;

    bool SceneEditorDiagnostics::RegisterPanels(
        EditorWorkspace &workspace, TimingProvider timings,
        ImageSourceSink register_image)
    {
        const bool debug_registered = workspace.AddPanel(
            std::string{kDebugViewerPanelId}, "Debug Viewer", "debug_viewer",
            [this, register_image](ui::UiContext &context)
            { debug_view_->Draw(context, register_image); },
            [this](const bool visible) { debug_view_->Update(visible); });
        if (!debug_registered) return false;

        return workspace.AddPanel(
            std::string{kPerformanceProfilerPanelId}, "Performance Profiler", "gpu_profiler",
            [this, timings = std::move(timings)](ui::UiContext &context)
            {
                const SceneEditorFrameMetrics metrics = timings
                    ? timings() : SceneEditorFrameMetrics{};
                const render::editor::SceneEditorTimingSnapshot snapshot{
                    .frame_total_ms = metrics.frame_total_ms,
                    .game_wait_ms = metrics.game_wait_ms,
                    .render_work_ms = metrics.render_work_ms,
                    .frame_pacing_ms = metrics.frame_pacing_ms,
                    .game_tick_work_ms = metrics.game_tick_work_ms,
                    .game_tick_pacing_ms = metrics.game_tick_pacing_ms,
                    .ui_total_ms = metrics.ui_total_ms,
                    .ui_build_ms = metrics.ui_build_ms,
                    .ui_submit_ms = metrics.ui_submit_ms};
                gpu_profiler_view_->Draw(context, snapshot);
            });
    }
}
