#include <gtest/gtest.h>
#include <algorithm>
#include <fstream>
#include <filesystem>
#include <functional>
#include "render/render_graph/pipeline_composition.h"
#include "render/render_graph/render_graph_observation.h"
#include "render/render_graph/render_graph_inspection.h"
#include <nlohmann/json.hpp>
#include "render/render_pass_declaration.h"
#include "render/render_graph/pipeline_compiler.h"
#include "../../support/production_pipeline_fixture.h"

namespace
{
    using namespace kpengine;
    using namespace kpengine::render;
    using Json = nlohmann::json;

    Json NativeSemantics(const CompiledRenderFramePlan &plan, bool ray_query)
    {
        Json passes = Json::array();
        for (const auto &pass : plan.compilation.graph->Passes())
        {
            Json uses = Json::array();
            const bool taa = plan.pipeline->instances.at(*pass.user_key).contract->native_key ==
                static_cast<uint64_t>(FixedRenderPassId::TemporalAaResolve);
            size_t coverage_reads = 0;
            for (const auto &use : pass.uses)
            {
                auto role = std::find_if(plan.resources.begin(), plan.resources.end(), [&](const auto &r) { return r.handle == use.handle; })->role;
                if (role == RenderFrameResourceRole::Count)
                    for (const auto &[name, root] : plan.pipeline->resources)
                        if (root.index() == use.handle.index() && std::visit([](const auto &v) { return v.resource; }, root) == std::visit([](const auto &v) { return v.resource; }, use.handle))
                        {
                            if ((name == "$resources.hdr" || name.ends_with("/hdr"))) role = RenderFrameResourceRole::SceneHdr;
                            if ((name == "$resources.ao_raw" || name.ends_with("/ao_raw"))) role = RenderFrameResourceRole::ScreenSpaceAoRaw;
                            if ((name == "$resources.ao_filtered" || name.ends_with("/ao_filtered"))) role = RenderFrameResourceRole::ScreenSpaceAoFiltered;
                        }
                auto mask = use.scope.color_mask;
                if (taa && role == RenderFrameResourceRole::SceneTlas)
                {
                    // Validate local visibility separately from the pre-coverage access corpus.
                    EXPECT_EQ(use.access, RenderGraphAccess::Read);
                    EXPECT_EQ(use.usage, RenderGraphUsage::AccelerationStructureRead);
                    EXPECT_EQ(use.stage, RenderGraphStage::FragmentShader);
                    ++coverage_reads;
                    continue;
                }
                if (role == RenderFrameResourceRole::GBuffer &&
                    plan.pipeline->instances.at(*pass.user_key).contract->native_key == static_cast<uint64_t>(FixedRenderPassId::DeferredLighting))
                {
                    // GI0 adds emission; keep the older access corpus comparable.
                    EXPECT_EQ(mask, 0b1000111u);
                    mask &= ~uint32_t{0b1000000};
                }
                uses.push_back({static_cast<int>(role), static_cast<int>(use.access), static_cast<int>(use.usage),
                    static_cast<int>(use.stage), use.scope.all, mask, use.scope.depth, static_cast<int>(use.attachment_op)});
            }
            EXPECT_EQ(coverage_reads, taa && ray_query ? 1u : 0u);
            std::sort(uses.begin(), uses.end());
            passes.push_back({{"native", *plan.pipeline->instances.at(*pass.user_key).contract->native_key},
                {"uses", uses}, {"owner", pass.owner}, {"terminal", pass.terminal}, {"failure", pass.failure_policy}});
        }
        std::sort(passes.begin(), passes.end()); return passes;
    }

    std::shared_ptr<const data::PipelineArtifact> Prepare(Json document)
    {
        const auto parsed = data::ParsePipelineDocument(document.dump(), "edited.renderpipeline");
        if (!parsed) throw std::runtime_error(parsed.diagnostics.front().message);
        return resource::PreparePipelineArtifact(parsed.document, {}).artifact;
    }
}

