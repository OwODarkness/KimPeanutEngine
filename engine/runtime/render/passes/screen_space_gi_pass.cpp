#include "screen_space_gi_pass.h"
#include "asset/shader.h"
#include "asset/shader_program.h"
#include "render/frame_context.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/prepared_render_asset_catalog.h"
#include "render/render_camera.h"
#include "render/gi/screen_trace_constants.h"

namespace kpengine::render
{
    namespace
    {
        bool Draw(FrameContext &frame, graphics::PipelineHandle pipeline, const FullscreenPassResources &fullscreen,
            graphics::CommandRecorder &recorder, graphics::ResourceBindingSetDesc bindings)
        {
            const auto set = frame.AllocateResourceBindingSet(pipeline, bindings);
            if (!set.IsValid() || !recorder.BindPipeline(pipeline)) return false;
            recorder.BindMesh(fullscreen.Mesh());
            if (!recorder.BindResourceBindings(pipeline, set)) return false;
            recorder.DrawIndexed(); return true;
        }
    }

    bool ScreenSpaceGiPass::PrepareResources(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets, bool masked, bool world)
    {
        const auto capabilities = backend.GetCapabilities();
        if (!capabilities.rg32f_render_targets || capabilities.max_sampled_textures_per_shader_stage < (masked ? 11u : 10u)) return false;
        if (!sampler_.IsValid())
        {
            graphics::SamplerSettings settings{};
            settings.min_filter = settings.mag_filter = graphics::SamplerFilterType::SAMPLER_FILTER_NEAREST;
            settings.mipmap_mode = graphics::SamplerMipmapMode::SAMPLER_MIPMAP_MODE_NEAREST;
            settings.enable_anisotropy = false;
            sampler_ = backend.CreateSampler(settings);
        }
        if (!sampler_.IsValid()) return false;
        const auto program = assets.Get<asset::ShaderProgramResource>(assets.GetBuiltIn(BuiltInRenderAsset::ScreenSpaceGiProgram));
        if (!program) return false;
        const auto prepare = [&](asset::ShaderProgramVariant variant, bool trace, graphics::PipelineHandle &pipeline, bool masked = false, bool world = false)
        {
            if (pipeline.IsValid()) return true;
            const auto selected = masked ? assets.Get<asset::ShaderProgramResource>(assets.GetBuiltIn(world ? BuiltInRenderAsset::WorldGiMaskedProgram : BuiltInRenderAsset::ScreenSpaceGiMaskedProgram)) : program;
            if (!selected) return false;
            const auto vertex = assets.Get<asset::ShaderResource>(selected->GetData(ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL, variant));
            const auto fragment = assets.Get<asset::ShaderResource>(selected->GetData(ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL, variant));
            if (!vertex || !fragment || !vertex->data || !fragment->data ||
                vertex->status != asset::ShaderStatus::Ready || fragment->status != asset::ShaderStatus::Ready) return false;
            auto desc = FullscreenPassResources::DescribePipeline(*vertex->data, *fragment->data);
            desc.color_attachment_formats.assign(trace ? 3 : 1, TextureFormat::TEXTURE_FORMAT_RGBA16F);
            desc.descriptor_binding_descs.resize(1);
            const uint32_t textures = trace ? 10 : 5;
            for (uint32_t binding = 0; binding < textures; ++binding)
                desc.descriptor_binding_descs[0].push_back({binding, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER, ShaderStage::SHADER_STAGE_FRAGMENT});
            desc.descriptor_binding_descs[0].push_back({world ? 12u : masked ? 11u : textures, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM, ShaderStage::SHADER_STAGE_FRAGMENT});
            if (masked) desc.descriptor_binding_descs[0].push_back({10, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER, ShaderStage::SHADER_STAGE_FRAGMENT});
            if (world) desc.descriptor_binding_descs[0].push_back({11,1,graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,ShaderStage::SHADER_STAGE_FRAGMENT});
            pipeline = backend.CreatePipelineResource(desc);
            return pipeline.IsValid();
        };
        return prepare(asset::ShaderProgramVariant::Bound, true, trace_pipeline_) &&
               prepare(asset::ShaderProgramVariant::SsgiFilter, false, filter_pipeline_) &&
               (!masked || prepare(asset::ShaderProgramVariant::Bound, true, masked_pipeline_, true)) &&
               (!world || prepare(asset::ShaderProgramVariant::Bound,true,world_pipeline_,true,true));
    }

    void ScreenSpaceGiPass::Cleanup(graphics::RenderBackend &backend)
    {
        if (trace_pipeline_.IsValid()) backend.DestroyPipelineResource(trace_pipeline_);
        if (filter_pipeline_.IsValid()) backend.DestroyPipelineResource(filter_pipeline_);
        if (masked_pipeline_.IsValid()) backend.DestroyPipelineResource(masked_pipeline_);
        if (world_pipeline_.IsValid()) backend.DestroyPipelineResource(world_pipeline_); world_pipeline_={};
        if (sampler_.IsValid()) backend.DestroySampler(sampler_);
        trace_pipeline_ = {}; masked_pipeline_ = {}; filter_pipeline_ = {}; sampler_ = {};
    }

