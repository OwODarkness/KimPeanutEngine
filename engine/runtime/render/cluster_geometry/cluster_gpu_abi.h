#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include "render/render_shader_data.h"

namespace kpengine::render
{
    struct alignas(16) ClusterGpuInstance
    {
        PerObjectData object;
        std::array<uint32_t, 4> identity{};
        std::array<uint32_t, 4> ranges{};
    };
    struct alignas(16) ClusterGpuDrawRecord
    {
        uint32_t instance = 0, cluster = UINT32_MAX, triangle_base = 0, flags = 0;
    };
    struct alignas(16) ClusterGpuSection
    {
        uint32_t command_base = 0, capacity = 0, rescue_first = 0, rescue_count = 0;
    };
    struct alignas(16) ClusterGpuControl
    {
        std::array<float, 4> camera_threshold{}, forward_near{}, projection{};
        std::array<std::array<float, 4>, 6> planes{};
        std::array<uint32_t, 4> counts{}, tables{}, ranges{}, queues{}, policy{}, epoch{};
    };
    static_assert(sizeof(ClusterGpuInstance) == 192);
    static_assert(offsetof(ClusterGpuInstance, identity) == 160);
    static_assert(offsetof(ClusterGpuInstance, ranges) == 176);
    static_assert(sizeof(ClusterGpuDrawRecord) == 16 && offsetof(ClusterGpuDrawRecord, flags) == 12);
    static_assert(sizeof(ClusterGpuSection) == 16);
    static_assert(sizeof(ClusterGpuControl) == 240);
    static_assert(offsetof(ClusterGpuControl, counts) == 144);
    static_assert(offsetof(ClusterGpuControl, epoch) == 224);
} // namespace kpengine::render
