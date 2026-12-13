#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>

#include "asset/asset_manager.h"
#include "asset/pipeline.h"
#include "asset/pipeline_loader.h"
#include "resource/pipeline_processor.h"
#include "render/render_pass_declaration.h"
#include "render/render_graph/pipeline_compiler.h"
#include "render/render_graph/render_graph_inspection.h"
#include "render/passes/tone_map_pipeline_contract.h"
#include "../../support/fake_render_backend.h"
#include "../../support/production_pipeline_fixture.h"

namespace
{
    using namespace kpengine;
    using namespace kpengine::render;
    using Json = nlohmann::json;

    Json Source()
    {
        return Json::parse(R"({"schema_version":1,"id":"test_pipeline",
          "imports":{"hdr":{"kind":"texture","provider":"test.hdr"},"color":{"kind":"texture","provider":"test.color"}},
          "passes":[{"id":"tone_map","type":"render.tone_map","type_version":1,
          "inputs":{"hdr":"$imports.hdr"},"outputs":{"color":{"resource":"$imports.color","load":"clear"}}}],
          "exports":{"scene_color":"tone_map.color"}})");
    }

    std::shared_ptr<const data::PipelineArtifact> Artifact(const Json &source)
    {
        auto parsed = data::ParsePipelineDocument(source.dump(), "fixture.renderpipeline");
        if (!parsed) return {};
        return resource::PreparePipelineArtifact(parsed.document).artifact;
    }

    NativePipelinePassCatalog Catalog()
    {
        NativePipelinePassCatalog result;
        std::string diagnostic;
        EXPECT_TRUE(result.Register(DescribeToneMapPipelineContract(), diagnostic));
        return result;
    }

    PipelineCompileEnvironment Environment()
    {
        PipelineCompileEnvironment result;
        graphics::RenderTargetDesc hdr; hdr.width = hdr.height = 64;
        hdr.color_attachments.push_back({TextureFormat::TEXTURE_FORMAT_RGBA16F});
        result.providers["test.hdr"] = {data::PipelineResourceKind::Texture, hdr};
        hdr.color_attachments[0].format = TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM;
        result.providers["test.color"] = {data::PipelineResourceKind::Texture, hdr};
        return result;
    }

    CompiledRenderFramePlan CompileTransparentScene(const std::string &root,
        std::vector<data::PipelineDependencyRevision> shader_ids, RenderFrameConditions conditions = {})
    {
        asset::AssetRegisterInfo loaded{};
        std::string error;
        const auto path = std::string(KPENGINE_TEST_SOURCE_DIR) + "/asset/pipeline/" + root;
        if (!asset::LoadPipelineAsset(path, loaded, &error)) throw std::runtime_error(error);
        const auto source = std::dynamic_pointer_cast<asset::PipelineResource>(loaded.resource);
        if (!source) throw std::runtime_error("Expected a pipeline asset");
        for (const auto &shader : shader_ids)
            EXPECT_EQ(source->document->dependencies.at(shader.name).type, "shader_program");
        shader_ids.push_back({"_component_raster", 4, std::nullopt});
        const auto prepared = resource::PreparePipelineBundle(source->bundle, std::move(shader_ids));
        if (!prepared) throw std::runtime_error(prepared.diagnostics.front().message);
        auto environment = CreateRenderFrameEnvironment(conditions);
        environment.width = 853;
        environment.height = 479;
        environment.capabilities["ray_tracing"] = environment.capabilities["path_tracing"] = false;
        return CompileRenderFramePlan(prepared.artifact, CreateRenderFramePassCatalog(), environment);
    }

    const CompiledPipeline::Instance &Instance(const CompiledRenderFramePlan &plan, FixedRenderPassId id)
    {
        for (const auto &pass : plan.compilation.graph->Passes())
        {
            const auto &instance = plan.pipeline->instances.at(pass.user_key.value());
            if (instance.contract->native_key == static_cast<uint64_t>(id)) return instance;
        }
        throw std::runtime_error("Missing required pass in compiled scene graph");
    }
}

TEST(PipelineSourceTest, RejectsDuplicateKeysAndUnknownFieldsWithExactPointers)
{
    auto duplicate = data::ParsePipelineDocument(R"({"schema_version":1,"id":"x","passes":[{"id":"a","id":"b"}]})", "bad.renderpipeline");
    ASSERT_FALSE(duplicate);
    EXPECT_EQ(duplicate.diagnostics.front().pointer, "/passes/0/id");
    EXPECT_EQ(duplicate.diagnostics.front().code, "duplicate_key");
    auto unknown = Source(); unknown["passes"][0]["inputs"]["hdr"] = {{"source", "$imports.hdr"}, {"usage", "storage_write"}};
    auto parsed = data::ParsePipelineDocument(unknown.dump(), "bad.renderpipeline");
    ASSERT_FALSE(parsed);
    EXPECT_EQ(parsed.diagnostics.front().pointer, "/passes/0/inputs/hdr/usage");
}

TEST(PipelineSourceTest, BoundsOrderedMrtFormatsAndRejectsAmbiguousDescriptions)
{
    auto source = Source();
    source["resources"]["bundle"] = {{"kind", "texture"}, {"formats", {"rgba16f", "rgba16f", "rgba16f"}}, {"extent", "frame"}};
    auto parsed = data::ParsePipelineDocument(source.dump(), "mrt.renderpipeline");
    ASSERT_TRUE(parsed);
    ASSERT_EQ(parsed.document->resources.at("bundle").color_formats.size(), 3U);
    auto compiled = CompilePipelineArtifact(Artifact(source), Catalog(), Environment());
    ASSERT_TRUE(compiled) << (compiled.diagnostics.empty() ? "" : compiled.diagnostics.front().message);
    source["resources"]["bundle"]["format"] = "rgba16f";
    EXPECT_FALSE(data::ParsePipelineDocument(source.dump(), "mrt.renderpipeline"));
    source["resources"]["bundle"].erase("format");
    for (const auto &formats : {Json::array(), Json::array({"rgba16f", "rgba16f", "rgba16f", "rgba16f", "rgba16f", "rgba16f", "rgba16f", "rgba16f", "rgba16f"})})
    {
        source["resources"]["bundle"]["formats"] = formats;
        EXPECT_FALSE(data::ParsePipelineDocument(source.dump(), "mrt.renderpipeline"));
    }
}

