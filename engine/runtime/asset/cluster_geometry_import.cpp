#include "cluster_geometry_import.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif

#include "assimp_model_decoder.h"

namespace kpengine::asset
{
    namespace
    {
        std::vector<std::byte> ReadProduct(const std::filesystem::path &path)
        {
            std::ifstream file(path, std::ios::binary | std::ios::ate);
            if (!file) throw std::runtime_error("cannot open cluster cache product");
            const auto size = file.tellg();
            if (size < 256 || uint64_t(size) > resource::kClusterProductMaxBytes)
                throw std::runtime_error("cluster cache product length rejected");
            std::vector<std::byte> bytes(static_cast<size_t>(size));
            file.seekg(0);
            if (!file.read(reinterpret_cast<char *>(bytes.data()), size)) throw std::runtime_error("cluster product read failed");
            return bytes;
        }
        struct StagingDirectory
        {
            std::filesystem::path path;
            explicit StagingDirectory(std::filesystem::path value) : path(std::move(value)) {}
            StagingDirectory(const StagingDirectory &) = delete;
            StagingDirectory &operator=(const StagingDirectory &) = delete;
            ~StagingDirectory() { std::error_code error; std::filesystem::remove_all(path, error); }
        };
        StagingDirectory Stage(const std::filesystem::path &cache)
        {
            static std::atomic<uint64_t> sequence{0};
            for (unsigned i = 0; i < 16; ++i)
            {
                auto path = cache / (".cg-stage-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                                     "-" + std::to_string(sequence.fetch_add(1)));
                if (std::filesystem::create_directory(path)) return StagingDirectory{std::move(path)};
            }
            throw std::runtime_error("cannot reserve cluster staging directory");
        }
        void CheckIdentity(const resource::ClusterProduct &p, ContentHash source,
                           const resource::ClusterCookSettings &settings)
        {
            if (p.source_hash != source || p.settings_hash != resource::ClusterSettingsHash(settings) ||
                p.dependency_hash != resource::ClusterDependencyHash())
                throw std::runtime_error("cluster cache identity mismatch");
            if (resource::ClusterProductByteCount(p) > settings.max_product_bytes)
                throw std::runtime_error("cluster cache product exceeds requested budget");
        }
    }

    ClusterImportReport CookClusterMeshCached(const data::MeshData &mesh, ContentHash source,
        const std::filesystem::path &cache, const resource::ClusterCookSettings &settings, bool force)
    {
        ClusterImportReport result;
        const auto geometry = resource::ClusterSourceHash(mesh);
        source = source == ContentHash{} ? geometry : Sha256(source.ToHex() + geometry.ToHex());
        result.cache_key = resource::ClusterCacheKey(source, settings);
        std::filesystem::create_directories(cache);
        result.product_path = cache / (result.cache_key.ToHex() + ".cgeo");
        result.source_vertices = mesh.vertices.size(); result.source_triangles = mesh.indices.size() / 3;
        result.source_bytes = mesh.vertices.size() * 56ull + mesh.indices.size() * 4ull + mesh.sections.size() * 12ull;
        const auto started = std::chrono::steady_clock::now();
        resource::ClusterProduct product;
        if (!force && std::filesystem::exists(result.product_path))
        {
            const auto bytes = ReadProduct(result.product_path);
            product = resource::DeserializeClusterProduct(bytes);
            CheckIdentity(product, source, settings);
            result.cache_hit = true;
        }
        else
        {
            product = resource::CookClusterGeometry(mesh, settings, source);
            const auto bytes = resource::SerializeClusterProduct(product);
            auto stage = Stage(cache);
            const auto staged_file = stage.path / "product.cgeo";
            {
                std::ofstream file(staged_file, std::ios::binary | std::ios::trunc);
                file.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                file.flush(); if (!file) throw std::runtime_error("cluster staging write failed");
            }
            // Immutable hard-link publication cannot replace a concurrent winner.
            std::error_code error;
            std::filesystem::create_hard_link(staged_file, result.product_path, error);
            if (error)
            {
                if (!std::filesystem::exists(result.product_path))
                    throw std::runtime_error("cluster immutable publication failed: " + error.message());
                const auto existing = ReadProduct(result.product_path);
                if (existing != bytes) throw std::runtime_error("cluster publication collision/corrupt existing product");
            }
        }
        result.cook_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        result.product_bytes = resource::ClusterProductByteCount(product);
        result.clusters = product.clusters.size(); result.groups = product.groups.size(); result.nodes = product.nodes.size();
        for (const auto &group : product.groups)
        {
            result.levels = std::max(result.levels, group.level + 1);
            if (group.flags & resource::kClusterTerminal) ++result.terminal_groups;
        }
#if defined(_WIN32)
        PROCESS_MEMORY_COUNTERS counters{};
        if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
            result.peak_working_set_bytes = counters.PeakWorkingSetSize;
#endif
        return result;
    }

    ClusterImportReport CookClusterSource(const std::filesystem::path &source,
        const std::filesystem::path &cache, const resource::ClusterCookSettings &settings, bool force)
    {
        AssimpModelDecoder decoder;
        auto document = decoder.Decode(source);
        for (const auto &material : document.materials)
            if (material.alpha_mode != ImportedAlphaMode::Opaque)
                throw std::runtime_error("cluster source has masked/blended material; conventional fallback required");
        std::vector<SourceFingerprintInput> dependencies;
        for (const auto &dependency : document.source_dependencies)
            dependencies.push_back({dependency.path, dependency.resolved_path.empty()
                ? Sha256(dependency.embedded_bytes) : Sha256File(dependency.resolved_path)});
        data::MeshData mesh;
        mesh.vertices = std::move(document.mesh.vertices); mesh.indices = std::move(document.mesh.indices);
        mesh.sections = std::move(document.mesh.sections);
        auto result = CookClusterMeshCached(mesh, HashSourcePackage(dependencies), cache, settings, force);
        for (const auto &dependency : document.source_dependencies)
            if (!dependency.resolved_path.empty()) result.source_file_bytes += std::filesystem::file_size(dependency.resolved_path);
        return result;
    }
}
