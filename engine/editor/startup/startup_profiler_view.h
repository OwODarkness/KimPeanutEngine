#ifndef KPENGINE_EDITOR_STARTUP_STARTUP_PROFILER_VIEW_H
#define KPENGINE_EDITOR_STARTUP_STARTUP_PROFILER_VIEW_H

#include <cstdint>
#include <functional>

#include "runtime/runtime_startup.h"

namespace kpengine
{
    class MemoryStatsSampler;
}

namespace kpengine::editor::ui
{
    class UiContext;
}

namespace kpengine::editor::startup
{
    enum class StartupProfilerSortMode : std::uint8_t
    {
        Completion,
        TotalTime,
        SourceTime,
        Memory,
    };

    class StartupProfilerView final
    {
    public:
        StartupProfilerView(std::function<runtime::StartupSnapshot()> snapshot_source,
                            MemoryStatsSampler *memory_sampler);

        void Draw(ui::UiContext &context);

        const runtime::StartupSnapshot &LastSnapshot() const noexcept
        {
            return last_snapshot_;
        }

        double PeakProcessMemoryMb() const noexcept
        {
            return peak_process_memory_mb_;
        }

    private:
        std::function<runtime::StartupSnapshot()> snapshot_source_;
        MemoryStatsSampler *memory_sampler_ = nullptr;
        runtime::StartupSnapshot last_snapshot_{};
        double peak_process_memory_mb_ = 0.0;
        StartupProfilerSortMode sort_mode_ = StartupProfilerSortMode::TotalTime;
        bool show_asset_types_ = true;
        bool show_completed_operations_ = true;
    };
}

#endif