TEST(PipelineSourceTest, RejectsBoundsVersionsAndImplicitPreservingWrites)
{
    auto source = Source(); source["schema_version"] = 2;
    EXPECT_FALSE(data::ParsePipelineDocument(source.dump(), "x"));
    source = Source(); source["resources"]["too_large"] = {{"kind", "texture"}, {"format", "rgba16f"}, {"width", uint64_t{1} << 40}, {"height", 4}};
    EXPECT_FALSE(data::ParsePipelineDocument(source.dump(), "x"));
    source = Source(); source["passes"][0]["outputs"]["color"]["load"] = "load";
    const auto missing = data::ParsePipelineDocument(source.dump(), "x");
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.diagnostics.front().pointer, "/passes/0/outputs/color/predecessor");
    EXPECT_FALSE(data::ParsePipelineDocument(std::string(data::kMaxPipelineSourceBytes + 1, ' '), "x"));
    source = Source(); Json expression = true;
    for (int i = 0; i < 10; ++i) expression = {{"not", expression}};
    source["passes"][0]["when"] = expression;
    EXPECT_FALSE(data::ParsePipelineDocument(source.dump(), "x"));
}

TEST(PipelineSourceTest, NormalizesCanonicalSourceAndExplicitDependencyAvailability)
{
    const auto compact = data::ParsePipelineDocument(Source().dump(), "a");
    const auto spaced = data::ParsePipelineDocument(Source().dump(4), "b");
    ASSERT_TRUE(compact); ASSERT_TRUE(spaced);
    const auto left = resource::PreparePipelineArtifact(compact.document);
    const auto right = resource::PreparePipelineArtifact(spaced.document);
    ASSERT_TRUE(left); ASSERT_TRUE(right);
    EXPECT_EQ(left.artifact->definition_hash, right.artifact->definition_hash);
    auto dependency = Source(); dependency["dependencies"]["shader"] = {{"type", "shader_program"}, {"path", "../shader/tone_map.shader"}};
    const auto parsed = data::ParsePipelineDocument(dependency.dump(), "x");
    ASSERT_TRUE(parsed);
    EXPECT_FALSE(resource::PreparePipelineArtifact(parsed.document));
    const auto resolved = resource::PreparePipelineArtifact(parsed.document, {{"shader", 42, {}}});
    ASSERT_TRUE(resolved);
    EXPECT_FALSE(resolved.artifact->dependencies.front().content_revision);
    const auto revised = resource::PreparePipelineArtifact(parsed.document, {{"shader", 42, std::string("content-v2")}});
    ASSERT_TRUE(revised);
    EXPECT_NE(resolved.artifact->definition_hash, revised.artifact->definition_hash);
}

TEST(PipelineAssetTest, LoadsRegisteredNativeAssetWithoutRenderOrGpuBootstrap)
{
    auto &manager = asset::AssetManager::GetInstance();
    const std::string path = std::string(KPENGINE_TEST_SOURCE_DIR) + "/resouce/pipeline/tone_map_fixture.renderpipeline";
    const auto id = manager.LoadSync(path);
    ASSERT_TRUE(id.IsValid());
    EXPECT_EQ(id.type, asset::AssetType::KPAT_RenderPipeline);
    auto *wrapper = manager.GetAsset(id);
    ASSERT_NE(wrapper, nullptr);
    const auto pipeline = wrapper->GetResource<asset::PipelineResource>();
    ASSERT_NE(pipeline, nullptr);
    EXPECT_EQ(pipeline->document->id, "fixture_tone_map");
    EXPECT_EQ(pipeline->document->passes.size(), 1U);
}

TEST(PipelineCompilerTest, LowersTypedPortsAndExposesSourceFieldsThroughGraphInspection)
{
    const auto result = CompilePipelineArtifact(Artifact(Source()), Catalog(), Environment());
    ASSERT_TRUE(result) << (result.diagnostics.empty() ? "missing artifact" : result.diagnostics[0].message);
    const auto &graph = *result.pipeline->compilation.graph;
    ASSERT_EQ(graph.Passes().size(), 1U);
    const auto catalog = graph.ObservationCatalog();
    EXPECT_EQ(catalog->passes.front().instance_id, "tone_map");
    EXPECT_EQ(catalog->passes.front().source_file, "fixture.renderpipeline");
    EXPECT_EQ(catalog->passes.front().source_pointer, "/passes/0");
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(graph));
    const auto snapshot = Json::parse(SerializeGraphObservation(executor.GetObservation()));
    EXPECT_EQ(snapshot["passes"][0]["source"]["pointer"], "/passes/0");
    std::string diagnostic;
    EXPECT_FALSE(result.pipeline->Instantiate(diagnostic));
    EXPECT_NE(diagnostic.find("no executable factory"), std::string::npos);
}

