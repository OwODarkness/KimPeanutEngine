#include "asset/asset_manager.h"
#include "asset/pipeline.h"
#include "asset/pipeline_loader.h"
#include "resource/pipeline_processor.h"
#include "render/passes/tone_map_pipeline_contract.h"
#include "render/renderer_frame_targets.h"
#include "render/render_graph/render_graph_inspection.h"

#include <iostream>
#include <nlohmann/json.hpp>

int main(int argc, char **argv)
{
    // Existing subsystems log to cout; reserve stdout for the machine-readable report.
    std::ostream json_output(std::cout.rdbuf());
    std::cout.rdbuf(std::cerr.rdbuf());
    using namespace kpengine;
    using Json = nlohmann::json;
    render::NativePipelinePassCatalog contracts;
    std::string diagnostic;
    if (!contracts.Register(render::DescribeToneMapPipelineContract(), diagnostic)) return 2;
    if (argc == 2 && std::string_view(argv[1]) == "--catalog")
    { json_output << contracts.Describe() << '\n'; return 0; }
    if (argc != 2)
    { std::cerr << "Usage: KimPeanutPipeline <source.renderpipeline> | --catalog\n"; return 2; }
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
    const auto artifact = resource::PreparePipelineArtifact(source->document, std::move(revisions));
    if (!artifact) { errors(artifact.diagnostics); return 1; }
    render::PipelineCompileEnvironment environment;
    environment.width = 1280; environment.height = 720;
    environment.providers["fixture.hdr"] = {data::PipelineResourceKind::Texture,
        render::RendererFrameTargets::DescribeSceneHdr(1280, 720), {}, true};
    environment.providers["frame.scene_color"] = {data::PipelineResourceKind::Texture,
        render::RendererFrameTargets::BuildDesc(render::RenderTargetName::SceneColor, 1280, 720), {}, true};
    const auto result = render::CompilePipelineArtifact(artifact.artifact, contracts, environment);
    Json report{{"valid", bool(result)}, {"validation_only", true}, {"production_authority", false}, {"diagnostics", Json::array()}};
    for (const auto &error : result.diagnostics)
        report["diagnostics"].push_back({{"source", error.source}, {"pointer", error.pointer}, {"code", error.code}, {"message", error.message}});
    if (result)
    {
        render::RenderGraphExecutor executor;
        executor.BeginFrame(*result.pipeline->compilation.graph);
        report["definition_hash"] = result.pipeline->artifact->definition_hash;
        report["compatibility_hash"] = result.pipeline->compatibility_hash;
        report["graph"] = Json::parse(render::SerializeGraphObservation(executor.GetObservation()));
    }
    json_output << report.dump(2) << '\n';
    return result ? 0 : 1;
}
