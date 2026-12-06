#include "render/render_graph/render_graph_observation.h"
#include "stats/performance_stats_command_provider.h"
#include "render/render_profile_legacy.h"
#include "performance_stats_commands.commands.h"

#include <algorithm>
#include <initializer_list>
#include <string>
#include <utility>

namespace kpengine::runtime
{
    namespace
    {
        constexpr const char *kSchema = "kimpeanut.profiler.v1";
        namespace command_specs = command::generated::engine_runtime_stats_performance_stats_commands_commands;

        const char *GraphicsApiName(const GraphicsAPIType api)
        {
            switch (api)
            {
            case GraphicsAPIType::GRAPHICS_API_OPENGL:
                return "opengl";
            case GraphicsAPIType::GRAPHICS_API_VULKAN:
                return "vulkan";
            case GraphicsAPIType::GRAPHICS_API_UNKNOW:
            default:
                return "unknown";
            }
        }

        const char *RenderPassName(const render::RenderProfilePass pass)
        { return render::LegacyRenderProfilePassName(pass); }

        const char *RayTracingBuildStageName(
            const graphics::RayTracingBuildDiagnosticStage stage)
        {
            switch (stage)
            {
            case graphics::RayTracingBuildDiagnosticStage::PreparationFailed:
                return "preparation_failed";
            case graphics::RayTracingBuildDiagnosticStage::Prepared:
                return "prepared";
            case graphics::RayTracingBuildDiagnosticStage::RecordingFailed:
                return "recording_failed";
            case graphics::RayTracingBuildDiagnosticStage::Recorded:
                return "recorded";
            case graphics::RayTracingBuildDiagnosticStage::Cancelled:
                return "cancelled";
            case graphics::RayTracingBuildDiagnosticStage::Submitted:
                return "submitted";
            case graphics::RayTracingBuildDiagnosticStage::Retired:
                return "retired";
            }
            return "unknown";
        }

        const char *RayTracingBuildFailureName(
            const graphics::RayTracingBuildDiagnosticFailure failure)
        {
            switch (failure)
            {
            case graphics::RayTracingBuildDiagnosticFailure::None:
                return "none";
            case graphics::RayTracingBuildDiagnosticFailure::UnsupportedBackend:
                return "unsupported_backend";
            case graphics::RayTracingBuildDiagnosticFailure::EmptyBuildBatch:
                return "empty_build_batch";
            case graphics::RayTracingBuildDiagnosticFailure::InvalidCommandBuffer:
                return "invalid_command_buffer";
            case graphics::RayTracingBuildDiagnosticFailure::InvalidBuildDescription:
                return "invalid_build_description";
            case graphics::RayTracingBuildDiagnosticFailure::GeometryAddressUnavailable:
                return "geometry_address_unavailable";
            case graphics::RayTracingBuildDiagnosticFailure::BottomLevelAddressUnavailable:
                return "bottom_level_address_unavailable";
            case graphics::RayTracingBuildDiagnosticFailure::InstanceInputAllocationFailed:
                return "instance_input_allocation_failed";
            case graphics::RayTracingBuildDiagnosticFailure::AccelerationStructureStorageFailed:
                return "acceleration_structure_storage_failed";
            case graphics::RayTracingBuildDiagnosticFailure::ScratchSizeUnavailable:
                return "scratch_size_unavailable";
            case graphics::RayTracingBuildDiagnosticFailure::ScratchAllocationFailed:
                return "scratch_allocation_failed";
            case graphics::RayTracingBuildDiagnosticFailure::ScratchAddressUnavailable:
                return "scratch_address_unavailable";
            case graphics::RayTracingBuildDiagnosticFailure::MissingPreparedBatch:
                return "missing_prepared_batch";
            case graphics::RayTracingBuildDiagnosticFailure::PreparedResourceMismatch:
                return "prepared_resource_mismatch";
            case graphics::RayTracingBuildDiagnosticFailure::PreparedDescriptionMismatch:
                return "prepared_description_mismatch";
            case graphics::RayTracingBuildDiagnosticFailure::BuildCommandRecordingFailed:
                return "build_command_recording_failed";
            }
            return "unknown";
        }