    bool ScreenSpaceGiPass::RecordTrace(FrameContext &frame, const RenderCamera &camera, Vector2f jitter,
        const ScreenSpaceGiTraceInputs &inputs, const ScreenSpaceGiSettings &settings,
        const FullscreenPassResources &fullscreen, graphics::CommandRecorder &recorder)
    {
        const auto &gbuffer = inputs.gbuffer;
        if (!trace_pipeline_.IsValid() || !sampler_.IsValid() || !fullscreen.IsReady() || !settings.Valid() ||
            !gbuffer.IsValid() || !inputs.lighting.IsValid() || !inputs.output.IsValid() ||
            !HierarchicalDepth::SupportedExtent(gbuffer.GetWidth(), gbuffer.GetHeight()) ||
            inputs.output.GetWidth() != (gbuffer.GetWidth() + 1) / 2 || inputs.output.GetHeight() != (gbuffer.GetHeight() + 1) / 2 ||
            inputs.lighting.GetColorAttachmentCount() != 3 || inputs.output.GetColorAttachmentCount() != 3) return false;
        auto data = MakeScreenTraceConstants(camera, jitter, gbuffer.GetWidth(), gbuffer.GetHeight());
        data.trace_settings = {float(settings.rays), float(settings.steps), settings.distance, settings.enabled ? 1.f : 0.f};
        data.policy.w_ = settings.reference_traversal ? 1.f : 0.f;
        data.filter_settings.z_ = float(settings.phase);
        if (!SetScreenTraceDepthLevels(data, gbuffer, inputs.depths)) return false;
        const auto uniform = frame.AllocateUniform(data);
        if (!uniform.IsValid()) return false;
        graphics::ResourceBindingSetDesc bindings{0, {
            graphics::SampledTextureBinding{0, 0, inputs.depths[0]->GetColorAttachmentTexture(0), sampler_},
            graphics::SampledTextureBinding{0, 1, inputs.depths[1]->GetColorAttachmentTexture(0), sampler_},
            graphics::SampledTextureBinding{0, 2, inputs.depths[2]->GetColorAttachmentTexture(0), sampler_},
            graphics::SampledTextureBinding{0, 3, inputs.depths[3]->GetColorAttachmentTexture(0), sampler_},
            graphics::SampledTextureBinding{0, 4, gbuffer.GetColorAttachmentTexture(1), sampler_},
            graphics::SampledTextureBinding{0, 5, gbuffer.GetColorAttachmentTexture(5), sampler_},
            graphics::SampledTextureBinding{0, 6, gbuffer.GetColorAttachmentTexture(0), sampler_},
            graphics::SampledTextureBinding{0, 7, gbuffer.GetColorAttachmentTexture(2), sampler_},
            graphics::SampledTextureBinding{0, 8, inputs.lighting.GetColorAttachmentTexture(1), sampler_},
            graphics::SampledTextureBinding{0, 9, inputs.lighting.GetColorAttachmentTexture(2), sampler_},
            graphics::UniformBufferBinding{0, inputs.world ? 12u : inputs.acceptance ? 11u : 10u, uniform.buffer, uniform.offset, uniform.range}}};
        if (inputs.acceptance)
        {
            if (!inputs.acceptance->IsValid() || !masked_pipeline_.IsValid()) return false;
            bindings.bindings.push_back(graphics::SampledTextureBinding{0, 10, inputs.acceptance->GetColorAttachmentTexture(0), sampler_});
        }
        if (inputs.world) bindings.bindings.push_back(graphics::SampledTextureBinding{0,11,inputs.world->GetColorAttachmentTexture(0),sampler_});
        return Draw(frame, inputs.world ? world_pipeline_ : inputs.acceptance ? masked_pipeline_ : trace_pipeline_, fullscreen, recorder, std::move(bindings));
    }

    bool ScreenSpaceGiPass::RecordFilter(FrameContext &frame, const RenderCamera &camera, Vector2f jitter,
        const ScreenSpaceGiFilterInputs &inputs, uint32_t mode, const FullscreenPassResources &fullscreen, graphics::CommandRecorder &recorder)
    {
        if (!filter_pipeline_.IsValid() || !sampler_.IsValid() || !fullscreen.IsReady() || mode > 2 ||
            !inputs.gbuffer.IsValid() || !inputs.depth.IsValid() || !inputs.raw.IsValid() || !inputs.source.IsValid() || !inputs.output.IsValid() ||
            inputs.raw.GetColorAttachmentCount() != 3) return false;
        const auto width = inputs.gbuffer.GetWidth(), height = inputs.gbuffer.GetHeight();
        if (inputs.source.GetWidth() != (width + 1) / 2 || inputs.source.GetHeight() != (height + 1) / 2 ||
            inputs.output.GetWidth() != (mode == 2 ? width : (width + 1) / 2) ||
            inputs.output.GetHeight() != (mode == 2 ? height : (height + 1) / 2)) return false;
        auto data = MakeScreenTraceConstants(camera, jitter, width, height);
        data.filter_settings.x_ = float(mode);
        const auto uniform = frame.AllocateUniform(data);
        if (!uniform.IsValid()) return false;
        return Draw(frame, filter_pipeline_, fullscreen, recorder, {0, {
            graphics::SampledTextureBinding{0, 0, inputs.source.GetColorAttachmentTexture(0), sampler_},
            graphics::SampledTextureBinding{0, 1, inputs.raw.GetColorAttachmentTexture(1), sampler_},
            graphics::SampledTextureBinding{0, 2, inputs.gbuffer.GetColorAttachmentTexture(1), sampler_},
            graphics::SampledTextureBinding{0, 3, inputs.gbuffer.GetColorAttachmentTexture(5), sampler_},
            graphics::SampledTextureBinding{0, 4, inputs.depth.GetColorAttachmentTexture(0), sampler_},
            graphics::UniformBufferBinding{0, 5, uniform.buffer, uniform.offset, uniform.range}}});
    }
}
