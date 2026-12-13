#include "deferred_renderer.h"
#include "shader_lab/shader_lab.h"
#include "gi/hierarchical_depth.h"
#include "render_profile_legacy.h"
#include "render_graph/pipeline_composition.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <functional>
#include <span>
#include <stdexcept>
#include <utility>

#include "graphics/backend/common/render_backend.h"
#include "graphics/backend/common/command_recorder.h"
#include "log/logger.h"
#include "render/camera_utils.h"
#include "render/particle_source.h"
#include "render/material/material_system.h"
#include "render/material/material_asset_resolver.h"
#include "render/render_capture_service_internal.h"
#include "render/temporal_reprojection.h"
#include "render/temporal_aa_history_signature.h"
#include "render/temporal_jitter.h"
#include "render/render_world/scene_visibility.h"
#include "render_resource_resolver.h"
#include "render_scene_coordinator.h"

namespace kpengine::render
{

    namespace
    {

    }

    DeferredRenderer::~DeferredRenderer()
    {
        Cleanup();
    }

    DeferredRendererInitResult DeferredRenderer::Initialize(const DeferredRendererInitInfo &info,
                                                            uint32_t width, uint32_t height)
    {
        if (backend_ != nullptr)
        {
            return {false, "DeferredRenderer can only be initialized once."};
        }
        if (width == 0 || height == 0)
        {
            return {false, "DeferredRenderer requires a non-zero render extent."};
        }

        backend_ = &info.backend;
        resource_resolver_ = &info.resource_resolver;
        material_system_ = &info.materials;
        prepared_assets_ = &info.prepared_assets;
        selected_pipeline_ = info.selected_pipeline;
        renderer_context_id_ = info.renderer_context_id;
        pipeline_artifact_ = info.pipeline_override;
        ray_tracing_enabled_ = info.ray_tracing_enabled;
        path_tracing_enabled_ = info.ray_tracing_enabled && info.path_tracing_enabled;
        try
        {
            KP_LOG("RenderLog", LOG_LEVEL_INFO, "R4.6 initializing frame targets");
            frame_targets_.Initialize(*backend_, width, height);
            if (!frame_targets_.IsValid())
            {
                throw std::runtime_error("Failed to create the complete render target set.");
            }
            KP_LOG("RenderLog", LOG_LEVEL_INFO, "R4.6 frame targets initialized");
            if (ray_tracing_enabled_ &&
                backend_->GetCapabilities().SupportsRayTracingPipeline())
                path_tracing_pass_.PrepareResources(*backend_, *prepared_assets_);
            KP_LOG("RenderLog", LOG_LEVEL_INFO,
                   "R4.6 path tracing resource preparation completed");
            ConfigureFramePlans();
            if (!frame_plan_valid_)
            {
                throw std::runtime_error("Render graph frame plan compilation failed.");
            }
            return {true, {}};
        }
        catch (const std::exception &error)
        {
            const std::string diagnostic = error.what();
            Cleanup();
            return {false, diagnostic};
        }
        catch (...)
        {
            Cleanup();
            return {false, "Unknown exception during DeferredRenderer initialization."};
        }
    }

    void DeferredRenderer::Cleanup(bool submission_completed)
    {
        previous_submitted_camera_.reset();
        previous_submitted_extent_ = {};
        pending_frame_commit_ = false;
        frame_prepared_ = false;
        pending_submitted_extent_ = {};
        current_temporal_jitter_ = {};
        previous_temporal_jitter_ = {};
        temporal_jitter_index_ = 0;
        const uint32_t allocated_history_targets =
            path_tracing_pass_.GetHistoryTargetCount();
        // Release graph-owned leases before the backend tears its pool down.
        graph_executor_.Abort();
        frame_bindings_.Clear();
        ClearActiveFrameInputs();
        if (backend_ != nullptr)
        {
            path_tracing_pass_.ReleaseBindings(*backend_);
            world_irradiance_pass_.ReleaseBindings(*backend_);
        }
        ray_tracing_scene_.Cleanup(backend_);
        // RT bindings and acceleration structures are retired against submitted
        // work; wait before releasing their referenced targets or pipeline.
        if (backend_ != nullptr && !submission_completed)
            backend_->WaitIdle();
        if (backend_ != nullptr)
            path_tracing_pass_.Cleanup(*backend_);
        const uint32_t remaining_history_targets =
            path_tracing_pass_.GetHistoryTargetCount();
        KP_LOG("RenderLog", LOG_LEVEL_INFO,
               "R4.6 history-target teardown: released=%u, remaining=%u",
               allocated_history_targets - remaining_history_targets,
               remaining_history_targets);
        if (backend_ != nullptr)
        {
            deferred_lighting_pass_.Cleanup(*backend_);
            screen_space_ao_pass_.Cleanup(*backend_);
            tone_map_pass_.Cleanup(*backend_);
            temporal_aa_pass_.Cleanup(*backend_);
            water_tank_pass_.Cleanup(*backend_);
            transparent_pass_.Cleanup(*backend_);
            particle_pass_.Cleanup(*backend_);
            height_fog_pass_.Cleanup(*backend_);
            gi_compose_pass_.Cleanup(*backend_);
            hierarchical_depth_pass_.Cleanup(*backend_);
            screen_space_gi_pass_.Cleanup(*backend_);
            screen_probe_gather_pass_.Cleanup(*backend_);
            world_irradiance_pass_.Cleanup(*backend_);
            area_shadow_pass_.Cleanup(*backend_);
            temporal_irradiance_pass_.Cleanup(*backend_);
            capture_view_pass_.Cleanup(*backend_);
            fullscreen_pass_resources_.Cleanup(*backend_);
            shadow_pass_.Cleanup(*backend_);
        }
        environment_bindings_owner_.Clear();
        shadow_pass_.BeginFrame();
        scene_draw_recorder_.Clear();
        ray_tracing_scene_.CancelPreparedBuildResources(
            backend_ != nullptr ? backend_->GetRayTracingResourceOwner() : nullptr);
        pending_scene_render_target_extent_ = {};
        rejected_scene_extent_ = {};
        graph_executor_.Abort();
        frame_bindings_.Clear();
        presentation_plan_ = nullptr;
        pipeline_artifact_.reset();
        pass_catalog_ = {};
        for (std::optional<CompiledRenderFramePlan> &plan : frame_plans_)
        {
            plan.reset();
        }
        frame_plan_valid_ = false;
        frame_plan_compile_ms_ = 0.0;
        frame_targets_.Cleanup();
        backend_ = nullptr;
        resource_resolver_ = nullptr;
        material_system_ = nullptr;
        prepared_assets_ = nullptr;
    }

    void DeferredRenderer::RequestExtent(uint32_t width, uint32_t height)
    {
        if (rejected_scene_extent_.width == width && rejected_scene_extent_.height == height) return;
        rejected_scene_extent_ = {};
        if (width != 0 && height != 0)
        {
            pending_scene_render_target_extent_ = {width, height};
        }
    }

    bool DeferredRenderer::PipelineFeatureRequested(const char *name, bool requested) const
    {
        const auto &features = pipeline_artifact_->document->feature_overrides;
        const auto feature = features.find(name);
        return feature == features.end() ? requested : feature->second;
    }