        void AddRayTracingBuildDiagnostics(command::CommandData &data,
                                           const render::RenderProfileSnapshot &profile)
        {
            const uint32_t count = std::min<uint32_t>(
                profile.ray_tracing_build_diagnostic_count,
                static_cast<uint32_t>(profile.ray_tracing_build_diagnostics.size()));
            data["ray_tracing_build_diagnostic_count"] = static_cast<uint64_t>(count);
            for (uint32_t index = 0; index < count; ++index)
            {
                const auto &event = profile.ray_tracing_build_diagnostics[index];
                const std::string prefix =
                    "ray_tracing_build." + std::to_string(index) + ".";
                data[prefix + "sequence"] = event.sequence;
                data[prefix + "frame_number"] = event.frame_number;
                data[prefix + "token"] = event.token;
                data[prefix + "stage"] = std::string{RayTracingBuildStageName(event.stage)};
                data[prefix + "failure"] =
                    std::string{RayTracingBuildFailureName(event.failure)};
                data[prefix + "type"] = std::string{
                    event.type == graphics::RayTracingAccelerationStructureType::TopLevel
                        ? "tlas"
                        : "blas"};
                data[prefix + "mode"] = std::string{
                    event.mode == graphics::RayTracingBuildMode::Update ? "update" : "build"};
                data[prefix + "target_id"] = static_cast<uint64_t>(event.target_id);
                data[prefix + "target_generation"] =
                    static_cast<uint64_t>(event.target_generation);
                data[prefix + "build_count"] = static_cast<uint64_t>(event.build_count);
                data[prefix + "recorded_build_count"] =
                    static_cast<uint64_t>(event.recorded_build_count);
                data[prefix + "geometry_count"] =
                    static_cast<uint64_t>(event.geometry_count);
                data[prefix + "instance_count"] =
                    static_cast<uint64_t>(event.instance_count);
                data[prefix + "geometry_buffer_count"] =
                    static_cast<uint64_t>(event.geometry_buffer_count);
                data[prefix + "instance_input_count"] =
                    static_cast<uint64_t>(event.instance_input_count);
                data[prefix + "scratch_buffer_count"] =
                    static_cast<uint64_t>(event.scratch_buffer_count);
                data[prefix + "physical_resource_signature"] =
                    event.physical_resource_signature;
                data[prefix + "submission_serial"] = event.submission_serial;
                data[prefix + "completed_serial"] = event.completed_serial;
                data[prefix + "immediately_reclaimed"] = event.immediately_reclaimed;
            }
        }

        const char *CpuSubphaseName(const render::RenderProfileCpuSubphase subphase)
        {
            switch (subphase)
            {
            case render::RenderProfileCpuSubphase::SectionPacketBuild:
                return "section_packet_build";
            case render::RenderProfileCpuSubphase::ShadowStampFit:
                return "shadow_stamp_fit";
            case render::RenderProfileCpuSubphase::MaterialResolution:
                return "material_resolution";
            case render::RenderProfileCpuSubphase::UniformWrite:
                return "uniform_write";
            case render::RenderProfileCpuSubphase::DescriptorSearch:
                return "descriptor_search";
            case render::RenderProfileCpuSubphase::DescriptorAllocation:
                return "descriptor_allocation";
            case render::RenderProfileCpuSubphase::DescriptorUpdate:
                return "descriptor_update";
            case render::RenderProfileCpuSubphase::PipelineValidation:
                return "pipeline_validation";
            case render::RenderProfileCpuSubphase::GraphExecute:
                return "graph_execute";
            case render::RenderProfileCpuSubphase::Count:
            default:
                return "unknown";
            }
        }

        void AddOptional(command::CommandData &data, const std::string &name,
                         const std::optional<double> &value)
        {
            data[name] = value.has_value() ? command::CommandValue{*value}
                                            : command::CommandValue{std::monostate{}};
        }

        void AddOptional(command::CommandData &data, const std::string &name,
                         const std::optional<uint64_t> &value)
        {
            data[name] = value.has_value() ? command::CommandValue{*value}
                                            : command::CommandValue{std::monostate{}};
        }

        std::optional<double> SumPasses(
            const render::RenderProfileSnapshot &profile,
            const std::initializer_list<render::RenderProfilePass> passes)
        {
            double total = 0.0;
            bool has_sample = false;
            for (const render::RenderProfilePass pass : passes)
            {
                const auto &sample = profile.passes[static_cast<size_t>(pass)].gpu_time_ms;
                if (sample.has_value())
                {
                    total += *sample;
                    has_sample = true;
                }
            }
            return has_sample ? std::optional<double>{total} : std::nullopt;
        }

