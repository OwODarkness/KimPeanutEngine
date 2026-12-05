#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <random>

#include "render/light/clustered_lighting.h"
#include "render/render_camera.h"

using namespace kpengine;
using namespace kpengine::render;

TEST(ClusteredLightingTest, RectangleEmitterRemainsGlobalInsteadOfUsingAnIncorrectCenterSphere)
{
    RenderCamera camera; camera.SetAspect(1.5f); camera.SetFOV(65);
    const auto camera_data = camera.GetCameraData();
    ClusterLightingView view{camera_data.view.Transpose(), camera_data.proj.Transpose(), 600, 400, .1f, 80, false};
    std::vector<LightGpuData> lights(12);
    for (auto &light : lights)
    { light.enabled = 1; light.type = static_cast<uint32_t>(LightGpuType::Point); light.position_range = {0, 0, -3, 2}; }
    lights[0].direction_inner_cone.w_ = 1;
    const auto data = BuildClusteredLighting(lights, view, {});
    ASSERT_EQ(data.header.identity[3], 1);
    ASSERT_EQ(data.header.grid[3], 1);
    ASSERT_FALSE(data.words.empty()); EXPECT_EQ(data.words.front(), 0);
}

namespace
{
    ClusterLightingView View(bool orthographic = false)
    {
        RenderCamera camera;
        camera.SetPosition({2, 1, 4});
        camera.SetRotation({5, -80, 0});
        camera.SetAspect(1.5f);
        camera.SetFOV(65);
        camera.SetNearPlane(0.1f);
        camera.SetFarPlane(80);
        camera.SetProjectionMode(orthographic ? CameraProjectionMode::Orthographic
                                              : CameraProjectionMode::Perspective);
        const auto data = camera.GetCameraData();
        return {data.view.Transpose(), data.proj.Transpose(), 600, 400, 0.1f, 80, orthographic};
    }

    std::vector<LightGpuData> Lights(const ClusterLightingView &view, size_t count = 96)
    {
        std::mt19937 random(42);
        std::uniform_real_distribution<float> xy(-12, 12), depth(-50, -0.05f), range(0.2f, 8);
        const auto inverse_view = view.view.Inverse();
        std::vector<LightGpuData> lights(count);
        for (size_t i = 0; i < count; ++i)
        {
            auto point = inverse_view * Vector4f{xy(random), xy(random), depth(random), 1};
            point = point / point.w_;
            lights[i].position_range = {point.x_, point.y_, point.z_, range(random)};
            lights[i].type = static_cast<uint32_t>(i % 2 ? LightGpuType::Spot : LightGpuType::Point);
            lights[i].enabled = i % 7 != 0;
        }
        return lights;
    }

    void CheckConservative(bool orthographic, bool jitter)
    {
        auto view = View(orthographic);
        if (jitter) view.projection[0][2] += 0.002f;
        auto lights = Lights(view);
        const auto data = BuildClusteredLighting(lights, view, {});
        ASSERT_EQ(data.header.identity[3], 1);
        const auto inverse_projection = view.projection.Inverse();
        const auto inverse_view = view.view.Inverse();
        size_t contributions = 0;
        for (float depth : {0.10001f, 0.2f, 1.0f, 3.0f, 8.0f, 15.0f, 30.0f, 79.99f})
        for (float x : {-0.9999f, -0.8f, -0.6f, -0.3f, -0.1f, 0.0f, 0.2f, 0.4f, 0.6f, 0.9999f})
        for (float y : {-0.9999f, -0.5f, -0.25f, 0.0f, 0.25f, 0.6f, 0.9999f})
        {
            auto a = inverse_projection * Vector4f{x, y, -1, 1};
            auto b = inverse_projection * Vector4f{x, y, 1, 1};
            a = a / a.w_; b = b / b.w_;
            const auto point = a + (b - a) * ((-depth - a.z_) / (b.z_ - a.z_));
            auto world = inverse_view * point;
            world = world / world.w_;
            const Vector3f position{world.x_, world.y_, world.z_};
            const auto cluster = FindLightingCluster(data, position);
            ASSERT_TRUE(cluster.has_value()) << "sample=" << x << "," << y << "," << depth;
            const auto candidates = data.LocalCandidates(*cluster);
            ASSERT_TRUE(candidates.has_value());
            for (uint32_t i = 0; i < lights.size(); ++i)
            {
                const auto &l = lights[i];
                const Vector3f center{l.position_range.x_, l.position_range.y_, l.position_range.z_};
                if (l.enabled && (position - center).SquareLength() < l.position_range.w_ * l.position_range.w_)
                {
                    ++contributions;
                    ASSERT_NE(std::find(candidates->begin(), candidates->end(), i), candidates->end());
                }
            }
        }
        EXPECT_GT(contributions, 50);
    }
}

TEST(ClusteredLightingTest, PerspectiveCandidatesConservativelyCoverContributionSamples)
{ CheckConservative(false, false); }
TEST(ClusteredLightingTest, OrthographicCandidatesConservativelyCoverContributionSamples)
{ CheckConservative(true, false); }
TEST(ClusteredLightingTest, JitteredCandidatesConservativelyCoverContributionSamples)
{ CheckConservative(false, true); }

