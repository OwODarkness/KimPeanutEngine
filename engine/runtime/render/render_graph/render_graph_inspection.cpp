#include "render_graph_inspection.h"

#include <algorithm>
#include <map>
#include <set>
#include <nlohmann/json.hpp>
#include "graphics/backend/common/render_backend.h"

namespace kpengine::render
{
    namespace
    {
        using Json = nlohmann::json;
        template <class T> Json Optional(const std::optional<T> &value)
        { return value ? Json(*value) : Json(nullptr); }

        const char *DependencyName(RenderGraphDependencyKind kind)
        {
            switch (kind)
            {
            case RenderGraphDependencyKind::ContentRead: return "content_read";
            case RenderGraphDependencyKind::PreservingWrite: return "preserving_write";
            case RenderGraphDependencyKind::SuccessPrerequisite: return "success_prerequisite";
            case RenderGraphDependencyKind::StorageOrder: return "storage_order";
            }
            return "unknown";
        }

        const char *UsageName(RenderGraphUsage usage)
        {
            constexpr const char *names[]{"undefined", "sampled", "color_attachment", "depth_attachment", "transfer_source",
                "transfer_destination", "as_build_input", "as_build_output", "as_read", "storage_read", "storage_write", "present",
                "indirect_arguments", "vertex_input", "index_input"};
            return names[static_cast<size_t>(usage)];
        }
        const char *StageName(RenderGraphStage stage)
        {
            constexpr const char *names[]{"none", "fragment_shader", "compute_shader", "ray_tracing_shader", "transfer",
                "vertex_shader", "draw_indirect", "vertex_input"};
            return names[static_cast<size_t>(stage)];
        }
        const char *UnitName(GraphMetricUnit unit)
        {
            constexpr const char *names[]{"count", "bytes", "milliseconds", "ratio", "scalar"};
            return names[static_cast<size_t>(unit)];
        }
        const char *AggregationName(GraphMetricAggregation aggregation)
        {
            constexpr const char *names[]{"sum", "latest", "minimum", "maximum"};
            return names[static_cast<size_t>(aggregation)];
        }

        Json Definition(const GraphObservationPass &pass)
        {
            Json result{{"id", pass.instance_id}, {"token", pass.token}, {"name", pass.name},
                {"type", pass.type_id}, {"type_version", pass.type_version}, {"tags", pass.tags},
                {"source", {{"file", pass.source_file}, {"line", pass.source_line}, {"symbol", pass.source_symbol}, {"pointer", pass.source_pointer}, {"instantiation_chain", pass.instantiation_chain}, {"revision", pass.source_revision}, {"bundle_revision", pass.bundle_revision}, {"selected_root", pass.selected_root}, {"selection_provenance", pass.selection_provenance}, {"renderer_context_id", pass.renderer_context_id}}},
                {"configuration_hash", pass.configuration_hash},
                {"binding_provenance", pass.binding_provenance.empty() ? Json::object() : Json::parse(pass.binding_provenance)},
                {"condition", pass.condition_expression}, {"enabled", pass.enabled}, {"live", pass.live},
                {"owner", pass.external ? "external" : "renderer"}, {"required", pass.required},
                {"terminal", pass.terminal}, {"side_effect", pass.side_effect},
                {"retained_external_reads", pass.retained_external_reads},
                {"execution_index", Optional(pass.execution_index)}};
            result["uses"] = Json::array();
            for (const auto &use : pass.uses)
                result["uses"].push_back({{"resource", use.resource_id},
                    {"access", use.access == RenderGraphAccess::Read ? "read" : "write"},
                    {"usage", UsageName(use.usage)}, {"stage", StageName(use.stage)},
                    {"scope", {{"all", use.scope.all}, {"color_mask", use.scope.color_mask}, {"depth", use.scope.depth}}},
                    {"attachment_op", static_cast<unsigned>(use.attachment_op)}});
            result["transitions"] = Json::array();
            for (const auto &intent : pass.transitions)
                result["transitions"].push_back({{"resource", intent.resource_id}, {"usage", UsageName(intent.usage)},
                    {"stage", StageName(intent.stage)}, {"scope", {{"all", intent.scope.all},
                        {"color_mask", intent.scope.color_mask}, {"depth", intent.scope.depth}}}});
            result["dependencies"] = Json::array();
            for (const auto &edge : pass.dependencies)
                result["dependencies"].push_back({{"producer_token", edge.producer_token},
                    {"kind", DependencyName(edge.kind)}, {"resource", edge.resource_id}, {"source_field", edge.source_field}});
            result["metric_descriptors"] = Json::array();
            for (const auto &metric : pass.metrics)
                result["metric_descriptors"].push_back({{"id", metric.id}, {"unit", UnitName(metric.unit)},
                    {"aggregation", AggregationName(metric.aggregation)}, {"producer", metric.producer}, {"scope", "pass_instance"}});
            return result;
        }

