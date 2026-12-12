#include "deferred_lighting_pass.h"

#include "asset/mesh.h"
#include "asset/shader.h"
#include "asset/shader_program.h"
#include "log/logger.h"
#include "render/prepared_render_asset_catalog.h"
#include "render/passes/gbuffer_pass_constants.h"
#include "render/render_resource_resolver.h"
#include "render/render_shader_data.h"
#include "render/temporal_jitter.h"
#include "render/render_world/scene_draw_list.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <memory>
#include <vector>

namespace kpengine::render
{
    namespace
    {
        std::shared_ptr<const asset::ShaderProgramResource> GetDeferredLightingProgram(
            const PreparedRenderAssetCatalog &assets,
            asset::ShaderProgramVariant variant, BuiltInRenderAsset role)
        {
            const auto program = assets.Get<asset::ShaderProgramResource>(
                assets.GetBuiltIn(role));
            if (!program)
                return nullptr;
            for (const ShaderStage stage : {ShaderStage::SHADER_STAGE_VERTEX,
                                            ShaderStage::SHADER_STAGE_FRAGMENT})
            {
                const auto shader = assets.Get<asset::ShaderResource>(program->GetData(
                    stage, ShaderFormat::SHADER_FORMAT_GLSL, variant));
                if (!shader || !shader->data || shader->status != asset::ShaderStatus::Ready)
                    return nullptr;
            }
            return program;
        }

        bool CreateLightingPipeline(graphics::RenderBackend &backend,
                                    const PreparedRenderAssetCatalog &assets,
                                    asset::ShaderProgramVariant variant,
                                    graphics::PipelineHandle &pipeline,
                                    bool ray_query, bool gi_inputs = false, bool area_shadow = false,
                                    BuiltInRenderAsset role = BuiltInRenderAsset::DeferredLightingProgram)
        {
            const auto program = GetDeferredLightingProgram(assets, variant, role);
            if (!program)
                return false;
            const auto vertex = assets.Get<asset::ShaderResource>(program->GetData(
                ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL, variant));
            const auto fragment = assets.Get<asset::ShaderResource>(program->GetData(
                ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL, variant));
            if (!vertex || !fragment || !vertex->data || !fragment->data)
                return false;

            if (!pipeline.IsValid())
                pipeline = backend.CreatePipelineResource(DeferredLightingPass::DescribePipeline(
                    *vertex->data, *fragment->data, ray_query, gi_inputs, area_shadow));
            return pipeline.IsValid();
        }
    }