TEST(PipelineCompilerTest, WaterTankBindsFixedStateAndPresentsOnlyTheIntegratedSurface)
{
    asset::AssetRegisterInfo loaded{};
    std::string error;
    const auto path = std::string(KPENGINE_TEST_SOURCE_DIR) + "/asset/pipeline/water.renderpipeline";
    ASSERT_TRUE(asset::LoadPipelineAsset(path, loaded, &error)) << error;
    const auto source = std::dynamic_pointer_cast<asset::PipelineResource>(loaded.resource);
    ASSERT_NE(source, nullptr);
    ASSERT_EQ(loaded.dependency_requests.size(), 2U);
    for (const auto &request : loaded.dependency_requests)
        EXPECT_EQ(request.expected_type, asset::AssetType::KPAT_ShaderProgram);
    const auto prepared = resource::PreparePipelineBundle(source->bundle,
        {{"water_step", 1, std::nullopt}, {"water_surface", 2, std::nullopt}});
    ASSERT_TRUE(prepared) << prepared.diagnostics.front().message;

    const auto catalog = CreateRenderFramePassCatalog();
    auto environment = CreateRenderFrameEnvironment({});
    environment.width = 853;
    environment.height = 479;
    environment.capabilities["ray_tracing"] = environment.capabilities["path_tracing"] = false;
    for (const auto *name : {"water.history", "water.scratch", "water.output"})
    {
        const auto &state = environment.providers.at(name);
        EXPECT_FALSE(state.frame_extent);
        EXPECT_EQ(state.writable, std::string_view(name) != "water.history");
        ASSERT_TRUE(state.texture);
        EXPECT_EQ(state.texture->width, 192U);
        EXPECT_EQ(state.texture->height, 192U);
        ASSERT_EQ(state.texture->color_attachments.size(), 1U);
        EXPECT_EQ(state.texture->color_attachments[0].format, TextureFormat::TEXTURE_FORMAT_RGBA16F);
    }

    const auto plan = CompileRenderFramePlan(prepared.artifact, catalog, environment);
    ASSERT_TRUE(plan.Succeeded()) << plan.compilation.diagnostics.front().message;
    const auto &passes = plan.compilation.graph->Passes();
    ASSERT_EQ(passes.size(), 4U);
    using Role = RenderFrameResourceRole;
    constexpr std::array roles{Role::WaterHistory, Role::WaterScratch, Role::WaterOutput, Role::SceneColor};
    constexpr std::array ids{FixedRenderPassId::WaterPredict, FixedRenderPassId::WaterIntegrate,
                             FixedRenderPassId::WaterSurface, FixedRenderPassId::EditorComposite};
    auto state = plan.pipeline->resources.at("$imports.history");
    for (size_t i = 0; i < passes.size(); ++i)
    {
        ASSERT_TRUE(passes[i].user_key);
        const auto &instance = plan.pipeline->instances.at(*passes[i].user_key);
        EXPECT_EQ(instance.contract->native_key, static_cast<uint64_t>(ids[i]));
        ASSERT_EQ(passes[i].terminal, ids[i] == FixedRenderPassId::EditorComposite);
        EXPECT_EQ(instance.bindings.inputs.at(passes[i].terminal ? "color" : "state"), state);
        ASSERT_EQ(instance.bindings.aliases.size(), passes[i].terminal ? 1U : 2U);
        for (const auto &alias : instance.bindings.aliases)
        {
            const size_t index = i + (alias.access == RenderGraphAccess::Write ? 1 : 0);
            ASSERT_LT(index, roles.size());
            EXPECT_EQ(alias.role, roles[index]);
            EXPECT_TRUE(std::any_of(plan.resources.begin(), plan.resources.end(), [&](const auto &resource) {
                return resource.handle == alias.handle && resource.role == alias.role;
            }));
        }
        if (!passes[i].terminal)
            state = instance.bindings.outputs.at(ids[i] == FixedRenderPassId::WaterSurface ? "color" : "next");
    }
    EXPECT_EQ(plan.pipeline->exports.size(), 1U);
    EXPECT_EQ(plan.pipeline->exports.at("scene_color"), state);

    environment.providers.at("water.scratch").writable = false;
    const auto rejected = CompilePipelineArtifact(prepared.artifact, catalog, environment);
    ASSERT_FALSE(rejected);
    ASSERT_FALSE(rejected.diagnostics.empty());
    EXPECT_EQ(rejected.diagnostics.front().code, "provider_access");
}

TEST(PipelineCompilerTest, FullscreenSceneBudgetScalesWithinBoundsAndHonorsExplicitLimits)
{
    const auto root = test::LoadPipelineRoot("pipeline/many_lights.renderpipeline");
    const auto catalog = CreateRenderFramePassCatalog();
    constexpr uint64_t mib = 1024 * 1024;
    EXPECT_EQ(CreateRenderFrameEnvironment({}, 1920, 1080).max_texture_bytes, 512 * mib);
    EXPECT_EQ(CreateRenderFrameEnvironment({}, 16384, 16384).max_texture_bytes, 2048 * mib);
    for (const auto extent : {graphics::Extent2D{2560, 1600}, graphics::Extent2D{3840, 2160}})
    {
        auto environment = CreateRenderFrameEnvironment({}, extent.width, extent.height);
        const auto plan = CompileRenderFramePlan(root, catalog, environment);
        ASSERT_TRUE(plan.Succeeded()) << plan.compilation.diagnostics.front().message;
        environment.max_texture_bytes = 512 * mib;
        EXPECT_FALSE(CompileRenderFramePlan(root, catalog, environment).Succeeded());
    }
}

TEST(PipelineCompilerTest, ManyLightsOptsIntoSamplingOnlyOnDeferredLighting)
{
    const auto catalog = CreateRenderFramePassCatalog();
    const auto environment = CreateRenderFrameEnvironment({});
    const auto exact = CompileRenderFramePlan(test::LoadPipelineRoot("pipeline/raster.renderpipeline"), catalog, environment);
    const auto sampled = CompileRenderFramePlan(test::LoadPipelineRoot("pipeline/many_lights.renderpipeline"), catalog, environment);
    ASSERT_TRUE(exact.Succeeded()) << exact.compilation.diagnostics.front().message;
    ASSERT_TRUE(sampled.Succeeded()) << sampled.compilation.diagnostics.front().message;

    const auto &baseline = Instance(exact, FixedRenderPassId::DeferredLighting).bindings;
    const auto &lighting = Instance(sampled, FixedRenderPassId::DeferredLighting);
    EXPECT_EQ(std::get<int64_t>(baseline.parameters.at("many_lights")), 0);
    EXPECT_EQ(std::get<int64_t>(baseline.parameters.at("cluster_max_lights")), 128);
    auto expected = baseline.parameters;
    expected["many_lights"] = int64_t{1};
    EXPECT_EQ(std::get<int64_t>(baseline.parameters.at("cluster_tile_size")), 64);
    expected["cluster_tile_size"] = int64_t{128};
    expected["cluster_max_lights"] = int64_t{1024};
    EXPECT_EQ(lighting.bindings.parameters, expected);
    EXPECT_EQ(lighting.bindings.id, baseline.id);
    EXPECT_EQ(sampled.compilation.graph->Passes().size(), exact.compilation.graph->Passes().size());
    EXPECT_EQ(lighting.contract->parameters.at("many_lights").impact,
              PipelineParameterContract::Impact::RecordingOnly);
    const auto gi = catalog.Find("render.gi_lighting");
    ASSERT_NE(gi, nullptr);
    EXPECT_FALSE(gi->parameters.contains("many_lights"));
    for (const auto *id : {"many_lights_requested", "many_lights_active", "many_lights_dense_clusters",
                           "many_lights_slice_clusters", "many_lights_fallback", "many_lights_candidates",
                           "many_lights_samples", "many_lights_diagnostic"})
    {
        const auto matches = [id](const auto &metric) { return metric.id == id; };
        EXPECT_TRUE(std::any_of(lighting.contract->metrics.begin(), lighting.contract->metrics.end(), matches)) << id;
        EXPECT_FALSE(std::any_of(gi->metrics.begin(), gi->metrics.end(), matches)) << id;
    }
}

