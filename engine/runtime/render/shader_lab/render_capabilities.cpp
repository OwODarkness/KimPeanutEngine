#include "render_capabilities.h"

#include <cmath>
#include <map>
#include <optional>
#include <string_view>

#include <nlohmann/json.hpp>

#include "render/gi/gi_inputs.h"
#include "render/render_graph/render_graph_observation.h"

namespace kpengine::render
{
    namespace
    {
        using Json = nlohmann::json;
        using Executions = std::map<std::string_view, const GraphPassObservation *>;

        const char *CollectExecutions(const RenderGraphObservationFrame *frame, Executions &executed)
        {
            if (!frame || !frame->catalog) return "no_frame";
            if (!frame->frame_succeeded) return "frame_failed";
            if (!frame->submission_serial) return "frame_not_submitted";
            const auto &passes = frame->catalog->passes;
            if (passes.empty() || passes.size() != frame->passes.size()) return "incomplete_frame";
            for (size_t i = 0; i < passes.size(); ++i)
            {
                const auto &sample = frame->passes[i];
                if (passes[i].token != sample.token) return "inconsistent_pass_tokens";
                if (sample.outcome != RenderGraphPassOutcome::Executed) continue;
                // Existence is unambiguous even when multiple instances make a metric ambiguous.
                const auto [it, inserted] = executed.emplace(passes[i].type_id, &sample);
                if (!inserted) it->second = nullptr;
            }
            return nullptr;
        }

        Json Metric(const Executions &executed, std::string_view type, std::string_view name)
        {
            const auto match = executed.find(type);
            if (match != executed.end() && match->second)
                for (const auto &metric : match->second->metrics)
                    if (metric.id == name && metric.value && std::isfinite(*metric.value))
                        return *metric.value;
            return nullptr;
        }

        void DescribeParticleWork(Json &result, const Executions &executed,
                                  const RenderGraphObservationFrame *frame)
        {
            constexpr auto type = "render.particles";
            for (const auto *key : {"particle_instances", "particle_draws", "particle_tick",
                                    "particle_sequence", "particle_live", "candle_tick", "candle_sequence",
                                    "candle_tip_dx", "candle_tip_dy", "candle_tip_dz", "candle_size", "candle_brightness"})
                result[key] = Metric(executed, type, key);
            result["particle_upload_bytes"] = Metric(executed, type, "particle_bytes");

            // Frustum rejection is per emitter. Submitted instances may still fail opaque depth.
            const auto &live = result.at("particle_live");
            const auto &visible = result.at("particle_instances");
            const bool counts = live.is_number() && visible.is_number() && visible >= 0 && live >= visible;
            result["particle_culled"] = counts ? Json(live.get<double>() - visible.get<double>()) : Json(nullptr);
            result["particle_visible_ratio"] = counts && live > 0
                ? Json(visible.get<double>() / live.get<double>()) : Json(nullptr);

            const auto found = executed.find(type);
            const auto *sample = found == executed.end() ? nullptr : found->second;
            result["particle_gpu_availability"] = sample ? Json(sample->gpu_availability) : Json(nullptr);
            const auto timing = [&](const char *key, const char *ratio, std::optional<double> ms,
                                    std::optional<double> sum) {
                const bool valid = ms && std::isfinite(*ms) && *ms >= 0;
                result[key] = valid ? Json(*ms) : Json(nullptr);
                result[ratio] = valid && sum && std::isfinite(*sum) && *sum > 0
                    ? Json(*ms / *sum) : Json(nullptr);
            };
            timing("particle_cpu_ms", "particle_cpu_graph_ratio",
                   sample ? sample->cpu_time_ms : std::nullopt, sample ? frame->cpu_scope_sum_ms : std::nullopt);
            timing("particle_gpu_ms", "particle_gpu_graph_ratio",
                   sample && sample->gpu_availability == "available" ? sample->gpu_time_ms : std::nullopt,
                   sample ? frame->gpu_scope_sum_ms : std::nullopt);
        }
    }