TEST(RenderGraphCompatibilityTest, AllConditionVariantsRetainLegacyNativeAccessSemantics)
{
    const auto catalog = CreateRenderFramePassCatalog();
    const auto composed = ComposePipelineArtifact(test::LoadProductionPipeline(), catalog);
    ASSERT_TRUE(composed);
    const auto artifact = composed.artifact;
    std::ifstream input(std::string(KPENGINE_TEST_SOURCE_DIR) + "/engine/test/unit/render/fixtures/production_legacy_access_hashes.json");
    const auto expected = Json::parse(input);
    // World and area-shadow readiness leave the legacy raster root unchanged.
    ASSERT_EQ(expected.size()*8, kRenderFrameVariantCount);
    for (size_t bits = 0; bits < kRenderFrameVariantCount; ++bits)
    {
        // The new opt-in diagnostic has its own binding contract below.
        if (DecodeRenderFrameVariant(bits).temporal_difference) continue;
        const auto plan = CompileRenderFramePlan(artifact, catalog, CreateRenderFrameEnvironment(DecodeRenderFrameVariant(bits)));
        ASSERT_TRUE(plan.Succeeded()) << bits << ": " << (plan.compilation.diagnostics.empty() ? "" : plan.compilation.diagnostics.front().message);
        const auto semantics = NativeSemantics(plan, DecodeRenderFrameVariant(bits).ray_query_shadow);
        ASSERT_EQ(data::PipelineContentHash(semantics.dump()), expected[bits%expected.size()].get<std::string>()) << bits << ": " << semantics.dump();
    }
}

TEST(RenderGraphCompatibilityTest, TemporalCaptureDeclaresHistoryIdentityAndCurrentColorReads)
{
    const auto catalog = CreateRenderFramePassCatalog();
    for (const auto type : {"render.capture_view", "render.debug_view"})
    {
        const auto contract = catalog.Find(type);
        ASSERT_NE(contract, nullptr);
        EXPECT_EQ(contract->inputs.at("gbuffer").scope.color_mask, 0b11111u);
        EXPECT_EQ(contract->inputs.at("temporal_identity").scope.color_mask, 0b100000u);
        EXPECT_EQ(contract->inputs.at("taa_current").scope.color_mask, 1u);
        EXPECT_EQ(contract->inputs.at("taa_previous").scope.color_mask, 7u);
        EXPECT_TRUE(contract->inputs.at("taa_current").optional);
        EXPECT_TRUE(contract->inputs.at("taa_previous").optional);
    }
    auto conditions = RenderFrameConditions{};
    conditions.diagnostic_capture = true;
    conditions.temporal_difference = true;
    const auto composed = ComposePipelineArtifact(test::LoadProductionPipeline(), catalog);
    ASSERT_TRUE(composed);
    const auto plan = CompileRenderFramePlan(composed.artifact, catalog, CreateRenderFrameEnvironment(conditions));
    ASSERT_TRUE(plan.Succeeded());
}

TEST(RenderGraphCompatibilityTest, DeclaredRouteAndSourceOrderDriveCompilation)
{
    const auto artifact = test::LoadLegacyProductionPipeline();
    auto document = Json::parse(artifact->document->canonical_source);
    for (auto &pass : document["passes"])
        if (pass["id"] == "tone_map") pass["inputs"]["hdr"] = "deferred_lighting.hdr";
    std::reverse(document["passes"].begin(), document["passes"].end());
    const auto plan = CompileRenderFramePlan(Prepare(document), CreateRenderFramePassCatalog(), CreateRenderFrameEnvironment({}));
    ASSERT_TRUE(plan.Succeeded()) << (plan.compilation.diagnostics.empty() ? "" : plan.compilation.diagnostics.front().message);
    bool tone_map = false;
    for (const auto &pass : plan.compilation.graph->Passes())
    {
        const auto &instance = plan.pipeline->instances.at(*pass.user_key);
        if (instance.bindings.id != "tone_map") continue;
        tone_map = true;
        const auto hdr = instance.bindings.inputs.at("hdr");
        const auto producer = std::find_if(plan.pipeline->instances.begin(), plan.pipeline->instances.end(), [](const auto &entry) { return entry.second.bindings.id == "deferred_lighting"; });
        EXPECT_EQ(hdr, producer->second.bindings.outputs.at("hdr"));
        EXPECT_EQ(instance.bindings.aliases.front().role, RenderFrameResourceRole::SceneHdr);
        EXPECT_EQ(instance.bindings.aliases.front().handle, hdr);
    }
    EXPECT_TRUE(tone_map);
    EXPECT_TRUE(std::none_of(plan.compilation.graph->Passes().begin(), plan.compilation.graph->Passes().end(), [&](const auto &pass) {
        return plan.pipeline->instances.at(*pass.user_key).bindings.id == "temporal_aa_resolve";
    }));
}

