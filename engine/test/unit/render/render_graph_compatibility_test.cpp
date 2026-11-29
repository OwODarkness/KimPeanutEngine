#include <gtest/gtest.h>
#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include "render/render_pass_declaration.h"
#include "render/render_graph/pipeline_compiler.h"
#include "../../support/production_pipeline_fixture.h"

namespace
{
    using namespace kpengine;
    using namespace kpengine::render;
    using Json = nlohmann::json;

    Json NativeSemantics(const CompiledRenderFramePlan &plan)
    {
        Json passes = Json::array();
        for (const auto &pass : plan.compilation.graph->Passes())
        {
            Json uses = Json::array();
            for (const auto &use : pass.uses)
            {
                auto role = std::find_if(plan.resources.begin(), plan.resources.end(), [&](const auto &r) { return r.handle == use.handle; })->role;
                if (role == RenderFrameResourceRole::Count)
                    for (const auto &[name, root] : plan.pipeline->resources)
                        if (root.index() == use.handle.index() && std::visit([](const auto &v) { return v.resource; }, root) == std::visit([](const auto &v) { return v.resource; }, use.handle))
                        {
                            if (name == "$resources.hdr") role = RenderFrameResourceRole::SceneHdr;
                            if (name == "$resources.ao_raw") role = RenderFrameResourceRole::ScreenSpaceAoRaw;
                            if (name == "$resources.ao_filtered") role = RenderFrameResourceRole::ScreenSpaceAoFiltered;
                        }
                uses.push_back({static_cast<int>(role), static_cast<int>(use.access), static_cast<int>(use.usage),
                    static_cast<int>(use.stage), use.scope.all, use.scope.color_mask, use.scope.depth, static_cast<int>(use.attachment_op)});
            }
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
    const auto artifact = test::LoadProductionPipeline();
    const auto catalog = CreateRenderFramePassCatalog();
    std::ifstream input(std::string(KPENGINE_TEST_SOURCE_DIR) + "/engine/test/unit/render/fixtures/production_legacy_access_hashes.json");
    const auto expected = Json::parse(input);
    ASSERT_EQ(expected.size(), kRenderFrameVariantCount);
    for (size_t bits = 0; bits < kRenderFrameVariantCount; ++bits)
    {
        const auto plan = CompileRenderFramePlan(artifact, catalog, CreateRenderFrameEnvironment(DecodeRenderFrameVariant(bits)));
        ASSERT_TRUE(plan.Succeeded()) << bits << ": " << (plan.compilation.diagnostics.empty() ? "" : plan.compilation.diagnostics.front().message);
        const auto semantics = NativeSemantics(plan);
        ASSERT_EQ(data::PipelineContentHash(semantics.dump()), expected[bits].get<std::string>()) << bits << ": " << semantics.dump();
    }
}

TEST(RenderGraphCompatibilityTest, DeclaredRouteAndSourceOrderDriveCompilation)
{
    const auto artifact = test::LoadProductionPipeline();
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
    auto document = Json::parse(test::LoadProductionPipeline()->document->canonical_source);
    auto duplicate = document["passes"][0]; duplicate["id"] = "second_directional"; document["passes"].push_back(duplicate);
    auto result = CompilePipelineArtifact(Prepare(document), CreateRenderFramePassCatalog(), CreateRenderFrameEnvironment({}));
    ASSERT_FALSE(result); EXPECT_EQ(result.diagnostics.front().code, "instance_capacity");
    document["passes"].erase(document["passes"].end() - 1);
    document["imports"]["gbuffer"]["provider"] = "frame.scene_color";
    result = CompilePipelineArtifact(Prepare(document), CreateRenderFramePassCatalog(), CreateRenderFrameEnvironment({}));
    ASSERT_FALSE(result); EXPECT_EQ(result.diagnostics.front().code, "port_layout");
    document = Json::parse(test::LoadProductionPipeline()->document->canonical_source);
    document["imports"]["pt_output"]["provider"] = "path_trace.history";
    result = CompilePipelineArtifact(Prepare(document), CreateRenderFramePassCatalog(), CreateRenderFrameEnvironment({}));
    ASSERT_FALSE(result); EXPECT_EQ(result.diagnostics.front().code, "port_provider");
    document = Json::parse(test::LoadProductionPipeline()->document->canonical_source);
    for (auto &pass : document["passes"])
        if (pass["id"] == "ray_tracing_blas_build") pass["outputs"]["scratch"]["resource"] = "$imports.geometry";
    result = CompilePipelineArtifact(Prepare(document), CreateRenderFramePassCatalog(), CreateRenderFrameEnvironment({}));
    ASSERT_FALSE(result); EXPECT_EQ(result.diagnostics.front().code, "provider_access");
}
