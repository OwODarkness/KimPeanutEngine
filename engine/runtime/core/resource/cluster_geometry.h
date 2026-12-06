#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "asset/asset_product.h"
#include "data/mesh.h"

namespace kpengine::resource
{
    constexpr uint32_t kClusterInvalid = UINT32_MAX;
    constexpr uint32_t kClusterTerminal = 1;
    constexpr uint64_t kClusterProductMaxBytes = 512ull * 1024 * 1024;

    struct ClusterSphere
    {
        std::array<float, 3> center{};
        float radius = 0;
    };

    struct ClusterRecord
    {
        uint32_t first_index = 0, index_count = 0;
        uint32_t group = 0, refined_group = kClusterInvalid;
        uint32_t section = 0, material = 0, vertex_count = 0, flags = 0;
        ClusterSphere bounds;
    };

    struct ClusterGroup
    {
        uint32_t first_cluster = 0, cluster_count = 0, level = 0, flags = 0;
        ClusterSphere bounds;
        float error = 0;
    };

    struct ClusterSearchNode
    {
        uint32_t first_child = 0, child_count = 0, group = kClusterInvalid, flags = 0;
        ClusterSphere bounds;
        float error = 0;
    };

    struct ClusterSection
    {
        uint32_t source_section = 0, material = 0;
        uint32_t first_cluster = 0, cluster_count = 0, first_group = 0, group_count = 0;
        uint32_t first_root = 0, root_count = 0, rescue_first_index = 0, rescue_index_count = 0;
        std::array<float, 3> minimum{}, maximum{};
    };

    struct ClusterCookSettings
    {
        uint32_t max_triangles = 128, max_vertices = 128, group_size = 16, max_depth = 32;
        float simplify_ratio = 0.5f;
        uint64_t max_product_bytes = kClusterProductMaxBytes;
    };

    struct ClusterProduct
    {
        asset::ContentHash source_hash, settings_hash, dependency_hash;
        std::vector<data::Vertex> vertices;
        std::vector<uint32_t> indices;
        std::vector<ClusterRecord> clusters;
        std::vector<ClusterGroup> groups;
        std::vector<ClusterSearchNode> nodes;
        std::vector<ClusterSection> sections;
        std::vector<uint32_t> roots;
    };

    asset::ContentHash ClusterSettingsHash(const ClusterCookSettings &settings);
    asset::ContentHash ClusterDependencyHash();
    asset::ContentHash ClusterSourceHash(const data::MeshData &mesh);
    asset::ContentHash ClusterCacheKey(asset::ContentHash source, const ClusterCookSettings &settings);
    ClusterProduct CookClusterGeometry(const data::MeshData &mesh,
        const ClusterCookSettings &settings = {}, asset::ContentHash source = {});
    void ValidateClusterProduct(const ClusterProduct &product,
                                const data::MeshData *source = nullptr);
    // Reuse structural proof from deserialization; verify only source identity/coverage.
    void ValidateClusterSourceCoverage(const ClusterProduct &validated_product, const data::MeshData &source);
    uint64_t ClusterProductByteCount(const ClusterProduct &product);
    std::vector<std::byte> SerializeClusterProduct(const ClusterProduct &product);
    ClusterProduct DeserializeClusterProduct(std::span<const std::byte> bytes);
}