        Json Pass(const GraphObservationPass &definition, const GraphPassObservation &pass)
        {
            auto result = Definition(definition);
            result["outcome"] = RenderGraphPassOutcomeName(pass.outcome);
            result["reason"] = !definition.enabled ? "condition_false" : !definition.live ? "no_live_root" :
                pass.outcome == RenderGraphPassOutcome::Reused ? "retained_output_reused" :
                pass.outcome == RenderGraphPassOutcome::SkippedExternal ? "external_not_requested" :
                pass.outcome == RenderGraphPassOutcome::SkippedDependency ? "failed_prerequisite" :
                pass.outcome == RenderGraphPassOutcome::Failed ? "recording_failed" :
                pass.outcome == RenderGraphPassOutcome::Pending ? "not_visited" : "scheduled";
            result["cpu"] = {{"total_ms", Optional(pass.cpu_time_ms)}, {"prepare_ms", pass.cpu_prepare_ms},
                {"transitions_ms", pass.cpu_transition_ms}, {"attachments_ms", pass.cpu_attachment_ms},
                {"record_ms", pass.cpu_record_ms}, {"teardown_ms", pass.cpu_teardown_ms}};
            result["gpu"] = {{"ms", Optional(pass.gpu_time_ms)}, {"availability", pass.gpu_availability}};
            result["work"] = {{"available", pass.work_available}, {"counter_reset", pass.counter_reset},
                {"coverage", !pass.work_available ? "unavailable" : definition.external ? "common_recorder_only" : "checked_recorder"},
                {"draw_calls", pass.work_available ? Json(pass.work.draw_calls_emitted) : Json(nullptr)},
                {"instances", pass.work_available ? Json(pass.work.instances_emitted) : Json(nullptr)},
                {"indices", pass.work_available ? Json(pass.work.indices_emitted) : Json(nullptr)},
                {"ray_dispatches", pass.work_available ? Json(pass.work.ray_dispatches_emitted) : Json(nullptr)},
                {"as_builds", pass.work_available ? Json(pass.work.acceleration_structure_builds_emitted) : Json(nullptr)},
                {"pipeline_binds", pass.work_available ? Json(pass.work.pipeline_bind_emitted) : Json(nullptr)},
                {"mesh_binds", pass.work_available ? Json(pass.work.mesh_bind_emitted) : Json(nullptr)},
                {"resource_binds", pass.work_available ? Json(pass.work.resource_binding_bind_emitted) : Json(nullptr)}};
            result["metrics"] = Json::object();
            for (const auto &descriptor : definition.metrics) result["metrics"][descriptor.id] = nullptr;
            for (const auto &metric : pass.metrics) result["metrics"][metric.id] = Optional(metric.value);
            result["diagnostic"] = pass.diagnostic;
            return result;
        }

        Json Resource(const RenderGraphObservationFrame &frame, const GraphObservationResource &resource)
        {
            Json result{{"id", resource.id}, {"name", resource.name}, {"kind", resource.kind == 0 ? "texture" : resource.kind == 1 ? "buffer" : "acceleration_structure"},
                {"version", resource.version}, {"imported", resource.imported},
                {"lifetime", resource.lifetime == RenderGraphResourceLifetime::Imported ? "imported" : "transient"},
                {"producer_token", Optional(resource.producer_token)}, {"exports", resource.exports},
                {"first_use", Optional(resource.first_use)}, {"last_use", Optional(resource.last_use)},
                {"frame_extent", resource.frame_extent}, {"extent_shift", resource.frame_extent_shift}, {"allocation_bytes", nullptr}, {"estimated_bytes", nullptr}};
            if (resource.texture)
            {
                Json formats = Json::array();
                for (const auto &attachment : resource.texture->color_attachments)
                    formats.push_back(static_cast<unsigned>(attachment.format));
                result["texture"] = {{"width", resource.texture->width}, {"height", resource.texture->height},
                    {"samples", resource.texture->sample_count}, {"colors", formats},
                    {"depth", resource.texture->depth ? Json(static_cast<unsigned>(resource.texture->depth->format)) : Json(nullptr)}};
            }
            if (resource.buffer)
            {
                result["buffer_capacity_bytes"] = resource.buffer->capacity_bytes;
                result["buffer_usages"] = static_cast<uint32_t>(resource.buffer->usages);
            }
            const auto observed = std::find_if(frame.resources.begin(), frame.resources.end(),
                [&](const auto &value) { return value.id == resource.id; });
            result["bound"] = observed != frame.resources.end() && observed->bound;
            if (observed != frame.resources.end())
            {
                result["physical_group"] = observed->physical_group ? Json(observed->physical_group) : Json(nullptr);
                result["allocation_bytes"] = Optional(observed->allocation_bytes);
                result["estimated_bytes"] = Optional(observed->estimated_bytes);
                result["extent"] = {{"width", observed->width}, {"height", observed->height}};
            }
            return result;
        }

