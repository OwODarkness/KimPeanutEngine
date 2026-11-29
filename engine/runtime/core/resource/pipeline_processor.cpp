#include "pipeline_processor.h"

#include <algorithm>
#include <set>

namespace kpengine::resource
{
    PipelinePreparationResult PreparePipelineArtifact(
        std::shared_ptr<const data::PipelineDocument> document,
        std::vector<data::PipelineDependencyRevision> dependencies)
    {
        const auto fail = [&](std::string pointer, std::string message) -> PipelinePreparationResult {
            return {{}, {{document ? document->source : "", std::move(pointer), "dependency_revision", std::move(message)}}};
        };
        if (!document) return fail("", "pipeline source is missing");
        if (document->schema_version != 1 || document->canonical_source.empty())
            return fail("", "expected a validated immutable pipeline document");
        std::sort(dependencies.begin(), dependencies.end(), [](const auto &a, const auto &b) { return a.name < b.name; });
        if (dependencies.size() != document->dependencies.size()) return fail("/dependencies", "resolved dependency count differs from source");
        std::set<std::string> names;
        std::string identity = document->canonical_source;
        for (const auto &dependency : dependencies)
        {
            if (!dependency.asset_identity || !names.insert(dependency.name).second || !document->dependencies.contains(dependency.name))
                return fail("/dependencies", "unresolved, duplicate or unknown dependency identity");
            identity += "\n" + dependency.name + ":" + std::to_string(dependency.asset_identity) + ":";
            identity += dependency.content_revision ? "known:" + std::to_string(dependency.content_revision->size()) + ":" + *dependency.content_revision : "unavailable";
        }
        auto artifact = std::make_shared<data::PipelineArtifact>();
        artifact->document = std::move(document);
        artifact->definition_hash = data::PipelineContentHash(identity);
        artifact->dependencies = std::move(dependencies);
        return {std::move(artifact), {}};
    }
}
