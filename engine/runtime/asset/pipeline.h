#pragma once

#include "asset_payload.h"
#include "data/pipeline_declaration.h"

namespace kpengine::asset
{
    struct PipelineResource final : IAssetPayload
    {
        std::shared_ptr<const data::PipelineDocument> document;
        std::shared_ptr<const data::PipelineSourceBundle> bundle;
        AssetType GetAssetType() const noexcept override { return AssetType::KPAT_RenderPipeline; }
    };
}
