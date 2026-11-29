#include "asset/asset_manager.h"
#include "asset/pipeline.h"
#include "asset/pipeline_loader.h"
#include "resource/pipeline_processor.h"
#include "render/renderer_frame_targets.h"
#include "render/render_graph/render_graph_inspection.h"
#include "render/render_pass_declaration.h"
#include "render/render_graph/pipeline_compiler.h"
#include "pipeline_workflow/pipeline_workflow.h"
#include "asset/asset_product.h"

#include <iostream>
#include <thread>
#include <nlohmann/json.hpp>

int main(int argc, char **argv)
{
    // Existing subsystems log to cout; reserve stdout for the machine-readable report.
    std::ostream json_output(std::cout.rdbuf());
    std::cout.rdbuf(std::cerr.rdbuf());
    using namespace kpengine;
    using Json = nlohmann::json;
    if (argc >= 2 && (std::string_view(argv[1]) == "--serve" || std::string_view(argv[1]) == "--request"))
    {
        try
        {
            runtime::PipelineWorkflowOptions options;
            options.executable_identity = asset::Sha256File(std::filesystem::weakly_canonical(argv[0])).ToHex();
            const bool serve = std::string_view(argv[1]) == "--serve";
            if (!serve && argc < 3) return 2;
            for (int i = serve ? 2 : 3; i < argc; i += 2)
            {
                if (i + 1 == argc) return 2;
                if (std::string_view(argv[i]) == "--source-root") options.source_root = argv[i + 1];
                else if (std::string_view(argv[i]) == "--storage-root") options.storage_root = argv[i + 1];
                else return 2;
            }
            runtime::PipelineWorkflow workflow(std::move(options));
            if (!serve)
            {
                auto result = Json::parse(workflow.Execute(argv[2]));
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
                while (result.value("status", "") == "local_valid_pending_graph" && std::chrono::steady_clock::now() < deadline)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                    result = Json::parse(workflow.Execute(Json{{"op", "status"}, {"ticket", result.at("ticket")}}.dump()));
                }
                json_output << result.dump() << std::endl;
                return result.value("status", "") == "rejected" ? 1 : 0;
            }
            // Bound input before allocation; stdout is a JSON-lines protocol, not a log stream.
            std::string line; line.reserve(4096); char ch;
            while (std::cin.get(ch))
            {
                if (ch == '\n') { json_output << workflow.Execute(line) << std::endl; line.clear(); }
                else if (line.size() < 1024 * 1024) line += ch;
                else { std::cerr << "workflow input exceeds one MiB\n"; return 2; }
            }
            return 0;
        }
        catch (const std::exception &error) { json_output << Json{{"status", "rejected"}, {"code", "startup"}, {"message", error.what()}}.dump() << std::endl; return 1; }
    }
    auto contracts = render::CreateRenderFramePassCatalog();
    std::string diagnostic;
    if (argc == 2 && std::string_view(argv[1]) == "--catalog")
    { json_output << contracts.Describe() << '\n'; return 0; }
    if (argc != 2 && argc != 3)
    { std::cerr << "Usage: KimPeanutPipeline <source.renderpipeline> [raster|hybrid|path-tracing] | --catalog\n"; return 2; }
    const auto errors = [&json_output](const std::vector<data::PipelineDiagnostic> &diagnostics) {
        Json report{{"valid", false}, {"diagnostics", Json::array()}};
        for (const auto &error : diagnostics) report["diagnostics"].push_back({{"source", error.source},
            {"pointer", error.pointer}, {"code", error.code}, {"message", error.message}});
        json_output << report.dump(2) << '\n';
    };
    asset::AssetRegisterInfo loaded{};
    std::vector<data::PipelineDiagnostic> load_errors;
    if (!asset::LoadPipelineAsset(argv[1], loaded, &diagnostic, &load_errors))
    { errors(load_errors); return 1; }
    const auto source = std::dynamic_pointer_cast<asset::PipelineResource>(loaded.resource);
    auto &assets = asset::AssetManager::GetInstance();
    std::vector<data::PipelineDependencyRevision> revisions;
    std::vector<asset::AssetID> dependencies;
    for (const auto &request : loaded.dependency_requests)
    {
        const auto id = assets.LoadSync(request.path);
        if (!id.IsValid() || id.type != request.expected_type)
        { errors({{argv[1], "/dependencies", "asset_dependency", "dependency failed to load with its declared type"}}); return 1; }
        dependencies.push_back(id);
    }
    size_t dependency_index = 0;
    for (const auto &[name, unused] : source->document->dependencies)
    { (void)unused; revisions.push_back({name, dependencies.at(dependency_index++).Pack(), {}}); }
    const auto artifact = resource::PreparePipelineBundle(source->bundle, std::move(revisions));
    if (!artifact) { errors(artifact.diagnostics); return 1; }
    render::RenderFrameConditions conditions;
    const std::string_view mode = argc == 3 ? argv[2] : "raster";
    if (mode != "raster" && mode != "hybrid" && mode != "path-tracing") return 2;
    conditions.ray_tracing_path_trace = mode == "path-tracing";
    conditions.ray_query_shadow = mode == "hybrid";
    conditions.ray_tracing_blas_build = conditions.ray_tracing_tlas_build = mode != "raster";
    auto environment = render::CreateRenderFrameEnvironment(conditions);
    environment.width = 1280; environment.height = 720;
    environment.providers["fixture.hdr"] = {data::PipelineResourceKind::Texture,
        render::RendererFrameTargets::DescribeSceneHdr(1280, 720), {}, true};
    environment.providers["fixture.gbuffer"] = {data::PipelineResourceKind::Texture,
        render::RendererFrameTargets::BuildDesc(render::RenderTargetName::GBuffer, 1280, 720), {}, true};
    environment.providers["frame.scene_color"] = {data::PipelineResourceKind::Texture,
        render::RendererFrameTargets::BuildDesc(render::RenderTargetName::SceneColor, 1280, 720), {}, true};
    std::shared_ptr<render::CompiledPipeline> pipeline;
    std::vector<data::PipelineDiagnostic> diagnostics;
    if (argc == 3)
    {
        auto frame = render::CompileRenderFramePlan(artifact.artifact, contracts, environment);
        if (frame.Succeeded()) pipeline = std::move(frame.pipeline);
        else for (const auto &error : frame.compilation.diagnostics)
            diagnostics.push_back({source->document->source, error.source_field, "scene_compile", error.message});
    }
    else
    {
        auto result = render::CompilePipelineArtifact(artifact.artifact, contracts, environment);
        pipeline = std::move(result.pipeline); diagnostics = std::move(result.diagnostics);
    }
    const bool valid = pipeline && diagnostics.empty();
    Json report{{"valid", valid}, {"validation_only", true}, {"native_catalog", "production"},
        {"validation_scope", argc == 3 ? "scene_frame" : "typed_graph"}, {"diagnostics", Json::array()}};
    for (const auto &error : diagnostics)
        report["diagnostics"].push_back({{"source", error.source}, {"pointer", error.pointer}, {"code", error.code}, {"message", error.message}});
    if (valid)
    {
        render::RenderGraphExecutor executor;
        executor.BeginFrame(*pipeline->compilation.graph);
        report["source_manifest"] = Json::array();
        for (const auto &[identity, document] : source->bundle->documents)
            report["source_manifest"].push_back({{"source", identity}, {"revision", document->source_revision}, {"kind", document->kind}});
        report["definition_hash"] = pipeline->artifact->definition_hash;
        report["compatibility_hash"] = pipeline->compatibility_hash;
        report["graph"] = Json::parse(render::SerializeGraphObservation(executor.GetObservation()));
    }
    json_output << report.dump(2) << '\n';
    return valid ? 0 : 1;
}
