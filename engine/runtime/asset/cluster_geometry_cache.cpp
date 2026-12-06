#include "cluster_geometry_cache.h"
#include <fstream>
#include <chrono>
#include "log/logger.h"
namespace kpengine::asset
{
    ClusterCacheLoad LoadClusterMeshCached(const data::MeshData &mesh, const std::filesystem::path &cache)
    {
        try
        {
            const auto started = std::chrono::steady_clock::now();
            const auto source = resource::ClusterSourceHash(mesh);
            const auto identity_done = std::chrono::steady_clock::now();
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
            if (product->vertices.size() != mesh.vertices.size() || product->sections.size() != mesh.sections.size())
                return {{}, "cluster source count mismatch"};
            for (size_t i = 0; i < product->sections.size(); ++i)
                if (product->sections[i].material != mesh.sections[i].material_index ||
                    product->sections[i].rescue_index_count != mesh.sections[i].index_count)
                    return {{}, "cluster source section mismatch"};
            const auto finished = std::chrono::steady_clock::now();
            const auto milliseconds = [](auto a, auto b)
            { return std::chrono::duration<double, std::milli>(b - a).count(); };
            KP_LOG("ModelLoadLog", LOG_LEVEL_INFO,
                   "Cooked cluster cache loaded in %.1f ms (identity %.1f ms, read/decode %.1f ms; metadata checks only)",
                   milliseconds(started, finished), milliseconds(started, identity_done), milliseconds(identity_done, finished));
            return {std::move(product), {}, std::make_shared<const std::vector<std::byte>>(std::move(bytes))};
        }
        catch (const std::exception &e)
        {
            return {{}, e.what()};
        }
    }
} // namespace kpengine::asset
