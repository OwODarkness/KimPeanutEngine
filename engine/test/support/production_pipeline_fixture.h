#pragma once

#include <stdexcept>
#include "asset/pipeline.h"
#include "asset/pipeline_loader.h"
#include "config/path.h"
#include "resource/pipeline_processor.h"
#include "render/prepared_render_asset_catalog.h"

namespace kpengine::test
{
    inline std::shared_ptr<const data::PipelineArtifact> LoadProductionPipeline()
    {
        asset::AssetRegisterInfo loaded{};
        std::string error;
        if (!asset::LoadPipelineAsset(GetAssetDirectory() + "pipeline/production.renderpipeline", loaded, &error))
            throw std::runtime_error(error);
        const auto source = std::dynamic_pointer_cast<asset::PipelineResource>(loaded.resource);
        const auto prepared = resource::PreparePipelineArtifact(source->document, {});
        if (!prepared) throw std::runtime_error(prepared.diagnostics.front().message);
        return prepared.artifact;
    }

    inline void AddProductionPipeline(render::PreparedRenderAssetCatalogBuild &build)
    {
        const asset::AssetID id{90, 1, asset::AssetType::KPAT_RenderPipeline};
        build.pipelines.push_back({id, LoadProductionPipeline(), {}});
        build.built_ins[static_cast<size_t>(render::BuiltInRenderAsset::FramePipeline)] = id;
    }
}
