#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <set>

#include "asset/cluster_geometry_import.h"
#include "asset/cluster_geometry_cache.h"
#include "resource/cluster_geometry.h"

namespace
{
    using namespace kpengine;
    data::MeshData Grid(uint32_t width = 20)
    {
        data::MeshData mesh;
        for (uint32_t y = 0; y <= width; ++y) for (uint32_t x = 0; x <= width; ++x)
        {
            const float u = float(x) / width, v = float(y) / width;
            mesh.vertices.push_back({{u, v, .1f * std::sin(u * 4) * std::cos(v * 4)}, {0, 0, 1},
                                     {u, v}, {1, 0, 0}, {0, 1, 0}});
        }
        for (uint32_t y = 0; y < width; ++y) for (uint32_t x = 0; x < width; ++x)
        {
            const uint32_t a = y * (width + 1) + x, b = a + 1, c = a + width + 1, d = c + 1;
            mesh.indices.insert(mesh.indices.end(), {a, b, c, c, b, d});
        }
        mesh.sections.push_back({0, uint32_t(mesh.indices.size()), 0}); return mesh;
    }
    using Edge = std::pair<uint32_t, uint32_t>;
    std::set<Edge> Boundary(std::span<const uint32_t> indices)
    {
        std::map<Edge, uint32_t> edges;
        for (size_t i = 0; i < indices.size(); i += 3) for (size_t k = 0; k < 3; ++k)
        {
            const auto a = indices[i + k], b = indices[i + (k + 1) % 3];
            ++edges[{std::min(a, b), std::max(a, b)}];
        }
        std::set<Edge> result;
        for (const auto &[edge, count] : edges) if (count == 1) result.insert(edge);
        return result;
    }
    void CheckBordersAtLevelCuts(const resource::ClusterProduct &p, const data::MeshData &source)
    {
        const auto expected = Boundary(source.indices);
        uint32_t levels = 0; for (const auto &g : p.groups) levels = std::max(levels, g.level + 1);
        for (uint32_t level = 0; level <= levels; ++level)
        {
            std::vector<uint32_t> cut;
            for (const auto &c : p.clusters)
            {
                const auto &g = p.groups[c.group];
                if ((g.level >= level || (g.flags & resource::kClusterTerminal)) &&
                    (c.refined_group == resource::kClusterInvalid || p.groups[c.refined_group].level < level))
                    cut.insert(cut.end(), p.indices.begin() + c.first_index, p.indices.begin() + c.first_index + c.index_count);
            }
            const auto actual = Boundary(cut);
            for (auto edge : expected) EXPECT_TRUE(actual.contains(edge)) << "level " << level;
        }
    }
    void Put32(std::vector<std::byte> &bytes, size_t at, uint32_t value)
    {
        for (unsigned k = 0; k < 4; ++k) bytes.at(at + k) = std::byte(value >> (k * 8));
    }
    uint64_t Get64(const std::vector<std::byte> &bytes, size_t at)
    {
        uint64_t value = 0;
        for (unsigned k = 0; k < 8; ++k) value |= uint64_t(bytes.at(at + k)) << (k * 8);
        return value;
    }
    void Rehash(std::vector<std::byte> &bytes)
    {
        const auto digest = asset::Sha256(std::span<const std::byte>(bytes).subspan(256));
        for (size_t k = 0; k < digest.bytes.size(); ++k) bytes[112 + k] = std::byte(digest.bytes[k]);
    }
}

TEST(ClusterCooker, DeterministicCompatibleRegroupingAndOwnedCallbackData)
{
    const auto mesh = Grid();
    auto product = resource::CookClusterGeometry(mesh);
    ASSERT_TRUE(std::any_of(product.groups.begin(), product.groups.end(), [](const auto &g) { return g.level > 0; }));
    resource::ValidateClusterProduct(product, &mesh);
    CheckBordersAtLevelCuts(product, mesh);
    const auto bytes = resource::SerializeClusterProduct(product);
    const auto another = resource::CookClusterGeometry(Grid(12));
    EXPECT_FALSE(another.clusters.empty());
    EXPECT_EQ(bytes, resource::SerializeClusterProduct(product));
    EXPECT_EQ(bytes, resource::SerializeClusterProduct(resource::CookClusterGeometry(mesh)));
    EXPECT_EQ(bytes, resource::SerializeClusterProduct(resource::DeserializeClusterProduct(bytes)));
}

