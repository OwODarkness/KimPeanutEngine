#pragma once

#include <stdexcept>
#include "asset/pipeline.h"
#include "asset/pipeline_loader.h"
#include "config/path.h"
#include "resource/pipeline_processor.h"
#include "render/prepared_render_asset_catalog.h"

namespace kpengine::test
{
    inline std::shared_ptr<const data::PipelineArtifact> LoadPipelineRoot(const std::string &relative_path)
    {
        asset::AssetRegisterInfo loaded{};
        std::string error;
        if (!asset::LoadPipelineAsset(GetAssetDirectory() + relative_path, loaded, &error))
            throw std::runtime_error(error);
        const auto source = std::dynamic_pointer_cast<asset::PipelineResource>(loaded.resource);
        const auto prepared = resource::PreparePipelineBundle(source->bundle);
        if (!prepared) throw std::runtime_error(prepared.diagnostics.front().message);
        return prepared.artifact;
    }

    inline std::shared_ptr<const data::PipelineArtifact> LoadProductionPipeline()
    { return LoadPipelineRoot("pipeline/scene3d.renderpipeline"); }

    inline std::shared_ptr<const data::PipelineArtifact> LoadLegacyProductionPipeline()
    {
        asset::AssetRegisterInfo loaded{}; std::string error;
        if (!asset::LoadPipelineAsset(project_root.generic_string() + "/engine/test/unit/render/fixtures/production_v1.renderpipeline", loaded, &error))
            throw std::runtime_error(error);
        const auto source = std::dynamic_pointer_cast<asset::PipelineResource>(loaded.resource);
        return resource::PreparePipelineArtifact(source->document).artifact;
    }

    inline void AddProductionPipeline(render::PreparedRenderAssetCatalogBuild &build,
                                      std::shared_ptr<const data::PipelineArtifact> source = {})
    {
        if (!source) source = LoadProductionPipeline();
        const asset::AssetID root_id{90, 1, asset::AssetType::KPAT_RenderPipeline};
        if (source->bundle)
        {
            std::map<std::string, asset::AssetID> identities;
            uint32_t next_id = 91;
            for (const auto &[identity, document] : source->bundle->documents)
            { (void)document; identities[identity] = identity == source->bundle->root ? root_id : asset::AssetID{next_id++, 1, asset::AssetType::KPAT_RenderPipeline}; }
            const auto add = [&](const std::string &identity) {
                auto bundle = std::make_shared<data::PipelineSourceBundle>(*source->bundle); bundle->root = identity;
                std::vector<data::PipelineDependencyRevision> revisions; std::vector<asset::AssetID> dependencies;
                const auto &document = *bundle->documents.at(identity);
                for (const auto &[name, dependency] : document.dependencies)
                {
                    if (dependency.type != "render_pipeline") throw std::runtime_error("fixture requires pipeline-only source dependencies");
                    const auto child = bundle->component_sources.at({identity, name.substr(11)});
                    const auto id = identities.at(child); dependencies.push_back(id);
                    revisions.push_back({name, id.Pack(), bundle->documents.at(child)->source_revision});
                }
                const auto prepared = resource::PreparePipelineBundle(bundle, std::move(revisions));
                if (!prepared) throw std::runtime_error(prepared.diagnostics.front().message);
                build.pipelines.push_back({identities.at(identity), prepared.artifact, std::move(dependencies)});
            };
            for (const auto &[identity, id] : identities) if (id != root_id) add(identity);
            add(source->bundle->root);
        }
        else build.pipelines.push_back({root_id, std::move(source), {}});
        build.selected_pipeline = root_id;
        build.pipeline_selection_source = "test fixture";
    }
}
