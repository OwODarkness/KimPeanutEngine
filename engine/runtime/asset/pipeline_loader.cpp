#include "pipeline_loader.h"
#include "pipeline.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include "config/path.h"
#include "log/logger.h"

namespace kpengine::asset
{
    namespace
    {
        namespace fs = std::filesystem;
        struct SourceFailure { data::PipelineDiagnostic diagnostic; };

        class SourceCapture
        {
        public:
            explicit SourceCapture(fs::path boundary) : boundary_(fs::weakly_canonical(std::move(boundary))) {}

            std::shared_ptr<const data::PipelineSourceBundle> Capture(const fs::path &path)
            {
                bundle_.root = Read(path, 0);
                std::string manifest;
                for (const auto &[identity, document] : bundle_.documents)
                {
                    // Detect a source edited while the closure was being read.
                    if (data::PipelineContentHash(ReadBytes(identity)) != document->source_revision)
                        Fail(identity, "", "source_changed", "source changed during snapshot capture; retry refresh");
                    manifest += std::to_string(identity.size()) + ":" + identity + ":" + document->source_revision + "\n";
                }
                bundle_.revision = data::PipelineContentHash(manifest);
                return std::make_shared<const data::PipelineSourceBundle>(std::move(bundle_));
            }

        private:
            [[noreturn]] void Fail(const std::string &source, const std::string &pointer,
                                  const std::string &code, std::string message) const
            {
                for (auto it = chain_.rbegin(); it != chain_.rend(); ++it) message += "\n  instantiated from " + *it;
                throw SourceFailure{{source, pointer, code, std::move(message)}};
            }

            std::string ReadBytes(const fs::path &path) const
            {
                std::ifstream file(path, std::ios::binary | std::ios::ate);
                if (!file) Fail(path.string(), "", "asset_load", "cannot open pipeline source");
                const auto size = file.tellg();
                if (size < 0 || static_cast<uint64_t>(size) > data::kMaxPipelineSourceBytes)
                    Fail(path.string(), "", "capacity", "pipeline source exceeds one MiB");
                std::string bytes(static_cast<size_t>(size), '\0'); file.seekg(0);
                if (!file.read(bytes.data(), static_cast<std::streamsize>(bytes.size())))
                    Fail(path.string(), "", "asset_load", "cannot read complete source");
                return bytes;
            }

            bool Within(const fs::path &path) const
            {
                const auto relative = path.lexically_relative(boundary_);
                return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
            }

            std::string Read(const fs::path &requested, size_t depth)
            {
                const auto path = fs::weakly_canonical(requested);
                const auto identity = path.generic_string();
                if (!Within(path)) Fail(identity, "", "path_escape", "pipeline reference escapes its configured source root");
                if (depth > 8) Fail(identity, "", "capacity", "component depth exceeds eight");
                if (active_.contains(identity)) Fail(identity, "", "cycle", "pipeline source dependency cycle: " + identity);
                if (bundle_.documents.contains(identity)) return identity;
                if (bundle_.documents.size() >= 128) Fail(identity, "", "capacity", "source closure exceeds 128 documents");
                const auto bytes = ReadBytes(path);
                total_bytes_ += bytes.size();
                if (total_bytes_ > 8 * 1024 * 1024) Fail(identity, "", "capacity", "source closure exceeds eight MiB");
                const auto parsed = data::ParsePipelineDocument(bytes, identity);
                if (!parsed) Fail(identity, parsed.diagnostics.front().pointer, parsed.diagnostics.front().code, parsed.diagnostics.front().message);
                auto document = std::make_shared<data::PipelineDocument>(*parsed.document);
                active_.insert(identity);
                bundle_.documents.emplace(identity, document);
                for (const auto &component : document->components)
                {
                    const fs::path relative(component.asset);
                    if (relative.is_absolute() || relative.has_root_path())
                        Fail(identity, component.pointer + "/asset", "path_escape", "component requires a relative Asset reference");
                    chain_.push_back(identity + "#" + component.pointer);
                    const auto child = Read(path.parent_path() / relative, depth + 1);
                    if (bundle_.documents.at(child)->schema_version != 2 || bundle_.documents.at(child)->kind != "fragment")
                        Fail(identity, component.pointer + "/asset", "document_kind", "component must reference a schema-v2 fragment");
                    chain_.pop_back();
                    bundle_.component_sources.emplace(std::make_pair(identity, component.id), child);
                    const auto name = "_component_" + component.id;
                    if (!document->dependencies.emplace(name, data::PipelineDependencyDeclaration{
                            component.asset, "render_pipeline", component.pointer + "/asset"}).second)
                        Fail(identity, component.pointer, "dependency", "component dependency name collision");
                }
                for (const auto &[name, dependency] : document->dependencies)
                {
                    (void)name;
                    const fs::path relative(dependency.path);
                    if (relative.is_absolute() || relative.has_root_path() || !Within(fs::weakly_canonical(path.parent_path() / relative)))
                        Fail(identity, dependency.pointer, "path_escape", "dependency escapes its configured source root");
                }
                active_.erase(identity);
                return identity;
            }

