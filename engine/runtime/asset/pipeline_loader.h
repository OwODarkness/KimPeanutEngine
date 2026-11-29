#pragma once

#include "asset.h"
#include "data/pipeline_declaration.h"

namespace kpengine::asset
{
    // Fresh immutable disk snapshot; never invalidates a cached or active Asset payload.
    std::shared_ptr<const data::PipelineSourceBundle> RefreshPipelineSource(
        const std::string &path, std::vector<data::PipelineDiagnostic> &diagnostics,
        const std::string &allowed_root = {});
    bool LoadPipelineAsset(const std::string &path, AssetRegisterInfo &info,
                           std::string *diagnostic = nullptr,
                           std::vector<data::PipelineDiagnostic> *diagnostics = nullptr);
}
