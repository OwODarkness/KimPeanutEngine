#pragma once

#include "pipeline_loader.h"
#include <filesystem>

namespace kpengine::asset
{
    class PipelineWorkspace final
    {
    public:
        PipelineWorkspace(std::filesystem::path source_root, std::filesystem::path storage_root);
        const std::filesystem::path &SourceRoot() const noexcept { return source_root_; }
        const std::filesystem::path &StorageRoot() const noexcept { return storage_root_; }
        std::filesystem::path ResolveSource(const std::string &path) const;
        std::vector<std::filesystem::path> DiscoverSources() const;
        std::shared_ptr<const data::PipelineSourceBundle> Capture(
            const std::string &root, std::vector<data::PipelineDiagnostic> &diagnostics,
            const std::map<std::string, std::string> &overlays = {}, bool cold = false);
        bool Store(const std::string &relative, const std::string &json, std::string &error) const;
        std::optional<std::string> ReadStored(const std::string &relative) const;
        static std::string SourceSignature(const data::PipelineSourceBundle &bundle);
    private:
        std::filesystem::path ResolveStored(const std::string &relative) const;
        std::filesystem::path source_root_, storage_root_;
        PipelineSourceCache cache_;
        mutable std::mutex storage_mutex_;
    };
}