TEST(RenderGraphCompatibilityTest, NativeOwnerCapacityAndAttachmentLayoutsAreChecked)
{
    auto document = Json::parse(test::LoadLegacyProductionPipeline()->document->canonical_source);
    auto duplicate = document["passes"][0]; duplicate["id"] = "second_directional"; document["passes"].push_back(duplicate);
    auto result = CompilePipelineArtifact(Prepare(document), CreateRenderFramePassCatalog(), CreateRenderFrameEnvironment({}));
    ASSERT_FALSE(result); EXPECT_EQ(result.diagnostics.front().code, "instance_capacity");
    document["passes"].erase(document["passes"].end() - 1);
    document["imports"]["gbuffer"]["provider"] = "frame.scene_color";
    result = CompilePipelineArtifact(Prepare(document), CreateRenderFramePassCatalog(), CreateRenderFrameEnvironment({}));
    ASSERT_FALSE(result); EXPECT_EQ(result.diagnostics.front().code, "port_layout");
    document = Json::parse(test::LoadLegacyProductionPipeline()->document->canonical_source);
    document["imports"]["pt_output"]["provider"] = "path_trace.history";
    result = CompilePipelineArtifact(Prepare(document), CreateRenderFramePassCatalog(), CreateRenderFrameEnvironment({}));
    ASSERT_FALSE(result); EXPECT_EQ(result.diagnostics.front().code, "port_provider");
    document = Json::parse(test::LoadLegacyProductionPipeline()->document->canonical_source);
    for (auto &pass : document["passes"])
        if (pass["id"] == "ray_tracing_blas_build") pass["outputs"]["scratch"]["resource"] = "$imports.geometry";
    result = CompilePipelineArtifact(Prepare(document), CreateRenderFramePassCatalog(), CreateRenderFrameEnvironment({}));
    ASSERT_FALSE(result); EXPECT_EQ(result.diagnostics.front().code, "provider_access");
}

namespace
{
    std::shared_ptr<const data::PipelineArtifact> EditSource(
        std::shared_ptr<const data::PipelineArtifact> original, const std::string &suffix,
        const std::function<void(Json &)> &edit)
    {
        auto bundle = std::make_shared<data::PipelineSourceBundle>(*original->bundle);
        bool found = false;
        for (auto &[identity, source] : bundle->documents) if (identity.ends_with(suffix))
        {
            auto json = Json::parse(source->canonical_source); edit(json);
            const auto parsed = data::ParsePipelineDocument(json.dump(), identity);
            if (!parsed) throw std::runtime_error(parsed.diagnostics.front().message);
            auto replacement = std::make_shared<data::PipelineDocument>(*parsed.document);
            for (const auto &component : replacement->components)
            {
                const auto dependency = "_component_" + component.id;
                replacement->dependencies.emplace(dependency, data::PipelineDependencyDeclaration{component.asset, "render_pipeline", component.pointer + "/asset"});
                if (!bundle->component_sources.contains({identity, component.id}))
                {
                    const auto path = (std::filesystem::path(identity).parent_path() / component.asset).lexically_normal().generic_string();
                    bundle->component_sources[{identity, component.id}] = path;
                }
            }
            source = std::move(replacement); found = true;
        }
        if (!found) throw std::runtime_error("missing source suffix");
        std::string manifest;
        for (const auto &[identity, source] : bundle->documents) manifest += identity + source->source_revision;
        bundle->revision = data::PipelineContentHash(manifest);
        const auto result = resource::PreparePipelineBundle(bundle);
        if (!result) throw std::runtime_error(result.diagnostics.front().message);
        return result.artifact;
    }