TEST(PipelineCompilerTest, ManyLightsOverridesRetainCaptureAndRayQueriesAndRejectInvalidModes)
{
    const auto catalog = CreateRenderFramePassCatalog();
    RenderFrameConditions conditions{};
    conditions.diagnostic_capture = true;
    conditions.ray_query_shadow = true;
    const auto environment = CreateRenderFrameEnvironment(conditions);
    const auto root = test::LoadPipelineRoot("pipeline/many_lights.renderpipeline");
    const auto compile = [&](int64_t mode) {
        auto candidate = std::make_shared<data::PipelineArtifact>(*root);
        candidate->instance_parameters["raster/lighting"]["many_lights"] = mode;
        return CompileRenderFramePlan(candidate, catalog, environment);
    };
    for (const int64_t mode : {0, 2})
    {
        const auto plan = compile(mode);
        ASSERT_TRUE(plan.Succeeded()) << plan.compilation.diagnostics.front().message;
        const auto &lighting = Instance(plan, FixedRenderPassId::DeferredLighting).bindings;
        EXPECT_EQ(std::get<int64_t>(lighting.parameters.at("many_lights")), mode);
        EXPECT_TRUE(lighting.inputs.contains("tlas"));
        EXPECT_TRUE(plan.pipeline->exports.contains("capture"));
    }
    EXPECT_FALSE(compile(-1).Succeeded());
    EXPECT_FALSE(compile(3).Succeeded());
}

TEST(PipelineCompilerTest, TransparentLoadsLitHdrAndSamplesOnlyOpaqueDepth)
{
    const auto plan = CompileTransparentScene("transparent.renderpipeline", {{"transparent", 1, std::nullopt}});
    ASSERT_TRUE(plan.Succeeded()) << plan.compilation.diagnostics.front().message;
    const auto &lighting = Instance(plan, FixedRenderPassId::DeferredLighting).bindings;
    const auto &transparent = Instance(plan, FixedRenderPassId::Transparent);
    const auto &tone_map = Instance(plan, FixedRenderPassId::ToneMap).bindings;
    EXPECT_EQ(plan.compilation.graph->Transients().size(), 1U);
    EXPECT_EQ(transparent.bindings.inputs.size(), 1U);
    EXPECT_EQ(transparent.bindings.inputs.at("gbuffer"), lighting.inputs.at("gbuffer"));
    EXPECT_EQ(transparent.contract->inputs.at("gbuffer").scope, RenderGraphAttachmentScope::Colors(0, true));
    const auto lit = std::get<GraphTextureHandle>(lighting.outputs.at("hdr"));
    const auto blended = std::get<GraphTextureHandle>(transparent.bindings.outputs.at("hdr"));
    EXPECT_EQ(blended.resource, lit.resource);
    EXPECT_EQ(blended.version, lit.version + 1);
    const auto &passes = plan.compilation.graph->Passes();
    const auto pass = std::find_if(passes.begin(), passes.end(), [&](const auto &p) {
        return p.name == transparent.bindings.id;
    });
    ASSERT_NE(pass, passes.end());
    EXPECT_TRUE(std::any_of(pass->uses.begin(), pass->uses.end(), [&](const auto &use) {
        return use.handle == transparent.bindings.outputs.at("hdr") &&
            use.usage == RenderGraphUsage::ColorAttachment && use.attachment_op == RenderGraphAttachmentOp::Load;
    }));
    EXPECT_EQ(tone_map.inputs.at("hdr"), transparent.bindings.outputs.at("hdr"));
    EXPECT_EQ(plan.pipeline->exports.at("scene_color"), tone_map.outputs.at("color"));
}

TEST(PipelineCompilerTest, ParticlesLoadLitHdrAndReadOnlyOpaqueDepthBeforeToneMap)
{
    const auto plan = CompileTransparentScene("particles.renderpipeline", {{"particles", 1, std::nullopt}, {"transparent", 2, std::nullopt}});
    ASSERT_TRUE(plan.Succeeded()) << plan.compilation.diagnostics.front().message;
    const auto &lighting = Instance(plan, FixedRenderPassId::DeferredLighting).bindings;
    const auto &transparent = Instance(plan, FixedRenderPassId::Transparent).bindings;
    const auto &particles = Instance(plan, FixedRenderPassId::Particles);
    const auto &tone_map = Instance(plan, FixedRenderPassId::ToneMap).bindings;
    EXPECT_EQ(particles.bindings.inputs.size(), 1u);
    EXPECT_EQ(particles.bindings.inputs.at("gbuffer"), lighting.inputs.at("gbuffer"));
    EXPECT_EQ(particles.contract->inputs.at("gbuffer").scope, RenderGraphAttachmentScope::Colors(0, true));
    const auto lit = std::get<GraphTextureHandle>(lighting.outputs.at("hdr"));
    const auto blended = std::get<GraphTextureHandle>(particles.bindings.outputs.at("hdr"));
    EXPECT_EQ(blended.resource, lit.resource);
    const auto filtered = std::get<GraphTextureHandle>(transparent.outputs.at("hdr"));
    EXPECT_EQ(filtered.resource, lit.resource);
    EXPECT_EQ(filtered.version, lit.version + 1);
    EXPECT_EQ(blended.version, filtered.version + 1);
    const auto &passes = plan.compilation.graph->Passes();
    const auto pass = std::find_if(passes.begin(), passes.end(), [&](const auto &p) {
        return p.name == particles.bindings.id;
    });
    ASSERT_NE(pass, passes.end());
    EXPECT_TRUE(std::any_of(pass->uses.begin(), pass->uses.end(), [&](const auto &use) {
        return use.handle == particles.bindings.outputs.at("hdr") &&
            use.usage == RenderGraphUsage::ColorAttachment && use.attachment_op == RenderGraphAttachmentOp::Load;
    }));
    EXPECT_EQ(tone_map.inputs.at("hdr"), particles.bindings.outputs.at("hdr"));
    EXPECT_EQ(plan.pipeline->exports.at("scene_color"), tone_map.outputs.at("color"));
}

