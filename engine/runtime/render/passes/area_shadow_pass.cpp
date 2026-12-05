#include "area_shadow_pass.h"

#include <bit>
#include "asset/shader.h"
#include "asset/shader_program.h"
#include "render/frame_context.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/prepared_render_asset_catalog.h"
#include "render/temporal_jitter.h"

namespace kpengine::render
{
    bool AreaShadowPass::Available(const graphics::GraphicsCapabilities &caps)
    {
        return caps.SupportsRayQueryShadows() && caps.max_sampled_textures_per_shader_stage >= 16;
    }

    bool AreaShadowPass::Requested(const data::PipelineDocument &document)
    {
        for (const auto &pass : document.passes)
            if (pass.type == "render.area_shadow_trace")
            {
                const auto enabled = pass.parameters.find("enabled");
                return enabled == pass.parameters.end() || std::get<bool>(enabled->second);
            }
        return false;
    }

    std::optional<LightGpuData> AreaShadowPass::SelectLight(std::span<const Light> lights)
    {
        std::optional<LightGpuData> selected;
        uint32_t admitted = 0, rectangles = 0;
        for (const auto &light : lights)
        {
            if (!light.desc.enabled) continue;
            const auto gpu = EncodeLightGpuData(light.desc);
            if (!gpu) continue;
            if (++admitted > kMaxFrameLights) return {};
            if (gpu->type != static_cast<uint32_t>(LightGpuType::Point) || gpu->direction_inner_cone.w_ <= .5f) continue;
            if (++rectangles > 1) return {};
            if (gpu->outer_cone_radians > .5f) selected = *gpu;
        }
        return selected;
    }

    graphics::RenderTargetDesc AreaShadowPass::Describe(bool history, uint32_t width, uint32_t height)
    {
        graphics::RenderTargetDesc desc;
        desc.width = (width + 1) / 2; desc.height = (height + 1) / 2;
        desc.color_attachments.push_back({TextureFormat::TEXTURE_FORMAT_RGBA16F,
            graphics::RenderTargetLoadOp::Clear, graphics::RenderTargetStoreOp::Store, {0,0,0,0}});
        if (history)
        {
            desc.color_attachments.push_back(desc.color_attachments.front());
            auto identity = desc.color_attachments.front();
            identity.format = TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM;
            desc.color_attachments.push_back(identity);
        }
        return desc;
    }

    uint64_t AreaShadowPass::PayloadBytes(uint32_t width, uint32_t height) noexcept
    {
        return uint64_t{(width + 1) / 2} * ((height + 1) / 2) * 48;
    }

    void AreaShadowPass::BeginFrame(GiSceneRevision revision, bool camera_valid) noexcept
    {
        // Moving occluders can change visibility on otherwise stationary receivers.
        if (geometry_revision_ != revision.geometry) state_.Invalidate(GiHistoryReset::Scene);
        geometry_revision_ = revision.geometry;
        state_.BeginFrame(revision, {true, true, 16, .9f}, camera_valid);
    }

    bool AreaShadowPass::PrepareResources(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets)
    {
        if (!Available(backend.GetCapabilities())) return false;
        if (!sampler_.IsValid())
        {
            graphics::SamplerSettings settings;
            settings.enable_anisotropy = false;
            settings.min_filter = settings.mag_filter = graphics::SamplerFilterType::SAMPLER_FILTER_NEAREST;
            sampler_ = backend.CreateSampler(settings);
        }
        const std::array programs{BuiltInRenderAsset::AreaShadowTraceProgram, BuiltInRenderAsset::AreaShadowResolveProgram};
        for (size_t stage = 0; stage < pipelines_.size(); ++stage)
        {
            if (pipelines_[stage].IsValid()) continue;
            const auto program = assets.Get<asset::ShaderProgramResource>(assets.GetBuiltIn(programs[stage]));
            if (!program) return false;
            const auto vertex = assets.Get<asset::ShaderResource>(program->GetData(ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL));
            const auto fragment = assets.Get<asset::ShaderResource>(program->GetData(ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL));
            if (!vertex || !fragment || !vertex->data || !fragment->data ||
                vertex->status != asset::ShaderStatus::Ready || fragment->status != asset::ShaderStatus::Ready) return false;
            auto desc = FullscreenPassResources::DescribePipeline(*vertex->data, *fragment->data);
            desc.color_attachment_formats.clear();
            for (const auto &attachment : Describe(stage == 1, 1, 1).color_attachments)
                desc.color_attachment_formats.push_back(attachment.format);
            desc.descriptor_binding_descs.resize(1);
            for (uint32_t binding = 0; binding < (stage == 0 ? 2u : 8u); ++binding)
                desc.descriptor_binding_descs[0].push_back({binding, 1,
                    graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER, ShaderStage::SHADER_STAGE_FRAGMENT});
            desc.descriptor_binding_descs[0].push_back({8, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM, ShaderStage::SHADER_STAGE_FRAGMENT});
            if (stage == 0) desc.descriptor_binding_descs[0].push_back({9, 1,
                graphics::DescriptorType::DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE, ShaderStage::SHADER_STAGE_FRAGMENT});
            pipelines_[stage] = backend.CreatePipelineResource(desc);
            if (!pipelines_[stage].IsValid()) return false;
        }
        return sampler_.IsValid();
    }

