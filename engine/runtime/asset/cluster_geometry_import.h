#pragma once

#include <filesystem>
#include "asset_product.h"
#include "resource/cluster_geometry.h"

namespace kpengine::asset
{
    struct ClusterImportReport
    {
        std::filesystem::path product_path;
        ContentHash cache_key;
        uint64_t source_bytes = 0, source_file_bytes = 0, product_bytes = 0, peak_working_set_bytes = 0;
        uint64_t source_vertices = 0, source_triangles = 0, clusters = 0, groups = 0, nodes = 0;
        uint32_t levels = 0, terminal_groups = 0;
        double cook_seconds = 0;
        bool cache_hit = false;
    };

    ClusterImportReport CookClusterMeshCached(const data::MeshData &mesh, ContentHash source,
        const std::filesystem::path &cache, const resource::ClusterCookSettings &settings = {}, bool force = false);
    ClusterImportReport CookClusterSource(const std::filesystem::path &source,
        const std::filesystem::path &cache, const resource::ClusterCookSettings &settings = {}, bool force = false);
}
