#pragma once

#include "data/pipeline_declaration.h"

namespace kpengine::resource
{
    struct PipelinePreparationResult
    {
        std::shared_ptr<const data::PipelineArtifact> artifact;
        std::vector<data::PipelineDiagnostic> diagnostics;
        explicit operator bool() const noexcept { return artifact != nullptr && diagnostics.empty(); }
    };

    // Reuses the validated immutable document returned by ParsePipelineDocument.
    PipelinePreparationResult PreparePipelineArtifact(
        std::shared_ptr<const data::PipelineDocument> document,
        std::vector<data::PipelineDependencyRevision> dependencies = {});
    PipelinePreparationResult PreparePipelineBundle(
        std::shared_ptr<const data::PipelineSourceBundle> bundle,
        std::vector<data::PipelineDependencyRevision> dependencies = {});
}