        void AddPathTraceSettings(command::CommandData &data, const char *prefix,
                                  const render::PathTraceSettings &settings)
        {
            const std::string key_prefix = std::string{prefix} + "_";
            data[key_prefix + "enabled"] = settings.path_tracing_enabled;
            data[key_prefix + "hybrid_ray_query_shadows"] =
                settings.hybrid_ray_query_shadows_enabled;
            data[key_prefix + "visibility_method"] = static_cast<uint64_t>(settings.visibility_method);
            data[key_prefix + "samples_per_dispatch"] =
                static_cast<uint64_t>(settings.samples_per_dispatch);
            data[key_prefix + "maximum_continuation_bounces"] =
                static_cast<uint64_t>(settings.maximum_continuation_bounces);
            data[key_prefix + "reconstruction"] =
                static_cast<uint64_t>(settings.reconstruction);
            data[key_prefix + "adaptive_moving_reconstruction"] =
                static_cast<uint64_t>(settings.adaptive_moving_reconstruction);
            data[key_prefix + "direct_light_sampling"] =
                static_cast<uint64_t>(settings.direct_light_sampling);
            data[key_prefix + "sampling_policy"] =
                static_cast<uint64_t>(settings.sampling_policy);
            data[key_prefix + "moving_samples_per_dispatch"] =
                static_cast<uint64_t>(settings.moving_samples_per_dispatch);
            data[key_prefix + "settled_samples_per_dispatch"] =
                static_cast<uint64_t>(settings.settled_samples_per_dispatch);
            data[key_prefix + "quality_2spp_samples_per_dispatch"] =
                static_cast<uint64_t>(settings.quality_2spp_samples_per_dispatch);
            data[key_prefix + "quality_2spp_sample_threshold"] =
                static_cast<uint64_t>(settings.quality_2spp_sample_threshold);
            data[key_prefix + "quality_1spp_sample_threshold"] =
                static_cast<uint64_t>(settings.quality_1spp_sample_threshold);
            data[key_prefix + "quality_maintenance_samples_per_dispatch"] =
                static_cast<uint64_t>(settings.quality_maintenance_samples_per_dispatch);
            data[key_prefix + "settle_frame_threshold"] =
                static_cast<uint64_t>(settings.settle_frame_threshold);
            data[key_prefix + "camera_translation_threshold"] =
                static_cast<double>(settings.camera_translation_threshold);
            data[key_prefix + "camera_rotation_threshold_degrees"] =
                static_cast<double>(settings.camera_rotation_threshold_degrees);
            data[key_prefix + "output_probe"] = static_cast<uint64_t>(settings.output_probe);
            data[key_prefix + "texture_policy"] =
                static_cast<uint64_t>(settings.texture_policy);
        }

