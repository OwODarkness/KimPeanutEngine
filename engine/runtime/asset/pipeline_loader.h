#pragma once

#include "asset.h"
#include "data/pipeline_declaration.h"
#include <mutex>

namespace kpengine::asset
{
    class PipelineSourceCache final
    {
    public:
        data::PipelineParseResult Parse(const std::string &bytes, const std::string &source, bool &reused);
        void Clear();
    private:
        struct Entry { std::string bytes; std::shared_ptr<const data::PipelineDocument> document; uint64_t access = 0; };
        std::mutex mutex_;
        uint64_t access_ = 0;
        std::map<std::string, Entry> entries_;
    };

    // Fresh immutable disk snapshot; never invalidates a cached or active Asset payload.
    std::shared_ptr<const data::PipelineSourceBundle> RefreshPipelineSource(
        const std::string &path, std::vector<data::PipelineDiagnostic> &diagnostics,
        const std::string &allowed_root = {}, PipelineSourceCache *cache = nullptr,
        const std::map<std::string, std::string> &source_overlays = {});
    bool LoadPipelineAsset(const std::string &path, AssetRegisterInfo &info,
                           std::string *diagnostic = nullptr,
                           std::vector<data::PipelineDiagnostic> *diagnostics = nullptr);
}
