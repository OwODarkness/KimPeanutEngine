#pragma once
#include <filesystem>
#include <memory>
#include "resource/cluster_geometry.h"
namespace kpengine::asset
{
    struct ClusterCacheLoad
    {
        std::shared_ptr<const resource::ClusterProduct> product;
        std::string diagnostic;
        std::shared_ptr<const std::vector<std::byte>> serialized;
    };
    ClusterCacheLoad LoadClusterMeshCached(const data::MeshData &, const std::filesystem::path &cache);
} // namespace kpengine::asset
