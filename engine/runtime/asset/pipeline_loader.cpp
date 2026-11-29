#include "pipeline_loader.h"
#include "pipeline.h"

#include <filesystem>
#include <fstream>
#include "log/logger.h"

namespace kpengine::asset
{
    bool LoadPipelineAsset(const std::string &path, AssetRegisterInfo &info, std::string *diagnostic,
                           std::vector<data::PipelineDiagnostic> *diagnostics)
    {
        const auto fail = [&](const std::string &message) {
            if (diagnostic) *diagnostic = message;
            if (diagnostics && diagnostics->empty()) diagnostics->push_back({path, "", "asset_load", message});
            KP_LOG("AssetPipelineLog", LOG_LEVEL_ERROR, "%s: %s", path.c_str(), message.c_str());
            return false;
        };
        if (diagnostic) diagnostic->clear();
        if (diagnostics) diagnostics->clear();
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file) return fail("cannot open pipeline source");
        const auto size = file.tellg();
        if (size < 0 || static_cast<uint64_t>(size) > data::kMaxPipelineSourceBytes)
            return fail("pipeline source exceeds one MiB");
        std::string source(static_cast<size_t>(size), '\0');
        file.seekg(0);
        if (!file.read(source.data(), static_cast<std::streamsize>(source.size()))) return fail("cannot read complete source");
        auto parsed = data::ParsePipelineDocument(source, path);
        if (!parsed)
        {
            if (diagnostics) *diagnostics = parsed.diagnostics;
            return fail(parsed.diagnostics.front().pointer + ": " + parsed.diagnostics.front().message);
        }
        AssetRegisterInfo candidate{};
        candidate.path = path;
        candidate.name = parsed.document->id;
        candidate.type = AssetType::KPAT_RenderPipeline;
        auto payload = std::make_shared<PipelineResource>();
        payload->document = parsed.document;
        candidate.resource = std::move(payload);
        for (const auto &[name, dependency] : parsed.document->dependencies)
        {
            (void)name;
            const std::filesystem::path relative(dependency.path);
            if (relative.is_absolute() || relative.has_root_name() || relative.has_root_directory())
                return fail(dependency.pointer + "/path: expected a relative dependency path");
            const auto resolved = (std::filesystem::path(path).parent_path() / relative).lexically_normal();
            candidate.dependency_requests.push_back({resolved.string(), dependency.type == "shader_program"
                ? AssetType::KPAT_ShaderProgram : AssetType::KPAT_Material});
        }
        info = std::move(candidate);
        return true;
    }
}
