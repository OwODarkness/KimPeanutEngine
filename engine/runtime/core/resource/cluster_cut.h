#pragma once
#include "cluster_geometry.h"

namespace kpengine::resource
{
    struct ClusterCutView
    {
        std::array<double, 3> camera{}, forward{0, 0, -1};
        std::array<double, 16> object_to_world{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        double scale = 1, projection_y = 1, height = 1080, near_distance = .01, threshold = 1;
        bool orthographic = false, full_detail = false;
        friend bool operator==(const ClusterCutView &, const ClusterCutView &) = default;
    };
    double ClusterProjectedError(const ClusterSphere &, double error, const ClusterCutView &);
    std::vector<uint32_t> SelectClusterCutFlat(const ClusterProduct &, const ClusterCutView &);
    std::vector<uint32_t> SelectClusterCutBvh(const ClusterProduct &, const ClusterCutView &);
    void ValidateClusterReplacementCoverage(const ClusterProduct &, std::span<const uint32_t> cut);
    // Oriented boundary edges use exact source vertex positions, preserving sheet multiplicity.
    std::vector<std::array<uint32_t, 8>> ClusterCutBoundary(const ClusterProduct &,
                                                            std::span<const uint32_t> cut);
} // namespace kpengine::resource
