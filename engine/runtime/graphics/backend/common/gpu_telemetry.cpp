#include "render_backend.h"

namespace kpengine::graphics
{
    void RenderBackend::InitializeGpuTelemetry()
    {
        if (!gpu_stats_sampler_) gpu_stats_sampler_ = GpuStatsSampler::Create();
    }
}
