#ifndef KPENGINE_RENDER_CLUSTERED_LIGHTING_H
#define KPENGINE_RENDER_CLUSTERED_LIGHTING_H

#include <span>
#include <vector>
#include "render/light/light_gpu_data.h"

namespace kpengine::render
{
    inline constexpr uint32_t kClusterLightingAbi = 2;
    inline constexpr uint32_t kManyLightsAbi = 3;
    inline constexpr uint32_t kManyLightsDenseThreshold = 32;
    inline constexpr uint32_t kClusterMaxLights = 1024;
    inline constexpr uint32_t kClusterFallback = UINT32_MAX;

    struct ClusterLightingSettings
    {
        bool enabled = true;
        uint32_t tile_size = 64;
        uint32_t depth_slices = 16;
        uint32_t max_lights_per_cluster = 128;
        uint32_t max_indices = 1024 * 1024;
        bool many_lights = false;
        bool operator==(const ClusterLightingSettings &) const = default;
    };

    struct ClusterLightingView
    {
        Matrix4f view;
        Matrix4f projection;
        uint32_t width = 0, height = 0;
        float near_depth = 0.1f, far_depth = 100.0f;
        bool orthographic = false;
    };

    struct alignas(16) ClusterLightingHeader
    {
        std::array<uint32_t, 4> identity{kClusterLightingAbi, 0, kClusterMaxLights, 0};
        std::array<uint32_t, 4> grid{};
        Vector4f depth{};
        Matrix4f view;
        Matrix4f view_projection;
        // Word offsets: optional v3 sampling tail, cell headers, cell indices, end.
        std::array<uint32_t, 4> offsets{};
    };
    static_assert(sizeof(ClusterLightingHeader) == 192);
    static_assert(offsetof(ClusterLightingHeader, view) == 48);
    static_assert(offsetof(ClusterLightingHeader, view_projection) == 112);
    static_assert(offsetof(ClusterLightingHeader, offsets) == 176);
    inline constexpr size_t kClusterStoragePrefix =
        sizeof(ClusterLightingHeader) + sizeof(LightGpuData) * kClusterMaxLights;

    struct ClusterLightingData
    {
        ClusterLightingHeader header;
        std::vector<uint32_t> words;
        uint32_t overflowed_clusters = 0;
        uint32_t max_list = 0, p95_list = 0;
        double mean_list = 0.0;
        uint32_t dense_clusters = 0;
        uint32_t dense_overflowed_clusters = 0;
        bool small_light_set = false;

        std::vector<std::byte> Pack(std::span<const LightGpuData> lights) const;
        // No exact cell list. Only v3 dense cells have a sampling domain in the tail.
        std::optional<std::span<const uint32_t>> LocalCandidates(uint32_t cluster) const;
    };

    ClusterLightingData BuildClusteredLighting(std::span<const LightGpuData> lights,
        const ClusterLightingView &view, const ClusterLightingSettings &settings);
    std::optional<uint32_t> FindLightingCluster(const ClusterLightingData &data,
                                               const Vector3f &world_position);

    class ClusteredLighting final
    {
    public:
        const ClusterLightingData &Prepare(std::span<const LightGpuData> lights,
            const ClusterLightingView &view, const ClusterLightingSettings &settings);
        const std::vector<std::byte> &Payload() const { return payload_; }
        bool Reused() const { return reused_; }
    private:
        bool initialized_ = false, reused_ = false;
        ClusterLightingView view_;
        ClusterLightingSettings settings_;
        std::vector<LightGpuData> lights_;
        ClusterLightingData data_;
        std::vector<std::byte> payload_;
    };
}
#endif
