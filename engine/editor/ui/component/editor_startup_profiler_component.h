#ifndef KPENGINE_EDITOR_STARTUP_PROFILER_COMPONENT_H
#define KPENGINE_EDITOR_STARTUP_PROFILER_COMPONENT_H

#include <functional>

#include "editor/startup/startup_profiler_view.h"
#include "editor/ui/component/editor_panel_content.h"

namespace kpengine
{
    class MemoryStatsSampler;
}

namespace kpengine::editor
{
    class EditorStartupProfilerComponent final : public EditorPanelContent
    {
    public:
        EditorStartupProfilerComponent(
            std::function<runtime::StartupSnapshot()> snapshot_source,
            MemoryStatsSampler *memory_sampler);

        void DrawContent(ui::UiContext &context) override;

    private:
        startup::StartupProfilerView view_;
    };
}

#endif
