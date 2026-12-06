#include <gtest/gtest.h>
#include <fstream>
#include "resource/spirv_compiler.h"
#include "graphics/backend/common/pipeline_validation.h"
#include "render/cluster_geometry/cluster_gpu_pipeline.h"
#include "../../support/fake_render_backend.h"
#include "../../support/production_pipeline_fixture.h"
#include "render/cluster_geometry/cluster_gpu_abi.h"
#include "render/cluster_geometry/cluster_gpu_selection.h"
#include "render/render_graph/pipeline_composition.h"

using namespace kpengine;
TEST(ClusterGpu, ResidencyPublishesShaderMetadataWithoutCpuCutOrSelectionScratch)
{
    data::MeshData mesh;
    mesh.vertices.resize(3);
    mesh.vertices[1].position = {1, 0, 0};
    mesh.vertices[2].position = {0, 1, 0};
    mesh.indices = {0, 1, 2};
    mesh.sections = {{0, 3, 0}};
    auto product = std::make_shared<const resource::ClusterProduct>(resource::CookClusterGeometry(mesh));
    auto bytes = std::make_shared<const std::vector<std::byte>>(resource::SerializeClusterProduct(*product));
    auto probe = std::make_shared<test::BackendProbe>();
    probe->compute_supported = true;
    test::FakeBackend backend(probe);
    render::ClusterResidency residency(backend);
    residency.Register({9, 1}, {product, {}, bytes});
    render::MeshProxy proxy;
    proxy.handle = {3, 1};
    proxy.mesh = {9, 1};
    render::RenderCamera camera;
    render::ClusterReferenceSettings settings;
    settings.mode = render::ClusterReferenceSettings::Mode::Gpu;
    residency.Prepare(std::span(&proxy, 1), camera, {100, 100}, settings);
    const auto *draw = residency.Find(proxy.handle);
    ASSERT_NE(draw, nullptr);
    EXPECT_TRUE(draw->metadata.IsValid());
    EXPECT_GT(draw->metadata_bytes, 0);
    EXPECT_TRUE(draw->clusters.empty());
    EXPECT_EQ(residency.Status().oracle_builds, 0);
    EXPECT_EQ(residency.Status().scratch_bytes, 0);
    EXPECT_GT(residency.Status().command_capacity, product->clusters.size());
    const auto payload = probe->storage_payloads.at(draw->metadata);
    uint32_t group_count = 0;
    std::memcpy(&group_count, payload.data() + draw->metadata_words[0] * 4 + 4, 4);
    EXPECT_EQ(group_count, product->groups[0].cluster_count);
    residency.Cleanup();
}
TEST(ClusterGpu, CompiledFrameGraphOrdersAllBoundedDispatchesBeforeIndirectConsumer)
{
    auto catalog = render::CreateRenderFramePassCatalog();
    render::ClusterGpuSelection selection;
    selection.RegisterPasses(catalog);
    const auto composed =
        render::ComposePipelineArtifact(test::LoadPipelineRoot("pipeline/raster.renderpipeline"), catalog);
    ASSERT_TRUE(composed);
    const auto artifact = render::ClusterGpuSelection::AugmentPipeline(composed.artifact);
    auto env = render::CreateRenderFrameEnvironment({});
    env.features["cluster_gpu"] = true;
    const auto plan = render::CompileRenderFramePlan(artifact, catalog, env);
    ASSERT_TRUE(plan.Succeeded()) << (plan.compilation.diagnostics.empty()
                                          ? ""
                                          : plan.compilation.diagnostics.front().message);
    uint32_t setup = 0, traverse = 0;
    size_t final_position = 0, gbuffer_position = 0;
    const auto &passes = plan.compilation.graph->Passes();
    for (size_t i = 0; i < passes.size(); ++i)
    {
        const auto &instance = plan.pipeline->instances.at(*passes[i].user_key);
        const auto &type = instance.contract->type;
        setup += type == "cluster.gpu.setup";
        traverse += type == "cluster.gpu.traverse";
        if (type == "cluster.gpu.finalize")
            final_position = i;
        if (type == "render.gbuffer")
            gbuffer_position = i;
        EXPECT_NE(type, "cluster.gpu.readback");
    }
    EXPECT_EQ(setup, 32);
    EXPECT_EQ(traverse, 32);
    EXPECT_LT(final_position, gbuffer_position);
    const auto &uses = passes[gbuffer_position].uses;
    EXPECT_TRUE(std::any_of(uses.begin(), uses.end(),
                            [](const auto &use)
                            {
                                return use.usage == render::RenderGraphUsage::IndirectArguments &&
                                       use.stage == render::RenderGraphStage::DrawIndirect;
                            }));
    env.features["cluster_compare"] = true;
    const auto compared = render::CompileRenderFramePlan(artifact, catalog, env);
    ASSERT_TRUE(compared.Succeeded());
    const auto &compared_passes = compared.compilation.graph->Passes();
    ASSERT_FALSE(compared_passes.empty());
    EXPECT_TRUE(compared_passes.back().terminal);
    EXPECT_EQ(compared.pipeline->instances.at(*compared_passes.back().user_key).contract->type,
              "render.editor_composite");
    EXPECT_TRUE(std::any_of(compared_passes.begin(), compared_passes.end(), [&](const auto &pass)
    { return compared.pipeline->instances.at(*pass.user_key).contract->type == "cluster.gpu.readback"; }));
    env.features["cluster_gpu"] = false;
    const auto conventional = render::CompileRenderFramePlan(artifact, catalog, env);
    ASSERT_TRUE(conventional.Succeeded());
    for (const auto &pass : conventional.compilation.graph->Passes())
        EXPECT_FALSE(
            conventional.pipeline->instances.at(*pass.user_key).contract->type.starts_with("cluster.gpu."));
}

TEST(ClusterGpu, OptimizedNativeShadersMatchEveryStageDescriptorContract)
{
    std::ifstream input(GetShaderDirectory() + "/cg4_select.comp");
    ASSERT_TRUE(input.good());
    const std::string source{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    resource::SPIRVCompiler compiler;
    compiler.Initialize(GraphicsAPIType::GRAPHICS_API_VULKAN);
    graphics::GraphicsCapabilities caps;
    caps.compute = caps.indexed_multi_draw_indirect = caps.indirect_first_instance = true;
    caps.max_draw_indirect_count = 2;
    caps.max_compute_group_count = {65535, 65535, 65535};
    caps.max_compute_group_size = {1024, 1024, 64};
    caps.max_compute_invocations = 1024;
    caps.max_storage_buffers_per_stage = 9;
    for (uint32_t stage = 0; stage < 4; ++stage)
    {
        SCOPED_TRACE(stage);
        data::ShaderData shader;
        shader.stage = ShaderStage::SHADER_STAGE_COMPUTE;
        shader.api = GraphicsAPIType::GRAPHICS_API_VULKAN;
        shader.byte_code = compiler.Compile({source, "cg4_select.comp", shader.stage,
            ShaderFormat::SHADER_FORMAT_GLSL, {"CG4_STAGE " + std::to_string(stage)}});
        ASSERT_FALSE(shader.byte_code.empty());
        const graphics::ComputePipelineDesc desc{&shader, {render::cluster_gpu_detail::ComputeLayout(stage)}};
        std::string error;
        EXPECT_TRUE(graphics::ValidateComputePipelineDesc(desc, caps, &error)) << error;
    }
}
