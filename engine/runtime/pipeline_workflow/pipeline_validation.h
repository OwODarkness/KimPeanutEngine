#pragma once

#include "render/render_graph/pipeline_compiler.h"
#include <future>
#include <mutex>
#include <nlohmann/json.hpp>

namespace kpengine::runtime::pipeline_authoring
{
    using Json = nlohmann::json;
    struct ValidationInput
    {
        std::shared_ptr<const data::PipelineArtifact> artifact;
        render::PipelineCompileEnvironment environment;
        std::string scope, signature;
    };
    struct ValidationEvidence { Json report; std::string comparable; };
    class ValidationCache final
    {
    public:
        ValidationCache(std::shared_ptr<const render::NativePipelinePassCatalog> catalog,
                        std::function<std::string(std::string_view)> key);
        std::shared_ptr<const ValidationEvidence> Check(const ValidationInput &, bool cold, bool &reused);
        void Invalidate(const std::string &signature);
        uint64_t Collisions() const;
    private:
        std::shared_ptr<const ValidationEvidence> Compile(const ValidationInput &) const;
        struct Entry
        {
            std::string key, signature;
            std::shared_future<std::shared_ptr<const ValidationEvidence>> future;
        };
        std::shared_ptr<const render::NativePipelinePassCatalog> catalog_;
        std::function<std::string(std::string_view)> key_;
        mutable std::mutex mutex_;
        std::vector<Entry> entries_;
        uint64_t collisions_ = 0;
    };
    Json Diagnostics(const std::vector<data::PipelineDiagnostic> &);
    Json Reject(const std::string &code, const std::string &message);
    render::PipelineCompileEnvironment Environment(const Json &request);
    Json RecipeDefinitions();
}