    // Compare explicit dependency witnesses in terms of native operations, independent of namespaces.
    Json Edges(const CompiledRenderFramePlan &plan)
    {
        const auto &graph = *plan.compilation.graph; Json result = Json::array();
        for (const auto &pass : graph.Passes()) for (const auto &dependency : pass.dependencies)
        {
            const auto *producer = graph.FindPass(dependency.producer);
            result.push_back({*plan.pipeline->instances.at(*pass.user_key).contract->native_key,
                *plan.pipeline->instances.at(*producer->user_key).contract->native_key, dependency.kind});
        }
        std::sort(result.begin(), result.end()); return result;
    }

    Json ExportProducers(const CompiledRenderFramePlan &plan)
    {
        Json result = Json::object();
        for (const auto &[name, handle] : plan.pipeline->exports)
        {
            for (const auto &pass : plan.compilation.graph->Passes()) for (const auto &use : pass.uses)
                if (use.handle == handle && use.access != RenderGraphAccess::Read)
                    result[name] = *plan.pipeline->instances.at(*pass.user_key).contract->native_key;
        }
        return result;
    }

    void CheckLifetimeCoverage(const CompiledRenderFramePlan &plan)
    {
        const auto &graph = *plan.compilation.graph;
        for (size_t index = 0; index < graph.Passes().size(); ++index)
            for (const auto &use : graph.Passes()[index].uses)
            {
                const auto lifetime = std::find_if(graph.Lifetimes().begin(), graph.Lifetimes().end(), [&](const auto &entry) { return entry.handle == use.handle; });
                ASSERT_NE(lifetime, graph.Lifetimes().end());
                EXPECT_LE(lifetime->first_use, index); EXPECT_GE(lifetime->last_use, index);
            }
        for (const auto &resource : graph.Transients())
        { EXPECT_LE(resource.first_use, resource.last_use); EXPECT_LT(resource.last_use, graph.Passes().size()); }
    }
}

TEST(RenderGraphModularTest, ModularDependencyExportsAndLifetimeContractsMatchBaseline)
{
    const auto catalog = CreateRenderFramePassCatalog();
    const auto modular = render::ComposePipelineArtifact(test::LoadProductionPipeline(), catalog);
    ASSERT_TRUE(modular);
    const auto baseline = test::LoadLegacyProductionPipeline();
    // The full access matrix covers 1024 variants; exercise each dependency branch and export here.
    for (const auto bits : {0U, 1U, 2U, 4U, 8U, 16U, 31U, 63U, 127U, 255U, 266U, 511U, 1023U, 768U, 896U})
    {
        const auto environment = CreateRenderFrameEnvironment(DecodeRenderFrameVariant(bits));
        const auto left = CompileRenderFramePlan(modular.artifact, catalog, environment);
        const auto right = CompileRenderFramePlan(baseline, catalog, environment);
        ASSERT_TRUE(left.Succeeded()) << bits << (left.compilation.diagnostics.empty() ? "" : left.compilation.diagnostics.front().message);
        ASSERT_TRUE(right.Succeeded());
        auto expected_edges = Edges(right);
        const auto conditions = DecodeRenderFrameVariant(bits);
        if (conditions.ray_query_shadow && conditions.ray_tracing_tlas_build &&
            conditions.temporal_aa && !conditions.ray_tracing_path_trace)
        {
            expected_edges.push_back({static_cast<uint64_t>(FixedRenderPassId::TemporalAaResolve),
                static_cast<uint64_t>(FixedRenderPassId::RayTracingTlasBuild), RenderGraphDependencyKind::ContentRead});
            std::sort(expected_edges.begin(), expected_edges.end());
        }
        EXPECT_EQ(Edges(left), expected_edges) << bits;
        EXPECT_EQ(ExportProducers(left), ExportProducers(right)) << bits;
        EXPECT_EQ(left.compilation.graph->Transients().size(), right.compilation.graph->Transients().size());
        CheckLifetimeCoverage(left); CheckLifetimeCoverage(right);
    }
}

