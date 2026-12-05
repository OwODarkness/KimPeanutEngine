#include "temporal_irradiance_pass.h"
#include "asset/shader.h"
#include "asset/shader_program.h"
#include "render/frame_context.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/prepared_render_asset_catalog.h"
#include "render/temporal_jitter.h"

namespace kpengine::render
{
    graphics::RenderTargetDesc TemporalIrradiancePass::DescribeHistory(uint32_t width, uint32_t height)
    {
        graphics::RenderTargetDesc desc{};
        desc.width = width; desc.height = height;
        for (const auto format : {TextureFormat::TEXTURE_FORMAT_RGBA16F, TextureFormat::TEXTURE_FORMAT_RGBA16F,
            TextureFormat::TEXTURE_FORMAT_RGBA16F, TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM})
            desc.color_attachments.push_back({format, graphics::RenderTargetLoadOp::Clear,
                graphics::RenderTargetStoreOp::Store, {0, 0, 0, 0}});
        return desc;
    }

    bool TemporalIrradiancePass::PrepareResources(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets)
    {
        if (pipeline_.IsValid() && sampler_.IsValid()) return true;
        const auto caps = backend.GetCapabilities();
        if (!caps.rg32f_render_targets || caps.max_sampled_textures_per_shader_stage < 10) return false;
        const auto program = assets.Get<asset::ShaderProgramResource>(assets.GetBuiltIn(BuiltInRenderAsset::TemporalIrradianceProgram));
        if (!program) return false;
        const auto vertex = assets.Get<asset::ShaderResource>(program->GetData(ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL));
        const auto fragment = assets.Get<asset::ShaderResource>(program->GetData(ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL));
        if (!vertex || !fragment || !vertex->data || !fragment->data || vertex->status != asset::ShaderStatus::Ready || fragment->status != asset::ShaderStatus::Ready) return false;
        if (!sampler_.IsValid())
        {
            graphics::SamplerSettings settings{};
            settings.min_filter = settings.mag_filter = graphics::SamplerFilterType::SAMPLER_FILTER_NEAREST;
            settings.mipmap_mode = graphics::SamplerMipmapMode::SAMPLER_MIPMAP_MODE_NEAREST;
            settings.enable_anisotropy = false;
            sampler_ = backend.CreateSampler(settings);
        }
        if (!sampler_.IsValid()) return false;
        if (!pipeline_.IsValid())
        {
            auto desc = FullscreenPassResources::DescribePipeline(*vertex->data, *fragment->data);
            desc.color_attachment_formats.clear();
            for (const auto &attachment : DescribeHistory(1, 1).color_attachments) desc.color_attachment_formats.push_back(attachment.format);
            desc.descriptor_binding_descs.resize(1);
            for (uint32_t binding = 0; binding < 10; ++binding)
                desc.descriptor_binding_descs[0].push_back({binding, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER, ShaderStage::SHADER_STAGE_FRAGMENT});
            desc.descriptor_binding_descs[0].push_back({10, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM, ShaderStage::SHADER_STAGE_FRAGMENT});
            pipeline_ = backend.CreatePipelineResource(desc);
        }
        return pipeline_.IsValid();
    }

    bool TemporalIrradiancePass::EnsureHistoryTargets(graphics::RenderBackend &backend, uint32_t width, uint32_t height, bool filtered_feedback)
    {
        if (!HierarchicalDepth::SupportedExtent(width, height)) return false;
        const uint32_t half_width = (width + 1) / 2, half_height = (height + 1) / 2;
        const auto ready = [&](const auto &bank) {
            return bank[0] && bank[1] && bank[0]->IsValid() && bank[1]->IsValid() &&
                bank[0]->GetWidth() == half_width && bank[0]->GetHeight() == half_height;
        };
        if (ready(history_) && (!filtered_feedback || ready(filtered_history_))) return true;
        if (history_[0] || filtered_history_[0]) backend.WaitIdle();
        state_.Invalidate(GiHistoryReset::Extent);
        const auto create = [&](auto &bank, const graphics::RenderTargetDesc &desc) {
            for (auto &target : bank)
            {
                if (!target) target = std::make_unique<RenderTarget>();
                target->Initialize(backend, desc);
                if (!target->IsValid()) return false;
            }
            return true;
        };
        auto desc = DescribeHistory(half_width, half_height);
        bool valid = create(history_, desc);
        if (valid && filtered_feedback)
        {
            desc.color_attachments.resize(1);
            valid = create(filtered_history_, desc);
        }
        if (!valid)
        {
            for (auto &target : history_) if (target) target->Cleanup();
            for (auto &target : filtered_history_) if (target) target->Cleanup();
        }
        return valid;
    }

    uint64_t TemporalIrradiancePass::HistoryPayloadBytes() const noexcept
    {
        return history_[0] ? uint64_t{history_[0]->GetWidth()} * history_[0]->GetHeight() *
            (56 + (filtered_history_[0] ? 16 : 0)) : 0;
    }