        Json Header(const RenderGraphObservationFrame &frame)
        {
            return {{"schema", "kimpeanut.render_graph.observation.v1"}, {"catalog_abi", 1},
                {"generation", frame.catalog->generation}, {"definition_hash", frame.catalog->definition_hash},
                {"cpu_frame", frame.cpu_frame}, {"submission_serial", frame.submission_serial},
                {"gpu_complete", frame.gpu_complete}, {"gpu_coverage", frame.gpu_coverage},
                {"mode", frame.mode}, {"graphics_api", frame.graphics_api},
                {"viewport", {{"width", frame.viewport_width}, {"height", frame.viewport_height}}},
                {"succeeded", frame.frame_succeeded}, {"diagnostic", frame.diagnostic}, {"failure_stage", frame.failure_stage},
                {"source_asset_revision", frame.catalog->passes.empty() || frame.catalog->passes.front().bundle_revision.empty() ? Json() : Json(frame.catalog->passes.front().bundle_revision)}, {"shader_revision", nullptr},
                {"resource_history", {{"pool_reuse", nullptr}, {"high_water_bytes", nullptr}, {"retirement", nullptr},
                    {"availability", "allocation_provider_history_not_exposed"}}},
                {"pass_count", frame.catalog->passes.size()}, {"resource_count", frame.catalog->resources.size()},
                {"execution_order", frame.catalog->execution_order},
                {"totals", {{"cpu_scope_sum_ms", Optional(frame.cpu_scope_sum_ms)},
                    {"gpu_scope_sum_ms", Optional(frame.gpu_scope_sum_ms)},
                    {"unique_estimated_bytes", Optional(frame.unique_estimated_bytes)},
                    {"unique_allocation_bytes", Optional(frame.unique_allocation_bytes)}}},
                {"archive", {{"entries", frame.archive ? frame.archive->entries.size() : 0},
                    {"capacity", RenderGraphObservationCollector::kArchiveCapacity},
                    {"evictions", frame.archive ? frame.archive->evictions : 0}}},
                {"observation_cpu_ms", frame.observation_cpu_ms}, {"dropped_gpu_frames", frame.dropped_gpu_frames}};
        }

        GraphInspectionResult Success(Json json)
        { return {true, "ok", json.dump()}; }
        GraphInspectionResult Error(std::string code)
        { return {false, code, Json{{"error", code}}.dump()}; }
    }

    std::string SerializeGraphObservation(const RenderGraphObservationFrame &frame, uint64_t offset, uint64_t limit)
    {
        if (!frame.catalog) return "null";
        auto result = Header(frame);
        result["passes"] = Json::array();
        const size_t end = static_cast<size_t>(std::min<uint64_t>(frame.catalog->passes.size(),
            std::min<uint64_t>(offset, frame.catalog->passes.size()) + std::min<uint64_t>(limit, 64)));
        for (size_t i = static_cast<size_t>(std::min<uint64_t>(offset, end)); i < end; ++i)
            if (i < frame.passes.size()) result["passes"].push_back(Pass(frame.catalog->passes[i], frame.passes[i]));
        result["offset"] = offset;
        result["next_offset"] = end < frame.catalog->passes.size() ? Json(end) : Json(nullptr);
        return result.dump();
    }

