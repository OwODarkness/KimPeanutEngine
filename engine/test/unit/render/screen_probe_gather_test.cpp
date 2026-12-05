#include <gtest/gtest.h>
#include <cmath>
#include <numbers>
#include "render/gi/screen_probe_gather.h"
#include "render/gi/gi_inputs.h"
#include "render/passes/screen_probe_gather_pass.h"
#include "render/passes/temporal_irradiance_pass.h"
#include "render/render_graph/pipeline_composition.h"
#include "render/render_graph/pipeline_compiler.h"
#include "../../support/production_pipeline_fixture.h"
#include "../../support/fake_render_backend.h"

using namespace kpengine;
using namespace kpengine::render;

TEST(ScreenProbeGatherTest, PartialTilesHaveExactAtlasExtentsAndBoundedWork)
{
    const ScreenProbeLayout layout{127, 71};
    EXPECT_EQ(layout.Columns(), 8); EXPECT_EQ(layout.Rows(), 5);
    EXPECT_EQ(layout.Extent(ScreenProbeTarget::Radiance), (std::array<uint32_t, 2>{128, 80}));
    EXPECT_EQ(layout.Extent(ScreenProbeTarget::Mask), (std::array<uint32_t, 2>{64, 36}));
    EXPECT_EQ((ScreenProbeLayout{1920, 1080}.RayCapacity(16)), 10383360);
    EXPECT_EQ((ScreenProbeLayout{0, 1080}.PayloadBytes()), 0);
    EXPECT_EQ(layout.RayCapacity(33), 0);
    for (uint32_t y = 0; y < 16; ++y) for (uint32_t x = 0; x < 16; ++x)
        EXPECT_EQ(ScreenProbeLayout::DecodeReceiver(ScreenProbeLayout::EncodeReceiver(x, y)), (std::array<uint32_t, 2>{x, y}));
}

TEST(ScreenProbeGatherTest, OctahedralHaloStaysInsideItsOwnTile)
{
    for (int y = -1; y <= 16; ++y) for (int x = -1; x <= 16; ++x)
    {
        const auto wrapped = ScreenProbeLayout::WrapDirection(x, y);
        EXPECT_GE(wrapped[0], 0); EXPECT_LT(wrapped[0], 16);
        EXPECT_GE(wrapped[1], 0); EXPECT_LT(wrapped[1], 16);
    }
    EXPECT_EQ(ScreenProbeLayout::WrapDirection(-1, 2), (std::array<int32_t, 2>{0, 13}));
    EXPECT_EQ(ScreenProbeLayout::WrapDirection(3, 16), (std::array<int32_t, 2>{12, 15}));
}

TEST(ScreenProbeGatherTest, SolidAngleAndFiniteKernelPreserveConstantRadianceAndUnknownCoverage)
{
    for (const auto phase : {0u, 1u, 17u, 1023u})
    {
        const auto directions = MakeScreenProbeDirections(phase); double total = 0;
        std::array<double, 9> constant{}, half_known{};
        for (const auto &sample : directions.samples)
        {
            total += sample.w_; EXPECT_GT(sample.w_, 0);
            const auto basis = ProbeShBasis({sample.x_, sample.y_, sample.z_});
            for (size_t k = 0; k < 9; ++k) { constant[k] += sample.w_ * basis[k]; half_known[k] += .5 * sample.w_ * basis[k]; }
        }
        EXPECT_NEAR(total, 4 * std::numbers::pi, 1e-5);
        EXPECT_GT(directions.samples[51].w_, 2 * directions.samples[0].w_);
        for (const Vector3f n : {Vector3f{0, 0, 1}, Vector3f{0, 1, 0}, Vector3f{1, 0, 0}, Vector3f{.6f, 0, -.8f}})
        {
            const auto basis = ProbeShBasis(n); double kernel = 0, energy = 0, coverage = 0;
            for (size_t k = 0; k < 9; ++k)
            {
                const auto factor = basis[k] * ProbeCosineBand(static_cast<uint32_t>(k));
                kernel += directions.normalization[k / 4][k % 4] * factor;
                energy += constant[k] * factor; coverage += half_known[k] * factor;
            }
            EXPECT_GT(kernel, 2.5); EXPECT_NEAR(std::numbers::pi * energy / kernel, std::numbers::pi, 2e-6);
            EXPECT_NEAR(coverage / kernel, .5, 1e-6);
        }
    }
}

