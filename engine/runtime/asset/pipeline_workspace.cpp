#include "pipeline_workspace.h"

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace kpengine::asset
{
    namespace
    {
        namespace fs = std::filesystem;
        bool Within(const fs::path &path, const fs::path &root)
        {
            const auto relative = path.lexically_relative(root);
            return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
        }
        std::string ReadBounded(const fs::path &path, uint64_t maximum)
        {
            std::ifstream stream(path, std::ios::binary | std::ios::ate);
            if (!stream) throw std::runtime_error("cannot open workspace record: " + path.string());
            const auto size = stream.tellg();
            if (size < 0 || static_cast<uint64_t>(size) > maximum) throw std::runtime_error("workspace record exceeds budget");
            std::string value(static_cast<size_t>(size), '\0'); stream.seekg(0);
            if (!stream.read(value.data(), static_cast<std::streamsize>(value.size()))) throw std::runtime_error("incomplete workspace record");
            return value;
        }
    }

    PipelineWorkspace::PipelineWorkspace(fs::path source_root, fs::path storage_root)
        : source_root_(fs::weakly_canonical(std::move(source_root))), storage_root_(fs::weakly_canonical(std::move(storage_root))) {}

    fs::path PipelineWorkspace::ResolveSource(const std::string &name) const
    {
        fs::path path(name);
        if (!path.is_absolute()) path = source_root_ / path;
        path = fs::weakly_canonical(path);
        if (!Within(path, source_root_) || path.extension() != ".renderpipeline")
            throw std::runtime_error("pipeline source escapes configured discovery root or has the wrong suffix");
        return path;
    }

    std::vector<fs::path> PipelineWorkspace::DiscoverSources() const
    {
        std::vector<fs::path> paths;
        if (!fs::exists(source_root_)) throw std::runtime_error("pipeline discovery root does not exist");
        size_t visited = 0;
        for (const auto &entry : fs::recursive_directory_iterator(source_root_))
        {
            if (++visited > 4096) throw std::runtime_error("pipeline discovery exceeds 4096 entries");
            if (entry.is_regular_file() && entry.path().extension() == ".renderpipeline")
            {
                paths.push_back(ResolveSource(entry.path().string()));
                if (paths.size() > 512) throw std::runtime_error("pipeline discovery exceeds 512 documents");
            }
        }
        std::sort(paths.begin(), paths.end()); paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
        return paths;
    }

    std::shared_ptr<const data::PipelineSourceBundle> PipelineWorkspace::Capture(
        const std::string &root, std::vector<data::PipelineDiagnostic> &diagnostics,
        const std::map<std::string, std::string> &overlays, bool cold)
    {
        try
        {
            std::map<std::string, std::string> canonical;
            if (overlays.size() > 128) throw std::runtime_error("source overlay exceeds 128 documents");
            size_t bytes = 0;
            for (const auto &[path, text] : overlays)
            {
                bytes += text.size();
                if (bytes > 8 * 1024 * 1024) throw std::runtime_error("source overlays exceed eight MiB");
                const auto identity = ResolveSource(path).generic_string();
                if (!canonical.emplace(identity, text).second) throw std::runtime_error("duplicate overlay identity");
            }
            auto bundle = RefreshPipelineSource(ResolveSource(root).string(), diagnostics, source_root_.string(), cold ? nullptr : &cache_, canonical);
            if (bundle) for (const auto &[identity, unused] : canonical)
            {
                (void)unused;
                if (!bundle->documents.contains(identity))
                { diagnostics.push_back({identity, "", "overlay_scope", "overlay is not in the selected root closure"}); return {}; }
            }
            return bundle;
        }
        catch (const std::exception &error) { diagnostics = {{root, "", "workspace", error.what()}}; return {}; }
    }

    fs::path PipelineWorkspace::ResolveStored(const std::string &relative) const
    {
        const fs::path suffix(relative);
        const auto path = fs::weakly_canonical(storage_root_ / suffix);
        if (suffix.has_root_path() || !Within(path, storage_root_) || path.extension() != ".json")
            throw std::runtime_error("workspace output escapes storage root");
        return path;
    }

    bool PipelineWorkspace::Store(const std::string &relative, const std::string &json, std::string &error) const
    {
        std::lock_guard lock(storage_mutex_);
        try
        {
            const auto path = ResolveStored(relative);
            if (json.size() > 32 * 1024 * 1024) throw std::runtime_error("workspace output exceeds 32 MiB");
            if (fs::exists(path) && ReadBounded(path, 32 * 1024 * 1024) == json) return true;
            fs::create_directories(path.parent_path());
            auto temporary = path; temporary += ".tmp";
            { std::ofstream stream(temporary, std::ios::binary | std::ios::trunc); stream.write(json.data(), static_cast<std::streamsize>(json.size()));
              if (!stream) throw std::runtime_error("cannot persist complete workspace output"); }
            fs::rename(temporary, path);
            return true;
        }
        catch (const std::exception &failure) { error = failure.what(); return false; }
    }

    std::optional<std::string> PipelineWorkspace::ReadStored(const std::string &relative) const
    {
        std::lock_guard lock(storage_mutex_);
        const auto path = ResolveStored(relative);
        if (!fs::exists(path)) return {};
        return ReadBounded(path, 32 * 1024 * 1024);
    }

    std::string PipelineWorkspace::SourceSignature(const data::PipelineSourceBundle &bundle)
    {
        nlohmann::json sources = nlohmann::json::object();
        for (const auto &[identity, document] : bundle.documents)
        {
            const auto bytes = bundle.source_bytes.find(identity);
            sources[identity] = bytes == bundle.source_bytes.end() ? document->canonical_source : bytes->second;
        }
        nlohmann::json edges = nlohmann::json::array();
        for (const auto &[edge, child] : bundle.component_sources) edges.push_back({edge.first, edge.second, child});
        return nlohmann::json{{"root", bundle.root}, {"sources", sources}, {"edges", edges}}.dump();
    }
}
