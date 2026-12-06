#include "cluster_geometry_cache.h"
#include <fstream>
namespace kpengine::asset
{
    ClusterCacheLoad LoadClusterMeshCached(const data::MeshData &mesh, const std::filesystem::path &cache)
    {
        try
        {
            const auto source = resource::ClusterSourceHash(mesh);
            const auto path = cache / (resource::ClusterCacheKey(source, {}).ToHex() + ".cgeo");
            if (!std::filesystem::exists(path))
                return {{}, "no cooked product for decoded mesh revision"};
            std::ifstream file(path, std::ios::binary | std::ios::ate);
            const auto size = file.tellg();
            if (!file || size < 256 || uint64_t(size) > resource::kClusterProductMaxBytes)
                return {{}, "cluster cache length rejected"};
            std::vector<std::byte> bytes(static_cast<size_t>(size));
            file.seekg(0);
            if (!file.read(reinterpret_cast<char *>(bytes.data()), size))
                return {{}, "cluster cache read failed"};
            auto product =
                std::make_shared<resource::ClusterProduct>(resource::DeserializeClusterProduct(bytes));
            if (product->source_hash != source ||
                product->settings_hash != resource::ClusterSettingsHash({}) ||
                product->dependency_hash != resource::ClusterDependencyHash())
                return {{}, "cluster cache revision mismatch"};
            resource::ValidateClusterSourceCoverage(*product, mesh);
            return {std::move(product), {}, std::make_shared<const std::vector<std::byte>>(std::move(bytes))};
        }
        catch (const std::exception &e)
        {
            return {{}, e.what()};
        }
    }
} // namespace kpengine::asset