TEST(PipelineCompilerTest, CandleDungeonParticlesUseManyLightsAndOptionalTemporalResolve)
{
    for (const bool taa : {false, true})
    {
        SCOPED_TRACE(taa);
        RenderFrameConditions conditions{};
        conditions.temporal_aa = taa;
        const auto plan = CompileTransparentScene("candle_dungeon_particles.renderpipeline",
                                                   {{"particles", 1, std::nullopt}, {"glass_transmission", 2, std::nullopt}}, conditions);
        ASSERT_TRUE(plan.Succeeded()) << plan.compilation.diagnostics.front().message;
        const auto &lighting = Instance(plan, FixedRenderPassId::DeferredLighting).bindings;
        const auto &transparent = Instance(plan, FixedRenderPassId::Transparent).bindings;
        const auto &particles = Instance(plan, FixedRenderPassId::Particles).bindings;
        const auto &tone_map = Instance(plan, FixedRenderPassId::ToneMap).bindings;
        EXPECT_EQ(std::get<int64_t>(lighting.parameters.at("many_lights")), 1);
        EXPECT_EQ(std::get<int64_t>(lighting.parameters.at("cluster_max_lights")), 1024);
        EXPECT_EQ(std::get<int64_t>(lighting.parameters.at("cluster_tile_size")), 128);
        EXPECT_FALSE(lighting.inputs.contains("tlas"));
        const auto lit = std::get<GraphTextureHandle>(lighting.outputs.at("hdr"));
        const auto blended = std::get<GraphTextureHandle>(particles.outputs.at("hdr"));
        EXPECT_EQ(blended.resource, lit.resource);
        const auto filtered = std::get<GraphTextureHandle>(transparent.outputs.at("hdr"));
        EXPECT_EQ(filtered.resource, lit.resource);
        EXPECT_EQ(filtered.version, lit.version + 1);
        EXPECT_EQ(blended.version, filtered.version + 1);
        EXPECT_EQ(particles.inputs.at("gbuffer"), lighting.inputs.at("gbuffer"));
        if (taa)
        {
            const auto &resolve = Instance(plan, FixedRenderPassId::TemporalAaResolve).bindings;
            EXPECT_DOUBLE_EQ(std::get<double>(resolve.parameters.at("history_weight_scale")), 0.8);
            EXPECT_TRUE(std::get<bool>(resolve.parameters.at("full_stationary_history")));
            EXPECT_EQ(resolve.inputs.at("hdr"), particles.outputs.at("hdr"));
            EXPECT_EQ(resolve.inputs.at("gbuffer"), particles.inputs.at("gbuffer"));
            EXPECT_EQ(tone_map.inputs.at("hdr"), resolve.outputs.at("color"));
        }
        else
        {
            const auto &passes = plan.compilation.graph->Passes();
            EXPECT_TRUE(std::none_of(passes.begin(), passes.end(), [&](const auto &pass) {
                const auto &instance = plan.pipeline->instances.at(pass.user_key.value());
                return instance.contract->native_key == static_cast<uint64_t>(FixedRenderPassId::TemporalAaResolve);
            }));
            EXPECT_EQ(tone_map.inputs.at("hdr"), particles.outputs.at("hdr"));
        }
    }
}

TEST(PipelineCompilerTest, UnderwaterSamplesBlendedHdrAndIntegratedWavesBeforePresentation)
{
    const auto plan = CompileTransparentScene("underwater.renderpipeline",
        {{"transparent", 1, std::nullopt}, {"water_step", 2, std::nullopt}, {"water_surface", 3, std::nullopt}});
    ASSERT_TRUE(plan.Succeeded()) << plan.compilation.diagnostics.front().message;
    const auto &transparent = Instance(plan, FixedRenderPassId::Transparent).bindings;
    const auto &predict = Instance(plan, FixedRenderPassId::WaterPredict).bindings;
    const auto &integrate = Instance(plan, FixedRenderPassId::WaterIntegrate).bindings;
    const auto &volume = Instance(plan, FixedRenderPassId::WaterVolume);
    EXPECT_EQ(integrate.inputs.at("state"), predict.outputs.at("next"));
    EXPECT_EQ(volume.bindings.inputs.at("state"), integrate.outputs.at("next"));
    EXPECT_EQ(volume.bindings.inputs.at("hdr"), transparent.outputs.at("hdr"));
    EXPECT_EQ(volume.bindings.inputs.at("gbuffer"), transparent.inputs.at("gbuffer"));
    EXPECT_EQ(volume.contract->inputs.at("gbuffer").scope, RenderGraphAttachmentScope::Colors(0b11, true));
    EXPECT_EQ(plan.pipeline->exports.at("scene_color"), volume.bindings.outputs.at("color"));
    EXPECT_EQ(Instance(plan, FixedRenderPassId::EditorComposite).bindings.inputs.at("color"),
              volume.bindings.outputs.at("color"));
}

TEST(PipelineCompilerTest, RejectsUnknownTypesAbiPortsParametersAndMissingProviders)
{
    const auto check = [](const Json &source, const std::string &pointer, PipelineCompileEnvironment environment = Environment()) {
        const auto result = CompilePipelineArtifact(Artifact(source), Catalog(), environment);
        ASSERT_FALSE(result); ASSERT_FALSE(result.diagnostics.empty());
        EXPECT_EQ(result.diagnostics.front().pointer, pointer);
    };
    auto source = Source(); source["passes"][0]["type"] = "unknown"; check(source, "/passes/0/type");
    source = Source(); source["passes"][0]["type_version"] = 2; check(source, "/passes/0/type_version");
    source = Source(); source["passes"][0]["inputs"]["typo"] = "$imports.hdr"; check(source, "/passes/0/inputs/typo");
    source = Source(); source["passes"][0]["parameters"]["exposure"] = 1.0; check(source, "/passes/0/parameters/exposure");
    source = Source(); auto environment = Environment(); environment.providers.erase("test.hdr"); check(source, "/imports/hdr/provider", environment);
    source = Source(); source["passes"][0]["inputs"]["hdr"] = "$imports.color"; check(source, "/passes/0/inputs/hdr");
}

TEST(PipelineCompilerTest, ValidatesDisabledDefinitionsAndExplicitFallbackBranches)
{
    auto source = Source(); source["passes"][0]["when"] = {{"feature", "tone_mapping"}};
    auto environment = Environment(); environment.features["tone_mapping"] = false;
    auto result = CompilePipelineArtifact(Artifact(source), Catalog(), environment);
    ASSERT_FALSE(result); EXPECT_EQ(result.diagnostics[0].code, "disabled_source");
    source["exports"]["scene_color"] = {{"source", "tone_map.color"}, {"fallback", "$imports.color"}};
    result = CompilePipelineArtifact(Artifact(source), Catalog(), environment);
    ASSERT_TRUE(result);
    EXPECT_TRUE(result.pipeline->compilation.graph->Passes().empty());
    EXPECT_FALSE(result.pipeline->compilation.graph->ObservationCatalog()->passes.front().enabled);
    source["passes"][0]["inputs"]["hdr"] = "missing.color";
    result = CompilePipelineArtifact(Artifact(source), Catalog(), environment);
    ASSERT_FALSE(result); EXPECT_EQ(result.diagnostics[0].pointer, "/passes/0/inputs/hdr");
}

TEST(PipelineCompilerTest, RejectsCyclesAndProhibitedPreservingLoad)
{
    auto source = Source(); source["passes"][0]["depends_on"] = {"tone_map"};
    auto result = CompilePipelineArtifact(Artifact(source), Catalog(), Environment());
    ASSERT_FALSE(result); EXPECT_EQ(result.diagnostics[0].code, "cycle");
    source = Source(); auto &output = source["passes"][0]["outputs"]["color"];
    output["load"] = "load"; output["predecessor"] = "$imports.color";
    result = CompilePipelineArtifact(Artifact(source), Catalog(), Environment());
    ASSERT_FALSE(result); EXPECT_EQ(result.diagnostics[0].pointer, "/passes/0/outputs/color/load");
}

