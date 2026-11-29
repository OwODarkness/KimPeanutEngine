#include "pipeline_impact.h"
#include "pipeline_composition.h"
#include <nlohmann/json.hpp>
#include <algorithm>

namespace kpengine::render
{
    namespace
    {
        using Json = nlohmann::json;
        Json Scalar(const data::PipelineParameter &value)
        { return std::visit([](const auto &entry) { return Json(entry); }, value); }
        Json Shape(Json source)
        {
            if (source.contains("interface") && source["interface"].contains("parameters"))
                for (auto &[name, parameter] : source["interface"]["parameters"].items()) { (void)name; parameter.erase("default"); }
            for (const auto *group : {"passes", "components"}) if (source.contains(group))
                for (auto &entry : source[group]) if (entry.contains("parameters"))
                    for (auto &[name, value] : entry["parameters"].items())
                    { (void)name; if (!value.is_object()) value = "<scalar>"; }
            return source;
        }
        Json Sources(const data::PipelineArtifact &artifact)
        {
            Json result = Json::object();
            if (artifact.bundle) for (const auto &[identity, document] : artifact.bundle->documents)
                result[identity] = Json::parse(document->canonical_source);
            else if (artifact.document) result[artifact.document->source] = Json::parse(artifact.document->canonical_source);
            return result;
        }
        Json EffectiveParameters(const data::PipelineArtifact &artifact, const NativePipelinePassCatalog &catalog)
        {
            const auto composed = ComposePipelineArtifact(std::make_shared<const data::PipelineArtifact>(artifact), catalog);
            Json values = Json::object();
            if (!composed) return values;
            for (const auto &pass : composed.artifact->document->passes)
            {
                const auto contract = catalog.Find(pass.type);
                if (!contract) continue;
                for (const auto &[name, schema] : contract->parameters)
                {
                    const auto supplied = pass.parameters.find(name);
                    if (supplied != pass.parameters.end()) values[pass.id][name] = Scalar(supplied->second);
                    else if (schema.default_value) values[pass.id][name] = Scalar(*schema.default_value);
                }
            }
            return values;
        }
    }

    std::string DescribePipelineChange(const data::PipelineArtifact &before,
        const data::PipelineArtifact &after, const NativePipelinePassCatalog &catalog)
    {
        const auto old_sources = Sources(before), new_sources = Sources(after);
        Json changed = Json::array(), interface_changed = Json::array();
        bool structural = before.bundle && after.bundle && (before.bundle->root != after.bundle->root || before.bundle->component_sources != after.bundle->component_sources);
        for (const auto &[identity, source] : new_sources.items())
        {
            if (!old_sources.contains(identity)) { changed.push_back(identity); structural = true; continue; }
            const auto &previous = old_sources.at(identity);
            if (previous != source) changed.push_back(identity);
            if (Shape(previous) != Shape(source)) structural = true;
            auto old_interface = previous.value("interface", Json::object()), new_interface = source.value("interface", Json::object());
            if (old_interface.contains("parameters")) for (auto &[name, parameter] : old_interface["parameters"].items()) { (void)name; parameter.erase("default"); }
            if (new_interface.contains("parameters")) for (auto &[name, parameter] : new_interface["parameters"].items()) { (void)name; parameter.erase("default"); }
            if (old_interface != new_interface) interface_changed.push_back(identity);
        }
        for (const auto &[identity, source] : old_sources.items())
        { (void)source; if (!new_sources.contains(identity)) { changed.push_back(identity); structural = true; } }
        const auto old_values = EffectiveParameters(before, catalog), new_values = EffectiveParameters(after, catalog);
        const auto composed = ComposePipelineArtifact(std::make_shared<const data::PipelineArtifact>(after), catalog);
        Json parameters = Json::array(), effects = Json::array();
        constexpr const char *impacts[]{"unknown", "recording_only", "history", "resources", "topology", "shader_specialization", "side_effects"};
        if (composed) for (const auto &pass : composed.artifact->document->passes)
        {
            const auto contract = catalog.Find(pass.type); if (!contract || !new_values.contains(pass.id)) continue;
            for (const auto &[name, value] : new_values.at(pass.id).items())
                if (!old_values.contains(pass.id) || !old_values.at(pass.id).contains(name) || old_values.at(pass.id).at(name) != value)
                {
                    const auto schema = contract->parameters.find(name);
                    const auto impact = schema == contract->parameters.end() ? PipelineParameterContract::Impact::Unknown : schema->second.impact;
                    const std::string effect = impacts[static_cast<size_t>(impact)];
                    parameters.push_back({{"instance", pass.id}, {"parameter", name}, {"before", old_values.contains(pass.id) ? old_values.at(pass.id).value(name, Json()) : Json()}, {"after", value}, {"impact", effect}});
                    if (std::find(effects.begin(), effects.end(), effect) == effects.end()) effects.push_back(effect);
                }
        }
        const bool overrides_changed = before.instance_parameters != after.instance_parameters;
        const bool no_effect = !structural && parameters.empty();
        return Json{{"changed_sources", changed}, {"interface_changed", interface_changed}, {"structural", structural},
            {"parameter_changes", parameters}, {"effects", effects}, {"instance_overrides_changed", overrides_changed},
            {"no_effective_parameter_change", no_effect}, {"shadowed_or_provenance_only", no_effect && (!changed.empty() || overrides_changed)},
            {"required_checks", structural ? Json::array({"assembled_graph", "hazards", "liveness", "exports", "affected_consumers"}) : Json::array({"parameter_contracts", "assembled_graph"})},
            {"gpu_history_decision_required", std::find(effects.begin(), effects.end(), "history") != effects.end()},
            {"structure_reuse", false}, {"structure_reuse_reason", "compiled metadata rebinding is not certified; exact full results are cached"}}.dump();
    }
}
