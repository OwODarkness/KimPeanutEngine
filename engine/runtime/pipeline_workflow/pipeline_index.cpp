#include "pipeline_index.h"
#include "asset/asset_product.h"
#include <algorithm>
#include <functional>

namespace kpengine::runtime::pipeline_authoring
{
    namespace
    {
        using Json = nlohmann::json;
        Json Diagnostics(const std::vector<data::PipelineDiagnostic> &diagnostics)
        {
            Json values = Json::array();
            for (const auto &entry : diagnostics) values.push_back({{"source", entry.source}, {"pointer", entry.pointer}, {"code", entry.code}, {"message", entry.message}});
            return values;
        }
        Json ContractFor(const Json &catalog, const std::string &type)
        { for (const auto &entry : catalog) if (entry.at("type") == type) return entry; return Json(); }
        Json Instances(const data::PipelineSourceBundle &bundle, const Json &catalog)
        {
            Json instances = Json::array(); size_t expanded = 0;
            std::function<void(const std::string &, const std::string &, const std::string &, const Json &, size_t)> visit;
            visit = [&](const std::string &identity, const std::string &path, const std::string &chain, const Json &binding, size_t depth) {
                if (++expanded > 512 || depth > 8) throw std::runtime_error("index expansion budget exceeded");
                const auto &document = *bundle.documents.at(identity); const auto source = Json::parse(document.canonical_source);
                Json leaves = Json::array();
                for (const auto &pass : document.passes)
                    leaves.push_back({{"id", path.empty() ? pass.id : path + "/" + pass.id}, {"source", identity}, {"pointer", pass.pointer},
                        {"when", source.at("passes").at(static_cast<size_t>(leaves.size())).value("when", Json(true))},
                        {"native_contract", ContractFor(catalog, pass.type)}});
                instances.push_back({{"component", path}, {"root", bundle.root}, {"source", identity}, {"source_revision", document.source_revision},
                    {"instantiation_chain", chain}, {"interface", source.value("interface", Json::object())}, {"binding", binding}, {"leaves", leaves}});
                for (const auto &child : document.components)
                {
                    const auto edge = bundle.component_sources.at({identity, child.id});
                    visit(edge, path.empty() ? child.id : path + "/" + child.id,
                        chain + (chain.empty() ? "" : " <- ") + identity + "#" + child.pointer,
                        source.at("components").at(child.id), depth + 1);
                }
            };
            visit(bundle.root, "", "", Json::object(), 0); return instances;
        }
    }

    nlohmann::json DescribeComponent(const data::PipelineSourceBundle &bundle,
        const std::string &component, const nlohmann::json &native_catalog)
    {
        const auto instances = Instances(bundle, native_catalog);
        for (const auto &instance : instances)
        {
            if (instance.at("component") == component || instance.at("source") == component)
            {
                auto result = instance;
                result["base_revision"] = asset::Sha256(asset::PipelineWorkspace::SourceSignature(bundle)).ToHex();
                result["source_bundle_revision"] = bundle.revision;
                result["cache"] = {{"parsed_sources", bundle.parsed_sources}, {"reused_sources", bundle.reused_sources}};
                return result;
            }
            for (const auto &leaf : instance.at("leaves")) if (leaf.at("id") == component)
            {
                auto result = instance; result["selected_leaf"] = leaf;
                result["base_revision"] = asset::Sha256(asset::PipelineWorkspace::SourceSignature(bundle)).ToHex();
                result["source_bundle_revision"] = bundle.revision; return result;
            }
        }
        throw std::runtime_error("unknown component/qualified leaf in selected root");
    }

    nlohmann::json BuildIndex(asset::PipelineWorkspace &workspace,
        const nlohmann::json &native_catalog, const std::string &abi, const std::string &build)
    {
        Json documents = Json::object(), roots = Json::array(), errors = Json::array();
        size_t parsed = 0, reused = 0;
        for (const auto &path : workspace.DiscoverSources())
        {
            std::vector<data::PipelineDiagnostic> diagnostics;
            const auto bundle = workspace.Capture(path.string(), diagnostics);
            if (!bundle) { for (auto &error : Diagnostics(diagnostics)) errors.push_back(error); continue; }
            parsed += bundle->parsed_sources; reused += bundle->reused_sources;
            for (const auto &[identity, document] : bundle->documents)
            {
                const auto source = Json::parse(document->canonical_source);
                Json dependencies = Json::array();
                for (const auto &[name, dependency] : document->dependencies)
                    dependencies.push_back({{"name", name}, {"path", dependency.path}, {"type", dependency.type}, {"pointer", dependency.pointer}});
                if (!documents.contains(identity)) documents[identity] = {{"source", identity}, {"kind", document->kind}, {"id", document->id},
                    {"source_revision", document->source_revision}, {"content_sha256", asset::Sha256(bundle->source_bytes.at(identity)).ToHex()},
                    {"interface", source.value("interface", Json::object())}, {"dependencies", dependencies}, {"root_consumers", Json::array()}};
            }
            if (bundle->documents.at(bundle->root)->kind != "root") continue;
            const auto revision = asset::Sha256(asset::PipelineWorkspace::SourceSignature(*bundle)).ToHex();
            roots.push_back({{"source", bundle->root}, {"revision", revision}, {"source_bundle_revision", bundle->revision}, {"instances", Instances(*bundle, native_catalog)}});
            for (const auto &[identity, unused] : bundle->documents)
            { (void)unused; documents[identity]["root_consumers"].push_back(bundle->root); }
        }
        Json result{{"validation_scope", "discovery_only"}, {"schema", "kimpeanut.pipeline.index.v1"}, {"native_abi", abi}, {"build_identity", build},
            {"coverage", {{"source_root", workspace.SourceRoot().generic_string()}, {"complete_within_scope", errors.empty()}, {"other_mounts_scanned", false}}},
            {"documents", documents}, {"roots", roots}, {"diagnostics", errors}};
        result["index_revision"] = asset::Sha256(result.dump()).ToHex();
        result["cache"] = {{"parsed_sources", parsed}, {"reused_sources", reused}};
        return result;
    }
}
