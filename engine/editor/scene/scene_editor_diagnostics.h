#ifndef KPENGINE_EDITOR_SCENE_EDITOR_DIAGNOSTICS_H
#define KPENGINE_EDITOR_SCENE_EDITOR_DIAGNOSTICS_H

#include <functional>
#include <memory>

#include "editor_ui/ui_types.h"

namespace kpengine::graphics { struct RenderTargetView; }
namespace kpengine::render::editor
{
    class DebugViewerView;
    class GpuProfilerView;
}

namespace kpengine::editor
{
    class EditorWorkspace;
}

namespace kpengine::render
{
    class RenderSystem;
}

namespace kpengine::editor::scene
{
    struct SceneEditorFrameMetrics
    {
        double frame_total_ms = 0.0;
        double game_wait_ms = 0.0;
        double render_work_ms = 0.0;
        double frame_pacing_ms = 0.0;
        double game_tick_work_ms = 0.0;
        double game_tick_pacing_ms = 0.0;
        double ui_total_ms = 0.0;
        double ui_build_ms = 0.0;
        double ui_submit_ms = 0.0;
    };

    class SceneEditorDiagnostics final
    {
    public:
        using TimingProvider = std::function<SceneEditorFrameMetrics()>;
        using ImageSourceSink = std::function<void(
            ui::UiImageId, const graphics::RenderTargetView &)>;

        explicit SceneEditorDiagnostics(render::RenderSystem *render_system);
        ~SceneEditorDiagnostics();
        bool RegisterPanels(EditorWorkspace &workspace, TimingProvider timings,
                            ImageSourceSink register_image);

    private:
        std::unique_ptr<render::editor::DebugViewerView> debug_view_;
        std::unique_ptr<render::editor::GpuProfilerView> gpu_profiler_view_;
    };
}

#endif