TEST(ClusterCooker, SectionsSeamsAndCoincidentDisconnectedSheetsStayDistinct)
{
    auto mesh = Grid(12);
    const auto vertices = mesh.vertices.size(), indices = mesh.indices.size();
    const auto original_vertices = mesh.vertices; const auto original_indices = mesh.indices;
    for (auto v : original_vertices) { v.normal = {0, 1, 0}; v.tex_coord.x_ += 1; mesh.vertices.push_back(v); }
    for (auto i : original_indices) mesh.indices.push_back(i + uint32_t(vertices));
    mesh.sections.push_back({uint32_t(indices), uint32_t(indices), 7});
    const auto product = resource::CookClusterGeometry(mesh);
    resource::ValidateClusterProduct(product, &mesh);
    for (const auto &c : product.clusters) for (uint32_t i = 0; i < c.index_count; ++i)
        EXPECT_EQ(product.indices[c.first_index + i] < vertices, c.section == 0);
    EXPECT_EQ(product.sections[1].material, 7u);
    CheckBordersAtLevelCuts(product, mesh);
}

TEST(ClusterCooker, ThinSheetsCannotCreateTrianglesBetweenComponents)
{
    auto mesh = Grid(12);
    const auto count = uint32_t(mesh.vertices.size());
    const auto original = mesh.vertices; const auto indices = mesh.indices;
    for (auto v : original) { v.position.z_ += .02f; mesh.vertices.push_back(v); }
    for (auto i : indices) mesh.indices.push_back(i + count);
    mesh.sections[0].index_count = uint32_t(mesh.indices.size());
    const auto product = resource::CookClusterGeometry(mesh);
    for (size_t i = 0; i < product.indices.size(); i += 3)
    {
        EXPECT_EQ(product.indices[i] < count, product.indices[i + 1] < count);
        EXPECT_EQ(product.indices[i] < count, product.indices[i + 2] < count);
    }
}

TEST(ClusterCooker, EmptyAndStalledSingleTriangleRemainExplicit)
{
    const data::MeshData empty;
    EXPECT_TRUE(resource::DeserializeClusterProduct(resource::SerializeClusterProduct(resource::CookClusterGeometry(empty))).groups.empty());
    auto mesh = Grid(1); mesh.indices.resize(3); mesh.sections[0].index_count = 3;
    const auto product = resource::CookClusterGeometry(mesh);
    ASSERT_EQ(product.groups.size(), 1u);
    EXPECT_EQ(product.groups[0].flags, resource::kClusterTerminal);
    EXPECT_EQ(product.sections[0].rescue_index_count, 3u);
}

TEST(ClusterCooker, RejectsMalformedSourcesAndBoundedPolicyFailures)
{
    auto mesh = Grid(2); mesh.vertices[0].normal.x_ = std::numeric_limits<float>::quiet_NaN();
    EXPECT_THROW(resource::CookClusterGeometry(mesh), std::runtime_error);
    mesh = Grid(2); mesh.indices[0] = UINT32_MAX;
    EXPECT_THROW(resource::CookClusterGeometry(mesh), std::runtime_error);
    mesh = Grid(2); mesh.indices.pop_back();
    EXPECT_THROW(resource::CookClusterGeometry(mesh), std::runtime_error);
    mesh = Grid(2); mesh.sections.push_back(mesh.sections[0]);
    EXPECT_THROW(resource::CookClusterGeometry(mesh), std::runtime_error);
    mesh = Grid(2); mesh.materials.resize(1); mesh.materials[0].alpha_blended = true;
    EXPECT_THROW(resource::CookClusterGeometry(mesh), std::runtime_error);
    resource::ClusterCookSettings settings; settings.max_product_bytes = 256;
    EXPECT_THROW(resource::CookClusterGeometry(Grid(2), settings), std::runtime_error);
    settings = {}; settings.max_depth = 1;
    EXPECT_THROW(resource::CookClusterGeometry(Grid(), settings), std::runtime_error);
}