    bool DeferredRenderer::PrepareFrame(const RenderSceneFrameInput &input)
    {
        if (backend_ == nullptr || prepared_assets_ == nullptr ||
            resource_resolver_ == nullptr || material_system_ == nullptr ||
            graph_executor_.IsActive())
            return false;
        frame_prepared_ = false;
        profile_ = {};
        const auto diagnostic = resource_resolver_->SetGeometryDiagnosticView(input.geometry_diagnostic_view);
        const bool geometry_view = diagnostic != GeometryDiagnosticView::Lit || (resource_resolver_->cluster_settings.mode==ClusterReferenceSettings::Mode::Gpu && backend_->GetCapabilities().SupportsComputeIndirect());
        profile_.geometry_diagnostic_view = static_cast<uint32_t>(diagnostic);
        profile_.geometry_triangles_available = backend_->GetCapabilities().fragment_primitive_id;
        material_system_->ResetProfileCounters();
        pending_frame_commit_ = false;
        const auto snapshot_started = std::chrono::steady_clock::now();
        scene_draw_recorder_.BeginFrame(input.render_world.Snapshot(), input.render_world.GetRevision());
        profile_.cpu_render_world_snapshot_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - snapshot_started).count();
        const bool requested_path_tracing = !geometry_view && PipelineFeatureRequested("path_trace", requested_path_trace_settings_.path_tracing_enabled);
        const bool prepare_path_tracing = requested_path_tracing && path_tracing_pass_.Available();
        const bool prepare_query_shadows = !geometry_view && PipelineFeatureRequested("ray_query_shadow", requested_path_trace_settings_.hybrid_ray_query_shadows_enabled) &&
            backend_->GetCapabilities().SupportsRayQueryShadows() && deferred_lighting_pass_.HasRayQueryPipeline();
        const bool prepare_world=!geometry_view && world_irradiance_pass_.Available() && WorldIrradiancePass::Requested(*pipeline_artifact_->document);
        const auto rt_started = std::chrono::steady_clock::now();
        if (ray_tracing_enabled_ && !ray_tracing_scene_.Prepare(
                {*backend_, &input.render_world, scene_draw_recorder_, material_system_,
                 resource_resolver_, prepare_path_tracing || prepare_world, prepare_path_tracing || prepare_query_shadows || prepare_world}))
            return false;
        ray_tracing_scene_.PrepareLights(input.lights, prepare_path_tracing || prepare_world, prepare_world ? 1024u : 128u);
        profile_.cpu_ray_tracing_scene_prepare_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - rt_started).count();
        const RayTracingSceneView scene = ray_tracing_scene_.View();
        frame_mode_ = ResolveRenderFrameMode({
            requested_path_tracing, path_tracing_pass_.Available(),
            scene.top_level.IsValid(), !scene.instances.empty(), path_tracing_pass_.CanTraceScene(scene),
            temporal_aa_settings_.enabled && !geometry_view,
            screen_space_ao_settings_.enabled && !geometry_view,
            height_fog_settings_.Active() && !geometry_view});
        const auto converts = [](const auto &view) { return view && RequiresCaptureViewConversionPass(*view); };
        const auto ao_view = [](const auto &view) { return view == CaptureView::ScreenSpaceAoRaw || view == CaptureView::ScreenSpaceAoFiltered; };
        area_shadow_pass_.SetLight(AreaShadowPass::Requested(*pipeline_artifact_->document)
            ? AreaShadowPass::SelectLight(input.lights) : std::nullopt);
        // A self-contained color pipeline may not produce scene diagnostic buffers.
        const auto &exports = pipeline_artifact_->document->exports;
        prepared_conditions_ = {
            converts(input.pending_capture) && exports.contains("capture"),
            prepare_query_shadows && ray_tracing_enabled_ &&
                backend_->GetCapabilities().SupportsRayQueryShadows() && scene.top_level.IsValid() &&
                !scene.instances.empty() && deferred_lighting_pass_.HasRayQueryPipeline(),
            scene.blas_build_required, scene.tlas_build_required, frame_mode_.path_tracing,
            converts(input.debug_view) && exports.contains("debug"), frame_mode_.screen_space_ao,
            ao_view(input.pending_capture) || ao_view(input.debug_view), frame_mode_.temporal_aa, frame_mode_.height_fog,
            prepare_world && scene.top_level.IsValid() && !scene.geometries.empty()};
        prepared_conditions_.area_shadow_ready = prepared_conditions_.ray_query_shadow &&
            area_shadow_pass_.HasLight() && AreaShadowPass::Available(backend_->GetCapabilities());
        prepared_conditions_.temporal_difference = frame_mode_.temporal_aa &&
            (input.pending_capture == CaptureView::TemporalDifference || input.debug_view == CaptureView::TemporalDifference);
        // Validate the new size before retiring the last usable target. A rejected
        // resize must leave presentation and the editor command queue running.
        const auto *prepared_plan = GetCompiledFramePlan(prepared_conditions_, pending_scene_render_target_extent_);
        if (!prepared_plan && pending_scene_render_target_extent_.width)
        {
            rejected_scene_extent_ = pending_scene_render_target_extent_;
            pending_scene_render_target_extent_ = {};
            prepared_plan = GetCompiledFramePlan(prepared_conditions_);
        }
        if (!prepared_plan) return false;
        ApplyPendingSceneRenderTargetExtent();
        const auto live = [&](FixedRenderPassId id, const char *input_name = nullptr) {
            for (const auto &pass : prepared_plan->compilation.graph->Passes())
            {
                const auto &instance = prepared_plan->pipeline->instances.at(*pass.user_key);
                if (instance.contract->native_key == static_cast<uint64_t>(id))
                    return !input_name || instance.bindings.inputs.contains(input_name);
            }
            return false;
        };
        frame_mode_.path_tracing = live(FixedRenderPassId::RayTracingPathTrace);
        frame_mode_.temporal_aa = live(FixedRenderPassId::TemporalAaResolve);
        frame_mode_.screen_space_ao = live(FixedRenderPassId::ScreenSpaceAoEstimate);
        frame_mode_.height_fog = live(FixedRenderPassId::HeightFog);
        path_tracing_pass_.SetActive(frame_mode_.path_tracing);
        const RenderTarget *const target = frame_targets_.GetTarget(RenderTargetName::SceneColor);
        bool ready = target && target->IsValid();
        if (ready && frame_mode_.path_tracing)
        {
            ready =
                fullscreen_pass_resources_.Initialize(*backend_) &&
                tone_map_pass_.PrepareResources(*backend_, *prepared_assets_) &&
                path_tracing_pass_.EnsureHistoryTargets(
                    *backend_, target->GetWidth(), target->GetHeight());
        }
        if (ready && frame_mode_.temporal_aa)
        {
            ready = fullscreen_pass_resources_.Initialize(*backend_) &&
                temporal_aa_pass_.PrepareResources(*backend_, *prepared_assets_,
                    live(FixedRenderPassId::TemporalAaResolve, "tlas")) &&
                temporal_aa_pass_.EnsureHistoryTargets(
                    *backend_, target->GetWidth(), target->GetHeight());
        }
        if (ready && live(FixedRenderPassId::Transparent))
            ready = fullscreen_pass_resources_.Initialize(*backend_) &&
                transparent_pass_.PrepareResources(*backend_, *prepared_assets_, *pipeline_artifact_);
        if (ready && live(FixedRenderPassId::Particles))
            ready = fullscreen_pass_resources_.Initialize(*backend_) &&
                particle_pass_.PrepareResources(*backend_, *prepared_assets_, *pipeline_artifact_);
        const bool water_volume = live(FixedRenderPassId::WaterVolume);
        if (ready && (water_volume || live(FixedRenderPassId::WaterSurface)))
            ready = fullscreen_pass_resources_.Initialize(*backend_) &&
                water_tank_pass_.PrepareResources(*backend_, *prepared_assets_, *pipeline_artifact_, water_volume);
        if (ready && frame_mode_.height_fog)
            ready = fullscreen_pass_resources_.Initialize(*backend_) &&
                height_fog_pass_.PrepareResources(*backend_, *prepared_assets_);
        if (ready && live(FixedRenderPassId::TemporalIrradiance))
            ready = fullscreen_pass_resources_.Initialize(*backend_) &&
                temporal_irradiance_pass_.PrepareResources(*backend_, *prepared_assets_) &&
                temporal_irradiance_pass_.EnsureHistoryTargets(*backend_, target->GetWidth(), target->GetHeight(), live(FixedRenderPassId::ScreenProbeGather));
        if (ready && live(FixedRenderPassId::ScreenProbeGather))
            ready = fullscreen_pass_resources_.Initialize(*backend_) &&
                screen_probe_gather_pass_.PrepareResources(*backend_, *prepared_assets_,live(FixedRenderPassId::WorldTrace)) &&
                screen_probe_gather_pass_.EnsureTargets(*backend_, target->GetWidth(), target->GetHeight());
        if (ready && live(FixedRenderPassId::WorldTrace)) ready=world_irradiance_pass_.EnsureTargets(*backend_,target->GetWidth(),target->GetHeight());
        if (ready && live(FixedRenderPassId::AreaShadowTrace))
            ready = area_shadow_pass_.PrepareResources(*backend_, *prepared_assets_) &&
                area_shadow_pass_.EnsureTargets(*backend_, target->GetWidth(), target->GetHeight());
        if (!live(FixedRenderPassId::AreaShadowTrace)) area_shadow_pass_.Disable();
        frame_prepared_ = ready;
        return ready;
    }

    const RenderTarget &DeferredRenderer::GetSceneRenderTarget() const
    {
        static const RenderTarget empty_target;
        if (const auto *output = ResolvePipelineExport("scene_color")) return *output;
        const RenderTarget *const scene_target =
            frame_targets_.GetTarget(RenderTargetName::SceneColor);
        return scene_target ? *scene_target : empty_target;
    }

    spatial::Ray DeferredRenderer::BuildSceneRay(float ndc_x, float ndc_y,
                                                  float viewport_aspect) const
    {
        return scene_camera_.BuildWorldRay(ndc_x, ndc_y, viewport_aspect);
    }

    std::optional<Vector3f> DeferredRenderer::ProjectScenePoint(
        const Vector3f &world_point, float viewport_aspect) const
    {
        return scene_camera_.ProjectWorldPoint(world_point, viewport_aspect);
    }

    graphics::RenderTargetView DeferredRenderer::GetViewportRenderTargetView(
        CaptureView view) const
    {
        const auto *target = ResolvePipelineExport(view == CaptureView::SceneColor ? "scene_color" : "debug");
        return target ? target->GetView() : graphics::RenderTargetView{};
    }

    graphics::RenderTargetHandle DeferredRenderer::GetCaptureTarget(CaptureView view) const
    {
        const auto *target = ResolvePipelineExport(view == CaptureView::SceneColor ? "scene_color" : "capture");
        return target ? target->GetHandle() : graphics::RenderTargetHandle{};
    }

    void DeferredRenderer::SetPathTraceSettings(const PathTraceSettings &settings)
    {
        if (!IsValidPathTraceSettings(settings))
        {
            return;
        }
        if (requested_path_trace_settings_.hybrid_ray_query_shadows_enabled !=
            settings.hybrid_ray_query_shadows_enabled)
            temporal_aa_pass_.Invalidate("shadow_mode_changed");
        requested_path_trace_settings_ = settings;
        path_tracing_enabled_ = settings.path_tracing_enabled &&
                                path_tracing_pass_.Available();
    }

    void DeferredRenderer::SetScreenSpaceAoSettings(ScreenSpaceAoSettings settings)
    {
        settings.radius = std::clamp(settings.radius, 0.05f, 2.0f);
        settings.bias = std::clamp(settings.bias, 0.0f, settings.radius * 0.5f);
        settings.strength = std::clamp(settings.strength, 0.0f, 4.0f);
        switch (settings.quality)
        {
        case ScreenSpaceAoQuality::Low:
        case ScreenSpaceAoQuality::Medium:
        case ScreenSpaceAoQuality::High:
            break;
        default:
            settings.quality = ScreenSpaceAoQuality::Medium;
            break;
        }
        if (screen_space_ao_settings_.enabled != settings.enabled ||
            screen_space_ao_settings_.radius != settings.radius ||
            screen_space_ao_settings_.bias != settings.bias ||
            screen_space_ao_settings_.strength != settings.strength ||
            screen_space_ao_settings_.quality != settings.quality)
            temporal_aa_pass_.Invalidate("ao_settings_changed");
        screen_space_ao_settings_ = settings;
        screen_space_ao_pass_.SetSettings(settings);
    }

    void DeferredRenderer::SetHeightFogSettings(HeightFogSettings settings)
    {
        if (!IsValidHeightFogSettings(settings) || settings == height_fog_settings_)
            return;
        if (settings.Active() || height_fog_settings_.Active())
            temporal_aa_pass_.Invalidate("height_fog_changed");
        height_fog_settings_ = settings;
    }

    void DeferredRenderer::SetTemporalAaSettings(TemporalAaSettings settings)
    {
        settings.history_weight = std::clamp(settings.history_weight, 0.0f, 0.95f);
        temporal_aa_settings_ = settings;
        temporal_aa_pass_.SetSettings(settings);
    }

    void DeferredRenderer::InjectNextPathTraceDispatchFailure()
    {
        path_tracing_pass_.InjectNextDispatchFailure();
    }

    void DeferredRenderer::InvalidateRayTracingTextureBindings()
    {
        if (backend_ != nullptr)
            path_tracing_pass_.ReleaseBindings(*backend_);
    }

    DeferredRendererFrameResult DeferredRenderer::RecordFrame(
        FrameContext &frame_context, const RenderSceneFrameInput &input)
    {
        DeferredRendererFrameResult result{};
        if (!frame_prepared_)
        {
            result.normal_recording_completed = false;
            return result;
        }
        frame_prepared_ = false;
        triangle_count_ = 0;
        profile_.graph_compile_ms = frame_plan_compile_ms_;
        profile_.frame_number = frame_context.GetGlobals().frame_number;
        profile_.last_required_graph_failure = last_required_graph_failure_;
        profile_.graphics_api = backend_->GetGraphicsAPI();
        profile_.ray_tracing_enabled = ray_tracing_enabled_;
        profile_.path_tracing_available = path_tracing_pass_.Available();
        profile_.ray_query_shadows_available =
            backend_->GetCapabilities().SupportsRayQueryShadows();
        profile_.viewport_width = frame_context.GetRenderExtent().width;
        profile_.viewport_height = frame_context.GetRenderExtent().height;
        effective_path_trace_settings_ = requested_path_trace_settings_;
        path_trace_settings_fallback_reason_.clear();
        effective_path_trace_settings_.path_tracing_enabled = frame_mode_.path_tracing;
        const bool wants_path_tracing = PipelineFeatureRequested("path_trace", requested_path_trace_settings_.path_tracing_enabled);
        if (wants_path_tracing && !path_tracing_pass_.Available())
        {
            path_trace_settings_fallback_reason_ =
                "Path tracing was requested but its pipeline/resources are unavailable.";
        }
        else if (wants_path_tracing && !frame_mode_.path_tracing)
        {
            path_trace_settings_fallback_reason_ =
                "Path tracing awaits a valid scene within capacity; raster fallback is active.";
        }
        path_tracing_enabled_ = wants_path_tracing && path_tracing_pass_.Available();
        profile_.path_tracing_enabled = frame_mode_.path_tracing;
        profile_.path_trace_samples_per_dispatch =
            effective_path_trace_settings_.samples_per_dispatch;
        profile_.path_trace_max_continuation_bounces =
            effective_path_trace_settings_.maximum_continuation_bounces;
        profile_.path_trace_direct_light_sampling =
            effective_path_trace_settings_.direct_light_sampling;
        profile_.path_trace_settings_requested = requested_path_trace_settings_;
        profile_.path_trace_settings_effective = effective_path_trace_settings_;
        profile_.textures = resource_resolver_->GetTextureMetrics();
        if (!frame_plan_valid_)
        {
            ClearActiveFrameInputs();
            result.normal_recording_completed = false;
            return result;
        }
        if (graph_executor_.IsActive())
        {
            result.normal_recording_completed = false;
            return result;
        }
        active_frame_context_ = &frame_context;
        render_world_ = &input.render_world;
        scene_camera_ = input.camera;
        const graphics::Extent2D frame_extent = frame_context.GetRenderExtent();
        if (!effective_path_trace_settings_.path_tracing_enabled && frame_extent.height != 0)
            scene_camera_.SetAspect(static_cast<float>(frame_extent.width) / frame_extent.height);
        auto cluster_settings=resource_resolver_->cluster_settings;
        if(profile_.geometry_diagnostic_view==static_cast<uint32_t>(GeometryDiagnosticView::Clusters) &&
            cluster_settings.mode==ClusterReferenceSettings::Mode::Source)
            cluster_settings.mode=ClusterReferenceSettings::Mode::Full;
        resource_resolver_->GpuClusters().Prepare(*backend_,*prepared_assets_,*resource_resolver_,*material_system_,frame_context,
            scene_draw_recorder_.Snapshot(),scene_camera_,cluster_settings,scene_draw_recorder_.TransformHistory());
        if(cluster_settings.mode!=ClusterReferenceSettings::Mode::Gpu || !backend_->GetCapabilities().SupportsComputeIndirect())
        {
            const auto retiring=resource_resolver_->GpuClusters().Status().scratch_bytes;
            cluster_settings.scratch_budget=retiring<cluster_settings.scratch_budget?cluster_settings.scratch_budget-retiring:0;
            resource_resolver_->Clusters().Prepare(scene_draw_recorder_.Snapshot(),scene_camera_,frame_extent,cluster_settings);
        }
        const bool temporal_aa_requested = frame_mode_.temporal_aa;
        current_temporal_jitter_ = temporal_aa_requested
            ? TemporalJitterUv(temporal_jitter_index_, frame_extent.width, frame_extent.height)
            : Vector2f{};
        profile_.height_fog_requested = height_fog_settings_.enabled;
        profile_.height_fog_effective = frame_mode_.height_fog;
        profile_.temporal_aa_requested = temporal_aa_settings_.enabled;
        profile_.temporal_aa_effective = temporal_aa_requested;
        profile_.temporal_aa_jitter_uv = current_temporal_jitter_;
        if (!temporal_aa_requested)
            temporal_aa_pass_.Invalidate(effective_path_trace_settings_.path_tracing_enabled
                                             ? "path_tracing"
                                             : "disabled");
        pending_adaptive_spp_decision_.reset();
        path_trace_sampling_state_ = "fixed";
        if (effective_path_trace_settings_.path_tracing_enabled &&
            effective_path_trace_settings_.sampling_policy ==
                PathTraceSamplingPolicy::AdaptiveCameraMotion)
        {
            const Vector3f position = scene_camera_.GetPosition();
            const Rotatorf rotation = scene_camera_.GetRotation();
            const detail::PathTraceCameraMotionSample motion_sample{
                {position.x_, position.y_, position.z_},
                {rotation.pitch_, rotation.yaw_, rotation.roll_}};
            const detail::PathTraceAdaptiveSppState initial_state =
                path_trace_adaptive_sampling_active_ ? adaptive_spp_state_
                                                     : detail::PathTraceAdaptiveSppState{};
            pending_adaptive_spp_decision_ = detail::EvaluatePathTraceAdaptiveSpp(
                initial_state, motion_sample,
                effective_path_trace_settings_.camera_translation_threshold,
                effective_path_trace_settings_.camera_rotation_threshold_degrees,
                effective_path_trace_settings_.settle_frame_threshold);
            const bool camera_moving =
                pending_adaptive_spp_decision_->camera_moving;
            const detail::PathTraceAdaptiveSppSelection sampling_selection =
                detail::SelectPathTraceAdaptiveSpp(
                    camera_moving, path_tracing_pass_.SampleCount(),
                    effective_path_trace_settings_.quality_2spp_sample_threshold,
                    effective_path_trace_settings_.quality_1spp_sample_threshold,
                    effective_path_trace_settings_.moving_samples_per_dispatch,
                    effective_path_trace_settings_.settled_samples_per_dispatch,
                    effective_path_trace_settings_.quality_2spp_samples_per_dispatch,
                    effective_path_trace_settings_.quality_maintenance_samples_per_dispatch);
            effective_path_trace_settings_.samples_per_dispatch =
                sampling_selection.samples_per_dispatch;
            effective_path_trace_settings_.reconstruction =
                detail::SelectAdaptivePathTraceReconstruction(
                    camera_moving,
                    effective_path_trace_settings_.adaptive_moving_reconstruction);
            switch (sampling_selection.phase)
            {
            case detail::PathTraceAdaptiveSppPhase::Moving:
                path_trace_sampling_state_ = "moving";
                break;
            case detail::PathTraceAdaptiveSppPhase::ConvergingHighSpp:
                path_trace_sampling_state_ = "stable_accumulating_4spp";
                break;
            case detail::PathTraceAdaptiveSppPhase::ConvergingMediumSpp:
                path_trace_sampling_state_ = "stable_accumulating_2spp";
                break;
            case detail::PathTraceAdaptiveSppPhase::QualityMaintenance:
                path_trace_sampling_state_ = "quality_maintaining_1spp";
                break;
            }
        }
        profile_.path_trace_samples_per_dispatch =
            effective_path_trace_settings_.samples_per_dispatch;
        profile_.path_trace_settings_effective = effective_path_trace_settings_;
        profile_.path_trace_sampling_state = path_trace_sampling_state_;
        const Vector3f profile_camera_position = scene_camera_.GetPosition();
        profile_.path_trace_camera_position = {
            profile_camera_position.x_, profile_camera_position.y_,
            profile_camera_position.z_};
        // Readback and the Editor Viewer can request different conversions in
        // one frame, so each owns its view and output target independently.
        active_pending_capture_ =
            prepared_conditions_.diagnostic_capture
                ? input.pending_capture
                : std::nullopt;
        active_debug_view_ = prepared_conditions_.debug_view
                                 ? input.debug_view
                                 : std::nullopt;
        const bool is_deferred_capture = active_pending_capture_.has_value();
        const auto is_screen_space_ao_view = [](const std::optional<CaptureView> &view) {
            return view == CaptureView::ScreenSpaceAoRaw ||
                   view == CaptureView::ScreenSpaceAoFiltered;
        };
        const bool screen_space_ao_diagnostic =
            is_screen_space_ao_view(active_pending_capture_) ||
            is_screen_space_ao_view(active_debug_view_);
        if (resource_resolver_ != nullptr && prepared_assets_ != nullptr)
            environment_bindings_owner_.Update(
                input.environment, input.environment_handle,
                *resource_resolver_, *prepared_assets_);
        else
            environment_bindings_owner_.Clear();
        shadow_pass_.BeginFrame();
        profile_.shadow_cache_hits = 0;
        profile_.shadow_cache_misses = 0;
        profile_.point_shadow_cache_hits = 0;
        profile_.point_shadow_cache_misses = 0;
        const RayTracingSceneView rt_scene = ray_tracing_scene_.View();
        profile_.ray_tracing_geometry_records = static_cast<uint32_t>(
            rt_scene.geometries.size());
        profile_.ray_tracing_instance_records = static_cast<uint32_t>(
            rt_scene.path_instances.size());
        profile_.ray_tracing_material_records = static_cast<uint32_t>(
            rt_scene.path_materials.size());
        profile_.ray_tracing_light_records = static_cast<uint32_t>(
            rt_scene.path_lights.size());
        profile_.path_trace_environment_enabled = environment_bindings_owner_.Active().ibl_enabled;
        profile_.path_trace_environment_intensity = environment_bindings_owner_.Active().ibl_intensity;
        // The first loading frame can precede the first populated world
        // snapshot. Do not select an RT graph variant until its imported TLAS
        // provider exists; the next frame will rebuild the plan selection.
        const bool path_trace_scene_within_capacity =
            path_tracing_pass_.CanTraceScene(rt_scene);
        const bool has_path_trace_scene = !rt_scene.instances.empty();
        const bool has_path_trace_tlas = rt_scene.top_level.IsValid();
        const bool has_visible_mesh_proxy = std::any_of(
            scene_draw_recorder_.Snapshot().begin(), scene_draw_recorder_.Snapshot().end(),
            [](const MeshProxy &proxy) { return proxy.flags.visible && proxy.mesh.IsValid(); });
        const bool ray_query_capable =
            ray_tracing_enabled_ && backend_->GetCapabilities().SupportsRayQueryShadows();
        if (wants_path_tracing && effective_path_trace_settings_.visibility_method ==
                PathTraceVisibilityMethod::RayQuery && !ray_query_capable)
        {
            effective_path_trace_settings_.visibility_method =
                PathTraceVisibilityMethod::RayPipeline;
            if (!path_trace_settings_fallback_reason_.empty())
            {
                path_trace_settings_fallback_reason_ += " ";
            }
            path_trace_settings_fallback_reason_ +=
                "Path-trace ray-query visibility is unavailable; ray-pipeline visibility is active.";
        }
        const bool wants_query_shadows = PipelineFeatureRequested("ray_query_shadow",
            requested_path_trace_settings_.hybrid_ray_query_shadows_enabled);
        effective_path_trace_settings_.hybrid_ray_query_shadows_enabled =
            wants_query_shadows &&
            profile_.geometry_diagnostic_view==static_cast<uint32_t>(GeometryDiagnosticView::Lit) && cluster_settings.mode!=ClusterReferenceSettings::Mode::Gpu &&
            ray_query_capable && has_path_trace_tlas && has_path_trace_scene &&
            deferred_lighting_pass_.HasRayQueryPipeline();
        if (wants_query_shadows && !effective_path_trace_settings_.hybrid_ray_query_shadows_enabled)
        {
            if (!path_trace_settings_fallback_reason_.empty())
            {
                path_trace_settings_fallback_reason_ += " ";
            }
            path_trace_settings_fallback_reason_ += ray_query_capable
                ? "Hybrid ray-query shadows await a valid scene TLAS."
                : "Hybrid ray-query shadows are unsupported; raster shadow maps remain active.";
        }
        profile_.path_trace_settings_effective = effective_path_trace_settings_;
        profile_.path_trace_settings_fallback_reason = path_trace_settings_fallback_reason_;
        const bool ray_query_shadow =
            effective_path_trace_settings_.hybrid_ray_query_shadows_enabled;
        if (path_tracing_pass_.Available() && has_visible_mesh_proxy &&
            (!has_path_trace_scene || !has_path_trace_tlas || !path_trace_scene_within_capacity))
        {
            const uint64_t diagnostic_signature =
                rt_scene.instance_signature ^
                (static_cast<uint64_t>(rt_scene.geometries.size()) << 32u) ^
                static_cast<uint64_t>(rt_scene.path_instances.size()) ^ 1u;
            if (path_tracing_pass_.ShouldReportSceneCapacity(diagnostic_signature))
            {
                KP_LOG("RenderLog", LOG_LEVEL_WARNING,
                       "Path tracing inactive: geometry_records=%zu instance_records=%zu "
                       "material_records=%zu light_records=%zu "
                       "TLAS_valid=%s (limit=%u)",
                       rt_scene.geometries.size(),
                       rt_scene.path_instances.size(),
                       rt_scene.path_materials.size(),
                       rt_scene.path_lights.size(),
                       has_path_trace_tlas ? "true" : "false",
                       path_tracing_pass_.MaximumSceneRecords());
            }
        }
        else
        {
            // An empty or not-yet-published render world is a normal loading
            // state; defer the inactivity diagnostic until there is scene work.
            path_tracing_pass_.ClearSceneCapacityReport();
        }
        const bool ray_tracing_path_trace = frame_mode_.path_tracing;
        profile_.path_trace_active = ray_tracing_path_trace;
        profile_.screen_space_ao_requested = screen_space_ao_settings_.enabled;
        profile_.screen_space_ao_effective = frame_mode_.screen_space_ao;
        profile_.screen_space_ao_radius = screen_space_ao_settings_.radius;
        profile_.screen_space_ao_bias = screen_space_ao_settings_.bias;
        profile_.screen_space_ao_strength = screen_space_ao_settings_.strength;
        profile_.screen_space_ao_sample_count = profile_.screen_space_ao_effective
            ? ScreenSpaceAoSampleCount(screen_space_ao_settings_.quality) : 0u;
        if (profile_.temporal_aa_effective)
            temporal_aa_pass_.UpdateHistorySignature(
                detail::ComputeTemporalAaSceneSignature(input, *material_system_));
        const bool previous_camera_matches = previous_submitted_camera_.has_value() &&
            previous_submitted_extent_.width == frame_extent.width &&
            previous_submitted_extent_.height == frame_extent.height &&
            !IsRasterCameraCut(*previous_submitted_camera_, scene_camera_.GetCameraData());
        if (previous_submitted_camera_.has_value() &&
            previous_submitted_extent_.width == frame_extent.width &&
            previous_submitted_extent_.height == frame_extent.height &&
            !previous_camera_matches)
            temporal_aa_pass_.Invalidate("camera_cut");
        else if (previous_submitted_camera_.has_value() && !previous_camera_matches)
            temporal_aa_pass_.Invalidate("extent_changed");
        profile_.temporal_aa_history_valid =
            temporal_aa_pass_.HistoryValid() && previous_camera_matches;
        profile_.temporal_aa_reset_reason = temporal_aa_pass_.ResetReason();
        profile_.temporal_aa_reset_count = temporal_aa_pass_.ResetCount();
        if (ray_tracing_path_trace)
        {
            const graphics::Extent2D extent = frame_context.GetRenderExtent();
            const uint64_t signature = path_tracing_pass_.HistorySignature(
                extent.width, extent.height, rt_scene,
                environment_bindings_owner_.Active(), scene_camera_,
                effective_path_trace_settings_);
            if (const char *const reset_reason =
                    path_tracing_pass_.UpdateHistorySignature(signature))
                profile_.path_trace_history_reset_reason = reset_reason;
            profile_.path_trace_samples = path_tracing_pass_.SampleCount();
        }
        const CompiledRenderFramePlan *const compiled_frame_plan =
            GetCompiledFramePlan(prepared_conditions_);
        const CompiledRenderGraph *const frame_plan =
            compiled_frame_plan != nullptr && compiled_frame_plan->compilation.graph.has_value()
                ? &*compiled_frame_plan->compilation.graph
                : nullptr;
        if (frame_plan == nullptr)
        {
            KP_LOG("RenderLog", LOG_LEVEL_ERROR,
                   "Frame condition set has no compiled render graph plan");
            ClearActiveFrameInputs();
            result.normal_recording_completed = false;
            return result;
        }
        active_frame_plan_ = compiled_frame_plan;
        presentation_plan_ = compiled_frame_plan;
        active_lights_ = &input.lights;
        active_particles_ = input.particles;
        if (FindNativePassKey(FixedRenderPassId::AreaShadowTrace))
            area_shadow_pass_.BeginFrame(BuildGiSceneRevision(input, material_system_->GetRevision()),
                previous_submitted_camera_.has_value() && !IsRasterCameraCut(*previous_submitted_camera_, scene_camera_.GetCameraData()));
        if(const auto key=FindNativePassKey(FixedRenderPassId::WorldTrace))
        {
            const auto &p=active_frame_plan_->pipeline->instances.at(*key).bindings.parameters;
            const auto number=[&](const char *n){return float(std::get<double>(p.at(n)));};
            WorldIrradianceSettings s;
            s.origin={number("origin_x"),number("origin_y"),number("origin_z")};s.spacing=number("spacing");s.distance=number("distance");
            s.hysteresis=number("hysteresis");s.normal_bias=number("normal_bias");s.view_bias=number("view_bias");
            s.updates=uint32_t(std::get<int64_t>(p.at("updates")));s.rays=uint32_t(std::get<int64_t>(p.at("rays")));
            s.max_age=uint32_t(std::get<int64_t>(p.at("max_age")));s.freeze=std::get<bool>(p.at("freeze"));
            world_irradiance_pass_.State().BeginFrame(BuildGiSceneRevision(input,material_system_->GetRevision()),s);
            if(!world_irradiance_pass_.PrepareFrameStorage(frame_context,ray_tracing_scene_.View())){result.normal_recording_completed=false;return result;}
        }
        const auto has_graph_pass = [this](FixedRenderPassId id) { return FindNativePassKey(id).has_value(); };
        if (const auto key = FindNativePassKey(FixedRenderPassId::TemporalIrradiance))
        {
            const auto &parameters = active_frame_plan_->pipeline->instances.at(*key).bindings.parameters;
            TemporalIrradianceSettings settings;
            settings.enabled = std::get<bool>(parameters.at("enabled")) && (std::get<int64_t>(parameters.at("requested_mode")) == 1 ||
                (std::get<int64_t>(parameters.at("requested_mode")) >= 2 && FindNativePassKey(FixedRenderPassId::ScreenProbeGather)));
            settings.rotate_sequence = std::get<bool>(parameters.at("rotate_sequence"));
            settings.max_samples = static_cast<uint32_t>(std::get<int64_t>(parameters.at("max_samples")));
            settings.history_weight = static_cast<float>(std::get<double>(parameters.at("history_weight")));
            temporal_irradiance_pass_.State().BeginFrame(BuildGiSceneRevision(input, material_system_->GetRevision()), settings, previous_camera_matches);
        }
        else temporal_irradiance_pass_.State().Invalidate(GiHistoryReset::Disabled);
        const bool needs_shadow_maps =
            has_graph_pass(FixedRenderPassId::DirectionalShadow) ||
            has_graph_pass(FixedRenderPassId::SpotShadow) ||
            has_graph_pass(FixedRenderPassId::PointShadow);
        if (needs_shadow_maps)
        {
            const auto shadow_stamp_fit_started = std::chrono::steady_clock::now();
            shadow_pass_.Schedule(input.lights, input.is_shadow_handle_valid,
                                  scene_draw_recorder_, *resource_resolver_,
                                  *material_system_, *render_world_,
                                  scene_camera_.GetPosition(), profile_);
            profile_.cpu_shadow_stamp_fit_ms +=
                std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - shadow_stamp_fit_started)
                    .count();
        }
        profile_.render_graph_mode = is_deferred_capture
                                         ? "capture"
                                         : ray_tracing_path_trace
                                               ? "path_tracing"
                                               : ray_query_shadow ? "hybrid_ray_query"
                                                                  : "deferred";
        graph_executor_.BeginFrame(*frame_plan, frame_context.GetGlobals().frame_number);
        std::string transient_error;
        const graphics::Extent2D transient_extent = frame_context.GetRenderExtent();
        if (!graph_executor_.AcquireTransients(
                *frame_plan, *backend_, transient_extent,
                [this](uint64_t key, graphics::Extent2D extent) {
                    return DescribeFrameTransient(key, extent);
                },
                transient_error))
        {
            KP_LOG("RenderLog", LOG_LEVEL_ERROR, "Frame graph transient acquisition failed: %s",
                   transient_error.c_str());
            graph_executor_.FailObservation("transient_acquisition", transient_error);
            profile_.graph = std::make_shared<const RenderGraphObservationFrame>(graph_executor_.GetObservation());
            graph_executor_.Abort();
            frame_bindings_.Clear();
            ClearActiveFrameInputs();
            // Deferred lighting writes it and tone map reads it, so a frame
            // without it cannot record.
            result.normal_recording_completed = false;
            return result;
        }
        if (!BuildFrameResourceBindings(*compiled_frame_plan))
        {
            KP_LOG("RenderLog", LOG_LEVEL_ERROR,
                   "Frame graph physical resources could not be bound before pass recording");
            graph_executor_.FailObservation("physical_binding", "Frame graph resources could not be bound");
            profile_.graph = std::make_shared<const RenderGraphObservationFrame>(graph_executor_.GetObservation());
            CancelPreparedFrameBuildResources();
            graph_executor_.Abort();
            frame_bindings_.Clear();
            ClearActiveFrameInputs();
            result.normal_recording_completed = false;
            return result;
        }
        if (!frame_mode_.path_tracing)
        {
            TextureFootprint ao;
            if (frame_mode_.screen_space_ao)
            {
                for (const auto id : {FixedRenderPassId::ScreenSpaceAoEstimate, FixedRenderPassId::ScreenSpaceAoFilter})
                    if (const auto key = FindNativePassKey(id))
                    {
                        const auto &output = active_frame_plan_->pipeline->instances.at(*key).bindings.outputs.at("ao");
                        const auto *target = frame_bindings_.ResolveTexture(std::get<GraphTextureHandle>(output));
                        ao += target ? target->GetColorFootprint() : TextureFootprint{0, std::nullopt};
                    }
            }
            RecordRasterTextureFootprints(profile_, frame_targets_.TemporalGuideFootprint(),
                frame_mode_.temporal_aa ? temporal_aa_pass_.HistoryFootprint() : TextureFootprint{}, ao);
        }
        graphics::CommandRecorder *const graph_recorder = backend_->GetCommandRecorder();
        if (graph_recorder == nullptr)
        {
            graph_executor_.FailObservation("recorder_acquisition", "No command recorder is active");
            profile_.graph = std::make_shared<const RenderGraphObservationFrame>(graph_executor_.GetObservation());
            CancelPreparedFrameBuildResources();
            graph_executor_.Abort();
            frame_bindings_.Clear();
            ClearActiveFrameInputs();
            result.normal_recording_completed = false;
            return result;
        }
        if (!graph_executor_.BeginFrame(*frame_plan, frame_bindings_, *graph_recorder, backend_, frame_context.GetGlobals().frame_number))
        {
            KP_LOG("RenderLog", LOG_LEVEL_ERROR, "Graph binding validation failed: %s",
                   graph_executor_.GetDiagnostic().c_str());
            profile_.graph = std::make_shared<const RenderGraphObservationFrame>(graph_executor_.GetObservation());
            frame_execution_failed_ = true;
            return result;
        }
        frame_execution_failed_ = false;
        const auto graph_execute_started = std::chrono::steady_clock::now();
        const bool cursor_started = graph_executor_.ExecuteRenderer(
            [this](const CompiledRenderGraph::Pass &pass) {
                if (!pass.user_key.has_value())
                    return RenderGraphPassDisposition::Fail;
                const auto native_key = active_frame_plan_->pipeline->instances.at(*pass.user_key).contract->native_key;
                const auto pass_id = native_key ? static_cast<FixedRenderPassId>(*native_key) : FixedRenderPassId::Count;
                if (pass_id == FixedRenderPassId::DirectionalShadow &&
                    shadow_pass_.DirectionalCacheHit())
                    return RenderGraphPassDisposition::ReusePreviousOutput;
                if (pass_id == FixedRenderPassId::PointShadow && shadow_pass_.PointCacheHit())
                {
                    shadow_pass_.MarkPointCacheReused();
                    return RenderGraphPassDisposition::ReusePreviousOutput;
                }
                return RenderGraphPassDisposition::Record;
            },
            [this](const RenderGraphPassContext &context) {
                const auto key = context.GetPass().user_key;
                return key && active_frame_plan_->pipeline->Record(*key, context);
            });
        profile_.cpu_graph_execute_ms +=
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - graph_execute_started)
                .count();
        result.normal_recording_completed =
            cursor_started && !graph_executor_.HasRequiredFailure();
        if (input.pending_capture.has_value())
        {
            result.capture_target_ready =
                input.pending_capture.value() == CaptureView::SceneColor ||
                !RequiresCaptureViewConversionPass(*input.pending_capture) ||
                graph_executor_.GetOutcome(
                    FindNativePassKey(FixedRenderPassId::CaptureView).value_or(UINT64_MAX)) ==
                    RenderGraphPassOutcome::Executed;
        }
        const MaterialProfileCounters material_profile =
            material_system_->GetProfileCounters();
        const FrameContextProfileCounters frame_profile =
            frame_context.GetProfileCounters();
        profile_.cpu_material_resolution_ms += material_profile.resolution_cpu_ms;
        profile_.material_resolution_calls += material_profile.resolution_calls;
        profile_.cpu_material_resolution_ms += frame_profile.material_resolution_cpu_ms;
        profile_.cpu_uniform_write_ms += frame_profile.uniform_write_cpu_ms;
        profile_.uniform_writes += frame_profile.uniform_writes;
        profile_.uniform_write_bytes += frame_profile.uniform_write_bytes;
        const SceneDrawProfileCounters &draw_profile =
            scene_draw_recorder_.GetProfileCounters();
        profile_.cpu_section_packet_build_ms =
            draw_profile.section_packet_build_cpu_ms;
        profile_.section_packet_build_calls = draw_profile.section_packet_build_calls;
        profile_.section_packets_built = draw_profile.section_packets_built;
        deferred_lighting_pass_.ClearFrameLightingBinding();
        return result;
    }

    bool DeferredRenderer::RecordLightingWithShadows(bool gi_inputs)
    {
        if (!active_lights_ || !active_frame_context_) return false;
        ResolvedLightShadowBindings resolved_shadows;
        if (shadow_pass_.DirectionalFrame().has_value())
        {
            const DirectionalShadowFrame &shadow = *shadow_pass_.DirectionalFrame();
            resolved_shadows.push_back({shadow.job.source_light, shadow.shadow,
                                        shadow.job.kind, shadow.job.binding_slot});
        }
        if (shadow_pass_.SpotFrame().has_value() && shadow_pass_.SpotRecorded())
        {
            const SpotShadowFrame &shadow = *shadow_pass_.SpotFrame();
            resolved_shadows.push_back({shadow.job.source_light, shadow.shadow,
                                        shadow.job.kind, shadow.job.binding_slot});
        }
        if (shadow_pass_.PointFrame().has_value() && shadow_pass_.PointRecorded())
        {
            const PointShadowFrame &shadow = *shadow_pass_.PointFrame();
            resolved_shadows.push_back({shadow.job.source_light, shadow.shadow,
                                        shadow.job.kind, shadow.job.binding_slot});
        }
        deferred_lighting_pass_.SetFrameLightingRecords(
            BuildLightGpuRecords(*active_lights_, resolved_shadows, kClusterMaxLights));
        return RecordDeferredLightingPass(gi_inputs);
    }


    std::optional<uint64_t> DeferredRenderer::FindNativePassKey(FixedRenderPassId id) const
    {
        if (!active_frame_plan_ || !active_frame_plan_->pipeline) return {};
        for (const auto &pass : active_frame_plan_->compilation.graph->Passes())
            if (pass.user_key && active_frame_plan_->pipeline->instances.at(*pass.user_key).contract->native_key == static_cast<uint64_t>(id))
                return pass.user_key;
        return {};
    }

    const RenderTarget *DeferredRenderer::ResolvePipelineExport(std::string_view name) const
    {
        const auto &initial = frame_plans_[RenderFrameVariantIndex({})];
        const auto *plan = active_frame_plan_ ? active_frame_plan_ :
            (presentation_plan_ ? presentation_plan_ : (initial ? &*initial : nullptr));
        if (!plan || !plan->pipeline) return nullptr;
        const auto &exports = plan->pipeline->exports;
        const auto found = exports.find(std::string(name));
        if (found == exports.end()) return nullptr;
        const auto *texture = std::get_if<GraphTextureHandle>(&found->second);
        if (!texture) return nullptr;
        if (const auto *bound = frame_bindings_.ResolveTexture(*texture)) return bound;
        // Persistent imports remain borrowable outside recording; leases do not.
        for (const auto &resource : plan->resources) if (resource.handle == found->second && !resource.transient_key)
        {
            if (resource.role == RenderFrameResourceRole::SceneColor) return frame_targets_.GetTarget(RenderTargetName::SceneColor);
            if (resource.role == RenderFrameResourceRole::CaptureOutput) return frame_targets_.GetTarget(RenderTargetName::CaptureOutput);
            if (resource.role == RenderFrameResourceRole::DebugViewOutput) return frame_targets_.GetTarget(RenderTargetName::DebugViewOutput);
        }
        return nullptr;
    }

    bool DeferredRenderer::ExecuteEditorCompositePass(const std::function<void()> &record_pass)
    {
        if (!graph_executor_.IsActive())
        {
            return false;
        }
        if (!graph_executor_.CanExecuteExternal())
            return false;
        const bool succeeded = graph_executor_.ExecuteExternal(record_pass, {}, {});
        if (!succeeded)
        {
            frame_execution_failed_ = true;
            KP_LOG("RenderLog", LOG_LEVEL_ERROR, "%s",
                   graph_executor_.GetDiagnostic().c_str());
        }
        return succeeded;
    }

    bool DeferredRenderer::FinalizeFrame()
    {
        if (!graph_executor_.IsActive())
        {
            return false;
        }
        RenderGraphExecutionResult graph_result = graph_executor_.Finalize();
        profile_.graph = std::make_shared<const RenderGraphObservationFrame>(graph_executor_.GetObservation());
        profile_.graph_pass_outcomes.fill(RenderGraphPassOutcome::NotInPlan);
        std::array<size_t, static_cast<size_t>(RenderProfilePass::Count)> alias_counts{};
        for (size_t index = 0; index < profile_.graph->passes.size(); ++index)
        {
            const auto legacy = LegacyRenderProfilePassIndex(profile_.graph->catalog->passes[index].instance_id);
            if (legacy >= alias_counts.size()) continue;
            profile_.graph_pass_outcomes[legacy] = ++alias_counts[legacy] == 1
                ? profile_.graph->passes[index].outcome : RenderGraphPassOutcome::NotInPlan;
        }
        if (!graph_result.Succeeded() && !graph_result.diagnostic.empty())
        {
            KP_LOG("RenderLog", LOG_LEVEL_ERROR, "Render graph frame failed: %s",
                   graph_result.diagnostic.c_str());
        }
        if (frame_execution_failed_)
        {
            if (graph_result.diagnostic.empty())
            {
                graph_result.diagnostic = "Render graph external pass requirements failed.";
            }
            KP_LOG("RenderLog", LOG_LEVEL_ERROR, "%s", graph_result.diagnostic.c_str());
        }
        const bool succeeded = graph_result.Succeeded() && !frame_execution_failed_;
        const bool raster_frame = !frame_mode_.path_tracing;
        pending_frame_commit_ = succeeded;
        pending_submitted_camera_ = scene_camera_.GetCameraData();
        pending_submitted_extent_ = active_frame_context_ != nullptr
            ? active_frame_context_->GetRenderExtent() : graphics::Extent2D{};
        if (!raster_frame)
        {
            scene_draw_recorder_.ResetTemporalHistory();
            previous_submitted_camera_.reset();
            previous_submitted_extent_ = {};
        }
        path_tracing_pass_.StageFrame(succeeded, effective_path_trace_settings_.samples_per_dispatch);
        if (!succeeded)
        {
            last_required_graph_failure_.valid = true;
            last_required_graph_failure_.frame_number = profile_.frame_number;
            last_required_graph_failure_.path_trace_samples =
                path_tracing_pass_.SampleCount();
            last_required_graph_failure_.pass_outcomes = profile_.graph_pass_outcomes;
            profile_.last_required_graph_failure = last_required_graph_failure_;
        }
        if (succeeded && path_tracing_pass_.Active())
        {
            profile_.path_trace_samples = path_tracing_pass_.SampleCount();
        }
        CancelPreparedFrameBuildResources();
        if (graph_executor_.IsActive())
        {
            // Released after the sweep, so the next frame takes the same
            // instance back rather than a second one: the caller's descriptor
            // sets are keyed on this target's handles.
            graph_executor_.Abort();
            frame_bindings_.Clear();
            ClearActiveFrameInputs();
        }
        return succeeded;
    }

    void DeferredRenderer::CommitSubmittedFrame(bool submitted)
    {
        const bool accepted = submitted && pending_frame_commit_;
        ray_tracing_scene_.CommitSubmittedFrame(accepted);
        deferred_lighting_pass_.CommitSubmittedFrame(accepted);
        world_irradiance_pass_.Commit(accepted);
        area_shadow_pass_.Commit(accepted);
        water_tank_pass_.CommitSubmittedFrame(accepted);
        shadow_pass_.CommitSubmittedFrame(accepted);
        path_tracing_pass_.CommitSubmittedFrame(accepted);
        profile_.path_trace_samples = path_tracing_pass_.SampleCount();
        if (accepted && frame_mode_.path_tracing)
        {
            path_trace_adaptive_sampling_active_ = pending_adaptive_spp_decision_.has_value();
            adaptive_spp_state_ = pending_adaptive_spp_decision_
                ? pending_adaptive_spp_decision_->next_state : detail::PathTraceAdaptiveSppState{};
        }
        pending_adaptive_spp_decision_.reset();
        const bool raster_accepted = accepted && !frame_mode_.path_tracing;
        scene_draw_recorder_.CommitSubmittedFrame(raster_accepted);
        temporal_irradiance_pass_.State().Commit(raster_accepted);
        if (raster_accepted)
        {
            previous_submitted_camera_ = pending_submitted_camera_;
            previous_submitted_extent_ = pending_submitted_extent_;
            temporal_aa_pass_.CommitSubmittedFrame(profile_.temporal_aa_effective);
            if (profile_.temporal_aa_effective)
            {
                previous_temporal_jitter_ = current_temporal_jitter_;
                ++temporal_jitter_index_;
            }
            else
            {
                previous_temporal_jitter_ = {};
            }
        }
        else
        {
            temporal_aa_pass_.CommitSubmittedFrame(false);
        }
        pending_frame_commit_ = false;
        pending_submitted_extent_ = {};
    }

    RenderTarget *DeferredRenderer::ResolveFrameTexture(
        RenderFrameResourceRole role, RenderGraphAccess access) const
    {
        return active_pass_context_ != nullptr
                   ? active_pass_context_->ResolveTexture(role, access)
                   : nullptr;
    }

    void DeferredRenderer::ClearActiveFrameInputs()
    {
        active_frame_context_ = nullptr;
        render_world_ = nullptr;
        active_pass_context_ = nullptr;
        active_instance_ = nullptr;
        active_lights_ = nullptr;
        active_particles_ = {};
        active_frame_plan_ = nullptr;
        active_pending_capture_.reset();
        active_debug_view_.reset();
        deferred_lighting_pass_.ClearFrameLightingBinding();
    }

    void DeferredRenderer::CancelPreparedFrameBuildResources()
    {
        graphics::RayTracingResourceOwner *const owner =
            backend_ != nullptr ? backend_->GetRayTracingResourceOwner() : nullptr;
        ray_tracing_scene_.CancelPreparedBuildResources(owner);
    }

    bool DeferredRenderer::BuildFrameResourceBindings(const CompiledRenderFramePlan &plan)
    {
        if (!plan.compilation.graph.has_value())
        {
            return false;
        }
        frame_bindings_.Clear();
        std::string error;
        graphics::RayTracingResourceOwner *const ray_tracing_owner =
            backend_ != nullptr ? backend_->GetRayTracingResourceOwner() : nullptr;
        struct PreparedResourceRollback
        {
            graphics::RayTracingResourceOwner *owner;
            RayTracingScene &scene;
            bool keep = false;
            ~PreparedResourceRollback()
            {
                if (!keep)
                    scene.CancelPreparedBuildResources(owner);
            }
        } rollback{ray_tracing_owner, ray_tracing_scene_};
        const RayTracingSceneView pending_scene = ray_tracing_scene_.View();
        if ((!pending_scene.bottom_level_builds.empty() ||
             !pending_scene.top_level_builds.empty()) &&
            ray_tracing_owner == nullptr)
        {
            KP_LOG("RenderLog", LOG_LEVEL_ERROR,
                   "Ray-tracing builds have no Graphics owner");
            return false;
        }
        if (ray_tracing_owner != nullptr &&
            !ray_tracing_scene_.PrepareBuildResources(*ray_tracing_owner, profile_.frame_number))
        {
            KP_LOG("RenderLog", LOG_LEVEL_ERROR,
                   "Graphics could not prepare ray-tracing build resources");
            return false;
        }
        // Preparation rebuilds the owner's frame vectors; take spans only after it completes.
        const RayTracingSceneView scene = ray_tracing_scene_.View();
        const auto &blas_resources = ray_tracing_scene_.BlasResources();
        const auto &tlas_resources = ray_tracing_scene_.TlasResources();
        for (const RenderFrameResourceImport &import : plan.resources)
        {
            if (std::holds_alternative<GraphTextureHandle>(import.handle))
            {
                RenderTarget *target = nullptr;
                switch (import.role)
                {
                case RenderFrameResourceRole::SceneHdr:
                    target = path_tracing_pass_.HistoryTarget(path_tracing_pass_.WriteIndex());
                    break;
                case RenderFrameResourceRole::PathTraceHistory:
                    target = path_tracing_pass_.HistoryTarget(
                        1u - path_tracing_pass_.WriteIndex());
                    break;
                case RenderFrameResourceRole::PathTraceGuide:
                    target = path_tracing_pass_.GuideTarget();
                    break;
                case RenderFrameResourceRole::WorldRays: target=world_irradiance_pass_.Target(WorldGiTarget::Rays);break;
                case RenderFrameResourceRole::WorldIrradianceRead: target=world_irradiance_pass_.Target(WorldGiTarget::IrradianceRead);break;
                case RenderFrameResourceRole::WorldIrradianceWrite: target=world_irradiance_pass_.Target(WorldGiTarget::IrradianceWrite);break;
                case RenderFrameResourceRole::WorldDistanceRead: target=world_irradiance_pass_.Target(WorldGiTarget::DistanceRead);break;
                case RenderFrameResourceRole::WorldDistanceWrite: target=world_irradiance_pass_.Target(WorldGiTarget::DistanceWrite);break;
                case RenderFrameResourceRole::WorldQuery: target=world_irradiance_pass_.Target(WorldGiTarget::Query);break;
                case RenderFrameResourceRole::AreaShadowRaw: target=area_shadow_pass_.Raw();break;
                case RenderFrameResourceRole::AreaShadowHistoryRead: target=area_shadow_pass_.History(true);break;
                case RenderFrameResourceRole::AreaShadowHistoryWrite: target=area_shadow_pass_.History(false);break;
                case RenderFrameResourceRole::ProbeAnchors:
                    target = screen_probe_gather_pass_.Target(ScreenProbeTarget::Anchors); break;
                case RenderFrameResourceRole::ProbeRadiance:
                    target = screen_probe_gather_pass_.Target(ScreenProbeTarget::Radiance); break;
                case RenderFrameResourceRole::ProbeFiltered:
                    target = screen_probe_gather_pass_.Target(ScreenProbeTarget::Filtered); break;
                case RenderFrameResourceRole::ProbeCoefficients:
                    target = screen_probe_gather_pass_.Target(ScreenProbeTarget::Coefficients); break;
                case RenderFrameResourceRole::ProbeMask:
                    target = screen_probe_gather_pass_.Target(ScreenProbeTarget::Mask); break;
                case RenderFrameResourceRole::GiFilteredHistoryRead:
                    target = temporal_irradiance_pass_.FilteredHistoryTarget(temporal_irradiance_pass_.State().ReadIndex()); break;
                case RenderFrameResourceRole::GiFilteredHistoryWrite:
                    target = temporal_irradiance_pass_.FilteredHistoryTarget(temporal_irradiance_pass_.State().WriteIndex()); break;
                case RenderFrameResourceRole::GiHistoryRead:
                    target = temporal_irradiance_pass_.HistoryTarget(temporal_irradiance_pass_.State().ReadIndex());
                    break;
                case RenderFrameResourceRole::GiHistoryWrite:
                    target = temporal_irradiance_pass_.HistoryTarget(temporal_irradiance_pass_.State().WriteIndex());
                    break;
                case RenderFrameResourceRole::WaterHistory:
                    target = water_tank_pass_.History();
                    break;
                case RenderFrameResourceRole::WaterScratch:
                    target = water_tank_pass_.Scratch();
                    break;
                case RenderFrameResourceRole::WaterOutput:
                    target = water_tank_pass_.Output();
                    break;
                case RenderFrameResourceRole::TemporalAaHistoryRead:
                    target = temporal_aa_pass_.HistoryTarget(temporal_aa_pass_.ReadIndex());
                    break;
                case RenderFrameResourceRole::TemporalAaOutput:
                    target = temporal_aa_pass_.HistoryTarget(temporal_aa_pass_.WriteIndex());
                    break;
                case RenderFrameResourceRole::SceneColor:
                    target = frame_targets_.GetTarget(RenderTargetName::SceneColor);
                    break;
                case RenderFrameResourceRole::GBuffer:
                    target = frame_targets_.GetTarget(RenderTargetName::GBuffer);
                    break;
                case RenderFrameResourceRole::DirectionalShadow:
                    target = frame_targets_.GetTarget(RenderTargetName::DirectionalShadow);
                    break;
                case RenderFrameResourceRole::SpotShadow:
                    target = frame_targets_.GetTarget(RenderTargetName::SpotShadow);
                    break;
                case RenderFrameResourceRole::PointShadow:
                    target = frame_targets_.GetTarget(RenderTargetName::PointShadow);
                    break;
                case RenderFrameResourceRole::CaptureOutput:
                    target = frame_targets_.GetTarget(RenderTargetName::CaptureOutput);
                    break;
                case RenderFrameResourceRole::ClusterDiagnostic: target=resource_resolver_->GpuClusters().DiagnosticTarget();break;
                case RenderFrameResourceRole::DebugViewOutput:
                    target = frame_targets_.GetTarget(RenderTargetName::DebugViewOutput);
                    break;
                default:
                    break;
                }
                if (import.transient_key) target = graph_executor_.ResolveTransient(import.transient_key);
                if (!frame_bindings_.AddTexture(import.handle, import.role, target, error))
                {
                    KP_LOG("RenderLog", LOG_LEVEL_ERROR, "Texture binding failed: %s", error.c_str());
                    frame_bindings_.Clear();
                    return false;
                }
                continue;
            }

            if (std::holds_alternative<GraphBufferHandle>(import.handle))
            {
                std::vector<graphics::BufferHandle> buffers;
                if(import.role>=RenderFrameResourceRole::ClusterQueueA && import.role<=RenderFrameResourceRole::ClusterMetadata)
                {const auto group=resource_resolver_->GpuClusters().Buffers(import.role);buffers.assign(group.begin(),group.end());}
                else if(import.role==RenderFrameResourceRole::WorldMetadata)buffers.push_back(world_irradiance_pass_.MetadataBuffer());
                else if(import.role==RenderFrameResourceRole::WorldLights)buffers.push_back(world_irradiance_pass_.LightBuffer());
                else if (import.role == RenderFrameResourceRole::SceneGeometry)
                {
                    for (const graphics::RayTracingGeometryDesc &geometry : scene.geometries)
                    {
                        buffers.push_back(geometry.vertex_buffer);
                        buffers.push_back(geometry.index_buffer);
                    }
                }
                else if (import.role == RenderFrameResourceRole::SceneInstances &&
                         tlas_resources.has_value())
                {
                    buffers = tlas_resources->instance_inputs;
                }
                else if (import.role == RenderFrameResourceRole::SceneScratch)
                {
                    if (blas_resources.has_value())
                    {
                        buffers.insert(buffers.end(),
                                       blas_resources->scratch_buffers.begin(),
                                       blas_resources->scratch_buffers.end());
                    }
                    if (tlas_resources.has_value())
                    {
                        buffers.insert(buffers.end(),
                                       tlas_resources->scratch_buffers.begin(),
                                       tlas_resources->scratch_buffers.end());
                    }
                }
                if (!frame_bindings_.AddBuffers(import.handle, import.role, buffers, error))
                {
                    KP_LOG("RenderLog", LOG_LEVEL_ERROR, "Buffer binding failed for role %u: %s",
                           static_cast<unsigned>(import.role), error.c_str());
                    frame_bindings_.Clear();
                    return false;
                }
                continue;
            }

            std::vector<graphics::AccelerationStructureHandle> structures;
            if (import.role == RenderFrameResourceRole::SceneBlas)
            {
                structures.assign(scene.bottom_levels.begin(), scene.bottom_levels.end());
            }
            else if (import.role == RenderFrameResourceRole::SceneTlas)
            {
                structures.push_back(
                    scene.top_level.IsValid()
                        ? scene.top_level
                        : (backend_ != nullptr
                               ? backend_->GetActiveTopLevelAccelerationStructure()
                               : graphics::AccelerationStructureHandle{}));
            }
            if (!frame_bindings_.AddAccelerationStructures(import.handle, import.role,
                                                            structures, error))
            {
                KP_LOG("RenderLog", LOG_LEVEL_ERROR, "AS binding failed: %s", error.c_str());
                frame_bindings_.Clear();
                return false;
            }
        }
        if (!frame_bindings_.Validate(plan, error))
        {
            KP_LOG("RenderLog", LOG_LEVEL_ERROR, "Frame binding coverage failed: %s", error.c_str());
            frame_bindings_.Clear();
            return false;
        }
        if (path_tracing_pass_.Active() || FindNativePassKey(FixedRenderPassId::WorldTrace))
        {
            const auto geometry_import = std::find_if(
                plan.resources.begin(), plan.resources.end(), [](const auto &import) {
                    return import.role == RenderFrameResourceRole::SceneGeometry &&
                           std::holds_alternative<GraphBufferHandle>(import.handle);
                });
            graphics::RayTracingResourceOwner *const owner =
                backend_ != nullptr ? backend_->GetRayTracingResourceOwner() : nullptr;
            const auto geometry = geometry_import != plan.resources.end()
                ? frame_bindings_.ResolveBuffers(
                      std::get<GraphBufferHandle>(geometry_import->handle))
                : std::span<const graphics::BufferHandle>{};
            if (owner == nullptr || geometry.empty())
            {
                KP_LOG("RenderLog", LOG_LEVEL_ERROR,
                       "Path tracing reference table has no declared geometry provider");
                frame_bindings_.Clear();
                return false;
            }
            const RayTracingSceneTableUpdate table_update =
                ray_tracing_scene_.EnsureReferenceTable(*owner, geometry);
            if (!table_update.succeeded || !table_update.table.IsValid())
            {
                KP_LOG("RenderLog", LOG_LEVEL_ERROR,
                       "Path tracing reference table preparation failed");
                frame_bindings_.Clear();
                return false;
            }
            profile_.ray_tracing_scene_table_records_packed = table_update.records_packed;
            profile_.ray_tracing_scene_table_records_uploaded = table_update.records_uploaded;
            profile_.cpu_ray_tracing_scene_table_pack_ms = table_update.cpu_pack_ms;
        }
        rollback.keep = true;
        return true;
    }

    std::optional<graphics::RenderTargetDesc> DeferredRenderer::DescribeFrameTransient(
        uint64_t key, const graphics::Extent2D &extent) const
    {
        if (!active_frame_plan_) return {};
        const auto &graph = *active_frame_plan_->compilation.graph;
        for (const auto &transient : graph.Transients()) if (transient.key == key)
            for (const auto &resource : graph.Resources()) if (resource.name == transient.name && resource.texture)
            {
                auto description = *resource.texture;
                if (resource.frame_extent)
                {
                    description.width = HierarchicalDepth::Dimension(extent.width, resource.frame_extent_shift);
                    description.height = HierarchicalDepth::Dimension(extent.height, resource.frame_extent_shift);
                }
                return description;
            }
        return {};
    }

    void DeferredRenderer::ConfigureFramePlans()
    {
        if (!pipeline_artifact_)
            pipeline_artifact_ = prepared_assets_->GetPipeline(selected_pipeline_);
        if (!pipeline_artifact_) { frame_plan_valid_ = false; return; }
        using Callback = PipelineRecordCallback;
        const std::map<FixedRenderPassId, Callback> callbacks{
            {FixedRenderPassId::DirectionalShadow, [this](const auto &) { return RecordDirectionalShadowPass(); }},
            {FixedRenderPassId::SpotShadow, [this](const auto &) { return RecordSpotShadowPass(); }},
            {FixedRenderPassId::PointShadow, [this](const auto &) { return RecordPointShadowPass(); }},
            {FixedRenderPassId::GBuffer, [this](const auto &) { return RecordGBufferPass(); }},
            {FixedRenderPassId::ScreenSpaceAoEstimate, [this](const auto &) { return RecordScreenSpaceAoEstimatePass(); }},
            {FixedRenderPassId::ScreenSpaceAoFilter, [this](const auto &) { return RecordScreenSpaceAoFilterPass(); }},
            {FixedRenderPassId::DeferredLighting, [this](const auto &) { return RecordLightingWithShadows(); }},
            {FixedRenderPassId::GiLighting, [this](const auto &) { return RecordLightingWithShadows(true); }},
            {FixedRenderPassId::GiIrradiance, [this](const auto &) { return RecordGiPass(true); }},
            {FixedRenderPassId::HierarchicalDepthInitialize, [this](const auto &) { return RecordHierarchicalDepthPass(true); }},
            {FixedRenderPassId::HierarchicalDepthReduce, [this](const auto &) { return RecordHierarchicalDepthPass(false); }},
            {FixedRenderPassId::TemporalIrradiance, [this](const auto &) { return RecordTemporalIrradiance(); }},
            {FixedRenderPassId::WorldTrace, [this](const auto &) { return RecordWorldGi(WorldGiStage::Trace); }},
            {FixedRenderPassId::WorldIrradiance, [this](const auto &) { return RecordWorldGi(WorldGiStage::Irradiance); }},
            {FixedRenderPassId::WorldDistance, [this](const auto &) { return RecordWorldGi(WorldGiStage::Distance); }},
            {FixedRenderPassId::WorldQuery, [this](const auto &) { return RecordWorldGi(WorldGiStage::Query); }},
            {FixedRenderPassId::AreaShadowTrace, [this](const auto &) { return RecordAreaShadow(true); }},
            {FixedRenderPassId::AreaShadowResolve, [this](const auto &) { return RecordAreaShadow(false); }},
            {FixedRenderPassId::ScreenProbePlace, [this](const auto &) { return RecordScreenProbe(ScreenProbeStage::Place); }},
            {FixedRenderPassId::ScreenProbeTrace, [this](const auto &) { return RecordScreenProbe(ScreenProbeStage::Trace); }},
            {FixedRenderPassId::ScreenProbeFilter, [this](const auto &) { return RecordScreenProbe(ScreenProbeStage::Filter); }},
            {FixedRenderPassId::ScreenProbeIntegrate, [this](const auto &) { return RecordScreenProbe(ScreenProbeStage::Integrate); }},
            {FixedRenderPassId::ScreenProbeGather, [this](const auto &) { return RecordScreenProbe(ScreenProbeStage::Gather); }},
            {FixedRenderPassId::ScreenProbeMask, [this](const auto &) { return RecordScreenProbe(ScreenProbeStage::Mask); }},
            {FixedRenderPassId::ScreenSpaceGiMasked, [this](const auto &) { return RecordScreenSpaceGiTrace(); }},
            {FixedRenderPassId::ScreenSpaceGiTrace, [this](const auto &) { return RecordScreenSpaceGiTrace(); }},
            {FixedRenderPassId::ScreenSpaceGiFilter, [this](const auto &) { return RecordScreenSpaceGiFilter(false); }},
            {FixedRenderPassId::ScreenSpaceGiResolve, [this](const auto &) { return RecordScreenSpaceGiFilter(true); }},
            {FixedRenderPassId::ScreenSpaceGiCompose, [this](const auto &) { return RecordGiPass(false, true); }},
            {FixedRenderPassId::GiCompose, [this](const auto &) { return RecordGiPass(false); }},
            {FixedRenderPassId::HeightFog, [this](const auto &) { return RecordHeightFogPass(); }},
            {FixedRenderPassId::WaterPredict, [this](const auto &) { return RecordWaterPass(FixedRenderPassId::WaterPredict); }},
            {FixedRenderPassId::WaterIntegrate, [this](const auto &) { return RecordWaterPass(FixedRenderPassId::WaterIntegrate); }},
            {FixedRenderPassId::WaterSurface, [this](const auto &) { return RecordWaterPass(FixedRenderPassId::WaterSurface); }},
            {FixedRenderPassId::WaterVolume, [this](const auto &) { return RecordWaterPass(FixedRenderPassId::WaterVolume); }},
            {FixedRenderPassId::Transparent, [this](const auto &) { return RecordTransparentPass(); }},
            {FixedRenderPassId::Particles, [this](const auto &) { return RecordParticlePass(); }},
            {FixedRenderPassId::TemporalAaResolve, [this](const auto &) { return RecordTemporalAaResolvePass(); }},
            {FixedRenderPassId::ToneMap, [this](const auto &) { return RecordToneMapPass(); }},
            {FixedRenderPassId::RayTracingToneMap, [this](const auto &) { return RecordToneMapPass(); }},
            {FixedRenderPassId::RayTracingPathTrace, [this](const auto &) { return RecordRayTracingPathTracePass(); }},
            {FixedRenderPassId::CaptureView, [this](const auto &) { return active_pending_capture_ && RecordCaptureViewPass(*active_pending_capture_, RenderTargetName::CaptureOutput); }},
            {FixedRenderPassId::DebugView, [this](const auto &) { return active_debug_view_ && RecordCaptureViewPass(*active_debug_view_, RenderTargetName::DebugViewOutput); }},
            {FixedRenderPassId::RayTracingBlasBuild, [this](const auto &context) { return ray_tracing_scene_.RecordBlasBuild(context); }},
            {FixedRenderPassId::RayTracingTlasBuild, [this](const auto &context) { return ray_tracing_scene_.RecordTlasBuild(context); }},
        };
        pass_catalog_ = CreateRenderFramePassCatalog([this, callbacks](FixedRenderPassId id, const auto &bindings, std::string &error) -> Callback {
            const auto found = callbacks.find(id);
            if (found == callbacks.end()) { error = "No native recording callback"; return {}; }
            return [this, bindings, record = found->second](const RenderGraphPassContext &parent) {
                if (std::exchange(inject_required_failure_, false)) return false;
                RenderGraphPassContext context(parent, bindings.aliases);
                struct Scope
                {
                    DeferredRenderer &renderer;
                    ~Scope() { renderer.active_pass_context_ = nullptr; renderer.active_instance_ = nullptr; }
                } scope{*this};
                active_pass_context_ = &context; active_instance_ = &bindings;
                return record(context);
            };
        });
        resource_resolver_->GpuClusters().RegisterPasses(pass_catalog_);
        const auto composed = ComposePipelineArtifact(pipeline_artifact_, pass_catalog_);
        if (!composed)
        {
            for (const auto &diagnostic : composed.diagnostics)
                KP_LOG("RenderLog", LOG_LEVEL_ERROR, "%s%s: %s", diagnostic.source.c_str(), diagnostic.pointer.c_str(), diagnostic.message.c_str());
            frame_plan_valid_ = false; return;
        }
        pipeline_artifact_ = ClusterGpuSelection::AugmentPipeline(composed.artifact);
        if(WorldIrradiancePass::Requested(*pipeline_artifact_->document) && ray_tracing_enabled_ &&
            backend_->GetCapabilities().SupportsRayTracingPipeline() && backend_->GetCapabilities().SupportsBindlessTextures() &&
            backend_->GetCapabilities().rg32f_render_targets && backend_->GetCapabilities().max_sampled_textures_per_shader_stage>=12)
            if(!world_irradiance_pass_.PrepareResources(*backend_,*prepared_assets_)) throw std::runtime_error("World irradiance programs unavailable");
        frame_plan_compile_ms_ = 0.0;
        frame_plan_valid_ = true;
        frame_plan_valid_ = GetCompiledFramePlan({}) != nullptr;
    }

    const CompiledRenderFramePlan *DeferredRenderer::GetCompiledFramePlan(
        RenderFrameConditions conditions, graphics::Extent2D requested)
    {
        const auto *target = frame_targets_.GetTarget(RenderTargetName::SceneColor);
        const graphics::Extent2D extent = requested.width && requested.height ? requested :
            graphics::Extent2D{target ? target->GetWidth() : 1, target ? target->GetHeight() : 1};
        if (compiled_frame_extent_.width != extent.width || compiled_frame_extent_.height != extent.height)
        {
            for (auto &cached : frame_plans_) cached.reset();
            active_frame_plan_ = nullptr;
            presentation_plan_ = nullptr;
            compiled_frame_extent_ = extent;
        }
        const bool gpu=resource_resolver_->GpuClusters().Ready(),compare=resource_resolver_->GpuClusters().Comparing();
        const auto diagnostic_desc = resource_resolver_->GpuClusters().DiagnosticDesc();
        if (compare && (compiled_cluster_diagnostic_extent_.width != diagnostic_desc.width ||
                        compiled_cluster_diagnostic_extent_.height != diagnostic_desc.height))
        {
            for (size_t i = kRenderFrameVariantCount * 2; i < frame_plans_.size(); ++i) frame_plans_[i].reset();
            active_frame_plan_ = presentation_plan_ = nullptr;
            compiled_cluster_diagnostic_extent_ = {diagnostic_desc.width, diagnostic_desc.height};
        }
        const size_t feature_variant = size_t(gpu) | (size_t(compare) << 1);
        auto &plan = frame_plans_[RenderFrameVariantIndex(conditions) + feature_variant * kRenderFrameVariantCount];
        if (!plan)
        {
            auto environment = CreateRenderFrameEnvironment(conditions, extent.width, extent.height);
            const uint32_t depth_levels = HierarchicalDepth::LevelCount(extent.width, extent.height);
            environment.capabilities["ssgi"] = backend_->GetCapabilities().rg32f_render_targets && backend_->GetCapabilities().max_sampled_textures_per_shader_stage >= 10 && depth_levels != 0;
            environment.capabilities["hiz_rg32f"] = backend_->GetCapabilities().rg32f_render_targets && depth_levels != 0;
            for (uint32_t level = 0; level < HierarchicalDepth::MaxLevels; ++level)
                environment.features["hiz_level_" + std::to_string(level)] = level < depth_levels;
            environment.features["cluster_gpu"]=gpu;environment.features["cluster_compare"]=compare;
            environment.providers["cluster.diagnostic"].texture=resource_resolver_->GpuClusters().DiagnosticDesc();
            environment.renderer_context_id = renderer_context_id_;
            environment.selected_root = pipeline_artifact_->document->source;
            environment.selection_provenance = pipeline_artifact_->overlay_source.empty()
                ? prepared_assets_->GetPipelineSelectionSource() : "runtime validated candidate";
            environment.capabilities["ray_tracing"] = ray_tracing_enabled_ && backend_->GetCapabilities().SupportsRayQueryShadows();
            environment.capabilities["path_tracing"] = path_tracing_pass_.Available();
            environment.capabilities["world_irradiance"]=world_irradiance_pass_.Available();
            environment.capabilities["area_shadow_reconstruction"] = AreaShadowPass::Available(backend_->GetCapabilities());
            environment.features["area_shadow"] = conditions.area_shadow_ready && conditions.ray_query_shadow;
            environment.features["world_updates"]=world_irradiance_pass_.Available()&&conditions.world_irradiance_ready;
            const auto started = std::chrono::steady_clock::now();
            plan = CompileRenderFramePlan(pipeline_artifact_, pass_catalog_, environment);
            std::string error;
            if (plan->Succeeded() && !plan->pipeline->Instantiate(error))
                plan->compilation.diagnostics.push_back({RenderGraphDiagnosticCode::InvalidDeclaration, error});
            frame_plan_compile_ms_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            for (const auto &diagnostic : plan->compilation.diagnostics)
                KP_LOG("RenderLog", LOG_LEVEL_ERROR, "Pipeline rejected: %s", diagnostic.message.c_str());
        }
        return plan->Succeeded() ? &*plan : nullptr;
    }

    const CompiledRenderGraph *DeferredRenderer::GetFramePlan(RenderFrameConditions conditions)
    {
        const auto *plan = GetCompiledFramePlan(conditions);
        return plan ? &*plan->compilation.graph : nullptr;
    }

    bool DeferredRenderer::RecordDirectionalShadowPass()
    {
        if (active_frame_context_ == nullptr)
            return false;
        if (shadow_pass_.DirectionalFrame().has_value() &&
            !shadow_pass_.PrepareDirectionalPipeline(*backend_, *prepared_assets_))
            return false;
        ShadowPassDrawCounts counts{};
        const bool succeeded = shadow_pass_.RecordDirectional(
            active_pass_context_->GetRecorder(), ResolveFrameTexture(RenderFrameResourceRole::DirectionalShadow,
                                           RenderGraphAccess::Write),
            *active_frame_context_, *resource_resolver_, *material_system_,
            scene_draw_recorder_, counts);
        AddProfileDraws(counts.draw_calls, counts.sections);
        return succeeded;
    }

    bool DeferredRenderer::RecordSpotShadowPass()
    {
        if (active_frame_context_ == nullptr)
            return false;
        if (shadow_pass_.SpotFrame().has_value() &&
            !shadow_pass_.PrepareDirectionalPipeline(*backend_, *prepared_assets_))
            return false;
        ShadowPassDrawCounts counts{};
        const bool succeeded = shadow_pass_.RecordSpot(
            active_pass_context_->GetRecorder(), ResolveFrameTexture(RenderFrameResourceRole::SpotShadow,
                                           RenderGraphAccess::Write),
            *active_frame_context_, *resource_resolver_, *material_system_,
            scene_draw_recorder_, counts);
        AddProfileDraws(counts.draw_calls, counts.sections);
        return succeeded;
    }

    bool DeferredRenderer::RecordPointShadowPass()
    {
        if (active_frame_context_ == nullptr)
            return false;
        if (shadow_pass_.PointFrame().has_value() &&
            !shadow_pass_.PrepareDirectionalPipeline(*backend_, *prepared_assets_))
            return false;
        ShadowPassDrawCounts counts{};
        const bool succeeded = shadow_pass_.RecordPoint(
            active_pass_context_->GetRecorder(), ResolveFrameTexture(RenderFrameResourceRole::PointShadow,
                                           RenderGraphAccess::Write),
            *active_frame_context_, *resource_resolver_, scene_draw_recorder_, counts);
        AddProfileDraws(counts.draw_calls, counts.sections);
        return succeeded;
    }
    bool DeferredRenderer::RecordGBufferPass()
    {
        if (active_frame_context_ == nullptr || active_pass_context_ == nullptr)
            return false;
        const auto policy = static_cast<OpaqueDrawPolicy>(
            std::get<int64_t>(active_instance_->parameters.at("draw_policy")));
        const DeferredLightingRecordResult result = deferred_lighting_pass_.RecordGBuffer(
            *active_frame_context_, scene_camera_,
            previous_submitted_camera_.value_or(scene_camera_.GetCameraData()),
            previous_submitted_camera_.has_value() &&
                previous_submitted_extent_.width == active_frame_context_->GetRenderExtent().width &&
                previous_submitted_extent_.height == active_frame_context_->GetRenderExtent().height &&
                !IsRasterCameraCut(*previous_submitted_camera_, scene_camera_.GetCameraData()),
            current_temporal_jitter_, previous_temporal_jitter_,
            scene_draw_recorder_,
            *material_system_, *resource_resolver_, active_pass_context_->GetRecorder(),
            ResolveFrameTexture(RenderFrameResourceRole::GBuffer,
                                RenderGraphAccess::Write),
            std::get<bool>(active_instance_->parameters.at("instancing")), policy);
        const auto &counts = scene_draw_recorder_.GetProfileCounters();
        active_pass_context_->RecordMetric("instance_batches", static_cast<double>(counts.instance_batches));
        active_pass_context_->RecordMetric("instanced_objects", static_cast<double>(counts.instanced_objects));
        active_pass_context_->RecordMetric("scalar_draws", static_cast<double>(counts.scalar_draws));
        active_pass_context_->RecordMetric("instance_upload_bytes", static_cast<double>(counts.instance_upload_bytes));
        active_pass_context_->RecordMetric("instance_allocation_fallbacks", static_cast<double>(counts.instance_allocation_fallbacks));
        active_pass_context_->RecordMetric("instance_abi_unavailable", static_cast<double>(counts.instance_abi_unavailable));
        for (size_t i = 0; i < kSceneBatchBreakMetricIds.size(); ++i)
            active_pass_context_->RecordMetric(kSceneBatchBreakMetricIds[i],
                                               static_cast<double>(counts.batch_breaks[i]));
        AddProfileDraws(result.draw_calls, result.sections);
        triangle_count_ += result.triangles;
        return result.succeeded;
    }

    bool DeferredRenderer::RecordScreenSpaceAoEstimatePass()
    {
        if (!active_frame_context_ || !active_pass_context_ || backend_ == nullptr ||
            prepared_assets_ == nullptr)
            return false;
        RenderTarget *const gbuffer = active_pass_context_->ResolveTexture(
            RenderFrameResourceRole::GBuffer);
        RenderTarget *const output = active_pass_context_->ResolveTexture(
            RenderFrameResourceRole::ScreenSpaceAoRaw, RenderGraphAccess::Write);
        if (gbuffer == nullptr || output == nullptr ||
            !fullscreen_pass_resources_.Initialize(*backend_) ||
            !screen_space_ao_pass_.PrepareResources(*backend_, *prepared_assets_))
            return false;
        const bool recorded = screen_space_ao_pass_.RecordEstimate(
            *active_frame_context_, scene_camera_, *gbuffer, fullscreen_pass_resources_,
            active_pass_context_->GetRecorder());
        if (recorded)
            AddProfileDraws(1, 1);
        return recorded;
    }

    void DeferredRenderer::CaptureShaderLab(ShaderLab &lab) const
    {
        if (active_frame_plan_ && active_frame_plan_->pipeline)
            lab.Capture(*backend_, *active_frame_plan_->pipeline, frame_bindings_, graph_executor_);
    }

    bool DeferredRenderer::RecordScreenSpaceAoFilterPass()
    {
        if (!active_frame_context_ || !active_pass_context_ || backend_ == nullptr ||
            prepared_assets_ == nullptr)
            return false;
        RenderTarget *const gbuffer = active_pass_context_->ResolveTexture(
            RenderFrameResourceRole::GBuffer);
        RenderTarget *const raw = active_pass_context_->ResolveTexture(
            RenderFrameResourceRole::ScreenSpaceAoRaw);
        RenderTarget *const output = active_pass_context_->ResolveTexture(
            RenderFrameResourceRole::ScreenSpaceAoFiltered, RenderGraphAccess::Write);
        if (gbuffer == nullptr || raw == nullptr || output == nullptr ||
            !fullscreen_pass_resources_.Initialize(*backend_) ||
            !screen_space_ao_pass_.PrepareResources(*backend_, *prepared_assets_))
            return false;
        const bool recorded = screen_space_ao_pass_.RecordFilter(
            *active_frame_context_, *gbuffer, *raw, fullscreen_pass_resources_,
            active_pass_context_->GetRecorder());
        if (recorded)
            AddProfileDraws(1, 1);
        return recorded;
    }

    bool DeferredRenderer::RecordDeferredLightingPass(bool gi_inputs)
    {
        if (!active_frame_context_ || !active_pass_context_ ||
            backend_ == nullptr)
            return false;
        RenderTarget *const hdr_target = ResolveFrameTexture(
            gi_inputs ? RenderFrameResourceRole::GiLighting : RenderFrameResourceRole::SceneHdr, RenderGraphAccess::Write);
        RenderTarget *const gbuffer_target = ResolveFrameTexture(RenderFrameResourceRole::GBuffer);
        const bool screen_space_ao_enabled = active_instance_ && active_instance_->inputs.contains("ao");
        RenderTarget *const screen_space_ao = screen_space_ao_enabled
            ? ResolveFrameTexture(RenderFrameResourceRole::ScreenSpaceAoFiltered)
            : gbuffer_target;
        RenderTarget *const directional_target = ResolveFrameTexture(
            RenderFrameResourceRole::DirectionalShadow);
        RenderTarget *const spot_target = ResolveFrameTexture(RenderFrameResourceRole::SpotShadow);
        RenderTarget *const point_target = ResolveFrameTexture(RenderFrameResourceRole::PointShadow);
        if (!hdr_target || !gbuffer_target || !screen_space_ao || !directional_target ||
            !spot_target || !point_target)
            return false;
        if (!PrepareDeferredLightingPassResources() || (gi_inputs &&
            !deferred_lighting_pass_.PrepareGiResources(*backend_, *prepared_assets_, active_instance_ && active_instance_->inputs.contains("tlas"),
                active_instance_ && active_instance_->inputs.contains("area_shadow")))) return false;

        graphics::AccelerationStructureHandle scene_tlas{};
        const bool ray_query_requested =
            active_instance_ && active_instance_->inputs.contains("tlas");
        if (ray_query_requested)
        {
            const auto handles = active_pass_context_->ResolveAccelerationStructures(
                RenderFrameResourceRole::SceneTlas, RenderGraphAccess::Read);
            if (handles.size() == 1)
                scene_tlas = handles.front();
        }
        const auto many_lights = gi_inputs ? ManyLightsMode::Exact :
            static_cast<ManyLightsMode>(std::get<int64_t>(active_instance_->parameters.at("many_lights")));
        if (many_lights != ManyLightsMode::Exact)
            deferred_lighting_pass_.PrepareManyLightsResources(*backend_, *prepared_assets_,
                ray_query_requested && scene_tlas.IsValid() && deferred_lighting_pass_.HasRayQueryPipeline());
        const DeferredLightingFrameInputs inputs{
            deferred_lighting_pass_.FrameLighting(), environment_bindings_owner_.Active(),
            *gbuffer_target,
            screen_space_ao_enabled
                ? screen_space_ao->GetColorAttachmentTexture(0)
                : gbuffer_target->GetColorAttachmentTexture(2),
            screen_space_ao_enabled, current_temporal_jitter_, *hdr_target,
            *directional_target, *spot_target, *point_target,
            shadow_pass_.DirectionalFrame() ? &*shadow_pass_.DirectionalFrame() : nullptr,
            shadow_pass_.SpotFrame() ? &*shadow_pass_.SpotFrame() : nullptr,
            shadow_pass_.PointFrame() ? &*shadow_pass_.PointFrame() : nullptr,
            shadow_pass_.PointRecorded(), shadow_pass_.DirectionalSampler(),
            shadow_pass_.SpotSampler(), shadow_pass_.PointSampler(), scene_tlas,
            ray_query_requested,
            {std::get<bool>(active_instance_->parameters.at("clustered_lighting")),
             static_cast<uint32_t>(std::get<int64_t>(active_instance_->parameters.at("cluster_tile_size"))),
             static_cast<uint32_t>(std::get<int64_t>(active_instance_->parameters.at("cluster_depth_slices"))),
             static_cast<uint32_t>(std::get<int64_t>(active_instance_->parameters.at("cluster_max_lights"))),
             static_cast<uint32_t>(std::get<int64_t>(active_instance_->parameters.at("cluster_index_budget")))} , gi_inputs,
             gi_inputs && active_instance_->inputs.contains("area_shadow") ? ResolveFrameTexture(RenderFrameResourceRole::AreaShadowHistoryWrite) : nullptr,
             many_lights, profile_.temporal_aa_effective};
        const DeferredLightingRecordResult result = deferred_lighting_pass_.RecordLighting(
            *active_frame_context_, scene_camera_, inputs,
            fullscreen_pass_resources_, active_pass_context_->GetRecorder());
        active_pass_context_->RecordMetric("area_lights", result.area_lights);
        active_pass_context_->RecordMetric("area_shadow_samples", result.area_shadow_samples);
        active_pass_context_->RecordMetric("clustered_lighting", result.clustered);
        active_pass_context_->RecordMetric("admitted_lights", result.admitted_lights);
        active_pass_context_->RecordMetric("light_admission_omitted", static_cast<double>(active_lights_->size() - result.admitted_lights));
        active_pass_context_->RecordMetric("cluster_count", result.cluster_count);
        active_pass_context_->RecordMetric("cluster_overflow", result.overflowed_clusters);
        if (!gi_inputs)
        {
            const bool sampling = result.succeeded && result.many_lights == ManyLightsMode::Sample;
            active_pass_context_->RecordMetric("many_lights_requested", static_cast<uint32_t>(many_lights));
            active_pass_context_->RecordMetric("many_lights_active", sampling);
            active_pass_context_->RecordMetric("many_lights_dense_clusters", result.dense_clusters);
            active_pass_context_->RecordMetric("many_lights_slice_clusters", result.slice_clusters);
            active_pass_context_->RecordMetric("many_lights_fallback", static_cast<uint32_t>(result.many_lights_fallback));
            active_pass_context_->RecordMetric("many_lights_candidates", sampling ? 16 : 0);
            active_pass_context_->RecordMetric("many_lights_samples", sampling ? 2 : 0);
            active_pass_context_->RecordMetric("many_lights_diagnostic", result.many_lights == ManyLightsMode::Diagnostic);
        }
        active_pass_context_->RecordMetric("cluster_max_list", result.max_list);
        active_pass_context_->RecordMetric("cluster_mean_list", result.mean_list);
        active_pass_context_->RecordMetric("cluster_p95_list", result.p95_list);
        active_pass_context_->RecordMetric("cluster_assignment_reused", result.assignment_reused);
        active_pass_context_->RecordMetric("cluster_storage_fallback", result.storage_fallback);
        active_pass_context_->RecordMetric("cluster_storage_bytes", static_cast<double>(result.storage_bytes));
        active_pass_context_->RecordMetric("cluster_assignment_cpu_ms", result.assignment_cpu_ms);
        active_pass_context_->RecordMetric("cluster_upload_cpu_ms", result.upload_cpu_ms);
        active_pass_context_->RecordMetric("area_shadow_reconstructed", result.area_shadow_reconstructed);
        profile_.ray_query_shadows_active = result.ray_query_shadows_active;
        AddProfileDraws(result.draw_calls, result.sections);
        return result.succeeded;
    }

    bool DeferredRenderer::RecordHierarchicalDepthPass(bool initialize)
    {
        if (!active_frame_context_ || !active_pass_context_ || !active_instance_ || !backend_ || !prepared_assets_) return false;
        const auto *source = active_pass_context_->ResolveTexture(std::get<GraphTextureHandle>(active_instance_->inputs.at("source")));
        const auto *output = active_pass_context_->ResolveTexture(std::get<GraphTextureHandle>(active_instance_->outputs.at("interval")), RenderGraphAccess::Write);
        if (!source || !output || !fullscreen_pass_resources_.Initialize(*backend_) ||
            !hierarchical_depth_pass_.PrepareResources(*backend_, *prepared_assets_)) return false;
        const bool recorded = hierarchical_depth_pass_.Record(*active_frame_context_, scene_camera_, *source, *output,
            fullscreen_pass_resources_, active_pass_context_->GetRecorder(), initialize);
        if (recorded) AddProfileDraws(1, 1);
        return recorded;
    }

    bool DeferredRenderer::RecordAreaShadow(bool trace)
    {
        if (!active_frame_context_ || !active_pass_context_ || !active_instance_) return false;
        const auto texture = [&](const char *name) {
            return active_pass_context_->ResolveTexture(std::get<GraphTextureHandle>(active_instance_->inputs.at(name)));
        };
        const auto *gbuffer = texture("gbuffer"), *depth = texture("depth");
        if (!gbuffer || !depth || !fullscreen_pass_resources_.Initialize(*backend_)) return false;
        graphics::AccelerationStructureHandle tlas{};
        if (trace)
        {
            const auto handles = active_pass_context_->ResolveAccelerationStructures(RenderFrameResourceRole::SceneTlas, RenderGraphAccess::Read);
            if (handles.size() != 1) return false;
            tlas = handles.front();
            area_shadow_pass_.SetReference(std::get<bool>(active_instance_->parameters.at("reference")));
            const auto &state = area_shadow_pass_.State();
            active_pass_context_->RecordMetric("area_trace_samples", area_shadow_pass_.TraceSamples());
            active_pass_context_->RecordMetric("area_history_valid", state.Valid() ? 1 : 0);
            active_pass_context_->RecordMetric("area_history_resets", static_cast<double>(state.ResetCount()));
            active_pass_context_->RecordMetric("area_history_phase", state.Phase() % 16);
            active_pass_context_->RecordMetric("area_payload", static_cast<double>(AreaShadowPass::PayloadBytes(gbuffer->GetWidth(), gbuffer->GetHeight())));
        }
        const bool recorded = area_shadow_pass_.Record(trace, *active_frame_context_, scene_camera_,
            previous_submitted_camera_.value_or(scene_camera_.GetCameraData()), current_temporal_jitter_, previous_temporal_jitter_,
            {*gbuffer, *depth, tlas}, fullscreen_pass_resources_, active_pass_context_->GetRecorder());
        if (recorded) AddProfileDraws(1, 1);
        return recorded;
    }

    bool DeferredRenderer::RecordWorldGi(WorldGiStage stage)
    {
        if(!active_frame_context_||!active_pass_context_||!fullscreen_pass_resources_.Initialize(*backend_))return false;
        if(stage==WorldGiStage::Trace&&!environment_bindings_owner_.EnsureFallback(*resource_resolver_))return false;
        auto &state=world_irradiance_pass_.State();
        if(stage==WorldGiStage::Trace)
        {
            auto metric=[&](const char *name,double value){active_pass_context_->RecordMetric(name,value);};
            metric("world_updates",state.Updates());
            metric("world_shadow_ray_cap",state.Updates()*state.Settings().rays);metric("world_initialized",state.Initialized());
            metric("world_frame",state.Frame());metric("world_reset_count",static_cast<double>(state.Resets()));metric("world_admitted_lights",static_cast<double>(ray_tracing_scene_.View().path_lights.size()));
            const auto authored=std::count_if(active_lights_->begin(),active_lights_->end(),[](const auto &l){return l.desc.enabled;});
            metric("world_omitted_lights",std::max(0.,double(authored)-double(ray_tracing_scene_.View().path_lights.size())));metric("world_fallback_reason",0);
            metric("world_oldest_age",state.OldestAge());metric("world_dirty",WorldIrradianceCache::Count-state.Initialized());
            const auto memory=world_irradiance_pass_.TextureMemory();
            metric("world_texture_payload",static_cast<double>(memory.payload_bytes));
            metric("world_texture_allocation_available",memory.allocation_bytes.has_value()?1:0);
            metric("world_texture_allocation",static_cast<double>(memory.allocation_bytes.value_or(0)));
            const auto extent=active_frame_context_->GetRenderExtent();
            metric("world_payload",static_cast<double>(WorldIrradianceCache::AtlasBytes+WorldIrradianceCache::ScratchBytes+WorldIrradianceCache::Count*sizeof(WorldProbeRecord)+uint64_t((extent.width+1)/2)*((extent.height+1)/2)*8+
                std::max(size_t{1},ray_tracing_scene_.View().path_lights.size())*sizeof(ray_tracing::path_trace_scene_data::PathTracingLightGpuData)));
        }
        const bool ok=world_irradiance_pass_.Record(stage,*backend_,*active_frame_context_,scene_camera_,current_temporal_jitter_,
            ray_tracing_scene_.View(),environment_bindings_owner_.Active(),*active_pass_context_,fullscreen_pass_resources_);
        if(stage==WorldGiStage::Trace)
        {
            active_pass_context_->RecordMetric("world_active",ok&&state.Updates()?1:0);
            active_pass_context_->RecordMetric("world_primary_rays",ok?state.Updates()*state.Settings().rays:0);
        }
        if(ok&&stage!=WorldGiStage::Trace)AddProfileDraws(1,1);
        return ok;
    }

    bool DeferredRenderer::RecordScreenProbe(ScreenProbeStage stage)
    {
        if (!active_frame_context_ || !active_pass_context_ || !active_instance_) return false;
        const auto texture = [this](const char *name) -> const RenderTarget * {
            const auto found = active_instance_->inputs.find(name);
            return found == active_instance_->inputs.end() ? nullptr : active_pass_context_->ResolveTexture(std::get<GraphTextureHandle>(found->second));
        };
        ScreenProbeInputs inputs{texture("gbuffer"), texture("lighting"),
            {texture("depth0"), texture("depth2"), texture("depth4"), texture("depth6")},
            texture("anchors"), texture("radiance"), texture("filtered"), texture("coefficients"), texture("raw"),
            active_pass_context_->ResolveTexture(std::get<GraphTextureHandle>(active_instance_->outputs.at("result")), RenderGraphAccess::Write)};
        inputs.world=texture("world");
        const auto integer = [this](const char *name) { return static_cast<uint32_t>(std::get<int64_t>(active_instance_->parameters.at(name))); };
        ScreenSpaceGiSettings settings{integer("rays"), integer("steps"), float(std::get<double>(active_instance_->parameters.at("trace_distance"))), integer("traversal") != 0, integer("requested_mode") >= 2};
        settings.phase = temporal_irradiance_pass_.State().Phase();
        const auto *frame = frame_targets_.GetTarget(RenderTargetName::SceneColor);
        if (!frame) return false;
        const ScreenProbeLayout layout{frame->GetWidth(), frame->GetHeight()};
        active_pass_context_->RecordMetric("probe_payload", static_cast<double>(layout.PayloadBytes()));
        active_pass_context_->RecordMetric("probe_ray_capacity", static_cast<double>(layout.RayCapacity(settings.rays)));
        const bool recorded = screen_probe_gather_pass_.Record(stage, *active_frame_context_, scene_camera_, current_temporal_jitter_,
            inputs, settings, fullscreen_pass_resources_, active_pass_context_->GetRecorder());
        if (recorded) AddProfileDraws(1, 1);
        return recorded;
    }

    bool DeferredRenderer::RecordTemporalIrradiance()
    {
        if (!active_frame_context_ || !active_pass_context_ || !active_instance_ || !backend_) return false;
        const auto texture = [this](const char *name) { return active_pass_context_->ResolveTexture(std::get<GraphTextureHandle>(active_instance_->inputs.at(name))); };
        const auto *gbuffer = texture("gbuffer"), *depth = texture("depth0"), *raw = texture("raw"), *history = texture("history");
        if (!gbuffer || !depth || !raw || !history) return false;
        const auto &state = temporal_irradiance_pass_.State();
        active_pass_context_->RecordMetric("history_valid", state.Valid() ? 1 : 0);
        active_pass_context_->RecordMetric("history_phase", state.Phase());
        active_pass_context_->RecordMetric("history_reset", static_cast<uint32_t>(state.ResetReason()));
        active_pass_context_->RecordMetric("history_reset_count", static_cast<double>(state.ResetCount()));
        active_pass_context_->RecordMetric("history_submitted_frames", static_cast<double>(state.SubmittedFrames()));
        active_pass_context_->RecordMetric("history_geometry_reactive_frames", state.GeometryReactiveFrames());
        active_pass_context_->RecordMetric("history_payload", static_cast<double>(temporal_irradiance_pass_.HistoryPayloadBytes()));
        const auto filtered = active_instance_->inputs.find("filtered_history");
        const auto *feedback = filtered != active_instance_->inputs.end() && std::get<int64_t>(active_instance_->parameters.at("requested_mode")) >= 2
            ? texture("filtered_history") : nullptr;
        const bool recorded = temporal_irradiance_pass_.Record(*active_frame_context_, scene_camera_,
            previous_submitted_camera_.value_or(scene_camera_.GetCameraData()), current_temporal_jitter_, previous_temporal_jitter_,
            {*gbuffer, *depth, *raw, *history, feedback}, fullscreen_pass_resources_, active_pass_context_->GetRecorder());
        if (recorded) AddProfileDraws(1, 1);
        return recorded;
    }

    bool DeferredRenderer::RecordScreenSpaceGiTrace()
    {
        if (!active_frame_context_ || !active_pass_context_ || !active_instance_ || !backend_ || !prepared_assets_) return false;
        const auto texture = [this](const char *name, RenderGraphAccess access = RenderGraphAccess::Read) {
            return active_pass_context_->ResolveTexture(std::get<GraphTextureHandle>(active_instance_->inputs.at(name)), access);
        };
        const auto *gbuffer = texture("gbuffer"), *lighting = texture("lighting");
        const auto *output = active_pass_context_->ResolveTexture(std::get<GraphTextureHandle>(active_instance_->outputs.at("raw")), RenderGraphAccess::Write);
        const auto integer = [this](const char *name) { return static_cast<uint32_t>(std::get<int64_t>(active_instance_->parameters.at(name))); };
        ScreenSpaceGiSettings settings{integer("rays"), integer("steps"), float(std::get<double>(active_instance_->parameters.at("trace_distance"))), integer("traversal") != 0, integer("requested_mode") == 1 || (integer("requested_mode") >= 2 && FindNativePassKey(FixedRenderPassId::ScreenProbeGather))};
        settings.phase = FindNativePassKey(FixedRenderPassId::TemporalIrradiance) ? temporal_irradiance_pass_.State().Phase() : 0;
        if (!gbuffer || !lighting || !output || !fullscreen_pass_resources_.Initialize(*backend_) || !screen_space_gi_pass_.PrepareResources(*backend_, *prepared_assets_, active_instance_->inputs.contains("acceptance"),active_instance_->inputs.contains("world"))) return false;
        active_pass_context_->RecordMetric("ssgi_rays", settings.rays); active_pass_context_->RecordMetric("ssgi_steps", settings.steps);
        active_pass_context_->RecordMetric("ssgi_traversal", settings.reference_traversal ? 1 : 0);
        const bool recorded = screen_space_gi_pass_.RecordTrace(*active_frame_context_, scene_camera_, current_temporal_jitter_,
            {*gbuffer, *lighting, *output, {texture("depth0"), texture("depth2"), texture("depth4"), texture("depth6")},
                active_instance_->inputs.contains("acceptance") ? texture("acceptance") : nullptr,active_instance_->inputs.contains("world") ? texture("world") : nullptr},
            settings, fullscreen_pass_resources_, active_pass_context_->GetRecorder());
        if (recorded) AddProfileDraws(1, 1);
        return recorded;
    }

    bool DeferredRenderer::RecordScreenSpaceGiFilter(bool resolve)
    {
        if (!active_frame_context_ || !active_pass_context_ || !active_instance_ || !backend_ || !prepared_assets_) return false;
        const auto texture = [this](const char *name) { return active_pass_context_->ResolveTexture(std::get<GraphTextureHandle>(active_instance_->inputs.at(name))); };
        const auto *gbuffer = texture("gbuffer"), *depth = texture("depth0"), *raw = texture("raw"), *source = texture("source");
        const auto *output = active_pass_context_->ResolveTexture(std::get<GraphTextureHandle>(active_instance_->outputs.at(resolve ? "irradiance" : "filtered")), RenderGraphAccess::Write);
        if (!gbuffer || !depth || !raw || !source || !output || !fullscreen_pass_resources_.Initialize(*backend_) || !screen_space_gi_pass_.PrepareResources(*backend_, *prepared_assets_)) return false;
        const uint32_t mode = resolve ? 2 : static_cast<uint32_t>(std::get<int64_t>(active_instance_->parameters.at("axis")));
        const bool recorded = screen_space_gi_pass_.RecordFilter(*active_frame_context_, scene_camera_, current_temporal_jitter_,
            {*gbuffer, *depth, *raw, *source, *output}, mode, fullscreen_pass_resources_, active_pass_context_->GetRecorder());
        if (recorded) AddProfileDraws(1, 1);
        return recorded;
    }

    bool DeferredRenderer::RecordGiPass(bool write_constant, bool ssgi)
    {
        if (!active_frame_context_ || !active_pass_context_ || !active_instance_ || !backend_ || !prepared_assets_) return false;
        const auto *gbuffer = ResolveFrameTexture(RenderFrameResourceRole::GBuffer);
        const auto *lighting = write_constant ? gbuffer : ResolveFrameTexture(RenderFrameResourceRole::GiLighting);
        const auto *irradiance = write_constant ? gbuffer : ResolveFrameTexture(RenderFrameResourceRole::GiIrradiance);
        if (!gbuffer || !lighting || !irradiance || !fullscreen_pass_resources_.Initialize(*backend_) ||
            !gi_compose_pass_.PrepareResources(*backend_, *prepared_assets_)) return false;
        Vector4f constant{};
        bool estimator_enabled = true;
        if (write_constant)
        {
            const auto value = [this](const char *name) { return static_cast<float>(std::get<double>(active_instance_->parameters.at(name))); };
            constant = {value("irradiance_r"), value("irradiance_g"), value("irradiance_b"), value("confidence")};
        }
        else
        {
            const uint32_t requested = static_cast<uint32_t>(std::get<int64_t>(active_instance_->parameters.at("requested_mode")));
            const GiInputSettings settings{static_cast<RealtimeGiMode>(requested),
                static_cast<uint32_t>(std::get<int64_t>(active_instance_->parameters.at("rays"))),
                static_cast<uint32_t>(std::get<int64_t>(active_instance_->parameters.at("steps"))),
                static_cast<uint32_t>(std::get<int64_t>(active_instance_->parameters.at("history_samples"))),
                static_cast<float>(std::get<double>(active_instance_->parameters.at("trace_distance")))};
            active_pass_context_->RecordMetric("gi_requested_mode", requested);
            active_pass_context_->RecordMetric("gi_effective_mode", static_cast<uint32_t>(ResolveGiMode(settings, ssgi, FindNativePassKey(FixedRenderPassId::ScreenProbeGather).has_value(),FindNativePassKey(FixedRenderPassId::WorldQuery).has_value())));
            active_pass_context_->RecordMetric("gi_fallback_reason", settings.requested==RealtimeGiMode::WorldIrradiance&&!FindNativePassKey(FixedRenderPassId::WorldQuery)?(world_irradiance_pass_.Available()?3:2):
                requested && ResolveGiMode(settings, ssgi, FindNativePassKey(FixedRenderPassId::ScreenProbeGather).has_value(),FindNativePassKey(FixedRenderPassId::WorldQuery).has_value()) == RealtimeGiMode::Off ? 1 : 0);
            if (!ssgi) active_pass_context_->RecordMetric("gi_unknown_coverage", 1);
            estimator_enabled = !ssgi || ResolveGiMode(settings, true, FindNativePassKey(FixedRenderPassId::ScreenProbeGather).has_value()) != RealtimeGiMode::Off;
            active_pass_context_->RecordMetric("gi_reset_reason", 0);
        }
        const bool recorded = gi_compose_pass_.Record(*active_frame_context_, *lighting, *irradiance, *gbuffer,
            fullscreen_pass_resources_, active_pass_context_->GetRecorder(), constant, write_constant, estimator_enabled);
        if (recorded) AddProfileDraws(1, 1);
        return recorded;
    }

    bool DeferredRenderer::RecordTransparentPass()
    {
        if (!active_frame_context_ || !active_pass_context_) return false;
        const auto *gbuffer = ResolveFrameTexture(RenderFrameResourceRole::GBuffer);
        if (!gbuffer) return false;
        const auto result = transparent_pass_.Record(*active_frame_context_, scene_camera_, current_temporal_jitter_,
            *gbuffer, fullscreen_pass_resources_, scene_draw_recorder_, *material_system_,
            *resource_resolver_, active_pass_context_->GetRecorder());
        active_pass_context_->RecordMetric("transparent_draws", static_cast<double>(result.draw_calls));
        AddProfileDraws(result.draw_calls, result.sections);
        return result.succeeded;
    }

    bool DeferredRenderer::RecordParticlePass()
    {
        if (!active_frame_context_ || !active_pass_context_) return false;
        const auto *gbuffer = ResolveFrameTexture(RenderFrameResourceRole::GBuffer);
        if (!gbuffer) return false;
        const auto result = particle_pass_.Record(*active_frame_context_, scene_camera_, current_temporal_jitter_,
            active_particles_, *gbuffer, fullscreen_pass_resources_, active_pass_context_->GetRecorder());
        if (!result.succeeded) return false;
        active_pass_context_->RecordMetric("particle_instances", result.instances);
        active_pass_context_->RecordMetric("particle_draws", result.draw_calls);
        uint64_t live = 0;
        const ParticlePacket *candle = nullptr;
        for (const auto &packet : active_particles_)
        {
            live += packet->samples.size();
            if (!candle && packet->candle_flame && packet->samples.size() >= 2)
                candle = packet.get();
        }
        if (candle)
        {
            // First eligible candle in handle order. Oldest-first samples put the 85% tip near the front.
            const auto &samples = candle->samples;
            const auto &base = samples.back();
            const auto tip = samples[(samples.size() - 1) * 15 / 100].center - base.center;
            active_pass_context_->RecordMetric("candle_tick", static_cast<double>(candle->tick));
            active_pass_context_->RecordMetric("candle_sequence", static_cast<double>(candle->sequence));
            active_pass_context_->RecordMetric("candle_tip_dx", tip.x_);
            active_pass_context_->RecordMetric("candle_tip_dy", tip.y_);
            active_pass_context_->RecordMetric("candle_tip_dz", tip.z_);
            active_pass_context_->RecordMetric("candle_size", base.half_size);
            active_pass_context_->RecordMetric("candle_brightness", base.linear_rgb.x_);
        }
        active_pass_context_->RecordMetric("particle_live", static_cast<double>(live));
        active_pass_context_->RecordMetric("particle_bytes", static_cast<double>(result.upload_bytes));
        if (active_particles_.size() == 1)
        {
            const auto &packet = *active_particles_.front();
            active_pass_context_->RecordMetric("particle_tick", static_cast<double>(packet.tick));
            active_pass_context_->RecordMetric("particle_sequence", static_cast<double>(packet.sequence));
        }
        AddProfileDraws(result.draw_calls, result.draw_calls);
        return true;
    }

    bool DeferredRenderer::RecordWaterPass(FixedRenderPassId stage)
    {
        if (!active_frame_context_ || !active_pass_context_ || !active_instance_) return false;
        const auto *state = active_pass_context_->ResolveTexture(
            std::get<GraphTextureHandle>(active_instance_->inputs.at("state")));
        if (!state) return false;
        auto &recorder = active_pass_context_->GetRecorder();
        bool recorded = false;
        if (stage == FixedRenderPassId::WaterSurface || stage == FixedRenderPassId::WaterVolume)
        {
            const auto *color = active_pass_context_->ResolveTexture(
                std::get<GraphTextureHandle>(active_instance_->outputs.at("color")), RenderGraphAccess::Write);
            std::optional<WaterSceneInputs> scene;
            if (stage == FixedRenderPassId::WaterVolume)
            {
                const auto *hdr = ResolveFrameTexture(RenderFrameResourceRole::SceneHdr);
                const auto *gbuffer = ResolveFrameTexture(RenderFrameResourceRole::GBuffer);
                if (!hdr || !gbuffer) return false;
                scene.emplace(WaterSceneInputs{*hdr, *gbuffer});
            }
            recorded = color && water_tank_pass_.RecordSurface(*active_frame_context_, *state,
                fullscreen_pass_resources_, recorder, *color, scene_camera_, scene ? &*scene : nullptr);
        }
        else
        {
            const bool predict = stage == FixedRenderPassId::WaterPredict;
            const auto freeze = predict ? static_cast<uint32_t>(
                std::get<int64_t>(active_instance_->parameters.at("freeze_frame"))) : 0U;
            recorded = water_tank_pass_.RecordStep(*active_frame_context_, *state,
                fullscreen_pass_resources_, recorder, !predict, freeze);
            if (recorded && predict)
            {
                const double cells = static_cast<double>(state->GetWidth()) * state->GetHeight();
                active_pass_context_->RecordMetric("water_grid_cells", cells);
                active_pass_context_->RecordMetric("water_history_valid", water_tank_pass_.HistoryValid() ? 1 : 0);
                active_pass_context_->RecordMetric("water_payload", cells * 3 * 8);
                active_pass_context_->RecordMetric("water_phase_ms", water_tank_pass_.PendingTimeSeconds() * 1000.0);
            }
        }
        if (recorded) AddProfileDraws(1, 1);
        return recorded;
    }

    bool DeferredRenderer::RecordHeightFogPass()
    {
        const auto *gbuffer = ResolveFrameTexture(RenderFrameResourceRole::GBuffer);
        if (!active_frame_context_ || !active_pass_context_ || !gbuffer)
            return false;
        const bool recorded = height_fog_pass_.Record(
            *active_frame_context_, scene_camera_, current_temporal_jitter_, height_fog_settings_,
            *gbuffer, fullscreen_pass_resources_, active_pass_context_->GetRecorder());
        if (recorded)
            AddProfileDraws(1, 1);
        return recorded;
    }

    bool DeferredRenderer::RecordTemporalAaResolvePass()
    {
        if (active_frame_context_ == nullptr || active_pass_context_ == nullptr ||
            backend_ == nullptr)
            return false;
        RenderTarget *const hdr_target = ResolveFrameTexture(RenderFrameResourceRole::SceneHdr);
        RenderTarget *const gbuffer_target = ResolveFrameTexture(RenderFrameResourceRole::GBuffer);
        RenderTarget *const output = ResolveFrameTexture(
            RenderFrameResourceRole::TemporalAaOutput, RenderGraphAccess::Write);
        if (hdr_target == nullptr || gbuffer_target == nullptr || output == nullptr ||
            ResolveFrameTexture(RenderFrameResourceRole::TemporalAaHistoryRead) == nullptr ||
            !fullscreen_pass_resources_.Initialize(*backend_))
            return false;
        graphics::AccelerationStructureHandle scene_tlas{};
        if (active_instance_->inputs.contains("tlas"))
        {
            const auto handles = active_pass_context_->ResolveAccelerationStructures(
                RenderFrameResourceRole::SceneTlas, RenderGraphAccess::Read);
            if (handles.size() != 1) return false;
            scene_tlas = handles.front();
        }
        const bool recorded = temporal_aa_pass_.Record(
            *active_frame_context_, *hdr_target, *gbuffer_target,
            *ResolveFrameTexture(RenderFrameResourceRole::TemporalAaHistoryRead),
            fullscreen_pass_resources_, active_pass_context_->GetRecorder(),
            profile_.temporal_aa_history_valid,
            current_temporal_jitter_, static_cast<float>(std::get<double>(active_instance_->parameters.at("history_weight_scale"))),
            scene_camera_.GetCameraData(), render_world_->GetRevision(), scene_tlas,
            std::get<bool>(active_instance_->parameters.at("full_stationary_history")));
        active_pass_context_->RecordMetric("stationary_samples", temporal_aa_pass_.StationarySamples());
        if (recorded)
            AddProfileDraws(1, 1);
        return recorded;
    }

    bool DeferredRenderer::PrepareDeferredLightingPassResources()
    {
        if (backend_ == nullptr || prepared_assets_ == nullptr)
            return false;
        const bool supports_ray_query = ray_tracing_enabled_ &&
            backend_->GetCapabilities().SupportsRayQueryShadows();
        if (deferred_lighting_pass_.ResourcesReady(supports_ray_query) &&
            fullscreen_pass_resources_.Mesh().IsValid() &&
            fullscreen_pass_resources_.LinearSampler().IsValid() &&
            shadow_pass_.DirectionalSampler().IsValid() &&
            shadow_pass_.SpotSampler().IsValid() && shadow_pass_.PointSampler().IsValid() &&
            environment_bindings_owner_.Active().HasCompleteBindings())
            return true;
        if (!fullscreen_pass_resources_.Initialize(*backend_) ||
            !shadow_pass_.PrepareSamplers(*backend_) || resource_resolver_ == nullptr ||
            !environment_bindings_owner_.EnsureFallback(*resource_resolver_) ||
            !shadow_pass_.DirectionalSampler().IsValid() ||
            !shadow_pass_.SpotSampler().IsValid() || !shadow_pass_.PointSampler().IsValid() ||
            !environment_bindings_owner_.Active().HasCompleteBindings())
            return false;
        return deferred_lighting_pass_.PrepareResources(
            *backend_, *prepared_assets_, supports_ray_query);
    }

    bool DeferredRenderer::RecordRayTracingPathTracePass()
    {
        if (active_frame_context_ == nullptr || active_pass_context_ == nullptr ||
            backend_ == nullptr || resource_resolver_ == nullptr ||
            !environment_bindings_owner_.EnsureFallback(*resource_resolver_))
            return false;
        return path_tracing_pass_.Record(
            *backend_, *active_frame_context_, scene_camera_,
            effective_path_trace_settings_,
            ray_tracing_scene_.View(), environment_bindings_owner_.Active(),
            *active_pass_context_);
    }
    bool DeferredRenderer::RecordToneMapPass()
    {
        if (active_frame_context_ == nullptr || active_pass_context_ == nullptr ||
            backend_ == nullptr || prepared_assets_ == nullptr)
            return false;
        const bool path_tracing = active_instance_ && active_instance_->inputs.contains("guide");
        RenderTarget *const hdr_target = ResolveFrameTexture(RenderFrameResourceRole::SceneHdr);
        RenderTarget *const gbuffer_target = path_tracing
            ? nullptr : ResolveFrameTexture(RenderFrameResourceRole::GBuffer);
        RenderTarget *const guide_target = path_tracing
            ? ResolveFrameTexture(RenderFrameResourceRole::PathTraceGuide) : nullptr;
        RenderTarget *const scene_target = ResolveFrameTexture(
            RenderFrameResourceRole::SceneColor, RenderGraphAccess::Write);
        if (hdr_target == nullptr || scene_target == nullptr ||
            (!path_tracing && gbuffer_target == nullptr) ||
            (path_tracing && guide_target == nullptr) ||
            !fullscreen_pass_resources_.Initialize(*backend_) ||
            !tone_map_pass_.PrepareResources(*backend_, *prepared_assets_))
            return false;
        const bool recorded = tone_map_pass_.Record(
            *active_frame_context_, *hdr_target, gbuffer_target, guide_target, *scene_target,
            fullscreen_pass_resources_, active_pass_context_->GetRecorder(),
            path_tracing, effective_path_trace_settings_,
            path_tracing_pass_.SampleCount());
        if (recorded)
            AddProfileDraws(1, 1);
        return recorded;
    }

    bool DeferredRenderer::RecordCaptureViewPass(CaptureView view,
                                                  RenderTargetName output_name)
    {
        if (active_frame_context_ == nullptr || active_pass_context_ == nullptr ||
            backend_ == nullptr || prepared_assets_ == nullptr || view == CaptureView::SceneColor)
            return false;
        RenderFrameResourceRole output_role{};
        if (output_name == RenderTargetName::CaptureOutput)
            output_role = RenderFrameResourceRole::CaptureOutput;
        else if (output_name == RenderTargetName::DebugViewOutput)
            output_role = RenderFrameResourceRole::DebugViewOutput;
        else
            return false;
        RenderTarget *const output = ResolveFrameTexture(output_role, RenderGraphAccess::Write);
        RenderTarget *const gbuffer = ResolveFrameTexture(RenderFrameResourceRole::GBuffer);
        RenderTarget *const directional = ResolveFrameTexture(
            RenderFrameResourceRole::DirectionalShadow);
        RenderTarget *const spot = ResolveFrameTexture(RenderFrameResourceRole::SpotShadow);
        RenderTarget *const point = ResolveFrameTexture(RenderFrameResourceRole::PointShadow);
        const bool is_raw_ao_view = view == CaptureView::ScreenSpaceAoRaw;
        const bool is_filtered_ao_view = view == CaptureView::ScreenSpaceAoFiltered;
        RenderTarget *const screen_space_ao = !profile_.screen_space_ao_effective
            ? nullptr
            : is_raw_ao_view
                ? ResolveFrameTexture(RenderFrameResourceRole::ScreenSpaceAoRaw)
                : is_filtered_ao_view
                    ? ResolveFrameTexture(RenderFrameResourceRole::ScreenSpaceAoFiltered)
                    : nullptr;
        if (output == nullptr || gbuffer == nullptr || directional == nullptr ||
            spot == nullptr || point == nullptr ||
            !fullscreen_pass_resources_.Initialize(*backend_) ||
            !shadow_pass_.PrepareSamplers(*backend_) ||
            !capture_view_pass_.PrepareResources(*backend_, *prepared_assets_))
            return false;

        const bool gi_source = view == CaptureView::DiffuseSourceRadiance;
        const bool gi_estimate = view == CaptureView::DiffuseIrradiance || view == CaptureView::GiConfidence;
        const bool hiz_view = view == CaptureView::HiZMinimum || view == CaptureView::HiZMaximum || view == CaptureView::HiZValidity;
        const auto hiz_input = active_instance_->inputs.find("hiz");
        const RenderTarget *const hiz = hiz_view && hiz_input != active_instance_->inputs.end()
            ? active_pass_context_->ResolveTexture(std::get<GraphTextureHandle>(hiz_input->second)) : nullptr;
        if (hiz_view && (!hiz || hiz->GetDescription().color_attachments.size() != 1 ||
            hiz->GetDescription().color_attachments[0].format != TextureFormat::TEXTURE_FORMAT_RG32F)) return false;
        const bool world_view=view>=CaptureView::WorldIrradiance&&view<=CaptureView::WorldRays;
        const bool area_view = view >= CaptureView::AreaShadowRaw && view <= CaptureView::AreaShadowHistoryLength;
        const auto *area = area_view ? ResolveFrameTexture(view == CaptureView::AreaShadowRaw
            ? RenderFrameResourceRole::AreaShadowRaw : RenderFrameResourceRole::AreaShadowHistoryWrite) : nullptr;
        if (area_view && !area) return false;
        const auto *world=world_view?ResolveFrameTexture(view==CaptureView::WorldDistance?RenderFrameResourceRole::WorldDistanceWrite:
            view==CaptureView::WorldCoverage?RenderFrameResourceRole::WorldQuery:view==CaptureView::WorldRays?RenderFrameResourceRole::WorldRays:RenderFrameResourceRole::WorldIrradianceWrite):nullptr;
        if(world_view&&!world)return false;
        const bool probe_view = view >= CaptureView::ProbeAnchors && view <= CaptureView::ProbeAcceptance;
        const auto *probe = probe_view ? ResolveFrameTexture(view == CaptureView::ProbeAnchors ? RenderFrameResourceRole::ProbeAnchors :
            view == CaptureView::ProbeAcceptance ? RenderFrameResourceRole::ProbeMask : RenderFrameResourceRole::ProbeRadiance) : nullptr;
        if (probe_view && !probe) return false;
        const bool temporal_view = view >= CaptureView::SsgiTemporal && view <= CaptureView::SsgiTemporalConfidence;
        const bool ssgi_view = view >= CaptureView::SsgiRaw && view <= CaptureView::SsgiUnknown;
        const auto *ssgi_diagnostic = !ssgi_view ? nullptr : ResolveFrameTexture(view == CaptureView::SsgiFiltered ? RenderFrameResourceRole::SsgiFiltered : RenderFrameResourceRole::SsgiRaw);
        if (ssgi_view && (!ssgi_diagnostic || ssgi_diagnostic->GetColorAttachmentCount() != (view == CaptureView::SsgiFiltered ? 1 : 3))) return false;
        const auto *temporal = temporal_view ? ResolveFrameTexture(RenderFrameResourceRole::GiHistoryWrite) : nullptr;
        if (temporal_view && (!temporal || temporal->GetColorAttachmentCount() != 4)) return false;
        const uint32_t diagnostic_attachment = view == CaptureView::ProbeRayWork ? 1 : view == CaptureView::SsgiUnknown ? 2 :
            (view >= CaptureView::SsgiCoverage && view <= CaptureView::SsgiHitClass) ||
            view == CaptureView::SsgiHistoryLength || view == CaptureView::SsgiHistoryWeight ? 1 : gi_source ? 1 : 0;
        const RenderTarget *const gi_diagnostic = gi_source ? ResolveFrameTexture(RenderFrameResourceRole::GiLighting)
            : gi_estimate ? ResolveFrameTexture(RenderFrameResourceRole::GiIrradiance) : nullptr;
        if ((gi_source || gi_estimate) && !gi_diagnostic) return false;
        const RenderTarget *const diagnostic = area ? area : world ? world : probe ? probe : temporal ? temporal : ssgi_diagnostic ? ssgi_diagnostic : hiz ? hiz : gi_diagnostic ? gi_diagnostic : view == CaptureView::FogTransmittance && frame_mode_.height_fog
            ? ResolveFrameTexture(RenderFrameResourceRole::SceneHdr) : screen_space_ao;
        const CaptureViewFrameInputs inputs{
            *output, *gbuffer, *directional, *spot, *point,
            shadow_pass_.DirectionalFrame() ? &*shadow_pass_.DirectionalFrame() : nullptr,
            shadow_pass_.SpotFrame() ? &*shadow_pass_.SpotFrame() : nullptr,
            shadow_pass_.PointFrame() ? &*shadow_pass_.PointFrame() : nullptr,
            shadow_pass_.SpotRecorded(), shadow_pass_.PointRecorded(),
            fullscreen_pass_resources_.LinearSampler(), shadow_pass_.DirectionalSampler(),
            shadow_pass_.SpotSampler(), shadow_pass_.PointSampler(),
            diagnostic ? diagnostic->GetColorAttachmentTexture(diagnostic_attachment) : gbuffer->GetColorAttachmentTexture(2),
            diagnostic != nullptr, area_view || world_view ? fullscreen_pass_resources_.LinearSampler() : ssgi_view || temporal_view || probe_view ? screen_space_gi_pass_.Sampler() : hiz ? hierarchical_depth_pass_.Sampler() : graphics::SamplerHandle{},
            {world_irradiance_pass_.State().Settings().origin,world_irradiance_pass_.State().Settings().spacing},
            view == CaptureView::TemporalDifference ? ResolveFrameTexture(RenderFrameResourceRole::TemporalAaOutput) : nullptr,
            view == CaptureView::TemporalDifference ? ResolveFrameTexture(RenderFrameResourceRole::TemporalAaHistoryRead) : nullptr};
        if (view == CaptureView::TemporalDifference &&
            (!profile_.temporal_aa_effective || !profile_.temporal_aa_history_valid ||
             !inputs.temporal_current || !inputs.temporal_previous))
            return false;
        const bool recorded = capture_view_pass_.Record(
            *active_frame_context_, scene_camera_, view, inputs, fullscreen_pass_resources_,
            active_pass_context_->GetRecorder());
        if (recorded)
            AddProfileDraws(1, 1);
        return recorded;
    }

    void DeferredRenderer::AddProfileDraws(const uint64_t draw_calls,
                                           const uint64_t sections)
    {
        profile_.draw_calls += draw_calls;
        profile_.sections += sections;

    }

    void DeferredRenderer::ApplyPendingSceneRenderTargetExtent()
    {
        if (!backend_ || pending_scene_render_target_extent_.width == 0 ||
            pending_scene_render_target_extent_.height == 0)
        {
            return;
        }

        const graphics::Extent2D requested = pending_scene_render_target_extent_;
        pending_scene_render_target_extent_ = {};
        const RenderTarget *const scene_target =
            frame_targets_.GetTarget(RenderTargetName::SceneColor);
        const bool extent_changed =
            scene_target == nullptr || scene_target->GetWidth() != requested.width ||
            scene_target->GetHeight() != requested.height;
        // RebuildForExtent retires via WaitIdle internally only when the extent
        // changed, so a stable size keeps the shared target's GPU generations
        // intact across frames. active_frame_context_ is nulled here to match the
        // old pre-rebuild boundary; the next BeginFrame re-acquires it.
        frame_targets_.RebuildForExtent(*backend_, requested.width, requested.height);
        if (extent_changed)
        {
            shadow_pass_.InvalidateCache();
            active_frame_context_ = nullptr;
        }
        if (!frame_targets_.GetTarget(RenderTargetName::SceneColor)->IsValid())
        {
            KP_LOG("RenderLog", LOG_LEVEL_ERROR,
                   "Failed to resize scene render target to %u x %u", requested.width,
                   requested.height);
        }
    }

}
