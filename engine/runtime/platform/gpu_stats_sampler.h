#pragma once

#include <cstdint>
#include <memory>
#include <optional>

namespace kpengine
{
    struct GpuStats
    {
        std::optional<float> usage_percent;
        std::optional<uint64_t> local_usage_bytes, local_budget_bytes;
        uint64_t sample_sequence = 0;
    };

    // Process-wide OS telemetry; Sample only reads a cached background snapshot.
    class GpuStatsSampler
    {
    public:
        virtual ~GpuStatsSampler() = default;
        virtual GpuStats Sample() const = 0;
        static std::unique_ptr<GpuStatsSampler> Create();
    };
}
