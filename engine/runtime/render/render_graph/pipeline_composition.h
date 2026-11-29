#pragma once

#include "pipeline_compiler.h"

namespace kpengine::render
{
    struct PipelineCompositionResult
    {
        std::shared_ptr<const data::PipelineArtifact> artifact;
        std::vector<data::PipelineDiagnostic> diagnostics;
        explicit operator bool() const noexcept { return artifact && diagnostics.empty(); }
    };

    PipelineCompositionResult ComposePipelineArtifact(
        std::shared_ptr<const data::PipelineArtifact> artifact,
        const NativePipelinePassCatalog &catalog);
}