TEST(ClusteredLightingTest, DirectionalsAreGlobalAndDisabledLightsAreExcluded)
{
    const auto view = View();
    auto lights = Lights(view);
    lights[0].type = static_cast<uint32_t>(LightGpuType::Directional);
    lights[0].enabled = 1;
    const auto data = BuildClusteredLighting(lights, view, {});
    ASSERT_EQ(data.header.grid[3], 1);
    EXPECT_EQ(data.words[0], 0);
    const auto cells = data.header.grid[0] * data.header.grid[1] * data.header.grid[2];
    for (uint32_t i = 0; i < cells; ++i)
        if (const auto candidates = data.LocalCandidates(i))
            for (const auto index : *candidates) EXPECT_TRUE(index != 0 && lights[index].enabled);
}

TEST(ClusteredLightingTest, PerCellAndTotalBudgetOverflowSelectFullListFallback)
{
    const auto view = View();
    auto lights = Lights(view);
    for (auto &light : lights) { light.enabled = 1; light.position_range.w_ = 1000; }
    ClusterLightingSettings settings;
    settings.max_lights_per_cluster = 32;
    auto data = BuildClusteredLighting(lights, view, settings);
    EXPECT_GT(data.overflowed_clusters, 0);
    EXPECT_FALSE(data.LocalCandidates(0));
    settings.max_lights_per_cluster = 128;
    settings.max_indices = 1;
    data = BuildClusteredLighting(lights, view, settings);
    EXPECT_GT(data.overflowed_clusters, 0);
    EXPECT_FALSE(data.LocalCandidates(0));
    EXPECT_EQ(data.words.size(), data.header.offsets[2]);
}

TEST(ClusteredLightingTest, InvalidDomainAndSmallLightSetsUseSameCapacityBruteForce)
{
    auto view = View();
    auto lights = Lights(view);
    for (const auto count : {0u, 1u, 8u})
        EXPECT_EQ(BuildClusteredLighting(std::span(lights).first(count), view, {}).header.identity[3], 0);
    view.near_depth = 0;
    auto data = BuildClusteredLighting(lights, view, {});
    EXPECT_EQ(data.header.identity[1], lights.size());
    EXPECT_FALSE(data.header.identity[3]);
    view = View(); view.projection = Matrix4f::Zero();
    EXPECT_FALSE(BuildClusteredLighting(lights, view, {}).header.identity[3]);
    view = View(); view.width = UINT32_MAX;
    EXPECT_FALSE(BuildClusteredLighting(lights, view, {}).header.identity[3]);
}

TEST(ClusteredLightingTest, OutsideDepthAndScreenDomainUseFullList)
{
    const auto view = View();
    const auto data = BuildClusteredLighting(Lights(view), view, {});
    const auto inverse_view = view.view.Inverse();
    for (const auto position : {Vector3f{0, 0, 1}, Vector3f{0, 0, -0.01f},
                               Vector3f{0, 0, -81}, Vector3f{1000, 0, -1}})
    {
        auto world = inverse_view * Vector4f{position, 1};
        world = world / world.w_;
        EXPECT_FALSE(FindLightingCluster(data, {world.x_, world.y_, world.z_}));
    }
}

TEST(ClusteredLightingTest, PackedStorageRetainsVersionStrideAndAllExpandedLights)
{
    const auto view = View();
    const auto lights = Lights(view, 256);
    const auto data = BuildClusteredLighting(lights, view, {});
    const auto bytes = data.Pack(lights);
    EXPECT_EQ(bytes.size(), kClusterStoragePrefix + data.words.size() * 4);
    ClusterLightingHeader header;
    std::memcpy(&header, bytes.data(), sizeof(header));
    EXPECT_EQ(header.identity[0], 2);
    EXPECT_EQ(header.identity[1], 256);
    EXPECT_EQ(std::memcmp(bytes.data() + sizeof(header), lights.data(), lights.size() * sizeof(LightGpuData)), 0);
    EXPECT_EQ(sizeof(LightGpuData), 96);
}

TEST(ClusteredLightingTest, ExactInputReuseInvalidatesForMotionProjectionResizeAndPolicy)
{
    ClusteredLighting owner;
    auto view = View(); auto lights = Lights(view); ClusterLightingSettings settings;
    owner.Prepare(lights, view, settings); EXPECT_FALSE(owner.Reused());
    owner.Prepare(lights, view, settings); EXPECT_TRUE(owner.Reused());
    lights[1].position_range.x_ += 1;
    owner.Prepare(lights, view, settings); EXPECT_FALSE(owner.Reused());
    view.projection[0][2] += 0.001f;
    owner.Prepare(lights, view, settings); EXPECT_FALSE(owner.Reused());
    ++view.width;
    owner.Prepare(lights, view, settings); EXPECT_FALSE(owner.Reused());
    settings.enabled = false;
    EXPECT_FALSE(owner.Prepare(lights, view, settings).header.identity[3]);
    EXPECT_FALSE(owner.Reused());
    owner.Prepare(lights, view, settings); EXPECT_TRUE(owner.Reused());
}

TEST(ClusteredLightingTest, ExpandedEncodingCompactsInvalidRecordsAndReportsBoundedAdmission)
{
    std::vector<Light> lights(150);
    for (auto &light : lights) { light.desc.type = LightType::Point; light.desc.type_data = PointLightData{}; }
    lights[0].desc.intensity = -1;
    const auto records = BuildLightGpuRecords(lights, {}, 128);
    EXPECT_EQ(records.size(), 128);
    EXPECT_EQ(records.front().type, static_cast<uint32_t>(LightGpuType::Point));
    EXPECT_TRUE(BuildLightGpuRecords(lights, {}, 0).empty());
}