TEST(RenderGraphModularTest, LeafParameterEditKeepsPinnedSourcesAndExposesProvenance)
{
    const auto accepted = test::LoadProductionPipeline();
    const auto edited = EditSource(accepted, "/features/temporal_aa/temporal_aa.renderpipeline", [](Json &source) {
        source["interface"]["parameters"]["history_weight_scale"]["default"] = 0.5;
    });
    EXPECT_NE(accepted->definition_hash, edited->definition_hash);
    EXPECT_EQ(accepted->document, edited->document);
    const auto catalog = CreateRenderFramePassCatalog(); const auto environment = CreateRenderFrameEnvironment({});
    const auto before = CompilePipelineArtifact(accepted, catalog, environment);
    const auto after = CompilePipelineArtifact(edited, catalog, environment);
    ASSERT_TRUE(before); ASSERT_TRUE(after);
    bool observed = false;
    for (const auto &[key, instance] : after.pipeline->instances)
        if (instance.contract->type == "render.temporal_aa")
        {
            observed = true; EXPECT_EQ(std::get<double>(instance.bindings.parameters.at("history_weight_scale")), 0.5);
            EXPECT_EQ(std::get<double>(before.pipeline->instances.at(key).bindings.parameters.at("history_weight_scale")), 1.0);
        }
    ASSERT_TRUE(observed);
    for (const auto &pass : after.pipeline->compilation.graph->ObservationCatalog()->passes)
        if (pass.type_id == "render.temporal_aa")
        {
            EXPECT_EQ(pass.instance_id, "raster/taa/temporal_aa_resolve");
            EXPECT_TRUE(pass.source_file.ends_with("features/temporal_aa/temporal_aa.renderpipeline"));
            EXPECT_EQ(pass.source_pointer, "/passes/0"); EXPECT_FALSE(pass.instantiation_chain.empty());
            EXPECT_EQ(pass.bundle_revision, edited->bundle->revision);
            const auto provenance = Json::parse(pass.binding_provenance);
            EXPECT_TRUE(provenance["inputs"]["hdr"]["file"].get<std::string>().ends_with("raster/deferred.renderpipeline"));
            EXPECT_EQ(provenance["inputs"]["hdr"]["pointer"], "/components/taa/inputs/hdr");
            EXPECT_EQ(provenance["parameters"]["history_weight_scale"]["pointer"], "/interface/parameters/history_weight_scale/default");
            EXPECT_EQ(provenance["outputs"]["color"]["target"]["pointer"], "/components/raster/targets/taa_output");
        }
}

TEST(RenderGraphModularTest, PublicBindingsAndNativeLimitsRejectWithSourceChains)
{
    const auto original = test::LoadProductionPipeline(); const auto catalog = CreateRenderFramePassCatalog();
    const auto check = [&](const std::string &suffix, const std::function<void(Json &)> &edit, const std::string &code) {
        const auto result = CompilePipelineArtifact(EditSource(original, suffix, edit), catalog, CreateRenderFrameEnvironment({}));
        ASSERT_FALSE(result); EXPECT_EQ(result.diagnostics.front().code, code) << result.diagnostics.front().message;
        EXPECT_FALSE(result.diagnostics.front().source.empty()); EXPECT_FALSE(result.diagnostics.front().pointer.empty());
    };
    check("/raster/deferred.renderpipeline", [](Json &j) { j["components"]["lighting"]["inputs"]["ao"] = "ssao.ssao_filter.ao"; }, "composition");
    check("/raster/deferred.renderpipeline", [](Json &j) { j["components"]["taa"]["parameters"]["unknown"] = 1; }, "composition");
    check("/raster/deferred.renderpipeline", [](Json &j) { j["components"]["taa"]["parameters"]["history_weight_scale"] = 2.0; }, "composition");
    check("/features/ssao/ssao.renderpipeline", [](Json &j) { j["interface"]["inputs"]["gbuffer"]["kind"] = "buffer"; }, "composition");
    check("/raster/deferred.renderpipeline", [](Json &j) { j["components"]["taa_copy"] = j["components"]["taa"]; }, "instance_capacity");
    check("/features/temporal_aa/temporal_aa.renderpipeline", [](Json &j) { j["passes"][0]["outputs"]["color"]["resource"] = "$inputs.history"; }, "composition");
    check("/features/height_fog/height_fog.renderpipeline", [](Json &j) { j["passes"][0]["outputs"]["hdr"]["predecessor"] = "$inputs.gbuffer"; }, "lineage");
}

