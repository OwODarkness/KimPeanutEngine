#include "gpu_stats_sampler.h"

namespace kpengine
{
#ifdef _WIN32
    std::unique_ptr<GpuStatsSampler> CreateWindowsGpuStatsSampler();
#endif
    std::unique_ptr<GpuStatsSampler> GpuStatsSampler::Create()
    {
#ifdef _WIN32
        return CreateWindowsGpuStatsSampler();
#else
        return {};
#endif
    }
}