TEST(ScreenProbeGatherTest, GeometryAndModeAdmissionAreConservative)
{
    EXPECT_TRUE(CompatibleScreenProbe(1, .01f, .1f, 5, true));
    EXPECT_FALSE(CompatibleScreenProbe(1, .01f, .1f, 5, false));
    EXPECT_FALSE(CompatibleScreenProbe(.94f, .01f, .1f, 5, true));
    EXPECT_FALSE(CompatibleScreenProbe(1, .03f, .1f, 5, true));
    EXPECT_FALSE(CompatibleScreenProbe(1, .01f, .3f, 5, true));
    GiInputSettings settings; settings.requested = RealtimeGiMode::ScreenProbes;
    EXPECT_EQ(ResolveGiMode(settings, true), RealtimeGiMode::Off);
    EXPECT_EQ(ResolveGiMode(settings, true, true), RealtimeGiMode::ScreenProbes);
}

TEST(ScreenProbeGatherTest, DirectionalLinearRadianceMatchesAnalyticDiffuseConvolution)
{
    for (const auto phase : {0u, 7u, 41u})
    {
        const auto directions = MakeScreenProbeDirections(phase);
        std::array<double, 9> coefficients{};
        for (const auto &sample : directions.samples)
        {
            const auto basis = ProbeShBasis({sample.x_, sample.y_, sample.z_});
            const double radiance = 1 + .5 * sample.z_;
            for (size_t k = 0; k < 9; ++k) coefficients[k] += radiance * sample.w_ * basis[k];
        }
        for (const Vector3f n : {Vector3f{0, 0, 1}, Vector3f{0, 0, -1}, Vector3f{1, 0, 0}})
        {
            const auto basis = ProbeShBasis(n); double kernel = 0, energy = 0;
            for (size_t k = 0; k < 9; ++k)
            {
                const double factor = basis[k] * ProbeCosineBand(static_cast<uint32_t>(k));
                kernel += directions.normalization[k / 4][k % 4] * factor;
                energy += coefficients[k] * factor;
            }
            EXPECT_NEAR(std::numbers::pi * energy / kernel, std::numbers::pi * (1 + n.z_ / 3.0), .04);
        }
    }
}

TEST(ScreenProbeGatherTest, GatherAndMaskPrecedeConditionalFallbackAndFinalTemporalHistory)
{
    const auto catalog = CreateRenderFramePassCatalog();
    const auto composed = ComposePipelineArtifact(test::LoadPipelineRoot("pipeline/gi4.renderpipeline"), catalog);
    ASSERT_TRUE(composed) << (composed.diagnostics.empty() ? "" : composed.diagnostics.front().message);
    auto env = CreateRenderFrameEnvironment({}); env.width = 127; env.height = 71;
    const auto plan = CompileRenderFramePlan(composed.artifact, catalog, env);
    ASSERT_TRUE(plan.Succeeded()) << (plan.compilation.diagnostics.empty() ? "" : plan.compilation.diagnostics.front().message);
    std::array<size_t, 4> order{}; size_t index = 0; uint32_t found = 0;
    for (const auto &pass : plan.compilation.graph->Passes())
    {
        const auto &instance = plan.pipeline->instances.at(*pass.user_key);
        const auto id = static_cast<FixedRenderPassId>(*instance.contract->native_key);
        EXPECT_NE(id, FixedRenderPassId::ScreenSpaceGiTrace);
        for (size_t i = 0; i < 4; ++i)
            if (id == std::array{FixedRenderPassId::ScreenProbeGather, FixedRenderPassId::ScreenProbeMask,
                FixedRenderPassId::ScreenSpaceGiMasked, FixedRenderPassId::TemporalIrradiance}[i]) { order[i] = index; ++found; }
        if (id == FixedRenderPassId::ScreenSpaceGiMasked)
        {
            EXPECT_TRUE(instance.bindings.inputs.contains("acceptance"));
            EXPECT_EQ(instance.contract->outputs.at("raw").loads.front(), RenderGraphAttachmentOp::Load);
        }
        ++index;
    }
    EXPECT_EQ(found, 4); EXPECT_LT(order[0], order[1]); EXPECT_LT(order[1], order[2]); EXPECT_LT(order[2], order[3]);
    EXPECT_TRUE(plan.pipeline->resources.contains("$imports.probe_radiance"));
}