        void AddCommon(command::CommandData &data, const PerformanceStatsSnapshot &snapshot,
                       const bool json_requested)
        {
            const auto &profile = snapshot.profile;
            data["schema"] = std::string{kSchema};
            data["format"] = std::string{json_requested ? "json" : "text"};
            data["frame_number"] = profile.frame_number;
            data["path_trace_samples"] = static_cast<uint64_t>(profile.path_trace_samples);
            data["path_trace_samples_per_dispatch"] =
                static_cast<uint64_t>(profile.path_trace_samples_per_dispatch);
            data["path_trace_max_continuation_bounces"] =
                static_cast<uint64_t>(profile.path_trace_max_continuation_bounces);
            AddPathTraceSettings(data, "path_trace_settings_requested",
                                 profile.path_trace_settings_requested);
            AddPathTraceSettings(data, "path_trace_settings_effective",
                                 profile.path_trace_settings_effective);
            data["path_trace_settings_fallback_reason"] =
                profile.path_trace_settings_fallback_reason;
            data["path_trace_sampling_state"] = profile.path_trace_sampling_state;
            data["path_trace_camera_x"] =
                static_cast<double>(profile.path_trace_camera_position[0]);
            data["path_trace_camera_y"] =
                static_cast<double>(profile.path_trace_camera_position[1]);
            data["path_trace_camera_z"] =
                static_cast<double>(profile.path_trace_camera_position[2]);
            data["path_trace_environment_enabled"] = profile.path_trace_environment_enabled;
            data["path_trace_environment_intensity"] =
                profile.path_trace_environment_intensity;
            data["path_trace_history_reset_reason"] =
                profile.path_trace_history_reset_reason;
            const auto &failure = profile.last_required_graph_failure;
            data["last_required_graph_failure.valid"] = failure.valid;
            data["last_required_graph_failure.frame_number"] = failure.frame_number;
            data["last_required_graph_failure.path_trace_samples"] =
                static_cast<uint64_t>(failure.path_trace_samples);
            for (size_t index = 0;
                 index < static_cast<size_t>(render::RenderProfilePass::Count); ++index)
            {
                data[std::string{"last_required_graph_failure.pass."} +
                     RenderPassName(static_cast<render::RenderProfilePass>(index))] =
                    std::string{render::RenderGraphPassOutcomeName(
                        failure.pass_outcomes[index])};
            }
            data["render_graph_mode"] = profile.render_graph_mode;
            data["ray_tracing_geometry_records"] =
                static_cast<uint64_t>(profile.ray_tracing_geometry_records);
            data["ray_tracing_instance_records"] =
                static_cast<uint64_t>(profile.ray_tracing_instance_records);
            data["ray_tracing_material_records"] =
                static_cast<uint64_t>(profile.ray_tracing_material_records);
            data["ray_tracing_light_records"] =
                static_cast<uint64_t>(profile.ray_tracing_light_records);
            data["ray_tracing_scene_table_records_packed"] =
                profile.ray_tracing_scene_table_records_packed;
            data["ray_tracing_scene_table_records_uploaded"] =
                profile.ray_tracing_scene_table_records_uploaded;
            data["ray_tracing_scene_record_cache_hits_total"] =
                profile.ray_tracing_scene_record_cache_hits_total;
            data["ray_tracing_scene_record_cache_misses_total"] =
                profile.ray_tracing_scene_record_cache_misses_total;
            data["ray_tracing_descriptor_sets_created"] =
                profile.ray_tracing_descriptor_sets_created;
            data["ray_tracing_descriptor_pools_created"] =
                profile.ray_tracing_descriptor_pools_created;
            data["ray_tracing_address_table_buffers_created"] =
                profile.ray_tracing_address_table_buffers_created;
            data["ray_tracing_address_table_upload_bytes"] =
                profile.ray_tracing_address_table_upload_bytes;
            data["ray_tracing_acceleration_structure_storage_bytes"] =
                profile.ray_tracing_acceleration_structure_storage_bytes;
            data["ray_tracing_blas_builds"] = profile.ray_tracing_blas_builds;
            data["ray_tracing_blas_updates"] = profile.ray_tracing_blas_updates;
            data["ray_tracing_tlas_builds"] = profile.ray_tracing_tlas_builds;
            data["ray_tracing_tlas_updates"] = profile.ray_tracing_tlas_updates;
            data["ray_tracing_retired_acceleration_structures"] =
                profile.ray_tracing_retired_acceleration_structures;
            data["ray_tracing_retired_descriptor_sets"] =
                profile.ray_tracing_retired_descriptor_sets;
            data["ray_tracing_retired_temporary_buffer_batches"] =
                profile.ray_tracing_retired_temporary_buffer_batches;
            AddRayTracingBuildDiagnostics(data, profile);
            data["ray_tracing_enabled"] = profile.ray_tracing_enabled;
            data["geometry_diagnostic_view"] = static_cast<uint64_t>(profile.geometry_diagnostic_view);
            data["geometry_triangles_available"] = profile.geometry_triangles_available;
            data["path_tracing_enabled"] = profile.path_tracing_enabled;
            data["path_tracing_available"] = profile.path_tracing_available;
            data["path_trace_active"] = profile.path_trace_active;
            data["ray_query_shadows_available"] = profile.ray_query_shadows_available;
            data["ray_query_shadows_active"] = profile.ray_query_shadows_active;
            data["screen_space_ao_requested"] = profile.screen_space_ao_requested;
            data["screen_space_ao_effective"] = profile.screen_space_ao_effective;
            data["screen_space_ao_radius"] = profile.screen_space_ao_radius;
            data["screen_space_ao_bias"] = profile.screen_space_ao_bias;
            data["screen_space_ao_strength"] = profile.screen_space_ao_strength;
            data["screen_space_ao_sample_count"] = static_cast<uint64_t>(profile.screen_space_ao_sample_count);
            data["height_fog_requested"] = profile.height_fog_requested;
            data["height_fog_effective"] = profile.height_fog_effective;
            data["temporal_aa_requested"] = profile.temporal_aa_requested;
            data["temporal_aa_effective"] = profile.temporal_aa_effective;
            data["temporal_aa_history_valid"] = profile.temporal_aa_history_valid;
            data["temporal_aa_reset_reason"] = profile.temporal_aa_reset_reason;
            data["temporal_aa_reset_count"] = profile.temporal_aa_reset_count;
            data["temporal_aa_jitter_uv_x"] = profile.temporal_aa_jitter_uv.x_;
            data["temporal_aa_jitter_uv_y"] = profile.temporal_aa_jitter_uv.y_;
            data["r7_active_texture_payload_bytes"] = profile.r7_active_texture_payload_bytes;
            AddOptional(data, "r7_active_texture_allocation_bytes", profile.r7_active_texture_allocation_bytes);
            AddOptional(data, "gpu_frame_number", profile.gpu_frame_number);
            data["graphics_api"] = std::string{GraphicsApiName(profile.graphics_api)};
            data["viewport_width"] = static_cast<uint64_t>(profile.viewport_width);
            data["viewport_height"] = static_cast<uint64_t>(profile.viewport_height);
            data["present_mode"] = profile.present_mode;
            data["triangles"] = snapshot.triangle_count;
            data["gpu_usage_scope"] = std::string{"process_busiest_engine"};
            AddOptional(data, "gpu_local_memory_usage_bytes", snapshot.gpu_stats.local_usage_bytes);
            AddOptional(data, "gpu_local_memory_budget_bytes", snapshot.gpu_stats.local_budget_bytes);
            data["gpu_telemetry_sample"] = snapshot.gpu_stats.sample_sequence;
            if (snapshot.gpu_usage_percent.has_value())
            {
                data["gpu_usage_percent"] = static_cast<double>(*snapshot.gpu_usage_percent);
            }
            else
            {
                data["gpu_usage_percent"] = std::monostate{};
            }
            // The profile window is what makes the percentile fields readable:
            // until it completes, a p50/p95 above is a partial sample. Every
            // stats command carries its state so a caller does not have to poll
            // a different one to learn whether the window finished.
            data["summary_complete"] = profile.summary.complete;
            data["summary_warmup_frames_completed"] =
                static_cast<uint64_t>(profile.summary.warmup_frames_completed);
            data["summary_samples_collected"] =
                static_cast<uint64_t>(profile.summary.samples_collected);
            data["summary_graph_gpu_frames"] = static_cast<uint64_t>(profile.summary.graph_gpu_frames);
            data["gpu_timing_samples"] =
                static_cast<uint64_t>(profile.gpu_timing_samples);
            AddOptional(data, "summary_total_gpu_p50_ms",
                        profile.summary.gpu_total_p50_ms);
            AddOptional(data, "summary_total_gpu_p95_ms",
                        profile.summary.gpu_total_p95_ms);
        }

