#pragma once

#include <string>
#include "pipeline_compiler.h"

namespace kpengine::render
{
    // Compares immutable source semantics and effective forwarded native parameters.
    std::string DescribePipelineChange(const data::PipelineArtifact &before,
        const data::PipelineArtifact &after, const NativePipelinePassCatalog &catalog);
}
