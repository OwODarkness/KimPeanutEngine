#pragma once

#include "asset/pipeline_workspace.h"
#include <nlohmann/json.hpp>

namespace kpengine::runtime::pipeline_authoring
{
    nlohmann::json DescribeComponent(const data::PipelineSourceBundle &bundle,
        const std::string &component, const nlohmann::json &native_catalog);
    nlohmann::json BuildIndex(asset::PipelineWorkspace &workspace,
        const nlohmann::json &native_catalog, const std::string &abi, const std::string &build);
}