            fs::path boundary_;
            data::PipelineSourceBundle bundle_;
            std::set<std::string> active_;
            std::vector<std::string> chain_;
            size_t total_bytes_ = 0;
        };
    }

    std::shared_ptr<const data::PipelineSourceBundle> RefreshPipelineSource(
        const std::string &path, std::vector<data::PipelineDiagnostic> &diagnostics,
        const std::string &allowed_root)
    {
        diagnostics.clear();
        try
        {
            const auto absolute = fs::weakly_canonical(path);
            auto boundary = allowed_root.empty() ? absolute.parent_path() : fs::path(allowed_root);
            if (allowed_root.empty())
            {
                const auto asset_root = fs::weakly_canonical(GetAssetDirectory());
                const auto relative = absolute.lexically_relative(asset_root);
                if (!relative.empty() && !relative.is_absolute() && *relative.begin() != "..") boundary = asset_root;
            }
            return SourceCapture(boundary).Capture(absolute);
        }
        catch (const SourceFailure &error) { diagnostics.push_back(error.diagnostic); }
        catch (const std::exception &error) { diagnostics.push_back({path, "", "asset_load", error.what()}); }
        return {};
    }

    bool LoadPipelineAsset(const std::string &path, AssetRegisterInfo &info, std::string *diagnostic,
                           std::vector<data::PipelineDiagnostic> *diagnostics)
    {
        std::vector<data::PipelineDiagnostic> errors;
        auto bundle = RefreshPipelineSource(path, errors);
        if (diagnostic) diagnostic->clear();
        if (diagnostics) *diagnostics = errors;
        if (!bundle)
        {
            const auto message = errors.front().pointer + ": " + errors.front().message;
            if (diagnostic) *diagnostic = message;
            KP_LOG("AssetPipelineLog", LOG_LEVEL_ERROR, "%s: %s", path.c_str(), message.c_str());
            return false;
        }
        AssetRegisterInfo candidate{};
        candidate.path = path;
        const auto document = bundle->documents.at(bundle->root);
        candidate.name = document->id;
        candidate.type = AssetType::KPAT_RenderPipeline;
        auto payload = std::make_shared<PipelineResource>();
        payload->document = document; payload->bundle = std::move(bundle);
        candidate.resource = std::move(payload);
        for (const auto &[name, dependency] : document->dependencies)
        {
            (void)name;
            const auto resolved = (fs::path(document->source).parent_path() / dependency.path).lexically_normal();
            const auto type = dependency.type == "render_pipeline" ? AssetType::KPAT_RenderPipeline :
                dependency.type == "shader_program" ? AssetType::KPAT_ShaderProgram : AssetType::KPAT_Material;
            candidate.dependency_requests.push_back({resolved.string(), type});
        }
        info = std::move(candidate);
        return true;
    }
}