    GraphInspectionResult RenderGraphInspection::Query(const GraphInspectionRequest &request)
    {
        std::lock_guard lock(mutex_);
        if (request.operation == "capabilities")
            return Success({{"schema", "kimpeanut.render_graph.capabilities.v1"}, {"snapshot_capacity", kSnapshotCapacity},
                {"max_page_size", kPageCapacity}, {"pending_frame_capacity", RenderGraphObservationCollector::kPendingFrameCapacity},
                {"outcome_archive_capacity", RenderGraphObservationCollector::kArchiveCapacity},
                {"gpu_pass_capacity", graphics::kMaxGpuProfilePasses}, {"blocking_gpu_reads", false},
                {"snapshot_kinds", {"latest", "last_failure"}},
                {"custom_metrics", true}, {"source_assets", "immutable_source_closure"},
                {"hot_reload", "isolated_runtime_pipeline_transactions; pinned_shaders"}, {"native_implementation_changes_require_build", true},
                {"builtin_metrics", {"cpu.total_ms", "cpu.prepare_ms", "cpu.transitions_ms", "cpu.attachments_ms",
                    "cpu.record_ms", "cpu.teardown_ms", "gpu.ms", "work.draw_calls", "work.instances", "work.indices",
                    "work.ray_dispatches", "work.as_builds", "work.pipeline_binds", "work.mesh_binds", "work.resource_binds"}}});
        if (request.limit == 0 || request.limit > kPageCapacity) return Error("invalid_page_size");
        if (!request.token.empty() && !request.pass_id.empty()) return Error("selector_requires_new_snapshot");
        std::string token = request.token;
        if (token.empty())
        {
            if (request.operation != "snapshot") return Error("snapshot_token_required");
            if (request.kind != "latest" && request.kind != "last_failure") return Error("invalid_snapshot_kind");
            const auto &source = request.kind == "last_failure" ? failure_source_ : source_;
            auto frame = source ? source() : nullptr;
            if (!frame || !frame->catalog) return Error("observation_unavailable");
            if (!request.pass_id.empty())
            {
                const auto *current = FindGraphPass(*frame, request.pass_id);
                if (!current || request.outcome != RenderGraphPassOutcomeName(current->outcome))
                {
                    std::shared_ptr<const RenderGraphObservationFrame> selected;
                    if (frame->archive)
                        for (const auto &entry : frame->archive->entries)
                        {
                            if (entry.token == 0 || entry.token > entry.frame->catalog->passes.size()) continue;
                            const auto &definition = entry.frame->catalog->passes[entry.token - 1];
                            if (definition.instance_id == request.pass_id &&
                                request.outcome == RenderGraphPassOutcomeName(entry.outcome))
                            { selected = entry.frame; break; }
                        }
                    if (!selected) return Error("matching_observation_expired_or_unavailable");
                    frame = std::move(selected);
                }
            }
            token = std::to_string(next_token_++);
            pins_.push_back({token, std::move(frame)});
            if (pins_.size() > kSnapshotCapacity) pins_.pop_front();
        }
        const auto pin = std::find_if(pins_.begin(), pins_.end(), [&](const auto &entry) { return entry.token == token; });
        if (pin == pins_.end()) return Error("snapshot_expired_or_unknown");
        const auto &frame = *pin->frame;
        if (request.operation == "snapshot")
        {
            auto result = Json::parse(SerializeGraphObservation(frame, request.offset, request.limit));
            result["snapshot_token"] = token;
            return Success(std::move(result));
        }
        if (request.operation == "resource")
        {
            auto result = Header(frame); result["snapshot_token"] = token; result["resources"] = Json::array();
            const auto &resources = frame.catalog->resources;
            if (!request.id.empty())
            {
                const auto found = std::find_if(resources.begin(), resources.end(), [&](const auto &entry) { return entry.id == request.id; });
                if (found == resources.end()) return Error("resource_not_found");
                result["resources"].push_back(Resource(frame, *found));
            }
            else
            {
                const auto start = std::min<uint64_t>(request.offset, resources.size());
                const auto end = std::min<uint64_t>(start + request.limit, resources.size());
                for (auto i = start; i < end; ++i) result["resources"].push_back(Resource(frame, resources[i]));
                result["next_offset"] = end < resources.size() ? Json(end) : Json(nullptr);
            }
            return Success(std::move(result));
        }
        if (request.operation == "pass" || request.operation == "explain")
        {
            const auto &passes = frame.catalog->passes;
            const auto found = std::find_if(passes.begin(), passes.end(), [&](const auto &entry) { return entry.instance_id == request.id; });
            if (found == passes.end()) return Error("pass_not_found");
            const auto index = static_cast<size_t>(found - passes.begin());
            if (index >= frame.passes.size()) return Error("observation_incomplete");
            auto result = Pass(*found, frame.passes[index]);
            result["snapshot_token"] = token;
            result["generation"] = frame.catalog->generation;
            result["cpu_frame"] = frame.cpu_frame;
            result["dependency_witnesses"] = Json::array();
            for (const auto &edge : found->dependencies)
            {
                const auto producer = std::find_if(passes.begin(), passes.end(), [&](const auto &p) { return p.token == edge.producer_token; });
                if (producer == passes.end()) continue;
                const auto producer_index = static_cast<size_t>(producer - passes.begin());
                result["dependency_witnesses"].push_back({{"id", producer->instance_id}, {"kind", DependencyName(edge.kind)},
                    {"resource", edge.resource_id}, {"source_field", edge.source_field},
                    {"outcome", RenderGraphPassOutcomeName(frame.passes[producer_index].outcome)}});
            }
            return Success(std::move(result));
        }
        if (request.operation == "diff")
        {
            const auto other = std::find_if(pins_.begin(), pins_.end(), [&](const auto &entry) { return entry.token == request.other_token; });
            if (other == pins_.end()) return Error("other_snapshot_expired_or_unknown");
            const auto &after = *other->frame;
            std::map<std::string, Json> before_definitions, after_definitions;
            for (const auto &pass : frame.catalog->passes) before_definitions.emplace(pass.instance_id, Definition(pass));
            for (const auto &pass : after.catalog->passes) after_definitions.emplace(pass.instance_id, Definition(pass));
            Json changes = Json::array();
            for (const auto &[id, definition] : before_definitions)
                if (!after_definitions.contains(id)) changes.push_back({{"id", id}, {"change", "removed"}});
                else if (definition != after_definitions.at(id)) changes.push_back({{"id", id}, {"change", "modified"}});
            for (const auto &[id, definition] : after_definitions)
                if (!before_definitions.contains(id)) changes.push_back({{"id", id}, {"change", "added"}});
            std::map<std::string, Json> before_resources, after_resources;
            const auto resource_definitions = [](const auto &observation, auto &definitions) {
                for (const auto &resource : observation.catalog->resources)
                {
                    auto definition = Resource(observation, resource);
                    for (const char *field : {"bound", "physical_group", "allocation_bytes", "estimated_bytes", "extent"})
                        definition.erase(field);
                    definitions.emplace(resource.id, std::move(definition));
                }
            };
            resource_definitions(frame, before_resources); resource_definitions(after, after_resources);
            for (const auto &[id, definition] : before_resources)
                if (!after_resources.contains(id)) changes.push_back({{"resource", id}, {"change", "removed"}});
                else if (definition != after_resources.at(id)) changes.push_back({{"resource", id}, {"change", "modified"}});
            for (const auto &[id, definition] : after_resources)
                if (!before_resources.contains(id)) changes.push_back({{"resource", id}, {"change", "added"}});
            auto result = Json{{"from", token}, {"to", request.other_token}, {"changes", Json::array()}, {"change_count", changes.size()}};
            const auto start = std::min<uint64_t>(request.offset, changes.size());
            const auto end = std::min<uint64_t>(start + request.limit, changes.size());
            for (auto i = start; i < end; ++i) result["changes"].push_back(changes[i]);
            result["next_offset"] = end < changes.size() ? Json(end) : Json(nullptr);
            result["from_definition_hash"] = frame.catalog->definition_hash;
            result["to_definition_hash"] = after.catalog->definition_hash;
            result["scope_sum_delta_ms"] = {
                {"cpu", frame.cpu_scope_sum_ms && after.cpu_scope_sum_ms ? Json(*after.cpu_scope_sum_ms - *frame.cpu_scope_sum_ms) : Json(nullptr)},
                {"gpu", frame.gpu_scope_sum_ms && after.gpu_scope_sum_ms ? Json(*after.gpu_scope_sum_ms - *frame.gpu_scope_sum_ms) : Json(nullptr)}};
            result["cpu_frame_delta"] = static_cast<int64_t>(after.cpu_frame) - static_cast<int64_t>(frame.cpu_frame);
            return Success(std::move(result));
        }
        return Error("unknown_operation");
    }
}