TEST(RenderGraphModularTest, RepeatedStatelessComponentAutomaticallyAddsMetricsAndIndependentBindings)
{
    const auto original = test::LoadProductionPipeline();
    const auto edited = EditSource(original, "/scene3d.renderpipeline", [](Json &root) {
        root["components"]["probe"] = {{"asset", "features/ssao/ssao.renderpipeline"}, {"inputs", {{"gbuffer", "raster.gbuffer"}}}};
        root["exports"]["probe"] = "probe.filtered";
    });
    const auto result = CompilePipelineArtifact(edited, CreateRenderFramePassCatalog(), CreateRenderFrameEnvironment({}));
    ASSERT_TRUE(result) << result.diagnostics.front().message;
    std::map<std::string, RenderGraphResourceHandle> outputs;
    for (const auto &[key, instance] : result.pipeline->instances)
    {
        (void)key;
        if (instance.contract->type == "render.ssao_filter") outputs[instance.bindings.id] = instance.bindings.outputs.at("ao");
    }
    ASSERT_EQ(outputs.size(), 2U); EXPECT_NE(outputs.begin()->second, outputs.rbegin()->second);
    const auto observation = result.pipeline->compilation.graph->ObservationCatalog();
    EXPECT_TRUE(std::any_of(observation->passes.begin(), observation->passes.end(), [](const auto &pass) { return pass.instance_id == "probe/ssao_filter" && pass.live; }));
    RenderGraphExecutor executor; executor.BeginFrame(*result.pipeline->compilation.graph);
    const auto report = Json::parse(SerializeGraphObservation(executor.GetObservation()));
    bool measured = false;
    for (const auto &pass : report.at("passes")) if (pass.at("id") == "probe/ssao_filter")
    { measured = true; EXPECT_TRUE(pass.contains("cpu")); EXPECT_TRUE(pass.contains("gpu")); EXPECT_TRUE(pass.contains("work")); }
    EXPECT_TRUE(measured);
}

TEST(RenderGraphModularTest, SelectedRootsRespectRuntimeReadinessAndAuthoredFallback)
{
    const auto catalog = CreateRenderFramePassCatalog();
    const auto path = test::LoadPipelineRoot("pipeline/path_tracing.renderpipeline");
    const auto raster = test::LoadPipelineRoot("pipeline/raster.renderpipeline");
    const auto has_pt = [](const CompiledRenderFramePlan &plan) {
        return std::any_of(plan.compilation.graph->Passes().begin(), plan.compilation.graph->Passes().end(), [&](const auto &pass) {
            return plan.pipeline->instances.at(*pass.user_key).contract->type == "render.path_trace";
        });
    };
    RenderFrameConditions ready; ready.ray_tracing_path_trace = true;
    const auto loading = CompileRenderFramePlan(path, catalog, CreateRenderFrameEnvironment({}));
    const auto active = CompileRenderFramePlan(path, catalog, CreateRenderFrameEnvironment(ready));
    const auto forced_raster = CompileRenderFramePlan(raster, catalog, CreateRenderFrameEnvironment(ready));
    ASSERT_TRUE(loading.Succeeded()); ASSERT_TRUE(active.Succeeded()); ASSERT_TRUE(forced_raster.Succeeded());
    EXPECT_FALSE(has_pt(loading)); EXPECT_TRUE(has_pt(active)); EXPECT_FALSE(has_pt(forced_raster));
}