    graphics::PipelineDesc DeferredLightingPass::DescribePipeline(
        data::ShaderData &vertex, data::ShaderData &fragment,
        bool ray_query, bool gi_inputs, bool area_shadow)
    {
        auto desc = FullscreenPassResources::DescribePipeline(vertex, fragment);
        desc.color_attachment_formats.assign(gi_inputs ? 3 : 1, TextureFormat::TEXTURE_FORMAT_RGBA16F);
        desc.descriptor_binding_descs = {{
            {0, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {1, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {2, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {3, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {4, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {5, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {6, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {11, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {12, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {13, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {7, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {8, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {9, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {10, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {15, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
        }};
        desc.descriptor_binding_descs[0].push_back({16, 1,
            graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER, ShaderStage::SHADER_STAGE_FRAGMENT});
        if (area_shadow)
            for (uint32_t binding = 17; binding <= 19; ++binding)
                desc.descriptor_binding_descs[0].push_back({binding, 1,
                    graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER, ShaderStage::SHADER_STAGE_FRAGMENT});
        if (ray_query)
        {
            desc.descriptor_binding_descs[0].push_back({
                14, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE,
                ShaderStage::SHADER_STAGE_FRAGMENT});
        }
        return desc;
    }

    bool DeferredLightingPass::PrepareResources(
        graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets,
        bool ray_query_shadows_supported)
    {
        ray_query_shadows_supported_ = ray_query_shadows_supported;
        many_lights_supported_ = backend.GetGraphicsAPI() == GraphicsAPIType::GRAPHICS_API_VULKAN;
        if (!CreateLightingPipeline(backend, assets, asset::ShaderProgramVariant::Bound,
                                    pipeline_, false))
            return false;
        if (!ray_query_shadows_supported_)
            return true;
        return CreateLightingPipeline(backend, assets,
                                      asset::ShaderProgramVariant::RayQuery,
                                      ray_query_pipeline_, true);
    }

    bool DeferredLightingPass::PrepareGiResources(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets, bool ray_query, bool area_shadow)
    {
        auto &pipeline = area_shadow ? gi_area_shadow_pipeline_ : ray_query ? gi_ray_query_pipeline_ : gi_pipeline_;
        return pipeline.IsValid() || CreateLightingPipeline(backend, assets,
            ray_query ? asset::ShaderProgramVariant::RayQuery : asset::ShaderProgramVariant::DiffuseInputs,
            pipeline, ray_query, true, area_shadow,
            area_shadow ? BuiltInRenderAsset::DeferredGiAreaShadowProgram :
            ray_query ? BuiltInRenderAsset::DeferredGiRayQueryProgram : BuiltInRenderAsset::DeferredLightingProgram);
    }

    void DeferredLightingPass::PrepareManyLightsResources(
        graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets, bool ray_query)
    {
        auto &pipeline = ray_query ? many_lights_ray_query_pipeline_ : many_lights_pipeline_;
        if (!many_lights_supported_ || pipeline.IsValid()) return;
        CreateLightingPipeline(backend, assets,
            ray_query ? asset::ShaderProgramVariant::RayQuery : asset::ShaderProgramVariant::Bound,
            pipeline, ray_query, false, false, BuiltInRenderAsset::ManyLightsProgram);
    }

    void DeferredLightingPass::Cleanup(graphics::RenderBackend &backend)
    {
        if (many_lights_pipeline_.IsValid()) backend.DestroyPipelineResource(many_lights_pipeline_);
        if (many_lights_ray_query_pipeline_.IsValid()) backend.DestroyPipelineResource(many_lights_ray_query_pipeline_);
        many_lights_pipeline_ = {};
        many_lights_ray_query_pipeline_ = {};
        many_lights_supported_ = sampled_ = false;
        sample_phase_ = 0;
        if (gi_area_shadow_pipeline_.IsValid()) backend.DestroyPipelineResource(gi_area_shadow_pipeline_);
        gi_area_shadow_pipeline_ = {};
        if (pipeline_.IsValid())
            backend.DestroyPipelineResource(pipeline_);
        if (ray_query_pipeline_.IsValid())
            backend.DestroyPipelineResource(ray_query_pipeline_);
        if (gi_ray_query_pipeline_.IsValid()) backend.DestroyPipelineResource(gi_ray_query_pipeline_);
        gi_ray_query_pipeline_ = {};
        if (gi_pipeline_.IsValid()) backend.DestroyPipelineResource(gi_pipeline_);
        gi_pipeline_ = {};
        pipeline_ = {};
        ray_query_pipeline_ = {};
        ray_query_shadows_supported_ = false;
        ray_query_shadow_path_active_ = false;
        frame_lighting_records_.clear();
        clustered_lighting_ = {};
    }

    DeferredLightingRecordResult DeferredLightingPass::RecordGBuffer(
        FrameContext &frame_context, RenderCamera &camera,
        const CameraData &previous_camera, bool camera_history_valid,
        Vector2f current_jitter_uv, Vector2f previous_jitter_uv,
        SceneDrawRecorder &draw_recorder, MaterialSystem &materials,
        RenderResourceResolver &resource_resolver,
        graphics::CommandRecorder &recorder, RenderTarget *target,
        bool instancing, OpaqueDrawPolicy policy)
    {
        DeferredLightingRecordResult result{};
        if (target == nullptr)
            return result;

        const graphics::Extent2D extent = frame_context.GetRenderExtent();
        if (extent.height != 0)
        {
            camera.SetAspect(static_cast<float>(extent.width) /
                             static_cast<float>(extent.height));
            CameraData camera_data = camera.GetCameraData();
            camera_data.proj = ApplyTemporalJitter(
                camera_data.proj.Transpose(), current_jitter_uv).Transpose();
            PerPassData per_pass_data{};
            per_pass_data.camera_data.view = camera_data.view;
            per_pass_data.camera_data.proj = camera_data.proj;
            per_pass_data.previous_view = previous_camera.view;
            per_pass_data.previous_proj = ApplyTemporalJitter(
                previous_camera.proj.Transpose(), previous_jitter_uv).Transpose();
            per_pass_data.temporal_params = Vector4f{
                static_cast<float>(extent.width), static_cast<float>(extent.height),
                current_jitter_uv.x_, current_jitter_uv.y_};
            per_pass_data.history_params = Vector4f{
                camera_history_valid ? 1.0f : 0.0f,
                previous_jitter_uv.x_, previous_jitter_uv.y_,
                current_jitter_uv.x_ != 0.0f || current_jitter_uv.y_ != 0.0f ? 1.0f : 0.0f};
            const std::vector<VisibleMeshSection> visible_sections =
                resource_resolver.Clusters().Active() ? draw_recorder.BuildSectionCandidates(resource_resolver)
                    : draw_recorder.BuildVisibleSections(camera.GetViewProjectionMatrix(), resource_resolver);
            SceneDrawLists draw_lists = SceneDrawListBuilder::Build(
                visible_sections, materials, resource_resolver, MaterialPass::GBuffer, false);
            SceneDrawListBuilder::SortOpaqueByPolicy(
                draw_lists.opaque, camera.GetPosition(), camera.GetForward(), policy);
            const UniformAllocation per_pass = frame_context.UpdateStableUniform(
                gbuffer_pass_detail::kPerPassUniformKey, per_pass_data);
            if (!per_pass.IsValid())
                return result;

            const auto batches = SceneDrawListBuilder::BuildBatches(draw_lists.opaque, instancing);
            draw_recorder.ObserveBatchPlan(batches);
            const auto reserves = std::any_of(batches.begin(), batches.end(),
                [](const auto &batch) { return batch.count > 1; })
                ? draw_recorder.BuildScalarUniformReserves(draw_lists.opaque, materials, frame_context)
                : std::vector<size_t>{};
            uint64_t instance_slot = 0;
            for (size_t batch_index = 0; batch_index < batches.size(); ++batch_index)
            {
                const auto &batch = batches[batch_index];
                const std::span<const SceneDrawItem> items{draw_lists.opaque.data() + batch.first, batch.count};
                const auto recorded = batch.count > 1
                    ? draw_recorder.TryRecordMeshBatch(items, instance_slot++, per_pass,
                        frame_context, materials, resource_resolver, recorder, reserves[batch.first]) : std::nullopt;
                if (recorded)
                {
                    result.draw_calls += recorded->draw_calls;
                    result.sections += recorded->sections;
                    if (!recorded->succeeded) return result;
                }
                else
                {
                    for (const auto &item : items)
                    {
                        const auto draw = draw_recorder.RecordMeshProxy(item.proxy, per_pass,
                            frame_context, materials, resource_resolver, recorder,
                            MaterialPass::GBuffer, item.section_index);
                        result.draw_calls += draw.draw_calls;
                        result.sections += draw.sections;
                        if (!draw.succeeded) return result;
                    }
                }
                for (const auto &item : items)
                {
                    if (item.section_index != std::numeric_limits<uint32_t>::max())
                    {
                        const auto *sections = resource_resolver.FindMeshSections(item.proxy.mesh);
                        if (sections && item.section_index < sections->size())
                            result.triangles += (*sections)[item.section_index].index_count / 3U;
                    }
                    else result.triangles += resource_resolver.GetMeshTriangleCount(item.proxy.mesh);
                }
            }
        }
        result.succeeded = true;
        return result;
    }

    DeferredLightingRecordResult DeferredLightingPass::RecordLighting(
        FrameContext &frame_context, RenderCamera &camera,
        const DeferredLightingFrameInputs &inputs,
        const FullscreenPassResources &fullscreen_resources,
        graphics::CommandRecorder &recorder)
    {
        DeferredLightingRecordResult result{};
        if (!inputs.scene_hdr.IsValid() || !inputs.gbuffer.IsValid() ||
            !inputs.screen_space_ao.IsValid() ||
            !inputs.directional_shadow_target.IsValid() ||
            !inputs.spot_shadow_target.IsValid() || !inputs.point_shadow_target.IsValid())
            return result;
        const bool ray_query_shadows = inputs.ray_query_shadows_requested &&
            ray_query_shadows_supported_ && inputs.scene_tlas.IsValid() &&
            ray_query_pipeline_.IsValid();
        result.ray_query_shadows_active = ray_query_shadows;
        for (const auto &light : inputs.lights)
            if (light.enabled && light.type == static_cast<uint32_t>(LightGpuType::Point) && light.direction_inner_cone.w_ > .5f) ++result.area_lights;
        result.area_shadow_samples = ray_query_shadows && result.area_lights ? 64 : 0;
        const bool reconstructed = inputs.area_shadow && inputs.gi_inputs && ray_query_shadows;
        if (reconstructed && !inputs.area_shadow->IsValid()) return result;
        result.area_shadow_reconstructed = reconstructed ? 1 : 0;
        if (ray_query_shadows != ray_query_shadow_path_active_)
        {
            KP_LOG("RenderLog", LOG_LEVEL_INFO, "Deferred lighting shadow path: %s",
                   ray_query_shadows ? "ray_query" : "shadow_map_fallback");
            ray_query_shadow_path_active_ = ray_query_shadows;
        }
        graphics::PipelineHandle pipeline = inputs.gi_inputs ? (reconstructed ? gi_area_shadow_pipeline_ : ray_query_shadows ? gi_ray_query_pipeline_ : gi_pipeline_) :
            (ray_query_shadows ? ray_query_pipeline_ : pipeline_);
        if (!pipeline.IsValid() ||
            !fullscreen_resources.Mesh().IsValid() ||
            !fullscreen_resources.LinearSampler().IsValid())
            return result;

        const auto assignment_start = std::chrono::steady_clock::now();
        const CameraData cluster_camera = camera.GetCameraData();
        const auto extent = frame_context.GetRenderExtent();
        const ClusterLightingView cluster_view{
            cluster_camera.view.Transpose(),
            cluster_camera.proj.Transpose(),
            extent.width, extent.height, camera.GetNearPlane(), camera.GetFarPlane(),
            camera.GetProjectionMode() == CameraProjectionMode::Orthographic};
        const auto sampling_pipeline = ray_query_shadows ? many_lights_ray_query_pipeline_ : many_lights_pipeline_;
        auto settings = inputs.cluster_settings;
        settings.many_lights = inputs.many_lights != ManyLightsMode::Exact;
        if (settings.many_lights && (!many_lights_supported_ || inputs.gi_inputs || !sampling_pipeline.IsValid()))
        {
            result.many_lights_fallback = !many_lights_supported_ || inputs.gi_inputs
                ? ManyLightsFallback::Unsupported : ManyLightsFallback::Pipeline;
            settings.many_lights = false;
        }
        const auto &clusters = clustered_lighting_.Prepare(inputs.lights, cluster_view, settings);
        result.assignment_cpu_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - assignment_start).count();
        result.assignment_reused = clustered_lighting_.Reused() ? 1u : 0u;
        result.admitted_lights = clusters.header.identity[1];
        result.clustered = clusters.header.identity[3];
        result.cluster_count = clusters.header.grid[0] * clusters.header.grid[1] * clusters.header.grid[2];
        result.overflowed_clusters = clusters.overflowed_clusters;
        result.dense_clusters = clusters.dense_clusters;
        result.slice_clusters = clusters.dense_overflowed_clusters;
        result.max_list = clusters.max_list;
        result.mean_list = clusters.mean_list;
        result.p95_list = clusters.p95_list;
        const auto upload_start = std::chrono::steady_clock::now();
        auto storage = frame_context.UploadReadOnlyStorage(clustered_lighting_.Payload(), 4);
        if (!storage.buffer.IsValid() && result.clustered)
        {
            ClusterLightingData fallback;
            fallback.header.identity[1] = result.admitted_lights;
            const auto payload = fallback.Pack(inputs.lights);
            storage = frame_context.UploadReadOnlyStorage(payload, 4);
            result.storage_fallback = 1;
            result.clustered = 0;
        }
        if (!storage.buffer.IsValid()) return result;
        if (settings.many_lights)
        {
            if (result.storage_fallback)
                result.many_lights_fallback = ManyLightsFallback::Storage;
            else if (!result.clustered && !clusters.small_light_set)
                result.many_lights_fallback = ManyLightsFallback::Grid;
            else if (clusters.header.identity[0] == kManyLightsAbi || inputs.many_lights == ManyLightsMode::Diagnostic)
            {
                pipeline = sampling_pipeline;
                result.many_lights = inputs.many_lights;
            }
        }
        result.storage_bytes = storage.range;
        result.upload_cpu_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - upload_start).count();

        DeferredLightingGpuData lighting_data{};
        const CameraData camera_data = camera.GetCameraData();
        const Matrix4f jittered_view_projection =
            ApplyTemporalJitter(camera_data.proj.Transpose(), inputs.temporal_jitter_uv) *
            camera_data.view.Transpose();
        lighting_data.inverse_view_projection =
            jittered_view_projection.Inverse().Transpose();
        lighting_data.camera_world_position = Vector4f{camera.GetPosition(), 1.0f};
        lighting_data.environment_ibl_params = Vector4f{
            inputs.environment.ibl_enabled ? 1.0f : 0.0f,
            static_cast<float>(inputs.environment.prefilter_level_count),
            inputs.environment.ibl_intensity,
            inputs.screen_space_ao_enabled ? 1.0f : 0.0f};
        if (inputs.directional_shadow != nullptr)
        {
            const auto &shadow = *inputs.directional_shadow;
            lighting_data.directional_shadow_view_projection =
                (shadow.projection * shadow.view).Transpose();
            lighting_data.directional_shadow_params = Vector4f{
                0.0005f, 0.002f, 1.0f / static_cast<float>(shadow.job.resolution), 0.0f};
        }
        // Reserved component is consumed only by the sampling variants. Freeze the seed without TAA.
        if (result.many_lights == ManyLightsMode::Diagnostic)
            lighting_data.directional_shadow_params.w_ = -1.0f;
        else if (result.many_lights == ManyLightsMode::Sample && inputs.advance_sampling)
        {
            lighting_data.directional_shadow_params.w_ = static_cast<float>(sample_phase_ & 0xffffu);
            sampled_ = true;
        }
        if (inputs.spot_shadow != nullptr)
        {
            const auto &shadow = *inputs.spot_shadow;
            lighting_data.spot_shadow_view_projection =
                (shadow.projection * shadow.view).Transpose();
            lighting_data.spot_shadow_params = Vector4f{
                0.00075f, 0.003f,
                1.0f / static_cast<float>(shadow.job.resolution), 1.0f};
        }
        PointShadowGpuData point_shadow_data{};
        if (inputs.point_shadow != nullptr && inputs.point_shadow_recorded)
        {
            point_shadow_data.face_view_projections =
                inputs.point_shadow->face_view_projections;
            point_shadow_data.atlas_params = Vector4f{
                1.0f / 1536.0f, 1.0f / 1024.0f, 0.00075f, 0.003f};
        }
        const UniformAllocation lighting_constants = frame_context.AllocateUniform(lighting_data);
        const UniformAllocation point_shadow_constants =
            frame_context.AllocateUniform(point_shadow_data);
        if (!lighting_constants.IsValid() || !point_shadow_constants.IsValid())
            return result;

        std::vector<graphics::ResourceBinding> resource_bindings{
            graphics::SampledTextureBinding{0, 0,
                inputs.gbuffer.GetColorAttachmentTexture(0),
                fullscreen_resources.LinearSampler()},
            graphics::SampledTextureBinding{0, 1,
                inputs.gbuffer.GetColorAttachmentTexture(1),
                fullscreen_resources.LinearSampler()},
            graphics::SampledTextureBinding{0, 2,
                inputs.gbuffer.GetColorAttachmentTexture(2),
                fullscreen_resources.LinearSampler()},
            graphics::SampledTextureBinding{0, 3,
                inputs.gbuffer.GetSampledDepthTexture(), fullscreen_resources.LinearSampler()},
            graphics::SampledTextureBinding{0, 15,
                inputs.screen_space_ao,
                fullscreen_resources.LinearSampler()},
            graphics::SampledTextureBinding{0, 16,
                inputs.gbuffer.GetColorAttachmentTexture(6), fullscreen_resources.LinearSampler()},
            storage,
            graphics::UniformBufferBinding{0, 5, lighting_constants.buffer,
                lighting_constants.offset, lighting_constants.range},
            graphics::UniformBufferBinding{0, 13, point_shadow_constants.buffer,
                point_shadow_constants.offset, point_shadow_constants.range},
            graphics::SampledTextureBinding{0, 6,
                inputs.directional_shadow_target.GetSampledDepthTexture(),
                inputs.directional_shadow_sampler},
            graphics::SampledTextureBinding{0, 11,
                inputs.spot_shadow_target.GetSampledDepthTexture(),
                inputs.spot_shadow_sampler},
            graphics::SampledTextureBinding{0, 12,
                inputs.point_shadow_target.GetSampledDepthTexture(),
                inputs.point_shadow_sampler},
            graphics::SampledTextureBinding{0, 7, inputs.environment.panorama.texture,
                inputs.environment.panorama.sampler},
            graphics::SampledTextureBinding{0, 8, inputs.environment.irradiance.texture,
                inputs.environment.irradiance.sampler},
            graphics::SampledTextureBinding{0, 9,
                inputs.environment.prefiltered_radiance.texture,
                inputs.environment.prefiltered_radiance.sampler},
            graphics::SampledTextureBinding{0, 10, inputs.environment.brdf_lut.texture,
                inputs.environment.brdf_lut.sampler},
        };
        if (ray_query_shadows)
            resource_bindings.emplace_back(graphics::AccelerationStructureBinding{
                0, 14, inputs.scene_tlas});
        if (reconstructed)
        {
            resource_bindings.emplace_back(graphics::SampledTextureBinding{0, 17,
                inputs.area_shadow->GetColorAttachmentTexture(0), fullscreen_resources.LinearSampler()});
            resource_bindings.emplace_back(graphics::SampledTextureBinding{0, 18,
                inputs.area_shadow->GetColorAttachmentTexture(1), fullscreen_resources.LinearSampler()});
            resource_bindings.emplace_back(graphics::SampledTextureBinding{0, 19,
                inputs.gbuffer.GetColorAttachmentTexture(5), fullscreen_resources.LinearSampler()});
        }
        const graphics::DescriptorSetHandle bindings =
            frame_context.AllocateResourceBindingSet(
                pipeline, {0, std::move(resource_bindings)});
        if (!bindings.IsValid())
            return result;
        if (!recorder.BindPipeline(pipeline)) return {};
        recorder.BindMesh(fullscreen_resources.Mesh());
        if (!recorder.BindResourceBindings(pipeline, bindings)) return {};
        recorder.DrawIndexed();
        result.draw_calls = 1;
        result.sections = 1;
        result.succeeded = true;
        return result;
    }
}