TEST(ClusterProduct, RejectsTruncatedOverlappingUnknownAndCorruptContainers)
{
    const auto canonical = resource::SerializeClusterProduct(resource::CookClusterGeometry(Grid(2)));
    for (size_t size : {size_t(0), size_t(8), size_t(255), canonical.size() - 1})
        EXPECT_THROW(resource::DeserializeClusterProduct(std::span(canonical).first(size)), std::runtime_error);
    auto changed = canonical; Put32(changed, 8, 2);
    EXPECT_THROW(resource::DeserializeClusterProduct(changed), std::runtime_error);
    changed = canonical; Put32(changed, 144, 2);
    EXPECT_THROW(resource::DeserializeClusterProduct(changed), std::runtime_error);
    changed = canonical; Put32(changed, 184, 0);
    EXPECT_THROW(resource::DeserializeClusterProduct(changed), std::runtime_error);
    changed = canonical; changed[240] = std::byte{1};
    EXPECT_THROW(resource::DeserializeClusterProduct(changed), std::runtime_error);
    changed = canonical; changed.back() ^= std::byte{1};
    EXPECT_THROW(resource::DeserializeClusterProduct(changed), std::runtime_error);
}

TEST(ClusterProduct, RejectsValidHashWithForgedLinksCountsAndReservedFields)
{
    const auto canonical = resource::SerializeClusterProduct(resource::CookClusterGeometry(Grid()));
    auto changed = canonical; const auto clusters = size_t(Get64(changed, 200));
    Put32(changed, clusters + 12, 0); Rehash(changed);
    EXPECT_THROW(resource::DeserializeClusterProduct(changed), std::runtime_error);
    changed = canonical; Put32(changed, clusters + 24, 0); Rehash(changed);
    EXPECT_THROW(resource::DeserializeClusterProduct(changed), std::runtime_error);
    changed = canonical; changed[clusters + 48] = std::byte{1}; Rehash(changed);
    EXPECT_THROW(resource::DeserializeClusterProduct(changed), std::runtime_error);
    auto product = resource::DeserializeClusterProduct(canonical);
    product.nodes[product.roots[0]].child_count = 1;
    EXPECT_THROW(resource::ValidateClusterProduct(product), std::runtime_error);
    product = resource::DeserializeClusterProduct(canonical);
    product.sections[0].maximum[0] = product.sections[0].minimum[0] - 1;
    EXPECT_THROW(resource::ValidateClusterProduct(product), std::runtime_error);
}

TEST(ClusterProduct, CacheIdentityChangesWithSourceSettingsAndDependency)
{
    const auto mesh = Grid(2); auto changed = mesh; changed.vertices[0].tex_coord.x_ += .25f;
    resource::ClusterCookSettings settings;
    const auto key = resource::ClusterCacheKey(resource::ClusterSourceHash(mesh), settings);
    EXPECT_NE(key, resource::ClusterCacheKey(resource::ClusterSourceHash(changed), settings));
    settings.simplify_ratio = .6f;
    EXPECT_NE(key, resource::ClusterCacheKey(resource::ClusterSourceHash(mesh), settings));
    auto product = resource::CookClusterGeometry(mesh); product.dependency_hash = {};
    EXPECT_THROW(resource::SerializeClusterProduct(product), std::runtime_error);
}