    void TemporalIrradiancePass::Cleanup(graphics::RenderBackend &backend)
    {
        if (pipeline_.IsValid()) backend.DestroyPipelineResource(pipeline_);
        if (sampler_.IsValid()) backend.DestroySampler(sampler_);
        pipeline_ = {}; sampler_ = {};
        for (auto &target : history_) { if (target) target->Cleanup(); target.reset(); }
        for (auto &target : filtered_history_) { if (target) target->Cleanup(); target.reset(); }
        state_ = {};
    }

    bool TemporalIrradiancePass::Record(FrameContext &frame, const RenderCamera &camera, const CameraData &previous,
        Vector2f jitter, Vector2f previous_jitter, const TemporalIrradianceInputs &inputs,
        const FullscreenPassResources &fullscreen, graphics::CommandRecorder &recorder)
    {
        if (!pipeline_.IsValid() || !sampler_.IsValid() || !fullscreen.IsReady() || !state_.Settings().Valid() ||
            !inputs.gbuffer.IsValid() || !inputs.depth.IsValid() || !inputs.raw.IsValid() || !inputs.history.IsValid()) return false;
        const auto width = inputs.gbuffer.GetWidth(), height = inputs.gbuffer.GetHeight();
        if (inputs.raw.GetWidth() != (width + 1) / 2 || inputs.raw.GetHeight() != (height + 1) / 2 ||
            inputs.history.GetWidth() != inputs.raw.GetWidth() || inputs.history.GetHeight() != inputs.raw.GetHeight()) return false;
        if (inputs.filtered_history && (!inputs.filtered_history->IsValid() ||
            inputs.filtered_history->GetWidth() != inputs.raw.GetWidth() || inputs.filtered_history->GetHeight() != inputs.raw.GetHeight())) return false;
        struct alignas(16) Constants
        {
            Matrix4f inverse_projection, previous_inverse_projection, view, previous_view;
            Vector4f extent, jitter, options, policy;
        };
        static_assert(sizeof(Constants) == 320);
        const auto current = camera.GetCameraData();
        const auto &settings = state_.Settings();
        const auto uniform = frame.AllocateUniform(Constants{
            ApplyTemporalJitter(current.proj.Transpose(), jitter).Inverse().Transpose(),
            ApplyTemporalJitter(previous.proj.Transpose(), previous_jitter).Inverse().Transpose(),
            current.view, previous.view,
            {float(width), float(height), float((width + 1) / 2), float((height + 1) / 2)},
            {jitter.x_, jitter.y_, previous_jitter.x_, previous_jitter.y_},
            {state_.Valid() && settings.enabled ? 1.f : 0.f, settings.history_weight, float(settings.max_samples), 0},
            {camera.GetProjectionMode() == CameraProjectionMode::Orthographic ? 1.f : 0.f, inputs.filtered_history ? 1.f : 0.f, 0, 0}});
        if (!uniform.IsValid()) return false;
        const auto bindings = frame.AllocateResourceBindingSet(pipeline_, {0, {
            graphics::SampledTextureBinding{0, 0, inputs.raw.GetColorAttachmentTexture(0), sampler_},
            graphics::SampledTextureBinding{0, 1, inputs.raw.GetColorAttachmentTexture(1), sampler_},
            graphics::SampledTextureBinding{0, 2, inputs.gbuffer.GetColorAttachmentTexture(1), sampler_},
            graphics::SampledTextureBinding{0, 3, inputs.gbuffer.GetColorAttachmentTexture(4), sampler_},
            graphics::SampledTextureBinding{0, 4, inputs.gbuffer.GetColorAttachmentTexture(5), sampler_},
            graphics::SampledTextureBinding{0, 5, inputs.depth.GetColorAttachmentTexture(0), sampler_},
            graphics::SampledTextureBinding{0, 6, inputs.filtered_history ? inputs.filtered_history->GetColorAttachmentTexture(0) : inputs.history.GetColorAttachmentTexture(0), sampler_},
            graphics::SampledTextureBinding{0, 7, inputs.history.GetColorAttachmentTexture(1), sampler_},
            graphics::SampledTextureBinding{0, 8, inputs.history.GetColorAttachmentTexture(2), sampler_},
            graphics::SampledTextureBinding{0, 9, inputs.history.GetColorAttachmentTexture(3), sampler_},
            graphics::UniformBufferBinding{0, 10, uniform.buffer, uniform.offset, uniform.range}}});
        if (!bindings.IsValid() || !recorder.BindPipeline(pipeline_)) return false;
        recorder.BindMesh(fullscreen.Mesh());
        if (!recorder.BindResourceBindings(pipeline_, bindings)) return false;
        recorder.DrawIndexed(); state_.Recorded(); return true;
    }
}