    nlohmann::json DescribeRenderCapabilities(const RenderGraphObservationFrame *frame)
    {
        Executions executed;
        const char *failure = CollectExecutions(frame, executed);
        if (failure) executed.clear();
        Json result{{"schema", "render.capabilities.v1"}, {"frame_valid", !failure},
                    {"frame", frame ? frame->cpu_frame : 0}, {"root", ""},
                    {"submission_serial", frame ? frame->submission_serial : 0},
                    {"viewport_width", frame ? frame->viewport_width : 0},
                    {"viewport_height", frame ? frame->viewport_height : 0},
                    {"api", frame ? frame->graphics_api : ""}, {"mode", frame ? frame->mode : ""},
                    {"executed_types", Json::array()}};
        if (frame && frame->catalog)
            for (const auto &pass : frame->catalog->passes)
                if (!pass.selected_root.empty())
                {
                    result["root"] = pass.selected_root;
                    break;
                }
        for (const auto &[type, sample] : executed)
            result["executed_types"].push_back(std::string(type));

        auto &features = result["features"];
        const auto feature = [&](const char *id, std::optional<bool> active, const char *reason) -> Json &
        {
            return features[id] = {{"active", !failure && active ? Json(*active) : Json(nullptr)},
                                   {"reason", failure ? failure : reason}};
        };
        const auto pass = [&](const char *id, std::string_view type) -> Json &
        {
            const bool ran = executed.contains(type);
            return feature(id, ran, ran ? "executed" : "not_executed");
        };
        pass("ssao", "render.ssao_filter");
        pass("taa", "render.temporal_aa");
        pass("water_tank", "render.water_surface");
        pass("underwater", "render.water_volume");
        pass("transparency", "render.transparent")["transparent_draws"] =
            Metric(executed, "render.transparent", "transparent_draws");
        DescribeParticleWork(pass("particles", "render.particles"), executed, frame);

        const std::string_view mode = frame ? std::string_view(frame->mode) : std::string_view{};
        if (mode == "path_tracing") feature("path_tracing", true, "frame_mode");
        else pass("path_tracing", "render.path_trace");
        if (mode == "deferred" || mode == "hybrid_ray_query" || mode == "path_tracing")
            feature("ray_query_shadows", mode == "hybrid_ray_query", "frame_mode");
        else feature("ray_query_shadows", std::nullopt, "unknown_frame_mode");

        const auto lighting = executed.contains("render.gi_lighting")
            ? "render.gi_lighting" : "render.deferred_lighting";
        const auto clustered = Metric(executed, lighting, "clustered_lighting");
        if (!executed.contains(lighting)) feature("clustered_lighting", false, "not_executed");
        else if (clustered == 0 || clustered == 1)
            feature("clustered_lighting", clustered == 1, "clustered_lighting_metric");
        else feature("clustered_lighting", std::nullopt, "unknown_clustered_lighting");
        auto &lights = features["clustered_lighting"];
        lights["admitted_lights"] = Metric(executed, lighting, "admitted_lights");
        lights["light_admission_omitted"] = Metric(executed, lighting, "light_admission_omitted");

        constexpr auto deferred = "render.deferred_lighting";
        const auto sampling = Metric(executed, deferred, "many_lights_active");
        if (!executed.contains(deferred)) feature("many_lights", false, "not_executed");
        else if (sampling == 0 || sampling == 1)
            feature("many_lights", sampling == 1, "many_lights_active_metric");
        else feature("many_lights", std::nullopt, "unknown_many_lights");
        auto &many = features["many_lights"];
        many["display_name"] = "Many Lights";
        for (const char *field : {"requested", "dense_clusters", "slice_clusters", "fallback",
                                  "candidates", "samples", "diagnostic"})
            many[field] = Metric(executed, deferred, std::string("many_lights_") + field);

        const auto compose = executed.contains("render.ssgi_compose")
            ? "render.ssgi_compose" : "render.gi_compose";
        const auto effective = Metric(executed, compose, "gi_effective_mode");
        const auto world = Metric(executed, "render.world_trace", "world_active");
        const bool query = executed.contains("render.world_query");
        constexpr auto world_mode = static_cast<int>(RealtimeGiMode::WorldIrradiance);
        if (!executed.contains(compose))
        {
            feature("screen_gi", false, "not_executed");
            feature("rtgi", false, "not_executed");
        }
        else if (effective == 0 || effective == 1 || effective == 2 || effective == world_mode)
        {
            feature("screen_gi", effective != 0, "gi_effective_mode");
            if (effective != world_mode) feature("rtgi", false, "world_mode_inactive");
            else if (!query) feature("rtgi", false, "world_query_not_executed");
            else if (!executed.contains("render.world_trace")) feature("rtgi", false, "world_trace_not_executed");
            else if (world == 0 || world == 1) feature("rtgi", world == 1, "world_active_metric");
            else feature("rtgi", std::nullopt, "unknown_world_activity");
        }
        else
        {
            feature("screen_gi", std::nullopt, "unknown_gi_mode");
            feature("rtgi", std::nullopt, "unknown_gi_mode");
        }
        auto &gi = features["rtgi"];
        gi["display_name"] = "Aurora GI";
        gi["gi_requested_mode"] = Metric(executed, compose, "gi_requested_mode");
        gi["gi_effective_mode"] = effective;
        gi["gi_fallback_reason"] = Metric(executed, compose, "gi_fallback_reason");
        gi["world_active"] = world;
        gi["world_initialized"] = Metric(executed, "render.world_trace", "world_initialized");
        gi["world_dirty"] = Metric(executed, "render.world_trace", "world_dirty");
        gi["world_query"] = failure ? Json(nullptr) : Json(query);
        features["screen_gi"]["display_name"] = "Screen Probe GI";
        features["screen_gi"]["gi_effective_mode"] = effective;
        return result;
    }
}