TEST(ClusterProduct, TransactionalRecookPreservesLastGoodAndReusesVerifiedCache)
{
    const auto cache = std::filesystem::temp_directory_path() /
        ("kp-cg1-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code e; std::filesystem::remove_all(path, e); } } cleanup{cache};
    const auto mesh = Grid(2); const auto source = resource::ClusterSourceHash(mesh);
    const auto first = asset::CookClusterMeshCached(mesh, source, cache);
    EXPECT_FALSE(first.cache_hit);
    const auto hash = asset::Sha256File(first.product_path);
    EXPECT_TRUE(asset::CookClusterMeshCached(mesh, source, cache).cache_hit);
    EXPECT_FALSE(asset::CookClusterMeshCached(mesh, source, cache, {}, true).cache_hit);
    EXPECT_EQ(hash, asset::Sha256File(first.product_path));
    auto invalid = mesh; invalid.vertices[0].position.x_ = std::numeric_limits<float>::infinity();
    EXPECT_THROW(asset::CookClusterMeshCached(invalid, source, cache, {}, true), std::runtime_error);
    EXPECT_EQ(hash, asset::Sha256File(first.product_path));
    auto changed = mesh; changed.vertices[0].tex_coord.x_ += .125f;
    const auto updated = asset::CookClusterMeshCached(changed, source, cache);
    EXPECT_NE(first.cache_key, updated.cache_key);
    EXPECT_FALSE(updated.cache_hit);
    for (const auto &entry : std::filesystem::directory_iterator(cache)) EXPECT_EQ(entry.path().extension(), ".cgeo");
}

TEST(ClusterCooker, NonmanifoldFansKeepSourceTrianglesAndTerminateWithoutRepair)
{
    auto mesh = Grid(2);
    mesh.indices = {0, 1, 2, 1, 0, 3, 0, 1, 4}; mesh.sections[0].index_count = 9;
    const auto product = resource::CookClusterGeometry(mesh);
    resource::ValidateClusterProduct(product, &mesh);
    ASSERT_EQ(product.groups.size(), 1u);
    EXPECT_EQ(product.groups[0].flags, resource::kClusterTerminal);
    EXPECT_EQ(product.vertices, mesh.vertices);
    EXPECT_EQ(product.sections[0].rescue_index_count, 9u);
}

TEST(ClusterCooker, PreservesRasterDegenerateSourceTrianglesWithoutFiltering)
{
    auto mesh = Grid(1); mesh.indices = {0, 0, 0}; mesh.sections[0].index_count = 3;
    const auto product = resource::CookClusterGeometry(mesh);
    resource::ValidateClusterProduct(product, &mesh);
    ASSERT_EQ(product.clusters.size(), 1u);
    EXPECT_EQ(product.clusters[0].vertex_count, 1u);
    EXPECT_EQ(product.indices, mesh.indices);
    EXPECT_EQ(product.groups[0].flags, resource::kClusterTerminal);
    EXPECT_NO_THROW(resource::DeserializeClusterProduct(resource::SerializeClusterProduct(product)));
}

TEST(ClusterProduct, RuntimeCacheLoadsDecodedIdentityWithoutCookingAndRejectsCorruption)
{
    const auto mesh=Grid();
    const auto path=std::filesystem::temp_directory_path()/("kp-cg3-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto cooked=asset::CookClusterMeshCached(mesh,{},path);
    const auto loaded=asset::LoadClusterMeshCached(mesh,path);
    ASSERT_TRUE(loaded.product)<<loaded.diagnostic;ASSERT_TRUE(loaded.serialized);
    auto changed=mesh;changed.vertices[0].position.x_+=.01f;
    EXPECT_FALSE(asset::LoadClusterMeshCached(changed,path).product);
    {std::fstream file(cooked.product_path,std::ios::binary|std::ios::in|std::ios::out);file.put('X');}
    EXPECT_FALSE(asset::LoadClusterMeshCached(mesh,path).product);
    std::filesystem::remove_all(path);
}

TEST(ClusterProduct, DecodesWithMetadataChecksWithoutReauditingClusterGeometry)
{
    auto bytes = resource::SerializeClusterProduct(resource::CookClusterGeometry(Grid(2)));
    const auto clusters = size_t(Get64(bytes, 200));
    Put32(bytes, clusters + 24, 1); Rehash(bytes);
    EXPECT_NO_THROW(resource::DeserializeClusterProduct(bytes));
    const auto indices = size_t(Get64(bytes, 192));
    Put32(bytes, indices, UINT32_MAX); Rehash(bytes);
    EXPECT_THROW(resource::DeserializeClusterProduct(bytes), std::runtime_error);
}
