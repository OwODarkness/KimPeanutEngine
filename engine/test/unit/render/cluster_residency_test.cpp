#include <gtest/gtest.h>
#include "render/cluster_geometry/cluster_residency.h"
#include "../../support/fake_render_backend.h"
using namespace kpengine;
namespace
{
    asset::ClusterCacheLoad Product(float z = 0)
    {
        data::MeshData m;
        m.vertices = {{{0, 0, z}, {0, 0, 1}, {0, 0}, {1, 0, 0}, {0, 1, 0}},
                      {{1, 0, z}, {0, 0, 1}, {1, 0}, {1, 0, 0}, {0, 1, 0}},
                      {{0, 1, z}, {0, 0, 1}, {0, 1}, {1, 0, 0}, {0, 1, 0}}};
        m.indices = {0, 1, 2};
        m.sections = {{0, 3, 0}};
        auto p = std::make_shared<const resource::ClusterProduct>(resource::CookClusterGeometry(m));
        auto bytes = std::make_shared<const std::vector<std::byte>>(resource::SerializeClusterProduct(*p));
        return {p, {}, bytes};
    }
    render::MeshProxy Proxy()
    {
        render::MeshProxy p;
        p.handle = {7, 1};
        p.mesh = {9, 1};
        return p;
    }
} // namespace
TEST(ClusterResidency, PublishesCompleteGenerationAndRetiresReplacementOnlyAfterSerial)
{
    auto probe = std::make_shared<test::BackendProbe>();
    probe->compute_supported = true;
    test::FakeBackend backend(probe);
    render::ClusterResidency owner(backend);
    auto proxy = Proxy();
    auto p = Product();
    owner.Register(proxy.mesh, p);
    render::RenderCamera camera;
    render::ClusterReferenceSettings s;
    s.mode = s.Mode::Full;
    s.revision = 1;
    owner.Prepare(std::span(&proxy, 1), camera, {96, 96}, s);
    ASSERT_NE(owner.Find(proxy.handle), nullptr);
    auto first = owner.Status().generation;
    EXPECT_GT(owner.Status().scratch_bytes, 0);
    auto next = Product(.1f);
    owner.Register(proxy.mesh, next);
    ++s.revision;
    owner.Prepare(std::span(&proxy, 1), camera, {96, 96}, s);
    EXPECT_GT(owner.Status().generation, first);
    EXPECT_GT(owner.Status().retired_bytes, 0);
    probe->completed_submission_serial = 1;
    owner.Prepare(std::span(&proxy, 1), camera, {96, 96}, s);
    EXPECT_EQ(owner.Status().retired_bytes, 0);
    s.mode = render::ClusterReferenceSettings::Mode::Source;
    s.scratch_budget = 0;
    ++s.revision;
    owner.Prepare(std::span(&proxy, 1), camera, {96, 96}, s);
    EXPECT_GT(owner.Status().scratch_bytes, 0);
    owner.Prepare(std::span(&proxy, 1), camera, {96, 96}, s);
    EXPECT_EQ(owner.Status().scratch_bytes, 0);
    owner.Cleanup();
}
TEST(ClusterResidency, UploadFailurePreservesLastGoodAndBudgetRejectsWholeInstances)
{
    auto probe = std::make_shared<test::BackendProbe>();
    probe->compute_supported = true;
    test::FakeBackend backend(probe);
    render::ClusterResidency owner(backend);
    auto proxy = Proxy();
    owner.Register(proxy.mesh, Product());
    render::RenderCamera camera;
    render::ClusterReferenceSettings s;
    s.mode = s.Mode::Full;
    s.revision = 1;
    owner.Prepare(std::span(&proxy, 1), camera, {96, 96}, s);
    const auto generation = owner.Status().generation;
    s.reload = true;
    s.fail_upload = true;
    ++s.revision;
    owner.Prepare(std::span(&proxy, 1), camera, {96, 96}, s);
    ASSERT_NE(owner.Find(proxy.handle), nullptr);
    EXPECT_EQ(owner.Find(proxy.handle)->generation, generation);
    const auto creations = probe->storage_create_count;
    owner.Prepare(std::span(&proxy, 1), camera, {96, 96}, s);
    EXPECT_EQ(probe->storage_create_count, creations);
    s.reload = false;
    s.fail_upload = false;
    s.scratch_budget = 0;
    ++s.revision;
    owner.Prepare(std::span(&proxy, 1), camera, {96, 96}, s);
    EXPECT_EQ(owner.Find(proxy.handle), nullptr);
    EXPECT_EQ(owner.Status().admitted_instances, 0);
    s.scratch_budget = 64ull << 20;
    s.resident_budget = 0;
    ++s.revision;
    owner.Prepare(std::span(&proxy, 1), camera, {96, 96}, s);
    EXPECT_EQ(owner.Find(proxy.handle), nullptr);
    probe->completed_submission_serial = 1;
    owner.Prepare({}, camera, {96, 96}, s);
    EXPECT_EQ(owner.Status().retired_bytes, 0);
    owner.Cleanup();
}
TEST(ClusterResidency, UnsupportedBackendAndTransformRetainConventionalPath)
{
    auto probe = std::make_shared<test::BackendProbe>();
    test::FakeBackend backend(probe);
    render::ClusterResidency owner(backend);
    auto proxy = Proxy();
    owner.Register(proxy.mesh, Product());
    render::RenderCamera camera;
    render::ClusterReferenceSettings s;
    s.mode = s.Mode::Full;
    owner.Prepare(std::span(&proxy, 1), camera, {96, 96}, s);
    EXPECT_EQ(owner.Find(proxy.handle), nullptr);
    EXPECT_EQ(probe->storage_create_count, 0);
    probe->compute_supported = true;
    proxy.world_transform.scale_[0] = 2;
    owner.Prepare(std::span(&proxy, 1), camera, {96, 96}, s);
    EXPECT_EQ(owner.Find(proxy.handle), nullptr);
    EXPECT_EQ(probe->storage_create_count, 0);
    owner.Cleanup();
}