TEST(PipelineCompilerTest, CompatibilityHashChangesForRelevantStateAndIgnoresUnusedFlags)
{
    auto environment = Environment(); const auto artifact = Artifact(Source());
    const auto first = CompilePipelineArtifact(artifact, Catalog(), environment); ASSERT_TRUE(first);
    environment.features["unused_feature"] = true;
    const auto unused = CompilePipelineArtifact(artifact, Catalog(), environment); ASSERT_TRUE(unused);
    EXPECT_EQ(first.pipeline->compatibility_hash, unused.pipeline->compatibility_hash);
    environment.providers["test.color"].texture->width *= 2;
    const auto resized = CompilePipelineArtifact(artifact, Catalog(), environment); ASSERT_TRUE(resized);
    EXPECT_NE(first.pipeline->compatibility_hash, resized.pipeline->compatibility_hash);
    environment.max_texture_bytes = 1;
    EXPECT_FALSE(CompilePipelineArtifact(artifact, Catalog(), environment));
}

TEST(PipelineCompilerTest, RepeatedInstancesOwnIndependentStateAndUseCheckedExecution)
{
    NativePipelinePassCatalog catalog; NativePipelinePassContract contract;
    contract.type = "test.counter"; contract.owner = "Test"; contract.side_effect = true;
    PipelinePortContract input; input.kind = data::PipelineResourceKind::Buffer;
    input.usage = RenderGraphUsage::StorageRead; input.stage = RenderGraphStage::ComputeShader;
    contract.inputs["buffer"] = input;
    contract.metrics = {{"records", GraphMetricUnit::Count, GraphMetricAggregation::Latest, "test.counter"}};
    std::vector<std::shared_ptr<int>> states;
    contract.create = [&](const PipelineInstanceBindings &bindings, std::string &) {
        auto state = std::make_shared<int>(0); states.push_back(state);
        const auto handle = std::get<GraphBufferHandle>(bindings.inputs.at("buffer"));
        return [state, handle](const RenderGraphPassContext &context) {
            return !context.ResolveBuffers(handle).empty() && context.RecordMetric("records", ++*state);
        };
    };
    std::string error; ASSERT_TRUE(catalog.Register(std::move(contract), error));
    const Json source = Json::parse(R"({"schema_version":1,"id":"repeated","imports":{"buffer":{"kind":"buffer","provider":"scene.buffer"}},
      "passes":[{"id":"first","type":"test.counter","type_version":1,"inputs":{"buffer":"$imports.buffer"}},
                {"id":"second","type":"test.counter","type_version":1,"inputs":{"buffer":"$imports.buffer"}}],"exports":{"buffer":"$imports.buffer"}})");
    PipelineCompileEnvironment environment;
    graphics::BufferDesc description; description.capacity_bytes = 64;
    environment.providers["scene.buffer"] = {data::PipelineResourceKind::Buffer, {}, description};
    auto result = CompilePipelineArtifact(Artifact(source), catalog, environment);
    ASSERT_TRUE(result) << (result.diagnostics.empty() ? "artifact missing" : result.diagnostics[0].message);
    ASSERT_TRUE(result.pipeline->Instantiate(error)) << error;
    ASSERT_TRUE(result.pipeline->Instantiate(error));
    ASSERT_EQ(states.size(), 2U); EXPECT_NE(states[0], states[1]);
    auto probe = std::make_shared<test::BackendProbe>(); test::FakeBackend backend(probe);
    RenderGraphBindings bindings;
    const std::array<graphics::BufferHandle, 1> physical{{{91, 0}}};
    ASSERT_TRUE(bindings.AddBuffers(std::get<GraphBufferHandle>(result.pipeline->resources.at("$imports.buffer")),
        RenderFrameResourceRole::SceneGeometry, physical, error)) << error;
    RenderGraphExecutor executor;
    for (uint64_t frame = 1; frame <= 2; ++frame)
    {
        ASSERT_TRUE(executor.BeginFrame(*result.pipeline->compilation.graph, bindings, *backend.GetCommandRecorder(), nullptr, frame));
        ASSERT_TRUE(executor.ExecuteRenderer({}, [&](const RenderGraphPassContext &context) {
            return result.pipeline->Record(*context.GetPass().user_key, context);
        }));
        EXPECT_TRUE(executor.Finalize().Succeeded());
        ASSERT_EQ(executor.GetObservation().passes.size(), 2U);
        EXPECT_EQ(executor.GetObservation().passes[0].metrics[0].value, double(frame));
        EXPECT_EQ(executor.GetObservation().passes[1].metrics[0].value, double(frame));
        executor.Abort();
    }
    EXPECT_EQ(*states[0], 2); EXPECT_EQ(*states[1], 2);
}

TEST(PipelineCompilerTest, ResolvesForwardConnectionsAndExplicitPreservingLineage)
{
    NativePipelinePassCatalog catalog;
    auto contract = DescribeToneMapPipelineContract(); contract.type = "test.copy";
    contract.outputs["color"].formats = {TextureFormat::TEXTURE_FORMAT_RGBA16F};
    contract.outputs["color"].loads.push_back(RenderGraphAttachmentOp::Load);
    std::string error; ASSERT_TRUE(catalog.Register(std::move(contract), error));
    auto environment = Environment(); environment.providers["test.color"].texture->color_attachments[0].format = TextureFormat::TEXTURE_FORMAT_RGBA16F;
    auto source = Source(); source["passes"][0]["type"] = "test.copy"; source["passes"][0]["id"] = "after";
    source["passes"][0]["inputs"]["hdr"] = "before.color";
    source["resources"]["intermediate"] = {{"kind", "texture"}, {"format", "rgba16f"}, {"width", 64}, {"height", 64}};
    auto before = source["passes"][0]; before["id"] = "before"; before["inputs"]["hdr"] = "$imports.hdr";
    before["outputs"]["color"]["resource"] = "$resources.intermediate";
    source["passes"].push_back(before); source["exports"]["scene_color"] = "after.color";
    auto result = CompilePipelineArtifact(Artifact(source), catalog, environment);
    ASSERT_TRUE(result) << (result.diagnostics.empty() ? "artifact missing" : result.diagnostics[0].message);
    ASSERT_EQ(result.pipeline->compilation.graph->Passes().size(), 2U);
    EXPECT_EQ(result.pipeline->compilation.graph->Passes()[0].name, "before");
    EXPECT_EQ(result.pipeline->compilation.graph->Passes()[1].name, "after");

    source["passes"][1]["outputs"]["color"]["resource"] = "$imports.color";
    source["passes"][0]["inputs"]["hdr"] = "$imports.hdr";
    source["passes"][0]["outputs"]["color"]["predecessor"] = "before.color";
    source["passes"][0]["outputs"]["color"]["load"] = "load";
    result = CompilePipelineArtifact(Artifact(source), catalog, environment);
    ASSERT_TRUE(result) << (result.diagnostics.empty() ? "artifact missing" : result.diagnostics[0].message);
    const auto &uses = result.pipeline->compilation.graph->Passes()[1].uses;
    EXPECT_EQ(uses.back().attachment_op, RenderGraphAttachmentOp::Load);
    source["passes"][0]["outputs"]["color"]["predecessor"] = "$imports.hdr";
    result = CompilePipelineArtifact(Artifact(source), catalog, environment);
    ASSERT_FALSE(result); EXPECT_EQ(result.diagnostics[0].code, "lineage");
}