    bool AreaShadowPass::EnsureTargets(graphics::RenderBackend &backend, uint32_t width, uint32_t height)
    {
        const auto desc = Describe(false, width, height);
        const auto ready = [&](const auto &target) {
            return target && target->IsValid() && target->GetWidth() == desc.width && target->GetHeight() == desc.height;
        };
        if (ready(raw_) && ready(history_[0]) && ready(history_[1])) return true;
        if (raw_) backend.WaitIdle();
        state_.Invalidate(GiHistoryReset::Extent);
        const auto create = [&](auto &target, bool history) {
            if (!target) target = std::make_unique<RenderTarget>();
            target->Initialize(backend, Describe(history, width, height));
            return target->IsValid();
        };
        return create(raw_, false) && create(history_[0], true) && create(history_[1], true);
    }

    bool AreaShadowPass::Record(bool trace, FrameContext &frame, const RenderCamera &camera,
        const CameraData &previous, Vector2f jitter, Vector2f previous_jitter, const AreaShadowInputs &inputs,
        const FullscreenPassResources &fullscreen, graphics::CommandRecorder &recorder)
    {
        if (!light_ || !raw_ || !History(true) || !sampler_.IsValid() || !fullscreen.IsReady()) return false;
        const auto pipeline = pipelines_[trace ? 0 : 1];
        if (!pipeline.IsValid() || (trace && !inputs.tlas.IsValid())) return false;
        struct alignas(16) Constants
        {
            Matrix4f inverse_projection, previous_inverse_projection, inverse_view, view, previous_view;
            Vector4f extent, jitter, options, position_range, normal, u, v, sampling;
        };
        static_assert(sizeof(Constants) == 448);
        const auto current = camera.GetCameraData();
        const auto &light = *light_;
        const auto axis = [&](size_t offset) {
            return Vector4f{std::bit_cast<float>(light.reserved[offset]),
                std::bit_cast<float>(light.reserved[offset + 1]), std::bit_cast<float>(light.reserved[offset + 2]), 0};
        };
        const auto uniform = frame.AllocateUniform(Constants{
            ApplyTemporalJitter(current.proj.Transpose(), jitter).Inverse().Transpose(),
            ApplyTemporalJitter(previous.proj.Transpose(), previous_jitter).Inverse().Transpose(),
            current.view.Transpose().Inverse().Transpose(), current.view, previous.view,
            {float(inputs.gbuffer.GetWidth()), float(inputs.gbuffer.GetHeight()), float(raw_->GetWidth()), float(raw_->GetHeight())},
            {jitter.x_, jitter.y_, previous_jitter.x_, previous_jitter.y_},
            {state_.Valid() ? 1.f : 0.f, state_.HistoryWeight(), float(state_.Phase() % 16),
                camera.GetProjectionMode() == CameraProjectionMode::Orthographic ? 1.f : 0.f},
            light.position_range, light.direction_inner_cone, axis(0), axis(3),
            {float(TraceSamples()), reference_ ? 1.f : 0.f, 0, 0}});
        if (!uniform.IsValid()) return false;
        graphics::ResourceBindingSetDesc bindings;
        const auto add = [&](uint32_t slot, const RenderTarget &target, uint32_t attachment) {
            bindings.bindings.push_back(graphics::SampledTextureBinding{
                0, slot, target.GetColorAttachmentTexture(attachment), sampler_});
        };
        add(0, inputs.depth, 0); add(1, inputs.gbuffer, 1);
        if (trace) bindings.bindings.push_back(graphics::AccelerationStructureBinding{0, 9, inputs.tlas});
        else
        {
            add(2, inputs.gbuffer, 4); add(3, inputs.gbuffer, 5); add(4, *raw_, 0);
            add(5, *History(true), 0); add(6, *History(true), 1); add(7, *History(true), 2);
        }
        bindings.bindings.push_back(graphics::UniformBufferBinding{0, 8, uniform.buffer, uniform.offset, uniform.range});
        const auto set = frame.AllocateResourceBindingSet(pipeline, bindings);
        if (!set.IsValid() || !recorder.BindPipeline(pipeline)) return false;
        recorder.BindMesh(fullscreen.Mesh());
        if (!recorder.BindResourceBindings(pipeline, set)) return false;
        recorder.DrawIndexed();
        if (!trace) state_.Recorded();
        return true;
    }

    void AreaShadowPass::Cleanup(graphics::RenderBackend &backend)
    {
        for (auto &pipeline : pipelines_)
        {
            if (pipeline.IsValid()) backend.DestroyPipelineResource(pipeline);
            pipeline = {};
        }
        if (sampler_.IsValid()) backend.DestroySampler(sampler_);
        sampler_ = {};
        if (raw_) raw_->Cleanup();
        raw_.reset();
        for (auto &target : history_) { if (target) target->Cleanup(); target.reset(); }
        state_ = {}; light_.reset(); geometry_revision_ = 0; reference_ = false;
    }
}