        void AddGpuStats(command::CommandData &data, const PerformanceStatsSnapshot &snapshot)
        {
            const auto &profile = snapshot.profile;
            data["draw_calls"] = profile.draw_calls;
            data["sections"] = profile.sections;
            data["native_draw_calls"] = profile.native_draw_calls;
            data["shadow_cache_hits"] = profile.shadow_cache_hits;
            data["shadow_cache_misses"] = profile.shadow_cache_misses;
            data["point_shadow_cache_hits"] = profile.point_shadow_cache_hits;
            data["point_shadow_cache_misses"] = profile.point_shadow_cache_misses;
            data["descriptor_sets_created"] = profile.descriptor_sets_created;
            data["descriptor_pools_created"] = profile.descriptor_pools_created;

            if (profile.graph && profile.graph->catalog)
            {
                const auto &graph = *profile.graph;
                data["graph.cpu_frame"] = graph.cpu_frame;
                data["graph.generation"] = graph.catalog->generation;
                data["graph.definition_hash"] = graph.catalog->definition_hash;
                data["graph.submission_serial"] = graph.submission_serial;
                data["graph.gpu_coverage"] = graph.gpu_coverage;
                data["graph.pass_count"] = uint64_t(graph.passes.size());
                data["graph.observation_cpu_ms"] = graph.observation_cpu_ms;
                for (size_t i = 0; i < graph.passes.size(); ++i)
                {
                    const auto &pass = graph.passes[i];
                    const auto prefix = "pass." + graph.catalog->passes[i].instance_id;
                    data[prefix + ".outcome"] = std::string(render::RenderGraphPassOutcomeName(pass.outcome));
                    AddOptional(data, prefix + ".cpu_ms", pass.cpu_time_ms);
                    AddOptional(data, prefix + ".gpu_ms", pass.gpu_time_ms);
                    data[prefix + ".gpu_availability"] = pass.gpu_availability;
                    data[prefix + ".draw_calls"] = pass.work_available ? command::CommandValue(pass.work.draw_calls_emitted) : command::CommandValue{};
                    for (const auto &metric : pass.metrics) AddOptional(data, prefix + ".metric." + metric.id, metric.value);
                    const auto summary = std::find_if(profile.summary.graph_passes.begin(), profile.summary.graph_passes.end(),
                        [&](const auto &entry) { return entry.instance_id == graph.catalog->passes[i].instance_id; });
                    AddOptional(data, prefix + ".gpu_p50_ms", summary == profile.summary.graph_passes.end() ? std::nullopt : summary->gpu_p50_ms);
                    AddOptional(data, prefix + ".gpu_p95_ms", summary == profile.summary.graph_passes.end() ? std::nullopt : summary->gpu_p95_ms);
                    data[prefix + ".gpu_samples"] = summary == profile.summary.graph_passes.end()
                        ? uint64_t{0} : static_cast<uint64_t>(summary->gpu_samples);
                }
            }
            else
            {
            for (size_t index = 0;
                 index < static_cast<size_t>(render::RenderProfilePass::Count); ++index)
            {
                const auto &pass = profile.passes[index];
                const std::string prefix =
                    std::string{"pass."} +
                    RenderPassName(static_cast<render::RenderProfilePass>(index));
                data[prefix + ".outcome"] = std::string{
                    render::RenderGraphPassOutcomeName(profile.graph_pass_outcomes[index])};
                AddOptional(data, prefix + ".gpu_ms", pass.gpu_time_ms);
                const auto &summary = profile.summary.passes[index];
                AddOptional(data, prefix + ".gpu_p50_ms", summary.gpu_p50_ms);
                AddOptional(data, prefix + ".gpu_p95_ms", summary.gpu_p95_ms);
                data[prefix + ".draw_calls"] = pass.draw_calls;
                data[prefix + ".sections"] = pass.sections;
            }

            }
            AddOptional(data, "g_buffer_ms",
                        profile.passes[static_cast<size_t>(render::RenderProfilePass::GBuffer)]
                            .gpu_time_ms);
            AddOptional(data, "screen_space_ao_ms",
                        SumPasses(profile, {render::RenderProfilePass::ScreenSpaceAoEstimate,
                                            render::RenderProfilePass::ScreenSpaceAoFilter}));
            AddOptional(data, "shadow_ms",
                        SumPasses(profile, {render::RenderProfilePass::DirectionalShadow,
                                            render::RenderProfilePass::SpotShadow,
                                            render::RenderProfilePass::PointShadow}));
            AddOptional(data, "lighting_ms",
                        SumPasses(profile, {render::RenderProfilePass::DeferredLighting}));
            AddOptional(data, "ray_tracing_passes_ms",
                        SumPasses(profile, {render::RenderProfilePass::RayTracingPathTrace,
                                            render::RenderProfilePass::RayTracingToneMap,
                                            render::RenderProfilePass::RayTracingBlasBuild,
                                            render::RenderProfilePass::RayTracingTlasBuild}));
            AddOptional(data, "post_process_ms",
                        SumPasses(profile, {render::RenderProfilePass::ToneMap,
                                            render::RenderProfilePass::RayTracingToneMap,
                                            render::RenderProfilePass::CaptureView,
                                            render::RenderProfilePass::DebugView}));
            AddOptional(data, "imgui_ms",
                        SumPasses(profile, {render::RenderProfilePass::EditorComposite}));
            AddOptional(data, "total_gpu_ms",
                        SumPasses(profile, {render::RenderProfilePass::DirectionalShadow,
                                            render::RenderProfilePass::SpotShadow,
                                            render::RenderProfilePass::PointShadow,
                                            render::RenderProfilePass::GBuffer,
                                            render::RenderProfilePass::ScreenSpaceAoEstimate,
                                            render::RenderProfilePass::ScreenSpaceAoFilter,
                                            render::RenderProfilePass::DeferredLighting,
                                            render::RenderProfilePass::RayTracingBlasBuild,
                                            render::RenderProfilePass::RayTracingTlasBuild,
                                            render::RenderProfilePass::ToneMap,
                                            render::RenderProfilePass::RayTracingToneMap,
                                            render::RenderProfilePass::RayTracingPathTrace,
                                            render::RenderProfilePass::CaptureView,
                                            render::RenderProfilePass::DebugView,
                                            render::RenderProfilePass::EditorComposite}));
            if (profile.graph)
            {
                AddOptional(data, "total_gpu_ms", render::SumGraphGpuTimes(*profile.graph));
                for (const auto &[key, tag] : std::initializer_list<std::pair<const char *, const char *>>{
                    {"g_buffer_ms", "g_buffer"}, {"shadow_ms", "shadow"}, {"lighting_ms", "lighting"},
                    {"post_process_ms", "post_process"}, {"imgui_ms", "editor"},
                    {"ray_tracing_passes_ms", "ray_tracing"}, {"screen_space_ao_ms", "screen_space_ao"}})
                    AddOptional(data, key, render::SumGraphGpuTimes(*profile.graph, tag));
            }
            // What the frame's textures cost the GPU in bytes. Reported with the
            // GPU group because that is where the residency is paid.
            data["textures_dependency_count"] =
                static_cast<uint64_t>(profile.textures.dependency_count);
            data["textures_tracked_residency_incomplete_count"] =
                static_cast<uint64_t>(profile.textures.tracked_residency_incomplete_count);
            data["textures_tracked_residency_complete"] =
                profile.textures.tracked_residency_complete;
            data["textures_source_bytes"] = profile.textures.source_bytes;
            data["textures_decoded_bytes"] = profile.textures.decoded_bytes;
            data["textures_resident_bytes"] = profile.textures.resident_bytes;
        }