TEST(PipelineCompilerTest, ValidatesParametersBeforeFactoriesAndSeparatesObservationWindows)
{
    auto contract = DescribeToneMapPipelineContract(); contract.type = "test.parameter";
    contract.parameters["gain"] = {PipelineParameterContract::Kind::Number, 1.0, 0.0, 4.0};
    int factories = 0;
    contract.create = [&](const PipelineInstanceBindings &, std::string &) { ++factories; return PipelineRecordCallback([](const auto &) { return true; }); };
    NativePipelinePassCatalog catalog; std::string error; ASSERT_TRUE(catalog.Register(std::move(contract), error));
    auto source = Source(); source["passes"][0]["type"] = "test.parameter";
    auto first = CompilePipelineArtifact(Artifact(source), catalog, Environment()); ASSERT_TRUE(first);
    EXPECT_DOUBLE_EQ(std::get<double>(first.pipeline->instances.at(0).bindings.parameters.at("gain")), 1.0);
    source["passes"][0]["parameters"]["gain"] = 2;
    const auto second = CompilePipelineArtifact(Artifact(source), catalog, Environment()); ASSERT_TRUE(second);
    EXPECT_DOUBLE_EQ(std::get<double>(second.pipeline->instances.at(0).bindings.parameters.at("gain")), 2.0);
    EXPECT_NE(first.pipeline->compilation.graph->ObservationCatalog()->definition_hash, second.pipeline->compilation.graph->ObservationCatalog()->definition_hash);
    source["passes"][0]["parameters"]["gain"] = 5.0;
    const auto bad = CompilePipelineArtifact(Artifact(source), catalog, Environment());
    ASSERT_FALSE(bad); EXPECT_EQ(bad.diagnostics[0].pointer, "/passes/0/parameters/gain");
    EXPECT_EQ(factories, 0);
    ASSERT_TRUE(first.pipeline->Instantiate(error));
    EXPECT_EQ(factories, 1);
}

TEST(PipelineCompilerTest, NativePortAliasesRedirectResourcesAndPropagateViolations)
{
    RenderGraphBuilder graph;
    const auto first = graph.ImportBuffer("first");
    const auto second = graph.ImportBuffer("second");
    auto pass = graph.AddPass({"read", RenderGraphPassCondition::Always, true, true});
    pass.Read(first, RenderGraphUsage::StorageRead).Read(second, RenderGraphUsage::StorageRead);
    const auto plan = graph.Compile(); ASSERT_TRUE(plan.Succeeded());
    auto probe = std::make_shared<test::BackendProbe>(); test::FakeBackend backend(probe);
    RenderGraphBindings bindings; std::string error;
    const std::array<graphics::BufferHandle, 1> a{{{41, 0}}}, b{{{42, 0}}};
    ASSERT_TRUE(bindings.AddBuffers(first, RenderFrameResourceRole::SceneGeometry, a, error));
    ASSERT_TRUE(bindings.AddBuffers(second, RenderFrameResourceRole::SceneInstances, b, error));
    RenderGraphPassContext parent(plan.graph->Passes()[0], bindings, *backend.GetCommandRecorder());
    const std::array<RenderGraphPortAlias, 1> aliases{{{RenderFrameResourceRole::SceneGeometry, RenderGraphAccess::Read, second}}};
    RenderGraphPassContext adapter(parent, aliases);
    ASSERT_EQ(adapter.ResolveBuffers(RenderFrameResourceRole::SceneGeometry).size(), 1U);
    EXPECT_EQ(adapter.ResolveBuffers(RenderFrameResourceRole::SceneGeometry).front(), b.front());
    EXPECT_TRUE(parent.IsClean());
    EXPECT_TRUE(adapter.ResolveBuffers(RenderFrameResourceRole::SceneInstances).empty());
    EXPECT_FALSE(parent.IsClean());
}

namespace
{
    struct PipelineSourceFixture
    {
        std::filesystem::path directory;
        std::vector<std::filesystem::path> files;
        PipelineSourceFixture()
        {
            static size_t serial = 0;
            directory = std::filesystem::path(KPENGINE_TEST_SOURCE_DIR) / "build" / ("rg35-source-test-" + std::to_string(++serial));
            std::filesystem::create_directories(directory);
        }
        ~PipelineSourceFixture()
        {
            for (const auto &file : files) std::filesystem::remove(file);
            std::filesystem::remove(directory);
        }
        void Write(const std::string &name, const Json &source)
        {
            const auto path = directory / name;
            std::ofstream(path) << source.dump(2);
            if (std::find(files.begin(), files.end(), path) == files.end()) files.push_back(path);
        }
        std::shared_ptr<const data::PipelineSourceBundle> Read(std::vector<data::PipelineDiagnostic> &diagnostics)
        { return asset::RefreshPipelineSource((directory / "root.renderpipeline").string(), diagnostics); }
        static Json Fragment()
        {
            return {{"schema_version", 2}, {"kind", "fragment"}, {"id", "leaf"},
                {"interface", {{"inputs", {{"hdr", {{"kind", "texture"}}}}}, {"outputs", {{"color", {{"kind", "texture"}}}}}}},
                {"exports", {{"color", "$inputs.hdr"}}}};
        }
        static Json Root()
        {
            return {{"schema_version", 2}, {"kind", "root"}, {"id", "root"},
                {"imports", {{"hdr", {{"kind", "texture"}, {"provider", "fixture.hdr"}}}}},
                {"components", {{"leaf", {{"asset", "leaf.renderpipeline"}, {"inputs", {{"hdr", "$imports.hdr"}}}}}}},
                {"exports", {{"color", "leaf.color"}}}};
        }
    };
}