TEST(ScreenProbeGatherTest, AreaShadowSourceReadsTheSharedTlasWithoutEnablingPathTracing)
{
    const auto catalog = CreateRenderFramePassCatalog();
    const auto composed = ComposePipelineArtifact(test::LoadPipelineRoot("pipeline/gi4.renderpipeline"), catalog);
    ASSERT_TRUE(composed);
    RenderFrameConditions conditions; conditions.ray_query_shadow = true;
    auto env = CreateRenderFrameEnvironment(conditions); env.width = 127; env.height = 71;
    const auto plan = CompileRenderFramePlan(composed.artifact, catalog, env);
    ASSERT_TRUE(plan.Succeeded()) << (plan.compilation.diagnostics.empty() ? "" : plan.compilation.diagnostics.front().message);
    bool source = false;
    for (const auto &pass : plan.compilation.graph->Passes())
    {
        const auto &instance = plan.pipeline->instances.at(*pass.user_key);
        const auto id = static_cast<FixedRenderPassId>(*instance.contract->native_key);
        EXPECT_NE(id, FixedRenderPassId::RayTracingPathTrace);
        if (id == FixedRenderPassId::GiLighting) { source = true; EXPECT_TRUE(instance.bindings.inputs.contains("tlas")); }
    }
    EXPECT_TRUE(source);
}

TEST(ScreenProbeGatherTest, VerticalFilterPublishesFilteredHistoryInsteadOfAnotherTransient)
{
    const auto catalog = CreateRenderFramePassCatalog();
    const auto composed = ComposePipelineArtifact(test::LoadPipelineRoot("pipeline/gi4.renderpipeline"), catalog);
    ASSERT_TRUE(composed);
    auto env = CreateRenderFrameEnvironment({}); env.width = 127; env.height = 71;
    EXPECT_FALSE(env.providers.at("ssgi.filtered_history").writable);
    EXPECT_TRUE(env.providers.at("ssgi.filtered_output").writable);
    const auto plan = CompileRenderFramePlan(composed.artifact, catalog, env);
    ASSERT_TRUE(plan.Succeeded()) << (plan.compilation.diagnostics.empty() ? "" : plan.compilation.diagnostics.front().message);
    bool temporal = false, filtered = false;
    for (const auto &[key, instance] : plan.pipeline->instances)
    {
        const auto id = static_cast<FixedRenderPassId>(*instance.contract->native_key);
        if (id == FixedRenderPassId::TemporalIrradiance)
        { temporal = true; EXPECT_EQ(instance.bindings.inputs.at("filtered_history"), plan.pipeline->resources.at("$imports.ssgi_filtered_history")); }
        if (id == FixedRenderPassId::ScreenSpaceGiFilter && std::get<int64_t>(instance.bindings.parameters.at("axis")) == 1)
        {
            filtered = true;
            const auto output = std::get<GraphTextureHandle>(instance.bindings.outputs.at("filtered"));
            EXPECT_EQ(output.resource, std::get<GraphTextureHandle>(plan.pipeline->resources.at("$imports.ssgi_filtered_output")).resource);
        }
    }
    EXPECT_TRUE(temporal); EXPECT_TRUE(filtered);
    EXPECT_FALSE(plan.pipeline->resources.contains("$resources.raster/lighting/vertical"));
}

TEST(ScreenProbeGatherTest, FilteredRadianceUsesTheSameAcceptedBankAndResizeBoundaryAsItsGuides)
{
    auto probe = std::make_shared<kpengine::test::BackendProbe>();
    kpengine::test::FakeBackend backend(probe);
    TemporalIrradiancePass pass;
    ASSERT_TRUE(pass.EnsureHistoryTargets(backend, 127, 71, true));
    EXPECT_EQ(pass.HistoryPayloadBytes(), 64u * 36u * 72u);
    auto &state = pass.State(); state.BeginFrame({1, 1, 1, 1}, {}, false);
    const auto *initial = pass.FilteredHistoryTarget(state.ReadIndex());
    EXPECT_NE(initial, pass.FilteredHistoryTarget(state.WriteIndex()));
    state.Recorded(); state.Commit(true);
    const auto *accepted = pass.FilteredHistoryTarget(state.ReadIndex()); EXPECT_NE(initial, accepted);
    state.BeginFrame({1, 1, 1, 1}, {}, true); state.Recorded(); state.Commit(false);
    EXPECT_EQ(pass.FilteredHistoryTarget(state.ReadIndex()), accepted); EXPECT_FALSE(state.Valid());
    ASSERT_TRUE(pass.EnsureHistoryTargets(backend, 65, 33, true));
    EXPECT_EQ(pass.FilteredHistoryTarget(0)->GetWidth(), 33);
    EXPECT_EQ(pass.FilteredHistoryTarget(0)->GetHeight(), 17);
    pass.Cleanup(backend); EXPECT_EQ(pass.FilteredHistoryTarget(0), nullptr);
}
