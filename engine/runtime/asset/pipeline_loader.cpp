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
            SourceCapture(fs::path boundary, PipelineSourceCache *cache, const std::map<std::string, std::string> &overlays)
                : boundary_(fs::weakly_canonical(std::move(boundary))), cache_(cache), overlays_(overlays) {}

            std::shared_ptr<const data::PipelineSourceBundle> Capture(const fs::path &path)
            {
                bundle_.root = Read(path, 0);
                std::string manifest;
                for (const auto &[identity, document] : bundle_.documents)
                {
                    // Detect a source edited while the closure was being read.
                    if (ReadBytes(identity) != bundle_.source_bytes.at(identity))
                        Fail(identity, "", "source_changed", "source changed during snapshot capture; retry refresh");
                    manifest += std::to_string(identity.size()) + ":" + identity + ":" + document->source_revision + "\n";
                }
                for (const auto &[edge, child] : bundle_.component_sources)
                {
                    const auto &document = *bundle_.documents.at(edge.first);
                    const auto component = std::find_if(document.components.begin(), document.components.end(), [&](const auto &value) { return value.id == edge.second; });
                    if (fs::weakly_canonical(fs::path(edge.first).parent_path() / component->asset).generic_string() != child)
                        Fail(edge.first, component->pointer + "/asset", "source_changed", "component identity changed during capture");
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
                if (const auto overlay = overlays_.find(path.generic_string()); overlay != overlays_.end())
                {
                    if (overlay->second.size() > data::kMaxPipelineSourceBytes) Fail(path.string(), "", "capacity", "overlay exceeds one MiB");
                    return overlay->second;
                }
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

            bool AllowsDependency(const fs::path &path, const std::string &type) const
            {
                if (Within(path)) return true;
                // The production pipeline workspace declares sibling shader assets without reading them.
                if (type != "shader_program" || path.extension() != ".shader") return false;
                const auto assets = fs::weakly_canonical(GetAssetDirectory());
                const auto relative = path.lexically_relative(assets);
                return boundary_ == assets / "pipeline" && !relative.empty() && *relative.begin() == "shader";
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
                bool reused = false;
                const auto parsed = cache_ ? cache_->Parse(bytes, identity, reused) : data::ParsePipelineDocument(bytes, identity);
                if (reused) ++bundle_.reused_sources; else ++bundle_.parsed_sources;
                bundle_.source_bytes.emplace(identity, bytes);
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
                    if (relative.has_root_path() || !AllowsDependency(fs::weakly_canonical(path.parent_path() / relative), dependency.type))
                        Fail(identity, dependency.pointer, "path_escape", "dependency escapes its configured source root");
                }
                active_.erase(identity);
                return identity;
            }

            fs::path boundary_;
            PipelineSourceCache *cache_;
            const std::map<std::string, std::string> &overlays_;
            data::PipelineSourceBundle bundle_;
            std::set<std::string> active_;
            std::vector<std::string> chain_;
            size_t total_bytes_ = 0;
        };
    }

    data::PipelineParseResult PipelineSourceCache::Parse(const std::string &bytes, const std::string &source, bool &reused)
    {
        std::lock_guard lock(mutex_);
        reused = false;
        if (auto found = entries_.find(source); found != entries_.end() && found->second.bytes == bytes)
        { found->second.access = ++access_; reused = true; return {found->second.document, {}}; }
        auto parsed = data::ParsePipelineDocument(bytes, source);
        if (parsed)
        {
            entries_.erase(source);
            size_t retained_bytes = bytes.size();
            for (const auto &[identity, entry] : entries_) { (void)identity; retained_bytes += entry.bytes.size(); }
            while (!entries_.empty() && (entries_.size() >= 512 || retained_bytes > 16 * 1024 * 1024))
            {
                const auto oldest = std::min_element(entries_.begin(), entries_.end(), [](const auto &a, const auto &b) { return a.second.access < b.second.access; });
                retained_bytes -= oldest->second.bytes.size(); entries_.erase(oldest);
            }
            entries_[source] = {bytes, parsed.document, ++access_};
        }
        return parsed;
    }

    void PipelineSourceCache::Clear()
    { std::lock_guard lock(mutex_); entries_.clear(); }

    std::shared_ptr<const data::PipelineSourceBundle> RefreshPipelineSource(
        const std::string &path, std::vector<data::PipelineDiagnostic> &diagnostics,
        const std::string &allowed_root, PipelineSourceCache *cache,
        const std::map<std::string, std::string> &source_overlays)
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
            return SourceCapture(boundary, cache, source_overlays).Capture(absolute);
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
