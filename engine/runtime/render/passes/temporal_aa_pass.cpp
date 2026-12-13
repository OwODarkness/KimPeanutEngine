#include "temporal_aa_pass.h"

#include <algorithm>

#include "asset/shader.h"
#include "asset/shader_program.h"
#include "render/frame_context.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/prepared_render_asset_catalog.h"

namespace kpengine::render
{
    bool TemporalAaPass::PrepareResources(
        graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets, bool ray_query)
    {
        const auto program = assets.Get<asset::ShaderProgramResource>(
            assets.GetBuiltIn(BuiltInRenderAsset::TemporalAaProgram));
        if (!program)
            return false;

        const auto variant = ray_query ? asset::ShaderProgramVariant::RayQuery : asset::ShaderProgramVariant::Bound;
        const auto vertex = assets.Get<asset::ShaderResource>(program->GetData(
            ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL, variant));
        const auto fragment = assets.Get<asset::ShaderResource>(program->GetData(
            ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL, variant));
        if (!vertex || !fragment || !vertex->data || !fragment->data ||
            vertex->status != asset::ShaderStatus::Ready ||
            fragment->status != asset::ShaderStatus::Ready)
            return false;

        if (pipeline_.IsValid() && ray_query_ == ray_query && vertex_artifact_ == vertex->data &&
            fragment_artifact_ == fragment->data)
            return true;

        auto desc = FullscreenPassResources::DescribePipeline(*vertex->data, *fragment->data);
        desc.color_attachment_formats = {TextureFormat::TEXTURE_FORMAT_RGBA16F,
                                         TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM,
                                         TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM};
        desc.descriptor_binding_descs = {{
            {0, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {1, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {2, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {3, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {4, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {5, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {6, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
             ShaderStage::SHADER_STAGE_FRAGMENT},
            {7, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM,
             ShaderStage::SHADER_STAGE_FRAGMENT},
        }};
        if (ray_query)
            desc.descriptor_binding_descs[0].push_back({
                8, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE,
                ShaderStage::SHADER_STAGE_FRAGMENT});
        const auto replacement = backend.CreatePipelineResource(desc);
        if (!replacement.IsValid()) return false;
        if (pipeline_.IsValid())
        {
            backend.WaitIdle();
            backend.DestroyPipelineResource(pipeline_);
            Invalidate("shader_reloaded");
        }
        pipeline_ = replacement;
        ray_query_ = ray_query;
        vertex_artifact_ = vertex->data;
        fragment_artifact_ = fragment->data;
        return true;
    }

    bool TemporalAaPass::EnsureHistoryTargets(
        graphics::RenderBackend &backend, uint32_t width, uint32_t height)
    {
        if (width == 0 || height == 0)
            return false;
        if (history_targets_[0] && history_targets_[1] &&
            history_targets_[0]->IsValid() && history_targets_[1]->IsValid() &&
            history_targets_[0]->GetWidth() == width &&
            history_targets_[0]->GetHeight() == height)
            return true;

        if (history_targets_[0] || history_targets_[1])
            backend.WaitIdle();
        Invalidate("extent_changed");
        const auto desc = DescribeHistory(width, height);
        for (auto &target : history_targets_)
        {
            if (!target)
                target = std::make_unique<RenderTarget>();
            target->Initialize(backend, desc);
            if (!target->IsValid())
            {
                for (auto &created : history_targets_)
                    if (created)
                        created->Cleanup();
                Invalidate("history_allocation_failed");
                return false;
            }
        }
        read_index_ = 0;
        return true;
    }

    void TemporalAaPass::Cleanup(graphics::RenderBackend &backend)
    {
        if (pipeline_.IsValid())
            backend.DestroyPipelineResource(pipeline_);
        pipeline_ = {};
        vertex_artifact_.reset();
        fragment_artifact_.reset();
        for (auto &target : history_targets_)
        {
            if (target)
                target->Cleanup();
            target.reset();
        }
        read_index_ = 0;
        pending_commit_ = false;
        Invalidate("uninitialized");
        history_signature_ = 0;
    }

    void TemporalAaPass::Invalidate(const char *reason) noexcept
    {
        if (history_valid_ || pending_commit_) ++reset_count_;
        history_valid_ = false;
        pending_commit_ = false;
        stationary_history_.Reset();
        stationary_samples_ = 0;
        reset_reason_ = reason != nullptr ? reason : "explicit_reset";
    }

    void TemporalAaPass::UpdateHistorySignature(uint64_t signature) noexcept
    {
        if (history_signature_ == 0)
        {
            history_signature_ = signature;
            return;
        }
        if (signature != history_signature_)
        {
            history_signature_ = signature;
            Invalidate("scene_material_or_lighting_change");
        }
    }

    void TemporalAaPass::CommitSubmittedFrame(bool submitted) noexcept
    {
        stationary_history_.CommitFrame(submitted && pending_commit_);
        if (!submitted || !pending_commit_)
        {
            pending_commit_ = false;
            return;
        }
        read_index_ = WriteIndex();
        history_valid_ = true;
        pending_commit_ = false;
        reset_reason_ = "none";
    }

    void TemporalAaPass::SetSettings(TemporalAaSettings settings) noexcept
    {
        settings.history_weight = std::clamp(settings.history_weight, 0.0f, 0.95f);
        if (settings.enabled != settings_.enabled)
            Invalidate(settings.enabled ? "enabled" : "disabled");
        settings_ = settings;
    }

    bool TemporalAaPass::Record(
        FrameContext &frame_context, RenderTarget &scene_hdr, RenderTarget &gbuffer, RenderTarget &history_input,
        const FullscreenPassResources &fullscreen, graphics::CommandRecorder &recorder,
        bool camera_history_valid, Vector2f current_jitter, float history_weight_scale,
        const CameraData &camera, uint64_t geometry_revision, graphics::AccelerationStructureHandle scene_tlas,
        bool full_stationary_history)
    {
        RenderTarget *const history = &history_input;
        if (!pipeline_.IsValid() || ray_query_ != scene_tlas.IsValid() || !scene_hdr.IsValid() || !gbuffer.IsValid() ||
            history == nullptr || !history->IsValid() || !fullscreen.Mesh().IsValid() ||
            !fullscreen.LinearSampler().IsValid())
            return false;
        stationary_samples_ = stationary_history_.BeginFrame(
            camera, geometry_revision, history_valid_ && camera_history_valid);
        struct alignas(16) Options
        {
            Vector4f values;
            Vector4f stationary;
            Matrix4f inverse_view_projection;
            Matrix4f view;
        };
        const float stationary_weight = stationary_samples_ /
            (stationary_samples_ + 1.0f) *
            std::clamp(settings_.history_weight / 0.9f, 0.0f, 1.0f) *
            (full_stationary_history ? 1.0f : history_weight_scale);
        Options options{
            {history_valid_ && camera_history_valid ? 1.0f : 0.0f,
             settings_.history_weight * history_weight_scale, current_jitter.x_, current_jitter.y_},
            {stationary_samples_ > 0 ? 1.0f : 0.0f, stationary_weight, 0.0f, 0.0f},
            {}, camera.view};
        // Camera matrices are already transposed for GPU upload. Trace from
        // the stable output grid, independent of the current raster jitter.
        if (ray_query_ && stationary_samples_ == 0)
            options.inverse_view_projection = (camera.view * camera.proj).Inverse();
        const UniformAllocation allocation = frame_context.AllocateUniform(options);
        if (!allocation.IsValid())
            return false;
        graphics::ResourceBindingSetDesc resources{
            0, {
                graphics::SampledTextureBinding{0, 0,
                    scene_hdr.GetColorAttachmentTexture(0), fullscreen.LinearSampler()},
                graphics::SampledTextureBinding{0, 1,
                    gbuffer.GetColorAttachmentTexture(4), fullscreen.LinearSampler()},
                graphics::SampledTextureBinding{0, 2,
                    gbuffer.GetColorAttachmentTexture(1), fullscreen.LinearSampler()},
                graphics::SampledTextureBinding{0, 3,
                    history->GetColorAttachmentTexture(0), fullscreen.LinearSampler()},
                graphics::SampledTextureBinding{0, 4,
                    history->GetColorAttachmentTexture(1), fullscreen.LinearSampler()},
                graphics::SampledTextureBinding{0, 5,
                    gbuffer.GetColorAttachmentTexture(5), fullscreen.LinearSampler()},
                graphics::SampledTextureBinding{0, 6,
                    history->GetColorAttachmentTexture(2), fullscreen.LinearSampler()},
                graphics::UniformBufferBinding{0, 7, allocation.buffer,
                    allocation.offset, allocation.range},
            }};
        if (ray_query_)
            resources.bindings.emplace_back(graphics::AccelerationStructureBinding{0, 8, scene_tlas});
        const auto bindings = frame_context.AllocateResourceBindingSet(pipeline_, resources);
        if (!bindings.IsValid())
            return false;
        if (!recorder.BindPipeline(pipeline_)) return false;
        recorder.BindMesh(fullscreen.Mesh());
        if (!recorder.BindResourceBindings(pipeline_, bindings)) return false;
        recorder.DrawIndexed();
        pending_commit_ = true;
        return true;
    }

    RenderTarget *TemporalAaPass::HistoryTarget(uint32_t index) noexcept
    {
        return index < history_targets_.size() ? history_targets_[index].get() : nullptr;
    }

    TextureFootprint TemporalAaPass::HistoryFootprint() const
    {
        TextureFootprint footprint;
        for (const auto &target : history_targets_)
        {
            if (!target || !target->IsValid())
                return {0, std::nullopt};
            footprint += target->GetColorFootprint();
        }
        return footprint;
    }
}