TEST(PipelineBundleTest, RefreshPinsOldSourcesAndTypedAssetDependencies)
{
    PipelineSourceFixture fixture; fixture.Write("root.renderpipeline", fixture.Root()); fixture.Write("leaf.renderpipeline", fixture.Fragment());
    std::vector<data::PipelineDiagnostic> diagnostics;
    const auto before = fixture.Read(diagnostics); ASSERT_NE(before, nullptr); ASSERT_TRUE(diagnostics.empty());
    ASSERT_EQ(before->documents.size(), 2U);
    auto leaf = fixture.Fragment(); leaf["id"] = "edited_leaf"; fixture.Write("leaf.renderpipeline", leaf);
    const auto after = fixture.Read(diagnostics); ASSERT_NE(after, nullptr); EXPECT_NE(before->revision, after->revision);
    EXPECT_EQ(before->documents.at(before->component_sources.begin()->second)->id, "leaf");
    EXPECT_EQ(after->documents.at(after->component_sources.begin()->second)->id, "edited_leaf");
    asset::AssetRegisterInfo loaded;
    ASSERT_TRUE(asset::LoadPipelineAsset((fixture.directory / "root.renderpipeline").string(), loaded));
    ASSERT_EQ(loaded.dependency_requests.size(), 1U);
    EXPECT_EQ(loaded.dependency_requests.front().expected_type, asset::AssetType::KPAT_RenderPipeline);
    const auto prepared = resource::PreparePipelineBundle(after); ASSERT_TRUE(prepared);
    EXPECT_EQ(prepared.artifact->bundle, after);
}

TEST(PipelineBundleTest, ProductionWorkspaceAdmitsOnlyTypedSiblingShaderReferences)
{
    namespace fs = std::filesystem;
    const auto root = fs::weakly_canonical(fs::path(KPENGINE_TEST_SOURCE_DIR) / "asset/pipeline");
    const auto source = (root / "profile_test.renderpipeline").generic_string();
    std::vector<data::PipelineDiagnostic> diagnostics;
    const auto capture = [&](const char *type, const char *path) {
        auto document = Source();
        document["dependencies"]["program"] = {{"type", type}, {"path", path}};
        return asset::RefreshPipelineSource(source, diagnostics, root.string(), nullptr, {{source, document.dump()}});
    };
    EXPECT_NE(capture("shader_program", "../shader/transparent.shader"), nullptr);
    EXPECT_NE(capture("shader_program", "../shader/physics/water_step.shader"), nullptr);
    EXPECT_EQ(capture("material", "../shader/transparent.shader"), nullptr);
    EXPECT_EQ(capture("shader_program", "../shader/transparent.frag"), nullptr);
    EXPECT_EQ(capture("shader_program", "../shader/../other/transparent.shader"), nullptr);
    ASSERT_FALSE(diagnostics.empty());
    EXPECT_EQ(diagnostics.front().code, "path_escape");
}

TEST(PipelineBundleTest, RejectsCyclesEscapesAndWrongKindsWithWitnesses)
{
    PipelineSourceFixture fixture; fixture.Write("root.renderpipeline", fixture.Root());
    auto leaf = fixture.Fragment();
    leaf["components"]["again"] = {{"asset", "leaf.renderpipeline"}, {"inputs", {{"hdr", "$inputs.hdr"}}}};
    fixture.Write("leaf.renderpipeline", leaf);
    std::vector<data::PipelineDiagnostic> diagnostics;
    EXPECT_EQ(fixture.Read(diagnostics), nullptr); ASSERT_FALSE(diagnostics.empty()); EXPECT_EQ(diagnostics[0].code, "cycle");
    EXPECT_NE(diagnostics[0].message.find("/components/again"), std::string::npos);
    auto root = fixture.Root(); root["components"]["leaf"]["asset"] = "../escaped.renderpipeline";
    fixture.Write("root.renderpipeline", root);
    EXPECT_EQ(fixture.Read(diagnostics), nullptr); EXPECT_EQ(diagnostics[0].code, "path_escape");
    fixture.Write("root.renderpipeline", fixture.Root()); leaf = fixture.Fragment(); leaf["kind"] = "root"; leaf.erase("interface");
    fixture.Write("leaf.renderpipeline", leaf);
    EXPECT_EQ(fixture.Read(diagnostics), nullptr); EXPECT_EQ(diagnostics[0].code, "document_kind");
}

TEST(PipelineBundleTest, FragmentCannotInventProvidersAndV1DoesNotAcceptModularFields)
{
    auto fragment = PipelineSourceFixture::Fragment(); fragment["imports"] = {{"bad", {{"kind", "texture"}, {"provider", "frame.scene_color"}}}};
    auto result = data::ParsePipelineDocument(fragment.dump(), "bad_fragment"); EXPECT_FALSE(result); EXPECT_EQ(result.diagnostics[0].pointer, "/imports");
    auto legacy = Source(); legacy["components"] = Json::object();
    result = data::ParsePipelineDocument(legacy.dump(), "legacy"); EXPECT_FALSE(result); EXPECT_EQ(result.diagnostics[0].code, "unknown_field");
}

TEST(PipelineBundleTest, BoundsRepeatedEmptyComponentExpansionBeforeLowering)
{
    PipelineSourceFixture fixture;
    auto root = fixture.Root(), branch = fixture.Fragment();
    root["components"] = Json::object(); branch["id"] = "branch";
    branch["components"] = Json::object();
    for (size_t index = 0; index < 128; ++index)
    {
        root["components"]["branch_" + std::to_string(index)] = {{"asset", "branch.renderpipeline"}, {"inputs", {{"hdr", "$imports.hdr"}}}};
        branch["components"]["leaf_" + std::to_string(index)] = {{"asset", "leaf.renderpipeline"}, {"inputs", {{"hdr", "$inputs.hdr"}}}};
    }
    root["exports"]["color"] = "branch_0.color";
    fixture.Write("root.renderpipeline", root); fixture.Write("branch.renderpipeline", branch); fixture.Write("leaf.renderpipeline", fixture.Fragment());
    std::vector<data::PipelineDiagnostic> diagnostics;
    const auto bundle = fixture.Read(diagnostics); ASSERT_NE(bundle, nullptr);
    const auto artifact = resource::PreparePipelineBundle(bundle); ASSERT_TRUE(artifact);
    const auto result = CompilePipelineArtifact(artifact.artifact, Catalog(), Environment());
    ASSERT_FALSE(result); EXPECT_NE(result.diagnostics.front().message.find("512 component contexts"), std::string::npos);
}
