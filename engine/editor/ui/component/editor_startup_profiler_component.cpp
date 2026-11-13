#include "editor/ui/component/editor_startup_profiler_component.h"

#include <utility>

#include "editor_ui/ui_backend.h"

namespace kpengine::editor
{
    EditorStartupProfilerComponent::EditorStartupProfilerComponent(
        std::function<runtime::StartupSnapshot()> snapshot_source,
        MemoryStatsSampler *memory_sampler)
        : view_(std::move(snapshot_source), memory_sampler)
    {
    }

    void EditorStartupProfilerComponent::DrawContent(ui::UiContext &context)
    {
        const ui::UiViewportInfo &viewport = context.Viewport();
        const ui::UiVec2 position{
            viewport.logical_origin.x + viewport.logical_extent.x * 0.62F,
            viewport.logical_origin.y + viewport.logical_extent.y * 0.06F};
        const ui::UiVec2 size{viewport.logical_extent.x * 0.36F,
                              viewport.logical_extent.y * 0.62F};
        auto window = context.Window({.id = "editor.startup_profiler",
                                      .label = "Startup Profiler",
                                      .preserve_geometry = true,
                                      .window_no_collapse = true}, position, size);
        if (!window.ContentVisible()) return;
        view_.Draw(context);
    }
}
