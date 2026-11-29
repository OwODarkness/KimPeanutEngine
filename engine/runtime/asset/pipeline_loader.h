#pragma once

#include "asset.h"
#include "data/pipeline_declaration.h"

namespace kpengine::asset
{
    bool LoadPipelineAsset(const std::string &path, AssetRegisterInfo &info,
                           std::string *diagnostic = nullptr,
                           std::vector<data::PipelineDiagnostic> *diagnostics = nullptr);
}