        void AddCpuStats(command::CommandData &data, const PerformanceStatsSnapshot &snapshot)
        {
            const auto &profile = snapshot.profile;
            const auto &frame = snapshot.frame_loop;
            const auto &summary = profile.summary;
            data["summary_cpu_total_p50_ms"] = summary.cpu_total_p50_ms;
            data["summary_cpu_total_p95_ms"] = summary.cpu_total_p95_ms;
            data["summary_cpu_present_p50_ms"] = summary.cpu_present_p50_ms;
            data["summary_cpu_present_p95_ms"] = summary.cpu_present_p95_ms;
            data["summary_cpu_fence_wait_p50_ms"] = summary.cpu_fence_wait_p50_ms;
            data["summary_cpu_fence_wait_p95_ms"] = summary.cpu_fence_wait_p95_ms;
            data["summary_cpu_acquire_wait_p50_ms"] = summary.cpu_acquire_wait_p50_ms;
            data["summary_cpu_acquire_wait_p95_ms"] = summary.cpu_acquire_wait_p95_ms;
            data["summary_cpu_queue_present_p50_ms"] = summary.cpu_queue_present_p50_ms;
            data["summary_cpu_queue_present_p95_ms"] = summary.cpu_queue_present_p95_ms;
            // Compilation is a cost per compiled variant, not a per-frame one,
            // so it is reported apart from the pass and sweep costs.
            data["graph_compile_ms"] = profile.graph_compile_ms;
            data["cpu_total_ms"] = profile.cpu_total_ms;
            data["cpu_scene_prepare_ms"] = profile.cpu_scene_prepare_ms;
            data["cpu_backend_begin_ms"] = profile.cpu_backend_begin_ms;
            data["cpu_record_ms"] = profile.cpu_record_ms;
            data["cpu_render_world_snapshot_ms"] =
                profile.cpu_render_world_snapshot_ms;
            data["cpu_ray_tracing_scene_prepare_ms"] =
                profile.cpu_ray_tracing_scene_prepare_ms;
            data["cpu_ray_tracing_scene_table_pack_ms"] =
                profile.cpu_ray_tracing_scene_table_pack_ms;
            data["cpu_graph_execute_ms"] = profile.cpu_graph_execute_ms;
            data["cpu_record_other_ms"] = std::max(
                0.0, profile.cpu_record_ms - profile.cpu_render_world_snapshot_ms -
                         profile.cpu_ray_tracing_scene_prepare_ms -
                         profile.cpu_graph_execute_ms);
            data["cpu_finalize_ms"] = profile.cpu_finalize_ms;
            data["cpu_present_ms"] = profile.cpu_present_ms;
            data["cpu_fence_wait_ms"] = profile.cpu_fence_wait_ms;
            data["cpu_acquire_wait_ms"] = profile.cpu_acquire_wait_ms;
            data["cpu_queue_present_ms"] = profile.cpu_queue_present_ms;
            data["frame_total_ms"] = frame.frame_total_ms;
            data["game_wait_ms"] = frame.game_wait_ms;
            data["render_work_ms"] = frame.render_work_ms;
            data["frame_pacing_ms"] = frame.frame_pacing_ms;
            data["game_tick_work_ms"] = frame.game_tick_work_ms;
            data["game_tick_pacing_ms"] = frame.game_tick_pacing_ms;
            data["descriptor_search_cpu_ms"] = profile.descriptor_search_cpu_ms;
            data["descriptor_allocation_cpu_ms"] = profile.descriptor_allocation_cpu_ms;
            data["descriptor_update_cpu_ms"] = profile.descriptor_update_cpu_ms;
            data["pipeline_validation_cpu_ms"] = profile.pipeline_validation_cpu_ms;
            data["section_packet_build_cpu_ms"] = profile.cpu_section_packet_build_ms;
            data["shadow_stamp_fit_cpu_ms"] = profile.cpu_shadow_stamp_fit_ms;
            data["material_resolution_cpu_ms"] = profile.cpu_material_resolution_ms;
            data["uniform_write_cpu_ms"] = profile.cpu_uniform_write_ms;

            for (size_t index = 0;
                 index < static_cast<size_t>(render::RenderProfileCpuSubphase::Count); ++index)
            {
                const auto &subphase = profile.summary.cpu_subphases[index];
                const std::string prefix =
                    std::string{"subphase."} + CpuSubphaseName(
                        static_cast<render::RenderProfileCpuSubphase>(index));
                AddOptional(data, prefix + ".p50_ms", subphase.cpu_p50_ms);
                AddOptional(data, prefix + ".p95_ms", subphase.cpu_p95_ms);
            }
            if (profile.graph && profile.graph->catalog)
            {
                data["graph.cpu_frame"] = profile.graph->cpu_frame;
                data["graph.generation"] = profile.graph->catalog->generation;
                for (size_t i = 0; i < profile.graph->passes.size(); ++i)
                    AddOptional(data, "pass." + profile.graph->catalog->passes[i].instance_id + ".cpu_ms",
                                profile.graph->passes[i].cpu_time_ms);
            }
            else
            {
            for (size_t index = 0;
                 index < static_cast<size_t>(render::RenderProfilePass::Count); ++index)
            {
                const auto &pass = profile.passes[index];
                data[std::string{"pass."} + RenderPassName(
                    static_cast<render::RenderProfilePass>(index)) + ".cpu_ms"] =
                    pass.cpu_time_ms;
            }
            }
            data["section_packet_build_calls"] = profile.section_packet_build_calls;
            data["section_packets_built"] = profile.section_packets_built;
            data["shadow_stamp_evaluations"] = profile.shadow_stamp_evaluations;
            data["shadow_fit_evaluations"] = profile.shadow_fit_evaluations;
            data["material_resolution_calls"] = profile.material_resolution_calls;
            data["uniform_writes"] = profile.uniform_writes;
            data["uniform_write_bytes"] = profile.uniform_write_bytes;
            data["descriptor_searches"] = profile.descriptor_searches;
            data["descriptor_allocations"] = profile.descriptor_allocations;
            data["descriptor_updates"] = profile.descriptor_updates;
            data["pipeline_validation_calls"] = profile.pipeline_validation_calls;
            data["pipeline_bind_requests"] = profile.pipeline_bind_requests;
            data["pipeline_bind_emitted"] = profile.pipeline_bind_emitted;
            data["mesh_bind_requests"] = profile.mesh_bind_requests;
            data["mesh_bind_emitted"] = profile.mesh_bind_emitted;
            data["resource_binding_bind_requests"] = profile.resource_binding_bind_requests;
            data["resource_binding_bind_emitted"] = profile.resource_binding_bind_emitted;
        }

