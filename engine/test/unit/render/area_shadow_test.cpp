#include <gtest/gtest.h>
#include "render/passes/area_shadow_pass.h"
#include "render/render_pass_declaration.h"
#include "render/render_graph/pipeline_composition.h"
#include "render/render_graph/pipeline_compiler.h"
#include "../../support/fake_render_backend.h"
#include "../../support/production_pipeline_fixture.h"

using namespace kpengine;
using namespace kpengine::render;

namespace
{
    Light Rectangle()
    {
        Light light;
        light.desc.type = LightType::Point;
        light.desc.type_data = PointLightData{{0,3,0},20,{.65f,0,0},{0,0,.525f}};
        light.desc.shadow = ShadowHandle{7,1};
        return light;
    }
}

TEST(AreaShadowTest, OptimizesOneShadowedRectangleWithoutTruncatingOtherCases)
{
    std::vector<Light> lights{Rectangle()};
    EXPECT_TRUE(AreaShadowPass::SelectLight(lights));
    lights.front().desc.shadow.reset();
    EXPECT_FALSE(AreaShadowPass::SelectLight(lights));
    lights = {Rectangle(), Rectangle()};
    EXPECT_FALSE(AreaShadowPass::SelectLight(lights));
    lights.back().desc.enabled = false;
    EXPECT_TRUE(AreaShadowPass::SelectLight(lights));
    lights.assign(kMaxFrameLights + 1, Light{});
    lights.front() = Rectangle();
    EXPECT_FALSE(AreaShadowPass::SelectLight(lights));
}

TEST(AreaShadowTest, RequiresRayQueriesAndEnoughTextureBindings)
{
    graphics::GraphicsCapabilities caps;
    EXPECT_FALSE(AreaShadowPass::Available(caps));
    caps.ray_tracing_contract = caps.acceleration_structures = caps.ray_query = true;
    caps.max_sampled_textures_per_shader_stage = 15;
    EXPECT_FALSE(AreaShadowPass::Available(caps));
    caps.max_sampled_textures_per_shader_stage = 16;
    EXPECT_TRUE(AreaShadowPass::Available(caps));
    EXPECT_FALSE(caps.ray_tracing_pipeline);
}

TEST(AreaShadowTest, RigidOccluderAndCameraChangesRejectStaleVisibility)
{
    AreaShadowPass pass;
    GiSceneRevision revision{1,2,3,4,5};
    pass.BeginFrame(revision, true);
    pass.State().Recorded(); pass.Commit(true);
    ASSERT_TRUE(pass.State().Valid());
    const auto read = pass.State().ReadIndex();
    ++revision.geometry;
    pass.BeginFrame(revision, true);
    EXPECT_FALSE(pass.State().Valid());
    pass.State().Recorded(); pass.Commit(false);
    EXPECT_EQ(pass.State().ReadIndex(), read);
    EXPECT_EQ(pass.State().SubmittedFrames(), 1);
    pass.BeginFrame(revision, true); pass.State().Recorded(); pass.Commit(true);
    ASSERT_TRUE(pass.State().Valid());
    pass.BeginFrame(revision, false);
    EXPECT_FALSE(pass.State().Valid());
    pass.BeginFrame(revision, true); pass.State().Recorded(); pass.Commit(true);
    pass.SetReference(true);
    EXPECT_FALSE(pass.State().Valid());
    EXPECT_EQ(pass.TraceSamples(), 64);
    pass.SetReference(false);
    EXPECT_EQ(pass.TraceSamples(), 16);
}

TEST(AreaShadowTest, WritableGenerationsAreIndependentAndResizeInvalidatesHistory)
{
    auto probe = std::make_shared<test::BackendProbe>();
    test::FakeBackend backend(probe);
    AreaShadowPass a, b;
    ASSERT_TRUE(a.EnsureTargets(backend, 127, 71));
    ASSERT_TRUE(b.EnsureTargets(backend, 127, 71));
    EXPECT_NE(a.History(true)->GetHandle(), a.History(false)->GetHandle());
    EXPECT_NE(a.History(true)->GetHandle(), b.History(true)->GetHandle());
    a.BeginFrame({}, true); a.State().Recorded(); a.Commit(true);
    ASSERT_TRUE(a.State().Valid());
    ASSERT_TRUE(a.EnsureTargets(backend, 65, 33));
    EXPECT_FALSE(a.State().Valid());
    EXPECT_EQ(a.Raw()->GetWidth(), 33);
    EXPECT_EQ(a.Raw()->GetHeight(), 17);
    EXPECT_EQ(AreaShadowPass::PayloadBytes(127, 71), uint64_t{64} * 36 * 48);
    a.Cleanup(backend); b.Cleanup(backend);
    EXPECT_EQ(probe->render_target_destroy_count, static_cast<int>(probe->targets.size()));
}

TEST(AreaShadowTest, GraphSchedulesReconstructionOnlyForTheSupportedConsumer)
{
    const auto catalog = CreateRenderFramePassCatalog();
    const auto composed = ComposePipelineArtifact(test::LoadPipelineRoot("pipeline/gi5_cornell.renderpipeline"), catalog);
    ASSERT_TRUE(composed) << (composed.diagnostics.empty() ? "" : composed.diagnostics.front().message);
    EXPECT_TRUE(AreaShadowPass::Requested(*composed.artifact->document));
    RenderFrameConditions conditions;
    conditions.ray_query_shadow = conditions.area_shadow_ready = true;
    auto environment = CreateRenderFrameEnvironment(conditions);
    environment.width = 127; environment.height = 71;
    const auto count = [&](const auto &plan) {
        uint32_t result = 0;
        for (const auto &pass : plan.compilation.graph->Passes())
        {
            const auto &instance = plan.pipeline->instances.at(*pass.user_key);
            if (instance.contract->native_key == static_cast<uint64_t>(FixedRenderPassId::AreaShadowTrace) ||
                instance.contract->native_key == static_cast<uint64_t>(FixedRenderPassId::AreaShadowResolve)) ++result;
        }
        return result;
    };
    const auto plan = CompileRenderFramePlan(composed.artifact, catalog, environment);
    ASSERT_TRUE(plan.Succeeded()) << (plan.compilation.diagnostics.empty() ? "" : plan.compilation.diagnostics.front().message);
    EXPECT_EQ(count(plan), 2);
    environment.capabilities["area_shadow_reconstruction"] = false;
    const auto fallback = CompileRenderFramePlan(composed.artifact, catalog, environment);
    ASSERT_TRUE(fallback.Succeeded()); EXPECT_EQ(count(fallback), 0);
    conditions.area_shadow_ready = false;
    const auto no_area = CompileRenderFramePlan(composed.artifact, catalog, CreateRenderFrameEnvironment(conditions));
    ASSERT_TRUE(no_area.Succeeded()); EXPECT_EQ(count(no_area), 0);
}
