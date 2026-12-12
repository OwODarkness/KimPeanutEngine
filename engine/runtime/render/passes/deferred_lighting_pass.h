#ifndef KPENGINE_RUNTIME_RENDER_PASSES_DEFERRED_LIGHTING_PASS_H
#define KPENGINE_RUNTIME_RENDER_PASSES_DEFERRED_LIGHTING_PASS_H

#include <cstdint>
#include <utility>

#include "graphics/backend/common/command_recorder.h"
#include "graphics/backend/common/render_backend.h"
#include "render/environment_frame_bindings.h"
#include "render/frame_context.h"
#include "render/light/light_gpu_data.h"
#include "render/light/clustered_lighting.h"
#include "render/material/material_system.h"
#include "render/passes/scene_draw_recorder.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/passes/shadow_frame_output.h"
#include "render/render_camera.h"
#include "render/render_target.h"

namespace kpengine::render
{
    class PreparedRenderAssetCatalog;

    class RenderResourceResolver;

    enum class ManyLightsMode : uint32_t { Exact, Sample, Diagnostic };
    enum class ManyLightsFallback : uint32_t { None, Unsupported, Grid, Pipeline, Storage };

    struct DeferredLightingRecordResult
    {
        bool succeeded = false;
        bool ray_query_shadows_active = false;
        uint64_t draw_calls = 0;
        uint64_t sections = 0;
        uint64_t triangles = 0;
        uint32_t clustered = 0, admitted_lights = 0, overflowed_clusters = 0;
        uint32_t cluster_count = 0, max_list = 0, p95_list = 0;
        uint32_t assignment_reused = 0, storage_fallback = 0;
        uint32_t dense_clusters = 0, slice_clusters = 0;
        ManyLightsMode many_lights = ManyLightsMode::Exact;
        ManyLightsFallback many_lights_fallback = ManyLightsFallback::None;
        uint32_t area_lights = 0, area_shadow_samples = 0;
        uint32_t area_shadow_reconstructed = 0;
        double mean_list = 0, assignment_cpu_ms = 0, upload_cpu_ms = 0;
        uint64_t storage_bytes = 0;
    };

    struct DeferredLightingFrameInputs
    {
        std::span<const LightGpuData> lights;
        const EnvironmentFrameBindings &environment;
        RenderTarget &gbuffer;
        graphics::TextureHandle screen_space_ao;
        bool screen_space_ao_enabled = false;
        Vector2f temporal_jitter_uv{};
        RenderTarget &scene_hdr;
        RenderTarget &directional_shadow_target;
        RenderTarget &spot_shadow_target;
        RenderTarget &point_shadow_target;
        const DirectionalShadowFrame *directional_shadow = nullptr;
        const SpotShadowFrame *spot_shadow = nullptr;
        const PointShadowFrame *point_shadow = nullptr;
        bool point_shadow_recorded = false;
        graphics::SamplerHandle directional_shadow_sampler;
        graphics::SamplerHandle spot_shadow_sampler;
        graphics::SamplerHandle point_shadow_sampler;
        graphics::AccelerationStructureHandle scene_tlas;
        bool ray_query_shadows_requested = false;
        ClusterLightingSettings cluster_settings;
        bool gi_inputs = false;
        const RenderTarget *area_shadow = nullptr;
        ManyLightsMode many_lights = ManyLightsMode::Exact;
        bool advance_sampling = false;
    };

    class DeferredLightingPass final
    {
    public:
        ~DeferredLightingPass() = default;
        DeferredLightingPass() = default;
        DeferredLightingPass(const DeferredLightingPass &) = delete;
        DeferredLightingPass &operator=(const DeferredLightingPass &) = delete;

        static graphics::PipelineDesc DescribePipeline(
            data::ShaderData &vertex, data::ShaderData &fragment,
            bool ray_query = false, bool gi_inputs = false, bool area_shadow = false);

        bool PrepareResources(graphics::RenderBackend &backend,
                              const PreparedRenderAssetCatalog &assets,
                              bool ray_query_shadows_supported);
        void Cleanup(graphics::RenderBackend &backend);
        void PrepareManyLightsResources(graphics::RenderBackend &backend,
                                        const PreparedRenderAssetCatalog &assets, bool ray_query);
        void CommitSubmittedFrame(bool accepted) noexcept
        {
            if (accepted && sampled_) ++sample_phase_;
            sampled_ = false;
        }
        bool PrepareGiResources(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets, bool ray_query = false, bool area_shadow = false);
        bool HasRayQueryPipeline() const noexcept { return ray_query_pipeline_.IsValid(); }
        bool ResourcesReady(bool ray_query_shadows_supported) const noexcept
        {
            return pipeline_.IsValid() &&
                   ray_query_shadows_supported_ == ray_query_shadows_supported &&
                   (!ray_query_shadows_supported || ray_query_pipeline_.IsValid());
        }

        void ClearFrameLightingBinding() noexcept { frame_lighting_records_.clear(); }
        void SetFrameLightingRecords(std::vector<LightGpuData> records) noexcept
        {
            frame_lighting_records_ = std::move(records);
        }
        std::span<const LightGpuData> FrameLighting() const noexcept
        {
            return frame_lighting_records_;
        }

        DeferredLightingRecordResult RecordGBuffer(
            FrameContext &frame_context, RenderCamera &camera,
            const CameraData &previous_camera, bool camera_history_valid,
            Vector2f current_jitter_uv, Vector2f previous_jitter_uv,
            SceneDrawRecorder &draw_recorder, MaterialSystem &materials,
            RenderResourceResolver &resource_resolver,
            graphics::CommandRecorder &recorder, RenderTarget *target,
            bool instancing = true, OpaqueDrawPolicy policy = OpaqueDrawPolicy::FrontToBack);

        DeferredLightingRecordResult RecordLighting(
            FrameContext &frame_context, RenderCamera &camera,
            const DeferredLightingFrameInputs &inputs,
            const FullscreenPassResources &fullscreen_resources,
            graphics::CommandRecorder &recorder);

    private:
        std::vector<LightGpuData> frame_lighting_records_;
        ClusteredLighting clustered_lighting_;
        graphics::PipelineHandle pipeline_;
        graphics::PipelineHandle ray_query_pipeline_;
        graphics::PipelineHandle gi_pipeline_, gi_ray_query_pipeline_;
        graphics::PipelineHandle gi_area_shadow_pipeline_;
        graphics::PipelineHandle many_lights_pipeline_, many_lights_ray_query_pipeline_;
        uint32_t sample_phase_ = 0;
        bool sampled_ = false;
        bool many_lights_supported_ = false;
        bool ray_query_shadows_supported_ = false;
        bool ray_query_shadow_path_active_ = false;
    };
}

#endif