        command::CommandResult ExecuteStats(
            const command::CommandCall &call, const command::CommandContext &context,
            const PerformanceStatsSnapshotProvider &provider, const bool include_gpu,
            const bool include_cpu)
        {
            const auto argument = call.arguments.find("json");
            const bool json_requested = argument != call.arguments.end() &&
                                         std::get<bool>(argument->second);
            const PerformanceStatsSnapshot snapshot = provider();
            command::CommandData data;
            AddCommon(data, snapshot, json_requested);
            if (include_gpu)
            {
                AddGpuStats(data, snapshot);
            }
            if (include_cpu)
            {
                AddCpuStats(data, snapshot);
            }
            return {command::CommandStatus::Success,
                    json_requested ? "Performance stats JSON" : "Performance stats",
                    context.request_id, std::move(data)};
        }

    }

    bool PerformanceStatsCommandRegistrationResult::IsSuccess() const noexcept
    {
        return status == command::CommandRegistrationStatus::Registered &&
               registrations[0].IsValid() && registrations[1].IsValid() &&
               registrations[2].IsValid();
    }

    PerformanceStatsCommandRegistrationResult RegisterPerformanceStatsCommands(
        command::CommandRegistry &registry, PerformanceStatsSnapshotProvider provider)
    {
        PerformanceStatsCommandRegistrationResult result{};
        if (!provider)
        {
            result.diagnostic =
                "Performance stats command provider requires a snapshot provider";
            return result;
        }

        const std::array<command::CommandDesc, 3> descriptors{
            command_specs::Bind_GpuStats(
                [provider](const command::CommandCall &call, const command::CommandContext &context)
                { return ExecuteStats(call, context, provider, true, false); }),
            command_specs::Bind_CpuStats(
                [provider](const command::CommandCall &call, const command::CommandContext &context)
                { return ExecuteStats(call, context, provider, false, true); }),
            command_specs::Bind_CombinedStats(
                [provider](const command::CommandCall &call, const command::CommandContext &context)
                { return ExecuteStats(call, context, provider, true, true); })};
        for (size_t index = 0; index < descriptors.size(); ++index)
        {
            auto registration = registry.Register(descriptors[index]);
            if (!registration.IsSuccess())
            {
                result.status = registration.status;
                result.diagnostic = registration.diagnostic;
                return result;
            }
            result.registrations[index] = std::move(registration.registration);
        }
        result.status = command::CommandRegistrationStatus::Registered;
        return result;
    }
}
